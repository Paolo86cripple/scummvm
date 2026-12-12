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

#include "texmurphy/interface.h"
#include "texmurphy/ap_archive.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/game.h"
#include "texmurphy/lzw.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

#include "common/endian.h"
#include "common/file.h"
#include "common/memstream.h"
#include "common/ptr.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "graphics/cursorman.h"

namespace TexMurphy {

enum {
	kWidth = 640,
	kHeight = 480,
	kSpriteHeaderSize = 0x10,
	kLayoutRecordSize = 0x13,
	kFirstColor = 8,    // 0x8a48b
	kColorCount = 24,   // 0x8a489
	kCursorColors = 7,
	kPanelX = 465,
	kPanelY = 215,
	kPanelTicks = 2,    // In 1/60 s.
	kPanelHeaderSize = 8,
	kButtonTicks = 2,
	kFrameUnits = 4,    // 0x88bf7 and 0x88bf1, in 1/120 s.
	kButtonOnFrame = 4,
	kIconOnFrame = 1,
	kIconSelectedFrame = 2,
	kCursorCount = 12,
	kCursorTable = 0x99a60,
	kCursorRecordSize = 0x48,
	kCursorFrameCount = 3,
	kCursorStepCount = 4,
	kCursorLoops = 5,
	kCursorPause = 6,
	kCursorSteps = 7,
	kCursorHotspots = 0x99a47,
	kCursorActions = 0x891ca,
	kHintX1 = 4,
	kHintY1 = 368,
	kHintX2 = 365,
	kHintY2 = 479,
	kInteractiveHint = 0x89774,
	kMovementHint = 0x8978c,
	kHintRecordSize = 12,
	kDetailBoxes = 0x8974a,
	kPanelAreaX = 0x1d1,
	kPanelAreaY = 0xd7,
	kPanelAreaWidth = 0xaf,
	kPanelAreaHeight = 0x94,
	kPanelRows = 0x9a100,       // How many rows of the screen come back with each frame.
	kPanelRowCount = 0x32,
	kPanelPlaces = 0x88d4a,
	kPlaceSize = 8,
	kDialogParts = 19,          // In ICONS.LZ.
	kDialogStyles = 0x868fa,
	kDialogStyleSize = 0x1e,
	kDialogButtons = 0x868ca,   // The sprites for the kinds of buttons.
	kDialogButtonSize = 6,
	kDialogButtonWidth = 0x47,
	kDialogTile = 32,
	kDialogTiles = 5,
	kDialogLineHeight = 14,
	kDialogFont = 0x8de2c,
	kDialogYes = 4,
	kExitDialog = 0x9a299,
	kStartDialog = 0x9a2bd,
	kTypeSelected = 6,
	kSelectedFrame = 5 // Extra sprite of a button that is on and selected (0x19f6f).
};

// 0x9a0f8: the buttons of the auxiliary panel.
static const byte panelButtons[] = {
	kButtonClosePanel, kButtonConfig, kButtonCredits, kButtonExit, kButtonIntro, kButtonLoad, kButtonNewGame, kButtonSave
};

// Buttons of the main screen in drawing order (0x88eca).
static const byte mainButtons[] = {
	kButtonInventory, kButtonPanel, kButtonScrollUp, kButtonScrollDown, kButtonUse, kButtonCombine, kButtonExamine, kButtonHint,
	kButtonText, kButtonTravel, kButtonChoiceA, kButtonChoiceB, kButtonChoiceC, kButtonTextUp, kButtonTextDown, kButtonHelp
};

enum {
	kPanelBit = 7,        // The bit of kButtonPanel.
	kStartButtons = 1 << kPanelBit | 1 << kButtonText | 1 << kButtonHelp
};

// The icons of the actions in the order in which they are selected (0x89196),
// with their cursor and their bit for opcode B6 (0x88c3e).
static const struct {
	byte button, cursor, bit;
} iconTable[] = {
	{ 0, 4, 1 }, { 1, 6, 4 }, { 2, 5, 2 }, { 3, 10, 3 }, { 4, 8, 5 }, { 5, 7, 6 }
};

// 0x897ac: text areas that are cleared, as x1, y1, x2, y2 (inclusive).
static const int16 clearedAreas[][4] = {
	{ 452, 0, 637, 184 },   // 1
	{ 418, 369, 609, 399 }, // 4
	{ 422, 405, 623, 436 }, // 5
	{ 428, 444, 638, 477 }  // 6
};

// The frames of moving buttons.
static const byte pressFrames[] = { 4, 3, 2, 1, 2, 3, 4, 0xff }; // 0x88c09
static const byte dimFrames[] = { 4, 3, 2, 1, 0, 0xff };         // 0x88c11
static const byte lightFrames[] = { 0, 1, 2, 3, 4, 0xff };       // 0x88c17
static const byte iconFrames[] = { 0, 1, 0xff };                 // 0x88c1f

// 0x9da47: the item list, eight lines of text.
static const int16 itemListX = 13, itemListY = 376, itemListWidth = 346, itemListLines = 8, itemListLineHeight = 13;

static const struct {
	byte id;
	char key;
	const char *name;
} menuEntries[] = {
	{ kButtonClosePanel, 'c', "CLOSE PANEL" },
	{ kButtonNewGame, 'n', "NEW GAME" },
	{ kButtonLoad, 'l', "LOAD" },
	{ kButtonSave, 's', "SAVE" },
	{ kButtonConfig, 'o', "CONFIG" },
	{ kButtonCredits, 'r', "CREDITS" },
	{ kButtonIntro, 'i', "INTRO" },
	{ kButtonExit, 'e', "EXIT TO DOS" }
};

Interface::Interface(TexMurphyEngine *engine, const ExeData &exe, Screen &screen) : _engine(engine), _exe(exe), _screen(screen),
		_cursor(kCursorArrow), _cursorStep(0), _cursorWait(0), _cursorLoops(0), _cursorPaused(false), _halfTick(false), _on(kStartButtons), _selected(1 << kButtonText),
		_pressed(0), _shownSelected(0) {
	memset(_colors, 0, sizeof(_colors));
}

bool Interface::load() {
	APArchive graphics, panel;
	if (!graphics.open("GRAPHICS.AP") || graphics.size() < 4 || !panel.open("PANEL.AP") || !panel.size())
		return false;

	Common::ScopedPtr<Common::SeekableReadStream> palette(graphics.createStream(0));
	if (!palette || !palette->seek(kFirstColor * 3) ||
			palette->read(_colors + kFirstColor * 3, kColorCount * 3) != kColorCount * 3)
		return false;

	Common::ScopedPtr<Common::SeekableReadStream> picture(graphics.createStream(1));
	if (!picture)
		return false;
	_background = readAll(*picture);
	if (_background.size() < kWidth * kHeight)
		return false;

	Common::ScopedPtr<Common::SeekableReadStream> sprites(graphics.createStream(2));
	Common::ScopedPtr<Common::SeekableReadStream> layout(graphics.createStream(3));
	Common::ScopedPtr<Common::SeekableReadStream> animation(panel.createStream(0)), closing(panel.createStream(1));
	if (!sprites || !layout || !animation || !closing)
		return false;
	_panel = readAll(*animation);
	_panelClose = readAll(*closing);
	return loadSprites(*sprites) && loadLayout(*layout) && loadCursors();
}

bool Interface::loadSprites(Common::SeekableReadStream &stream) {
	APArchive archive;
	if (!archive.open(&stream, DisposeAfterUse::NO))
		return false;
	_sprites.resize(archive.size());
	for (uint i = 0; i < archive.size(); i++) {
		Common::ScopedPtr<Common::SeekableReadStream> sprite(archive.createRawStream(i));
		if (sprite)
			_sprites[i] = readAll(*sprite);
	}
	return true;
}

bool Interface::loadLayout(Common::SeekableReadStream &stream) {
	while (true) {
		const byte id = stream.readByte();
		if (stream.eos() || stream.err())
			return false;
		if (id == 0xff)
			return true;
		byte record[kLayoutRecordSize - 1];
		if (stream.read(record, sizeof(record)) != sizeof(record) || id >= ARRAYSIZE(_buttons))
			return false;
		Button &button = _buttons[id];
		button.present = true;
		button.x = READ_LE_INT16(record);
		button.y = READ_LE_INT16(record + 2);
		button.sprite = record[4];
		button.type = record[5];
		button.cursor = Common::Point(READ_LE_INT16(record + 6), READ_LE_INT16(record + 8));
		const int y1 = READ_LE_INT16(record + 10), y2 = READ_LE_INT16(record + 12);
		const int x1 = READ_LE_INT16(record + 14), x2 = READ_LE_INT16(record + 16);
		if (x1 <= x2 && y1 <= y2)
			button.hotspot = Common::Rect(x1, y1, x2 + 1, y2 + 1);
	}
}

bool Interface::loadCursors() {
	Common::File file;
	if (!file.open("ICONS.LZ"))
		return false;
	Common::ScopedPtr<Common::SeekableReadStream> icons(unpackBlock(file));
	APArchive archive;
	if (!icons || !archive.open(icons.get(), DisposeAfterUse::NO) || archive.size() <= kDialogParts)
		return false;
	Common::ScopedPtr<APArchive> parts(archive.openNested(kDialogParts));
	if (!parts)
		return false;
	_dialogParts.resize(parts->size());
	for (uint i = 0; i < parts->size(); i++) {
		Common::ScopedPtr<Common::SeekableReadStream> part(parts->createRawStream(i));
		if (part)
			_dialogParts[i] = readAll(*part);
	}
	for (uint id = 0; id < kCursorCount; id++) {
		Common::ScopedPtr<Common::SeekableReadStream> element(archive.createRawStream(id));
		if (!element)
			return false;

		// Seven colours, which go to entries 1 to 7 (0x2b65b), then the sprites of the cursor.
		Cursor cursor;
		if (element->read(cursor.colors, sizeof(cursor.colors)) != sizeof(cursor.colors))
			return false;
		const uint frameCount = _exe.u8(cursorAnimation(id) + kCursorFrameCount);
		for (uint i = 0; i < frameCount; i++) {
			element->skip(2);
			cursor.width = element->readUint16LE();
			cursor.height = element->readUint16LE();
			element->skip(kSpriteHeaderSize - 6);
			if (!cursor.width || !cursor.height || cursor.width > 64 || cursor.height > 64)
				return false;
			Common::Array<byte> frame(cursor.width * cursor.height);
			memset(frame.data(), 0, frame.size());
			for (uint y = 0; y < cursor.height; y++) {
				const uint skip = element->readUint16LE(), count = element->readUint16LE();
				if (skip + count > cursor.width || element->read(&frame[y * cursor.width] + skip, count) != count)
					return false;
			}
			cursor.frames.push_back(frame);
		}
		if (cursor.frames.empty())
			return false;
		_cursors.push_back(cursor);
	}
	setCursor(kCursorArrow);
	return true;
}

uint32 Interface::cursorAnimation(byte id) {
	return kCursorTable + id * kCursorRecordSize;
}

void Interface::setCursor(byte id) {
	// 0x2b3ef and 0x2acf4
	const bool same = id == _cursor;
	_cursor = id;
	const byte picture = id < kCursorCount ? id : (byte)kCursorArrow;
	memcpy(_colors + 3, _cursors[picture].colors, kCursorColors * 3);
	memcpy(_screen.palette() + 3, _colors + 3, kCursorColors * 3);
	if (!_screen.isBlack())
		_screen.updatePalette(1, kCursorColors);
	if (!same) {
		_cursorStep = 0;
		_cursorWait = cursorByte(kCursorSteps + 1);
		_cursorLoops = cursorByte(kCursorLoops);
		_cursorPaused = false;
	}
	showCursorFrame();
}

byte Interface::cursorByte(uint offset) const {
	return _exe.u8(cursorAnimation(_cursor < kCursorCount ? _cursor : (byte)kCursorArrow) + offset);
}

void Interface::stepCursor() {
	// 0x2a623, 30 times in a second
	const uint steps = cursorByte(kCursorStepCount);
	_cursorWait = (_cursorWait - 1) & 0xff;
	if (_cursorWait || steps < 2)
		return;
	if (_cursorPaused) {
		_cursorPaused = false;
		_cursorLoops = cursorByte(kCursorLoops);
		_cursorStep = 0;
	} else if (_cursorStep + 1 < steps) {
		_cursorStep++;
	} else {
		_cursorLoops = (_cursorLoops - 1) & 0xff;
		if (!_cursorLoops) {
			_cursorPaused = true;
			_cursorWait = cursorByte(kCursorPause);
			return;
		}
		_cursorStep = 0;
	}
	_cursorWait = cursorByte(kCursorSteps + _cursorStep * 2 + 1);
	showCursorFrame();
}

void Interface::Animation::start(const byte *frames, byte framePeriod, byte wait) {
	// 0x18d7b: from the frame that is shown
	const byte *f = frames;
	while (*f != 0xff && *f != frame)
		f++;
	running = false;
	if (*f == 0xff) {
		frame = f[-1];
	} else if (f[1] != 0xff) {
		next = f;
		period = framePeriod;
		delay = framePeriod + wait;
		running = true;
	}
}

bool Interface::Animation::step() {
	if (!running || --delay)
		return false;
	if (next[1] == 0xff) {
		running = false;
		return true;
	}
	frame = *++next;
	delay = next[1] == 0xff ? 1 : period;
	return true;
}

void Interface::Animation::finish() {
	// 0x18d19
	while (running)
		step();
}

void Interface::pressButton(byte id, bool select) {
	if (select)
		selectButton(id);
	_animations[id].start(pressFrames, kFrameUnits);
}

void Interface::showCursorFrame() {
	const byte picture = _cursor < kCursorCount ? _cursor : (byte)kCursorArrow;
	const Cursor &cursor = _cursors[picture];
	const uint frame = _exe.u8(cursorAnimation(picture) + kCursorSteps + _cursorStep * 2);
	if (frame < cursor.frames.size())
		CursorMan.replaceCursor(cursor.frames[frame].data(), cursor.width, cursor.height,
			_exe.u8(kCursorHotspots + picture * 2), _exe.u8(kCursorHotspots + picture * 2 + 1), 0);
}

byte Interface::cursorAction() const {
	return _cursor <= kCursorUseItem ? _exe.u8(kCursorActions + _cursor) : (byte)kNoAction;
}

void Interface::setIcons(uint16 actionBits) {
	_heldIcon = -1;
	for (uint i = 0; i < kIconCount; i++) {
		_icons[i].on = (actionBits & (1 << iconTable[i].bit)) != 0;
		_icons[i].animation.start(_icons[i].on ? iconFrames : dimFrames, 1);
	}
}

bool Interface::isIconOn(byte cursor) const {
	for (uint i = 0; i < kIconCount; i++) {
		if (_icons[i].on && iconTable[i].cursor == cursor)
			return true;
	}
	return false;
}

void Interface::setButtons(uint32 on, uint32 selected) {
	for (uint i = 0; i < ARRAYSIZE(mainButtons); i++) {
		const byte id = mainButtons[i];
		const bool now = mainButtonOn(id, on);
		if (now == mainButtonOn(id, _on))
			continue;
		if (now)
			_animations[id].start(lightFrames, kFrameUnits, kFrameUnits); // 0x18dd4
		else
			_animations[id].start(dimFrames, kFrameUnits); // 0x18d6a
	}
	_on = on;
	_selected = selected;
	_pressed = 0;
}

bool Interface::mainButtonOn(byte button, uint32 on) const {
	return on & 1 << (button == kButtonPanel ? (uint)kPanelBit : button);
}

byte Interface::mainButtonAt(const Common::Point &pos, uint32 on) const {
	for (uint i = 0; i < ARRAYSIZE(mainButtons); i++) {
		if (mainButtonOn(mainButtons[i], on) && _buttons[mainButtons[i]].hotspot.contains(pos))
			return mainButtons[i];
	}
	return kButtonNone;
}

void Interface::finishButtons() {
	for (uint i = 0; i < ARRAYSIZE(mainButtons); i++)
		_animations[mainButtons[i]].finish();
	for (uint i = 0; i < kIconCount; i++)
		_icons[i].animation.finish();
}

void Interface::dimChoices() {
	for (uint i = 1; i < ARRAYSIZE(clearedAreas); i++) {
		const int16 *area = clearedAreas[i];
		_screen.fillRect(Common::Rect(area[0], area[1], area[2] + 1, area[3] + 1));
	}
	while ((isMoving(kButtonChoiceA) || isMoving(kButtonChoiceB) || isMoving(kButtonChoiceC)) && !_engine->shouldQuit()) {
		_engine->waitTicks(1);
		if (!tick())
			continue;
		for (byte id = kButtonChoiceA; id <= kButtonChoiceC; id++)
			drawButton(id, _animations[id].frame);
		_screen.present("choice-buttons");
	}
}

void Interface::drawMainButtons() {
	for (uint i = 0; i < ARRAYSIZE(mainButtons); i++) {
		const byte id = mainButtons[i];
		uint frame = _animations[id].frame;
		if (id == kButtonScrollUp) // The sprites for the arrow up follow those for the arrow down.
			frame += kButtonOnFrame + 1;
		else if (frame == kButtonOnFrame && ((_selected | _pressed) & 1u << id) && _buttons[id].type == kTypeSelected)
			frame = kSelectedFrame;
		drawButton(id, frame);
	}
}

byte Interface::iconCursor(byte cursor) const {
	byte first = kCursorArrow;
	for (uint i = kIconCount; i-- > 0;) {
		if (_icons[i].on)
			first = iconTable[i].cursor;
	}
	for (uint i = 0; i < kIconCount; i++) {
		if (_icons[i].on && iconTable[i].cursor == cursor)
			return cursor;
	}
	return first;
}

byte Interface::nextIcon(byte cursor) const {
	uint index = 0;
	for (uint i = 0; i < kIconCount; i++) {
		if (iconTable[i].cursor == cursor)
			index = i;
	}
	for (uint i = 1; i <= kIconCount; i++) {
		const uint next = (index + i) % kIconCount;
		if (_icons[next].on)
			return iconTable[next].cursor;
	}
	return cursor;
}

bool Interface::tick() {
	_halfTick = !_halfTick;
	if (!_halfTick)
		stepCursor();
	bool changed = false;
	for (uint unit = 0; unit < 2; unit++) {
		for (uint i = 0; i < kIconCount; i++) {
			if (_icons[i].animation.step())
				changed = true;
		}
		for (uint i = 0; i < ARRAYSIZE(mainButtons); i++) {
			if (_animations[mainButtons[i]].step())
				changed = true;
		}
	}
	const uint32 selected = _selected | _pressed;
	if (selected != _shownSelected) {
		_shownSelected = selected;
		changed = true;
	}
	return changed;
}

void Interface::drawIcons() {
	drawMainButtons();
	for (uint i = 0; i < kIconCount; i++) {
		uint frame = _icons[i].animation.frame;
		if (frame == kIconOnFrame && iconTable[i].cursor == (_heldIcon < 0 ? _cursor : _heldIcon))
			frame = kIconSelectedFrame;
		drawButton(iconTable[i].button, frame);
	}
}

void Interface::drawHint(bool moving, bool shortHint) {
	_screen.fillRect(Common::Rect(kHintX1, kHintY1, kHintX2 + 1, kHintY2 + 1));
	uint32 record = moving ? kMovementHint : kInteractiveHint;
	for (uint i = 0; i < (shortHint ? 1u : 2u); i++, record += kHintRecordSize) {
		byte colors[5];
		memcpy(colors, _exe.data(record + 8, 4), 4);
		colors[4] = 0x10;
		_screen.drawText(_exe.string(_exe.pointer(record + 4)), _exe.u16(record), _exe.u16(record + 2), colors);
	}
}

void Interface::drawDetail(uint detail, int lines) {
	// 0x1c4c9: three boxes for the detail of the 3D rooms, in the interface or on a screen with so many lines.
	for (uint i = 0; i < 3; i++) {
		const uint32 record = kDetailBoxes + (i + (lines ? 3 : 0)) * 7;
		const int x = _exe.u16(record), y = _exe.u16(record + (lines == 200 ? 4 : 2));
		const byte color = i <= 2 - detail ? _exe.u8(record + 6) : 0;
		if (lines == 200)
			_screen.fillRect(Common::Rect(x, y * 480 / lines, x + 4, (y + 2) * 480 / lines), color);
		else
			_screen.fillRect(Common::Rect(x, y, x + 3, y + 3), color);
	}
}

void Interface::drawButton(uint id, uint frame) {
	const Button &button = _buttons[id];
	const uint sprite = button.sprite + frame;
	if (button.present && sprite < _sprites.size())
		_screen.drawSprite(_sprites[sprite].data(), _sprites[sprite].size(), button.x, button.y);
}

void Interface::drawResumeSprite(int x, int y) {
	const uint sprite = _buttons[kButtonResume].sprite + 1;
	if (sprite < _sprites.size())
		_screen.drawSprite(_sprites[sprite].data(), _sprites[sprite].size(), x, y);
}

void Interface::drawPoints(int points) {
	// 0x19752: a space or a minus sign, the digits, then spaces up to a fixed width.
	static const byte colors[] = { 0x10, 0x10, 0x09, 0x08, 0x10 };
	_screen.drawText(Common::String::format("Points %c%d   ", points < 0 ? '-' : ' ', ABS(points)), 550, 192, colors);
}

void Interface::drawScreen(int points, bool clearList) {
	memcpy(_screen.surface().getPixels(), _background.data(), kWidth * kHeight);
	drawMainButtons();
	for (uint i = clearList ? 0 : 1; i < ARRAYSIZE(clearedAreas); i++) {
		const int16 *area = clearedAreas[i];
		_screen.fillRect(Common::Rect(area[0], area[1], area[2] + 1, area[3] + 1));
	}
	_screen.fillRect(Common::Rect(itemListX, itemListY, itemListX + itemListWidth,
		itemListY + itemListLines * itemListLineHeight));
	drawPoints(points);
	drawIcons();
}

void Interface::drawGame(int points, bool clearList) {
	setInterfaceColors();
	drawScreen(points, clearList);
}

void Interface::setInterfaceColors() {
	memcpy(_screen.palette(), _colors, sizeof(_colors));
}

bool Interface::drawPanelFrame(Common::SeekableReadStream &stream, uint width) {
	// u16 size, then runs over the picture: with bit 7 a run skips pixels,
	// without it the pixels follow (0x381ec).
	uint left = stream.readUint16LE();
	uint pos = 0;
	while (left && !stream.eos()) {
		const byte code = stream.readByte();
		left--;
		if (code & 0x80) {
			pos += code & 0x7f;
			continue;
		}
		for (uint i = 0; i < code && left; i++, left--, pos++) {
			const int x = kPanelX + pos % width, y = kPanelY + pos / width;
			const byte pixel = stream.readByte();
			if (x < kWidth && y < kHeight)
				*(byte *)_screen.surface().getBasePtr(x, y) = pixel;
		}
	}
	return !stream.eos() && !stream.err();
}

void Interface::showCursor(ButtonId id) {
	const Common::Point &pos = _buttons[id].cursor;
	_engine->setMousePos(pos);
	CursorMan.showMouse(true);
}

void Interface::openMenu() {
	CursorMan.showMouse(false);
	setInterfaceColors();
	_on = kStartButtons;
	_selected = 1 << kButtonText;
	setIcons(0);
	finishButtons();
	for (uint i = 0; i < ARRAYSIZE(mainButtons); i++)
		_animations[mainButtons[i]].frame = mainButtonOn(mainButtons[i], _on) ? kButtonOnFrame : 0;
	drawScreen(0, true);
	_screen.fadeIn(0, 256, 8, "menu-fade");

	openPanel(false, true);
}

void Interface::drawPanelButtons(uint frame) {
	for (uint i = 0; i < ARRAYSIZE(panelButtons); i++)
		drawButton(panelButtons[i], panelButtonOn(panelButtons[i]) ? frame : 0);
}

void Interface::openPanel(bool inGame, bool canLoad) {
	_inGame = inGame;
	_canLoad = canLoad;
	_panelArea.resize(kPanelAreaWidth * kPanelAreaHeight);
	for (uint y = 0; y < kPanelAreaHeight; y++)
		memcpy(&_panelArea[y * kPanelAreaWidth], _screen.surface().getBasePtr(kPanelAreaX, kPanelAreaY + y), kPanelAreaWidth);

	// The original leaves out the last two frames, which are empty (0x3a14c).
	Common::MemoryReadStream panel(_panel.data(), _panel.size());
	const int frames = panel.readUint16LE() - 2;
	const uint width = panel.readUint16LE();
	panel.seek(kPanelHeaderSize);
	for (int i = 1; i <= frames && width && !_engine->shouldQuit(); i++) {
		if (!drawPanelFrame(panel, width)) {
			warning("PANEL.AP element 0 is too short");
			break;
		}
		_screen.present(Common::String::format("menu-panel-%d", i));
		_engine->waitTicks(kPanelTicks);
	}

	for (uint frame = 1; frame <= kButtonOnFrame && !_engine->shouldQuit(); frame++) {
		drawPanelButtons(frame);
		_screen.present(Common::String::format("menu-buttons-%d", frame));
		_engine->waitTicks(kButtonTicks);
	}
	showCursor(inGame ? kButtonClosePanel : kButtonNewGame);
}

void Interface::closePanel() {
	for (int frame = kButtonOnFrame - 1; frame >= 0 && !_engine->shouldQuit(); frame--) {
		drawPanelButtons(frame);
		_screen.present(Common::String::format("panel-buttons-%d", frame));
		_engine->waitTicks(kButtonTicks);
	}
	Common::MemoryReadStream panel(_panelClose.data(), _panelClose.size());
	const int frames = panel.readUint16LE() - 2;
	const uint width = panel.readUint16LE();
	panel.seek(kPanelHeaderSize);
	uint row = 0;
	for (int i = 1; i <= frames + 1 && width && !_engine->shouldQuit(); i++) {
		if (i <= frames && !drawPanelFrame(panel, width))
			break;
		// The animation uncovers the screen from the top.
		const uint count = i > frames ? kPanelAreaHeight : (i <= kPanelRowCount ? _exe.u8(kPanelRows + i - 1) : 0);
		row = MIN<uint>(row + count, kPanelAreaHeight);
		for (uint y = 0; y < row; y++)
			memcpy(_screen.surface().getBasePtr(kPanelAreaX, kPanelAreaY + y), &_panelArea[y * kPanelAreaWidth], kPanelAreaWidth);
		_screen.present(Common::String::format("panel-close-%d", i));
		if (i <= frames)
			_engine->waitTicks(kPanelTicks);
	}
}

ButtonId Interface::pressPanelButton(ButtonId id) {
	// 0x2c829 to 0x2cd2e: not the buttons to close the panel and to exit.
	if (id == kButtonClosePanel || id == kButtonExit)
		return id;
	Animation &animation = _animations[id];
	animation.frame = kButtonOnFrame;
	pressButton(id, false);
	_engine->showMouse(false);
	while (animation.running && !_engine->shouldQuit()) {
		_engine->waitTicks(1);
		animation.step();
		animation.step();
		drawButton(id, animation.frame);
		_screen.present("panel-press");
	}
	_engine->showMouse(true);
	return id;
}

ButtonId Interface::choosePanelButton() {
	static const Common::Rect header(0x1e0, 0xd7, 0x280, 0xf5);
	uint place = _inGame ? kButtonClosePanel : kButtonNewGame;
	_engine->showMouse(true);
	while (!_engine->shouldQuit()) {
		_engine->waitTicks(1);
		Common::Point pos;
		if (_engine->takeClick(pos)) {
			for (uint i = 0; i < ARRAYSIZE(menuEntries); i++) {
				if (panelButtonOn(menuEntries[i].id) && _buttons[menuEntries[i].id].hotspot.contains(pos))
					return pressPanelButton((ButtonId)menuEntries[i].id);
			}
			if (header.contains(pos))
				return kButtonClosePanel;
			if (_buttons[kButtonHelp].hotspot.contains(pos))
				return kButtonHelp;
		} else if (_engine->hasKey()) {
			// 0x9a19c
			const Common::KeyState key = _engine->takeKeyState();
			uint direction = 0;
			switch (key.keycode) {
			case Common::KEYCODE_UP:
				direction = 4;
				break;
			case Common::KEYCODE_DOWN:
				direction = 5;
				break;
			case Common::KEYCODE_LEFT:
				direction = 6;
				break;
			case Common::KEYCODE_RIGHT:
				direction = 7;
				break;
			case Common::KEYCODE_p:
				return kButtonClosePanel;
			case Common::KEYCODE_ESCAPE:
				return kButtonExit;
			case Common::KEYCODE_F1:
			case Common::KEYCODE_SLASH:
				return kButtonHelp;
			default:
				break;
			}
			if (direction) {
				do
					place = _exe.u8(kPanelPlaces + place * kPlaceSize + direction);
				while (place < ARRAYSIZE(_buttons) && !_buttons[place].present);
				if (place < ARRAYSIZE(_buttons))
					_engine->setMousePos(Common::Point(_buttons[place].cursor.x, _buttons[place].cursor.y));
				else
					place = kButtonClosePanel;
				continue;
			}
			for (uint i = 0; i < ARRAYSIZE(menuEntries); i++) {
				if (panelButtonOn(menuEntries[i].id) && key.keycode == menuEntries[i].key)
					return pressPanelButton((ButtonId)menuEntries[i].id);
			}
		}
	}
	return kButtonNone;
}

void Interface::drawDialogPart(uint part, int x, int y, int right, int bottom) {
	if (part >= _dialogParts.size() || _dialogParts[part].size() < kSpriteHeaderSize)
		return;
	Graphics::Surface &surface = _screen.surface();
	const Common::Array<byte> &data = _dialogParts[part];
	const uint height = READ_LE_UINT16(&data[4]);
	uint pos = kSpriteHeaderSize;
	for (uint row = 0; row < height && pos + 4 <= data.size(); row++) {
		const uint skip = READ_LE_UINT16(&data[pos]), count = READ_LE_UINT16(&data[pos + 2]);
		pos += 4;
		for (uint i = 0; i < count && pos + i < data.size(); i++) {
			const int px = x + skip + i, py = y + row;
			if (data[pos + i] && px >= 0 && px < right && px < kWidth && py >= 0 && py < bottom && py < kHeight)
				*(byte *)surface.getBasePtr(px, py) = data[pos + i];
		}
		pos += count;
	}
}

void Interface::drawDialogTitle(const Common::String &text, int center, int y) {
	// A font of two bits for each pixel, in one colour.
	uint width = 0;
	for (uint pass = 0; pass < 2; pass++) {
		int x = center - width / 2;
		for (uint i = 0; i < text.size(); i++) {
			const byte c = text[i];
			if (c < 0x20 || c >= 0x80)
				continue;
			const uint32 glyph = _exe.pointer(kDialogFont + 3 + (c - 0x20) * 4);
			const uint glyphWidth = _exe.u8(glyph), pitch = (glyphWidth + 3) / 4, height = _exe.u8(kDialogFont + 2);
			if (!pass) {
				width += glyphWidth - 1;
				continue;
			}
			const byte *src = _exe.data(glyph + 1, pitch * height);
			for (uint py = 0; py < height; py++) {
				for (uint px = 0; px < glyphWidth; px++) {
					if (src[py * pitch + px / 4] >> (6 - px % 4 * 2) & 3)
						*(byte *)_screen.surface().getBasePtr(x + px, y + py) = 0x1d;
				}
			}
			x += glyphWidth - 1;
		}
	}
}

byte Interface::dialog(uint32 record, byte color1, byte color2) {
	// u8 style, u16 x, u16 y, u16 width, u16 height, title, text, then the kinds of the two buttons at 0x11 and 0x1a.
	const int x = _exe.u16(record + 1), y = _exe.u16(record + 3), width = _exe.u16(record + 5), height = _exe.u16(record + 7);
	const uint32 style = kDialogStyles + _exe.u8(record) * kDialogStyleSize;
	Graphics::Surface &surface = _screen.surface();
	const Common::Rect area(x, y, x + width, y + height);
	Common::Array<byte> screen((const byte *)surface.getPixels(), kWidth * kHeight);

	// 0x11888
	const int left = _exe.u16(style), top = _exe.u16(style + 2);
	const int rows = MAX<int>(height - top - _exe.u16(style + 0x10), 0), columns = MAX<int>(width - left - _exe.u16(style + 8), 0);
	_screen.fillRect(area, 0x10);
	const int right = x + left + columns, bottom = y + top + rows;
	drawDialogPart(0, x, y);
	for (int i = 0; i * kDialogTile < columns; i++) {
		drawDialogPart(6 + i % kDialogTiles, x + left + i * kDialogTile, y, right);
		drawDialogPart(_exe.u16(style + 0x12) + i % kDialogTiles, x + _exe.u16(style + 0xe) + i * kDialogTile, bottom, right);
	}
	drawDialogPart(1, right, y);
	for (int i = 0; i * kDialogTile < rows; i++) {
		drawDialogPart(14 + i % kDialogTiles, x, y + top + i * kDialogTile, kWidth, bottom);
		drawDialogPart(22 + i % kDialogTiles, x + width - 16, y + top + i * kDialogTile, kWidth, bottom);
	}
	drawDialogPart(_exe.u16(style + 0xc), x, bottom);
	drawDialogPart(_exe.u16(style + 0x18), right, bottom);

	// 0x11754
	Common::Rect buttons[2];
	byte kinds[2];
	int space = width - 0x20, count = 0;
	for (uint i = 0; i < 2; i++) {
		kinds[i] = _exe.u8(record + 0x11 + i * 9);
		if (kinds[i]) {
			count++;
			space -= kDialogButtonWidth;
		}
	}
	space = count ? MAX(space, 0) / count : 0;
	int buttonX = x + 0x10 + space / 2;
	int mouse = -1;
	for (uint i = 0; i < 2; i++) {
		if (!kinds[i])
			continue;
		buttons[i] = Common::Rect(buttonX, bottom + 5, buttonX + kDialogButtonWidth, bottom + 5 + 0x17);
		drawDialogPart(_exe.u8(kDialogButtons + kinds[i] * kDialogButtonSize), buttonX, bottom + 5);
		buttonX += kDialogButtonWidth + space;
		if (mouse < 0)
			mouse = i;
	}

	drawDialogTitle(_exe.string(_exe.pointer(record + 9)), x + width / 2, y + 1);
	const byte colors[] = { 0x10, 0x10, color1, color2, 0x10 };
	const Common::String text = _exe.string(_exe.pointer(record + 0xd));
	int lineY = y + 0x1e;
	uint start = 0;
	while (start < text.size()) {
		// 0x14c89
		uint end = start, space1 = 0, lineWidth = 0;
		while (end < text.size() && text[end] != '\r') {
			if (text[end] == ' ')
				space1 = end;
			lineWidth += _screen.charWidth(text[end]);
			if ((int)lineWidth > width - 0x28) {
				if (space1)
					end = space1;
				break;
			}
			end++;
		}
		_screen.drawText(Common::String(text.c_str() + start, end - start), x + 0x14, lineY, colors);
		lineY += kDialogLineHeight;
		start = end < text.size() && (text[end] == '\r' || text[end] == ' ') ? end + 1 : end;
	}
	_screen.present("dialog");
	if (mouse >= 0)
		_engine->setMousePos(Common::Point(buttons[mouse].right - 9, buttons[mouse].bottom - 5));
	_engine->showMouse(true);
	_engine->clearInput();

	byte result = 0;
	while (!result && !_engine->shouldQuit()) {
		_engine->waitTicks(1);
		Common::Point pos;
		bool clicked = _engine->takeClick(pos);
		if (!clicked && _engine->hasKey() && _engine->takeKey() == Common::KEYCODE_RETURN) {
			clicked = true;
			pos = _engine->mousePos();
		}
		for (uint i = 0; i < 2; i++) {
			if (clicked && buttons[i].contains(pos))
				result = kinds[i];
		}
	}
	memcpy(surface.getPixels(), screen.data(), kWidth * kHeight);
	_screen.present("dialog-end");
	return result;
}

bool Interface::askExit() {
	return dialog(kExitDialog, 0x0d, 0x0c) == kDialogYes;
}

void Interface::sayStartGame() {
	dialog(kStartDialog, 0x09, 0x08);
}

const char *Interface::buttonName(ButtonId id) {
	for (uint i = 0; i < ARRAYSIZE(menuEntries); i++) {
		if (menuEntries[i].id == id)
			return menuEntries[i].name;
	}
	return "none";
}

} // End of namespace TexMurphy
