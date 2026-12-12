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

#ifndef TEXMURPHY_LIST_DIALOG_H
#define TEXMURPHY_LIST_DIALOG_H

#include "common/array.h"
#include "common/keyboard.h"
#include "common/rect.h"
#include "common/str.h"

#include "texmurphy/game.h"

namespace TexMurphy {

class APArchive;
class ExeData;
class Screen;
class TexMurphyEngine;
struct Player;

/** Pictures and text of the screens in LSGRPH.AP. */
class Dialog {
public:
	virtual ~Dialog() {}
	/** Returns false for Cancel. */
	virtual bool run() = 0;

protected:
	Dialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe, uint32 spots);

	void loadImages(APArchive &archive);
	void drawImage(uint image, int x, int y);
	Common::Rect rect(uint32 record) const;
	Common::Rect spot(uint index, uint32 spots = 0) const;
	/** Show a button as pressed until the mouse button is up. Returns false when the mouse is not on it then. */
	bool pressButton(uint image, uint index, uint32 spots = 0);

	// Text with the control codes of the original (0x3561d).
	void print(uint32 text);
	void print(const Common::String &text, const Common::Rect *clip = nullptr);
	int printWidth(const Common::String &text) const; ///< 0x35784

	TexMurphyEngine *_engine;
	Screen &_screen;
	const ExeData &_exe;
	uint32 _spots;
	Common::Array<Common::Array<byte> > _images;
	int _textX, _textY, _spacing;
	const byte *_colors;
};

/** Where the parts of a screen with a name field and a list of names are. */
struct ListLayout {
	uint pictures;                      ///< First element of LSGRPH.AP.
	int x, y, bottomY;
	uint32 edit;                        ///< Record of the name field.
	uint32 list;                        ///< Record of the list.
	uint32 spots;
	uint listSpot;                      ///< The list, the scroll bar and the buttons up and down.
	uint minLength, rowsAbove;
	bool extension;                     ///< Only digits after the first characters.
	uint up, down, thumb;               ///< Images.
};

/** The screens for a new game, to load and to save (0x347a4, 0x302b4 and 0x325dc). */
class ListDialog : public Dialog {
public:
	bool run() override;

protected:
	ListDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe, const ListLayout &layout);

	/** Fill the list and the field. */
	virtual void open() = 0;
	virtual void drawFields() {}
	virtual void click(const Common::Point &pos) = 0;
	virtual void onEnter() {}
	virtual void onDoubleClick() {}
	/** Another name is selected. */
	virtual void onSelect() {}

	void draw(bool caret = true);
	/** Scroll as long as a button is held. Draws the screen. */
	void holdScroll(uint image, uint index, uint &top, uint count, bool down);
	void dragScroll(uint index, uint &top, uint count);
	void drawScrollBar(uint index, uint top, uint count);
	void showMessage(uint image, int x, int y);
	/** Wait for Yes or No. */
	bool askYesNo(const Common::Rect &box, uint32 spots, uint image);
	void confineMouse(const Common::Rect &box);
	void help();
	void showSavedGame(const SavedGame &game);
	void drawSavedGame(const SavedGame &game);
	/** The text of the name field, completed, without spaces at the end (0x35928). */
	Common::String acceptedName() const;
	void select(int index);
	void selectMatch();

	void printDate(uint month, uint day, uint year);
	void printTime(uint hour, uint minute, uint32 am, uint32 pm);

	const ListLayout &_layout;
	Common::Array<Common::String> _names;
	Common::String _name, _match; ///< 0x9b3cb, and 0x9b3e4: the name in the list that starts with it.
	int _selected;
	uint _top;
	bool _editing, _done, _accepted;
	uint _sinceClick;

private:
	bool load();
	void clickList(const Common::Point &pos);
	void typeKey(char c);
	void erase();
	void key(const Common::KeyState &key);

	Common::Array<byte> _background;
};

/** "Ready to Start a New Game": choose a player or type a new name. */
class PlayerDialog : public ListDialog {
public:
	PlayerDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe);
	Player *player();

protected:
	void open() override;
	void click(const Common::Point &pos) override;
	void onEnter() override;
	void onDoubleClick() override { onEnter(); }
};

class LoadDialog : public ListDialog {
public:
	LoadDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe);
	const SavedGame &game() const;

protected:
	void open() override;
	void drawFields() override;
	void click(const Common::Point &pos) override;
	void onSelect() override;

private:
	void deletePlayer();
	void deleteGame();

	Common::Array<SavedGame> _games;
	uint _gameTop;
	int _game;
	int _lastGame;
};

class SaveDialog : public ListDialog {
public:
	SaveDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe);

protected:
	void open() override;
	void drawFields() override;
	void click(const Common::Point &pos) override;
	void onEnter() override { save(false); }
	void onDoubleClick() override { save(false); }

private:
	void save(bool increment);
	bool askComment();
	void deleteGame();
	int find(const Common::String &file) const;

	Common::Array<SavedGame> _games;
	Common::String _comment;
};

} // End of namespace TexMurphy

#endif
