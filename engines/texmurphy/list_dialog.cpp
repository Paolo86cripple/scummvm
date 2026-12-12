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

#include "texmurphy/list_dialog.h"
#include "texmurphy/ap_archive.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

#include "common/algorithm.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "gui/message.h"

namespace TexMurphy {

enum {
	kPaletteElement = 2,
	kEditColors = 0x9b4c4,
	kMatchColors = 0x9b468,
	kCaretTicks = 0x14,
	kDoubleClickTicks = 0x1c - 0x14 + kCaretTicks,
	kThumbHeight = 15,
	kSpotSize = 14,
	kMessageTicks = 0xb4,

	// Images that LOAD and SAVE have in common.
	kInfoImage = 1,
	kQuestionImage = 2,
	kInfoY = 0x14f,
	kInfoColors = 0x9b11b,
	kInfoPlayer = 0x9b129,
	kInfoDay = 0x9b133,
	kInfoLocation = 0x9b13d,
	kInfoFile = 0x9b147,
	kInfoDate = 0x9b151,
	kInfoTime = 0x9b15b,
	kInfoComment = 0x9b165,
	kTextAM = 0x9ad98,
	kTextPM = 0x9ad9c,

	// The screen for a new game.
	kPlayerSpots = 0x9b4de,
	kOkSpot = 1,
	kPlayerDeleteSpot = 2,
	kPlayerHelpSpot = 5,
	kPlayerCancelSpot = 6,
	kOkImage = 5,
	kPlayerHelpImage = 7,
	kPlayerCancelImage = 9,
	kPlayerDeleteImage = 12,
	kPlayerWarningImage = 14,
	kPlayerYesImage = 15,
	kPlayerCurrentImage = 19,
	kPlayerNoneImage = 20,
	kPlayerAskSpots = 0x9b579,
	kBoxX = 0xb7,

	// The LOAD screen.
	kLoadSpots = 0x9a450,
	kResumeSpot = 0,
	kLoadDeleteGameSpot = 1,
	kLoadDeletePlayerSpot = 2,
	kLoadHelpSpot = 5,
	kLoadCancelSpot = 6,
	kGamesSpot = 11,
	kGamesScrollSpot = 12,
	kGamesUpSpot = 13,
	kGamesDownSpot = 14,
	kLoadInfoSpot = 15,
	kLoadInfoCount = 5,
	kGamesUpImage = 4,
	kGamesDownImage = 6,
	kResumeImage = 8,
	kLoadDeleteGameImage = 10,
	kLoadDeletePlayerImage = 12,
	kLoadHelpImage = 14,
	kLoadCancelImage = 16,
	kLoadWarningImage = 19,
	kLoadYesImage = 20,
	kLoadCurrentImage = 24,
	kLoadAskImage = 25,
	kLoadNoPlayerImage = 26,
	kLoadNoGameImage = 27,
	kDeletePlayerSpots = 0x9a569,
	kDeleteGameSpots = 0x9a62b,
	kGamesRecord = 0x9a5b2,
	kFileField = 0x9a586,
	kFileFieldColor = 0x9a5e0,
	kFileFieldText = 0x9a5d0,
	kDeleteGameText = 0x9a648,
	kGameDateX = 0x89,
	kGameTimeX = 0xd1,
	kGameDayX = 0x111,
	kGameLocationX = 0x13d,
	kGameTextAM = 0x9c796,
	kGameTextPM = 0x9c799,
	kDayTexts = 0x9a5e5,

	// The SAVE screen.
	kSaveSpots = 0x9ab68,
	kSaveInfoSpot = 4,
	kSaveInfoCount = 10,
	kIncrementSpot = 14,
	kSaveDeleteSpot = 15,
	kSaveSpot = 17,
	kSaveHelpSpot = 20,
	kSaveCancelSpot = 21,
	kIncrementImage = 8,
	kSaveDeleteImage = 10,
	kSaveImage = 12,
	kSaveHelpImage = 14,
	kSaveCancelImage = 16,
	kCommentImage = 18,
	kCommentOkImage = 19,
	kReplaceImage = 21,
	kSaveYesImage = 22,
	kSaveAskImage = 26,
	kSaveNoGameImage = 28,
	kReplaceSpots = 0x9b177,
	kSaveDeleteSpots = 0x9b194,
	kSaveDeleteText = 0x9b1b1,
	kPlayerText = 0x9ad07,
	kDayText = 0x9ad1e,
	kLocationText = 0x9ad30,
	kLocationClip = 0x9acab,
	kPlayerClip = 0x9ac9d,
	kDateText = 0x9ad42,
	kTimeText = 0x9ad71,
	kCommentEdit = 0x9ae2c,
	kCommentSpots = 0x9ada7,
	kCommentOkSpot = 1,
	kCommentCancelSpot = 2,
	kCommentX = 0x19,
	kCommentMaxX = 0x244,
	kFileLength = 12,
	kPrefixLength = 9
};

static const ListLayout playerLayout = { 0, 0x8a, 0x64, 0x158, 0x9b432, 0x9b5a4, kPlayerSpots, 7, 0, 4, false, 1, 3, 11 };
static const ListLayout loadLayout = { 5, 0x57, 0x74, 0x14f, 0x9a3cc, 0x9a594, kLoadSpots, 7, 0, 2, false, 4, 6, 18 };
static const ListLayout saveLayout = { 3, 0x8a, 0x32, 0x14f, 0x9acb9, 0x9acdf, kSaveSpots, 0, kPrefixLength, 4, true, 4, 6, 27 };

Dialog::Dialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe, uint32 spots) : _engine(engine), _screen(screen), _exe(exe),
		_spots(spots), _textX(0), _textY(0), _spacing(0), _colors(nullptr) {
}

void Dialog::loadImages(APArchive &archive) {
	_images.resize(archive.size());
	for (uint i = 0; i < archive.size(); i++) {
		Common::ScopedPtr<Common::SeekableReadStream> image(archive.createRawStream(i));
		if (image)
			_images[i] = readAll(*image);
	}
}

int Dialog::printWidth(const Common::String &text) const {
	return (int)_screen.textWidth(text) + (_spacing + 1) * (int)text.size();
}

ListDialog::ListDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe, const ListLayout &layout) :
		Dialog(engine, screen, exe, layout.spots), _layout(layout), _selected(-1), _top(0), _editing(false), _done(false), _accepted(false),
		_sinceClick(1000) {
}

bool ListDialog::load() {
	APArchive archive;
	if (!archive.open("LSGRPH.AP") || archive.size() <= _layout.pictures + 1)
		return false;
	Common::ScopedPtr<APArchive> background(archive.openNested(_layout.pictures)), images(archive.openNested(_layout.pictures + 1));
	Common::ScopedPtr<Common::SeekableReadStream> picture(background ? background->createRawStream(0) : nullptr);
	Common::ScopedPtr<Common::SeekableReadStream> palette(archive.createStream(kPaletteElement));
	if (!picture || !images || !palette || palette->read(_screen.palette(), 768) != 768)
		return false;
	_background = readAll(*picture);
	loadImages(*images);
	return true;
}

Common::Rect Dialog::rect(uint32 record) const {
	return Common::Rect(_exe.u16(record + 6), _exe.u16(record + 2), _exe.u16(record + 8) + 1, _exe.u16(record + 4) + 1);
}

Common::Rect Dialog::spot(uint index, uint32 spots) const {
	return rect((spots ? spots : _spots) + index * kSpotSize);
}

void Dialog::drawImage(uint image, int x, int y) {
	if (image < _images.size() && !_images[image].empty())
		_screen.drawSprite(_images[image].data(), _images[image].size(), x, y);
}

void Dialog::print(uint32 text) {
	while (const byte c = _exe.u8(text)) {
		switch (c) {
		case 1: // There is only one font.
			text += 2;
			break;
		case 2:
			_colors = _exe.data(_exe.pointer(text + 1), _exe.u8(text + 5));
			text += 6;
			break;
		case 3: // Colours of the selected row.
			text += 6;
			break;
		case 4:
			_textX = _exe.u16(text + 3);
			_textY = _exe.u16(text + 5);
			_spacing = (int8)_exe.u8(text + 8);
			text += 9;
			break;
		default:
			print(Common::String((char)c));
			text++;
			break;
		}
	}
}

void Dialog::print(const Common::String &text, const Common::Rect *clip) {
	_screen.drawText(text, _textX, _textY, _colors, _spacing + 1, clip);
	_textX += printWidth(text);
}

void ListDialog::printDate(uint month, uint day, uint year) {
	print(Common::String::format("%u/%u/%02u", month, day, year % 100));
}

void ListDialog::printTime(uint hour, uint minute, uint32 am, uint32 pm) {
	print(Common::String::format("%u:%02u", hour % 12 ? hour % 12 : 12, minute));
	print(hour < 12 ? am : pm);
}

void ListDialog::drawScrollBar(uint index, uint top, uint count) {
	const Common::Rect bar = spot(index);
	_screen.fillRect(bar, _exe.u8(kMatchColors));
	const int y = count > 1 ? (bar.height() - kThumbHeight) * (int)top / (int)(count - 1) : 0;
	drawImage(_layout.thumb, bar.left, bar.top + y);
}

void ListDialog::draw(bool caret) {
	_screen.clear();
	_screen.drawSprite(_background.data(), _background.size(), _layout.x, _layout.y);
	drawImage(0, _layout.x, _layout.bottomY);

	const Common::Rect field = rect(_layout.edit);
	_colors = _exe.data(kEditColors, 5);
	_screen.fillRect(field, _colors[0]);
	_textX = field.left + 3;
	_textY = field.top + 3;
	_spacing = -1;
	print(_name, &field);
	if (_match.size() > _name.size()) {
		_colors = _exe.data(kMatchColors, 5);
		print(_match.substr(_name.size()), &field);
		_colors = _exe.data(kEditColors, 5);
	}
	if (caret)
		print(Common::String('_'), &field);

	const Common::Rect area = spot(_layout.listSpot);
	const uint rows = _exe.u8(_layout.list + 6), height = _exe.u8(_layout.list + 8);
	_screen.fillRect(area, _exe.u8(kMatchColors));
	for (uint i = 0; i < rows && _top + i < _names.size(); i++) {
		const bool selected = (int)(_top + i) == _selected;
		_colors = _exe.data(selected ? kEditColors + 5 : kEditColors, 5);
		_textX = _exe.u16(_layout.list + 2);
		_textY = _exe.u16(_layout.list + 4) + i * height;
		Common::Rect row(area.left, _textY - 2, area.right, MIN<int>(_textY - 2 + height, area.bottom));
		if (selected)
			_screen.fillRect(row, _colors[0]);
		print(_names[_top + i], &area);
	}
	drawScrollBar(_layout.listSpot + 1, _top, _names.size());
	drawFields();
	_screen.present("dialog");
}

bool Dialog::pressButton(uint image, uint index, uint32 spots) {
	const Common::Rect area = spot(index, spots);
	drawImage(image, area.left, area.top);
	_screen.present("dialog-button");
	do {
		_engine->waitTicks(1);
	} while (!_engine->shouldQuit() && _engine->isLeftDown() && area.contains(_engine->mousePos()));
	drawImage(image + 1, area.left, area.top);
	_screen.present("dialog");
	return area.contains(_engine->mousePos());
}

void ListDialog::holdScroll(uint image, uint index, uint &top, uint count, bool down) {
	const Common::Rect area = spot(index);
	do {
		if (down ? top + 1 >= count : top == 0)
			return;
		top += down ? 1 : -1;
		draw();
		drawImage(image, area.left, area.top);
		_screen.present("dialog-button");
		_engine->waitTicks(3);
		drawImage(image + 1, area.left, area.top);
		_screen.present("dialog");
		_engine->waitTicks(5);
	} while (!_engine->shouldQuit() && _engine->isLeftDown() && area.contains(_engine->mousePos()));
}

void ListDialog::dragScroll(uint index, uint &top, uint count) {
	const Common::Rect area = spot(index);
	while (count && !_engine->shouldQuit() && area.contains(_engine->mousePos())) {
		const uint y = _engine->mousePos().y - area.top;
		uint n = 1;
		while (y >= n * area.height() / count)
			n++;
		top = n - 1;
		draw();
		_engine->waitTicks(1);
		if (!_engine->isLeftDown())
			break;
	}
}

void ListDialog::showMessage(uint image, int x, int y) {
	drawImage(image, x, y);
	_screen.present("dialog-message");
	_engine->waitTicks(kMessageTicks);
	_engine->clearInput();
}

void ListDialog::confineMouse(const Common::Rect &box) {
	const Common::Point pos = _engine->mousePos();
	const Common::Point inside(CLIP<int>(pos.x, box.left, box.right - 1), CLIP<int>(pos.y, box.top, box.bottom - 1));
	if (inside != pos)
		_engine->setMousePos(inside);
}

bool ListDialog::askYesNo(const Common::Rect &box, uint32 spots, uint image) {
	_screen.present("dialog-question");
	const Common::Rect yes = spot(0, spots), no = spot(1, spots);
	_engine->setMousePos(Common::Point((box.left + box.right) / 2, (yes.top + yes.bottom) / 2));
	_engine->clearInput();
	while (!_engine->shouldQuit()) {
		_engine->waitTicks(1);
		confineMouse(box);
		Common::Point pos;
		if (!_engine->takeClick(pos))
			continue;
		if (yes.contains(pos) && pressButton(image, 0, spots))
			return true;
		if (no.contains(pos) && pressButton(image + 2, 1, spots))
			return false;
	}
	return false;
}

void ListDialog::help() {
	_engine->game()->showPanelHelp();
}

void ListDialog::drawSavedGame(const SavedGame &game) {
	// 0x33485
	drawImage(kInfoImage, 0, kInfoY);
	print(kInfoColors);
	print(kInfoPlayer);
	print(game.player);
	print(kInfoDay);
	print(Common::String::format("%u", game.day));
	print(kInfoLocation);
	print(game.location);
	print(kInfoFile);
	print(game.file);
	print(kInfoDate);
	printDate(game.month, game.monthDay, game.year);
	print(kInfoTime);
	printTime(game.hour, game.minute, kTextAM, kTextPM);
	print(kInfoComment);
	print(game.comment);
}

void ListDialog::showSavedGame(const SavedGame &game) {
	drawSavedGame(game);
	_screen.present("dialog-info");
	do {
		_engine->waitTicks(1);
	} while (!_engine->shouldQuit() && _engine->isLeftDown());
	_engine->clearInput();
}

void ListDialog::select(int index) {
	_selected = index;
	_match.clear();
	if (index >= 0) {
		_name = _names[index];
		_editing = false;
	}
}

void ListDialog::selectMatch() {
	// 0x35999: the name that starts with the text, else the one that is nearest.
	_selected = -1;
	_match.clear();
	uint best = 0, nearest = 0;
	for (uint i = 0; i < _names.size(); i++) {
		uint length = 0;
		while (length < _name.size() && length < _names[i].size() && _names[i][length] == _name[length])
			length++;
		if (length == _name.size() && length == _names[i].size()) {
			_selected = i;
			_match = _names[i];
			break;
		}
		if (length > best) {
			best = length;
			nearest = i;
		}
	}
	if (_selected < 0 && best && best >= _name.size()) {
		_selected = nearest;
		_match = _names[nearest];
	}
	if (_selected >= 0)
		nearest = _selected;
	_top = nearest > _layout.rowsAbove ? nearest - _layout.rowsAbove : 0;
}

Common::String ListDialog::acceptedName() const {
	Common::String name = _match.size() > _name.size() ? _match : _name;
	while (name.hasSuffix(" "))
		name.deleteLastChar();
	return name;
}

void ListDialog::typeKey(char c) {
	if (c >= 'a' && c <= 'z')
		c -= 'a' - 'A';
	const bool valid = (c >= '0' && c <= '9') || (!_layout.extension && ((c >= 'A' && c <= 'Z') || (c == ' ' && !_name.empty())));
	if (!valid || (_name.size() >= _exe.u16(_layout.edit + 0xa) && _editing))
		return;
	if (!_editing) {
		_name = _name.substr(0, _layout.minLength);
		_match.clear();
	}
	_editing = true;
	if (c == ' ' && _name.empty())
		return;
	_name += c;
	selectMatch();
}

void ListDialog::erase() {
	_editing = true;
	if (_name.size() <= _layout.minLength)
		return;
	_name.deleteLastChar();
	_selected = -1;
	_match.clear();
}

void ListDialog::key(const Common::KeyState &state) {
	const Common::String name = acceptedName();
	switch (state.keycode) {
	case Common::KEYCODE_RETURN:
		onEnter();
		return;
	case Common::KEYCODE_F1:
	case Common::KEYCODE_SLASH:
		help();
		return;
	case Common::KEYCODE_ESCAPE:
		_selected = -1;
		_match.clear();
		_name = _name.substr(0, _layout.minLength);
		break;
	case Common::KEYCODE_BACKSPACE:
	case Common::KEYCODE_DELETE:
	case Common::KEYCODE_LEFT:
		erase();
		break;
	case Common::KEYCODE_TAB:
	case Common::KEYCODE_RIGHT:
		_editing = true;
		if (_match.size() > _name.size())
			_name = _match;
		break;
	default:
		typeKey(state.ascii < 128 ? state.ascii : 0);
		break;
	}
	if (acceptedName() != name)
		onSelect();
}

void ListDialog::clickList(const Common::Point &pos) {
	const uint index = _top + (pos.y - spot(_layout.listSpot).top) / _exe.u8(_layout.list + 8);
	if (index >= _names.size())
		return;
	if ((int)index == _selected && _sinceClick < kDoubleClickTicks) {
		onDoubleClick();
	} else {
		select(index);
		onSelect();
	}
	_sinceClick = 0;
}

bool ListDialog::run() {
	_engine->showMouse(false);
	_screen.fadeOut();
	if (!load())
		error("Cannot load the pictures of a dialog from LSGRPH.AP");
	open();
	draw();
	_screen.fadeIn(0, 256, 8, "dialog-fade");
	_engine->showMouse(true);
	_engine->clearInput();

	bool caret = true;
	uint caretTicks = 0;
	while (!_done && !_engine->shouldQuit() && !_engine->isLoadRequested()) {
		if (++caretTicks == kCaretTicks) {
			caretTicks = 0;
			caret = !caret;
			draw(caret);
		}
		_sinceClick++;
		_engine->waitTicks(1);

		Common::Point pos;
		if (_engine->takeClick(pos)) {
			if (spot(_layout.listSpot).contains(pos))
				clickList(pos);
			else if (spot(_layout.listSpot + 1).contains(pos))
				dragScroll(_layout.listSpot + 1, _top, _names.size());
			else if (spot(_layout.listSpot + 2).contains(pos))
				holdScroll(_layout.up, _layout.listSpot + 2, _top, _names.size(), false);
			else if (spot(_layout.listSpot + 3).contains(pos))
				holdScroll(_layout.down, _layout.listSpot + 3, _top, _names.size(), true);
			else
				click(pos);
			if (!_done)
				draw(caret);
		}
		if (!_done && _engine->hasKey()) {
			key(_engine->takeKeyState());
			caret = true;
			caretTicks = 0;
			if (!_done)
				draw(caret);
		}
	}
	_engine->showMouse(false);
	_screen.fadeOut();
	_screen.clear();
	_screen.present("dialog-closed");
	return _accepted;
}

// The screen for a new game

PlayerDialog::PlayerDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe) : ListDialog(engine, screen, exe, playerLayout) {
}

void PlayerDialog::open() {
	_names = _engine->playerNames();
	_name = _engine->currentPlayer();
	_editing = false;
	selectMatch();
}

Player *PlayerDialog::player() {
	return _engine->addPlayer(acceptedName());
}

void PlayerDialog::onEnter() {
	_done = _accepted = !acceptedName().empty();
}

void PlayerDialog::click(const Common::Point &pos) {
	if (spot(kOkSpot).contains(pos)) {
		if (pressButton(kOkImage, kOkSpot))
			onEnter();
	} else if (spot(kPlayerCancelSpot).contains(pos)) {
		_done = pressButton(kPlayerCancelImage, kPlayerCancelSpot);
	} else if (spot(kPlayerHelpSpot).contains(pos)) {
		if (pressButton(kPlayerHelpImage, kPlayerHelpSpot))
			help();
	} else if (spot(kPlayerDeleteSpot).contains(pos) && pressButton(kPlayerDeleteImage, kPlayerDeleteSpot)) {
		// 0x35adf
		const int y = 0x15a;
		if (_selected < 0) {
			showMessage(kPlayerNoneImage, kBoxX, y);
		} else if (_engine->isPlaying() && _names[_selected] == _engine->currentPlayer()) {
			showMessage(kPlayerCurrentImage, kBoxX, y);
		} else {
			drawImage(kPlayerWarningImage, kBoxX, y);
			if (askYesNo(Common::Rect(kBoxX, y, 0x1c9, 0x1cc), kPlayerAskSpots, kPlayerYesImage)) {
				_engine->deletePlayer(_names[_selected]);
				open();
			}
		}
	}
}

// The LOAD screen

LoadDialog::LoadDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe) : ListDialog(engine, screen, exe, loadLayout),
		_gameTop(0), _game(-1), _lastGame(-1) {
}

const SavedGame &LoadDialog::game() const {
	return _games[_game];
}

void LoadDialog::open() {
	_names = _engine->playerNames();
	_name = _engine->currentPlayer();
	_editing = false;
	selectMatch();
	onSelect();
}

void LoadDialog::onSelect() {
	// 0x30fea
	_games.clear();
	if (_selected >= 0)
		_games = _engine->savedGames(_names[_selected]);
	Common::sort(_games.begin(), _games.end(), [](const SavedGame &a, const SavedGame &b) {
		return a.hasNumber() != b.hasNumber() ? a.hasNumber() : a.file > b.file;
	});
	_game = _games.empty() ? -1 : 0;
	_gameTop = 0;
	_lastGame = -1;
}

void LoadDialog::drawFields() {
	// 0x30bc4
	const Common::Rect area = spot(kGamesSpot);
	const uint rows = _exe.u8(kGamesRecord + 6), height = _exe.u8(kGamesRecord + 8);
	_screen.fillRect(area, _exe.u8(kMatchColors));
	for (uint i = 0; i < rows && _gameTop + i < _games.size(); i++) {
		const SavedGame &game = _games[_gameTop + i];
		const bool selected = (int)(_gameTop + i) == _game;
		_colors = _exe.data(selected ? kEditColors + 5 : kEditColors, 5);
		_spacing = (int8)_exe.u8(kGamesRecord + 9);
		_textY = _exe.u16(kGamesRecord + 4) + i * height;
		if (selected)
			_screen.fillRect(Common::Rect(area.left, _textY - 2, area.right, _textY - 2 + height), _colors[0]);
		_textX = kGameDateX;
		printDate(game.month, game.monthDay, game.year);
		_textX = kGameTimeX;
		printTime(game.hour, game.minute, kGameTextAM, kGameTextPM);
		_textX = kGameDayX;
		print(_exe.pointer(kDayTexts + (game.day - 1) * 4));
		_textX = kGameLocationX;
		print(game.location, &area);
	}
	drawScrollBar(kGamesScrollSpot, _gameTop, _games.size());

	_screen.fillRect(rect(kFileField), _exe.u8(kFileFieldColor));
	if (_game >= 0) {
		print(kFileFieldText);
		print(_games[_game].file);
	}
}

void LoadDialog::deletePlayer() {
	// 0x31096
	if (_selected < 0) {
		showMessage(kLoadNoPlayerImage, kBoxX, kInfoY);
	} else if (_engine->isPlaying() && _names[_selected] == _engine->currentPlayer()) {
		showMessage(kLoadCurrentImage, kBoxX, kInfoY);
	} else {
		drawImage(kLoadWarningImage, kBoxX, kInfoY);
		if (askYesNo(Common::Rect(kBoxX, kInfoY, 0x1c9, 0x1c1), kDeletePlayerSpots, kLoadYesImage)) {
			_engine->deletePlayer(_names[_selected]);
			open();
		}
	}
}

void LoadDialog::deleteGame() {
	// 0x31231
	if (_game < 0) {
		showMessage(kLoadNoGameImage, kBoxX, kInfoY);
		return;
	}
	drawImage(kLoadAskImage, 0xb2, kInfoY);
	print(kDeleteGameText);
	print(_games[_game].file);
	if (askYesNo(Common::Rect(0xb2, kInfoY, 0x1ce, 0x19c), kDeleteGameSpots, kLoadYesImage)) {
		_engine->deleteSavedGame(_games[_game]);
		onSelect();
	}
}

void LoadDialog::click(const Common::Point &pos) {
	for (uint i = 0; i < kLoadInfoCount; i++) {
		const Common::Rect area = spot(kLoadInfoSpot + i);
		if (area.contains(pos) && _gameTop + i < _games.size()) {
			drawImage(kQuestionImage, area.left, area.top);
			showSavedGame(_games[_gameTop + i]);
			return;
		}
	}
	if (spot(kResumeSpot).contains(pos)) {
		if (pressButton(kResumeImage, kResumeSpot))
			_done = _accepted = _game >= 0;
	} else if (spot(kLoadCancelSpot).contains(pos)) {
		_done = pressButton(kLoadCancelImage, kLoadCancelSpot);
	} else if (spot(kLoadHelpSpot).contains(pos)) {
		if (pressButton(kLoadHelpImage, kLoadHelpSpot))
			help();
	} else if (spot(kLoadDeletePlayerSpot).contains(pos)) {
		if (pressButton(kLoadDeletePlayerImage, kLoadDeletePlayerSpot))
			deletePlayer();
	} else if (spot(kLoadDeleteGameSpot).contains(pos)) {
		if (pressButton(kLoadDeleteGameImage, kLoadDeleteGameSpot))
			deleteGame();
	} else if (spot(kGamesSpot).contains(pos)) {
		const uint index = _gameTop + (pos.y - spot(kGamesSpot).top) / _exe.u8(kGamesRecord + 8);
		if (index < _games.size()) {
			_game = index;
			if (_lastGame == _game && _sinceClick < kDoubleClickTicks)
				_done = _accepted = true;
			_lastGame = _game;
			_sinceClick = 0;
		}
	} else if (spot(kGamesScrollSpot).contains(pos)) {
		dragScroll(kGamesScrollSpot, _gameTop, _games.size());
	} else if (spot(kGamesUpSpot).contains(pos)) {
		holdScroll(kGamesUpImage, kGamesUpSpot, _gameTop, _games.size(), false);
	} else if (spot(kGamesDownSpot).contains(pos)) {
		holdScroll(kGamesDownImage, kGamesDownSpot, _gameTop, _games.size(), true);
	}
}

// The SAVE screen

SaveDialog::SaveDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe) : ListDialog(engine, screen, exe, saveLayout),
		_comment(engine->comment()) {
}

void SaveDialog::open() {
	_games = _engine->savedGames(_engine->currentPlayer());
	Common::sort(_games.begin(), _games.end(), [](const SavedGame &a, const SavedGame &b) { return a.file < b.file; });
	_names.clear();
	for (uint i = 0; i < _games.size(); i++)
		_names.push_back(_games[i].file);
	// 0x21495: the file with the highest number.
	_name = _engine->lastGameFile();
	_editing = false;
	selectMatch();
}

int SaveDialog::find(const Common::String &file) const {
	for (uint i = 0; i < _games.size(); i++) {
		if (_games[i].file == file)
			return i;
	}
	return -1;
}

void SaveDialog::drawFields() {
	const SavedGame now = _engine->describeGame();
	const Common::Rect playerClip = rect(kPlayerClip), locationClip = rect(kLocationClip);
	print(kPlayerText);
	print(now.player, &playerClip);
	print(kDayText);
	print(Common::String::format("%u", now.day));
	print(kLocationText);
	print(now.location, &locationClip);
	print(kDateText);
	printDate(now.month, now.monthDay, now.year);
	print(kTimeText);
	printTime(now.hour, now.minute, kTextAM, kTextPM);
}

bool SaveDialog::askComment() {
	// 0x32fff
	const Common::Rect box(0x19, 0x14f, 0x267, 0x19e), field = rect(kCommentEdit);
	const Common::Rect ok = spot(kCommentOkSpot, kCommentSpots), cancel = spot(kCommentCancelSpot, kCommentSpots);
	Common::String comment = _engine->comment();
	_engine->setMousePos(Common::Point((ok.left + cancel.right) / 2, (ok.top + ok.bottom) / 2));
	_engine->clearInput();
	bool caret = true, editing = false;
	uint ticks = 0;
	draw();
	while (!_engine->shouldQuit()) {
		if (++ticks == kCaretTicks) {
			ticks = 0;
			caret = !caret;
		}
		drawImage(kCommentImage, kCommentX, kInfoY);
		_colors = _exe.data(kEditColors, 5);
		_screen.fillRect(field, _colors[0]);
		_textX = field.left + 3;
		_textY = field.top + 3;
		_spacing = -1;
		print(comment, &field);
		const int x = _textX;
		if (caret)
			print(Common::String('_'), &field);
		_screen.present("dialog-comment");
		_engine->waitTicks(1);
		confineMouse(box);

		Common::Point pos;
		if (_engine->takeClick(pos)) {
			if (ok.contains(pos) && pressButton(kCommentOkImage, kCommentOkSpot, kCommentSpots)) {
				_engine->setComment(comment);
				return true;
			}
			if (cancel.contains(pos) && pressButton(kSaveCancelImage, kCommentCancelSpot, kCommentSpots))
				return false;
		}
		if (!_engine->hasKey())
			continue;
		const Common::KeyState state = _engine->takeKeyState();
		ticks = 0;
		caret = true;
		switch (state.keycode) {
		case Common::KEYCODE_RETURN:
			_engine->setComment(comment);
			return true;
		case Common::KEYCODE_ESCAPE:
			comment.clear();
			break;
		case Common::KEYCODE_BACKSPACE:
		case Common::KEYCODE_DELETE:
		case Common::KEYCODE_LEFT:
			editing = true;
			if (!comment.empty())
				comment.deleteLastChar();
			break;
		default: {
			byte c = state.ascii < 128 ? state.ascii : 0;
			if (c >= 'a' && c <= 'z')
				c -= 'a' - 'A';
			if (c < 0x20 || c > 0x5f || (x >= kCommentMaxX && editing))
				break;
			if (!editing)
				comment.clear();
			editing = true;
			comment += (char)c;
			break;
		}
		}
	}
	return false;
}

void SaveDialog::save(bool increment) {
	// 0x326eb
	Common::String file = acceptedName();
	if (file.size() < kFileLength)
		return;
	if (increment) {
		if (file.hasSuffix(".999"))
			return;
		for (int i = kFileLength - 1; i >= kPrefixLength; i--) {
			const char c = file[i];
			file.setChar(c >= '9' ? '0' : c + 1, i);
			if (c < '9')
				break;
		}
	}
	if (!askComment())
		return;
	const int old = find(file);
	if (old >= 0) {
		draw();
		drawSavedGame(_games[old]);
		drawImage(kReplaceImage, 0xb2, 0x190);
		if (!askYesNo(Common::Rect(0xb2, 0x190, 0x1cf, 0x1dd), kReplaceSpots, kSaveYesImage))
			return;
	}
	_done = _accepted = _engine->saveGame(file, old >= 0 ? _games[old].slot : -1);
	if (!_done) {
		GUI::MessageDialog dialog("The game could not be saved.");
		dialog.runModal();
	}
}

void SaveDialog::deleteGame() {
	// 0x33623
	if (_selected < 0) {
		showMessage(kSaveNoGameImage, kBoxX, 0x151);
		return;
	}
	drawImage(kSaveAskImage, 0xb2, 0x151);
	print(kSaveDeleteText);
	print(_names[_selected]);
	if (askYesNo(Common::Rect(0xb2, 0x151, 0x1ce, 0x19e), kSaveDeleteSpots, kSaveYesImage)) {
		_engine->deleteSavedGame(_games[_selected]);
		open();
	}
}

void SaveDialog::click(const Common::Point &pos) {
	for (uint i = 0; i < kSaveInfoCount; i++) {
		const Common::Rect area = spot(kSaveInfoSpot + i);
		if (area.contains(pos) && _top + i < _games.size()) {
			drawImage(kQuestionImage, area.left, area.top);
			showSavedGame(_games[_top + i]);
			return;
		}
	}
	if (spot(kIncrementSpot).contains(pos)) {
		if (pressButton(kIncrementImage, kIncrementSpot))
			save(true);
	} else if (spot(kSaveSpot).contains(pos)) {
		if (pressButton(kSaveImage, kSaveSpot))
			save(false);
	} else if (spot(kSaveDeleteSpot).contains(pos)) {
		if (pressButton(kSaveDeleteImage, kSaveDeleteSpot))
			deleteGame();
	} else if (spot(kSaveHelpSpot).contains(pos)) {
		if (pressButton(kSaveHelpImage, kSaveHelpSpot))
			help();
	} else if (spot(kSaveCancelSpot).contains(pos)) {
		_done = pressButton(kSaveCancelImage, kSaveCancelSpot);
		if (_done)
			_engine->setComment(_comment);
	}
}

} // End of namespace TexMurphy
