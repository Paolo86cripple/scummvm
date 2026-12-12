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
#include "texmurphy/ap_archive.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/interface.h"
#include "texmurphy/lzw.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

#include "common/endian.h"
#include "common/file.h"
#include "common/ptr.h"
#include "common/stream.h"
#include "common/textconsole.h"

namespace TexMurphy {

// The choices of a conversation, the lists, and what the buttons of the main
// screen do.

enum {
	kNoItem = 0xff,
	kAskTopic = 0xfe,       // In 0x988a7, in place of an item: " Select a topic"
	kSelectItem = 0xfd,     // "Select an item"
	kItemLimit = 0xc8,

	kListX = 0x1ce,
	kListY = 0x0c,
	kListWidth = 0xb0,
	kListHitX = 0x1c1,
	kTopicHoverColor = 0x997ae,
	kItemHoverColor = 0x997d1,
	kListLines = 12,
	kListLineHeight = 13,
	kListLeft = 0x1c1,
	kListRight = 0x27f,
	kMoreX = 0x20b,
	kMoreY = 0xaa,
	kNoMoreText = 0x98acd,
	kMoreText = 0x98adc,
	kItemNames = 0x99294,
	kTopicNames = 0x996dd,

	kPictureX = 0x21c,
	kPictureY = 0xea,
	kCombinePictureY = 0xed,
	kItemColors = 0x20,
	kItemColorCount = 16,
	kPromptX = 0x21f,
	kPromptY = 0x107,
	kTopicPrompt = 0x9bb9a,
	kItemPrompt = 0x9bbaa,
	kInventoryFile = 99,    // INV.AP
	kPictureFile = 89,      // INV2.AP

	kWindowX = 8,
	kWindowY = 6,
	kWindowWidth = 432,
	kWindowHeight = 326,
	kSceneColor = 0x30,
	kSceneColorCount = 0xd0,
	kPanelFadeStep = 0x40,
	kTextPage = 8,
	kPressTicks = 2,
	kButtonPlaces = 0x88d4a,
	kPlaceSize = 8,
	kPlaceTries = 15,
	kOtherPlaces = 0x89726,
	kOtherPlaceCount = 10,
	kPlaceReturns = 0x89720,
	kPlaceReturnCount = 2,
	kInventoryPlace = 39,
	kTravelTicks = 30,

	kExamineX = 0x40,
	kExamineY = 0x1c,
	kExamineWidth = 320,
	kExamineHeight = 240,
	kExaminePoints = 0x8a3f4,

	kGridBoxes = 0x989d2,
	kGridBoxCount = 12,
	kRecipes = 0x98a34,
	kRecipeCount = 27,
	kCombinePoints = 0x989c9,
	kCombineScores = 0x98a85,
	kLinkedScores = 0x8ed00,
	kLinkedScoreCount = 9,
	kLinkedHints = 0x8ed24,

	kLocationCount = 0x89d7a,
	kTravelFile = 180,
	kTravelMovieFile = 186,
	kRoomLocations = 0x9e7d0,
	kCharacterLocations = 0x9e7fa,
	kLocationNames = 0x9dd2b,
	kTravelHotspots = 0x9ded9,
	kTravelMovies = 0x9e078,
	kTravelTargets = 0x9e02a,
	kTravelMarkers = 0x9da94,
	kSublocations = 0x9db13,
	kSublocationCount = 0x16,
	kFirstSublocation = 0x11,
	kTravelRow = 0x28,
	kBlinkTicks = 20,
	kScoreTwice = 0x18e
};

static const byte inventoryColors[] = { 0x10, 0x10, 0x09, 0x08, 0x10 };
static const byte topicColors[] = { 0x10, 0x10, 0x0b, 0x0a, 0x10 };
static const byte selectedColors[] = { 0x10, 0x10, 0x0f, 0x0e, 0x10 };
static const byte choiceColors[] = { 0x10, 0x10, 0x0d, 0x0c, 0x10 };

uint32 UAKMGame::buttonMask() {
	// 0x19117
	uint32 mask = 0x1000680;
	if (!_state.u8(GameState::kTopicList))
		_askTopics = false;
	if (_state.u8(GameState::kInventoryList)) {
		mask |= 0x40000;
		if (_list == GameState::kInventoryList)
			mask |= 0x2000;
	}
	if (_list) {
		const uint top = _state.u8(_list + 1);
		if (top)
			mask |= 1 << kButtonScrollUp;
		if (top + kListLines < _state.u8(_list))
			mask |= 1 << kButtonScrollDown;
	}
	if (_selectedItem < kItemLimit)
		mask |= 0x7000;
	if (!_hintsOn)
		mask &= ~(1 << kButtonHint);
	if (_state.u8(GameState::kInRoom) & 1) {
		for (uint i = 0; i < _exe.u8(kLocationCount); i++) {
			if (_state.u8(GameState::kB7f3f + i) == 1)
				mask |= 1 << kButtonTravel;
		}
	}
	if (_textOn) {
		if (_textTop)
			mask |= 1 << kButtonTextUp;
		if (_textTop + textArea().lineCount < _text.size())
			mask |= 1 << kButtonTextDown;
	}
	mask |= (uint32)_choiceBits << kButtonChoiceA;
	if (_engine->isPanelOpen())
		mask &= 0xffc7ffff;

	const bool ask = _state.u8(GameState::kTopicsButton) & 1;
	if (_state.u8(GameState::kInCharacter)) {
		if (_panelMode != kPanelNone) {
			mask &= 0xffc7efff;
			if ((_state.u8(GameState::kMapButton) & 1) && _selectedItem <= kItemLimit)
				mask |= 1 << kButtonChoiceA;
		} else {
			mask &= 0xffffefc0;
		}
		if (!ask)
			_askTopics = false;
	} else {
		mask &= _panelMode != kPanelNone ? 0xffc7f7ff : 0xffc7ffff;
		_askTopics = false;
	}
	return mask;
}

void UAKMGame::updateButtons() {
	if (_list == GameState::kTopicList && !_askTopics) {
		_state.u8(_list + 2) = kNoItem;
		_list = 0;
		_redraw = true;
	}
	setButtons(buttonMask());
	_shownPoints = (int16)_state.u16(GameState::kPoints);
}

void UAKMGame::setButtons(uint32 mask) {
	_buttonMask = mask;
	uint32 selected = 0;
	if (_textOn)
		selected |= 1 << kButtonText;
	if (_useItem)
		selected |= 1 << kButtonUse;
	if (_panelMode == kPanelCombine)
		selected |= 1 << kButtonCombine;
	if (_panelMode != kPanelNone && _panelMode != kPanelCombine)
		selected |= 1 << kButtonExamine;
	if (_list == GameState::kInventoryList)
		selected |= 1 << kButtonInventory;
	_interface.setButtons(_buttonMask, selected);
}

bool UAKMGame::frame() {
	// The points and the buttons of the panel follow the script only here (0x197fd), when no script runs, and in A5 and C7.
	_redraw = _redraw || _shownPoints != (int16)_state.u16(GameState::kPoints);
	updateButtons();
	const bool hidden = _room && _roomHidden;
	if (hidden) {
		_roomHidden = false;
		_redraw = true;
	}
	if (_redraw) {
		_redraw = false;
		drawInterface();
		if (hidden)
			_screen.updatePalette();
		_screen.present(_room ? "room" : "character");
		if (_screen.isBlack())
			_screen.fadeIn(0, 256, 8, "game-fade");
		_engine->showMouse(true);
		return true;
	}
	if (!_interface.tick())
		return false;
	_interface.drawIcons();
	_screen.present("room-frame");
	return true;
}

// Lists

static void frameRect(const ExeData &exe, Screen &screen, uint32 box, byte color) {
	screen.surface().frameRect(Common::Rect(exe.u16(box), exe.u16(box + 4), exe.u16(box + 2) + 1, exe.u16(box + 6) + 1), color);
}

void UAKMGame::drawList() {
	// 0x2918a
	_screen.fillRect(Common::Rect(kListX, kListY, kListX + kListWidth, kListY + kListLines * kListLineHeight));
	if (!_list)
		return;
	const bool topics = _list == GameState::kTopicList;
	const uint count = _state.u8(_list), top = _state.u8(_list + 1);
	for (uint i = 0; i < kListLines && top + i < count; i++) {
		const byte id = _state.u8(_list + 5 + top + i);
		const byte *colors = id == _state.u8(_list + 2) ? selectedColors : (topics ? topicColors : inventoryColors);
		const uint32 name = _exe.pointer((topics ? kTopicNames : kItemNames) + id * 4);
		_screen.drawText(_exe.string(name), kListX, kListY + i * kListLineHeight, colors);
	}
	const Common::String blank = _exe.string(kNoMoreText);
	_screen.fillRect(Common::Rect(kMoreX, kMoreY, kMoreX + _screen.textWidth(blank) + 1, kMoreY + 11));
	if (top + kListLines < count)
		_screen.drawText(_exe.string(kMoreText), kMoreX, kMoreY, topics ? topicColors : inventoryColors);
}

void UAKMGame::updateHover() {
	// 0x1c9e4: a frame around the line of the list, or the box of the item, under the pointer.
	const Common::Point mouse = _engine->mousePos();
	byte item = kNoItem, row = 0xff;
	if (_list && mouse.x >= kListHitX && mouse.y >= kListY && mouse.y < kListY + kListLines * kListLineHeight) {
		const uint index = (mouse.y - kListY) / kListLineHeight;
		if (_state.u8(_list + 1) + index < _state.u8(_list)) {
			item = _state.u8(_list + 5 + _state.u8(_list + 1) + index);
			row = index;
		}
	}
	if (item == kNoItem && _panelMode == kPanelCombine) {
		const uint32 list = GameState::kInventoryList;
		for (uint i = 0; i < kGridBoxCount && item == kNoItem && _state.u8(list + 1) + i < _state.u8(list); i++) {
			const uint32 box = kGridBoxes + i * 8;
			if (mouse.x >= _exe.u16(box) && mouse.x <= _exe.u16(box + 2) && mouse.y >= _exe.u16(box + 4) && mouse.y <= _exe.u16(box + 6)) {
				item = _state.u8(list + 5 + _state.u8(list + 1) + i);
				row = i;
			}
		}
	}
	if (item == _hoverItem)
		return;
	if (_hoverItem != kNoItem) {
		drawHover(0);
		if (_panelMode == kPanelCombine)
			frameRect(_exe, _screen, kGridBoxes + _hoverRow * 8, 0);
	}
	_hoverItem = item;
	_hoverRow = row;
	if (item != kNoItem) {
		_hoverList = _list ? _list : (uint32)GameState::kInventoryList;
		const byte color = _exe.u8(_hoverList == GameState::kTopicList ? kTopicHoverColor : kItemHoverColor);
		drawHover(color);
		if (_panelMode == kPanelCombine && item != _combineItem)
			frameRect(_exe, _screen, kGridBoxes + row * 8, color);
	}
	_screen.present(_room ? "room" : "character");
}

void UAKMGame::drawHover(byte color) {
	// 0x2939b
	const bool topics = _hoverList == GameState::kTopicList;
	const uint32 name = _exe.pointer((topics ? kTopicNames : kItemNames) + _hoverItem * 4);
	const int right = MIN<int>(kListX + _screen.textWidth(_exe.string(name)) + 3, 0x27d);
	const int top = kListY + _hoverRow * kListLineHeight;
	_screen.surface().frameRect(Common::Rect(kListX - 3, top, right + 1, top + kListLineHeight), color);
}

void UAKMGame::drawItemPicture() {
	// 0x1c62a and 0x287d3
	if (_selectedItem == kNoItem)
		return;
	_screen.fillRect(Common::Rect(538, 233, 638, 309));
	if (_selectedItem == kAskTopic || _selectedItem == kSelectItem) {
		const bool topics = _selectedItem == kAskTopic;
		_screen.drawText(_exe.string(topics ? kTopicPrompt : kItemPrompt), kPromptX, kPromptY, topics ? topicColors : inventoryColors);
		return;
	}
	if (_selectedItem >= kItemLimit)
		return;
	Element element;
	if (_panelMode == kPanelCombine) {
		element.file = kInventoryFile;
		element.element = _selectedItem + 2;
		Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
		if (!stream)
			return;
		const Common::Array<byte> sprite = readAll(*stream);
		_screen.drawSprite(sprite.data(), sprite.size(), kPictureX, kCombinePictureY);
		return;
	}
	element.file = kPictureFile;
	element.element = _selectedItem;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	if (!stream)
		return;
	const Common::Array<byte> picture = readAll(*stream);
	const uint colorSize = kItemColorCount * 3;
	if (picture.size() <= colorSize)
		return;
	if (memcmp(_screen.palette() + kItemColors * 3, picture.data(), colorSize)) {
		memcpy(_screen.palette() + kItemColors * 3, picture.data(), colorSize);
		if (!_screen.isBlack())
			_screen.updatePalette(kItemColors, kItemColorCount);
	}
	_screen.drawSprite(picture.data() + colorSize, picture.size() - colorSize, kPictureX, kPictureY);
}

void UAKMGame::showInventory() {
	// 0x1af59
	_askTopics = false;
	if (_selectedItem == kAskTopic)
		_selectedItem = kNoItem;
	_list = GameState::kInventoryList;
	_redraw = true;
}

void UAKMGame::selectItem(byte item) {
	_selectedItem = item;
	_redraw = true;
}

void UAKMGame::clickList(const Common::Point &pos) {
	// 0x1b1a7 with 0x29101
	const uint index = _state.u8(_list + 1) + (pos.y - kListY) / kListLineHeight;
	if (index >= _state.u8(_list))
		return;
	const byte id = _state.u8(_list + 5 + index);
	_state.u8(0xb7901) = id;
	_state.u8(_list + 2) = id;
	_redraw = true;
	if (_askTopics) {
		makeChoice(4);
	} else if (_list == GameState::kInventoryList) {
		selectItem(id);
		if (_panelMode != kPanelNone && _panelMode != kPanelCombine)
			examine();
	}
}

// Input

bool UAKMGame::clickInterface(const Common::Point &pos) {
	setButtons(buttonMask());
	const byte button = _interface.mainButtonAt(pos, _buttonMask);
	if (button != kButtonNone) {
		pressButton(button);
		return true;
	}
	if (_list && pos.x >= kListLeft && pos.x <= kListRight && pos.y >= kListY && pos.y < kListY + kListLines * kListLineHeight) {
		clickList(pos);
		return true;
	}
	if (Common::Rect(kPictureX, kPictureY, 0x27e, 0x136).contains(pos)) { // 0x1b5e9
		if ((_selectedItem < kItemLimit || _selectedItem == kSelectItem) && (_buttonMask & 1 << kButtonInventory))
			showInventory();
		return true;
	}
	if (_panelMode == kPanelNews) {
		if (_interface.isResumeButton(pos, kButtonResumeRight))
			resumeNews();
		return true;
	}
	if (_panelMode != kPanelNone && _interface.isResumeButton(pos)) {
		closePanel();
		return true;
	}
	if (_panelMode == kPanelScraps) {
		clickScraps(pos);
		return true;
	}
	if (_panelMode == kPanelCombine && Common::Rect(kWindowX, kWindowY, kWindowX + kWindowWidth, kWindowY + kWindowHeight).contains(pos)) {
		clickCombine(pos);
		return true;
	}
	return false;
}

void UAKMGame::moveToButton(uint direction) {
	// 0x1a1bf: the arrow keys move the pointer to the next button that is on.
	const byte start = _place, flag = 1 << direction;
	setButtons(buttonMask());
	uint tries = kPlaceTries;
	for (; tries; tries--) {
		const byte last = _place;
		_place = _exe.u8(kButtonPlaces + last * kPlaceSize + 4 + direction);
		if (placeOn(_place))
			break;
		uint i = 0;
		for (; i < kOtherPlaceCount; i++) {
			const uint32 entry = kOtherPlaces + i * 3;
			if (_exe.u8(entry) == last && _exe.u8(entry + 1) == _place && placeOn(_exe.u8(entry + 2)))
				break;
		}
		if (i < kOtherPlaceCount) {
			_place = _exe.u8(kOtherPlaces + i * 3 + 2);
			break;
		}
	}
	if (!tries)
		_place = start;
	for (uint i = 0; i < kPlaceReturnCount; i++) {
		const uint32 entry = kPlaceReturns + i * 3;
		if (_exe.u8(entry) == start && _exe.u8(entry + 1) == _place && (_exe.u8(entry + 2) & flag)) {
			_place = start;
			break;
		}
	}
	Common::Point pos;
	if (_interface.buttonPlace(_place, pos))
		_engine->setMousePos(pos);
}

bool UAKMGame::placeOn(byte place) const {
	switch (place) {
	case kPanelPlace:
	case kPanelPlace + 1:
		return _interface.mainButtonOn(kButtonPanel, _buttonMask);
	case kInventoryPlace:
		return _interface.mainButtonOn(kButtonInventory, _buttonMask);
	case kButtonResume:
		return _panelMode != kPanelNone && _panelMode != kPanelNews;
	case kButtonResumeRight:
		return _panelMode == kPanelNews;
	default:
		return place <= kButtonHelp && _interface.mainButtonOn(place, _buttonMask);
	}
}

void UAKMGame::putBackItem() {
	// 0x1a842: the right mouse button
	if (_panelMode != kPanelCombine || _combineItem == kNoItem)
		return;
	_combineItem = kNoItem;
	_interface.setCursor(Interface::kCursorArrow);
	_redraw = true;
}

bool UAKMGame::pressKey(Common::KeyCode key) {
	setButtons(buttonMask());
	switch (key) {
	case Common::KEYCODE_ESCAPE: // 0x1aba4, 0x1b3a4, 0x1b74d and 0x1b079
		if (_panelMode == kPanelNews)
			resumeNews();
		else
			closePanel();
		return true;
	case Common::KEYCODE_UP:
		moveToButton(0);
		return true;
	case Common::KEYCODE_DOWN:
		moveToButton(1);
		return true;
	case Common::KEYCODE_LEFT:
		moveToButton(2);
		return true;
	case Common::KEYCODE_RIGHT:
		moveToButton(3);
		return true;
	case Common::KEYCODE_F2:
	case Common::KEYCODE_F3:
	case Common::KEYCODE_F4: // 0x1b8e3
		if (_room && _panelMode == kPanelNone) {
			_detail = 2 - (key - Common::KEYCODE_F2);
			_redraw = true;
		}
		return true;
	default:
		break;
	}
	if (key >= Common::KEYCODE_0 && key <= Common::KEYCODE_9) {
		// 0x1b916
		_walkWindow = key == Common::KEYCODE_0 ? 9 : key - Common::KEYCODE_1;
		chooseWindow();
		if (_room)
			setRoomWindow(_window);
		_redraw = true;
		return true;
	}
	// 0x892b0
	static const struct {
		Common::KeyCode key;
		byte button;
	} keys[] = {
		{ Common::KEYCODE_i, kButtonInventory }, { Common::KEYCODE_u, kButtonUse },
		{ Common::KEYCODE_RETURN, kButtonCombine }, { Common::KEYCODE_EQUALS, kButtonCombine },
		{ Common::KEYCODE_e, kButtonExamine }, { Common::KEYCODE_h, kButtonHint }, { Common::KEYCODE_n, kButtonHint },
		{ Common::KEYCODE_x, kButtonText }, { Common::KEYCODE_F5, kButtonText }, { Common::KEYCODE_v, kButtonTravel }, { Common::KEYCODE_p, kButtonPanel },
		{ Common::KEYCODE_a, kButtonChoiceA }, { Common::KEYCODE_b, kButtonChoiceB }, { Common::KEYCODE_c, kButtonChoiceC },
		{ Common::KEYCODE_PAGEUP, kButtonScrollUp }, { Common::KEYCODE_PAGEDOWN, kButtonScrollDown },
		{ Common::KEYCODE_MINUS, kButtonTextUp }, { Common::KEYCODE_KP_MINUS, kButtonTextUp },
		{ Common::KEYCODE_PLUS, kButtonTextDown }, { Common::KEYCODE_KP_PLUS, kButtonTextDown },
		{ Common::KEYCODE_SLASH, kButtonHelp }, { Common::KEYCODE_F1, kButtonHelp }
	};
	for (uint i = 0; i < ARRAYSIZE(keys); i++) {
		if (keys[i].key != key)
			continue;
		if (_interface.mainButtonOn(keys[i].button, _buttonMask))
			pressButton(keys[i].button);
		return true;
	}
	return false;
}

void UAKMGame::waitButtons(byte button, byte other) {
	// The original waits for its timer interrupt, which moves the buttons.
	if (_fullscreen || _screen.isBlack()) {
		_interface.finishButtons();
		return;
	}
	_engine->showMouse(false);
	while (!_engine->shouldQuit() && (_interface.isMoving(button) || _interface.isMoving(other))) {
		_engine->waitTicks(1);
		animateButtons();
	}
	_engine->showMouse(true);
}

void UAKMGame::waitAnimated(uint ticks) {
	for (uint i = 0; i < ticks && !_engine->shouldQuit(); i++) {
		_engine->waitTicks(1);
		animateButtons();
	}
}

void UAKMGame::animatePress(byte button) {
	// 0x18ce8
	_interface.pressButton(button, false);
	waitAnimated(kPressTicks);
	_interface.selectButton(button);
	waitButtons(button, button);
}

void UAKMGame::animatePending() {
	// The panels open before their button moves.
	const byte button = _pendingPress;
	_pendingPress = kButtonNone;
	if (button == kButtonNone)
		return;
	setButtons(buttonMask());
	animatePress(button);
}

void UAKMGame::animateScroll(byte button, byte other) {
	// 0x1a972: the button goes down only when it stays on.
	redrawNow();
	if (_interface.mainButtonOn(button, _buttonMask))
		_interface.pressButton(button, true);
	waitButtons(button, other);
}

void UAKMGame::redrawNow() {
	_redraw = false;
	updateButtons();
	drawInterface();
	_screen.present(_room ? "room" : "character");
}

void UAKMGame::pressButton(byte button) {
	// The handlers of the table at 0x88c8a.
	_place = button == kButtonPanel ? (byte)kPanelPlace : button;
	switch (button) {
	case kButtonHint:
	case kButtonHelp:
	case kButtonTravel:
	case kButtonUse:
	case kButtonChoiceA:
	case kButtonChoiceB:
	case kButtonChoiceC:
		animatePress(button);
		break;
	case kButtonCombine:
	case kButtonExamine:
		_pendingPress = button;
		break;
	default:
		break;
	}
	switch (button) {
	case kButtonPanel:
		_engine->gamePanel();
		_redraw = true;
		break;
	case kButtonHint:
		showHelp(true);
		break;
	case kButtonHelp:
		showHelp(false);
		break;
	case kButtonText: { // 0x1b995
		const bool on = _textOn;
		_textOn = false;
		setButtons(buttonMask());
		_interface.pressButton(kButtonText, false);
		waitButtons(kButtonText, kButtonText);
		_textOn = !on;
		redrawNow();
		waitButtons(kButtonTextUp, kButtonTextDown);
		break;
	}
	case kButtonTravel:
		waitAnimated(kTravelTicks);
		travel(true);
		break;
	case kButtonUse: // 0x1bd76: a second time it stays on.
		if (!_useItem) {
			_useItem = true;
			closePanel();
		}
		_label = kNoLabel;
		break;
	case kButtonCombine:
		combine();
		_pendingPress = kButtonNone;
		break;
	case kButtonExamine:
		examine();
		_pendingPress = kButtonNone;
		break;
	case kButtonInventory: // 0x1af59
		if (_list == GameState::kInventoryList) {
			showInventory();
			_interface.pressButton(kButtonInventory, true);
			waitButtons(kButtonInventory, kButtonInventory);
		} else {
			showInventory();
			redrawNow();
			animatePress(kButtonInventory);
		}
		_redraw = true;
		break;
	case kButtonScrollUp:
	case kButtonScrollDown: {
		byte &top = _state.u8(_list + 1);
		if (button == kButtonScrollUp)
			top = top > kListLines ? top - kListLines : 0;
		else
			top += kListLines;
		animateScroll(button, button == kButtonScrollUp ? kButtonScrollDown : kButtonScrollUp);
		break;
	}
	case kButtonTextUp:
		_textTop = _textTop > kTextPage ? _textTop - kTextPage : 0;
		animateScroll(kButtonTextUp, kButtonTextDown);
		break;
	case kButtonTextDown:
		_textTop += kTextPage;
		animateScroll(kButtonTextDown, kButtonTextUp);
		break;
	case kButtonChoiceA:
		if (_state.u8(GameState::kMapButton) & 1)
			offerItem();
		else if (_state.u8(GameState::kTopicsButton) & 1)
			askTopic();
		else
			makeChoice(1);
		break;
	case kButtonChoiceB:
		if ((_state.u8(GameState::kTopicsButton) & 1) && (_state.u8(GameState::kMapButton) & 1))
			askTopic();
		else
			makeChoice(2);
		break;
	case kButtonChoiceC:
		makeChoice(3);
		break;
	default:
		break;
	}
}

// Conversations

void UAKMGame::makeChoice(byte choice) {
	_choice = choice;
	_choiceMade = true;
}

void UAKMGame::offerItem() {
	// 0x1a654
	closePanel();
	if (_selectedItem >= kItemLimit) {
		_state.u8(GameState::kInventoryList + 2) = kNoItem;
		showInventory();
		_selectedItem = kSelectItem;
	} else {
		_state.u8(0xb7901) = _selectedItem;
		makeChoice(7);
	}
}

void UAKMGame::askTopic() {
	// 0x1a467
	if (!_askTopics) {
		_askTopics = true;
		_state.u8(GameState::kInventoryList + 2) = kNoItem;
		_state.u8(GameState::kTopicList + 2) = kNoItem;
		if (_list != GameState::kTopicList) {
			_list = GameState::kTopicList;
			_state.u8(_list + 1) = 0;
		}
		_useItem = false;
		closePanel();
	}
	_selectedItem = kAskTopic;
	_redraw = true;
}

void UAKMGame::drawChoices() {
	// 0x14ed8 and 0x14e2b: these are drawn without the overlap of the other text.
	static const struct {
		int x, y, width;
	} places[kChoiceCount] = { { 424, 379, 178 }, { 429, 416, 188 }, { 434, 455, 198 } };
	const byte map = _state.u8(GameState::kMapButton) & 1, topics = _state.u8(GameState::kTopicsButton) & 1;
	for (uint i = 0; i < kChoiceCount; i++) {
		if (!(_choiceBits & 1 << i) || !(_buttonMask & 1 << (kButtonChoiceA + i)))
			continue;
		const byte *colors = choiceColors;
		if (i == 0 && map)
			colors = inventoryColors;
		else if (i == 0 && topics)
			colors = topicColors;
		const Common::Array<Common::String> lines = wrapText(_choices[i], places[i].width, 1);
		int y = places[i].y - (lines.size() > 1 ? 6 : 0);
		for (uint j = 0; j < lines.size(); j++, y += kListLineHeight)
			_screen.drawText(lines[j], places[i].x, y, colors, 1);
	}
}

void UAKMGame::dimChoices() {
	// 0x19ce8 and 0x14dc7
	if (!_choiceBits)
		return;
	setButtons(buttonMask());
	_interface.dimChoices();
}

void UAKMGame::choices() {
	// Opcode B4: 0x18df4
	_returnPosition = _opcodeStart;
	_choiceBits = 0;
	for (uint i = 0; i < kChoiceCount; i++) {
		_choices[i] = fetchString();
		if (!_choices[i].empty())
			_choiceBits |= 1 << i;
	}
	const uint32 position = _position;
	if (_list == GameState::kTopicList)
		_state.u8(_list + 2) = kNoItem;
	if (_state.u8(GameState::kMapButton) & 1) {
		_state.u8(GameState::kInventoryList + 2) = kNoItem;
		_selectedItem = kNoItem;
	}
	_choiceMade = false;
	_redraw = true;
	_interface.setCursor(Interface::kCursorArrow);
	_engine->clearInput();
	const uint scene = _sceneCount;
	_waiting = true;
	while (!_choiceMade && !_engine->shouldQuit() && !_gameOver) {
		frame();
		Common::Point pos;
		if (_engine->takeClick(pos))
			clickInterface(pos);
		else if (_engine->takeRightClick())
			putBackItem();
		else if (_engine->hasKey())
			pressKey(_engine->takeKey());
		if (!_choiceMade)
			_engine->waitTicks(1);
		checkLoad();
		if (scene != _sceneCount) {
			_waiting = false;
			_runScript = false;
			return; // The position is in the script of the new scene.
		}
	}
	_waiting = false;
	closePanel();
	_engine->showMouse(false);
	_engine->clearInput();
	_choiceBits = 0;
	if ((_selectedItem == kAskTopic && _choice == 4) || _selectedItem == kSelectItem)
		_selectedItem = kNoItem;
	_position = position;
	_redraw = true;
	if (!_engine->shouldQuit())
		frame();
}

// Examine and combine

void UAKMGame::openPanel(PanelMode mode) {
	if (_panelMode == kPanelNone) {
		_screen.pushPalette();
		_panelWindow.resize(kWindowWidth * kWindowHeight);
		copyWindow(_panelWindow.data(), false);
	}
	_panelMode = mode;
	_useItem = false;
	_interface.setIcons(0);
	_interface.setCursor(Interface::kCursorArrow);
	if (_list == GameState::kTopicList || mode == kPanelCombine) {
		_askTopics = false;
		_list = GameState::kInventoryList;
	}
	if (_selectedItem == kAskTopic || _selectedItem == kSelectItem)
		_selectedItem = kNoItem;
	_text.clear();
	_textTop = 0;
	_redraw = true;
	animatePending();
}

void UAKMGame::closePanel() {
	// 0x1aba4
	if (_panelMode == kPanelNone)
		return;
	_panelMode = kPanelNone;
	_combineItem = kNoItem;
	_text.clear();
	_textTop = 0;
	_screen.fadeOut(kSceneColor, kSceneColorCount, kPanelFadeStep);
	_screen.popPalette();
	copyWindow(_panelWindow.data(), true);
	_panelWindow.clear();
	_interface.setCursor(Interface::kCursorArrow);
	_label = kNoLabel;
	_redraw = false;
	updateButtons();
	drawInterface();
	_screen.updatePalette(0, kSceneColor);
	_screen.fadeIn(kSceneColor, kSceneColorCount, kPanelFadeStep, "panel-fade");
	_engine->clearInput();
}

void UAKMGame::clearWindow() {
	// 0x1c33d: the movies of two characters are a row higher.
	const uint16 character = _state.u16(0xb77f4);
	const int rows = kWindowHeight + (_state.u8(GameState::kInCharacter) && (character == 0x3a || character == 0x3b));
	_screen.fillRect(Common::Rect(kWindowX, kWindowY, kWindowX + kWindowWidth, kWindowY + rows));
}

void UAKMGame::copyWindow(byte *data, bool toScreen) {
	for (int y = 0; y < kWindowHeight; y++, data += kWindowWidth) {
		byte *row = (byte *)_screen.surface().getBasePtr(kWindowX, kWindowY + y);
		if (toScreen)
			memcpy(row, data, kWindowWidth);
		else
			memcpy(data, row, kWindowWidth);
	}
}

void UAKMGame::addPoints(uint32 table, byte id) {
	for (uint32 entry = table; _exe.u8(entry) != 0xff; entry += 2) {
		if (_exe.u8(entry) == id)
			_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) + _exe.u8(entry + 1));
	}
}

void UAKMGame::addExaminePoints(byte item) {
	// 0x1f85d: points for the first time.
	byte &seen = _state.u8(0xb7b6f + item / 8);
	if (!(seen & 1 << (item & 7))) {
		seen |= 1 << (item & 7);
		addPoints(kExaminePoints, item);
	}
}

void UAKMGame::scoreBit(uint16 bit) {
	// 0x2385c
	const uint32 index = bit * 2;
	byte &bits = _state.u8(GameState::kScoreBits + index / 8);
	const byte mask = 1 << (index & 7);
	if (!(bits & mask)) {
		bits |= mask;
		_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) + 1);
		markHints(bit);
	}
	for (uint i = 0; i < kLinkedScoreCount; i++) {
		if (_exe.u16(kLinkedScores + i * 4) != bit)
			continue;
		const uint32 linked = _exe.u16(kLinkedScores + i * 4 + 2) * 2;
		byte &other = _state.u8(GameState::kScoreBits + linked / 8);
		if (!(other & 1 << (linked & 7))) {
			other |= 1 << (linked & 7);
			_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) + 1);
		}
	}
	_redraw = true;
}

void UAKMGame::markHints(uint16 bit) {
	// 0x238b0
	for (uint32 entry = kLinkedHints; _exe.u16(entry) != 0xffff;) {
		const bool found = _exe.u16(entry) == bit;
		for (entry += 2; _exe.u8(entry) != 0xff; entry++) {
			if (found && !_state.u8(GameState::kB7c52 + _exe.u8(entry)))
				_state.u8(GameState::kB7c52 + _exe.u8(entry)) = 1;
		}
		entry++;
	}
}

void UAKMGame::examine() {
	// 0x1aa2d and 0x1f4dc
	const byte item = _selectedItem;
	switch (item) {
	case 0x5e:
		openNews();
		return;
	case 0x21:
	case 0x39:
	case 0x8b:
		openScraps();
		return;
	case 0x5f:
		cryptogram();
		return;
	default:
		break;
	}
	if (_examine.empty()) {
		Common::File file;
		Common::ScopedPtr<Common::SeekableReadStream> stream(file.open("EXAM.LZ") ? unpackBlock(file) : nullptr);
		if (!stream)
			error("Cannot read EXAM.LZ");
		_examine = readAll(*stream);
	}
	const uint32 size = READ_LE_UINT32(_examine.data());
	const uint32 offset = 4 + item * size;
	if (size < 19 || offset + size > _examine.size())
		error("EXAM.LZ has no item %u", item);
	const byte *data = &_examine[offset]; // As at 0x8a3d9.
	const byte newItems[] = { data[0], data[1] };
	const byte flag = data[2], flagValue = data[3];
	const byte topics[] = { data[4], data[5] };
	const byte locations[] = { data[6], data[7] };
	const byte disc = data[8], element = data[9];
	const uint32 textOffset = READ_LE_UINT32(data + 10);
	const byte flags = data[14], ticks = data[15];
	const uint16 score = READ_LE_UINT16(data + 17);

	openPanel(kPanelExamine);
	if (textOffset < _examine.size()) {
		Common::String text;
		for (uint32 i = textOffset; i < _examine.size() && _examine[i]; i++)
			text += (char)_examine[i];
		_textForced = (flags & 8) != 0;
		showText(text, 0);
	}
	_screen.fadeOut(kSceneColor, kSceneColorCount, kPanelFadeStep);
	clearWindow();
	_redraw = false;
	updateButtons();
	drawInterface();
	_screen.present("examine");

	const Common::Path name(Common::String::format("EXAM0%02x.AP", disc));
	APArchive archive;
	if (!archive.open(name))
		error("Cannot open %s for item %u", name.toString().c_str(), item);
	if (flags & 1) {
		Common::ScopedPtr<Common::SeekableReadStream> stream(archive.createStream(element));
		if (!stream)
			error("No movie %u in %s", element, name.toString().c_str());
		_engine->showMouse(false);
		playMovieStream(stream.release(), false, kExamineX, kExamineY, ticks, kSceneColor);
	} else if (flags & 2) {
		Common::ScopedPtr<Common::SeekableReadStream> palette(archive.createStream(element));
		if (palette) {
			const Common::Array<byte> colors = readAll(*palette);
			for (uint i = kSceneColor * 3; i < MIN<uint>(colors.size(), 768); i++)
				_screen.palette()[i] = colors[i];
		}
	}
	if (flags & 2) {
		Common::ScopedPtr<Common::SeekableReadStream> stream(archive.createStream(element + 1));
		if (stream) {
			const Common::Array<byte> pixels = readAll(*stream);
			if (pixels.size() < kExamineWidth * kExamineHeight)
				error("Bad picture %u in %s", element + 1, name.toString().c_str());
			for (int y = 0; y < kExamineHeight; y++)
				memcpy(_screen.surface().getBasePtr(kExamineX, kExamineY + y), &pixels[y * kExamineWidth], kExamineWidth);
		}
	}
	_screen.present("examine-picture");
	if (!(flags & 1))
		_screen.fadeIn(kSceneColor, kSceneColorCount, 4, "examine-fade");
	_engine->showMouse(true);

	addExaminePoints(item);
	uint others = 0, added = 0;
	for (uint i = 0; i < ARRAYSIZE(newItems); i++) {
		if (newItems[i] == item)
			continue;
		others++;
		if (newItems[i] == kNoItem)
			continue;
		setListItem(GameState::kInventoryList, GameState::kItems, newItems[i], 1);
		added++;
	}
	if (others == 2) {
		setListItem(GameState::kInventoryList, GameState::kItems, item, 2);
		added++;
	}
	if (flag != 0xff)
		_state.u8(GameState::kFlags + flag) = flagValue;
	for (uint i = 0; i < ARRAYSIZE(topics); i++) {
		if (topics[i] != 0xff)
			setListItem(GameState::kTopicList, GameState::kTopics, topics[i], 1);
	}
	for (uint i = 0; i < ARRAYSIZE(locations); i++) {
		if (locations[i] != 0xff)
			_state.u8(GameState::kB7f3f + locations[i]) = 1;
	}
	if (score != 0xffff)
		scoreBit(score);
	_selectedItem = newItems[0];
	if (added)
		_state.u8(GameState::kInventoryList + 2) = _selectedItem;
	_redraw = true;
}

void UAKMGame::combine() {
	// 0x1a77e
	if (_panelMode == kPanelCombine) {
		animatePending();
		return;
	}
	openPanel(kPanelCombine);
	_screen.fadeOut(kSceneColor, kSceneColorCount, kPanelFadeStep);
	_combineItem = kNoItem;
	Element element;
	element.file = kInventoryFile;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	if (!stream)
		error("INV.AP has no colours");
	const Common::Array<byte> colors = readAll(*stream);
	for (uint i = kItemColors * 3; i < MIN<uint>(colors.size(), 768); i++)
		_screen.palette()[i] = colors[i];
	_redraw = false;
	clearWindow();
	updateButtons();
	drawInterface();
	_screen.updatePalette(kItemColors, kItemColorCount);
	_screen.fadeIn(kSceneColor, kSceneColorCount, kPanelFadeStep, "combine-fade");
}

void UAKMGame::drawCombine() {
	// 0x28a59
	clearWindow();
	const uint32 list = GameState::kInventoryList;
	const uint top = _state.u8(list + 1);
	for (uint i = 0; i < kGridBoxCount && top + i < _state.u8(list); i++) {
		const byte id = _state.u8(list + 5 + top + i);
		if (id == _combineItem)
			continue;
		Element element;
		element.file = kInventoryFile;
		element.element = id + 2;
		Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
		if (!stream)
			continue;
		const Common::Array<byte> sprite = readAll(*stream);
		const uint32 box = kGridBoxes + i * 8;
		_screen.drawSprite(sprite.data(), sprite.size(), _exe.u16(box), _exe.u16(box + 4));
	}
}

void UAKMGame::clickCombine(const Common::Point &pos) {
	const uint32 list = GameState::kInventoryList;
	byte id = kNoItem;
	for (uint i = 0; i < kGridBoxCount && _state.u8(list + 1) + i < _state.u8(list); i++) {
		const uint32 box = kGridBoxes + i * 8;
		if (pos.x >= _exe.u16(box) && pos.x <= _exe.u16(box + 2) && pos.y >= _exe.u16(box + 4) && pos.y <= _exe.u16(box + 6))
			id = _state.u8(list + 5 + _state.u8(list + 1) + i);
	}
	_redraw = true;
	if (_combineItem == kNoItem) {
		if (id == kNoItem)
			return;
		_combineItem = id;
		_selectedItem = id;
		_state.u8(list + 2) = id;
		_interface.setCursor(Interface::kCursorUseItem);
		return;
	}
	const byte first = _combineItem;
	_combineItem = kNoItem;
	_interface.setCursor(Interface::kCursorArrow);
	if (id != kNoItem)
		combineItems(id, first);
}

void UAKMGame::combineItems(byte first, byte second) {
	const uint32 list = GameState::kInventoryList;
	const byte low = MIN(first, second), high = MAX(first, second);
	for (uint i = 0; i < kRecipeCount; i++) {
		const uint32 recipe = kRecipes + i * 3;
		if (_exe.u8(recipe) != low || _exe.u8(recipe + 1) != high)
			continue;
		const byte result = _exe.u8(recipe + 2);
		setListItem(list, GameState::kItems, low, 2);
		setListItem(list, GameState::kItems, high, 2);
		setListItem(list, GameState::kItems, result, 1);
		_selectedItem = result;
		_state.u8(list + 2) = result;
		addPoints(kCombinePoints, result);
		for (uint32 entry = kCombineScores; _exe.u8(entry) <= result; entry += 3) { // 0x287a6
			if (_exe.u8(entry) != result)
				continue;
			scoreBit(_exe.u16(entry + 1));
			if (result == 0x5f)
				_state.u8(GameState::kScoreBits + kScoreTwice / 8) |= 1 << (kScoreTwice & 7);
			break;
		}
		return;
	}
}

// The travel screen

void UAKMGame::closeArea(Common::Rect area) {
	// 0x391c4 and 0x3969a: a frame for each 1/120 s.
	for (uint step = 0; area.width() > 2 && area.height() > 2 && !_engine->shouldQuit(); step++) {
		_screen.surface().frameRect(area, 0);
		area.grow(-1);
		if (step & 1) {
			_screen.present("travel-wipe");
			_engine->waitTicks(1);
			animateButtons();
		}
	}
}

void UAKMGame::travel(bool canExit) {
	// 0x390fc
	int location = -1, sublocation = -1;
	int current = -1;
	if (_state.u8(GameState::kInCharacter)) {
		const uint16 character = _state.u16(GameState::kCharacter);
		current = (int8)_exe.u8(kCharacterLocations + character);
		if (character == 0x26) {
			_state.setU16(GameState::kRoom, 0x21);
			current = (int8)_exe.u8(kRoomLocations + 0x21);
		}
	} else {
		current = (int8)_exe.u8(kRoomLocations + _state.u16(GameState::kRoom));
	}

	APArchive travelFile, map;
	Common::ScopedPtr<Common::SeekableReadStream> mapStream(travelFile.open("TRAVEL.AP") ? travelFile.createStream(0) : nullptr);
	if (!mapStream || !map.open(mapStream.get(), DisposeAfterUse::NO))
		error("Cannot read TRAVEL.AP");
	Common::Array<Common::Array<byte> > parts;
	for (uint i = 0; i < map.size(); i++) {
		Common::ScopedPtr<Common::SeekableReadStream> stream(map.createRawStream(i));
		parts.push_back(stream ? readAll(*stream) : Common::Array<byte>());
	}
	if (parts.size() < 7 || parts[0].size() < 768)
		error("TRAVEL.AP has no map");
	#define DRAW_PART(index, x, y) _screen.drawSprite(parts[index].data(), parts[index].size(), x, y)

	closePanel();
	_selectedItem = kNoItem;
	_useItem = false;
	_interface.setIcons(0);
	_interface.setCursor(Interface::kCursorArrow);
	clearText();
	updateButtons();
	_interface.setButtons(0, 0);
	if (_screen.isBlack())
		_interface.finishButtons();
	_screen.pushPalette();
	if (!_screen.isBlack())
		drawInterface(false);
	_engine->showMouse(false);

	// The window closes to its middle.
	closeArea(Common::Rect(kWindowX, kWindowY, 0x1b7 + 1, 0x14c + 1));
	if (_engine->shouldQuit())
		return;
	for (uint i = 0x18; i < 0x18 + 0x108; i++)
		_screen.palette()[i] = parts[0][i] >> 2;
	_screen.updatePalette(8, 0x58);
	// The map is higher than the window, where the original cuts it.
	Common::Array<byte> below(640 * 8);
	memcpy(below.data(), _screen.surface().getBasePtr(0, kWindowY + kWindowHeight), below.size());
	DRAW_PART(1, kWindowX, kWindowY);
	memcpy(_screen.surface().getBasePtr(0, kWindowY + kWindowHeight), below.data(), below.size());
	if (canExit)
		DRAW_PART(4, 0x163, 0x13a);
	const uint32 known = GameState::kB7f3f;
	for (uint i = 1; i <= 0x10; i++) {
		if (!_state.u8(known + i))
			continue;
		const Common::Array<Common::Array<byte> > info = travelParts(i);
		if (!info.empty())
			_screen.drawSprite(info[0].data(), info[0].size(), _exe.u16(kLocationNames + i * 11), _exe.u16(kLocationNames + i * 11 + 2));
	}
	drawTravelInfo(location, sublocation, true);
	_screen.present("travel");
	if (_screen.isBlack())
		_screen.fadeIn();
	_engine->showMouse(true);
	_engine->clearInput();

	byte room = 0xff, character = 0xff;
	bool leave = false, marker = false;
	uint ticks = 0;
	while (!leave && !_engine->shouldQuit()) {
		_engine->waitTicks(1);
		if (++ticks >= kBlinkTicks) {
			ticks = 0;
			marker = !marker;
			drawTravelMarker(location, sublocation, marker);
		}
		Common::Point pos;
		if (!_engine->takeClick(pos))
			continue;
		_engine->clearInput();
		uint32 target = 0xffffffff;
		for (uint32 spot = kTravelHotspots; _exe.u8(spot) == 0xfe; spot += 14) {
			if (pos.y >= (int16)_exe.u16(spot + 2) && pos.y <= (int16)_exe.u16(spot + 4) &&
					pos.x >= (int16)_exe.u16(spot + 6) && pos.x <= (int16)_exe.u16(spot + 8)) {
				target = _exe.u32(spot + 10);
				break;
			}
		}
		if (target == 0xffffffff)
			continue;
		ticks = 0;
		marker = false;
		drawTravelMarker(location, sublocation, false);
		if (target == 0x81) {
			if (!canExit)
				continue;
			DRAW_PART(5, 0x163, 0x13a);
			_screen.present("travel-exit");
			_engine->waitTicks(8);
			leave = true;
		} else if (target == 0x80) {
			if (location < 0)
				continue;
			DRAW_PART(3, 0x12, 0x13a);
			_screen.present("travel-go");
			_engine->waitTicks(8);
			DRAW_PART(2, 0x12, 0x13a);
			_screen.present("travel-go");
			const uint destination = sublocation >= 0 ? kFirstSublocation + sublocation : location;
			const byte movie = current >= 0 ? _exe.u8(kTravelMovies + current * kTravelRow + destination) : 0;
			if (movie) {
				_engine->showMouse(false);
				Element element;
				element.file = kTravelMovieFile;
				element.element = movie;
				// 0x3969a
				const Common::Rect area(0x1c5, 0, 0x27f + 1, 0xb4 + 1);
				closeArea(area);
				playMovie(element, false, 0x1c5, 3, 6, 0x60);
				closeArea(area);
				drawTravelInfo(location, sublocation, false);
				_screen.present("travel");
				_engine->showMouse(true);
			}
			room = _exe.u8(kTravelTargets + destination * 2);
			character = _exe.u8(kTravelTargets + destination * 2 + 1);
			leave = room != 0xff || character != 0xff;
		} else if (target < 0x28) {
			if (target == 6 && _state.u8(known + 6) != 1)
				target = 2;
			if (target == 2 && _state.u8(known + 2) != 1)
				target = 6;
			if (target == 0xa && _state.u8(known + 0xa) != 1)
				target = 3;
			if (target == 3 && _state.u8(known + 3) != 1)
				target = 0xa;
			if (!_state.u8(known + target))
				continue;
			sublocation = -1;
			location = target;
			DRAW_PART(2, 0x12, 0x13a);
			drawTravelInfo(location, sublocation, true);
			_screen.present("travel");
		} else {
			uint index = target - 0x28;
			if (location == 8)
				index += 8;
			else if (location == 9)
				index += 0xc;
			else if (location == 0xd)
				index += 0x11;
			else if (location != 1)
				continue;
			if (!_state.u8(known + kFirstSublocation + index))
				continue;
			sublocation = index;
			drawTravelInfo(location, sublocation, true);
			_screen.present("travel");
		}
	}
	#undef DRAW_PART
	_engine->clearInput();
	if (_engine->shouldQuit())
		return;
	if (room == 0xff && character == 0xff) {
		_screen.fadeOut();
		_screen.popPalette();
		_screen.clear();
		_label = kNoLabel;
		_redraw = true;
		return;
	}
	_screen.fadeOut();
	_screen.popPalette();
	_screen.clear();
	goTo(room, character);
}

void UAKMGame::goTo(byte room, byte character) {
	if (room != 0xff) {
		enterRoom(room, 0);
	} else {
		_state.setU16(GameState::kStartLabel, 0);
		enterCharacter(character);
	}
}

Common::Array<Common::Array<byte> > UAKMGame::travelParts(uint index) {
	Common::Array<Common::Array<byte> > parts;
	Element element;
	element.file = kTravelFile;
	element.element = index;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	APArchive archive;
	if (!stream || !archive.open(stream.get(), DisposeAfterUse::NO))
		return parts;
	for (uint i = 0; i < archive.size(); i++) {
		Common::ScopedPtr<Common::SeekableReadStream> part(archive.createRawStream(i));
		parts.push_back(part ? readAll(*part) : Common::Array<byte>());
	}
	return parts;
}

void UAKMGame::setTravelColors(const Common::Array<byte> &colors) {
	if (colors.size() < 768)
		return;
	for (uint i = 0x120; i < 768; i++)
		_screen.palette()[i] = colors[i] >> 2;
	if (!_screen.isBlack())
		_screen.updatePalette(0x60, 0xa0);
}

void UAKMGame::drawTravelInfo(int location, int sublocation, bool withPicture) {
	// 0x3973e
	_screen.fillRect(Common::Rect(4, 0x170, 0x16f, 0x1e0), 0x10);
	_screen.fillRect(Common::Rect(0x1c5, 0, 0x280, 0xb5), 0x10);
	if (location >= 0) {
		const Common::Array<Common::Array<byte> > parts = travelParts(location);
		if (!parts.empty())
			_screen.drawSprite(parts[0].data(), parts[0].size(), 0xb, 0x175);
		if (sublocation < 0 && parts.size() >= 3) {
			setTravelColors(parts[2]);
			if (withPicture)
				_screen.drawSprite(parts[1].data(), parts[1].size(), 0x1c5, 0);
		}
	}
	Common::Array<byte> box;
	const Common::Array<Common::Array<byte> > map = travelParts(0);
	if (map.size() >= 7)
		box = map[6];
	for (uint i = 0; _exe.u32(kSublocations + i * 4) != 0xffffffff; i++) {
		const uint32 entry = _exe.pointer(kSublocations + i * 4);
		if (location < 0 || _exe.u8(entry + 4) != location || _state.u8(GameState::kB7f3f + kFirstSublocation + i) != 1)
			continue;
		byte colors[] = { 0, 0, 0x0f, 0x0e, 0 };
		if (location == 8) {
			colors[2] = 0x09;
			colors[3] = 0x08;
		} else if (location == 9) {
			colors[2] = 0x2d;
			colors[3] = 0x2e;
		} else if (location == 13) {
			colors[2] = 0x32;
			colors[3] = 0x33;
		}
		const int x = _exe.u16(entry), y = _exe.u16(entry + 2);
		_screen.drawText(_exe.string(entry + 5), x, y, colors);
		_screen.drawSprite(box.data(), box.size(), 0xb6, y);
	}
	if (sublocation >= 0) {
		const Common::Array<Common::Array<byte> > parts = travelParts(kFirstSublocation + sublocation);
		if (parts.size() >= 2) {
			setTravelColors(parts[1]);
			if (withPicture)
				_screen.drawSprite(parts[0].data(), parts[0].size(), 0x1c5, 2);
		}
	}
}

void UAKMGame::drawTravelMarker(int location, int sublocation, bool on) {
	// 0x39a6e
	if (location < 0)
		return;
	const byte color = on ? 0x0b : 0;
	const int x = _exe.u16(kTravelMarkers + location * 5), y = _exe.u16(kTravelMarkers + location * 5 + 2);
	_screen.fillRect(Common::Rect(x, y, x + 5, y + 5), color);
	if (sublocation >= 0) {
		const int line = _exe.u16(_exe.pointer(kSublocations + sublocation * 4) + 2);
		_screen.fillRect(Common::Rect(0xb9, line + 3, 0xbe, line + 8), color);
	}
	_screen.present("travel-marker");
}

// The control file of a player (test_script.cpp): what the screen shows, read only.

Common::String UAKMGame::playerView() {
	Common::String text = Common::String::format("view mode=%s walking=%d waiting=%d fullscreen=%d over=%d panel=%d day=%u points=%u room=%u char=%u",
		_state.u8(GameState::kInCharacter) ? "character" : (_room ? "room" : "none"), _walking, _waiting, _fullscreen, _gameOver,
		(int)_panelMode, _state.u8(0xb7998), _state.u16(GameState::kPoints), _state.u16(GameState::kRoom), _state.u16(GameState::kCharacter));
	if (_room) {
		const RoomPosition &p = _room->position();
		text += Common::String::format(" position=%d,%d,%d,%d,%d", p.x, p.y, p.height, p.pitch, p.angle);
	}
	text += Common::String::format(" label=%d icons=%x cursor=%u useitem=%d selected=%u roomrect=%d,%d,%d,%d buttons=%x",
		_label == Room::kNoLabel ? -1 : (int)_label, _actionBits, _interface.cursor(), _useItem, _selectedItem,
		_roomRect.left, _roomRect.top, _roomRect.right, _roomRect.bottom, _buttonMask);
	text += "\ntext:";
	for (uint i = 0; i < _text.size(); i++)
		text += " " + _text[i];
	if (_state.u8(GameState::kInCharacter)) {
		text += Common::String::format("\nchoices bits=%x", _choiceBits);
		for (uint i = 0; i < kChoiceCount; i++)
			text += Common::String::format(" %c=\"%s\"", 'A' + i, _choices[i].c_str());
	}
	if (_list) {
		const bool topics = _list == GameState::kTopicList;
		const uint count = _state.u8(_list), top = _state.u8(_list + 1);
		text += Common::String::format("\nlist %s count=%u top=%u", topics ? "topics" : "items", count, top);
		for (uint i = 0; i < kListLines && top + i < count; i++) {
			const byte id = _state.u8(_list + 5 + top + i);
			text += Common::String::format("\n  row %u id=%u at=%d,%d \"%s\"", i, id, kListX + 8, kListY + i * kListLineHeight + kListLineHeight / 2,
				_exe.string(_exe.pointer((topics ? kTopicNames : kItemNames) + id * 4)).c_str());
		}
	}
	const uint32 list = GameState::kInventoryList;
	text += "\ninventory:";
	for (uint i = 0; i < _state.u8(list); i++) {
		const byte id = _state.u8(list + 5 + i);
		text += Common::String::format(" %u=\"%s\"", id, _exe.string(_exe.pointer(kItemNames + id * 4)).c_str());
	}
	text += scrapsView();
	text += "\nbuttons:";
	for (uint id = kButtonPanel; id <= kButtonExit; id++) {
		const Common::Rect r = _interface.buttonHotspot(id);
		if (r.isEmpty() || !_interface.mainButtonOn(id, _buttonMask))
			continue;
		text += Common::String::format(" %u/%s=%d,%d", id, Interface::buttonName((ButtonId)id), (r.left + r.right) / 2, (r.top + r.bottom) / 2);
	}
	return text;
}

} // End of namespace TexMurphy
