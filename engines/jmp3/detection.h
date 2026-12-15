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

#ifndef JMP3_DETECTION_H
#define JMP3_DETECTION_H

namespace JMP3 {

enum {
	kDebugGeneral = 1,
	kDebugNav,
	kDebugVideo
};

// The choices of the original's preferences (j3prefs.fil)
#define GAMEOPTION_FLYBYS        GUIO_GAMEOPTIONS1
#define GAMEOPTION_CHIME         GUIO_GAMEOPTIONS2
#define GAMEOPTION_TURBO_LOCK    GUIO_GAMEOPTIONS3
#define GAMEOPTION_ARTHUR_AUTO   GUIO_GAMEOPTIONS4
#define GAMEOPTION_ARTHUR_SILENT GUIO_GAMEOPTIONS5

} // End of namespace JMP3

#endif
