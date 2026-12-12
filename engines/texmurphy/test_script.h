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

#ifndef TEXMURPHY_TEST_SCRIPT_H
#define TEXMURPHY_TEST_SCRIPT_H

#include "common/array.h"
#include "common/file.h"
#include "common/str.h"

namespace TexMurphy {

class APArchive;
class TexMurphyEngine;

/**
 * Runs a list of commands instead of a player, when the config key tex_test
 * names a script file. Output goes to the folder in tex_test_out.
 *   wait N          wait N game frames (60 a second)
 *   waitmovie N     wait until movie frame N (from 0) is on the screen
 *   waitmovieend    wait until no movie plays
 *   click X Y, rclick X Y, move X Y
 *   key CODE [ASCII]
 *   screenshot NAME
 *   state           write the engine state to the log
 *   framelog on|off log an MD5 of the pixels and palette of each movie frame
 *   apcheck         log an MD5 of every packed block in the .AP and .LZ files
 *   fast 0|1|2      1: no waiting for the clock; 2: and no movies
 *   timing NAME     write the frame of each button, each icon and the cursor when they change; "timing end" ends it
 *   remote          from here on commands come from the standard input, one for each line
 *   act, choose, examine, combine, travel, restore, status: see autoplay.cpp
 *   quit
 * The engine also quits after the last command.
 *
 * With the config key tex_ctl, commands come from that file instead: the engine reads the lines
 * added to it while it runs, and writes what each one logs to "<tex_ctl>.<line number>.out",
 * then "done". It does not quit at the end of the file. With tex_ctl_player=true only what a
 * player does is accepted (wait, waitmovie, waitmovieend, waitshown, move, click, rclick, key,
 * keydown, keyup, button, mousedelta) and what reads the screen (screenshot, state, see, labels).
 *   see             what the screen shows: mode, text, choices, lists, inventory, buttons
 *   labels [STEP]   the objects of the room under the pointer at a grid of points
 */
class TestScript {
public:
	explicit TestScript(TexMurphyEngine *engine);

	bool load();
	bool isActive() const { return _active; }
	/** No waiting for the clock. */
	bool isFast() const { return _active && _fast > 0; }
	bool skipsMovies() const { return _active && _fast > 1; }

	/** Call once for each game frame. */
	void service();

	/** Call after each movie frame is on the screen. */
	void onMovieFrame(int frame);
	void onMovieEnd();

	/** Call after any other picture is on the screen. */
	void onFrame(const Common::String &name);
	void onMenuOpen();

	void log(const Common::String &text);

private:
	enum Wait {
		kWaitNone,
		kWaitFrames,
		kWaitMovieFrame,
		kWaitMovieEnd,
		kWaitShown,
		kWaitRequest
	};

	void run();
	bool execute(const Common::Array<Common::String> &args);
	void pushMouse(int type, int x, int y) const;
	void checkArchives();
	void checkMovies(const Common::String &file, int element);
	void checkArchive(const Common::String &name, const APArchive &archive, int depth);
	void logBlock(const Common::String &name, Common::SeekableReadStream *stream);
	void screenshot(const Common::String &name);
	void logTiming();
	bool pollControl();
	void endReply();
	bool isPlayerCommand(const Common::String &cmd) const;

	TexMurphyEngine *_engine;
	Common::Array<Common::String> _lines;
	uint _line;
	Wait _wait;
	int _waitArg;
	Common::String _waitName;
	bool _active, _frameLog, _remote;
	int _fast;
	bool _timing;
	uint _timingTick;
	Common::String _timingName, _timingState;
	Common::String _outDir;
	Common::DumpFile _log;
	bool _control, _player;
	Common::String _controlPath, _reply;
	uint _controlLines;      ///< Lines of the control file taken so far
	int _replyLine;          ///< The line of the control file that runs, or -1
	uint32 _lastPoll;
	Common::Array<uint> _lineNumbers;
};

} // End of namespace TexMurphy

#endif
