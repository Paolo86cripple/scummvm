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


#include "audio/mididrv.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "hell/music.h"

namespace Hell {

enum {
	kControllerLoopStart = 21,
	kControllerLoopEnd = 31
};

Music::Music() : _driver(nullptr), _mt32(false), _paused(false), _division(192), _tempo(500000), _tick(0), _fraction(0) {
	const MidiDriver::DeviceHandle device = MidiDriver::detectDevice(MDT_MIDI | MDT_ADLIB | MDT_PREFER_GM);
	_mt32 = MidiDriver::getMusicType(device) == MT_MT32;
	_driver = MidiDriver::createMidi(device);
	if (!_driver || _driver->open()) {
		warning("Music: no MIDI device");
		delete _driver;
		_driver = nullptr;
		return;
	}
	if (_mt32)
		_driver->sendMT32Reset();
	else
		_driver->sendGMReset();
	_driver->setTimerCallback(this, &onTimer);
}

Music::~Music() {
	stop();
	if (_driver) {
		_driver->setTimerCallback(nullptr, nullptr);
		_driver->close();
		delete _driver;
	}
}

void Music::stopLocked() {
	if (_driver && !_tracks.empty()) {
		for (int channel = 0; channel < 16; channel++) {
			_driver->send(0xB0 | channel, 64, 0);
			_driver->send(0xB0 | channel, 123, 0);
		}
	}
	_tracks.clear();
}

void Music::stop() {
	Common::StackLock lock(_mutex);
	stopLocked();
}

void Music::pause(bool paused) {
	Common::StackLock lock(_mutex);
	_paused = paused;
	if (paused && _driver)
		for (int channel = 0; channel < 16; channel++)
			_driver->send(0xB0 | channel, 123, 0);
}

void Music::continueSong() {
	Common::StackLock lock(_mutex);
	for (Track &track : _tracks)
		if (track.looping)
			track.leave = true;
}

bool Music::isPlaying() const {
	Common::StackLock lock(_mutex);
	if (!_driver)
		return false;
	for (const Track &track : _tracks)
		if (!track.done)
			return true;
	return false;
}

void Music::play(Common::SeekableReadStream *stream) {
	Common::StackLock lock(_mutex);
	stopLocked();
	_paused = false;
	_data.resize(stream->size());
	stream->read(_data.data(), _data.size());

	if (_data.size() < 14 || READ_BE_UINT32(&_data[0]) != MKTAG('M', 'T', 'h', 'd'))
		return;
	_division = MAX<uint32>(READ_BE_UINT16(&_data[12]), 1);
	_tempo = 500000;
	_tick = _fraction = 0;

	for (uint32 pos = 14; pos + 8 <= _data.size();) {
		const uint32 size = READ_BE_UINT32(&_data[pos + 4]);
		if (size > _data.size() - pos - 8)
			break;
		if (READ_BE_UINT32(&_data[pos]) == MKTAG('M', 'T', 'r', 'k')) {
			Track track = Track();
			track.pos = pos + 8;
			track.end = track.pos + size;
			readDelta(track);
			_tracks.push_back(track);
		}
		pos += 8 + size;
	}
}

uint32 Music::readVar(Track &track) {
	uint32 value = 0;
	while (track.pos < track.end) {
		const byte b = _data[track.pos++];
		value = value << 7 | (b & 0x7F);
		if (!(b & 0x80))
			break;
	}
	return value;
}

void Music::readDelta(Track &track) {
	if (track.pos >= track.end)
		track.done = true;
	else
		track.nextTick += readVar(track);
}

bool Music::playEvent(Track &track) {
	if (track.pos >= track.end)
		return false;
	if (_data[track.pos] & 0x80)
		track.status = _data[track.pos++];
	const byte status = track.status;

	if (status == 0xFF) {
		if (track.pos >= track.end)
			return false;
		const byte type = _data[track.pos++];
		const uint32 size = readVar(track);
		if (size > track.end - track.pos || type == 0x2F)
			return false;
		if (type == 0x51 && size == 3)
			_tempo = MAX<uint32>(_data[track.pos] << 16 | _data[track.pos + 1] << 8 | _data[track.pos + 2], 1);
		track.pos += size;
	} else if (status == 0xF0 || status == 0xF7) {
		const uint32 size = readVar(track);
		if (size > track.end - track.pos)
			return false;
		if (status == 0xF0 && size && _data[track.pos + size - 1] == 0xF7)
			_driver->sysEx(&_data[track.pos], size - 1);
		track.pos += size;
	} else {
		const uint size = (status >> 4) == 0xC || (status >> 4) == 0xD ? 1 : 2;
		if (status < 0x80 || size > track.end - track.pos)
			return false;
		const byte a = _data[track.pos], b = size == 2 ? _data[track.pos + 1] : 0;
		track.pos += size;
		if ((status >> 4) == 0xB && a == kControllerLoopStart) {
			track.looping = true;
			track.leave = false;
			track.loopPos = track.pos;
			track.loopTick = track.nextTick;
			track.loopStatus = status;
		} else if ((status >> 4) == 0xB && a == kControllerLoopEnd) {
			if (track.looping && !track.leave && track.nextTick > track.loopTick) {
				track.pos = track.loopPos;
				track.status = track.loopStatus;
				track.loopTick = track.nextTick;
			} else {
				track.looping = track.leave = false;
			}
		} else {
			_driver->send(status, a, b);
		}
	}
	readDelta(track);
	return true;
}

void Music::service() {
	Common::StackLock lock(_mutex);
	if (_paused || _tracks.empty())
		return;

	// A MIDI tick is _tempo / _division microseconds.
	_fraction += _driver->getBaseTempo() * _division;
	while (_fraction >= _tempo) {
		_fraction -= _tempo;
		_tick++;
		for (Track &track : _tracks)
			while (!track.done && track.nextTick <= _tick)
				if (!playEvent(track))
					track.done = true;
	}
}

void Music::onTimer(void *data) {
	((Music *)data)->service();
}

} // End of namespace Hell
