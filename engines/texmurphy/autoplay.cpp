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

#include "texmurphy/exe_data.h"
#include "texmurphy/game.h"
#include "texmurphy/interface.h"
#include "texmurphy/room.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

namespace TexMurphy {

// Commands of the test scripts that play the game without the mouse. Each one goes through the function that the mouse
// and the keys use.

enum {
	kNoItem = 0xff,
	kTravelTargets = 0x9e02a
};

uint16 UAKMGame::labelActions(uint16 label) {
	if (!_room || !_room->hasObject(label) || !jumpTo(label))
		return 0;
	_actionBits = 0;
	_endCheck = true;
	runScript();
	_endCheck = false;
	return _actionBits;
}

Common::String UAKMGame::testStatus() {
	Common::String text = Common::String::format("status mode=%s scene=%u day=%u over=%d script=%u/%u@%x",
		_state.u8(GameState::kInCharacter) ? "char" : "room", _state.u8(GameState::kInCharacter) ? _state.u16(GameState::kCharacter) :
		_state.u16(GameState::kRoom), _state.u8(0xb7998), (_gameOver ? 1 : 0) + (_testTravel ? 2 : 0), _scriptElement.file, _scriptElement.element, _returnPosition);
	if (_state.u8(GameState::kInCharacter)) {
		_buttonMask = buttonMask();
		text += Common::String::format(" bits=%x map=%u topics=%u", _choiceBits, _state.u8(GameState::kMapButton), _state.u8(GameState::kTopicsButton));
		for (uint i = 0; i < kChoiceCount; i++)
			text += Common::String::format(" choice%u=\"%s\"", i + 1, _choices[i].c_str());
	} else if (_room) {
		const RoomPosition position = _room->position();
		text += Common::String::format(" position=%d,%d,%d labels=", position.x, position.y, position.height);
		const uint16 bits = _actionBits;
		for (uint i = 0; i < _room->objectCount(); i++) {
			const uint16 actions = labelActions(i);
			if (actions || (_room->hasObject(i) && jumpTo(i)))
				text += Common::String::format("%u:%x,", i, actions);
		}
		_actionBits = bits;
	}
	text += " state=";
	for (uint32 i = GameState::kBase; i < GameState::kEnd; i++)
		text += Common::String::format("%02x", _state.u8(i));
	return text;
}

void UAKMGame::runTestRequest() {
	const Common::Array<Common::String> args = _testRequest;
	_testRequest.clear();
	const Common::String &cmd = args[0];
	const uint a = args.size() > 1 ? atoi(args[1].c_str()) : 0, b = args.size() > 2 ? atoi(args[2].c_str()) : 0,
		c = args.size() > 3 ? atoi(args[3].c_str()) : 0;
	if (cmd == "status") {
		// The scripts of the labels can play something.
		_testBusy = true;
		const Common::String status = testStatus();
		_testBusy = false;
		_engine->testLog(status);
	} else if (cmd == "act") {
		// The cursor for an object of the room, or the item when the cursor is for items.
		const uint16 actions = labelActions(a);
		if (!_room || !_room->hasObject(a)) {
			_engine->testLog(Common::String::format("FAILED act %u: no object", a));
			return;
		}
		_label = a;
		_interface.setIcons(actions);
		if (b == Interface::kCursorUseItem) {
			if (_state.u8(GameState::kItems + c) != 1) {
				_engine->testLog(Common::String::format("FAILED act %u: no item %u", a, c));
				return;
			}
			_selectedItem = c;
			_useItem = true;
		} else if (!_interface.isIconOn(b)) {
			_engine->testLog(Common::String::format("FAILED act %u: no action %u (%x)", a, b, actions));
			return;
		}
		_interface.setCursor(b);
		clickRoom();
		_useItem = false;
		_label = kNoLabel;
	} else if (cmd == "choose") {
		// 1 to 3 for a line, 4 for a topic, 7 for an item.
		if (!_state.u8(GameState::kInCharacter) || _room) {
			_engine->testLog("FAILED choose: no conversation");
			return;
		}
		const bool items = _state.u8(GameState::kMapButton) & 1, topics = _state.u8(GameState::kTopicsButton) & 1;
		bool ok = true;
		if (a == 4) {
			ok = topics && _state.u8(GameState::kTopics + b) == 1;
			if (ok) {
				askTopic();
				_state.u8(0xb7901) = b;
				_state.u8(GameState::kTopicList + 2) = b;
			}
		} else if (a == 7) {
			ok = items && _state.u8(GameState::kItems + b) == 1;
			if (ok) {
				_selectedItem = b;
				_state.u8(0xb7901) = b;
			}
		} else {
			ok = a >= 1 && a <= 3 && (_choiceBits & 1 << (a - 1)) && !(a == 1 && (items || topics)) && !(a == 2 && items && topics);
		}
		if (ok)
			makeChoice(a);
		else
			_engine->testLog(Common::String::format("FAILED choose %u %u", a, b));
	} else if (cmd == "examine") {
		if (_state.u8(GameState::kItems + a) != 1) {
			_engine->testLog(Common::String::format("FAILED examine %u", a));
			return;
		}
		selectItem(a);
		examine();
	} else if (cmd == "closepanel") {
		closePanel();
	} else if (cmd == "combine") {
		if (_state.u8(GameState::kItems + a) != 1 || _state.u8(GameState::kItems + b) != 1) {
			_engine->testLog(Common::String::format("FAILED combine %u %u", a, b));
			return;
		}
		openPanel(kPanelCombine);
		combineItems(a, b);
		closePanel();
	} else if (cmd == "stand") {
		if (!_room) {
			_engine->testLog("FAILED stand: no room");
			return;
		}
		RoomPosition position = _room->position();
		position.x = a;
		position.y = b;
		_room->setPosition(position);
	} else if (cmd == "jump") {
		// A label of the script.
		jumpTo(a);
		_runScript = true;
	} else if (cmd == "travel") {
		// A place of the travel screen.
		if (!_state.u8(GameState::kB7f3f + a)) {
			_engine->testLog(Common::String::format("FAILED travel %u: not known", a));
			return;
		}
		closePanel();
		_selectedItem = kNoItem;
		_useItem = false;
		clearText();
		_screen.fadeOut();
		_screen.clear();
		goTo(_exe.u8(kTravelTargets + a * 2), _exe.u8(kTravelTargets + a * 2 + 1));
	} else if (cmd == "restore" && args.size() > 1 && args[1].size() == (GameState::kEnd - GameState::kBase) * 2) {
		// The state block of a status line.
		_screen.fadeOut();
		leaveScene();
		_screen.clear();
		_fullscreen = false;
		_gameOver = false;
		for (uint32 i = GameState::kBase; i < GameState::kEnd; i++)
			_state.u8(i) = strtol(args[1].substr((i - GameState::kBase) * 2, 2).c_str(), nullptr, 16);
		_list = 0;
		_askTopics = false;
		_selectedItem = kNoItem;
		if (_state.u8(GameState::kInCharacter))
			enterCharacter(_state.u16(GameState::kCharacter));
		else
			enterRoom(_state.u16(GameState::kRoom), _state.u8(GameState::kStartPosition));
	}
}

} // End of namespace TexMurphy
