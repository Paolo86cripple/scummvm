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

#ifndef JMP3_JMP3_H
#define JMP3_JMP3_H

#include "audio/mixer.h"
#include "common/fs.h"
#include "common/func.h"
#include "common/array.h"
#include "common/hashmap.h"
#include "common/random.h"
#include "common/rect.h"
#include "common/str.h"
#include "common/str-array.h"
#include "common/serializer.h"
#include "engines/advancedDetector.h"
#include "engines/engine.h"
#include "graphics/surface.h"

#include "jmp3/detection.h"
#include "jmp3/exedata.h"
#include "jmp3/panorama.h"

namespace Video {
class QuickTimeDecoder;
}

namespace Audio {
class AudioStream;
class SeekableAudioStream;
}

namespace Graphics {
class Font;
}

namespace JMP3 {

class Console;

enum {
	kScreenWidth = 640,
	kScreenHeight = 480,
	kFlagCount = 2048,        // int8 flags at 0x4e33a8 in Legacy.exe
	kFlagSelectedItem = 0x2c, // DAT_004e33d4: item in the left bowl (-1: none)
	kFlagDisguise = 0x2d,     // DAT_004e33d5: who Gage looks like (0 = himself)
	kFlagItemBase = 0x34,     // DAT_004e33dc[item]: item carried
	kFlagArthur = 0x2f,       // Arthur lives in the biochip bowl
	kFlagMovieLine = 25,      // the next movie plays its n-th spare voice track
	kFlagMovieVoice = 26      // ... and counts as a voice while it does
};

enum {
	kChVoice = 5,
	kChFx = 6,
	kChannels = 7
};

class JMP3Engine : public Engine {
public:
	JMP3Engine(OSystem *syst, const ADGameDescription *desc);
	~JMP3Engine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;
	bool canSaveGameStateCurrently(Common::U32String *msg = nullptr) override;
	bool canLoadGameStateCurrently(Common::U32String *msg = nullptr) override;
	Common::Error saveGameStream(Common::WriteStream *stream, bool isAutosave = false) override;
	Common::Error loadGameStream(Common::SeekableReadStream *stream) override;

	// The game around the nodes (game.cpp)
	void newGame();
	bool timeJump(int world);
	/**
	 * The time-jump warp (FUN_00415cb0 out, FUN_00415ee0 in, both through
	 * FUN_0040d150 -> FUN_0040d220): the view swings to straight down while
	 * the field of view opens from 90 to 179 degrees and the picture fades
	 * out; warping in runs it backwards. Flat pictures only fade.
	 */
	void warp(bool out, bool fade = true);
	void openTimePanel(bool open);
	bool flatNode() const { return _flat; }

	// Navigation, also used by the console and the test script.
	bool gotoNode(const Common::String &roomCode, int node, float yaw, float pitch);
	void look(float yaw, float pitch);
	/** FUN_0040d130: turn there, at 90 degrees a second or so. Esc ends the turn. */
	void smoothTurn(float pitch, float yaw, float forTicks = 0);
	void turnToWalk(const Walk &w);
	void panArc(const Walk &w, float &from, float &to) const;
	void updateCamera();
	void viewToPano(int x, int y, int &px, int &py);
	bool turbo() const;
	void syncOptions();
	void applyGameSettings() override;
	bool walkForward();
	bool playWalk(const Walk &w);
	/**
	 * FUN_0040ebc0: one movie over consecutive records. At the end of a
	 * record it goes on to the next only while the button is held and nobody
	 * stands in the way. Returns the index of the record it stopped in.
	 */
	int playRun(const Common::Array<Walk> &run, int first, bool loop, bool ambience, bool walk);
	void gotoDest(const Walk &w, int index);
	/** endFrame -1 plays to the end; centred puts it in the middle of the screen, not in the view. */
	/** <at>: top-left screen point; (-1, -1) = the view (or the screen centre when <centred>). */
	bool playMovie(const Common::String &movieName, int startFrame, int endFrame, bool centred = false,
	               Common::Point at = Common::Point(-1, -1), const Walk *pan = nullptr);
	/** Called with the frame number; returns true to end the movie. Cleared when the movie ends. */
	typedef Common::Functor1<int, bool> MovieHook;
	bool playWalkId(int id, int pitch, int yaw);
	bool playWalkRun(int firstId, int lastId, int mode);
	bool playWalkCircle(int firstId, int lastId, int start, bool walk);
	bool playAnimId(int id, int restoreFrame = 0, int restoreTime = 0);
	bool playAnimSound(int turnId, int id);
	int effectiveType(int16 type, bool *blocked = nullptr) const;
	bool walkBlocked(const Walk &w) const;
	void refuseWalk(int16 type);
	bool gotoLocation(int world, int room, int node);
	bool enterNode(const Room &room, int node);
	bool loadNodeImage(int id);

	// Node script (script.cpp)
	int8 &flag(int index);
	bool testFlag(int16 v) const;
	void newGameFlags();
	const NodeScript &nodeScript();
	int hotspotAt(int px, int py, bool clickableOnly);
	bool hotspotScreenCentre(int index, Common::Point &centre);
	bool clickView(Common::Point screen);
	void listHotspots();
	bool explore(uint minNodes = 0, bool shots = false);
	// Test helper (solver.cpp)
	struct SolverState;
	bool solve(const Common::StringArray &a);
	void solverSave(SolverState &s) const;
	void solverRestore(const SolverState &s);
	void solverFlags(Common::Array<int16> &out) const;
	bool solverGoal(const Common::StringArray &a, uint first);
	bool solverPoint(int i, const Common::Rect *in, int item, Common::Point &at);
	bool solverFace(Common::Point pt, Common::Point &screen);
	bool solverMove(int i, Common::Point at, int item);
	void solverSettle();
	void solverDiff();
	void runOnEnter();
	void runActions(uint32 va, int depth = 0);
	bool saveShot(const Common::String &path);

	// Sound (sound.cpp); <time> is in 1/15 s, <ticks> in 1/30 s
	Audio::SeekableAudioStream *openSound(int16 id);
	void startChannel(int ch, int16 id, float vol, float dir, float depth, bool loop = false, int start = 0, int end = 0);
	void startStream(int ch, int16 id, Audio::AudioStream *out, float vol, float dir, float depth);
	void stopChannel(int ch, int ticks = 0);
	void fadeChannel(int ch, float vol, float dir, float depth, int ticks);
	void updateChannels(int ticks);
	void applyChannel(int ch);
	bool voiceBusy() const;
	void playVoice(int16 id);
	void stopVoice(int ticks = 0);
	void playFx(int16 id, int vol = 1000, int dir = 0, int depth = 0, bool onlyIfIdle = false);
	void playFxAndWait(int16 id, int vol = 1000, int dir = 0, int depth = 0);
	void collectAmbient(int slot, int16 id, int16 volume, int16 p3, int16 p4);
	void runEntryBlocks(uint32 stream, int key);
	void runAmbientScript(int key);
	void collectAmbience(int room, int node);
	void applyAmbience(int time);
	void updateAmbience(int percent = 100, int time = 15);
	void updateRandomAmbience();
	void updateAmbientPan();
	void stopAllSound();

	// Arthur (arthur.cpp)
	void updateArthur();
	void updateFace(int ticks);
	void updateEffects(int ticks);
	void clearEffects();
	void viewEffects(const Common::Rect &r);
	float glareGain() const;
	void drawArthur();
	bool arthurPress(Common::Point p);
	void arthurLine(int16 id);
	bool panoInView(int px, int py);

	// Conversations and inventory (convo.cpp)
	void runConversation(int id);

	// Items and the bottom bar (inventory.cpp)
	void addItem(int16 item);
	void removeItem(int16 item);
	void replaceItem(int16 from, int16 to);
	bool takeItem(int16 item);
	bool useItem(Common::Point screen, int16 item);
	int16 selectedItem() const;
	void selectItem(int16 item);
	void runBlock(int world, int room, int id, int depth = 0);
	void openDrawer(bool open) { _drawerOpen = open; _dirty = true; }
	void openDisguises(bool open) { _disguiseOpen = open; _dirty = true; }
	/** Pick the disguise in picker slot <slot>; false if the slot is empty. */
	bool pickDisguise(int slot);
	Common::Array<int16> disguiseSlots() const;
	void markDirty() { _dirty = true; }
	void queueChoices(const Common::Array<int> &picks) { _convChoices = picks; }
	void requestTalk(int id) { _talkRequest = id; }

	const ExeData &exeData() const { return _exe; }
	const Common::String &roomCode() const { return _roomCode; }
	int node() const { return _node; }
	float yaw() const { return _yaw; }
	float pitch() const { return _pitch; }
	const Room *currentRoom() const { return _exe.findRoom(_worldId, _roomId); }

private:
	struct Location {
		int16 world = 0, room = 0, node = 0, disguise = 0;
		float pitch = 0, yaw = 0;
	};
	void resetLocations();
	Location *locationOf(int world);
	void storeLocation(int room, int node);
	void tick();
	Common::Point mouseNodePoint();
	void runIdleHotspots();
	void pumpFrame();
	void waitTicks(int ticks);
	void waitButtonUp();
	void waitFlag(int16 f);
	void playCutscene(const Common::String &name, bool centred = false);
	int eraGraphic() const;
	int timePanelHeight() const;
	int timeRowAt(Common::Point p) const;
	void drawTimePanel();
	bool timePanelPress(Common::Point p);
	/** False when a loaded save holds an impossible list size. */
	bool syncGame(Common::Serializer &s);
	void finishLoad();
	bool inputArea(Common::Point p) const;

	Common::Array<Location> _locations;  // DAT_004e3318, from the table at 0x44c4a0
	bool _flat = false;                  // op 0x04: a full-screen picture, no bars
	bool _still = false;                 // op 0x03: a 640x280 picture in the view, no panning
	bool _timeOpen = false, _timeHint = false;
	bool _inIdle = false, _buttonDown = false, _movieSkipped = false;
	bool _pendingNewGame = false, _pendingLoad = false, _gameStarted = false;
	int16 _loadWorld = 0, _loadRoom = 0, _loadNode = 0;
	float _loadYaw = 0, _loadPitch = 0;
	uint32 _lastSecond = 0;

	bool loadInterface();
	void setCursor(int index);
	void updateCursor();
	Graphics::Surface *loadGraphBMP(int index);
	Graphics::Surface *graphic(int entry);
	void clearSprites();
	void addSprite(int16 key, int16 cond, bool animated, bool oneShot = false, bool reverse = false);
	/** Op 0x0c: a region of the panorama with the turning dial over it. */
	void addDial(int16 kind, int16 cond, int x, int y, int w, int h);
	/** Ops 0xa5-0xa8: step the piece in flag <f> in one of four directions. */
	void turnDial(int f, int dir);
	/** The three pieces combined, with black for the pattern, 460x460. */
	void composeDial(Common::Array<bool> &out);
	bool dialSolved();
	int32 dialState(int8 value);
	void updateSprites();
	void freeGraphics();
	void drawBars();
	void drawDisguises();
	void morphDisguise(int16 from, int16 to);
	/** Op 0x2b (FUN_00413070): the bowl flashes the current look lit three times. */
	void flashDisguise(int16 captured);
	void fadeBowl(const Graphics::Surface *a, const Graphics::Surface *b);
	int disguiseSlotAt(Common::Point p) const;
	Common::Point disguiseSlotPos(int slot) const;
	void drawDrawer();
	int drawerTop() const;
	int drawerSlotAt(Common::Point p, bool *corner = nullptr) const;
	void setItemCursor(int16 item, bool lit);
	void startDrag();
	void barTick();
	int dropTarget(Common::Point screen, int16 item);
	void analyseItem(int16 item);
	void drawAnalysis();
	void tunnelMap();
	void drawTunnelMap();
	void dragRope(uint32 args);
	const Graphics::Font *uiFont(bool italic = false);
	void freeFonts();
	void outlinedText(const Common::String &text, int x, int y, uint32 color, bool italic = false);
	void popupName(const Common::String &text);
	int handCursor(int type) const;
	void nextHotspot(bool back);
	void playChain();
	void playMovieWithVoice(const Walk &w, int16 sound, int soundFrame = 0);
	void playRide(const Walk &out, const Walk &loop, const Walk &in, int16 sound);
	bool barPress(Common::Point p);
	void barMove(Common::Point p);
	void barRelease(Common::Point p);
	void redraw();
	void present();
	void processEvents();
	void updatePan();
	bool loadScript(const Common::String &path);
	void runScriptStep();
	const Walk *findWalk(int id, int *index = nullptr) const;
	bool yawIn(int from, int to) const;
	bool lookingAt(int pitch, int yaw, int range) const;
	void blankScreen(bool on);

	struct MenuOption {
		uint32 item = 0;
		int indent = 0;
		bool asked = false;
		int row = -1;             // 13 pixel rows from y 80; -1: not shown
		byte special = 0;         // labels of byte 1..4
		uint32 labelVa = 0;
		Common::String label;
	};
	uint32 findConversation(int id) const;
	Common::String convName(uint32 rec) const;
	Common::String exeString(uint32 va) const;
	bool playConvClip(uint32 rec, int16 clipId);
	struct ClipMarkers;
	void convFlash(int color);
	void playConvClipOr(int16 a, int16 b);
	void sayLine(int16 lineId);
	uint32 findTopic(int16 topic) const;
	void buildMenu(int16 topic, int indent, Common::Array<MenuOption> &out);
	void layoutMenu();
	int menuRowAt(Common::Point p) const;
	uint32 menuTarget();
	void drawMenu();
	int chooseFromMenu(Common::Array<MenuOption> &menu);
	bool runMenu();

	const ADGameDescription *_gameDescription;
	Graphics::PixelFormat _format;
	Graphics::Surface _screen;
	Graphics::Surface *_pano = nullptr;
	Graphics::Surface *_panoClean = nullptr; // the panorama without sprites
	struct Sprite {
		Graphics::Surface *strip = nullptr;
		int x = 0, y = 0, w = 0, frames = 1, rate = 0, frame = 0;
		int16 cond = 1;
		uint32 next = 0; // in 1/60 s
		bool shown = false, drawn = false, oneShot = false, reverse = false;
		bool dial = false;
		int32 dialState = -1;
	};
	bool _dialXor = false;
	void drawDial(Sprite &s);
	Common::Array<Sprite> _sprites;
	Graphics::Surface *_topBar = nullptr;
	Graphics::Surface *_bottomBar = nullptr;
	static const int kCursorCount = 28;
	Graphics::Surface *_cursors[kCursorCount] = {};
	int _cursor = -1;
	ExeData _exe;
	NodeArchive _nodes;
	Common::String _nodesCode; // the room it is of
	PanoramaView _view;

	Common::String _roomCode;
	int _worldId = 0, _roomId = 0;
	int _node = 0;
	int8 _flags[kFlagCount];
	NodeScript _nodeScript;
	bool _nodeScriptValid = false;
	bool _panoLoaded = false;
	Common::Point _clickPano;
	uint32 _destList = 0;
	int _destRoom = 0;
	bool _unknownOps[256] = {};
	Common::RandomSource _rnd;
	Common::Array<int16> _biochips;   // DAT_004e32a8, flag 0x61 + id
	Common::HashMap<int, Graphics::Surface *> _graphics; // graph.arc entries by index
	bool _drawerOpen = false, _itemPress = false, _itemDrag = false;
	bool _disguiseOpen = false;
	Common::Point _pendingUse;
	int16 _pendingUseItem = -1;
	bool _hasPendingUse = false;
	Common::Array<int16> _items;      // DAT_004e324c, flag 0x34 + id
	uint32 _convRec = 0, _convTopics = 0;
	Common::String _convName;
	int16 _convTopic = 1, _convDefaultA = 0, _convDefaultB = 0;
	bool _convEnd = false;
	Common::Array<int> _convChoices;
	Common::StringArray _convWords; // test scripts: "say"
	int scriptChoice(const Common::Array<MenuOption> &menu);
	int _talkRequest = 0;
	Common::String _menuShot;
	Common::String _warpShot; // test: "warpshot DIR/PREFIX" saves warp frames
	struct Ambient {
		int16 id = 0;
		int16 volume = 0;
		int16 p3 = 0, p4 = 0;
		bool instant = false;
	};
	Ambient _ambNext[3], _randAmb;
	int _ambCount = 0;
	int _ambCh[2] = {0, 1};
	int _ambRoom = 0;            // collectAmbience: the room whose script runs
	bool _ambCollecting = false;
	bool _ambHeld = false;       // lowered by a script; entering nodes leaves it alone
	uint32 _randAmbNext = 0;
	int _randAmbSeg = -1;
	struct Channel {
		Audio::SoundHandle handle;
		int16 id = 0;
		float vol = 0, dir = 0, depth = 0;
		float volFrom = 0, volTo = 0, dirFrom = 0, dirTo = 0, depthFrom = 0, depthTo = 0;
		int step = 0, steps = 0;
		bool fading = false, ending = false;
	};
	Channel _ch[kChannels];
	bool _movieVoice = false;    // Arthur speaks in the movie that plays
	uint32 _ticks = 0;           // DAT_004e3224, 30 Hz

	int16 _comment = 0, _hint = 0;   // DAT_004e32d4, DAT_004e32d6
	int16 _arthurLast = 0, _arthurQueued = 0;
	int _arthurMode = 0;             // 0: on request, 1: also once per node by itself, 2: silent
	bool _arthurOnce = false;
	bool _chime = true, _flybys = true, _turboLock = false;
	int _faceTalk = 0, _faceBlink = 0, _faceTalkStep = 0, _faceBlinkStep = 0;
	uint32 _faceTimer = 0, _faceTick = 0;
	bool _faceBusy = false;

	Common::Array<MenuOption> *_menu = nullptr; // the open conversation menu
	bool _menuItems = false, _menuDisguise = false, _menuPicked = false;
	bool _takePair = false, _dragLit = false, _mapOpen = false;
	int _drawerPress = -1, _analysing = -1, _mapScroll = 0;
	int16 _pendingAnalysis = -1, _usedItem = -1;
	Common::Point _pressPos;
	uint32 _pressTime = 0, _itemList = 0;
	Graphics::Surface _analysisFrame;
	Graphics::Font *_uiFonts[2] = {};
	bool _uiFontTried[2] = {};
	bool _barsLost = false;           // a conversation marker filled the screen
	bool _menuClick = false;
	int _menuKey = 0;
	bool _ropeLine = false;
	Common::Point _ropeFrom, _ropeTo; // in the panorama
	Common::Rect _movieClip;          // op 0x6c: the part of the view a movie shows
	int16 _chain[6] = {};             // ops 0x65-0x6a: turn walk, room, node, walk, sound, second sound
	int16 _chainCount = 0;
	bool _chainCounted = false;

	Common::Point _pendingClick;
	bool _hasPendingClick = false;
	float _yaw = 0, _pitch = 0;
	float _fov = 90.0f; // degrees; only the warp changes it
	int _fade = 0;      // 0..100, darkens the view (FUN_004034c0)
	bool _dirty = true;
	float _tiltX = 0, _tiltZ = 0;        // the panorama's, or op 0x02
	int _rockAmount = 0, _rockDir = 0, _rockPeriod = 0; // op 0x0e
	uint32 _rockStart = 0;
	struct Glare {
		int x, y, size;
	};
	Common::Array<Glare> _glares;        // op 0x0d
	int _flash[6] = {};                  // op 0x0f: min, max s; low, high level; shortest, longest ticks
	bool _flashOn = false;
	uint32 _flashNext = 0;
	int _flashLeft = 0, _flashLevel = -1, _flashTicks = 0;
	int _white = 0;                      // 0..100, blends the view to white
	MovieHook *_movieHook = nullptr;
	Common::String _walkMovie;           // the room whose walk.mov plays
	bool _blank = false; // ops 0x90/0x91: black, nothing is drawn
	Common::Point _mouse;
	bool _mouseOnBar = false;
	bool _leftDown = false;
	uint32 _lastLookTime = 0;
	Graphics::Surface _thumbs[3]; // 84x38: what Gage last saw in each time
	void storeThumb();
	void clearThumbs();
	int _keyPanX = 0, _keyPanY = 0;
	bool _skipVideo = false;
	bool _clicked = false; // a button press since a movie cleared it
	bool _fastVideo = false;   // explore: open movies, show nothing
	bool _inWalk = false;
	bool _solving = false, _solveTalk = false, _solveBad = false, _solveTalked = false; // solver.cpp
	Common::Array<int8> _solverLast;
	bool _ignoreBlocking = false; // explore: walk past people who would block Gage

	Common::StringArray _script;
	uint _scriptPos = 0;
	uint32 _scriptWaitUntil = 0;
	bool _scriptMode = false;
	Common::FSNode _shotDir;
	// Test control for walkthrough runs (jmp3_test_player, jmp3_test_follow):
	// player mode allows only input events, waits, screenshots and reads;
	// follow mode keeps reading the script file as it grows.
	bool _testPlayer = false, _testFollow = false, _inScriptStep = false;
	int _testSlot = -1; // the slot Ctrl+S, Ctrl+O and the main menu's Restore use
	Common::String _scriptPath;
	uint32 _scriptBytes = 0;
	void readScriptLines(bool all);
	bool testEvent(const Common::StringArray &a);
	bool testSaveLoad(bool save);
};

} // End of namespace JMP3

#endif
