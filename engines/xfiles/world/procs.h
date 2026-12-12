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

#ifndef XFILES_WORLD_PROCS_H
#define XFILES_WORLD_PROCS_H

#include "common/hash-str.h"
#include "xfiles/world/shootout.h"

namespace XFiles {

class World;

/**
 * Port of the types / free functions of Shiloh `world/procs.rs`: type-6 procedures decoded statically (H175–H198;
 * static decode of XFiles.exe + HDB data, NOT traced). Every effect is a HYPOTHESIS behind its `Rules` switch.
 * `World::execProc` calls `World::abProc` for the names its own arms do not handle. Native state the procedures keep
 * (globals of XFiles.exe) lives in `Procs` (`World::px`). The `World` methods of procs.rs are declared in world.h and
 * implemented in procs.cpp. File-local in procs.cpp: VOLUME_VARS, PREF_TOGGLES, PREF_CYCLES, PRESET_P, PRESET_Q,
 * LOGIN_ITEMS, LOGIN_FIELDS, CHEAT_ITEM, PSWD_HINTS, ShanksFlag (+ `value`), Open, `flag`, SHANKS_FLAGS, `and3`, `or3`,
 * WAREHOUSE_*, OFFICE_MAIL_VIEW, MailControls, MAIL_CONTROLS, Chamber (+ `pictures`), JOURNAL_* / BIBLE_* constants.
 * (`World::typedTexts` reads LOGIN_ITEMS / LOGIN_FIELDS: it is in procs.cpp too.)
 */

/** A book seen one spread at a time: spread `s` faces pages 2s and 2s + 1 (private in Rust). */
struct Book {
	Common::Array<uint32> pages;
	uint spread;
	uint last;
	/** Rust `Book::default()` */
	Book() : spread(0), last(0) {}
	bool operator==(const Book &o) const { return pages == o.pages && spread == o.spread && last == o.last; }

	// ---- world/procs.rs -> world/procs.cpp ----
	/** The journal: it ends at the spread holding its last page; opened there (`at_end`) or at the first spread */
	static Book journal(const Common::Array<uint32> &pages, bool atEnd);
	/** The Bible, opened at the first spread */
	static Book bible(const Common::Array<uint32> &pages);
	/** One spread forward or back; false (and the spread stays) at that end of the book */
	bool turn(bool forward);
	bool isFirst() const;
	bool isLast() const;
	/** The left and right pages of the open spread */
	Arr<Opt<uint32>, 2> facing() const;
};

/** Native state of the procedures (H175–H198). Rust `Procs::default()` = the default constructor. */
struct Procs {
	/** H179: hit rects (l, t, r, b) set by RelocateIFace / RelocateIFacID on built InterfaceItems */
	Common::HashMap<uint32, Arr<int16, 4> > itemRects;
	/** H178: the game state's VCPDANotes list (EnablePDANote) */
	Common::Array<uint32> notes;
	/** H186: the game state's e-mail lists (VCEmail inbox, VCEmailRead, pending) and the display list's scroll offset /
	 * entries */
	Common::Array<uint32> inbox;
	Common::Array<uint32> read;
	Common::Array<uint32> pending;
	// --- private in Rust ---
	uint mailOffset;
	Common::Array<uint32> mailShown;
	/** H182: three native flags (GetPlayFBIShot / GetPlayBones / GetPlayCancer) — 1 until first read */
	Arr<bool, 3> playOnce;
	// --- public in Rust ---
	/** H192: engine-built type-4 Set View messages pending (action id 0) (Rust VecDeque) */
	Common::Array<uint32> engineViews;
	/** H182 / H191: the game ended (EndGame) / the main menu object was posted (ReturnMainMenu, ReturnFromHelp) */
	bool gameOver;
	/** H895: a game-end object is pending for the main loop (FUN_0048cd70) — its blk_reset is not a game start */
	bool gameEndObject;
	/** H183: a CharTeleport travel keeps the media players (pub(super)) */
	bool keepPlayers;
	// --- private in Rust ---
	/** H189: volume bar levels 0..9 (dialog, music, effect, game) */
	Arr<uint, 4> vol;
	/** H191: login buffers (user, password, cheat), PswdConnect counters (failures, first success) and PwbkOK's count */
	Common::String user;
	Common::String pass;
	Common::String cheat;
	uint32 pswdFail;
	bool pswdDone;
	uint32 pwbkCount;
	/** H197: the journal and the Bible, each open at a spread */
	Book journal;
	Book bible;
	/** H195: photos taken (TakePhoto, native count; the photos themselves are not modelled) */
	uint32 photos;
	/** H193: RegNode2/4/5Vars, RegLink2/3Vars bindings (Rust key `&'static str`) */
	Common::HashMap<Common::String, Common::Array<uint32> > binds;
	// --- public in Rust ---
	/** H730: the Smolnikoff shootout's native globals */
	Smol smol;

	Procs() : mailOffset(0), gameOver(false), gameEndObject(false), keepPlayers(false), pswdFail(0), pswdDone(false),
	          pwbkCount(0), photos(0) {
		playOnce[0] = playOnce[1] = playOnce[2] = true;
	}
};

/** An AssetRef's kind (4 = text; FUN_00447340). f40 & 7: 4 → 4, 5 → 2, 0 / 1 / 3 → by the file (a file-type table; the file-type index is not decoded — ... */
bool assetIsText(const World &w, uint32 asset);
/** An AssetRef played by an audio-only media (authoring path under `Sounds/`, e.g. FO.amv, *.mus, *.dmv) — HYPOTHESIS standing for the original's "empty display ... */
bool assetIsSound(const World &w, uint32 asset);
/** FUN_00486e60: digits, A–Z (a–z upper-cased) and " -(),." are typed; other keys nothing. */
Opt<uint32> loginChar(uint32 k);

} // End of namespace XFiles

#endif
