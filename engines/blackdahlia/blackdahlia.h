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

#ifndef BLACKDAHLIA_BLACKDAHLIA_H
#define BLACKDAHLIA_BLACKDAHLIA_H

#include "common/events.h"
#include "common/array.h"
#include "common/fs.h"
#include "common/hashmap.h"
#include "common/hash-str.h"
#include "common/stream.h"
#include "common/util.h"
#include "common/random.h"
#include "common/rect.h"
#include "common/str.h"
#include "common/str-array.h"
#include "engines/advancedDetector.h"
#include "engines/engine.h"
#include "graphics/font.h"
#include "graphics/managed_surface.h"
#include "graphics/surface.h"
#include "audio/mixer.h"

#include "blackdahlia/detection.h"
#include "blackdahlia/script.h"

namespace Video {
class SmackerDecoder;
}

namespace Graphics {
class Font;
}

namespace BlackDahlia {

class Console;

// Screen geometry of the original (bd_win.exe globals 0x49634c..0x496360)
enum {
	kScreenWidth = 640,
	kScreenHeight = 480,
	kViewWidth = 600,
	kViewHeight = 300,
	kViewX = (kScreenWidth - kViewWidth) / 2,   // 20
	kViewY = (kScreenHeight - kViewHeight) / 2  // 90
};

enum ExecResult {
	kExecDone = 0,
	kExecGoto,     // op 21: switch the current scene level to _pendingPc
	kExecReturn,   // op 47: leave the current (gosub) scene
	kExecLoad,     // op 35 / world map: load another script
	kExecRestart,  // do_function 999: back to the title
	kExecKill,     // op 59: end the thread running element _killElem
	kExecQuit
};

/** An event handler / hotspot / menu declared in a scene body. */
struct Element {
	byte op;
	uint16 pc;
	uint16 body;
	uint16 end;
	Common::String name;
	Common::String text;
	Common::Rect rect;   // hotspot rectangle (scene coordinates)
	int cursor;
	int key;             // op 9 hotkey / op 10 key handler
	int item;
	bool enabled;
	Element() : op(0), pc(0), body(0), end(0), cursor(0), key(0), item(-1), enabled(true) {}
};

enum SceneType {
	kSceneCloseup = 0,
	kSceneMovie = 1,
	kSceneGroup = 2,
	kSceneNode = 3,
	kSceneStill = 4
};

struct Scene {
	uint16 pc;
	byte type;
	Common::String name;
	Common::String file;
	Common::String text;
	uint16 body;
	uint16 end;
	Common::Array<Element> elems;
	Scene() : pc(0), type(0), body(0), end(0) {}
};

/** 8-bit image with its palette. */
/** A puzzle library (PUZZLE.PL, "2BIL" format). */
class PlArchive {
public:
	bool load(const Common::FSNode &node);
	bool has(const Common::String &name) const { return _entries.contains(name); }
	Common::SeekableReadStream *open(const Common::String &name) const;
private:
	Common::FSNode _node;
	Common::HashMap<Common::String, Common::Pair<uint32, uint32>, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _entries;
};

// The folding Invitation (inventory item 27): panel poses and the fold
// stack survive closing and reopening the viewer, as in the original.
struct OrigamiFold {
	double axis[3], point[3];
	uint32 mask;        // panels turned over by this fold
	uint32 touch;       // panels the turned-over ones now lie on
	int side;           // +1 / -1: the side of the sheet the flap went to
	int prevLayer[32];
};

struct OrigamiState {
	bool valid = false;
	int tilt = 360, turn = 0;     // view angles, 1440 units per turn
	double pos[32][3];
	double rot[32][9];
	int layer[32];
	int folds = 0;
	OrigamiFold fold[16];
};

/** The bag of runes (bd_win 0x4388b2): kept while the game runs, as the
 *  original keeps it in globals (0x4a3250..0x4a3258, 0x499aec). */
struct RuneState {
	bool valid = false;
	int tilt = 0, spin = 0;     // 1440 units per turn
	int pos[25][3];             // loose pieces: where they lie; placed: where they came from
	int panel[25];              // gem panel the piece sits on, -1 when loose
	int slot[25];               // slot 0..23 (24 = the cap)
};

/** MCG image codec (bd_win 0x467ab0); takes ownership of the stream. */
bool decodeMcg(Common::SeekableReadStream *s, int &w, int &h, Common::Array<byte> &out);

/**
 * The game's own bitmap fonts (INTERFAC\*.FNT, "NF2T"; loader bd_win 0x475870):
 * header [magic][first char][glyph count][transparent][height][ascent]
 * [spacing][?][space width], then per glyph [u32 offset][w][h][x][y] into an
 * MCG strip that holds every glyph's rows back to back.
 */
class FntFont : public Graphics::Font {
public:
	bool load(Common::SeekableReadStream *s);
	int getFontHeight() const override { return _height; }
	int getFontAscent() const override { return _ascent; }
	int getMaxCharWidth() const override { return _maxWidth; }
	int getCharWidth(uint32 chr) const override;
	void drawChar(Graphics::Surface *dst, uint32 chr, int x, int y, uint32 color) const override;
private:
	struct Glyph { uint32 off; byte w, h, x, y; };
	const Glyph *glyph(uint32 chr) const;
	Common::Array<Glyph> _glyphs;
	Common::Array<byte> _pixels;
	int _first = 0x21, _height = 0, _ascent = 0, _spacing = 1, _spaceWidth = 5, _maxWidth = 0;
	byte _transparent = 0xff;
};

struct PalImage {
	Graphics::Surface surf;
	byte pal[768];
	int keyColor;        // -1: opaque
	Common::Point grab;
	PalImage() : keyColor(-1) { memset(pal, 0, sizeof(pal)); }
	~PalImage() { surf.free(); }
	void free() { surf.free(); }
};

/** What is on screen for one scene level (saved across gosubs). */
struct ViewState {
	bool hasPano;
	Common::String panoFile;
	double panX, panY;
	bool hasCloseup;
	Graphics::ManagedSurface closeup;  // full-screen 640x480 backdrop for non-panorama scenes
	Common::Point scroll;               // scrollable still (type 4)
	ViewState() : hasPano(false), panX(0), panY(0), hasCloseup(false) {}
};

class BlackDahliaEngine : public Engine {
public:
	BlackDahliaEngine(OSystem *syst, const ADGameDescription *gameDesc);
	~BlackDahliaEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;
	bool canLoadGameStateCurrently(Common::U32String *msg = nullptr) override;
	bool canSaveGameStateCurrently(Common::U32String *msg = nullptr) override;
	Common::Error loadGameStream(Common::SeekableReadStream *stream) override;
	Common::Error saveGameStream(Common::WriteStream *stream, bool isAutosave = false) override;

	// ---- resources (blackdahlia.cpp)
	void indexFiles(const Common::FSNode &dir, int depth);
	bool mountPuzzleLibrary(const Common::String &path);
	void unmountPuzzleLibraries();
	Common::Array<PlArchive *> _mountedPl;
	Common::SeekableReadStream *openFile(const Common::String &name, bool warnMissing = true);
	bool fileExists(const Common::String &name);
	Common::String resolveMovieName(const Common::String &name);
	void loadGameText();
	Common::String gameText(int idx) const;

	// ---- graphics (graphics.cpp)
	bool loadImage(const Common::String &name, PalImage &img);
	bool loadPanorama(const Common::String &file);
	void freePanorama();
	void updatePanoAnim();
	void blitPal(Graphics::ManagedSurface &dst, const PalImage &img, int x, int y);
	/** Animated cursor made of separate images (centre hotspot); takes ownership. */
	void setCustomCursor(Common::Array<PalImage *> &frames);
	void clearCustomCursor();
	void showCloseup(const Common::String &file, int x, int y, bool clear);
	void drawIntoPanorama(const Common::String &file, int row, int col);
	void renderView();
	void drawCompass();
	// Scene lighting (do_function 102-107): a 32-level shade table and an
	// animated light map that follows the pointer (flashlight / torch).
	Common::Array<byte> _lightTable;
	Common::Array<PalImage *> _lightFrames;
	uint _lightFrame;
	uint32 _lightTime;
	bool loadLightTable(const Common::String &name);
	void clearLightMap();
	bool loadLightMap(const Common::String &pattern, bool smacker);
	// do_function 109/110: a script-chosen image for a cursor slot
	Common::HashMap<int, Common::String> _cursorOverride;
	void renderFrame();
	void drawTextBox(const Common::String &text, const Common::Rect &area, bool box, bool outline = false);
	void updateScreen();
	void setCursor(int num);
	void updateCursor(bool force);
	bool hitTest(const Common::Point &screen, Common::Point &scene);
	void spinPanorama(uint32 dt);
	void startVjoy();
	int vjoyCursor(bool movedX, bool movedY, double mx, double my) const;
	bool _vjoy = false;
	Common::Point _vjoyStart, _vjoyLast;
	uint32 _vjoyTime = 0;
	int _vjoyCursor = -1;
	struct { double x = 0, y = 0; } _stillFrac;
	bool _dragLook = false;   // script var "drag"
	bool _cursorHidden = false; // script var "SHOW" 0
	bool _exitSave = true;      // script var "EXIT_SAVE"
	int _toolbarMask = 0xff;    // script var "toolbar"
	bool _edgeScroll = false; // bd_edge_scroll option
	void panoToScreen(int px, int py, int &sx, int &sy);
	Common::Point sceneOrigin() const;
	void fadeScreen(bool in, int steps);
	int showMenu(const Common::StringArray &choices, const Common::String &title, bool allowCancel, const Common::String &cancelText = "Goodbye.");
	Common::String textEntry(const Common::String &prompt);
	void notebook();
	bool runPuzzle(int num, int arg1, int arg2);
	/** Puzzle run when an unsolved inventory item is selected; true if one ran. */
	bool runInventoryPuzzle(int item);
	Common::String loadNotebook();
	void saveNotebook(const Common::String &text);
	void showMessage(const Common::String &text);
	void showTextWindow(const Common::String &title, const Common::String &body, int width, int maxLines);
	void showHelp();
	bool loadDbTiles();
	void drawDbWindow(const Common::Rect &r);
	PalImage _dbTile[17];
	bool _dbTilesLoaded = false, _dbTilesOk = false;
	int _helpTopic = 0;   // script var "help": game text page for the help window
	int _defaultCursor = 0; // script var "cursor"

	// ---- video & sound (video.cpp)
	bool playMovie(const Common::String &file, const Common::String &subtitles, int x, int y, bool keepLastFrame);
	bool playTsh(Common::SeekableReadStream *stream, const Common::String &subtitles, int x, int y, bool keepLastFrame);
	void playMusic(const Common::String &file);
	void stopMusic();
	void updateMusic();
	void playWav(const Common::String &file, const Common::String &subtitles, bool wait, bool loop = false, const Common::String &key = Common::String());
	void stopSound(const Common::String &name);
	void stopAllSounds();
	void drawSubtitles(const Common::String &text, uint32 elapsed, uint32 total);
	int _subtitleDelay = 1;          // movie frame the transcript starts at ("subtitle" n = 15 * n)
	Common::String _subText;
	Common::Array<Common::String> _subLines;

	// ---- VM (vm.cpp)
	bool loadScript(const Common::String &file);
	void parseScene(uint16 pc, Scene &scene);
	void displayScene();
	ExecResult runScene(uint16 pc, bool gosub);
	ExecResult exec(uint16 pc);
	ExecResult execInstr(const Instr &in, uint16 &pc, bool &stop);
	int argValue(const Arg &arg);
	Common::String argString(const Arg &arg);
	bool evalCond(const Arg &arg);
	bool evalExpr(uint16 pc);
	ExecResult runElement(int idx);
	ExecResult runBgThread(uint16 pc);
	ExecResult runHandler(byte op);
	ExecResult shootingGallery(int n);
	ExecResult finalShowdown();
	ExecResult runePuzzle();
	void clearTray();
	void startTray();
	void drawTray();
	bool trayAt(const Common::Point &p) const;
	void trayReturned();
	void dragTray();
	static const int kTrayX = 96, kTrayY = 204;
	uint16 _trayPc = 0;
	uint _trayPos = 0;
	Common::Array<Graphics::Surface> _trayFrames, _trayMasks;
	Common::Array<Common::Array<byte> > _trayPals;
	bool activeDrivesMovie();
	ExecResult checkDwell();
	// do_function 43: a handler that runs when the pointer rests on a spot
	uint16 _dwellPc = 0;
	Common::Rect _dwellArea;
	Common::String _dwellHandler;
	uint32 _dwellStart = 0;
	uint16 _clickCountPc = 0;
	int _clickCountFlag = 0;
	int _clickCount = 0;
	OrigamiState _origami;
	RuneState _runes;
	// the last decoded movie frame, which a continuing movie builds on
	Graphics::Surface _movieFrame;
	byte _moviePal[768];
	bool _haveMovieFrame = false;
	Common::String _lastMovie; // last movie played without keeping its frame
	int _lastMovieX = 0, _lastMovieY = 0;
	bool showMovieEnd(const Common::String &name, int x, int y);
	void keepMovieFrame(const Graphics::Surface *f, const byte *pal);
	ExecResult runNamedHandler(const Common::String &name);
	void runExclusiveScript(const Common::String &file);
	ExecResult runMenu(int idx);
	bool menuHasChoices(int idx);
	ExecResult doFunction(int num, const Arg &a1, const Arg &a2);
	ExecResult worldMap();
	ExecResult mapScreen(int num, bool inInventory);
	uint16 _activeResume = 0;   // ACTIVE handler paused by op48
	uint32 _activeWake = 0;
	// op42 with its flag set starts a scene's ACTIVE handler as a thread of
	// its own (the fire in l20, the suitcase in t03): it runs alongside the
	// scenes the player moves through, pausing at each op48
	bool _bgThread = false;
	bool _inBg = false;
	uint16 _bgResume = 0;
	uint32 _bgWake = 0;
	Common::String _bgName;
	bool _inActive = false;
	// positional sounds (bd_win 0x413f39 / 0x41405c): a volume curve over the
	// panorama's width, indexed by the angle between the view and the source
	struct SoundPos {
		int vol = 100;
		int row = 0, col = 0;   // vertical / horizontal position in panorama pixels
		bool positional = false;
	};
	Common::HashMap<Common::String, SoundPos, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _soundPos;
	Common::Array<byte> _volTable;
	int _volTableW = 0, _volTableH = 0;
	void buildVolumeTable(int set, int w, int h);
	void updateSoundPositions();
	void setSoundVolume(const Common::String &key, int left, int right);
	// screen-space images outside the view (op27 with negative row/column,
	// e.g. the C10B bullet counter), erased by op45 fills
	Graphics::ManagedSurface _hud;
	Common::Array<byte> _hudMask;
	bool _hudUsed = false;
	void drawHud(const Common::String &file, int x, int y);
	void fillScreenRect(const Common::Rect &r);
	int geogNumber(const Common::String &script);
	int mapForScript(const Common::String &script);
	int _mapNum = 0;                 // DAT_0049636c: world map of the current area
	bool _geogLoaded = false;
	Common::HashMap<Common::String, int, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _geog;
	ExecResult inventory();
	ExecResult inventoryPanelClick();
	Common::Array<int> heldItems() const;
	ExecResult toolbar();
	ExecResult toolbarItem(int item);
	void applyGameSettings() override;
	int toolbarHotkey() const;
	ExecResult useItem(int item);
	void setVar(const Common::String &name, const Instr &in);
	int elementAt(const Common::Point &screen);
	int elementAtIn(const Scene &scene, const Common::Point &screen);
	bool groupPassesToPlace() const;
	bool delay(uint32 ms, bool interruptible);
	void centerView(int col, int row);
	void markPlayed(const Common::String &name);
	bool hasPlayed(const Common::String &name) const;
	int flag(int n) const { return _flags.contains(n) ? _flags[n] : 0; }
	bool hasItem(int item) const { return flag(100 + item) != 0; }
	void resetGame();
	int titleMenu();

	bool shouldStop() { return shouldQuit() || _quit; }
	/** Pumps events. Returns true if something was clicked (or a key pressed). */
	bool pollEvents();

	Common::RandomSource _rnd;
	Console *_console;

private:
	const ADGameDescription *_gameDescription;

public:
	// Files
	Common::HashMap<Common::String, Common::Array<Common::FSNode>, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _files;
	Common::StringArray _gameText;
	Common::String _curPart;

	// Game state
	AexScript *_script;
	Common::String _scriptFile;
	Common::String _prevScript;
	Scene _scene;
	int _sceneDepth;
	Common::HashMap<int, int> _flags;
	Common::HashMap<Common::String, int, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _vars;
	Common::HashMap<Common::String, bool, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _played;
	Common::HashMap<Common::String, Common::String, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _soundFiles;
	Common::HashMap<int, bool> _menuUsed;
	uint16 _pendingPc;
	Common::String _pendingScript;
	int _pendingPuzzle = -1, _pendingPuzzleArg1 = 0, _pendingPuzzleArg2 = 0;
	Common::String _pendingScene;
	Common::String _enteredText;
	int _nextNodeY, _nextNodeX;
	bool _haveNextNode;
	int _page;
	int _brightness;
	int _activeItem;
	int _phoneMode;                     // do_function 4/16/90: telephone dialing
	Common::Array<int> _phoneDigits;
	bool _quit;
	bool _restoring;
	Common::String _musicName;

	// Graphics state
	Graphics::ManagedSurface _screen;
	Graphics::PixelFormat _format;
	ViewState _view;
	PalImage _pano;
	PalImage _still;     // type 4 scenes: flat image larger than the view, scrolled
	bool _hasStill;
	Common::Rect stillRegion() const;
	Video::SmackerDecoder *_panoAnim;
	int _camZ;
	Common::Point _mouse;
	bool _clicked, _rightClicked, _keyPressed;
	int _lastKey;
	int _curCursor;
	PalImage _cursorImg;
	int _cursorFrames, _cursorFrame;
	Common::Array<PalImage *> _customCursor;   // frames of a puzzle's piece cursor (owned)
	uint32 _cursorTime;
	int _hoverElem;
	const Graphics::Font *_font;
	const Graphics::Font *_smallFont;
	FntFont _gameFont, _noteFont;   // SMALL.FNT (all game text), CASUAL.FNT (notebook, save screen)
	const Graphics::Font *_noteFontPtr = nullptr;
	Common::String _statusText;
	bool _inInventory;
	bool _showHotspots;
	// testing aid: commands read from the file named by bd_ctl
	Common::Path _ctlPath;
	int64 _ctlOff = 0;
	uint32 _ctlNext = 0;
	bool _ctlIdle = false;
	bool _ctlText = false;	// a text entry waits for typing
	bool _ctlPlayer = false;	// bd_ctl_player: only player input and state reads
	bool _ctlBusy = false;
	Common::StringArray _ctlPuzzleInfo;	// a puzzle's pieces, for the state report
	Common::EventSource *_ctlSource = nullptr;
	void pollCtlFile();
	void ctlPlayerCommand(const Common::String &line);
	void ctlState();
	int _lastKeyFlags = 0;
	int _lastKeyCode = 0;
	bool _ctlPuzzle = false;
	Common::StringArray _ctlMenu;	// choices of the menu on screen
	Common::Point _ctlClickAt = Common::Point(-1, -1);
	Common::Point _ctlHit = Common::Point(-1, -1);
	struct CtlButton { Common::String name; Common::Rect rect; bool live; };
	Common::Array<CtlButton> _ctlMap;	// world map buttons while the map is up
	Common::Array<CtlButton> _ctlButtons;	// clickable UI entries on screen now
	void pollCtl();
	void ctlCommand(const Common::String &line);
	int _invSelect;
	int _invCurrent;
	bool _invClose;
	Common::String _invGameScene;	// the game scene the inventory was opened in
	// The place the player is at: the innermost scene that is not a group
	// scene. A group scene ("329" in the baggage car) runs over its place;
	// items are used at the place and its use handlers serve the group too.
	Scene _placeScene;
	int _placeHover = -1;			// place hotspot under the pointer in such a group
	int _placeClick = -1;			// place hotspot clicked: the group ends, the place runs it
	uint16 _placeClickPc = 0;
	int _killElem = -1;           // op 59 target
	bool _inInit = false;         // a scene's INIT handler is running
	bool _initFilled = false;     // ... and it filled the whole screen
	Common::Array<int> _elemStack; // elements whose handlers are running
	Common::String _invUseHandler;	// "use_inventory<c>" to run once the inventory closes
	bool itemUsableHere(int item, char &suffix);
	void menuChoices(const Element &m, Common::StringArray *texts, Common::Array<uint16> *bodies);
	bool _invSkipScene;
	// do_function 31: a pocket compass that turns with the panorama
	Common::String _compassScript;	// active while this script runs
	PalImage _compassImg;
	int _compassRefX, _compassRefHeading;	// NEXTNODE x and the heading there	// an inventory puzzle was left unsolved: no examination scene
	int _invScroll;
	PalImage _invBg;
	AexScript *_gameScript;

	// Sound
	Video::SmackerDecoder *_music;
	Common::String _musicFile;
	// script music state (bd_win 0x419177 "MUSIC"): volume in percent of the
	// music setting, a fade armed for the next movie, no restore after it
	int _musicVolume = 100;
	int _musicFadeDelay = 0, _musicFadeTime = 0;
	bool _musicFadeActive = false;
	uint32 _musicFadeNext = 0, _musicFadeStep = 0;
	bool _musicNoRestore = false;
	bool _musicPaused = false;
	bool _playClear = false;	// the movie about to play has PLAY_CLEAR (first flag 0)
	void setMusicVolume(int percent);
	void pauseMusic(bool pause);
	bool playMovieFrom(const Common::String &file, const Common::String &subtitles, int x, int y, bool keepLastFrame);
	Common::HashMap<Common::String, Audio::SoundHandle, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _soundHandles;
	Audio::SoundHandle _voiceHandle;
};

} // End of namespace BlackDahlia

#endif
