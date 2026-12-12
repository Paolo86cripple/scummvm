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

#include "common/algorithm.h"
#include "common/endian.h"
#include "xfiles/exetables.h"
#include "xfiles/world/devices.h"
#include "xfiles/world/procs.h"
#include "xfiles/world/world.h"

namespace XFiles {

// Type-6 procedures decoded statically (H175–H198; static decode of XFiles.exe + HDB data, NOT traced — RE_NOTES
// H175–H198). Handler = the procedure-name table's entry; every effect below is a HYPOTHESIS behind its `Rules`
// switch. `World::execProc` calls `World::abProc` for the names its own arms do not handle.
//
// Native state the procedures keep (globals of XFiles.exe) lives in `Procs` (`World::px`).
// (Rust: `computer.rs` is a child module of procs.rs; here it is computer.cpp.)

namespace {

/** H189: the four volume bars' variables (dialog, music, effect, game); each bar's ten level pictures are the exe's
 * table (`Hdb::exe->volumeBars`) */
const uint32 VOLUME_VARS[4] = {0x3d0, 0x3d1, 0x3d2, 0x3d3};

struct PrefToggle {
	const char *name;
	uint32 var;
};
/** H189: boolean preferences toggled by their procedure (var := !var, type 2) */
const PrefToggle PREF_TOGGLES[13] = {
	{"Pref3DSound", 0x3d4},
	{"PrefRollover", 0x3d6},
	{"PrefClosedCap", 0xa0d},
	{"PrefSubliminal", 0x3d9},
	{"PrefTransition", 0x3da},
	{"PrefTranslucnt", 0x3db},
	{"PrefSmoothText", 0x3dc},
	{"PrefArtIntuit", 0x369},
	{"PrefAutoRewind", 0x3e0},
	{"PrefSkipIntro", 0x3e2},
	{"PrefSkipVideo", 0x3e3},
	{"PrefHighVideo", 0x1072},
	{"PrefLiveEnviro", 0x13b6},
};

struct PrefCycle {
	const char *name;
	uint32 var;
	const char *table;
};
/** H189: character preferences cycled through a table (next char; unknown → the second entry; type 0) */
const PrefCycle PREF_CYCLES[7] = {
	{"PrefAutoDepth", 0x3d5, "NALH"},
	{"PrefInventory", 0x3d7, "HV"},
	{"PrefFlashBrght", 0x3dd, "MBD"},
	{"PrefFlashBeam", 0x3de, "MWS"},
	{"PrefActionDiff", 0x3df, "SHE"},
	{"PrefSaveOnExit", 0x3e1, "AYN"},
	{"PrefAutoRes", 0xa0c, "AYN"},
};

struct Preset {
	uint32 var;
	int32 value;
	byte typ;
};
/** H189: PrefDefaults presets ('P', 'Q') as (variable, value, type) */
const Preset PRESET_P[11] = {
	{0x3d5, 'L', 0},
	{0xa0d, 0, 2},
	{0x3d9, 0, 2},
	{0x3da, 0, 2},
	{0x3db, 0, 2},
	{0x3dc, 0, 2},
	{0x1072, 0, 2},
	{0x13b6, 0, 2},
	{0x3de, 'S', 0},
	{0x3d1, 0, 1},
	{0x3d4, 0, 2},
};
const Preset PRESET_Q[15] = {
	{0x3d4, 1, 2},
	{0x3d5, 'H', 0},
	{0xa0c, 'Y', 0},
	{0x3de, 'W', 0},
	{0x1072, 1, 2},
	{0x13b6, 1, 2},
	{0x3d6, 1, 2},
	{0x3dc, 1, 2},
	{0x3d9, 1, 2},
	{0x3da, 1, 2},
	{0x3db, 1, 2},
	{0x3d0, 80, 1},
	{0x3d2, 80, 1},
	{0x3d1, 40, 1},
	{0x3d3, 70, 1},
};
/** H191: the login fields' text items (n = 1..4) and the field a Tab moves to */
const uint32 LOGIN_ITEMS[4] = {0xc67b, 0xc68c, 0xc897, 0xc898};
const uint32 LOGIN_FIELDS[4] = {0xc63b, 0xc63c, 0xc63d, 0xc63e};
/** H191: the cheat-code item (f44 = the code texts); the (trigger, action list) per code is the exe's table 0x6548d0
 * (`Hdb::exe->cheats`) */
const uint32 CHEAT_ITEM = 0x1190d;
/** H191: PswdConnect's known wrong (user, password) pairs → message item */
const uint32 PSWD_HINTS[4][3] = {
	{0x167aa, 0x167ac, 0x167b9}, {0x167ae, 0x167b7, 0x167c1}, {0x167b3, 0x167b7, 0x167c9}, {0x167b5, 0x167b7, 0x167d1}};

/** The items a Shanks flag waits for. */
struct Open {
	enum Tag {
		kNothing,
		/** every listed variable is still 0: All(vars) */
		kAll,
		/** at least one listed variable is still 0: Any(vars) */
		kAny
	} tag;
	const uint32 *vars;
	uint n;
};

/** H185: what one of Shanks's investigation flags means: 1 while the game is in `node`, every `done` variable is 1
 * and the `open` items are not finished yet. */
struct ShanksFlag {
	uint32 flag;
	/** -1: any node (Rust None) */
	int32 node;
	const uint32 *done;
	uint nDone;
	Open open;

	/** The flag's value in `node` with the variables `get` (None = unknown). */
	Opt<bool> value(int32 nd, FnRef<Opt<int32>(uint32)> get) const;
};

/** Three-valued "and": false as soon as one term is known false, unknown if some term is unknown, else true. */
Opt<bool> and3(const Common::Array<Opt<bool> > &terms) {
	bool unknown = false;
	for (uint i = 0; i < terms.size(); i++) {
		if (terms[i] == Opt<bool>(false))
			return Opt<bool>(false);
		if (terms[i].isNone())
			unknown = true;
	}
	return unknown ? Opt<bool>() : Opt<bool>(true);
}

/** Three-valued "or". */
Opt<bool> or3(const Common::Array<Opt<bool> > &terms) {
	Common::Array<Opt<bool> > neg;
	for (uint i = 0; i < terms.size(); i++)
		neg.push_back(terms[i].isSome() ? Opt<bool>(!*terms[i]) : Opt<bool>());
	Opt<bool> r = and3(neg);
	return r.isSome() ? Opt<bool>(!*r) : Opt<bool>();
}

Opt<bool> ShanksFlag::value(int32 nd, FnRef<Opt<int32>(uint32)> get) const {
	auto is = [&get](uint32 v, int32 x) -> Opt<bool> {
		Opt<int32> y = get(v);
		return y.isSome() ? Opt<bool>(*y == x) : Opt<bool>();
	};
	Opt<bool> o;
	Common::Array<Opt<bool> > t;
	switch (open.tag) {
	case Open::kNothing:
		o = Opt<bool>(true);
		break;
	case Open::kAll:
		for (uint i = 0; i < open.n; i++)
			t.push_back(is(open.vars[i], 0));
		o = and3(t);
		break;
	case Open::kAny:
		for (uint i = 0; i < open.n; i++)
			t.push_back(is(open.vars[i], 0));
		o = or3(t);
		break;
	}
	Common::Array<Opt<bool> > terms;
	terms.push_back(Opt<bool>(node < 0 || node == nd));
	terms.push_back(o);
	for (uint i = 0; i < nDone; i++)
		terms.push_back(is(done[i], 1));
	return and3(terms);
}

const uint32 SF_E[1] = {0};
const uint32 SF0_O[2] = {0x834, 0x835};
const uint32 SF1_O[1] = {0x837};
const uint32 SF2_D[1] = {0x835};
const uint32 SF2_O[1] = {0x13be};
const uint32 SF3_D[1] = {0xf48};
const uint32 SF3_O[1] = {0x11c9};
const uint32 SF4_D[1] = {0x83a};
const uint32 SF4_O[1] = {0x83b};
const uint32 SF5_D[4] = {0xf48, 0xf42, 0xf44, 0xf43};
const uint32 SF5_O[3] = {0xf45, 0xf46, 0xf47};
const uint32 SF6_D[1] = {0x83b};
const uint32 SF6_O[2] = {0x7c6, 0x841};
const uint32 SF8_O[1] = {0x843};
const uint32 SF9_D[1] = {0x845};
const uint32 SF9_O[1] = {0x846};
const uint32 SF10_D[1] = {0x846};
const uint32 SF10_O[1] = {0x849};
const uint32 SF11_D[1] = {0x849};
const uint32 SF11_O[1] = {0x84b};
const uint32 SF12_D[1] = {0x84b};
const uint32 SF12_O[3] = {0xf53, 0xf54, 0xf55};
const uint32 SF13_D[1] = {0xf53};
const uint32 SF13_O[3] = {0xf56, 0xf57, 0xf58};
const uint32 SF14_D[1] = {0x851};
const uint32 SF14_O[1] = {0x1423};
const uint32 SF15_D[1] = {0x853};
const uint32 SF15_O[1] = {0x854};

#define SF_ALL(a) {Open::kAll, a, ARRAYSIZE(a)}
#define SF_ANY(a) {Open::kAny, a, ARRAYSIZE(a)}

const ShanksFlag SHANKS_FLAGS[16] = {
	{0xf49, 2, SF_E, 0, SF_ANY(SF0_O)},
	{0x838, 2, SF_E, 0, SF_ALL(SF1_O)},
	{0x13bd, 2, SF2_D, 1, SF_ALL(SF2_O)},
	{0x836, 2, SF3_D, 1, SF_ALL(SF3_O)},
	{0x83c, 2, SF4_D, 1, SF_ALL(SF4_O)},
	{0x83e, 2, SF5_D, 4, SF_ANY(SF5_O)},
	{0x842, 2, SF6_D, 1, SF_ALL(SF6_O)},
	{0x840, -1, SF_E, 0, {Open::kNothing, SF_E, 0}},
	{0x844, 3, SF_E, 0, SF_ALL(SF8_O)},
	{0x847, 3, SF9_D, 1, SF_ALL(SF9_O)},
	{0x84a, 3, SF10_D, 1, SF_ALL(SF10_O)},
	{0x84d, 3, SF11_D, 1, SF_ALL(SF11_O)},
	{0x84e, 3, SF12_D, 1, SF_ANY(SF12_O)},
	{0x850, 3, SF13_D, 1, SF_ANY(SF13_O)},
	{0x852, 6, SF14_D, 1, SF_ALL(SF14_O)},
	{0x855, 6, SF15_D, 1, SF_ALL(SF15_O)},
};

#undef SF_ALL
#undef SF_ANY

/** H185: the warehouse help e-mail ("GShanksHelpWarehouse.txt") and the variables that gate it */
const uint32 WAREHOUSE_MAIL = 0x15978;
const uint32 WAREHOUSE_ASKED = 0x13bb;
const uint32 WAREHOUSE_MAILED = 0x13bc;

/** H186 / H866: the item that opens a mail in the office computer's read view; any other item is the home view */
const uint32 OFFICE_MAIL_VIEW = 0xd6a6;

struct Control {
	uint32 item;
	bool on;
};

/** H866: the controls a mail with attachments switches on (true) / off (false) when it is opened, per read view, in
 * the order of the engine messages */
struct MailControls {
	uint32 mail;
	const Control *office;
	uint nOffice;
	const Control *home;
	uint nHome;
};

const Control MC0_OFFICE[5] = {{0x11c09, true}, {0x11c06, true}, {0x11c0b, true}, {0x11c12, true}, {0x10f97, false}};
const Control MC0_HOME[5] = {{0x11c25, true}, {0x11c38, true}, {0x11c2f, true}, {0x1672b, true}, {0x116cc, false}};
const Control MC1_OFFICE[5] = {{0x11c09, true}, {0x11c06, true}, {0x11c13, true}, {0x16723, true}, {0x10f97, false}};
const Control MC1_HOME[5] = {{0x11c25, true}, {0x11c38, true}, {0x11c27, true}, {0x11c37, true}, {0x116cc, false}};
const Control MC2_OFFICE[4] = {{0x11c09, true}, {0x11c06, true}, {0x1639e, true}, {0x1637f, true}};
const Control MC2_HOME[4] = {{0x11c25, true}, {0x11c38, true}, {0x11c2f, true}, {0x1672b, true}};

const MailControls MAIL_CONTROLS[3] = {
	{0xf14f, MC0_OFFICE, 5, MC0_HOME, 5},
	{0xf145, MC1_OFFICE, 5, MC1_HOME, 5},
	{0xfc0f, MC2_OFFICE, 4, MC2_HOME, 4},
};

/** H193 / C215: the isolation chamber as its consoles show it. */
enum Chamber {
	kChamberDark,
	kChamberBothOpen,
	kChamberEastOpen,
	kChamberWestOpen,
	kChamberClosed
};

/** The two console picture flags (0-based among the eight) that are 1 in this state. */
Arr<uint, 2> pictures(Chamber c) {
	switch (c) {
	case kChamberDark: return Arr<uint, 2>{0, 3};
	case kChamberBothOpen: return Arr<uint, 2>{2, 4};
	case kChamberEastOpen: return Arr<uint, 2>{1, 6};
	case kChamberWestOpen: return Arr<uint, 2>{2, 5};
	default: return Arr<uint, 2>{1, 7};
	}
}

/** H197: the journal's page pool and its left / right page items */
const uint32 JOURNAL_POOL = 0xc10e;
const uint32 JOURNAL_PAGES[2] = {0xb522, 0xb523};
/** H197: the Bible's page pool, page items and "previous" / "next" hotspots */
const uint32 BIBLE_POOL = 0x13c0b;
const uint32 BIBLE_PAGES[2] = {0x13be4, 0x13be5};
const uint32 BIBLE_PREV = 0x13be6;
const uint32 BIBLE_NEXT = 0x13be7;
/** H197: the Bible stops at its fifth spread (pages 8 / 9), whatever its pool holds */
const uint BIBLE_LAST_SPREAD = 4;

// ---- UTF-8 helpers (Rust `String` is UTF-8, as Common::String here) ----

void pushChar(Common::String &s, uint32 c) {
	if (c < 0x80) {
		s += (char)c;
	} else if (c < 0x800) {
		s += (char)(0xc0 | (c >> 6));
		s += (char)(0x80 | (c & 0x3f));
	} else if (c < 0x10000) {
		s += (char)(0xe0 | (c >> 12));
		s += (char)(0x80 | ((c >> 6) & 0x3f));
		s += (char)(0x80 | (c & 0x3f));
	} else {
		s += (char)(0xf0 | (c >> 18));
		s += (char)(0x80 | ((c >> 12) & 0x3f));
		s += (char)(0x80 | ((c >> 6) & 0x3f));
		s += (char)(0x80 | (c & 0x3f));
	}
}

/** Rust `String::pop` */
void popChar(Common::String &s) {
	while (!s.empty()) {
		byte b = (byte)s.lastChar();
		s.deleteLastChar();
		if ((b & 0xc0) != 0x80)
			break;
	}
}

/** Rust `str::to_uppercase` for the scripts the game's texts use (ASCII, Latin-1, Latin Extended-A, Greek, Cyrillic) */
Common::String toUpper(const Common::String &s) {
	Common::String out;
	const byte *p = (const byte *)s.c_str();
	uint n = s.size(), i = 0;
	while (i < n) {
		byte b = p[i];
		uint32 c;
		uint len;
		if (b < 0x80) {
			c = b;
			len = 1;
		} else if ((b & 0xe0) == 0xc0) {
			c = b & 0x1f;
			len = 2;
		} else if ((b & 0xf0) == 0xe0) {
			c = b & 0x0f;
			len = 3;
		} else {
			c = b & 0x07;
			len = 4;
		}
		for (uint k = 1; k < len && i + k < n; k++)
			c = (c << 6) | (p[i + k] & 0x3f);
		i += len;
		uint32 u = c;
		if (c >= 'a' && c <= 'z')
			u = c - 32;
		else if (c == 0xb5)
			u = 0x39c;
		else if (c == 0xdf) {
			out += "SS";
			continue;
		} else if (c >= 0xe0 && c <= 0xfe && c != 0xf7)
			u = c - 32;
		else if (c == 0xff)
			u = 0x178;
		else if (c == 0x131)
			u = 'I';
		else if (c == 0x17f)
			u = 'S';
		else if ((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177))
			u = (c % 2 == 1) ? c - 1 : c;
		else if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e))
			u = (c % 2 == 0) ? c - 1 : c;
		else if (c == 0x3ac)
			u = 0x386;
		else if (c >= 0x3ad && c <= 0x3af)
			u = c - 37;
		else if (c == 0x3c2)
			u = 0x3a3;
		else if (c >= 0x3b1 && c <= 0x3cb)
			u = c - 32;
		else if (c == 0x3cc)
			u = 0x38c;
		else if (c == 0x3cd || c == 0x3ce)
			u = c - 63;
		else if (c >= 0x430 && c <= 0x44f)
			u = c - 32;
		else if (c >= 0x450 && c <= 0x45f)
			u = c - 80;
		else if (c >= 0x461 && c <= 0x4bf && c % 2 == 1 && !(c >= 0x483 && c <= 0x489))
			u = c - 1;
		pushChar(out, u);
	}
	return out;
}

/** Rust `[u8]::windows(4).any(|x| x.eq_ignore_ascii_case(ext))` */
bool hasExt(const byte *b, uint32 len, const char *ext) {
	for (uint32 i = 0; i + 4 <= len; i++) {
		bool eq = true;
		for (uint k = 0; k < 4; k++) {
			byte x = b[i + k], y = (byte)ext[k];
			if (x >= 'A' && x <= 'Z')
				x += 32;
			if (y >= 'A' && y <= 'Z')
				y += 32;
			if (x != y) {
				eq = false;
				break;
			}
		}
		if (eq)
			return true;
	}
	return false;
}

Tup2<uint32, uint32> pair2(const U32Pair &p) {
	return Tup2<uint32, uint32>(p[0], p[1]);
}

bool nameIn(const Common::String &name, const char *const *names, uint n) {
	for (uint i = 0; i < n; i++)
		if (name == names[i])
			return true;
	return false;
}

} // End of anonymous namespace

// ---- Book ----

Book Book::journal(const Common::Array<uint32> &pages, bool atEnd) {
	Book b;
	b.last = satSub(pages.size(), 1) / 2;
	b.pages = pages;
	b.spread = atEnd ? b.last : 0;
	return b;
}

Book Book::bible(const Common::Array<uint32> &pages) {
	Book b;
	b.pages = pages;
	b.spread = 0;
	b.last = BIBLE_LAST_SPREAD;
	return b;
}

bool Book::turn(bool forward) {
	Opt<uint> to;
	if (forward) {
		if (spread + 1 <= last)
			to = Opt<uint>(spread + 1);
	} else if (spread > 0) {
		to = Opt<uint>(spread - 1);
	}
	if (to.isSome()) {
		spread = *to;
		return true;
	}
	return false;
}

bool Book::isFirst() const {
	return spread == 0;
}

bool Book::isLast() const {
	return spread >= last;
}

Arr<Opt<uint32>, 2> Book::facing() const {
	Arr<Opt<uint32>, 2> f;
	for (uint k = 0; k < 2; k++) {
		uint i = 2 * spread + k;
		if (i < pages.size())
			f[k] = Opt<uint32>(pages[i]);
	}
	return f;
}

bool assetIsText(const World &w, uint32 asset) {
	Opt<Record> r = w.h->read(Cls::ASSET_REF, asset);
	if (r.isNone())
		return false;
	uint32 k = r->u32("f40") & 7;
	if (k == 4)
		return true;
	// H573: a kind-0 string resource (type "6" → file-type index 0x1a → kind 4) is a text
	if (k == 0 && w.rules.h573StringText && assetText(w, asset).isSome())
		return true;
	if (k == 0 || k == 1 || k == 3) {
		Opt<BlobRef> br = r->blob("asset");
		if (br.isNone())
			return false;
		const byte *b = w.h->blobBytes(*br);
		return b && hasExt(b, br->len, ".txt");
	}
	return false;
}

bool assetIsSound(const World &w, uint32 asset) {
	Opt<Record> r = w.h->read(Cls::ASSET_REF, asset);
	if (r.isNone())
		return false;
	Opt<BlobRef> br = r->blob("asset");
	if (br.isNone())
		return false;
	const byte *b = w.h->blobBytes(*br);
	if (!b || br->len < 1)
		return false;
	const byte *s = b + 1;
	uint32 n = br->len - 1;
	for (uint32 i = 0; i < 4 && i + 7 <= n; i++)
		if (!memcmp(s + i, "Sounds\x7f", 7))
			return true;
	return false;
}

Opt<uint32> loginChar(uint32 k) {
	if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z') || k == ' ' || k == '-' || k == '(' || k == ')' || k == ',')
		return Opt<uint32>(k);
	if (k >= 'a' && k <= 'z')
		return Opt<uint32>(k - 32);
	return Opt<uint32>();
}

Common::Array<Tup3<uint32, Common::String, bool> > World::typedTexts() const {
	Common::Array<Tup3<uint32, Common::String, bool> > v;
	const uint32 SAVE_ITEMS[3] = {0x1427c, 0x1427d, 0x1427e};
	const uint32 LOAD_ITEMS[3] = {0x1438a, 0x1438b, 0x1438c};
	for (uint li = 0; li < _layouts.size(); li++) {
		const Common::Array<Tup2<uint32, Opt<uint32> > > &items = _layouts[li].second;
		for (uint k = 0; k < items.size(); k++) {
			uint32 item = items[k].first;
			if (items[k].second != Opt<uint32>(0))
				continue;
			int i = -1;
			for (uint j = 0; j < 4; j++)
				if (LOGIN_ITEMS[j] == item) {
					i = (int)j;
					break;
				}
			if (i >= 0) {
				const Common::String &t = i % 2 == 0 ? px.user : px.pass;
				v.push_back(Tup3<uint32, Common::String, bool>(item, t, dev.focus == Opt<uint32>(LOGIN_FIELDS[i])));
			} else if (item == PHONE_DISPLAY) {
				v.push_back(Tup3<uint32, Common::String, bool>(item, dev.number, false));
			} else if (rules.h403SaveScreenData) {
				// H403: save slots 0x1427c..e (the selected one has the caret), load slots 0x1438a..c
				bool done = false;
				for (uint j = 0; j < 3; j++)
					if (SAVE_ITEMS[j] == item) {
						v.push_back(Tup3<uint32, Common::String, bool>(item, saveSlotText(j), j == saveSlot));
						done = true;
						break;
					}
				if (!done)
					for (uint j = 0; j < 3; j++)
						if (LOAD_ITEMS[j] == item) {
							v.push_back(Tup3<uint32, Common::String, bool>(item, saveSlotText(j), false));
							break;
						}
			}
		}
	}
	return v;
}

void World::abUnimpl(uint32 action, const Common::String &what) {
	out.push_back(Out::Unimplemented(action, what));
}

void World::engineEnable(uint32 item, byte state) {
	// an engine-built type-3 message on (0x4f, item) with `state`, posted (FUN_0042abc0)
	engineEnables.push_back(Tup3<uint32, uint32, byte>(Cls::INTERFACE_ITEM, item, state));
	post(Msg(0, 0), PostSrc::Engine());
}

void World::writeIfChanged(uint32 var, Opt<int32> v, byte typ) {
	if (v.isNone() || vars.get(var) != v)
		vars.setNative(var, v, typ);
}

int32 World::relocatedRight(uint32 item, int32 l, int32 r) const {
	if (r > l)
		return r;
	Opt<Record> rec = h->read(Cls::INTERFACE_ITEM, item);
	if (rec.isSome()) {
		const Value *f = rec->field("region");
		if (f && f->tag == Value::kRegionv)
			return MAX<int32>((int32)f->rect[2], l + (int32)(int16)(f->rect[2] - f->rect[0]));
	}
	return r;
}

Opt<uint32> World::ownerOfTrigger(uint32 trigger) const {
	Common::Array<uint32> owners;
	for (Common::HashMap<uint32, uint32>::const_iterator it = registered.begin(); it != registered.end(); ++it) {
		uint32 tl = it->_value;
		if (tl == 0)
			continue;
		Common::Array<Tup3<uint32, byte, uint32> > ts = triggers(tl);
		for (uint i = 0; i < ts.size(); i++)
			if (ts[i].first == trigger) {
				owners.push_back(it->_key);
				break;
			}
	}
	Common::sort(owners.begin(), owners.end());
	return owners.empty() ? Opt<uint32>() : Opt<uint32>(owners[0]);
}

Common::Array<uint32> World::itemAssets(uint32 item) const {
	Opt<Record> r = h->read(Cls::INTERFACE_ITEM, item);
	uint32 list = r.isSome() ? r->u32("f44") : 0;
	if (list == 0)
		return Common::Array<uint32>();
	Common::Array<uint32> all = h->listOf(Cls::ASSET_REF_LIST, list), v;
	for (uint i = 0; i < all.size(); i++)
		if (isEnabled(Cls::ASSET_REF, all[i]))
			v.push_back(all[i]);
	return v;
}

void World::itemShowText(uint32 item, uint32 asset) {
	if (assetIsText(*this, asset))
		itemShowAsset(item, asset);
}

void World::messageBox(uint32 item) {
	engineLayout(0xead3, 0);
	if (item != 0)
		engineEnable(item, 1);
}

bool World::abProc(uint32 action, uint32 trigger, const Common::String &name, Slice<uint32> args) {
	const Rules r = rules;
	const uint n = args.size();
	// ---- H176: item text / text panel ----
	// a kind-4 asset shown in the item (as H96)
	if (name == "SetIItemText" && n >= 2 && r.h176ItemText) {
		itemShowText(args[0], args[1]);
		return true;
	}
	// a random one (draw 0..=2: three entries) of the exe's suicide-note table (Suicide1..3.txt,
	// `Hdb::exe->suicideNotes`) in the activated item (event-context key 1), font "ZonkersHand" (not modelled). H1863:
	// fo-238 shows 0xf598's text on the note (`traces/fo-238.jsonl.burst/p001.5.png`).
	if (name == "SuicideNote" && r.h176ItemText && r.h1863SuicideNoteText) {
		Opt<uint32> item = ownerOfTrigger(trigger);
		uint i = (uint)CLIP<int32>(liveRandValue(0, 2).unwrapOr(2), 0, 2);
		const Common::Array<uint32> &notes = h->exe->suicideNotes;
		if (item.isSome() && i < notes.size())
			itemShowText(*item, notes[i]);
		else if (item.isSome())
			abUnimpl(action, "H1863: SuicideNote without the exe's note table");
		else
			abUnimpl(action, "H1863: SuicideNote without its item");
		return true;
	}
	if (name == "SuicideNote" && r.h176ItemText) {
		abUnimpl(action, "H176: SuicideNote shows a random note (table 0x659a00) — not modelled");
		return true;
	}
	// ---- H177 ----
	// runs the actions of trigger 0x1692f, action list 0x16934
	if (name == "PageTurnSound" && r.h177PageTurnSound) {
		doActionList(action, Tup2<uint32, uint32>(0x1692f, 0x16934));
		return true;
	}
	// ---- H178: PDA notes ----
	if (name == "EnablePDANote" && n >= 1 && r.h178PdaNotes) {
		uint32 asset = args[0];
		if (h->has(Cls::ASSET_REF, asset) && !contains(px.notes, asset))
			listAdd(px.notes, asset, r.h1602SortedLists);
		return true;
	}
	// H624 (pda.cpp): the note pad's procedures and its scroller
	static const char *const NOTE_PROCS[5] = {"EnableAllNotes", "NoteFlipDay", "NotePadInit", "MainScroll", "ScrollTextKill"};
	if (nameIn(name, NOTE_PROCS, 5) && r.h624NotePad && noteProc(name, args))
		return true;
	if (nameIn(name, NOTE_PROCS, 3) && r.h178PdaNotes) {
		abUnimpl(action, Common::String::format("H178: %s (day tables 0x658520 / 0x658620 not modelled)", name.c_str()));
		return true;
	}
	// ---- H179: hit rects ----
	if (name == "RelocateIFace" && n >= 5 && r.h179RelocateIface) {
		uint32 l = args[0], t = args[1], rr = args[2], b = args[3];
		// the item = event-context key 1 of the item's own Activation (HYPOTHESIS: the activated item)
		Opt<uint32> o = ownerOfTrigger(trigger);
		if (o.isSome() && h->has(Cls::INTERFACE_ITEM, *o)) {
			uint32 item = *o;
			int32 right = relocatedRight(item, (int32)(int16)l, (int32)(int16)rr);
			px.itemRects[item] = Arr<int16, 4>{(int16)l, (int16)t, (int16)right, (int16)b};
		} else {
			abUnimpl(action, "H179: RelocateIFace item (event-context key 1) unknown");
		}
		return true;
	}
	if (name == "RelocateIFacID" && n >= 5 && r.h179RelocateIface) {
		uint32 l = args[0], t = args[1], rr = args[2], b = args[3], item = args[4];
		bool built = false;
		for (uint i = 0; i < _layouts.size() && !built; i++)
			for (uint k = 0; k < _layouts[i].second.size(); k++)
				if (_layouts[i].second[k].first == item) {
					built = true;
					break;
				}
		if (built)
			px.itemRects[item] = Arr<int16, 4>{(int16)l, (int16)t, (int16)rr, (int16)b};
		return true;
	}
	// ---- H180: native display / debug procedures ----
	// H733: FadeToBlack (FUN_004ccb50): the event context's player held, renderer fade, then a busy wait of 2000 ms
	// before the player is released — the main loop (queue, media tasks) stands still; fo-082 64.076 proc6 → 66.111
	// the action's removal
	if (name == "FadeToBlack" && r.h733FadeStall) {
		out.push_back(Out::Stall(action, 2000));
		return true;
	}
	// H1700: SaveGameState (FUN_004d9450) — the rewind snapshot ("Try again?" YES, C245)
	if (name == "SaveGameState" && r.h1700RewindBox) {
		out.push_back(Out::SaveGameState(action));
		return true;
	}
	// H1040: the View tint (the renderer's tint slot 0; drawn by front::light)
	if (name == "SetLBoxTint" && n >= 3 && r.h1040LboxTint) {
		dev.lboxTint = Opt<Arr<byte, 3> >(Arr<byte, 3>{(byte)args[0], (byte)args[1], (byte)args[2]});
		return true;
	}
	if (name == "ClearLBoxTint" && r.h1040LboxTint) {
		dev.lboxTint = Opt<Arr<byte, 3> >();
		return true;
	}
	static const char *const NOOPS[] = {
		"MainScroll", "ScrollTextList", "ScrollTextKill", "ScrollTextInit", "TextOn", "FadeToBlack", "SetLBoxTint",
		"ClearLBoxTint", "FixJumpCut", "SaveGameState", "PrepBombTime", "SmAttack", "WillmoreSleeps", "BreakPoint",
		"RegDlgAss", "RegXCursorAss", "RegGunAss", "RegFLightAss", "RegCameraAss", "RefNVisionAss", "RegBinocAss",
		"RegAIIcon", "ClearIFLExcept", "AddIFLExcept", "PswdInit", "PwbkInit", "PrefInit", "InitAddrList",
		"PhotoForward", "PhotoScroll", "PhotoClose", "JournalDestroy", "INGDestroy", "MediaDestroy", "RollOnEvKit"};
	if (nameIn(name, NOOPS, ARRAYSIZE(NOOPS)) && r.h180NativeNoops)
		return true;
	if (name == "RegNavBeepAss" && n >= 1 && r.h180NativeNoops) {
		uint32 asset = args[0];
		if (asset != 0)
			abUnimpl(action, Common::String::format("H180: RegNavBeepAss(0x%x) builds an asset object", asset));
		return true;
	}
	// ---- H181: stopping players ----
	if (name == "StopEnvSounds" && r.h181StopPlayers) {
		stopPlayers([](const World &w, uint32 a) { return assetIsSound(w, a); });
		return true;
	}
	if (name == "StopPlayAssets" && n >= 1 && r.h181StopPlayers) {
		if (vars.get(args[0]) == Opt<int32>(1))
			abUnimpl(action, "H181: StopPlayAssets(1) holds queued players (+8) — not modelled");
		stopPlayers([](const World &w, uint32 a) { return !assetIsSound(w, a); });
		return true;
	}
	// ---- H182: end of game ----
	if (name == "EndGame" && n >= 1 && r.h182EndGame) {
		uint32 var = args[0];
		int32 v = vars.get(var).unwrapOr(0);
		bool rewind = v != 0 && vars.get(0x3e0).unwrapOr(0) != 0;
		if (rewind)
			writeIfChanged(var, Opt<int32>(0), 2);
		px.gameOver = true;
		if (!rewind)
			px.gameEndObject = true; // H895
		out.push_back(Out::GameEnd(action, rewind));
		return true;
	}
	static const char *const PLAY_ONCE[3] = {"GetPlayFBIShot", "GetPlayBones", "GetPlayCancer"};
	if (nameIn(name, PLAY_ONCE, 3) && n >= 1 && r.h182EndGame) {
		uint i = 0;
		while (name != PLAY_ONCE[i])
			i++;
		int32 v = (int32)px.playOnce[i];
		px.playOnce[i] = false;
		writeIfChanged(args[0], Opt<int32>(v), 2);
		return true;
	}
	// ---- H183 ----
	if (name == "CharTeleport" && n >= 6 && r.h183CharTeleport) {
		charTeleport(action, trigger, Arr<uint32, 4>{args[2], args[3], args[4], args[5]});
		return true;
	}
	// ---- H184 ----
	// var := (the held object is InterfaceItem `item`) — the object the button-down hit, until the button-up clears it
	// (FUN_004b3850); H1814: `World::heldItem`, set by a front's press (the core's instantaneous clicks: never held)
	if (name == "IsIItemHeld" && n >= 2 && r.h184IitemHeld) {
		bool isHeld = heldItem == Opt<uint32>(args[0]);
		writeIfChanged(args[1], Opt<int32>((int32)isHeld), 2);
		return true;
	}
	// ---- H185 ----
	if (name == "SetShanksVar" && n >= 1 && r.h185ShanksVar) {
		setShanksVar(args[0]);
		return true;
	}
	// ---- H186: e-mail ----
	if (name == "EmailInit" && n >= 1 && r.h186Email) {
		Opt<Tup2<uint32, uint32> > al;
		switch ((byte)args[0]) {
		case 'a': al = Opt<Tup2<uint32, uint32> >(Tup2<uint32, uint32>(0x15124, 0x15126)); break;
		case 'b': al = Opt<Tup2<uint32, uint32> >(Tup2<uint32, uint32>(0x1512a, 0x1512c)); break;
		default: break;
		}
		if (al.isSome() && px.inbox.size() != px.read.size())
			doActionList(action, *al);
		return true;
	}
	if (name == "GetCurrEmail" && n >= 2 && r.h186Email) {
		uint idx = px.mailOffset + (uint)args[0];
		int32 v = idx < px.mailShown.size() ? (int32)px.mailShown[idx] : 0;
		writeIfChanged(args[1], Opt<int32>(v), 1);
		return true;
	}
	if (name == "MarkEmailRead" && n >= 1 && r.h186Email) {
		uint idx = px.mailOffset + (uint)args[0];
		if (idx < px.mailShown.size()) {
			uint32 a = px.mailShown[idx];
			if (!contains(px.read, a))
				px.read.push_back(a);
		}
		return true;
	}
	if (name == "EmailDelete" && n >= 1 && r.h186Email) {
		Opt<int32> v = vars.get(args[0]);
		if (v.isSome()) {
			uint32 m = (uint32)*v;
			retain(px.inbox, [m](uint32 a) { return a != m; });
			retain(px.read, [m](uint32 a) { return a != m; });
		}
		return true;
	}
	if (name == "DisplayInBox" && n >= 1 && r.h186Email) {
		retain(px.inbox, [](uint32 a) { return a != 0xf87b; });
		px.mailShown = px.inbox;
		uint cnt = px.mailShown.size();
		uint32 sel = (uint32)vars.get(args[0]).unwrapOr(0);
		int p = indexOf(px.mailShown, sel);
		if (p >= 0 && sel != 0 && cnt > 8)
			px.mailOffset = MIN<uint>((uint)p, cnt - 8);
		else
			px.mailOffset = satSub(cnt, 8);
		abUnimpl(action, "H186: DisplayInBox rows (text assets, read markers; tables at run time) not modelled");
		return true;
	}
	if (name == "ScrollHeaders" && n >= 1 && r.h186Email) {
		uint32 d = args[0];
		uint cnt = px.mailShown.size();
		if (cnt > 8) {
			uint o = px.mailOffset;
			if (d == 0)
				px.mailOffset = satSub(o, 1);
			else if (d == 1 && o < cnt - 8)
				px.mailOffset = o + 1;
			else if (d == 10)
				px.mailOffset = satSub(o, 7);
			else if (d == 11 && o < cnt - 8)
				px.mailOffset = MIN<uint>(o + 7, cnt - 8);
			else
				px.mailOffset = o;
			abUnimpl(action, "H186: ScrollHeaders redisplay not modelled");
		}
		return true;
	}
	if (name == "InitEmailRead" && n >= 2 && r.h186Email) {
		uint32 item = args[0];
		// H866: only three mails have controls to switch; any other mail sends no engine message (fo-106 k23)
		uint32 mail = (uint32)vars.get(args[1]).unwrapOr(0);
		for (uint i = 0; i < ARRAYSIZE(MAIL_CONTROLS); i++) {
			const MailControls &m = MAIL_CONTROLS[i];
			if (m.mail != mail)
				continue;
			const Control *controls = item == OFFICE_MAIL_VIEW ? m.office : m.home;
			uint cnt = item == OFFICE_MAIL_VIEW ? m.nOffice : m.nHome;
			for (uint k = 0; k < cnt; k++)
				engineEnable(controls[k].item, (byte)controls[k].on);
			break;
		}
		return true;
	}
	if ((name == "ForwardObject" || name == "EmailSend" || name == "CreateAddrList") && r.h186Email) {
		abUnimpl(action, Common::String::format("H186: %s (address / forward lists) not modelled", name.c_str()));
		return true;
	}
	// ---- H187 ----
	if (name == "NukeAllIcons" && r.h187NukeIcons) {
		nukeAllIcons(action);
		return true;
	}
	// ---- H188 ----
	if (name == "EnableKitIcon" && n >= 1 && r.h188KitIcon) {
		uint32 icon = args[0];
		// the icon's C15 flag := 1, an EvidenceIcon object built (TL f40) and posted (FUN_004effd0)
		if (h->has(Cls::EVIDENCE_ICON, icon)) {
			enabled[key2(Cls::EVIDENCE_ICON, icon)] = 1;
			// H1582: the object is a kit icon of the app's icon list — a save lists it in l118 (fo-110-end.x l118 =
			// [0xca9b] after EnableKitIcon 0xcaa1, `traces/fo-110.jsonl` 127.449)
			if (r.h1582KitIconListed) {
				bool known = false;
				for (uint i = 0; i < iconObjs.size(); i++)
					if (iconObjs[i].id == icon)
						known = true;
				if (!known)
					iconObjs.push_back(IconObj(Cls::EVIDENCE_ICON, icon, true));
			}
			Opt<uint32> tl = triggerListOf(icon);
			out.push_back(Out::Reg(icon, tl, RegCause::Proc(action)));
			out.push_back(Out::Fire(icon, Event::ACTIVATION));
		}
		return true;
	}
	if (name == "EvKitIconClick" && r.h188KitIcon) {
		abUnimpl(action, "H188: EvKitIconClick (roll-over object, panel) not modelled");
		return true;
	}
	// ---- H189: preferences ----
	static const char *const VOLUMES[4] = {"PrefDialogVol", "PrefMusicVol", "PrefEffectVol", "PrefVolume"};
	if (nameIn(name, VOLUMES, 4) && n >= 2 && r.h189Prefs) {
		uint bar = 0;
		while (name != VOLUMES[bar])
			bar++;
		volumeStep(bar, args[1]);
		return true;
	}
	if (name == "AudioInit" && r.h189Prefs) {
		const uint ORDER[4] = {0, 2, 1, 3};
		for (uint k = 0; k < 4; k++) {
			uint bar = ORDER[k];
			uint l = (uint)CLIP<int32>(vars.get(VOLUME_VARS[bar]).unwrapOr(0) / 11, 0, 9);
			px.vol[bar] = l;
			Opt<uint32> item = volumeItem(bar, l);
			if (item.isSome())
				engineEnable(*item, 1);
		}
		return true;
	}
	if (name == "PrefDefaults" && n >= 1 && r.h189Prefs) {
		bool q = (byte)args[0] == 'Q';
		const Preset *preset = q ? PRESET_Q : PRESET_P;
		uint cnt = q ? ARRAYSIZE(PRESET_Q) : ARRAYSIZE(PRESET_P);
		for (uint i = 0; i < cnt; i++)
			writeIfChanged(preset[i].var, Opt<int32>(preset[i].value), preset[i].typ);
		return true;
	}
	if (n >= 1 && r.h189Prefs) {
		uint32 var = args[0];
		for (uint i = 0; i < ARRAYSIZE(PREF_TOGGLES); i++)
			if (name == PREF_TOGGLES[i].name) {
				Opt<int32> v = vars.get(var);
				Opt<int32> x = v.isSome() ? Opt<int32>((int32)(*v == 0)) : Opt<int32>();
				vars.setNative(var, x, 2);
				return true;
			}
		for (uint i = 0; i < ARRAYSIZE(PREF_CYCLES); i++)
			if (name == PREF_CYCLES[i].name) {
				const char *table = PREF_CYCLES[i].table;
				uint len = strlen(table);
				Opt<int32> cur = vars.get(var);
				int pos = -1;
				if (cur.isSome())
					for (uint k = 0; k < len; k++)
						if ((int32)(byte)table[k] == *cur) {
							pos = (int)k;
							break;
						}
				byte next = pos >= 0 ? (byte)table[((uint)pos + 1) % len] : (byte)table[1];
				vars.setNative(var, Opt<int32>((int32)next), 0);
				return true;
			}
	}
	// ---- H190: search terminals ----
	if (name == "INGClear" && r.h190Terminals) {
		ingClearTables();
		itemTextAsset(0xe3e8);
		itemTextAsset(0xc636);
		engineEnable(0x8de0, 0);
		return true;
	}
	if (name == "INGInit" && r.h190Terminals) {
		engineEnable(0x8de0, 0);
		itemTextAsset(0xc636);
		dev.focus = Opt<uint32>(0xc636);
		return true;
	}
	if (name == "MediaInit" && r.h190Terminals) {
		engineEnable(0xd6fc, 0);
		dev.focus = Opt<uint32>(0xc63a);
		return true;
	}
	if (name == "SBaseInit" && r.h190Terminals) {
		abUnimpl(action, "H190: SBaseInit dot items (table 0x657660) not modelled");
		dev.focus = Opt<uint32>(0xda11);
		return true;
	}
	if ((name == "INGKeyPressed" || name == "MSKeyPressed") && r.h190Terminals) {
		bool ing = name == "INGKeyPressed";
		Tup2<uint32, uint32> enter = ing ? Tup2<uint32, uint32>(0x9dcb, 0x9f86) : Tup2<uint32, uint32>(0xe90c, 0xe90d);
		uint32 text = ing ? 0xc636 : 0xc63a;
		if (dev.key == Opt<uint32>(0xd)) {
			doActionList(action, enter);
		} else if (dev.key.isSome()) {
			itemTextAsset(text);
			abUnimpl(action, Common::String::format("H190: %s typed text not modelled", name.c_str()));
		} else {
			abUnimpl(action, Common::String::format("H190: %s without a key", name.c_str()));
		}
		return true;
	}
	if ((name == "INGSearch" || name == "MediaSearch" || name == "SBaseKeyPress" || name == "INGDisplayCook") &&
	    r.h190Terminals) {
		abUnimpl(action, Common::String::format("H190: %s depends on the typed text / search tables (not modelled)", name.c_str()));
		return true;
	}
	// ---- H191: login screens, menu ----
	if (name == "LoginClick" && n >= 1 && r.h191Login && args[0] >= 1 && args[0] <= 4) {
		dev.focus = Opt<uint32>(LOGIN_FIELDS[args[0] - 1]);
		return true;
	}
	if (name == "LoginKeyPress" && n >= 1 && r.h191Login) {
		loginKey(action, args[0]);
		return true;
	}
	if (name == "PswdConnect" && n >= 1 && r.h191Login) {
		pswdConnect(action, args[0]);
		return true;
	}
	if (name == "PwbkOK" && n >= 1 && r.h191Login) {
		pwbkOk(action, args[0]);
		return true;
	}
	if (name == "LoginInit" && n >= 1 && args[0] == 0x50 && r.h191Login) {
		loginInitP();
		return true;
	}
	if ((name == "ReturnMainMenu" || name == "ReturnFromHelp") && r.h191Login) {
		// C311 (fo-266 `prefs_to_reg`): ReturnMainMenu (FUN_00490450) writes the Preferences to the registry
		if (name == "ReturnMainMenu" && r.c311MenuReturnPrefs)
			prefsWritten = true;
		out.push_back(Out::MainMenu(action));
		return true;
	}
	// ---- H730 (`shootout.cpp`) before H192 ----
	if ((name == "DoSmolShootout" || name == "SmolGoonShot1" || name == "SmIsWillShot1" || name == "SmGoonShoots") &&
	    r.h730SmolShootout && smolProc(action, name, args))
		return true;
	// ---- H192: shootouts, engine Set View ----
	if (name == "SmolGoonShot1" && r.h192Shootout) {
		const uint32 VS[3] = {0xe9b, 0xe9c, 0xe9d};
		for (uint i = 0; i < 3; i++)
			if (vars.get(VS[i]) != Opt<int32>(1))
				vars.setNative(VS[i], Opt<int32>(), 2); // the random target's flag := 1
		return true;
	}
	if (name == "SmGoonShoots" && n >= 3 && r.h192Shootout) {
		uint32 a = args[0], b = args[1], t = args[2];
		Opt<int32> v = vars.get(b);
		if (v.isSome() && (*v == 2 || *v == 3)) {
			vars.setNative(a, Opt<int32>(), 2);
		} else if (v.isSome()) {
			engineTimerStops.push_back((byte)t);
			post(Msg(0, 0), PostSrc::Engine());
			writeIfChanged(a, Opt<int32>(0), 2);
		} else {
			abUnimpl(action, "H192: SmGoonShoots count unknown");
		}
		return true;
	}
	if ((name == "DoSmolShootout" || name == "SmIsWillShot1" || name == "AlienBlast") && r.h192Shootout) {
		abUnimpl(action, Common::String::format("H192: %s (random target / queue freeze) not modelled", name.c_str()));
		return true;
	}
	if (name == "DrawGunRauch" && n >= 2 && r.h192Shootout) {
		Opt<int32> v = vars.get(args[0]);
		if (v == Opt<int32>(1)) {
			writeIfChanged(args[1], Opt<int32>('b'), 0);
			engineSetView(0x9b42);
		} else if (v.isNone()) {
			abUnimpl(action, "H192: DrawGunRauch value unknown");
		}
		return true;
	}
	// ---- H193: node / link done, iso chamber, ranges ----
	static const char *const DONES[5] = {"SetIsNode2Done", "SetIsNode4Done", "SetIsNode5Done", "SetIsLink2Done", "SetIsLink3Done"};
	if (nameIn(name, DONES, 5) && r.h193NodeLinkDone) {
		nodeLinkDone(name);
		return true;
	}
	if (name == "IsoChamberStat" && r.h193NodeLinkDone && n >= 11) {
		isoChamber(args);
		return true;
	}
	if (name == "RandGenRange" && n >= 3 && r.h193NodeLinkDone) {
		uint32 var = args[0], lo = args[1], hi = args[2];
		Opt<int32> v = lo == hi ? Opt<int32>((int32)lo) : liveRandValue((int32)lo, (int32)hi);
		vars.setNative(var, v, 1);
		return true;
	}
	// ---- H194 ----
	if (name == "PlayAssetAt" && n >= 1 && r.h194PlayAssetAt) {
		uint32 asset = args[0];
		if (h->has(Cls::ASSET_REF, asset) && !loopingPlayers.contains(asset)) {
			Opt<uint32> tl = triggerListOf(asset);
			played[asset] = true;
			out.push_back(Out::Reg(asset, tl, RegCause::PlayAsset(action)));
			out.push_back(Out::Fire(asset, Event::ACTIVATION));
		}
		return true;
	}
	// ---- H195: photos ----
	if (name == "PhotoInit" && r.h195Photos) {
		// u = photos not yet downloaded (the core keeps only the count taken; none downloaded)
		uint32 u = px.photos;
		const Tup2<uint32, byte> ES[4] = {Tup2<uint32, byte>(0x114c5, (byte)(u == 0)), Tup2<uint32, byte>(0xc8c5, (byte)(u != 0)),
		                                  Tup2<uint32, byte>(0x114c7, 1), Tup2<uint32, byte>(0xc8c6, 0)};
		for (uint i = 0; i < 4; i++)
			engineEnable(ES[i].first, ES[i].second);
		return true;
	}
	if (name == "TakePhoto" && r.h195Photos) {
		if (px.photos < 24)
			px.photos += 1;
		return true;
	}
	if ((name == "PhotoEnlarge" || name == "PhotoDownload" || name == "PhotoDelete") && r.h195Photos) {
		abUnimpl(action, Common::String::format("H195: %s (photo album) not modelled", name.c_str()));
		return true;
	}
	// ---- H196: PDA address book ----
	if ((name == "AddrSelPDA" || name == "ScrollAddrs" || name == "DisplayAddrs" || name == "AddrSelected") &&
	    r.h196AddrBook) {
		abUnimpl(action, Common::String::format("H196: %s (address rows) not modelled", name.c_str()));
		return true;
	}
	// ---- H197: journal, bible ----
	if (name == "JournalInit" && n >= 1 && r.h197JournalBible) {
		Common::Array<uint32> pages = itemAssets(JOURNAL_POOL);
		bool atEnd = vars.get(args[0]).unwrapOr(0) == 0;
		px.journal = Book::journal(pages, atEnd);
		journalShow();
		return true;
	}
	if (name == "JournalFlip" && n >= 3 && r.h197JournalBible) {
		uint32 dir = args[0], firstVar = args[1], lastVar = args[2];
		if (px.journal.pages.size() > 2) {
			px.journal.turn(dir == 0);
			bool first = px.journal.isFirst(), last = px.journal.isLast();
			writeIfChanged(firstVar, Opt<int32>((int32)first), 0);
			writeIfChanged(lastVar, Opt<int32>((int32)last), 0);
			journalShow();
		}
		return true;
	}
	if (name == "BibleInit" && r.h197JournalBible) {
		px.bible = Book::bible(itemAssets(BIBLE_POOL));
		engineEnable(BIBLE_PREV, 0);
		engineEnable(BIBLE_NEXT, 1);
		bibleShow();
		return true;
	}
	if (name == "BibleFlip" && n >= 1 && r.h197JournalBible) {
		engineEnable(BIBLE_PREV, 1);
		engineEnable(BIBLE_NEXT, 1);
		if (px.bible.turn(args[0] != 1)) {
			if (px.bible.isFirst())
				engineEnable(BIBLE_PREV, 0);
			if (px.bible.isLast())
				engineEnable(BIBLE_NEXT, 0);
			bibleShow();
		}
		return true;
	}
	// ---- H198 ----
	// H734: the synthetic click (Runner, `DevReq::SelectInv`)
	if (name == "SelectInv" && n >= 1 && r.h734SelectInv) {
		uint32 item = args[0];
		if (item != 0 && contains(dev.invActive, item))
			dev.requests.push_back(DevReq::SelectInv(item));
		return true;
	}
	if (name == "SelectInv" && n >= 1 && r.h198SelectInv) {
		uint32 item = args[0];
		if (item != 0 && contains(dev.invActive, item))
			abUnimpl(action, Common::String::format("H198: SelectInv(0x%x) synthetic click not modelled", item));
		return true;
	}
	return false;
}

void World::abSeed() {
	const Class *c = gam->cls(Cls::GAME_STATE);
	if (!c || c->objects.empty())
		return;
	uint32 id = c->objects[0].first;
	Opt<Record> r = gam->read(Cls::GAME_STATE, id);
	if (r.isNone())
		return;
	const Hdb *g = gam;
	auto list = [g](uint32 cls, uint32 obj) -> Common::Array<uint32> {
		Common::Array<uint32> v;
		Opt<Record> x = g->read(cls, obj);
		if (x.isNone())
			return v;
		Opt<BlobRef> b = x->blob("data");
		if (b.isNone() || b->len == 0)
			return v;
		const byte *p = g->blobBytes(*b);
		if (!p)
			return v;
		for (uint32 i = 0; i + 4 <= b->len; i += 4)
			v.push_back(READ_LE_UINT32(p + i));
		return v;
	};
	if (rules.h262DboxRows)
		convHistory = list(0x56, r->u32("f38")); // H262: VCConversationHistory (fo-054-end.x: 0x5697, 0x57a0, …)
	if (rules.h178PdaNotes)
		px.notes = list(0x58, r->u32("f3c"));
	if (rules.h186Email) {
		px.inbox = list(0x5a, r->u32("f40"));
		px.read = list(0x5b, r->u32("f44"));
		px.pending = list(0x5c, r->u32("f48"));
	}
}

void World::abNativeState(const Common::String &name, Slice<uint32> args) {
	const uint n = args.size();
	if (rules.h193NodeLinkDone && rules.h80RegVars) {
		// H193: the bindings the SetIs*Done procedures read (the H80 arm keeps the no-op)
		if (name == "RegNode2Vars" && n >= 3)
			bindVars("n2", args.sub(0, 3));
		else if (name == "RegNode4Vars" && n >= 2)
			bindVars("n4", args.sub(0, 2));
		else if (name == "RegNode5Vars" && n >= 3)
			bindVars("n5", args.sub(0, 3));
		else if (name == "RegLink2Vars" && n >= 2)
			bindVars("l2", args.sub(0, 2));
		else if (name == "RegLink3Vars" && n >= 2)
			bindVars("l3", args.sub(0, 2));
	}
	if (rules.h730SmolShootout && name == "InitSmShootout")
		smolInit(args); // H730: InitSmShootout's native globals (the H91 arm writes the variables)
	if (rules.h191Login && name == "LoginInit" && n >= 1 && args[0] == 0x43) {
		px.user.clear(); // H191: LoginInit 'C' starts with empty fields (H102 builds their empty texts)
		px.pass.clear();
		loginPrefill(); // H260
	}
	if (!rules.h186Email)
		return;
	if (name == "SendEmail" && n >= 1 && h->has(Cls::ASSET_REF, args[0])) {
		uint32 asset = args[0];
		if (!contains(px.pending, asset) && !contains(px.inbox, asset))
			px.pending.push_back(asset);
	} else if (name == "EmailFlushMess") {
		Common::Array<uint32> p;
		p.swap(px.pending);
		for (uint i = 0; i < p.size(); i++)
			px.inbox.push_back(p[i]);
	}
}

void World::stopPlayers(FnRef<bool(const World &, uint32)> pick) {
	Common::Array<uint32> v;
	for (Common::HashMap<uint32, bool>::const_iterator it = loopingPlayers.begin(); it != loopingPlayers.end(); ++it)
		v.push_back(it->_key);
	for (Common::HashMap<uint32, bool>::const_iterator it = played.begin(); it != played.end(); ++it)
		v.push_back(it->_key);
	Common::sort(v.begin(), v.end());
	dedup(v);
	for (uint i = 0; i < v.size(); i++) {
		uint32 a = v[i];
		if (pick(*this, a)) {
			bool known = loopingPlayers.contains(a);
			loopingPlayers.erase(a);
			if (known)
				played.erase(a);
			out.push_back(Out::PlayerStop(a, known));
		}
	}
}

void World::charTeleport(uint32 action, uint32 trigger, Arr<uint32, 4> nodeLocVpView) {
	uint32 tNode = nodeLocVpView[0], tLoc = nodeLocVpView[1], tVp = nodeLocVpView[2], tView = nodeLocVpView[3];
	if (!(h->has(Cls::VIEW, tView) && h->has(Cls::VIEWPOINT, tVp) && h->has(Cls::LOCATION, tLoc) && h->has(Cls::NODE, tNode)))
		return;
	// the CharView under the click (event-context keys 0 / 1 = the point; the trigger's owner here) → its character
	// key f28 → the enabled member of the target View's f30 with that key
	Opt<uint32> o = ownerOfTrigger(trigger);
	if (o.isNone() || !h->has(Cls::CHAR_VIEW, *o)) {
		abUnimpl(action, "H183: CharTeleport without a clicked CharView");
		return;
	}
	uint32 cv = *o;
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	uint32 key = cr.isSome() ? cr->u32("f28") : 0;
	Opt<Record> vr = h->read(Cls::VIEW, tView);
	uint32 list = vr.isSome() ? vr->u32("f30") : 0;
	Common::Array<uint32> members = h->listOf(Cls::CHAR_VIEW_LIST, list);
	Opt<uint32> found;
	for (uint i = 0; i < members.size(); i++) {
		uint32 c = members[i];
		Opt<Record> mr = h->read(Cls::CHAR_VIEW, c);
		if (mr.isSome() && mr->u32("f28") == key && isEnabled(Cls::CHAR_VIEW, c)) {
			found = Opt<uint32>(c);
			break;
		}
	}
	// only inside the current Node; each of View / ViewPoint / Location replaced only where it differs
	if (found.isNone() || !(node == Opt<uint32>(tNode) && view != Opt<uint32>(tView)))
		return;
	uint32 target = *found;
	// H601: the transition records the target CharView
	teleportCv = Opt<Tup2<uint32, uint32> >(Tup2<uint32, uint32>(tView, target));
	if (location != Opt<uint32>(tLoc)) {
		Opt<uint32> tl = triggerListOf(tLoc);
		out.push_back(Out::Reg(tLoc, tl, RegCause::TravelLocation(action)));
		travel = Opt<Arr<Opt<uint32>, 5> >(Arr<Opt<uint32>, 5>{viewpoint, location, Opt<uint32>(), Opt<uint32>(), Opt<uint32>(tLoc)});
		px.keepPlayers = true;
		location = Opt<uint32>(tLoc);
	}
	transition(tView, 0, TransSrc::CharTeleport(action), Opt<uint32>(tVp), Slice<uint32>());
}

void World::setShanksVar(uint32 var) {
	Opt<int32> nv = nodeVars.first.isSome() ? vars.get(*nodeVars.first) : Opt<int32>();
	int32 nd = nv.unwrapOr(0);
	for (uint i = 0; i < ARRAYSIZE(SHANKS_FLAGS); i++) {
		const ShanksFlag &f = SHANKS_FLAGS[i];
		if (f.flag != var)
			continue;
		const Vars &vs = vars;
		Opt<bool> v = f.value(nd, [&vs](uint32 x) { return vs.get(x); });
		if (vars.has(f.flag))
			vars.setNative(f.flag, v.isSome() ? Opt<int32>((int32)*v) : Opt<int32>(), 2);
		break;
	}
	const uint32 gate[3] = {0xf49, WAREHOUSE_ASKED, WAREHOUSE_MAILED};
	bool allZero = true;
	for (uint i = 0; i < 3; i++)
		if (vars.get(gate[i]) != Opt<int32>(0))
			allZero = false;
	if (nd == 2 && vars.has(WAREHOUSE_ASKED) && vars.has(WAREHOUSE_MAILED) && allZero) {
		if (!contains(px.inbox, WAREHOUSE_MAIL))
			px.inbox.push_back(WAREHOUSE_MAIL);
		vars.setNative(WAREHOUSE_MAILED, Opt<int32>(1), 2);
	}
}

void World::nukeAllIcons(uint32 action) {
	dev.held = Opt<byte>();
	Common::Array<uint32> ic = icons;
	for (uint i = 0; i < ic.size(); i++) {
		iconsOff.push_back(ic[i]);
		iconOff(ic[i]);
	}
	Common::Array<uint32> inv;
	inv.swap(dev.invActive);
	for (uint i = 0; i < inv.size(); i++)
		out.push_back(Out::Fire(inv[i], Event::DEACTIVATION));
	Common::Array<uint32> shown;
	for (uint i = 0; i < _layouts.size(); i++)
		shown.push_back(_layouts[i].first);
	for (uint i = 0; i < shown.size(); i++)
		layoutCmd(action, shown[i], 1);
	const Rules &r = rules;
	if (r.h203ActionIconType3 && r.h205EvidenceIconType3 && r.h206IdeaIconType3)
		nukeIconObjects(); // H203–H206
	else
		abUnimpl(action, "H187: NukeAllIcons — Action / Idea / Evidence icon objects not tracked");
}

void World::volumeStep(uint bar, uint32 n) {
	uint32 var = VOLUME_VARS[bar];
	uint old = px.vol[bar];
	uint nw;
	if (n == 0)
		nw = satSub(old, 1);
	else if (n == 0xb)
		nw = MIN<uint>(old + 1, 9);
	else
		nw = MIN<uint>(satSub(n, 1), 9);
	if (nw != old) {
		Opt<uint32> off = volumeItem(bar, old), on = volumeItem(bar, nw);
		if (off.isSome() && on.isSome()) {
			engineEnable(*off, 0);
			engineEnable(*on, 1);
		}
		px.vol[bar] = nw;
	}
	vars.setNative(var, Opt<int32>(MIN<int32>((int32)nw * 11, 100)), 1);
}

Opt<uint32> World::volumeItem(uint bar, uint level) const {
	const Common::Array<U32Row<10> > &bars = h->exe->volumeBars;
	if (bar >= bars.size())
		return Opt<uint32>();
	assert(level < 10);
	return Opt<uint32>(bars[bar][level]);
}

void World::ingClearTables() {
	const ExeTables &t = *h->exe;
	for (uint i = 0; i < t.ingRecords.size(); i++) {
		engineEnable(t.ingRecords[i][2], 0);
		engineEnable(t.ingRecords[i][3], 0);
	}
	for (uint i = 0; i < t.ingValueItems.size(); i++)
		itemTextAsset(t.ingValueItems[i]);
	for (uint i = 0; i < t.ingLabelItems.size(); i++)
		engineEnable(t.ingLabelItems[i], 0);
}

void World::loginKey(uint32 action, uint32 n) {
	if (dev.key.isNone()) {
		abUnimpl(action, "H191: LoginKeyPress without a key");
		return;
	}
	uint32 key = *dev.key;
	if (n == 5) {
		if (key == 0xd) {
			Common::Array<uint32> assets = itemAssets(CHEAT_ITEM);
			Common::Array<Common::String> texts;
			for (uint i = 0; i < assets.size(); i++)
				texts.push_back(assetText(*this, assets[i]).unwrapOr(Common::String()));
			Common::String typed = px.cheat;
			px.cheat.clear();
			for (uint i = 0; i < texts.size(); i++)
				if (eqIgnoreCase(texts[i], typed)) {
					if (i < h->exe->cheats.size())
						doActionList(action, pair2(h->exe->cheats[i]));
					break;
				}
		} else {
			Opt<uint32> c = loginChar(key);
			if (c.isSome() && px.cheat.size() < 0x32)
				pushChar(px.cheat, *c);
		}
		return;
	}
	if (!(n >= 1 && n <= 4))
		return;
	uint i = n - 1;
	if (key == 0xd) {
		doActionList(action, n <= 2 ? Tup2<uint32, uint32>(0x9a33, 0x9a35) : Tup2<uint32, uint32>(0x9aa0, 0x9aa2));
	} else if (key == 9) {
		dev.focus = Opt<uint32>(LOGIN_FIELDS[i ^ 1]);
	} else {
		const uint MAXES[4] = {0x17, 0x17, 0x15, 0x11};
		uint max = MAXES[i];
		Common::String &buf = n % 2 == 1 ? px.user : px.pass;
		if (key == 8 || key == 0x2e) {
			popChar(buf);
		} else {
			Opt<uint32> c = loginChar(key);
			if (c.isSome() && buf.size() < max)
				pushChar(buf, *c);
		}
		itemTextAsset(LOGIN_ITEMS[i]);
	}
}

void World::pswdConnect(uint32 action, uint32 var) {
	auto t = [](const World &w, uint32 a) { return assetText(w, a).unwrapOr(Common::String()); };
	Common::String user = px.user, pass = px.pass;
	bool okUser = eqIgnoreCase(user, t(*this, 0xe231));
	if (okUser && eqIgnoreCase(pass, t(*this, 0x10d33))) {
		vars.setNative(var, Opt<int32>(1), 2);
		px.pswdFail = 0;
		if (!px.pswdDone) {
			px.pswdDone = true;
			if (vars.has(0x1352))
				vars.setNative(0x1352, Opt<int32>(1), 2);
		}
		if (rules.h260LoginText)
			return; // H260 (c): the success branch ends here (no LoginInit 'C')
	} else {
		vars.setNative(var, Opt<int32>(0), 2);
		if (okUser)
			px.pswdFail += 1;
		int hint = -1;
		for (uint i = 0; i < ARRAYSIZE(PSWD_HINTS); i++)
			if (eqIgnoreCase(user, t(*this, PSWD_HINTS[i][0])) && eqIgnoreCase(pass, t(*this, PSWD_HINTS[i][1]))) {
				hint = (int)i;
				break;
			}
		uint32 msg;
		if (hint >= 0)
			msg = PSWD_HINTS[hint][2];
		else if (px.pswdFail < 3)
			msg = 0x1079f;
		else
			msg = 0x107ac;
		messageBox(msg);
	}
	// then LoginInit 'C' (H102)
	px.user.clear();
	px.pass.clear();
	if (rules.h260LoginText)
		loginPrefill();
	else
		dev.focus = Opt<uint32>(0xc63b);
	if (vars.has(0x1352)) {
		itemTextAsset(0xc67b);
		itemTextAsset(0xc68c);
	}
}

void World::loginPrefill() {
	if (!rules.h260LoginText || !vars.has(0x1352))
		return;
	Opt<int32> l = vars.get(0x1352);
	bool logged = l.isSome() && *l != 0;
	px.pswdDone = logged;
	// H570: the second condition, the preference RegPreferences binds as its 2nd argument = Pref_bArtificialIntuition
	// 0x369 (H81 / H189: the prefs mirror the variables)
	Opt<int32> ai369 = vars.get(0x369);
	bool artIntuit = rules.h570LoginArtIntuit && ai369.isSome() && *ai369 != 0;
	if (logged || artIntuit) {
		px.user = toUpper(assetText(*this, 0xe231).unwrapOr(Common::String()));
		dev.focus = Opt<uint32>(0xc63c);
	} else {
		dev.focus = Opt<uint32>(0xc63b);
	}
}

void World::pwbkOk(uint32 action, uint32 var) {
	if (eqIgnoreCase(px.user, assetText(*this, 0x10d31).unwrapOr(Common::String())) &&
	    eqIgnoreCase(px.pass, assetText(*this, 0x10d2e).unwrapOr(Common::String())))
		vars.setNative(var, Opt<int32>(1), 2);
	px.pwbkCount += 1;
	messageBox(px.pwbkCount < 4 ? 0x1079f : 0x15e1b);
	loginInitP();
}

void World::loginInitP() {
	px.user = assetText(*this, 0x10d31).unwrapOr(Common::String());
	px.pass.clear();
	itemTextAsset(0xc897);
	itemTextAsset(0xc898);
	dev.focus = Opt<uint32>(0xc63d);
	if (px.pwbkCount > 3) {
		engineEnable(0xc63d, 0);
		engineEnable(0xc63e, 0);
	}
}

void World::inventoryDisable(uint32 target) {
	if (dev.held.isSome())
		dev.requests.push_back(DevReq::DeselectIf(target));
	int i = indexOf(dev.invActive, target);
	if (i >= 0) {
		dev.invActive.remove_at((uint)i);
		out.push_back(Out::Fire(target, Event::DEACTIVATION));
		// H1181: the removal deactivates the object's assets unless another holder keeps them (fo-162 265.285:
		// 0xa186's Deact, then 0xa182 / 0xa184 / 0xd545; 216.266 0x130b2's: none)
		if (rules.h1181SharedIconAsset) {
			Common::Array<uint32> assets;
			for (uint k = 0; k < invAssets.size(); k++)
				if (invAssets[k].first == target) {
					assets = invAssets[k].second;
					break;
				}
			for (uint k = 0; k < assets.size(); k++)
				if (!iconAssetHeld(assets[k], target))
					out.push_back(Out::Fire(assets[k], Event::DEACTIVATION));
		}
	}
	if (!inventoryHides()) {
		Common::Array<uint32> others = dev.invActive;
		for (uint k = 0; k < others.size(); k++)
			out.push_back(Out::Fire(others[k], Event::DEACTIVATION));
		for (uint k = 0; k < others.size(); k++)
			out.push_back(Out::Fire(others[k], Event::ACTIVATION));
	}
}

void World::engineSetView(uint32 v) {
	px.engineViews.push_back(v);
	post(Msg(0, 0), PostSrc::Engine());
}

void World::runEngineView(uint32 v) {
	out.push_back(Out::Exec(0, 4));
	if (view != Opt<uint32>(v)) {
		Opt<uint32> vp = viewpointOf(v);
		transition(v, 0, TransSrc::SetView(0), vp, Slice<uint32>());
	}
}

void World::bindVars(const Common::String &key, Slice<uint32> vs) {
	for (uint i = 0; i < vs.size(); i++)
		if (!vars.has(vs[i]))
			return;
	px.binds[key] = vs.toVec();
}

void World::nodeLinkDone(const Common::String &name) {
	const char *key;
	int32 nd;
	if (name == "SetIsNode2Done") {
		key = "n2";
		nd = 2;
	} else if (name == "SetIsNode4Done") {
		key = "n4";
		nd = 4;
	} else if (name == "SetIsNode5Done") {
		key = "n5";
		nd = 5;
	} else if (name == "SetIsLink2Done") {
		key = "l2";
		nd = 0xc;
	} else {
		key = "l3";
		nd = 0xd;
	}
	if (nodeVars.first.isNone() || !px.binds.contains(key))
		return;
	Common::Array<uint32> b = px.binds.getVal(key);
	Opt<int32> cur = vars.get(*nodeVars.first);
	// Rust closures with `?`: None as soon as a needed value is unknown; `&&` short-circuits
	Opt<bool> v;
	if (cur.isSome()) {
		if (*cur != nd) {
			v = Opt<bool>(false);
		} else if (!strcmp(key, "n2")) {
			Opt<int32> b0 = vars.get(b[0]);
			if (b0.isSome()) {
				if (*b0 != 1) {
					v = Opt<bool>(false);
				} else {
					Opt<int32> b1 = vars.get(b[1]);
					if (b1.isSome())
						v = Opt<bool>(*b1 > 2);
				}
			}
		} else if (!strcmp(key, "n5")) {
			Opt<int32> b1 = vars.get(b[1]);
			if (b1.isSome()) {
				if (*b1 != 1) {
					v = Opt<bool>(false);
				} else {
					Opt<int32> b0 = vars.get(b[0]);
					if (b0.isSome())
						v = Opt<bool>(*b0 == 1);
				}
			}
		} else {
			Opt<int32> b0 = vars.get(b[0]);
			if (b0.isSome())
				v = Opt<bool>(*b0 == 1);
		}
	}
	uint32 target = b.back();
	vars.setNative(target, v.isSome() ? Opt<int32>((int32)*v) : Opt<int32>(), 2);
}

void World::isoChamber(Slice<uint32> a) {
	Slice<uint32> args = a.sub(0, 11);
	for (uint i = 0; i < args.size(); i++)
		if (!vars.has(args[i]))
			return;
	Slice<uint32> inputs = args.sub(0, 3), pics = args.sub(3);
	Opt<Chamber> state;
	Opt<int32> lights = vars.get(inputs[2]);
	if (lights.isNone()) {
		// unknown
	} else if (*lights != 1) {
		state = Opt<Chamber>(kChamberDark);
	} else {
		Opt<int32> east = vars.get(inputs[0]), west = vars.get(inputs[1]);
		if (east.isSome() && west.isSome()) {
			bool e = *east != 0, w = *west != 0;
			if (e && w)
				state = Opt<Chamber>(kChamberBothOpen);
			else if (e)
				state = Opt<Chamber>(kChamberEastOpen);
			else if (w)
				state = Opt<Chamber>(kChamberWestOpen);
			else
				state = Opt<Chamber>(kChamberClosed);
		}
	}
	for (uint i = 0; i < pics.size(); i++) {
		Opt<int32> v = state.isSome() ? Opt<int32>((int32)pictures(*state).contains(i)) : Opt<int32>();
		writeIfChanged(pics[i], v, 2);
	}
}

void World::journalShow() {
	Arr<Opt<uint32>, 2> f = px.journal.facing();
	for (uint k = 0; k < 2; k++) {
		if (f[k].isSome())
			itemShowText(JOURNAL_PAGES[k], *f[k]);
		else
			itemTextAsset(JOURNAL_PAGES[k]);
	}
}

void World::bibleShow() {
	Arr<Opt<uint32>, 2> f = px.bible.facing();
	for (uint k = 0; k < 2; k++)
		if (f[k].isSome())
			itemShowText(BIBLE_PAGES[k], *f[k]);
}

} // End of namespace XFiles
