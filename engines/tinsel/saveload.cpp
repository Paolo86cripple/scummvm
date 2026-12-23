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
 * Save and restore scene and game.
 */

#include "tinsel/actors.h"
#include "tinsel/config.h"
#include "tinsel/dialogs.h"
#include "tinsel/drives.h"
#include "tinsel/dw.h"
#include "tinsel/movers.h"
#include "tinsel/handle.h"
#include "tinsel/film.h"
#include "tinsel/noir/notebook.h"
#include "tinsel/savescn.h"
#include "tinsel/timers.h"
#include "tinsel/tinlib.h"
#include "tinsel/tinsel.h"

#include "common/serializer.h"
#include "common/memstream.h"
#include "common/ptr.h"
#include "common/crc.h"
#include "common/config-manager.h"
#if defined(WIN32)
#include "backends/saves/default/default-saves.h"
// Existing Windows backend rename; no Windows types needed in this engine.
namespace Win32 { bool moveFile(const Common::String &src, const Common::String &dst); }
#endif
#include "common/savefile.h"
#include "common/textconsole.h"
#include "common/translation.h"

#include "gui/message.h"

namespace Tinsel {


/**
 * The current savegame format version.
 * Our save/load system uses an elaborate scheme to allow us to modify the
 * savegame while keeping full backward compatibility, in the sense that newer
 * ScummVM versions always are able to load old savegames.
 * In order to achieve that, we store a version in the savegame files, and whenever
 * the savegame layout is modified, the version is incremented.
 *
 * This roughly works by marking each savegame entry with a range of versions
 * for which it is valid; the save/load code iterates over all entries, but
 * only saves/loads those which are valid for the version of the savegame
 * which is being loaded/saved currently.
 */
#define CURRENT_VER 4
#define NOIR_SAVE_VER 6

//----------------- EXTERN FUNCTIONS --------------------

// in DOS_DW.C
extern bool syncSCdata(Common::Serializer &s, bool apply);

// in PCODE.C
extern void syncGlobInfo(Common::Serializer &s, bool apply);

// in POLYGONS.C
extern void syncPolyInfo(Common::Serializer &s);

extern bool g_ASceneIsSaved;

//----------------- LOCAL DEFINES --------------------

struct SaveGameHeader {
	uint32 id;
	uint32 size;
	uint32 ver;
	char desc[SG_DESC_LEN];
	TimeDate dateTime;
	uint32 playTime;
	bool scnFlag;
	byte language;
	uint16 numInterpreters;			// Savegame version 2 or later only
};

enum {
	DW1_SAVEGAME_ID = 0x44575399,	// = 'DWSc' = "DiscWorld 1 ScummVM"
	DW2_SAVEGAME_ID = 0x44573253,	// = 'DW2S' = "Discworld 2 ScummVM"
	NOIR_SAVEGAME_ID = 0x44573353,	// = 'DW3S' = "Discworld Noir ScummVM"
	SAVEGAME_HEADER_SIZE = 4 + 4 + 4 + SG_DESC_LEN + 7 + 4 + 1 + 1 + 2
};

#define SAVEGAME_ID ((TinselVersion == 3) ? (uint32)NOIR_SAVEGAME_ID : ((TinselVersion == 2) ? (uint32)DW2_SAVEGAME_ID : (uint32)DW1_SAVEGAME_ID))

enum {
	// FIXME: Save file names in ScummVM can be longer than 8.3, overflowing the
	// name field in savedFiles. Raising it to 256 as a preliminary fix.
	FNAMELEN	= 256 // 8.3
};

struct SFILES {
	char	name[FNAMELEN];
	char	desc[SG_DESC_LEN + 2];
	TimeDate dateTime;
};

//----------------- GLOBAL GLOBAL DATA --------------------

int g_thingHeld = 0;
int g_restoreCD = 0;
SRSTATE g_SRstate = SR_IDLE;

//----------------- LOCAL GLOBAL DATA --------------------

// These vars are reset upon engine destruction

static int	g_numSfiles = 0;
static SFILES	g_savedFiles[MAX_SAVED_FILES];

static bool g_NeedLoad = true;

static SAVED_DATA *g_srsd = nullptr;
static int g_RestoreGameNumber = 0;
static char *g_SaveSceneName = nullptr;
static const char *g_SaveSceneDesc = nullptr;
static int *g_SaveSceneSsCount = 0;
static SAVED_DATA *g_SaveSceneSsData = nullptr;	// points to 'SAVED_DATA ssdata[MAX_NEST]'

//------------- SAVE/LOAD SUPPORT METHODS ----------------

void ResetVarsSaveLoad() {
	g_thingHeld = 0;
	g_restoreCD = 0;
	g_SRstate = SR_IDLE;

	g_numSfiles = 0;
	memset(g_savedFiles, 0, sizeof(g_savedFiles));

	g_NeedLoad = true;

	g_srsd = nullptr;
	g_RestoreGameNumber = 0;
	g_SaveSceneName = nullptr;
	g_SaveSceneDesc = nullptr;
	g_SaveSceneSsCount = 0;
	g_SaveSceneSsData = nullptr;
}

void setNeedLoad() {
	g_NeedLoad = true;
}

static void syncTime(Common::Serializer &s, TimeDate &t) {
	s.syncAsUint16LE(t.tm_year);
	s.syncAsByte(t.tm_mon);
	s.syncAsByte(t.tm_mday);
	s.syncAsByte(t.tm_hour);
	s.syncAsByte(t.tm_min);
	s.syncAsByte(t.tm_sec);
}

static bool syncSaveGameHeader(Common::Serializer &s, SaveGameHeader &hdr) {
	s.syncAsUint32LE(hdr.id);
	s.syncAsUint32LE(hdr.size);
	s.syncAsUint32LE(hdr.ver);

	s.syncBytes((byte *)hdr.desc, SG_DESC_LEN);
	hdr.desc[SG_DESC_LEN - 1] = 0;

	syncTime(s, hdr.dateTime);

	if (hdr.ver >= 3)
		s.syncAsUint32LE(hdr.playTime);
	else
		hdr.playTime = 0;

	int tmp = hdr.size - s.bytesSynced();

	// NOTE: We can't use SAVEGAME_ID here when attempting to remove a saved game from the launcher,
	// as there is no TinselEngine initialized then. This means that we can't check if this is a DW1
	// or DW2 savegame in this case, but it doesn't really matter, as the saved game is about to be
	// deleted anyway. Refer to bug #5819.
	bool correctID = _vm ? (hdr.id == SAVEGAME_ID) : (hdr.id == DW1_SAVEGAME_ID || hdr.id == DW2_SAVEGAME_ID || hdr.id == NOIR_SAVEGAME_ID);

	// Perform sanity check
	if (tmp < 0 || !correctID || hdr.ver > (uint32)(hdr.id == NOIR_SAVEGAME_ID ? NOIR_SAVE_VER : CURRENT_VER) || hdr.size > 1024)
		return false;

	if (tmp > 0) {
		// If there's header space left, handling syncing the Scn flag and game language
		s.syncAsByte(hdr.scnFlag);
		s.syncAsByte(hdr.language);
		tmp -= 2;

		if (_vm && s.isLoading()) {
			// If the engine is loaded, ensure the Scn/Gra usage is correct, and it's the correct language
			if ((hdr.scnFlag != ((_vm->getFeatures() & GF_SCNFILES) != 0)) ||
					// Noir's language only selects the text, so a saved game
					// can be loaded whichever language is active
					(TinselVersion != 3 && hdr.language != _vm->_config->_language))
				return false;
		}
	}

	// Handle the number of interpreter contexts that will be saved in the savegame
	if (tmp >= 2) {
		tmp -= 2;
		hdr.numInterpreters = NUM_INTERPRET;
		s.syncAsUint16LE(hdr.numInterpreters);
	} else {
		if(_vm) // See comment above about bug #5819
			hdr.numInterpreters = ((TinselVersion >= 2) ? 70 : 64) - 20;
		else
			hdr.numInterpreters = 50; // This value doesn't matter since the saved game is being deleted.
	}

	if (hdr.id == NOIR_SAVEGAME_ID && (hdr.ver != NOIR_SAVE_VER ||
		(_vm && hdr.numInterpreters != NUM_INTERPRET)))
		return false;

	// Skip over any extra bytes
	s.skip(tmp);
	return true;
}

static void syncSavedMover(Common::Serializer &s, SAVED_MOVER &sm) {
	int i, j;

	s.syncAsUint32LE(sm.bActive);
	s.syncAsSint32LE(sm.actorID);
	s.syncAsSint32LE(sm.objX);
	s.syncAsSint32LE(sm.objY);
	s.syncAsUint32LE(sm.hLastfilm);

	// Sync walk reels
	for (i = 0; i < TOTAL_SCALES; ++i)
		for (j = 0; j < 4; ++j)
			s.syncAsUint32LE(sm.walkReels[i][j]);

	// Sync stand reels
	for (i = 0; i < TOTAL_SCALES; ++i)
		for (j = 0; j < 4; ++j)
			s.syncAsUint32LE(sm.standReels[i][j]);

	// Sync talk reels
	for (i = 0; i < TOTAL_SCALES; ++i)
		for (j = 0; j < 4; ++j)
			s.syncAsUint32LE(sm.talkReels[i][j]);


	if (TinselVersion >= 2) {
		s.syncAsByte(sm.bHidden);

		s.syncAsSint32LE(sm.brightness);
		s.syncAsSint32LE(sm.startColor);
		s.syncAsSint32LE(sm.paletteLength);
	}
	if (TinselVersion == 3) {
		s.syncAsUint32LE(sm.type);
		s.syncAsUint32LE(sm.hModelName);
		s.syncAsUint32LE(sm.hTextureName);
		s.syncAsSint32LE(sm.posX);
		s.syncAsSint32LE(sm.posY);
		s.syncAsSint32LE(sm.posZ);
		s.syncAsSint32LE(sm.dir3D);
		s.syncAsByte(sm.bPos3D);
	}
}

static void syncSavedActor(Common::Serializer &s, SAVED_ACTOR &sa) {
	s.syncAsUint16LE(sa.actorID);
	s.syncAsUint16LE(sa.zFactor);
	s.syncAsUint16LE(sa.bAlive);
	s.syncAsUint16LE(sa.bHidden);
	s.syncAsUint32LE(sa.presFilm);
	s.syncAsUint16LE(sa.presRnum);
	s.syncAsUint16LE(sa.presPlayX);
	s.syncAsUint16LE(sa.presPlayY);
	if (TinselVersion == 3)
		s.syncAsSint16LE(sa.presPlayfield);
}

static void syncNoScrollB(Common::Serializer &s, NOSCROLLB &ns) {
	s.syncAsSint32LE(ns.ln);
	s.syncAsSint32LE(ns.c1);
	s.syncAsSint32LE(ns.c2);
}

static void syncZPosition(Common::Serializer &s, Z_POSITIONS &zp) {
	s.syncAsSint16LE(zp.actor);
	s.syncAsSint16LE(zp.column);
	s.syncAsSint32LE(zp.z);
}

static void syncPolyVolatile(Common::Serializer &s, POLY_VOLATILE &p) {
	s.syncAsByte(p.bDead);
	s.syncAsSint16LE(p.xoff);
	s.syncAsSint16LE(p.yoff);
}

static void syncSoundReel(Common::Serializer &s, SOUNDREELS &sr) {
	s.syncAsUint32LE(sr.hFilm);
	s.syncAsSint32LE(sr.column);
	s.syncAsSint32LE(sr.actorCol);
}

static bool syncSavedData(Common::Serializer &s, SAVED_DATA &sd, int numInterp, int numSystemVars) {
	s.syncAsUint32LE(sd.SavedSceneHandle);
	s.syncAsUint32LE(sd.SavedBgroundHandle);
	for (int i = 0; i < MAX_MOVERS; ++i)
		syncSavedMover(s, sd.SavedMoverInfo[i]);
	for (int i = 0; i < MAX_SAVED_ACTORS; ++i)
		syncSavedActor(s, sd.SavedActorInfo[i]);

	s.syncAsSint32LE(sd.NumSavedActors);
	s.syncAsSint32LE(sd.SavedLoffset);
	s.syncAsSint32LE(sd.SavedToffset);
	for (int i = 0; i < numInterp; ++i)
		sd.SavedICInfo[i].syncWithSerializer(s);
	for (int i = 0; i < MAX_POLY; ++i)
		s.syncAsUint32LE(sd.SavedDeadPolys[i]);
	s.syncAsUint32LE(sd.SavedControl);
	s.syncAsUint32LE(sd.SavedMidi);
	s.syncAsUint32LE(sd.SavedLoop);
	s.syncAsUint32LE(sd.SavedNoBlocking);

	// SavedNoScrollData
	for (int i = 0; i < MAX_VNOSCROLL; ++i)
		syncNoScrollB(s, sd.SavedNoScrollData.NoVScroll[i]);
	for (int i = 0; i < MAX_HNOSCROLL; ++i)
		syncNoScrollB(s, sd.SavedNoScrollData.NoHScroll[i]);
	s.syncAsUint32LE(sd.SavedNoScrollData.NumNoV);
	s.syncAsUint32LE(sd.SavedNoScrollData.NumNoH);

	// Tinsel 2 fields
	if (TinselVersion >= 2) {
		// SavedNoScrollData
		s.syncAsUint32LE(sd.SavedNoScrollData.xTrigger);
		s.syncAsUint32LE(sd.SavedNoScrollData.xDistance);
		s.syncAsUint32LE(sd.SavedNoScrollData.xSpeed);
		s.syncAsUint32LE(sd.SavedNoScrollData.yTriggerTop);
		s.syncAsUint32LE(sd.SavedNoScrollData.yTriggerBottom);
		s.syncAsUint32LE(sd.SavedNoScrollData.yDistance);
		s.syncAsUint32LE(sd.SavedNoScrollData.ySpeed);

		for (int i = 0; i < NUM_ZPOSITIONS; ++i)
			syncZPosition(s, sd.zPositions[i]);
		s.syncBytes(sd.savedActorZ, MAX_SAVED_ACTOR_Z);
		for (int i = 0; i < MAX_POLY; ++i)
			syncPolyVolatile(s, sd.SavedPolygonStuff[i]);
		for (int i = 0; i < 3; ++i)
			s.syncAsUint32LE(sd.SavedTune[i]);
		s.syncAsByte(sd.bTinselDim);
		s.syncAsSint32LE(sd.SavedScrollFocus);
		for (int i = 0; i < numSystemVars; ++i)
			s.syncAsSint32LE(sd.SavedSystemVars[i]);

		int numReels = s.getVersion() >= 4 ? MAX_SOUNDREELS : 5;
		for (int i = 0; i < numReels; ++i)
			syncSoundReel(s, sd.SavedSoundReels[i]);
		// For old saves we zero the remaining sound reels
		if (s.isLoading() && numReels < MAX_SOUNDREELS) {
			const auto reelSize = sizeof sd.SavedSoundReels[0];
			memset(&sd.SavedSoundReels[numReels], 0, reelSize * (MAX_SOUNDREELS - numReels));
		}
	}

	if (TinselVersion == 3 && s.isLoading()) {
		if (sd.NumSavedActors < 0 || sd.NumSavedActors > MAX_SAVED_ACTORS ||
			sd.SavedNoScrollData.NumNoV > MAX_VNOSCROLL || sd.SavedNoScrollData.NumNoH > MAX_HNOSCROLL ||
			!_vm->_handle->IsValidSaveHandle(sd.SavedSceneHandle) ||
			!_vm->_handle->IsValidSaveHandle(sd.SavedBgroundHandle))
			return false;
		if (sd.SavedSystemVars[SV_SPRITER_OVERLAY] &&
			!_vm->_handle->IsValidSaveHandle(sd.SavedSystemVars[SV_SPRITER_OVERLAY]))
			return false;
		for (int i = 0; i < MAX_MOVERS; ++i) {
			const SAVED_MOVER &m = sd.SavedMoverInfo[i];
			if (!m.bActive)
				continue;
			if (m.actorID <= 0 || m.actorID > _vm->_actor->GetCount() ||
				(m.type != MOVER_2D && m.type != MOVER_3D))
				return false;
			if (m.type == MOVER_3D && (!_vm->_handle->IsValidSaveHandle(m.hModelName) ||
				!_vm->_handle->IsValidSaveHandle(m.hTextureName) || m.dir3D < 0 || m.dir3D > 4095))
				return false;
			if (m.hLastfilm && !_vm->_handle->IsValidSaveHandle(m.hLastfilm))
				return false;
		}
		for (int i = 0; i < sd.NumSavedActors; ++i) {
			const SAVED_ACTOR &a = sd.SavedActorInfo[i];
			if (a.actorID <= 0 || a.actorID > _vm->_actor->GetCount())
				return false;
			if (a.presPlayfield < 0 || a.presPlayfield > FIELD_STATUS)
				return false;
			if (a.presFilm) {
				if (!_vm->_handle->IsValidSaveFilm(a.presFilm, a.presRnum))
					return false;
			}
		}
		for (int i = 0; i < numInterp; ++i) {
			const INT_CONTEXT &ic = sd.SavedICInfo[i];
			if (ic.GSort == GS_NONE)
				continue;
			if (ic.GSort < GS_ACTOR || ic.GSort > GS_GPROCESS ||
				ic.sp < 0 || ic.sp >= PCODE_STACK_SIZE || ic.bp < 0 || ic.bp >= PCODE_STACK_SIZE ||
				ic.ip < 0 || !_vm->_handle->IsValidSaveHandle(ic.hCode, (uint32)ic.ip + 1) ||
				ic.event < NOEVENT || ic.event > PROV_WALKTO)
				return false;
		}
		for (int i = 0; i < MAX_SOUNDREELS; ++i)
			if (sd.SavedSoundReels[i].hFilm && !_vm->_handle->IsValidSaveHandle(sd.SavedSoundReels[i].hFilm))
				return false;
	}
	return true;
}

/**
 * Compare two TimeDate structs to see which one was earlier.
 * Returns 0 if they are equal, a negative value if a is lower / first, and
 * a positive value if b is lower / first.
 */
static int cmpTimeDate(const TimeDate &a, const TimeDate &b) {
	int tmp;

	#define CMP_ENTRY(x) tmp = a.x - b.x; if (tmp != 0) return tmp

	CMP_ENTRY(tm_year);
	CMP_ENTRY(tm_mon);
	CMP_ENTRY(tm_mday);
	CMP_ENTRY(tm_hour);
	CMP_ENTRY(tm_min);
	CMP_ENTRY(tm_sec);

	#undef CMP_ENTRY

	return 0;
}

/**
 * Compute a list of all available saved game files.
 * Store the file details, ordered by time, in savedFiles[] and return
 * the number of files found.
 */
int getList(Common::SaveFileManager *saveFileMan, const Common::String &target) {
	// No change since last call?
	// TODO/FIXME: Just always reload this data? Be careful about slow downs!!!
	if (!g_NeedLoad)
		return g_numSfiles;

	int i;

	const Common::String pattern = target +  ".???";
	Common::StringArray files = saveFileMan->listSavefiles(pattern);

	g_numSfiles = 0;

	for (Common::StringArray::const_iterator file = files.begin(); file != files.end(); ++file) {
		if (g_numSfiles >= MAX_SAVED_FILES)
			break;

		const Common::String &fname = *file;
		Common::InSaveFile *f = saveFileMan->openForLoading(fname);
		if (f == NULL) {
			continue;
		}

		// Try to load save game header
		Common::Serializer s(f, 0);
		SaveGameHeader hdr;
		bool validHeader = syncSaveGameHeader(s, hdr);
		delete f;
		if (!validHeader) {
			continue;	// Invalid header, or savegame too new -> skip it
			// TODO: In SCUMM, we still show an entry for the save, but with description
			// "incompatible version".
		}

		i = g_numSfiles;
#ifndef DISABLE_SAVEGAME_SORTING
		for (i = 0; i < g_numSfiles; i++) {
			if (cmpTimeDate(hdr.dateTime, g_savedFiles[i].dateTime) > 0) {
				Common::copy_backward(&g_savedFiles[i], &g_savedFiles[g_numSfiles], &g_savedFiles[g_numSfiles + 1]);
				break;
			}
		}
#endif

		Common::strlcpy(g_savedFiles[i].name, fname.c_str(), FNAMELEN);
		Common::strlcpy(g_savedFiles[i].desc, hdr.desc, SG_DESC_LEN);
		g_savedFiles[i].dateTime = hdr.dateTime;

		++g_numSfiles;
	}

	// Next getList() needn't do its stuff again
	g_NeedLoad = false;

	return g_numSfiles;
}

int getList() {
	// No change since last call?
	// TODO/FIXME: Just always reload this data? Be careful about slow downs!!!
	if (!g_NeedLoad)
		return g_numSfiles;

	return getList(_vm->getSaveFileMan(), _vm->getTargetName());
}

char *ListEntry(int i, letype which) {
	if (i == -1)
		i = g_numSfiles;

	assert(i >= 0);

	if (i < g_numSfiles)
		return which == LE_NAME ? g_savedFiles[i].name : g_savedFiles[i].desc;
	else
		return NULL;
}

static bool DoSync(Common::Serializer &s, int numInterp, int numSystemVars, bool apply = true) {
	int sg = 0;
	int restoreCD = g_restoreCD;
	if (TinselVersion >= 2) {
		if (s.isSaving())
			restoreCD = GetCurrentCD();
		if (s.isSaving() && apply)
			g_restoreCD = restoreCD;
		s.syncAsSint16LE(restoreCD);
		if (s.isLoading() && apply) {
			g_restoreCD = restoreCD;
			_vm->_dialogs->holdItem(INV_NOICON);
		}
	}
	Common::ScopedPtr<SAVED_DATA> staged(apply ? nullptr : new SAVED_DATA());
	if (!syncSavedData(s, apply ? *g_srsd : *staged, numInterp, numSystemVars))
		return false;
	syncGlobInfo(s, apply);
	if (!_vm->_dialogs->syncInvInfo(s, apply))
		return false;
	if (s.isSaving())
		sg = _vm->_dialogs->whichItemHeld();
	s.syncAsSint32LE(sg);
	if (s.isLoading()) {
		if (TinselVersion == 3 && sg != INV_NOICON && !_vm->_dialogs->getIsInvObject(sg))
			return false;
		if (apply) {
			if (TinselVersion >= 2)
				g_thingHeld = sg;
			else
				_vm->_dialogs->holdItem(sg);
		}
	}
	syncTimerInfo(s, apply);
	if (TinselVersion <= 1)
		syncPolyInfo(s);
	if (!syncSCdata(s, apply))
		return false;
	int count = *g_SaveSceneSsCount;
	s.syncAsSint32LE(count);
	if (TinselVersion == 3 && (count < 0 || count > MAX_SAVED_SCENE_NEST))
		return false;
	if (s.isLoading() && apply)
		*g_SaveSceneSsCount = count;
	for (int i = 0; i < count; ++i)
		if (!syncSavedData(s, apply ? g_SaveSceneSsData[i] : *staged, numInterp, numSystemVars))
			return false;
	if (apply && (count || TinselVersion == 3))
		g_ASceneIsSaved = count != 0;
	if (TinselVersion <= 1)
		_vm->_actor->syncAllActorsAlive(s);
	if (TinselVersion == 3 && !_vm->_notebook->sync(s, apply))
		return false;
	return true;
}

#ifdef ENABLE_EVENTRECORDER
void DebugNoirSaveState() {
	Common::MemoryWriteStreamDynamic globals(DisposeAfterUse::YES), book(DisposeAfterUse::YES);
	Common::Serializer gs(nullptr, &globals), bs(nullptr, &book);
	syncGlobInfo(gs, false);
	_vm->_notebook->sync(bs, false);
	debug(1, "noirinputstate: held %d topic %d topic_event %d inventory %d",
		_vm->_dialogs->whichItemHeld(), _vm->_dialogs->getIcon(),
		_vm->_dialogs->isNoirTopicEvent(), _vm->_dialogs->whichInventoryOpen());
	debug(1, "noirglobals: [0]=%d [21]=%d [22]=%d [23]=%d [24]=%d",
		GetGlobal(0), GetGlobal(21), GetGlobal(22), GetGlobal(23), GetGlobal(24));
	debug(1, "noirsavestate: globals %d crc %08X notebook bytes %u crc %08X sailorsthere %d",
		GetGlobalCount(), Common::CRC32().crcFast(globals.getData(), (int)globals.size()),
		(uint)book.size(), Common::CRC32().crcFast(book.getData(), (int)book.size()), GetGlobal(754));
	SAVED_MOVER movers[MAX_MOVERS] = {};
	SaveMovers(movers);
	for (int i = 0; i < MAX_MOVERS; ++i)
		if (movers[i].bActive)
			debug(1, "noirsavemover: actor %d type %d model %08X texture %08X pos3D (%d,%d,%d) dir %d valid %d hidden %d",
				movers[i].actorID, movers[i].type, movers[i].hModelName, movers[i].hTextureName,
				movers[i].posX, movers[i].posY, movers[i].posZ, movers[i].dir3D, movers[i].bPos3D, movers[i].bHidden);
	SAVED_ACTOR actors[MAX_SAVED_ACTORS] = {};
	const int count = _vm->_actor->SaveActors(actors);
	for (int i = 0; i < count; ++i)
		debug(1, "noirsaveactor: actor %d film %08X field %d hidden %d at (%d,%d)",
			actors[i].actorID, actors[i].presFilm, actors[i].presPlayfield, actors[i].bHidden,
			actors[i].presPlayX, actors[i].presPlayY);
}
#endif

// Noir files have their own bounded envelope. Preflight reads into locals using
// the same serializers; globals, inventory and scene data are applied only after
// CRC, EOF, handle and count validation succeeds.
static bool readNoirPayload(Common::InSaveFile &file, Common::Array<byte> &payload) {
	const uint32 size = file.readUint32LE();
	const uint32 crc = file.readUint32LE();
	const uint32 limit = (uint32)sizeof(SAVED_DATA) * (MAX_SAVED_SCENE_NEST + 1) +
		(uint32)GetGlobalCount() * 4 + 65536;
	if (file.err() || size > limit || file.size() - file.pos() != (int64)size + 4)
		return false;
	payload.resize(size);
	if (file.read(payload.data(), size) != size || file.readUint32LE() != 0xFEEDFACE || file.err())
		return false;
	return Common::CRC32().crcFast(payload.data(), (int)size) == crc;
}

static bool validateNoirPayload(const Common::Array<byte> &payload, const SaveGameHeader &hdr) {
	Common::MemoryReadStream input(payload.data(), payload.size());
	Common::Serializer validation(&input, nullptr);
	validation.setVersion(hdr.ver);
	return DoSync(validation, hdr.numInterpreters, SV_TOPVALID, false) &&
		!input.err() && !input.eos() && input.pos() == input.size();
}

static void noirSaveError(const Common::U32String &message) {
	// Existing timed GUI notification also returns to play after an I/O error.
	GUI::TimedMessageDialog dialog(message, 2000);
	dialog.runModal();
}

#ifdef ENABLE_EVENTRECORDER
class NoirFailingSaveStream : public Common::WriteStream {
	Common::OutSaveFile *_file;
	Common::String _mode;
	bool _failed = false;
public:
	NoirFailingSaveStream(Common::OutSaveFile *file, const Common::String &mode) : _file(file), _mode(mode) {}
	~NoirFailingSaveStream() override { delete _file; }
	bool err() const override { return _failed || _file->err(); }
	void clearErr() override { _failed = false; _file->clearErr(); }
	int64 pos() const override { return _file->pos(); }
	uint32 write(const void *data, uint32 size) override {
		if (_mode == "write" && _file->pos() >= SAVEGAME_HEADER_SIZE) {
			_failed = true;
			return 0;
		}
		return _file->write(data, size);
	}
	void finalize() override {
		_file->finalize();
		if (_mode == "finalize")
			_failed = true;
	}
};
#endif

static Common::String unusedSaveName(const Common::String &base) {
	Common::String name = base;
	for (uint i = 1; _vm->getSaveFileMan()->exists(name); ++i)
		name = Common::String::format("%s-%u", base.c_str(), i);
	return name;
}

static bool doSaveNoir(const SaveGameHeader &header) {
	auto *manager = _vm->getSaveFileMan();
	const Common::String destination = g_SaveSceneName;
	Common::String backup;
	// Keep the exact previous file bytes recoverable before even writing staging.
	if (manager->exists(destination)) {
		backup = unusedSaveName(destination + ".previous");
		Common::ScopedPtr<Common::InSaveFile> old(manager->openRawFile(destination));
		Common::ScopedPtr<Common::OutSaveFile> copy(manager->openForSaving(backup, false));
		if (!old || !copy)
			return false;
		byte block[4096];
		while (old->pos() < old->size()) {
			const uint32 amount = old->read(block, sizeof(block));
			if (!amount || copy->write(block, amount) != amount)
				return false;
		}
		copy->finalize();
		if (old->err() || copy->err())
			return false;
		debug(1, "Noir save: retained prior raw bytes %s", backup.c_str());
	}
	Common::MemoryWriteStreamDynamic payload(DisposeAfterUse::YES);
	Common::Serializer body(nullptr, &payload);
	body.setVersion(header.ver);
	if (!DoSync(body, header.numInterpreters, SV_TOPVALID))
		return false;
	const Common::String staging = unusedSaveName(destination + ".staging");
	Common::OutSaveFile *output = manager->openForSaving(staging, false);
	if (!output)
		return false;
#ifdef ENABLE_EVENTRECORDER
	const Common::String failure = ConfMan.hasKey("noir_test_save_failure") ? ConfMan.get("noir_test_save_failure") : "";
	if (failure == "write" || failure == "finalize") {
		debug(1, "Noir save test: injected %s stream error", failure.c_str());
		output = new Common::OutSaveFile(new NoirFailingSaveStream(output, failure));
	}
#endif
	SaveGameHeader hdr = header;
	Common::Serializer outHeader(nullptr, output);
	bool ok = syncSaveGameHeader(outHeader, hdr);
	output->writeUint32LE(payload.size());
	output->writeUint32LE(Common::CRC32().crcFast(payload.getData(), (int)payload.size()));
	ok = output->write(payload.getData(), payload.size()) == payload.size() && ok;
	output->writeUint32LE(0xFEEDFACE);
	ok = !output->err() && ok;
	output->finalize();
	ok = !output->err() && ok;
	delete output;
	if (!ok)
		return false;
	// Reopen and preflight the completed staging file before replacing the slot.
	Common::ScopedPtr<Common::InSaveFile> check(manager->openForLoading(staging));
	if (!check)
		return false;
	Common::Serializer inHeader(check.get(), nullptr);
	Common::Array<byte> verified;
	if (!syncSaveGameHeader(inHeader, hdr) || !readNoirPayload(*check, verified) ||
		!validateNoirPayload(verified, hdr))
		return false;
	check.reset();
#if defined(WIN32)
	// Existing Windows backend uses MoveFileEx(REPLACE_EXISTING), after finalize.
	// The old slot is untouched on ordinary rename failure; backup is retained.
	ok = Win32::moveFile(DefaultSaveFileManager::concatWithSavesPath(staging).toString(Common::Path::kNativeSeparator),
		DefaultSaveFileManager::concatWithSavesPath(destination).toString(Common::Path::kNativeSeparator));
#else
	// The generic rename does not replace an existing file. The previous bytes
	// were copied to the backup above, so the old slot can be removed first and
	// put back from the backup if the rename fails.
	if (manager->exists(destination) && !backup.empty() && !manager->removeSavefile(destination)) {
		ok = false;
	} else {
		ok = manager->renameSavefile(staging, destination, false);
		if (!ok && !backup.empty() && !manager->exists(destination))
			manager->renameSavefile(backup, destination, false);
	}
#endif
	Common::StringArray locked;
	manager->updateSavefilesList(locked);
	if (manager != g_system->getSavefileManager())
		g_system->getSavefileManager()->updateSavefilesList(locked);
	if (ok && !backup.empty())
		manager->removeSavefile(backup); // The new slot is in place: drop the copy of the old one
	if (ok)
		debug(1, "Noir save: committed %s scene %08X view %d mover (%d,%d) payload %u",
			destination.c_str(), g_srsd->SavedSceneHandle, g_srsd->SavedSystemVars[SV_SPRITER_SCENE_ID],
			g_srsd->SavedMoverInfo[0].objX, g_srsd->SavedMoverInfo[0].objY, (uint)payload.size());
	return ok;
}

/**
 * DoRestore
 */
static bool DoRestore() {
	Common::InSaveFile *f =  _vm->getSaveFileMan()->openForLoading(g_savedFiles[g_RestoreGameNumber].name);

	if (f == NULL) {
		if (TinselVersion == 3) {
			warning("Noir load rejected before state mutation: missing file");
			noirSaveError(_("Failed to load saved game from file."));
		}
		return false;
	}

	Common::Serializer s(f, 0);
	SaveGameHeader hdr;
	if (!syncSaveGameHeader(s, hdr)) {
		delete f;	// Invalid header, or savegame too new -> skip it
		if (TinselVersion == 3) {
			warning("Noir load rejected before state mutation: invalid header");
			noirSaveError(_("Failed to load saved game from file."));
		}
		return false;
	}

	if (TinselVersion == 3) {
		Common::Array<byte> payload;
		const bool valid = readNoirPayload(*f, payload) && validateNoirPayload(payload, hdr);
		delete f;
		if (!valid) {
			warning("Noir load rejected before state mutation: invalid payload");
			noirSaveError(_("Failed to load saved game from file."));
			return false;
		}
		Common::MemoryReadStream input(payload.data(), payload.size());
		Common::Serializer restore(&input, nullptr);
		restore.setVersion(hdr.ver);
		if (!DoSync(restore, hdr.numInterpreters, SV_TOPVALID))
			return false;
		_vm->setTotalPlayTime(hdr.playTime);
		debug(1, "Noir load: validated/restored %s scene %08X view %d mover (%d,%d)",
			g_savedFiles[g_RestoreGameNumber].name, g_srsd->SavedSceneHandle,
			g_srsd->SavedSystemVars[SV_SPRITER_SCENE_ID], g_srsd->SavedMoverInfo[0].objX, g_srsd->SavedMoverInfo[0].objY);
		return true;
	}

	s.setVersion(hdr.ver);
	if (hdr.ver >= 3)
		_vm->setTotalPlayTime(hdr.playTime);
	else
		_vm->setTotalPlayTime(0);

	// Load in the data. For older savegame versions, we potentially need to load the data twice, once
	// for pre 1.5 savegames, and if that fails, a second time for 1.5 savegames
	int numInterpreters = hdr.numInterpreters;
	int32 currentPos = f->pos();
	int numberOfTries = ((hdr.ver >= 2) ? 1 : 2);
	int numSystemVars = SV_TOPVALID; // Appropriate for both Noir and DW2
	for (int tryNumber = 0; tryNumber < numberOfTries; ++tryNumber) {
		if (tryNumber == 1) {
			f->seek(currentPos);
			// If it's the second loop iteration, try with the 1.5 savegame number of interpreter contexts
			if (hdr.ver < 2) {
				numInterpreters = 80;
			}
		}

		// Load the savegame data
		bool successfullSync = DoSync(s, numInterpreters, numSystemVars);

		uint32 id = f->readSint32LE();

		int remaining = f->size() - f->pos();
		// BUG #13897: Older savegames won't run on ScummVM 2.6.x
		// The reason being that the system vars for Noir were added increasing the SV_TOPVALID value,
		// which also affected DW2 unintentionally, creating some v3 savegames that had additional data
		// stored there. To properly load these savegames, we'll have to try again, with the knowledge
		// that we have to skip this data.
		if (hdr.id == DW2_SAVEGAME_ID && hdr.ver == 3 && remaining != 0) {
			if (tryNumber == 0) {
				numberOfTries++;
				// Make the second attempt read the Noir amount of sys-vars, so that the problematic
				// savegames can be loaded.
				numSystemVars = SV_TOPVALID_T3;
			}
			continue;
		}

		if (successfullSync) {
			if (id != (uint32)0xFEEDFACE) {
				error("Incompatible saved game");
			}

			// Data load was successful (or likely), so break out of loop
			break;
		}
	}

	int remainingBytes = f->size() - f->pos();
	if (remainingBytes != 0) {
		error("%d bytes of savegame not read", remainingBytes);
	}
	bool failed = (f->eos() || f->err());

	delete f;

	if (failed) {
		GUI::MessageDialog dialog(_("Failed to load saved game from file."));
		dialog.runModal();
	}

	return !failed;
}

static void SaveFailure(Common::OutSaveFile *f) {
	if (f) {
		delete f;
		_vm->getSaveFileMan()->removeSavefile(g_SaveSceneName);
	}
	g_SaveSceneName= nullptr;	// Invalidate save name
	GUI::MessageDialog dialog(_("Failed to save game to file."));
	dialog.runModal();
}

/**
 * DoSave
 */
static void DoSave() {
	Common::OutSaveFile *f;
	char tmpName[FNAMELEN];

	// Next getList() must do its stuff again
	g_NeedLoad = true;

	if (g_SaveSceneName == NULL) {
		// Generate a new unique save name
		int	i;
		int	ano = 1;	// Allocated number

		while (1) {
			Common::String fname = _vm->getSavegameFilename(ano);
			Common::strlcpy(tmpName, fname.c_str(), FNAMELEN);

			for (i = 0; i < g_numSfiles; i++)
				if (!strcmp(g_savedFiles[i].name, tmpName))
					break;

			if (i == g_numSfiles && (TinselVersion != 3 || !_vm->getSaveFileMan()->exists(fname)))
				break;
			ano++;
		}

		g_SaveSceneName = tmpName;
	}


	if (g_SaveSceneDesc[0] == 0)
		g_SaveSceneDesc = "unnamed";

	// Write out a savegame header
	SaveGameHeader hdr;
	hdr.id = SAVEGAME_ID;
	hdr.size = SAVEGAME_HEADER_SIZE;
	hdr.ver = TinselVersion == 3 ? NOIR_SAVE_VER : CURRENT_VER;
	memset(hdr.desc, 0, SG_DESC_LEN);
	Common::strlcpy(hdr.desc, g_SaveSceneDesc, SG_DESC_LEN);
	g_system->getTimeAndDate(hdr.dateTime);
	hdr.playTime = _vm->getTotalPlayTime();
	hdr.scnFlag = _vm->getFeatures() & GF_SCNFILES;
	hdr.language = _vm->_config->_language;
	hdr.numInterpreters = NUM_INTERPRET;
	if (TinselVersion == 3) {
		if (!doSaveNoir(hdr)) {
			warning("Noir save failed; destination and retained prior bytes were not deleted");
			noirSaveError(_("Failed to save game to file."));
		}
		g_SaveSceneName = nullptr;
		return;
	}

	f = _vm->getSaveFileMan()->openForSaving(g_SaveSceneName);
	Common::Serializer s(0, f);

	if (f == NULL) {
		SaveFailure(f);
		return;
	}


	if (!syncSaveGameHeader(s, hdr) || f->err()) {
		SaveFailure(f);
		return;
	}

	s.setVersion(hdr.ver);
	DoSync(s, hdr.numInterpreters, SV_TOPVALID);

	// Write out the special Id for Discworld savegames
	f->writeUint32LE(0xFEEDFACE);
	if (f->err()) {
		SaveFailure(f);
		return;
	}

	f->finalize();
	delete f;
	g_SaveSceneName= nullptr;	// Invalidate save name
}

/**
 * ProcessSRQueue
 */
void ProcessSRQueue() {
	switch (g_SRstate) {
	case SR_DORESTORE:
		// Clear the DW1 flag used for implementing introduction skipping.
		// This restore may have come from the ScummVM GMM or launcher.
		EndDw1Intro();

		if (DoRestore()) {
			DoRestoreScene(g_srsd, false);
		}
		g_SRstate = SR_IDLE;
		break;

	case SR_DOSAVE:
		DoSave();
		g_SRstate = SR_IDLE;
		break;
	default:
		break;
	}
}


void RequestSaveGame(char *name, char *desc, SAVED_DATA *sd, int *pSsCount, SAVED_DATA *pSsData) {
	assert(g_SRstate == SR_IDLE);

	g_SaveSceneName = name;
	g_SaveSceneDesc = desc;
	g_SaveSceneSsCount = pSsCount;
	g_SaveSceneSsData = pSsData;
	g_srsd = sd;
	g_SRstate = SR_DOSAVE;
}

void RequestRestoreGame(int num, SAVED_DATA *sd, int *pSsCount, SAVED_DATA *pSsData) {
	if (TinselVersion >= 2) {
		if (num == -1)
			return;
		else if (num == -2) {
			// From CD change for restore
			num = g_RestoreGameNumber;
		}
	}

	assert(num >= 0);

	g_RestoreGameNumber = num;
	g_SaveSceneSsCount = pSsCount;
	g_SaveSceneSsData = pSsData;
	g_srsd = sd;
	g_SRstate = SR_DORESTORE;
}

/**
 * Returns the index of the most recently saved savegame. This will always be
 * the file at the first index, since the list is sorted by date/time
 */
int NewestSavedGame() {
	int numFiles = getList();

	return (numFiles == 0) ? -1 : 0;
}

} // End of namespace Tinsel
