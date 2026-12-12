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

#ifndef XFILES_WORLD_COMPUTER_H
#define XFILES_WORLD_COMPUTER_H

#include "xfiles/world/types.h"

namespace XFiles {

class World;

/**
 * Port of the types / free functions of Shiloh `world/computer.rs` (Rust module `world::procs::computer`) —
 * H570–H578, H790–H798: the FBI computer's native screens (login, ING database, media index, photo album, e-mail,
 * address lists). The item lists and directories come from the user's `XFiles.exe` (`exetables::PcTables`).
 * The `World` methods of computer.rs are declared in world.h and implemented in computer.cpp.
 * File-local in computer.cpp: ALARM, MEDIA_FORWARD, MEDIA_TUG_*, SBASE_FIELD, PHOTO_* (private), ALBUM_*, CAMERA_MAX,
 * FWD_*, NOTE_SUBJECT, CARD_*, VAR_* (private), COOK_*, ADDR_CARDS_ITEM, POST_FOUND, POST_MISSING, WONG_RECORD,
 * WAREHOUSE_*, POLICE_TEXT, NSA_*, ING_FORWARD, ING_NO_NOTES, NOT_FOUND_TEXT, CONGESTION_TEXT, LOGIN_CARET_BASE,
 * `addrTables`, PhoneTarget (+ `of`), `ingChar`, `editTyped`, `bareNumber`, `lastChars`.
 */

/** Text face (Arial for SetIItemText 'H', else Courier New) */
enum Face {
	kFaceCourier,
	kFaceArial
};

/** A text object's style: face, weight, pixel size, colour, alignment, wrapping (aggregate; no Rust Default) */
struct Style {
	Face face;
	bool bold;
	/** pixel size */
	byte size;
	Arr<byte, 3> colour;
	/** 0 centre, 1 left, 2 right ('c' / 'l' / 'r') */
	byte align;
	bool wrap;
	bool operator==(const Style &o) const {
		return face == o.face && bold == o.bold && size == o.size && colour == o.colour && align == o.align && wrap == o.wrap;
	}
	bool operator!=(const Style &o) const { return !(*this == o); }
};

/** Black Courier New 14, left aligned: the computer's default text style */
const Style COURIER14 = {kFaceCourier, false, 14, {0, 0, 0}, 1, false};

/** The engine's colour index -> RGB (H893: index 8 = RGB(160,160,164); index 6 red, R36): 0 white, 1 cyan, 2 magenta,
 * 3 blue, 4 yellow, 5 green, 6 red, 7 grey, 8 (160,160,164); 0x12 is taken as black (every "default" text, H574) */
Arr<byte, 3> colour(uint32 i);

/** Where an item's text comes from: an AssetRef (kind 0 string resource, kind 4 text, kind 1 / 3 text file) or a
 * native string — Rust enum with data. */
struct Src {
	enum Tag {
		kSrcAsset,    ///< Asset(asset)
		kSrcStr,      ///< Str(str)
		kSrcMailLine, ///< H577: header line `line` (0 = "From:", 1 = "Subject:") of a mail AssetRef's text: MailLine(asset, line)
		kSrcNotes     ///< H797: several text AssetRefs, one entry each (the note pad's notes of a day): Notes(notes)
	} tag;
	uint32 asset;
	Common::String str;
	byte line;
	Common::Array<uint32> notes;
	Src() : tag(kSrcAsset), asset(0), line(0) {}
	bool operator==(const Src &o) const {
		return tag == o.tag && asset == o.asset && str == o.str && line == o.line && notes == o.notes;
	}
	bool operator!=(const Src &o) const { return !(*this == o); }
	static Src Asset(uint32 a) { Src s; s.tag = kSrcAsset; s.asset = a; return s; }
	static Src Str(const Common::String &t) { Src s; s.tag = kSrcStr; s.str = t; return s; }
	static Src MailLine(uint32 a, byte n) { Src s; s.tag = kSrcMailLine; s.asset = a; s.line = n; return s; }
	static Src Notes(const Common::Array<uint32> &n) { Src s; s.tag = kSrcNotes; s.notes = n; return s; }
};

/** The FBI computer's native screen state (H570–H578). Rust `Pc::default()` = the default constructor. */
struct Pc {
	/** item -> (text, style): native texts and asset texts put into items */
	Common::Array<Tup3<uint32, Src, Style> > texts;
	/** item -> style: SetIItemText's text style, the text = the item's H176 AssetRef */
	Common::Array<Tup2<uint32, Style> > styles;
	/** item -> (text, style): text panels */
	Common::Array<Tup3<uint32, Src, Style> > panels;
	/** the current panel item (ScrollTextInit / ScrollTextList / InitEmailRead) */
	Opt<uint32> panelItem;
	/** H575: the ING screen's typed text */
	Common::String ing;
	/** H575: a record is shown; INGDisplayCook's one-time post done; the object Forward sends (record name, article,
	 * mail or note-pad day item; 0 = none) */
	bool ingShown;
	bool ingCookPosted;
	uint32 lastShown;
	/** H577: EmailInit 'P' (the PDA's mail screen, Courier 12) instead of 'C' (the computer's, Courier 14) */
	bool mailPda;
	/** H790: the media index's typed key words */
	Common::String media;
	/** H791: the main text scroller's first line shown (MainScroll over a text panel); the front clamps it and writes
	 * back the largest first line (`scrollMax`) and a page (`scrollPage`, lines) of the laid-out panel */
	uint scroll;
	Opt<uint> scrollMax;
	uint scrollPage;
	/** H892: the largest first line from which MainScroll 2 (page up) goes to the top; the front writes it */
	uint scrollToTop;
	/** H793: the photo album (VCPhoto objects, class 0x59, in the game state's order): (picture AssetRef, downloaded) */
	Common::Array<Tup2<uint32, bool> > photos;
	/** C306: per photo (parallel to `photos`) the VCPhoto's f68 / rect — a camera shot's video time (1/600 s) and its
	 * crop of the 600x240 frame; None (or missing) = TakePhoto's picture record (H982's template) */
	Common::Array<Opt<Tup2<uint32, Arr<int16, 4> > > > photoFrames;
	/** H793: the camera's photo count (<= 24) */
	uint32 camera;
	/** H793: the first downloaded photo shown and the enlarged photo (index into `photos`) */
	uint photoOffset;
	Opt<uint> enlarged;
	/** H793: PhotoInit ran and PhotoClose did not (the thumbnails exist) */
	bool albumOpen;
	/** H794: SBase's typed text and the number of dots shown */
	Common::String sbase;
	uint sbaseDots;
	/** H796: ForwardObject's kind ('I' / 'M' / 'N') and the enclosure name counter */
	byte forward;
	uint enclosure;
	/** H797: the address lists — the cards (the enabled AssetRefs of item 0xb0ff, each with its selected flag), To, Cc,
	 * the PDA list */
	Common::Array<Tup2<uint32, bool> > addrCards;
	Common::Array<uint32> addrTo;
	Common::Array<uint32> addrCc;
	Common::Array<uint32> addrPda;
	/** H797: the first row shown, the last configured picker kind, and the list CreateAddrList fills ('T' To, 'C' Cc,
	 * 'P' the PDA list) */
	uint addrOffset;
	byte addrKind;
	byte addrTarget;

	Pc() : ingShown(false), ingCookPosted(false), lastShown(0), mailPda(false), scroll(0), scrollPage(0), scrollToTop(0),
	       camera(0), photoOffset(0), albumOpen(false), sbaseDots(0), forward(0), enclosure(0), addrOffset(0), addrKind(0),
	       addrTarget(0) {}
};

/** H790: the media screen's typed-text field, its caret, the "Results on" text */
const uint32 MEDIA_FIELD = 0xc63a;
const uint32 MEDIA_CARET = 0xfbba;
const uint32 MEDIA_RESULTS = 0xd6ff;
/** H794: the SBase caret, at (170 + 10 n, 200) */
const uint32 SBASE_CARET = 0xfbbc;
/** H793: the enlargement item */
const uint32 PHOTO_ENLARGED = 0xc8c4;
/** ING screen items: the typed-text field, its caret, the message / result area */
const uint32 ING_FIELD = 0xc636;
const uint32 ING_CARET = 0xfbe1;
const uint32 ING_MESSAGE = 0xe3e8;
/** H578: the login caret 0xfbe5 */
const uint32 LOGIN_CARET = 0xfbe5;
/** Courier New 14: 8 px per character (fo-069 k23: the 14-character user name's cells 8 px apart) */
const int32 COURIER14_ADVANCE = 8;

/** One ING record (H575): the key item (entry 0 = the databases' letters, 1.. = the names), the item whose list holds
 * the record's texts, the photo and frame items, the field notes (0 = none) (private in Rust) */
struct IngRecord {
	uint32 key, texts, photo, frame, notes;
	IngRecord() : key(0), texts(0), photo(0), frame(0), notes(0) {}
	/** Rust `impl From<&[u32; 5]> for IngRecord` */
	static IngRecord from(const Arr<uint32, 5> &a) {
		IngRecord r;
		r.key = a[0]; r.texts = a[1]; r.photo = a[2]; r.frame = a[3]; r.notes = a[4];
		return r;
	}
};

/** What an ING lookup came to (private in Rust) */
enum IngOutcome {
	/** a record is on screen (Forward usable) */
	kIngRecord,
	/** a fixed reply is in the message area, nothing to forward */
	kIngReply,
	kIngMissing,
	kIngCongested
};

/** The text of an AssetRef as Unicode: kind 4 = the blob's cp1251 text, kind 0 = an XfilesT.dll string (H260), other kinds: None (files are read by the front-end ... */
Opt<Common::String> assetString(const World &w, uint32 asset);
/** [`asset_string`] with `strings` as the string table laid over the HDB's own (None: the HDB's alone; H2390) */
Opt<Common::String> assetStringIn(const World &w, uint32 asset, const Common::HashMap<uint32, Common::String> *strings);
/** An AssetRef of kind 1 / 3 whose file is a text (.txt / .xtx entries) */
bool isTextFile(const World &w, uint32 asset);
/** Unicode → cp1251 bytes (inverse of [`cp1251`] for ASCII, А..я, Ё, ё; anything else '?') (H650) */
Common::Array<byte> toCp1251(const Common::String &s);
/** H2306: cp1252 bytes (English data) → Unicode as [`cp1251`] does it: the same punctuation to ASCII, the rest Latin-1 */
Common::String cp1252(Slice<byte> b);
/** cp1251 bytes → Unicode (Cyrillic А..я, Ё, ё; ASCII as is) */
Common::String cp1251(Slice<byte> b);
/** A text file's text as shown (H576): a tab → 4 spaces, a CR next to an LF dropped, a lone CR → LF */
Common::String normalize(const Common::String &t);
/** H577 / H798: a mail text's header lines — (line 2, line 3, the rest) split at "\n" (the line after "To:" = "From: …", then "Subject: …") */
Tup3<Common::String, Common::String, Common::String> mailHeader(const Common::String &text);

} // End of namespace XFiles

#endif
