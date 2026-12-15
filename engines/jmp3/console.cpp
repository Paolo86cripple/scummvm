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

#include "jmp3/console.h"
#include "jmp3/jmp3.h"

namespace JMP3 {

Console::Console(JMP3Engine *vm) : GUI::Debugger(), _vm(vm) {
	registerCmd("goto", WRAP_METHOD(Console, cmdGoto));
	registerCmd("look", WRAP_METHOD(Console, cmdLook));
	registerCmd("where", WRAP_METHOD(Console, cmdWhere));
	registerCmd("walks", WRAP_METHOD(Console, cmdWalks));
	registerCmd("rooms", WRAP_METHOD(Console, cmdRooms));
	registerCmd("hotspots", WRAP_METHOD(Console, cmdHotspots));
	registerCmd("flag", WRAP_METHOD(Console, cmdFlag));
	registerCmd("disguise", WRAP_METHOD(Console, cmdDisguise));
	registerCmd("talk", WRAP_METHOD(Console, cmdTalk));
	registerCmd("give", WRAP_METHOD(Console, cmdGive));
	registerCmd("items", WRAP_METHOD(Console, cmdItems));
}

bool Console::cmdGive(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: give <item> (puts it in the left bowl)\n");
		return true;
	}
	_vm->addItem(atoi(argv[1]));
	_vm->markDirty();
	return cmdItems(1, argv);
}

bool Console::cmdItems(int argc, const char **argv) {
	debugPrintf("selected %d\n", _vm->selectedItem());
	return true;
}

bool Console::cmdFlag(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: flag <index> [value]\n");
		return true;
	}
	if (argc > 2)
		_vm->flag(atoi(argv[1])) = (int8)atoi(argv[2]);
	_vm->markDirty();
	debugPrintf("flag %d = %d\n", atoi(argv[1]), _vm->flag(atoi(argv[1])));
	return true;
}

bool Console::cmdDisguise(int argc, const char **argv) {
	// Flag 0x2d is the character Gage appears as; 0 is Gage himself.
	if (argc > 1)
		_vm->flag(0x2d) = (int8)atoi(argv[1]);
	_vm->markDirty();
	debugPrintf("disguise %d\n", _vm->flag(0x2d));
	return true;
}

bool Console::cmdTalk(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: talk <conversation id> (runs after the console closes)\n");
		return true;
	}
	_vm->requestTalk(atoi(argv[1]));
	return false;
}

bool Console::cmdGoto(int argc, const char **argv) {
	if (argc < 3) {
		debugPrintf("Usage: goto <room code> <node> [yaw] [pitch]\n");
		return true;
	}
	float yaw = argc > 3 ? atof(argv[3]) : _vm->yaw();
	float pitch = argc > 4 ? atof(argv[4]) : 0;
	if (!_vm->gotoNode(argv[1], atoi(argv[2]), yaw, pitch))
		debugPrintf("No such room or node\n");
	return true;
}

bool Console::cmdLook(int argc, const char **argv) {
	if (argc < 2) {
		debugPrintf("Usage: look <yaw> [pitch]\n");
		return true;
	}
	_vm->look(atof(argv[1]), argc > 2 ? atof(argv[2]) : _vm->pitch());
	return true;
}

bool Console::cmdWhere(int argc, const char **argv) {
	debugPrintf("room %s node %d yaw %.1f pitch %.1f\n", _vm->roomCode().c_str(), _vm->node(), _vm->yaw(), _vm->pitch());
	return true;
}

bool Console::cmdWalks(int argc, const char **argv) {
	const Room *r = _vm->currentRoom();
	if (!r)
		return true;
	for (const Walk &w : r->walks) {
		if (argc > 1 || w.fromNode == _vm->node())
			debugPrintf("%4d: %d (%.1f,%.1f) -> %d (%.1f,%.1f) frames %d-%d%s\n", w.id, w.fromNode, w.fromYaw, w.fromPitch,
			            w.toNode, w.toYaw, w.toPitch, w.startFrame, w.endFrame, w.isAnim() ? " anim" : "");
	}
	return true;
}

bool Console::cmdRooms(int argc, const char **argv) {
	for (const World &w : _vm->exeData().worlds()) {
		debugPrintf("world %d:", w.id);
		for (const Room &r : w.rooms)
			debugPrintf(" %s(%d walks)", r.code.c_str(), r.walks.size());
		debugPrintf("\n");
	}
	return true;
}

bool Console::cmdHotspots(int argc, const char **argv) {
	_vm->listHotspots();
	debugPrintf("Hotspots written to the log\n");
	return true;
}

} // End of namespace JMP3
