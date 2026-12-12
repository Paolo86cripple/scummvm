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

#include "texmurphy/host/pc.h"
#include "texmurphy/host/cpu.h"

#include "audio/audiostream.h"
#include "audio/decoders/raw.h"

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/system.h"
#include "common/textconsole.h"

namespace TexMurphy {
namespace Host {

enum {
	kSoundBase = 0x220,
	kMaxPieces = 40, // 400 ms
	kSoundIrq = 5,
	kDma8 = 1,
	kDma16 = 5,
	kMidiBase = 0x330
};

Pc::Pc(CPU &cpu) : _paletteChanged(true), _midiBytes(0), _blocks(0), _cpu(cpu), _timeBase(0), _lastMicros(0), _timeSpeed(1), _instructions(0), _lastCount(0) {
	_timeReal = g_system->getMillis();
	_lastMillis = 0;
	memset(_palette, 0, sizeof(_palette));
	memset(_sequencer, 0, sizeof(_sequencer));
	memset(_graphics, 0, sizeof(_graphics));
	memset(_crtc, 0, sizeof(_crtc));
	memset(_request, 0, sizeof(_request));
	memset(_inService, 0, sizeof(_inService));
	memset(_icw, 0, sizeof(_icw));
	_mask[0] = 0xb8;
	_mask[1] = 0xff;
	_readInService[0] = _readInService[1] = false;
	memset(_timer, 0, sizeof(_timer));
	for (int i = 0; i < 3; i++) {
		_timer[i].reload = 0x10000;
		_timer[i].access = 3;
		_timer[i].mode = i ? 2 : 3;
	}
	_nextTick = 0x10000;
	_speaker = 0;
	_scanCode = 0;
	_scanReady = false;
	_nextScan = 0;
	_keyboardCommand = 0;
	_controllerByte = 0x45;
	_dacWrite = _dacRead = _sequencerIndex = _graphicsIndex = _crtcIndex = _attributeIndex = 0;
	_dacMask = 0xff;
	_misc = 0x63;
	memset(_attribute, 0, sizeof(_attribute));
	_dacComponent = 0;
	_attributeData = false;
	memset(_dma, 0, sizeof(_dma));
	for (int i = 0; i < 8; i++)
		_dma[i].masked = true;
	_flipFlop[0] = _flipFlop[1] = false;
	_mixerIndex = _dspReset = _dspTest = 0;
	memset(_mixer, 0, sizeof(_mixer));
	_mixer[0x22] = 0xcc;
	_mixer[0x80] = 2; // IRQ 5
	_mixer[0x81] = (1 << kDma8) | (1 << kDma16);
	for (int i = 0x30; i < 0x36; i++)
		_mixer[i] = 0xc0;
	memset(&_transfer, 0, sizeof(_transfer));
	_dspRate = 22050;
	_blockSize = 0;
	_speakerOn = false;
	_irqStatus = 0;
	_stream = nullptr;
	_streamRate = 0;
	_pieceFlags = 0;
	_streamStereo = false;
	_midiStatus = 0;
	_sysEx = false;
	_midi = nullptr;
	_cmosIndex = 0;
	_midi = MidiDriver::createMidi(MidiDriver::detectDevice(MDT_MIDI | MDT_PREFER_GM));
	if (_midi && _midi->open()) {
		delete _midi;
		_midi = nullptr;
	}
	if (_midi)
		_midi->sendGMReset();
}

Pc::~Pc() {
	stopStream();
	if (_midi) {
		_midi->stopAllNotes(true);
		_midi->close();
		delete _midi;
	}
}

// Time.

uint64 Pc::micros() {
	uint64 t;
	if (_instructions) {
		t = _cpu.count() / _instructions;
	} else {
		// Between the milliseconds, some time passes for each instruction.
		const uint32 ms = g_system->getMillis();
		if (ms != _lastMillis) {
			_lastMillis = ms;
			_lastCount = _cpu.count();
		}
		t = _timeBase + ((uint64)(ms - _timeReal) * 1000 + MIN<uint64>(999, (_cpu.count() - _lastCount) / 100)) * _timeSpeed;
	}
	if (t < _lastMicros)
		t = _lastMicros;
	_lastMicros = t;
	return t;
}

void Pc::setSpeed(uint32 speed) {
	_timeBase = micros();
	_timeReal = g_system->getMillis();
	_timeSpeed = speed;
}

void Pc::stopTime(uint32 since) {
	_timeReal += g_system->getMillis() - since;
}

// Interrupts.

void Pc::raise(int irq) {
	_request[irq >> 3] |= 1 << (irq & 7);
	_cpu.pauseSoon(0);
}

int Pc::interrupt() {
	int limit = 8;
	for (int i = 0; i < 8; i++) {
		if (_inService[0] & (1 << i)) {
			limit = i;
			break;
		}
	}
	for (int i = 0; i < 8 && i <= limit; i++) {
		if (i == 2) {
			const byte r = _request[1] & ~_mask[1];
			if (_mask[0] & 4)
				continue;
			for (int k = 0; k < 8 && !(_inService[1] & (1 << k)); k++) {
				if (r & (1 << k)) {
					_request[1] &= ~(1 << k);
					_inService[1] |= 1 << k;
					_inService[0] |= 4;
					return 8 + k;
				}
			}
			continue;
		}
		if (i == limit)
			break;
		if ((_request[0] & ~_mask[0]) & (1 << i)) {
			_request[0] &= ~(1 << i);
			_inService[0] |= 1 << i;
			return i;
		}
	}
	return -1;
}

void Pc::eoi(int controller, int irq) {
	if (irq < 0) {
		for (irq = 0; irq < 8; irq++)
			if (_inService[controller] & (1 << irq))
				break;
		if (irq == 8)
			return;
	}
	_inService[controller] &= ~(1 << irq);
	_cpu.pauseSoon(1);
}

void Pc::endOfInterrupt(int irq) {
	if (irq >= 8) {
		eoi(1, irq - 8);
		eoi(0, 2);
	} else {
		eoi(0, irq);
	}
}

// Timer.

uint32 Pc::counter(int c) {
	Channel &t = _timer[c];
	const uint64 d = ticks() - t.start;
	if (t.mode == 2 || t.mode == 3) {
		const uint32 at = (uint32)(d % t.reload);
		if (t.mode == 3)
			return (t.reload - at * 2 % t.reload) & 0xfffe;
		return (t.reload - at) & 0xffff;
	}
	return (uint32)(t.reload - d) & 0xffff;
}

void Pc::service() {
	const uint64 t = ticks();
	const Channel &c = _timer[0];
	if (c.mode == 2 || c.mode == 3) {
		if (t >= _nextTick && !(_request[0] & 1)) {
			raise(0);
			_nextTick += c.reload;
			// After a stop of the host, the rest is lost.
			if (t > _nextTick + 1193182)
				_nextTick = t;
		}
	} else if (_nextTick && t >= _nextTick) {
		raise(0);
		_nextTick = 0;
	}
	const uint64 us = micros();
	if (!_scanReady && !_scanCodes.empty() && us >= _nextScan) {
		_scanCode = _scanCodes.front();
		_scanCodes.pop_front();
		_scanReady = true;
		_nextScan = us + 1000;
		if (_controllerByte & 1)
			raise(1);
	}
	advanceSound();
}

uint32 Pc::beamTime() {
	const uint32 place = (uint32)(micros() * 70 % 1000000);
	const uint32 lines[] = {400, 412, 440, 449};
	for (int i = 0; i < 4; i++) {
		// The first place in this line.
		const uint32 at = (lines[i] * 1000000 + 448) / 449;
		if (place < at)
			return (at - place) / 70;
	}
	return 0;
}

// Keyboard.

void Pc::pushScanCode(byte code) {
	if (_scanCodes.size() < 64)
		_scanCodes.push_back(code);
}

void Pc::pushKey(uint16 scan, bool down) {
	if (scan & 0xff00)
		pushScanCode(scan >> 8);
	pushScanCode((scan & 0x7f) | (down ? 0 : 0x80));
}

// Ports.

bool Pc::read(uint16 port, int size, uint32 &v) {
	if (size != 1) {
		if (size == 4)
			return false;
		uint32 a, b;
		if (!read(port, 1, a) || !read(port + 1, 1, b))
			return false;
		v = a | (b << 8);
		return true;
	}
	byte r = 0;
	if (dma(port, false, r) || sound(port, false, r)) {
		v = r;
		return true;
	}
	switch (port) {
	case 0x20:
	case 0xa0: {
		const int c = port >> 7;
		v = _readInService[c] ? _inService[c] : _request[c];
		return true;
	}
	case 0x21:
		v = _mask[0];
		return true;
	case 0xa1:
		v = _mask[1];
		return true;
	case 0x40:
	case 0x41:
	case 0x42: {
		Channel &t = _timer[port - 0x40];
		const uint32 n = t.latched ? t.latch : counter(port - 0x40);
		if (t.access == 1 || (t.access == 3 && !t.readHigh))
			v = n & 0xff;
		else
			v = n >> 8 & 0xff;
		if (t.access == 3) {
			if (t.readHigh)
				t.latched = false;
			else if (!t.latched) {
				t.latched = true;
				t.latch = n;
			}
			t.readHigh = !t.readHigh;
		} else {
			t.latched = false;
		}
		return true;
	}
	case 0x60:
		v = _scanCode;
		_scanReady = false;
		return true;
	case 0x61: {
		const bool out = ticks() - _timer[2].start >= _timer[2].reload;
		// Bit 4 changes with the refresh of the memory.
		v = (_speaker & 0xf) | (out ? 0x20 : 0) | ((micros() / 15) & 1 ? 0x10 : 0);
		return true;
	}
	case 0x64:
		v = 0x1c | (_scanReady ? 1 : 0);
		return true;
	case 0x70:
		v = _cmosIndex;
		return true;
	case 0x71:
		v = cmos(_cmosIndex & 0x7f);
		return true;
	case 0x201: // There is no joystick.
		v = 0xff;
		return true;
	case 0x3c0:
		v = _attributeIndex;
		return true;
	case 0x3c1:
		v = _attribute[_attributeIndex & 31];
		return true;
	case 0x3c4:
		v = _sequencerIndex;
		return true;
	case 0x3c5:
		v = _sequencer[_sequencerIndex & 7];
		return true;
	case 0x3c6:
		v = _dacMask;
		return true;
	case 0x3c7:
		v = _dacComponent ? 3 : 0;
		return true;
	case 0x3c8:
		v = _dacWrite;
		return true;
	case 0x3c9:
		v = _palette[_dacRead * 3 + _dacComponent];
		if (++_dacComponent == 3) {
			_dacComponent = 0;
			_dacRead++;
		}
		return true;
	case 0x3cc:
		v = _misc;
		return true;
	case 0x3ce:
		v = _graphicsIndex;
		return true;
	case 0x3cf:
		v = _graphics[_graphicsIndex & 15];
		return true;
	case 0x3d4:
		v = _crtcIndex;
		return true;
	case 0x3d5:
		v = _crtc[_crtcIndex];
		return true;
	case 0x3da: {
		// 70 pictures in a second, with 449 lines, of which 400 are visible.
		_attributeData = false;
		const uint32 line = (uint32)(micros() * 70 % 1000000) * 449 / 1000000;
		v = (line >= 400 ? 1 : 0) | (line >= 412 && line < 440 ? 8 : 0);
		return true;
	}
	default:
		break;
	}
	return false;
}

bool Pc::write(uint16 port, int size, uint32 v) {
	if (size != 1) {
		if (size == 4)
			return false;
		return write(port, 1, v & 0xff) && write(port + 1, 1, v >> 8 & 0xff);
	}
	byte b = (byte)v;
	if (dma(port, true, b) || sound(port, true, b))
		return true;
	switch (port) {
	case 0x20:
	case 0xa0: {
		const int c = port >> 7;
		if (b & 0x10) {
			_icw[c] = 1;
			_mask[c] = 0;
			_inService[c] = _request[c] = 0;
		} else if (b & 8) {
			if (b & 2)
				_readInService[c] = (b & 1) != 0;
		} else if ((b & 0xe0) == 0x20) {
			eoi(c, -1);
		} else if ((b & 0xe0) == 0x60) {
			eoi(c, b & 7);
		} else {
			return false;
		}
		return true;
	}
	case 0x21:
	case 0xa1: {
		const int c = port >> 7;
		if (_icw[c]) {
			// The program sets the vectors it already has.
			if (++_icw[c] == 4)
				_icw[c] = 0;
		} else {
			_mask[c] = b;
			_cpu.pauseSoon(1);
		}
		return true;
	}
	case 0x40:
	case 0x41:
	case 0x42: {
		Channel &t = _timer[port - 0x40];
		if (t.access == 3 && !t.writeHigh) {
			t.low = b;
			t.writeHigh = true;
			return true;
		}
		uint32 n = t.access == 1 ? b : t.access == 2 ? b << 8 : t.low | (b << 8);
		t.writeHigh = false;
		if (!n)
			n = 0x10000;
		const bool running = t.start != 0;
		t.reload = n;
		// In these modes the new value is used after the current period.
		if (port == 0x40) {
			if (!(running && (t.mode == 2 || t.mode == 3))) {
				t.start = ticks();
				_nextTick = t.start + n;
			}
		} else {
			t.start = ticks();
		}
		return true;
	}
	case 0x43: {
		const int c = b >> 6;
		if (c == 3)
			return false;
		Channel &t = _timer[c];
		if (!(b & 0x30)) {
			if (!t.latched) {
				t.latched = true;
				t.latch = counter(c);
				t.readHigh = false;
			}
			return true;
		}
		t.access = (b >> 4) & 3;
		t.mode = (b >> 1) & 7;
		if (t.mode > 5)
			t.mode -= 4;
		t.writeHigh = t.readHigh = t.latched = false;
		t.start = 0;
		return true;
	}
	case 0x60:
		if (_keyboardCommand == 0x60)
			_controllerByte = b;
		_keyboardCommand = 0;
		return true;
	case 0x61:
		if ((b & 3) == 3 && (_speaker & 3) != 3)
			debug(1, "the PC speaker is switched on");
		if ((b & 1) && !(_speaker & 1))
			_timer[2].start = ticks();
		// Bit 7 is the old way to accept a key.
		_speaker = b & 0x7f;
		return true;
	case 0x64:
		if (b == 0x60)
			_keyboardCommand = b;
		else if (b != 0xad && b != 0xae)
			return false;
		return true;
	case 0x70:
		_cmosIndex = b;
		return true;
	case 0x80:
		return true; // used to wait
	case 0x201:
		return true;
	case 0x3c0:
		if (_attributeData)
			_attribute[_attributeIndex & 31] = b;
		else
			_attributeIndex = b;
		_attributeData = !_attributeData;
		return true;
	case 0x3c2:
		_misc = b;
		return true;
	case 0x3c4:
		_sequencerIndex = b;
		return true;
	case 0x3c5:
		_sequencer[_sequencerIndex & 7] = b;
		return true;
	case 0x3c6:
		_dacMask = b;
		return true;
	case 0x3c7:
		_dacRead = b;
		_dacComponent = 0;
		return true;
	case 0x3c8:
		_dacWrite = b;
		_dacComponent = 0;
		return true;
	case 0x3c9:
		_palette[_dacWrite * 3 + _dacComponent] = b & 63;
		_paletteChanged = true;
		if (++_dacComponent == 3) {
			_dacComponent = 0;
			_dacWrite++;
		}
		return true;
	case 0x3ce:
		_graphicsIndex = b;
		return true;
	case 0x3cf:
		_graphics[_graphicsIndex & 15] = b;
		return true;
	case 0x3d4:
		_crtcIndex = b;
		return true;
	case 0x3d5:
		_crtc[_crtcIndex] = b;
		return true;
	default:
		break;
	}
	return false;
}

byte Pc::cmos(byte index) {
	TimeDate t;
	g_system->getTimeAndDate(t);
	int v;
	switch (index) {
	case 0:
		v = t.tm_sec;
		break;
	case 2:
		v = t.tm_min;
		break;
	case 4:
		v = t.tm_hour;
		break;
	case 6:
		v = t.tm_wday + 1;
		break;
	case 7:
		v = t.tm_mday;
		break;
	case 8:
		v = t.tm_mon + 1;
		break;
	case 9:
		v = t.tm_year % 100;
		break;
	case 0x0a:
		return 0x26;
	case 0x0b:
		return 2;
	case 0x32:
		v = 20;
		break;
	default:
		error("CMOS %02x", index);
	}
	return (byte)((v / 10) << 4 | v % 10);
}

// DMA.

bool Pc::dma(uint16 port, bool write, byte &v) {
	static const byte pages[16] = {0, 2, 3, 1, 0, 0, 0, 0, 0, 6, 7, 5, 0, 0, 0, 4};
	if (port >= 0x81 && port <= 0x8f && (pages[port - 0x80] || port == 0x87)) {
		Dma &d = _dma[port == 0x87 ? 0 : pages[port - 0x80]];
		if (write)
			d.page = v;
		else
			v = d.page;
		return true;
	}
	int c, reg;
	if (port < 0x10) {
		c = 0;
		reg = port;
	} else if (port >= 0xc0 && port < 0xe0) {
		c = 1;
		reg = (port - 0xc0) >> 1;
	} else {
		return false;
	}
	if (reg < 8) {
		Dma &d = _dma[c * 4 + (reg >> 1)];
		const bool high = _flipFlop[c];
		_flipFlop[c] = !high;
		uint16 &r = reg & 1 ? d.baseCount : d.base;
		if (write) {
			r = high ? (r & 0xff) | (v << 8) : (r & 0xff00) | v;
			d.position = 0;
			d.count = d.baseCount;
		} else {
			if (!high)
				advanceSound();
			const uint16 n = reg & 1 ? (uint16)(d.baseCount - d.position) : (uint16)(d.base + d.position);
			v = high ? n >> 8 : n & 0xff;
		}
		return true;
	}
	if (!write) {
		if (reg != 8)
			return false;
		v = 0;
		return true;
	}
	switch (reg) {
	case 8:
		break;
	case 10:
		_dma[c * 4 + (v & 3)].masked = (v & 4) != 0;
		break;
	case 11:
		_dma[c * 4 + (v & 3)].mode = v;
		break;
	case 12:
		_flipFlop[c] = false;
		break;
	case 13:
		_flipFlop[c] = false;
		for (int i = 0; i < 4; i++)
			_dma[c * 4 + i].masked = true;
		break;
	case 14:
		for (int i = 0; i < 4; i++)
			_dma[c * 4 + i].masked = false;
		break;
	case 15:
		for (int i = 0; i < 4; i++)
			_dma[c * 4 + i].masked = (v & (1 << i)) != 0;
		break;
	default:
		return false;
	}
	return true;
}

// Sound Blaster.

static int dspArguments(byte c) {
	if (c >= 0xb0 && c < 0xd0)
		return 3;
	switch (c) {
	case 0x10:
	case 0x38:
	case 0x40:
	case 0xe0:
	case 0xe2:
	case 0xe4:
	case 0x0e:
		return c == 0x0e ? 2 : 1;
	case 0x14:
	case 0x24:
	case 0x41:
	case 0x42:
	case 0x48:
	case 0x80:
		return 2;
	default:
		return 0;
	}
}

bool Pc::sound(uint16 port, bool write, byte &v) {
	if (port == kMidiBase || port == kMidiBase + 1) {
		if (port == kMidiBase) {
			if (write) {
				midiByte(v);
			} else {
				v = 0xfe;
				if (!_midiOut.empty()) {
					v = _midiOut.front();
					_midiOut.pop_front();
				}
			}
		} else if (write) {
			// Reset, and the mode in which bytes go out.
			if (v != 0xff && v != 0x3f)
				return false;
			_midiOut.push_back(0xfe);
		} else {
			v = _midiOut.empty() ? 0x80 : 0;
		}
		return true;
	}
	if (port < kSoundBase || port >= kSoundBase + 16) {
		// Other places where the program looks for hardware that is not there.
		if ((port >= 0x210 && port < 0x270) || (port >= 0x280 && port < 0x2a0) || (port >= 0x300 && port < 0x330) || (port >= 0x332 && port < 0x360) || (port >= 0x388 && port < 0x390)) {
			if (port != 0x201 && port != 0x38a && port != 0x38b) {
				debug(1, "port %x of other hardware %s", port, write ? "written" : "read");
				if (!write)
					v = 0xff;
				return true;
			}
		}
		return false;
	}
	switch (port - kSoundBase) {
	case 4:
		if (write)
			_mixerIndex = v;
		else
			v = _mixerIndex;
		return true;
	case 5:
		if (write) {
			if (_mixerIndex == 0) {
				debug(2, "mixer reset");
			} else if (_mixerIndex != 0x82) {
				_mixer[_mixerIndex] = v;
			}
		} else {
			v = _mixerIndex == 0x82 ? _irqStatus : _mixer[_mixerIndex];
		}
		return true;
	case 6:
		if (!write)
			return false;
		if (_dspReset == 1 && v == 0) {
			_transfer.active = false;
			_dspOut.clear();
			_dspIn.clear();
			_dspOut.push_back(0xaa);
			_irqStatus = 0;
			_speakerOn = false;
		}
		_dspReset = v;
		return true;
	case 10:
		if (write)
			return false;
		v = 0xff;
		if (!_dspOut.empty()) {
			v = _dspOut.front();
			_dspOut.pop_front();
		}
		return true;
	case 12:
		if (!write) {
			v = 0x7f;
			return true;
		}
		_dspIn.push_back(v);
		if ((int)_dspIn.size() > dspArguments(_dspIn[0])) {
			const Common::Array<byte> in = _dspIn;
			_dspIn.clear();
			dspCommand(in[0], in.data() + 1);
		}
		return true;
	case 14:
		if (write)
			return false;
		v = _dspOut.empty() ? 0x7f : 0xff;
		_irqStatus &= ~1;
		return true;
	case 15:
		if (write)
			return false;
		v = 0xff;
		_irqStatus &= ~2;
		return true;
	default:
		// The FM part is not used by the game; it looks whether it is there.
		debug(1, "Sound Blaster port %x %s", port, write ? "written" : "read");
		if (!write)
			v = 0xff;
		return true;
	}
}

void Pc::dspCommand(byte c, const byte *a) {
	debug(3, "DSP %02x", c);
	if (c >= 0xb0 && c < 0xd0) {
		const bool bits16 = c < 0xc0;
		startTransfer(bits16, (c & 4) != 0, (a[1] | (a[2] << 8)) + 1, (a[0] & 0x20) != 0, (a[0] & 0x10) != 0, (c & 8) != 0);
		return;
	}
	switch (c) {
	case 0x10: // One sample.
		break;
	case 0x14:
		startTransfer(false, false, (a[0] | (a[1] << 8)) + 1, false, false, false);
		break;
	case 0x1c:
	case 0x90:
		startTransfer(false, true, _blockSize + 1, (_mixer[0x0e] & 2) != 0, false, false);
		break;
	case 0x91:
		startTransfer(false, false, _blockSize + 1, (_mixer[0x0e] & 2) != 0, false, false);
		break;
	case 0x40:
		_dspRate = 1000000 / (256 - a[0]);
		break;
	case 0x41:
	case 0x42:
		_dspRate = (a[0] << 8) | a[1];
		break;
	case 0x48:
		_blockSize = a[0] | (a[1] << 8);
		break;
	case 0xd0:
	case 0xd5:
		advanceSound();
		queuePiece();
		_transfer.paused = true;
		break;
	case 0xd1:
		_speakerOn = true;
		break;
	case 0xd3:
		_speakerOn = false;
		break;
	case 0xd4:
	case 0xd6:
		if (_transfer.paused) {
			_transfer.paused = false;
			restartClock();
		}
		break;
	case 0xd8:
		_dspOut.push_back(_speakerOn ? 0xff : 0);
		break;
	case 0xd9:
	case 0xda:
		_transfer.stopAfter = true;
		break;
	case 0xe0:
		_dspOut.push_back(~a[0]);
		break;
	case 0xe1:
		_dspOut.push_back(4);
		_dspOut.push_back(5);
		break;
	case 0xe3: {
		static const char text[] = "COPYRIGHT (C) CREATIVE TECHNOLOGY LTD, 1992.";
		for (uint i = 0; i < sizeof(text); i++)
			_dspOut.push_back(text[i]);
		break;
	}
	case 0xe4:
		_dspTest = a[0];
		break;
	case 0xe8:
		_dspOut.push_back(_dspTest);
		break;
	case 0xf2:
		_irqStatus |= 1;
		raise(kSoundIrq);
		break;
	case 0xf3:
		_irqStatus |= 2;
		raise(kSoundIrq);
		break;
	default:
		error("Sound Blaster command %02x", c);
	}
}

void Pc::startTransfer(bool bits16, bool autoInit, uint32 samples, bool stereo, bool isSigned, bool input) {
	advanceSound();
	Transfer &t = _transfer;
	t.active = true;
	t.paused = t.stopAfter = false;
	t.autoInit = autoInit;
	t.bits16 = bits16;
	t.stereo = stereo;
	t.isSigned = isSigned;
	t.input = input;
	t.length = t.left = samples;
	t.rate = _dspRate * (stereo ? 2 : 1);
	t.channel = bits16 ? kDma16 : kDma8;
	debug(2, "sound: %d bits %d Hz %s %s block %d at %05x+%04x", bits16 ? 16 : 8, _dspRate, stereo ? "stereo" : "mono", autoInit ? "auto" : "single", samples, _dma[t.channel].base, _dma[t.channel].baseCount);
	restartClock();
}

void Pc::restartClock() {
	_transfer.start = micros();
	_transfer.done = 0;
}

/** About 10 ms. */
void Pc::queuePiece() {
	if (!_stream || _piece.empty())
		return;
	// The first sound, and that after a gap: with some time for what is late.
	if (_stream->numQueuedStreams() == 0) {
		const uint32 early = (_streamRate / 20) * (_streamStereo ? 4 : 2);
		_stream->queueBuffer((byte *)calloc(early, 1), early, DisposeAfterUse::YES, Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN | (_streamStereo ? Audio::FLAG_STEREO : 0));
	}
	// What can not be heard in time is left out.
	if (_stream->numQueuedStreams() < kMaxPieces) {
		byte *copy = (byte *)malloc(_piece.size());
		memcpy(copy, _piece.data(), _piece.size());
		_stream->queueBuffer(copy, _piece.size(), DisposeAfterUse::YES, _pieceFlags);
	}
	_piece.clear();
}

void Pc::stopStream() {
	_piece.clear();
	if (_stream)
		g_system->getMixer()->stopHandle(_handle);
	_stream = nullptr;
}

void Pc::advanceSound() {
	Transfer &t = _transfer;
	if (!t.active || t.paused)
		return;
	// Whole frames.
	const uint64 due = (micros() - t.start) * t.rate / 1000000 & ~(uint64)(t.stereo ? 1 : 0);
	Dma &d = _dma[t.channel];
	const int bytes = t.bits16 ? 2 : 1;
	while (t.active && t.done < due) {
		if (d.masked)
			return;
		// Up to the end of the block or of the memory of the channel.
		const uint32 n = (uint32)MIN<uint64>(MIN<uint64>(due - t.done, t.left), (uint64)d.baseCount + 1 - d.position);
		const uint32 from = t.bits16 ? (((uint32)(d.page & 0xfe) << 16) | ((uint32)d.base << 1)) + d.position * 2 : (((uint32)d.page << 16) | d.base) + d.position;
		const byte *p = _cpu.pointer(from, n * bytes);
		if (!t.input) {
			const uint32 rate = t.rate / (t.stereo ? 2 : 1);
			byte flags = t.stereo ? Audio::FLAG_STEREO : 0;
			if (t.bits16)
				flags |= Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN;
			if (!t.isSigned)
				flags |= Audio::FLAG_UNSIGNED;
			if (flags != _pieceFlags)
				queuePiece();
			if (_stream && (_streamRate != rate || _streamStereo != t.stereo)) {
				queuePiece();
				_stream->finish();
				_stream = nullptr;
			}
			if (!_stream) {
				_streamRate = rate;
				_streamStereo = t.stereo;
				_stream = Audio::makeQueuingAudioStream(rate, t.stereo);
				g_system->getMixer()->playStream(Audio::Mixer::kPlainSoundType, &_handle, _stream);
			}
			_pieceFlags = flags;
			_piece.push_back(Common::Array<byte>(p, n * bytes));
			if (_piece.size() >= rate / 100 * bytes * (t.stereo ? 2 : 1))
				queuePiece();
		}
		d.position += n;
		if (d.position > d.baseCount) {
			d.position = 0;
			if (!(d.mode & 0x10))
				d.masked = true;
		}
		t.done += n;
		t.left -= n;
		if (!t.left) {
			_blocks++;
			_irqStatus |= t.bits16 ? 2 : 1;
			raise(kSoundIrq);
			if (t.autoInit && !t.stopAfter)
				t.left = t.length;
			else {
				t.active = false;
				queuePiece();
			}
		}
	}
}

// MIDI.

void Pc::midiByte(byte b) {
	_midiBytes++;
	if (b >= 0xf8)
		return;
	if (_sysEx) {
		if (b < 0x80) {
			_midiData.push_back(b);
			return;
		}
		_sysEx = false;
		if (_midi && !_midiData.empty())
			_midi->sysEx(_midiData.data(), (uint16)_midiData.size());
		_midiData.clear();
		if (b == 0xf7)
			return;
	}
	if (b >= 0x80) {
		_midiStatus = b;
		_midiData.clear();
		_sysEx = b == 0xf0;
		return;
	}
	if (_midiStatus < 0x80 || _midiStatus >= 0xf0)
		return;
	_midiData.push_back(b);
	const uint need = _midiStatus >= 0xc0 && _midiStatus < 0xe0 ? 1 : 2;
	if (_midiData.size() < need)
		return;
	debug(3, "midi %u %02x %02x %02x", now(), _midiStatus, _midiData[0], need == 2 ? _midiData[1] : 0);
	if (_midi)
		_midi->send(_midiStatus | (_midiData[0] << 8) | (need == 2 ? _midiData[1] << 16 : 0));
	_midiData.clear();
}

} // End of namespace Host
} // End of namespace TexMurphy
