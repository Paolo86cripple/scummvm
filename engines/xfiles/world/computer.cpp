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

#include "xfiles/exetables.h"
#include "xfiles/world/computer.h"
#include "xfiles/world/world.h"

namespace XFiles {

// The FBI computer's native screens (static reading + HDB data, partly traced: RE_NOTES H570–H579, H790–H797, C67,
// C95). Rust module `world::procs::computer`, so it uses the procedures' helpers directly.
//
// - Searches (ING H575, media index H790): one shape — a query is looked up in a list of key items (an item's
//   AssetRef list: entry 0 = what is found, entries 1.. = the words that find it) or in a directory, a hit shows a
//   record / article / reply, and the screen answers with the found or not-found post pair.
// - Item texts (H574): texts put into items with their style (Arial / Courier New, size, colour, alignment).
// - Text panels (H576 / H791): the one main scroller shows an asset's text in the current panel item.
// - E-mail (H577 / H796 / H797): inbox rows, forwarding, the address picker, the reply mails, the note-pad letter.
// - Carets (H578): caret items follow the typed text.
//
// The item lists and directories come from the user's `XFiles.exe` (`PcTables`); single item / text ids the
// original uses directly stay here as named constants.

namespace {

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

/** Rust `s.chars()` of a (valid) UTF-8 string */
Chars toChars(const Common::String &s) {
	Chars out;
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
		out.push_back(c);
		i += len;
	}
	return out;
}

Common::String fromChars(const Chars &c) {
	Common::String s;
	for (uint i = 0; i < c.size(); i++)
		pushChar(s, c[i]);
	return s;
}

/** Rust `s.chars().count()` */
uint charCount(const Common::String &s) {
	uint n = 0;
	for (uint i = 0; i < s.size(); i++)
		if (((byte)s[i] & 0xc0) != 0x80)
			n++;
	return n;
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

/** Rust `char::to_lowercase` for the scripts the game's texts use (ASCII, Latin-1, Latin Extended-A, Greek, Cyrillic) */
uint32 lowerChar(uint32 c) {
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	if (c < 0x80)
		return c;
	if (c >= 0xc0 && c <= 0xde && c != 0xd7)
		return c + 32;
	if (c == 0x130)
		return 'i';
	if (c == 0x178)
		return 0xff;
	if ((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177))
		return (c % 2 == 0) ? c + 1 : c;
	if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e))
		return (c % 2 == 1) ? c + 1 : c;
	if (c == 0x386)
		return 0x3ac;
	if (c >= 0x388 && c <= 0x38a)
		return c + 37;
	if (c == 0x38c)
		return 0x3cc;
	if (c == 0x38e || c == 0x38f)
		return c + 63;
	if (c >= 0x391 && c <= 0x3ab && c != 0x3a2)
		return c + 32;
	if (c >= 0x400 && c <= 0x40f)
		return c + 80;
	if (c >= 0x410 && c <= 0x42f)
		return c + 32;
	if (c >= 0x460 && c <= 0x4bf)
		return (c % 2 == 0 && c != 0x482 && !(c >= 0x483 && c <= 0x489)) ? c + 1 : c;
	return c;
}

/** Rust `str::to_lowercase` (see `lowerChar`; 'İ' gives "i̇" as Rust does) */
Common::String toLower(const Common::String &s) {
	Chars c = toChars(s);
	Common::String out;
	for (uint i = 0; i < c.size(); i++) {
		pushChar(out, lowerChar(c[i]));
		if (c[i] == 0x130)
			pushChar(out, 0x307);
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

/** Rust `str::parse::<usize>()` */
bool parseUsize(const byte *p, uint n, uint64 &out) {
	uint i = 0;
	if (n > 0 && p[0] == '+')
		i = 1;
	if (i >= n)
		return false;
	uint64 v = 0;
	for (; i < n; i++) {
		if (p[i] < '0' || p[i] > '9')
			return false;
		uint64 d = p[i] - '0';
		if (v > (~(uint64)0 - d) / 10)
			return false;
		v = v * 10 + d;
	}
	out = v;
	return true;
}

/** Rust `std::str::from_utf8(..).is_ok()` */
bool validUtf8(const byte *p, uint n) {
	uint i = 0;
	while (i < n) {
		byte b = p[i];
		uint len;
		uint32 min;
		if (b < 0x80) {
			i++;
			continue;
		} else if (b >= 0xc2 && b <= 0xdf) {
			len = 2;
			min = 0x80;
		} else if ((b & 0xf0) == 0xe0) {
			len = 3;
			min = 0x800;
		} else if (b >= 0xf0 && b <= 0xf4) {
			len = 4;
			min = 0x10000;
		} else {
			return false;
		}
		if (i + len > n)
			return false;
		uint32 c = b & (0xff >> (len + 1));
		for (uint k = 1; k < len; k++) {
			if ((p[i + k] & 0xc0) != 0x80)
				return false;
			c = (c << 6) | (p[i + k] & 0x3f);
		}
		if (c < min || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
			return false;
		i += len;
	}
	return true;
}

/** The red Courier New 16 of the "restricted data" message (H893 / R36, fo-115) */
const Style ALARM = {kFaceCourier, false, 16, {255, 0, 0}, 1, false};

/** H790: the Forward button */
const uint32 MEDIA_FORWARD = 0xd6fc;
/** H790: finding this article (the Coast Guard / Tarakan story) also enables AssetRef 0x524c (Video Node 5 "Hauling
 * Yard" SC80I.mov) through the engine's enable queue */
const uint32 MEDIA_TUG_ARTICLE = 0xd927;
const uint32 MEDIA_TUG_ASSET = 0x524c;
/** H794: the SBase field */
const uint32 SBASE_FIELD = 0xda11;
/** H793: the Download / Delete buttons and their grey pictures */
const uint32 PHOTO_DOWNLOAD = 0xc8c5;
const uint32 PHOTO_DOWNLOAD_GREY = 0x114c5;
const uint32 PHOTO_DELETE = 0xc8c6;
const uint32 PHOTO_DELETE_GREY = 0x114c7;
/** H793: the album holds 60 downloaded photos (the message box when full); the camera 24 */
const uint ALBUM_CAPACITY = 60;
const uint32 ALBUM_FULL_MSG = 0x107b1;
const uint32 CAMERA_MAX = 24;
/** H796: the forward compose screen's subject and enclosure items, its Send button */
const uint32 FWD_SUBJECT = 0x9df5;
const uint32 FWD_ENCLOSURE = 0x9df4;
const uint32 FWD_SEND = 0x9e36;
/** H797: the PDA compose screen's subject item; the cards Cook / Shanks; RegCookEmail's variables */
const uint32 NOTE_SUBJECT = 0x9fa9;
const uint32 CARD_COOK = 0xb0ea;
const uint32 CARD_SHANKS = 0xb0f2;
const uint32 VAR_WONG_CHECKED = 0x7bc;
const uint32 VAR_EMAILS_TO_COOK = 0x705;
const uint32 VAR_EMAILED_COOK_NSA = 0x10fe;
/** H797: day 2's reaction item (the letter about the NSA car), its extra post and extra mail to Cook */
const uint32 COOK_NSA_REACTION = 0xf8b0;
const Tup2<uint32, uint32> COOK_NSA_POST(0xac35, 0xac39);
const uint32 COOK_NSA_EXTRA_MAIL = 0xfc0e;

/** H797: the card item whose enabled list is the address cards */
const uint32 ADDR_CARDS_ITEM = 0xb0ff;

/** H795: RegUberVars' second variable (iUberParanoia) */
const uint32 VAR_UBER_PARANOIA = 0x35b;

/** H575 / H790: what both search screens post on a hit / a miss */
const Tup2<uint32, uint32> POST_FOUND(0x16245, 0x16246);
const Tup2<uint32, uint32> POST_MISSING(0x15fb5, 0x15fb6);
/** H575: the James Wong record (its position in the record list) answers only after SHANKSN2_bDoneWithWong */
const uint WONG_RECORD = 13;
const uint32 VAR_DONE_WITH_WONG = 0x83b;
/** H575: INGDisplayCook's record (Mark Cook), its gate variable and its one-time post */
const uint COOK_RECORD = 3;
const uint32 VAR_COOK_GATE = 0x13e7;
const Tup2<uint32, uint32> COOK_POST(0x160f7, 0x160f8);
/** H575: the phone directory's two fixed replies (the warehouse address — with its post and
 * SHANKSN2_bFoundWarehouseInING — and Seattle PD) */
const uint32 WAREHOUSE_TEXT = 0xa4f1;
const Tup2<uint32, uint32> WAREHOUSE_POST(0x127f6, 0x127f7);
const uint32 VAR_FOUND_WAREHOUSE = 0x13bb;
const uint32 POLICE_TEXT = 0x15f07;
/** H575 / H795: the NSA plate's PDA note and IFL_bINGHaveSearchedForNSACar */
const uint32 NSA_NOTE = 0xf73e;
const uint32 VAR_NSA_CAR = 0x1269;
/** ING screen: the Forward button */
const uint32 ING_FORWARD = 0x8de0;
/** IFL_cINGSearchCategory / IFL_cINGSearchDatabase */
const uint32 VAR_CATEGORY = 0x5b2;
const uint32 VAR_DATABASE = 0x731;
/** the blank text a record without field notes shows */
const uint32 ING_NO_NOTES = 0x94f5;
/** the "not found" text (ING / media index search without a match) and the "net congestion" error text */
const uint32 NOT_FOUND_TEXT = 0xe3ec;
const uint32 CONGESTION_TEXT = 0x16437;
/** H578: the start of each login field's text (text item left, the centred line's top; the password one measured on
 * fo-069 k22: caret pixels at x 261..262, y 288..301) */
const Tup3<uint32, int32, int32> LOGIN_CARET_BASE[2] = {Tup3<uint32, int32, int32>(0xc63b, 260, 226),
                                                         Tup3<uint32, int32, int32>(0xc63c, 260, 288)};

const Common::Array<uint32> NO_MARKS;

/** H797: a picker kind's row items and marker items: 'A' the To box, 'B' the Cc box, 'C' / 'T' the Cc / To pickers
 * (with markers), 'D' the PDA compose screen's address, 'P' the PDA picker */
bool addrTables(const PcTables &t, byte k, const Common::Array<uint32> *&rows, const Common::Array<uint32> *&marks) {
	switch (k) {
	case 'A': rows = &t.addrToBox; marks = &NO_MARKS; return true;
	case 'B': rows = &t.addrCcBox; marks = &NO_MARKS; return true;
	case 'C': rows = &t.addrCcRows; marks = &t.addrCcMarks; return true;
	case 'D': rows = &t.addrPdaOne; marks = &NO_MARKS; return true;
	case 'P': rows = &t.addrPdaRows; marks = &NO_MARKS; return true;
	case 'T': rows = &t.addrToRows; marks = &t.addrToMarks; return true;
	default: return false;
	}
}

/** Where a phone-directory entry leads (H575) */
struct PhoneTarget {
	enum Tag {
		kRecord, ///< Record(pos)
		kWarehouse,
		kPoliceDept
	} tag;
	uint pos;
	PhoneTarget() : tag(kRecord), pos(0) {}
	static Opt<PhoneTarget> of(int32 code) {
		PhoneTarget t;
		if (code == -1) {
			t.tag = kWarehouse;
		} else if (code == -2) {
			t.tag = kPoliceDept;
		} else if (code >= 0) {
			t.tag = kRecord;
			t.pos = (uint)code;
		} else {
			return Opt<PhoneTarget>();
		}
		return Opt<PhoneTarget>(t);
	}
};

/** The computer's key filter (shared with LoginKeyPress, H174 / H867): digits, A–Z, space, '-', ',', '.' kept, a–z
 * upper-cased. Keys are virtual-key codes: VK_OEM_MINUS / PERIOD / COMMA (0xbd / 0xbe / 0xbc) are dropped — their
 * WM_CHAR '-' / '.' / ',' arrives as a second key event and is kept; the VK codes equal to '(' ')' (VK_DOWN /
 * VK_SELECT) are no characters */
Opt<uint32> ingChar(uint32 k) {
	if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z') || k == ' ' || k == '-' || k == ',' || k == '.')
		return Opt<uint32>(k);
	if (k >= 'a' && k <= 'z')
		return Opt<uint32>(k - 32);
	return Opt<uint32>();
}

/** A key on a typed buffer: backspace removes the last character, a kept character is appended below `max` */
void editTyped(Common::String &buf, uint32 key, uint max) {
	if (key == 8) {
		popChar(buf);
	} else {
		Opt<uint32> c = ingChar(key);
		if (c.isSome() && charCount(buf) < max)
			pushChar(buf, *c);
	}
}

/** A phone number or plate as compared: without ' ', '-', '(' and ')' */
Common::String bareNumber(const Common::String &s) {
	Common::String out;
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		if (c != ' ' && c != '-' && c != '(' && c != ')')
			out += c;
	}
	return out;
}

/** The last `n` characters of `s` */
Common::String lastChars(const Common::String &s, uint n) {
	Chars c = toChars(s);
	uint from = c.size() > n ? c.size() - n : 0;
	Chars t;
	for (uint i = from; i < c.size(); i++)
		t.push_back(c[i]);
	return fromChars(t);
}

Style withSize(Style s, byte size) {
	s.size = size;
	return s;
}

} // End of anonymous namespace

Arr<byte, 3> colour(uint32 i) {
	switch (i) {
	case 0: return Arr<byte, 3>{255, 255, 255};
	case 1: return Arr<byte, 3>{0, 255, 255};
	case 2: return Arr<byte, 3>{255, 0, 255};
	case 3: return Arr<byte, 3>{0, 0, 255};
	case 4: return Arr<byte, 3>{255, 255, 0};
	case 5: return Arr<byte, 3>{0, 255, 0};
	case 6: return Arr<byte, 3>{255, 0, 0};
	case 7: return Arr<byte, 3>{128, 128, 128};
	case 8: return Arr<byte, 3>{160, 160, 164};
	default: return Arr<byte, 3>{0, 0, 0};
	}
}

Opt<Common::String> assetString(const World &w, uint32 asset) {
	return assetStringIn(w, asset, w.langStrings.get());
}

Opt<Common::String> assetStringIn(const World &w, uint32 asset, const Common::HashMap<uint32, Common::String> *strings) {
	Opt<Record> r = w.h->read(Cls::ASSET_REF, asset);
	if (r.isNone())
		return Opt<Common::String>();
	switch (r->u32("f40") & 7) {
	case 4: {
		Opt<BlobRef> br = r->blob("asset");
		if (br.isNone())
			return Opt<Common::String>();
		const byte *b = w.h->blobBytes(*br);
		if (!b)
			return Opt<Common::String>();
		Slice<byte> s(b, br->len);
		if (s.empty())
			return Opt<Common::String>();
		uint n = s[0];
		Opt<Slice<byte> > digits = s.getRange(1, 1 + n);
		if (digits.isNone() || !validUtf8(digits->ptr, digits->len))
			return Opt<Common::String>();
		uint64 len;
		if (!parseUsize(digits->ptr, digits->len, len))
			return Opt<Common::String>();
		if ((uint64)1 + n + len > s.size())
			return Opt<Common::String>();
		return Opt<Common::String>(cp1251(s.sub(1 + n, 1 + n + (uint)len)));
	}
	case 0:
		return assetTextIn(w, asset, strings);
	default:
		return Opt<Common::String>();
	}
}

bool isTextFile(const World &w, uint32 asset) {
	Opt<Record> r = w.h->read(Cls::ASSET_REF, asset);
	if (r.isNone())
		return false;
	uint32 k = r->u32("f40") & 7;
	if (k != 1 && k != 3)
		return false;
	Opt<BlobRef> br = r->blob("asset");
	if (br.isNone())
		return false;
	const byte *b = w.h->blobBytes(*br);
	return b && hasExt(b, br->len, ".xtx");
}

Common::Array<byte> toCp1251(const Common::String &s) {
	Chars c = toChars(s);
	Common::Array<byte> out;
	for (uint i = 0; i < c.size(); i++) {
		uint32 ch = c[i];
		if (ch <= 0x7f)
			out.push_back((byte)ch);
		else if (ch >= 0x410 && ch <= 0x44f)
			out.push_back((byte)(ch - 0x410 + 0xc0));
		else if (ch == 0x401)
			out.push_back(0xa8);
		else if (ch == 0x451)
			out.push_back(0xb8);
		else
			out.push_back('?');
	}
	return out;
}

Common::String cp1252(Slice<byte> b) {
	Common::String out;
	for (uint i = 0; i < b.size(); i++) {
		byte c = b[i];
		switch (c) {
		case 0x96:
		case 0x97: pushChar(out, '-'); break;
		case 0x93:
		case 0x94:
		case 0xab:
		case 0xbb: pushChar(out, '"'); break;
		case 0x91:
		case 0x92: pushChar(out, '\''); break;
		default: pushChar(out, c); break;
		}
	}
	return out;
}

Common::String cp1251(Slice<byte> b) {
	Common::String out;
	for (uint i = 0; i < b.size(); i++) {
		byte c = b[i];
		if (c >= 0xc0) {
			pushChar(out, 0x410 + (uint32)c - 0xc0);
			continue;
		}
		switch (c) {
		case 0xa8: pushChar(out, 0x401); break;
		case 0xb8: pushChar(out, 0x451); break;
		case 0x96:
		case 0x97: pushChar(out, '-'); break;
		case 0x93:
		case 0x94:
		case 0xab:
		case 0xbb: pushChar(out, '"'); break;
		case 0x91:
		case 0x92: pushChar(out, '\''); break;
		case 0xb9: pushChar(out, 0x2116); break;
		default: pushChar(out, c); break;
		}
	}
	return out;
}

Common::String normalize(const Common::String &t) {
	Chars c = toChars(t);
	Common::String out;
	for (uint i = 0; i < c.size(); i++) {
		uint32 ch = c[i];
		if (ch == '\t') {
			out += "    ";
		} else if (ch == '\r') {
			bool lf = (i > 0 && c[i - 1] == '\n') || (i + 1 < c.size() && c[i + 1] == '\n');
			if (!lf)
				out += '\n';
		} else {
			pushChar(out, ch);
		}
	}
	return out;
}

Tup3<Common::String, Common::String, Common::String> mailHeader(const Common::String &text) {
	Common::String t = normalize(text);
	// Rust `splitn(4, '\n')`
	Common::Array<Common::String> parts;
	uint start = 0;
	for (uint i = 0; i < t.size() && parts.size() < 3; i++) {
		if (t[i] == '\n') {
			parts.push_back(Common::String(t.c_str() + start, i - start));
			start = i + 1;
		}
	}
	parts.push_back(Common::String(t.c_str() + start, t.size() - start));
	Common::String from = parts.size() > 1 ? parts[1] : Common::String();
	Common::String subject = parts.size() > 2 ? parts[2] : Common::String();
	Common::String rest = parts.size() > 3 ? parts[3] : Common::String();
	return Tup3<Common::String, Common::String, Common::String>(from, subject, rest);
}

void World::pcSet(Common::Array<Tup3<uint32, Src, Style> > &list, uint32 item, const Src &src, Style style) {
	retain(list, [item](const Tup3<uint32, Src, Style> &x) { return x.first != item; });
	list.push_back(Tup3<uint32, Src, Style>(item, src, style));
}

void World::pcText(uint32 item, const Common::String &text, Style style) {
	itemTextAsset(item);
	pcSet(pc.texts, item, Src::Str(text), style);
}

void World::pcAssetText(uint32 item, uint32 asset, Style style) {
	if (assetIsText(*this, asset)) {
		itemShowAsset(item, asset);
		pcSet(pc.texts, item, Src::Asset(asset), style);
	}
}

void World::pcPanel(uint32 asset, Style style) {
	if (pc.panelItem.isSome()) {
		uint32 item = *pc.panelItem;
		Src src = asset == 0 ? Src::Str(Common::String()) : Src::Asset(asset);
		pcSet(pc.panels, item, src, style);
		if (rules.h791TextScroll)
			pc.scroll = 0;
	}
}

Common::Array<uint32> World::itemList(uint32 item) const {
	Opt<Record> r = h->read(Cls::INTERFACE_ITEM, item);
	uint32 list = r.isSome() ? r->u32("f44") : 0;
	if (list == 0)
		return Common::Array<uint32>();
	return h->listOf(Cls::ASSET_REF_LIST, list);
}

void World::queueMail(uint32 mail) {
	if (!contains(px.pending, mail) && !contains(px.inbox, mail))
		px.pending.push_back(mail);
}

// ---- searches ----

Opt<Tup2<uint, Common::Array<uint32> > > World::firstKeyed(Slice<uint32> keys, const Common::String &query) const {
	for (uint pos = 0; pos < keys.size(); pos++) {
		Common::Array<uint32> list = itemList(keys[pos]);
		for (uint i = 1; i < list.size(); i++) {
			Opt<Common::String> t = assetString(*this, list[i]);
			if (t.isSome() && toLower(*t) == query)
				return Opt<Tup2<uint, Common::Array<uint32> > >(Tup2<uint, Common::Array<uint32> >(pos, list));
		}
	}
	return Opt<Tup2<uint, Common::Array<uint32> > >();
}

Common::Array<IngRecord> World::ingRecords() const {
	Common::Array<IngRecord> v;
	const Common::Array<U32Row<5> > &rs = h->exe->ingRecords;
	for (uint i = 0; i < rs.size(); i++)
		v.push_back(IngRecord::from(Arr<uint32, 5>{rs[i][0], rs[i][1], rs[i][2], rs[i][3], rs[i][4]}));
	return v;
}

void World::ingHidePictures() {
	Common::Array<IngRecord> rs = ingRecords();
	for (uint i = 0; i < rs.size(); i++) {
		engineEnable(rs[i].photo, 0);
		engineEnable(rs[i].frame, 0);
	}
}

void World::ingClear() {
	ingHidePictures();
	const Common::Array<uint32> &values = h->exe->pc.ingValues;
	for (uint i = 0; i < values.size(); i++)
		pcText(values[i], "", COURIER14);
	pcPanel(0, COURIER14);
	const Common::Array<uint32> &labels = h->exe->pc.ingLabels;
	for (uint i = 0; i < labels.size(); i++)
		engineEnable(labels[i], 0);
}

void World::ingShowRecord(uint pos) {
	Common::Array<IngRecord> rs = ingRecords();
	if (pos >= rs.size())
		return;
	IngRecord rec = rs[pos];
	pcText(ING_MESSAGE, "", COURIER14);
	ingHidePictures();
	engineEnable(rec.photo, 1);
	engineEnable(rec.frame, 1);
	pcPanel(rec.notes == 0 ? ING_NO_NOTES : rec.notes, COURIER14);
	Common::Array<uint32> texts = itemList(rec.texts);
	const Common::Array<uint32> &values = h->exe->pc.ingValues;
	for (uint i = 0; i < values.size() && i < texts.size(); i++)
		pcAssetText(values[i], texts[i], COURIER14);
	const Common::Array<uint32> &labels = h->exe->pc.ingLabels;
	for (uint i = 0; i < labels.size(); i++)
		engineEnable(labels[i], 1);
	pc.lastShown = texts.empty() ? 0 : texts[0];
	pc.ingShown = true;
}

void World::ingShowReply(uint32 text, Style style) {
	ingClear();
	pcAssetText(ING_MESSAGE, text, style);
}

void World::ingForgetShown() {
	pc.lastShown = 0;
	engineEnable(ING_FORWARD, 0);
	pc.ingShown = false;
}

void World::ingSearch(uint32 action) {
	Common::String query = toLower(pc.ing);
	byte category = (byte)vars.get(VAR_CATEGORY).unwrapOr(0);
	byte database = (byte)vars.get(VAR_DATABASE).unwrapOr(0);
	IngOutcome outcome;
	switch (category) {
	case 'N': outcome = ingByName(query, database); break;
	case 'P': outcome = ingByPhone(query, action); break;
	case 'L': outcome = ingByPlate(query, database); break;
	default: outcome = kIngMissing; break;
	}
	switch (outcome) {
	case kIngRecord:
	case kIngReply:
		doActionList(action, POST_FOUND);
		if (pc.ingShown)
			engineEnable(ING_FORWARD, 1);
		pc.ing.clear();
		pcText(ING_FIELD, "", COURIER14);
		break;
	case kIngMissing:
	case kIngCongested: {
		// the typed text stays as typed
		doActionList(action, POST_MISSING);
		ingClear();
		uint32 text = outcome == kIngCongested ? CONGESTION_TEXT : NOT_FOUND_TEXT;
		pcAssetText(ING_MESSAGE, text, COURIER14);
		engineEnable(ING_FORWARD, 0);
		break;
	}
	}
}

IngOutcome World::ingByName(const Common::String &query, byte database) {
	Common::Array<IngRecord> rs = ingRecords();
	Common::Array<uint32> keys;
	for (uint i = 0; i < rs.size(); i++)
		keys.push_back(rs[i].key);
	Opt<Tup2<uint, Common::Array<uint32> > > found = firstKeyed(keys, query);
	if (found.isNone())
		return kIngMissing;
	uint pos = found->first;
	const Common::Array<uint32> &list = found->second;
	if (pos == WONG_RECORD && vars.get(VAR_DONE_WITH_WONG) == Opt<int32>(0))
		return kIngCongested;
	Common::String letters;
	if (!list.empty()) {
		Opt<Common::String> l = assetString(*this, list[0]);
		if (l.isSome())
			letters = *l;
	}
	Common::String db;
	pushChar(db, database);
	if (database == 0 || !letters.contains(db))
		return kIngMissing;
	ingShowRecord(pos);
	return kIngRecord;
}

Opt<int32> World::ingPhoneEntry(const Common::String &number) const {
	const Common::Array<IngPhone> &phones = h->exe->pc.ingPhones;
	for (uint i = 0; i < phones.size(); i++) {
		Opt<Common::String> s = assetString(*this, phones[i].text);
		if (s.isNone())
			return Opt<int32>();
		if (lastChars(*s, 10) == number)
			return Opt<int32>(phones[i].target);
	}
	return Opt<int32>();
}

IngOutcome World::ingByPhone(const Common::String &query, uint32 action) {
	Common::String number = bareNumber(query);
	if (charCount(number) != 10)
		return kIngMissing;
	Opt<int32> entry = ingPhoneEntry(number);
	Opt<PhoneTarget> target = entry.isSome() ? PhoneTarget::of(*entry) : Opt<PhoneTarget>();
	if (target.isNone())
		return kIngMissing;
	switch (target->tag) {
	case PhoneTarget::kRecord:
		ingShowRecord(target->pos);
		return kIngRecord;
	case PhoneTarget::kWarehouse:
		ingShowReply(WAREHOUSE_TEXT, COURIER14);
		doActionList(action, WAREHOUSE_POST);
		if (vars.has(VAR_FOUND_WAREHOUSE))
			vars.setNative(VAR_FOUND_WAREHOUSE, Opt<int32>(1), 0);
		ingForgetShown();
		return kIngReply;
	case PhoneTarget::kPoliceDept:
	default:
		ingShowReply(POLICE_TEXT, COURIER14);
		ingForgetShown();
		return kIngReply;
	}
}

IngOutcome World::ingByPlate(const Common::String &query, byte database) {
	const Common::Array<uint32> &plates = h->exe->pc.ingPlates;
	if (plates.size() != 4)
		return kIngMissing;
	uint32 rental = plates[0], rentalFile = plates[1], nsa = plates[2], restricted = plates[3];
	Opt<Common::String> rentalPlate = assetString(*this, rental);
	Opt<Common::String> nsaPlate = assetString(*this, nsa);
	if (rentalPlate.isNone() || nsaPlate.isNone())
		return kIngMissing;
	Common::String plate = bareNumber(query);
	if (database == 'Z' && plate == *rentalPlate) {
		ingShowReply(rentalFile, COURIER14);
		ingForgetShown();
		return kIngReply;
	}
	if (database == 'G' && plate == *nsaPlate) {
		ingShowReply(restricted, ALARM);
		return nsaPlateFound();
	}
	return kIngMissing;
}

IngOutcome World::nsaPlateFound() {
	if (h->has(Cls::ASSET_REF, NSA_NOTE) && !contains(px.notes, NSA_NOTE))
		listAdd(px.notes, NSA_NOTE, rules.h1602SortedLists);
	Opt<int32> searched = vars.get(VAR_NSA_CAR);
	if (searched.isNone())
		return kIngMissing;
	if (*searched == 0) {
		if (rules.h795UberParanoia) {
			Opt<int32> p = vars.get(VAR_UBER_PARANOIA);
			if (p.isSome())
				vars.setNative(VAR_UBER_PARANOIA, Opt<int32>(*p + 2), 1);
			vars.setNative(VAR_NSA_CAR, Opt<int32>(1), 2);
		} else {
			vars.setNative(VAR_NSA_CAR, Opt<int32>(1), 0);
		}
	}
	ingForgetShown();
	return kIngReply;
}

void World::ingDisplayCook(uint32 action) {
	Opt<int32> gate = vars.get(VAR_COOK_GATE);
	if (gate.isNone())
		return;
	if (*gate == 0) {
		ingShowRecord(COOK_RECORD);
		if (!pc.ingCookPosted) {
			doActionList(action, COOK_POST);
			pc.ingCookPosted = true;
		}
	} else if (h->exe->pc.ingPlates.size() > 3) {
		uint32 restricted = h->exe->pc.ingPlates[3];
		pcAssetText(ING_MESSAGE, restricted, ALARM);
	}
}

void World::ingKey(uint32 action) {
	if (dev.key.isNone()) {
		abUnimpl(action, "H575: INGKeyPressed without a key");
		return;
	}
	uint32 key = *dev.key;
	if (key == 0xd) {
		doActionList(action, Tup2<uint32, uint32>(0x9dcb, 0x9f86));
		return;
	}
	editTyped(pc.ing, key, 30);
	Common::String t = pc.ing;
	pcText(ING_FIELD, t, COURIER14);
}

void World::mediaKey(uint32 action) {
	if (dev.key.isNone()) {
		abUnimpl(action, "H790: MSKeyPressed without a key");
		return;
	}
	uint32 key = *dev.key;
	if (key == 0xd) {
		doActionList(action, Tup2<uint32, uint32>(0xe90c, 0xe90d));
		return;
	}
	editTyped(pc.media, key, 25);
	Common::String t = pc.media;
	pcText(MEDIA_FIELD, t, COURIER14);
}

void World::mediaSearch(uint32 action) {
	Common::String typed = pc.media;
	pcText(MEDIA_RESULTS, typed, COURIER14);
	Common::Array<uint32> keys = h->exe->mediaKeys;
	Opt<Tup2<uint, Common::Array<uint32> > > found = firstKeyed(keys, toLower(typed));
	if (found.isSome()) {
		uint32 article = found->second[0];
		pcPanel(article, COURIER14);
		pc.lastShown = article;
		engineEnable(MEDIA_FORWARD, 1);
		doActionList(action, POST_FOUND);
		if (article == MEDIA_TUG_ARTICLE) {
			engineEnables.push_back(Tup3<uint32, uint32, byte>(Cls::ASSET_REF, MEDIA_TUG_ASSET, 1));
			post(Msg(0, 0), PostSrc::Engine());
		}
	} else {
		doActionList(action, POST_MISSING);
		pcPanel(NOT_FOUND_TEXT, COURIER14);
		pc.lastShown = 0;
		engineEnable(MEDIA_FORWARD, 0);
	}
	pc.media.clear();
	pcText(MEDIA_FIELD, "", COURIER14);
}

// ---- the photo album ----

void World::pcSeed() {
	const Class *c = gam->cls(0x59);
	if (!c)
		return;
	Common::Array<uint32> ids;
	for (uint i = 0; i < c->objects.size(); i++)
		ids.push_back(c->objects[i].first);
	Common::Array<Tup2<Tup2<uint32, bool>, Tup2<uint32, Arr<int16, 4> > > > recs;
	for (uint i = 0; i < ids.size(); i++) {
		Opt<Record> r = gam->read(0x59, ids[i]);
		if (r.isNone() || r->u32("f64") == 0)
			continue;
		Arr<int16, 4> rect = {0, 0, 300, 240};
		const Value *f = r->field("rect");
		if (f && f->tag == Value::kRectv)
			rect = Arr<int16, 4>{f->rect[0], f->rect[1], f->rect[2], f->rect[3]};
		recs.push_back(tup(tup(r->u32("f64"), r->u32("f95") != 0), tup(r->u32("f68"), rect)));
	}
	pc.photos.clear();
	for (uint i = 0; i < recs.size(); i++)
		pc.photos.push_back(recs[i].first);
	// C306: a shot's f68 / rect kept (loaded and written back as they were)
	pc.photoFrames.clear();
	for (uint i = 0; i < recs.size(); i++)
		pc.photoFrames.push_back(rules.c306ShotPhoto ? Opt<Tup2<uint32, Arr<int16, 4> > >(recs[i].second)
		                                             : Opt<Tup2<uint32, Arr<int16, 4> > >());
	uint n = 0;
	for (uint i = 0; i < pc.photos.size(); i++)
		if (!pc.photos[i].second)
			n++;
	pc.camera = MIN<uint32>(n, CAMERA_MAX);
}

Common::Array<uint> World::albumShown() const {
	Common::Array<uint> down;
	for (uint i = 0; i < pc.photos.size(); i++)
		if (pc.photos[i].second)
			down.push_back(i);
	Common::Array<uint> v;
	uint take = h->exe->pc.photoSlots.size();
	for (uint i = pc.photoOffset; i < down.size() && v.size() < take; i++)
		v.push_back(down[i]);
	return v;
}

Opt<uint32> World::albumSlot(uint k) const {
	const Common::Array<uint32> &s = h->exe->pc.photoSlots;
	return k < s.size() ? Opt<uint32>(s[k]) : Opt<uint32>();
}

void World::photoDownloadButton(bool usable) {
	engineEnable(PHOTO_DOWNLOAD_GREY, (byte)!usable);
	engineEnable(PHOTO_DOWNLOAD, (byte)usable);
}

void World::photoDeleteButton(bool usable) {
	engineEnable(PHOTO_DELETE_GREY, (byte)!usable);
	engineEnable(PHOTO_DELETE, (byte)usable);
}

void World::photoInit() {
	pc.photoOffset = 0;
	pc.enlarged = Opt<uint>();
	bool inCamera = false;
	for (uint i = 0; i < pc.photos.size(); i++)
		if (!pc.photos[i].second)
			inCamera = true;
	photoDownloadButton(inCamera);
	photoDeleteButton(false);
	pc.albumOpen = true;
}

void World::photoDownload() {
	uint inAlbum = 0;
	for (uint i = 0; i < pc.photos.size(); i++)
		if (pc.photos[i].second)
			inAlbum++;
	if (inAlbum == pc.photos.size())
		return;
	Common::Array<uint> inCamera;
	for (uint i = 0; i < pc.photos.size(); i++)
		if (!pc.photos[i].second)
			inCamera.push_back(i);
	for (uint k = 0; k < inCamera.size(); k++) {
		if (inAlbum >= ALBUM_CAPACITY) {
			messageBox(ALBUM_FULL_MSG);
			break;
		}
		pc.photos[inCamera[k]].second = true;
		inAlbum++;
	}
	uint left = pc.photos.size() - inAlbum;
	if (left == 0)
		photoDownloadButton(false);
	pc.camera = (uint32)left;
	pc.photoOffset = 0;
}

// ---- e-mail ----

Style World::mailStyle() const {
	return withSize(COURIER14, pc.mailPda ? 12 : 14);
}

void World::forwardObject(byte k) {
	pc.forward = k;
	Style style = mailStyle();
	switch (k) {
	case 'I': {
		uint32 shown = pc.lastShown;
		pcAssetText(FWD_SUBJECT, shown, style);
		const Common::StringArray &names = h->exe->pc.enclosures;
		uint m = MAX<uint>(names.size(), 1);
		uint idx = pc.enclosure % m;
		if (idx < names.size()) {
			Common::String name = names[idx];
			pcText(FWD_ENCLOSURE, name, style);
		}
		// the counter runs on for the whole session
		pc.enclosure = (pc.enclosure + 1) % m;
		engineEnable(FWD_SEND, 0);
		break;
	}
	case 'M': {
		// H2301: the EN build's subject is an AssetRef's text
		if (h->exe->pc.articleSubjectAsset.isSome()) {
			pcAssetText(FWD_SUBJECT, *h->exe->pc.articleSubjectAsset, style);
		} else {
			Common::String s = h->exe->pc.articleSubject;
			pcText(FWD_SUBJECT, s, style);
		}
		uint32 shown = pc.lastShown;
		pcPanel(shown, style);
		engineEnable(FWD_SEND, 0);
		break;
	}
	case 'N': {
		// the note pad's current day item (GUESS H797: taken here, from the current day)
		const Common::Array<uint32> &days = h->exe->noteDays;
		if (notesUi.day < days.size())
			pc.lastShown = days[notesUi.day];
		break;
	}
	default:
		break;
	}
}

Opt<Opt<Tup2<uint32, uint32> > > World::noteLetterFor(uint day, uint32 card) const {
	typedef Opt<Tup2<uint32, uint32> > Letter;
	if (day == 1 && card == CARD_COOK) {
		Opt<int32> checked = vars.get(VAR_WONG_CHECKED);
		if (checked.isNone())
			return Opt<Letter>();
		if (*checked == 0)
			return Opt<Letter>(Letter(Tup2<uint32, uint32>(0x10601, 0xf150)));
	}
	if (day == 4 && card == CARD_SHANKS) {
		uint32 body = contains(px.notes, (uint32)0xf738) ? 0xf149 : 0xf148;
		return Opt<Letter>(Letter(Tup2<uint32, uint32>(0x10607, body)));
	}
	const Common::Array<U32Row<4> > &rows = h->exe->pc.noteLetters;
	for (uint i = 0; i < rows.size(); i++)
		if ((uint)rows[i][0] == day && rows[i][1] == card)
			return Opt<Letter>(Letter(Tup2<uint32, uint32>(rows[i][3], rows[i][2])));
	return Opt<Letter>(Letter());
}

void World::noteLetter(uint32 card) {
	uint day = notesUi.day;
	Opt<Opt<Tup2<uint32, uint32> > > letter = noteLetterFor(day, card);
	if (letter.isNone())
		return;
	Style style = withSize(COURIER14, 12);
	if (letter->isSome()) {
		uint32 subject = (*letter)->first, body = (*letter)->second;
		pcAssetText(NOTE_SUBJECT, subject, style);
		pcPanel(body, style);
	} else {
		// H2301: the EN build's subject is an AssetRef's text
		if (h->exe->pc.fieldNotesAsset.isSome()) {
			pcAssetText(NOTE_SUBJECT, *h->exe->pc.fieldNotesAsset, style);
		} else {
			Common::String words = h->exe->pc.fieldNotes;
			pcText(NOTE_SUBJECT, words, style);
		}
		Common::Array<uint32> notes = noteAssets();
		if (pc.panelItem.isSome()) {
			pcSet(pc.panels, *pc.panelItem, Src::Notes(notes), style);
			pc.scroll = 0;
		}
	}
	if (card == CARD_COOK) {
		if (day == 1 && vars.has(VAR_EMAILED_COOK_NSA))
			vars.setNative(VAR_EMAILED_COOK_NSA, Opt<int32>(1), 2);
		Opt<int32> n = vars.get(VAR_EMAILS_TO_COOK);
		if (n.isSome())
			vars.setNative(VAR_EMAILS_TO_COOK, Opt<int32>(*n + 1), 1);
	}
}

void World::addrKind(byte k) {
	const Common::Array<uint32> *rows, *marks;
	if (!addrTables(h->exe->pc, k, rows, marks))
		return;
	pc.addrKind = k;
	if (k == 'C' || k == 'P' || k == 'T')
		pc.addrTarget = k;
}

Common::Array<uint32> World::addrShown() const {
	switch (pc.addrKind) {
	case 'A': return pc.addrTo;
	case 'B': return pc.addrCc;
	case 'D': return pc.addrPda;
	default: {
		Common::Array<uint32> v;
		for (uint i = 0; i < pc.addrCards.size(); i++)
			v.push_back(pc.addrCards[i].first);
		return v;
	}
	}
}

void World::addrMarkersOff() {
	const Common::Array<uint32> *rows, *marks;
	if (addrTables(h->exe->pc, pc.addrKind, rows, marks))
		for (uint i = 0; i < marks->size(); i++)
			engineEnable((*marks)[i], 0);
}

void World::addrRows() {
	const Common::Array<uint32> *rows, *marks;
	if (!addrTables(h->exe->pc, pc.addrKind, rows, marks))
		return;
	Style style = mailStyle();
	Common::Array<uint32> shown = addrShown();
	uint off = pc.addrOffset;
	for (uint j = 0; j < rows->size(); j++) {
		uint32 row = (*rows)[j];
		if (off + j < shown.size()) {
			uint32 a = shown[off + j];
			bool selected = !marks->empty() && off + j < pc.addrCards.size() && pc.addrCards[off + j].second;
			if (selected)
				engineEnable((*marks)[j], 1);
			pcAssetText(row, a, style);
		} else {
			pcText(row, "", style);
		}
	}
}

void World::addrTakeSelected() {
	Common::Array<uint32> sel;
	for (uint i = 0; i < pc.addrCards.size(); i++)
		if (pc.addrCards[i].second)
			sel.push_back(pc.addrCards[i].first);
	switch (pc.addrTarget) {
	case 'T': pc.addrTo = sel; break;
	case 'C': pc.addrCc = sel; break;
	case 'P': pc.addrPda = sel; break;
	default: break;
	}
}

void World::emailSend(uint32 action) {
	if (pc.addrTo.empty() && pc.addrPda.empty())
		return;
	Common::Array<uint32> rec;
	if (!pc.addrPda.empty()) {
		rec = pc.addrPda;
	} else {
		rec = pc.addrTo;
		for (uint i = 0; i < pc.addrCc.size(); i++)
			if (!contains(pc.addrTo, pc.addrCc[i]))
				rec.push_back(pc.addrCc[i]);
	}
	const Common::Array<uint32> &cards = h->exe->pc.recipients;
	Common::Array<uint> idx;
	for (uint k = 0; k < rec.size(); k++)
		for (uint i = 0; i < cards.size(); i++)
			if (cards[i] == rec[k])
				idx.push_back(i);
	uint32 shown = pc.lastShown;
	Opt<uint32> reaction;
	switch (pc.forward) {
	case 'I': {
		const Common::Array<U32Pair> &t = h->exe->ingReplies;
		for (uint i = 0; i < t.size(); i++)
			if (t[i][0] == shown) {
				reaction = Opt<uint32>(t[i][1]);
				break;
			}
		break;
	}
	case 'M': {
		const Common::Array<U32Pair> &t = h->exe->mediaReplies;
		for (uint i = 0; i < t.size(); i++)
			if (t[i][0] == shown) {
				reaction = Opt<uint32>(t[i][1]);
				break;
			}
		break;
	}
	case 'N':
		noteSend(action, idx);
		break;
	default:
		break;
	}
	if (reaction.isNone())
		return;
	Common::Array<uint32> replies = itemList(*reaction);
	for (uint k = 0; k < idx.size(); k++)
		if (idx[k] < replies.size())
			queueMail(replies[idx[k]]);
}

void World::noteSend(uint32 action, Slice<uint> idx) {
	uint32 shown = pc.lastShown;
	const Common::Array<U32Pair> &t = h->exe->noteReplies;
	Opt<uint32> found;
	for (uint i = 0; i < t.size(); i++)
		if (t[i][0] == shown) {
			found = Opt<uint32>(t[i][1]);
			break;
		}
	if (found.isNone())
		return;
	uint32 reaction = *found;
	Common::Array<uint32> replies = itemList(reaction);
	for (uint k = 0; k < idx.size(); k++) {
		uint i = idx[k];
		const Common::Array<uint32> &recipients = h->exe->pc.recipients;
		bool toCook = i < recipients.size() && recipients[i] == CARD_COOK;
		if (reaction == COOK_NSA_REACTION && toCook) {
			Opt<int32> checked = vars.get(VAR_WONG_CHECKED);
			if (checked.isNone())
				return;
			if (*checked == 1)
				continue;
			doActionList(action, COOK_NSA_POST);
			if (i < replies.size())
				queueMail(replies[i]);
			queueMail(COOK_NSA_EXTRA_MAIL);
		} else if (i < replies.size()) {
			queueMail(replies[i]);
		}
	}
}

void World::mailRedisplay() {
	const Common::Array<U32Row<8> > &table = pc.mailPda ? h->exe->pc.mailRowsPda : h->exe->pc.mailRowsPc;
	if (table.size() != 3)
		return;
	const U32Row<8> &fromItems = table[0], &subjectItems = table[1], &markers = table[2];
	Style style = mailStyle();
	Common::Array<uint32> shown;
	for (uint i = px.mailOffset; i < px.mailShown.size() && shown.size() < 8; i++)
		shown.push_back(px.mailShown[i]);
	for (uint j = 0; j < 8; j++) {
		if (j < shown.size()) {
			uint32 a = shown[j];
			itemTextAsset(fromItems[j]);
			pcSet(pc.texts, fromItems[j], Src::MailLine(a, 0), style);
			itemTextAsset(subjectItems[j]);
			pcSet(pc.texts, subjectItems[j], Src::MailLine(a, 1), style);
			bool read = contains(px.read, a);
			engineEnable(markers[j], (byte)read);
		} else {
			pcText(fromItems[j], "", style);
			pcText(subjectItems[j], "", style);
			engineEnable(markers[j], 0);
		}
	}
}

bool World::pcProc(uint32 action, uint32 trigger, const Common::String &name, Slice<uint32> args) {
	const Rules r = rules;
	const uint n = args.size();
	// H574: SetIItemText's style; the text itself = H176 (+ H573 for kind-0 strings)
	if (name == "SetIItemText" && n >= 7 && r.h574ItemTextStyle) {
		uint32 item = args[0], c = args[2], f = args[3], size = args[4], wrap = args[5], align = args[6];
		Style style;
		style.face = f == 'H' ? kFaceArial : kFaceCourier;
		style.bold = f == 'H';
		style.size = (byte)size;
		style.colour = (byte)c == 'w' ? colour(0) : colour(0x12);
		switch ((byte)align) {
		case 'c': style.align = 0; break;
		case 'r': style.align = 2; break;
		default: style.align = 1; break;
		}
		style.wrap = wrap == 'y';
		retain(pc.styles, [item](const Tup2<uint32, Style> &x) { return x.first != item; });
		pc.styles.push_back(Tup2<uint32, Style>(item, style));
		return false;
	}
	if (name == "ScrollTextInit" && n >= 1 && r.h576TextPanels) {
		uint32 item = args[0];
		// an empty black Courier New panel in the item's rect
		pc.panelItem = Opt<uint32>(item);
		if (r.h791TextScroll) {
			// one main scroller: a new panel replaces the old one
			pc.panels.clear();
			pcSet(pc.panels, item, Src::Str(Common::String()), COURIER14);
			pc.scroll = 0;
		}
		return false;
	}
	// H791: ScrollTextList(item, asset, colour 'b' / 'w' / 'x', face 'H' = Arial bold else Courier New, size): the
	// main scroller in the item's rect with the asset's whole text; it becomes the current panel
	if (name == "ScrollTextList" && n >= 5 && r.h791TextScroll) {
		uint32 item = args[0], asset = args[1], c = args[2], f = args[3], size = args[4];
		Style style;
		style.face = f == 'H' ? kFaceArial : kFaceCourier;
		style.bold = f == 'H';
		style.size = (byte)size;
		style.colour = c == 'w' ? colour(0) : colour(0x12);
		style.align = 1;
		style.wrap = true;
		pc.panelItem = Opt<uint32>(item);
		Src src = asset == 0 ? Src::Str(Common::String()) : Src::Asset(asset);
		pc.panels.clear();
		pcSet(pc.panels, item, src, style);
		pc.scroll = 0;
		return true;
	}
	// H791: the main scroller (one for every text panel): 0 one line up, 1 one line down, 2 a page up, 3 a page down,
	// only while the text is longer than the panel (the front measures it: `scrollMax`, `scrollPage`)
	if (name == "MainScroll" && n >= 1 && r.h791TextScroll && !notesUi.open && pc.panelItem.isSome()) {
		uint32 dir = args[0];
		uint max = pc.scrollMax.unwrapOr(0xffffffffu);
		uint page = MAX<uint>(pc.scrollPage, 1);
		uint s = MIN<uint>(pc.scroll, max);
		if (dir == 0)
			pc.scroll = satSub(s, 1);
		else if (dir == 1)
			pc.scroll = MIN<uint>(satAdd(s, 1), max);
		// H892 / R35: a page up goes to the top when the text's top is at most the view's height less min(line, gap)
		// above it (fo-114 k15: line 5 → 0)
		else if (dir == 2 && r.h892PageUpTop && s <= pc.scrollToTop)
			pc.scroll = 0;
		else if (dir == 2)
			pc.scroll = satSub(s, page);
		else if (dir == 3)
			pc.scroll = MIN<uint>(satAdd(s, page), max);
		else
			pc.scroll = s;
		return true;
	}
	// ---- H790: the media index ----
	if (name == "MediaInit" && r.h790MediaIndex) {
		// nothing to forward, Forward disabled, the caret placed, the field focused
		pc.lastShown = 0;
		engineEnable(MEDIA_FORWARD, 0);
		dev.focus = Opt<uint32>(MEDIA_FIELD);
		return true;
	}
	if (name == "MSKeyPressed" && r.h790MediaIndex) {
		mediaKey(action);
		return true;
	}
	if (name == "MediaSearch" && r.h790MediaIndex) {
		mediaSearch(action);
		return true;
	}
	// ---- H794: SBase ----
	if (name == "SBaseInit" && r.h794Sbase) {
		// no dots, the text emptied, every dot item disabled, the field focused
		pc.sbaseDots = 0;
		pc.sbase.clear();
		const Common::Array<uint32> &dots = h->exe->pc.sbaseDots;
		for (uint i = 0; i < dots.size(); i++)
			engineEnable(dots[i], 0);
		dev.focus = Opt<uint32>(SBASE_FIELD);
		return true;
	}
	if (name == "SBaseKeyPress" && r.h794Sbase) {
		// the key filter (max 31); one more dot shown per added character, one hidden per removed
		if (dev.key.isSome())
			editTyped(pc.sbase, *dev.key, 31);
		Common::Array<uint32> dots = h->exe->pc.sbaseDots;
		uint cnt = charCount(pc.sbase);
		if (cnt < 32 && pc.sbaseDots < cnt) {
			if (pc.sbaseDots < dots.size())
				engineEnable(dots[pc.sbaseDots], 1);
			pc.sbaseDots += 1;
		}
		if (pc.sbaseDots != 0 && cnt < pc.sbaseDots) {
			pc.sbaseDots -= 1;
			if (pc.sbaseDots < dots.size())
				engineEnable(dots[pc.sbaseDots], 0);
		}
		return true;
	}
	// ---- H793: the photo album ----
	if (name == "TakePhoto" && n >= 1 && r.h793PhotoAlbum) {
		uint32 asset = args[0];
		// below 24 photos in the camera, a VCPhoto of the AssetRef's picture is added
		if (pc.camera != CAMERA_MAX && h->has(Cls::ASSET_REF, asset)) {
			pc.photos.push_back(Tup2<uint32, bool>(asset, false));
			pc.photoFrames.resize(pc.photos.size());
			if (pc.camera < CAMERA_MAX)
				pc.camera += 1;
		}
		return true;
	}
	if (name == "PhotoInit" && r.h793PhotoAlbum) {
		photoInit();
		return true;
	}
	if (name == "PhotoDownload" && r.h793PhotoAlbum) {
		photoDownload();
		return true;
	}
	if (name == "PhotoEnlarge" && n >= 1 && r.h793PhotoAlbum) {
		// shown thumbnail i enlarged; Delete usable
		Common::Array<uint> shown = albumShown();
		uint i = args[0];
		if (i < shown.size()) {
			pc.enlarged = Opt<uint>(shown[i]);
			photoDeleteButton(true);
		}
		return true;
	}
	if (name == "PhotoDelete" && r.h793PhotoAlbum) {
		// the enlarged photo leaves the game state; the thumbnails move up one slot
		Opt<uint> e = pc.enlarged.take();
		if (e.isSome()) {
			uint p = *e;
			if (p < pc.photos.size()) {
				pc.photos.remove_at(p);
				if (p < pc.photoFrames.size())
					pc.photoFrames.remove_at(p);
			}
			photoDeleteButton(false);
		}
		return true;
	}
	if (name == "PhotoScroll" && n >= 1 && r.h793PhotoAlbum) {
		// 0: a row up while not at the top; 1: a row down while 20 thumbnails are shown
		if (args[0] == 0)
			pc.photoOffset = satSub(pc.photoOffset, 5);
		else if (albumShown().size() >= 20)
			pc.photoOffset += 5;
		return true;
	}
	if (name == "PhotoClose" && r.h793PhotoAlbum) {
		// the thumbnails removed (the enlarged object stays until the next PhotoInit)
		pc.albumOpen = false;
		return true;
	}
	// ---- H796: forwarding ----
	if (name == "ForwardObject" && n >= 1 && r.h796Forward) {
		forwardObject((byte)args[0]);
		return true;
	}
	if (name == "ScrollTextKill" && r.h576TextPanels) {
		Opt<uint32> i = pc.panelItem.take();
		if (i.isSome()) {
			uint32 it = *i;
			retain(pc.panels, [it](const Tup3<uint32, Src, Style> &x) { return x.first != it; });
		}
		return false;
	}
	if (name == "INGClear" && r.h575Ing) {
		ingClear();
		pcText(ING_MESSAGE, "", COURIER14);
		pcText(ING_FIELD, "", COURIER14);
		pc.ing.clear();
		engineEnable(ING_FORWARD, 0);
		return true;
	}
	if (name == "INGInit" && r.h575Ing) {
		engineEnable(ING_FORWARD, 0);
		pcText(ING_FIELD, "", COURIER14);
		dev.focus = Opt<uint32>(ING_FIELD);
		return true;
	}
	if (name == "INGKeyPressed" && r.h575Ing) {
		ingKey(action);
		return true;
	}
	if (name == "INGSearch" && r.h575Ing) {
		ingSearch(action);
		return true;
	}
	if (name == "INGDisplayCook" && r.h575Ing) {
		ingDisplayCook(action);
		return true;
	}
	if (name == "EmailInit" && n >= 1 && r.h577MailRows && (args[0] == 'C' || args[0] == 'P')) {
		pc.mailPda = args[0] == 'P';
		if (r.h797AddrLists) {
			// every list emptied; the cards = the enabled AssetRefs of 0xb0ff, none selected
			Common::Array<uint32> cards = itemAssets(ADDR_CARDS_ITEM);
			pc.addrCards.clear();
			for (uint i = 0; i < cards.size(); i++)
				pc.addrCards.push_back(Tup2<uint32, bool>(cards[i], false));
			pc.addrTo.clear();
			pc.addrCc.clear();
			pc.addrPda.clear();
			pc.addrKind = 0;
			pc.addrTarget = 0;
		}
		return false;
	}
	// ---- H797: the address lists and EmailSend ----
	if (name == "CreateAddrList" && n >= 1 && r.h797AddrLists) {
		uint32 k = args[0];
		// the target list := the selected cards; Send usable iff To or Cc is not empty
		addrKind((byte)k);
		addrTakeSelected();
		if ((byte)k != 'D') {
			bool any = !(pc.addrTo.empty() && pc.addrCc.empty());
			engineEnable(FWD_SEND, (byte)any);
		}
		return true;
	}
	if (name == "DisplayAddrs" && n >= 1 && r.h797AddrLists) {
		// every card unselected, offset 0, the markers off, the rows shown
		for (uint i = 0; i < pc.addrCards.size(); i++)
			pc.addrCards[i].second = false;
		addrKind((byte)args[0]);
		pc.addrOffset = 0;
		addrMarkersOff();
		addrRows();
		return true;
	}
	if (name == "ScrollAddrs" && n >= 2 && r.h797AddrLists) {
		uint32 dir = args[1];
		// only with more entries than rows; 1 = one down, else one up
		addrKind((byte)args[0]);
		const Common::Array<uint32> *rowsT, *marksT;
		uint rows = addrTables(h->exe->pc, pc.addrKind, rowsT, marksT) ? rowsT->size() : 0;
		uint cnt = addrShown().size();
		if (cnt > rows) {
			uint o = pc.addrOffset;
			Opt<uint> moved;
			if (dir == 1) {
				if (cnt - rows > o)
					moved = Opt<uint>(o + 1);
			} else if (o > 0) {
				moved = Opt<uint>(o - 1);
			}
			if (moved.isSome()) {
				pc.addrOffset = *moved;
				addrMarkersOff();
				addrRows();
			}
		}
		return true;
	}
	if (name == "AddrSelected" && n >= 1 && r.h797AddrLists) {
		uint32 i = args[0];
		// with markers, card offset + i toggles its flag and marker i
		const Common::Array<uint32> *rowsT, *marks;
		if (!addrTables(h->exe->pc, pc.addrKind, rowsT, marks))
			return true;
		uint j = pc.addrOffset + i;
		if (!marks->empty() && j < pc.addrCards.size()) {
			bool on = !pc.addrCards[j].second;
			pc.addrCards[j].second = on;
			if (i < marks->size())
				engineEnable((*marks)[i], (byte)on);
		}
		return true;
	}
	if (name == "AddrSelPDA" && n >= 1 && r.h797AddrLists) {
		// card i selected; the PDA list (the target after DisplayAddrs('P')) := the selected cards; every flag
		// cleared; the PDA compose screen's address row shows the recipient; then the letter's subject / body
		uint i = args[0];
		if (i < pc.addrCards.size()) {
			pc.addrCards[i].second = true;
			uint32 card = pc.addrCards[i].first;
			addrKind('D');
			addrTakeSelected();
			for (uint k = 0; k < pc.addrCards.size(); k++)
				pc.addrCards[k].second = false;
			pc.addrOffset = 0;
			addrRows();
			noteLetter(card);
		}
		return true;
	}
	if (name == "EmailSend" && r.h797AddrLists) {
		emailSend(action);
		return true;
	}
	if (name == "DisplayInBox" && r.h577MailRows) {
		abProc(action, trigger, name, args);
		retain(out, [action](const Out &o) { return !(o.tag == Out::kOutUnimplemented && o.action == action); });
		mailRedisplay();
		return true;
	}
	if (name == "ScrollHeaders" && r.h577MailRows) {
		abProc(action, trigger, name, args);
		retain(out, [action](const Out &o) { return !(o.tag == Out::kOutUnimplemented && o.action == action); });
		if (px.mailShown.size() > 8)
			mailRedisplay();
		return true;
	}
	if (name == "InitEmailRead" && n >= 2 && r.h577MailRows) {
		uint32 item = args[0], var = args[1];
		abProc(action, trigger, name, args);
		// H576: the mail's text in a panel of the item (the three special mails use 0x11c36 / 0x11c39)
		uint32 v = (uint32)vars.get(var).unwrapOr(0);
		bool special = v == 0xf14f || v == 0xf145 || v == 0xfc0f;
		uint32 it = special ? (item == 0xd6a6 ? 0x11c36 : 0x11c39) : item;
		Style style = mailStyle();
		style.wrap = true;
		Src src = v == 0 ? Src::Str(Common::String()) : Src::Asset(v);
		if (r.h791TextScroll)
			pc.panels.clear();
		pcSet(pc.panels, it, src, style);
		pc.lastShown = v;
		if (r.h791TextScroll) {
			pc.panelItem = Opt<uint32>(it);
			pc.scroll = 0;
		}
		return true;
	}
	return false;
}

Opt<Tup2<int32, int32> > World::pcItemPos(uint32 item) const {
	typedef Opt<Tup2<int32, int32> > Pos;
	if (item == LOGIN_CARET && rules.h578Carets) {
		if (dev.focus.isNone())
			return Pos();
		uint32 f = *dev.focus;
		const Tup3<uint32, int32, int32> *b = nullptr;
		for (uint i = 0; i < 2; i++)
			if (LOGIN_CARET_BASE[i].first == f) {
				b = &LOGIN_CARET_BASE[i];
				break;
			}
		if (!b)
			return Pos();
		uint cnt = f == 0xc63b ? charCount(px.user) : charCount(px.pass);
		return cnt < 24 ? Pos(tup(b->second + COURIER14_ADVANCE * (int32)cnt, b->third)) : Pos();
	}
	// H575: (332 + text width, 252) while the text is shorter than 31
	if (item == ING_CARET && rules.h578Carets) {
		uint cnt = charCount(pc.ing);
		return cnt < 31 ? Pos(tup(332 + COURIER14_ADVANCE * (int32)cnt, (int32)252)) : Pos();
	}
	// H790: (377 + text width, 50) while the text is shorter than 26
	if (item == MEDIA_CARET && rules.h790MediaIndex) {
		uint cnt = charCount(pc.media);
		return cnt < 26 ? Pos(tup(377 + COURIER14_ADVANCE * (int32)cnt, (int32)50)) : Pos();
	}
	// H794: (170 + 10 n, 200) while n < 31 (SBaseInit does not move it)
	if (item == SBASE_CARET && rules.h794Sbase) {
		uint cnt = charCount(pc.sbase);
		return cnt < 31 ? Pos(tup(170 + 10 * (int32)cnt, (int32)200)) : Pos();
	}
	return Pos();
}

Arr<Tup2<uint32, Common::String>, 2> World::pcLoginTexts() const {
	Common::String masked;
	uint cnt = charCount(px.pass);
	for (uint i = 0; i < cnt; i++)
		masked += '*';
	return Arr<Tup2<uint32, Common::String>, 2>{Tup2<uint32, Common::String>(0xc67b, px.user),
	                                            Tup2<uint32, Common::String>(0xc68c, masked)};
}

bool World::setLanguageText(uint32 asset, uint32 var) {
	Common::SharedPtr<Common::HashMap<uint32, Common::String> > strings = layoutStrings;
	Opt<Common::String> t = assetStringIn(*this, asset, strings.get());
	if (t.isSome())
		return vars.setText(var, toCp1251(*t));
	return false;
}

} // End of namespace XFiles
