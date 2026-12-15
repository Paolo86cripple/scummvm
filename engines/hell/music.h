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


#ifndef HELL_MUSIC_H
#define HELL_MUSIC_H

#include "common/array.h"
#include "common/mutex.h"

class MidiDriver;

namespace Common {
class SeekableReadStream;
}

namespace Hell {

/**
 * Player for the MIDI files. Controller 21 starts a loop and controller 31 ends
 * it, in each track on its own. A loop plays until the script says to continue.
 */
class Music {
public:
	Music();
	~Music();

	/** The prefix of the songs for the music device ("sc" or "ro"). */
	const char *prefix() const { return _mt32 ? "ro" : "sc"; }

	void play(Common::SeekableReadStream *stream);
	void stop();
	void pause(bool paused);
	/** Leave the loops that play now. */
	void continueSong();
	bool isPlaying() const;

private:
	struct Track {
		uint32 pos, end, nextTick;
		byte status;
		bool done, looping, leave;
		uint32 loopPos, loopTick;
		byte loopStatus;
	};

	static void onTimer(void *data);
	void service();
	void stopLocked();
	uint32 readVar(Track &track);
	void readDelta(Track &track);
	bool playEvent(Track &track);

	mutable Common::Mutex _mutex;
	MidiDriver *_driver;
	bool _mt32, _paused;
	Common::Array<byte> _data;
	Common::Array<Track> _tracks;
	uint32 _division, _tempo, _tick, _fraction;
};

} // End of namespace Hell

#endif
