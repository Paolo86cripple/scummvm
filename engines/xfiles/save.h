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

#ifndef XFILES_SAVE_H
#define XFILES_SAVE_H

#include "xfiles/exetables.h"
#include "xfiles/hdb.h"
#include "xfiles/neodb.h"
#include "xfiles/util.h"

namespace XFiles {

struct Picture; // media/pict.h

/**
 * Port of Shiloh `save.rs`: save games: the `.x` file the original writes (a byte copy of Temp.gam, NeoAccess —
 * RE_NOTES E9 / H65) and the port's writer for it.
 *
 * HYPOTHESIS H400 (static file comparison of the original's saves, not traced): between two saves of one session the
 * original changes records **in place** (fixed-size VCEnabled flags, VCVariable values, the VCGameState scalars; `cmp`
 * of fo-028-end.x / fo-029-end.x: 14 bytes, all inside records 0x46 / 0x53 / 0x57) and stores variable-length blobs
 * (VCGameState lists, the data of 0x56 / 0x58 / 0x5a..0x5c) either in a free chunk taken from the NeoAccess free list
 * (header +0x04 -> node: CNeoPersist header, u16 count, count x [u32 mark][u32 length]) or appended at the end of the
 * file (fo-026-end.x: l64 at 156664 = the old end, la0 right after it; the header does not hold the file length). The
 * port's writer saveWrite() therefore patches a **base** file the original wrote: every understood field is
 * overwritten from a SaveState; a blob whose new bytes fit its old place is written there (length updated), a longer
 * one is appended at the end (the old place leaks; the free list is left untouched, so it stays consistent), an empty
 * one becomes mark 0 / length 0 (what the original's empty lists hold). Not reproduced: the original's allocator
 * choices (they depend on the whole session's write history) — the output is byte-identical to the base only when the
 * state is the base's own (SaveState::fromGam; Shiloh test `round_trip_every_save`).
 *
 * HYPOTHESIS H401: a game started from XFiles.gam (no VCGameState / 0x56..0x5c classes: the original adds 6 classes
 * and their index trees to Temp.gam at game start, FUN_0048ecd0) is saved over a **template**: a save of the original
 * (Shiloh's `find_template`, not ported: file-system scan, replaced by ScummVM's save system); every VCEnabled flag
 * and VCVariable of the session overwrites the template's, so only the fields this module does not understand come
 * from the template (VCGameState f4c..f60, b190..b196, f198, b19c, f1a0, mode; the VCString records). Without any
 * template the port cannot write a save (reported, not guessed).
 *
 * HYPOTHESIS H470 (static comparison of XFiles.gam with Temp.gam and every save, NeoAccess container logic partly
 * from Zeffuro's MIT `database.h`, see neodb.h and SHILOH-THIRD-PARTY.txt): saveBuild() makes the save of a game
 * started from XFiles.gam **without a template** — it adds the game start's six classes the way the original lays
 * them out, then runs the same writer (saveWriteWith()). The front uses it when `Rules::h470_save_builder` is on
 * (default); H401's template remains the fallback with the rule off. A session whose gam is already a save keeps
 * AU's in-place path (saveWrite()).
 *
 * Not ported: `Slots` (slots.txt and `<name>.x` files in a directory), `find_template`, `default_dir` — file-system
 * code replaced by ScummVM's save system. The save-name rules (saveSanitize, isSlotFile) are ported.
 */

static const uint32 SAVE_ENABLED = 0x46;
static const uint32 SAVE_VARIABLE = 0x53;
static const uint32 SAVE_GAME_STATE = 0x57;
static const uint32 SAVE_STRING = 0x50;

/** VCConversationHistory, VCPDANotes, VCEmail, VCEmailRead, VCEmailPending (named by VCGameState f38..f48) */
struct DataClass {
	uint32 cls;
	const char *field;
};
extern const DataClass DATA_CLASSES[5];

/** ` scGameLanguage` (H475 / H92 SetLanguage) */
static const uint32 VAR_GAME_LANGUAGE = 0xf9d;

/** A VCEnabled flag: (target class, target objId) -> flag (C15). Rust `((u32, u32), u8)`. */
struct SaveEnabled {
	uint32 cls;
	uint32 obj;
	byte flag;
	SaveEnabled() : cls(0), obj(0), flag(0) {}
	SaveEnabled(uint32 c, uint32 o, byte f) : cls(c), obj(o), flag(f) {}
	bool operator==(const SaveEnabled &o) const { return cls == o.cls && obj == o.obj && flag == o.flag; }
	bool operator!=(const SaveEnabled &o) const { return !(*this == o); }
};

/** A VCVariable: (objId, value, type & 0x7f) (H46; the type's 0x80 bit is kept from the base). Rust `(u32, i32, u8)`. */
struct SaveVar {
	uint32 id;
	int32 value;
	byte type;
	SaveVar() : id(0), value(0), type(0) {}
	SaveVar(uint32 i, int32 v, byte t) : id(i), value(v), type(t) {}
	bool operator==(const SaveVar &o) const { return id == o.id && value == o.value && type == o.type; }
	bool operator!=(const SaveVar &o) const { return !(*this == o); }
};

/** H475: a string variable's text: (VCVariable objId, VCString text with its NUL). Rust `(u32, Vec<u8>)`. */
struct SaveString {
	uint32 var;
	Bytes text;
	SaveString() : var(0) {}
	SaveString(uint32 v, const Bytes &t) : var(v), text(t) {}
	bool operator==(const SaveString &o) const { return var == o.var && text == o.text; }
	bool operator!=(const SaveString &o) const { return !(*this == o); }
};

/**
 * H982 (the first saves of the original with a photo, `data/bot/fo-127-end.x` .. `fo-134-end.x`, after C108's sedan
 * photo; static ctor FUN_0061c620): a VCPhoto record is 32 bytes — header (6, `ce ce 00 00 00 01` in the original's
 * file), the data blob (mark, length: a QuickDraw PICT v2 80x60 thumbnail, 2804 bytes), f64 the picture AssetRef
 * (0x1372e), f68 (0x269, not decoded), rect f6c (0,0,300,240 = TakePhoto's capture rect), f94 (2), f95 (downloaded,
 * 0). Kept byte for byte.
 */
struct Photo {
	static const uint32 CLASS = 0x59;
	/** the 32-byte record with its blob reference (bytes 6..14) zeroed */
	byte rec[32];
	/** the data blob (thumbnail) */
	Bytes thumb;

	Photo() { memset(rec, 0, sizeof(rec)); }
	bool operator==(const Photo &o) const { return !memcmp(rec, o.rec, 32) && thumb == o.thumb; }
	bool operator!=(const Photo &o) const { return !(*this == o); }

	/** f64: the picture AssetRef */
	uint32 picture() const;
	/** f95: downloaded to the album (H793) */
	bool downloaded() const { return rec[31] != 0; }
	void setDownloaded(bool on) { rec[31] = on ? 1 : 0; }
	/** f68: TakePhoto's picture index (0x269) or a camera shot's video time in 1/600 s (C306) */
	uint32 f68() const;
	/** rect: the crop of the picture / video frame (C306; TakePhoto's 0,0,300,240) */
	void rect(int16 out[4]) const;
	/** C306: a camera shot's f68 / rect (the thumbnail is the caller's) */
	void setFrame(uint32 f68, const int16 rect[4]);
	/**
	 * HYPOTHESIS H982: a photo the port took (TakePhoto) — the original's record with this picture, f95 =
	 * `downloaded`, no thumbnail yet: C130 (fo-154) — the original freezes on a VCPhoto without its thumbnail blob, so
	 * the writer never writes it so (`Session::save_state` puts the picture's 80x60 thumbnail in, saveWrite() a black
	 * one as the last resort, H1101). Rust `Photo::new`.
	 */
	static Photo make(uint32 picture, bool downloaded);
	/**
	 * H1101: the thumbnail blob of a photo of `pic` — `pic` scaled to 80x60 (H793's nearest pixel; TakePhoto's
	 * thumbnail size, C124) as a DirectBitsRect PICT v2 (media/pict.h encode()); nullptr = black
	 */
	static Bytes thumbnail(const Picture *pic);
};

/**
 * The VCGameState fields no reader decodes (RE_NOTES H65 / H401): +0x4c..+0x60, +0x190..+0x196, +0x198, +0x19c,
 * +0x1a0, +0x1a8, mode.
 *
 * HYPOTHESIS H476 (static, the 48 files of the original in data/): a new game's VCGameState holds the values every
 * save shares — f4c 1 (2 in later saves), f50..f5c 0 (f54 / f58 vary), f60 0xffffffff, b190..b196 [0, 0, 1, 0, 0, 0,
 * 0], mode 1 — and 0 in the fields that vary between saves (f198, b19c, f1a0, f1a8). No trace of the game start exists.
 * (The default constructor is Rust's `Default`.)
 */
struct GsExtra {
	uint32 f4c[6];
	byte b190[7];
	uint32 f198;
	byte b19c;
	uint32 f1a0;
	uint32 f1a8;
	uint16 mode;

	GsExtra();
	bool operator==(const GsExtra &o) const;
	bool operator!=(const GsExtra &o) const { return !(*this == o); }
	static Opt<GsExtra> read(const Hdb &g, uint32 gs);
};

/** What a save holds, as far as decoded (field meanings: H65 / H66 / H67 / H126 / H178 / H186 / H262). */
struct SaveState {
	/** VCEnabled flags: (target class, target objId) -> flag (C15) */
	Common::Array<SaveEnabled> enabled;
	/** VCVariable: (objId, value, type & 0x7f) (H46; the type's 0x80 bit is kept from the base) */
	Common::Array<SaveVar> vars;
	/** VCGameState +0x28..+0x34: Node, Location, ViewPoint, View (H65) */
	uint32 start[4];
	/** la0: VCInventory objects (H66) */
	Common::Array<uint32> inventories;
	/** l64: media players [AssetRef][flag][position] (H67) */
	Common::Array<U32Row<3> > players;
	/** ldc: EvidenceIcons [id][active] (H66) */
	Common::Array<U32Row<2> > evidence;
	/** l118: evidence-kit icons (H66) */
	Common::Array<uint32> kit;
	/** l154: running timers [id][remaining ms][periodic] (H67) */
	Common::Array<U32Row<3> > timers;
	/** f1a4: the CharView whose dialogue box was shown (H126) */
	uint32 charView;
	/** data of 0x56 / 0x58 / 0x5a / 0x5b / 0x5c: AssetRef / Conversation ids, little-endian (H178 / H186 / H262) */
	Common::Array<uint32> convHistory;
	Common::Array<uint32> notes;
	Common::Array<uint32> inbox;
	Common::Array<uint32> read;
	Common::Array<uint32> pending;
	/** the VCGameState fields not decoded (kept from the base; GsExtra() for a new game, H476) */
	GsExtra extra;
	/**
	 * H475: the text of every string variable (type & 0x7f == 3): (VCVariable objId, VCString text with its NUL). The
	 * variable's value is the VCString's objId — an allocation detail the writer chooses (saveWrite()).
	 */
	Common::Array<SaveString> strings;
	/** H982: the VCPhoto records (class 0x59), objId order (the objIds are an allocation detail the writer chooses) */
	Common::Array<Photo> photos;
	/**
	 * C190 (fo-163): header +0x10 of the file the state was read from — the objId counter. The original keeps the
	 * loaded file's counter (ids used and gone stay used): fo-163 loaded a port save with counter 0x14d4 (photo 0x14d3)
	 * and saved 0x14d4. The writer never writes a lower counter (0 = none).
	 */
	uint32 nextId;

	SaveState() : charView(0), nextId(0) { start[0] = start[1] = start[2] = start[3] = 0; }
	bool operator==(const SaveState &o) const;
	bool operator!=(const SaveState &o) const { return !(*this == o); }

	/** The state a gam holds (every decoded field); for XFiles.gam the VCGameState parts are empty. */
	static SaveState fromGam(const Hdb &g);
};

/** What saveWrite() could not store (and what saveBuild() added). */
struct WriteReport {
	/** enabled flags of objects without a VCEnabled record in the base (the original would add a record) */
	Common::Array<U32Pair> missingEnabled;
	/** variables without a VCVariable record in the base */
	Common::Array<uint32> missingVars;
	/** blobs appended at the end of the file (did not fit their old place) */
	Common::StringArray appended;
	/** string variables whose text changed: (variable, new VCString objId) (H475) */
	Common::Array<U32Pair> strings;
	/** string variables of the state that are not string variables of the base */
	Common::Array<uint32> missingStrings;
	/** VCEnabled records added by saveBuild() (H477): (target class, target objId) */
	Common::Array<U32Pair> addedEnabled;

	bool operator==(const WriteReport &o) const {
		return missingEnabled == o.missingEnabled && missingVars == o.missingVars && appended == o.appended &&
		       strings == o.strings && missingStrings == o.missingStrings && addedEnabled == o.addedEnabled;
	}
};

/** How saveWriteWith() stores what does not fit in place. */
struct WriteMode {
	/**
	 * appends start at a multiple of 8 (every file of the original is 8-aligned, H470); AU's default path keeps the
	 * unaligned append (pre-registered check AU1 predicts its exact file size)
	 */
	bool align;
	/** a VCEnabled flag without a record gets a new record + rebuilt 0x46 index (H477) instead of a report */
	bool addMissing;
	WriteMode() : align(false), addMissing(false) {}
	WriteMode(bool a, bool m) : align(a), addMissing(m) {}
};

/** The VCGameState record's objId (one per save). */
Opt<uint32> gameStateId(const Hdb &g);

/**
 * Write `st` over `base` (a save written by the original, H400 / H401): the new file's bytes and what could not be
 * stored. False (err set) if the base has no VCGameState (XFiles.gam: use saveBuild()). Rust `save::write`.
 */
bool saveWrite(const Hdb &base, const SaveState &st, Bytes &out, WriteReport &rep, Common::String *err = nullptr);

/** saveWrite() with a WriteMode. Rust `save::write_with`. */
bool saveWriteWith(const Hdb &base, const SaveState &st, WriteMode mode, Bytes &out, WriteReport &rep,
                   Common::String *err = nullptr);

/**
 * HYPOTHESIS H470 (static: XFiles.gam vs Temp.gam and the 47 saves, every one with the same structure; FUN_0048ecd0
 * named by H401, not traced): a save **built from XFiles.gam** without any save of the original — the game start's
 * classes added as the original lays them out (VCGameState 0x57 objId 0x14cb, then 0x56 / 0x58 / 0x5a / 0x5b / 0x5c =
 * 0x14cc..0x14d0, each a 264-byte root leaf + its record appended 8-aligned; the class list grows to 9 entries with an
 * interior root, H472; header +0x0c 4 -> 10, +0x10 0x14cb -> 0x14d1), then `st` written over it with saveWriteWith()
 * (aligned appends, missing VCEnabled records added). A new game's empty ` scGameLanguage` becomes 'english' (every
 * save of the original holds it; H92 SetLanguage sets it at game start — strings are not modelled in the core). The
 * result is checked with Db::validate (Zeffuro's container checks). Rust `save::build`.
 */
bool saveBuild(const Hdb &gam, const SaveState &st, Bytes &out, WriteReport &rep, Common::String *err = nullptr);

/** A gam that can serve as the base of a save (has a VCGameState, H401). */
bool isSave(const Common::Path &path);

/** A save name as a file name: the characters FUN_00486e60 lets one type (digits, A–Z, space, "-(),"), at most 21. */
Common::String saveSanitize(const Common::String &name);

/**
 * A file name the save slots use in their directory: `slots.txt`, or `<name>.x` with `name` as saveSanitize() leaves
 * it (non-empty, <= 21 of `A–Z 0–9 space -(),`, no outer spaces) — never a path, never `..`.
 */
bool isSlotFile(const Common::String &file);

} // End of namespace XFiles

#endif
