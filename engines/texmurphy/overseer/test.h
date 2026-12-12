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

#ifndef TEXMURPHY_OVERSEER_TEST_H
#define TEXMURPHY_OVERSEER_TEST_H

#include "common/array.h"
#include "common/file.h"
#include "common/str.h"

namespace TexMurphy {

namespace Host {
class Windows;
}

/**
 * Runs the commands in the file tex_test instead of a player, with the output in the folder
 * tex_test_out. They are those of the tool that runs the original program.
 *   wait MS, move X Y, click X Y, rclick X Y, down B, up B, key VK, hold VK MS
 *   shot NAME, dump NAME ADDRESS SIZE, peek ADDRESS, poke ADDRESS VALUE [SIZE]
 *   speed N (times real time), movies MS (they end after that time)
 *   remote: from here on the commands come from the standard input, and these are possible:
 *     ask FUNCTION THIS [ARGUMENTS]: as call, but does not wait until it has ended
 *     read ADDRESS SIZE, status, puzzles RESULT (the result of each puzzle when it is closed)
 *   until ADDRESS VALUE [MS], call FUNCTION THIS [ARGUMENTS], quit
 * With tex_test_player poke, call, ask, speed, movies and puzzles are refused.
 * Numbers of addresses, keys and values are hexadecimal; [A]+B is through a pointer.
 */
class OverseerTest {
public:
	explicit OverseerTest(Host::Windows &windows);

	void service();
	void idle();

private:
	enum {
		kClickDown = 1,
		kClickUp,
		kKeyUp,
		kUntil,
		kCall,
		kRemoteCall
	};

	Host::Windows &_w;
	Common::Array<Common::String> _lines;
	uint _line;
	uint32 _wake, _end;
	int _step, _arg, _calls, _ended;
	bool _remote, _ready, _player;
	struct Call {
		uint32 function, self;
		Common::Array<uint32> args;
	};
	Common::Array<Call> _queue;
	uint32 _address, _value, _self;
	Common::Array<uint32> _args;
	Common::String _out;
	Common::DumpFile _log;

	void log(const Common::String &text);
	void execute(const Common::String &line);
	bool address(const Common::String &text, uint32 &a, uint32 size);
	void button(int b, bool down);
	void key(int vk, bool down);
	void mouse(uint32 message);
	void shot(const Common::String &name);
};

} // End of namespace TexMurphy

#endif
