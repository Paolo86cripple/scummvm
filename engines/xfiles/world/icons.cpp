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

#include "xfiles/world/icons.h"
#include "xfiles/world/world.h"

namespace XFiles {

// Icons, inventory and CharViews as clickables (H150–H157; static decode of XFiles.exe, NOT traced except the
// EmotionIcon click points checked post-hoc — RE_NOTES H150–H157).
//
// - H150 — icon bars (the original's display manager, FUN_004373e0). Every icon runtime object has a hit rect, set by
//   the display manager when the icon's state becomes 1: position = the bar's cursor, or (cursor.x, cursor.y − height)
//   for a bottom-aligned bar, size = the icon's display bounds (its shown picture = first enabled AssetRef of f30);
//   then the cursor advances by width + spacing right (dir 2) or left (3), or by height + spacing down (0) or up (1);
//   the bar counts its icons and its cursor goes back to the start when the count drops to 0 (state 0). Bars: see
//   `BARS` (mode = Pref_bClosedCaptioning, var 0xa0d, for bars 1–5; Pref_bRolloverText, var 0x3d6, for bar 0).
//   Hit chain (H130 (9)): y ≥ 330 → ActionIcons, EvidenceIcons (not kit), EmotionIcons, then Inventory objects, then
//   the inventory panel; y < 90 → 0xdb79, kind 0x1a, IdeaIcons, kind 0xd.
// - H151 — icon click: every class starts with a Mouse Click (event 0) on the icon's TL (EmotionIcon: H68; ActionIcon
//   FUN_004c0660; EvidenceIcon; IdeaIcon draggable).
// - H152 — Inventory click (FUN_0049c180): nothing if the item is the selected one; else the dialogue box is removed,
//   the held object dropped, the selection set (cursor objects of f38), then the Mouse Click on the item (H153).
// - H155 — CharView click (FUN_00436080): Mouse Click (TL f54); then, with no inventory value held, DisplayDBox(cv)
//   (H126) iff an enabled VCConversation of its f48 list or an enabled IdeaIcon of its f4c list exists; with a value
//   held: H360.

namespace {

const uint32 IDEA_ICON = 0x4a;
const uint32 IDEA_MAP = 0x4c;
const uint32 IDEA_MAP_LIST = 0x4d;

/** What a held value does to a CharView that does not react to it (H360). */
struct Refusal {
	enum Tag {
		/** play the video in this refusal slot: Slot(n) */
		kSlot,
		/** the first slot when it holds a video, else the second: PreferSlot(first, other) */
		kPreferSlot
	} tag;
	uint first, other;
};

struct RefusalRange {
	int32 lo, hi;
	Refusal refusal;
};

/** H360: inventory values → refusal, by ascending value. */
const RefusalRange REFUSALS[12] = {
	{1, 1, {Refusal::kSlot, 4, 0}},
	{4, 4, {Refusal::kSlot, 4, 0}},
	{5, 5, {Refusal::kPreferSlot, 3, 5}},
	{6, 7, {Refusal::kSlot, 4, 0}},
	{9, 9, {Refusal::kSlot, 7, 0}},
	{10, 10, {Refusal::kSlot, 8, 0}},
	{11, 12, {Refusal::kSlot, 4, 0}},
	{16, 20, {Refusal::kSlot, 6, 0}},
	{21, 22, {Refusal::kSlot, 4, 0}},
	{23, 23, {Refusal::kSlot, 7, 0}},
	{25, 26, {Refusal::kSlot, 4, 0}},
	{30, 31, {Refusal::kSlot, 4, 0}},
};

/** The icon classes in the order bar_of / icon_picture test them. */
const uint32 ICON_CLASSES[5] = {IDEA_ICON, Cls::ACTION_ICON, Cls::INVENTORY, Cls::EMOTION_ICON, Cls::EVIDENCE_ICON};

/** Rust `{:#x}` */
Common::String hex(uint32 v) {
	return Common::String::format("0x%x", v);
}

} // End of anonymous namespace

Opt<uint> barOf(const World &w, uint32 owner) {
	if (owner == GAME_ICON)
		return Opt<uint>(6);
	if (w.iconKit(owner))
		return Opt<uint>(5); // H205: a kit EvidenceIcon
	for (uint b = 0; b < 5; b++)
		if (w.h->has(ICON_CLASSES[b], owner))
			return Opt<uint>(b);
	return Opt<uint>();
}

bool barBottom(uint bar) {
	return bar >= 1 && bar <= 5;
}

void Bars::place(uint bar, uint32 owner, Tup2<int32, int32> wh, bool alt) {
	const int32 w = wh.first, h = wh.second;
	if (contains(placed, owner))
		return;
	const BarCfg &cfg = BARS[bar];
	const Tup2<int32, int32> start = cfg.start[alt ? 1 : 0];
	const Tup2<int32, int32> c = cur[bar].unwrapOr(start);
	const int32 cx = c.first, cy = c.second;
	const int32 x = cx, y = cfg.fixed ? cy : cy - h;
	rects[owner] = Tup2<uint, Arr<int16, 4> >(bar, Arr<int16, 4>{(int16)x, (int16)y, (int16)(x + w), (int16)(y + h)});
	Tup2<int32, int32> next;
	switch (cfg.dir) {
	case 2:
		next = Tup2<int32, int32>(cx + w + cfg.spacing, cy);
		break;
	case 3:
		next = Tup2<int32, int32>(cx - (w + cfg.spacing), cy);
		break;
	case 1:
		next = Tup2<int32, int32>(cx, cy - (h + cfg.spacing));
		break;
	default:
		next = Tup2<int32, int32>(cx, cy + h + cfg.spacing);
		break;
	}
	cur[bar] = Opt<Tup2<int32, int32> >(next);
	count[bar] += 1;
	placed.push_back(owner);
}

void Bars::remove(uint32 owner) {
	const int i = indexOf(placed, owner);
	if (i < 0)
		return;
	placed.remove_at(i);
	if (rects.contains(owner)) {
		const uint bar = rects.getVal(owner).first;
		count[bar] = satSub(count[bar], 1);
		if (count[bar] == 0)
			cur[bar] = Opt<Tup2<int32, int32> >();
	}
}

Opt<uint32> World::iconPicture(uint32 owner) const {
	Opt<uint32> cls;
	for (uint i = 0; i < 5; i++)
		if (h->has(ICON_CLASSES[i], owner)) {
			cls = Opt<uint32>(ICON_CLASSES[i]);
			break;
		}
	if (cls.isNone())
		return Opt<uint32>();
	Opt<Record> r = h->read(*cls, owner);
	if (r.isNone())
		return Opt<uint32>();
	const uint32 list = r->u32("f30");
	return firstEnabledAsset(list);
}

Tup2<Opt<uint32>, Opt<uint32> > World::iconRollover(uint32 owner) const {
	Opt<Record> r;
	for (uint i = 0; i < 5; i++)
		if (h->has(ICON_CLASSES[i], owner)) {
			r = h->read(ICON_CLASSES[i], owner);
			break;
		}
	if (r.isNone())
		return Tup2<Opt<uint32>, Opt<uint32> >(Opt<uint32>(), Opt<uint32>());
	return Tup2<Opt<uint32>, Opt<uint32> >(firstEnabledAsset(r->u32("f2c")), firstEnabledAsset(r->u32("f3c")));
}

Tup2<bool, bool> World::barModes() const {
	auto on = [&](uint32 v) {
		Opt<int32> x = vars.get(v);
		return x.isSome() && *x != 0;
	};
	return Tup2<bool, bool>(on(VAR_CLOSED_CAPTIONING), on(VAR_ROLLOVER_TEXT));
}

bool World::closedCaptioning() const {
	return barModes().first;
}

bool World::inventoryHeld() const {
	if (currInvVar.isNone())
		return false;
	Opt<int32> x = vars.get(*currInvVar);
	return x.isSome() && *x != currInvNone;
}

int32 World::inventoryValue() const {
	if (currInvVar.isNone())
		return currInvNone;
	return vars.get(*currInvVar).unwrapOr(currInvNone);
}

void World::inventoryValueReset() {
	if (currInvVar.isSome())
		vars.setNative(*currInvVar, Opt<int32>(currInvNone), 1);
}

bool World::reactsToHeld(uint32 tl, byte evTested) const {
	if (currInvVar.isNone())
		return false;
	const uint32 cur = *currInvVar;
	if (tl == 0 || !inventoryHeld())
		return false;
	const int32 value = inventoryValue();
	const Common::Array<Tup3<uint32, byte, uint32> > ts = triggers(tl);
	for (uint i = 0; i < ts.size(); i++) {
		const uint32 trigger = ts[i].first;
		const byte ev = ts[i].second;
		const uint32 al = ts[i].third;
		if (ev != evTested)
			continue;
		const Common::Array<uint32> as = h->listOf(Cls::ACTION_LIST, al);
		for (uint k = 0; k < as.size(); k++) {
			Opt<Action> a = Action::load(*h, as[k]);
			if (a.isNone())
				continue;
			Opt<Operands> oc = a->condition();
			if (oc.isNone())
				continue;
			const Operands c = *oc;
			auto other = [&](uint32 v, byte kd) { return vars.operandIn(v, kd, Opt<uint32>(trigger)) == Opt<int32>(value); };
			if ((c.lhsKind == 0 && c.lhs == cur && other(c.rhs, c.rhsKind)) ||
			    (c.rhsKind == 0 && c.rhs == cur && other(c.lhs, c.lhsKind)))
				return true;
		}
	}
	return false;
}

Opt<Arr<uint32, 9> > World::refusalSlots(uint32 cv) const {
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	if (cr.isNone())
		return Opt<Arr<uint32, 9> >();
	const uint32 f48 = cr->u32("f48");
	const Common::Array<uint32> members = h->listOf(Cls::CONVERSATION_LIST, f48);
	if (members.empty())
		return Opt<Arr<uint32, 9> >();
	const uint32 first = members[0];
	Opt<Record> conv = h->read(Cls::CONVERSATION, first);
	if (conv.isNone())
		return Opt<Arr<uint32, 9> >();
	if (isEnabled(Cls::CONVERSATION, first) || conv->u32("f2c") != 0)
		return Opt<Arr<uint32, 9> >();
	Arr<uint32, 9> slots;
	const uint32 list = conv->u32("f38");
	if (list != 0 && h->has(Cls::ASSET_REF_LIST, list)) {
		const Common::Array<uint32> as = h->listOf(Cls::ASSET_REF_LIST, list);
		for (uint i = 0; i < as.size() && i < 7; i++) {
			const uint32 a = as[i];
			Opt<Record> ar = h->read(Cls::ASSET_REF, a);
			const bool kind4 = ar.isSome() && (ar->u32("f40") & 7) == 4;
			if (!kind4)
				slots[i] = a;
		}
		slots[7] = 0x4cc8;
		slots[8] = 0x4cc6;
	}
	return Opt<Arr<uint32, 9> >(slots);
}

Opt<uint> World::refusalSlot(const Arr<uint32, 9> *slots) const {
	if (!slots)
		return Opt<uint>();
	const int32 value = inventoryValue();
	if (value == currInvNone)
		return Opt<uint>();
	for (uint i = 0; i < ARRAYSIZE(REFUSALS); i++) {
		if (value < REFUSALS[i].lo || value > REFUSALS[i].hi)
			continue;
		const Refusal &r = REFUSALS[i].refusal;
		if (r.tag == Refusal::kSlot)
			return Opt<uint>(r.first);
		return Opt<uint>((*slots)[r.first] != 0 ? r.first : r.other);
	}
	return Opt<uint>();
}

void World::charViewRolledInto(uint32 cv) {
	if (!rules.h820CharViewHoverRefusal || !contains(_charViews, cv) || !inventoryHeld())
		return;
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	const uint32 tl = cr.isSome() ? cr->u32("f54") : 0;
	if (reactsToHeld(tl, Event::ROLL_INTO))
		return;
	Opt<Arr<uint32, 9> > slots = refusalSlots(cv);
	if (slots.isNone())
		return;
	const int32 v = inventoryValue();
	if (!(v == 9 || v == 10 || v == 0x17))
		return;
	const uint32 asset = (*slots)[5];
	if (asset != 0) {
		cvAssets.push_back(Tup2<uint32, uint32>(asset, cv));
		out.push_back(Out::PlayerPost(asset));
	}
}

uint32 World::gunShotAsset() const {
	if (h->has(Cls::ASSET_REF, 0x87b7))
		return 0x87b7;
	return 0;
}

bool World::ideaClick(uint32 owner) {
	if (!rules.h701IdeaDrop)
		return false;
	const Opt<uint32> icon = ideaDrag.take();
	if (icon.isSome()) {
		if (contains(_charViews, owner) && ideaDrop(owner, *icon))
			return true;
	}
	for (uint i = 0; i < iconObjs.size(); i++)
		if (iconObjs[i].cls == IDEA_ICON && iconObjs[i].id == owner) {
			ideaDrag = Opt<uint32>(owner);
			break;
		}
	return false;
}

Common::Array<uint32> World::cameraShot(Tup2<int32, int32> at, Slice<uint32> explorables, Opt<Tup2<uint32, uint64> > under) {
	if (!dev.heldOverlay) {
		out.push_back(Out::Unimplemented(0, "H2170: held camera click, no viewfinder (inert)"));
		return Common::Array<uint32>();
	}
	// Camera.amv 0x87bb (DeadShtr.amv 0xdf10 at 24) restarted — sound not modelled
	// below 24 the game state's camera count + 1 (one exposure used)
	if (pc.camera < 0x18) {
		pc.camera += 1;
		// C306: the shot is a VCPhoto of that video's frame (f64 = its AssetRef, f68 = its time in 1/600 s, rect = the
		// 320 × 240 crop at the viewfinder's left, x0 = pointer x − 160 in 0..280)
		if (under.isSome() && rules.c306ShotPhoto) {
			const uint32 asset = under->first;
			const uint64 ms = under->second;
			int32 cx = at.first - 160;
			if (cx < 0)
				cx = 0;
			if (cx > 280)
				cx = 280;
			const int16 x0 = (int16)cx;
			pc.photoFrames.resize(pc.photos.size());
			pc.photos.push_back(Tup2<uint32, bool>(asset, false));
			pc.photoFrames.push_back(Opt<Tup2<uint32, Arr<int16, 4> > >(
				Tup2<uint32, Arr<int16, 4> >((uint32)(ms * 600 / 1000), Arr<int16, 4>{x0, 0, (int16)(x0 + 320), 240})));
		}
	}
	// the viewfinder's display rect (x.pff #242, 320 × 241 centred on the pointer, clipped to the band; H1773)
	const Arr<int32, 4> vf = {MAX(at.first - 160, 20), MAX(at.second - 120, 90), MIN(at.first + 160, 620),
	                          MIN(at.second + 121, 330)};
	auto overlaps = [&](const int16 *r) {
		const int32 x1 = r[0], y1 = r[1], x2 = r[2], y2 = r[3];
		return x1 < vf[2] && vf[0] < x2 && y1 < vf[3] && vf[1] < y2;
	};
	auto regionOverlaps = [&](uint32 cls, uint32 id, const char *f) {
		Opt<Record> r = h->read(cls, id);
		if (r.isNone())
			return false;
		const Value *v = r->field(f);
		if (!v || v->tag != Value::kRegionv)
			return false;
		return overlaps(v->rect);
	};
	Common::Array<uint32> fireList;
	// a reaction = an event-0 trigger with an action conditioned on the held value (H154)
	for (uint i = 0; i < _charViews.size(); i++) {
		const uint32 cv = _charViews[i];
		Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
		const uint32 tl = cr.isSome() ? cr->u32("f54") : 0;
		if (regionOverlaps(Cls::CHAR_VIEW, cv, "f2c") && reactsToHeld(tl, Event::MOUSE_CLICK)) {
			fireList.push_back(cv);
			break;
		}
	}
	for (uint i = 0; i < explorables.size(); i++) {
		const uint32 e = explorables[i];
		const uint32 tl = registered.contains(e) ? registered.getVal(e) : 0;
		if (regionOverlaps(Cls::EXPLORABLE, e, "region") && reactsToHeld(tl, Event::MOUSE_CLICK)) {
			fireList.push_back(e);
			break;
		}
	}
	// the third walk: the first CharView whose refusal slot 2 holds an AssetRef not playing now plays it
	for (uint i = 0; i < _charViews.size(); i++) {
		const uint32 cv = _charViews[i];
		Opt<Arr<uint32, 9> > s = refusalSlots(cv);
		if (s.isNone())
			continue;
		const uint32 a = (*s)[2];
		if (a != 0 && !livePlayers.contains(a)) {
			cvAssets.push_back(Tup2<uint32, uint32>(a, cv));
			out.push_back(Out::PlayerPost(a));
			break;
		}
	}
	Common::String list = "[";
	for (uint i = 0; i < fireList.size(); i++) {
		if (i)
			list += ", ";
		list += Common::String::format("%x", fireList[i]);
	}
	list += "]";
	out.push_back(Out::Unimplemented(0, Common::String::format("H2170: camera shot at (%d, %d) (count %u), reacting %s; shutter sound not modelled",
	                                                           at.first, at.second, pc.camera, list.c_str())));
	return fireList;
}

void World::charViewClicked(uint32 cv) {
	if (!contains(_charViews, cv))
		return;
	if (inventoryHeld()) {
		if (!rules.h360CharViewHeldClick) {
			out.push_back(Out::Unimplemented(0, Common::String::format("H155: CharView %s clicked with an inventory value held (reaction / refusal video not modelled)",
			                                                           hex(cv).c_str())));
			return;
		}
		Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
		const uint32 tl = cr.isSome() ? cr->u32("f54") : 0;
		if (reactsToHeld(tl, Event::MOUSE_CLICK))
			return;
		const Opt<Arr<uint32, 9> > slots = refusalSlots(cv);
		const Opt<uint> slot = refusalSlot(slots.isSome() ? &*slots : nullptr);
		uint32 asset = 0;
		if (slot.isSome() && slots.isSome())
			asset = (*slots)[*slot];
		if (asset != 0) {
			cvAssets.push_back(Tup2<uint32, uint32>(asset, cv));
			if (inventoryValue() == 9 && rules.h821GunShotSound && gunShotAsset() != 0) {
				// H821: value 9 → the gun's shot player (AssetRef 0x87b7) played to its end first; the refusal player
				// is posted after it (runner)
				dev.requests.push_back(DevReq::GunShotThenPlayer(asset));
			} else {
				out.push_back(Out::PlayerPost(asset));
			}
			return;
		}
	}
	if (charViewTalks(cv))
		displayDbox(cv);
}

bool World::charViewTalks(uint32 cv) const {
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	const uint32 f48 = cr.isSome() ? cr->u32("f48") : 0;
	bool talk = false;
	if (f48 != 0) {
		const Common::Array<uint32> cs = h->listOf(Cls::CONVERSATION_LIST, f48);
		for (uint i = 0; i < cs.size(); i++)
			if (isEnabled(Cls::CONVERSATION, cs[i])) {
				talk = true;
				break;
			}
	}
	return talk || charViewHasIdeas(cv);
}

Opt<uint32> World::charTeleportTalker(uint32 cv) const {
	Opt<Record> r = h->read(Cls::CHAR_VIEW, cv);
	if (r.isNone())
		return Opt<uint32>();
	const uint32 key = r->u32("f28");
	Opt<uint32> view_;
	const Common::Array<uint32> ts = h->listOf(Cls::TRIGGER_LIST, r->u32("f54"));
	for (uint i = 0; i < ts.size() && view_.isNone(); i++) {
		Opt<Record> tr = h->read(Cls::TRIGGER, ts[i]);
		if (tr.isNone() || tr->u32("fe8") != (uint32)Event::MOUSE_CLICK)
			continue;
		const Common::Array<uint32> as = h->listOf(Cls::ACTION_LIST, tr->u32("fe4"));
		for (uint k = 0; k < as.size(); k++) {
			Opt<Action> x = Action::load(*h, as[k]);
			if (x.isNone() || x->kind() != 6)
				continue;
			Opt<ProcCall> p = ProcCall::parse(x->body());
			if (p.isSome() && p->name == "CharTeleport" && p->args.size() >= 6) {
				view_ = Opt<uint32>(p->args[5]);
				break;
			}
		}
	}
	if (view_.isNone())
		return Opt<uint32>();
	Opt<Record> vr = h->read(Cls::VIEW, *view_);
	const uint32 list = vr.isSome() ? vr->u32("f30") : 0;
	const Common::Array<uint32> members = h->listOf(Cls::CHAR_VIEW_LIST, list);
	Opt<uint32> target;
	for (uint i = 0; i < members.size(); i++) {
		const uint32 c = members[i];
		Opt<Record> m = h->read(Cls::CHAR_VIEW, c);
		if (m.isSome() && m->u32("f28") == key && isEnabled(Cls::CHAR_VIEW, c)) {
			target = Opt<uint32>(c);
			break;
		}
	}
	if (target.isNone())
		return Opt<uint32>();
	return charViewTalks(*target) ? target : Opt<uint32>();
}

Opt<uint32> World::dboxCharView() const {
	if (dbox.isNone())
		return Opt<uint32>();
	return Opt<uint32>(dbox->first);
}

bool World::charViewHasIdeas(uint32 cv) const {
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	const uint32 f4c = cr.isSome() ? cr->u32("f4c") : 0;
	if (f4c == 0)
		return false;
	const Common::Array<uint32> maps = h->listOf(IDEA_MAP_LIST, f4c);
	for (uint i = 0; i < maps.size(); i++) {
		Opt<Record> m = h->read(IDEA_MAP, maps[i]);
		const uint32 icon = m.isSome() ? m->u32("f28") : 0;
		if (icon != 0 && isEnabled(IDEA_ICON, icon))
			return true;
	}
	return false;
}

uint32 World::gunViewClick() {
	const uint32 asset = gunViewVideo();
	if (view.isSome())
		fire(*view, Event::MOUSE_CLICK);
	if (asset != 0 && h->has(Cls::ASSET_REF, asset)) {
		cvAssets.push_back(Tup2<uint32, uint32>(asset, 0));
		out.push_back(Out::PlayerPost(asset));
	}
	return asset;
}

uint32 World::gunViewVideo() const {
	/** the warehouse ending only plays at these story points: (node, view state or None = any) */
	const Tup2<int32, Opt<byte> > WAREHOUSE_ENDING_AT[2] = {
		Tup2<int32, Opt<byte> >(12, Opt<byte>()),
		Tup2<int32, Opt<byte> >(11, Opt<byte>((byte)'d')),
	};
	Opt<uint32> loc;
	if (view.isSome()) {
		Opt<uint32> vp = viewpointOf(*view);
		if (vp.isSome()) {
			const Class *c = h->cls(Cls::LOCATION);
			if (c) {
				for (uint i = 0; i < c->objects.size(); i++) {
					const uint32 l = c->objects[i].first;
					if (contains(h->listOf(Cls::LOCATION, l), *vp)) {
						loc = Opt<uint32>(l);
						break;
					}
				}
			}
		}
	}
	const uint32 locId = loc.isSome() ? *loc : location.unwrapOr(0);
	const int32 nodeV = nodeVars.first.isSome() ? vars.get(*nodeVars.first).unwrapOr(0) : 0;
	const int32 state = viewStateVar.isSome() ? vars.get(*viewStateVar).unwrapOr(0) : 0;
	const GunScene *scene = nullptr;
	for (uint i = 0; i < 3; i++)
		if (GUN_SCENES[i].locations.contains(locId)) {
			scene = &GUN_SCENES[i];
			break;
		}
	if (!scene)
		return 0;
	bool allowed = !scene->storyGated;
	if (!allowed) {
		for (uint i = 0; i < 2; i++) {
			const Tup2<int32, Opt<byte> > &e = WAREHOUSE_ENDING_AT[i];
			if (e.first == nodeV && (e.second.isNone() || state == (int32)*e.second)) {
				allowed = true;
				break;
			}
		}
	}
	return allowed ? scene->video : 0;
}

Opt<Tup2<uint32, uint32> > World::toolComment(int32 value) const {
	uint slot;
	switch (value) {
	case 2:
	case 8:
		slot = 2;
		break;
	case 0xd:
		slot = 3;
		break;
	default:
		return Opt<Tup2<uint32, uint32> >();
	}
	for (uint i = 0; i < _charViews.size(); i++) {
		const uint32 cv = _charViews[i];
		Opt<Arr<uint32, 9> > s = refusalSlots(cv);
		if (s.isNone())
			continue;
		const uint32 a = (*s)[slot];
		if (a != 0)
			return Opt<Tup2<uint32, uint32> >(Tup2<uint32, uint32>(a, cv));
	}
	return Opt<Tup2<uint32, uint32> >();
}

void World::queueCharViewPlayer(uint32 asset, uint32 cv) {
	cvAssets.push_back(Tup2<uint32, uint32>(asset, cv));
}

void World::inventorySelect(Opt<uint32> old, uint32 item, FnRef<bool(uint32)> exists) {
	auto cursor = [&](uint32 i) {
		Opt<Record> r = h->read(Cls::INVENTORY, i);
		return r.isSome() ? r->u32("f38") : 0;
	};
	const uint32 oc = old.isSome() ? cursor(*old) : 0, nc = cursor(item);
	if (oc == nc)
		return;
	if (oc != 0 && exists(oc))
		cursorDeact(oc, exists);
	if (nc != 0 && h->has(Cls::CURSOR, nc) && !exists(nc)) {
		out.push_back(Out::Reg(nc, Opt<uint32>(0), RegCause::Startup()));
		Opt<Record> cr = h->read(Cls::CURSOR, nc);
		const uint32 list = cr.isSome() ? cr->u32("f38") : 0;
		Opt<uint32> a = firstEnabledAsset(list);
		if (a.isSome()) {
			if (!exists(*a)) {
				out.push_back(Out::Reg(*a, Opt<uint32>(0), RegCause::Startup()));
				out.push_back(Out::Fire(*a, Event::ACTIVATION));
			}
		}
		out.push_back(Out::Fire(nc, Event::ACTIVATION));
	}
}

void World::cursorDeact(uint32 cursor, FnRef<bool(uint32)> exists) {
	out.push_back(Out::Fire(cursor, Event::DEACTIVATION));
	if (rules.h363CursorAssetDeact) {
		Opt<Record> cr = h->read(Cls::CURSOR, cursor);
		const uint32 list = cr.isSome() ? cr->u32("f38") : 0;
		Opt<uint32> a = firstEnabledAsset(list);
		if (a.isSome() && exists(*a))
			out.push_back(Out::Fire(*a, Event::DEACTIVATION));
	}
}

void World::onInvClick(uint32 var) {
	if (currInvVar.isNone())
		return;
	const uint32 cur = *currInvVar;
	Opt<int32> v = vars.get(var);
	if (v.isNone())
		return;
	if (vars.get(cur) != v)
		vars.setNative(cur, v, 1);
}

// HYPOTHESIS H203–H206 — icon objects of the type-3 Enable / Disable (the original's FUN_004201a0, classes 0x47 / 0x48
// / 0x49 / 0x4a; static, RE_NOTES H203–H206). Every icon object registers with TL = f40; posting the object gives its
// Activation, which for every icon class builds the first enabled AssetRef of f30, f2c, f3c (as H60). The icon's
// *state* is separate: a queued state command places the icon in its bar (H150) on a change to 1 and takes it out on 0.

bool World::iconKit(uint32 id) const {
	for (uint i = 0; i < iconObjs.size(); i++)
		if (iconObjs[i].id == id && iconObjs[i].kit)
			return true;
	return false;
}

bool World::iconState(uint32 id) const {
	return contains(iconState1, id);
}

void World::iconSetState(uint32 id, bool on) {
	if (on) {
		// a kit EvidenceIcon ignores state 1 while the EvidenceIcon display flag is set
		if (iconKit(id) && evIconsShown)
			return;
		if (contains(iconState1, id))
			return;
		iconState1.push_back(id);
	} else {
		const int i = indexOf(iconState1, id);
		if (i < 0)
			return;
		iconState1.remove_at(i);
	}
	out.push_back(Out::IconState(id, on));
}

void World::iconBuild(uint32 cls, uint32 id, bool kit, const RegCause &cause) {
	if (cls != Cls::EMOTION_ICON)
		iconObjs.push_back(IconObj(cls, id, kit));
	const Opt<uint32> tl = triggerListOf(id);
	out.push_back(Out::Reg(id, tl, cause));
	pendingChildren.push_back(id);
	out.push_back(Out::Fire(id, Event::ACTIVATION));
}

void World::iconRemove(uint32 id) {
	iconSetState(id, false);
	retain(iconObjs, [&](const IconObj &o) { return o.id != id; });
	retain(icons, [&](uint32 x) { return x != id; });
	retain(pendingChildren, [&](uint32 o) { return o != id; });
	int idx = -1;
	for (uint i = 0; i < iconsActive.size(); i++)
		if (iconsActive[i].first == id) {
			idx = (int)i;
			break;
		}
	if (idx >= 0) {
		const Tup2<uint32, Common::Array<uint32> > ia = iconsActive[idx];
		iconsActive.remove_at(idx);
		const uint32 icon = ia.first;
		out.push_back(Out::Fire(icon, Event::DEACTIVATION));
		for (uint i = 0; i < ia.second.size(); i++) {
			const uint32 a = ia.second[i];
			if (!iconAssetHeld(a, icon))
				out.push_back(Out::Fire(a, Event::DEACTIVATION));
		}
	}
}

bool World::iconType3(uint32 action, uint32 cls, uint32 id, bool on) {
	const Rules &r = rules;
	auto exists = [&]() {
		for (uint i = 0; i < iconObjs.size(); i++)
			if (iconObjs[i].cls == cls && iconObjs[i].id == id)
				return true;
		return false;
	};
	if (cls == Cls::ACTION_ICON && r.h203ActionIconType3) {
		// H203: ActionIcon — Enable: an object built and posted; its activation queues state 1 (bar 1).
		// Disable: the ActionIcon object → state 0 if 1, then removed.
		if (on) {
			if (exists()) {
				out.push_back(Out::Unimplemented(action, Common::String::format("H203: ActionIcon %s built twice (second object not modelled)", hex(id).c_str())));
				return true;
			}
			iconBuild(cls, id, false, RegCause::IconEnable(action));
			iconSetState(id, true);
		} else if (exists()) {
			iconRemove(id);
		}
		return true;
	}
	if (cls == Cls::EMOTION_ICON && r.h204EmotionIconType3) {
		// H204: EmotionIcon Enable: an object in state 0 → state 1; else a new object posted + state 1.
		// Disable: state 0 if 1, then removed (the object leaves the "exists" list).
		const bool built = contains(icons, id);
		if (on) {
			if (built && !iconState(id)) {
				iconSetState(id, true);
			} else if (built) {
				out.push_back(Out::Unimplemented(action, Common::String::format("H204: EmotionIcon %s in state 1 enabled again (a second object, not modelled)", hex(id).c_str())));
			} else {
				icons.push_back(id);
				iconBuild(cls, id, false, RegCause::IconEnable(action));
				iconSetState(id, true);
			}
		} else if (built) {
			iconRemove(id);
		}
		return true;
	}
	if (cls == Cls::EVIDENCE_ICON && r.h205EvidenceIconType3) {
		// H205: EvidenceIcon Enable: a non-kit object built and posted, no state command. Disable: kit or state 0 →
		// removed; state 1 → every non-kit icon state 0, removal, every other non-kit icon state 1 (bar 4 re-placed
		// from its start)
		if (on) {
			iconBuild(cls, id, false, RegCause::IconEnable(action));
			return true;
		}
		int oi = -1;
		for (uint i = 0; i < iconObjs.size(); i++)
			if (iconObjs[i].cls == cls && iconObjs[i].id == id) {
				oi = (int)i;
				break;
			}
		if (oi < 0)
			return true;
		const IconObj o = iconObjs[oi];
		if (o.kit || !iconState(id)) {
			iconRemove(id);
			return true;
		}
		Common::Array<uint32> plain;
		for (uint i = 0; i < iconObjs.size(); i++)
			if (iconObjs[i].cls == cls && !iconObjs[i].kit)
				plain.push_back(iconObjs[i].id);
		for (uint i = 0; i < plain.size(); i++)
			iconSetState(plain[i], false);
		iconRemove(id);
		for (uint i = 0; i < plain.size(); i++)
			if (plain[i] != id)
				iconSetState(plain[i], true);
		return true;
	}
	if (cls == IDEA_ICON && r.h206IdeaIconType3) {
		// H206: IdeaIcon Enable: only while the dialogue box exists in state 1: an object built (REG); kept, posted and
		// given state 1 iff the box's CharView has it in an IdeaMap of f4c, else deleted. Disable: state 0 → removed;
		// state 1 → state 0, removed, every other IdeaIcon state 1.
		if (on) {
			if (dbox.isNone() || !dboxShown)
				return true;
			const uint32 cv = dbox->first;
			if (charViewHasIdea(cv, id)) {
				iconBuild(cls, id, false, RegCause::IconEnable(action));
				iconSetState(id, true);
			} else {
				const Opt<uint32> tl = triggerListOf(id);
				out.push_back(Out::Reg(id, tl, RegCause::IconEnable(action)));
			}
			return true;
		}
		if (!exists())
			return true;
		const bool wasOn = iconState(id);
		iconRemove(id);
		if (wasOn) {
			Common::Array<uint32> others;
			for (uint i = 0; i < iconObjs.size(); i++)
				if (iconObjs[i].cls == cls)
					others.push_back(iconObjs[i].id);
			for (uint i = 0; i < others.size(); i++)
				iconSetState(others[i], true);
		}
		return true;
	}
	return false;
}

Common::Array<uint32> World::charViewEnabledIdeas(uint32 cv) const {
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	const uint32 f4c = cr.isSome() ? cr->u32("f4c") : 0;
	Common::Array<uint32> res;
	if (f4c == 0)
		return res;
	const Common::Array<uint32> maps = h->listOf(IDEA_MAP_LIST, f4c);
	for (uint i = 0; i < maps.size(); i++) {
		Opt<Record> m = h->read(IDEA_MAP, maps[i]);
		const uint32 icon = m.isSome() ? m->u32("f28") : 0;
		if (icon != 0 && isEnabled(IDEA_ICON, icon))
			res.push_back(icon);
	}
	return res;
}

bool World::charViewHasIdea(uint32 cv, uint32 icon) const {
	Opt<Record> cr = h->read(Cls::CHAR_VIEW, cv);
	const uint32 f4c = cr.isSome() ? cr->u32("f4c") : 0;
	if (f4c == 0)
		return false;
	const Common::Array<uint32> maps = h->listOf(IDEA_MAP_LIST, f4c);
	for (uint i = 0; i < maps.size(); i++) {
		Opt<Record> m = h->read(IDEA_MAP, maps[i]);
		if ((m.isSome() ? m->u32("f28") : 0) == icon && isEnabled(IDEA_ICON, icon))
			return true;
	}
	return false;
}

void World::dispEvIcons(uint32 n) {
	Common::Array<IconObj> objs;
	for (uint i = 0; i < iconObjs.size(); i++)
		if (iconObjs[i].cls == Cls::EVIDENCE_ICON)
			objs.push_back(iconObjs[i]);
	for (uint i = 0; i < objs.size(); i++) {
		if (!objs[i].kit)
			continue;
		bool active = false;
		for (uint k = 0; k < iconsActive.size(); k++)
			if (iconsActive[k].first == objs[i].id) {
				active = true;
				break;
			}
		if (active)
			iconSetState(objs[i].id, false);
	}
	evIconsShown = n != 0;
	for (uint i = 0; i < objs.size(); i++)
		if (!objs[i].kit)
			iconSetState(objs[i].id, n != 0);
}

void World::nukeIconObjects() {
	const Rules &r = rules;
	Common::Array<uint32> ids;
	for (uint i = 0; i < iconObjs.size(); i++) {
		const IconObj &o = iconObjs[i];
		bool keep;
		if (o.cls == Cls::ACTION_ICON)
			keep = r.h203ActionIconType3;
		else if (o.cls == Cls::EVIDENCE_ICON)
			keep = r.h205EvidenceIconType3;
		else
			keep = r.h206IdeaIconType3;
		if (keep)
			ids.push_back(o.id);
	}
	for (uint i = 0; i < ids.size(); i++)
		iconRemove(ids[i]);
}

} // End of namespace XFiles
