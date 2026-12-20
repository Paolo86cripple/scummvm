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

#if defined(ENABLE_EVENTRECORDER) && defined(_MSC_VER)
// A headless CRT assertion must terminate, rather than open a report dialog.
#define FORBIDDEN_SYMBOL_EXCEPTION_abort
#endif
#include "common/debug-channels.h"
#include "common/endian.h"
#include "common/error.h"
#include "common/events.h"
#include "common/memstream.h"
#include "common/keyboard.h"
#include "common/fs.h"
#include "common/file.h"
#include "common/config-manager.h"
#include "common/serializer.h"
#include "common/translation.h"

#include "backends/audiocd/audiocd.h"

#include "engines/util.h"

#ifdef ENABLE_EVENTRECORDER
#include "common/debug.h"
#include "image/png.h"
#include "tinsel/noir/test_crt.h"
#endif

#if defined(USE_TINYGL)
#include "graphics/tinygl/tinygl.h"
#endif

#include "tinsel/actors.h"
#include "tinsel/background.h"
#include "tinsel/bmv.h"
#include "tinsel/config.h"
#include "tinsel/cursor.h"
#include "tinsel/drives.h"
#include "tinsel/dw.h"
#include "tinsel/events.h"
#include "tinsel/faders.h"
#include "tinsel/film.h"
#include "tinsel/font.h"
#include "tinsel/handle.h"
#include "tinsel/heapmem.h"			// MemoryInit
#include "tinsel/dialogs.h"
#include "tinsel/mareels.h"
#include "tinsel/music.h"
#include "tinsel/movers.h"
#include "tinsel/object.h"
#include "tinsel/pid.h"
#include "tinsel/polygons.h"
#include "tinsel/psx_archive.h"
#include "tinsel/psx_japan_font.h"
#include "tinsel/savescn.h"
#include "tinsel/scn.h"
#include "tinsel/sound.h"
#include "tinsel/strres.h"
#include "tinsel/sysvar.h"
#include "tinsel/timers.h"
#include "tinsel/tinsel.h"
#include "tinsel/noir/notebook.h"
#include "tinsel/noir/sysreel.h"
#include "tinsel/noir/spriter.h"

#if defined(ENABLE_EVENTRECORDER) && defined(USE_TINYGL)
#include "graphics/tinygl/zgl.h"
#endif

namespace Tinsel {

#if defined(ENABLE_EVENTRECORDER) && defined(_MSC_VER)
static int noirTestCrtReport(int kind, char *message, int *);
#endif

//----------------- EXTERNAL FUNCTIONS ---------------------

// In CURSOR.CPP
extern void CursorProcess(CORO_PARAM, const void *);

// In INVENTORY.CPP
extern void InventoryProcess(CORO_PARAM, const void *);

// In SCENE.CPP
extern SCNHANDLE GetSceneHandle();

extern void ResetVarsDrives();
extern void ResetVarsEvents();
extern void ResetVarsMove();
extern void ResetVarsPalette();
extern void ResetVarsPCode();
extern void ResetVarsPDisplay();
extern void ResetVarsPlay();
extern void ResetVarsPolygons();
extern void ResetVarsSaveLoad();
extern void ResetVarsSaveScn();
extern void ResetVarsScene();
extern void ResetVarsSched();
extern void ResetVarsStrRes();
extern void ResetVarsSysVar();
extern void FreeAllTokens();
extern void ResetVarsTinlib();

//----------------- FORWARD DECLARATIONS  ---------------------
void SetNewScene(SCNHANDLE scene, int entrance, int transition);

//----------------- GLOBAL GLOBAL DATA --------------------

// These vars are reset upon engine destruction

bool g_bRestart = false;
bool g_bHasRestarted = false;
bool g_loadingFromGMM = false;

static bool g_bCuttingScene = false;

static bool g_bChangingForRestore = false;

// FIXME: CountOut is used by ChangeScene
static int CountOut = 1; // == 1 for immediate start of first scene

#ifdef DEBUG
bool g_bFast;		// set to make it go ludicrously fast
#endif

//----------------- LOCAL GLOBAL DATA --------------------

struct Scene {
	SCNHANDLE scene;	// Memory handle for scene
	int	entry;		// Entrance number
	int	trans;		// Transition - not yet used
};

static Scene g_NextScene = { 0, 0, 0 };
static Scene g_HookScene = { 0, 0, 0 };
static Scene g_DelayedScene = { 0, 0, 0 };

static Common::PROCESS *g_pMouseProcess = nullptr;
static Common::PROCESS *g_pKeyboardProcess = nullptr;

static SCNHANDLE g_hCdChangeScene;

//----------------- LOCAL PROCEDURES --------------------

/**
 * Process to handle keypresses
 */
void KeyboardProcess(CORO_PARAM, const void *) {
	// COROUTINE
	CORO_BEGIN_CONTEXT;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);
	while (true) {
		if (_vm->_keypresses.empty()) {
			// allow scheduling
			CORO_SLEEP(1);
			continue;
		}

		// Get the next keyboard event off the stack
		Common::Event evt = _vm->_keypresses.front();
		_vm->_keypresses.pop_front();

		// Switch for special keys
		switch (evt.kbd.keycode) {
		// Drag action
		case Common::KEYCODE_LALT:
		case Common::KEYCODE_RALT:
			if (evt.type == Common::EVENT_KEYDOWN) {
				if (!_vm->_config->_swapButtons)
					ProcessButEvent(PLR_DRAG2_START);
				else
					ProcessButEvent(PLR_DRAG1_START);
			} else {
				if (!_vm->_config->_swapButtons)
					ProcessButEvent(PLR_DRAG1_END);
				else
					ProcessButEvent(PLR_DRAG2_END);
			}
			continue;
		default:
			break;
		}

		// At this point only key down events need processing
		if (evt.type == Common::EVENT_KEYUP || evt.customType == Common::EVENT_CUSTOM_ENGINE_ACTION_END)
			continue;

		if (_vm->_keyHandler != NULL)
			// Keyboard is hooked, so pass it on to that handler first
			if (!_vm->_keyHandler(evt.kbd, evt.customType))
				continue;

		switch (evt.customType) {
		/*** SPACE = WALKTO ***/
		case kActionWalkTo:
			ProcessKeyEvent(PLR_WALKTO);
			continue;

		/*** RETURN = ACTION ***/
		case kActionAction:
			ProcessKeyEvent(PLR_ACTION);
			continue;

		/*** l = LOOK ***/
		case kActionLook:		// LOOK
			ProcessKeyEvent(PLR_LOOK);
			continue;

		case kActionEscape:
			ProcessKeyEvent(PLR_ESCAPE);
			continue;
		case kActionOptionsDialog:
			// Options dialog
			ProcessKeyEvent(PLR_MENU);
			continue;
		case kActionInventory:
			ProcessKeyEvent(PLR_INVENTORY);
			continue;
		case kActionNotebook:
			ProcessKeyEvent(PLR_NOTEBOOK);
			continue;
		case kActionSave:
			// Save game
			ProcessKeyEvent(PLR_SAVE);
			continue;
		case kActionLoad:
			// Load game
			ProcessKeyEvent(PLR_LOAD);
			continue;
		case kActionQuit:
			ProcessKeyEvent(PLR_QUIT);
			continue;
		case kActionPageUp:
			ProcessKeyEvent(PLR_PGUP);
			continue;
		case kActionPageDown:
			ProcessKeyEvent(PLR_PGDN);
			continue;
		case kActionHome:
			ProcessKeyEvent(PLR_HOME);
			continue;
		case kActionEnd:
			ProcessKeyEvent(PLR_END);
			continue;
		default:
			break;
		}

		switch (evt.kbd.keycode) {
#ifdef SLOW_RINCE_DOWN
		case '>':
			AddInterlude(1);
			continue;
		case '<':
			AddInterlude(-1);
			continue;
#endif
		case Common::KEYCODE_m:
			// Debug facility - scene hopper
			if (TinselVersion >= 2) {
				if (evt.kbd.hasFlags(Common::KBD_ALT))
					ProcessKeyEvent(PLR_JUMP);
			}
			break;
		default:
			ProcessKeyEvent(PLR_NOEVENT);
			break;
		}
	}
	CORO_END_CODE;
}

/**
 * Handles launching a single click action result if the timeout for a double-click
 * expires
 */
static void SingleLeftProcess(CORO_PARAM, const void *param) {
	CORO_BEGIN_CONTEXT;
		uint32 endTicks;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);

	// Work out when to wait until
	_ctx->endTicks = DwGetCurrentTime() + (uint32)_vm->_config->_dclickSpeed;

	// Timeout a double click (may not work once every 49 days!)
	do {
		CORO_SLEEP(1);
	} while (DwGetCurrentTime() < _ctx->endTicks);

	if (GetProvNotProcessed()) {
		const Common::Point clickPos = *(const Common::Point *)param;
		PlayerEvent(PLR_WALKTO, clickPos);
	}

	CORO_KILL_SELF();
	CORO_END_CODE;
}

/**
 * Process to handle changes in the mouse buttons.
 */
static void MouseProcess(CORO_PARAM, const void *) {
	// COROUTINE
	CORO_BEGIN_CONTEXT;
		bool lastLWasDouble;
		bool lastRWasDouble;
		uint32 lastLeftClick, lastRightClick;
		Common::Point clickPos;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);

	_ctx->lastLWasDouble = false;
	_ctx->lastRWasDouble = false;
	_ctx->lastLeftClick = _ctx->lastRightClick = DwGetCurrentTime();

	while (true) {

		if (_vm->_mouseButtons.empty()) {
			// allow scheduling
			CORO_SLEEP(1);
			continue;
		}

		// get next mouse button event
		Common::EventType type = _vm->_mouseButtons.front();
		_vm->_mouseButtons.pop_front();

		int xp, yp;
		_vm->_cursor->GetCursorXYNoWait(&xp, &yp, true);
		const Common::Point mousePos(xp, yp);

		switch (type) {
		case Common::EVENT_LBUTTONDOWN:
			// left button press
			if (DwGetCurrentTime() - _ctx->lastLeftClick < (uint32)_vm->_config->_dclickSpeed) {
				// Left button double-click

				if (TinselVersion >= 2) {
					// Kill off the button process and fire off the action command
					CoroScheduler.killMatchingProcess(PID_BTN_CLICK, -1);
					PlayerEvent(PLR_ACTION, _ctx->clickPos);
				} else {
					// signal left drag start
					ProcessButEvent(PLR_DRAG1_START);

					// signal left double click event
					ProcessButEvent(PLR_DLEFT);
				}

				_ctx->lastLWasDouble = true;
			} else {
				// Initial mouse down - either for a single click, or potentially
				// the start of a double-click action

				if (TinselVersion >= 2) {
					PlayerEvent(PLR_DRAG1_START, mousePos);

					ProvNotProcessed();
					PlayerEvent(PLR_PROV_WALKTO, mousePos);

				} else {
					// signal left drag start
					ProcessButEvent(PLR_DRAG1_START);

					// signal left single click event
					ProcessButEvent(PLR_SLEFT);
				}

				_ctx->lastLWasDouble = false;
			}
			break;

		case Common::EVENT_LBUTTONUP:
			// left button release

			// update click timer
			if (_ctx->lastLWasDouble == false) {
				_ctx->lastLeftClick = DwGetCurrentTime();

				// If player control is enabled, start a process which, if it times out,
				// will activate a single button click
				if (TinselVersion >= 2) {
					if (ControlIsOn()) {
						_ctx->clickPos = mousePos;
						CoroScheduler.createProcess(PID_BTN_CLICK, SingleLeftProcess, &_ctx->clickPos, sizeof(Common::Point));
					}
				}
			} else
				_ctx->lastLeftClick -= _vm->_config->_dclickSpeed;

			if (TinselVersion >= 2)
				// Signal left drag end
				PlayerEvent(PLR_DRAG1_END, mousePos);
			else
				// signal left drag end
				ProcessButEvent(PLR_DRAG1_END);
			break;

		case Common::EVENT_RBUTTONDOWN:
			// right button press

			if (DwGetCurrentTime() - _ctx->lastRightClick < (uint32)_vm->_config->_dclickSpeed) {
				// Right button double-click
				if (TinselVersion >= 2) {
					PlayerEvent(PLR_NOEVENT, _ctx->clickPos);
				} else {
					// signal right drag start
					ProcessButEvent(PLR_DRAG2_START);

					// signal right double click event
					ProcessButEvent(PLR_DRIGHT);
				}

				_ctx->lastRWasDouble = true;
			} else {
				if (TinselVersion >= 2) {
					PlayerEvent(PLR_DRAG2_START, mousePos);
					PlayerEvent(PLR_LOOK, mousePos);
				} else {
					// signal right drag start
					ProcessButEvent(PLR_DRAG2_START);

					// signal right single click event
					ProcessButEvent(PLR_SRIGHT);
				}

				_ctx->lastRWasDouble = false;
			}
			break;

		case Common::EVENT_RBUTTONUP:
			// right button release

			// update click timer
			if (_ctx->lastRWasDouble == false)
				_ctx->lastRightClick = DwGetCurrentTime();
			else
				_ctx->lastRightClick -= _vm->_config->_dclickSpeed;

			if (TinselVersion >= 2)
				// Signal left drag end
				PlayerEvent(PLR_DRAG2_END, mousePos);
			else
				// signal right drag end
				ProcessButEvent(PLR_DRAG2_END);
			break;

		case Common::EVENT_WHEELUP:
			PlayerEvent(PLR_WHEEL_UP, mousePos);
			break;

		case Common::EVENT_WHEELDOWN:
			PlayerEvent(PLR_WHEEL_DOWN, mousePos);
			break;

		default:
			break;
		}
	}
	CORO_END_CODE;
}

/**
 * Run the master script.
 * Continues between scenes, or until Interpret() returns.
 */
static void MasterScriptProcess(CORO_PARAM, const void *) {
	// COROUTINE
	CORO_BEGIN_CONTEXT;
		INT_CONTEXT *pic;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);
	_ctx->pic = InitInterpretContext(GS_MASTER, 0, NOEVENT, NOPOLY, 0, NULL);
	CORO_INVOKE_1(Interpret, _ctx->pic);
	CORO_END_CODE;
}

/**
 * Store the facts pertaining to a scene change.
 */
void SetNewScene(SCNHANDLE scene, int entrance, int transition) {
	if (TinselVersion == 3)
		debug(1, "SetNewScene(%08X, entry %d, trans %d)", scene, entrance, transition);

	if (!g_bCuttingScene && TinselVersion >= 2)
		WrapScene();

	// If we're loading from the GMM, load the scene as a delayed one
	if (g_loadingFromGMM) {
		g_DelayedScene.scene = scene;
		g_DelayedScene.entry = entrance;
		g_DelayedScene.trans = transition;
		g_loadingFromGMM = false;
		return;
	}

	// If CD change will be required, stick in the scene change scene
	if (_vm->_handle->CdNumber(scene) != GetCurrentCD()) {
		// This scene gets delayed
		g_DelayedScene.scene = scene;
		g_DelayedScene.entry = entrance;
		g_DelayedScene.trans = transition;

		g_NextScene.scene = g_hCdChangeScene;
		g_NextScene.entry = _vm->_handle->CdNumber(scene) - '0';
		g_NextScene.trans = TRANS_FADE;
		if (TinselVersion == 3)
			debug(1, "SetNewScene: delayed for CD change via %08X entry %d", g_NextScene.scene, g_NextScene.entry);

		return;
	}

	if (g_HookScene.scene == 0 || g_bCuttingScene) {
		// This scene comes next
		g_NextScene.scene = scene;
		g_NextScene.entry = entrance;
		g_NextScene.trans = transition;
	} else {
		// This scene gets delayed
		g_DelayedScene.scene = scene;
		g_DelayedScene.entry = entrance;
		g_DelayedScene.trans = transition;

		// The hooked scene comes next
		g_NextScene.scene = g_HookScene.scene;
		g_NextScene.entry = g_HookScene.entry;
		g_NextScene.trans = g_HookScene.trans;

		g_HookScene.scene = 0;
	}

	// Skip DW1 introduction if Escape was pressed by switching to title screen
	if (WasDw1IntroSkipped()) {
		g_NextScene.scene = _vm->_handle->GetDw1TitleSceneHandle();
		g_NextScene.entry = 1;
		g_NextScene.trans = TRANS_DEF;
	}

	// Workaround for "Missing Red Dragon in square" bug in Discworld 1 PSX, act IV.
	// This happens with the original interpreter on PSX too: the red dragon in Act IV
	// doesn't show up inside the square at the right time. Original game required the
	// player to go in and out the square until the dragon appears (wasting hours).
	// I'm forcing the load of the right scene by checking that the player has (or has not) the
	// right items: player must have Mambo the swamp dragon, and mustn't have fireworks (used on
	// the swamp dragon previously to "load it up").
	if (TinselV1PSX && g_NextScene.scene == 0x1800000 && g_NextScene.entry == 2) {
		if ((_vm->_dialogs->isInInventory(261, INV_1) || _vm->_dialogs->isInInventory(261, INV_2)) &&
		    (!_vm->_dialogs->isInInventory(232, INV_1) && !_vm->_dialogs->isInInventory(232, INV_2)))
			g_NextScene.entry = 1;
	}
}

/**
 * Store a scene as hooked
 */
void SetHookScene(SCNHANDLE scene, int entrance, int transition) {
	g_HookScene.scene = scene;
	g_HookScene.entry = entrance;
	g_HookScene.trans = transition;
}

/**
 * Hooked scene is over, trigger a change to the delayed scene
 */
void UnHookScene() {
	assert(g_DelayedScene.scene != 0); // no scene delayed

	// The delayed scene can go now
	g_NextScene.scene = g_DelayedScene.scene;
	g_NextScene.entry = g_DelayedScene.entry;
	g_NextScene.trans = g_DelayedScene.trans;

	g_DelayedScene.scene = 0;
}

void SuspendHook() {
	g_bCuttingScene = true;
}

void CdHasChanged() {
	if (g_bChangingForRestore) {
		g_bChangingForRestore = false;
		RestoreGame(-2);
	} else {
		assert(g_DelayedScene.scene != 0);

		WrapScene();

		// The delayed scene can go now
		g_NextScene.scene = g_DelayedScene.scene;
		g_NextScene.entry = g_DelayedScene.entry;
		g_NextScene.trans = g_DelayedScene.trans;

		g_DelayedScene.scene = 0;
	}
}

void SetCdChangeScene(SCNHANDLE hScene) {
	g_hCdChangeScene = hScene;
}

void CDChangeForRestore(int cdNumber) {
	g_NextScene.scene = g_hCdChangeScene;
	g_NextScene.entry = cdNumber;
	g_NextScene.trans = TRANS_FADE;
	g_bChangingForRestore = true;
}

void UnSuspendHook() {
	g_bCuttingScene = false;
}

bool syncSCdata(Common::Serializer &s, bool apply) {
	auto hook = g_HookScene;
	auto delayed = g_DelayedScene;
	s.syncAsUint32LE(hook.scene);
	s.syncAsSint32LE(hook.entry);
	s.syncAsSint32LE(hook.trans);

	s.syncAsUint32LE(delayed.scene);
	s.syncAsSint32LE(delayed.entry);
	s.syncAsSint32LE(delayed.trans);
	if (TinselVersion == 3 && s.isLoading() &&
		((hook.scene && !_vm->_handle->IsValidSaveHandle(hook.scene)) ||
		(delayed.scene && !_vm->_handle->IsValidSaveHandle(delayed.scene))))
		return false;
	if (s.isLoading() && apply) {
		g_HookScene = hook;
		g_DelayedScene = delayed;
	}
	return true;
}


//-----------------------------------------------------------------------

static void RestoredProcess(CORO_PARAM, const void *param) {
	// COROUTINE
	CORO_BEGIN_CONTEXT;
		INT_CONTEXT *pic;
		bool bConverse;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);

	// get the stuff copied to process when it was created
	_ctx->pic = *((INT_CONTEXT * const *)param);

	_ctx->pic = RestoreInterpretContext(_ctx->pic);
	_ctx->bConverse = (TinselVersion >= 2) && (_ctx->pic->event == CONVERSE);

	CORO_INVOKE_1(Interpret, _ctx->pic);

	// Restore control after CallScene() from a conversation icon
	if (_ctx->bConverse)
		ControlOn();

	CORO_END_CODE;
}

void RestoreProcess(INT_CONTEXT *pic) {
	CoroScheduler.createProcess(PID_TCODE, RestoredProcess, &pic, sizeof(pic));
}

void RestoreMasterProcess(INT_CONTEXT *pic) {
	CoroScheduler.createProcess(PID_MASTER_SCR, RestoredProcess, &pic, sizeof(pic));
}

/**
 * If a scene restore is going on, just return (we don't update the
 * screen during this time).
 * If a scene change is required, 'order' the data for the new scene and
 * start a fade out and a countdown.
 * When the count expires, the screen will have faded. Ensure the scene	|
 * is loaded, clear the screen, and start the new scene.
 */
bool ChangeScene(bool bReset) {

	// Prevent attempt to fade-out when restarting game
	if (bReset) {
		CountOut = 1;	// immediate start of first scene again
		g_DelayedScene.scene = g_HookScene.scene = 0;
		return false;
	}

	if (IsRestoringScene())
		return true;

	if (g_NextScene.scene != 0) {
		if (!CountOut) {
			if (TinselVersion == 3)
				debug(1, "ChangeScene: begin %08X entry %d trans %d", g_NextScene.scene, g_NextScene.entry, g_NextScene.trans);
			switch (g_NextScene.trans) {
			case TRANS_CUT:
				CountOut = 1;
				break;

			case TRANS_FADE:
			default:
				// Trigger pre-load and fade and start countdown
				CountOut = COUNTOUT_COUNT;
				FadeOutFast();
				if (TinselVersion >= 2)
					_vm->_pcmMusic->startFadeOut(COUNTOUT_COUNT);
				break;
			}
		} else if (--CountOut == 0) {
			if (TinselVersion <= 1)
				ClearScreen();

			if (TinselVersion == 3)
				debug(1, "ChangeScene: start %08X entry %d", g_NextScene.scene, g_NextScene.entry);
			StartNewScene(g_NextScene.scene, g_NextScene.entry);
			g_NextScene.scene = 0;

			switch (g_NextScene.trans) {
			case TRANS_CUT:
				_vm->_bg->SetDoFadeIn(false);
				break;

			case TRANS_FADE:
			default:
				_vm->_bg->SetDoFadeIn(true);
				break;
			}
		} else
			_vm->_pcmMusic->fadeOutIteration();
	}

	return false;
}

/**
 * CuttingScene
 */
void CuttingScene(bool bCutting) {
	g_bCuttingScene = bCutting;

	if (!bCutting)
		WrapScene();
}

struct GameChunk {
	int numActors;
	int numGlobals;
	int numObjects;
	int numProcesses;
	int numPolygons;
	int cdPlayHandle;
};

GameChunk loadGameChunkV3() {
	byte *cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_GAME);
	Common::MemoryReadStream stream(cptr, 36);
	stream.readUint32LE(); // Size of Game Chunk
	stream.readUint32LE();
	stream.readUint32LE();

	GameChunk chunk;
	chunk.numActors = stream.readUint32LE();
	chunk.numGlobals =  stream.readUint32LE();
	chunk.numPolygons = stream.readUint32LE();
	chunk.numProcesses = stream.readUint32LE();
	chunk.cdPlayHandle = stream.readUint32LE();
	chunk.numObjects = stream.readUint32LE();
	return chunk;
}

GameChunk createGameChunkV2() {
	byte *cptr = nullptr;
	GameChunk chunk;

	// CHUNK_TOTAL_ACTORS seems to be missing in the released version, hard coding a value
	// TODO: Would be nice to just change 511 to MAX_SAVED_ALIVES
	cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_TOTAL_ACTORS);
	chunk.numActors = (cptr != NULL) ? READ_32(cptr) : 511;

	// CHUNK_TOTAL_GLOBALS seems to be missing in some versions.
	// So if it is missing, set a reasonably high value for the number of globals.
	cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_TOTAL_GLOBALS);
	chunk.numGlobals = (cptr != NULL) ? READ_32(cptr) : 512;

	cptr = FindChunk(INV_OBJ_SCNHANDLE, CHUNK_TOTAL_OBJECTS);
	chunk.numObjects = (cptr != NULL) ? READ_32(cptr) : 0;

	cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_TOTAL_POLY);
	chunk.numPolygons = (cptr != NULL) ? READ_32(cptr) : 0;

	if (TinselVersion >= 2) {
		cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_NUM_PROCESSES);
		assert(cptr && (*cptr < 100));
		chunk.numProcesses = *cptr;

		// CdPlay() stuff
		cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_CDPLAY_HANDLE);
		assert(cptr);
		chunk.cdPlayHandle = READ_32(cptr);
		assert(chunk.cdPlayHandle < 512);
	}
	return chunk;
}

GameChunk loadGameChunk() {
	if (TinselVersion == 3) {
		return loadGameChunkV3();
	} else {
		return createGameChunkV2();
	}
}

/**
 * LoadBasicChunks
 */
void LoadBasicChunks() {
	byte *cptr;
	GameChunk game = loadGameChunk();

	// Allocate RAM for savescene data
	InitializeSaveScenes();

	_vm->_actor->RegisterActors(game.numActors);

	RegisterGlobals(game.numGlobals);

	cptr = FindChunk(INV_OBJ_SCNHANDLE, CHUNK_OBJECTS);
	_vm->_dialogs->registerIcons(cptr, game.numObjects);

	// Max polygons are 0 in the original DW1 V0 demo and in DW1 Mac (both in the demo and the full version)
	if (game.numPolygons != 0)
		MaxPolygons(game.numPolygons);

	if (TinselVersion >= 2) {
		// Global processes
		cptr = FindChunk(MASTER_SCNHANDLE, CHUNK_PROCESSES);
		assert(!game.numProcesses || cptr);
		GlobalProcesses(game.numProcesses, cptr);

		// Noir has no CdPlay(): its executable takes the CD play file number
		// per scene and never uses it for ordinary graphics. The field read
		// from the game chunk is not a CD play file, and treating it as one
		// made locking its (ordinary) data fail with "Overlapping CD-plays".
		if (TinselVersion == 2)
			_vm->_handle->SetCdPlayHandle(game.cdPlayHandle);
	}
}

void ResetVarsTinsel() {
	g_bRestart = false;
	g_bHasRestarted = false;
	g_loadingFromGMM = false;

	g_bCuttingScene = false;

	g_bChangingForRestore = false;

	CountOut = 1;

	g_NextScene = {0, 0, 0};
	g_HookScene = {0, 0, 0};
	g_DelayedScene = {0, 0, 0};

	g_pMouseProcess = nullptr;
	g_pKeyboardProcess = nullptr;

	g_hCdChangeScene = 0;
}

//----------------- TinselEngine --------------------

// Global pointer to engine
TinselEngine *_vm;

struct GameSettings {
	const char *gameid;
	const char *description;
	byte id;
	uint32 features;
	const char *detectname;
};

static const GameSettings tinselSettings[] = {
	{"tinsel", "Tinsel game", 0, 0, 0},

	{NULL, NULL, 0, 0, NULL}
};

// For the languages, refer to the LANGUAGE enum in dw.h

const char *const TinselEngine::_sampleIndices[][3] = {
	{ "english.idx", "english1.idx", "english2.idx" },	// English
	{ "french.idx", "french1.idx", "french2.idx" },		// French
	{ "german.idx", "german1.idx", "german2.idx" },		// German
	{ "english.idx", "english1.idx", "english2.idx" },	// Italian
	{ "english.idx", "english1.idx", "english2.idx" },	// Spanish
	{ "english.idx", "english1.idx", "english2.idx" },	// Hebrew (FIXME: not sure if this is correct)
	{ "english.idx", "english1.idx", "english2.idx" },	// Hungarian (FIXME: not sure if this is correct)
	{ "japanese.idx", "japanese1.idx", "japanese2.idx" },	// Japanese
	{ "us.idx", "us1.idx", "us2.idx" }					// US English
};
const char *const TinselEngine::_sampleFiles[][3] = {
	{ "english.smp", "english1.smp", "english2.smp" },	// English
	{ "french.smp", "french1.smp", "french2.smp" },		// French
	{ "german.smp", "german1.smp", "german2.smp" },		// German
	{ "english.smp", "english1.smp", "english2.smp" },	// Italian
	{ "english.smp", "english1.smp", "english2.smp" },	// Spanish
	{ "english.smp", "english1.smp", "english2.smp" },	// Hebrew (FIXME: not sure if this is correct)
	{ "english.smp", "english1.smp", "english2.smp" },	// Hungarian (FIXME: not sure if this is correct)
	{ "japanese.smp", "japanese1.smp", "japanese2.smp" },	// Japanese
	{ "us.smp", "us1.smp", "us2.smp" },					// US English
};
const char *const TinselEngine::_textFiles[][3] = {
	{ "english.txt", "english1.txt", "english2.txt" },	// English
	{ "french.txt", "french1.txt", "french2.txt" },		// French
	{ "german.txt", "german1.txt", "german2.txt" },		// German
	{ "italian.txt", "italian1.txt", "italian2.txt" },	// Italian
	{ "spanish.txt", "spanish1.txt", "spanish2.txt" },	// Spanish
	{ "english.txt", "english1.txt", "english2.txt" },	// Hebrew (FIXME: not sure if this is correct)
	{ "english.txt", "english1.txt", "english2.txt" },	// Hungarian (FIXME: not sure if this is correct)
	{ "japanese.txt", "japanese1.txt", "japanese2.txt" },	// Japanese
	{ "us.txt", "us1.txt", "us2.txt" }					// US English
};
const char *const TinselEngine::_sceneFiles[] = {
	"english.scn", // English
	"french.scn", // French
	"german.scn", // German
	"italian.scn", // Italian
	"spanish.scn", // Spanish
	"english.scn", // Hebrew (FIXME: not sure if this is correct)
	"english.scn", // Hungarian (FIXME: not sure if this is correct)
	"japanese.scn", // Japanese
	"us.scn"  // US English
};

TinselEngine::TinselEngine(OSystem *syst, const TinselGameDescription *gameDesc) :
		Engine(syst), _gameDescription(gameDesc), _random("tinsel"),
		_sound(0), _midiMusic(0), _pcmMusic(0), _bmv(0),
		_memoryManagerInitialized(false) {
	_vm = this;

	_gameId = 0;
	_driver = nullptr;

	_config = new Config(this);

	// Setup mixer
	syncSoundSettings();

	const GameSettings *g;

	const char *gameid = ConfMan.get("gameid").c_str();
	for (g = tinselSettings; g->gameid; ++g)
		if (!scumm_stricmp(g->gameid, gameid))
			_gameId = g->id;

	_system->getAudioCDManager()->open();

	_mousePos.x = 0;
	_mousePos.y = 0;
	_keyHandler = nullptr;
	_dosPlayerDir = 0;
}

TinselEngine::~TinselEngine() {
	_system->getAudioCDManager()->stop();
	delete _spriter;
	delete _systemReel;
	delete _notebook;
	delete _cursor;
	if (TinselVersion == 3)
		delete _bmv; // A preloaded movie still owns text on the background lists.
	delete _bg;
	delete _font;
	if (TinselVersion != 3)
		delete _bmv;
	delete _sound;
	delete _music;
	delete _midiMusic;
	delete _pcmMusic;
	_screenSurface.free();
	FreeSaveScenes();
	FreeTextBuffer();
	FreeObjectList();
	FreeGlobalProcesses();
	FreeGlobals();

	delete _dialogs;
	delete _scroll;
	delete _handle;
	delete _actor;
	delete _config;

	if (_memoryManagerInitialized) {
		MemoryDeinit();
	}

	// Reset global vars
	ResetVarsDrives();	// drives.cpp
	ResetVarsEvents();	// events.cpp
	RebootScalingReels(); // mareels.cpp
	ResetVarsMove();	// move.cpp
	ResetVarsPalette();	// palette.cpp
	ResetVarsPCode();	// pcode.cpp
	ResetVarsPDisplay();	// pdisplay.cpp
	ResetVarsPlay();	// play.cpp
	ResetVarsPolygons();	// polygons.cpp
	RebootMovers();       // movers.cpp
	ResetVarsSaveLoad();	// saveload.cpp
	ResetVarsSaveScn();	// savescn.cpp
	ResetVarsScene();	// scene.cpp
	ResetVarsSched();	// sched.cpp
	ResetVarsStrRes();	// strres.cpp
	FreeTextBuffer();     // strres.cpp
	ResetVarsSysVar();	// sysvar.cpp
	FreeAllTokens();	// token.cpp
	RebootTimers();       // timers.cpp
	ResetVarsTinlib();	// tinlib.cpp
	ResetVarsTinsel();	// tinsel.cpp

	ClosePsxJapanFont();

	CoroScheduler.destroy();
}

Common::String TinselEngine::getSavegameFilename(int16 saveNum) const {
	return Common::String::format("%s.%03d", getTargetName().c_str(), saveNum);
}

void TinselEngine::initializePath(const Common::FSNode &gamePath) {
	if (TinselV1PSX) {
		// Add subfolders needed for PSX versions of Discworld 1
		SearchMan.addDirectory(gamePath, 0, 3, true);

		// Add PSX archive if it exists (German, Japanese)
		addPsxArchive("discwld.lfi", "discwld.lfd");
	} else {
		// Add DW2 subfolder to search path in case user is running directly from the CDs
		SearchMan.addSubDirectoryMatching(gamePath, "dw2");

		// Location of Miles audio files (sample.ad and sample.opl) in Discworld 1
		SearchMan.addSubDirectoryMatching(gamePath, "drivers");
		Engine::initializePath(gamePath);
	}
}

Common::Error TinselEngine::run() {
#if defined(ENABLE_EVENTRECORDER) && defined(_MSC_VER)
	if (TinselVersion == 3 && ConfMan.hasKey("noir_test_route"))
		configureNoirTestCrt(noirTestCrtReport);
#endif
	_midiMusic = new MidiMusicPlayer(this);
	_pcmMusic = new PCMMusicPlayer();
	_music = new Music();
	_sound = new SoundManager(this);
	_bmv = new BMVPlayer();
	_font = new Font();
	_bg = new Background(_font);
	_cursor = new Cursor();
	_actor = new Actor();
	_handle = new Handle();
	_scroll = new Scroll();
	_dialogs = new Dialogs();

	if (TinselVersion == 3) {
		_notebook = new Notebook();
		_systemReel = new SystemReel();
	}

	// Initialize backend
	if (getGameID() == GID_NOIR) {
		int width = 640;
		int height = 480;
		if (ConfMan.getBool("crop_black_bars"))
			height = 432;

		Graphics::PixelFormat noirFormat(2, 5, 6, 5, 0, 11, 5, 0, 0);

		initGraphics(width, height, &noirFormat);

#if defined(USE_TINYGL)
		// TODO: Find minimal viable drawcall memory
		constexpr uint32 drawCallMemory = 1024 * 1024;
		TinyGL::createContext(width, 432, noirFormat, 256, false, false, drawCallMemory);
		TinyGL::getSurfaceRef(_screenSurface);

		_spriter = new Spriter();
		_spriter->Init(width, 432);
#else
		return Common::Error(Common::kUnsupportedGameidError, _s("Discworld Noir needs ScummVM with TinyGL enabled"));
#endif
	} else if (getGameID() == GID_DW2) {
		if (ConfMan.getBool("crop_black_bars"))
			initGraphics(640, 432);
		else
			initGraphics(640, 480);
		_screenSurface.create(640, 432, Graphics::PixelFormat::createFormatCLUT8());
	} else {
		initGraphics(320, 200);
		_screenSurface.create(320, 200, Graphics::PixelFormat::createFormatCLUT8());
	}

	setDebugger(new Console());

	CoroScheduler.reset();

	InitSysVars();

	// init memory manager
	MemoryInit();
	_memoryManagerInitialized = true;

	// load user configuration
	_vm->_config->readFromDisk();

#if 1
	// FIXME: The following is taken from RestartGame().
	// It may have to be adjusted a bit
	CountOut = 1;

	_vm->_cursor->RebootCursor();
	RebootDeadTags();
	RebootMovers();
	resetUserEventTime();
	RebootTimers();
	RebootScalingReels();

	g_DelayedScene.scene = g_HookScene.scene = 0;
#endif

	// Load in text strings
	ChangeLanguage(_vm->_config->_language);

	// Init palette and object managers, scheduler, keyboard and mouse
	RestartDrivers();

	// load in graphics info
	_vm->_handle->SetupHandleTable();

	// Actors, globals and inventory icons
	LoadBasicChunks();

	// External font
	if (TinselV1PSXJapan) {
		OpenPsxJapanFont();
	}

	// Continuous game processes
	CreateConstProcesses();

	// allow game to run in the background
	//RestartBackgroundProcess();	// FIXME: is this still needed?

	//dumpMusic();	// dumps all of the game's music in external XMIDI files

	// Load game from specified slot, if any
	//
	// TODO: We might want to think about properly taking care of possible
	// errors when loading the save state.

	if (ConfMan.hasKey("save_slot")) {
		if (loadGameState(ConfMan.getInt("save_slot")).getCode() == Common::kNoError)
			g_loadingFromGMM = true;
	}

#ifdef ENABLE_EVENTRECORDER
	initNoirTestRoute();
#endif
	// Foreground loop
	uint32 timerVal = 0;
	while (!shouldQuit()) {
		// Check for time to do next game cycle
		if ((g_system->getMillis() > timerVal + GAME_FRAME_DELAY)) {
			timerVal = g_system->getMillis();
			_system->getAudioCDManager()->update();
			NextGameCycle();
		}

		if (g_bRestart) {
			RestartGame();
			g_bRestart = false;
			g_bHasRestarted = true;	// Set restarted flag
		}

		// Save/Restore scene file transfers
		ProcessSRQueue();

		// Handle any playing movie
		_bmv->FettleBMV();

#ifdef DEBUG
		if (g_bFast)
			continue;		// run flat-out
#endif
		// Loop processing events while there are any pending
		while (pollEvent())
			;

		DoCdChange();

		if (_bmv->MoviePlaying() && _bmv->NextMovieTime())
			g_system->delayMillis(MAX<int>(_bmv->NextMovieTime() - g_system->getMillis() + _bmv->MovieAudioLag(), 0));
		else
			g_system->delayMillis(10);
	}

	if (_bmv->MoviePlaying())
		_bmv->FinishBMV();

	// Write configuration
	_vm->_config->writeToDisk();

	EndScene();

	return Common::kNoError;
}


void TinselEngine::NextGameCycle() {
	// Dim Music
	_pcmMusic->dimIteration();

	// Check for scene change
	ChangeScene(false);

	// Allow a user event for this schedule
	ResetEcount();

	// schedule process
	CoroScheduler.schedule();

	if (_bmv->MoviePlaying())
		_bmv->CopyMovieToScreen();
	else
		// redraw background
		_bg->DrawBackgnd();

	// Why waste resources on yet another process?
	FettleTimers();
#ifdef ENABLE_EVENTRECORDER
	if (!_noirTestRoute.empty())
		stepNoirTestRoute();
#endif
}

#ifdef ENABLE_EVENTRECORDER
// Optional before/after surfaces on a scheduled capture: retain the actual
// underlay without suppressing or moving an authored object.
void TinselEngine::captureNoirBlend(const DRAWOBJECT &object, bool after) {
	if (_noirTestRoute.empty() || !ConfMan.hasKey("noir_test_blend_probe") ||
		!ConfMan.getBool("noir_test_blend_probe"))
		return;
	const uint tick = _noirTestTick + 1 - _noirTestDelay;
	bool capture = false;
	for (uint i = _noirTestIndex; i < _noirTestRoute.size(); ++i) {
		uint next = 0;
		char command[16] = {};
		if (sscanf(_noirTestRoute[i].c_str(), "%u %15s", &next, command) != 2 || next > tick)
			break;
		if (next == tick && !strcmp(command, "capture"))
			capture = true;
	}
	if (!capture)
		return;
	const Common::String name = Common::String::format("blend-%06u-%08X-%s.png",
		tick, object.hBits, after ? "after" : "before");
	Common::FSNode path = Common::FSNode(ConfMan.getPath("noir_test_output")).getChild(name);
	if (path.exists())
		return;
	Common::DumpFile out;
	if (!out.open(path) || !Image::writePNG(out, screen()) || !out.flush())
		error("Cannot write Noir blend probe: %s", name.c_str());
	if (!after)
		debug(2, "noirblend: tick %u bits %08X flags %d rle %d origin (%d,%d) size (%d,%d) clip (%d,%d,%d,%d)",
			tick, object.hBits, object.colorFlags, object.isRLE, object.xPos, object.yPos,
			object.width, object.height, object.leftClip, object.topClip, object.rightClip, object.botClip);
}

#if defined(_MSC_VER)
static int noirTestCrtReport(int kind, char *message, int *) {
	if (kind == _CRT_ASSERT || kind == _CRT_ERROR) {
		warning("Noir headless CRT failure: %s", message);
		abort();
	}
	return 0;
}
#endif
// Test-only input enters through the event manager, so the native recorder retains it.
// Ticks count completed game cycles, including movies, rather than event polls.
void TinselEngine::initNoirTestRoute() {
	if (TinselVersion != 3 || !ConfMan.hasKey("noir_test_route"))
		return;
	if (!ConfMan.hasKey("noir_test_output"))
		error("noir route requires noir_test_output");
	if (ConfMan.get("record_mode") != "record" && ConfMan.get("record_mode") != "playback" &&
		ConfMan.get("record_mode") != "none")
		error("noir route requires record, playback or explicit none mode");
	Common::File file;
	if (!file.open(Common::FSNode(ConfMan.getPath("noir_test_route"))))
		error("Cannot open noir test route");
	while (!file.eos()) {
		Common::String line = file.readLine();
		line.trim();
		if (!line.empty() && line[0] != '#')
			_noirTestRoute.push_back(line);
	}
	if (_noirTestRoute.empty())
		error("Empty noir test route");
	// The recorder resets global verbosity to1. Restore only an explicitly
	// requested diagnostic level for this opt-in Tinsel3 route.
	if (ConfMan.hasKey("noir_test_debug_level")) {
		const int level = ConfMan.getInt("noir_test_debug_level");
		if (level < 1 || level > 2)
			error("Noir test debug level must be 1 or 2");
		gDebugLevel = level;
	}
	debug(1, "noirroute: start commands %u playback %d", _noirTestRoute.size(),
		ConfMan.get("record_mode") == "playback");
}

void TinselEngine::stepNoirTestRoute() {
	++_noirTestTick;
	while (_noirTestIndex < _noirTestRoute.size()) {
		uint tick = 0;
		char command[16] = {};
		int x = 0, y = 0;
		const int fields = sscanf(_noirTestRoute[_noirTestIndex].c_str(), "%u %15s %d %d", &tick, command, &x, &y);
		const uint routeTick = _noirTestTick - _noirTestDelay;
		if (fields < 2 || tick < routeTick)
			error("Invalid or unordered noir route at line %u", _noirTestIndex + 1);
		if (tick != routeTick)
			break;
		if (!strcmp(command, "topic") || !strcmp(command, "menu") || !strcmp(command, "clue") || !strcmp(command, "item") || !strcmp(command, "ready")) {
			const bool ready = !strcmp(command, "ready");
			Common::Point point;
			if (fields != (ready ? 2 : 3))
				error("Noir %s has invalid argument count", command);
			MOVER *lead = ready ? GetMover(_actor->GetLeadId()) : nullptr;
			bool available = ready && (!lead || !MoverMoving(lead));
			if (!strcmp(command, "clue") || !strcmp(command, "item")) {
				// Find a real hit in the currently open authored notebook page.
				for (int cy = 10; cy < screen().h && !available; cy += 10) {
					for (int cx = 10; cx < screen().w; cx += 10) {
						const bool book = !strcmp(command, "clue");
						const bool bag = !_notebook->isOpen() && _dialogs->inventoryActive() &&
							(_dialogs->whichInventoryOpen() == INV_1 || _dialogs->whichInventoryOpen() == INV_2);
						if ((book ? _notebook->GetPointedClue(Common::Point(cx, cy)) :
							(bag ? _dialogs->invItemId(cx, cy) : 0)) == x) {
							point = Common::Point(cx, cy);
							available = true;
							break;
						}
					}
				}
			} else if (!ready) {
				available = !strcmp(command, "topic") ? _dialogs->getNoirTopicPoint(x, point) :
					_dialogs->getNoirMenuPoint(x, point);
			}
			if (!ControlIsOn() || !available) {
				// Let newly encountered speech finish without sending an Escape.
				// A missing target while control is available still fails promptly.
				++_noirTestWaits;
				_noirTestTargetWaits = ControlIsOn() && !ready ? _noirTestTargetWaits + 1 : 0;
				if (_noirTestWaits > 6000 || _noirTestTargetWaits > 120) {
					warning("noirroute: FAILED %s %d unavailable after %u total/%u controlled game cycles at tick %u actual %u",
						command, x, _noirTestWaits, _noirTestTargetWaits, tick, _noirTestTick);
					static_cast<Console *>(getDebugger())->cmd_noirstate(0, nullptr);
					DebugNoirSaveState();
					// Abort only the opt-in route through its normal quit event.
					// Engine assertions and fatal errors retain their existing path.
					Common::Event stop;
					stop.type = Common::EVENT_QUIT;
					g_system->getEventManager()->pushEvent(stop);
					_noirTestIndex = _noirTestRoute.size();
					return;
				}
				++_noirTestDelay;
				return;
			}
			debug(1, "noirroute %s: tick %u actual %u item %d target (%d,%d) waited %u",
				command, tick, _noirTestTick, x, point.x, point.y, _noirTestWaits);
			_noirTestWaits = 0;
			_noirTestTargetWaits = 0;
			if (!ready) {
				x = point.x;
				y = point.y;
			}
		}
		++_noirTestIndex;
		debug(1, "noirroute: tick %u command %s (%d,%d)", tick, command, x, y);
		Console *console = static_cast<Console *>(getDebugger());
		if (!strcmp(command, "capture")) {
			Common::FSNode dir(ConfMan.getPath("noir_test_output"));
			Common::DumpFile out;
			const Common::String name = Common::String::format("tick-%06u.png", tick);
			if (dir.getChild(name).exists())
				error("Noir capture already exists: %s", name.c_str());
			if (!out.open(dir.getChild(name)) || !Image::writePNG(out, screen()) || !out.flush())
				error("Cannot write noir capture: %s", name.c_str());
			if (ConfMan.hasKey("noir_test_backend_captures") && ConfMan.getBool("noir_test_backend_captures")) {
				g_system->saveScreenshot();
			}
			console->cmd_noirstate(0, nullptr);
			_dialogs->debugNoirSettings();
			DebugNoirSaveState();
			const MOVER *mover = GetMover(_actor->GetLeadId());
			if (mover && mover->type == MOVER_3D && mover->bPos3D) {
				const Model &model = _spriter->_modelMain;
				debug(1, "noirpose: frames (%d,%d) time %u rotation (%.3f,%.3f,%.3f) renderpos (%.5f,%.5f,%.5f)",
					model.startFrame, model.endFrame, model.time,
					model.rotation.x(), model.rotation.y(), model.rotation.z(),
					model.position.x(), model.position.y(), model.position.z());
#if defined(USE_TINYGL)
				const TinyGL::GLContext *context = TinyGL::gl_get_context();
				const uint *depth = context->fb->getZBuffer();
				int left = screen().w, top = screen().h, right = -1, bottom = -1;
				uint pixels = 0;
				for (int py = 0; py < screen().h; ++py) {
					for (int px = 0; px < screen().w; ++px) {
						if (!depth[py * screen().w + px])
							continue;
						left = MIN(left, px); top = MIN(top, py);
						right = MAX(right, px); bottom = MAX(bottom, py); ++pixels;
					}
				}
				debug(1, "noirraster: model pixels %u bounds (%d,%d,%d,%d) viewport (%d,%d)",
					pixels, left, top, right, bottom, context->viewport.xsize, context->viewport.ysize);
#endif
			}
			continue;
		}
		if (!strcmp(command, "ready"))
			continue;
		if (!strcmp(command, "ground")) {
			console->cmd_groundtest(0, nullptr);
			continue;
		}
		// Playback supplies input exclusively from route.bin. Diagnostic commands run in both modes.
		if (ConfMan.get("record_mode") == "playback")
			continue;
		if (!strcmp(command, "savefail")) {
			if (fields != 3 || x < 0 || x > 2)
				error("Noir savefail requires 0=off, 1=write, 2=finalize");
			ConfMan.set("noir_test_save_failure", x == 1 ? "write" : (x == 2 ? "finalize" : ""));
			continue;
		}
		Common::Event event;
		if (!strcmp(command, "press") || !strcmp(command, "release")) {
			x = _mousePos.x;
			y = _mousePos.y;
			debug(1, "noirroute button: tick %u target (%d,%d)", tick, x, y);
		}
		if (!strcmp(command, "key")) {
			if (fields != 3 || (x != 8 && x != 13 && (x < 32 || x > 126)))
				error("Noir key requires ASCII 8, 13 or 32..126");
			event.type = Common::EVENT_KEYDOWN;
			event.kbd.ascii = x;
			event.kbd.keycode = static_cast<Common::KeyCode>(x >= 'A' && x <= 'Z' ? x + 'a' - 'A' : x);
		} else if (!strcmp(command, "move") || !strcmp(command, "topic") || !strcmp(command, "menu") || !strcmp(command, "clue") || !strcmp(command, "item") || !strcmp(command, "down") ||
			!strcmp(command, "up") || !strcmp(command, "press") || !strcmp(command, "release")) {
			if ((!strcmp(command, "move") || !strcmp(command, "down") || !strcmp(command, "up")) && fields != 4)
				error("Noir route mouse point requires x y");
			if (x < 0 || x >= screen().w || y < 0 || y >= screen().h)
				error("Noir route mouse point out of bounds");
			event.type = (!strcmp(command, "move") || !strcmp(command, "topic") || !strcmp(command, "menu") || !strcmp(command, "clue") || !strcmp(command, "item")) ? Common::EVENT_MOUSEMOVE :
				((!strcmp(command, "down") || !strcmp(command, "press")) ? Common::EVENT_LBUTTONDOWN : Common::EVENT_LBUTTONUP);
			event.mouse = Common::Point(x, y + (g_system->getHeight() - screen().h) / 2);
		} else if (!strcmp(command, "quit")) {
			event.type = Common::EVENT_QUIT;
		} else {
			event.type = Common::EVENT_CUSTOM_ENGINE_ACTION_START;
			if (!strcmp(command, "escape")) event.customType = kActionEscape;
			else if (!strcmp(command, "pageup")) event.customType = kActionPageUp;
			else if (!strcmp(command, "pagedown")) event.customType = kActionPageDown;
			else if (!strcmp(command, "options")) event.customType = kActionOptionsDialog;
			else if (!strcmp(command, "notebook")) event.customType = kActionNotebook;
			else if (!strcmp(command, "inventory")) event.customType = kActionInventory;
			else if (!strcmp(command, "walk")) event.customType = kActionWalkTo;
			else if (!strcmp(command, "action")) event.customType = kActionAction;
			else if (!strcmp(command, "look")) event.customType = kActionLook;
			else error("Unknown noir route command: %s", command);
		}
		g_system->getEventManager()->pushEvent(event);
	}
}
#endif


bool TinselEngine::pollEvent() {
	Common::Event event;

	if (!g_system->getEventManager()->pollEvent(event))
		return false;

	// Handle the various kind of events
	switch (event.type) {
	case Common::EVENT_LBUTTONDOWN:
	case Common::EVENT_LBUTTONUP:
	case Common::EVENT_RBUTTONDOWN:
	case Common::EVENT_RBUTTONUP:
	case Common::EVENT_WHEELUP:
	case Common::EVENT_WHEELDOWN:
		// Add button to queue for the mouse process
		_mouseButtons.push_back(event.type);
		break;

	case Common::EVENT_MOUSEMOVE:
		{
			// This fragment takes care of Tinsel 2 when it's been compiled with
			// blank areas at the top and bottom of the screen
			int ySkip = 0;
			if (TinselVersion >= 2)
				ySkip = (g_system->getHeight() - _vm->screen().h) / 2;
			if ((event.mouse.y >= ySkip) && (event.mouse.y < (g_system->getHeight() - ySkip)))
				_mousePos = Common::Point(event.mouse.x, event.mouse.y - ySkip);
		}
		break;

	case Common::EVENT_KEYDOWN:
	case Common::EVENT_KEYUP:
	case Common::EVENT_CUSTOM_ENGINE_ACTION_START:
		ProcessKeyEvent(event);
		break;
	default:
		break;
	}

	return true;
}

/**
 * Start the processes that continue between scenes.
 */
void TinselEngine::CreateConstProcesses() {
	// Process to run the master script
	CoroScheduler.createProcess(PID_MASTER_SCR, MasterScriptProcess, NULL, 0);

	// Processes to run the cursor and inventory,
	CoroScheduler.createProcess(PID_CURSOR, CursorProcess, NULL, 0);
	CoroScheduler.createProcess(PID_INVENTORY, InventoryProcess, NULL, 0);
}

/**
 * Restart the game
 */
void TinselEngine::RestartGame() {
	_vm->_dialogs->holdItem(INV_NOICON); // Holding nothing

	_bg->DropBackground();	// No background

	// Ditches existing infrastructure background
	_bg->InitBackground();

	// Next scene change won't need to fade out
	// -> reset the count used by ChangeScene
	CountOut = 1;

	_vm->_cursor->RebootCursor();
	RebootDeadTags();
	RebootMovers();
	RebootTimers();
	RebootScalingReels();

	g_DelayedScene.scene = g_HookScene.scene = 0;

	// remove keyboard, mouse and joystick drivers
	ChopDrivers();

	// Init palette and object managers, scheduler, keyboard and mouse
	RestartDrivers();

	if (TinselVersion == 3) {
		// PC44F290 resets these before reloading the master declarations.
		InitSysVars();
		_notebook->reset();
	}

	// Actors, globals and inventory icons
	LoadBasicChunks();

	// Continuous game processes
	CreateConstProcesses();
}

/**
 * Init palette and object managers, scheduler, keyboard and mouse.
 */
void TinselEngine::RestartDrivers() {
	// init the palette manager
	ResetPalAllocator();

	// init the object manager
	KillAllObjects();

	// init the process scheduler
	CoroScheduler.reset();

	// init the event handlers
	g_pMouseProcess = CoroScheduler.createProcess(PID_MOUSE, MouseProcess, NULL, 0);
	g_pKeyboardProcess = CoroScheduler.createProcess(PID_KEYBOARD, KeyboardProcess, NULL, 0);

	// open MIDI files
	_vm->_music->OpenMidiFiles();

	// open sample files (only if mixer is ready)
	if (_mixer->isReady()) {
		_sound->openSampleFiles();
	}

	// Set midi volume
	bool mute = false;
	if (ConfMan.hasKey("mute"))
		mute = ConfMan.getBool("mute");

	_vm->_music->SetMidiVolume(mute ? 0 : _vm->_config->_musicVolume);
}

/**
 * Remove keyboard, mouse and joystick drivers.
 */
void TinselEngine::ChopDrivers() {
	// remove sound driver
	_vm->_music->StopMidi();
	_sound->stopAllSamples();
	_vm->_music->DeleteMidiBuffer();

	// remove event drivers
	CoroScheduler.killProcess(g_pMouseProcess);
	CoroScheduler.killProcess(g_pKeyboardProcess);
}

/**
 * Process a keyboard event
 */
void TinselEngine::ProcessKeyEvent(const Common::Event &event) {
	// Check for movement keys
	int idx = 0;
	switch (event.customType) {
	case kActionMoveUp:
		idx = MSK_UP;
		break;
	case kActionMoveDown:
		idx = MSK_DOWN;
		break;
	case kActionMoveLeft:
		idx = MSK_LEFT;
		break;
	case kActionMoveRight:
		idx = MSK_RIGHT;
		break;
	default:
		break;
	}
	if (idx != 0) {
		if (event.type == Common::EVENT_CUSTOM_ENGINE_ACTION_START)
			_dosPlayerDir |= idx;
		else
			_dosPlayerDir &= ~idx;
		return;
	}

	// All other keypresses add to the queue for processing in KeyboardProcess
	_keypresses.push_back(event);
}

const char *TinselEngine::getSampleIndex(LANGUAGE lang) {
	int cd;

	if (TinselVersion >= 2) {
		cd = GetCurrentCD();
		assert((cd == 1) || (cd == 2));
		assert(((unsigned int) lang) < NUM_LANGUAGES);

		if (lang == TXT_ENGLISH)
			if (_vm->getLanguage() == Common::EN_USA)
				lang = TXT_US;

	} else {
		cd = 0;
		if (!Common::File::exists(_sampleFiles[lang][cd]))
			lang = TXT_ENGLISH; // fallback to ENGLISH.IDX/.SMP if <LANG>.IDX is not found
	}

	return _sampleIndices[lang][cd];
}

const char *TinselEngine::getSampleFile(LANGUAGE lang) {
	int cd;

	if (TinselVersion >= 2) {
		cd = GetCurrentCD();
		assert((cd == 1) || (cd == 2));
		assert(((unsigned int) lang) < NUM_LANGUAGES);

		if (lang == TXT_ENGLISH)
			if (_vm->getLanguage() == Common::EN_USA)
				lang = TXT_US;

	} else {
		cd = 0;
		if (!Common::File::exists(_sampleFiles[lang][cd]))
			lang = TXT_ENGLISH; // fallback to ENGLISH.IDX/.SMP if <LANG>.IDX is not found
	}

	return _sampleFiles[lang][cd];
}

const char *TinselEngine::getTextFile(LANGUAGE lang) {
	assert(((unsigned int) lang) < NUM_LANGUAGES);

	int cd;

	if (TinselVersion >= 2) {
		cd = GetCurrentCD();
		assert((cd == 1) || (cd == 2));

		if (lang == TXT_ENGLISH)
			if (_vm->getLanguage() == Common::EN_USA)
				lang = TXT_US;

		// Noir ships a single set of files: accept the plain name
		// (e.g. italian.txt) when the per-CD one (italian1.txt) is absent
		if (TinselVersion == 3 && !Common::File::exists(_textFiles[lang][cd]) &&
				Common::File::exists(_textFiles[lang][0]))
			cd = 0;
	} else
		cd = 0;

	return _textFiles[lang][cd];
}

/**
 * Return the loading screen(?) scene file specific to the given language.
 *
 * @param lang index of the language
 */
const char *TinselEngine::getSceneFile(LANGUAGE lang) {
	assert(((unsigned int) lang) < NUM_LANGUAGES);

	if (!Common::File::exists(_sceneFiles[lang]))
		lang = TXT_ENGLISH; // fallback to ENGLISH.SCN if <LANG>.IDX is not found

	return _sceneFiles[lang];
}

void TinselEngine::addPsxArchive(const char *indexFileName, const char *dataFileName) {
	PsxArchive *psxArchive = new PsxArchive();
	if (psxArchive->open(indexFileName, dataFileName, TinselVersion)) {
		SearchMan.add(dataFileName, psxArchive);
	} else {
		delete psxArchive;
	}
}

} // End of namespace Tinsel
