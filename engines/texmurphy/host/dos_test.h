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

#ifndef TEXMURPHY_HOST_DOS_TEST_H
#define TEXMURPHY_HOST_DOS_TEST_H

#include "common/array.h"
#include "common/file.h"
#include "common/str.h"

namespace TexMurphy {

namespace Host {
class Dos;
}

/**
 * Runs the commands in the file tex_test instead of a player, with the output in the folder
 * tex_test_out.
 *   wait MS, move DX DY, mouse X Y, at X Y (the cursor of the program), click [MS], rclick [MS], down B, up B, key VK, hold VK MS
 *   shot NAME, dump NAME ADDRESS SIZE, peek ADDRESS, poke ADDRESS VALUE [SIZE]
 *   until ADDRESS VALUE [MS], speed N, stats, quit
 *   check 1 (compare the replaced functions with the program's own)
 *   frames 1 (the checksum of each picture of the movies)
 *   call FUNCTION EAX EDX EBX ECX, ask ...: call a function of the program when it waits for input
 *   status: how many calls, movie pictures and answers there were
 *   do COMMAND: directly after the last ask
 *   answer FUNCTION VALUE ADDRESS: the function does nothing but put the byte VALUE at ADDRESS; with ffffffff it runs
 *   remote: from here on the commands come from the standard input; read ADDRESS SIZE
 * Numbers of addresses, keys and values are hexadecimal. The addresses are those of the program
 * in its file; those with an l before them are in the whole memory. [A]+B is through a pointer.
 */
class DosTest {
public:
	/** The program has the place of its cursor at this address. */
	DosTest(Host::Dos &dos, uint32 cursor);

	void service();
	/** A picture of a movie is complete. */
	void movieFrame();
	/** The program waits for input. */
	void loopTurn();
	bool asked() const { return !_asks.empty(); }
	void arm() { _armed = true; }
	/** The program waits for input. */
	void waits(bool room) { _waits++; _turns += room ? 1 : 0; }
	/** A function that has an answer is called. */
	void answer(uint32 function);

private:
	enum {
		kButtonUp = 1,
		kKeyUp,
		kUntil
	};

	struct Answer {
		uint32 function, value, address;
	};

	Host::Dos &_d;
	Common::Array<Common::String> _asks;
	Common::Array<Answer> _answers;
	uint _asked, _done, _turns, _waits, _movieFrames, _answered, _lastAnswer;
	bool _hooked;
	uint32 _cursor;
	Common::Array<Common::String> _lines;
	uint _line;
	uint32 _wake, _end;
	int _step, _arg;
	bool _calling, _turn, _armed, _remote, _frames;
	uint32 _address, _value;
	Common::String _out;
	Common::DumpFile _log;

	void log(const Common::String &text);
	void hook();
	uint32 callNow(const Common::Array<Common::String> &s);
	void execute(const Common::String &line);
	bool address(const Common::String &text, uint32 &a, uint32 size);
	void shot(const Common::String &name);
};

} // End of namespace TexMurphy

#endif
