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

#include "texmurphy/music.h"

#include "audio/mididrv.h"
#include "audio/midiparser_hmp.h"

#include "common/config-manager.h"

namespace TexMurphy {

Music::Music() {
	createDriver();
	if (_driver->open()) {
		delete _driver;
		_driver = nullptr;
		return;
	}
	if (_nativeMT32)
		_driver->sendMT32Reset();
	else
		_driver->sendGMReset();
	_driver->setTimerCallback(this, &timerCallback);
	setGameVolume(100);
}

void Music::load(const Common::Array<byte> &song) {
	unload();
	_song = song;
}

void Music::play(bool loop) {
	stop();
	if (_song.empty() || !_driver)
		return;
	Common::StackLock lock(_mutex);
	MidiParser *parser = new MidiParser_HMP();
	if (!parser->loadMusic(_song.data(), _song.size())) {
		delete parser;
		return;
	}
	parser->setTrack(0);
	parser->setMidiDriver(this);
	parser->setTimerRate(_driver->getBaseTempo());
	parser->property(MidiParser::mpAutoLoop, loop);
	parser->property(MidiParser::mpSendSustainOffOnNotesOff, 1);
	_parser = parser;
	_isLooping = loop;
	_isPlaying = true;
}

void Music::setGameVolume(uint percent) {
	setVolume(ConfMan.getBool("mute") ? 0 : ConfMan.getInt("music_volume") * percent / 100);
}

void Music::unload() {
	stop();
	_song.clear();
}

} // End of namespace TexMurphy
