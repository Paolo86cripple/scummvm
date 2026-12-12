/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "texmurphy/host/windows.h"

#include "audio/audiostream.h"
#include "audio/mididrv.h"
#include "audio/mixer.h"

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/file.h"
#include "common/mutex.h"
#include "common/queue.h"
#include "common/system.h"
#include "common/textconsole.h"

// WINMM.

namespace TexMurphy {
namespace Host {

#define API(name, args) {#name, args, [](Windows &w) -> uint32
#define NOTHING(name, args, result) {#name, args, [](Windows &) -> uint32 { return result; }}

enum {
	kFlagDone = 1,
	kFlagPrepared = 2,
	kFlagQueued = 16
};

/** A sound device, which plays blocks of samples in order. */
class WaveOut : public Object {
public:
	/** Read by the mixer in another thread. */
	class Stream : public Audio::AudioStream {
	public:
		Stream(int rate, bool stereo, bool wide) : _rate(rate), _stereo(stereo), _wide(wide), _at(0), _done(0), _paused(false) {}

		int readBuffer(int16 *out, const int n) override {
			Common::StackLock lock(_mutex);
			int i = 0;
			while (i < n && !_paused && !_blocks.empty()) {
				const Common::Array<byte> &b = _blocks.front();
				const uint size = _wide ? 2 : 1;
				for (; i < n && _at + size <= b.size(); _at += size)
					out[i++] = _wide ? (int16)READ_LE_UINT16(&b[_at]) : (int16)((b[_at] - 128) * 256);
				if (_at + size > b.size()) {
					_blocks.pop();
					_at = 0;
					_done++;
				}
			}
			while (i < n)
				out[i++] = 0;
			return n;
		}
		bool isStereo() const override { return _stereo; }
		int getRate() const override { return _rate; }
		bool endOfData() const override { return false; }
		bool endOfStream() const override { return false; }

		void add(const byte *p, uint32 n) {
			Common::StackLock lock(_mutex);
			_blocks.push(Common::Array<byte>(p, n));
		}
		uint takeDone() {
			Common::StackLock lock(_mutex);
			const uint n = _done;
			_done = 0;
			return n;
		}
		void clear() {
			Common::StackLock lock(_mutex);
			_blocks.clear();
			_at = 0;
			_done = 0;
		}
		void setPaused(bool p) {
			Common::StackLock lock(_mutex);
			_paused = p;
		}

	private:
		Common::Mutex _mutex;
		Common::Queue<Common::Array<byte> > _blocks;
		int _rate;
		bool _stereo, _wide;
		uint _at, _done;
		bool _paused;
	};

	Common::DumpFile dump; ///< Test only.

	WaveOut() : stream(nullptr), id(0), callback(0), instance(0), flags(0) {}
	~WaveOut() override {
		g_system->getMixer()->stopHandle(handle);
		delete stream;
	}

	Stream *stream;
	Audio::SoundHandle handle;
	uint32 id, callback, instance, flags;
	Common::List<uint32> headers;

	void report(Windows &w, uint32 message, uint32 header) {
		switch (flags & 0x70000) {
		case 0:
			break;
		case 0x10000:
			w.postMessage(callback, message, id, header);
			break;
		case 0x50000:
			if (Event *e = dynamic_cast<Event *>(w.object(callback)))
				e->set = true;
			break;
		case 0x30000: {
			const uint32 args[5] = {id, message, instance, header, 0};
			w.cpu().call(callback, args, 5);
			break;
		}
		default:
			w.unknown("a callback of waveOutOpen");
		}
	}

	/** The callback can close the device (handle id), so nothing of it is used after one. */
	static void finish(Windows &w, uint32 id, uint n) {
		for (; n; n--) {
			WaveOut *o = dynamic_cast<WaveOut *>(w.object(id));
			if (!o || o->headers.empty())
				return;
			const uint32 h = o->headers.front();
			o->headers.pop_front();
			w.cpu().write32(h + 16, (w.cpu().read32(h + 16) & ~kFlagQueued) | kFlagDone);
			o->report(w, 0x3bd, h);
		}
	}
};

class MidiOut : public Object {
public:
	MidiOut() : driver(nullptr) {}
	~MidiOut() override {
		if (driver) {
			driver->stopAllNotes();
			driver->close();
			delete driver;
		}
	}
	MidiDriver *driver;
};

void serviceWaves(Windows &w) {
	// A callback can close a device and so change the list.
	const Common::Array<uint32> waves = w._waves;
	for (uint i = 0; i < waves.size(); i++) {
		WaveOut *o = dynamic_cast<WaveOut *>(w.object(waves[i]));
		if (o)
			WaveOut::finish(w, waves[i], o->stream->takeDone());
	}
}

static WaveOut *wave(Windows &w) {
	return dynamic_cast<WaveOut *>(w.object(w.arg(0)));
}

static uint32 openWave(Windows &w) {
	CPU &c = w.cpu();
	const uint32 f = w.arg(2);
	const uint16 tag = c.read16(f), channels = c.read16(f + 2), bits = c.read16(f + 14);
	if (tag != 1 || channels < 1 || channels > 2 || (bits != 8 && bits != 16))
	{
		debug(1, "waveOut: format %d, %d channels, %d bits", tag, channels, bits);
		return 32; // bad format
	}
	if (w.arg(5) & 1)
		return 0;
	WaveOut *o = new WaveOut();
	o->callback = w.arg(3);
	o->instance = w.arg(4);
	o->flags = w.arg(5);
	o->stream = new WaveOut::Stream(c.read32(f + 4), channels == 2, bits == 16);
	debug(1, "waveOut %d Hz, %d channels, %d bits", c.read32(f + 4), channels, bits);
	o->id = w.addObject(o);
	if (gDebugLevel >= 2 && ConfMan.hasKey("tex_test_out"))
		o->dump.open(Common::Path(ConfMan.get("tex_test_out") + Common::String::format("/w_%04x_%u.raw", o->id, w.now())));
	if (w.arg(0))
		c.write32(w.arg(0), o->id);
	w._waves.push_back(o->id);
	g_system->getMixer()->playStream(Audio::Mixer::kPlainSoundType, &o->handle, o->stream, -1, Audio::Mixer::kMaxChannelVolume, 0, DisposeAfterUse::NO);
	o->report(w, 0x3bb, 0);
	return 0;
}

static uint32 writeWave(Windows &w) {
	WaveOut *o = wave(w);
	if (!o)
		return 5;
	CPU &c = w.cpu();
	const uint32 h = w.arg(1), n = c.read32(h + 4), flags = c.read32(h + 16);
	if (flags & 12)
		w.unknown("a loop of waveOutWrite");
	o->headers.push_back(h);
	if (n && o->dump.isOpen())
		o->dump.write(c.pointer(c.read32(h), n), n);
	debug(2, "wave %u %x: %d bytes from %08x", w.now(), w.arg(0), n, c.read32(h));
	c.write32(h + 16, (flags & ~kFlagDone) | kFlagQueued);
	o->stream->add(n ? c.pointer(c.read32(h), n) : nullptr, n);
	return 0;
}

/** The devices that Windows 11 has. */
static const char *const kDevices[] = {"AVIVideo", "CDAudio", "MPEGVideo", "Sequencer", "WaveAudio"};

static uint32 sendCommand(Windows &w) {
	if (w.arg(1) != 0x810)
		return 0x101; // no such device
	CPU &c = w.cpu();
	const uint32 p = w.arg(3), flags = w.arg(2), to = c.read32(p + 4);
	if (flags & 0x100) {
		c.write32(to, ARRAYSIZE(kDevices));
		return 0;
	}
	const uint32 n = c.read32(p + 12);
	if (!(flags & 0x400) || n < 1 || n > ARRAYSIZE(kDevices))
		return 0x11b; // out of range
	w.setText(to, kDevices[n - 1], c.read32(p + 8));
	return 0;
}

static const Api kMedia[] = {
	{"mciSendCommandA", 4, sendCommand},
	API(mciGetErrorStringA, 3) {
		w.setText(w.arg(1), "Unknown device", w.arg(2));
		return 1;
	}},
	API(timeGetTime, 0) { return w.now(); }},
	API(timeSetEvent, 5) {
		if (w.arg(4) & ~1)
			w.unknown("timeSetEvent");
		return w.addSystemTimer(w.arg(0), w.arg(2), w.arg(3), (w.arg(4) & 1) != 0);
	}},
	API(timeKillEvent, 1) {
		w.killSystemTimer(w.arg(0));
		return 0;
	}},
	NOTHING(timeBeginPeriod, 1, 0),
	NOTHING(timeEndPeriod, 1, 0),
	API(timeGetDevCaps, 2) {
		w.cpu().write32(w.arg(0), 1);
		w.cpu().write32(w.arg(0) + 4, 1000000);
		return 0;
	}},

	NOTHING(waveOutGetNumDevs, 0, 1),
	API(waveOutGetDevCapsA, 3) {
		byte caps[52];
		memset(caps, 0, sizeof(caps));
		WRITE_LE_UINT16(caps, 1);
		WRITE_LE_UINT16(caps + 2, 1);
		WRITE_LE_UINT32(caps + 4, 0x400);
		Common::strcpy_s((char *)caps + 8, 32, "ScummVM");
		WRITE_LE_UINT32(caps + 40, 0xfff);
		WRITE_LE_UINT16(caps + 44, 2);
		WRITE_LE_UINT32(caps + 48, 12);
		const uint32 n = MIN<uint32>(w.arg(2), sizeof(caps));
		memcpy(w.cpu().pointer(w.arg(1), n), caps, n);
		return 0;
	}},
	{"waveOutOpen", 6, openWave},
	{"waveOutWrite", 3, writeWave},
	API(waveOutPrepareHeader, 3) {
		w.cpu().write32(w.arg(1) + 16, w.cpu().read32(w.arg(1) + 16) | kFlagPrepared);
		return 0;
	}},
	API(waveOutUnprepareHeader, 3) {
		w.cpu().write32(w.arg(1) + 16, w.cpu().read32(w.arg(1) + 16) & ~kFlagPrepared);
		return 0;
	}},
	API(waveOutPause, 1) {
		if (WaveOut *o = wave(w))
			o->stream->setPaused(true);
		return 0;
	}},
	API(waveOutRestart, 1) {
		if (WaveOut *o = wave(w))
			o->stream->setPaused(false);
		return 0;
	}},
	API(waveOutReset, 1) {
		WaveOut *o = wave(w);
		if (!o)
			return 5;
		o->stream->clear();
		o->stream->setPaused(false);
		WaveOut::finish(w, w.arg(0), 0xffffffff);
		return 0;
	}},
	API(waveOutClose, 1) {
		WaveOut *o = wave(w);
		if (!o)
			return 5;
		if (!o->headers.empty())
			return 33; // still playing
		o->report(w, 0x3bc, 0);
		for (uint i = 0; i < w._waves.size(); i++) {
			if (w._waves[i] == w.arg(0)) {
				w._waves.remove_at(i);
				break;
			}
		}
		w.closeObject(w.arg(0));
		return 0;
	}},
	NOTHING(waveInGetDevCapsA, 3, 2), // no such device

	API(midiOutGetDevCapsA, 3) {
		if (w.arg(0) != 0 && (uint16)w.arg(0) != 0xffff)
			return 2; // no such device
		byte caps[52];
		memset(caps, 0, sizeof(caps));
		WRITE_LE_UINT16(caps, 1);
		WRITE_LE_UINT16(caps + 2, 1);
		WRITE_LE_UINT32(caps + 4, 0x400);
		Common::strcpy_s((char *)caps + 8, 32, "MIDI Mapper");
		WRITE_LE_UINT16(caps + 40, 5); // the mapper
		WRITE_LE_UINT16(caps + 46, 0xffff);
		const uint32 n = MIN<uint32>(w.arg(2), sizeof(caps));
		memcpy(w.cpu().pointer(w.arg(1), n), caps, n);
		return 0;
	}},
	API(midiOutOpen, 5) {
		MidiOut *o = new MidiOut();
		debug(1, "midiOutOpen %d", w.arg(1));
		const MidiDriver::DeviceHandle d = MidiDriver::detectDevice(MDT_MIDI | MDT_PREFER_GM);
		o->driver = MidiDriver::createMidi(d);
		if (!o->driver || o->driver->open() != 0) {
			warning("No music driver");
			delete o->driver;
			o->driver = nullptr;
		} else {
			o->driver->sendGMReset();
		}
		w.cpu().write32(w.arg(0), w.addObject(o));
		return 0;
	}},
	API(midiOutShortMsg, 2) {
		MidiOut *o = dynamic_cast<MidiOut *>(w.object(w.arg(0)));
		debug(2, "midi %u %08x", w.now(), w.arg(1));
		if (o && o->driver)
			o->driver->send(w.arg(1));
		return 0;
	}},
	API(midiOutReset, 1) {
		MidiOut *o = dynamic_cast<MidiOut *>(w.object(w.arg(0)));
		if (o && o->driver)
			o->driver->stopAllNotes();
		return 0;
	}},
	API(midiOutClose, 1) {
		w.closeObject(w.arg(0));
		return 0;
	}}
};

void addMedia(Windows &w) {
	w.addLibrary("WINMM.dll", kMedia, API_COUNT(kMedia));
}

} // End of namespace Host
} // End of namespace TexMurphy
