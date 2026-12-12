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

#include "blackdahlia/blackdahlia.h"
#include "blackdahlia/console.h"

namespace BlackDahlia {

Console::Console(BlackDahliaEngine *vm) : GUI::Debugger(), _vm(vm) {
	registerCmd("flag", WRAP_METHOD(Console, cmdFlag));
	registerCmd("item", WRAP_METHOD(Console, cmdItem));
	registerCmd("goto", WRAP_METHOD(Console, cmdGoto));
	registerCmd("scene", WRAP_METHOD(Console, cmdScene));
	registerCmd("played", WRAP_METHOD(Console, cmdPlayed));
	registerCmd("puzzle", WRAP_METHOD(Console, cmdPuzzle));
}

bool Console::cmdFlag(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: flag <num> [value]\n");
		return true;
	}
	int n = atoi(argv[1]);
	if (argc > 2)
		_vm->_flags[n] = atoi(argv[2]);
	debugPrintf("flag %d = %d\n", n, _vm->flag(n));
	return true;
}

bool Console::cmdItem(int argc, const char **argv) {
	if (argc < 2) {
		for (int i = 0; i < 60; i++)
			if (_vm->hasItem(i))
				debugPrintf("%d: %s\n", i, _vm->gameText(199 + i).c_str());
		return true;
	}
	int n = atoi(argv[1]);
	_vm->_flags[100 + n] = (argc > 2) ? atoi(argv[2]) : 1;
	debugPrintf("item %d (%s) = %d\n", n, _vm->gameText(199 + n).c_str(), _vm->flag(100 + n));
	return true;
}

bool Console::cmdPuzzle(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: puzzle <num> [arg1] [arg2]  (runs a hard-coded puzzle; result shows in the flag)\n");
		return true;
	}
	_vm->_pendingPuzzle = atoi(argv[1]);
	_vm->_pendingPuzzleArg1 = (argc > 2) ? atoi(argv[2]) : 0;
	_vm->_pendingPuzzleArg2 = (argc > 3) ? atoi(argv[3]) : 0;
	return false;
}

bool Console::cmdGoto(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: goto <script> [scene]\n");
		return true;
	}
	_vm->_pendingScript = argv[1];
	_vm->_pendingScene = (argc > 2) ? argv[2] : "";
	_vm->_restoring = true;
	return false;
}

bool Console::cmdScene(int argc, const char **argv) {
	debugPrintf("Script %s, scene '%s' type %d file '%s'\n", _vm->_scriptFile.c_str(), _vm->_scene.name.c_str(), _vm->_scene.type, _vm->_scene.file.c_str());
	for (uint i = 0; i < _vm->_scene.elems.size(); i++) {
		const Element &e = _vm->_scene.elems[i];
		debugPrintf("%2d op%-2d %-20s %s rect %d,%d,%d,%d cursor %d%s\n", i, e.op, e.name.c_str(), e.enabled ? "on " : "off",
			e.rect.left, e.rect.top, e.rect.right, e.rect.bottom, e.cursor, e.item >= 0 ? Common::String::format(" item %d", e.item).c_str() : "");
	}
	return true;
}

bool Console::cmdPlayed(int argc, const char **argv) {
	if (argc > 1) {
		_vm->markPlayed(argv[1]);
		return true;
	}
	for (auto &p : _vm->_played)
		debugPrintf("%s ", p._key.c_str());
	debugPrintf("\n");
	return true;
}

} // End of namespace BlackDahlia
