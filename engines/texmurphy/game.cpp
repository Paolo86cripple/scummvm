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
#include "texmurphy/bic_decoder.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/interface.h"
#include "texmurphy/lzw.h"
#include "texmurphy/ptf_decoder.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

#include "audio/audiostream.h"
#include "audio/decoders/wave.h"

#include "common/config-manager.h"
#include "common/endian.h"
#include "common/file.h"
#include "common/formats/ini-file.h"
#include "common/memstream.h"
#include "common/ptr.h"
#include "common/serializer.h"
#include "common/textconsole.h"

namespace TexMurphy {

enum {
	kNoFile = 0xffff,
	kRoomElementCount = 6,
	kRoomWindows = 0x897ec,   ///< For each size the places in 320x200 and 640x480.
	kInterfaceWindow = 3,     ///< The size with 432x324 in the interface; larger ones are without it.
	kFullWindow = 6,
	kWindowCount = 10,
	kSmallWindows = 10,       ///< The sizes of the interface on an empty screen.
	kDetailLow = 0, kDetailMedium = 1, kDetailHigh = 2,
	kLowLines = 200,
	kLoadingText = 0x9c7d8,
	kLoadingStyle = 2,
	kLoadingCursor = 11,
	kLoadingMouseX = 300,
	kLoadingMouseY = 420,
	kPreviewFile = 0x5a,
	kPreviewPalette = 0x14,
	kPreviewPlans = 0x9e85d,
	kPreviewElement = 6,
	kPreviewTicks = 3,        ///< Loading from a CD drew a part about this often.
	kViewColor = 0x30,
	kViewColorCount = 0xd0,
	kRoomMouseX = 224,
	kRoomMouseY = 168,
	kRoomFrameTicks = 2,
	kRefusalAction = 7,
	kWalkFadeStep = 0x40,
	kFullscreenArea = 0x9da09,
	kRoomArea = 0x9da28,
	kCharacterArea = 0x9da47,
	kTextStyles = 0x9d9dd,
	kInterfacePalette = 0x99f0c,
	kCaptionFirstColor = 12,
	kCaptionColorCount = 4,
	kCaptionColorsStyle = 3,
	kInitialDataFile = 0x5a,
	kInitialDataElement = 0x17,
	kStartTopics = 0x9b1ec,
	kStartRoom = 0x9b1fc,
	kStartTimers = 0x9b207,
	kIntroList = 0x9a0ef,
	kCreditsList = 0x9a0ea,
	kIntroScriptFile = 0x3d,
	kRoomStartLabel = 1000,
	kSceneLabel = 2000,
	kPositionTable = 0x100 ///< In MAP.LZ, after the 64 pointers to the rooms.
};

byte &GameState::u8(uint32 address) {
	if (address < kBase || address >= kEnd)
		error("No game variable at %x", address);
	return _data[address - kBase];
}

uint16 GameState::u16(uint32 address) {
	return u8(address) | u8(address + 1) << 8;
}

void GameState::setU16(uint32 address, uint16 value) {
	u8(address) = value & 0xff;
	u8(address + 1) = value >> 8;
}

void GameState::setTimer(uint timer, uint16 ticks) {
	setU16(kTimers + timer * 2, ticks);
	setU16(kTimerPeriods + timer * 2, ticks);
	u8(kTimerActive + timer)++;
}

TextArea::TextArea(const ExeData &exe, uint32 address) {
	x = exe.u16(address);
	y = exe.u16(address + 2);
	width = exe.u16(address + 4);
	height = exe.u16(address + 6);
	textX = exe.u16(address + 8);
	textY = exe.u16(address + 10);
	textWidth = exe.u16(address + 12);
	lineCount = exe.u16(address + 14);
	lineHeight = exe.u16(address + 20);
}

UAKMGame::UAKMGame(TexMurphyEngine *engine, const ExeData &exe, Screen &screen, Interface &interface) :
		_engine(engine), _exe(exe), _screen(screen), _interface(interface), _player(nullptr), _redraw(false),
		_labelIndex(0), _position(0), _opcodeStart(0), _returnPosition(0), _restartPosition(0), _restartIndex(0),
		_scriptEnded(false), _runScript(false), _skipped(false), _action(0xff), _endCheck(false), _actionBits(0),
		_choice(0), _captionFrame(0), _nextCaption(0), _captionsFromSound(false), _fullscreen(false),
		_keepInterfaceColors(false), _gameOver(false), _styleColors(), _fullscreenArea(exe, kFullscreenArea),
		_characterArea(exe, kCharacterArea), _roomArea(exe, kRoomArea), _textStyle(0), _textRequest(0),
		_label(kNoLabel), _receivedItem(0xff), _selectedItem(0xff), _useItem(false), _walking(false), _walkCount(0), _walkWindow(kInterfaceWindow), _walkInterface(true), _detail(kDetailHigh), _speed(1), _swapLook(true),
		_textOn(true), _textForced(false), _textTop(0), _panelMode(kPanelNone), _list(0), _askTopics(false), _buttonMask(0),
		_choiceBits(0), _choiceMade(false), _picture(0xff), _soundX(0), _soundY(0), _combineItem(0xff), _sceneCount(0), _waiting(false), _requestedScene(-1), _requestedPosition(0) {
	_captionColors[0] = _captionColors[1] = 0;
	_textColors[0] = _textColors[1] = 0;
}

UAKMGame::~UAKMGame() {
	stopAllSounds();
}

bool UAKMGame::load() {
	loadSettings();
	return loadMap("DMAP.LZ", _characterMap) && loadMap("MAP.LZ", _roomMap);
}

bool UAKMGame::loadMap(const char *name, Common::Array<byte> &data) {
	Common::File file;
	if (!file.open(name))
		return false;
	Common::ScopedPtr<Common::SeekableReadStream> stream(unpackBlock(file));
	if (!stream)
		return false;
	data = readAll(*stream);
	return true;
}

namespace {

/** Reads a record of a map; everything is checked against the end of the data. */
class RecordReader {
public:
	RecordReader(const Common::Array<byte> &data, uint32 pos) : _data(data), _pos(pos) {}

	byte u8() {
		if (_pos >= _data.size())
			error("A record in the game map is cut off");
		return _data[_pos++];
	}
	uint16 u16() {
		const byte low = u8();
		return low | u8() << 8;
	}
	uint32 u32() {
		const uint16 low = u16();
		return low | (uint32)u16() << 16;
	}
	Element element() {
		Element e;
		e.file = u16();
		e.element = u16();
		return e;
	}
	void skipWordList() {
		while (u16() != kNoFile) {
		}
	}
	void elementList(Common::Array<Element> &list) {
		for (uint16 file = u16(); file != kNoFile; file = u16()) {
			Element e;
			e.file = file;
			e.element = u16();
			list.push_back(e);
		}
	}
	void byteList(Common::Array<byte> &list) {
		for (byte value = u8(); value != 0xff; value = u8())
			list.push_back(value);
	}

private:
	const Common::Array<byte> &_data;
	uint32 _pos;
};

} // End of anonymous namespace

void UAKMGame::readRecord(uint32 &index, const Common::Array<byte> &data, bool isRoom, SceneRecord &record) const {
	RecordReader pointer(data, index * 4);
	RecordReader reader(data, pointer.u32());
	reader.skipWordList(); // The files it needs on the disk, then those on the CD.
	reader.skipWordList();
	record.day = reader.u16();

	if (!isRoom) { // 0x1438e
		record.palette = reader.element();
		record.paletteStart = reader.u16();
		record.paletteEnd = reader.u16();
		for (byte id = reader.u8(); id != 0xff; id = reader.u8())
			reader.element();
		record.resource = reader.element();
		record.script = reader.element();
		for (uint16 file = reader.u16(); file != kNoFile; file = reader.u16()) {
			Element movie, speech;
			movie.file = file;
			movie.element = reader.u16();
			speech = reader.element();
			record.movies.push_back(movie);
			record.speech.push_back(speech);
		}
		reader.elementList(record.pictures);
		return;
	}

	// 0x31643
	record.animation = reader.element();
	record.script = reader.element();
	reader.elementList(record.sounds);
	reader.elementList(record.speech);
	reader.elementList(record.movies);
	reader.elementList(record.pictures);
	record.vr.file = reader.u16();
	record.vr.element = reader.u16();
	reader.byteList(record.items);
	for (uint32 object = reader.u32(); object != 0xffffffff; object = reader.u32())
		record.objects.push_back(object);
	reader.byteList(record.itemIds);

	RecordReader table(data, kPositionTable + index * 4);
	record.positions = table.u32();
}

Common::SeekableReadStream *UAKMGame::openElement(const Element &element) {
	if (element.file == kNoFile)
		return nullptr;
	APArchive archive;
	if (!archive.open(_exe.fileName(element.file)) || element.element >= archive.size())
		return nullptr;
	Common::ScopedPtr<Common::SeekableReadStream> stream(archive.createStream(element.element));
	if (!stream)
		return nullptr;
	const uint32 size = stream->size();
	byte *data = (byte *)malloc(MAX<uint32>(size, 1));
	stream->read(data, size);
	return new Common::MemoryReadStream(data, size, DisposeAfterUse::YES);
}

void UAKMGame::resetState() {
	// 0x33b5c
	_state.clear();
	_state.u8(GameState::kTopicList + 2) = 0xff;
	_state.u8(GameState::kInventoryList + 2) = 0xff;
	Element initial;
	initial.file = kInitialDataFile;
	initial.element = kInitialDataElement;
	Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(initial));
	if (!stream)
		error("GRAPHICS.AP has no data for a new game");
	for (uint32 i = 0; i < (uint32)stream->size() && GameState::kInitialData + i < GameState::kEnd; i++)
		_state.u8(GameState::kInitialData + i) = stream->readByte();
	startCryptogram();
	_state.u8(0xb7901) = 0xff;
	_state.u8(0xb7f44) = 1;
	for (uint32 entry = kStartTopics; _exe.u8(entry) != 0xff; entry += 2)
		setListItem(GameState::kTopicList, GameState::kTopics, _exe.u8(entry), _exe.u8(entry + 1));
	_state.u8(0xb7999) = 2;
	_state.u8(0xb7998) = 1;
	_state.u8(0xb7c53) = 1;
	_state.setU16(0xb7cda, 1);
	for (uint i = 0; i < GameState::kTimerCount; i++)
		_state.setTimer(i, _exe.u16(kStartTimers + i * 2));
	_state.setU16(GameState::kRoom, _exe.u8(kStartRoom));
	_state.u8(GameState::kStartPosition) = _exe.u8(kStartRoom + 1);
	_action = 0xff;
	_gameOver = false;
	_selectedItem = 0xff;
	_useItem = false;
	_list = 0;
	_askTopics = false;
	_fullscreen = false;
}

void UAKMGame::newGame(Player *player) {
	_player = player;
	leaveScene();
	resetState();
	if (!player->introSeen) {
		player->introSeen = true;
		_engine->savePlayers();
		runIntro(kIntroList);
	}
	_state.setU16(GameState::kStartLabel, 0);
	enterCharacter(0);
}

void UAKMGame::runIntro(uint32 list) {
	// 0x2cdf1
	Element script;
	script.file = _exe.u8(list);
	script.element = _exe.u8(list + 1);
	_scene = SceneRecord();
	for (list += 2; _exe.u8(list) != 0xff; list += 2) {
		Element movie;
		movie.file = _exe.u8(list);
		movie.element = _exe.u8(list + 1);
		_scene.movies.push_back(movie);
	}
	loadScript(script);
	jumpTo(0);
	runScript();
	_engine->clearInput();
	_scriptEnded = false;
}

void UAKMGame::playList(bool credits) {
	// The running scene stays as it is, while the script for the movies runs (0x2cdf1).
	const bool running = _script.size() != 0;
	const GameState state = _state;
	const SceneRecord scene = _scene;
	const Element element = _scriptElement;
	const Common::Array<byte> script = _script;
	const Common::Array<Label> labels = _labels;
	const uint labelIndex = _labelIndex, restartIndex = _restartIndex;
	const uint32 position = _position, opcodeStart = _opcodeStart, returnPosition = _returnPosition, restartPosition = _restartPosition;
	const bool scriptEnded = _scriptEnded, runsScript = _runScript, endCheck = _endCheck, fullscreen = _fullscreen;
	const uint16 actionBits = _actionBits;
	const byte picture = _picture, choice = _choice, action = _action;
	Room *room = _room.release();
	_engine->clearInput();
	clearCaptions();
	clearText();
	_screen.pushPalette();

	// 0x2c92f
	const bool letterbox = _letterbox;
	if (credits)
		_letterbox = false;
	runIntro(credits ? kCreditsList : kIntroList);
	_letterbox = letterbox;

	_screen.fadeOut();
	_screen.popPalette();
	_screen.clear();
	clearCaptions();
	clearText();
	_room.reset(room);
	_state = state;
	_scene = scene;
	_scriptElement = element;
	_script = script;
	_labels = labels;
	_labelIndex = labelIndex;
	_restartIndex = restartIndex;
	_position = position;
	_opcodeStart = opcodeStart;
	_returnPosition = returnPosition;
	_restartPosition = restartPosition;
	_scriptEnded = scriptEnded;
	_runScript = runsScript;
	_endCheck = endCheck;
	_fullscreen = fullscreen;
	_actionBits = actionBits;
	_picture = picture;
	_choice = choice;
	_action = action;
	if (!running || _engine->shouldQuit())
		return;
	_interface.setIcons(_actionBits);
	drawInterface();
	_interface.drawIcons();
	_screen.fadeIn(0, 256, 8, "panel-fade");
	_engine->showMouse(true);
	_redraw = true;
}

void UAKMGame::leaveScene() {
	_testTravel = false;
	closePanel();
	_sceneCount++;
	_picture = 0xff;
	_choiceBits = 0;
	_useItem = false;
	stopAllSounds();
	for (uint i = 0; i < kSoundSlots; i++)
		_sounds[i].data.clear();
	_room.reset();
	clearCaptions();
	_script.clear();
	_labels.clear();
}

void UAKMGame::enterCharacter(uint index) {
	// 0x1453a and 0x1438e
	_textCleared = !_fullscreen && !_screen.isBlack();
	clearText();
	leaveScene();
	debug(1, "Character %u, from room %u start position %u", index, _state.u16(GameState::kRoom), _state.u8(GameState::kStartPosition));
	_state.setU16(GameState::kCharacter, index);
	_state.u8(GameState::kInCharacter) = 1;
	_state.u8(GameState::kInRoom) = 0;
	_interface.setIcons(0);
	_interface.setCursor(Interface::kCursorArrow);
	_engine->showMouse(false);
	_scene = SceneRecord();
	uint32 record = index;
	readRecord(record, _characterMap, false, _scene);
	if (_scene.day != 0xffff && !_state.u8(GameState::kDaysShown + _scene.day))
		error("Character %u: the title card for day %u is not implemented", index, _scene.day);
	if (_scene.palette.file != kNoFile) {
		Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(_scene.palette));
		if (!stream)
			error("Character %u: no palette", index);
		const Common::Array<byte> palette = readAll(*stream);
		for (uint i = _scene.paletteStart * 3; i < MIN<uint>(_scene.paletteEnd * 3, MIN<uint>(palette.size(), 768)); i++)
			_screen.palette()[i] = palette[i];
		_screen.updatePalette(_scene.paletteStart, _scene.paletteEnd - _scene.paletteStart);
	}
	loadScript(_scene.script);
	jumpTo(_state.u16(GameState::kStartLabel));
	_runScript = true;
	_redraw = true;
}

void UAKMGame::enterRoom(uint index, uint position) {
	// 0x318c1 and 0x31643
	if (!_iconsStale)
		_interface.holdIcons(); // The icons stay until the pointer is looked at.
	const bool shown = !_fullscreen && !_screen.isBlack();
	clearText();
	leaveScene();
	if (shown) { // 0x314ce
		const Common::Array<Common::String> lines = wrapText(_exe.string(kLoadingText), _roomArea.textWidth);
		for (uint i = 0; i < lines.size(); i++)
			drawTextLine(lines[i], _roomArea, _roomArea.textY + i * _roomArea.lineHeight, _exe.data(kTextStyles + kLoadingStyle * 8, 5));
		_interface.finishButtons();
		_interface.setCursor(kLoadingCursor);
		_engine->setMousePos(Common::Point(kLoadingMouseX, kLoadingMouseY));
		_engine->showMouse(true);
		_interface.drawIcons();
		_screen.present("room-loading");
	}
	_state.setU16(GameState::kRoom, index);
	_state.u8(GameState::kStartPosition) = position;
	if (_state.u8(GameState::kInCharacter)) { // 0x31595
		_state.u8(GameState::kTopicsButton) = 0;
		_askTopics = false;
	}
	_state.u8(GameState::kInCharacter) = 0;
	_scene = SceneRecord();
	uint32 record = index;
	readRecord(record, _roomMap, true, _scene);
	if (_scene.day != 0xffff && !_state.u8(GameState::kDaysShown + _scene.day))
		error("Room %u: the title card for day %u is not implemented", index, _scene.day);
	loadScript(_scene.script);
	loadSounds(_scene);
	_room.reset(new Room(_scene));
	if (_scene.vr.file != kNoFile) {
		Common::Array<byte> elements[kRoomElementCount];
		for (uint i = 0; i < kRoomElementCount; i++) {
			Element element = _scene.vr;
			element.element += i;
			Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(element));
			if (!stream)
				error("Room %u: no 3D data %u in file %u", index, element.element, element.file);
			elements[i] = readAll(*stream);
		}
		if (shown && (_loadedRoom.file != _scene.vr.file || _loadedRoom.element != _scene.vr.element))
			showRoomPreview(position);
		_loadedRoom = _scene.vr;
		if (!_room->load(elements, _screen.palette()))
			error("Room %u: bad 3D data", index);
		setRoomWindow(_window);
	}
	if (_scene.positions) {
		// The original indexes the room's position list with the start position byte, which the scripts set (flag F9)
		// before they go back to a room: a room has a position for each way into it, often more than four.
		RecordReader reader(_roomMap, _scene.positions + position * 10);
		RoomPosition start;
		start.x = reader.u16();
		start.y = reader.u16();
		start.height = reader.u16();
		start.pitch = reader.u16();
		start.angle = reader.u16();
		debug(1, "Room %u start position %u: %d,%d,%d,%d,%d", index, position, start.x, start.y, start.height, start.pitch, start.angle);
		_room->enter(start);
	}
	for (uint i = 0; i < kLabelCount; i++)
		_objectCursors[i] = ObjectCursor();
	_label = kNoLabel;
	_iconsStale = true;
	_interface.setCursor(Interface::kCursorArrow);
	if (shown) {
		_screen.fillRect(roomWindow(_window));
		clearText();
		drawText();
		_screen.present("room-loaded");
	} else {
		_engine->setMousePos(Common::Point(kRoomMouseX, kRoomMouseY));
	}
	_roomHidden = shown && _scene.vr.file != kNoFile;
	_state.u8(GameState::kInRoom) = 1;
	jumpTo(kRoomStartLabel);
	_runScript = true;
	_redraw = true;
	_engine->clearInput();
}

void UAKMGame::showRoomPreview(uint position) {
	// 0x3a672 and 0x3a792: the first view of the room, put together from parts while the room is loaded.
	Element element = _scene.vr;
	element.element += kPreviewElement + position;
	Common::ScopedPtr<Common::SeekableReadStream> pictureStream(openElement(element));
	if (!pictureStream)
		return;
	const Common::Array<byte> picture = readAll(*pictureStream);
	element.file = kPreviewFile;
	element.element = _exe.u8(kPreviewPlans + _window);
	Common::ScopedPtr<Common::SeekableReadStream> planStream(openElement(element));
	element.element = kPreviewPalette;
	Common::ScopedPtr<Common::SeekableReadStream> paletteStream(openElement(element));
	if (!planStream || !paletteStream)
		return;
	const Common::Array<byte> plan = readAll(*planStream), palette = readAll(*paletteStream);
	if (plan.size() < 8 || palette.size() < 0x300)
		error("Bad data for the preview of a room");
	const int x = READ_LE_UINT16(&plan[0]), y = READ_LE_UINT16(&plan[2]);
	const uint32 entry = 8 + _previewPlan * 8;
	if (++_previewPlan > plan[5])
		_previewPlan = 0;
	if (entry + 8 > plan.size())
		return;
	const uint32 parts = READ_LE_UINT32(&plan[entry]), order = READ_LE_UINT32(&plan[entry + 4]);
	if (parts >= plan.size())
		return;
	const uint count = plan[parts];
	if (parts + 1 + count * 8 > plan.size() || order + count > plan.size())
		return;

	_screen.fadeOut(kViewColor, kViewColorCount);
	const Common::Rect window = roomWindow(_window);
	_screen.fillRect(window);
	memcpy(_screen.palette() + kViewColor * 3, &palette[palette.size() - 0x300 + kViewColor * 3], kViewColorCount * 3);
	_screen.updatePalette(kViewColor, kViewColorCount);
	for (uint i = 0; i < count && !_engine->shouldQuit(); i++) {
		if (plan[order + i] >= count)
			continue;
		const byte *part = &plan[parts + 1 + plan[order + i] * 8];
		const Common::Rect clip(x + READ_LE_UINT16(part), y + READ_LE_UINT16(part + 4),
			x + READ_LE_UINT16(part + 2) + 1, y + READ_LE_UINT16(part + 6) + 1);
		_screen.drawSprite(picture.data(), picture.size(), x, y, &clip);
		_screen.present("room-preview");
		_engine->waitTicks(kPreviewTicks);
	}
	_screen.fadeOut(kViewColor, kViewColorCount);
	_screen.fillRect(window);
}

void UAKMGame::roomFrame() {
	// 0x31a10
	_room->refreshItems();
	jumpTo(kSceneLabel);
	runScript();
}

void UAKMGame::drawRoom() {
	if (!_room || _scene.vr.file == kNoFile)
		return;
	const byte *pixels = _room->render();
	const int width = _room->renderer().width();
	if (_roomLines == kLowLines) {
		// The screen with 320x200 fills the one with 640x480.
		for (int y = _roomRect.top * 480 / kLowLines; y < _roomRect.bottom * 480 / kLowLines; y++) {
			byte *row = (byte *)_screen.surface().getBasePtr(0, y);
			// The first row can map to the line above the window.
			const byte *source = pixels + MAX<int>(0, y * kLowLines / 480 - _roomRect.top) * width;
			for (int x = 0; x < width * 2; x++)
				row[_roomRect.left * 2 + x] = source[x / 2];
		}
		return;
	}
	const int scale = _roomRect.width() / width;
	for (int y = 0; y < _roomRect.height(); y++) {
		byte *row = (byte *)_screen.surface().getBasePtr(_roomRect.left, _roomRect.top + y);
		const byte *source = pixels + y / scale * width;
		for (int x = 0; x < _roomRect.width(); x++)
			row[x] = source[x / scale];
	}
}

void UAKMGame::drawRoomText() {
	// 0x1c988
	if (!_text.empty() || _panelMode != kPanelNone)
		drawText();
	else if (!_state.u8(GameState::kTimerActive + GameState::kTimerText))
		_interface.drawHint(_walking, _state.u8(0xb7998) > 1 || _walkCount > 4);
}

void UAKMGame::drawInterface(bool withText) {
	// The room is drawn again; other pictures in the window stay.
	const bool keep = !_room || _panelMode != kPanelNone;
	Common::Array<byte> window;
	if (keep) {
		window.resize(432 * 326);
		copyWindow(window.data(), false);
	}
	// Movies can be a row higher than the window, which stays until the background is drawn.
	const bool cleared = _screen.takeCleared();
	byte row[432];
	memcpy(row, _screen.surface().getBasePtr(8, 6 + 326), sizeof(row));
	// 0x19c58: the box of the list is cleared only without a list.
	if (cleared)
		_listCleared = _textCleared = _barCleared = false;
	_listCleared = _listCleared || !_list;
	_interface.drawGame(_shownPoints, _listCleared);
	if (_barCleared)
		clearBar();
	_hoverItem = 0xff;
	_textCleared = _textCleared || (_room && _panelMode == kPanelNone);
	if (_textCleared) {
		const TextArea &area = textArea();
		_screen.fillRect(Common::Rect(area.x, area.y, area.x + area.width, area.y + area.height));
	}
	if (!cleared)
		memcpy(_screen.surface().getBasePtr(8, 6 + 326), row, sizeof(row));
	if (keep)
		copyWindow(window.data(), true);
	else if (_roomHidden)
		_screen.fillRect(_roomRect);
	else
		drawRoom();
	if (_panelMode == kPanelCombine)
		drawCombine();
	if (_panelMode != kPanelNone)
		_interface.drawResumeButton(_panelMode == kPanelNews ? kButtonResumeRight : kButtonResume);
	drawList();
	drawItemPicture();
	drawChoices();
	if (_room) {
		_interface.drawDetail(_detail);
		if (withText)
			drawRoomText();
	} else if (withText) {
		drawText();
	}
}

void UAKMGame::prepareScreen() {
	// A movie or speech in the interface is shown with the interface around it.
	if (_fullscreen || !_redraw)
		return;
	_redraw = false;
	drawInterface();
	_screen.present(_room ? "room" : "character");
	if (_screen.isBlack())
		_screen.fadeIn(0, 256, 8, "game-fade");
}

void UAKMGame::animateButtons() {
	// The original moves the buttons in its timer interrupt, so also while a movie or speech plays.
	if (_fullscreen || _screen.isBlack() || !_interface.tick())
		return;
	_interface.drawIcons();
	_screen.present("buttons");
}

void UAKMGame::run() {
	while (!_engine->shouldQuit() && (!_gameOver || _testPuzzle >= 0)) {
		_waiting = false;
		if (_runScript)
			runScript();
		if (_runScript)
			continue;
		_waiting = true;
		checkLoad();
		if (_runScript)
			continue;
		if (!_fullscreen) {
			frame();
			updateHover();
		}
		if (_panelMode != kPanelNone) {
			if (_panelMode == kPanelNews)
				pollNews();
			Common::Point pos;
			if (_engine->takeClick(pos))
				clickInterface(pos);
			else if (_engine->takeRightClick())
				putBackItem();
			else if (_engine->hasKey())
				pressKey(_engine->takeKey());
		} else if (_room && !_fullscreen) {
			const Room *room = _room.get();
			roomFrame();
			if (_runScript || _room.get() != room || !_room)
				continue;
			bool changed = false;
			// Each tick, so that the delays of the animations are exact.
			if (_room->look()) {
				drawRoom();
				changed = true;
			}
			if (changed)
				_screen.present("room-frame");
			updatePointer();
			Common::Point pos;
			if (_engine->takeClick(pos)) {
				if (_roomRect.contains(pos))
					clickRoom();
				else
					clickInterface(pos);
			} else if (_engine->takeRightClick()) {
				// 0x1a888
				if (_useItem)
					_useItem = false;
				else
					setObjectCursor(_interface.nextIcon(_interface.cursor()));
				_label = kNoLabel;
			} else if (_engine->takeMiddleClick()) {
				walkRoom();
			} else if (_engine->hasKey()) {
				static const struct {
					Common::KeyCode key;
					byte cursor;
				} actions[] = {
					{ Common::KEYCODE_l, 4 }, { Common::KEYCODE_g, 6 }, { Common::KEYCODE_m, 5 },
					{ Common::KEYCODE_o, 10 }, { Common::KEYCODE_t, 8 }
				};
				const Common::KeyCode key = _engine->takeKey();
				bool done = key == Common::KEYCODE_SPACE;
				if (done)
					walkRoom();
				for (uint i = 0; i < ARRAYSIZE(actions) && !done; i++) {
					if (actions[i].key != key)
						continue;
					done = true;
					if (_label != kNoLabel && _interface.isIconOn(actions[i].cursor)) {
						_useItem = false;
						_interface.setCursor(actions[i].cursor);
						clickRoom();
					}
				}
				if (!done)
					pressKey(key);
			}
		}
		_engine->waitTicks(1);
	}
}

void UAKMGame::setObjectCursor(byte cursor) {
	// 0x19004
	if (cursor == Interface::kCursorArrow)
		return;
	if (_label != Room::kNoLabel && _label < kLabelCount)
		_objectCursors[_label].cursor = cursor;
	if (_interface.cursor() != cursor)
		_interface.setCursor(cursor);
	_useItem = false;
	_interface.drawIcons();
	_screen.present("room-frame");
}

void UAKMGame::updatePointer() {
	// 0x1c7c7
	const Common::Point mouse = _engine->mousePos();
	if (!_roomRect.contains(mouse)) {
		if (_interface.cursor() != Interface::kCursorArrow)
			_interface.setCursor(Interface::kCursorArrow);
		if (_label != kNoLabel || _iconsStale) {
			_label = kNoLabel;
			_iconsStale = false;
			_interface.setIcons(0);
		}
		return;
	}
	if (_useItem && _interface.cursor() != Interface::kCursorUseItem)
		_interface.setCursor(Interface::kCursorUseItem);
	const uint16 label = _room->labelAt(mouse.x - _roomRect.left, mouse.y - _roomRect.top);
	if (label == _label && !_iconsStale)
		return;
	_iconsStale = false;
	_label = label;
	_actionBits = 0;
	if (label != Room::kNoLabel) {
		_endCheck = true;
		if (jumpTo(label))
			runScript();
		_endCheck = false;
	}
	_interface.setIcons(_actionBits);
	if (_useItem || label >= kLabelCount)
		return;
	ObjectCursor &object = _objectCursors[label];
	if (object.bits != (_actionBits & 0xff)) { // 0x1c937
		object.bits = _actionBits & 0xff;
		object.cursor = object.bits ? _interface.iconCursor(object.cursor) : (byte)Interface::kCursorArrow;
	}
	if (_interface.cursor() != object.cursor) {
		_interface.setCursor(object.cursor);
		_interface.drawIcons();
		_screen.present("room-frame");
	}
}

void UAKMGame::clickRoom() {
	// 0x1bf87
	_action = _interface.cursorAction();
	if (_action == Interface::kNoAction || _label == kNoLabel)
		return;
	if (_action == kRefusalAction)
		_state.u8(0xb7901) = _selectedItem;
	const byte action = _action;
	_receivedItem = 0xff;
	if (jumpTo(_label)) {
		runScript();
	} else if (action == kRefusalAction) {
		refuse();
		endScript();
	}
	if (action != kRefusalAction) {
		setObjectCursor(_interface.nextIcon(_interface.cursor()));
		_label = kNoLabel;
	} else if (_state.u8(GameState::kItems + _selectedItem) != 1) {
		_label = kNoLabel;
	}
	if (!_room)
		return;
	if (action == 1 && _receivedItem != 0xff && _state.u8(GameState::kItems + _receivedItem) == 1)
		_selectedItem = _receivedItem;
}

Common::Rect UAKMGame::roomWindow(uint size, bool lowResolution) const {
	// 0x1c6d2
	const uint32 entry = kRoomWindows + size * 16 + (lowResolution ? 0 : 8);
	const int x = _exe.u16(entry), y = _exe.u16(entry + 2);
	return Common::Rect(x, y, x + _exe.u16(entry + 4), y + _exe.u16(entry + 6));
}

void UAKMGame::chooseWindow() {
	// 0x891ba: the larger ones are only for walking.
	_window = _autoWindow ? kInterfaceWindow : MIN<uint>(_walkWindow, kInterfaceWindow);
}

void UAKMGame::setRoomWindow(uint size) {
	_roomRect = roomWindow(size);
	_roomLines = 480;
	_room->renderer().setWindow(_roomRect.width(), _roomRect.height());
}

void UAKMGame::setDetail(uint detail) {
	// 0x3b07b and 0x3ad6b
	_detail = detail;
	if (detail == kDetailLow && _walkInterface) {
		_walkInterface = false;
		_walkWindow += kSmallWindows;
	}
	setRoomDetail();
	if (_walkInterface)
		_redraw = true;
	else
		_screen.clear();
}

void UAKMGame::setRoomDetail() {
	const bool low = _detail == kDetailLow;
	const int half = _detail == kDetailMedium && _room->world().isMoving() ? 1 : 0;
	_roomRect = roomWindow(_walkWindow, low);
	_roomLines = low ? kLowLines : 480;
	_room->renderer().setWindow(_roomRect.width() >> half, _roomRect.height() >> half, low);
}

void UAKMGame::setWalkWindow(uint size) {
	// 0x3ac63
	if (!_walkInterface && size <= kInterfaceWindow)
		size += kSmallWindows;
	_walkWindow = size;
	setRoomDetail();
	if (!_walkInterface) {
		_screen.clear();
	} else if (size > kInterfaceWindow) {
		leaveInterface();
	} else {
		_redraw = true;
	}
}

void UAKMGame::leaveInterface() {
	_walkInterface = false;
	_screen.fadeOut(0, 256, kWalkFadeStep);
	_screen.clear();
}

// The settings of the installed game, and the ones that the player has changed here.

static const char *const settingPrefix = "uakm_";

static Common::String setting(const Common::INIFile &file, const char *section, const char *key, const char *fallback) {
	const Common::String name = Common::String::format("%s%s_%s", settingPrefix, section, key);
	if (ConfMan.hasKey(name))
		return ConfMan.get(name);
	Common::String value;
	return file.getKey(key, section, value) ? value : Common::String(fallback);
}

static uint settingLevel(const Common::String &value, const char *low, const char *high) {
	return value.equalsIgnoreCase(low) ? 0 : value.equalsIgnoreCase(high) ? 2 : 1;
}

void UAKMGame::loadSettings() {
	// 0x3c436
	Common::INIFile file;
	if (!file.loadFromFile(Common::Path("CONFIG.INI")))
		file.loadFromFile(Common::Path("DEFAULT.INI"));
	_walkWindow = CLIP<int>(atoi(setting(file, "PREF", "WindowSize", "4").c_str()) - 1, 0, kWindowCount - 1);
	_detail = settingLevel(setting(file, "PREF", "Rendering", "High"), "Low", "High");
	_speed = settingLevel(setting(file, "PREF", "WalkingSpeed", "Med"), "Slow", "Fast");
	_mouseSpeed = settingLevel(setting(file, "PREF", "MouseSens", "Med"), "Low", "High");
	_swapLook = !setting(file, "PREF", "TiltCntrl", "Norm").equalsIgnoreCase("Reverse");
	_autoWindow = setting(file, "PREF", "Auto432x324", "On").equalsIgnoreCase("On");
	_textOn = setting(file, "PREF", "Captioning", "On").equalsIgnoreCase("On");
	_hintsOn = setting(file, "PREF", "Hints", "On").equalsIgnoreCase("On");
	_letterbox = setting(file, "VIDEO", "VGALetterBox", "Off").equalsIgnoreCase("On");
	_digitalVolume = CLIP(atoi(setting(file, "DIGI_CONFIG", "Volume", "100").c_str()), 0, 100);
	_midiVolume = CLIP(atoi(setting(file, "MIDI_CONFIG", "Volume", "100").c_str()), 0, 100);
	_digitalOn = setting(file, "DIGI_CONFIG", "Sound", "On").equalsIgnoreCase("On");
	_midiOn = setting(file, "MIDI_CONFIG", "Sound", "On").equalsIgnoreCase("On");
	applySettings();
}

void UAKMGame::saveSettings() {
	// 0x3c54b
	static const char *const levels[] = { "Low", "Med", "High" };
	static const char *const speeds[] = { "Slow", "Med", "Fast" };
	const struct {
		const char *key;
		Common::String value;
	} settings[] = {
		{ "PREF_WindowSize", Common::String::format("%u", (_walkWindow >= kSmallWindows ? _walkWindow - kSmallWindows : _walkWindow) + 1) },
		{ "PREF_Rendering", levels[_detail] },
		{ "PREF_WalkingSpeed", speeds[_speed] },
		{ "PREF_MouseSens", levels[_mouseSpeed] },
		{ "PREF_TiltCntrl", _swapLook ? "Norm" : "Reverse" },
		{ "PREF_Auto432x324", _autoWindow ? "On" : "Off" },
		{ "PREF_Captioning", _textOn ? "On" : "Off" },
		{ "PREF_Hints", _hintsOn ? "On" : "Off" },
		{ "VIDEO_VGALetterBox", _letterbox ? "On" : "Off" },
		{ "DIGI_CONFIG_Volume", Common::String::format("%d", _digitalVolume) },
		{ "MIDI_CONFIG_Volume", Common::String::format("%d", _midiVolume) },
		{ "DIGI_CONFIG_Sound", _digitalOn ? "On" : "Off" },
		{ "MIDI_CONFIG_Sound", _midiOn ? "On" : "Off" }
	};
	for (uint i = 0; i < ARRAYSIZE(settings); i++)
		ConfMan.set(Common::String(settingPrefix) + settings[i].key, settings[i].value);
	ConfMan.flushToDisk();
}

void UAKMGame::applySettings() {
	// 0x2d01d
	chooseWindow();
	_engine->syncSoundSettings();
	_redraw = true;
}

void UAKMGame::walkRoom() {
	// 0x1be1f and 0x3ad42
	const Room *room = _room.get();
	_walkCount = MIN<uint>(_walkCount + 1, 0xff);
	clearText();
	_interface.setIcons(0);
	_interface.finishButtons();
	_interface.setCursor(Interface::kCursorArrow);
	_useItem = false;
	_room->stop();
	_walking = true;
	_waiting = false;
	updateButtons();
	_redraw = true;
	_walkInterface = true;
	if (_detail == kDetailLow)
		leaveInterface();
	setWalkWindow(_walkWindow);
	_engine->showMouse(false);
	_engine->lockMouse(true);
	_engine->clearInput();
	while (!_engine->shouldQuit()) {
		if (_redraw && !_fullscreen && _walkInterface)
			drawInterface();
		_redraw = false;
		VRWorld::Input input;
		bool leave = _engine->takeMiddleClick();
		while (_engine->hasKey()) {
			const Common::KeyCode key = _engine->takeKey();
			switch (key) {
			case Common::KEYCODE_SPACE:
			case Common::KEYCODE_ESCAPE:
				leave = true;
				break;
			case Common::KEYCODE_F2:
				setDetail(kDetailHigh);
				break;
			case Common::KEYCODE_F3:
				setDetail(kDetailMedium);
				break;
			case Common::KEYCODE_F4:
				setDetail(kDetailLow);
				break;
			case Common::KEYCODE_F7:
				_swapLook = true;
				break;
			case Common::KEYCODE_F8:
				_swapLook = false;
				break;
			case Common::KEYCODE_F10:
				_speed = 0;
				break;
			case Common::KEYCODE_F11:
				_speed = 1;
				break;
			case Common::KEYCODE_F12:
				_speed = 2;
				break;
			case Common::KEYCODE_1:
			case Common::KEYCODE_2:
			case Common::KEYCODE_3:
			case Common::KEYCODE_4:
			case Common::KEYCODE_5:
			case Common::KEYCODE_6:
			case Common::KEYCODE_7:
			case Common::KEYCODE_8:
			case Common::KEYCODE_9:
				setWalkWindow(key - Common::KEYCODE_1);
				break;
			case Common::KEYCODE_0:
				setWalkWindow(kWindowCount - 1);
				break;
			default:
				break;
			}
		}
		if (leave)
			break;
		const Common::Point movement = _engine->takeMouseMovement();
		// 0x2a672
		input.dx = _mouseSpeed == 0 ? movement.x >> 1 : _mouseSpeed == 2 ? movement.x * 2 : movement.x;
		input.dy = _mouseSpeed == 0 ? movement.y >> 1 : _mouseSpeed == 2 ? movement.y * 2 : movement.y;
		input.left = _engine->isLeftDown();
		input.right = _engine->isRightDown();
		input.raise = _engine->isKeyDown(Common::KEYCODE_LSHIFT);
		input.lower = _engine->isKeyDown(Common::KEYCODE_LALT) || _engine->isKeyDown(Common::KEYCODE_LCTRL);
		input.resetHeight = _engine->isKeyDown(Common::KEYCODE_e);
		input.lookUp = _engine->isKeyDown(_swapLook ? Common::KEYCODE_DOWN : Common::KEYCODE_UP);
		input.lookDown = _engine->isKeyDown(_swapLook ? Common::KEYCODE_UP : Common::KEYCODE_DOWN);
		input.lookStraight = _engine->isKeyDown(Common::KEYCODE_TAB);
		input.run = _engine->isKeyDown(Common::KEYCODE_t);
		input.walkThrough = _engine->isKeyDown(Common::KEYCODE_k);
		input.speed = _speed;
		static const struct {
			Common::KeyCode key;
			int angle, pitch;
		} glances[] = {
			{ Common::KEYCODE_q, -900, 0 }, { Common::KEYCODE_w, 900, 0 }, { Common::KEYCODE_a, -300, 0 },
			{ Common::KEYCODE_s, 300, 0 }, { Common::KEYCODE_z, 1800, 0 },
			{ Common::KEYCODE_d, 0, 300 }, { Common::KEYCODE_f, 0, -300 }
		};
		for (uint i = 0; i < ARRAYSIZE(glances); i++) {
			if (_engine->isKeyDown(glances[i].key)) {
				input.glance = glances[i].angle;
				input.glancePitch = glances[i].pitch;
				break;
			}
		}
		_room->walk(input, kRoomFrameTicks);
		setRoomDetail();
		drawRoom();
		if (_walkInterface)
			drawRoomText();
		else if (_walkWindow != kFullWindow)
			_interface.drawDetail(_detail, _roomLines);
		_screen.present("walk");
		if (_screen.isBlack())
			_screen.fadeIn(0, 256, kWalkFadeStep, "walk-fade");
		// The scripts and the animations run each tick.
		for (uint i = 0; i < kRoomFrameTicks; i++) {
			if (i)
				_room->animate();
			roomFrame();
			if (_runScript || _room.get() != room || !_room)
				break;
			_engine->waitTicks(1);
		}
		if (_runScript || _room.get() != room || !_room)
			break;
	}
	_engine->lockMouse(false);
	_engine->clearInput();
	_walking = false;
	_redraw = true;
	_label = kNoLabel;
	if (_walkWindow >= kSmallWindows)
		_walkWindow -= kSmallWindows;
	chooseWindow();
	if (!_walkInterface && !_fullscreen) {
		_screen.fadeOut(0, 256, kWalkFadeStep);
		_screen.clear();
		_screen.setNextFadeStep(kWalkFadeStep);
	}
	if (_room.get() != room || !_room)
		return;
	setRoomWindow(_window);
	clearText();
	_engine->setMousePos(Common::Point(kRoomMouseX, kRoomMouseY));
}

void UAKMGame::tick() {
	// 0x2951b: a timer that is on counts down; at zero it starts again and is off.
	if (_room)
		_room->tick();
	for (uint i = 0; i < GameState::kTimerCount; i++) {
		if (!_state.u8(GameState::kTimerActive + i))
			continue;
		const uint32 timer = GameState::kTimers + i * 2;
		const uint16 value = _state.u16(timer) - 1;
		_state.setU16(timer, value);
		if (!value) {
			_state.setU16(timer, _state.u16(GameState::kTimerPeriods + i * 2));
			_state.u8(GameState::kTimerActive + i) = 0;
			if (i == GameState::kTimerText && !_text.empty() && !_engine->isMoviePlaying()) {
				_text.clear();
				_redraw = true;
			}
		}
	}
}

void UAKMGame::playMovie(const Element &element, bool bic, int x, int y, uint ticks, uint firstColor) {
	Common::ScopedPtr<Common::SeekableReadStream> data(openElement(element));
	if (!data) {
		// 0x15e4b: a file that the disc does not have is passed over.
		warning("No movie %u in %s", element.element, element.file == kNoFile ? "-" : _exe.fileName(element.file).toString().c_str());
		return;
	}
	// Some movies in the archives are only the bytes "1", a line end and 0x1a. The PTF player of the original passes over
	// them (0x2e11c); the BIC player ends the program with an error, where this goes on without the movie.
	if (data->size() <= 8) {
		if (bic)
			warning("BIC movie %u in %s is not on the disc", element.element, _exe.fileName(element.file).toString().c_str());
		else
			debug(1, "PTF movie %u in %s is not on the disc", element.element, _exe.fileName(element.file).toString().c_str());
		return;
	}
	playMovieStream(data.release(), bic, x, y, ticks, firstColor);
}

void UAKMGame::playMovieStream(Common::SeekableReadStream *data, bool bic, int x, int y, uint ticks, uint firstColor) {
	Video::VideoDecoder *decoder;
	bool loaded;
	if (!bic) {
		// 0x2e11c: the player returns when the data is no PTF movie.
		byte header[8] = {};
		data->read(header, sizeof(header));
		data->seek(0);
		if (READ_BE_UINT32(header + 4) != MKTAG('.', 'P', 'T', 'F')) {
			debug(1, "No PTF movie");
			delete data;
			return;
		}
	}
	if (bic) {
		BICDecoder *movie = new BICDecoder();
		movie->setFirstColor(firstColor);
		movie->setTicksPerFrame(ticks);
		loaded = movie->loadStream(data);
		decoder = movie;
	} else {
		PTFDecoder *movie = new PTFDecoder();
		movie->setFirstColor(firstColor);
		movie->setTicksPerFrame(ticks);
		loaded = movie->loadStream(data);
		decoder = movie;
	}
	if (!loaded)
		error("Bad %s movie", bic ? "BIC" : "PTF");
	if (_engine->playMovie(decoder, x, y, firstColor, _captionsFromSound ? ticks : 0, this) == kMovieSkipped)
		_skipped = true;
	delete decoder;
}

// Text

const TextArea &UAKMGame::textArea() const {
	// 0x1c124
	if (_specialArea)
		return *_specialArea;
	if (_fullscreen)
		return _fullscreenArea;
	return _room ? _roomArea : _characterArea;
}

Common::Array<Common::String> UAKMGame::wrapText(const Common::String &text, uint width, int spacing) const {
	// 0x14c89: a line ends at a carriage return, or at the last space before the width.
	Common::Array<Common::String> lines;
	uint pos = 0;
	while (true) {
		Common::String line;
		uint lineWidth = 0;
		uint spacePos = 0, spaceLength = 0;
		bool last = false;
		while (true) {
			if (pos >= text.size()) {
				last = true;
				break;
			}
			const char c = text[pos];
			if (c == '\r') {
				pos++;
				break;
			}
			if (c == ' ' && !line.empty()) {
				spacePos = pos;
				spaceLength = line.size();
			}
			lineWidth += _screen.charWidth(c) + spacing;
			if (lineWidth > width) {
				if (spaceLength) {
					line = line.substr(0, spaceLength);
					pos = spacePos + 1;
				}
				break;
			}
			line += c;
			pos++;
		}
		lines.push_back(line);
		if (last)
			return lines;
	}
}

byte UAKMGame::captionStyle(byte style) {
	// 0x155f1: the palette of a movie can keep the colours for captions;
	// otherwise the nearest ones are used.
	const byte *ui = _exe.data(kInterfacePalette + kCaptionFirstColor * 3, kCaptionColorCount * 3);
	if (!_textColors[0] && !_textColors[1] && !memcmp(_screen.palette() + kCaptionFirstColor * 3, ui, kCaptionColorCount * 3))
		return style;
	return kCaptionColorsStyle;
}

void UAKMGame::showText(const Common::String &text, byte style) {
	_text.clear();
	_textRequest = style;
	_textStyle = style;
	_textTop = 0;
	_text = wrapText(text, textArea().textWidth);
	if (_text.size() == 1 && _text[0].empty())
		_text.clear();
	drawText();
}

void UAKMGame::drawText() {
	// 0x388fb
	byte colors[5];
	memcpy(colors, _exe.data(kTextStyles + _textStyle * 8, sizeof(colors)), sizeof(colors));
	if (_textStyle == kCaptionColorsStyle) {
		const byte black = _screen.findColor(0, 0, 0, 0, 0); // Not colour 0.
		colors[0] = colors[1] = colors[4] = black;
		if (_textColors[0] || _textColors[1]) {
			colors[2] = _textColors[0];
			colors[3] = _textColors[1];
		} else if (_textRequest == 1) {
			colors[2] = _screen.findColor(0, 0x33, 0x3f);
			colors[3] = _screen.findColor(0, 0x25, 0x3f);
		} else {
			colors[2] = _screen.findColor(9, 0x3f, 0);
			colors[3] = _screen.findColor(0, 0x30, 0);
		}
		memcpy(_styleColors, colors, sizeof(colors));
	}
	const TextArea &area = textArea();
	const bool shown = _textOn || _textForced || _fullscreen;
	for (uint i = 0; i < area.lineCount; i++) {
		const int y = area.textY + i * area.lineHeight;
		_screen.fillRect(Common::Rect(area.textX, y, area.textX + area.textWidth, y + area.lineHeight));
		if (shown && _textTop + i < _text.size())
			drawTextLine(_text[_textTop + i], area, y, colors);
	}
}

void UAKMGame::drawTextLine(const Common::String &line, const TextArea &area, int y, const byte *colors) {
	// 0x388fb clears the rest of the line after the characters, with the last column of the last one.
	_screen.drawText(line, area.textX, y, colors);
	const int x = area.textX + _screen.textWidth(line), end = area.textX + area.textWidth;
	if (x < end)
		_screen.fillRect(Common::Rect(x, y, end, y + _screen.textHeight()));
}

void UAKMGame::toggleMovieText() {
	// 0x1549c
	if (_fullscreen)
		return;
	_textOn = !_textOn;
	drawText();
	if (!_specialArea)
		updateButtons();
	_screen.present("text");
}

Common::Rect UAKMGame::barArea() const {
	const uint32 record = 0x897ac + 7 * 8;
	return Common::Rect(_exe.u16(record), _exe.u16(record + 2), _exe.u16(record + 4) + 1, _exe.u16(record + 6) + 1);
}

void UAKMGame::clearBar() {
	_screen.fillRect(barArea());
	_interface.drawIcons();
}

void UAKMGame::showPause(bool plain) {
	// 0x151e2
	static const char *const kPauseText = "PAUSE";
	Common::Rect area(0, 0x1a, 640, 0x27);
	byte colors[5] = { 0, 0, 0x0f, 0x0e, 0 };
	const bool panel = !plain && !_fullscreen && !_specialArea;
	int x = 0, y = area.top, width = 640;
	if (panel) {
		area = barArea();
		x = 7;
		y = 0x15a;
		width = 0x1ba;
	} else {
		if (_specialArea) {
			y = 0;
			area.moveTo(0, 0);
		}
		colors[2] = colors[3] = _screen.findColor(0, 0x33, 0x3f);
	}
	_screen.fillRect(area);
	_screen.drawText(kPauseText, x + (width - _screen.textWidth(kPauseText)) / 2, y, colors);
	_screen.present("pause");
	_engine->clearInput();
	while (!_engine->shouldQuit() && !_engine->hasKey())
		_engine->waitTicks(1);
	_screen.fillRect(area);
	if (panel) {
		_barCleared = true;
		clearBar();
	}
	_screen.present("pause");
	_engine->clearInput();
}

void UAKMGame::clearText() {
	_textForced = false;
	_textTop = 0;
	if (_text.empty())
		return;
	_text.clear();
	_redraw = true;
}

void UAKMGame::onMovieFrame(int frame) {
	if (_nextCaption >= _captions.size() || (int)_captions[_nextCaption].frame > frame)
		return;
	const Caption &caption = _captions[_nextCaption++];
	_textColors[0] = caption.colors[0];
	_textColors[1] = caption.colors[1];
	const byte style = captionStyle(caption.style);
	showText(caption.text, style);
	_textRequest = caption.style;
	drawText();
}

void UAKMGame::onMoviePalette() {
	// 0x1547a after a palette change: choose the colours again.
	if (!_nextCaption || _text.empty())
		return;
	_textStyle = captionStyle(_textRequest);
	drawText();
}

// Sound

void UAKMGame::loadSounds(const SceneRecord &record) {
	for (uint i = 0; i < record.sounds.size() && i + 1 < kSoundSlots; i++) {
		Common::ScopedPtr<Common::SeekableReadStream> stream(openElement(record.sounds[i]));
		if (stream)
			_sounds[i + 1].data = readAll(*stream);
		else
			warning("No sound %u/%u", record.sounds[i].file, record.sounds[i].element);
	}
}

void UAKMGame::playSound(uint slot, bool loop) {
	// 0x239d9
	slot &= 0x7f;
	if (slot >= kSoundSlots || _sounds[slot].data.empty())
		return;
	const Common::Array<byte> &data = _sounds[slot].data;
	Common::SeekableReadStream *stream = new Common::MemoryReadStream(data.data(), data.size());
	Audio::SeekableAudioStream *audio = Audio::makeWAVStream(stream, DisposeAfterUse::YES);
	if (!audio) {
		warning("Sound %u is not a WAVE file", slot);
		return;
	}
	_engine->mixer()->stopHandle(_sounds[slot].handle);
	Audio::AudioStream *output = audio;
	if (loop)
		output = Audio::makeLoopingAudioStream(audio, 0);
	_engine->mixer()->playStream(Audio::Mixer::kSFXSoundType, &_sounds[slot].handle, output);
}

void UAKMGame::playSpecialSound(const Common::Array<byte> &data) {
	Audio::Mixer *mixer = _engine->mixer();
	mixer->stopHandle(_specialSound);
	if (data.empty())
		return;
	Audio::SeekableAudioStream *stream = Audio::makeWAVStream(new Common::MemoryReadStream(data.data(), data.size()), DisposeAfterUse::YES);
	if (stream)
		mixer->playStream(Audio::Mixer::kSFXSoundType, &_specialSound, stream);
}

void UAKMGame::setSoundVolume(uint slot, int percent) {
	// 0x23a16
	slot &= 0x7f;
	if (slot < kSoundSlots)
		_engine->mixer()->setChannelVolume(_sounds[slot].handle, percent * Audio::Mixer::kMaxChannelVolume / 100);
}

void UAKMGame::stopSound(uint slot) {
	slot &= 0x7f;
	if (slot < kSoundSlots)
		_engine->mixer()->stopHandle(_sounds[slot].handle);
}

void UAKMGame::stopAllSounds() {
	for (uint i = 0; i < kSoundSlots; i++)
		stopSound(i);
}

bool UAKMGame::isSoundPlaying() {
	for (uint i = 0; i < kSoundSlots; i++) {
		if (_engine->mixer()->isSoundHandleActive(_sounds[i].handle))
			return true;
	}
	return false;
}

Common::String UAKMGame::describe() {
	Common::String position = "none";
	if (_room) {
		const RoomPosition &p = _room->position();
		position = Common::String::format("%d,%d,%d,%d,%d", p.x, p.y, p.height, p.pitch, p.angle);
	}
	return Common::String::format("room %u char %u mode %s position %s points %u text %u label %d icons %x cursor %u", _state.u16(GameState::kRoom),
		_state.u16(GameState::kCharacter), _state.u8(GameState::kInCharacter) ? "character" : (_room ? "room" : "none"),
		position.c_str(), _state.u16(GameState::kPoints), _text.size(), (int16)_label, _actionBits, _interface.cursor());
}

Common::String UAKMGame::roomMap() {
	if (!_room)
		return "map none";
	Common::String text = "map objects";
	for (uint i = 0; i < _room->objectCount(); i++) {
		int32 x = 0, y = 0;
		_room->objectPosition(i, x, y);
		int32 px, py, ph;
		const int polygons = _room->labelPosition(i, px, py, ph);
		text += Common::String::format(" %u@%d,%d/p%d@%d,%d,%d", i, x, y, polygons, px >> 12, py >> 12, ph >> 12);
	}
	return text + "\n" + _room->world().describeWalls();
}

Common::String UAKMGame::scanLabels(int step) {
	// For the control file: what labelAt() gives at the points of a grid of the window.
	if (!_room)
		return "labels none";
	step = CLIP(step, 1, 16);
	struct Found {
		uint count = 0;
		int64 sumX = 0, sumY = 0;
		Common::Rect box;
		Common::Point best;
		int64 bestDistance = -1;
	};
	Common::Array<Found> found(_room->objectCount());
	const int w = _roomRect.width(), h = _roomRect.height();
	for (int pass = 0; pass < 2; pass++) {
		for (int y = step / 2; y < h; y += step) {
			for (int x = step / 2; x < w; x += step) {
				const uint16 label = _room->labelAt(x, y);
				if (label >= found.size())
					continue;
				Found &f = found[label];
				if (!pass) {
					if (!f.count)
						f.box = Common::Rect(x, y, x + 1, y + 1);
					else
						f.box.extend(Common::Rect(x, y, x + 1, y + 1));
					f.count++;
					f.sumX += x;
					f.sumY += y;
				} else {
					const int64 dx = x - f.sumX / f.count, dy = y - f.sumY / f.count;
					if (f.bestDistance < 0 || dx * dx + dy * dy < f.bestDistance) {
						f.bestDistance = dx * dx + dy * dy;
						f.best = Common::Point(x, y);
					}
				}
			}
		}
	}
	Common::String text = "labels";
	for (uint i = 0; i < found.size(); i++) {
		const Found &f = found[i];
		if (!f.count)
			continue;
		text += Common::String::format(" %u@%d,%d/n%u/box%d,%d,%d,%d", i, f.best.x + _roomRect.left, f.best.y + _roomRect.top, f.count,
			f.box.left + _roomRect.left, f.box.top + _roomRect.top, f.box.right + _roomRect.left, f.box.bottom + _roomRect.top);
	}
	return text;
}

// Saved games

enum {
	kSaveVersion = 3,
	kRoomNames = 0x9a96c,
	kCharacterNames = 0x9aa14,
	kDay = 0xb7998,
	kStateSize = GameState::kEnd - GameState::kBase
};

void UAKMGame::setSaveName(const Common::String &file, const Common::String &comment) {
	_saveFile = file;
	_saveComment = comment;
}

void UAKMGame::nameSave() {
	if (!_saveFile.empty())
		return;
	const Common::String last = _engine->lastGameFile();
	if (!last.empty())
		_saveFile = last.substr(0, 9) + Common::String::format("%03u", MIN(atoi(last.c_str() + 9) + 1, 999));
}

void UAKMGame::save(Common::WriteStream &stream) {
	stream.writeByte(kSaveVersion);
	stream.writeByte(_player ? _player->name.size() : 0);
	if (_player)
		stream.writeString(_player->name);
	stream.writeByte(_saveFile.size());
	stream.writeString(_saveFile);
	stream.writeByte(_saveComment.size());
	stream.writeString(_saveComment);
	setSaveName("", "");
	stream.write(_state.data(), kStateSize);
	stream.writeByte(_selectedItem);
	stream.writeByte(_textOn);
	if (_room) {
		Common::Serializer serializer(nullptr, &stream);
		_room->world().synchronize(serializer);
	}
}

void UAKMGame::describe(const byte *state, SavedGame &game) const {
	// 0x21bdb and 0x335f6.
	state -= GameState::kBase;
	const byte day = state[kDay];
	game.day = day && day < 8 ? day : 1;
	if (state[GameState::kInCharacter] == 1) {
		const uint character = READ_LE_UINT16(state + GameState::kCharacter);
		game.location = _exe.string(_exe.pointer(kCharacterNames + (character < 0x40 ? character : 0) * 4));
	} else {
		game.location = _exe.string(_exe.pointer(kRoomNames + READ_LE_UINT16(state + GameState::kRoom) * 4));
	}
}

bool UAKMGame::readHeader(Common::SeekableReadStream &stream, SavedGame &game) const {
	const byte version = stream.readByte();
	if (version < 2 || version > kSaveVersion)
		return false;
	game.player = stream.readPascalString(false);
	if (version > 2) {
		game.file = stream.readPascalString(false);
		game.comment = stream.readPascalString(false);
	}
	Common::Array<byte> state(kStateSize);
	if (stream.read(state.data(), state.size()) != state.size())
		return false;
	describe(state.data(), game);
	return true;
}

void UAKMGame::load(Common::SeekableReadStream &stream) {
	_savedGame = readAll(stream);
}

void UAKMGame::loadOriginal(const Common::String &player, const Common::Array<byte> &data) {
	Common::MemoryWriteStreamDynamic stream(DisposeAfterUse::YES);
	stream.writeByte(2);
	stream.writeByte(player.size());
	stream.writeString(player);
	stream.write(data.data() + kOriginalHeaderSize, kStateSize);
	stream.writeByte(0xff);
	stream.writeByte(_textOn);
	_savedGame = Common::Array<byte>(stream.getData(), stream.size());
}

void UAKMGame::startSaved(Player *player) {
	_player = player;
	leaveScene();
	resetState();
	_runScript = false;
	checkLoad();
}

void UAKMGame::requestScene(bool character, uint index, uint position) {
	_requestedScene = index | (character ? 0x100 : 0);
	_requestedPosition = position;
}

void UAKMGame::checkLoad() {
	if (!_testRequest.empty())
		runTestRequest();
	if (_requestedScene >= 0) {
		const int scene = _requestedScene;
		_requestedScene = -1;
		if (scene & 0x200) {
			specialFunction(scene & 0xff, _requestedPosition, _requestedParameter);
			return;
		}
		if (scene & 0x100)
			enterCharacter(scene & 0xff);
		else
			enterRoom(scene, _requestedPosition);
	}
	if (_savedGame.empty())
		return;
	Common::MemoryReadStream stream(_savedGame.data(), _savedGame.size());
	SavedGame game;
	if (!readHeader(stream, game)) {
		warning("The saved game has another version");
		_savedGame.clear();
		return;
	}
	_engine->setCurrentPlayer(game.player);
	_player = _engine->addPlayer(game.player);
	_player->introSeen = true;
	_engine->setComment(game.comment);
	stream.seek(-kStateSize, SEEK_CUR);
	_screen.fadeOut();
	leaveScene();
	_screen.clear();
	_fullscreen = false;
	_gameOver = false;
	stream.read(_state.data(), GameState::kEnd - GameState::kBase);
	const byte item = stream.readByte();
	stream.readByte(); // The captions, which the original does not save.
	const Common::Array<byte> view(_savedGame.data() + stream.pos(), stream.size() - stream.pos());
	_savedGame.clear();
	_list = 0;
	_askTopics = false;
	if (_state.u8(GameState::kInCharacter)) {
		enterCharacter(_state.u16(GameState::kCharacter));
	} else {
		const byte start = _state.u8(GameState::kStartPosition);
		enterRoom(_state.u16(GameState::kRoom), start);
		runScript();
		if (_room && !view.empty()) {
			Common::MemoryReadStream viewStream(view.data(), view.size());
			Common::Serializer serializer(&viewStream, nullptr);
			_room->world().synchronize(serializer);
		}
	}
	_selectedItem = item < 0xc8 ? item : 0xff;
	_engine->finishLoad();
}

} // End of namespace TexMurphy
