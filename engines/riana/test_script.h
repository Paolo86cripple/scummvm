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

#ifndef RIANA_TEST_SCRIPT_H
#define RIANA_TEST_SCRIPT_H

#include "common/array.h"
#include "common/file.h"
#include "common/str.h"

namespace Riana {

class Prop;
class RianaEngine;

/**
 * Plays the game from a list of commands, when the config key riana_test names
 * a script file. Output goes to the folder in riana_test_out.
 *   fast on|off         time runs as fast as the computer can
 *   trace on|off        log all messages
 *   wait TICKS
 *   settle [TICKS]      wait until no movie plays and no message waits
 *   scene NAME [TICKS]  wait until this scene is there
 *   click X Y
 *   move X Y
 *   clickid ID          click a solid point of the prop with this id
 *   clicknum N          the same for the prop with this number
 *   space               skip movies
 *   goto NAME           change the scene
 *   post MSG ID [ARG]   send a message to a prop
 *   shot NAME           screenshot
 *   state               log the props and what they wait for
 *   expect NAME         fail when the scene is another
 *   slot N              the slot for the dialogs of the game
 *   save N, load N
 *   echo TEXT
 *
 * With riana_test_player set, fast, goto, post, save and load are refused, so
 * a run uses only player input (clicks, the Space key) and the game's own
 * save and load buttons.
 */
class TestScript {
public:
	explicit TestScript(RianaEngine *vm);

	bool load();
	/** Once a frame. Returns false at the end. */
	bool step();
	void log(const Common::String &text);

private:
	/** Returns false to come back to this line in the next frame. */
	bool command(const Common::StringArray &args, const Common::String &line);
	void fail(const Common::String &text);
	bool clickProp(Prop *p);
	void state();
	void screenshot(const Common::String &name);

	RianaEngine *_vm;
	Common::StringArray _lines;
	uint _line;
	uint32 _started;
	bool _waiting, _release, _playerOnly;
	Common::String _outDir;
	Common::DumpFile _log;
};

} // End of namespace Riana

#endif
