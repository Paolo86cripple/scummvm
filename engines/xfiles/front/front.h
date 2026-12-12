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
 * Portions ported from Shiloh (https://github.com/Asterber/shiloh, commit e3dfde0),
 * Copyright (c) 2026 The Shiloh contributors, licensed MIT OR Apache-2.0.
 * See engines/xfiles/SHILOH-LICENSE-MIT.txt. Changed: translated from Rust to C++ for ScummVM.
 */

#ifndef XFILES_FRONT_FRONT_H
#define XFILES_FRONT_FRONT_H

#include "common/path.h"
#include "common/ptr.h"
#include "common/stream.h"
#include "xfiles/front/altkeys.h"
#include "xfiles/front/cursor.h"
#include "xfiles/front/intro.h"
#include "xfiles/front/light.h"
#include "xfiles/front/menu.h"
#include "xfiles/front/ui.h"
#include "xfiles/hdb.h"
#include "xfiles/media/audio.h"
#include "xfiles/media/captions.h"
#include "xfiles/media/lang.h"
#include "xfiles/media/media.h"
#include "xfiles/media/pict.h"
#include "xfiles/media/subs.h"
#include "xfiles/save.h"
#include "xfiles/world/langlayout.h"
#include "xfiles/world/run.h"
#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `front/mod.rs`: the front-end layer without a window: a Session = core runner + media clock + frame
 * composition (640×480 RGB24) + hit-testing. Shiloh's SDL binary and headless smoke use the same code (here: the
 * ScummVM engine). Nothing here decides game logic: what is shown is the runner's background / playing asset /
 * clickables, input goes to `Runner::click`.
 *
 * Display assumptions (not traced, see RE_NOTES §8 "Media"): the 600×240 movie is drawn at (20, 90); region rects are
 * (x1, y1, x2, y2) screen pixels.
 *
 * The `Session` methods of every front/ *.rs file are declared here (grouped; the group comment names the .cpp).
 * Renamed (clashes in namespace XFiles): `Cue` -> AudioCue (media/captions.h has the SubRip `Cue`, Rust's `SubCue`),
 * `Step` -> SmokeStep (world/h76.h has a Step), `VIEW_X` / `VIEW_Y` -> MOVIE_X / MOVIE_Y, `SCREEN_W` = world/dbox.h's;
 * Session fields that share a method's name get a `_` prefix
 * (`_overlay`, `_slotLang`, `_langRelocs`), `template` (a C++ keyword) -> `_template`.
 * Not ported: `trace_route`, `trace_route_with`, `route_fo009_core`, `route_fo009` (they need `crate::replay`).
 */

/** H402: Shiloh `save::Slots` — not ported by save.h (file system), so it is declared here and implemented in
 * front.cpp on ScummVM's savefile manager: 3 slot names (Rust: `<dir>/slots.txt`, one line per slot; here the savefile
 * `<dir>slots.txt`) and the saves `<dir><name>.x` (savefiles; `dir` is the savefile name prefix, e.g. the target +
 * "-"). A slot's "path" is its savefile name as a Common::Path (Session::loadReq, HostReq::Load). The original: the save
 * screen has 3 slots whose names live in the preferences (16 bytes per slot); a slot whose `<name>.x` file is missing
 * shows empty (the screen clears it, FUN_00515dd0); a save writes `<name>.x` next to XFiles.exe. */
struct Slots {
	Common::String dir;
	Arr<Common::String, 3> names;

	bool operator==(const Slots &o) const { return dir == o.dir && names == o.names; }
	/** Read the slot names; a name without its file is cleared (FUN_00515dd0). */
	static Slots open(const Common::String &dir);
	/** The save of slot `slot` (None: empty / out of range). */
	Opt<Common::Path> path(uint slot) const;
	/** Store `bytes` as slot `slot` named `name` (saveSanitize(); empty name / slot ≥ 3: an error); a typed name that
	 * another slot holds is dropped from that slot (FUN_00516ae0: one file, one slot); the slot list is saved. `out` =
	 * the save written. */
	bool store(uint slot, const Common::String &name, const Bytes &bytes, Common::Path &out, Common::String *err = nullptr);
};

/** Rust `front::SCREEN_W` (640) is world/dbox.h's SCREEN_W (the same value, int32 there); SCREEN_H likewise int32. */
const int32 SCREEN_H = 480;
/** top-left of the movie area (hypothesis: centred horizontally in the 640-wide view band y 90..330) — Rust
 * `front::VIEW_X` / `VIEW_Y` (world/dbox.h has a VIEW_X) */
const int32 MOVIE_X = 20;
const int32 MOVIE_Y = 90;
/** media whose length cannot be read (no file, not a QuickTime movie): assumed duration */
const uint64 DEFAULT_MEDIA_MS = 3000;
/** H1561: how long a played still (a navN.nmv frame) shows — the player's 0xbb8 timer */
const uint64 STILL_MS = 3000;
/** H1813 (port choice: the original's repeat rate of a held box arrow is not decoded — FUN_004823a0 runs from a vtable
 * slot whose caller is not found): the first repeat after 250 ms, then every 100 ms — the HDB's own held computer
 * arrows' timers (H1814: 0xfa then 0x64 ms, e.g. trigger 0xd99e / 0x103a1) */
const uint64 SCROLL_REPEAT_FIRST_MS = 250;
const uint64 SCROLL_REPEAT_MS = 100;
/** byte budget of the decoded-sound cache (Session::sound) */
const uint SOUND_CACHE_BYTES = 192 << 20;

/** A sound that should be playing (Session::audioCues): `pcm` frames `start..end`, now at `pos`. Rust `front::Cue`. */
struct AudioCue {
	uint32 asset;
	Common::SharedPtr<Pcm> pcm;
	uint pos;
	uint start;
	uint end;
	bool looped;
	AudioCue() : asset(0), pos(0), start(0), end(0), looped(false) {}
};

/** Session::regionPicturesOf's entry — Rust's tuple (x, y, asset, owner class). */
struct RegionPicture {
	int32 x;
	int32 y;
	uint32 asset;
	uint32 cls;
	RegionPicture() : x(0), y(0), asset(0), cls(0) {}
	RegionPicture(int32 x_, int32 y_, uint32 a, uint32 c) : x(x_), y(y_), asset(a), cls(c) {}
	bool operator==(const RegionPicture &o) const { return x == o.x && y == o.y && asset == o.asset && cls == o.cls; }
};

/** Hash of a media slot key (asset, start time) — Rust `HashMap<(u32, u64), _>`. */
struct SlotKeyHash {
	uint operator()(const Tup2<uint32, uint64> &k) const { return (uint)(k.first * 0x9e3779b1u) ^ Hash64()(k.second); }
};
/** Hash of a camera shot key (video AssetRef, f68, rect) — Rust `HashMap<(u32, u32, [i16; 4]), _>`. */
struct ShotKeyHash {
	uint operator()(const Tup3<uint32, uint32, Arr<int16, 4> > &k) const {
		uint h = k.first * 0x9e3779b1u ^ k.second * 0x85ebca6bu;
		for (uint i = 0; i < 4; i++)
			h = h * 31 + (uint16)k.third[i];
		return h;
	}
};
/** Hash of a picture clip key (file, first, last) — Rust `HashMap<(PathBuf, u32, u32), _>`. */
struct PicKeyHash {
	uint operator()(const Tup3<Common::Path, uint32, uint32> &k) const {
		return k.first.hash() ^ (k.second * 0x9e3779b1u) ^ (k.third * 0x85ebca6bu);
	}
};

typedef Common::HashMap<Common::Path, Common::SharedPtr<MoviePlayer>, Common::Path::Hash> PlayerCache;
typedef Common::HashMap<Common::Path, Common::SharedPtr<Pff>, Common::Path::Hash> PffCache;

/**
 * The session (Rust `Session<'a>`). `h` / `gam` are the runner's `World::h` / `World::gam` (`const Hdb *`, never
 * null, owned by the caller — Rust's `&'a Hdb`); an HDB the session makes itself (rewindYes(): Rust `Box::leak`) is
 * kept in `ownedGams`. Every member is public (Rust-private ones are marked: the front/ files see them all).
 *
 * Copying = Rust's `impl Clone` (a copy for planners that branch from one runtime state): the core (Runner), the clock
 * and every playback position are copied; the decoded-media caches (`players`, `pffs`, `pictures`, `shotPictures`)
 * start empty in the copy and are filled again on demand — they are pure functions of the media files.
 */
class Session {
public:
	Runner r;
	// --- private in Rust ---
	/** C107: what the left button went down on (pressAt), for its button-up */
	Opt<Clickable> pressed;
	/** H1813: a dialogue-box scroll arrow held down (its clickable kind) and the session time of its next repeat */
	Opt<Tup2<uint32, uint64> > scrollHold;
	// --- public in Rust ---
	MediaLib lib;
	/** virtual clock, ms */
	uint64 now;
	// --- private in Rust ---
	/** (asset, start time) of the media playing: A3 the head of the player; H280 also the sounds started alongside it */
	Common::Array<Tup2<uint32, uint64> > heads;
	/** H1601: a head's media position at its start time (a restored player resumes at its saved position), ms */
	Common::HashMap<uint32, uint64> headOff;
	/** (asset, start time) of the background shown */
	Opt<Tup2<uint32, uint64> > bg;
	/** H100: (asset, restart time) of looping players past their first media end (Runner::looped), played again */
	Common::Array<Tup2<uint32, uint64> > loops;
	/** asset -> its clip (None: no file found) */
	Common::HashMap<uint32, Opt<Clip> > clips;
	/** file -> its decoder (null: does not open) */
	PlayerCache players;
	/** file -> the picture container (null: does not open) */
	PffCache pffs;
	/** H2390: the entry ranges of a laid-over picture container, from its header (Pff::rangesOf) */
	Common::HashMap<Common::Path, Opt<Common::Array<Common::Pair<uint64, uint64> > >, Common::Path::Hash> pffHeads;
	/** H2390: whether a picture clip's entries (own file, first, last) equal the English data set's */
	Common::HashMap<Tup3<Common::Path, uint32, uint32>, bool, PicKeyHash> picAsEn;
	/** H2401: the 2.05 HDB's button moves for French pictures over RU data, built once from the laid-over HDB (null:
	 * not built yet or none) — Rust `lang_relocs` (a method has that name) */
	Common::SharedPtr<LangRelocs> _langRelocs;
	/** asset -> its still (None: not a picture / unreadable) */
	Common::HashMap<uint32, Opt<Picture> > pictures;
	/** C306: camera shots' pictures by (video AssetRef, f68, rect) */
	Common::HashMap<Tup3<uint32, uint32, Arr<int16, 4> >, Opt<Picture>, ShotKeyHash> shotPictures;
	/** file -> its decoded sound track (null: none / not decodable) */
	Common::HashMap<Common::Path, Common::SharedPtr<Pcm>, Common::Path::Hash> sounds;
	/** decode order of `sounds` (oldest first), for the cache's byte budget (SOUND_CACHE_BYTES) */
	Common::Array<Common::Path> soundOrder;
	// --- public in Rust ---
	/** byte budget of the decoded-sound cache (default SOUND_CACHE_BYTES) */
	uint soundBudget;
	Common::StringArray log;
	/** mouse position for hover highlight */
	Opt<Tup2<int32, int32> > mouse;
	/** the hotspot overlay (F1) — Rust `overlay` (a method has that name) */
	bool _overlay;
	/** draw the game's cursor (H307) into the frame at `mouse` (the window turns it on and hides the system cursor) */
	bool gameCursor;
	/** display state of the UI layers between frames (ui.h) */
	UiState ui;
	/** the cursor shown and its frames (cursor.h, H330) */
	CursorState cursor;
	/** H344: user subtitles (`--subtitles-dir`): `<dir>/<movie path>.srt` or a movie of the same path with text
	 * tracks */
	Opt<MediaLib> subs;
	// --- private in Rust ---
	/** movie file -> the user's SubRip cues (None: no .srt) */
	Common::HashMap<Common::Path, Opt<Common::Array<Cue> >, Common::Path::Hash> srts;
	// --- public in Rust ---
	/** C86 (`Rules::c86NewGameHostPrefs`): the host's Preferences (the original's registry) — written into the
	 * RegPreferences variables at the cold start (boot) and at every New Game (reload); taken back from the running
	 * core's variables at every New / Load (the game's Options write them, H189; a Load's RegPreferences writes the
	 * save's values to the Preferences, H81). Starts as C86's registry values (C86_HOST_PREFS). */
	Common::Array<Tup2<uint32, int32> > hostPrefs;
	/** H2100: a Save wrote `hostPrefs` (the front persists them — the original's registry — and clears this) */
	bool prefsSaved;
	/** H955: a subtitle pack (`xf-prep --en-subs`, `xf --subs en`): cues per movie file, over the movie's own text
	 * tracks (null: none) */
	Common::SharedPtr<Pack> subPack;
	/** port viewer (`--play ASSET`): an asset shown in the movie area from (asset, start time), whatever the core
	 * plays */
	Opt<Tup2<uint32, uint64> > preview;
	/** H404: the menu screen's display state (menu.h) */
	MenuUi menu;
	/** H402: the save slots; None = saving not possible */
	Opt<Slots> saves;
	/** H401: a save of the original used as the base when the session's gam is not a save (XFiles.gam) — Rust
	 * `template` (a C++ keyword) */
	Opt<Common::Path> _template;
	/** H403: a Load chosen on the load screen — the host switches the session to this save (reload) */
	Opt<Common::Path> loadReq;
	/** H1660: the intro movies of the cold start play (intro.h); None = over / not started */
	Opt<Intro> intro;
	/** H1700: when the "Try again?" box opened (session clock; its movie's time), None = not shown */
	Opt<uint64> rewindT0;
	/** H1836 (port feature): the game language — whose voice-over / movies / texts play (setGameLang) */
	GameLang gameLang;
	/** H1836: the English data set (`--en-data DIR`); H2374: any data set of another language laid over the game data
	 * (the EN DVD's `Francais/` over its `English/`), its language EnData::lang; H2380: every one given, one per
	 * language, in the order offered (empty = only the game data's language) */
	Common::Array<Common::SharedPtr<EnData> > overlays;
	/** H2380: where the game data comes from, by names (sourceName(); the settings' label) */
	Common::String dataSource;
	/** H2305: the language of the game data itself (`--data`; dataLang()): RU 1.00 → Ru (an English data set can be
	 * laid over it), the EN DVD Edition → En (the only language then) */
	GameLang dataLang;
	// --- private in Rust ---
	/** H1836: the language each started media slot (asset, start time) plays in — a switch takes effect on the next
	 * movie / line, a playing one finishes in its language. Rust `slot_lang` (a method has that name) */
	Common::HashMap<Tup2<uint32, uint64>, GameLang, SlotKeyHash> _slotLang;
	// --- public in Rust ---
	/** H1790–H1795: the picture's delay behind the session clock, ms — the front's audio latency minus its display
	 * latency (avsync.h), so a movie's frame is shown when its sound is heard. 0 = headless (no outputs). */
	uint64 avDelay;
	/** H2060–H2068: the Alt hotkeys' display state (pause, state box, FPS counter; altkeys.h) */
	AltState alt;
	// --- port ---
	/** HDBs the session made itself (rewindYes: Rust `Box::leak(Box::new(Hdb::from_bytes(b)))`); kept alive while
	 * the runner points at them */
	Common::Array<Common::SharedPtr<Hdb> > ownedGams;

	// ======== methods (all `impl Session` blocks; the group comment names the implementing .cpp) ========

	// ---- front/mod.rs -> front/front.cpp ----
	/** Rust `Session::new`: withRules with rules(). */
	Session(const Hdb &h, const Hdb &gam, const Common::Path &data);
	/** Rust `Session::with_rules`: the runner on (h, gam, rules); H150: its asset sizes (iconAssetSizes); the game
	 * language = the data's (dataLang()). */
	Session(const Hdb &h, const Hdb &gam, const Common::Path &data, const Rules &rules);
	/** Rust `Clone` (see the class comment). */
	Session(const Session &o);
	Session &operator=(const Session &o);

	/** H1836: hand the session an English data set (EnData::open) — the only one laid over the game data (H2380:
	 * replaces any given before); null also switches back to the game data's language. Ignored when the game data is
	 * English itself (H2305) — H2374: when the data set is of the game data's own language (a French data set over
	 * English data is taken). */
	void setEnData(const Common::SharedPtr<EnData> &en);
	/** H2380: lay one more language's data set over the game data (every language of every disc given). Taken unless
	 * it is the game data's own language (H2305) or a language already laid over (the first one stays). The game
	 * language is unchanged. */
	bool addLangData(const Common::SharedPtr<EnData> &en);
	/** (private in Rust) H2305: the data set is not of the game data's language (else logged) */
	bool langDataFits(const EnData &en);
	/** H2380: the data set laid over for `lang` (null for the game data's own language or one without data) */
	Common::SharedPtr<EnData> overlay(GameLang lang) const;
	/** H1836 (port feature, the settings' "game language"): switch the voice-over and the game's own texts, live. The
	 * core's logic runs on as before (the RU HDB, the RU media lengths); string-resource texts (dialogue lines, notes,
	 * names) change at once, movies / sounds from their next start. False (err set; language unchanged) for a language
	 * without a data set. The game data's own language (H2305) swaps nothing. H2374 / H2390 / H2401: the pictures, the
	 * layout strings and the button moves follow. */
	bool setLang(GameLang lang, Common::String *err = nullptr);
	/** (private in Rust) H2374: whether `lang`'s pictures come from its laid-over data set (picFile); H2390: also
	 * entry by entry (mixesPics) */
	bool swapsPics(GameLang lang) const;
	/** (private in Rust) H2390: RU data's interface pictures are the English ones (H1833: 2 of the 727 `x.pff`
	 * entries differ, none in Russian), so a language whose pictures pair with English (swapsPictures(): the EN DVD's
	 * French) takes its picture of each entry RU holds as English does — with both data sets laid over. */
	bool mixesPics(GameLang lang) const;
	/** (private in Rust) H2401: the 2.05 HDB's button moves the RU HDB lacks (LangRelocs), from the HDB of the game
	 * language's data set (the EN DVD's, the same file in both of its folders, H2373) — read once */
	Common::SharedPtr<LangRelocs> langRelocs();
	/** H2390: the language of the interface pictures drawn — the game language when its pictures are taken (picFile),
	 * else the game data's */
	GameLang picLang() const;
	/** H1836: the file a clip plays from in `lang` — the English data set's file of the same name for a language
	 * resource (isLangKey()), else the RU file. */
	Common::Path langFile(const Clip &c, GameLang lang) const;
	/** H2374: the picture container (`x.pff`, `X7.PFF`, `XG/n.pff`) a picture clip is drawn from in the game language:
	 * the laid-over data set's when the two share one HDB (swapsPictures(): the EN DVD's English and French data), else
	 * the game data's. H2390: over RU data with the English and French sets laid over, French takes the French file
	 * where the clip's entries equal the English set's (mixesPics). */
	Common::Path picFile(const Clip &c);
	/** (private in Rust) H2390: whether the entries of the picture clip `c` (its own file) are the English data set's
	 * of the same index, byte for byte (H2402: or retouched, same picFrame as English and French), with `other` (the
	 * language's file) of the same entry count — cached per clip (picAsEn) */
	bool picAsEnglish(const Clip &c, const Common::Path &other);
	/** (private in Rust) picAsEnglish() uncached (None: a file / entry cannot be read) */
	Opt<bool> entriesAsEnglish(const Clip &c, const Common::Path &other);
	/** H2306: the language (code page) of the files langFile gives for `lang`: the laid-over data set's when there is
	 * one for `lang`, else the game data's own */
	GameLang fileLang(GameLang lang) const;
	/** (private in Rust) H1836: the language of the media slot (asset, start time): the game language when the slot
	 * was first seen (the map is pruned to the live slots past 256 entries). */
	GameLang slotLang(uint32 a, uint64 t0);
	/** Start over with `gam` (a save: `load`; else a new game from it): a new core with the same rules and inputs; the
	 * media state is dropped, the clock and the display settings stay (H403 Load, menu New). C86: the host
	 * Preferences are taken from the running core first and applied to a New Game. `gam` must outlive the session (or
	 * be in `ownedGams`). */
	void reload(const Hdb &gam, bool load);
	/** A Load of the session's gam (a save): H2100 (`Rules::h2100LoadHostPrefs`) — the host's Preferences into the
	 * RegPreferences variables first (over the save's values), then the core's Load. */
	void loadGame();
	/** (private in Rust) H2100 / H2084: a Save writes the running game's Preferences to the host's (the original's
	 * registry after the save sequence); `prefsSaved` tells the front to persist them. */
	void saveHostPrefs();
	/** C86: the host's Preferences into the core's RegPreferences variables (cold start, New Game) */
	void applyHostPrefs();
	/** The game languages (voices + the game's own texts) this session can switch to now (H1755), as codes: the game
	 * data's own (H2305), plus the language of each data set laid over it (H1836 English over RU data, setEnData; H2380
	 * every language of every disc given, addLangData), in that order. Only these are offered (the settings, F4). */
	Common::StringArray gameLangs() const;
	/** H2380: the label of each of gameLangs: (code, language — edition (source)), the source by file / folder names
	 * only (label()). */
	Common::Array<Tup2<Common::String, Common::String> > gameLangLabels() const;
	/** The game language after the current one in gameLangs (F4); None when there is only one. */
	Opt<Common::String> nextGameLang() const;
	/** Switch the game language live by its code (settings' "game language", H1755 / H1836): setLang. False (err set)
	 * for a language without data. */
	bool setGameLang(const Common::String &lang, Common::String *err = nullptr);
	/** H2305: the subtitle choices that fit this session's data, in the settings' order: a pack of `packs` (the
	 * languages whose pack the cache holds, subsPacksIn()) only over Russian game data — the English movies carry their
	 * own English captions (drawn while the captions are on, F3), and a Russian pack is not offered over them; `auto`
	 * always, `off` only beside a pack (without one both mean the movies' own captions, so the option has the single
	 * value `auto` and is not shown). H2323 / H2375: over German / French game data only the English pack. */
	Common::StringArray subLangs(const Common::StringArray &packs) const;
	/** H2323: whether this session has no subtitles to show — German / French game data, no English data set laid
	 * over it and no pack of `packs` offered (subLangs). The settings then offer no "Subtitles" option. */
	bool noSubtitles(const Common::StringArray &packs) const;
	/** reload up to the game's start: the new core on `gam`, not started yet (the caller runs loadGame / newGame;
	 * Shiloh's e2e `--chained` sets its harness inputs in between, H1580). The new core takes the old one's `uneval`,
	 * `assetSizes`, `liveRand` (H550), `langStrings` (H1836), `layoutStrings` (H2390), `langRelocs` (H2401). */
	void reloadCore(const Hdb &gam);
	/** H402: use `slots` for the save / load screens (their names go to the core). */
	void setSaves(const Slots &slots);
	/** H405: the running game as a save over `base` (the core's state plus the looping players' positions, ms). C130 /
	 * H1101: a photo without a thumbnail gets its picture's 80×60 thumbnail. */
	SaveState saveState(const SaveState &base);
	/** H400 / H401 / H470: the bytes of a save of the running game — over the session's gam when it is a save (AU's
	 * in-place writer, saveWrite()), else built from the session's gam (XFiles.gam, `Rules::h470SaveBuilder`,
	 * saveBuild()), else over the template. False (err set) when none can be written. */
	bool saveBytes(Bytes &out, WriteReport &rep, Common::String *err = nullptr);
	/** (private in Rust) H403: the save screens' requests — a Save writes `<saves>/<name>.x`, a Load is left for the
	 * host (`loadReq`); C311: the Options' "Return to main menu" wrote the Preferences. */
	void saveRequests();
	/** The decoded-media caches as (name, entries, bytes) — robustness monitoring (a monkey-test probe): players,
	 * pffs, pictures, sounds, clips. */
	Common::Array<Tup3<Common::String, uint, uint> > cacheStats() const;
	/** The clip of `asset` (H1409: a line's f30 player runs on into the f34 range of the same movie file; H2374: a
	 * picture container of the game language). */
	Opt<Clip> clip(uint32 asset);
	/** (private in Rust) the resolved clip, cached (logged once when no file is found) */
	Opt<Clip> baseClip(uint32 asset);
	/** (private in Rust) the decoder of `file`, cached (the cache is cleared past 12 files); nullptr: does not open
	 * (logged) */
	MoviePlayer *player(const Common::Path &file);
	/** (private in Rust) H1280 / H1281: hand the core the `.HOT` hotspots of `asset`'s movie file once (times relative
	 * to the clip's start; none for a missing file). */
	void movieHotspotsOf(uint32 asset);
	/** Length of a played asset: its range, or the whole movie; DEFAULT_MEDIA_MS if unreadable. H1561 (C270): a played
	 * still ends STILL_MS after its start. */
	uint64 duration(uint32 asset);
	/** (private in Rust) H1601: how far (ms) into its media a head started at `t0` is — its start offset (a restored
	 * player's saved position) plus the time since */
	uint64 headT(uint32 a, uint64 t0) const;
	/** H1795: the clock the picture shows — the session clock less the picture delay (avDelay). */
	uint64 pictureNow() const;
	/** The playing media shown in the movie area and its time on the picture's clock (ms since its start, H1795): the
	 * viewer's asset, else the player's head. */
	Opt<Tup2<uint32, uint64> > pictureHead() const;
	/** (private in Rust) The (asset, start time) slot of pictureHead (H1836: its language is pinned per slot). */
	Opt<Tup2<uint32, uint64> > pictureHeadStart() const;
	/** (private in Rust) headT on the picture's clock (a head started less than the delay ago shows its first frame). */
	uint64 headTShown(uint32 a, uint64 t0) const;
	/** Advance the clock by `dt` ms: run the core's queue, end media whose time is up (H2067 / H2066: the FPS ring, the
	 * state box; the intro, the menu and the rewind box have their own clock hooks). */
	void tick(uint64 dt);
	/** (private in Rust) tick of the running game */
	void tickGame(uint64 dt);
	/** Nothing queued, nothing playing. */
	bool idle() const;
	/** Pointer at a screen point: hover changes go to the core (Roll Into / Roll Out Of). */
	Opt<Clickable> hoverAt(int32 x, int32 y);
	/** (private in Rust) H1813: while a dialogue-box arrow stays held under the pointer, its step repeats (first after
	 * SCROLL_REPEAT_FIRST_MS, then every SCROLL_REPEAT_MS). */
	void scrollHoldTick();
	/** HYPOTHESIS H1815 (port choice — the original's window procedure FUN_0043f1f0 has no WM_MOUSEWHEEL case): the
	 * mouse wheel at a screen point, `lines` < 0 = up. Over the shown dialogue box it steps the box's scroller; else it
	 * clicks the nearest shown line-up / line-down item of the FBI computer (an InterfaceItem whose Mouse Click calls
	 * MainScroll 0 / 1, ScrollHeaders 0 / 1, ScrollAddrs (k, 0 / 1) or PhotoScroll 0 / 1) — as if that arrow was
	 * clicked. Returns whether something scrolled. */
	bool wheel(int32 x, int32 y, int32 lines);
	/** Click at a screen point: the topmost clickable there goes to the core. */
	Opt<Clickable> clickAt(int32 x, int32 y);
	/** (private in Rust) the hit of a click at a screen point, sent to the core */
	Opt<Clickable> clickHit(int32 x, int32 y);
	/** The left button went down at a screen point (a front with separate button events; releaseAt follows): the
	 * click as clickAt, except that a dragged IdeaIcon's answer waits for the button-up (C107). */
	Opt<Clickable> pressAt(int32 x, int32 y);
	/** The left button went up at a screen point (None = off the picture): a dragged IdeaIcon is dropped on the owner
	 * under it (C107: on the icon itself → its idea's answer; H921 elsewhere). */
	void releaseAt(Opt<Tup2<int32, int32> > at);
	/** (private in Rust) Frame of `clip` at `t` ms into it (movie time = start + t, movieTime(); ranges loop, stills
	 * stay), from the file of `lang` (langFile). */
	Opt<Picture> frame(const Clip &clip, uint64 t, bool looped, GameLang lang);
	/** Show `asset` in the movie area from now on (port viewer `--play`; the core is not told). */
	void playPreview(uint32 asset);
	/** (private in Rust) The media slots whose pictures / captions can show: the preview, the started media (A3 head +
	 * H280 sounds), the looping players (H100), the View background — (asset, start time, looped), deduplicated. */
	Common::Array<Tup3<uint32, uint64, bool> > mediaSlots() const;
	/** (private in Rust) H344: the user's SubRip cues for a movie file (`<subs>/<movie path>.srt`), cached */
	Opt<Common::Array<Cue> > srtCues(const Clip &clip);
	/** HYPOTHESIS H340–H344 — the closed captions on screen now, in movie coordinates (origin = the View's top-left,
	 * MOVIE_X, MOVIE_Y), back to front. Empty unless Pref_bClosedCaptioning (var 0xa0d) is on. Per playing movie: the
	 * user's `.srt` for its file, else the subtitle pack's cues for it (H955), else the text tracks of a movie of the
	 * same path in the subtitles directory, else its own text tracks (the original: QuickTime draws the enabled text
	 * tracks, FUN_0046b560). Display only. */
	Common::Array<Caption> captions();
	/** H793 / C306: the picture of a photo — a PFF asset's still (TakePhoto's), else (`frame` = its f68 / rect) a
	 * camera shot's: the video clip's frame at f68 / 600 s (modulo the clip's length), cropped to the rect (320×240 of
	 * the 600×240 frame). None when neither can be read. */
	Opt<Picture> photoPicture(uint32 asset, Opt<Tup2<uint32, Arr<int16, 4> > > frame);
	/** The still picture of a PFF asset (entry `start` of its .pff; an XG/n.pff animation shows its first frame here;
	 * the cursor's animation is cursor.h, H330). nullptr for other media. The pointer stays valid until `pictures` is
	 * cleared. */
	const Picture *picture(uint32 asset);
	/** Pictures of active owners with a region (VCInterfaceItem, VCExplorable): every *active* AssetRef of the owner's
	 * AssetRefList (f44) that is a PFF picture, drawn with its top-left at the region's top-left, bottom-most owner
	 * first (A4 stacking): (x, y, asset). Which assets are active is the core's (H58: the item's first enabled
	 * AssetRef). Placement is a hypothesis from data: 967 of 1134 InterfaceItem pictures have exactly the region's
	 * size, the rest differ by a few pixels or reuse one button picture in several rects (a probe over the data); not
	 * traced. */
	Common::Array<Tup3<int32, int32, uint32> > regionPictures();
	/** regionPictures with each picture's owner class (VCInterfaceItem or VCExplorable). */
	Common::Array<RegionPicture> regionPicturesOf();
	/** The sound track of an asset's file as PCM (null: no file, no sound track, codec not decoded — logged once). */
	Common::SharedPtr<Pcm> sound(uint32 asset);
	/** sound in `lang` (H1836: the English file of a language resource). */
	Common::SharedPtr<Pcm> soundIn(uint32 asset, GameLang lang);
	/** (private in Rust) Robustness: the decoded sounds are kept for reuse, but within `soundBudget`
	 * (SOUND_CACHE_BYTES) — the game's sound tracks decode to ~1.2 GB in all, so a long session kept growing. The
	 * oldest decoded ones go first; `keep` (just decoded) and sounds a mixer still holds (another SharedPtr reference:
	 * `refCount() > 1`) stay. A dropped sound is decoded again when asked for. */
	void trimSounds(const Common::Path &keep);
	/** What should sound now (display only — the core decides what is active): the started media players (A3 / H280;
	 * each its range from `start`, once), the View background (looped like its picture; none with H320) and looping
	 * players (H100, looped). Positions are in sample frames of each PCM. Whether the original loops an .amv's sound
	 * is not known (Q12). */
	Common::Array<AudioCue> audioCues();
	/** Compose the screen (640×480 RGB24): renderGame() + altDraw(). */
	Bytes render();
	/** (private in Rust) render without the Alt keys' state box / FPS counter. */
	Bytes renderGame();

	// ---- front/intro.rs -> front/intro.cpp ----
	/** The cold start up to the first interactive screen: the startup (H69) and then the intro movies (H1660) or the
	 * main menu at once. kStartNewGame runs New Game as before. */
	void boot(IntroStart start);
	/** The intro is playing. */
	bool introPlaying() const;
	/** The intro movie on screen now. */
	Opt<uint32> introMovie() const;
	/** A button down (C241): the current movie ends, the next one starts. A log line. */
	Opt<Common::String> introSkip();
	/** (pub(super)) The intro's clock (the game's is not running). */
	void introTick(uint64 dt);
	/** (private in Rust) Movies whose time is up (or that do not open) end; past the last, the main menu. */
	void introSettle();
	/** (private in Rust) */
	bool introHasVideo(uint32 a);
	/** (private in Rust) */
	void introNext();
	/** (private in Rust) H1661: the intro is over — the main-menu object is built. */
	void introDone();
	/** The intro frame: the current movie centred on black. */
	Bytes renderIntro();
	/** H1795: the intro movie's time the picture shows — its clock less the picture delay (avDelay). */
	uint64 introPictureMs(const Intro &it) const;
	/** The intro movie's sound track (port assumption: it plays with the picture). */
	Common::Array<AudioCue> introAudio();

	// ---- front/light.rs -> front/light.cpp ----
	/** What the View band shows this frame (rule H1040 on; no lighting otherwise). */
	Lighting lighting() const;

	// ---- front/menu.rs -> front/menu.cpp ----
	/** The pointer over the menu (H404 hover). */
	Opt<MenuChoice> menuHover(int32 x, int32 y);
	/** A click on the menu (H404): the item's choice goes to the core, New / Quit become the host's request. */
	Opt<MenuChoice> menuClick(int32 x, int32 y);
	/** Choose a menu item (also the keyboard's Esc = Return). */
	void menuChoose(MenuChoice c);
	/** (pub(super)) Clock hook: the menu's clock runs while it shows; an opening restarts its intro. */
	void menuTick(uint64 dt);
	/** (private in Rust) Frame of a menu movie at `t` ms (whole movie; `looped` wraps), with its size: (rgb, w, h). */
	Opt<Tup3<Bytes, uint, uint> > menuMovie(uint32 asset, uint64 t, bool looped);
	/** Compose the menu screen (H404). */
	Bytes renderMenu();
	/** The menu's sounds: MIDloop.amv looped from RIGHT.mov's start (C290), the click sounds once, and the movies' own
	 * sound tracks while they play (H1770): LEFTmain.mov's / RIGHT.mov's opening ranges, RIGHT.mov's hover range (the
	 * hover sound), TOPro.mov looped while hovered. */
	Common::Array<AudioCue> menuAudio();

	// ---- front/rewind.rs -> front/rewind.cpp ----
	/** (pub(super)) Clock hook (from tick): true when the game does not run this tick. H1700: the box's modal loop —
	 * the game's queue and clock stand still, the session clock runs on (the box's movie). H1703: the frozen game — its
	 * timers are paused (the core), the players hold their frames (their start times move with the clock), the queue
	 * still runs (the note's layout, posted after the freeze). */
	bool rewindTick(uint64 dt);
	/** A click while the box shows: YES / NO, elsewhere nothing. */
	void rewindClick(int32 x, int32 y);
	/** NO (C255): the core's game end (no game running, the main menu), PrefClick 0x107be on the menu. */
	void rewindNo();
	/** YES (C244 / C245): a Load of the rewind snapshot — the last SaveGameState's state written as a save over the
	 * session's gam (H1700; the new HDB goes to `ownedGams`), else the loaded save itself; a new game from its gam when
	 * the session neither loaded a save nor took a snapshot (H1700, not traced). The new core continues the old one's
	 * histories and harness inputs. */
	void rewindYes();
	/** (private in Rust) The bytes of the rewind snapshot as a save (as saveBytes over the session's gam). False (err
	 * set) when it cannot be written. */
	bool snapshotBytes(SaveState st, Bytes &out, Common::String *err = nullptr);
	/** Compose the box screen (H1700). */
	Bytes renderRewind();
	/** (private in Rust) The box movie's frame at `t` ms (held at its last frame): (rgb, w, h). */
	Opt<Tup3<Bytes, uint, uint> > boxFrame(uint64 t);
};

/** Rules the front-end runs with: confirmed rules + H48/H53 (confirmed by fo-009, C27). */
Rules rules();
/** Every hypothesis switch on (Rules::all()): also H55 (Explorables), H58 (type 5 / IFaceLayout), H59 (type-2 timer),
 * H60 (PreloadEmIcon) — the core then creates the Explorables, the drawer's InterfaceItems, the EmotionIcons and Timer
 * Expiration itself. */
Rules rulesHyp();

/** H150: size (w, h) of every AssetRef of an icon's f30 list (classes 0x47..0x4b) — PFF picture or movie frame size;
 * the runner places an icon by the size of the picture it shows. */
Common::HashMap<uint32, Tup2<int16, int16> > iconAssetSizes(const Hdb &h, const MediaLib &lib);

/** Movie-file time (ms) of `clip` at `t` ms into it: ranges loop (`looped`) or stop at their end, stills stay, whole
 * movies loop when `looped` (`dur` = the movie's length). */
uint64 movieTime(const Clip &clip, uint64 t, bool looped, uint64 dur);

/** H344: a user cue as a caption in the text tracks' place and style (the 600×20 strip under the picture, box inset
 * 2, centred, white on black, line 16, ascent 12); more lines than one grow the strip upwards over the picture. */
Caption userCaption(const Common::String &text);

/** Fill the rect [x1, x2) × [y1, y2) (clipped) of the 640×480 RGB24 frame with `c`. */
void fill(Bytes &fb, int32 x1, int32 y1, int32 x2, int32 y2, Arr<byte, 3> c);

/** Colour treated as transparent when drawing PFF pictures (H63, hypothesis from data: 97 of the 727 x.pff pictures
 * have a pure-blue top-left pixel, e.g. the drawer items 469–473 are objects on pure blue; the engine draws pictures
 * with MaskBlt (FUN_005656e0) but where the mask comes from is not decoded). */
const Arr<byte, 3> KEY = {0, 0, 255};

/** HYPOTHESIS H1023 (the source term confirmed pixel-exact over black by `traces/fo-123.jsonl.burst/k15-0.png`: the
 * three IdeaIcons x.pff 174 / 188 / 172, 4156 of 4156 pixels): a picture with an alpha plane (32-bit DirectBitsRect,
 * cmpCount 4) is drawn through it — α 255 copies, α 0 leaves the screen, else (src·α + dst·(256 − α)) >> 8 per channel
 * (the dst term is a guess: every checked pixel lies on black). The white backgrounds of the IdeaIcons, inventory
 * pictures and the PDA map's place-selector compass (x.pff 616) have α 0. */
Arr<byte, 3> alphaPx(Arr<byte, 3> src, Arr<byte, 3> dst, byte a);

/** Copy a picture with its top-left at (x, y), clipped to the screen; KEY pixels are skipped, an alpha plane is
 * applied (H1023). */
void blit(Bytes &fb, int32 x, int32 y, const Picture &p);
/** blit without the alpha plane: KEY pixels skipped, every other pixel copied. */
void blitKey(Bytes &fb, int32 x, int32 y, const Picture &p);
/** Draw a picture with its top-left at (x, y), clipped to the screen; `f(px, py, src, dst)` gives the pixel to write
 * (None = leave the screen pixel). */
void blitFn(Bytes &fb, int32 x, int32 y, const Picture &p,
            FnRef<Opt<Arr<byte, 3> >(int32, int32, Arr<byte, 3>, Arr<byte, 3>)> f);
/** A 1-px rectangle outline (x1, y1)–(x2, y2), inclusive. */
void rect(Bytes &fb, int32 x1, int32 y1, int32 x2, int32 y2, Arr<byte, 3> c);
/** The frame as a binary PPM (P6, SCREEN_W × SCREEN_H, 255) to `out` (Rust writes a file). False on a write error. */
bool writePpm(Common::WriteStream &out, Slice<byte> fb);

/** One step of a scripted run. Rust `front::Step` (tagged struct; build with the factories). */
struct SmokeStep {
	enum Tag {
		/** click the clickable whose owner is this id, at a point inside its rect found by hit-testing: Click(owner) */
		kStepClick,
		/** click an active owner that has no known screen position (e.g. a VCEmotionIcon of the dialogue bar):
		 * ClickOwner(owner) */
		kStepClickOwner,
		/** a user click taken from a trace: if the owner is not active (the core has no rule creating it) it is
		 * registered with the traced TriggerList first; clicked by position when it has a region, else by owner:
		 * Traced(owner, tl) */
		kStepTraced,
		/** a user click taken from a trace with every hypothesis on: by position when the owner is clickable on screen,
		 * else by owner; never registers anything (the owner must have been created by the core): User(owner) */
		kStepUser,
		/** fire an event on a registered owner from outside (e.g. Timer Expiration: type-2 actions are not
		 * implemented): Fire(owner, ev) */
		kStepFire,
		/** register + activate owners the core cannot create (input taken from a trace): Register((owner,
		 * TriggerList)...) */
		kStepRegister,
		/** the user does nothing until every one-shot timer has expired (H59) and the world is idle again */
		kStepWaitTimers
	} tag;
	uint32 owner; ///< Click, ClickOwner, Traced, User, Fire
	uint32 tl;    ///< Traced
	byte ev;      ///< Fire
	Common::Array<Tup2<uint32, uint32> > regs; ///< Register

	SmokeStep() : tag(kStepWaitTimers), owner(0), tl(0), ev(0) {}
	static SmokeStep make(Tag t) { SmokeStep s; s.tag = t; return s; }
	static SmokeStep Click(uint32 o) { SmokeStep s = make(kStepClick); s.owner = o; return s; }
	static SmokeStep ClickOwner(uint32 o) { SmokeStep s = make(kStepClickOwner); s.owner = o; return s; }
	static SmokeStep Traced(uint32 o, uint32 tl_) { SmokeStep s = make(kStepTraced); s.owner = o; s.tl = tl_; return s; }
	static SmokeStep User(uint32 o) { SmokeStep s = make(kStepUser); s.owner = o; return s; }
	static SmokeStep Fire(uint32 o, byte ev_) { SmokeStep s = make(kStepFire); s.owner = o; s.ev = ev_; return s; }
	static SmokeStep Register(const Common::Array<Tup2<uint32, uint32> > &r) { SmokeStep s = make(kStepRegister); s.regs = r; return s; }
	static SmokeStep WaitTimers() { return make(kStepWaitTimers); }
};

/** Result of smoke(). */
struct SmokeResult {
	/** transitions (view, kind) in order */
	Common::Array<Tup2<uint32, uint32> > transitions;
	/** steps whose target was not clickable when its turn came */
	Common::StringArray failed;
	/** the frames written (`dump`) */
	Common::Array<Common::Path> frames;
};

/** Advance the clock in `dt` steps until nothing is queued or playing, or `maxMs` passed. */
void settle(Session &s, uint64 dt, uint64 maxMs);
/** Like settle, but also until no one-shot timer (H59) is running (the menu stops the game's clock, H404: its timers
 * wait). */
void settleTimers(Session &s, uint64 dt, uint64 maxMs);
/** Headless run: New Game, then `steps`, settling after each; frames dumped to the directory `dump` (PPM, writePpm()
 * through a Common::DumpFile; nullptr = none) after every step: `00-start.ppm`, `NN-click-<owner hex>.ppm`, ... */
SmokeResult smoke(Session &s, Slice<SmokeStep> steps, const Common::Path *dump);
/** SmokeStep::User: click `owner` by position if it is clickable on screen, else by owner. False if it is not
 * active. */
bool userClick(Session &s, uint32 owner);
/** A point of `owner`'s rect (a 4-px grid, +2) whose topmost clickable is `owner`. */
Opt<Tup2<int32, int32> > clickPoint(const Session &s, uint32 owner);

// Not ported: trace_route, trace_route_with, route_fo009_core, route_fo009 (`crate::replay` traces).

} // End of namespace XFiles

#endif
