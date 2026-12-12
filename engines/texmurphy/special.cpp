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
#include "common/ptr.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "graphics/cursorman.h"
#include "graphics/surface.h"

namespace TexMurphy {

// The devices and puzzles, which are special functions of scripts.

enum {
	kShellSpots = 0x8a434,
	kShellSpotCount = 4,

	// The keypad of an alarm, 0x31c4c.
	kKeypadCodes = 0x9a698,
	kKeypadScores = 0x9a6a8,
	kKeypadTitle = 0x9a6b5,
	kKeypadBars = 0x9a6c3,
	kKeypadOpen = 0x9a6d2,
	kKeypadButtons = 0x9a6fa,
	kKeypadButtonCount = 14,
	kKeypadPlaces = 0x9a732,
	kKeypadSpots = 0x9a7aa,
	kKeypadSpotCount = 19,
	kKeypadDigits = 8,
	kKeypadClear = 12,
	kKeypadEnter = 13,
	kKeypadExitHandler = 0x32115,
	kKeypadClearHandler = 0x321ad,
	kKeypadEnterHandler = 0x3212b,

	// The computer of the Crime Link, 0x1cc45.
	kLinkIntro = 0x8998c,
	kLinkIntroCount = 24,
	kLinkSolution = 0x8996e,
	kLinkButtons = 0x8995c,
	kLinkAnswers = 0xb77d0,
	kLinkAnswerCount = 15,
	kLinkHeader = 0x3d,
	kLinkGroups = 6,
	kLinkButtonGroup = 5,
	kLinkText = 0xaf,
	kLinkSelected = 0xb0,
	kLinkNormal = 0xb1,
	kLinkViewColor = 0xb4,
	kLinkExit = 3,
	kLinkFound = 0x32,
	kLinkView = 0x33,
	kLinkOpen = 0x63,

	// The handlers for the arrow keys, 0x1d6a2.
	kMoveUp = 0xd707,
	kMoveDown = 0xd6a2,
	kMoveLeft = 0xd6c1,
	kMoveRight = 0xd6d4,

	// The computer that asks for a password, 0x30056.
	kPassword = 0x9c78e,
	kPasswordLength = 8,
	kPasswordColors = 0xe0,

	// Three buttons, 0x32376.
	kButtonSolution = 0x9a8c4,
	kButtonColumns = 0x9a8c8,
	kButtonPlaces = 0x9a8ce,
	kButtonSpots = 0x9a8ee,
	kButtonSpotCount = 8,
	kButtonCounts = 0xb7ad5,
	kButtonScore = 0x238,
	kButtonsLeave = 0x32512,
	kButtonFirst = 0x3251a,
	kButtonSecond = 0x32553,
	kButtonThird = 0x32575,

	// The computer of Dubois, 0x1ea3d.
	kDuboisFile = 0xb6,
	kDuboisPages = 0x8a314,

	// The computer with three pages, 0x146e8.
	kPagesFrames = 0x87320,
	kPagesText = 0x87338,
	kPagesPlaces = 0x873c2,
	kPagesSpots = 0x873da,
	kPagesSpotCount = 10,
	kPagesLeft = 0x4a5a,
	kPagesRight = 0x4a77,
	kPagesExit = 0x4aa4,
	kPagesNext = 0x4a94,
	kPagesPrevious = 0x4aac,

	// The scraps of paper, 0x2f2ff.
	kItemScraps = 0x21,
	kItemShreds = 0x39,
	kItemNews = 0x5e,
	kScrapLeft = 8,
	kScrapTop = 8,
	kScrapRight = 431,
	kScrapBottom = 281,
	kScrapFixed = 4,
	kScrapScores = 0x9a308,
	kScrapFiles = 0x9a312,
	kScrapPieces = 0x9a315,
	kScrapPalettes = 0x9a318,
	kScrapCounts = 0x9a31b,
	kScrapStates = 0x9a31e,
	kScrapPlaces = 0x9a32a,
	kScrapWord = 0x9a388,
	kScrapWordLength = 11,
	kScrapText = 0x9c681,
	kScrapTextCut = 0x9c6fe,
	kDeviceColor = 0x30,
	kDeviceColorCount = 0xd0,
	kDeviceFadeStep = 0x40,

	// The newspaper, 0x2b69c.
	kNewsFile = 0xb5,
	kNewsText = 0x9c50d,
	kNewsSpots = 0x99e6a,
	kNewsSpotCount = 11,
	kNewsColors = 0x80,

	// The cryptogram, 0x1dda1.
	kGraphicsFile = 0x5a,
	kCryptPalette = 12,
	kCryptPicture = 13,
	kCryptWidth = 0x11e,
	kCryptFirstColor = 0x20,
	kCryptTexts = 0x9bce3,
	kCryptTextCount = 5,
	kCryptCipher = 0x9bcfb,
	kCryptSolution = 0x9bd8b,
	kCryptHints = 0x9be1b,
	kCryptHintCount = 7,
	kCryptColumns = 0x8a120,
	kCryptRows = 0x8a144,
	kCryptColors = 0x8a154,
	kCryptColumnCount = 18,
	kCryptRowCount = 8,
	kCryptState = 0xb7ad9,

	kScanUp = 0x48,
	kScanDown = 0x50,
	kScanLeft = 0x4b,
	kScanRight = 0x4d,
	kScanEscape = 0x01
};

static const uint32 kScrapSolved[] = { 0x9bb2d, 0x9bb67, 0x9bb99 };

Common::Array<byte> UAKMGame::specialPart(uint index, uint file) {
	Element element;
	element.file = file;
	element.element = index;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	if (!stream)
		error("File %u has no element %u", file, index);
	return readAll(*stream);
}

void UAKMGame::drawSpecialSprite(uint index, int x, int y) {
	const Common::Array<byte> sprite = specialPart(index);
	_screen.drawSprite(sprite.data(), sprite.size(), x, y);
}

Common::Array<Common::Array<byte> > UAKMGame::specialParts(uint index, uint file) {
	Element element;
	element.file = file;
	element.element = index;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	APArchive archive;
	if (!stream || !archive.open(stream.get(), DisposeAfterUse::NO))
		error("File %u has no parts in element %u", file, index);
	Common::Array<Common::Array<byte> > parts;
	for (uint i = 0; i < archive.size(); i++) {
		Common::ScopedPtr<Common::SeekableReadStream> part(archive.createRawStream(i));
		parts.push_back(part ? readAll(*part) : Common::Array<byte>());
	}
	return parts;
}

void UAKMGame::setSpecialCursor(const Common::Array<byte> &sprite, int x, int y) {
	if (sprite.size() < 10)
		return;
	const int width = READ_LE_UINT16(&sprite[1]), height = READ_LE_UINT16(&sprite[4]);
	Graphics::Surface &screen = _screen.surface();
	if (!width || !height || width > screen.w || height > screen.h)
		return;
	// The sprite is drawn in the corner of the screen, which comes back after that.
	Common::Array<byte> saved(width * height), pixels(width * height);
	for (int row = 0; row < height; row++) {
		memcpy(&saved[row * width], screen.getBasePtr(0, row), width);
		memset(screen.getBasePtr(0, row), 0, width);
	}
	_screen.drawSprite(sprite.data(), sprite.size(), 0, 0);
	for (int row = 0; row < height; row++) {
		memcpy(&pixels[row * width], screen.getBasePtr(0, row), width);
		memcpy(screen.getBasePtr(0, row), &saved[row * width], width);
	}
	CursorMan.replaceCursor(pixels.data(), width, height, x, y, 0);
}

void UAKMGame::startSpecial(uint palette, uint picture, int y, bool cursorColors) {
	_screen.pushPalette();
	_screen.fadeOut();
	_screen.clear();
	const Common::Array<byte> colors = specialPart(palette), pixels = specialPart(picture);
	if (colors.size() < 768 || pixels.empty() || pixels.size() % 640)
		error("Bad picture %u in SPECIAL.AP", picture);
	// A cursor of the special has no colours of its own.
	if (!cursorColors)
		_interface.setCursor(Interface::kCursorArrow);
	memcpy(_screen.palette(), colors.data(), 768);
	if (cursorColors)
		_interface.setCursor(Interface::kCursorArrow);
	memcpy(_screen.surface().getBasePtr(0, y), pixels.data(), MIN<uint>(pixels.size(), 640 * (480 - y)));
}

void UAKMGame::endSpecial() {
	_screen.fadeOut();
	_screen.clear();
	_screen.popPalette();
	_screen.setNextFadeStep(0x40);
	_label = kNoLabel;
	_redraw = true;
	_interface.setCursor(Interface::kCursorUseItem);
	_interface.setCursor(Interface::kCursorArrow);
	_engine->clearInput();
	_engine->showMouse(true);
	_engine->setMousePos(Common::Point(0xdc, 0xa5));
}

/** The scan code of the original for a key. */
byte UAKMGame::scanCode(Common::KeyCode key) {
	static const struct {
		Common::KeyCode key;
		byte code;
	} codes[] = {
		{ Common::KEYCODE_ESCAPE, kScanEscape }, { Common::KEYCODE_UP, kScanUp }, { Common::KEYCODE_DOWN, kScanDown },
		{ Common::KEYCODE_LEFT, kScanLeft }, { Common::KEYCODE_RIGHT, kScanRight }, { Common::KEYCODE_PAGEUP, 0x49 },
		{ Common::KEYCODE_PAGEDOWN, 0x51 }, { Common::KEYCODE_KP_MINUS, 0x4a }, { Common::KEYCODE_KP_PLUS, 0x4e },
		{ Common::KEYCODE_HOME, 0x47 }, { Common::KEYCODE_END, 0x4f }, { Common::KEYCODE_RETURN, 0x1c },
		{ Common::KEYCODE_SPACE, 0x39 }, { Common::KEYCODE_F5, 0x3f }, { Common::KEYCODE_DELETE, 0x53 }
	};
	for (uint i = 0; i < ARRAYSIZE(codes); i++) {
		if (codes[i].key == key)
			return codes[i].code;
	}
	static const char *const rows[] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
	static const byte firsts[] = { 0x10, 0x1e, 0x2c };
	for (uint row = 0; row < ARRAYSIZE(rows); row++) {
		for (uint i = 0; rows[row][i]; i++) {
			if (rows[row][i] == (char)key)
				return firsts[row] + i;
		}
	}
	if (key >= Common::KEYCODE_1 && key <= Common::KEYCODE_9)
		return 2 + key - Common::KEYCODE_1;
	return key == Common::KEYCODE_0 ? 0x0b : 0;
}

int UAKMGame::spotAt(const Common::Array<Spot> &spots, const Common::Point &pos, byte key) const {
	for (uint i = 0; i < spots.size(); i++) {
		const Spot &spot = spots[i];
		if (spot.off)
			continue;
		if (key ? spot.key == key : pos.x >= spot.left && pos.x <= spot.right && pos.y >= spot.top && pos.y <= spot.bottom)
			return i;
	}
	return -1;
}

Common::Array<UAKMGame::Spot> UAKMGame::readSpots(const byte *data, uint size) const {
	Common::Array<Spot> spots;
	for (; size >= 14 && data[0] != 0xff; data += 14, size -= 14) {
		Spot spot;
		spot.key = data[0];
		spot.off = (data[1] & 8) != 0;
		spot.rightButton = (data[1] & 2) != 0;
		spot.top = READ_LE_INT16(data + 2);
		spot.bottom = READ_LE_INT16(data + 4);
		spot.left = READ_LE_INT16(data + 6);
		spot.right = READ_LE_INT16(data + 8);
		spot.value = READ_LE_UINT32(data + 10);
		// A handler is an offset in the code, which is loaded at 0x10000.
		if (spot.value > 0xffff)
			spot.value += 0x10000;
		spots.push_back(spot);
	}
	return spots;
}

void UAKMGame::keepMouse(int left, int right, int top, int bottom) {
	const Common::Point pos = _engine->mousePos();
	const Common::Point inside(CLIP<int>(pos.x, left, right), CLIP<int>(pos.y, top, bottom));
	if (pos != inside)
		_engine->setMousePos(inside);
}

void UAKMGame::shellGame(uint16 flag, uint ball) {
	// 0x1f878: a choice between four places in the window, the keys 1 to 4.
	_state.u8(GameState::kFlags + flag) = 0;
	const Common::Array<Spot> spots = readSpots(_exe.data(kShellSpots, kShellSpotCount * 14), kShellSpotCount * 14);
	const uint scene = _sceneCount;
	const uint32 position = _position;
	_redraw = true;
	_interface.setCursor(Interface::kCursorArrow);
	_engine->showMouse(true);
	_engine->setMousePos(Common::Point(0xf9, 0xa0));
	_engine->clearInput();
	_returnPosition = _opcodeStart;
	_waiting = true;
	int chosen = -1;
	while (chosen < 0 && !_engine->shouldQuit() && !_gameOver) {
		frame();
		Common::Point pos;
		if (_engine->takeClick(pos)) {
			const int spot = spotAt(spots, pos, 0);
			if (spot >= 0 && _panelMode == kPanelNone)
				chosen = spots[spot].key - 2;
			else
				clickInterface(pos);
		} else if (_engine->hasKey()) {
			const Common::KeyCode key = _engine->takeKey();
			const int spot = spotAt(spots, pos, MAX<byte>(scanCode(key), 1));
			if (spot >= 0 && _panelMode == kPanelNone)
				chosen = spots[spot].key - 2;
			else
				pressKey(key);
		}
		if (chosen < 0)
			_engine->waitTicks(1);
		checkLoad();
		if (scene != _sceneCount) {
			_waiting = false;
			_runScript = false;
			return;
		}
	}
	_waiting = false;
	closePanel();
	_engine->showMouse(false);
	_engine->clearInput();
	_position = position;
	_redraw = true;
	_state.u8(GameState::kFlags + flag) = chosen == (int)ball - 1 ? 1 : 0;
}

// The keypad.

struct UAKMGame::Keypad {
	UAKMGame &game;
	Common::Array<Common::Array<byte> > sprites, sounds;
	bool blink = false, on = false;
	uint ticks = 0;
	byte bar = 0;

	Keypad(UAKMGame &owner) : game(owner) {
		sprites = game.specialParts(55);
		sounds = game.specialParts(56);
	}
	void draw(uint sprite, int x, int y) {
		if (sprite < sprites.size())
			game._screen.drawSprite(sprites[sprite].data(), sprites[sprite].size(), x, y);
	}
	void drawBlink() { draw(on ? 1 : 0, 0x1cd, 0x72); }
	void drawBar() {
		// 0x31ddb
		game._screen.fillRect(Common::Rect(0x1d4, 0x16d, 0x1d4 + 0x51, 0x16d + 7));
		for (uint i = 0; i < 3 && bar + i < 0x51; i++)
			game._screen.fillRect(Common::Rect(0x1d4 + bar + i, 0x16d, 0x1d5 + bar + i, 0x16d + 7), 0x96);
	}
	void wait(uint count) {
		// 0x32202
		while (count-- && !game._engine->shouldQuit()) {
			game._engine->waitTicks(1);
			if (!blink)
				continue;
			if (++ticks >= 15) {
				ticks = 0;
				on = !on;
				drawBlink();
			}
			bar += 2;
			if (bar >= 0x4e)
				bar = 0;
			drawBar();
			game._screen.present("keypad");
		}
	}
	void drawButton(uint button, bool pressed) {
		const uint32 place = kKeypadButtons + button * 4;
		draw(0x13 + button * 2 + (pressed ? 1 : 0), game._exe.u16(place), game._exe.u16(place + 2));
		game._screen.present("keypad-button");
	}
	void press(uint button) {
		// 0x31b90
		drawButton(button, true);
		const uint sound = button > 11 ? button - 11 : button;
		if (sound < sounds.size())
			game.playSpecialSound(sounds[sound]);
		wait(12);
		drawButton(button, false);
	}
};

void UAKMGame::keypad(uint16 flag, uint code) {
	// 0x31c4c
	byte &result = _state.u8(GameState::kFlags + flag);
	result = 0;
	const uint32 codeAddress = kKeypadCodes + (code ? 8 : 0);
	startSpecial(0x35, 0x36, 30, false);
	Keypad pad(*this);
	if (!code) {
		const Common::Array<byte> colors = specialPart(0x39);
		if (colors.size() >= 768)
			memcpy(_screen.palette(), colors.data(), 768);
		pad.draw(48, 0x133, 0x47);
	}
	_engine->showMouse(false);
	_screen.present("keypad-start");
	_screen.fadeIn(0, 256, 8, "keypad-fade");
	pad.wait(30);
	for (uint i = 0; i < 7; i++) {
		pad.draw(2 + i, _exe.u16(kKeypadTitle + i * 2), 0xb4);
		_screen.present("keypad-title");
		pad.wait(2);
	}
	pad.blink = true;
	setSpecialCursor(pad.sprites.size() > 47 ? pad.sprites[47] : Common::Array<byte>(), 2, 3);
	const Common::Array<Spot> spots = readSpots(_exe.data(kKeypadSpots, kKeypadSpotCount * 14), kKeypadSpotCount * 14);
	uint current = 5;
	#define PLACE(index) Common::Point(_exe.u16(kKeypadPlaces + (index) * 8), _exe.u16(kKeypadPlaces + (index) * 8 + 2))
	_engine->setMousePos(PLACE(current));
	_engine->showMouse(true);
	_engine->clearInput();

	byte digits[kKeypadDigits];
	memset(digits, 0xff, sizeof(digits));
	uint count = 0, scores = 0;
	bool done = false;
	while (!done && !_engine->shouldQuit()) {
		pad.wait(1);
		keepMouse(0x1ce, 0x273, 0xc9, 0x15b);
		Common::Point pos;
		int spot = -1;
		if (_engine->takeClick(pos)) {
			spot = spotAt(spots, pos, 0);
		} else if (_engine->hasKey()) {
			const byte key = scanCode(_engine->takeKey());
			static const byte arrows[] = { kScanUp, kScanDown, kScanLeft, kScanRight };
			for (uint i = 0; i < ARRAYSIZE(arrows); i++) {
				if (key == arrows[i]) {
					current = _exe.u8(kKeypadPlaces + current * 8 + 4 + i);
					_engine->setMousePos(PLACE(current));
				}
			}
			if (key)
				spot = spotAt(spots, pos, key);
		}
		if (spot < 0)
			continue;
		const uint32 value = spots[spot].value;
		if (value <= 0xff) {
			current = value;
			if (count < kKeypadDigits)
				digits[count++] = value;
			pad.press(value);
		} else if (value == kKeypadClearHandler) {
			current = kKeypadClear;
			pad.press(kKeypadClear);
			scores = 1;
			memset(digits, 0xff, sizeof(digits));
			count = 0;
		} else if (value == kKeypadExitHandler) {
			result = 2;
			done = true;
		} else if (value == kKeypadEnterHandler) {
			current = kKeypadEnter;
			pad.press(kKeypadEnter);
			const bool right = !memcmp(digits, _exe.data(codeAddress, kKeypadDigits), kKeypadDigits);
			for (uint i = 0; i < (right ? 5U : 3U); i++) {
				// 0x31bf0
				const uint32 bar = kKeypadBars + i * 3;
				_screen.fillRect(Common::Rect(0x158, _exe.u8(bar), 0x16e, _exe.u8(bar + 1) + 1), _exe.u8(bar + 2));
				_screen.present("keypad-check");
				pad.wait(20);
			}
			if (right) {
				// 0x32262
				for (uint i = 0; i < 10; i++) {
					pad.draw(9 + i, 0x122 + _exe.u16(kKeypadOpen + i * 4), 0x109 + _exe.u16(kKeypadOpen + i * 4 + 2));
					_screen.present("keypad-open");
					pad.wait(2);
				}
				pad.blink = false;
				pad.on = false;
				pad.drawBlink();
				pad.bar = 0x51;
				pad.drawBar();
				_screen.present("keypad-open");
				result = 1;
				scores = 3;
			}
			done = true;
		}
	}
	#undef PLACE
	_engine->showMouse(false);
	if (result != 2)
		pad.wait(45);
	for (uint i = 0; i < scores; i++) {
		// 0x320c4
		const uint bit = _exe.u16(kKeypadScores + (code ? 6 : 0) + i * 2) * 2;
		_state.u8(GameState::kScoreBits + bit / 8) |= 1 << (bit & 7);
	}
	endSpecial();
}

// The pages of the devices.

void UAKMGame::drawSpecialImage(const Common::Array<byte> &part, const Common::Rect &rect) {
	// 0x14b8b: pixels in a packed block.
	const uint32 size = rect.width() * rect.height();
	if (!isPackedBlock(part.data(), part.size()) || READ_LE_UINT32(&part[4]) < size)
		error("A picture of a device has another size");
	Common::Array<byte> pixels(READ_LE_UINT32(&part[4]));
	if (!unpackLZW(part.data() + kPackedHeaderSize, part.size() - kPackedHeaderSize, pixels.data(), pixels.size()))
		error("A picture of a device cannot be unpacked");
	for (int row = 0; row < rect.height(); row++)
		memcpy(_screen.surface().getBasePtr(rect.left, rect.top + row), &pixels[row * rect.width()], rect.width());
}

void UAKMGame::drawClippedSprite(const Common::Array<byte> &sprite, int x, int y, const Common::Rect &clip) {
	Graphics::Surface &screen = _screen.surface();
	Common::Array<byte> saved(screen.w * screen.h);
	for (int row = 0; row < screen.h; row++)
		memcpy(&saved[row * screen.w], screen.getBasePtr(0, row), screen.w);
	_screen.drawSprite(sprite.data(), sprite.size(), x, y);
	for (int row = 0; row < screen.h; row++) {
		byte *dst = (byte *)screen.getBasePtr(0, row);
		const byte *src = &saved[row * screen.w];
		if (row < clip.top || row >= clip.bottom) {
			memcpy(dst, src, screen.w);
			continue;
		}
		memcpy(dst, src, clip.left);
		memcpy(dst + clip.right, src + clip.right, screen.w - clip.right);
	}
}

bool UAKMGame::moveSpot(const byte *places, uint32 value, uint &current) {
	// 0x1d6a2, 0x1d6c1, 0x1d6d4, 0x1d707: an arrow key moves the mouse to the next place.
	uint direction;
	switch (value) {
	case 0x100:
	case kMoveUp:
		direction = 4;
		break;
	case 0x200:
	case kMoveDown:
		direction = 5;
		break;
	case 0x300:
	case kMoveLeft:
		direction = 6;
		break;
	case 0x400:
	case kMoveRight:
		direction = 7;
		break;
	default:
		return false;
	}
	current = places[current * 8 + direction];
	placeMouse(places, current);
	return true;
}

void UAKMGame::placeMouse(const byte *places, uint current) {
	// 0x1d6e7
	_engine->setMousePos(Common::Point(READ_LE_INT16(places + current * 8), READ_LE_INT16(places + current * 8 + 2)));
}

int UAKMGame::pollSpot(const Common::Array<Spot> &spots, const Common::Rect &limits) {
	_engine->waitTicks(1);
	keepMouse(limits.left, limits.right, limits.top, limits.bottom);
	Common::Point pos;
	if (_engine->takeClick(pos))
		return spotAt(spots, pos, 0);
	if (_engine->takeRightClick()) {
		for (uint i = 0; i < spots.size(); i++) {
			if (!spots[i].off && spots[i].rightButton)
				return i;
		}
	}
	if (_engine->hasKey()) {
		const byte key = scanCode(_engine->takeKey());
		if (key)
			return spotAt(spots, pos, key);
	}
	return -1;
}

void UAKMGame::specialWait(uint ticks, const char *name) {
	_screen.present(name);
	_engine->waitTicks(ticks);
}

// A computer that asks for a password.

struct UAKMGame::PasswordScreen {
	UAKMGame &game;
	Common::Array<Common::Array<byte> > parts;
	byte letters[kPasswordLength];
	uint count = 0;
	bool message = false;
	uint ticks = 0;
	int position = 0;

	PasswordScreen(UAKMGame &owner) : game(owner) {
		parts = game.specialParts(0x3d);
		if (parts.size() < 14)
			error("SPECIAL.AP has no parts of the password screen");
		clear();
		startMessage();
	}
	void clear() {
		// 0x2ff02
		memset(letters, 0xff, sizeof(letters));
		count = 0;
	}
	void startMessage() {
		// 0x301ac
		message = true;
		ticks = 0;
		position = 0x1de;
	}
	void clearMessage() { game._screen.fillRect(Common::Rect(0x9f, 0x79, 0x1de, 0x80)); }
	void clearLetters() { game._screen.fillRect(Common::Rect(0xa0, 0xb7, 0x1dd, 0xc2)); }
	void draw(uint part, int x, int y) {
		game._screen.drawSprite(parts[part].data(), parts[part].size(), x, y);
	}
	void playKey(uint key) { game.playSpecialSound(parts[7 + key]); }
	void service() {
		// 0x2ffc5: the message moves 8 pixels in 10 ticks.
		if (!message || ticks++ % 10)
			return;
		position -= 8;
		if (position < -0x50)
			position = 0x1de;
		game.drawClippedSprite(parts[1], position, 0x79, Common::Rect(0x9f, 0, 0x1de, 480));
		game._screen.present("password-message");
	}
	void light(uint key) {
		// 0x2fd8d
		byte *color = game._screen.palette() + (kPasswordColors + key) * 3;
		color[0] = 0x3f;
		game._screen.present("password-key");
		game._screen.fadeIn(kPasswordColors + key, 1, 8, "password-light");
		playKey(key % 6);
		game._engine->waitTicks(8);
		game._screen.fadeOut(kPasswordColors + key, 1);
		color[0] = 0;
	}
	/** 0x301cd: 1 when the word is right, 0 for another try and 2 without one. */
	int check(bool again) {
		game._engine->waitTicks(20);
		if (!memcmp(letters, game._exe.data(kPassword, kPasswordLength), kPasswordLength)) {
			draw(2, 0xcf, 0x79);
			playKey(6);
			game.specialWait(60, "password-right");
			return 1;
		}
		for (uint i = 0; i < 6; i++) {
			draw(3, 0xf3, 0x79);
			playKey(6);
			game.specialWait(10, "password-wrong");
			clearMessage();
			game.specialWait(10, "password-wrong");
		}
		game._engine->waitTicks(45);
		if (!again)
			return 2;
		clearLetters();
		clear();
		startMessage();
		return 0;
	}
};

void UAKMGame::passwordScreen(uint16 flag, bool again) {
	// 0x30056
	byte &result = _state.u8(GameState::kFlags + flag);
	result = 0;
	startSpecial(0x3b, 0x3c, 0, false);
	memset(_screen.palette() + kPasswordColors * 3, 0, 32 * 3);
	_engine->showMouse(false);
	_screen.present("password-start");
	_screen.fadeIn(0, 256, 8, "password-fade");
	PasswordScreen screen(*this);
	setSpecialCursor(screen.parts[0], 2, 3);
	Common::Array<Spot> spots = readSpots(screen.parts[6].data(), screen.parts[6].size());
	for (uint i = 0; i < spots.size(); i++) {
		if (spots[i].key == 0x47)
			spots[i].key = 0x53;
	}
	// The key Home is like Delete.
	Spot home;
	home.key = 0x47;
	home.value = 0x1a;
	spots.push_back(home);
	const byte *places = screen.parts[5].data();
	uint current = 0x0b;
	placeMouse(places, current);
	_engine->showMouse(true);
	_engine->clearInput();
	const Common::Rect limits(2, 0xec, 0x273, 0x1d3);
	while (!_engine->shouldQuit()) {
		const int spot = pollSpot(spots, limits);
		screen.service();
		if (spot < 0 || moveSpot(places, spots[spot].value, current))
			continue;
		const uint32 value = spots[spot].value;
		if (value > 0xff) {
			// 0x2ff29
			result = 2;
			break;
		}
		// 0x2ff3f
		current = value;
		if (screen.message) {
			screen.message = false;
			screen.clearMessage();
		}
		if (value <= 0x19) {
			if (screen.count == kPasswordLength - 1)
				continue;
			screen.draw(4, 0x33 * screen.count + 0xa0, 0xb7);
			screen.light(value);
			screen.letters[screen.count++] = value;
		} else if (value < 0x1d) {
			screen.light(0x1a);
			screen.clear();
			screen.clearLetters();
			_screen.present("password-clear");
		} else {
			screen.light(0x1b);
			const int answer = screen.check(again);
			if (answer) {
				result = answer == 1 ? 1 : 0;
				break;
			}
		}
	}
	_engine->showMouse(false);
	endSpecial();
}

// Three buttons that have to be pressed the right number of times.

void UAKMGame::pressButtons(uint16 flag) {
	// 0x32376
	byte &result = _state.u8(GameState::kFlags + flag);
	result = 0;
	const Common::Array<Common::Array<byte> > parts = specialParts(2);
	if (parts.size() < 6)
		error("SPECIAL.AP has no buttons");
	startSpecial(0, 1, 0, false);
	_engine->showMouse(false);
	_screen.present("buttons-start");
	_screen.fadeIn(0, 256, 0x40, "buttons-fade");
	setSpecialCursor(parts[4], 2, 3);
	const Common::Array<Spot> spots = readSpots(_exe.data(kButtonSpots, kButtonSpotCount * 14), kButtonSpotCount * 14);
	const byte *places = _exe.data(kButtonPlaces, 4 * 8);
	uint current = 0;
	placeMouse(places, current);
	_engine->showMouse(true);
	_engine->clearInput();
	byte *counts = &_state.u8(kButtonCounts);
	const byte *solution = _exe.data(kButtonSolution, 4);
	bool first = true;
	while (!_engine->shouldQuit()) {
		const int spot = pollSpot(spots, Common::Rect(0, 0, 639, 479));
		if (spot < 0 || moveSpot(places, spots[spot].value, current))
			continue;
		const uint32 value = spots[spot].value;
		if (value == kButtonsLeave)
			break;
		uint button = 0;
		if (value == kButtonFirst) {
			if (first || counts[1] || counts[2])
				memset(counts, 0, 4);
		} else if (value == kButtonSecond) {
			button = 1;
			if (counts[2])
				counts[3] = 1;
		} else if (value == kButtonThird) {
			button = 2;
		} else {
			error("Button %x is unknown", value);
		}
		current = button;
		if (!++counts[button])
			counts[3] = 1;
		// 0x322d4
		const int x = _exe.u16(kButtonColumns + button * 2);
		for (uint i = 0; i < 3; i++) {
			_screen.drawSprite(parts[i].data(), parts[i].size(), x, 0x111);
			specialWait(3, "button");
		}
		playSpecialSound(parts[5]);
		first = false;
		if (!memcmp(counts, solution, 4)) {
			// 0x3245b
			for (uint i = 0; i < 3; i++)
				_screen.drawSprite(parts[3].data(), parts[3].size(), _exe.u16(kButtonColumns + i * 2) + 0x19, 0x12c);
			specialWait(60, "buttons-right");
			result = 1;
			break;
		}
	}
	if (counts[3] != 1) {
		// 0x3259d
		for (uint i = 0; i < 3 && counts[i] == solution[i]; i++) {
			const uint bit = kButtonScore + i * 2;
			byte &bits = _state.u8(GameState::kScoreBits + bit / 8);
			if (!(bits & (1 << (bit & 7))))
				_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) + 1);
			bits |= 1 << (bit & 7);
		}
	}
	_engine->showMouse(false);
	endSpecial();
}

// The computer of Dubois.

void UAKMGame::playDeltaMovie(uint file, uint index, int x, int y, uint ticks) {
	// 0x39ff9: a picture, and the changes from one picture to the next one.
	Element element;
	element.file = file;
	element.element = index;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
	if (!stream)
		error("The movie of the computer is missing");
	const uint frames = stream->readUint16LE(), width = stream->readUint16LE(), height = stream->readUint16LE();
	stream->readByte();
	const byte flags = stream->readByte();
	if (!(flags & 1) || x + width > 640 || y + height > 480)
		error("The movie of the computer is of another kind");
	bool paused = false;
	// The original does not show the last change.
	for (uint frameIndex = 0; frameIndex + 1 < frames && !_engine->shouldQuit(); frameIndex++) {
		const uint32 size = flags & 2 ? stream->readUint32LE() : stream->readUint16LE();
		Common::Array<byte> data(size);
		if (!size || stream->read(data.data(), size) != size)
			error("The movie of the computer ends too soon");
		if (frameIndex == 0) {
			if (size < width * height)
				error("The movie of the computer has a bad picture");
			for (uint row = 0; row < height; row++)
				memcpy(_screen.surface().getBasePtr(x, y + row), &data[row * width], width);
			_screen.present("delta-movie");
			continue;
		}
		// 0x381ec
		uint32 pos = 0;
		for (uint32 i = 0; i < size;) {
			const byte code = data[i++];
			if (code & 0x80) {
				pos += code & 0x7f;
				continue;
			}
			for (uint left = code; left && i < size; left--, pos++, i++) {
				if (pos < width * height)
					*(byte *)_screen.surface().getBasePtr(x + pos % width, y + pos / width) = data[i];
			}
		}
		uint tick = 0;
		while ((tick < ticks || paused) && !_engine->shouldQuit()) {
			_engine->waitTicks(1);
			if (!paused)
				tick++;
			// 0x8a342: Esc and Space end the movie, a click or P stops it. The
			// next key or click goes on, or ends it as well if it is a click.
			Common::Point pos2;
			bool stop = false, pause = false;
			if (_engine->takeClick(pos2)) {
				stop = paused;
				pause = true;
			} else if (_engine->hasKey()) {
				const Common::KeyCode key = _engine->takeKey();
				stop = key == Common::KEYCODE_ESCAPE || key == Common::KEYCODE_SPACE;
				pause = paused || key == Common::KEYCODE_p;
			}
			if (stop)
				return;
			if (pause)
				paused = !paused;
		}
		_screen.present("delta-movie");
	}
	specialWait(60, "delta-movie-end");
}

void UAKMGame::duboisComputer() {
	// 0x1ea3d
	const Common::Rect window(0x6e, 0x5f, 0x6e + 0x1a4, 0x5f + 0x12b);
	_screen.pushPalette();
	_screen.fadeOut();
	_screen.clear();
	const Common::Array<byte> colors = specialPart(0, kDuboisFile), pixels = specialPart(1, kDuboisFile);
	const Common::Array<Common::Array<byte> > parts = specialParts(2, kDuboisFile);
	if (colors.size() < 768 || pixels.size() < 640 * 480 || parts.size() < 28 || parts[0].size() < 13 * 28)
		error("DUBCOMP.AP is not complete");
	memcpy(_screen.palette(), colors.data(), 768);
	memset(_screen.palette() + 0x6c, 0, 4);
	memcpy(_screen.surface().getPixels(), pixels.data(), 640 * 480);
	_engine->showMouse(false);
	_screen.present("dubois-start");
	_screen.fadeIn(0, 0xf4, 8, "dubois-fade");
	setSpecialCursor(parts[14], 0, 0);

	// 0x1ebc3
	#define SPRITE(index, x, y) _screen.drawSprite(parts[index].data(), parts[index].size(), x, y)
	SPRITE(1, 0x8b, 0xe2);
	_screen.present("dubois-intro");
	_screen.fadeIn(0xf4, 12, 0x40, "dubois-intro");
	_engine->waitTicks(60);
	_screen.fadeOut(0xf4, 12, 0x10);
	SPRITE(2, 0x7b, 0xe2);
	for (uint i = 0; i < 8 && !_engine->shouldQuit(); i++) {
		_screen.fadeIn(0xf4, 12, 0x40, "dubois-blink");
		_engine->waitTicks(6);
		_screen.fadeOut(0xf4, 12, 0x40);
		_engine->waitTicks(6);
	}
	drawSpecialImage(parts[3], window);
	_screen.fadeIn(0xf4, 12, 8, "dubois-title");
	_engine->waitTicks(60);

	const Common::Array<byte> &table = parts[0];
	uint page = 0, current = 0;
	bool done = false, move = true;
	while (!done && !_engine->shouldQuit()) {
		// 0x1ecc7
		if (page >= 13)
			error("Dubois' computer has no page %u", page);
		const byte *entry = &table[page * 28];
		const uint shown = page;
		_screen.fadeOut(0xf4, 12);
		_engine->showMouse(false);
		drawSpecialImage(parts[15 + page], window);
		// 0x1e9b8
		const int play = READ_LE_UINT16(entry + 10), leave = READ_LE_UINT16(entry + 12), index = READ_LE_UINT16(entry + 14);
		const int next = READ_LE_UINT16(entry + 16), previous = READ_LE_UINT16(entry + 18);
		if (play)
			SPRITE(8, play, 0x152);
		SPRITE(6, leave, 0x172);
		if (index)
			SPRITE(10, index, 0x172);
		if (next)
			SPRITE(4, next, 0x172);
		if (previous)
			SPRITE(12, previous, 0x172);
		const Common::Rect limits(READ_LE_UINT16(entry + 24), READ_LE_UINT16(entry + 20), READ_LE_UINT16(entry + 26), READ_LE_UINT16(entry + 22));
		const uint32 placeOffset = READ_LE_UINT32(entry), spotOffset = READ_LE_UINT32(entry + 4);
		if (placeOffset + 8 > table.size() || spotOffset + 14 > table.size())
			error("Dubois' computer has a bad page %u", page);
		const byte *places = &table[placeOffset];
		const Common::Array<Spot> spots = readSpots(&table[spotOffset], table.size() - spotOffset);
		if (move)
			placeMouse(places, current);
		move = false;
		_engine->showMouse(true);
		_screen.fadeIn(0xf4, 12, 8, "dubois-page");
		_engine->clearInput();
		while (!done && page == shown && !_engine->shouldQuit()) {
			const int spot = pollSpot(spots, limits);
			if (spot < 0 || moveSpot(places, spots[spot].value, current))
				continue;
			const uint32 value = spots[spot].value;
			switch (value >> 8) {
			case 0: // 0x1ee55
				page = _exe.u8(kDuboisPages + value);
				if (page < 13)
					current = table[page * 28 + 8];
				move = true;
				break;
			case 5: // 0x1edda
				SPRITE(7, leave, 0x172);
				specialWait(10, "dubois-button");
				done = true;
				break;
			case 6: // 0x1ee0f
				SPRITE(11, index, 0x172);
				specialWait(10, "dubois-button");
				current = entry[9];
				move = true;
				page = 0;
				break;
			case 7: // 0x1eda6
				SPRITE(5, next, 0x172);
				specialWait(10, "dubois-button");
				page++;
				break;
			case 8: // 0x1ee86
				SPRITE(13, previous, 0x172);
				specialWait(10, "dubois-button");
				page--;
				break;
			case 9: { // 0x1eeba
				_engine->showMouse(false);
				SPRITE(9, play, 0x152);
				specialWait(8, "dubois-button");
				SPRITE(8, play, 0x152);
				_screen.present("dubois-button");
				Common::Array<byte> saved(0xf1 * 0xc2);
				for (int row = 0; row < 0xc2; row++)
					memcpy(&saved[row * 0xf1], _screen.surface().getBasePtr(0xc5, 0x76 + row), 0xf1);
				_engine->clearInput();
				playDeltaMovie(kDuboisFile, 3, 0xc5, 0x76, 5);
				for (int row = 0; row < 0xc2; row++)
					memcpy(_screen.surface().getBasePtr(0xc5, 0x76 + row), &saved[row * 0xf1], 0xf1);
				_screen.present("dubois-movie-end");
				_engine->clearInput();
				_engine->showMouse(true);
				break;
			}
			default:
				error("Dubois' computer has a bad button %x", value);
			}
		}
	}
	#undef SPRITE
	_engine->showMouse(false);
	endSpecial();
}

// A computer with three pages.

void UAKMGame::threePages() {
	// 0x146e8
	const Common::Rect window(0x5a, 0x43, 0x5a + 0x1c7, 0x43 + 0x142);
	startSpecial(0x31, 0x32, 0, false);
	_engine->showMouse(false);
	_screen.present("pages-start");
	_screen.fadeIn(0, 256, 8, "pages-fade");
	setSpecialCursor(specialPart(0x34), 0, 0);
	const Common::Array<Common::Array<byte> > parts = specialParts(0x33);
	if (parts.size() < 18)
		error("SPECIAL.AP has no parts of the computer");
	#define SPRITE(index, x, y) _screen.drawSprite(parts[index].data(), parts[index].size(), x, y)

	// 0x14876
	_engine->waitTicks(30);
	for (uint i = 0; i < 3; i++) {
		const uint32 entry = kPagesFrames + i * 8;
		const Common::Rect frameRect(_exe.u16(entry), _exe.u16(entry + 2), _exe.u16(entry + 4) + 1, _exe.u16(entry + 6) + 1);
		_screen.surface().frameRect(frameRect, 1);
		specialWait(10, "pages-intro");
		_screen.surface().frameRect(frameRect, 0);
	}
	for (uint i = 0; i < 23 && !_engine->shouldQuit(); i++) {
		const byte *entry = _exe.data(kPagesText + i * 6, 6);
		const Common::Rect clip(0, READ_LE_UINT16(entry + 1), 640, READ_LE_UINT16(entry + 3) + 1);
		const bool lower = entry[0] >= 10 && entry[0] <= 15;
		drawClippedSprite(parts[entry[0]], lower ? 0x87 : 0x5a, lower ? 0xe8 : 0x43, clip);
		specialWait(entry[5], "pages-intro");
	}
	_screen.fillRect(Common::Rect(0x5a, 0x43, 0x221, 0x185));
	for (uint i = 0; i < 5 && !_engine->shouldQuit(); i++) {
		SPRITE(16, 0x69, 0x50);
		specialWait(10, "pages-intro");
		_screen.fillRect(Common::Rect(0x69, 0x50, 0xa5, 0x5e));
		specialWait(10, "pages-intro");
	}
	_screen.fadeOut(0xfa, 6, 0x40);
	SPRITE(17, 0x8f, 0x56);
	_screen.fadeIn(0xfa, 6, 8, "pages-title");
	_engine->waitTicks(90);
	_screen.fadeOut(0xfa, 6);

	const byte *places = _exe.data(kPagesPlaces, 3 * 8);
	const Common::Array<Spot> spots = readSpots(_exe.data(kPagesSpots, kPagesSpotCount * 14), kPagesSpotCount * 14);
	const Common::Rect limits(0x5a, 0x43, 0x217, 0x175);
	uint current = 1, page = 0, shown = 0xff;
	byte mask = 0;
	placeMouse(places, current);
	_engine->clearInput();
	while (!_engine->shouldQuit()) {
		if (page != shown) {
			// 0x14abc
			shown = page;
			_engine->showMouse(false);
			_screen.fadeOut(0xfa, 6);
			drawSpecialImage(parts[page], window);
			SPRITE(5, 0x150, 0x16b);
			mask = 1;
			if (page != 2) {
				SPRITE(3, 0x1a5, 0x16b);
				mask |= 2;
			}
			if (page) {
				SPRITE(7, 0x1c8, 0x16b);
				mask |= 4;
			}
			_screen.fadeIn(0xfa, 6, 1, "pages-page");
			_engine->showMouse(true);
		}
		const int spot = pollSpot(spots, limits);
		if (spot < 0)
			continue;
		const uint32 value = spots[spot].value;
		if (value == kPagesLeft || value == kPagesRight) {
			// 0x14a5a and 0x14a77: past a button that is not there.
			const uint32 direction = value == kPagesLeft ? kMoveLeft : kMoveRight;
			moveSpot(places, direction, current);
			if (!(mask & (1 << current)))
				moveSpot(places, direction, current);
		} else if (value == kPagesExit) {
			break;
		} else if (value == kPagesNext) {
			if (page < 2)
				page++;
		} else if (value == kPagesPrevious) {
			if (page)
				page--;
		}
	}
	#undef SPRITE
	_engine->showMouse(false);
	_screen.fadeOut(0xfa, 6);
	_engine->waitTicks(60);
	_screen.fadeOut(0, 0xfa);
	endSpecial();
}

// The stasis machine.

struct UAKMGame::Stasis {
	enum {
		kFile = 0xb9,
		kSoundFile = 0xbc,
		kSpots = 0x9b77c,
		kSpotCount = 19,
		kPlaces = 0x9b734,
		kPlaceCount = 9,
		kDefaults = 0x9b5ea,
		kSteps = 0x9b606,
		kStepCount = 12,
		kStepSize = 16,
		kItems = 0x9b6c8,
		kLampColumns = 0x9b71c,
		kTextRecord = 0x9b886,
		kIntroText = 0x9d182,
		kSliderText = 0x9d2f6,
		kButtonText = 0x9d373,
		kPhaseText = 0x9d402,
		kShown = 0xb7b81,
		kLamps = 0xb7b83,
		kLeft = 0xb7b6b,
		kRight = 0xb7b69,
		kMovieX = 0x1fe,
		kMovieY = 0x85,
		kMovieTicks = 6,
		kNone = 0xff,
		kSliderTop = 0x8e,
		kSliderBottom = 0xfc,
		kCoverScore = 0x398
	};
	enum {
		kPowerOn = 0x800,
		kCoverOpen = 0x80,
		kFailed = 0x200,
		kEnded = 0x400,
		kSolved = 8,
		kWarnMovie = 0x1000,
		kFailMovie = 0x2000,
		kWarnLight = 0x20
	};

	UAKMGame &game;
	Common::Array<Common::Array<byte> > sprites;
	TextArea area;
	uint16 wanted = 0, lamps = 0, left = 0, right = 0;
	uint step = 0;
	bool blink = false, warning = false, leave = false, changed = false;
	uint blinkPeriod = 0, blinkTicks = 0, warnTicks = 0;
	byte warnControl = 0, warnCount = 0, warnOther = 0, wrongButtons = 0;
	bool warned = false;
	byte speech[2] = { kNone, kNone };
	uint32 speechText = 0;

	// A movie that plays beside the rest.
	Common::Array<byte> movieData;
	byte movie = kNone;
	uint movieFrames = 0, movieWidth = 0, movieHeight = 0, movieFrame = 0, movieTicks = 0;
	uint32 moviePos = 0;

	Stasis(UAKMGame &owner) : game(owner), area(owner._exe, kTextRecord) {
		sprites = game.specialParts(2, kFile);
		if (sprites.size() < 38)
			error("STASIS.AP has too few sprites");
	}

	uint16 state(uint32 address) const { return game._state.u16(address); }
	void setState(uint32 address, uint16 value) { game._state.setU16(address, value); }
	uint16 stepValue(uint index) const { return game._exe.u16(kSteps + step * kStepSize + index); }
	byte stepControl() const { return game._exe.u8(kSteps + step * kStepSize); }

	void draw(uint sprite, int x, int y) {
		game._screen.drawSprite(sprites[sprite].data(), sprites[sprite].size(), x, y);
		changed = true;
	}
	void item(uint index, bool on) {
		// 0x362ad
		const uint32 entry = kItems + index * 6;
		draw(game._exe.u16(entry) + (on ? 1 : 0), game._exe.u16(entry + 2), game._exe.u16(entry + 4));
	}
	void score(uint bit) {
		byte &bits = game._state.u8(GameState::kScoreBits + bit / 8);
		if (!(bits & 1 << (bit & 7))) {
			bits |= 1 << (bit & 7);
			game._state.setU16(GameState::kPoints, game._state.u16(GameState::kPoints) + 1);
		}
	}
	void drawCover() {
		// 0x3626a
		uint sprite = 0;
		if (wanted & kPowerOn)
			sprite = wanted & 0x440 ? 2 : 1;
		draw(sprite, 0x1f7, 0x77);
	}
	void drawSlider(uint back, uint knob, int x, uint16 y) {
		const Common::Rect clip(x, kSliderTop, x + 0x12, kSliderTop + 0x80);
		game.drawClippedSprite(sprites[back], x, kSliderTop, clip);
		game.drawClippedSprite(sprites[knob], x, y, clip);
		changed = true;
	}
	void updateLeft() {
		// 0x364e3
		const uint16 value = wanted & kPowerOn ? left : game._exe.u8(kDefaults);
		if (value != state(kLeft)) {
			setState(kLeft, value);
			drawSlider(0x12, 0x11, 0x6c, value);
		}
	}
	void updateRight() {
		// 0x36437
		const uint16 value = wanted & kPowerOn ? right : game._exe.u8(kDefaults + 1);
		if (value != state(kRight)) {
			setState(kRight, value);
			drawSlider(0x13, 0x21, 0x1be, value);
		}
	}
	void drawLamps() {
		// 0x362e7
		const uint16 lit = wanted & kPowerOn ? lamps : 0;
		const uint16 other = lit ^ state(kLamps);
		for (uint i = 0; i < kStepCount; i++) {
			if (!(other & 1 << i))
				continue;
			const int x = game._exe.u16(kLampColumns + i * 2);
			game._screen.fillRect(Common::Rect(x, 0x17f, x + 0x15, 0x194), lit & 1 << i ? 0x97 : 0xb0);
			changed = true;
		}
		setState(kLamps, lit);
	}
	void restartBlink() {
		// 0x3728a
		blinkPeriod = wanted & 4 ? 0x1e : wanted & 2 ? 0x37 : 0x50;
		if (!blink || blinkTicks > blinkPeriod)
			blinkTicks = blinkPeriod;
		blink = true;
	}
	void fail() {
		wanted &= 0xfeff;
		wanted |= 0x2200;
	}
	void warn(byte control) {
		// 0x376af
		const bool slider = control == 0 || control == 5;
		if (!slider)
			wrongButtons++;
		if (!warning) {
			warnTicks = 0x2c;
			setState(GameState::kTimerPeriods + 28 * 2, 0x2c);
			setState(GameState::kTimers + 28 * 2, 0x2c);
			warning = true;
			warnCount = 0;
			warnControl = control;
			warnOther = 0;
			if (wrongButtons >= 2) {
				fail();
				return;
			}
			wanted |= kWarnMovie;
			if (!warned) {
				warned = true;
				speech[0] = 1;
				speech[1] = slider ? 2 : 3;
				speechText = slider ? kSliderText : kButtonText;
			}
			return;
		}
		if (wrongButtons >= 2) {
			fail();
			return;
		}
		if (warnControl == control && slider)
			return;
		if (warnControl != 0 && warnControl != 5 && slider)
			warnControl = control;
		if (++warnOther >= 2)
			fail();
	}
	void stopWarning() {
		warning = false;
		wanted &= ~kWarnLight;
	}
	void advance() {
		// 0x36f12
		const byte lamp = game._exe.u8(kSteps + step * kStepSize + 11);
		const uint16 flags = stepValue(12), scored = stepValue(14);
		if (!(lamps & 1 << lamp)) {
			lamps |= 1 << lamp;
			if (lamps == 1) {
				speech[0] = 4;
				speechText = kPhaseText;
			}
		}
		wanted |= flags;
		step++;
		wrongButtons = 0;
		restartBlink();
		stopWarning();
		check();
		score(scored * 2);
	}
	void check() {
		// 0x36fb7
		// Read-only log of the machine for steering by the log, when something changed.
		static uint32 lastLog = 0xffffffff;
		const uint32 now = (step << 24) ^ (state(kLeft) << 16) ^ (state(kRight) << 8) ^ state(kShown);
		if (now != lastLog) {
			lastLog = now;
			debug(1, "Stasis check: step %u left %u right %u shown %x", step, state(kLeft), state(kRight), state(kShown));
		}
		if (state(kShown) & 0x600 || step >= kStepCount)
			return;
		if (state(kLeft) < stepValue(3) || state(kLeft) > stepValue(5)) {
			warn(0);
		} else {
			if (warning && warnControl == 0)
				stopWarning();
			if (stepControl() == 0 && ABS<int>(state(kLeft) - stepValue(1)) <= 2) {
				advance();
				return;
			}
		}
		if (state(kRight) < stepValue(7) || state(kRight) > stepValue(9)) {
			warn(5);
			return;
		}
		if (warning && warnControl == 5)
			stopWarning();
		if (stepControl() == 5 && ABS<int>(state(kRight) - stepValue(1)) <= 2)
			advance();
	}
	void useButton(byte control) {
		// 0x36f8d
		if (state(kShown) & 0x600 || step >= kStepCount)
			return;
		if (control == stepControl())
			advance();
		else
			warn(control);
	}
	void updateBlink() {
		// 0x36145
		if (blink && !blinkTicks) {
			blinkTicks = blinkPeriod;
			wanted ^= 1;
			item(0, wanted & 1);
			setState(kShown, (state(kShown) & ~1) | (wanted & 1));
		}
		if (warning && !warnTicks) {
			warnTicks = 0x2c;
			wanted ^= kWarnLight;
			setState(kShown, (state(kShown) & ~kWarnLight) | (wanted & kWarnLight));
			item(2, wanted & kWarnLight);
			if (!(wanted & kFailMovie) && ++warnCount >= 10) {
				if (warnControl != 0 && warnControl != 5) {
					stopWarning();
					setState(kShown, state(kShown) | kWarnLight);
				} else {
					warn(10);
				}
			}
		}
		if (warning && !(wanted & (kWarnMovie | kFailMovie)) && warnCount <= 7)
			wanted |= kWarnMovie;
	}
	void startMovie(byte index) {
		// 0x372d9: when the other movie has ended.
		while (movie != kNone && !game._engine->shouldQuit()) {
			tick();
			updateBlink();
			updateMovie();
			show();
		}
		movieData = game.specialPart(3 + index, kFile);
		if (movieData.size() < 8 || movieData[7])
			error("A movie of the stasis machine is of another kind");
		movieFrames = READ_LE_UINT16(&movieData[0]);
		movieWidth = READ_LE_UINT16(&movieData[2]);
		movieHeight = READ_LE_UINT16(&movieData[4]);
		moviePos = 8;
		movieFrame = 0;
		movieTicks = 0;
		movie = index;
	}
	void updateMovie() {
		// 0x370c3
		if (movie == kNone || movieTicks)
			return;
		// 0x3a261: the changes of the next picture. The last one is not shown.
		if (movieFrame + 2 < movieFrames && moviePos + 2 <= movieData.size()) {
			const uint32 size = READ_LE_UINT16(&movieData[moviePos]);
			moviePos += 2;
			const uint32 end = MIN<uint32>(moviePos + size, movieData.size());
			uint32 pos = 0;
			while (moviePos < end) {
				const byte code = movieData[moviePos++];
				if (code & 0x80) {
					pos += code & 0x7f;
					continue;
				}
				for (uint count = code; count && moviePos < end; count--, pos++, moviePos++) {
					if (pos < movieWidth * movieHeight)
						*(byte *)game._screen.surface().getBasePtr(kMovieX + pos % movieWidth, kMovieY + pos / movieWidth) = movieData[moviePos];
				}
			}
			movieFrame++;
			movieTicks = kMovieTicks;
			changed = true;
			return;
		}
		if (movie == 1) {
			wanted |= 0x440;
			wanted &= 0xdfde;
			warning = false;
			blink = false;
		} else {
			wanted &= ~kWarnMovie;
		}
		movie = kNone;
	}
	void tick() {
		game._engine->waitTicks(1);
		if (blinkTicks)
			blinkTicks--;
		if (warnTicks)
			warnTicks--;
		if (movieTicks)
			movieTicks--;
	}
	void wait(uint ticks) {
		while (ticks-- && !game._engine->shouldQuit())
			tick();
	}
	void show() {
		if (changed)
			game._screen.present("stasis");
		changed = false;
	}
	void update() {
		// 0x3712d
		drawLamps();
		updateRight();
		updateLeft();
		updateBlink();
		updateMovie();
		uint16 now = wanted;
		if (!(now & kPowerOn))
			now &= 0xcf81;
		const uint16 other = now ^ state(kShown);
		static const struct {
			uint16 bit;
			byte item;
		} lights[] = { { 0x800, 7 }, { 1, 0 }, { 0x10, 1 }, { 0x20, 2 }, { 0x40, 3 }, { 2, 4 }, { 4, 5 }, { 8, 6 } };
		for (uint i = 0; i < ARRAYSIZE(lights); i++) {
			if (other & lights[i].bit)
				item(lights[i].item, (now & lights[i].bit) != 0);
		}
		if (other & now & kFailMovie) {
			startMovie(1);
			now &= ~kWarnMovie;
		} else if (other & now & kWarnMovie) {
			startMovie(0);
		}
		setState(kShown, now);
		show();
	}
	void clearText() {
		// 0x3764a
		game._screen.fillRect(Common::Rect(0, 0x1ac, 0x280, 0x1e0), 1);
		changed = true;
	}
	void drawText() {
		if (!game._textOn)
			return;
		changed = true;
		const Common::Array<Common::String> lines = game.wrapText(game._exe.string(speechText), area.textWidth);
		for (uint i = 0; i < area.lineCount; i++)
			game.drawTextLine(i < lines.size() ? lines[i] : Common::String(), area, area.textY + i * area.lineHeight, game._styleColors);
	}
	void speak() {
		// 0x37463
		if (speech[0] == kNone && speech[1] == kNone)
			return;
		const byte sounds[2] = { speech[0], speech[1] };
		game._engine->showMouse(false);
		drawText();
		show();
		const byte kept = warnCount;
		bool stop = false;
		for (uint i = 0; i < 2 && !stop; i++) {
			if (sounds[i] == kNone)
				continue;
			game.playSpecialSound(game.specialPart(sounds[i], kSoundFile));
			game._engine->clearInput();
			while (!stop && game._engine->mixer()->isSoundHandleActive(game._specialSound) && !game._engine->shouldQuit()) {
				tick();
				update();
				warnCount = kept;
				Common::Point pos;
				// 0x375bc
				if (game._engine->takeMiddleClick()) {
					stop = true;
				} else if (game._engine->hasKey()) {
					const byte key = scanCode(game._engine->takeKey());
					stop = key == 0x39 || key == 0x01 || key == 0x1c;
					if (key == 0x2d || key == 0x3f) {
						// 0x3768a
						game._textOn = !game._textOn;
						if (!game._textOn)
							clearText();
						drawText();
						show();
					}
				}
			}
		}
		game.playSpecialSound(Common::Array<byte>());
		clearText();
		show();
		speech[0] = speech[1] = kNone;
		game._engine->showMouse(true);
		game._engine->clearInput();
	}
	void press(uint index) {
		item(index, false);
		show();
		wait(6);
		item(index, true);
		show();
	}
	void moveKnob(int by, byte *places, uint &current) {
		// 0x36960, 0x36a40
		const Common::Point pos = game._engine->mousePos();
		if (!(state(kShown) & kPowerOn) || pos.y < 0x8e || pos.y > 0x10d)
			return;
		if (pos.x >= 0x6c && pos.x <= 0x7d) {
			left = CLIP<int>(state(kLeft) + by, kSliderTop, kSliderBottom);
			updateLeft();
			WRITE_LE_UINT16(places + 2, state(kLeft) + 9);
			current = 0;
			check();
		} else if (pos.x >= 0x1be && pos.x <= 0x1cf) {
			right = CLIP<int>(state(kRight) + by, kSliderTop, kSliderBottom);
			updateRight();
			WRITE_LE_UINT16(places + 5 * 8 + 2, state(kRight) + 9);
			current = 5;
			check();
		}
	}
	void drag(bool first, byte *places) {
		// 0x36dc6, 0x36c1c
		if (!(state(kShown) & kPowerOn))
			return;
		game._engine->showMouse(false);
		do {
			game.keepMouse(first ? 0x6c : 0x1be, first ? 0x7d : 0x1cf, 0x8e, 0x10d);
			(first ? left : right) = CLIP<int>(game._engine->mousePos().y - 9, kSliderTop, kSliderBottom);
			if (first)
				updateLeft();
			else
				updateRight();
			check();
			update();
			if (speech[0] != kNone)
				break;
			tick();
		} while (!game._engine->shouldQuit() && (game._engine->isLeftDown() || game._engine->isRightDown()));
		game._engine->showMouse(true);
		game._engine->clearInput();
		WRITE_LE_UINT16(places + (first ? 2 : 5 * 8 + 2), state(first ? kLeft : kRight) + 9);
	}
	void power() {
		// 0x36cf9
		warning = false;
		for (uint i = 0; i < area.lineCount; i++)
			game.drawTextLine(Common::String(), area, area.textY + i * area.lineHeight, nullptr);
		changed = true;
		wanted ^= kPowerOn;
		if (wanted & kPowerOn) {
			if (!(state(kShown) & kCoverOpen)) {
				game._engine->showMouse(false);
				item(7, true);
				for (uint i = 0; i < 100; i++) {
					// 0x36ea3: the original has no wait between the steps.
					game.drawClippedSprite(sprites[0], 0x193 + i, 0x77, Common::Rect(0x1f8, 0, 640, 480));
					if (i % 4 == 3) {
						changed = true;
						show();
						tick();
					}
				}
				setState(kShown, state(kShown) | kCoverOpen);
				wanted |= kCoverOpen;
				score(kCoverScore);
				game._engine->showMouse(true);
			}
			drawCover();
			if (!(wanted & kEnded))
				restartBlink();
			return;
		}
		blink = false;
		uint16 now = wanted & ~1;
		drawCover();
		if (wanted & kFailed)
			now |= 0x440;
		movie = kNone;
		wanted = (now & 0xccff) | 0x440;
		leave = true;
	}
};

void UAKMGame::stasisMachine(uint16 flag) {
	// 0x3731e
	_screen.pushPalette();
	_screen.fadeOut();
	_screen.clear();
	Stasis machine(*this);
	const Common::Array<byte> colors = specialPart(0, Stasis::kFile), pixels = specialPart(1, Stasis::kFile);
	if (colors.size() < 768)
		error("STASIS.AP has no colours");
	memcpy(_screen.palette(), colors.data(), 768);
	const bool packed = isPackedBlock(pixels.data(), pixels.size());
	if (!packed && pixels.size() < 640 * 480)
		error("STASIS.AP has no picture");
	if (packed)
		drawSpecialImage(pixels, Common::Rect(0, 0, 640, 480));
	else
		memcpy(_screen.surface().getPixels(), pixels.data(), 640 * 480);

	// 0x36590
	machine.wanted = _state.u16(Stasis::kShown) & 0xc03e;
	_state.setU16(Stasis::kShown, 0);
	machine.lamps = _state.u16(Stasis::kLamps);
	_state.setU16(Stasis::kLamps, 0);
	while (machine.step < Stasis::kStepCount && machine.lamps & 1 << machine.step)
		machine.step++;
	const uint32 defaults = Stasis::kDefaults + machine.step * 2;
	const uint16 oldLeft = _state.u16(Stasis::kLeft), oldRight = _state.u16(Stasis::kRight);
	machine.left = oldLeft >= machine.stepValue(3) && oldLeft <= machine.stepValue(5) ? oldLeft : _exe.u8(defaults);
	machine.right = oldRight >= machine.stepValue(7) && oldRight <= machine.stepValue(9) ? oldRight : _exe.u8(defaults + 1);
	_state.setU16(Stasis::kLeft, 0);
	_state.setU16(Stasis::kRight, 0);
	const Common::Rect bar(0xc5, 0xe8, 0xcf, 0xe8 + 0x21);
	drawClippedSprite(machine.sprites[0x14], 0x9a, 0xe8, bar);
	drawClippedSprite(machine.sprites[0x15], 0x9a + 0x2c, 0xe8, bar);
	setSpecialCursor(machine.sprites[22], 2, 3);
	_engine->showMouse(false);
	machine.update();
	if (_state.u16(Stasis::kShown) & Stasis::kCoverOpen)
		machine.drawCover();
	_screen.present("stasis-start");
	_screen.fadeIn(0, 256, 8, "stasis-fade");
	if (!machine.lamps) {
		Caption caption;
		caption.frame = 0;
		caption.style = 0;
		caption.text = _exe.string(Stasis::kIntroText);
		caption.colors[0] = caption.colors[1] = 0x11;
		_captions.clear();
		_captions.push_back(caption);
		_redraw = false;
		_specialArea = &machine.area;
		Element element;
		element.file = Stasis::kSoundFile;
		element.element = 0;
		narration(element);
		clearCaptions();
		_specialArea = nullptr;
		_text.clear();
		_textColors[0] = _textColors[1] = 0;
	}

	const Common::Array<Spot> spots = readSpots(_exe.data(Stasis::kSpots, Stasis::kSpotCount * 14), Stasis::kSpotCount * 14);
	byte places[Stasis::kPlaceCount * 8];
	memcpy(places, _exe.data(Stasis::kPlaces, sizeof(places)), sizeof(places));
	uint current = 6;
	placeMouse(places, current);
	_engine->showMouse(true);
	_engine->clearInput();
	while (!_engine->shouldQuit() && !machine.leave) {
		machine.update();
		machine.speak();
		const uint16 shown = _state.u16(Stasis::kShown);
		if (shown & Stasis::kSolved || (shown & Stasis::kPowerOn && shown & 0x40))
			break;
		machine.tick();
		keepMouse(0x57, 0x1de, 0x2f, 0x10d);
		Common::Point pos;
		int spot = -1;
		if (_engine->takeClick(pos)) {
			spot = spotAt(spots, pos, 0);
		} else if (_engine->hasKey()) {
			const byte key = scanCode(_engine->takeKey());
			if (key)
				spot = spotAt(spots, pos, key);
		}
		if (spot < 0 || moveSpot(places, spots[spot].value, current))
			continue;
		debug(1, "Stasis: spot %x at %d,%d", spots[spot].value, pos.x, pos.y);
		const bool on = (shown & Stasis::kPowerOn) != 0;
		switch (spots[spot].value) {
		case 0x368d2:
		case 0x368ec:
		case 0x36906:
		case 0x36923: {
			static const uint32 handlers[] = { 0x368d2, 0x368ec, 0x36906, 0x36923 };
			for (byte i = 0; on && i < ARRAYSIZE(handlers); i++) {
				if (spots[spot].value != handlers[i])
					continue;
				current = i + 1;
				machine.press(8 + i);
				machine.useButton(i + 1);
			}
			break;
		}
		case 0x3693d:
			if (on)
				machine.press(13);
			machine.leave = true;
			break;
		case 0x36957:
			machine.moveKnob(0x80, places, current);
			break;
		case 0x36960:
			machine.moveKnob(5, places, current);
			break;
		case 0x36a37:
			machine.moveKnob(-0x80, places, current);
			break;
		case 0x36a40:
			machine.moveKnob(-5, places, current);
			break;
		case 0x36b17:
			machine.press(12);
			machine.wait(30);
			hints(false);
			// 0x36b59
			setSpecialCursor(machine.sprites[22], 2, 3);
			if (packed)
				drawSpecialImage(pixels, Common::Rect(0, 0, 640, 480));
			else
				memcpy(_screen.surface().getPixels(), pixels.data(), 640 * 480);
			if (_state.u16(Stasis::kShown) & Stasis::kCoverOpen)
				machine.drawCover();
			current = 7;
			_state.setU16(Stasis::kLeft, 0);
			_state.setU16(Stasis::kRight, 0);
			_state.setU16(Stasis::kShown, 0);
			_state.setU16(Stasis::kLamps, 0);
			machine.update();
			_screen.present("stasis-start");
			_screen.fadeIn(0, 256, 8, "stasis-fade");
			placeMouse(places, current);
			_engine->showMouse(true);
			_engine->clearInput();
			break;
		case 0x36c1c:
			machine.drag(false, places);
			current = 5;
			break;
		case 0x36cf9:
			machine.power();
			break;
		case 0x36dc6:
			machine.drag(true, places);
			current = 0;
			break;
		default:
			error("The handler %x of the stasis machine is unknown", spots[spot].value);
		}
	}
	_engine->showMouse(false);
	while (machine.movie != Stasis::kNone && !_engine->shouldQuit()) {
		machine.tick();
		machine.updateMovie();
		machine.show();
	}
	if (!machine.leave)
		specialWait(0x5a, "stasis-end");
	byte result = 0;
	if (machine.wanted & Stasis::kEnded)
		result = 3;
	else if (machine.wanted & Stasis::kSolved)
		result = 1;
	else if (machine.lamps)
		result = 2;
	_state.u8(GameState::kFlags + flag) = result;
	// 0x3682a
	playSpecialSound(Common::Array<byte>());
	_state.setU16(Stasis::kShown, machine.wanted & 0xcfff);
	_state.setU16(Stasis::kLamps, machine.lamps);
	_state.setU16(Stasis::kRight, machine.right);
	_state.setU16(Stasis::kLeft, machine.left);
	endSpecial();
}

// Items that open a device when the player examines them.

struct UAKMGame::Scraps {
	struct Piece {
		int x = 0, y = 0, width = 0, height = 0;
		byte order = 0, rotation = 0;
		Common::Array<byte> pixels;
	};
	UAKMGame &game;
	uint mode;
	Common::Array<Piece> pieces;
	Common::Array<uint> order; ///< From the bottom to the top.

	Scraps(UAKMGame &owner, uint index) : game(owner), mode(index) {
		const Common::Array<byte> data = game.specialPart(game._exe.u8(kScrapPieces + mode), game._exe.u8(kScrapFiles + mode));
		const uint count = game._exe.u8(kScrapCounts + mode);
		if (data.size() < 2 + (count + 1) * 4)
			error("No scraps in mode %u", mode);
		const uint32 state = stateAddress();
		pieces.resize(count);
		order.resize(count);
		for (uint i = 0; i < count; i++) {
			const uint32 offset = READ_LE_UINT32(&data[2 + i * 4]);
			if (offset + 4 > data.size())
				error("Bad scrap %u", i);
			Piece &piece = pieces[i];
			piece.width = READ_LE_UINT16(&data[offset]);
			piece.height = READ_LE_UINT16(&data[offset + 2]);
			const uint32 size = piece.width * piece.height;
			if (offset + 4 + size > data.size())
				error("Bad scrap %u", i);
			piece.pixels = Common::Array<byte>(&data[offset + 4], size);
			piece.x = game._state.u16(state + i * 6);
			piece.y = game._state.u16(state + i * 6 + 2);
			piece.order = game._state.u8(state + i * 6 + 4);
			piece.rotation = game._state.u8(state + i * 6 + 5) & 3;
			if (piece.order >= count)
				error("Bad order of scrap %u", i);
			order[piece.order] = i;
			Common::Point mouse;
			for (uint j = 0; j < piece.rotation; j++)
				rotate(piece, true, mouse);
		}
	}
	uint32 stateAddress() const { return game._exe.pointer(kScrapStates + mode * 4); }
	/** 0x2fb04 and 0x2fb51 */
	void rotate(Piece &piece, bool right, Common::Point &mouse) {
		Common::Array<byte> turned(piece.pixels.size());
		const int width = piece.height, height = piece.width;
		for (int row = 0; row < piece.height; row++) {
			for (int column = 0; column < piece.width; column++) {
				const uint target = right ? column * width + width - 1 - row : (height - 1 - column) * width + row;
				turned[target] = piece.pixels[row * piece.width + column];
			}
		}
		piece.pixels = turned;
		piece.width = width;
		piece.height = height;
		const int below = piece.y + height - 1 - kScrapBottom, past = piece.x + width - 1 - kScrapRight;
		if (below > 0) {
			piece.y -= below;
			mouse.y -= below;
		}
		if (past > 0) {
			piece.x -= past;
			mouse.x -= past;
		}
	}
	void draw() {
		// 0x2f5f9
		Graphics::Surface &surface = game._screen.surface();
		game._screen.fillRect(Common::Rect(kScrapLeft, kScrapTop, kScrapRight + 1, kScrapBottom + 1));
		for (uint i = 0; i < order.size(); i++) {
			const Piece &piece = pieces[order[i]];
			for (int row = 0; row < piece.height; row++) {
				for (int column = 0; column < piece.width; column++) {
					const byte pixel = piece.pixels[row * piece.width + column];
					if (pixel && piece.x + column < surface.w && piece.y + row < surface.h)
						*(byte *)surface.getBasePtr(piece.x + column, piece.y + row) = pixel;
				}
			}
		}
	}
	int pieceAt(const Common::Point &pos) const {
		// 0x2f68e
		for (uint i = order.size(); i-- > 0;) {
			const Piece &piece = pieces[order[i]];
			if (!mode && piece.order < kScrapFixed)
				continue;
			const int column = pos.x - piece.x, row = pos.y - piece.y;
			if (column >= 0 && row >= 0 && column < piece.width && row < piece.height && piece.pixels[row * piece.width + column])
				return order[i];
		}
		return -1;
	}
	void keep(const Piece &piece, const Common::Point &mouse) {
		// 0x2f741
		game.keepMouse(mouse.x - piece.x + kScrapLeft, kScrapRight + mouse.x - (piece.x + piece.width - 1),
			mouse.y - piece.y + kScrapTop, kScrapBottom + mouse.y - (piece.y + piece.height - 1));
	}
	void save() {
		// 0x2fa5b
		const uint32 state = stateAddress();
		for (uint i = 0; i < order.size(); i++)
			pieces[order[i]].order = i;
		for (uint i = 0; i < pieces.size(); i++) {
			game._state.setU16(state + i * 6, pieces[i].x);
			game._state.setU16(state + i * 6 + 2, pieces[i].y);
			game._state.u8(state + i * 6 + 4) = pieces[i].order;
			game._state.u8(state + i * 6 + 5) = pieces[i].rotation;
		}
	}
	bool isSolved(bool word) const {
		// 0x2fc43
		if (mode >= 2)
			return false;
		if (mode == 1) {
			for (uint i = 0; i + 1 < pieces.size() && !word; i++) {
				const int distance = pieces[i + 1].x - pieces[i].x;
				if (distance < 8 || distance > 12)
					return false;
			}
			return true;
		}
		for (uint i = 0; i < pieces.size() - 5; i++) {
			const int dx = pieces[i].x - pieces[i + 1].x - (int16)game._exe.u16(kScrapPlaces + i * 4);
			const int dy = pieces[i].y - pieces[i + 1].y - (int16)game._exe.u16(kScrapPlaces + i * 4 + 2);
			if (ABS(dx) > 5 || ABS(dy) > 5)
				return false;
		}
		return true;
	}
	/** 0x2f40b: move a scrap as long as a button of the mouse is down. Returns true when the puzzle is solved. */
	bool click(const Common::Point &pos) {
		const int index = pieceAt(pos);
		if (index < 0)
			return false;
		Piece &piece = pieces[index];
		for (uint i = 0; i < order.size(); i++) {
			if (order[i] == (uint)index) {
				order.remove_at(i);
				break;
			}
		}
		order.push_back(index);
		game._engine->showMouse(false);
		Common::Point last = pos;
		uint typed = 0;
		bool word = false;
		draw();
		do {
			game._screen.present("scraps");
			game._engine->waitTicks(1);
			keep(piece, last);
			const Common::Point now = game._engine->mousePos();
			// The mouse can be outside of its limits until the next event.
			piece.x = CLIP<int>(piece.x + now.x - last.x, kScrapLeft, MAX<int>(kScrapLeft, kScrapRight + 1 - piece.width));
			piece.y = CLIP<int>(piece.y + now.y - last.y, kScrapTop, MAX<int>(kScrapTop, kScrapBottom + 1 - piece.height));
			last = now;
			while (game._engine->hasKey()) {
				const byte key = scanCode(game._engine->takeKey());
				if (mode == 1) {
					if (!word && key == game._exe.u8(kScrapWord + typed) && ++typed == kScrapWordLength)
						word = true;
				} else if (key == kScanRight || key == kScanLeft) {
					piece.rotation = (piece.rotation + (key == kScanRight ? 1 : 3)) & 3;
					rotate(piece, key == kScanRight, last);
					game._engine->setMousePos(last);
				}
			}
			draw();
		} while ((game._engine->isLeftDown() || game._engine->isRightDown()) && !game._engine->shouldQuit());
		game._screen.present("scraps");
		game._engine->showMouse(true);
		game._engine->clearInput();
		save();
		return isSolved(word);
	}
};

void UAKMGame::loadDeviceColors(uint palette, uint file) {
	const Common::Array<byte> colors = specialPart(palette, file);
	for (uint i = kDeviceColor * 3; i < MIN<uint>(colors.size(), 768); i++)
		_screen.palette()[i] = colors[i];
}

Common::String UAKMGame::scrapsView() {
	// What a player sees of the scraps: where each piece lies and a visible point on it.
	if (_panelMode != kPanelScraps)
		return Common::String();
	const uint mode = scrapMode();
	if (mode > 1)
		return Common::String();
	Scraps scraps(*this, mode);
	Common::String text = Common::String::format("\nscraps mode=%u count=%u", mode, scraps.pieces.size());
	for (uint i = 0; i < scraps.pieces.size(); i++) {
		const Scraps::Piece &piece = scraps.pieces[i];
		int gx = -1, gy = -1;
		for (int row = 0; row < piece.height && gx < 0; row += 2) {
			for (int column = 0; column < piece.width; column += 2) {
				if (scraps.pieceAt(Common::Point(piece.x + column, piece.y + row)) == (int)i) {
					gx = piece.x + column;
					gy = piece.y + row;
					break;
				}
			}
		}
		text += Common::String::format("\n  piece %u at=%d,%d size=%d,%d order=%u rotation=%u grab=%d,%d", i, piece.x, piece.y,
			piece.width, piece.height, piece.order, piece.rotation, gx, gy);
	}
	if (!mode) {
		text += "\n  places";
		for (uint i = 0; i + 5 < scraps.pieces.size(); i++)
			text += Common::String::format(" %d,%d", (int16)_exe.u16(kScrapPlaces + i * 4), (int16)_exe.u16(kScrapPlaces + i * 4 + 2));
	}
	return text;
}

uint UAKMGame::scrapMode() const {
	return _deviceItem == kItemScraps ? 0 : _deviceItem == kItemShreds ? 1 : 2;
}

void UAKMGame::openScraps() {
	// 0x1b604
	if (_panelMode == kPanelScraps && _deviceItem == _selectedItem) {
		animatePending();
		return;
	}
	_deviceItem = _selectedItem;
	const uint mode = scrapMode();
	openPanel(kPanelScraps);
	_screen.fadeOut(kDeviceColor, kDeviceColorCount, kDeviceFadeStep);
	_screen.fillRect(Common::Rect(8, 6, 8 + 432, 6 + 326));
	const uint32 bit = _exe.u16(kScrapScores + mode * 2) * 2;
	_state.u8(GameState::kScoreBits + bit / 8) |= 1 << (bit & 7);
	loadDeviceColors(_exe.u8(kScrapPalettes + mode), _exe.u8(kScrapFiles + mode));
	Scraps(*this, mode).draw();
	Common::String text = _exe.string(kScrapText);
	if (mode == 1)
		text = text.substr(0, kScrapTextCut - kScrapText);
	_textForced = true;
	showText(text, 2);
	_redraw = false;
	updateButtons();
	drawInterface();
	_screen.present("scraps");
	_screen.fadeIn(kDeviceColor, kDeviceColorCount, kDeviceFadeStep, "scraps-fade");
}

void UAKMGame::clickScraps(const Common::Point &pos) {
	// 0x1b7b0
	if (!Scraps(*this, scrapMode()).click(pos))
		return;
	byte item;
	if (_deviceItem == kItemScraps) {
		_state.u8(0xb7c6d) = 2;
		scoreBit(0xb1);
		item = 0x67;
	} else {
		_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) + 12);
		if (_state.u8(0xb7998) == 5)
			_state.u8(0xb7f4d) = 1;
		scoreBit(0x16a);
		item = 0x6d;
	}
	// 0x29443: the new item takes the place of the old one.
	_state.u8(GameState::kItems + _deviceItem) = 2;
	_state.u8(GameState::kItems + item) = 1;
	byte &count = _state.u8(GameState::kInventoryList);
	uint index = 0;
	while (index < count && _state.u8(GameState::kInventoryList + 5 + index) != _deviceItem)
		index++;
	_state.u8(GameState::kInventoryList + 5 + index) = item;
	if (index == count)
		count++;
	_state.u8(GameState::kInventoryList + 2) = item;
	_selectedItem = item;
	clearText();
	_engine->showMouse(false);
	// The panel follows after the message.
	const TextArea &area = textArea();
	_screen.fillRect(Common::Rect(area.x, area.y, area.x + area.width, area.y + area.height));
	static const byte colors[] = { 0x10, 0x10, 0x0d, 0x0c, 0x10 };
	for (uint i = 0; i < ARRAYSIZE(kScrapSolved); i++)
		_screen.drawText(_exe.string(kScrapSolved[i]), 0xd, 0x178 + i * 0xd, colors);
	specialWait(300, "scraps-solved");
	_engine->showMouse(true);
	examine();
}

void UAKMGame::openNews() {
	// 0x1b28b
	if (_panelMode == kPanelNews) {
		animatePending();
		return;
	}
	openPanel(kPanelNews);
	_screen.fadeOut(kDeviceColor, kDeviceColorCount, kDeviceFadeStep);
	showNews();
	_redraw = false;
	updateButtons();
	drawInterface();
	_screen.present("news");
	_screen.fadeIn(kDeviceColor, kDeviceColorCount, kDeviceFadeStep, "news-fade");
}

void UAKMGame::showNews() {
	// 0x2b69c
	_newsArticle = 0;
	loadDeviceColors(0, kNewsFile);
	const Common::Rect window(8, 6, 0x1b8, 0x14c);
	_screen.fillRect(window);
	drawNews(specialPart(1, kNewsFile), window);
	_textForced = true;
	showText(_exe.string(kNewsText), 2);
	_newsArea = 1;
	_screen.palette()[kNewsColors * 3 + 2] = 0;
}

void UAKMGame::drawNews(const Common::Array<byte> &sprite, const Common::Rect &window) {
	if (sprite.size() < 16)
		error("Bad picture in NEWS.AP");
	const int x = window.left + (window.width() - READ_LE_UINT16(&sprite[2])) / 2;
	const int y = window.top + MAX(0, (window.height() - READ_LE_UINT16(&sprite[4])) / 2);
	drawClippedSprite(sprite, x, y, window);
}

void UAKMGame::pollNews() {
	// 0x1b437 and 0x2b7f2
	if (_newsArticle)
		return;
	const Common::Array<Spot> spots = readSpots(_exe.data(kNewsSpots, kNewsSpotCount * 14), kNewsSpotCount * 14);
	const int area = spotAt(spots, _engine->mousePos(), 0);
	if (area < 0)
		return;
	if (area != _newsArea) {
		_screen.palette()[(kNewsColors - 1 + _newsArea) * 3 + 2] = 0x3f;
		_screen.palette()[(kNewsColors - 1 + area) * 3 + 2] = 0;
		_newsArea = area;
		_screen.updatePalette(kNewsColors, 10);
		_screen.present("news-area");
		return;
	}
	if (!_engine->isLeftDown())
		return;
	const Common::Array<byte> sprite = specialPart(spots[area].value, kNewsFile);
	if (sprite.size() < 16)
		error("Bad article in NEWS.AP");
	const bool small = READ_LE_UINT16(&sprite[2]) <= 0x1b0 && READ_LE_UINT16(&sprite[4]) <= 0x145;
	_engine->showMouse(false);
	if (small) {
		_screen.fadeOut(kDeviceColor, kDeviceColorCount, 8);
		_screen.fillRect(Common::Rect(8, 6, 0x1b8, 0x14c));
		drawNews(sprite, Common::Rect(8, 6, 0x1b8, 0x14b));
		_interface.drawResumeButton(kButtonResumeRight);
		_screen.present("news-article");
		_screen.fadeIn(kDeviceColor, kDeviceColorCount, 8, "news-fade");
	} else {
		_screen.fadeOut();
		_screen.clear();
		drawNews(sprite, Common::Rect(0, 0, 640, 480));
		_screen.present("news-article");
		_screen.fadeIn(0, 256, 8, "news-fade");
	}
	_engine->showMouse(true);
	while (_engine->isLeftDown() && !_engine->shouldQuit())
		_engine->waitTicks(1);
	_engine->clearInput();
	if (area == 1) {
		setListItem(GameState::kTopicList, GameState::kTopics, 0x1b, 1);
		_state.u8(0xb7f43) = 1;
		scoreBit(0x1d8);
		addExaminePoints(kItemNews);
	}
	if (small) {
		_newsArticle = area;
		return;
	}
	const Common::Point button(0x112, 0x1b8);
	_interface.drawResumeSprite(button.x, button.y);
	_screen.present("news-resume");
	_waiting = false;
	Common::Point pos;
	do {
		_engine->waitTicks(1);
	} while (!(_engine->takeClick(pos) && pos.y >= button.y && pos.x >= button.x && pos.x <= 0x16e) && !_engine->shouldQuit());
	_screen.fadeOut();
	_screen.clear();
	showNews();
	_redraw = false;
	updateButtons();
	drawInterface();
	_screen.present("news");
	_screen.fadeIn(0, 256, kDeviceFadeStep, "news-fade");
}

void UAKMGame::resumeNews() {
	// 0x1b3a4
	if (!_newsArticle) {
		closePanel();
		return;
	}
	showNews();
	_redraw = true;
}

struct UAKMGame::Cryptogram {
	UAKMGame &game;
	int column = 0, row = 0;
	int hover = -1; ///< Row * 18 + column.

	Cryptogram(UAKMGame &owner) : game(owner) {}
	int columnX(int index) const { return game._exe.u16(kCryptColumns + index * 2); }
	int rowY(int index) const { return game._exe.u16(kCryptRows + index * 2); }
	byte cipher(int index) const { return game._exe.u8(kCryptCipher + index); }
	byte solution(int index) const { return game._exe.u8(kCryptSolution + index); }
	byte &text(int index) { return game._state.u8(kCryptState + index); }
	bool isCode(int index) const {
		const byte c = cipher(index);
		return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
	}
	bool isSolved() {
		for (int i = 0; i < kCryptColumnCount * kCryptRowCount; i++) {
			if (text(i) != solution(i))
				return false;
		}
		return true;
	}
	void replace(byte from, byte to) {
		// 0x1e386
		for (int i = 0; i < kCryptColumnCount * kCryptRowCount; i++) {
			if (cipher(i) == from)
				text(i) = to;
		}
	}
	void start() {
		// 0x1e07f
		if (text(0))
			return;
		for (int i = 0; i < kCryptColumnCount * kCryptRowCount; i++)
			text(i) = cipher(i);
		for (int i = 0; i < kCryptHintCount; i++)
			replace(game._exe.u8(kCryptHints + i * 2), game._exe.u8(kCryptHints + i * 2 + 1));
	}
	void drawCipher() {
		// 0x1e279
		static const byte colors[] = { 0, 0, 0x16, 0x10, 0x10 };
		for (int i = 0; i < kCryptColumnCount * kCryptRowCount; i++) {
			game._screen.drawText(Common::String((char)cipher(i)), 0xd9 + (i % kCryptColumnCount) * 0xd,
				rowY(i / kCryptColumnCount) + 0x5a, colors);
		}
	}
	void drawText() {
		// 0x1e2ea
		for (int i = 0; i < kCryptColumnCount * kCryptRowCount; i++) {
			const int x = 0xd9 + (i % kCryptColumnCount) * 0xd, y = rowY(i / kCryptColumnCount);
			game._screen.fillRect(Common::Rect(x, y + 0x4f, x + 0xb, y + 0x5c), 0x1f);
			byte colors[5];
			memcpy(colors, game._exe.data(kCryptColors + (text(i) == solution(i) ? 4 : 0), 4), 4);
			colors[4] = 0x10;
			game._screen.drawText(Common::String((char)text(i)), x, y + 0x4e, colors);
		}
	}
	void drawFrame(int index, byte sides, byte edges) {
		// 0x1df98
		if (index < 0)
			return;
		const int x = columnX(index % kCryptColumnCount) + 0xae, y = rowY(index / kCryptColumnCount) + 0x4e;
		game._screen.fillRect(Common::Rect(x, y, x + 1, y + 0xd), sides);
		game._screen.fillRect(Common::Rect(x + 0xe, y, x + 0xf, y + 0xd), sides);
		game._screen.fillRect(Common::Rect(x, y, x + 0xf, y + 1), edges);
		game._screen.fillRect(Common::Rect(x, y + 0xc, x + 0xf, y + 0xd), edges);
	}
	bool poll() {
		// 0x1e3c8
		const Common::Point pos = game._engine->mousePos();
		int newRow = -1, newColumn = -1;
		for (int i = kCryptRowCount; i-- > 0;) {
			if (pos.y - 0x4f >= rowY(i) && pos.y - 0x4f < rowY(i) + 0xd)
				newRow = i;
		}
		for (int i = kCryptColumnCount; i-- > 0;) {
			if (pos.x - 0xb1 >= columnX(i) && pos.x - 0xb1 < columnX(i) + 0xd)
				newColumn = i;
		}
		const int index = newRow < 0 || newColumn < 0 ? -1 : newRow * kCryptColumnCount + newColumn;
		if (index == hover)
			return false;
		drawFrame(hover, 0x1f, 0x22);
		if (index >= 0) {
			row = newRow;
			column = newColumn;
			if (isCode(index))
				drawFrame(index, 0x0e, 0x0e);
		}
		hover = index;
		return true;
	}
	void placeMouse() {
		// 0x1e23e
		game._engine->setMousePos(Common::Point(columnX(column) + 0xb9, rowY(row) + 0x57));
	}
	bool isGap() const {
		const byte c = cipher(row * kCryptColumnCount + column);
		return c == ' ' || c == '.';
	}
	void move(byte key) {
		// 0x1e170, 0x1e1a1, 0x1e1cf, 0x1e1ff
		if (key == kScanDown || key == kScanUp) {
			row = (row + (key == kScanDown ? 1 : kCryptRowCount - 1)) % kCryptRowCount;
			if (!isGap()) {
				placeMouse();
				return;
			}
		}
		do {
			column = (column + (key == kScanRight ? 1 : kCryptColumnCount - 1)) % kCryptColumnCount;
		} while (isGap());
		placeMouse();
	}
};

void UAKMGame::startCryptogram() {
	Cryptogram(*this).start();
}

void UAKMGame::cryptogram() {
	// 0x1a8c1 and 0x1dda1
	closePanel();
	animatePending();
	_waiting = false;
	_engine->showMouse(false);
	_screen.pushPalette();
	_screen.fadeOut();
	_screen.clear();
	Cryptogram device(*this);
	device.start();
	bool solved = device.isSolved();
	const Common::Array<byte> colors = specialPart(kCryptPalette, kGraphicsFile), pixels = specialPart(kCryptPicture, kGraphicsFile);
	if (colors.size() < 768 || pixels.size() < kCryptWidth)
		error("GRAPHICS.AP has no cryptogram");
	memcpy(_screen.palette() + kCryptFirstColor * 3, &colors[kCryptFirstColor * 3], (256 - kCryptFirstColor) * 3);
	for (uint y = 0; (y + 1) * kCryptWidth <= pixels.size(); y++)
		memcpy(_screen.surface().getBasePtr(0xb1, 0x4f + y), &pixels[y * kCryptWidth], kCryptWidth);
	for (uint32 entry = kCryptTexts; entry < kCryptTexts + kCryptTextCount * 4; entry += 4) {
		const uint32 line = _exe.pointer(entry);
		static const byte lineColors[2][5] = { { 0x10, 0x10, 0x0f, 0x0e, 0x10 }, { 0x10, 0x10, 0x0d, 0x0c, 0x10 } };
		_screen.drawText(_exe.string(line + 5), _exe.u16(line), _exe.u16(line + 2), lineColors[_exe.u8(line + 4) == 1]);
	}
	_interface.drawResumeSprite(0x1f4, 0x1bb);
	device.drawCipher();
	device.drawText();
	device.placeMouse();
	_interface.setCursor(Interface::kCursorArrow);
	_screen.present("cryptogram");
	_engine->showMouse(true);
	_screen.fadeIn(0, 256, 8, "cryptogram-fade");
	_engine->clearInput();
	bool done = false;
	while (!done && !_engine->shouldQuit()) {
		_engine->waitTicks(1);
		bool changed = device.poll();
		Common::Point pos;
		if (_engine->takeClick(pos)) {
			done = pos.x >= 0x1f4 && pos.x <= 0x24f && pos.y >= 0x1bb && pos.y <= 0x1df;
		} else if (_engine->hasKey()) {
			const Common::KeyCode key = _engine->takeKey();
			const byte code = scanCode(key);
			const bool letter = key >= Common::KEYCODE_a && key <= Common::KEYCODE_z;
			if (code == kScanEscape) {
				done = true;
			} else if (code == kScanUp || code == kScanDown || code == kScanLeft || code == kScanRight) {
				device.move(code);
			} else if ((letter || (key >= Common::KEYCODE_0 && key <= Common::KEYCODE_9)) && device.hover >= 0) {
				// 0x1e0e0
				const byte c = letter ? (byte)key - 0x20 : (byte)key;
				const int index = device.row * kCryptColumnCount + device.column;
				if (device.isCode(index) && device.text(index) != c) {
					device.replace(device.cipher(index), c);
					solved = solved || device.isSolved();
					device.drawFrame(device.hover, 0x1f, 0x22);
					device.hover = -1;
					device.drawText();
					changed = true;
				}
			}
		}
		if (changed)
			_screen.present("cryptogram");
	}
	if (solved) {
		scoreBit(0xb2);
		_state.u8(0xb7c6e) = 2;
	}
	_screen.fadeOut();
	_screen.clear();
	_screen.popPalette();
	_label = kNoLabel;
	_redraw = true;
	_engine->clearInput();
}

// The Crime Link.

struct UAKMGame::LinkPage {
	byte first[kLinkGroups], count[kLinkGroups];
	Common::Rect header[kLinkGroups];
	byte multiple;
	Common::Array<byte> widths, places;
	Common::Array<Spot> spots;
	uint view;       ///< The spot of the button to see the record.
	uint page;       ///< 0xb7583
	bool hasAnswers; ///< The first three pages.

	Common::Point place(byte id) const {
		return Common::Point(READ_LE_UINT16(&places[id * 8]), READ_LE_UINT16(&places[id * 8 + 2]));
	}
	/** The right and bottom edges belong to the rectangle. */
	Common::Rect choice(byte id) const {
		const Common::Point pos = place(id);
		return Common::Rect(pos.x, pos.y - 10, pos.x + widths[id] - 1, pos.y + 9);
	}
	byte neighbour(byte id, uint direction) const {
		const byte next = places[id * 8 + 4 + direction];
		return next < widths.size() ? next : id;
	}
	void find(byte id, uint &group, uint &index) const {
		group = 0;
		while (group < kLinkGroups - 1 && id >= count[group])
			id -= count[group++];
		index = id;
	}
	uint32 answer(uint group) const { return kLinkAnswers + (page * kLinkButtonGroup + group) * 2; }
};

void UAKMGame::linkRecolor(const Common::Rect &rect, byte from, byte to) {
	// 0x1cb2b: the right and bottom edges belong to the rectangle.
	if (!rect.left)
		return;
	for (int y = rect.top; y <= rect.bottom; y++) {
		byte *pixels = (byte *)_screen.surface().getBasePtr(rect.left, y);
		for (int x = rect.left; x <= rect.right; x++, pixels++) {
			if (*pixels == from)
				*pixels = to;
		}
	}
}

void UAKMGame::linkGroup(const LinkPage &page, uint group) {
	// 0x1d47a
	uint16 bits = page.hasAnswers ? _state.u16(page.answer(group)) : 0;
	for (uint i = 0; i < page.count[group]; i++, bits >>= 1) {
		Common::Rect rect = page.choice(page.first[group] + i);
		rect.grow(-1);
		if (bits & 1)
			linkRecolor(rect, kLinkNormal, kLinkSelected);
		else
			linkRecolor(rect, kLinkSelected, kLinkNormal);
	}
}

void UAKMGame::linkFrame(const LinkPage &page, int id, byte color) {
	if (id < 0)
		return;
	const Common::Rect rect = page.choice(id);
	_screen.surface().frameRect(Common::Rect(rect.left, rect.top, rect.right + 1, rect.bottom + 1), color);
}

bool UAKMGame::linkSolved() {
	// 0x1cbd6
	for (uint i = 0; i < kLinkAnswerCount; i++) {
		if (_state.u16(kLinkAnswers + i * 2) != _exe.u16(kLinkSolution + i * 2))
			return false;
	}
	return true;
}

void UAKMGame::linkCount(LinkPage &page) {
	// 0x1d4d6
	const bool solved = linkSolved();
	page.spots[page.view].off = !solved;
	if (!page.hasAnswers)
		return;
	static const byte colors[] = { 0xaf, 0xaf, 0xb0, 0xb0, 0xaf };
	_screen.drawText(solved ? "  1 " : "100+", 0x10e, 0x15b, colors, 1);
	byte &green = _screen.palette()[kLinkViewColor * 3 + 1];
	const byte value = solved ? 0x19 : 0;
	if (green != value) {
		green = value;
		_screen.updatePalette(kLinkViewColor, 1);
	}
}

byte UAKMGame::linkPage(uint part, int number, int x, int y, int start, const int *limits) {
	// 0x1d16b
	const Common::Array<byte> data = specialPart(part);
	uint32 pos = kLinkHeader;
	Common::Array<byte> lists[3];
	for (uint i = 0; i < ARRAYSIZE(lists); i++) {
		if (data.size() < pos + 2)
			error("Bad element %u in SPECIAL.AP", part);
		const uint32 length = MIN<uint32>(READ_LE_UINT16(&data[pos]), data.size() - pos - 2);
		lists[i].resize(length);
		memcpy(lists[i].data(), data.data() + pos + 2, length);
		pos += 2 + length;
	}
	LinkPage page;
	memcpy(page.first, data.data(), kLinkGroups);
	memcpy(page.count, data.data() + kLinkGroups, kLinkGroups);
	for (uint i = 0; i < kLinkGroups; i++) {
		const byte *rect = &data[12 + i * 8];
		page.header[i].top = READ_LE_UINT16(rect);
		page.header[i].bottom = READ_LE_UINT16(rect + 2);
		page.header[i].left = READ_LE_UINT16(rect + 4);
		page.header[i].right = READ_LE_UINT16(rect + 6);
	}
	page.multiple = data[0x3c];
	page.widths = lists[0];
	page.places = lists[1];
	page.spots = readSpots(lists[2].data(), lists[2].size());
	page.page = MAX(number, 0);
	page.hasAnswers = number >= 0;
	const uint placeCount = page.widths.size();
	if (page.spots.empty() || page.places.size() < placeCount * 8)
		error("Bad element %u in SPECIAL.AP", part);
	// The button to see the record is the last one with the key V.
	page.view = page.spots.size() - 1;
	if (page.spots[page.view].key != 0x2f) {
		Spot none;
		none.off = true;
		page.view = page.spots.size();
		page.spots.push_back(none);
	}

	_engine->showMouse(false);
	drawSpecialSprite(part + 1, x, y);
	linkCount(page);
	for (uint i = 0; i < kLinkButtonGroup; i++)
		linkGroup(page, i);
	int current = start;
	if (current < 0) {
		const Common::Point mouse = _engine->mousePos();
		const int spot = spotAt(page.spots, mouse, 0);
		current = 0;
		if (spot >= 0 && page.spots[spot].value < placeCount) {
			current = page.spots[spot].value;
		} else {
			// 0x1d71a
			uint best = 0xffff;
			for (uint i = 0; i < placeCount; i++) {
				const int dx = ABS(page.place(i).x - mouse.x), dy = ABS(page.place(i).y - mouse.y);
				const uint distance = MAX(dx, dy) + MIN(dx, dy) / 4;
				if (distance < best) {
					best = distance;
					current = i;
				}
			}
		}
	} else {
		_engine->setMousePos(page.place(current));
	}
	_screen.present(Common::String::format("link-%u", part));
	_engine->showMouse(true);
	_engine->clearInput();

	int hover = -1, hoverGroup = -1;
	byte result = kLinkOpen;
	while (result == kLinkOpen && !_engine->shouldQuit()) {
		_engine->waitTicks(1);
		keepMouse(limits[0], limits[1], limits[2], limits[3]);

		// 0x1d5b4
		const int under = spotAt(page.spots, _engine->mousePos(), 0);
		const int id = under >= 0 && page.spots[under].value < placeCount ? (int)page.spots[under].value : -1;
		uint group = 0, index = 0;
		if (id != hover) {
			int newGroup = -1;
			if (id >= 0) {
				page.find(id, group, index);
				newGroup = group;
			}
			if (newGroup != hoverGroup) {
				if (hoverGroup >= 0)
					linkRecolor(page.header[hoverGroup], kLinkSelected, kLinkNormal);
				if (newGroup >= 0)
					linkRecolor(page.header[newGroup], kLinkNormal, kLinkSelected);
				hoverGroup = newGroup;
			}
			linkFrame(page, hover, kLinkText);
			linkFrame(page, id, kLinkSelected);
			hover = id;
			_screen.present("link-hover");
		}

		Common::Point click;
		int choice = -1;
		if (_engine->takeClick(click)) {
			const int spot = spotAt(page.spots, click, 0);
			if (spot >= 0)
				choice = page.spots[spot].value;
		} else if (_engine->hasKey()) {
			const byte key = scanCode(_engine->takeKey());
			static const byte arrows[] = { kScanUp, kScanDown, kScanLeft, kScanRight };
			static const byte passBy[] = { 2, 2, 2, 3 };
			bool arrow = false;
			for (uint i = 0; i < ARRAYSIZE(arrows); i++) {
				if (key != arrows[i])
					continue;
				// 0x1d282: pass by the button when it is off.
				arrow = true;
				current = page.neighbour(current, i);
				if (page.spots[page.view].off && current == (int)page.spots[page.view].value)
					current = page.neighbour(current, passBy[i]);
				_engine->setMousePos(page.place(current));
			}
			if (key == kScanEscape) {
				result = kLinkExit;
			} else if (key && !arrow) {
				const int spot = spotAt(page.spots, click, key);
				if (spot >= 0)
					choice = page.spots[spot].value;
			}
		}
		if (choice < 0 || choice >= (int)placeCount)
			continue;

		// 0x1d2db
		current = choice;
		page.find(choice, group, index);
		if (group == kLinkButtonGroup) {
			result = _exe.u8(kLinkButtons + index);
		} else if (page.hasAnswers) {
			uint16 bits = _state.u16(page.answer(group)) ^ (1 << index);
			if (!(page.multiple & 1 << group))
				bits &= 1 << index;
			_state.setU16(page.answer(group), bits);
			linkGroup(page, group);
			if (linkSolved())
				result = kLinkFound;
		}
		linkCount(page);
		_screen.present("link-choice");
	}
	return result;
}

void UAKMGame::crimeLink(uint16 flag) {
	_state.u8(GameState::kFlags + flag) = 0;
	startSpecial(3, 4);
	_screen.palette()[kLinkViewColor * 3 + 1] = 0;
	_engine->showMouse(false);
	_screen.present("link");
	_screen.fadeIn(0, 256, 0x40, "link-fade");

	// 0x1cfdd
	_engine->clearInput();
	for (uint i = 0; i < kLinkIntroCount && !_engine->shouldQuit(); i++) {
		const uint32 entry = kLinkIntro + i * 6;
		const int x = _exe.u16(entry), y = _exe.u16(entry + 2);
		const byte part = _exe.u8(entry + 4);
		if (part != 0xff)
			drawSpecialSprite(part, x, y);
		_screen.present("link-intro");
		_engine->waitTicks(_exe.u8(entry + 5));
		if (_engine->hasInput())
			break;
		if (entry >= 0x89998 && entry <= 0x899c2)
			_screen.fillRect(Common::Rect(0x73, y, 0x210, y + 0x11));
	}
	_engine->clearInput();

	const Common::Rect window(0x73, 0x64, 0x20c, 0x18b);
	static const int pageLimits[] = { 0x76, 0x202, 0x58, 0x17b };
	static const int questionLimits[] = { 0x111, 0x15e, 0x106, 0x119 };
	static const int recordLimits[] = { 0xf2, 0x18d, 0x174, 0x17e };
	byte result = 0;
	while (!_engine->shouldQuit()) {
		int start = 0;
		for (int page = 0; page < 3 && !_engine->shouldQuit();) {
			result = linkPage(0x22 + page * 2, page, 0x73, 0x5a, start, pageLimits);
			start = -1;
			if (result == kLinkExit || result == kLinkFound || result == kLinkView)
				break;
			page += result == 1 && page ? -1 : 1;
		}
		if (result == kLinkExit || result == kLinkView || _engine->shouldQuit())
			break;
		_screen.fillRect(window);
		result = linkPage(0x28, -1, 0xf0, 0xd0, 1, questionLimits);
		if (result == kLinkExit || result == 2)
			break;
	}

	if (result != kLinkExit && !_engine->shouldQuit()) {
		_screen.fillRect(window, kLinkText);
		_engine->showMouse(false);
		for (uint i = 0; i < 6; i++) {
			drawSpecialSprite(0x2a, 0xf2, 0xca);
			_screen.present("link-wait");
			_engine->waitTicks(12);
			_screen.fillRect(Common::Rect(0xf2, 0xca, 0x186, 0xda), kLinkText);
			_screen.present("link-wait");
			_engine->waitTicks(12);
		}
		_engine->setMousePos(Common::Point(0x12a, 0x17e));
		int start = 1;
		for (int page = 0; page < 3 && !_engine->shouldQuit();) {
			result = linkPage(0x2b + page * 2, -1, 0x73, 0x5a, start, recordLimits);
			start = -1;
			if (page < 2)
				_state.u8(GameState::kFlags + flag) |= page + 1;
			if (result == kLinkExit)
				break;
			page += result == 1 && page ? -1 : 1;
		}
	}
	endSpecial();
}

} // End of namespace TexMurphy
