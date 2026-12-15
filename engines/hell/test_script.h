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


#ifndef HELL_TEST_SCRIPT_H
#define HELL_TEST_SCRIPT_H

#include "common/array.h"
#include "common/file.h"
#include "common/str.h"

namespace Hell {

class Cutscene;
class HellEngine;

/**
 * Runs a list of commands instead of a player, when the config key hell_test
 * names a script file. Output goes to the folder in hell_test_out.
 *   fast on|off        waits take no time
 *   framelog on|off    log an MD5 of the pixels and palette of each frame
 *   shot FLIC FRAME    take a screenshot when that frame is on the screen
 *   play NAME          run a cutscene script
 *   playall            run all of them
 *   quit               end
 * hell_test_player=true refuses play, playall and fast; hell_test_follow=true keeps
 * the game running in real time at the end of the script and runs lines added later.
 */
class TestScript {
public:
	explicit TestScript(HellEngine *engine);

	void run(Cutscene &cutscene);
	void onFrame(const Common::String &script, const Common::String &flic, uint frame);
	void log(const Common::String &text);

private:
	struct Shot {
		Common::String flic;
		uint frame;
	};

	void play(Cutscene &cutscene, const Common::String &name);
	bool machineCommand(const Common::Array<Common::String> &args);
	bool readLines(Common::Array<Common::String> &lines) const;
	void idle(uint32 &last, uint32 &shown);
	void screenshot(const Common::String &name);

	HellEngine *_engine;
	Common::Array<Shot> _shots;
	bool _frameLog;
	bool _hold; // test aid: the game does not run between commands (like pausing)
	Common::String _outDir;
	Common::DumpFile _log;
};

} // End of namespace Hell

#endif
