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


#ifndef HELL_CUTSCENE_H
#define HELL_CUTSCENE_H

#include "audio/mixer.h"
#include "common/str.h"

#include "hell/flic.h"
#include "hell/library.h"

namespace Hell {

class HellEngine;

/**
 * Runs the text scripts in SCRIPT.ML, as HELL2.DAT does. Commands run in order
 * while one animation plays. "@N" before an argument waits for frame N.
 */
class Cutscene {
public:
	explicit Cutscene(HellEngine *engine);
	~Cutscene();

	bool play(const Common::String &name);
	const Library &scripts() const { return _scripts; }

private:
	enum {
		kChannels = 8,
		kSlots = 30
	};

	/** The next word, or an empty string at the end of the script. */
	Common::String nextWord();
	/** The same, after any "@N". */
	Common::String nextArgument();
	bool endOfLine();
	int number(const Common::String &word);

	/** Draw one frame after its delay. Returns false at the end. */
	bool step();
	void waitForFrame(uint frame);
	void finishFlic();
	void startFlic();
	void wait();
	void waitForSound();
	void clear();
	void music();
	void sound();
	void playSound(const Common::String &name, int loops);
	void stopSounds();
	void badWord(const Common::String &word);

	HellEngine *_engine;
	Library _scripts, _flics, _sounds, _songs;
	Common::String _name, _flicName, _text;
	uint _pos, _line;
	Flic _flic;
	uint _frame, _rate;
	uint32 _lastTick;
	byte _palette[256 * 3];
	Common::String _slots[kSlots];
	Audio::SoundHandle _handles[kChannels];
};

} // End of namespace Hell

#endif
