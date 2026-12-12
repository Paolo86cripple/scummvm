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

#include "common/textconsole.h"
#include "xfiles/exetables.h"

namespace XFiles {

/** RU 1.00 `XFiles.exe` (SHA-256 eae65c27…59ce) */
static const uint32 RU100_SIZE = 3360768;
static const uint32 RU100_TIMESTAMP = 0x356109e8;
static const uint64 RU100_FNV = 0xed9a5dbb96ba0e25ULL;
/** EN DVD Edition `XFiles.exe` (`English/MININST/XFILES.EXE`, FileVersion 2.05.00; SHA-256 1c7385b1…a2ad) */
static const uint32 ENDVD_SIZE = 3379200;
static const uint32 ENDVD_TIMESTAMP = 0x378cfe55;
static const uint64 ENDVD_FNV = 0x7752e441ea656257ULL;
/**
 * German retail CD set `XFILES.EXE` (disc 1 `MININST/XFILES.EXE`, FileVersion 1.00.19, InternalName "Agrippa";
 * SHA-256 d1cfec26…e1d6)
 */
static const uint32 DE10019_SIZE = 3376128;
static const uint32 DE10019_TIMESTAMP = 0x35ca20b3;
static const uint64 DE10019_FNV = 0x9b3cc4dea05848c8ULL;

static Opt<uint16> u16le(const byte *d, uint32 len, uint64 o) {
	if (o + 2 > len)
		return Opt<uint16>();
	return Opt<uint16>((uint16)(d[o] | (d[o + 1] << 8)));
}

static Opt<uint32> u32le(const byte *d, uint32 len, uint64 o) {
	if (o + 4 > len)
		return Opt<uint32>();
	return Opt<uint32>((uint32)d[o] | ((uint32)d[o + 1] << 8) | ((uint32)d[o + 2] << 16) | ((uint32)d[o + 3] << 24));
}

bool Image::create(const byte *d, uint32 len, Image &out) {
	Opt<uint32> pe32 = u32le(d, len, 0x3c);
	if (!pe32)
		return false;
	uint64 pe = *pe32;
	if (pe + 4 > len || memcmp(d + pe, "PE\0\0", 4) != 0)
		return false;
	Opt<uint16> nsec = u16le(d, len, pe + 6);
	Opt<uint16> opt = u16le(d, len, pe + 20);
	if (!nsec || !opt)
		return false;
	Opt<uint32> timestamp = u32le(d, len, pe + 8);
	if (!timestamp)
		return false;
	Opt<uint32> base = u32le(d, len, pe + 24 + 28);
	if (!base)
		return false;
	Image img;
	img._d = d;
	img._len = len;
	img.base = *base;
	img.timestamp = *timestamp;
	for (uint i = 0; i < *nsec; i++) {
		uint64 s = pe + 24 + *opt + 40 * (uint64)i;
		Opt<uint32> sva = u32le(d, len, s + 12), vs = u32le(d, len, s + 8), rs = u32le(d, len, s + 16),
		            ro = u32le(d, len, s + 20);
		if (!sva || !vs || !rs || !ro)
			return false;
		Sec sec;
		sec.sva = *sva;
		sec.vs = *vs;
		sec.rs = *rs;
		sec.ro = *ro;
		img._secs.push_back(sec);
	}
	out = img;
	return true;
}

Opt<uint32> Image::u32At(uint32 va) const {
	if (va < base)
		return Opt<uint32>();
	uint32 rva = va - base;
	const Sec *f = nullptr;
	for (uint i = 0; i < _secs.size() && !f; i++) {
		const Sec &s = _secs[i];
		if (s.sva <= rva && rva + 4 <= s.sva + MAX(s.vs, s.rs))
			f = &s;
	}
	if (!f)
		return Opt<uint32>();
	uint32 o = rva - f->sva;
	if (o + 4 > f->rs)
		return Opt<uint32>();
	return u32le(_d, _len, (uint32)(f->ro + o));
}

Opt<Bytes> Image::cstrAt(uint32 va) const {
	Bytes out;
	for (uint32 k = 0; k < 256; k++) {
		uint32 a = va + k;
		if (a < base)
			return Opt<Bytes>();
		uint32 rva = a - base;
		const Sec *f = nullptr;
		for (uint i = 0; i < _secs.size() && !f; i++) {
			const Sec &s = _secs[i];
			if (s.sva <= rva && rva < s.sva + s.rs)
				f = &s;
		}
		if (!f)
			return Opt<Bytes>();
		uint32 o = f->ro + rva - f->sva;
		if (o >= _len)
			return Opt<Bytes>();
		byte b = _d[o];
		if (b == 0)
			return Opt<Bytes>(out);
		out.push_back(b);
	}
	return Opt<Bytes>();
}

static uint64 fnv1a(const byte *d, uint32 len) {
	uint64 h = 0xcbf29ce484222325ULL;
	for (uint32 i = 0; i < len; i++)
		h = (h ^ d[i]) * 0x00000100000001b3ULL;
	return h;
}

struct VaMap {
	uint32 ru, other;
};

/**
 * H2300 (static): RU 1.00 table address -> the EN DVD Edition's. Each EN table holds the RU table's dwords unchanged
 * (string pointers aside); located by the code that references it (the RU code around each reference, relocated
 * dwords and call / jump offsets masked, matched once in the EN `.text`) and by the table's own bytes.
 */
static const VaMap EN_DVD_VA[] = {
	{0x659ac0, 0x65e1a0}, // ING_RECORDS
	{0x658da8, 0x65d148}, // MEDIA_KEYS
	{0x6548d0, 0x65bdb8}, // CHEATS
	{0x656040, 0x65ecb0}, // PHONES
	{0x659a00, 0x657930}, // SUICIDE_NOTES
	{0x659f70, 0x65e650}, // ING_REPLIES
	{0x658de8, 0x65d188}, // MEDIA_REPLIES
	{0x658518, 0x658f88}, // NOTE_REPLIES
	{0x6549a8, 0x65be90}, // MEL_SHOT_LAYOUTS
	{0x6549a0, 0x65be88}, // SUICIDE_NOTE_LAYOUTS
	{0x6599d0, 0x657900}, // SMOL_PICK_VIEWS
	{0x654c10, 0x65a558}, // CURSORS
	{0x65b768, 0x658e48}, // SAVE_SLOT_ITEMS
	{0x65b778, 0x658e58}, // LOAD_SLOT_ITEMS
	{0x6584b8, 0x658f28}, // NOTE_DAYS (H2302: the EN code reads it through a day-order table)
	{0x658520, 0x658f90}, // NOTE_KEYS
	{0x658620, 0x659090}, // NOTE_DAY3_EXTRA
	{0x655fa0, 0x6581e0}, // VOLUME_BARS
	{0x659aa0, 0x65e180}, // ING_VALUE_ITEMS / ING_VALUES
	{0x659a80, 0x65e160}, // ING_LABEL_ITEMS / ING_LABELS
	{0x6560e0, 0x65ed50}, // PHONE_REFUSALS
	{0x656100, 0x65ed70}, // PHONE_LONG_DISTANCE
	{0x65c380, 0x6609f8}, // EXT_KINDS
	{0x659a10, 0x65e0f0}, // ING_PHONES
	{0x659a70, 0x65e150}, // ING_PLATES
	{0x657660, 0x65dc40}, // SBASE_DOTS
	{0x6581e0, 0x657940}, // PHOTO_SLOTS
	{0x658628, 0x659098}, // NOTE_LETTERS
	{0x6587e8, 0x6584d0}, // RECIPIENTS
	{0x6b1d40, 0x6b63a0}, // ENCLOSURES (.data, +0x4660 as all the .data tables below)
	{0x6b1cf0, 0x6b6350}, // ENCLOSURE_EXT
	{0x6b1e30, 0x6b6490}, // ADDR_TO_BOX
	{0x6b1e40, 0x6b64a0}, // ADDR_CC_BOX
	{0x6b1e4c, 0x6b64ac}, // ADDR_PDA_ONE
	{0x6b1e50, 0x6b64b0}, // ADDR_PDA_ROWS
	{0x6b1e78, 0x6b64d8}, // ADDR_TO_ROWS
	{0x6b1e90, 0x6b64f0}, // ADDR_TO_MARKS
	{0x6b1ea8, 0x6b6508}, // ADDR_CC_ROWS
	{0x6b1ec0, 0x6b6520}, // ADDR_CC_MARKS
	{0x6b1d70, 0x6b63d0}, // MAIL_ROWS_PC
	{0x6b1dd0, 0x6b6430}, // MAIL_ROWS_PDA
};

/**
 * H2320 (static): RU 1.00 table address -> the German 1.00.19 build's, found as EN_DVD_VA was (H2300). Every table's
 * bytes (relocated string pointers compared by the strings they point to) occur once in the German exe, and the code
 * that references it — the RU code (`r`) and / or the EN 2.05 code (`e`), relocated dwords and call / jump offsets
 * masked — matches once in the German `.text` and names the same address. Where the EN code differs from the RU code
 * the German code follows the EN one (the note pad's day-order table, H2302 / H2321). The `.data` tables all moved by
 * +0x3030.
 */
static const VaMap DE_10019_VA[] = {
	{0x659ac0, 0x65be20}, // ING_RECORDS (r e)
	{0x658da8, 0x65b0e8}, // MEDIA_KEYS (r e)
	{0x6548d0, 0x656918}, // CHEATS (r e)
	{0x656040, 0x6580a0}, // PHONES (r e)
	{0x659a00, 0x65bd60}, // SUICIDE_NOTES (r e)
	{0x659f70, 0x65c2d0}, // ING_REPLIES (r e)
	{0x658de8, 0x65b128}, // MEDIA_REPLIES (r e)
	{0x658518, 0x65a848}, // NOTE_REPLIES (e)
	{0x6549a8, 0x6569f0}, // MEL_SHOT_LAYOUTS (r e)
	{0x6549a0, 0x6569e8}, // SUICIDE_NOTE_LAYOUTS (r e)
	{0x6599d0, 0x65bd30}, // SMOL_PICK_VIEWS (r e)
	{0x654c10, 0x656c68}, // CURSORS (r e)
	{0x65b768, 0x65dee8}, // SAVE_SLOT_ITEMS (r e)
	{0x65b778, 0x65def8}, // LOAD_SLOT_ITEMS (r e)
	{0x6584b8, 0x65a7e8}, // NOTE_DAYS (e; read through a day-order table, 0x6b4a30, as in EN: H2321)
	{0x658520, 0x65a850}, // NOTE_KEYS (r e)
	{0x658620, 0x65a950}, // NOTE_DAY3_EXTRA (e)
	{0x655fa0, 0x658000}, // VOLUME_BARS (r e)
	{0x659aa0, 0x65be00}, // ING_VALUE_ITEMS / ING_VALUES (r e)
	{0x659a80, 0x65bde0}, // ING_LABEL_ITEMS / ING_LABELS (r e)
	{0x6560e0, 0x658140}, // PHONE_REFUSALS (r e)
	{0x656100, 0x658160}, // PHONE_LONG_DISTANCE (r e)
	{0x65c380, 0x65eb18}, // EXT_KINDS (r e; the same 45 extension strings)
	{0x659a10, 0x65bd70}, // ING_PHONES (r e)
	{0x659a70, 0x65bdd0}, // ING_PLATES (r e)
	{0x657660, 0x659700}, // SBASE_DOTS (r e)
	{0x6581e0, 0x65a510}, // PHOTO_SLOTS (r e)
	{0x658628, 0x65a958}, // NOTE_LETTERS (r e)
	{0x6587e8, 0x65ab20}, // RECIPIENTS (r e)
	{0x6b1d40, 0x6b4d70}, // ENCLOSURES (e; the same 9 name strings)
	{0x6b1cf0, 0x6b4d20}, // ENCLOSURE_EXT (no code reference in any build: its bytes, once, at the .data shift)
	{0x6b1e30, 0x6b4e60}, // ADDR_TO_BOX (r e)
	{0x6b1e40, 0x6b4e70}, // ADDR_CC_BOX (r e)
	{0x6b1e4c, 0x6b4e7c}, // ADDR_PDA_ONE (r e)
	{0x6b1e50, 0x6b4e80}, // ADDR_PDA_ROWS (r e)
	{0x6b1e78, 0x6b4ea8}, // ADDR_TO_ROWS (r e)
	{0x6b1e90, 0x6b4ec0}, // ADDR_TO_MARKS (r e)
	{0x6b1ea8, 0x6b4ed8}, // ADDR_CC_ROWS (r e)
	{0x6b1ec0, 0x6b4ef0}, // ADDR_CC_MARKS (r e)
	{0x6b1d70, 0x6b4da0}, // MAIL_ROWS_PC (r e)
	{0x6b1dd0, 0x6b4e00}, // MAIL_ROWS_PDA (r e)
};

/**
 * H2301 (static): the EN build has no "Article" / "Field Notes" literals; its code shows an AssetRef's text instead
 * (kind 0, a string of `XfilesT.dll`): these two
 */
static const uint32 ENDVD_ARTICLE_SUBJECT_ASSET = 0x172a1;
static const uint32 ENDVD_FIELD_NOTES_ASSET = 0x10767;

Opt<uint32> buildVa(Build b, uint32 ru) {
	switch (b) {
	case kBuildRu100:
		return Opt<uint32>(ru);
	case kBuildEnDvd:
		for (uint i = 0; i < ARRAYSIZE(EN_DVD_VA); i++)
			if (EN_DVD_VA[i].ru == ru)
				return Opt<uint32>(EN_DVD_VA[i].other);
		return Opt<uint32>();
	case kBuildDe10019:
		for (uint i = 0; i < ARRAYSIZE(DE_10019_VA); i++)
			if (DE_10019_VA[i].ru == ru)
				return Opt<uint32>(DE_10019_VA[i].other);
		return Opt<uint32>();
	default:
		return Opt<uint32>();
	}
}

Opt<Build> identifyHead(const byte *head, uint32 len) {
	if (len < 2 || head[0] != 'M' || head[1] != 'Z')
		return Opt<Build>();
	Opt<uint32> pe32 = u32le(head, len, 0x3c);
	if (!pe32)
		return Opt<Build>();
	uint64 pe = *pe32;
	if (pe + 4 > len || memcmp(head + pe, "PE\0\0", 4) != 0)
		return Opt<Build>();
	Opt<uint32> ts = u32le(head, len, pe + 8);
	if (!ts)
		return Opt<Build>();
	switch (*ts) {
	case RU100_TIMESTAMP:
		return Opt<Build>(kBuildRu100);
	case ENDVD_TIMESTAMP:
		return Opt<Build>(kBuildEnDvd);
	case DE10019_TIMESTAMP:
		return Opt<Build>(kBuildDe10019);
	default:
		return Opt<Build>();
	}
}

bool identify(const byte *d, uint32 len, Build &out, Common::String *err) {
	Image img;
	if (!Image::create(d, len, img)) {
		if (err)
			*err = "not a PE32 image";
		return false;
	}
	if (len == RU100_SIZE && img.timestamp == RU100_TIMESTAMP && fnv1a(d, len) == RU100_FNV) {
		out = kBuildRu100;
		return true;
	}
	if (len == ENDVD_SIZE && img.timestamp == ENDVD_TIMESTAMP && fnv1a(d, len) == ENDVD_FNV) {
		out = kBuildEnDvd;
		return true;
	}
	if (len == DE10019_SIZE && img.timestamp == DE10019_TIMESTAMP && fnv1a(d, len) == DE10019_FNV) {
		out = kBuildDe10019;
		return true;
	}
	if (err) {
		uint64 h = fnv1a(d, len);
		*err = Common::String::format("unknown build (size %u, PE timestamp %#x, fnv 0x%08x%08x); only RU 1.00, the EN DVD "
		                              "Edition and the German 1.00.19 are mapped",
		                              len, img.timestamp, (uint32)(h >> 32), (uint32)h);
	}
	return false;
}

namespace {

/** Virtual address (RU 1.00; other builds: buildVa()) and row count of a table. */
struct Va {
	uint32 a;
	uint n;
};

/** Virtual addresses (RU 1.00) and row layouts. Values: see the tables' users and RE_NOTES. */
namespace VaTab {
/** H575: (name-key item, record item, photo item, frame item, field notes AssetRef) x 60 */
const Va ING_RECORDS = {0x659ac0, 60};
/** H790: the media index's 16 key items */
const Va MEDIA_KEYS = {0x658da8, 16};
/** H191: (trigger, action list) per cheat code (the codes are item 0x1190d's texts in the HDB) */
const Va CHEATS = {0x6548d0, 26};
/** (number text AssetRef, trigger, action list) per phone number */
const Va PHONES = {0x656040, 13};
/** H1863: the three suicide-note AssetRefs (Suicide1..3.txt) */
const Va SUICIDE_NOTES = {0x659a00, 3};
/** H797: ING record name AssetRef -> reaction item */
const Va ING_REPLIES = {0x659f70, 18};
/** H797: media article -> reaction item */
const Va MEDIA_REPLIES = {0x658de8, 10};
/** H797: note pad day item -> reaction item (stride 12: the third dword is not read here) */
const Va NOTE_REPLIES = {0x658518, 22};
/** the "Mel shot" layouts (hotspot 666) */
const Va MEL_SHOT_LAYOUTS = {0x6549a8, 5};
/** the suicide-note layouts (hotspots 100 / 500) */
const Va SUICIDE_NOTE_LAYOUTS = {0x6549a0, 2};
/** H730: each Smolnikoff goon's Views by pick (stride 16: the fourth dword is unused) */
const Va SMOL_PICK_VIEWS = {0x6599d0, 3};
/** H69: the VCCursor ids the application builds at start */
const Va CURSORS = {0x654c10, 12};
/** H72 / H142: the save screen's three slot text items */
const Va SAVE_SLOT_ITEMS = {0x65b768, 3};
/** H72: the load screen's three slot text items */
const Va LOAD_SLOT_ITEMS = {0x65b778, 3};
/** H624: the note pad's day items (InterfaceItems whose AssetRefList holds a day's notes) */
const Va NOTE_DAYS = {0x6584b8, 23};
/** H624: each day's key note (stride 12, first dword; the last row is not an AssetRef) */
const Va NOTE_KEYS = {0x658520, 23};
/** H624: the two extra notes day 3's address link needs */
const Va NOTE_DAY3_EXTRA = {0x658620, 2};
/** H189: the four volume bars' level pictures (dialog, music, effect, game) x 10 levels */
const Va VOLUME_BARS = {0x655fa0, 4};
/** H190: the ING record's eight value text items and their eight label items */
const Va ING_VALUE_ITEMS = {0x659aa0, 8};
const Va ING_LABEL_ITEMS = {0x659a80, 8};
/** H166: the phone's four refusal recordings (trigger, action list), then the long-distance recording */
const Va PHONE_REFUSALS = {0x6560e0, 4};
const Va PHONE_LONG_DISTANCE = {0x656100, 1};
/** H51: media file extension (string pointer) -> media kind */
const Va EXT_KINDS = {0x65c380, 45};
} // End of namespace VaTab

/**
 * The FBI computer's tables (RU 1.00 addresses, other builds: buildVa(); values: RE_NOTES H575 / H577 / H793 / H794 /
 * H796 / H797)
 */
namespace PcVa {
/** H575: (phone-number text, target) x 12 — target = a record position, or -1 the warehouse, -2 Seattle PD */
const Va ING_PHONES = {0x659a10, 12};
/** H575: rental plate text, its file text, NSA plate text, the "restricted" text */
const Va ING_PLATES = {0x659a70, 4};
/** H575: the record view's 8 label items and 8 value items */
const Va ING_LABELS = {0x659a80, 8};
const Va ING_VALUES = {0x659aa0, 8};
/** H794: SBase's dot items */
const Va SBASE_DOTS = {0x657660, 31};
/** H793: the album's thumbnail slots (row-major, 5 per row) */
const Va PHOTO_SLOTS = {0x6581e0, 20};
/** H797: (note-pad day index, recipient card, body text, subject text), 16 bytes a row */
const Va NOTE_LETTERS = {0x658628, 7};
/** H797: the recipients' address cards (position = reply index) */
const Va RECIPIENTS = {0x6587e8, 9};
/** H796: pointers to the 9 enclosure names; the ".DAT" suffix; the article subject word */
const Va ENCLOSURES = {0x6b1d40, 9};
const uint32 ENCLOSURE_EXT = 0x6b1cf0;
const uint32 ARTICLE_SUBJECT = 0x6b1ed8;
/** H797: the note-pad letter's fallback subject */
const uint32 FIELD_NOTES = 0x6b1a58;
/** H797: address rows / markers per picker kind */
const Va ADDR_TO_BOX = {0x6b1e30, 3};
const Va ADDR_CC_BOX = {0x6b1e40, 3};
const Va ADDR_PDA_ONE = {0x6b1e4c, 1};
const Va ADDR_PDA_ROWS = {0x6b1e50, 9};
const Va ADDR_TO_ROWS = {0x6b1e78, 5};
const Va ADDR_TO_MARKS = {0x6b1e90, 5};
const Va ADDR_CC_ROWS = {0x6b1ea8, 5};
const Va ADDR_CC_MARKS = {0x6b1ec0, 5};
/** H577: inbox rows (From x 8, Subject x 8, read marker x 8) of the computer and of the PDA */
const uint32 MAIL_ROWS_PC = 0x6b1d70;
const uint32 MAIL_ROWS_PDA = 0x6b1dd0;
} // End of namespace PcVa

/** An identified image: table reads take the RU 1.00 address and read the build's own (buildVa()). */
struct Tables {
	Image img;
	Build build;

	template<uint W>
	bool rows(uint32 ru, uint n, uint32 stride, Common::Array<U32Row<W> > &out) const {
		Opt<uint32> va = buildVa(build, ru);
		if (!va)
			return false;
		return img.rows<W>(*va, n, stride, out);
	}
	/** the text at this build's address of the RU 1.00 text at `ru` */
	Opt<Bytes> textAt(uint32 ru) const {
		Opt<uint32> va = buildVa(build, ru);
		if (!va)
			return Opt<Bytes>();
		return img.cstrAt(*va);
	}
};

Common::String outside(const char *what) {
	return Common::String::format("table %s is outside the image", what);
}

bool fail(Common::String *err, const Common::String &msg) {
	if (err)
		*err = msg;
	return false;
}

/** one dword per row, 4 bytes apart */
bool col(const Tables &img, const Va &t, const char *what, Common::Array<uint32> &out, Common::String *err) {
	Common::Array<U32Row<1> > r;
	if (!img.rows<1>(t.a, t.n, 4, r))
		return fail(err, outside(what));
	out.clear();
	for (uint i = 0; i < r.size(); i++)
		out.push_back(r[i][0]);
	return true;
}

bool pairs(const Tables &img, const Va &t, uint32 stride, const char *what, Common::Array<U32Pair> &out,
           Common::String *err) {
	if (!img.rows<2>(t.a, t.n, stride, out))
		return fail(err, outside(what));
	return true;
}

/**
 * Rust String::from_utf8_lossy: valid UTF-8 kept, each maximal invalid subpart replaced by U+FFFD; `valid` = no
 * replacement (Rust String::from_utf8 succeeds).
 */
Common::String utf8Lossy(const Bytes &b, bool *valid = nullptr) {
	Common::String s;
	bool ok = true;
	uint i = 0;
	const uint n = b.size();
	while (i < n) {
		byte c = b[i];
		if (c < 0x80) {
			s += (char)c;
			i++;
			continue;
		}
		uint need;
		byte lo = 0x80, hi = 0xbf;
		if (c >= 0xc2 && c <= 0xdf) {
			need = 1;
		} else if (c >= 0xe0 && c <= 0xef) {
			need = 2;
			if (c == 0xe0)
				lo = 0xa0;
			else if (c == 0xed)
				hi = 0x9f;
		} else if (c >= 0xf0 && c <= 0xf4) {
			need = 3;
			if (c == 0xf0)
				lo = 0x90;
			else if (c == 0xf4)
				hi = 0x8f;
		} else {
			s += "\xef\xbf\xbd";
			ok = false;
			i++;
			continue;
		}
		uint k = 1;
		while (k <= need && i + k < n) {
			byte x = b[i + k];
			if (k == 1 ? (x < lo || x > hi) : (x < 0x80 || x > 0xbf))
				break;
			k++;
		}
		if (k == need + 1) {
			for (uint j = 0; j < k; j++)
				s += (char)b[i + j];
		} else {
			s += "\xef\xbf\xbd";
			ok = false;
		}
		i += k;
	}
	if (valid)
		*valid = ok;
	return s;
}

Common::String lossy(const Bytes &b) {
	return utf8Lossy(b);
}

/** Rust String::from_utf8: false if not valid UTF-8. */
bool utf8(const Bytes &b, Common::String &out) {
	bool ok;
	Common::String s = utf8Lossy(b, &ok);
	if (!ok)
		return false;
	out = s;
	return true;
}

bool parsePc(const Tables &img, PcTables &pc, Common::String *err) {
	using namespace PcVa;
	Opt<Bytes> extB = img.textAt(ENCLOSURE_EXT);
	if (!extB)
		return fail(err, outside("ENCLOSURE_EXT"));
	Common::String ext = lossy(*extB);
	// the enclosure names: pointers (already this build's addresses)
	Common::Array<uint32> encl;
	if (!col(img, ENCLOSURES, "ENCLOSURES", encl, err))
		return false;
	pc.enclosures.clear();
	for (uint i = 0; i < encl.size(); i++) {
		Opt<Bytes> b = img.img.cstrAt(encl[i]);
		if (!b)
			return fail(err, outside("ENCLOSURES"));
		pc.enclosures.push_back(lossy(*b) + ext);
	}
	// H2301: a literal in RU 1.00, an AssetRef in the EN build; the German build's code pushes the same two AssetRef
	// ids (H2322)
	switch (img.build) {
	case kBuildRu100: {
		Opt<Bytes> a = img.textAt(ARTICLE_SUBJECT);
		if (!a)
			return fail(err, outside("ARTICLE_SUBJECT"));
		Opt<Bytes> f = img.textAt(FIELD_NOTES);
		if (!f)
			return fail(err, outside("FIELD_NOTES"));
		pc.articleSubject = lossy(*a);
		pc.articleSubjectAsset = Opt<uint32>();
		pc.fieldNotes = lossy(*f);
		pc.fieldNotesAsset = Opt<uint32>();
		break;
	}
	case kBuildEnDvd:
	case kBuildDe10019:
	default:
		pc.articleSubject = Common::String();
		pc.articleSubjectAsset = Opt<uint32>(ENDVD_ARTICLE_SUBJECT_ASSET);
		pc.fieldNotes = Common::String();
		pc.fieldNotesAsset = Opt<uint32>(ENDVD_FIELD_NOTES_ASSET);
		break;
	}
	Common::Array<U32Row<2> > ph;
	if (!img.rows<2>(ING_PHONES.a, ING_PHONES.n, 8, ph))
		return fail(err, outside("ING_PHONES"));
	pc.ingPhones.clear();
	for (uint i = 0; i < ph.size(); i++) {
		IngPhone p;
		p.text = ph[i][0];
		p.target = (int32)ph[i][1];
		pc.ingPhones.push_back(p);
	}
	if (!col(img, ING_PLATES, "ING_PLATES", pc.ingPlates, err) || !col(img, ING_LABELS, "ING_LABELS", pc.ingLabels, err) ||
	    !col(img, ING_VALUES, "ING_VALUES", pc.ingValues, err) || !col(img, SBASE_DOTS, "SBASE_DOTS", pc.sbaseDots, err) ||
	    !col(img, PHOTO_SLOTS, "PHOTO_SLOTS", pc.photoSlots, err))
		return false;
	if (!img.rows<4>(NOTE_LETTERS.a, NOTE_LETTERS.n, 16, pc.noteLetters))
		return fail(err, outside("NOTE_LETTERS"));
	if (!col(img, RECIPIENTS, "RECIPIENTS", pc.recipients, err) ||
	    !col(img, ADDR_TO_BOX, "ADDR_TO_BOX", pc.addrToBox, err) ||
	    !col(img, ADDR_CC_BOX, "ADDR_CC_BOX", pc.addrCcBox, err) ||
	    !col(img, ADDR_PDA_ONE, "ADDR_PDA_ONE", pc.addrPdaOne, err) ||
	    !col(img, ADDR_PDA_ROWS, "ADDR_PDA_ROWS", pc.addrPdaRows, err) ||
	    !col(img, ADDR_TO_ROWS, "ADDR_TO_ROWS", pc.addrToRows, err) ||
	    !col(img, ADDR_TO_MARKS, "ADDR_TO_MARKS", pc.addrToMarks, err) ||
	    !col(img, ADDR_CC_ROWS, "ADDR_CC_ROWS", pc.addrCcRows, err) ||
	    !col(img, ADDR_CC_MARKS, "ADDR_CC_MARKS", pc.addrCcMarks, err))
		return false;
	if (!img.rows<8>(MAIL_ROWS_PC, 3, 32, pc.mailRowsPc))
		return fail(err, outside("MAIL_ROWS_PC"));
	if (!img.rows<8>(MAIL_ROWS_PDA, 3, 32, pc.mailRowsPda))
		return fail(err, outside("MAIL_ROWS_PDA"));
	return true;
}

} // End of anonymous namespace

bool ExeTables::parse(const byte *d, uint32 len, ExeTables &out, Common::String *err) {
	using namespace VaTab;
	Build build;
	if (!identify(d, len, build, err))
		return false;
	Tables img;
	if (!Image::create(d, len, img.img))
		return fail(err, "not a PE32 image");
	img.build = build;
	ExeTables t;
	t.build = Opt<Build>(build);
	if (!img.rows<5>(ING_RECORDS.a, ING_RECORDS.n, 20, t.ingRecords))
		return fail(err, outside("ING_RECORDS"));
	if (!col(img, MEDIA_KEYS, "MEDIA_KEYS", t.mediaKeys, err) || !pairs(img, CHEATS, 8, "CHEATS", t.cheats, err))
		return false;
	if (!img.rows<3>(PHONES.a, PHONES.n, 12, t.phones))
		return fail(err, outside("PHONES"));
	if (!col(img, SUICIDE_NOTES, "SUICIDE_NOTES", t.suicideNotes, err) ||
	    !pairs(img, ING_REPLIES, 8, "ING_REPLIES", t.ingReplies, err) ||
	    !pairs(img, MEDIA_REPLIES, 8, "MEDIA_REPLIES", t.mediaReplies, err) ||
	    !pairs(img, NOTE_REPLIES, 12, "NOTE_REPLIES", t.noteReplies, err) ||
	    !col(img, MEL_SHOT_LAYOUTS, "MEL_SHOT_LAYOUTS", t.melShotLayouts, err) ||
	    !col(img, SUICIDE_NOTE_LAYOUTS, "SUICIDE_NOTE_LAYOUTS", t.suicideNoteLayouts, err))
		return false;
	if (!img.rows<3>(SMOL_PICK_VIEWS.a, SMOL_PICK_VIEWS.n, 16, t.smolPickViews))
		return fail(err, outside("SMOL_PICK_VIEWS"));
	if (!parsePc(img, t.pc, err))
		return false;
	if (!col(img, CURSORS, "CURSORS", t.cursors, err) ||
	    !col(img, SAVE_SLOT_ITEMS, "SAVE_SLOT_ITEMS", t.saveSlotItems, err) ||
	    !col(img, LOAD_SLOT_ITEMS, "LOAD_SLOT_ITEMS", t.loadSlotItems, err) ||
	    !col(img, NOTE_DAYS, "NOTE_DAYS", t.noteDays, err))
		return false;
	Common::Array<U32Row<1> > nk;
	if (!img.rows<1>(NOTE_KEYS.a, NOTE_KEYS.n, 12, nk))
		return fail(err, outside("NOTE_KEYS"));
	for (uint i = 0; i < nk.size(); i++)
		t.noteKeys.push_back(nk[i][0]);
	if (!col(img, NOTE_DAY3_EXTRA, "NOTE_DAY3_EXTRA", t.noteDay3Extra, err))
		return false;
	if (!img.rows<10>(VOLUME_BARS.a, VOLUME_BARS.n, 40, t.volumeBars))
		return fail(err, outside("VOLUME_BARS"));
	if (!col(img, ING_VALUE_ITEMS, "ING_VALUE_ITEMS", t.ingValueItems, err) ||
	    !col(img, ING_LABEL_ITEMS, "ING_LABEL_ITEMS", t.ingLabelItems, err) ||
	    !pairs(img, PHONE_REFUSALS, 8, "PHONE_REFUSALS", t.phoneRefusals, err))
		return false;
	Common::Array<U32Pair> ld;
	if (!pairs(img, PHONE_LONG_DISTANCE, 8, "PHONE_LONG_DISTANCE", ld, err))
		return false;
	if (!ld.empty())
		t.phoneLongDistance = Opt<U32Pair>(ld[0]);
	Common::Array<U32Pair> ek;
	if (!img.rows<2>(EXT_KINDS.a, EXT_KINDS.n, 8, ek))
		return fail(err, outside("EXT_KINDS"));
	for (uint i = 0; i < ek.size(); i++) {
		Opt<Bytes> b = img.img.cstrAt(ek[i][0]);
		ExtKind e;
		if (!b || !utf8(*b, e.ext))
			return fail(err, outside("EXT_KINDS strings"));
		e.kind = ek[i][1];
		t.extKinds.push_back(e);
	}
	out = t;
	return true;
}

ExeTables ExeTables::beside(const Common::Path &dir) {
	Common::Array<IoEntry> es;
	const IoEntry *exe = nullptr;
	if (ioReadDir(dir, es))
		for (uint i = 0; i < es.size() && !exe; i++)
			if (!es[i].isDir && es[i].name.equalsIgnoreCase("XFiles.exe"))
				exe = &es[i];
	if (!exe) {
		warning("xf: no XFiles.exe in %s: the exe's tables are empty (ING, media search, cheats, phone, notes, e-mail "
		        "replies disabled)",
		        dir.toString(Common::Path::kNativeSeparator).c_str());
		return ExeTables();
	}
	Bytes d;
	Common::String e;
	ExeTables t;
	if (ioRead(exe->path, d, &e) && ExeTables::parse(d.data(), d.size(), t, &e))
		return t;
	warning("xf: %s: %s: the exe's tables are empty (ING, media search, cheats, phone, notes, e-mail replies disabled)",
	        exe->path.toString(Common::Path::kNativeSeparator).c_str(), e.c_str());
	return ExeTables();
}

} // End of namespace XFiles
