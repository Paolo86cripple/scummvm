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

#ifndef TEXMURPHY_MUSIC_H
#define TEXMURPHY_MUSIC_H

#include "audio/midiplayer.h"

#include "common/array.h"

namespace TexMurphy {

/** Plays the HMP songs of MUSIC.AP. */
class Music : public Audio::MidiPlayer {
public:
	Music();

	void load(const Common::Array<byte> &song);
	bool isLoaded() const { return !_song.empty(); }
	const Common::Array<byte> &song() const { return _song; }
	void play(bool loop);
	void unload();
	/** The volume that the settings of the game have, in percent. */
	void setGameVolume(uint percent);

private:
	Common::Array<byte> _song;
};

} // End of namespace TexMurphy

#endif
