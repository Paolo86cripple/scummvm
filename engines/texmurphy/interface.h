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

#ifndef TEXMURPHY_INTERFACE_H
#define TEXMURPHY_INTERFACE_H

#include "common/array.h"
#include "common/rect.h"
#include "common/str.h"

namespace Common {
class SeekableReadStream;
}

namespace TexMurphy {

class ExeData;
class GameState;
class Screen;
class TexMurphyEngine;

/** Buttons of the main interface; the numbers are the ids in GRAPHICS.AP element 3. */
enum ButtonId {
	kButtonPanel = 6,
	kPanelPlace = 7, ///< Where the mouse is after the panel has closed.
	kButtonHint = 9,
	kButtonText = 10,
	kButtonTravel = 11,
	kButtonUse = 12,
	kButtonCombine = 13,
	kButtonExamine = 14,
	kButtonScrollUp = 15,
	kButtonScrollDown = 16,
	kButtonInventory = 18,
	kButtonChoiceA = 19,
	kButtonChoiceB = 20,
	kButtonChoiceC = 21,
	kButtonTextUp = 22,
	kButtonTextDown = 23,
	kButtonHelp = 24,
	kButtonResume = 26,
	kButtonResumeRight = 27,
	kButtonClosePanel = 28,
	kButtonNewGame = 29,
	kButtonLoad = 30,
	kButtonSave = 31,
	kButtonConfig = 32,
	kButtonCredits = 33,
	kButtonIntro = 34,
	kButtonExit = 35,
	kButtonNone = 255
};

/**
 * The main screen of Under a Killing Moon (TEX197.EXE 0x19583, 0x197fd) with
 * the auxiliary panel, which is the menu shown after the title (0x2c546).
 */
class Interface {
public:
	Interface(TexMurphyEngine *engine, const ExeData &exe, Screen &screen);

	bool load();

	/** Show the screen, open the auxiliary panel and leave it ready for input. */
	void openMenu();

	/** Open the auxiliary panel on the screen of a game (0x2c546). */
	void openPanel(bool inGame, bool canLoad);
	void closePanel();
	void showCursor(ButtonId id); ///< 0x2c66a
	/** Wait for a button of the open panel; kButtonHelp is for the help key. */
	ButtonId choosePanelButton();
	/** A box with one or two buttons (0x12172). Returns the kind of the button. */
	byte dialog(uint32 record, byte color1, byte color2);
	bool askExit();      ///< 0x2c9ac
	void sayStartGame(); ///< 0x2cd84

	/** Draw the screen of a running game (0x197fd). */
	void drawGame(int points, bool clearList);
	/** Put the colours of the interface in the palette of the screen (0x16954). */
	void setInterfaceColors();

	enum {
		kCursorArrow = 0,
		kCursorUseItem = 13,
		kIconCount = 6,
		kNoAction = 0xff
	};
	void setCursor(byte id); ///< 0x2b3f8
	byte cursor() const { return _cursor; }
	/** The action of the script for the cursor (0x891ca), or kNoAction. */
	byte cursorAction() const;
	/** 0x19087: turn on the icons of the actions that a script allows. */
	void setIcons(uint16 actionBits);
	void holdIcons() { _heldIcon = _cursor; } ///< The icon for the cursor stays selected until setIcons().
	bool isIconOn(byte cursor) const;
	/** The buttons that are on (0x19117) and those that are selected, as bits. */
	void setButtons(uint32 on, uint32 selected);
	/** 0x18ce8 and 0x18d08: a button goes down and up again. */
	void pressButton(byte id, bool select);
	void selectButton(byte id) { _pressed |= 1u << id; }
	bool isMoving(byte id) const { return _animations[id].running; }
	byte buttonFrame(byte id) const { return _animations[id].frame; }
	bool buttonPlace(byte id, Common::Point &pos) const {
		pos = _buttons[id].cursor;
		return _buttons[id].present;
	}
	byte iconFrame(uint i) const { return _icons[i].animation.frame; }
	uint cursorStep() const { return _cursorStep; }
	/** Show the buttons and icons as they will be. */
	void finishButtons();
	/** Clear the choices and fade their buttons. */
	void dimChoices();
	/** A button of the main screen that is on, or kButtonNone. */
	byte mainButtonAt(const Common::Point &pos, uint32 on) const;
	bool mainButtonOn(byte button, uint32 on) const;
	bool isResumeButton(const Common::Point &pos, ButtonId id = kButtonResume) const { return _buttons[id].hotspot.contains(pos); }
	/** Where a button of the screen is, for the control file. */
	Common::Rect buttonHotspot(uint id) const { return id < 64 ? _buttons[id].hotspot : Common::Rect(); }
	void drawResumeButton(ButtonId id = kButtonResume) { drawButton(id, 1); }
	void drawResumeSprite(int x, int y);
	/** The cursor for an object: the given one when its icon is on, or the first one that is. */
	byte iconCursor(byte cursor) const;
	/** 0x18fba: the next icon that is on. */
	byte nextIcon(byte cursor) const;
	/** Once for each 1/60 s: animates the cursor and the icons. Returns true when the screen changed. */
	bool tick();
	void drawIcons();
	/** 0x1c41f: how to look around or use things. */
	void drawHint(bool moving, bool shortHint);
	/** 0x1c4c9 */
	void drawDetail(uint detail, int lines = 0);

	static const char *buttonName(ButtonId id);

private:
	struct Button {
		bool present = false;
		int x = 0, y = 0;
		uint sprite = 0;
		byte type = 0;
		Common::Point cursor;
		Common::Rect hotspot;
	};

	void drawButton(uint id, uint frame);
	void drawPoints(int points);
	bool panelButtonOn(byte id) const { return (id != kButtonSave || _inGame) && (id != kButtonLoad || _canLoad); }
	void drawPanelButtons(uint frame);
	ButtonId pressPanelButton(ButtonId id);
	void drawDialogPart(uint part, int x, int y, int right = 640, int bottom = 480);
	void drawDialogTitle(const Common::String &text, int center, int y);
	bool drawPanelFrame(Common::SeekableReadStream &stream, uint width);
	void drawScreen(int points, bool clearList);
	void drawMainButtons();
	bool loadLayout(Common::SeekableReadStream &stream);
	bool loadSprites(Common::SeekableReadStream &stream);
	bool loadCursors();
	void showCursorFrame();
	static uint32 cursorAnimation(byte id);

	TexMurphyEngine *_engine;
	const ExeData &_exe;
	Screen &_screen;
	Common::Array<Common::Array<byte> > _sprites;
	struct Cursor {
		byte colors[7 * 3];
		uint width, height;
		Common::Array<Common::Array<byte> > frames;
	};
	/** The moving picture of a button, in units of 1/120 s (0x1a0b9). */
	struct Animation {
		byte frame = 0, delay = 0, period = 0;
		const byte *next = nullptr;
		bool running = false;

		void start(const byte *frames, byte framePeriod, byte wait = 0);
		bool step();
		void finish();
	};
	struct Icon {
		bool on = false;
		Animation animation;
	};
	void stepCursor();
	byte cursorByte(uint offset) const;
	Common::Array<byte> _background, _panel, _panelClose, _panelArea;
	Common::Array<Common::Array<byte> > _dialogParts;
	bool _inGame = false, _canLoad = true;
	Common::Array<Cursor> _cursors;
	byte _cursor;
	int _heldIcon = -1;
	uint _cursorStep, _cursorWait, _cursorLoops;
	bool _cursorPaused, _halfTick;
	Icon _icons[kIconCount];
	uint32 _on, _selected, _pressed, _shownSelected;
	Animation _animations[64];
	Button _buttons[64];
	byte _colors[32 * 3]; ///< 6 bits per component.
};

} // End of namespace TexMurphy

#endif
