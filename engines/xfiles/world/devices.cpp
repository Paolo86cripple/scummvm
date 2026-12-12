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
#include "xfiles/world/devices.h"
#include "xfiles/world/moviehot.h"
#include "xfiles/world/run.h"
#include "xfiles/world/sched.h"
#include "xfiles/world/world.h"

namespace XFiles {

// The player's devices: PDA / phone inventory clicks, the phone's dialling, the PDA Enable, held objects, the inventory
// panel, the top-right menu object, right click and key focus (H165–H174; static decode of XFiles.exe + HDB data, NOT
// traced — RE_NOTES H165–H174).
//
// - H165 OnIntInvClick(var) (FUN_00467fb0): value 0xe (PDA) and a video on screen → var 0x149d set to 1 plus refusal
//   sound 0x127a8 and the selection cleared; otherwise players / timers paused (no trigger effect). Every value: held
//   object removed, panel hidden (prefs 'H'), selection cleared.
// - H166 phone procedures (PhoneInit, PhoneButton, PhoneClear, PhoneMenuInit, PhoneFlipName, PhoneKeyPress, PhoneSend) and
//   DoActionListID.
// - H167 Enable of the PDA 0x442b: every inventory object removed, PDA first, the other enabled ones rebuilt.
// - H168 DeselectInv with a held object (drops it); H171 On{Binoc,Camera,FLight,Gun,NVision}Click.
// - H169 / H170 / H172 / H174: runner side (`Runner::menuOpen`, the panel, `Runner::rightClick`, `Runner::keyPress`).

namespace {

/** "Inventory_iPDA" value (var 0x165) */
const int32 PDA_VALUE = 0xe;
/** " bDisablePDA" */
const uint32 VAR_DISABLE_PDA = 0x149d;
/** "IFL_bPhoneHasNOTCalledLoneGunmen" */
const uint32 VAR_LONE_GUNMEN = 0xa3f;
/** the phone-book card list item (f44 = cards) */
const uint32 PHONE_CARDS_ITEM = 0xb0fd;
/** H166: the local area code */
const char *const AREA = "206";
/** H166: the refusal recording (index into `Hdb::exe.phoneRefusals`) for a too long, barred or bad number */
const uint BAD_NUMBER = 2;
/** H166: the refusal recording of an unlisted 7 / 10 / 11 character number, by its first digit (a non-digit → 3) */
const uint REFUSAL_BY_FIRST_DIGIT[10] = {2, 1, 2, 0, 2, 2, 3, 2, 3, 3};
/** H166: the refusal recording of an unlisted number of any other length */
const uint INCOMPLETE = 1;
/** the ring (trigger, action list: a random pick of one of three ring sounds) */
const Tup2<uint32, uint32> RING(0x133c4, 0x133c6);
/** the Lone Gunmen's number (text AssetRef) */
const uint32 LONE_GUNMEN = 0x10773;
/** PhoneKeyPress (the original's FUN_004c8340): key → the trigger / action list of the matching key */
const uint32 PHONE_KEYS[10][2] = {
	{0xa90a, 0xa90c},
	{0xa8e6, 0xa8e8},
	{0xa8ea, 0xa8ec},
	{0xa8ee, 0xa8f0},
	{0xa8f2, 0xa8f4},
	{0xa8f6, 0xa8f8},
	{0xa8fa, 0xa8fc},
	{0xa8fe, 0xa900},
	{0xa902, 0xa904},
	{0xa906, 0xa908},
};
const Tup2<uint32, uint32> PHONE_SEND(0xdf53, 0xdf54);
/** held-object types of the tool procedures (H171) */
struct HeldTool {
	const char *name;
	byte typ;
};
const HeldTool HELD_TOOLS[6] = {
	{"OnInvClick", 0}, {"OnBinocClick", 1}, {"OnCameraClick", 2}, {"OnFLightClick", 3}, {"OnNVisionClick", 4}, {"OnGunClick", 7},
};

/** Rust `{:#x}` */
Common::String hex(uint32 v) {
	return Common::String::format("0x%x", v);
}

/** Rust `str::parse::<u32>()` / `<usize>()` of the bytes [p, p + n): optional '+', decimal digits, no overflow of `max`. */
bool parseUint(const byte *p, uint n, uint64 max, uint64 &out) {
	uint i = 0;
	if (n > 0 && p[0] == '+')
		i = 1;
	if (i >= n)
		return false;
	uint64 v = 0;
	for (; i < n; i++) {
		if (p[i] < '0' || p[i] > '9')
			return false;
		const uint64 d = p[i] - '0';
		if (v > (max - d) / 10)
			return false;
		v = v * 10 + d;
	}
	out = v;
	return true;
}

/** Rust `String::from_utf8_lossy`: each maximal invalid subpart becomes U+FFFD. */
Common::String utf8Lossy(const byte *p, uint n) {
	Common::String s;
	uint i = 0;
	while (i < n) {
		const byte b = p[i];
		if (b < 0x80) {
			s += (char)b;
			i++;
			continue;
		}
		uint need;
		byte lo = 0x80, hi = 0xbf;
		if (b >= 0xc2 && b <= 0xdf) {
			need = 1;
		} else if (b >= 0xe0 && b <= 0xef) {
			need = 2;
			if (b == 0xe0)
				lo = 0xa0;
			else if (b == 0xed)
				hi = 0x9f;
		} else if (b >= 0xf0 && b <= 0xf4) {
			need = 3;
			if (b == 0xf0)
				lo = 0x90;
			else if (b == 0xf4)
				hi = 0x8f;
		} else {
			s += "\xef\xbf\xbd";
			i++;
			continue;
		}
		uint k = 1;
		bool ok = true;
		for (; k <= need; k++) {
			if (i + k >= n) {
				ok = false;
				break;
			}
			const byte c = p[i + k];
			const byte l = k == 1 ? lo : 0x80, u = k == 1 ? hi : 0xbf;
			if (c < l || c > u) {
				ok = false;
				break;
			}
		}
		if (ok) {
			for (uint j = 0; j <= need; j++)
				s += (char)p[i + j];
			i += need + 1;
		} else {
			s += "\xef\xbf\xbd";
			i += k; // the lead byte and the valid continuation bytes before the bad one
		}
	}
	return s;
}

/** Rust `s.chars().count()` of a (valid) UTF-8 string */
uint charCount(const Common::String &s) {
	uint n = 0;
	for (uint i = 0; i < s.size(); i++)
		if (((byte)s[i] & 0xc0) != 0x80)
			n++;
	return n;
}

/** The last `n` characters of `s` (all of it when shorter). */
Common::String right(const Common::String &s, uint n) {
	const uint skip = satSub(charCount(s), n);
	uint chars = 0, i = 0;
	for (; i < s.size(); i++) {
		if (((byte)s[i] & 0xc0) != 0x80) {
			if (chars == skip)
				break;
			chars++;
		}
	}
	return Common::String(s.c_str() + i);
}

bool startsWith(const Common::String &s, const Common::String &p) {
	return s.size() >= p.size() && !memcmp(s.c_str(), p.c_str(), p.size());
}

bool endsWith(const Common::String &s, const Common::String &p) {
	return s.size() >= p.size() && !memcmp(s.c_str() + s.size() - p.size(), p.c_str(), p.size());
}

bool inside(const Arr<int16, 4> &r, int32 x, int32 y) {
	return x >= (int32)r[0] && x < (int32)r[2] && y >= (int32)r[1] && y < (int32)r[3];
}

const char *menuChoiceName(MenuChoice c) {
	switch (c) {
	case kMenuNew:
		return "New";
	case kMenuLoad:
		return "Load";
	case kMenuSave:
		return "Save";
	case kMenuResume:
		return "Resume";
	case kMenuOptions:
		return "Options";
	case kMenuHelp:
		return "Help";
	case kMenuQuit:
	default:
		return "Quit";
	}
}

} // End of anonymous namespace

byte binocKind(Opt<int32> special) {
	if (special.isNone())
		return 0;
	switch (*special) {
	case 0x4cc:
	case 0x4d4:
	case 0x14953:
		return 1;
	case 1:
	case 0x1ec6:
	case 0x1ec7:
	case 0x4ce8:
	case 0x11436:
	case 0x4ce4:
	case 0x11438:
	case 0x4cec:
	case 0x118ea:
	case 0x5bbe:
	case 0x11432:
		return 2;
	default:
		return 0;
	}
}

Common::Array<Common::String> phoneNumbers(const World &w) {
	Common::Array<uint32> ids;
	for (uint i = 0; i < w.h->exe->phones.size(); i++)
		ids.push_back(w.h->exe->phones[i][0]);
	ids.push_back(LONE_GUNMEN);
	Common::Array<Common::String> res;
	for (uint i = 0; i < ids.size(); i++) {
		Opt<Common::String> t = assetText(w, ids[i]);
		if (t.isSome())
			res.push_back(*t);
	}
	return res;
}

Opt<Common::String> assetText(const World &w, uint32 asset) {
	return assetTextIn(w, asset, w.langStrings.get());
}

Opt<Common::String> assetTextIn(const World &w, uint32 asset, const Common::HashMap<uint32, Common::String> *strings) {
	Opt<Record> r = w.h->read(Cls::ASSET_REF, asset);
	if (r.isNone())
		return Opt<Common::String>();
	if ((r->u32("f40") & 7) == 0 && w.rules.h260LoginText) {
		// H260: Pascal strings (resource type, id); type "6" = RT_STRING of XfilesT.dll
		Opt<BlobRef> br = r->blob("asset");
		if (br.isNone())
			return Opt<Common::String>();
		const byte *b = w.h->blobBytes(*br);
		if (!b)
			return Opt<Common::String>();
		const uint64 blen = br->len;
		if (blen < 1)
			return Opt<Common::String>();
		const uint64 n1 = b[0];
		if (1 + n1 > blen)
			return Opt<Common::String>();
		// the type must be valid UTF-8 (std::str::from_utf8); only "6" is used below, so any other bytes give None
		const bool ty6 = n1 == 1 && b[1] == '6';
		if (1 + n1 >= blen)
			return Opt<Common::String>();
		const uint64 n2 = b[1 + n1];
		if (2 + n1 + n2 > blen)
			return Opt<Common::String>();
		uint64 id;
		if (!parseUint(b + 2 + n1, (uint)n2, 0xffffffffu, id))
			return Opt<Common::String>();
		// H1836: the game language's string table first (same ids as the HDB's)
		if (!ty6)
			return Opt<Common::String>();
		if (strings && strings->contains((uint32)id))
			return Opt<Common::String>(strings->getVal((uint32)id));
		if (w.h->resStrings.contains((uint32)id))
			return Opt<Common::String>(w.h->resStrings.getVal((uint32)id));
		return Opt<Common::String>();
	}
	if ((r->u32("f40") & 7) != 4)
		return Opt<Common::String>();
	Opt<BlobRef> br = r->blob("asset");
	if (br.isNone())
		return Opt<Common::String>();
	const byte *b = w.h->blobBytes(*br);
	if (!b)
		return Opt<Common::String>();
	const uint64 blen = br->len;
	if (blen < 1)
		return Opt<Common::String>();
	const uint64 n = b[0];
	if (1 + n > blen)
		return Opt<Common::String>();
	uint64 len;
	if (!parseUint(b + 1, (uint)n, ~(uint64)0, len))
		return Opt<Common::String>();
	if (len > blen || 1 + n + len > blen)
		return Opt<Common::String>();
	return Opt<Common::String>(utf8Lossy(b + 1 + n, (uint)len));
}

Dialled dial(Slice<Tup3<uint32, uint32, uint32> > book, const Common::String &number, FnRef<Common::String(uint32)> text, bool loneGunmenOk) {
	const uint len = charCount(number);
	if (len > 11)
		return Dialled::TooLong();
	if (len == 10 && !startsWith(number, AREA))
		return Dialled::LongDistance();
	if (!loneGunmenOk && number == text(LONE_GUNMEN))
		return Dialled::Barred();
	// exact, or a local number: the last 7 characters of an entry in the local area
	auto reaches = [&](const Common::String &entry) {
		return entry == number || (len == 7 && startsWith(entry, AREA) && endsWith(entry, number));
	};
	for (uint i = 0; i < book.size(); i++)
		if (reaches(text(book[i].first)))
			return Dialled::Listed(book[i].second, book[i].third);
	if (!(len == 7 || len == 10 || len == 11))
		return Dialled::Unlisted(INCOMPLETE);
	const bool digit = !number.empty() && number[0] >= '0' && number[0] <= '9';
	return Dialled::Unlisted(digit ? REFUSAL_BY_FIRST_DIGIT[number[0] - '0'] : 3);
}

bool World::inventoryHides() const {
	return vars.get(VAR_PREF_INVENTORY) == Opt<int32>((int32)'H');
}

void World::devFired(uint32 owner, byte ev) {
	if (!h->has(Cls::INVENTORY, owner))
		return;
	switch (ev) {
	case Event::ACTIVATION:
		retain(dev.invActive, [&](uint32 o) { return o != owner; });
		dev.invActive.push_back(owner);
		break;
	case Event::DEACTIVATION:
		retain(dev.invActive, [&](uint32 o) { return o != owner; });
		retain(invAssets, [&](const Tup2<uint32, Common::Array<uint32> > &x) { return x.first != owner; }); // H1181
		break;
	default:
		break;
	}
}

void World::doActionList(uint32 action, Tup2<uint32, uint32> triggerAl) {
	const uint32 trigger = triggerAl.first, al = triggerAl.second;
	const Common::Array<uint32> acts = h->listOf(Cls::ACTION_LIST, al);
	for (uint i = 0; i < acts.size(); i++)
		post(Msg(acts[i], trigger), PostSrc::Proc(action));
}

void World::itemShowAsset(uint32 item, uint32 asset) {
	Tup2<uint32, Opt<uint32> > *slot = nullptr;
	for (uint i = 0; i < _layouts.size() && !slot; i++)
		for (uint k = 0; k < _layouts[i].second.size(); k++)
			if (_layouts[i].second[k].first == item) {
				slot = &_layouts[i].second[k];
				break;
			}
	if (!slot)
		return;
	const Opt<uint32> old = slot->second;
	if (old == Opt<uint32>(asset))
		return;
	slot->second = Opt<uint32>(asset);
	const Opt<uint32> tl = triggerListOf(asset);
	out.push_back(Out::Reg(asset, tl, RegCause::ObjectAsset(item)));
	if (old.isSome())
		out.push_back(Out::Fire(*old, Event::DEACTIVATION));
	out.push_back(Out::Fire(asset, Event::ACTIVATION));
}

void World::phoneCard() {
	if (dev.cardIndex >= dev.cards.size())
		return;
	const uint32 card = dev.cards[dev.cardIndex];
	dev.cardShown = true;
	itemShowAsset(PHONE_DISPLAY, card);
	dev.number = right(assetText(*this, card).unwrapOr(Common::String()), 10);
}

bool World::heldDrop() {
	const Opt<byte> typ = dev.held.take();
	if (typ.isNone())
		return false;
	if (rules.h362DropResetsInvVar)
		inventoryValueReset();
	if (*typ == 1)
		binocViewSwap(0, false);
	return true;
}

bool World::binocViewSwap(uint32 action, bool on) {
	if (!rules.h1420BinocViewSwap)
		return false;
	if (viewSpecialVar.isNone())
		return false;
	const Opt<int32> ov = vars.get(*viewSpecialVar);
	if (ov.isNone())
		return false;
	Tup2<uint32, uint32> pair;
	switch (*ov) {
	case 0x4cc:
	case 0x4d4:
	case 0x14953:
	case 1:
		return true;
	case 0x1ec6:
	case 0x1ec7:
		pair = Tup2<uint32, uint32>(0x1ec7, 0x1ec6);
		break;
	case 0x4ce8:
	case 0x11436:
		pair = Tup2<uint32, uint32>(0x4ce8, 0x11436);
		break;
	case 0x4ce4:
	case 0x11438:
		pair = Tup2<uint32, uint32>(0x4ce4, 0x11438);
		break;
	case 0x4cec:
	case 0x118ea:
		pair = Tup2<uint32, uint32>(0x4cec, 0x118ea);
		break;
	case 0x5bbe:
	case 0x11432: {
		const uint32 from = on ? 0x5bbe : 0x11432, to = on ? 0x11432 : 0x5bbe;
		out.push_back(Out::Unimplemented(action, Common::String::format("H1420: binocular player swap %s \xe2\x86\x92 %s not modelled",
		                                                                hex(from).c_str(), hex(to).c_str())));
		return true;
	}
	default:
		return false;
	}
	const uint32 nw = on ? pair.second : pair.first;
	if (background.isSome()) {
		const uint32 old = *background;
		const Tup2<uint32, byte> steps[2] = {Tup2<uint32, byte>(old, 0), Tup2<uint32, byte>(nw, 1)};
		for (uint i = 0; i < 2; i++) {
			engineEnables.push_back(Tup3<uint32, uint32, byte>(Cls::ASSET_REF, steps[i].first, steps[i].second));
			post(Msg(0, 0), PostSrc::Engine());
		}
	}
	return true;
}

bool World::deviceProc(uint32 action, const Common::String &name, Slice<uint32> args) {
	const Rules r = rules;
	const HeldTool *tool = nullptr;
	for (uint i = 0; i < 6; i++)
		if (name == HELD_TOOLS[i].name) {
			tool = &HELD_TOOLS[i];
			break;
		}
	if (name == "OnIntInvClick" && args.size() >= 1 && r.h165OnIntInvClick) {
		// H165
		const uint32 var = args[0];
		const Opt<int32> ov = vars.get(var);
		if (ov.isNone()) {
			out.push_back(Out::Unimplemented(action, Common::String::format("H165: OnIntInvClick value of %s unknown", hex(var).c_str())));
			return true;
		}
		if (*ov == PDA_VALUE) {
			if (dev.videoVisible) {
				vars.setNative(VAR_DISABLE_PDA, Opt<int32>(1), 2);
				out.push_back(Out::Unimplemented(action, "H165: PDA refused \xe2\x80\x94 sound 0x127a8 (modal) not modelled"));
				dev.requests.push_back(DevReq::Deselect());
				return true;
			}
			if (r.h890TimerPause) {
				// H890 / C98: every timer paused, the PDA's pause remembered
				dev.requests.push_back(DevReq::TimersPause());
				dev.pdaPaused = true;
				out.push_back(Out::Unimplemented(action, "H165: players paused (not modelled)"));
			} else {
				out.push_back(Out::Unimplemented(action, "H165: players / timers paused (not modelled)"));
			}
		}
		heldDrop(); // H362 / H1420: the held object's Deactivation
		if (r.h200DeselectBeforePanelHide) {
			// H200: the deselect runs at once, the panel's state 0 is a queued command (fo-037 175.06 → 175.74)
			dev.requests.push_back(DevReq::Deselect());
		}
		if (inventoryHides())
			dev.requests.push_back(DevReq::PanelHide());
		if (!r.h200DeselectBeforePanelHide)
			dev.requests.push_back(DevReq::Deselect());
		return true;
	}
	if (args.size() >= 1 && r.h171HeldTools && tool) {
		// H153 / H171 (the original's OnInvClick, FUN_0049b410): the variable takes the value if it differs; the old
		// held object goes, a new one (type by procedure) exists iff a value is held
		const uint32 var = args[0];
		const byte typ = tool->typ;
		const Opt<int32> ov = vars.get(var);
		if (currInvVar.isNone() || ov.isNone())
			return true;
		const uint32 cur = *currInvVar;
		if (vars.get(cur) != ov) {
			// H1772 / H1773: the overlay by RegViewSpecial's value before the selection changes anything
			const Opt<int32> special = viewSpecialVar.isSome() ? vars.get(*viewSpecialVar) : Opt<int32>();
			bool overlay;
			switch (typ) {
			case 1:
				overlay = binocKind(special) == 0;
				break;
			case 2:
				overlay = special != Opt<int32>(1);
				break;
			default:
				overlay = true;
				break;
			}
			// H1420: the View switch (mode 1) first (OnBinocClick only); a handled View skips H451's comment
			const bool swapped = typ == 1 && binocViewSwap(action, true);
			onInvClick(var);
			if (inventoryHides())
				dev.requests.push_back(DevReq::PanelHide()); // prefs 'H': panel state 0
			dev.held = inventoryHeld() ? Opt<byte>(typ) : Opt<byte>();
			dev.heldOverlay = overlay;
			// H451: the tool comment at the end of OnBinocClick / OnCameraClick / OnFLightClick / OnNVisionClick;
			// OnCameraClick: no comment when iCurrViewSpecial = 1
			const bool cameraQuiet = typ == 2 && special == Opt<int32>(1);
			if (r.h451ToolComment && typ >= 1 && typ <= 4 && !swapped && !cameraQuiet) {
				const Opt<Tup2<uint32, uint32> > tc = toolComment(inventoryValue());
				if (tc.isSome())
					dev.requests.push_back(DevReq::ToolComment(tc->first, tc->second));
			}
		}
		return true;
	}
	if (name == "DeselectInv" && args.size() >= 1 && r.h168DeselectHeld) {
		// H168: only with a held object
		if (dev.held.isSome())
			dev.requests.push_back(DevReq::DeselectIf(args[0]));
		return true;
	}
	if (name == "SetIItemFocus" && args.size() >= 1 && r.h174KeyFocus) {
		// H174: keyboard focus (H95 keeps its no-op arm)
		dev.focus = Opt<uint32>(args[0]);
		return false;
	}
	if (name == "PhoneInit" && r.h166Phone) {
		// H166 PhoneInit: empty display text, number cleared, tone players (not modelled)
		itemTextAsset(PHONE_DISPLAY);
		dev.number.clear();
		return true;
	}
	if (name == "PhoneButton" && args.size() >= 3 && r.h166Phone) {
		// H166 PhoneButton
		const uint32 c = args[0], item = args[2];
		const Opt<int32> ov = vars.get(c);
		if (ov.isSome()) {
			const byte d = (byte)*ov;
			if (d >= '0' && d <= '9') {
				if (charCount(dev.number) < 13 || dev.cardShown) {
					if (dev.cardShown) {
						dev.cardShown = false;
						dev.number.clear();
					}
					dev.number += (char)d;
					itemTextAsset(PHONE_DISPLAY);
				}
			}
		}
		if (item != 0) {
			// the key's "pressed" picture item disabled — 100 ms later in the original (H201: at the queue's back)
			engineEnables.push_back(Tup3<uint32, uint32, byte>(Cls::INTERFACE_ITEM, item, 0));
			if (r.h201PhoneKeyPostBack)
				postBack(Msg(0, 0), PostSrc::Engine());
			else
				post(Msg(0, 0), PostSrc::Engine());
		}
		return true;
	}
	if (name == "PhoneClear" && r.h166Phone) {
		// H166 PhoneClear
		itemTextAsset(PHONE_DISPLAY);
		dev.number.clear();
		return true;
	}
	if (name == "PhoneMenuInit" && r.h166Phone) {
		// H166 PhoneMenuInit: the phone-book cards = enabled AssetRefs of item 0xb0fd's f44
		Opt<Record> ir = h->read(Cls::INTERFACE_ITEM, PHONE_CARDS_ITEM);
		const uint32 list = ir.isSome() ? ir->u32("f44") : 0;
		const Common::Array<uint32> all = list == 0 ? Common::Array<uint32>() : h->listOf(Cls::ASSET_REF_LIST, list);
		Common::Array<uint32> cards;
		for (uint i = 0; i < all.size(); i++)
			if (isEnabled(Cls::ASSET_REF, all[i]))
				cards.push_back(all[i]);
		dev.cards = cards;
		if (dev.cards.empty()) {
			itemTextAsset(PHONE_DISPLAY);
			dev.number.clear();
		} else {
			dev.cardIndex %= dev.cards.size();
			phoneCard();
		}
		return true;
	}
	if (name == "PhoneFlipName" && args.size() >= 1 && r.h166Phone) {
		// H166 PhoneFlipName
		const uint32 dir = args[0];
		const uint n = dev.cards.size();
		if (dev.cardShown && n > 1) {
			dev.cardIndex = dir == 0 ? (dev.cardIndex + 1) % n : (dev.cardIndex + n - 1) % n;
			phoneCard();
		}
		return true;
	}
	if (name == "PhoneKeyPress" && r.h166Phone) {
		// H166 PhoneKeyPress: the key of the current key event (H174)
		if (dev.key.isNone()) {
			out.push_back(Out::Unimplemented(action, "H166: PhoneKeyPress without a key"));
		} else {
			const uint32 k = *dev.key;
			if (k == 0xd)
				doActionList(action, PHONE_SEND);
			else if ((k >= 0x30 && k <= 0x39) || (k >= 0x60 && k <= 0x69))
				doActionList(action, Tup2<uint32, uint32>(PHONE_KEYS[k & 0xf][0], PHONE_KEYS[k & 0xf][1]));
		}
		return true;
	}
	if (name == "PhoneSend" && args.size() >= 3 && r.h166Phone) {
		// H166: the dialled number calls, rings or plays a refusal recording
		const uint32 tvar = args[1], alvar = args[2];
		const int32 nodeV = nodeVars.first.isSome() ? vars.get(*nodeVars.first).unwrapOr(0) : 0;
		const Opt<int32> lg = vars.get(VAR_LONE_GUNMEN);
		const bool loneGunmenOk = nodeV >= 2 && lg.isSome() && *lg != 0;
		const ExeTables &exe = *h->exe;
		auto text = [&](uint32 a) { return assetText(*this, a).unwrapOr(Common::String()); };
		auto refusal = [&](uint i) {
			if (i < exe.phoneRefusals.size())
				return Opt<Tup2<uint32, uint32> >(Tup2<uint32, uint32>(exe.phoneRefusals[i][0], exe.phoneRefusals[i][1]));
			return Opt<Tup2<uint32, uint32> >();
		};
		Common::Array<Tup3<uint32, uint32, uint32> > book;
		for (uint i = 0; i < exe.phones.size(); i++)
			book.push_back(Tup3<uint32, uint32, uint32>(exe.phones[i][0], exe.phones[i][1], exe.phones[i][2]));
		const Dialled d = dial(book, dev.number, text, loneGunmenOk);
		Opt<Tup2<uint32, uint32> > p;
		switch (d.tag) {
		case Dialled::kDialTooLong:
		case Dialled::kDialBarred:
			p = refusal(BAD_NUMBER);
			break;
		case Dialled::kDialLongDistance:
			if (exe.phoneLongDistance.isSome())
				p = Opt<Tup2<uint32, uint32> >(Tup2<uint32, uint32>((*exe.phoneLongDistance)[0], (*exe.phoneLongDistance)[1]));
			break;
		case Dialled::kDialUnlisted:
			p = refusal(d.index);
			break;
		case Dialled::kDialListed:
		default: {
			const Tup2<uint32, uint32> writes[2] = {Tup2<uint32, uint32>(tvar, d.trigger), Tup2<uint32, uint32>(alvar, d.list)};
			for (uint i = 0; i < 2; i++) {
				const uint32 var = writes[i].first, v = writes[i].second;
				if (vars.get(var) != Opt<int32>((int32)v))
					vars.setNative(var, Opt<int32>((int32)v), 1);
			}
			p = Opt<Tup2<uint32, uint32> >(RING);
			break;
		}
		}
		if (p.isSome())
			doActionList(action, *p);
		return true;
	}
	if (name == "DoActionListID" && args.size() >= 2 && r.h166Phone) {
		// H166: DoActionList(value of a, value of b)
		const Opt<int32> t = vars.get(args[0]), al = vars.get(args[1]);
		if (t.isSome() && al.isSome())
			doActionList(action, Tup2<uint32, uint32>((uint32)*t, (uint32)*al));
		else
			out.push_back(Out::Unimplemented(action, "H166: DoActionListID values unknown"));
		return true;
	}
	if (name == "PhoneDestroy" && r.h166Phone)
		return true;
	return false;
}

void World::pdaEnable(uint32 action) {
	heldDrop(); // H362 / H1420
	const Common::Array<uint32> taken = dev.invActive;
	dev.invActive.clear();
	for (uint i = 0; i < taken.size(); i++)
		out.push_back(Out::Fire(taken[i], Event::DEACTIVATION));
	Common::Array<uint32> ids;
	ids.push_back(PDA);
	const Common::Array<uint32> en = enabledOf(Cls::INVENTORY);
	for (uint i = 0; i < en.size(); i++)
		if (en[i] != PDA)
			ids.push_back(en[i]);
	for (uint i = 0; i < ids.size(); i++) {
		const uint32 id = ids[i];
		const Opt<uint32> tl = triggerListOf(id);
		out.push_back(Out::Reg(id, tl, RegCause::InventoryEnable(action)));
		pendingChildren.push_back(id);
		out.push_back(Out::Fire(id, Event::ACTIVATION));
	}
	if (inventoryHides())
		dev.requests.push_back(DevReq::PanelHide());
}

void World::inventoryDeselect(Opt<uint32> old, FnRef<bool(uint32)> exists) {
	uint32 oc = 0;
	if (old.isSome()) {
		Opt<Record> r = h->read(Cls::INVENTORY, *old);
		if (r.isSome())
			oc = r->u32("f38");
	}
	if (oc != 0 && exists(oc))
		cursorDeact(oc, exists);
}

// ---- Runner (devices.rs) ----

void Runner::deviceRequests() {
	const Common::Array<DevReq> reqs = w.dev.requests;
	w.dev.requests.clear();
	for (uint i = 0; i < reqs.size(); i++) {
		const DevReq &req = reqs[i];
		switch (req.tag) {
		case DevReq::kDevDeselect:
			deselect();
			break;
		case DevReq::kDevDeselectIf:
			if (req.item == 0 || invSelected == Opt<uint32>(req.item))
				dropHeld();
			break;
		case DevReq::kDevPanelHide:
			panelSet(false);
			break;
		case DevReq::kDevToolComment:
			toolCommentAt = Opt<Tup3<uint64, uint32, uint32> >(Tup3<uint64, uint32, uint32>(now + 2000, req.asset, req.charView));
			break;
		case DevReq::kDevGunShotThenPlayer:
			if (!gunShotStart(Opt<Cmd>(Cmd::Player(req.asset))))
				post(Cmd::Player(req.asset));
			break;
		case DevReq::kDevReselectHeld:
			if (invSelected.isSome() && w.dev.held.isSome())
				selectInv(*invSelected);
			break;
		case DevReq::kDevSelectInv:
			selectInv(req.item);
			break;
		case DevReq::kDevTimersPause:
			timersPause();
			break;
		default:
			break;
		}
	}
}

void Runner::selectInv(uint32 item) {
	dropHeld();
	panelSet(true);
	if (invSelected != Opt<uint32>(item) && contains(active, item))
		post(Cmd::InvClick(item));
}

bool Runner::dropHeld() {
	if (w.dev.held.isNone())
		return false;
	if (invSelected.isSome()) {
		const uint32 item = *invSelected;
		if (w.rules.h361PanelRollInDrop && w.inventoryHides() && !invPanel)
			iconBars.remove(item);
	}
	w.heldDrop(); // H362 / H1420
	deselect();
	return true;
}

void Runner::deselect() {
	const Opt<uint32> old = invSelected.take();
	const Common::Array<uint32> act = active;
	w.inventoryDeselect(old, [&](uint32 o) { return contains(act, o); });
}

void Runner::panelSet(bool shown) {
	if (!w.rules.h170InvPanel || invPanel == shown)
		return;
	invPanel = shown;
	Common::Array<uint32> inv;
	for (uint i = 0; i < active.size(); i++)
		if (w.h->has(Cls::INVENTORY, active[i]))
			inv.push_back(active[i]);
	for (uint i = 0; i < inv.size(); i++) {
		const uint32 o = inv[i];
		if (shown)
			placeIcon(o);
		else if (invSelected != Opt<uint32>(o))
			iconBars.remove(o);
	}
}

bool Runner::panelActivation(uint32 owner) {
	if (!w.rules.h170InvPanel || !w.inventoryHides() || !w.h->has(Cls::INVENTORY, owner))
		return false;
	const bool enabled = invEnabled.contains(owner);
	invEnabled.erase(owner);
	if (invPanel)
		return false;
	if (enabled) {
		panelSet(true); // places every active inventory object, this one included
		panelHideAt = Opt<uint64>(now + 1000);
	}
	return true;
}

void Runner::panelTick() {
	if (panelHideAt.isSome() && *panelHideAt <= now) {
		panelHideAt.reset();
		panelSet(false);
	}
}

void Runner::toolCommentTick() {
	if (toolCommentAt.isSome() && toolCommentAt->first <= now) {
		const uint32 a = toolCommentAt->second, cv = toolCommentAt->third;
		toolCommentAt.reset();
		w.queueCharViewPlayer(a, cv);
		pushBack(Cmd::Player(a));
	}
}

Opt<Clickable> Runner::gunClickable() const {
	if (w.rules.h450GunViewClick && w.dev.held == Opt<byte>(7))
		return Opt<Clickable>(Clickable(GUN_OWNER, 0, Arr<int16, 4>{0, 90, 640, 330}, 0));
	return Opt<Clickable>();
}

Opt<Clickable> Runner::cameraClickable() const {
	if (w.rules.h2170HeldCameraClick && w.dev.held == Opt<byte>(2))
		return Opt<Clickable>(Clickable(CAMERA_OWNER, 0, Arr<int16, 4>{20, 90, 620, 330}, 0));
	return Opt<Clickable>();
}

void Runner::cameraClick() {
	const Tup2<int32, int32> at = lastHit.get().unwrapOr(Tup2<int32, int32>(320, 210));
	Common::Array<uint32> ex;
	for (uint i = 0; i < active.size(); i++)
		if (w.h->has(Cls::EXPLORABLE, active[i]))
			ex.push_back(active[i]);
	// C306: the video under the viewfinder — the playing one, else the View's looping background — and its position
	auto video = [&](uint32 a) {
		const Opt<Tup2<bool, bool> > m = mediaInputsH51(*w.h, a);
		return m.isSome() && m->first;
	};
	Opt<uint32> ua = videoPlaying();
	if (ua.isNone() && background.isSome() && video(*background))
		ua = background;
	Opt<Tup2<uint32, uint64> > under;
	if (ua.isSome()) {
		const uint64 st = movieStart.contains(*ua) ? movieStart.getVal(*ua) : now;
		under = Opt<Tup2<uint32, uint64> >(Tup2<uint32, uint64>(*ua, satSub64(now, st)));
	}
	const Common::Array<uint32> owners = w.cameraShot(at, ex, under);
	for (uint i = 0; i < owners.size(); i++)
		pushBack(Cmd::Fire(owners[i], Event::MOUSE_CLICK));
}

Opt<Clickable> Runner::videoPlayerClickable() const {
	if (!w.rules.h452VideoPlayerHit)
		return Opt<Clickable>();
	bool video = false;
	const Common::Array<uint32> st = started();
	for (uint i = 0; i < st.size(); i++) {
		const Opt<Tup2<bool, bool> > m = mediaInputsH51(*w.h, st[i]);
		if (m.isSome() && m->first) {
			video = true;
			break;
		}
	}
	// H1901: the band's full width (the nav-hotspots at the screen edges covered too)
	const Arr<int16, 4> rect = w.rules.h1901VideoBandFullWidth ? Arr<int16, 4>{0, 90, 640, 330} : Arr<int16, 4>{20, 90, 620, 330};
	if (video)
		return Opt<Clickable>(Clickable(VIDEO_OWNER, 0, rect, 0));
	return Opt<Clickable>();
}

Common::Array<Clickable> Runner::engineClickables() const {
	Common::Array<Clickable> v;
	if (w.rules.h170InvPanel && w.inventoryHides())
		v.push_back(Clickable(PANEL_OWNER, 0, PANEL_RECT, 0));
	if (w.rules.h169GameMenu)
		v.push_back(Clickable(MENU_OWNER, 0, MENU_RECT, 0));
	return v;
}

Opt<Clickable> Runner::hoverAt(int32 x, int32 y) {
	const bool entered = inside(PANEL_RECT, x, y) && !(lastHover.isSome() && inside(PANEL_RECT, lastHover->first, lastHover->second));
	lastHover = Opt<Tup2<int32, int32> >(Tup2<int32, int32>(x, y));
	const bool dropped = w.rules.h361PanelRollInDrop && entered && w.inventoryHeld() && dropHeld();
	Opt<Clickable> c = hit(x, y);
	if (w.rules.h170InvPanel && w.inventoryHides()) {
		// H361: the panel shows only for a Roll Into whose previous point lies outside the strip
		const bool entryOk = entered || !w.rules.h361PanelRollInDrop;
		if (c.isSome() && c->owner == PANEL_OWNER && entryOk) {
			panelSet(true);
			panelHideAt.reset();
			if (dropped)
				c = hit(x, y);
		} else if (!inside(PANEL_RECT, x, y)) {
			panelSet(false);
		}
	}
	Opt<uint32> owner;
	if (c.isSome()) {
		const uint32 o = c->owner;
		if (o != PANEL_OWNER && o != MENU_OWNER && o != GUN_OWNER && o != VIDEO_OWNER && o != CAMERA_OWNER && !isMovieHot(o))
			owner = Opt<uint32>(o);
	}
	hover(owner);
	return c;
}

bool Runner::engineClick(uint32 owner) {
	if (movieHotEngineClick(owner))
		return true; // H1281 / H1282
	switch (owner) {
	case PANEL_OWNER:
		return true; // swallowed
	case VIDEO_OWNER:
		return true; // H452: swallowed like the panel's click
	case CAMERA_OWNER:
		cameraClick(); // H2170
		return true;
	case GUN_OWNER:
		pushBack(Cmd::GunClick()); // H450
		return true;
	case MENU_OWNER:
		openMenu();
		log.push_back("H169: in-game menu opened (kind 0x1a)");
		return true;
	default:
		return false;
	}
}

void Runner::openMenu() {
	dropHeld();
	menuOpen = true;
}

bool Runner::gamePaused() const {
	return menuOpen || menuScreenUp();
}

bool Runner::menuScreenUp() const {
	if (!(w.rules.h2340MenuScreenPauses && menuScreen && !menuOpen))
		return false;
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = w.layouts();
	for (uint i = 0; i < ls.size(); i++)
		if (MENU_SCREENS.contains(ls[i].first))
			return true;
	return false;
}

void Runner::menuChoose(MenuChoice c) {
	const bool wasOpen = menuOpen;
	menuOpen = false;
	if (!wasOpen)
		return;
	// H2340: these screens show over the live menu (the game stays paused under them)
	menuScreen = c == kMenuSave || c == kMenuLoad || c == kMenuOptions || c == kMenuHelp;
	switch (c) {
	case kMenuSave:
		w.menuScreen(0x14269, true);
		break;
	case kMenuLoad:
		w.menuScreen(0x142ca, true);
		break;
	case kMenuOptions:
		w.engineLayout(0xc24a, 0);
		break;
	case kMenuHelp:
		w.engineLayout(0xc51c, 0);
		break;
	case kMenuResume:
		// H1703: Return unfreezes the game — a frozen game (H1520) runs again
		unfreeze();
		applyPrefs(); // C311: the menu's Return applies the Preferences
		break;
	case kMenuNew:
	case kMenuQuit:
	default:
		break;
	}
	log.push_back(Common::String::format("H169: menu %s", menuChoiceName(c)));
	drain();
}

Opt<Clickable> Runner::rightClick(int32 x, int32 y) {
	if (!w.rules.h172RightClick)
		return Opt<Clickable>();
	const Opt<Clickable> oc = hit(x, y);
	if (oc.isNone())
		return Opt<Clickable>();
	const Clickable c = *oc;
	// H2170: the held camera takes the right button too (its Double Click handler not decoded: nothing)
	if (c.owner == PANEL_OWNER || c.owner == MENU_OWNER || c.owner == CAMERA_OWNER || !contains(active, c.owner))
		return Opt<Clickable>(c);
	pushBack(Cmd::Fire(c.owner, Event::DOUBLE_CLICK));
	if (w.h->has(Cls::INVENTORY, c.owner) && w.inventoryHides())
		panelSet(false);
	return Opt<Clickable>(c);
}

bool Runner::keyPress(uint32 code) {
	if (!w.rules.h174KeyFocus)
		return false;
	if (w.dev.focus.isNone() || !contains(active, *w.dev.focus))
		return false;
	const uint32 f = *w.dev.focus;
	w.dev.key = Opt<uint32>(code);
	pushBack(Cmd::Fire(f, Event::KEY_PRESS));
	return true;
}

void Runner::setVideoVisible(bool on) {
	w.dev.videoVisible = on;
}

} // End of namespace XFiles
