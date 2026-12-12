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

#ifndef TEXMURPHY_GAME_H
#define TEXMURPHY_GAME_H

#include "audio/mixer.h"

#include "common/array.h"
#include "common/keyboard.h"
#include "common/ptr.h"
#include "common/rect.h"
#include "common/str.h"
#include "common/util.h"

#include "texmurphy/music.h"
#include "texmurphy/room.h"

namespace Common {
class SeekableReadStream;
class WriteStream;
}

namespace TexMurphy {

class ExeData;
class Interface;
class Screen;
class TexMurphyEngine;

/** What the original keeps for a player in a file in PLAYERS. */
struct Player {
	Common::String name;
	Common::String file;     ///< The name of the original's file, 8 characters; its games have it too.
	bool finished = false;   ///< [0x8e79e]
	bool introSeen = false;  ///< [0x8e79f]
};

enum {
	kOriginalHeaderSize = 0x100
};

/** What the LOAD and SAVE screens show. */
struct SavedGame {
	int slot = -1;
	Common::String player, file, location, comment;
	uint day = 1, year = 0, month = 0, monthDay = 0, hour = 0, minute = 0;

	/** Not the case for automatic saves and those of older versions. */
	bool hasNumber() const { return file.size() == 12 && Common::isDigit(file[9]); }
};

/**
 * The variables of a game. The original saves the memory 0xb77a4-0xb7f90 as it
 * is; here it is the same block with the original addresses.
 */
class GameState {
public:
	enum {
		kBase = 0xb77a4,
		kEnd = 0xb7f90,

		kRoom = 0xb77ee,          ///< u16
		kCharacter = 0xb77f4,     ///< u16
		kTimerPeriods = 0xb77fe,  ///< u16[32]
		kTimers = 0xb783e,        ///< u16[32]
		kTimerActive = 0xb787e,   ///< u8[32]
		kFlags = 0xb789e,         ///< u8[256]: opcodes 8C and 8D
		kMapButton = 0xb7902,
		kTopicsButton = 0xb799b,
		kFinished = 0xb7986,
		kStartPosition = 0xb7997,
		kInRoom = 0xb799a,
		kItems = 0xb799e,         ///< u8[]: opcodes 90 and 91, states of the inventory
		kScoreBits = 0xb7a2c,
		kStartLabel = 0xb7b6d,    ///< u16
		kTopicList = 0xb7b85,
		kInventoryList = 0xb7bbc,
		kB7c52 = 0xb7c52,         ///< u8[]: opcode CA
		kTopics = 0xb7ca8,        ///< u8[]: opcodes 9D and AE
		kDaysShown = 0xb7cdc,     ///< u8[]
		kInCharacter = 0xb7d40,
		kInitialData = 0xb7d41,
		kB7f3f = 0xb7f3f,         ///< u8[]: opcodes A0 and C2
		kPoints = 0xb7f8e,        ///< u16

		kTimerCount = 32,
		kTimerWait = 3,
		kTimerKeys = 9,
		kTimerText = 25
	};

	GameState() { clear(); }
	void clear() { memset(_data, 0, sizeof(_data)); }

	byte &u8(uint32 address);
	uint16 u16(uint32 address);
	void setU16(uint32 address, uint16 value);
	void setTimer(uint timer, uint16 ticks);
	byte *data() { return _data; }
	const byte *data() const { return _data; }

private:
	byte _data[kEnd - kBase];
};

struct Element {
	uint16 file = 0xffff;
	uint16 element = 0;
};

/** A character scene or a room: a record in DMAP.LZ or MAP.LZ. */
struct SceneRecord {
	uint16 day = 0xffff;
	Element script;
	Common::Array<Element> movies, speech, pictures, sounds;

	// Characters only.
	Element palette, resource;
	uint16 paletteStart = 0, paletteEnd = 0;

	// Rooms only.
	Element animation, vr;
	Common::Array<byte> items, itemIds;
	Common::Array<uint32> objects;
	uint32 positions = 0; ///< In MAP.LZ: the start positions, 10 bytes each, indexed by the start position byte.
};

/** A place for wrapped text on the screen (0x9da09). */
struct TextArea {
	int x, y, width, height;
	int textX, textY;
	uint textWidth, lineCount, lineHeight;

	TextArea(const ExeData &exe, uint32 address);
};

/** Game logic of Under a Killing Moon (TEX197.EXE). */
class UAKMGame {
	friend class ConfigDialog;

public:
	UAKMGame(TexMurphyEngine *engine, const ExeData &exe, Screen &screen, Interface &interface);
	~UAKMGame();
	void loadSettings();
	void saveSettings();
	/** Use the settings of the CONFIG screen. */
	void applySettings();
	/** The option of the CONFIG screen for the movies that fill the screen. */
	bool playsLowRes() const { return _letterbox && _fullscreen; }
	/** In percent. */
	uint digitalVolume() const { return _digitalOn ? _digitalVolume : 0; }
	void updateMusicVolume() { _music.setGameVolume(_midiOn ? _midiVolume : 0); }

	bool load();

	/** NEW GAME after the player dialog (0x2cc50). */
	void newGame(Player *player);
	/** The main loop (0x19583). */
	void run();
	/** Called for each 1/60 s. */
	void tick();
	/** Called before a picture of a movie is shown (0x1547a). */
	void onMovieFrame(int frame);
	void showPause(bool plain);
	/** The bar of the icons without its frame, as a pause leaves it. */
	void clearBar();
	Common::Rect barArea() const;
	void toggleMovieText();
	void onMoviePalette();

	Common::String describe();
	bool canSave() const { return _waiting && !_fullscreen && !_walking; }
	void save(Common::WriteStream &stream);
	/** Keeps the game; it is loaded when the main loop or a conversation sees it. */
	void load(Common::SeekableReadStream &stream);
	/** Load a saved game of the original. */
	void loadOriginal(const Common::String &player, const Common::Array<byte> &data);
	/** Start with a saved game in place of NEW GAME. */
	void startSaved(Player *player);
	Player *player() { return _player; }
	void setPlayer(Player *player) { _player = player; }
	/** The part of a saved game that describes it. Returns false for an unknown version. */
	bool readHeader(Common::SeekableReadStream &stream, SavedGame &game) const;
	/** Day and place of the running game. */
	void describe(SavedGame &game) const { describe(_state.data(), game); }
	/** Give the next save a file name when it has none. */
	void nameSave();
	/** File name and comment of the next save. */
	void setSaveName(const Common::String &file, const Common::String &comment);
	// For tests.
	bool isLoading() const { return !_savedGame.empty(); }
	void stop() { _gameOver = true; }
	/** Show the credits or the introduction (0x2c8fb, 0x2ca23). */
	void playList(bool credits);
	void showPanelHelp();
	/** The choices are out of use while the auxiliary panel is open. */
	void dimChoices();

	void animateButtons();
	void requestScene(bool character, uint index, uint position);
	void requestSpecial(byte index, uint16 a, uint16 b) { _requestedScene = 0x200 | index; _requestedPosition = a; _requestedParameter = b; }
	void giveItem(byte item) { setListItem(GameState::kInventoryList, GameState::kItems, item, 1); }
	/** A command of a test, run when the game waits for the player. */
	void requestTest(const Common::Array<Common::String> &args) { _testRequest = args; }
	bool hasTestRequest() const { return !_testRequest.empty() || _testBusy; }
	/** From here on puzzles end at once with a result, or not for a result of -1. */
	void setTestPuzzle(int result) { _testPuzzle = result; }
	GameState &state() { return _state; }
	/** What a player sees, for the control file: changes nothing. */
	Common::String playerView();
	Common::String scrapsView();
	/** The objects of the room under the pointer, from a grid of points: changes nothing. */
	Common::String scanLabels(int step);
	/** The walls of the room and where its objects are: changes nothing. */
	Common::String roomMap();
	Room *currentRoom() { return _room.get(); }

private:
	struct Caption {
		uint16 frame;
		byte style;
		byte colors[2] = { 0, 0 };
		Common::String text;
	};
	struct Label {
		uint16 id, offset;
	};

	// script.cpp
	void loadScript(const Element &element);
	bool jumpTo(uint16 label);
	void runScript();
	void executeOpcode(byte opcode);
	byte fetchByte();
	uint16 fetchWord();
	Common::String fetchString();
	void jumpIf(bool condition);
	void endScript();
	void NORETURN_PRE unimplemented(const char *what) NORETURN_POST;
	Room &room();
	void addCaption(byte style);
	void clearCaptions();
	void playScriptMovie(bool bic);
	void enterFullscreen();
	void leaveFullscreen();
	void waitTimer(uint16 ticks);
	void waitSpeech();
	void showPicture(byte index);
	void narration(const Element &element);
	void specialFunction(byte index, uint16 a, uint16 b);
	void setListItem(uint32 list, uint32 states, byte id, byte state);

	// autoplay.cpp
	void runTestRequest();
	Common::String testStatus();
	uint16 labelActions(uint16 label);

	// game.cpp
	bool loadMap(const char *name, Common::Array<byte> &data);
	void readRecord(uint32 &pos, const Common::Array<byte> &data, bool isRoom, SceneRecord &record) const;
	Common::SeekableReadStream *openElement(const Element &element);
	void resetState();
	void enterCharacter(uint index);
	void enterRoom(uint index, uint position);
	void showRoomPreview(uint position);
	Common::Rect roomWindow(uint size, bool lowResolution = false) const;
	void leaveScene();
	void runIntro(uint32 list);
	void roomFrame();
	void drawRoom();
	void drawInterface(bool withText = true);
	void chooseWindow();
	void setRoomWindow(uint size);
	void setWalkWindow(uint size);
	void setDetail(uint detail);
	void setRoomDetail();
	void leaveInterface();
	void drawRoomText();
	void updatePointer();
	void clickRoom();
	void setObjectCursor(byte cursor);
	void refuse();
	void walkRoom();
	void playMovie(const Element &element, bool bic, int x, int y, uint ticks, uint firstColor);
	void playMovieStream(Common::SeekableReadStream *stream, bool bic, int x, int y, uint ticks, uint firstColor);
	void prepareScreen();
	void checkLoad();

	// panel.cpp
	enum PanelMode {
		kPanelNone,
		kPanelExamine,
		kPanelCombine,
		kPanelScraps,
		kPanelNews
	};
	enum {
		kChoiceCount = 3
	};
	uint32 buttonMask();
	void updateButtons();
	void setButtons(uint32 mask);
	/** Draw what changed on the main screen. Returns true when it was shown. */
	bool frame();
	void drawList();
	void updateHover();
	void drawHover(byte color);
	void drawItemPicture();
	void drawChoices();
	void drawCombine();
	void showInventory();
	void selectItem(byte item);
	void clickList(const Common::Point &pos);
	bool clickInterface(const Common::Point &pos);
	bool pressKey(Common::KeyCode key);
	void pressButton(byte button);
	void moveToButton(uint direction);
	bool placeOn(byte place) const;
	void putBackItem();
	void waitButtons(byte button, byte other);
	void waitAnimated(uint ticks);
	void animatePress(byte button);
	void animatePending();
	void animateScroll(byte button, byte other);
	void redrawNow();
	void closeArea(Common::Rect area);
	void makeChoice(byte choice);
	void offerItem();
	void askTopic();
	void choices();
	void openPanel(PanelMode mode);
	void closePanel();
	void clearWindow();
	void copyWindow(byte *data, bool toScreen);
	void addPoints(uint32 table, byte id);
	void addExaminePoints(byte item);
	void scoreBit(uint16 bit);
	void markHints(uint16 bit);
	void examine();
	void combine();
	void clickCombine(const Common::Point &pos);
	void combineItems(byte first, byte second);
	void goTo(byte room, byte character);
	void travel(bool canExit);
	Common::Array<Common::Array<byte> > travelParts(uint index);
	void setTravelColors(const Common::Array<byte> &colors);
	void drawTravelInfo(int location, int sublocation, bool withPicture);
	void drawTravelMarker(int location, int sublocation, bool on);

	// special.cpp
	/** A part of the screen to click, with its key; the edges belong to it. */
	struct Spot {
		byte key = 0;
		bool off = false;
		bool rightButton = false;
		int left = 0, top = 0, right = -1, bottom = -1;
		uint32 value = 0;
	};
	struct LinkPage;
	Common::Array<byte> specialPart(uint index, uint file = 91);
	void drawSpecialSprite(uint index, int x, int y);
	void startSpecial(uint palette, uint picture, int y = 0, bool cursorColors = true);
	/** A cursor of a device, in place of the ones of the interface. */
	void setSpecialCursor(const Common::Array<byte> &sprite, int x, int y);
	Common::Array<Common::Array<byte> > specialParts(uint index, uint file = 91);

	void endSpecial();
	Common::Array<Spot> readSpots(const byte *data, uint size) const;
	/** The spot for a key, or at a position when the key is 0; or -1. */
	int spotAt(const Common::Array<Spot> &spots, const Common::Point &pos, byte key) const;
	void keepMouse(int left, int right, int top, int bottom);
	void shellGame(uint16 flag, uint ball);
	struct Keypad;
	struct Scraps;
	struct Cryptogram;
	void loadDeviceColors(uint palette, uint file);
	uint scrapMode() const;
	void openScraps();
	void clickScraps(const Common::Point &pos);
	void openNews();
	void showNews();
	void drawNews(const Common::Array<byte> &sprite, const Common::Rect &window);
	void pollNews();
	void resumeNews();
	void startCryptogram();
	void cryptogram();
	static byte scanCode(Common::KeyCode key);
	struct Help;
	struct HelpTexts;
	void showHelp(bool hint);
	void hints(bool fromHelp);
	void drawHintPoints(Help &screen);
	bool hintPage(Help &screen, uint topic, bool fromHelp, const Common::Array<Spot> &spots, const byte *places, uint &current);
	/** Returns whether the hints were opened inside. */
	bool help();
	struct Stasis;
	void stasisMachine(uint16 flag);
	struct PasswordScreen;
	void drawSpecialImage(const Common::Array<byte> &part, const Common::Rect &rect);
	void drawClippedSprite(const Common::Array<byte> &sprite, int x, int y, const Common::Rect &clip);
	bool moveSpot(const byte *places, uint32 value, uint &current);
	void placeMouse(const byte *places, uint current);
	/** Wait for a tick, and get the spot that the player clicked or chose with a key; or -1. */
	int pollSpot(const Common::Array<Spot> &spots, const Common::Rect &limits);
	void specialWait(uint ticks, const char *name);
	void playDeltaMovie(uint file, uint index, int x, int y, uint ticks);
	void passwordScreen(uint16 flag, bool again);
	void pressButtons(uint16 flag);
	void duboisComputer();
	void threePages();
	void keypad(uint16 flag, uint code);
	void crimeLink(uint16 flag);
	byte linkPage(uint part, int number, int x, int y, int start, const int *limits);
	void linkGroup(const LinkPage &page, uint group);
	void linkFrame(const LinkPage &page, int id, byte color);
	void linkRecolor(const Common::Rect &rect, byte from, byte to);
	bool linkSolved();
	void linkCount(LinkPage &page);

	const TextArea &textArea() const;
	/** 0x38a3e and 0x388fb */
	void showText(const Common::String &text, byte style);
	void drawText();
	void drawTextLine(const Common::String &line, const TextArea &area, int y, const byte *colors);
	void clearText();
	byte captionStyle(byte style);
	Common::Array<Common::String> wrapText(const Common::String &text, uint width, int spacing = 0) const;

	void loadSounds(const SceneRecord &record);
	void playSound(uint slot, bool loop = false);
	void playSpecialSound(const Common::Array<byte> &data);
	void setSoundVolume(uint slot, int percent);
	void stopSound(uint slot);
	void stopAllSounds();
	bool isSoundPlaying();

	TexMurphyEngine *_engine;
	const ExeData &_exe;
	Screen &_screen;
	Interface &_interface;
	GameState _state;
	void describe(const byte *state, SavedGame &game) const;

	Player *_player;
	Common::String _saveFile, _saveComment;
	SceneRecord _scene;
	Common::Array<byte> _characterMap, _roomMap;
	Common::ScopedPtr<Room> _room;
	Music _music;
	bool _redraw;

	// Script interpreter.
	Common::Array<byte> _script;
	Element _scriptElement;
	Common::Array<Label> _labels;
	uint _labelIndex;                       ///< 0xb7328: the search for a label starts here.
	uint32 _position, _opcodeStart;         ///< 0xb7344
	uint32 _returnPosition;                 ///< 0xb73f6
	uint32 _restartPosition, _restartIndex; ///< 0xb7348, 0xb7326
	bool _scriptEnded;                      ///< 0xb731c
	bool _runScript;                        ///< 0x87479
	bool _skipped;                          ///< 0xb7478
	byte _action;                           ///< 0xb7490
	bool _endCheck;                         ///< 0xb7479
	uint16 _actionBits;                     ///< 0xb747a
	byte _choice;                           ///< 0xb73fa
	uint16 _captionFrame;                   ///< 0xb73f3
	Common::Array<Caption> _captions;
	uint _nextCaption;
	byte _captionColors[2];                 ///< 0x87478, 0x87477
	byte _textColors[2];
	byte _picture;                          ///< 0xb73ee
	int32 _soundX, _soundY;                 ///< 0xc7d3c
	bool _captionsFromSound;                ///< 0x87476
	bool _fullscreen;                       ///< 0xb73ed
	bool _keepInterfaceColors;              ///< 0x874d5
	bool _gameOver;

	// Text.
	const TextArea *_specialArea = nullptr;
	TextArea _fullscreenArea, _characterArea, _roomArea;
	Common::Array<Common::String> _text;
	byte _textStyle, _textRequest;
	bool _textOn;                             ///< 0x86ff0
	bool _textCleared = false;                ///< The frame of the text box is black too, as 0x1c2e9 leaves it.
	bool _listCleared = false, _barCleared = false;
	bool _iconsStale = false;
	byte _hoverItem = 0xff;
	byte _hoverRow = 0;
	uint32 _hoverList = 0;
	bool _textForced;                         ///< 0x9d9dc
	byte _styleColors[5];                     ///< 0x9d9f5, the colors of the last caption
	uint _textTop;

	enum {
		kSoundSlots = 64,
		kSpeechSlot = 0
	};
	struct Sound {
		Common::Array<byte> data;
		Audio::SoundHandle handle;
	};
	Sound _sounds[kSoundSlots];
	Audio::SoundHandle _specialSound;

	// The interactive mode of rooms.
	enum {
		kLabelCount = 256,
		kNoLabel = 0xffff
	};
	struct ObjectCursor {
		byte cursor = 0, bits = 0;
	};
	ObjectCursor _objectCursors[kLabelCount]; ///< 0xb7494
	uint16 _label;                            ///< 0xb7571
	byte _receivedItem;                       ///< 0xb748c
	byte _selectedItem;                       ///< 0x988a7
	byte _place = 7; ///< 0x89d74: the button for the arrow keys.
	byte _pendingPress = 255; ///< The button that moves when its panel is open.
	bool _useItem;                            ///< Flag 8 of 0x88f96
	bool _walking;
	uint _walkCount;                          ///< 0x89747
	uint _walkWindow;                         ///< 0x86ff1 and 0x8994c
	uint _window = 3;                         ///< 0x8994c without walking
	bool _autoWindow = true;                  ///< 0x86ff7
	bool _walkInterface;                      ///< Flag 1 of 0x88c07
	uint _detail;                             ///< 0x86ff6
	Common::Rect _roomRect;                   ///< 0x8994e
	int _roomLines = 480;                     ///< Of the screen that the window is on.
	uint _speed;                              ///< 0x86ff3
	bool _swapLook;                           ///< 0x86ff5
	bool _hintsOn = true;                     ///< 0x86ff2
	uint _mouseSpeed = 1;                     ///< 0x86ff4
	bool _letterbox = false;                  ///< 0x9e8e4
	bool _digitalOn = true, _midiOn = true;   ///< 0x8701e and 0x87020
	int _digitalVolume = 100, _midiVolume = 100; ///< 0x96473 and 0x96537

	// The panel, the lists and the choices.
	PanelMode _panelMode;                     ///< 0x88bfd
	Common::Array<byte> _panelWindow, _examine;
	uint32 _list;                             ///< 0x98ac9
	bool _askTopics;                          ///< 0xb748d
	uint32 _buttonMask;
	int _shownPoints = 0;
	byte _previewPlan = 0;                  ///< 0xbf2d3
	bool _roomHidden = false;               ///< The window is black until the first frame of the room.
	Element _loadedRoom;                    ///< 0x9e85b
	Common::String _choices[kChoiceCount];
	byte _choiceBits;                         ///< 0x87474
	bool _choiceMade;                         ///< 0x88bf0
	byte _combineItem;
	bool _hintFree = false;                   ///< 0x8f052: the next hint screen costs nothing.
	byte _deviceItem = 0;                     ///< 0x891b8
	int _newsArticle = 0, _newsArea = 1;      ///< 0x891b9, 0x99e68
	uint _sceneCount;
	bool _waiting;                            ///< The player can save and load.
	int _requestedScene, _requestedPosition, _requestedParameter = 0;
	Common::Array<Common::String> _testRequest;
	bool _testBusy = false;
	int _testPuzzle = -1;
	bool _testTravel = false;
	Common::Array<byte> _savedGame;           ///< To load as soon as a script can stop.
};

} // End of namespace TexMurphy

#endif
