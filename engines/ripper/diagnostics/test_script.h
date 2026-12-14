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

#ifndef RIPPER_DIAGNOSTICS_TEST_SCRIPT_H
#define RIPPER_DIAGNOSTICS_TEST_SCRIPT_H

#include "common/array.h"
#include "common/file.h"
#include "common/hashmap.h"
#include "common/hash-str.h"
#include "common/str.h"

namespace Ripper {

class RipperEngine;

// Drives the engine from a text file named by the "ripper_test" setting.
// Serviced from the input poll, so it also runs inside blocking media loops.
class TestScript {
public:
	explicit TestScript(RipperEngine *engine);

	bool load();
	void readLines(Common::File &file);
	void service();

private:
	void roam(uint32 now);
	void play(uint32 now);
	bool playMenus(uint32 now);
	void playChoose(uint32 now);
	void pushKey(int code, int ascii, int flags = 0) const;
	void pushClick(int x, int y) const;
	uint flagCount() const;
	bool execute(const Common::Array<Common::String> &args);
	void saveShot(const Common::String &path) const;
	void pushMouse(int type, int x, int y) const;
	void report(const Common::String &text) const;

	RipperEngine *_engine;
	Common::Array<Common::String> _lines;
	uint _line;
	uint32 _waitUntil;
	uint32 _idleDeadline;
	uint32 _roamUntil;
	uint32 _roamNext;
	uint32 _roamStuckSince;
	uint _roamStep;
	Common::HashMap<Common::String, uint> _roamVisits;
	bool _playerOnly = false;
	bool _follow = false;
	uint32 _playUntil = 0;
	uint32 _playNext = 0;
	uint32 _playStatus = 0;
	uint32 _playModalSince = 0;
	uint32 _playIdleSince = 0;
	uint _playStep = 0;
	uint _playTyped = 0;
	uint _playMenuSteps = 0;
	bool _playMapSeen = false;
	uint _playBarren = 0;
	uint _playProgress = 0;
	uint _playTravels = 0;
	uint _playPasses = 0;
	uint _playScene = 0;
	Common::String _playPlace;
	Common::String _playLastKey;
	Common::HashMap<Common::String, uint> _playEpochs;
	Common::HashMap<Common::String, Common::Array<Common::String> > _playEdges;
	Common::HashMap<Common::String, Common::Array<Common::String> > _playOptions;
	uint _playEpoch = 1;
	uint _playForced = 0;
	uint _playChapter = 0;
	Common::String _playShots;
	Common::String _playTravelTarget;
	Common::HashMap<Common::String, uint> _playVisits;
	bool _waitingIdle;
	Common::String _marked;
	bool _skipWait = false;
	uint32 _aimUntil = 0;
	bool _aimLeft = false, _aimRight = false, _aimEngaged = false;
	void aim();
	void setButtons(bool left, bool right);
	bool _active;
	bool _servicing;
};

} // End of namespace Ripper

#endif // RIPPER_DIAGNOSTICS_TEST_SCRIPT_H
