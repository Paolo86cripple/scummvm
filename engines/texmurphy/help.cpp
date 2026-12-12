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

#include "graphics/surface.h"

namespace TexMurphy {

// The hints and the help.

enum {
	kHintFile = 0xb7,
	kHintScores = 0x8f12f,   ///< For a topic, the list of its hints.
	kHintTitles = 0x8f68c,
	kHintTexts = 0x8f7c4,
	kHintTopics = 0xb7c52,
	kHintTopicCount = 0x4d,
	kHintSpots = 0x8ed30,
	kHintPageSpots = 0x8ee80,
	kHintSpotCount = 24,
	kHintPlaces = 0x8efec,
	kHintPagePlaces = 0x8f00c,
	kHintPlaceCount = 4,
	kHintCheat = 0x8f02c,
	kHintCheatLength = 7,
	kHintCheatWait = 0x234af,
	kHintExit = 0x22fc9,
	kHintHelp = 0x22fea,
	kHintBack = 0x2313d,

	kHelpFile = 0xb8,
	kHelpSpots = 0x8ea90,
	kHelpSpotCount = 29,
	kHelpPlaces = 0x8ec26,
	kHelpPlaceCount = 7,
	kHelpExit = 0x222ac,
	kHelpHint = 0x222cd,
	kHelpIndex = 0x22317,
	kHelpMain = 0x22338,
	kHelpPrevious = 0x2237a,
	kHelpNext = 0x224ba,
	kHelpRecordSize = 23,
	kHelpColors = 0xf8,

	kRowCount = 0x19,
	kHintRowHeight = 21,
	kHelpRowHeight = 20,
	kHelpFadeStep = 0x40
};

struct UAKMGame::Help {
	UAKMGame &game;
	uint file;
	Common::Array<Common::Array<byte> > sprites;

	Help(UAKMGame &owner, uint number, uint part) : game(owner), file(number) {
		sprites = game.specialParts(part, file);
	}
	void draw(uint sprite, int x, int y) {
		if (sprite >= sprites.size())
			error("File %u has no sprite %u", file, sprite);
		game._screen.drawSprite(sprites[sprite].data(), sprites[sprite].size(), x, y);
	}
	void press(uint sprite, int x, int y) {
		// 0x236e8, 0x2258b
		draw(sprite, x, y);
		game.specialWait(15, "help-press");
		draw(sprite + 1, x, y);
		game._screen.present("help-press");
	}
	void loadPicture(int palette, uint picture) {
		if (palette >= 0) {
			const Common::Array<byte> colors = game.specialPart(palette, file);
			if (colors.size() < 768)
				error("File %u has no colours", file);
			memcpy(game._screen.palette() + 8 * 3, colors.data() + 8 * 3, kHelpColors * 3);
		}
		const Common::Array<byte> pixels = game.specialPart(picture, file);
		if (isPackedBlock(pixels.data(), pixels.size()))
			game.drawSpecialImage(pixels, Common::Rect(0, 0, 640, 480));
		else if (pixels.size() >= 640 * 480)
			memcpy(game._screen.surface().getPixels(), pixels.data(), 640 * 480);
		else
			error("File %u has no picture %u", file, picture);
	}
	/** 0x1e889: a mark in the text sets its colour. */
	void text(const Common::String &string, int x, int y, byte color, bool marks = true, byte edge = 0x41) {
		byte colors[] = { edge, 0x1d, color, color, 0x43 };
		int left = x;
		Common::String part;
		for (uint i = 0; i <= string.size(); i++) {
			const char c = i < string.size() ? string[i] : '\r';
			const bool mark = c == '<' || c == '>' || c == '~' || c == '@';
			if (!mark && c != '\r') {
				part += c;
				continue;
			}
			game._screen.drawText(part, left, y, colors);
			left += game._screen.textWidth(part);
			part.clear();
			if (c == '\r') {
				left = x;
				y += 21;
			} else if (marks) {
				colors[2] = colors[3] = c == '<' ? 0x20 : c == '~' ? 0x0f : 0x0b;
			}
		}
	}
	void start() {
		game._screen.pushPalette();
		game._engine->clearInput();
		game._engine->showMouse(false);
	}
	void stop() {
		game._engine->showMouse(false);
		game._screen.fadeOut();
		game._screen.clear();
		game._screen.popPalette();
	}
	void fadeIn(int step) {
		game._engine->showMouse(false);
		game._screen.present("help-start");
		game._screen.fadeIn(0, 256, step, "help-fade");
	}
	void ready(const byte *places, uint current) {
		game._screen.present("help");
		game.placeMouse(places, current);
		game._engine->showMouse(true);
		game._engine->clearInput();
	}
};

void UAKMGame::showPanelHelp() {
	const uint size = _screen.surface().pitch * _screen.surface().h;
	const Common::Array<byte> pixels((const byte *)_screen.surface().getPixels(), size);
	const Common::Point pos = _engine->mousePos();
	_screen.pushPalette();
	help();
	_screen.fadeOut();
	_screen.popPalette();
	memcpy(_screen.surface().getPixels(), pixels.data(), size);
	_screen.fadeIn(0, 256, kHelpFadeStep, "panel-fade");
	_engine->clearInput();
	_engine->setMousePos(pos);
	_engine->showMouse(true);
}

void UAKMGame::showHelp(bool hint) {
	const Common::Point pos = _engine->mousePos();
	_interface.setCursor(Interface::kCursorArrow);
	if (hint)
		hints(false);
	else
		help();
	_screen.setNextFadeStep(kHelpFadeStep);
	_label = kNoLabel;
	_redraw = true;
	_interface.setCursor(Interface::kCursorUseItem);
	_interface.setCursor(Interface::kCursorArrow);
	_engine->clearInput();
	_engine->setMousePos(pos);
	_engine->showMouse(true);
}

void UAKMGame::hints(bool fromHelp) {
	// 0x22d1a
	Help screen(*this, kHintFile, 3);
	screen.start();
	byte places[kHintPlaceCount * 8], pagePlaces[kHintPlaceCount * 8];
	memcpy(places, _exe.data(kHintPlaces, sizeof(places)), sizeof(places));
	memcpy(pagePlaces, _exe.data(kHintPagePlaces, sizeof(pagePlaces)), sizeof(pagePlaces));
	const Common::Array<Spot> spots = readSpots(_exe.data(kHintSpots, kHintSpotCount * 14), kHintSpotCount * 14);
	const Common::Array<Spot> pageSpots = readSpots(_exe.data(kHintPageSpots, (kHintSpotCount + 2) * 14), (kHintSpotCount + 2) * 14);
	uint current = 3;
	bool leave = false;
	while (!leave && !_engine->shouldQuit()) {
		_screen.fadeOut();
		// 0x238eb: the topics of which the player has done everything.
		for (uint topic = 1; topic <= kHintTopicCount; topic++) {
			byte &state = _state.u8(kHintTopics + topic);
			if (state != 1)
				continue;
			bool done = true;
			for (uint32 list = _exe.pointer(kHintScores + topic * 4); done && _exe.u16(list); list += 2) {
				const uint bit = _exe.u16(list) * 2;
				done = (_state.u8(GameState::kScoreBits + bit / 8) & 1 << (bit & 7)) != 0;
			}
			if (done)
				state = 2;
		}
		screen.loadPicture(0, 1);
		screen.fadeIn(kHelpFadeStep);
		if (!_hintFree)
			_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) - 1);
		_hintFree = false;
		drawHintPoints(screen);
		Common::Array<uint> topics;
		for (uint topic = 1; topic <= kHintTopicCount; topic++) {
			if (_state.u8(kHintTopics + topic) != 1)
				continue;
			// 0x23613
			const int y = 0x40 + topics.size() * kHintRowHeight;
			screen.draw(8, 0x12, y);
			screen.text(_exe.string(_exe.pointer(kHintTitles + topic * 4)), 0x36, y + 3, 0x0b);
			topics.push_back(topic);
		}
		if (fromHelp)
			screen.draw(14, 0x0e, 0x1bf);
		screen.ready(places, current);

		bool redraw = false;
		while (!redraw && !leave && !_engine->shouldQuit()) {
			const int index = pollSpot(spots, Common::Rect(0, 0, 639, 479));
			if (index < 0 || moveSpot(places, spots[index].value, current))
				continue;
			const uint32 value = spots[index].value;
			if (value == kHintExit) {
				current = 2;
				screen.press(9, 0x201, 0x1bf);
				leave = true;
			} else if (value == kHintHelp) {
				if (fromHelp)
					continue;
				current = 0;
				screen.press(5, 0x0e, 0x1bf);
				screen.stop();
				// 0x22e3c: leaving the hints inside the help leaves these too.
				leave = help();
				_hintFree = true;
				_screen.pushPalette();
				redraw = true;
			} else if (value < kRowCount) {
				if (value >= topics.size())
					continue;
				screen.press(7, 0x12, spots[index].top);
				leave = hintPage(screen, topics[value], fromHelp, pageSpots, pagePlaces, current);
				redraw = true;
			} else {
				error("The handler %x of the hints is unknown", value);
			}
		}
	}
	screen.stop();
}

void UAKMGame::drawHintPoints(Help &screen) {
	// 0x23735
	const int points = (int16)_state.u16(GameState::kPoints);
	screen.draw(13, 0x215, 0x1d);
	screen.text(Common::String::format("%s%04d", points < 0 ? "-" : "", ABS(points)), 0x234, 0x21, 0x20);
}

bool UAKMGame::hintPage(Help &screen, uint topic, bool fromHelp, const Common::Array<Spot> &spots, const byte *places, uint &current) {
	// 0x2303b
	_screen.fadeOut();
	screen.loadPicture(-1, 2);
	screen.fadeIn(8);
	drawHintPoints(screen);
	const Common::String title = _exe.string(_exe.pointer(kHintTitles + topic * 4));
	screen.text(title, 0x12c - (int)(_screen.textWidth(title) - title.size()) / 2, 0x24, 0x0d);

	Common::Array<uint16> list;
	const uint32 address = _exe.pointer(kHintScores + topic * 4);
	do {
		list.push_back(_exe.u16(address + list.size() * 2));
	} while (_exe.u16(address + list.size() * 2));
	bool more = false, bought = false;
	uint offered = list.size();
	for (uint i = 0; i < list.size(); i++) {
		// 0x23165
		const int y = 0x40 + i * kHintRowHeight;
		const uint bit = list[i] * 2;
		const byte bits = _state.u8(GameState::kScoreBits + bit / 8) >> (bit & 7);
		const Common::String string = _exe.string(_exe.pointer(kHintTexts + list[i] * 4));
		screen.draw(bits & 1 ? 2 : 0, 0x0e, y);
		if (bits & 1) {
			screen.draw(1, 0x20, y);
			screen.text(string, 0x32, y + 3, 0x0c, false);
		} else if (bits & 2) {
			screen.draw(1, 0x20, y);
			screen.text(string, 0x32, y + 3, 0x0b);
			more = bought = true;
		} else if (!more) {
			screen.draw(8, 0x20, y);
			screen.draw(11, 0x12, 0x1a8);
			bought = false;
			offered = i;
			more = true;
		} else {
			screen.draw(1, 0x20, y);
		}
	}
	if (fromHelp)
		screen.draw(14, 0x0e, 0x1bf);
	screen.ready(places, current);

	while (!_engine->shouldQuit()) {
		const int index = pollSpot(spots, Common::Rect(0, 0, 639, 479));
		if (index < 0 || moveSpot(places, spots[index].value, current))
			continue;
		const uint32 value = spots[index].value;
		if (value == kHintExit) {
			current = 2;
			screen.press(9, 0x201, 0x1bf);
			return true;
		} else if (value == kHintBack) {
			current = 1;
			screen.press(3, 0x107, 0x1bf);
			_hintFree = true;
			return false;
		} else if (value == kHintHelp) {
			if (fromHelp)
				continue;
			current = 0;
			screen.press(5, 0x0e, 0x1bf);
			screen.stop();
			const bool leave = help();
			_hintFree = true;
			_screen.pushPalette();
			return leave;
		} else if (value == kHintCheatWait) {
			const byte *keys = _exe.data(kHintCheat, kHintCheatLength);
			uint count = 0;
			while (count < kHintCheatLength && !_engine->shouldQuit()) {
				while (!_engine->hasKey() && !_engine->shouldQuit())
					_engine->waitTicks(1);
				if (_engine->shouldQuit() || scanCode(_engine->takeKey()) != keys[count])
					break;
				count++;
			}
			if (count < kHintCheatLength)
				continue;
			for (uint i = 0; i < list.size(); i++) {
				const int y = 0x40 + i * kHintRowHeight;
				screen.draw(0, 0x0e, y);
				screen.draw(1, 0x20, y);
				screen.text(_exe.string(_exe.pointer(kHintTexts + list[i] * 4)), 0x32, y + 3, 0x0b);
			}
			_screen.present("hint-all");
		} else if (value < kRowCount) {
			if (value != offered || bought)
				continue;
			// 0x22e88
			screen.press(7, 0x20, spots[index].top);
			screen.draw(1, 0x20, spots[index].top);
			screen.draw(12, 0x12, 0x1a8);
			screen.text(_exe.string(_exe.pointer(kHintTexts + list[value] * 4)), 0x32, 0x43 + value * kHintRowHeight, 0x0b);
			const uint bit = list[value] * 2 + 1;
			_state.u8(GameState::kScoreBits + bit / 8) |= 1 << (bit & 7);
			_state.setU16(GameState::kPoints, _state.u16(GameState::kPoints) - 4);
			drawHintPoints(screen);
			_screen.present("hint");
			bought = true;
		} else {
			error("The handler %x of the hints is unknown", value);
		}
	}
	return true;
}

// The help, of which the texts are in HELP.LZ.

struct UAKMGame::HelpTexts {
	Common::Array<byte> data;

	HelpTexts() {
		Common::File file;
		Common::ScopedPtr<Common::SeekableReadStream> stream(file.open("HELP.LZ") ? unpackBlock(file) : nullptr);
		if (!stream)
			error("Cannot read HELP.LZ");
		data.resize(stream->size());
		stream->read(data.data(), data.size());
	}
	uint32 u32(uint32 offset) const {
		if (offset + 4 > data.size())
			error("HELP.LZ has no data at %x", offset);
		return READ_LE_UINT32(&data[offset]);
	}
	uint16 u16(uint32 offset) const {
		if (offset + 2 > data.size())
			error("HELP.LZ has no data at %x", offset);
		return READ_LE_UINT16(&data[offset]);
	}
	Common::String string(uint32 offset) const {
		Common::String result;
		while (offset < data.size() && data[offset])
			result += (char)data[offset++];
		return result;
	}
	uint32 record(uint page) const { return u32(0) + page * kHelpRecordSize; }
	Common::String title(uint page) const { return string(u32(record(page) + 15)); }
	Common::String rowTitle(uint page, uint row) const { return string(u32(u32(record(page) + 19) + row * 4)); }
	uint type(uint page) const { return u16(record(page)) & 0xff; }
	uint rowCount(uint page) const { return u16(record(page)) >> 8; }
	uint firstRow(uint page) const { return u16(record(page) + 2) & 0xff; }
	uint32 rowData(uint page, uint row) const { return u32(u32(4) + (firstRow(page) + row) * 4); }
	Common::String text(uint number) const { return string(u32(u32(8) + number * 4)); }
};

bool UAKMGame::help() {
	// 0x2210c
	enum Wanted { kNothing, kList, kText };
	HelpTexts texts;
	Help screen(*this, kHelpFile, 2);
	screen.start();
	byte places[kHelpPlaceCount * 8];
	memcpy(places, _exe.data(kHelpPlaces, sizeof(places)), sizeof(places));
	const Common::Array<Spot> spots = readSpots(_exe.data(kHelpSpots, kHelpSpotCount * 14), kHelpSpotCount * 14);
	uint current = 6, page = 0, row = 0, shown = 0;
	byte part = 0;
	bool reading = false, hasParts = false, hasNext = false, hasPrevious = false, hasMain = false, leave = false, hinted = false;

	while (!leave && !_engine->shouldQuit()) {
		_screen.fadeOut();
		_screen.clear();
		screen.loadPicture(0, 1);
		screen.fadeIn(kHelpFadeStep);
		page = 0;
		Wanted wanted = kList;
		bool redraw = false, start = true;
		while (!redraw && !leave && !_engine->shouldQuit()) {
			if (wanted != kNothing) {
				// 0x22779
				_screen.fillRect(Common::Rect(0x0b, 0x21, 0x272, 0x33), 0x41);
				_screen.fillRect(Common::Rect(0x0e, 0x3c, 0x26d, 0x1bc), 0x42);
				const Common::String title = wanted == kList ? texts.title(page) : texts.rowTitle(page, row);
				screen.text(title, 0x13a - (int)(_screen.textWidth(title) - title.size()) / 2, 0x24, 0x0d);
				if (wanted == kList) {
					// 0x226b6
					reading = false;
					if (texts.rowCount(page) <= 0x13) {
						const bool top = texts.type(page) <= 1;
						if (top)
							screen.draw(13, 0x69, 0x1c4);
						screen.draw(16, 0x196, 0x1c4);
						screen.draw(top ? 0 : 2, 0x162, 0x1c4);
						screen.draw(top ? 7 : 9, 0x0a, 0x1c4);
						if (!_hintsOn)
							screen.draw(10, 0xc8, 0x1c4);
						hasNext = false;
						hasPrevious = hasMain = !top;
					}
					for (uint i = 0; i < texts.rowCount(page); i++) {
						const int y = 0x42 + i * kHelpRowHeight;
						screen.draw(4, 0x14, y);
						screen.text(texts.rowTitle(page, i), 0x28, y + 4, 0x0b, true, 0x42);
					}
				} else {
					reading = true;
					const Common::String string = texts.text(shown);
					if (!string.empty() && string[0] == 1) {
						hasNext = true;
						screen.draw(18, 0x196, 0x1c4);
					}
					screen.text(string, 0x14, 0x42, 0x0b, true, 0x42);
				}
				if (start)
					screen.ready(places, current);
				else
					_screen.present("help-page");
				start = false;
				wanted = kNothing;
			}
			const int index = pollSpot(spots, Common::Rect(0, 0, 639, 479));
			if (index < 0 || moveSpot(places, spots[index].value, current))
				continue;
			const uint32 value = spots[index].value;
			switch (value) {
			case kHelpExit:
				current = 2;
				screen.press(0x13, 0x205, 0x1c4);
				leave = true;
				break;
			case kHelpHint:
				if (!_hintsOn)
					break;
				current = 0;
				screen.press(0x0b, 0xc8, 0x1c4);
				screen.stop();
				hints(true);
				hinted = true;
				_screen.pushPalette();
				redraw = true;
				break;
			case kHelpIndex:
				// The original has no index.
				break;
			case kHelpMain:
				if (!hasMain)
					break;
				current = 0;
				screen.press(8, 0x0a, 0x1c4);
				page = 0;
				hasParts = false;
				part = 0;
				wanted = kList;
				break;
			case kHelpPrevious:
				if (!hasPrevious)
					break;
				if (part)
					part--;
				current = 0;
				screen.press(1, 0x162, 0x1c4);
				if (hasParts) {
					shown = texts.u16(texts.rowData(page, row)) + part;
					if (!part)
						hasParts = false;
					wanted = kText;
				} else {
					page = texts.u32(texts.record(page) + (reading ? 11 : 7));
					wanted = kList;
				}
				break;
			case kHelpNext:
				if (!hasNext)
					break;
				part++;
				current = 0;
				screen.press(0x11, 0x196, 0x1c4);
				screen.draw(16, 0x196, 0x1c4);
				hasNext = false;
				hasParts = true;
				shown = texts.u16(texts.rowData(page, row)) + part;
				wanted = kText;
				break;
			default: {
				if (value >= kRowCount)
					error("The handler %x of the help is unknown", value);
				if (reading || value >= texts.rowCount(page))
					break;
				// 0x2285c
				screen.press(3, 0x14, spots[index].top);
				const uint32 data = texts.rowData(page, value);
				if (texts.u16(data) == 0xffff) {
					page = texts.u16(data + 2);
					wanted = kList;
					break;
				}
				row = value;
				shown = texts.u16(data);
				screen.draw(16, 0x196, 0x1c4);
				screen.draw(2, 0x162, 0x1c4);
				screen.draw(9, 0x0a, 0x1c4);
				if (!_hintsOn)
					screen.draw(10, 0xc8, 0x1c4);
				hasNext = false;
				hasPrevious = hasMain = true;
				wanted = kText;
				break;
			}
			}
		}
	}
	screen.stop();
	return hinted;
}

} // End of namespace TexMurphy
