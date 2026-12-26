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
 * Starts up new scenes.
 */

#include "tinsel/actors.h"
#include "tinsel/anim.h"
#include "tinsel/background.h"
#include "tinsel/config.h"
#include "tinsel/cursor.h"
#include "tinsel/dialogs.h"
#include "tinsel/dw.h"
#include "tinsel/graphics.h"
#include "tinsel/handle.h"
#include "tinsel/film.h"
#include "tinsel/font.h"
#include "tinsel/mareels.h"
#include "tinsel/move.h"
#include "tinsel/music.h"
#include "tinsel/object.h"
#include "tinsel/pcode.h"
#include "tinsel/pid.h"	// process IDs
#include "tinsel/play.h"
#include "tinsel/polygons.h"
#include "tinsel/movers.h"
#include "tinsel/sched.h"
#include "tinsel/scn.h"
#include "tinsel/scroll.h"
#include "tinsel/sound.h"	// stopAllSamples()
#include "tinsel/sysvar.h"
#include "tinsel/token.h"
#include "tinsel/noir/spriter.h"

#include "common/memstream.h"
#include "common/textconsole.h"

namespace Tinsel {

//----------------- EXTERNAL FUNCTIONS ---------------------

// in EFFECT.C
extern void EffectPolyProcess(CORO_PARAM, const void *);

// in PDISPLAY.C
#ifdef DEBUG
extern void CursorPositionProcess(CORO_PARAM, const void *);
#endif
extern void TagProcess(CORO_PARAM, const void *);
extern void PointProcess(CORO_PARAM, const void *);
extern void EnableTags();


//----------------- LOCAL DEFINES --------------------

#include "common/pack-start.h"	// START STRUCT PACKING

/** scene structure - one per scene */
struct SCENE_STRUC {
	int32 defRefer;		// Default refer direction (REFTYPE)
	SCNHANDLE hSceneScript;	// handle to scene script
	SCNHANDLE hSceneDesc;	// handle to scene description
	int32 numEntrance;	// number of entrances in this scene
	SCNHANDLE hEntrance;	// handle to table of entrances
	int32 numPoly;		// number of various polygons in this scene
	SCNHANDLE hPoly;	// handle to table of polygons
	int32 numTaggedActor;	// number of tagged actors in this scene
	SCNHANDLE hTaggedActor;	// handle to table of tagged actors
	int32 numProcess;	// number of processes in this scene
	SCNHANDLE hProcess;	// handle to table of processes
	SCNHANDLE hMusicScript;	// handle to music script data - Tinsel 2 only
	SCNHANDLE hMusicSegment;	// handle to music segments - Tinsel 2 only
	int32 numCameras;
	SCNHANDLE hCamera;
	int32 numLights;
	SCNHANDLE hLight;
	int32 noirParallax[8][2];
} PACKED_STRUCT;

/** entrance structure - one per entrance */
struct ENTRANCE_STRUC {
	int32 eNumber;		///< entrance number
	SCNHANDLE hScript;	///< handle to entrance script
	// Tinsel 2 fields
	SCNHANDLE hEntDesc;	// handle to entrance description
	uint32 flags;
} PACKED_STRUCT;

/** camera strucutre, Noir only */
struct CAMERA_STRUC {
	int32 sceneId;
	int32 rotX;
	int32 rotY;
	int32 rotZ;
	int32 posX;
	int32 posY;
	int32 posZ;
	int32 aperture;
} PACKED_STRUCT;

struct LIGHT_STRUC {
	int32 sceneId;
	int32 posX;
	int32 posY;
	int32 posZ;
} PACKED_STRUCT;

#include "common/pack-end.h"	// END STRUCT PACKING


//----------------- LOCAL GLOBAL DATA --------------------

// These vars are reset upon engine destruction

#ifdef DEBUG
static bool g_ShowPosition = false;	// Set when showpos() has been called
#endif

static bool g_dw1Intro = true;
static int g_initialMyEscape = 0;

static SCNHANDLE g_SceneHandle = 0;	// Current scene handle - stored in case of Save_Scene()

SCENE_STRUC g_tempStruc;

static bool g_isViewSet = false;

struct TP_INIT {
	SCNHANDLE hTinselCode;		// Code
	TINSEL_EVENT event;			// Triggering event
};

void ResetVarsScene() {
	ResetDw1Intro();

	g_SceneHandle = 0;
	g_isViewSet = false;

	memset(&g_tempStruc, 0, sizeof(SCENE_STRUC));
}

SCENE_STRUC* parseSceneV1(const byte *p) {
	g_tempStruc.numEntrance    = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numPoly        = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numTaggedActor = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.defRefer       = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hSceneScript   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hEntrance      = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hPoly          = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hTaggedActor   = READ_UINT32(p); p += sizeof(uint32);

	return &g_tempStruc;
}

SCENE_STRUC* parseSceneV2(const byte *p) {
	g_tempStruc.defRefer       = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hSceneScript   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hSceneDesc     = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numEntrance    = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hEntrance      = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numPoly        = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hPoly          = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numTaggedActor = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hTaggedActor   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numProcess     = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hProcess       = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hMusicScript   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hMusicSegment  = READ_UINT32(p); p += sizeof(uint32);

	return &g_tempStruc;
}

SCENE_STRUC* parseSceneV3(const byte *p) {
	g_tempStruc.defRefer       = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hSceneScript   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hSceneDesc     = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numEntrance    = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hEntrance      = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numCameras     = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hCamera        = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numLights      = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hLight         = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numPoly        = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hPoly          = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numTaggedActor = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hTaggedActor   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.numProcess     = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hProcess       = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hMusicScript   = READ_UINT32(p); p += sizeof(uint32);
	g_tempStruc.hMusicSegment  = READ_UINT32(p); p += sizeof(uint32);
	// Noir copies eight numerator/denominator pairs from scene offset 0x44.
	for (uint i = 0; i < 8; ++i) {
		g_tempStruc.noirParallax[i][0] = READ_UINT32(p); p += sizeof(uint32);
		g_tempStruc.noirParallax[i][1] = READ_UINT32(p); p += sizeof(uint32);
	}
	// All 74 Noir scene files carry a scene chunk of exactly 0x84 bytes: the 17 words
	// above plus the 8 parallax pairs, so no field is left unread.
	debug(1, "Noir scene: entrances=%d cameras=%d lights=%d polys=%d actors=%d processes=%d",
		g_tempStruc.numEntrance, g_tempStruc.numCameras, g_tempStruc.numLights,
		g_tempStruc.numPoly, g_tempStruc.numTaggedActor, g_tempStruc.numProcess);

	return &g_tempStruc;
}

const SCENE_STRUC *GetSceneStruc(const byte *pStruc) {
	memset(&g_tempStruc, 0, sizeof(SCENE_STRUC));

	if (TinselVersion == 3) {
		return parseSceneV3(pStruc);
	} else if (TinselVersion == 2) {
		return parseSceneV2(pStruc);
	} else {
		return parseSceneV1(pStruc);
	}
}

/**
 * Started up for scene script and entrance script.
 */
static void SceneTinselProcess(CORO_PARAM, const void *param) {
	// COROUTINE
	CORO_BEGIN_CONTEXT;
		INT_CONTEXT *pic;
		const TP_INIT *pInit;
		int myEscape;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);

	// get the stuff copied to process when it was created
	_ctx->pInit = (const TP_INIT *)param;
	assert(_ctx->pInit);
	assert(_ctx->pInit->hTinselCode);		// Must have some code to run

	// Handle DW1 introduction skipping
	if (InDw1Intro()) {
		// Record initial escape events so that Escape can be detected after a scene
		if (g_initialMyEscape == 0) {
			g_initialMyEscape = GetEscEvents();
		}
		SCNHANDLE sceneHandle = FROM_32(_ctx->pInit->hTinselCode) & HANDLEMASK;
		if (sceneHandle == _vm->_handle->GetDw1TitleSceneHandle()) {
			// Title screen reached; introduction has ended
			EndDw1Intro();
			_ctx->myEscape = 0;
		} else {
			// Enable Escape mode during introduction
			_ctx->myEscape = GetEscEvents();
		}
	} else {
		_ctx->myEscape = 0;
	}

	_ctx->pic = InitInterpretContext(GS_SCENE,
		FROM_32(_ctx->pInit->hTinselCode),
		(TinselVersion >= 2) ? _ctx->pInit->event : NOEVENT,
		NOPOLY,			// No polygon
		0,				// No actor
		NULL,			// No object
		_ctx->myEscape);
	CORO_INVOKE_1(Interpret, _ctx->pic);

	CORO_END_CODE;
}

/**
 * Start up a SceneTinselProcess() running the scene
 * script for various events.
 */
void SendSceneTinselProcess(TINSEL_EVENT event) {
	SCENE_STRUC	*ss;

	if (g_SceneHandle != 0) {
		ss = (SCENE_STRUC *) FindChunk(g_SceneHandle, CHUNK_SCENE);

		if (ss->hSceneScript) {
			TP_INIT	init;

			init.event = event;
			init.hTinselCode = ss->hSceneScript;

			CoroScheduler.createProcess(PID_TCODE, SceneTinselProcess, &init, sizeof(init));
		}
	}
}


/**
 * Get the SCENE_STRUC
 * Initialize polygons for the scene
 * Initialize the actors for this scene
 * Run the appropriate entrance code (if any)
 * Get the default refer type
 */

static void LoadScene(SCNHANDLE scene, int entry) {
	uint32	i;
	TP_INIT init;
	const SCENE_STRUC	*ss;
	const ENTRANCE_STRUC	*es;

	// Scene handle
	g_SceneHandle = scene;		// Save scene handle in case of Save_Scene()
	_vm->_handle->LockMem(g_SceneHandle); // Make sure scene is loaded
	_vm->_handle->LockScene(g_SceneHandle); // Prevent current scene from being discarded

	if (TinselVersion >= 2) {
		// CdPlay() stuff
		byte *cptr = FindChunk(scene, CHUNK_CDPLAY_FILENUM);
		assert(cptr);
		i = READ_32(cptr);
		assert(i < 512);
		if (TinselVersion == 3 && entry == NO_ENTRY_NUM) {
			// RESTORE skips STARTUP's SET3DPALETTE. Noir stores that palette
			// immediately after the CD number in this scene chunk.
			const byte *sceneData = _vm->_handle->LockMem(scene);
			SCNHANDLE hPalette = (scene & HANDLEMASK) |
				static_cast<SCNHANDLE>(cptr + sizeof(uint32) - sceneData);
			_vm->_spriter->SetPalette(hPalette);
		}
		cptr = FindChunk(scene, CHUNK_CDPLAY_FILENAME);
		assert(cptr);
		_vm->_handle->SetCdPlaySceneDetails((const char *)cptr);
	}

	// Find scene structure
	ss = GetSceneStruc(FindChunk(scene, CHUNK_SCENE));
	assert(ss != NULL);
	if (TinselVersion == 3)
		_vm->_scroll->SetNoirParallax(ss->noirParallax);

	if (TinselVersion >= 2) {
		// Music stuff
		char *cptr = (char *)FindChunk(scene, CHUNK_MUSIC_FILENAME);
		assert(cptr);
		_vm->_pcmMusic->setMusicSceneDetails(FROM_32(ss->hMusicScript), FROM_32(ss->hMusicSegment), cptr);
	}

	if (entry == NO_ENTRY_NUM) {
		// Restoring scene

		// Initialize all the polygons for this scene
		InitPolygons(FROM_32(ss->hPoly), FROM_32(ss->numPoly), true);

		// Initialize the actors for this scene
		_vm->_actor->StartTaggedActors(FROM_32(ss->hTaggedActor), FROM_32(ss->numTaggedActor), false);

		if (TinselVersion >= 2)
			// Returning from cutscene
			SendSceneTinselProcess(RESTORE);

	} else {
		// Genuine new scene

		// Initialize all the polygons for this scene
		InitPolygons(FROM_32(ss->hPoly), FROM_32(ss->numPoly), false);

		// Initialize the actors for this scene
		_vm->_actor->StartTaggedActors(FROM_32(ss->hTaggedActor), FROM_32(ss->numTaggedActor), true);

		// Run the appropriate entrance code (if any)
		es = (const ENTRANCE_STRUC *)_vm->_handle->LockMem(FROM_32(ss->hEntrance));
		for (i = 0; i < FROM_32(ss->numEntrance); i++) {
			if (FROM_32(es->eNumber) == (uint)entry) {
				if (es->hScript) {
					init.event = STARTUP;
					init.hTinselCode = es->hScript;

					CoroScheduler.createProcess(PID_TCODE, SceneTinselProcess, &init, sizeof(init));
				}
				break;
			}

			// Move to next entrance
			if (TinselVersion >= 2)
				++es;
			else
				es = (const ENTRANCE_STRUC *)((const byte *)es + 8);

		}

		if (i == FROM_32(ss->numEntrance))
			error("Non-existent scene entry number");

		if (ss->hSceneScript) {
			init.event = STARTUP;
			init.hTinselCode = ss->hSceneScript;

			CoroScheduler.createProcess(PID_TCODE, SceneTinselProcess, &init, sizeof(init));
		}
	}

	// Default refer type
	SetDefaultRefer(FROM_32(ss->defRefer));

	// Scene's processes
	if (TinselVersion == 3)
		debug(1, "LoadScene: numProcess=%d hProcess=0x%08X", FROM_32(ss->numProcess), FROM_32(ss->hProcess));
	SceneProcesses(FROM_32(ss->numProcess), FROM_32(ss->hProcess));
}


/**
 * Wrap up the last scene.
 */
void EndScene() {
	if (g_SceneHandle != 0) {
		_vm->_handle->UnlockScene(g_SceneHandle);
		g_SceneHandle = 0;
	}

	_vm->_dialogs->killInventory(); // Close down any open inventory

	DropPolygons();		// No polygons
	_vm->_scroll->DropScroll(); // No no-scrolls
	_vm->_bg->DropBackground();	// No background
	DropMovers();		// No moving actors
	_vm->_cursor->DropCursor(); // No cursor
	_vm->_actor->DropActors();      // No actor reels running
	FreeAllTokens();	// No-one has tokens
	FreeMostInterpretContexts();	// Only master script still interpreting

	if (TinselVersion >= 2) {
		SetSysVar(ISV_DIVERT_ACTOR, 0);
		SetSysVar(ISV_GHOST_ACTOR, 0);
		SetSysVar(SV_MinimumXoffset, 0);
		SetSysVar(SV_MaximumXoffset, 0);
		SetSysVar(SV_MinimumYoffset, 0);
		SetSysVar(SV_MaximumYoffset, 0);
		_vm->_font->ResetFontHandles();
		NoSoundReels();
	}

	_vm->_sound->stopAllSamples();		// Kill off any still-running sample
	//_vm->_mixer->stopAll();

	// init the palette manager
	ResetPalAllocator();

	// init the object manager
	KillAllObjects();

	// kill all destructable process
	CoroScheduler.killMatchingProcess(PID_DESTROY, PID_DESTROY);
}

/**
 * Start up the standard stuff for the next scene.
 */

void PrimeScene() {
	SetNoBlocking(false);
	SetSysVar(SYS_SceneFxDimFactor, SysVar(SYS_DefaultFxDimFactor));

	_vm->_cursor->RestartCursor(); // Restart the cursor
	if (TinselVersion <= 1)
		EnableTags();		// Next scene with tags enabled

	CoroScheduler.createProcess(PID_SCROLL, ScrollProcess, NULL, 0);
	CoroScheduler.createProcess(PID_SCROLL, EffectPolyProcess, NULL, 0);

#ifdef DEBUG
	if (g_ShowPosition)
		CoroScheduler.createProcess(PID_POSITION, CursorPositionProcess, NULL, 0);
#endif

	CoroScheduler.createProcess(PID_TAG, TagProcess, NULL, 0);
	CoroScheduler.createProcess(PID_TAG, PointProcess, NULL, 0);

	// init the current background
	_vm->_bg->InitBackground();
}

/**
 * Wrap up the last scene and start up the next scene.
 */

void StartNewScene(SCNHANDLE scene, int entry) {
	EndScene();	// Wrap up the last scene.

	if (TinselVersion >= 2) {
		TouchMoverReels();

		_vm->_handle->LockMem(scene); // Do CD change before PrimeScene
	}

	PrimeScene();	// Start up the standard stuff for the next scene.

	LoadScene(scene, entry);

	g_isViewSet = false;
}

#ifdef DEBUG
/**
 * Sets the ShowPosition flag, causing the cursor position process to be
 * created in each scene.
 */

void setshowpos() {
	g_ShowPosition = true;
}
#endif

/**
 * Return the current scene handle.
 */

SCNHANDLE GetSceneHandle() {
	return g_SceneHandle;
}

/**
 * DoHailScene
 */

void DoHailScene(SCNHANDLE scene) {
	// Find scene structure
	const SCENE_STRUC *ss = GetSceneStruc(FindChunk(scene, CHUNK_SCENE));

	if (ss != NULL && ss->hSceneScript) {
		TP_INIT	init;

		init.event = NOEVENT;
		init.hTinselCode = ss->hSceneScript;

		CoroScheduler.createProcess(PID_SCENE, SceneTinselProcess, &init, sizeof(init));
	}
}

/**
 * WrapScene
 */
void WrapScene() {
	SendSceneTinselProcess(CLOSEDOWN);
}



/**
 * Set parameters for 3D rendering for Noir.
 */
void SetView(int sceneId, int scale) {
	debug("SetView(%d, %d)", sceneId, scale);
	if (TinselVersion == 3 && g_isViewSet && sceneId == SysVar(SV_SPRITER_SCENE_ID) && scale == SysVar(SV_SPRITER_SCALE))
		return;

	SetSysVar(SV_SPRITER_SCALE, scale);
	SetSysVar(SV_USER3 ,0x28);

	if (g_isViewSet) {
		if (TinselVersion == 3) {
			// Noir's SetView ends the old camera's actor reels before
			// the new view's STARTUP events play its authored films.
			for (int actor = 1; actor <= _vm->_actor->GetCount(); ++actor)
				_vm->_actor->dwEndActor(actor);
		}
	} else {
		g_isViewSet = true;
	}

	int i = 0;
	CAMERA_STRUC *pCamera = (CAMERA_STRUC *)_vm->_handle->LockMem(g_tempStruc.hCamera);
	for (i = 0; i < g_tempStruc.numCameras; ++i, ++pCamera) {
		if (sceneId == (int)FROM_32(pCamera->sceneId)) {
			_vm->_spriter->SetCamera(
				FROM_32(pCamera->rotX),
				FROM_32(pCamera->rotY),
				FROM_32(pCamera->rotZ),
				FROM_32(pCamera->posX * SysVar(SV_SPRITER_SCALE)),
				FROM_32(-pCamera->posY * SysVar(SV_SPRITER_SCALE)),
				FROM_32(-pCamera->posZ * SysVar(SV_SPRITER_SCALE)),
				FROM_32(pCamera->aperture)
			);
			SetSysVar(SV_SPRITER_SCENE_ID, sceneId);
			break;
		}
	}

	if (i == g_tempStruc.numCameras) {
		// no suitable camera found — the wharf-left cinematic script
		// requests view 3 (sceneId=3); if the wharf scene has no
		// camera entry for id 3 the spriter camera won't update and
		// the view stays frozen (the user sees this as a "hang").
		// Log the available cameras so we can tell whether it's a
		// missing-entry problem or a never-loaded-cameras problem.
		debug(1, "SetView: camera sceneId %d not found among %d cameras",
			sceneId, g_tempStruc.numCameras);
		if (g_tempStruc.numCameras > 0) {
			CAMERA_STRUC *pDbg = (CAMERA_STRUC *)_vm->_handle->LockMem(g_tempStruc.hCamera);
			debug(1, "SetView: available camera ids:");
			for (int d = 0; d < g_tempStruc.numCameras; ++d, ++pDbg)
				debug(1, "  [%d] sceneId=%d", d, (int)FROM_32(pDbg->sceneId));
		} else {
			debug(1, "SetView: scene has no camera table");
		}
		return;
	}

	LIGHT_STRUC *pLight = (LIGHT_STRUC *)_vm->_handle->LockMem(g_tempStruc.hLight);
	for (i = 0; i < g_tempStruc.numLights; ++i, ++pLight) {
		if (sceneId == (int)FROM_32(pLight->sceneId)) {
			_vm->_spriter->SetLight(2,
				(int32)FROM_32(pLight->posX) * SysVar(SV_SPRITER_SCALE),
				-(int32)FROM_32(pLight->posY) * SysVar(SV_SPRITER_SCALE),
				-(int32)FROM_32(pLight->posZ) * SysVar(SV_SPRITER_SCALE));
			break;
		}
	}

	if (i == g_tempStruc.numLights) {
		_vm->_spriter->SetLight(1, 0, 0, 0);
	}

	// PS1 SetView clears and rebuilds after camera and light selection.
	if (TinselVersion == 3) {
		UpdateGroundPlane(FROM_32(pCamera->posX), FROM_32(pCamera->posY), FROM_32(pCamera->posZ));
		SetNoirViewPolygons(sceneId);
	}
}

// DW1 Introduction Skipping
//
// The DW1 intro has many logos that cannot be skipped with the Escape key.
// Later versions added limited ability to use Escape on some logos, but only 
// after a long delay. Other versions added even more logos.
// We allow users to press Escape during any of these logos to skip straight
// to the title scene. On PSX this is the turtle scene, as they swapped orders.
//
// 1. The title scene handle is detected by name in Handle::SetupHandleTable()
// 2. We assume we are in the DW1 intro until the title scene is reached, or
//    until a game is restored from launcher or the debugger sets a scene.
// 3. We manually enable Escape mode at the start of intro scenes by initializing
//    ctx->myEscape to GetEscEvents() in SceneTinselProcess().
// 4. We detect if Escape was pressed during a previous scene by comparing
//    GetEscEvents() with g_initialMyEscape in SetNewScene().
//    If Escape was pressed, we set the next scene to the title scene.
// 5. We disable the escape opcodes (OP_ESCON, OP_ESCOFF) during the intro,
//    so that the versions that added these calls do not conflict.

/**
 * Returns true if DW1 is in one of its introduction scenes.
 * This allows implementing skipping the entire introduction with the Escape key
 * by initializing ctx->myEscape and ignoring EscapeOn during introduction scenes.
 */
bool InDw1Intro() {
	// Fail-safe: Disable introduction detection if we were
	// unable to detect the DW1 title scene handle.
	return (TinselVersion == 1) && g_dw1Intro &&
		(_vm->_handle->GetDw1TitleSceneHandle() != 0);
}

/**
 * Clears the DW1 introduction flag. Called when the title screen is started,
 * a game is restored, or when loading a scene from the debugger.
 */
void EndDw1Intro() {
	g_dw1Intro = false;
}

/**
 * Resets the DW1 introduction state. Called when restarting the game or
 * destroying the engine.
 */
void ResetDw1Intro() {
	g_dw1Intro = true;
	g_initialMyEscape = 0;
}

/**
 * Returns true if Escape was pressed during the DW1 introduction.
 * Used to override the scene passed by the script to NewScene()
 * with the title scene instead.
 */
bool WasDw1IntroSkipped() {
	return InDw1Intro() && g_initialMyEscape != 0 && g_initialMyEscape != GetEscEvents();
}

} // End of namespace Tinsel
