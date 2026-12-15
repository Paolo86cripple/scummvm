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

#ifndef JMP3_CONSOLE_H
#define JMP3_CONSOLE_H

#include "gui/debugger.h"

namespace JMP3 {

class JMP3Engine;

class Console : public GUI::Debugger {
public:
	Console(JMP3Engine *vm);

private:
	bool cmdGoto(int argc, const char **argv);
	bool cmdLook(int argc, const char **argv);
	bool cmdWhere(int argc, const char **argv);
	bool cmdWalks(int argc, const char **argv);
	bool cmdRooms(int argc, const char **argv);
	bool cmdHotspots(int argc, const char **argv);
	bool cmdFlag(int argc, const char **argv);
	bool cmdDisguise(int argc, const char **argv);
	bool cmdTalk(int argc, const char **argv);
	bool cmdGive(int argc, const char **argv);
	bool cmdItems(int argc, const char **argv);

	JMP3Engine *_vm;
};

} // End of namespace JMP3

#endif
