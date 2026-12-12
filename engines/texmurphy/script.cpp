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

#include "texmurphy/game.h"
#include "texmurphy/lzw.h"
#include "texmurphy/detection.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/interface.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

#include "common/debug.h"
#include "common/endian.h"
#include "common/hashmap.h"
#include "common/system.h"
#include "common/stream.h"
#include "common/textconsole.h"

namespace TexMurphy {

// Logs a position test of a room script when its result changes, and once a second while it repeats
// (read-only, for steering by the log).
static void traceTest(uint32 opcode, bool result, const Common::String &what) {
	static Common::HashMap<uint32, bool> last;
	static Common::HashMap<uint32, uint32> when;
	const uint32 now = g_system->getMillis();
	if (last.contains(opcode) && last[opcode] == result && now - when[opcode] < 1000)
		return;
	last[opcode] = result;
	when[opcode] = now;
	debug(1, "Script %x tests %s: %s", opcode, what.c_str(), result ? "yes" : "no");
}

enum {
	kLabelOpcode = 0xe0,
	kLabelRestart = 2000,
	kScoreOnce = 1000,
	kActionTexts = 0x874ac, ///< Pointers to the texts for actions without a script.
	kRefusalFile = 98,
	kLocationCount = 0x89d7a,
	kKeptLocations = 0xb7f66 - 0xb7f3f,
	kHearDistance = 35
};

// The script interpreter (0x14c10). Every operand format and effect is from the
// handler of the opcode in the table at 0x874d6.

void UAKMGame::loadScript(const Element &element) {
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	if (!stream)
		error("No script %u/%u", element.file, element.element);
	_script = readAll(*stream);
	_scriptElement = element;

	// 0x14fc5: every byte with the value of the label opcode counts as a label.
	_labels.clear();
	for (uint i = 0; i + 2 < _script.size(); i++) {
		if (_script[i] == kLabelOpcode) {
			Label label;
			label.id = READ_LE_UINT16(&_script[i + 1]);
			label.offset = i + 3;
			_labels.push_back(label);
			i += 2;
		}
	}
	_labelIndex = 0;
	_restartPosition = 0;
	_restartIndex = 0;
	_position = 0;
	for (uint i = 0; i < _labels.size(); i++) {
		if (_labels[i].id == kLabelRestart) {
			_restartPosition = _labels[i].offset;
			_restartIndex = i + 1;
			break;
		}
	}
}

bool UAKMGame::jumpTo(uint16 id) {
	if (_script.empty())
		return false;
	if (id == kLabelRestart) {
		_position = _restartPosition;
		_labelIndex = _restartIndex;
		return true;
	}
	// 0x15083: first from the last label on, then from the start.
	for (uint i = 0; i < _labels.size(); i++) {
		const uint index = (_labelIndex + i) % _labels.size();
		if (_labels[index].id == id) {
			_position = _labels[index].offset;
			_labelIndex = index + 1;
			return true;
		}
	}
	return false;
}

byte UAKMGame::fetchByte() {
	if (_position >= _script.size())
		error("Script %u/%u: the opcode at %x goes past the end", _scriptElement.file, _scriptElement.element, _opcodeStart);
	return _script[_position++];
}

uint16 UAKMGame::fetchWord() {
	const byte low = fetchByte();
	return low | fetchByte() << 8;
}

Common::String UAKMGame::fetchString() {
	Common::String text;
	while (byte c = fetchByte())
		text += (char)c;
	return text;
}

void UAKMGame::jumpIf(bool condition) {
	const uint16 label = fetchWord();
	if (condition)
		jumpTo(label);
}

void UAKMGame::endScript() {
	_scriptEnded = true;
}

void UAKMGame::unimplemented(const char *what) {
	error("Script %u/%u, opcode %02x at offset %x is not implemented: %s", _scriptElement.file, _scriptElement.element,
		_script[_opcodeStart], _opcodeStart, what);
}

Room &UAKMGame::room() {
	if (!_room)
		error("Script %u/%u, opcode %02x at offset %x needs a room", _scriptElement.file, _scriptElement.element,
			_script[_opcodeStart], _opcodeStart);
	return *_room;
}

void UAKMGame::runScript() {
	_runScript = false;
	_scriptEnded = false;
	while (!_script.empty() && !_scriptEnded && !_engine->shouldQuit()) {
		_opcodeStart = _position;
		const byte opcode = fetchByte();
		if (opcode == kLabelOpcode) {
			_position += 2;
			continue;
		}
		debugC(3, kDebugScript, "%04x: %02x", _opcodeStart, opcode);
		executeOpcode(opcode);
	}
}

void UAKMGame::executeOpcode(byte opcode) {
	switch (opcode) {
	case 0x80: // Text.
		clearText();
		showText(fetchString(), 0);
		break;
	case 0x81: // The end of a script for an action that has no text of its own.
		if (_action == 7)
			refuse();
		endScript();
		break;
	case 0x82:
		jumpIf(_action == 3);
		break;
	case 0x83:
		jumpIf(_skipped);
		break;
	case 0x84:
		jumpIf(_action == 1);
		break;
	case 0x85:
		jumpIf(_action == 4);
		break;
	case 0x86:
		jumpIf(_action == 7);
		break;
	case 0x87:
		jumpIf(_action == 6);
		break;
	case 0x88:
		jumpIf(_action == 5);
		break;
	case 0x89: // Text that goes away after 3 s for each line.
		showText(fetchString(), 0);
		_state.setTimer(GameState::kTimerText, MIN<uint>(_text.size(), 5) * 180);
		break;
	case 0x8a:
		endScript();
		break;
	case 0x8b: {
		const byte slot = fetchByte();
		if (room().itemState(slot) == Room::kNoItem)
			room().addItem(slot);
		break;
	}
	case 0x8c: {
		const byte flag = fetchByte();
		_state.u8(GameState::kFlags + flag) = fetchByte();
		_redraw = true;
		break;
	}
	case 0x8d: {
		const uint16 flag = fetchWord(), value = fetchWord();
		jumpIf(_state.u8(GameState::kFlags + flag) == (byte)value);
		break;
	}
	case 0x8e:
		jumpIf(true);
		// Scripts wait for a timer with 9F and a jump back to it. The timers of the original count in an interrupt.
		if (_position < _opcodeStart && _opcodeStart - _position <= 10 && _script[_opcodeStart - 7] == 0x9f)
			_engine->waitTicks(1);
		break;
	case 0x8f: { // Move the player.
		RoomPosition position;
		position.x = fetchWord();
		position.height = fetchWord();
		position.y = fetchWord();
		position.angle = fetchWord();
		position.pitch = Room::kKeep;
		debug(1, "Script %x moves the player to %d,%d,%d,%d", _opcodeStart, position.x, position.y, position.height, position.angle);
		room().setPosition(position);
		break;
	}
	case 0x90: {
		const byte item = fetchByte(), state = fetchByte();
		setListItem(GameState::kInventoryList, GameState::kItems, item, state);
		if (state == 1)
			_receivedItem = item;
		_redraw = true;
		break;
	}
	case 0x91: {
		const uint16 item = fetchWord(), value = fetchWord();
		jumpIf(_state.u8(GameState::kItems + item) == (byte)value);
		break;
	}
	case 0x92: // The handler loads the four operands and does nothing with them.
		_position += 8;
		break;
	case 0x93: {
		const byte index = fetchByte();
		enterRoom(index, _state.u8(GameState::kStartPosition));
		_runScript = false;
		break;
	}
	case 0x94: {
		const byte index = fetchWord() & 0xff;
		_state.setU16(GameState::kStartLabel, 0);
		enterCharacter(index);
		_runScript = false;
		break;
	}
	case 0x95: {
		const byte slot = fetchWord() & 0xff, value = fetchWord() & 0xff;
		jumpIf(room().itemState(slot) == value);
		break;
	}
	case 0x96: {
		const byte slot = fetchWord() & 0xff;
		jumpIf(room().itemState(slot) == Room::kNoItem);
		break;
	}
	case 0x97:
		playSound(fetchByte());
		break;
	case 0x98: {
		const int16 limit = fetchWord();
		traceTest(_opcodeStart, room().position().height > limit, Common::String::format("height %d > %d", room().position().height, limit));
		jumpIf(room().position().height > limit);
		break;
	}
	case 0x99:
		if (_endCheck)
			endScript();
		break;
	case 0x9a: {
		const int16 x1 = fetchWord(), y1 = fetchWord(), x2 = fetchWord(), y2 = fetchWord();
		const RoomPosition &position = room().position();
		traceTest(_opcodeStart, position.x >= MIN(x1, x2) && position.x <= MAX(x1, x2) && position.y >= MIN(y1, y2) && position.y <= MAX(y1, y2), Common::String::format("%d,%d in %d,%d-%d,%d", position.x, position.y, x1, y1, x2, y2));
		jumpIf(position.x >= MIN(x1, x2) && position.x <= MAX(x1, x2) && position.y >= MIN(y1, y2) && position.y <= MAX(y1, y2));
		break;
	}
	case 0x9c:
		_state.u8(GameState::kTopicsButton) = 1;
		_state.u8(GameState::kMapButton) = 1;
		_redraw = true;
		break;
	case 0x9d: {
		const byte topic = fetchByte(), state = fetchByte();
		setListItem(GameState::kTopicList, GameState::kTopics, topic, state);
		_redraw = true;
		break;
	}
	case 0x9e: {
		const uint16 timer = fetchWord(), ticks = fetchWord();
		if (timer >= GameState::kTimerCount)
			unimplemented("there are 32 timers");
		_state.setTimer(timer, ticks);
		if (timer == GameState::kTimerKeys)
			_engine->clearInput();
		break;
	}
	case 0x9f: {
		const uint16 timer = fetchWord();
		if (timer >= GameState::kTimerCount)
			unimplemented("there are 32 timers");
		if (timer == GameState::kTimerKeys && _engine->hasKey()) {
			_engine->clearInput();
			_state.setU16(GameState::kTimers + timer * 2, 0);
			_state.u8(GameState::kTimerActive + timer) = 0;
		}
		const byte value = fetchWord() & 0xff;
		jumpIf(_state.u8(GameState::kTimerActive + timer) == value);
		break;
	}
	case 0xa0: {
		const byte index = fetchByte();
		_state.u8(GameState::kB7f3f + index) = fetchByte();
		break;
	}
	case 0xa1:
		jumpIf(_action == 0);
		break;
	case 0xa5:
		leaveFullscreen();
		updateButtons(); // 0x15d83
		break;
	case 0xa7:
		playScriptMovie(false);
		break;
	case 0xa8:
		_state.setU16(GameState::kStartLabel, fetchWord());
		break;
	case 0xaa:
		enterFullscreen();
		break;
	case 0xac: // [0x9da91]: part of the redraw state of the original.
		_redraw = true;
		break;
	case 0xae: {
		const uint16 topic = fetchWord(), value = fetchWord();
		jumpIf(_state.u8(GameState::kTopics + topic) == (byte)value);
		break;
	}
	case 0xaf: {
		const byte index = fetchWord() & 0xff;
		const uint16 a = fetchWord(), b = fetchWord();
		specialFunction(index, a, b);
		break;
	}
	case 0xb2:
		clearText();
		showText(fetchString(), 1);
		break;
	case 0xb5:
		waitTimer(fetchWord());
		break;
	case 0xb6:
		_actionBits |= 1 << (fetchWord() & 15);
		break;
	case 0xb8: {
		const byte choice = fetchWord() & 0xff;
		jumpIf(choice == _choice);
		break;
	}
	case 0xb9:
		_position = _returnPosition;
		break;
	case 0xba:
		_actionBits = 0;
		break;
	case 0xbc:
		waitSpeech();
		break;
	case 0xbf: {
		const uint16 item = fetchWord();
		jumpIf(_state.u8(GameState::kItems + item) == 0);
		break;
	}
	case 0xc0:
		room().removeItem(fetchByte());
		break;
	case 0xc1:
		_returnPosition = _position + 2;
		jumpIf(true);
		break;
	case 0xc2: {
		const uint16 index = fetchWord(), value = fetchWord();
		jumpIf(_state.u8(GameState::kB7f3f + index) == (byte)value);
		break;
	}
	case 0xc3:
		_keepInterfaceColors = true;
		break;
	case 0xc4:
		room().showObject(fetchWord() & 0xff, false);
		break;
	case 0xc5:
		room().showObject(fetchWord() & 0xff, true);
		break;
	case 0xc6:
		waitSpeech();
		leaveScene();
		_gameOver = true;
		endScript();
		break;
	case 0xc7:
		_redraw = true;
		updateButtons(); // 0x16426
		if (!_player->finished) {
			_player->finished = true;
			_engine->savePlayers();
			_state.u8(GameState::kFinished) = 0;
		} else {
			_state.u8(GameState::kFinished) = 1;
		}
		break;
	case 0xc9:
		_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) + fetchWord());
		_redraw = true;
		break;
	case 0xca: {
		const byte index = fetchByte(), value = fetchByte();
		if (_state.u8(GameState::kB7c52 + index) != 2)
			_state.u8(GameState::kB7c52 + index) = value;
		break;
	}
	case 0xcc: {
		const uint16 bit = fetchWord();
		if (bit < kScoreOnce) {
			scoreBit(bit);
		} else {
			const uint index = (bit - kScoreOnce) * 2;
			_state.u8(GameState::kScoreBits + index / 8) |= 1 << (index & 7);
		}
		break;
	}
	case 0xcd:
		_captionFrame = fetchWord();
		break;
	case 0xce:
		addCaption(0);
		break;
	case 0xcf:
		addCaption(1);
		break;
	case 0xd0:
		jumpIf(isSoundPlaying());
		break;
	case 0xd1: {
		const byte index = fetchByte();
		if (index >= _scene.speech.size())
			unimplemented("the scene has no such speech");
		narration(_scene.speech[index]);
		_state.setTimer(GameState::kTimerText, 1);
		clearCaptions();
		break;
	}
	case 0xd2: // The handler looks an object up and does nothing with it.
		_position += 2;
		break;
	case 0xd3:
		stopAllSounds();
		break;
	case 0xd4:
		stopSound(fetchByte());
		break;
	case 0xcb:
		_music.play(true);
		break;
	case 0xd5: {
		Element song;
		song.file = fetchWord();
		song.element = fetchWord();
		Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(song));
		if (!stream)
			error("No music %u/%u", song.file, song.element);
		_music.load(readAll(*stream));
		break;
	}
	case 0xd6:
	case 0xd8:
		_music.play(false);
		break;
	case 0xd7:
		_music.stop();
		break;
	case 0xd9:
		_music.unload();
		break;
	case 0xda: {
		const RoomPosition &position = room().position();
		const int dx = (int16)fetchWord() - position.x, dy = (int16)fetchWord() - position.y;
		const int distance = (int16)fetchWord();
		const uint16 label = fetchWord();
		if (distance * distance > dx * dx + dy * dy)
			jumpTo(label);
		break;
	}
	case 0xdb:
		playScriptMovie(true);
		break;

	case 0xab:
		showPicture(fetchByte());
		break;
	case 0xad:
		endScript();
		if (_testPuzzle < 0)
			travel(false);
		else
			_testTravel = true;
		_scriptEnded = true;
		break;
	case 0xb4:
		choices();
		break;
	case 0xdc: {
		const int16 x = fetchWord(), y = fetchWord();
		const uint16 index = fetchWord(), ticks = fetchWord();
		if (index >= _scene.movies.size())
			unimplemented("the scene has no such movie");
		_skipped = false;
		_nextCaption = 0;
		playMovie(_scene.movies[index], true, x, y, ticks, _fullscreen ? 0 : 0x30);
		clearCaptions();
		break;
	}

	case 0x9b:
		unimplemented("sound sequence");
	case 0xa2:
	case 0xa3:
	case 0xa9:
	case 0xb7:
	case 0xbd:
	case 0xbe:
	case 0xc8:
		unimplemented("talking head");
	case 0xa4:
		unimplemented("picture in the window");
	case 0xa6:
		unimplemented("drawing buffer");
	case 0xb3:
		unimplemented("full screen picture");
	case 0xb0:
	case 0xb1:
		unimplemented("colour cycling");
	case 0xbb:
		unimplemented("load speech");
	default:
		error("Script %u/%u: unknown opcode %02x at offset %x", _scriptElement.file, _scriptElement.element, opcode, _opcodeStart);
	}
}

void UAKMGame::refuse() {
	// 0x157c1
	showText(_exe.string(_exe.pointer(kActionTexts + 7 * 4)), 0);
	Element speech;
	speech.file = kRefusalFile;
	narration(speech);
	_state.setTimer(GameState::kTimerText, 240);
}

void UAKMGame::setListItem(uint32 list, uint32 states, byte id, byte state) {
	// 0x2935b: a list has the count, the top line, the selected item, two more
	// bytes, then the items.
	_state.u8(states + id) = state;
	byte &count = _state.u8(list);
	const uint32 items = list + 5;
	uint index = 0;
	while (index < count && _state.u8(items + index) != id)
		index++;
	if (state == 1) {
		if (index == count) {
			_state.u8(items + count) = id;
			count++;
		}
	} else if (index < count) {
		count--;
		for (; index < count; index++)
			_state.u8(items + index) = _state.u8(items + index + 1);
	}
}

void UAKMGame::addCaption(byte style) {
	Caption caption;
	if (_captions.empty() && _captionFrame) {
		caption.frame = 0;
		caption.style = 0;
		_captions.push_back(caption);
	}
	caption.frame = _captionFrame;
	caption.style = style;
	caption.text = fetchString();
	caption.colors[0] = _captionColors[0];
	caption.colors[1] = _captionColors[1];
	_captionColors[0] = _captionColors[1] = 0;
	_captions.push_back(caption);
}

void UAKMGame::clearCaptions() {
	_captions.clear();
	_nextCaption = 0;
}

void UAKMGame::playScriptMovie(bool bic) {
	const int16 x = fetchWord(), y = fetchWord();
	const uint16 index = fetchWord(), ticks = fetchWord();
	if (index >= _scene.movies.size())
		unimplemented("the scene has no such movie");

	// 0x16954
	uint firstColor = 0x30;
	if (_fullscreen) {
		firstColor = 0;
		_screen.clear();
		if (_keepInterfaceColors) {
			_interface.setInterfaceColors();
			_screen.updatePalette(0, 0x30);
			firstColor = 0x30;
		}
	}
	_keepInterfaceColors = false;
	prepareScreen();

	_skipped = false;
	_nextCaption = 0;
	playMovie(_scene.movies[index], bic, x, y, ticks, firstColor);
	clearCaptions();
}

void UAKMGame::showPicture(byte index) {
	// Opcode AB
	if (index >= _scene.pictures.size())
		unimplemented("the scene has no such picture");
	if (_picture == index)
		return;
	_picture = index;
	const Element &element = _scene.pictures[index];
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	if (!stream)
		error("No picture %u/%u", element.file, element.element);
	const Common::Array<byte> data = readAll(*stream);
	if (data.size() < 768)
		unimplemented("picture without colours");
	Common::Array<byte> pixels(640 * 480);
	if (isPackedBlock(data.data() + 768, data.size() - 768)) {
		const byte *header = data.data() + 768;
		if (READ_LE_UINT32(header + 4) != pixels.size()
				|| !unpackLZW(header + kPackedHeaderSize, data.size() - 768 - kPackedHeaderSize, pixels.data(), pixels.size()))
			unimplemented("picture of another size");
	} else if (data.size() >= 768 + pixels.size()) {
		memcpy(pixels.data(), data.data() + 768, pixels.size());
	} else {
		unimplemented("picture of another size");
	}
	_screen.fadeOut();
	memcpy(_screen.palette(), data.data(), 768);
	memcpy(_screen.surface().getPixels(), pixels.data(), pixels.size());
	_screen.present("picture");
	_screen.fadeIn(0, 256, 0xff, "picture-fade");
}

void UAKMGame::narration(const Element &element) {
	// 0x16601: without captions and without sound there is nothing to tell.
	if (!_textOn && !_digitalOn)
		return;
	prepareScreen();
	_skipped = false;
	_nextCaption = 0;
	_captionsFromSound = true;
	playMovie(element, false, 0, 0, 6, 0x30);
	_captionsFromSound = false;
}

void UAKMGame::enterFullscreen() {
	if (_fullscreen)
		return;
	_screen.pushPalette();
	_screen.fadeOut();
	_engine->showMouse(false);
	_screen.clear();
	_screen.present("fullscreen");
	_screen.fadeIn();
	_fullscreen = true;
}

void UAKMGame::leaveFullscreen() {
	if (_fullscreen) {
		_screen.fadeOut();
		_screen.clear();
		_screen.popPalette();
		_fullscreen = false;
		_textCleared = false;
		_screen.setNextFadeStep(0x40);
	}
	_redraw = true;
}

void UAKMGame::waitTimer(uint16 ticks) {
	_state.setTimer(GameState::kTimerWait, ticks);
	_engine->clearInput();
	while (!_engine->shouldQuit() && _state.u8(GameState::kTimerActive + GameState::kTimerWait)) {
		animateButtons();
		_engine->waitTicks(1);
		if (_engine->hasInput()) {
			_engine->clearInput();
			break;
		}
	}
}

void UAKMGame::waitSpeech() {
	if (_sounds[kSpeechSlot].data.empty())
		return;
	while (!_engine->shouldQuit() && _engine->mixer()->isSoundHandleActive(_sounds[kSpeechSlot].handle)) {
		animateButtons();
		_engine->waitTicks(1);
		const Common::KeyCode key = _engine->takeKey();
		if (key == Common::KEYCODE_RETURN || key == Common::KEYCODE_ESCAPE)
			_skipped = true;
		if (key == Common::KEYCODE_RETURN || key == Common::KEYCODE_ESCAPE || key == Common::KEYCODE_SPACE)
			break;
	}
	_engine->clearInput();
	stopSound(kSpeechSlot);
	_sounds[kSpeechSlot].data.clear();
	clearText();
}

void UAKMGame::specialFunction(byte index, uint16 a, uint16 b) {
	if (_testPuzzle >= 0 && index >= 3 && index <= 12 && index != 10) {
		if (index != 3 && index != 12)
			_state.u8(GameState::kFlags + a) = index == 5 ? 3 : _testPuzzle;
		return;
	}
	// 0x33cd0 with the table at 0x9b2b9.
	switch (index) {
	case 2: { // 0x33f96
		const uint first = b >> 8, count = (b & 0xff) + 1;
		switch (a) {
		case 0:
			_screen.pushPalette();
			break;
		case 1:
			_screen.popPalette();
			break;
		case 2:
			_screen.fadeIn(first, MIN(count, 256 - first), 2);
			break;
		case 3:
			_screen.fadeOut(first, MIN(count, 256 - first), 2);
			break;
		case 4:
			_screen.updatePalette(first, MIN(count, 256 - first));
			break;
		default:
			unimplemented("palette function");
		}
		break;
	}
	case 10: // 0x34343
		playSound(a, true);
		break;
	case 13: // 0x34374
		for (uint i = 0; i < _exe.u8(kLocationCount); i++) {
			byte &location = _state.u8(GameState::kB7f3f + i);
			byte &kept = _state.u8(GameState::kB7f3f + kKeptLocations + i);
			if (a == 1) {
				location = kept;
			} else {
				kept = location;
				location = 0;
			}
		}
		if (a != 1)
			_state.u8(0xb7f44) = 1;
		break;
	case 14: // 0x343c8
		_state.u8(GameState::kFlags + (a & 0xff))++;
		break;
	case 15: // 0x343cf
		_screen.fadeOut(0x30, 0xd0, 2);
		_screen.fadeIn(0x30, 0xd0, 2);
		break;
	case 4: // 0x1f878
		shellGame(a, b);
		break;
	case 5: // 0x1cc45
		crimeLink(a);
		break;
	case 7: // 0x31c4c
		keypad(a, b);
		break;
	case 3: // 0x146e8
		threePages();
		break;
	case 8: // 0x32376
		pressButtons(a);
		break;
	case 9: // 0x3731e
		stasisMachine(a);
		break;
	case 11: // 0x30056
		passwordScreen(a, b & 1);
		break;
	case 12: // 0x1ea3d
		duboisComputer();
		break;
	case 17: // 0x33db7
		if (_fullscreen) {
			_screen.fadeOut();
			_screen.clear();
			_screen.popPalette();
			_fullscreen = false;
		}
		break;
	case 19: // 0x1c78c
		selectItem(a & 0xff);
		break;
	case 20: // 0x3441f
		_captionColors[0] = a & 0xff;
		_captionColors[1] = b & 0xff;
		break;
	case 22: // 0x3442b
		room().objectPosition(a & 0xff, _soundX, _soundY);
		break;
	case 24: // 0x3448f
		playSound(a, true);
		setSoundVolume(a, 100 - CLIP<int>(room().distanceTo(_soundX, _soundY) - 35, 0, 100));
		break;
	case 23: { // 0x34438
		const int distance = room().distanceTo(_soundX, _soundY);
		const bool clear = distance <= kHearDistance && room().canSee(_soundX, _soundY);
		_state.u8(0xb796b) = clear ? 1 : 0;
		setSoundVolume(a, clear ? 100 : 100 - CLIP<int>(distance - 25, 0, 100));
		break;
	}
	case 25: // 0x3ac5d
		room().stop();
		break;
	default:
		unimplemented(Common::String::format("special function %u", index).c_str());
	}
}

} // End of namespace TexMurphy
