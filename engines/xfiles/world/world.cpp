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

#include "common/endian.h"
#include "xfiles/world/world.h"
#include "xfiles/exetables.h"

namespace XFiles {

// Not ported: the `#[cfg(test)]` modules of world/mod.rs.

Opt<LongTimers> longTimersParse(const Common::String &s) {
	Common::String l = s;
	l.toLowercase();
	if (l == "wine" || l == "bottle" || l == "9x")
		return Opt<LongTimers>(kLongTimersWine);
	if (l == "nt")
		return Opt<LongTimers>(kLongTimersNt);
	return Opt<LongTimers>();
}

const char *longTimersName(LongTimers t) {
	switch (t) {
	case kLongTimersWine:
		return "wine";
	case kLongTimersNt:
	default:
		return "nt";
	}
}

void listAdd(Common::Array<uint32> &v, uint32 x, bool sorted) {
	if (!v.empty() && sorted && x < v.back()) {
		uint i = v.size();
		for (uint k = 0; k < v.size(); k++)
			if (v[k] >= x) {
				i = k;
				break;
			}
		v.insert_at(i, x);
	} else {
		v.push_back(x);
	}
}

int32 randGenValue(uint32 seed, int32 lo, int32 hi) {
	if (hi < lo) {
		int32 t = lo;
		lo = hi;
		hi = t;
	}
	uint32 step = seed * 0x41c64e6du + 0x3039u;
	uint32 span = (uint32)hi - (uint32)lo + 1u;
	if (span == 0)
		return (int32)step;
	return (int32)((uint32)lo + (uint32)(int32)(step % span));
}

/** H550: the drawn value in live play, else None (unknown, H147) */
Opt<int32> World::liveRandValue(int32 lo, int32 hi) const {
	if (!liveRand)
		return Opt<int32>();
	return Opt<int32>(randGenValue(*liveRand + (uint32)clockMs, lo, hi));
}

World::World(const Hdb &h_, const Hdb &gam_, const Rules &rules_)
	: h(&h_), gam(&gam_), rules(rules_), setViewQueued(false), ins(0), started(false), dboxShown(false), dboxTab(0),
	  clockMs(0), mediaBusy(false), dboxReshowWaiting(false), restoreMode(0), restoring(false), currInvNone(0),
	  pdaIndex(0), gameIcon(false), saveFromMenu(false), saveSlot(0), prefsWritten(false), saveNameUnknown(false),
	  evIconsShown(false), ideaAnswerPlaying(false), h76External(false), h76Seq(0), h89Flushes(0) {
	if (const Class *c = gam->cls(Cls::ENABLED)) {
		for (uint k = 0; k < c->objects.size(); k++) {
			uint32 id = c->objects[k].first;
			Opt<Record> r = gam->read(Cls::ENABLED, id);
			if (r) {
				uint32 target = r->u32("f28"), cls = r->u32("f2c");
				enabledRec[id] = Tup2<uint32, uint32>(target, cls);
				enabled[key2(cls, target)] = (byte)r->u32("f2d");
			}
		}
	}
	if (const Class *c = h->cls(Cls::VIEWPOINT)) {
		for (uint k = 0; k < c->objects.size(); k++) {
			uint32 vp = c->objects[k].first;
			Common::Array<uint32> l = h->listOf(Cls::VIEWPOINT, vp);
			for (uint i = 0; i < l.size(); i++)
				vpOfView[l[i]] = vp;
		}
	}
	vars = Vars::fromGam(*gam);
	vars.h90EventCtx = rules.h90EventCtx;
	vars.h650StringCompare = rules.h650StringCompare;
	abSeed();
	if (rules.h793PhotoAlbum)
		pcSeed(); // H793: the save's photos
	if (rules.h621AiIcon)
		aiSeed();
}

/** H65: if the gam is a save (has a VCGameState 0x57), take its start (Node, Location, ViewPoint, View) and restore
 * mode for the next SetStartView. Returns the start, None for a new game's gam. */
Opt<Arr<uint32, 4> > World::loadSavedStart() {
	if (!rules.h65Load)
		return Opt<Arr<uint32, 4> >();
	const Class *c = gam->cls(Cls::GAME_STATE);
	if (!c || c->objects.empty())
		return Opt<Arr<uint32, 4> >();
	uint32 id = c->objects[0].first;
	Opt<Record> r = gam->read(Cls::GAME_STATE, id);
	if (!r)
		return Opt<Arr<uint32, 4> >();
	Arr<uint32, 4> start = {r->u32("node"), r->u32("location"), r->u32("viewpoint"), r->u32("view")};
	if (start.contains(0))
		return Opt<Arr<uint32, 4> >(); // SetStartView takes a saved start only when all four are nonzero
	pendingStart = start;
	const Value *m = r->field("mode");
	restoreMode = (m && m->tag == Value::kI16v) ? m->s : 0;
	return Opt<Arr<uint32, 4> >(start);
}

/** H1601: the saved position (ms) a restored player of `asset` resumes at (taken once) */
Opt<uint32> World::takeRestoredPosition(uint32 asset) {
	if (!restoredPos.contains(asset))
		return Opt<uint32>();
	uint32 v = restoredPos[asset];
	restoredPos.erase(asset);
	return Opt<uint32>(v);
}

/** HYPOTHESIS H100: `asset` has a looping player — at its media end it is not removed. */
bool World::playerLoops(uint32 asset) const {
	return rules.h100PlayerMode && loopingPlayers.contains(asset);
}

/** H1585: `asset` has a player a save lists in l64 — a looping one, or (rule on) a type-1 / 7 one still playing
 * (fo-196-end.x l64 = [0xda7e] from action 0x10d0e; fo-090-end.x 0x6f60 from 0x8e78) */
bool World::playerSaved(uint32 asset) const {
	return playerLoops(asset) || (rules.h1585SavePlayedPlayers && played.contains(asset));
}

/** H65: the restore window closes (the type-0x14 command with value 0). */
void World::endRestore() {
	if (restoring) {
		restoring = false;
		out.push_back(Out::Restore(false));
	}
}

// ---- data helpers ------------------------------------------------------------------------

/** C15: VCEnabled flag of (class, objId); no record -> enabled. */
bool World::isEnabled(uint32 cls, uint32 id) const {
	Common::HashMap<uint64, byte, Hash64>::const_iterator it = enabled.find(key2(cls, id));
	return it == enabled.end() || it->_value != 0;
}

/** C20: TriggerList of an owner from its HDB field. View f3c, VCAssetRef f3c & 0xffffff, VCExplorable f44, VCLocaton
 * f6c, VCViewPoint f74, VCEmotionIcon/VCInventory f40, VCNav f30, VCInterfaceItem f48; VCTitle fa0 (HYPOTHESIS H56).
 * HYPOTHESIS H57: VCNode f68, VCEvidenceIcon f40; VCCursor (and a null owner) and VCIFaceLayout literal 0. Any other
 * class -> None. */
Opt<uint32> World::triggerListOf(uint32 owner) const {
	if (owner == 0 || h->has(Cls::CURSOR, owner) || h->has(Cls::IFACE_LAYOUT, owner))
		return Opt<uint32>(0);
	// H203 / H206: every icon class goes through the common icon base (TL = f40)
	if ((rules.h203ActionIconType3 && h->has(Cls::ACTION_ICON, owner)) ||
	    (rules.h206IdeaIconType3 && h->has(IDEA_ICON_CLASS, owner))) {
		Opt<Record> r = h->read(Cls::ACTION_ICON, owner);
		if (!r)
			r = h->read(IDEA_ICON_CLASS, owner);
		if (!r)
			return Opt<uint32>();
		return Opt<uint32>(r->u32("f40"));
	}
	struct F {
		uint32 cls;
		const char *f;
		uint32 mask;
	};
	static const F fields[12] = {
		{Cls::VIEW, "f3c", 0xffffffffu},
		{Cls::ASSET_REF, "f3c", 0x00ffffffu},
		{Cls::EXPLORABLE, "f44", 0xffffffffu},
		{Cls::LOCATION, "f6c", 0xffffffffu},
		{Cls::VIEWPOINT, "f74", 0xffffffffu},
		{Cls::EMOTION_ICON, "f40", 0xffffffffu},
		{Cls::INVENTORY, "f40", 0xffffffffu},
		// fo-009: nav-hotspot of VCNav 0x14987 registered TL 0x14989 = f30; VCInterfaceItem TL = f48 (16/16)
		{Cls::NAV, "f30", 0xffffffffu},
		{Cls::INTERFACE_ITEM, "f48", 0xffffffffu},
		{Cls::TITLE, "fa0", 0xffffffffu},
		{Cls::NODE, "f68", 0xffffffffu},
		{Cls::EVIDENCE_ICON, "f40", 0xffffffffu},
	};
	for (uint i = 0; i < 12; i++) {
		Opt<Record> r = h->read(fields[i].cls, owner);
		if (r)
			return Opt<uint32>(r->u32(fields[i].f) & fields[i].mask);
	}
	// HYPOTHESIS H126: VCConversationList object registered with TL 0; VCConversation with f3c (fo-027 / fo-029)
	if (rules.h126DialogBox) {
		if (h->has(Cls::CONVERSATION_LIST, owner))
			return Opt<uint32>(0);
		Opt<Record> r = h->read(Cls::CONVERSATION, owner);
		if (r)
			return Opt<uint32>(r->u32("f3c"));
	}
	// HYPOTHESIS H74: VCCharView runtime object registered with f54 (fo-020 0x55e9 → 0x62da)
	if (rules.h74CharView) {
		Opt<Record> r = h->read(Cls::CHAR_VIEW, owner);
		if (r)
			return Opt<uint32>(r->u32("f54"));
	}
	// "every other class: TL 0" was REFUTED by fo-009 (VCNav, VCInterfaceItem): unknown classes have no rule
	return Opt<uint32>();
}

Common::Array<uint32> World::navList(uint32 viewId) const {
	Opt<Record> r = h->read(Cls::VIEW, viewId);
	if (r)
		return h->listOf(Cls::NAV_LIST, r->u32("navList"));
	return Common::Array<uint32>();
}

/** HYPOTHESIS H50 (static): the ViewPoint whose list part contains the View (1657/1657 Views are in exactly one list). */
Opt<uint32> World::viewpointOf(uint32 viewId) const {
	Common::HashMap<uint32, uint32>::const_iterator it = vpOfView.find(viewId);
	if (it == vpOfView.end())
		return Opt<uint32>();
	return Opt<uint32>(it->_value);
}

/** C6: transition kind from the VCNav's HotSpot type (live globals 0x11c/0x11d/0x11e -> 1/2/3, else 0). The type is
 * read from HotSpot.region.kind — HYPOTHESIS H49 for that field link. */
uint32 World::navKind(uint32 vcnav) const {
	Opt<Record> n = h->read(Cls::NAV, vcnav);
	uint32 hs = n ? n->u32("hotSpot") : 0;
	uint32 t = 0;
	Opt<Record> r = h->read(Cls::HOTSPOT, hs);
	if (r) {
		const Value *v = r->field("region");
		if (v && v->tag == Value::kRegionv)
			t = v->i;
	}
	switch (t) {
	case 0x11c:
		return 1;
	case 0x11d:
		return 2;
	case 0x11e:
		return 3;
	default:
		return 0;
	}
}

/** (trigger, event, ActionList) of the triggers in a TriggerList, in list order. */
Common::Array<Tup3<uint32, byte, uint32> > World::triggers(uint32 tl) const {
	Common::Array<Tup3<uint32, byte, uint32> > res;
	Common::Array<uint32> l = h->listOf(Cls::TRIGGER_LIST, tl);
	for (uint i = 0; i < l.size(); i++) {
		Opt<Record> r = h->read(Cls::TRIGGER, l[i]);
		if (r)
			res.push_back(Tup3<uint32, byte, uint32>(l[i], (byte)r->u32("fe8"), r->u32("fe4")));
	}
	return res;
}

// ---- registration and events (C19, C20) ---------------------------------------------------

/** Register `owner`'s TriggerList (C20). Returns the TL, or None if the owner's TL rule is unknown (then nothing is
 * registered — the caller may supply it with `registerTl`). */
Opt<uint32> World::registerOwner(uint32 owner) {
	// H74: the predicted media wrapper of a CharView registers the same owner with TL 0; the CharView object keeps its
	// own TL (its Mouse Click trigger), so the owner's registered TL is not replaced
	int i = indexOf(cvWrapperRegs, owner);
	if (i >= 0) {
		cvWrapperRegs.remove_at(i);
		return Opt<uint32>(0);
	}
	Opt<uint32> tl = triggerListOf(owner);
	if (!tl)
		return Opt<uint32>();
	registerTl(owner, *tl);
	return tl;
}

void World::registerTl(uint32 owner, uint32 tl) {
	registered[owner] = tl;
	if (rules.h59Timer) {
		retain(timerSubs, [owner](const Tup2<uint32, Common::Array<byte> > &x) { return x.first != owner; });
		Common::Array<byte> ids = timerIds(tl);
		if (!ids.empty())
			timerSubs.push_back(Tup2<uint32, Common::Array<byte> >(owner, ids));
	}
}

/** HYPOTHESIS H59 (static, at trigger registration, FUN_00480e70): for every Timer (7) trigger of the TriggerList, every
 * action of its ActionList with a condition prefix whose lhs (rhs) operand is the event context (kind 4) subscribes the
 * owner to the timer id = value of the other operand, kept with the owner. */
Common::Array<byte> World::timerIds(uint32 tl) const {
	Common::Array<byte> ids;
	Common::Array<Tup3<uint32, byte, uint32> > ts = triggers(tl);
	for (uint k = 0; k < ts.size(); k++) {
		if (ts[k].second != Event::TIMER)
			continue;
		Common::Array<uint32> al = h->listOf(Cls::ACTION_LIST, ts[k].third);
		for (uint j = 0; j < al.size(); j++) {
			Opt<Action> act = Action::load(*h, al[j]);
			if (!act)
				continue;
			Opt<Operands> c = act->condition();
			if (!c)
				continue;
			Opt<int32> v;
			if (c->lhsKind == 4)
				v = vars.operand(c->rhs, c->rhsKind);
			else if (c->rhsKind == 4)
				v = vars.operand(c->lhs, c->lhsKind);
			if (v) {
				byte b = (byte)*v;
				if (!contains(ids, b))
					ids.push_back(b);
			}
		}
	}
	return ids;
}

/** HYPOTHESIS H59: registered owners subscribed to timer `id`, registration order (one command per expired id; each
 * object fires Timer iff the id is in its set). Every registered owner is assumed. */
Common::Array<uint32> World::timerSubscribers(byte id) const {
	Common::Array<uint32> res;
	for (uint i = 0; i < timerSubs.size(); i++)
		if (contains(timerSubs[i].second, id))
			res.push_back(timerSubs[i].first);
	return res;
}

/** HYPOTHESIS H90: a Timer (7) fire for expired timer `id`: the timer command builds the event-context map {0: id}
 * that the fire hands to the trigger. The next Timer fire is for expired timer `id` (consumed by that fire). */
void World::timerCtxNext(byte id) {
	timerCtx = id;
}

/** Fire `event` on `owner` (C19): every trigger of the owner's registered TriggerList whose event (fe8) matches posts
 * its ActionList (fe4), in list order. An Activation runs as the owner's own queue command (fo-006), so it starts a new
 * dispatch for C24 ordering. Activation of the View being entered builds its nav-hotspots (C23). */
void World::fire(uint32 owner, byte ev) {
	if (ev == Event::DEACTIVATION)
		livePlayers.erase(owner); // C61: the player is gone with its AssetRef's Deactivation
	devFired(owner, ev); // H167: inventory objects alive
	h76Settle();         // H76
	h89Pump();           // H89: whatever was ahead has run
	h89Fired(owner, ev);
	if (ev == Event::ACTIVATION || (ev == Event::DEACTIVATION && rules.h124DeactOwnDispatch))
		beginDispatch();
	// H89: View cmd 0 posts View cmd 11 (the background) before its trigger actions
	if (ev == Event::ACTIVATION && h89On() && pendingEntry == Opt<uint32>(owner))
		postCmd(WCmd::ViewBuild(owner));
	// H135: a Mouse Click on a line of the shown dialogue box: box hidden + line played before the fire
	bool convClick = ev == Event::MOUSE_CLICK && rules.h135ConversationClick && dboxLine(owner);
	bool convPlayed = convClick && conversationClicked(owner);
	Opt<byte> tctx;
	if (ev == Event::TIMER)
		tctx = timerCtx.take();
	// H146: a one-shot timer's expiry ends it (the timer list no longer holds it)
	if (tctx) {
		byte id = *tctx;
		retain(timersRunning, [id](const Tup2<byte, bool> &x) { return !(x.first == id && !x.second); });
	}
	uint32 tl = registered.contains(owner) ? registered[owner] : 0;
	// C30 / H65: while the restore window is open an Activation marks the object active but fires no trigger (mode 1);
	// mode 2 would fire only for object kinds 3, 4, 5, 6, 0x14 (never seen, kinds not modelled)
	if (ev == Event::ACTIVATION && restoring) {
		if (restoreMode != 1)
			out.push_back(Out::Unimplemented(0, Common::String::format("restore mode %d (only 1 is modelled)", (int)restoreMode)));
		tl = 0;
	}
	if (tl != 0) {
		Common::Array<Tup3<uint32, byte, uint32> > ts = triggers(tl);
		for (uint k = 0; k < ts.size(); k++) {
			uint32 trigger = ts[k].first;
			if (ts[k].second == ev) {
				if (rules.h90EventCtx) {
					// H90: the event-context map is copied into the trigger before its locals are reset
					Opt<Common::Array<Tup2<uint32, int32> > > map;
					if (tctx) {
						Common::Array<Tup2<uint32, int32> > m;
						m.push_back(Tup2<uint32, int32>(0, (int32)*tctx));
						map = m;
					}
					vars.setEventCtx(trigger, map);
				}
				if (rules.h73TriggerLocals)
					vars.resetLocals(trigger);
				Common::Array<uint32> al = h->listOf(Cls::ACTION_LIST, ts[k].third);
				for (uint j = 0; j < al.size(); j++)
					post(Msg(al[j], trigger), PostSrc::Event(owner, ev));
			}
		}
	}
	// H2401: the 2.05 HDB's moves of an activated item (French pictures over RU data), after its own triggers' posts
	if (ev == Event::ACTIVATION && !restoring && rules.h179RelocateIface)
		langRelocate(owner);
	// HYPOTHESIS H68 (fo-017 155.83–156.27: a state-0 command for each of the three icons, right after the clicked
	// icon's 8 action posts; dispatched after the last of them, each followed by its Deactivation)
	if (ev == Event::MOUSE_CLICK && rules.h68IconClickOff && contains(icons, owner)) {
		Common::Array<uint32> all = icons;
		for (uint i = 0; i < all.size(); i++) {
			iconsOff.push_back(all[i]);
			out.push_back(Out::IconOff(all[i]));
		}
	}
	// C296: an ActionIcon click takes the ActionIcons out (state 0 + removal queued behind the click's actions)
	bool isActionIcon = false;
	for (uint i = 0; i < iconObjs.size(); i++)
		if (iconObjs[i].cls == Cls::ACTION_ICON && iconObjs[i].id == owner)
			isActionIcon = true;
	if (ev == Event::MOUSE_CLICK && rules.c296ActionIconClickOff && isActionIcon) {
		Common::Array<uint32> all;
		for (uint i = 0; i < iconObjs.size(); i++)
			if (iconObjs[i].cls == Cls::ACTION_ICON)
				all.push_back(iconObjs[i].id);
		for (uint i = 0; i < all.size(); i++) {
			if (!contains(iconsOff, all[i])) {
				iconsOff.push_back(all[i]);
				out.push_back(Out::IconOff(all[i]));
			}
		}
	}
	if (ev == Event::ACTIVATION && pendingEntry == Opt<uint32>(owner))
		viewActivated(owner);
	if (ev == Event::ACTIVATION) {
		int i = indexOf(pendingChildren, owner);
		if (i >= 0) {
			pendingChildren.remove_at(i);
			createChildren(owner);
		}
	}
	// H126: the CharView's Deactivation removes its dialogue box (fo-029 158.27 Deact 0x590c → 158.45 removal)
	// H207: the deactivation of an ActionIcon / EmotionIcon clears its VCEnabled flag
	if (ev == Event::DEACTIVATION && rules.h207IconDeactClearsFlag &&
	    (h->has(Cls::ACTION_ICON, owner) || h->has(Cls::EMOTION_ICON, owner))) {
		uint32 cls = h->has(Cls::ACTION_ICON, owner) ? Cls::ACTION_ICON : Cls::EMOTION_ICON;
		enabled[key2(cls, owner)] = 0;
	}
	if (ev == Event::DEACTIVATION && dbox && dbox->first == owner)
		removeDbox();
	if (convClick && !convPlayed)
		conversationUnplayed(owner);
	// H139: end of a played line
	if (ev == Event::DEACTIVATION && rules.h138ConversationEnable)
		dboxSeqDeact(owner);
	h76Fired(owner, ev); // H76
	h89Pump();           // H89
}

/** HYPOTHESIS H126 — DisplayDBox (FUN_00481660): a box of the same CharView → nothing; another box → removed first;
 * then the CharView's f48 VCConversationList gets its runtime object (REG TL 0) and is posted (also at a Load). */
void World::displayDbox(uint32 cv) {
	if (dbox && dbox->first == cv)
		return;
	if (dbox)
		removeDbox();
	Opt<Record> r = h->read(Cls::CHAR_VIEW, cv);
	uint32 list = r ? r->u32("f48") : 0;
	if (list == 0 || !h->has(Cls::CONVERSATION_LIST, list))
		return;
	dbox = Tup3<uint32, uint32, Common::Array<Tup2<uint32, Opt<uint32> > > >(cv, list, Common::Array<Tup2<uint32, Opt<uint32> > >());
	dboxShown = false;
	dboxPending.push_back(list);
	out.push_back(Out::Reg(list, Opt<uint32>(0), RegCause::DialogBox(cv)));
	out.push_back(Out::DboxPost(list));
}

/** HYPOTHESIS H126 — the dialogue box's command (cmd 0; no Activation fire): every enabled VCConversation of the list
 * (C15) is built (REG TL f3c) and posted, then activated in list order (fo-027 576.76–577.25). False if no box is
 * pending. */
bool World::dboxRun() {
	if (dboxPending.empty())
		return false;
	uint32 list = dboxPending.front();
	dboxPending.remove_at(0);
	if (!dbox || dbox->second != list)
		return true; // removed meanwhile
	Common::Array<uint32> convs;
	Common::Array<uint32> l = h->listOf(Cls::CONVERSATION_LIST, list);
	for (uint i = 0; i < l.size(); i++)
		if (h->has(Cls::CONVERSATION, l[i]) && isEnabled(Cls::CONVERSATION, l[i]))
			convs.push_back(l[i]);
	for (uint i = 0; i < convs.size(); i++) {
		Opt<uint32> tl = triggerListOf(convs[i]);
		out.push_back(Out::Reg(convs[i], tl, RegCause::Conversation(list)));
	}
	for (uint i = 0; i < convs.size(); i++) {
		pendingChildren.push_back(convs[i]);
		out.push_back(Out::Fire(convs[i], Event::ACTIVATION));
	}
	if (dbox) {
		dbox->third.clear();
		for (uint i = 0; i < convs.size(); i++)
			dbox->third.push_back(Tup2<uint32, Opt<uint32> >(convs[i], Opt<uint32>()));
	}
	// H136: the command ends with the box's state-1 command (fo-027 580.50, fo-029 145.77); H922: a queue command
	// behind the Conversations' Activations (else approximated as at once)
	if (rules.h922DboxShowQueued)
		out.push_back(Out::DboxShowPost(list));
	else
		dboxState(true);
	return true;
}

/** H922: the box's queued state-1 command — the box still of `list` and not shown: state 1 (H136 / H700). */
void World::dboxShowCmd(uint32 list) {
	if (dbox && dbox->second == list && !dboxShown)
		dboxState(true);
}

/** HYPOTHESIS H126 — the box's removal (FUN_004bdc30) deactivates each built Conversation, then its asset. */
void World::removeDbox() {
	if (dboxShown)
		dboxState(false); // state 0 if active (fo-034 145.77, fo-029 158.65)
	if (!dbox)
		return;
	Tup3<uint32, uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > d = *dbox;
	dbox.reset();
	uint32 list = d.second;
	retain(dboxPending, [list](uint32 l) { return l != list; });
	for (uint i = 0; i < d.third.size(); i++) {
		uint32 c = d.third[i].first;
		retain(pendingChildren, [c](uint32 o) { return o != c; });
		out.push_back(Out::Fire(c, Event::DEACTIVATION));
		if (d.third[i].second)
			out.push_back(Out::Fire(*d.third[i].second, Event::DEACTIVATION));
	}
}

/** H1181: the runtime asset object of AssetRef `a` is held by an active icon other than `owner` (or a shown item) */
bool World::iconAssetHeld(uint32 a, uint32 owner) const {
	if (!rules.h1181SharedIconAsset || a == 0)
		return false;
	for (uint i = 0; i < iconsActive.size(); i++)
		if (iconsActive[i].first != owner && contains(iconsActive[i].second, a))
			return true;
	for (uint i = 0; i < invAssets.size(); i++)
		if (invAssets[i].first != owner && contains(invAssets[i].second, a))
			return true;
	for (uint i = 0; i < _layouts.size(); i++)
		for (uint j = 0; j < _layouts[i].second.size(); j++)
			if (_layouts[i].second[j].second == Opt<uint32>(a))
				return true;
	return false;
}

/** HYPOTHESIS H58/H60: what the activation of a layout / item / emotion icon runtime object creates. */
void World::createChildren(uint32 owner) {
	if (h->has(Cls::IFACE_LAYOUT, owner)) {
		// the layout's activation: Activation fired, then for every item of the layout's list that is enabled (C15
		// table, class 0x4f) an item object is built (REG TL f48); then every built item is posted
		Common::Array<uint32> items;
		Common::Array<uint32> l = h->listOf(Cls::IFACE_LAYOUT, owner);
		for (uint i = 0; i < l.size(); i++)
			if (isEnabled(Cls::INTERFACE_ITEM, l[i]))
				items.push_back(l[i]);
		for (uint i = 0; i < items.size(); i++) {
			Opt<uint32> tl = triggerListOf(items[i]);
			out.push_back(Out::Reg(items[i], tl, RegCause::IfaceItem(owner)));
		}
		// H58 order: built items go into the layout's sorted container; the posts walk it
		if (rules.h58ItemOrder)
			items = itemContainerOrder(items);
		for (uint i = 0; i < items.size(); i++) {
			pendingChildren.push_back(items[i]);
			out.push_back(Out::Fire(items[i], Event::ACTIVATION));
		}
		for (uint k = 0; k < _layouts.size(); k++) {
			if (_layouts[k].first == owner) {
				_layouts[k].second.clear();
				for (uint i = 0; i < items.size(); i++)
					_layouts[k].second.push_back(Tup2<uint32, Opt<uint32> >(items[i], Opt<uint32>()));
				break;
			}
		}
	} else if (h->has(Cls::INTERFACE_ITEM, owner)) {
		// the item's activation: asset = the first enabled element of the AssetRefList f44 (its object registers it)
		// → posted
		Opt<Record> r = h->read(Cls::INTERFACE_ITEM, owner);
		uint32 list = r ? r->u32("f44") : 0;
		Opt<uint32> asset = firstEnabledAsset(list);
		// H123: an existing asset object of that AssetRef gets one more holder and is only re-posted: no registration,
		// no Activation (fo-027 314.76 / 315.69 post of 0x4926's object)
		bool shared = false;
		if (rules.h123SharedAssetObject && asset) {
			for (uint k = 0; k < _layouts.size() && !shared; k++)
				for (uint i = 0; i < _layouts[k].second.size(); i++)
					if (_layouts[k].second[i].first != owner && _layouts[k].second[i].second == asset) {
						shared = true;
						break;
					}
		}
		if (asset && !shared) {
			uint32 a = *asset;
			Opt<uint32> tl = triggerListOf(a);
			out.push_back(Out::Reg(a, tl, RegCause::ObjectAsset(owner)));
			out.push_back(Out::Fire(a, Event::ACTIVATION));
		}
		for (uint k = 0; k < _layouts.size(); k++) {
			for (uint i = 0; i < _layouts[k].second.size(); i++)
				if (_layouts[k].second[i].first == owner) {
					_layouts[k].second[i].second = asset;
					break;
				}
		}
	} else if (h->has(Cls::EMOTION_ICON, owner) || h->has(Cls::INVENTORY, owner) || h->has(Cls::EVIDENCE_ICON, owner) ||
	           (rules.h203ActionIconType3 && h->has(Cls::ACTION_ICON, owner)) ||
	           (rules.h206IdeaIconType3 && h->has(IDEA_ICON_CLASS, owner))) {
		// the icon activation (FUN_00470b40): the first enabled element of the AssetRefLists f30, f2c, f3c, in this
		// order — each registers its object, then each is posted.
		// H66: the VCInventory runtime object runs the same icon activation (fo-010, fo-013); same ICON record layout
		// H71: the game-start EvidenceIcon object too (fo-010 64.27 Act 0xdb79 → REG/Act 0xdd7c of f30 0xdb7a)
		// H203 / H206: ActionIcon and IdeaIcon have the same activation
		static const uint32 classes[5] = {Cls::EMOTION_ICON, Cls::INVENTORY, Cls::EVIDENCE_ICON, Cls::ACTION_ICON, IDEA_ICON_CLASS};
		uint32 cls = 0;
		bool found = false;
		for (uint i = 0; i < 5; i++)
			if (h->has(classes[i], owner)) {
				cls = classes[i];
				found = true;
				break;
			}
		assert(found);
		(void)found;
		Opt<Record> r = h->read(cls, owner);
		static const char *const fs[3] = {"f30", "f2c", "f3c"};
		Common::Array<uint32> assets;
		for (uint i = 0; i < 3; i++) {
			Opt<uint32> a = firstEnabledAsset(r ? r->u32(fs[i]) : 0);
			if (a)
				assets.push_back(*a);
		}
		// H1181: an asset object another holder keeps alive is only re-posted (C151: the second fax 0xa186 does not
		// register 0xa182 / 0xa184 / 0xd545 again)
		Common::Array<uint32> fresh;
		for (uint i = 0; i < assets.size(); i++)
			if (!iconAssetHeld(assets[i], owner))
				fresh.push_back(assets[i]);
		for (uint i = 0; i < fresh.size(); i++) {
			Opt<uint32> tl = triggerListOf(fresh[i]);
			out.push_back(Out::Reg(fresh[i], tl, RegCause::ObjectAsset(owner)));
		}
		for (uint i = 0; i < fresh.size(); i++)
			out.push_back(Out::Fire(fresh[i], Event::ACTIVATION));
		if (cls == Cls::INVENTORY) {
			retain(invAssets, [owner](const Tup2<uint32, Common::Array<uint32> > &x) { return x.first != owner; });
			invAssets.push_back(Tup2<uint32, Common::Array<uint32> >(owner, assets));
		}
		// H203–H206: the other icon objects are tracked too (their removal deactivates the assets, as H61)
		bool tracked = cls == Cls::EMOTION_ICON;
		for (uint i = 0; i < iconObjs.size() && !tracked; i++)
			if (iconObjs[i].id == owner)
				tracked = true;
		if (tracked) {
			retain(iconsActive, [owner](const Tup2<uint32, Common::Array<uint32> > &x) { return x.first != owner; });
			iconsActive.push_back(Tup2<uint32, Common::Array<uint32> >(owner, assets));
		}
	} else if (h->has(Cls::CONVERSATION, owner) && rules.h126DialogBox) {
		// H126: the Conversation's cmd 11 builds its asset (first enabled of f2c; fo-027 577.83 cmd 11 → 577.95 REG 0x4503)
		Opt<Record> r = h->read(Cls::CONVERSATION, owner);
		uint32 list = r ? r->u32("f2c") : 0;
		Opt<uint32> asset = firstEnabledAsset(list);
		if (asset) {
			uint32 a = *asset;
			Opt<uint32> tl = triggerListOf(a);
			out.push_back(Out::Reg(a, tl, RegCause::ObjectAsset(owner)));
			out.push_back(Out::Fire(a, Event::ACTIVATION));
		}
		if (dbox) {
			for (uint i = 0; i < dbox->third.size(); i++)
				if (dbox->third[i].first == owner) {
					dbox->third[i].second = asset;
					break;
				}
		}
	} else if (h->has(Cls::CHAR_VIEW, owner)) {
		// H74: the CharView's activation: Activation fired (the triggers' posts above), state-1 command (no trigger
		// effect), the conversation display data (no registration), then, unless the restore window is open (C30), the
		// wrapper (TL 0) is posted (fo-020: posts 190.66–196.93, REG 197.22, wrapper post 197.30)
		if (!restoring) {
			cvWrapperRegs.push_back(owner);
			cvPlayers.push_back(owner);
			out.push_back(Out::Reg(owner, Opt<uint32>(0), RegCause::CharViewPlayer(owner)));
			out.push_back(Out::CharViewPlayer(owner));
		}
	}
}

/** HYPOTHESIS H74 — the command of a CharView's media wrapper runs (FUN_00480fe0; fo-020 215.97): no Activation fires;
 * the first enabled AssetRef of the CharView's f50 list (C15) gets a media player (posted: `Out::PlayerPost`, run by
 * `runPlayer`); none → the wrapper is removed (fo-020). False if no wrapper of `charView` is pending. */
bool World::charViewPlayer(uint32 charView) {
	int i = indexOf(cvPlayers, charView);
	if (i < 0)
		return false;
	cvPlayers.remove_at(i);
	Opt<Record> r = h->read(Cls::CHAR_VIEW, charView);
	uint32 list = r ? r->u32("f50") : 0;
	bool flagged = false;
	int j = indexOf(cvClick, charView);
	if (j >= 0) {
		cvClick.remove_at(j);
		flagged = true;
	}
	Opt<uint32> asset = firstEnabledAsset(list);
	if (asset) {
		cvAssets.push_back(Tup2<uint32, uint32>(*asset, charView));
		out.push_back(Out::PlayerPost(*asset));
		if (flagged) {
			// H601: the wrapper lives on with the player; when it is removed is not traced
			out.push_back(Out::Unimplemented(0, Common::String::format("H601: teleport click of CharView 0x%x after its wrapper's player not modelled", charView)));
		}
	} else if (flagged) {
		// H601: none → the wrapper is removed (fo-068 160.561), its Deactivation queues a mouse command at the centre of
		// the CharView's f2c rect
		const Value *v = r ? r->field("f2c") : nullptr;
		if (v && v->tag == Value::kRegionv) {
			int32 l = v->rect[0], t = v->rect[1], rr = v->rect[2], b = v->rect[3];
			out.push_back(Out::MouseCommand(l + ((rr - l) >> 1), t + ((b - t) >> 1)));
		}
	}
	return true;
}

/** HYPOTHESIS H66 — the start-icon builder (FUN_00477940), called by SetStartView after the View setup. Each created
 * object is registered by its constructor (the common icon base: TL f40), posted and activated.
 * 1. VCInventory 0x4b — new game: each enabled one (C15), objId order; Load: the save's VCGameState la0 list.
 * 2. every enabled VCEmotionIcon 0x48 (as PreloadEmIcon, H60), activated.
 * 3. every enabled VCActionIcon 0x47, activated.
 * 4. Load only: VCEvidenceIcon 0x49 from the ldc list ([id][active], activated iff active ≠ 0) and l118 (kit icons).
 * Not modelled (logged) without H67: the Load-only restore of the l64 and l154 lists. */
void World::startIcons(uint32 action, bool load) {
	RegCause cause = RegCause::StartIcon(action, load);
	Common::Array<Tup3<uint32, uint32, bool> > created; // (class, objId, activated)
	if (load && rules.h67SavedMediaTimers) {
		restoreMediaTimers(action);
	} else if (load) {
		static const char *const fs[2] = {"l64", "l154"};
		for (uint i = 0; i < 2; i++) {
			Opt<Common::Array<Common::Array<uint32> > > l = savedList(fs[i], 12);
			if (l && !l->empty())
				out.push_back(Out::Unimplemented(action, Common::String::format("H66: Load restore of VCGameState %s not modelled", fs[i])));
		}
	}
	if (load) {
		Common::Array<Common::Array<uint32> > l = savedList("la0", 4).unwrapOr(Common::Array<Common::Array<uint32> >());
		for (uint i = 0; i < l.size(); i++)
			if (h->has(Cls::INVENTORY, l[i][0]))
				created.push_back(Tup3<uint32, uint32, bool>(Cls::INVENTORY, l[i][0], true));
	} else {
		Common::Array<uint32> e = enabledOf(Cls::INVENTORY);
		for (uint i = 0; i < e.size(); i++)
			created.push_back(Tup3<uint32, uint32, bool>(Cls::INVENTORY, e[i], true));
	}
	{
		Common::Array<uint32> e = enabledOf(Cls::EMOTION_ICON);
		for (uint i = 0; i < e.size(); i++)
			created.push_back(Tup3<uint32, uint32, bool>(Cls::EMOTION_ICON, e[i], true));
		e = enabledOf(Cls::ACTION_ICON);
		for (uint i = 0; i < e.size(); i++)
			created.push_back(Tup3<uint32, uint32, bool>(Cls::ACTION_ICON, e[i], true));
	}
	Common::Array<uint32> kitIds;
	if (load) {
		Common::Array<Common::Array<uint32> > l = savedList("ldc", 8).unwrapOr(Common::Array<Common::Array<uint32> >());
		for (uint i = 0; i < l.size(); i++)
			if (h->has(Cls::EVIDENCE_ICON, l[i][0]))
				created.push_back(Tup3<uint32, uint32, bool>(Cls::EVIDENCE_ICON, l[i][0], l[i][1] != 0));
		l = savedList("l118", 4).unwrapOr(Common::Array<Common::Array<uint32> >());
		for (uint i = 0; i < l.size(); i++)
			if (h->has(Cls::EVIDENCE_ICON, l[i][0])) {
				created.push_back(Tup3<uint32, uint32, bool>(Cls::EVIDENCE_ICON, l[i][0], false));
				kitIds.push_back(l[i][0]);
			}
	}
	for (uint k = 0; k < created.size(); k++) {
		uint32 cls = created[k].first, id = created[k].second;
		bool act = created[k].third;
		Opt<uint32> tl = triggerListOf(id);
		out.push_back(Out::Reg(id, tl, cause));
		if (cls == Cls::EMOTION_ICON) {
			if (!contains(icons, id))
				icons.push_back(id);
			pendingChildren.push_back(id);
		} else if (cls == Cls::INVENTORY) {
			pendingChildren.push_back(id);
		} else if (cls == Cls::ACTION_ICON && rules.h203ActionIconType3) {
			// H203: the ActionIcon's activation builds its assets (the icon activation) and queues state 1
			iconObjs.push_back(IconObj(cls, id, false));
			if (act)
				pendingChildren.push_back(id);
		} else if (cls == Cls::EVIDENCE_ICON && rules.h205EvidenceIconType3) {
			// H205: ldc (not kit, state 1 iff active) and l118 (kit) EvidenceIcons
			// H702: kit = listed in l118 (was `!act`, which made an inactive ldc entry a kit icon)
			bool kit = rules.h702EvidenceSave ? contains(kitIds, id) : !act;
			iconObjs.push_back(IconObj(cls, id, kit));
			if (act) {
				pendingChildren.push_back(id);
			} else if (rules.h702EvidenceSave && !kit) {
				// H702: a built non-kit icon in state 0 (enabled, not yet displayed by DispEvIcons) is still an
				// activated object (H205's Enable posts it) — activated here, no state command
				pendingChildren.push_back(id);
				out.push_back(Out::Fire(id, Event::ACTIVATION));
			}
		} else if (act) {
			out.push_back(Out::Unimplemented(action, Common::String::format("H66: activation of class 0x%x object 0x%x: children not decoded", cls, id)));
		}
		if (act) {
			out.push_back(Out::Fire(id, Event::ACTIVATION));
			// H66: the state-1 command (H203 / H204 / H205 bookkeeping)
			bool st;
			if (cls == Cls::EMOTION_ICON)
				st = rules.h204EmotionIconType3;
			else if (cls == Cls::ACTION_ICON)
				st = rules.h203ActionIconType3;
			else if (cls == Cls::EVIDENCE_ICON)
				st = rules.h205EvidenceIconType3;
			else
				st = false;
			if (st)
				iconSetState(id, true);
		}
	}
	// H126 (static, the start-icon builder's tail, load only): VCGameState f1a4 names the CharView whose dialogue box
	// was open → its box is rebuilt as by DisplayDBox (fo-029 129.30 REG 0x590d, posted; save fo-028-end.x f1a4 = 0x590c)
	if (load && rules.h126DialogBox) {
		uint32 cv = 0;
		const Class *c = gam->cls(Cls::GAME_STATE);
		if (c && !c->objects.empty()) {
			Opt<Record> r = gam->read(Cls::GAME_STATE, c->objects[0].first);
			if (r)
				cv = r->u32("f1a4");
		}
		if (cv != 0 && h->has(Cls::CHAR_VIEW, cv))
			displayDbox(cv);
	}
}

/** HYPOTHESIS H67 — the Load-only head of the start-icon builder (before the start icons): VCGameState f1a8 = a
 * VCIFaceLayout to show (H732); l64: per 12-byte record [AssetRef][flag][position] a media player (flag = looping,
 * position = start) is posted (fo-013 134.30 REG 0x76bf TL 0, 135.22 Act); l154: per record [id][ms][periodic] a
 * type-2 action message is built and posted (fo-013 116.01 → run 135.77 type 2 → timer armed 0x733b ms). */
void World::restoreMediaTimers(uint32 action) {
	const Class *c = gam->cls(Cls::GAME_STATE);
	Opt<Record> r;
	if (c && !c->objects.empty())
		r = gam->read(Cls::GAME_STATE, c->objects[0].first);
	if (r) {
		if (rules.h1603FlightSaved) {
			// H1603: the flashlight globals from b190 / b191 / b192
			dev.flight = {(byte)r->u32("b190"), (byte)r->u32("b191"), (byte)r->u32("b192")};
			dev.flightKnown = true;
		}
		uint32 layout = r->u32("f1a8");
		if (layout != 0 && rules.h732LoadLayout && h->has(Cls::IFACE_LAYOUT, layout)) {
			// H732 (post-hoc fo-061 / fo-063 / fo-064): the layout is built (REG TL 0, right after the start View's REG),
			// posted and set as View like SetIFLAsView (H58 / H130)
			layoutCmd(action, layout, 0);
			if (rules.h130HitChain && !contains(layoutsAsView, layout))
				layoutsAsView.push_back(layout);
		} else if (layout != 0) {
			out.push_back(Out::Unimplemented(action, Common::String::format("H67: Load shows the saved VCIFaceLayout 0x%x (not modelled)", layout)));
		}
	}
	Common::Array<Common::Array<uint32> > l = savedList("l64", 12).unwrapOr(Common::Array<Common::Array<uint32> >());
	for (uint i = 0; i < l.size(); i++) {
		uint32 asset = l[i][0];
		if (!h->has(Cls::ASSET_REF, asset)) {
			out.push_back(Out::Unimplemented(action, Common::String::format("H67: saved player 0x%x is not an AssetRef", asset)));
			continue;
		}
		restoredPlayers.push_back(Tup2<uint32, uint32>(asset, action));
		restoredPos[asset] = l[i][2];
		if (rules.h100PlayerMode && l[i][1] != 0)
			loopingPlayers[asset] = true;
		out.push_back(Out::PlayerPost(asset));
	}
	l = savedList("l154", 12).unwrapOr(Common::Array<Common::Array<uint32> >());
	for (uint i = 0; i < l.size(); i++) {
		restoredTimers.push_back(Tup3<byte, uint32, bool>((byte)l[i][0], l[i][1], l[i][2] != 0));
		post(Msg(0, 0), PostSrc::Restore());
	}
}

/** HYPOTHESIS H67: the oldest restored media player's command runs (fo-013 134.10 → REG 0x76bf TL 0 134.30, Act
 * 135.22): its AssetRef is registered and activated. False if no restored player is pending. */
bool World::runPlayer() {
	if (restoredPlayers.empty()) {
		// H74: a CharView wrapper's player (same player class; untraced — no enabled f50 asset in fo-020)
		if (cvAssets.empty())
			return false;
		uint32 asset = cvAssets.front().first, charView = cvAssets.front().second;
		cvAssets.remove_at(0);
		Opt<uint32> tl = triggerListOf(asset);
		played[asset] = true;
		out.push_back(Out::Reg(asset, tl, RegCause::CharViewAsset(charView)));
		out.push_back(Out::Fire(asset, Event::ACTIVATION));
		return true;
	}
	uint32 asset = restoredPlayers.front().first, action = restoredPlayers.front().second;
	restoredPlayers.remove_at(0);
	Opt<uint32> tl = triggerListOf(asset);
	played[asset] = true;
	out.push_back(Out::Reg(asset, tl, RegCause::RestoredPlayer(action)));
	out.push_back(Out::Fire(asset, Event::ACTIVATION));
	return true;
}

/** HYPOTHESIS H145 (H84 path): the media of `asset`'s player ended and the (non-looping) player was removed → the
 * AssetRef's Deactivation, if the core played it. False otherwise (an asset the core did not play, a looping one) */
bool World::mediaEnd(uint32 asset) {
	if (!rules.h145MediaEndInput || loopingPlayers.contains(asset))
		return false;
	if (!played.contains(asset))
		return false;
	played.erase(asset);
	out.push_back(Out::Fire(asset, Event::DEACTIVATION));
	return true;
}

/** HYPOTHESIS H68: the state-0 command of `icon` posted by an icon click runs: an active icon is deactivated, then its
 * assets (as H61); the object leaves the "exists" list. False if no such command is pending. */
bool World::iconOff(uint32 icon) {
	int i = indexOf(iconsOff, icon);
	if (i < 0)
		return false;
	iconsOff.remove_at(i);
	// C296: an ActionIcon's state 0 + removal (bar_place 0, Deactivation, assets)
	for (uint k = 0; k < iconObjs.size(); k++)
		if (iconObjs[k].cls == Cls::ACTION_ICON && iconObjs[k].id == icon) {
			iconRemove(icon);
			return true;
		}
	retain(icons, [icon](uint32 x) { return x != icon; });
	if (rules.h204EmotionIconType3)
		iconSetState(icon, false); // H68's command is the state-0 command
	for (uint k = 0; k < iconsActive.size(); k++) {
		if (iconsActive[k].first == icon) {
			Tup2<uint32, Common::Array<uint32> > x = iconsActive[k];
			iconsActive.remove_at(k);
			out.push_back(Out::Fire(x.first, Event::DEACTIVATION));
			for (uint j = 0; j < x.second.size(); j++)
				if (!iconAssetHeld(x.second[j], x.first))
					out.push_back(Out::Fire(x.second[j], Event::DEACTIVATION));
			break;
		}
	}
	return true;
}

/** HYPOTHESIS H69 — application start (traced fo-005 / fo-009 / fo-017 4.9–20.5 s): AssetRef 0xf3d6 is registered (TL 0)
 * and posted; then, for each id of the exe's startup cursor list (`exetables` `cursors`, 12 ids) that exists as a
 * VCCursor, a cursor object is registered (TL 0, H57) and posted, then an ownerless cursor. The queue then runs: Act
 * 0xf3d6; per cursor the asset of the first enabled AssetRef of its f38 (an asset object that exists already is not
 * registered or activated again: 0xea2e shares 0x116c with 0x11e), Act asset, then Act cursor. */
void World::startup() {
	const uint32 SOUND = 0xf3d6;
	auto reg = [this](uint32 owner) {
		Opt<uint32> tl = triggerListOf(owner);
		out.push_back(Out::Reg(owner, tl, RegCause::Startup()));
	};
	reg(SOUND);
	Common::Array<uint32> cursors;
	const Common::Array<uint32> &ec = h->exe->cursors;
	for (uint i = 0; i < ec.size(); i++)
		if (h->has(Cls::CURSOR, ec[i]))
			cursors.push_back(ec[i]);
	for (uint i = 0; i < cursors.size(); i++)
		reg(cursors[i]);
	reg(0);
	out.push_back(Out::Fire(SOUND, Event::ACTIVATION));
	Common::Array<uint32> built;
	built.push_back(SOUND);
	cursors.push_back(0);
	for (uint i = 0; i < cursors.size(); i++) {
		uint32 c = cursors[i];
		uint32 list = 0;
		if (c != 0) {
			Opt<Record> r = h->read(Cls::CURSOR, c);
			list = r ? r->u32("f38") : 0;
		}
		Opt<uint32> a = firstEnabledAsset(list);
		if (a && !contains(built, *a)) {
			built.push_back(*a);
			reg(*a);
			out.push_back(Out::Fire(*a, Event::ACTIVATION));
		}
		out.push_back(Out::Fire(c, Event::ACTIVATION));
	}
}

/** HYPOTHESIS H71 — game start FUN_0048cd70 (new game: main menu "New"; Load: SaveLoadComit). In order: the AI icon's
 * update builds, unless it exists, the EvidenceIcon object 0xdb79 (H69; TL f40) and posts it; the VCGameState object is
 * registered (the save's class-0x57 record, or a new one — objId 0x14cb in every new-game trace; TL 0, never
 * activated); then every VCTitle (class 0x27) is built (TL fa0) and posted.
 * C86: the values of the 24 RegPreferences variables (the host's Preferences as the game sees them); unknown ones left
 * out */
Common::Array<Tup2<uint32, int32> > World::prefValues() const {
	Common::Array<Tup2<uint32, int32> > res;
	for (uint i = 0; i < PREF_VARS.size(); i++) {
		Opt<int32> x = vars.get(PREF_VARS[i]);
		if (x)
			res.push_back(Tup2<uint32, int32>(PREF_VARS[i], *x));
	}
	return res;
}

/** C86: the host's Preferences written into their variables (each keeps its type, as RegPreferences' read-back, H81
 * state 5) */
void World::setPrefs(Slice<Tup2<uint32, int32> > prefs) {
	for (uint i = 0; i < prefs.size(); i++) {
		Opt<byte> t = vars.typ(prefs[i].first);
		if (t)
			vars.setNative(prefs[i].first, Opt<int32>(prefs[i].second), *t);
	}
}

void World::gameStart() {
	const uint32 ICON = 0xdb79;
	// H141 (static: the game start removes the app kinds 0x1e / 0x1f …; fo-030 82.19–89.45): the shown layouts (the
	// load screen) and their items / assets are removed with no traced Deactivation
	if (rules.h141GameStartLayouts) {
		Common::Array<uint32> gone;
		for (uint i = 0; i < _layouts.size(); i++) {
			gone.push_back(_layouts[i].first);
			for (uint j = 0; j < _layouts[i].second.size(); j++)
				gone.push_back(_layouts[i].second[j].first);
		}
		_layouts.clear();
		retain(pendingChildren, [&gone](uint32 o) { return !contains(gone, o); });
	}
	if (!gameIcon && h->has(Cls::EVIDENCE_ICON, ICON)) {
		gameIcon = true;
		Opt<uint32> tl = triggerListOf(ICON);
		out.push_back(Out::Reg(ICON, tl, RegCause::GameStart()));
		pendingChildren.push_back(ICON);
		out.push_back(Out::Fire(ICON, Event::ACTIVATION));
	}
	uint32 state = 0x14cb;
	const Class *gc = gam->cls(Cls::GAME_STATE);
	if (gc && !gc->objects.empty())
		state = gc->objects[0].first;
	out.push_back(Out::Reg(state, Opt<uint32>(0), RegCause::GameStart()));
	Common::Array<uint32> titles;
	if (const Class *c = h->cls(Cls::TITLE))
		for (uint i = 0; i < c->objects.size(); i++)
			titles.push_back(c->objects[i].first);
	for (uint i = 0; i < titles.size(); i++) {
		Opt<uint32> tl = triggerListOf(titles[i]);
		out.push_back(Out::Reg(titles[i], tl, RegCause::GameStart()));
		out.push_back(Out::Fire(titles[i], Event::ACTIVATION));
	}
}

/** Objects of `cls` in XFiles.hdb (objId order) that are enabled now (C15). */
Common::Array<uint32> World::enabledOf(uint32 cls) const {
	Common::Array<uint32> res;
	const Class *c = h->cls(cls);
	if (!c)
		return res;
	for (uint i = 0; i < c->objects.size(); i++)
		if (isEnabled(cls, c->objects[i].first))
			res.push_back(c->objects[i].first);
	return res;
}

/** A list blob of the save's VCGameState (H66): little-endian u32 records of `size` bytes (the blob's length / size
 * records). None if the gam has no VCGameState or no such blob. */
Opt<Common::Array<Common::Array<uint32> > > World::savedList(const Common::String &field, uint size) const {
	typedef Opt<Common::Array<Common::Array<uint32> > > R;
	const Class *c = gam->cls(Cls::GAME_STATE);
	if (!c || c->objects.empty())
		return R();
	Opt<Record> r = gam->read(Cls::GAME_STATE, c->objects[0].first);
	if (!r)
		return R();
	Opt<BlobRef> b = r->blob(field.c_str());
	if (!b)
		return R();
	if (b->len == 0)
		return R(Common::Array<Common::Array<uint32> >());
	const byte *bytes = gam->blobBytes(*b);
	if (!bytes)
		return R();
	Common::Array<Common::Array<uint32> > res;
	for (uint o = 0; size > 0 && o + size <= b->len; o += size) {
		Common::Array<uint32> rec;
		for (uint w = 0; w + 4 <= size; w += 4)
			rec.push_back(READ_LE_UINT32(bytes + o + w));
		res.push_back(rec);
	}
	return R(res);
}

/** First enabled AssetRef of an AssetRefList (not in the C15 table → enabled). */
Opt<uint32> World::firstEnabledAsset(uint32 list) const {
	if (list == 0)
		return Opt<uint32>();
	Common::Array<uint32> l = h->listOf(Cls::ASSET_REF_LIST, list);
	for (uint i = 0; i < l.size(); i++)
		if (isEnabled(Cls::ASSET_REF, l[i]))
			return Opt<uint32>(l[i]);
	return Opt<uint32>();
}

// ---- queue (C24) --------------------------------------------------------------------------

void World::post(Msg msg, const PostSrc &src) {
	uint at = started ? MIN<uint>(ins, queue.size()) : queue.size();
	queue.insert_at(at, QItem::Msg(msg));
	if (started)
		ins += 1;
	h76Inserted(at); // H76
	out.push_back(Out::Post(msg, src));
}

/** HYPOTHESIS H201: a message the main loop posts from a native timer's command list goes to the back of the queue, not
 * to the C24 insert point. */
void World::postBack(Msg msg, const PostSrc &src) {
	uint at = queue.size();
	queue.push_back(QItem::Msg(msg));
	h76Inserted(at); // H76
	out.push_back(Out::Post(msg, src));
}

/** A queue command starts running: later posts go to the front (C24). */
void World::beginDispatch() {
	started = true;
	ins = 0;
}

/** The queued action messages, queue order (H89 commands left out). */
Common::Array<Msg> World::pending() const {
	Common::Array<Msg> res;
	for (uint i = 0; i < queue.size(); i++)
		if (queue[i].tag == QItem::kQMsg)
			res.push_back(queue[i].msg);
	return res;
}

/** Dispatch the head of the queue (C24 FIFO + front insertion). */
Opt<Msg> World::next() {
	h76Settle(); // H76
	h89Pump();   // H89
	h89FlushTo(Opt<uint32>());
	if (queue.empty() || queue[0].tag != QItem::kQMsg)
		return Opt<Msg>();
	Msg m = queue[0].msg;
	queue.remove_at(0);
	h76Removed(0);
	beginDispatch();
	return Opt<Msg>(m);
}

/** Dispatch a specific action out of order (used by a driver to follow an external schedule). */
Opt<Msg> World::take(uint32 action) {
	h76Settle(); // H76
	h89Pump();   // H89
	h89FlushTo(Opt<uint32>(action));
	int i = -1;
	for (uint k = 0; k < queue.size(); k++)
		if (queue[k].tag == QItem::kQMsg && queue[k].msg.action == action) {
			i = (int)k;
			break;
		}
	if (i < 0)
		return Opt<Msg>();
	if (h76Behind(i))
		h76Release(); // H76: a message behind the held fires runs → they ran before it
	Msg m = queue[i].msg;
	queue.remove_at(i);
	h76Removed(i);
	beginDispatch();
	return Opt<Msg>(m);
}

// ---- interpreter (C17, C21, H43 cases with confirmed rules) --------------------------------

/** Condition of an action (C21): no prefix -> true; prefix -> H46 operand pair (C22). */
Opt<bool> World::condition(const Msg &msg) {
	uint32 action = msg.action;
	Opt<uint32> ctx;
	if (rules.h73TriggerLocals || rules.h90EventCtx)
		ctx = msg.trigger;
	if (action == 0 && (!restoredTimers.empty() || !engineLayouts.empty() || !engineEnables.empty() ||
	                    !engineTimerStops.empty() || (rules.h623AiClick && !px.engineViews.empty()))) {
		// H67: a restored timer message has no condition prefix (fo-013 135.44 action_cond 0 → 1); H70 the same for the
		// menu's type-5 message (fo-017 48.71)
		out.push_back(Out::Cond(action, Opt<bool>(true)));
		return Opt<bool>(true);
	}
	Opt<bool> v;
	Opt<Action> a = Action::load(*h, action);
	if (a) {
		Opt<Operands> c = a->condition();
		if (c) {
			// kind 1 needs H73 (the trigger is passed for H90 too)
			if (!rules.h73TriggerLocals && (c->lhsKind == 1 || c->rhsKind == 1))
				v = Opt<bool>();
			else
				v = vars.conditionIn(*c, ctx);
		} else {
			v = Opt<bool>(true);
		}
	}
	out.push_back(Out::Cond(action, v));
	return v;
}

/** Run an action whose condition held (interpreter FUN_00433540, switch on type & 0x7f). */
void World::execute(Msg msg) {
	executeMsg(msg);
	h76Settle(); // H76: the last action ahead of held fires has run
	h89Pump();   // H89
}

void World::executeMsg(Msg msg) {
	if (msg.action == 0) {
		if (!restoredTimers.empty()) {
			// H67: the restored type-2 message (mode 0): start timer `id` with the saved remaining ms
			Tup3<byte, uint32, bool> t = restoredTimers.front();
			restoredTimers.remove_at(0);
			byte id = t.first;
			out.push_back(Out::Exec(0, 2));
			retain(timersRunning, [id](const Tup2<byte, bool> &x) { return x.first != id; });
			timersRunning.push_back(Tup2<byte, bool>(id, t.third));
			out.push_back(Out::Timer(id, Opt<Tup2<uint32, bool> >(tup(t.second, t.third))));
			return;
		}
		if (!engineLayouts.empty()) {
			// H70: the engine-built show runs as type 5 (fo-017 48.997 action_exec 0 type 5 → t5_layout)
			Tup2<uint32, byte> l = engineLayouts.front();
			engineLayouts.remove_at(0);
			out.push_back(Out::Exec(0, 5));
			layoutCmd(0, l.first, l.second);
			return;
		}
		if (!engineTimerStops.empty()) {
			// H146: the engine-built stop runs as type 2 mode 1
			byte id = engineTimerStops.front();
			engineTimerStops.remove_at(0);
			out.push_back(Out::Exec(0, 2));
			retain(timersRunning, [id](const Tup2<byte, bool> &x) { return x.first != id; });
			out.push_back(Out::Timer(id, Opt<Tup2<uint32, bool> >()));
			return;
		}
		if (!engineEnables.empty()) {
			// H97: the engine-built Enable / Disable (class, objId, state) runs as type 3
			Tup3<uint32, uint32, byte> e = engineEnables.front();
			engineEnables.remove_at(0);
			out.push_back(Out::Exec(0, 3));
			enableTarget(0, e.second, e.first, e.third);
			return;
		}
		if (!px.engineViews.empty()) {
			// H192: the engine-built Set View runs as type 4
			uint32 v = px.engineViews.front();
			px.engineViews.remove_at(0);
			runEngineView(v);
			return;
		}
	}
	Opt<Action> oa = Action::load(*h, msg.action);
	if (!oa) {
		out.push_back(Out::Unimplemented(msg.action, "VCAction not in XFiles.hdb"));
		return;
	}
	const Action a = *oa;
	out.push_back(Out::Exec(a.id, a.typ));
	Slice<byte> body = a.body();
	byte t = a.kind();
	if (t == 0)
		execVariable(a, body, msg.trigger);
	else if (t == 1)
		execPlay(a, body);
	else if (t == 2 && rules.h59Timer)
		execTimer(a, body);
	else if (t == 3)
		execEnable(a, body);
	else if (t == 4)
		execSetView(a, body);
	else if (t == 5 && rules.h58IfaceLayout)
		execLayout(a, body);
	else if (t == 6)
		execProc(a, body, msg.trigger);
	else if (t == 7 && rules.h67SavedMediaTimers)
		execPlay(a, body);
	else
		out.push_back(Out::UnknownType(a.id, t));
}

/** type 0: variable op on the operand pair after the optional prefix (H46, C22) */
void World::execVariable(const Action &a, Slice<byte> body, uint32 trigger) {
	Opt<uint32> ctx;
	if (rules.h73TriggerLocals)
		ctx = trigger;
	Opt<Operands> p = Operands::parse(body);
	SetResult result = p ? vars.applyIn(*p, ctx) : SetResult::UnknownOp(0xff);
	out.push_back(Out::SetVar(a.id, result));
}

/** type 1: play an AssetRefList (C23: blob [u32 AssetRefList][u8]; the AssetRef is registered and activated). Which
 * element plays is HYPOTHESIS H48 (first enabled). */
void World::execPlay(const Action &a, Slice<byte> body) {
	Opt<uint32> ol = be32(body, 0);
	if (!ol) {
		out.push_back(Out::Unimplemented(a.id, "type 1: short blob"));
		return;
	}
	uint32 list = *ol;
	if (!rules.h48PlayFirstEnabled) {
		out.push_back(Out::Unimplemented(a.id, Common::String::format("type 1: play AssetRefList 0x%x (element choice = H48, disabled)", list)));
		return;
	}
	byte mode = body.get(4) ? *body.get(4) : 1;
	if (rules.h100PlayerMode && mode != 1 && mode != 2) {
		// H100: mode 3 = stop the list's players (untraced), other modes: no case (mode 3 walks every element: an
		// existing player loses its looping mark and its movie is stopped; it then ends like a media end: removed →
		// Deactivation of the AssetRef (fo-025 0xd281 874.58 → removals 885.14 / 885.55, Deact 0xcc41 885.72; post-hoc)
		if (mode == 3) {
			Common::Array<uint32> l = h->listOf(Cls::ASSET_REF_LIST, list);
			for (uint i = 0; i < l.size(); i++) {
				uint32 x = l[i];
				bool known = loopingPlayers.contains(x);
				loopingPlayers.erase(x);
				if (known)
					played.erase(x); // H145: its Deactivation is the stop's (the media end that follows adds none)
				out.push_back(Out::PlayerStop(x, known));
			}
		}
		return;
	}
	Common::Array<uint32> assets = h->listOf(Cls::ASSET_REF_LIST, list);
	for (uint i = 0; i < assets.size(); i++) {
		uint32 asset = assets[i];
		if (!isEnabled(Cls::ASSET_REF, asset))
			continue;
		if (rules.h100PlayerMode) {
			// H100: a player for the AssetRef exists → no new player (fo-023 0x1238a at 1033.6 / 1177.8)
			if (loopingPlayers.contains(asset))
				return;
			if (mode == 2)
				loopingPlayers[asset] = true;
		}
		if (rules.c61OnePlayer) {
			// C61 (fo-076; fo-127 119.102: 0x8b1e plays 0x5bbe while its player from 114.916 still runs → no REG): the
			// AssetRef's player exists → no second one, whatever the mode
			if (livePlayers.contains(asset))
				return;
			livePlayers[asset] = true;
		}
		Opt<uint32> tl = triggerListOf(asset);
		played[asset] = true;
		out.push_back(Out::Reg(asset, tl, RegCause::PlayAsset(a.id)));
		// C23: each played AssetRef is registered and activated (fo-005 0x4d6a, fo-009 0x8c96: REG then Act)
		out.push_back(Out::Fire(asset, Event::ACTIVATION));
		break;
	}
}

/** HYPOTHESIS H59 — type 2 (FUN_00428700): blob `[u32 ms][u8 id][u8 flags]` (id = byte 4, mode = byte 5 & 0x7f, periodic
 * = byte 5 & 0x80). A running timer with the same id is killed first (the timer list); mode 0 → new timer; mode 1 →
 * pending expirations of the id dropped. */
void World::execTimer(const Action &a, Slice<byte> body) {
	Opt<uint32> ms = be32(body, 0);
	const byte *pid = body.get(4), *pflags = body.get(5);
	if (!ms || !pid || !pflags) {
		out.push_back(Out::Unimplemented(a.id, "type 2: short blob"));
		return;
	}
	byte id = *pid, flags = *pflags;
	retain(timersRunning, [id](const Tup2<byte, bool> &x) { return x.first != id; });
	byte m = flags & 0x7f;
	if (m == 0) {
		timersRunning.push_back(Tup2<byte, bool>(id, (flags & 0x80) != 0));
		out.push_back(Out::Timer(id, Opt<Tup2<uint32, bool> >(tup(*ms, (flags & 0x80) != 0))));
	} else if (m == 1) {
		out.push_back(Out::Timer(id, Opt<Tup2<uint32, bool> >()));
	} else {
		out.push_back(Out::Timer(id, Opt<Tup2<uint32, bool> >()));
		out.push_back(Out::Unimplemented(a.id, Common::String::format("type 2: mode %u", (uint)m)));
	}
}

/** HYPOTHESIS H58 — type 5 (FUN_0044ec80): blob `[u32 VCIFaceLayout][u8 mode]`. Mode 0: unless a runtime object of that
 * layout exists, build one (REG TL 0) and post it; its activation builds the items (`createChildren`). Mode 1: if it
 * exists, its removal is posted — traced effect (fo-009): Deactivation of every item, each followed by its asset; the
 * layout itself gets no Deactivation. A layout that is not shown: nothing (fo-009 0x14579 → 0x7f94). */
void World::execLayout(const Action &a, Slice<byte> body) {
	Opt<uint32> layout = be32(body, 0);
	const byte *mode = body.get(4);
	if (!layout || !mode) {
		out.push_back(Out::Unimplemented(a.id, "type 5: short blob"));
		return;
	}
	layoutCmd(a.id, *layout, *mode);
}

/** HYPOTHESIS H70 / H140: a menu opens the load screen (load mode, "return to the menu" set, show 0x142ca) or the save
 * screen (save mode, "return to the menu" = `fromMenu`, show 0x14269) */
void World::menuScreen(uint32 layout, bool fromMenu) {
	if (rules.h143SaveComit)
		saveFromMenu = fromMenu;
	engineLayout(layout, 0);
}

/** H143 / H403: SaveLoadComit(arg). Save mode, arg ≠ 0: the typed name, else the slot's name; none → the game's message
 * box and nothing else (logged); else the save is written (`Out::SaveGame`; the "overwrite?" box is not modelled —
 * answered yes) and the screen closes. Load mode, arg ≠ 0: a named slot is loaded (`Out::LoadGame`; the game start then
 * drops the screen, H141). arg 0: the screen closes. */
void World::saveComit(uint32 action, uint32 arg) {
	bool load = loadScreen();
	bool data = rules.h403SaveScreenData;
	if (arg != 0 && data) {
		uint slot = saveSlot % SAVE_SLOTS;
		if (load) {
			if (!saveNames[slot].empty())
				out.push_back(Out::LoadGame(slot));
			return;
		}
		Common::String typed = saveEdit ? *saveEdit : Common::String();
		typed.trim();
		Common::String name = typed.empty() ? saveNames[slot] : typed;
		if (name.empty() && !saveNameUnknown) {
			out.push_back(Out::Unimplemented(action, "H403: save without a name (message box 0x20)"));
			return;
		}
		if (!name.empty()) {
			saveNames[slot] = name;
			out.push_back(Out::SaveGame(slot, name));
		}
		saveEdit.reset();
		saveNameUnknown = false;
	}
	closeSaveScreen(arg == 0 && load ? LOAD_SCREEN : SAVE_SCREEN);
	if (saveFromMenu && data)
		out.push_back(Out::MainMenu(action));
}

/** "The screen closes": a hide of the screen `on`; opened from the menu, hides of both screens follow (a hide of a
 * screen not shown does nothing: fo-030 records the save screen hidden twice, H143). */
void World::closeSaveScreen(uint32 on) {
	Common::Array<uint32> screens;
	screens.push_back(on);
	if (saveFromMenu) {
		screens.push_back(SAVE_SCREEN);
		screens.push_back(LOAD_SCREEN);
	}
	for (uint i = 0; i < screens.size(); i++)
		engineLayout(screens[i], 1);
}

/** H403: SaveKeyPress with the event's key: Tab / Down / Up move the selection, Enter / Esc commit / cancel, Select /
 * Print Screen / Delete are ignored, any other key edits the save-mode buffer. */
void World::saveKey(uint32 action, uint32 key) {
	bool load = loadScreen();
	SaveKey k = SaveKey::of(key);
	switch (k.tag) {
	case SaveKey::kSaveKeyStep:
		if (!load)
			showSlotTexts();
		saveSlot = steppedSlot(k.step, load);
		saveEdit.reset();
		saveBarFollow(); // H2280
		break;
	case SaveKey::kSaveKeyCommit:
		saveComit(action, k.commit);
		break;
	case SaveKey::kSaveKeyIgnore:
		break;
	case SaveKey::kSaveKeyEdit:
	default:
		if (load)
			break;
		if (!saveEdit)
			saveEdit = Common::String();
		if (key == SaveKey::BACKSPACE) {
			if (!saveEdit->empty())
				saveEdit->deleteLastChar();
		} else {
			Opt<uint32> c = loginChar(key);
			// loginChar only yields ASCII: the byte count is the char count
			if (c && saveEdit->size() < SaveKey::MAX_NAME)
				*saveEdit += (char)*c;
		}
		showSelectedSlotText();
		break;
	}
}

/** The slot one step from the selected one in direction `dir` (±1, wrapping). On the load screen the step goes on to the
 * nearest slot with a name; with no named slot at all it is a single step. */
uint World::steppedSlot(int dir, bool load) const {
	auto at = [this, dir](int k) {
		int n = (int)SAVE_SLOTS;
		int v = ((int)saveSlot + dir * k) % n;
		if (v < 0)
			v += n;
		return (uint)v;
	};
	if (!load)
		return at(1);
	for (int k = 1; k <= (int)SAVE_SLOTS; k++) {
		uint s = at(k);
		if (!saveNames[s].empty())
			return s;
	}
	return at(1);
}

/** The slot text items of the shown screen (`exetables`: the save or the load screen's list). */
Common::Array<uint32> World::slotItems(bool load) const {
	return load ? h->exe->loadSlotItems : h->exe->saveSlotItems;
}

/** Every slot item of the save screen shows its text anew (H142). */
void World::showSlotTexts() {
	Common::Array<uint32> items = slotItems(false);
	for (uint i = 0; i < items.size(); i++)
		itemTextAsset(items[i]);
}

/** The selected save slot's item shows its text anew (H142 / H403). */
void World::showSelectedSlotText() {
	const Common::Array<uint32> &items = h->exe->saveSlotItems;
	uint i = saveSlot % SAVE_SLOTS;
	if (i < items.size())
		itemTextAsset(items[i]);
}

/** The text a save / load slot item shows (H403): the typed buffer on the selected save slot, else the slot's name. */
Common::String World::saveSlotText(uint slot) const {
	if (saveEdit && slot == saveSlot && !loadScreen())
		return *saveEdit;
	return slot < saveNames.size() ? saveNames[slot] : Common::String();
}

/** HYPOTHESIS H70: the engine posts a type-5 message for `layout` / `mode` (action id 0, not an act_post). */
void World::engineLayout(uint32 layout, byte mode) {
	engineLayouts.push_back(Tup2<uint32, byte>(layout, mode));
	post(Msg(0, 0), PostSrc::Engine());
}

/** Type 5 (H58) on `layout` with `mode`, run by action `action` (0 = an engine-built message, H70). */
void World::layoutCmd(uint32 action, uint32 layout, byte mode) {
	int shown = -1;
	for (uint i = 0; i < _layouts.size(); i++)
		if (_layouts[i].first == layout) {
			shown = (int)i;
			break;
		}
	if (mode == 0) {
		if (shown < 0 && h->has(Cls::IFACE_LAYOUT, layout)) {
			_layouts.push_back(Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > >(layout, Common::Array<Tup2<uint32, Opt<uint32> > >()));
			pendingChildren.push_back(layout);
			Opt<uint32> tl = triggerListOf(layout);
			out.push_back(Out::Reg(layout, tl, RegCause::IfaceLayout(action)));
			out.push_back(Out::Fire(layout, Event::ACTIVATION));
		}
	} else if (mode == 1) {
		if (shown < 0)
			return;
		// H58 order: the layout's hide removes the items in container order — `items` is kept in that order (show:
		// `itemContainerOrder`, Enable: `itemContainerPos`)
		Common::Array<Tup2<uint32, Opt<uint32> > > items = _layouts[shown].second;
		_layouts.remove_at(shown);
		retain(layoutsAsView, [layout](uint32 l) { return l != layout; });
		for (uint i = 0; i < items.size(); i++)
			px.itemRects.erase(items[i].first); // H179: the item object (and its moved rect) goes
		retain(pendingChildren, [layout, &items](uint32 o) {
			if (o == layout)
				return false;
			for (uint i = 0; i < items.size(); i++)
				if (items[i].first == o)
					return false;
			return true;
		});
		for (uint k = 0; k < items.size(); k++) {
			out.push_back(Out::Fire(items[k].first, Event::DEACTIVATION));
			if (items[k].second) {
				uint32 asset = *items[k].second;
				// H123: the shared asset object is deactivated when its last holder removes it (fo-027 378.80: Deact
				// 0x4926 after the third item 0x8500's removal, none after 0x84ee's / 0x84f4's)
				// (owner 0 = a text asset, H72 a / H102: its own object, never looked up)
				bool heldBy = false;
				if (rules.h123SharedAssetObject && asset != 0) {
					for (uint j = k + 1; j < items.size() && !heldBy; j++)
						if (items[j].second == Opt<uint32>(asset))
							heldBy = true;
					for (uint l = 0; l < _layouts.size() && !heldBy; l++)
						for (uint j = 0; j < _layouts[l].second.size(); j++)
							if (_layouts[l].second[j].second == Opt<uint32>(asset)) {
								heldBy = true;
								break;
							}
				}
				if (!heldBy)
					out.push_back(Out::Fire(asset, Event::DEACTIVATION));
			}
		}
	} else {
		out.push_back(Out::Unimplemented(action, Common::String::format("type 5: mode %u", (uint)mode)));
	}
}

/** HYPOTHESIS H58 order: InterfaceItem sort key (f4c & 0xff). */
uint32 World::itemKey(uint32 i) const {
	Opt<Record> r = h->read(Cls::INTERFACE_ITEM, i);
	return r ? (r->u32("f4c") & 0xff) : 0;
}

/** HYPOTHESIS H58 order: insert position in the sorted container (FUN_004390e0): key ≥ the last element's → appended;
 * smaller → before the first element whose key is ≥ its own. */
uint World::containerInsertPos(Slice<uint32> order, uint32 item) const {
	uint32 k = itemKey(item);
	if (!order.empty() && k < itemKey(*order.last())) {
		for (uint i = 0; i < order.size(); i++)
			if (itemKey(order[i]) >= k)
				return i;
		return order.size();
	}
	return order.size();
}

/** HYPOTHESIS H58 order: `items` inserted one by one (build order) into the layout's sorted container. */
Common::Array<uint32> World::itemContainerOrder(const Common::Array<uint32> &items) const {
	Common::Array<uint32> v;
	for (uint i = 0; i < items.size(); i++) {
		uint p = containerInsertPos(v, items[i]);
		v.insert_at(p, items[i]);
	}
	return v;
}

/** Where an Enable-built item of a shown layout goes (H58 order; without the rule at the end). */
uint World::itemContainerPos(uint32 layout, uint32 item) const {
	for (uint i = 0; i < _layouts.size(); i++) {
		if (_layouts[i].first != layout)
			continue;
		const Common::Array<Tup2<uint32, Opt<uint32> > > &l = _layouts[i].second;
		if (!rules.h58ItemOrder)
			return l.size();
		Common::Array<uint32> order;
		for (uint j = 0; j < l.size(); j++)
			order.push_back(l[j].first);
		return containerInsertPos(order, item);
	}
	return 0;
}

/** H130: shown `layout` set as View by SetIFLAsView (its own hit-test category). */
bool World::layoutAsView(uint32 layout) const {
	return contains(layoutsAsView, layout);
}

/** type 3: Enable (C16; blob [u32 VCEnabled][u32][u8 state]). The state table is the one the nav filter reads (C15).
 * VCNav targets in the current View's list gain/lose their nav-hotspot (C16); effects on other target classes are not
 * confirmed and not modelled (state is still stored). */
void World::execEnable(const Action &a, Slice<byte> body) {
	Opt<uint32> rec = be32(body, 0);
	const byte *state = body.get(8);
	if (!rec || !state) {
		out.push_back(Out::Unimplemented(a.id, "type 3: short blob"));
		return;
	}
	if (!enabledRec.contains(*rec)) {
		out.push_back(Out::Unimplemented(a.id, Common::String::format("type 3: VCEnabled 0x%x not in gam", *rec)));
		return;
	}
	Tup2<uint32, uint32> tc = enabledRec[*rec];
	enableTarget(a.id, tc.first, tc.second, *state);
}

/** H1124 (e2e `--chained`, a segment boundary = save → Load): the Load's start procedures run RegViewState again (H80:
 * its variable := 0, type 0; H1121: fo-132-end.x holds 'a', fo-133-end.x 0 as the core after a Load) */
void World::loadRegWrites() {
	if (viewStateVar && rules.h80RegVars)
		vars.setNative(*viewStateVar, Opt<int32>(0), 0);
}

/** H1122: a type-4 action message is still queued (the runner's queue, or the world's own in lock-step) */
bool World::setViewQueuedNow() const {
	if (setViewQueued)
		return true;
	for (uint i = 0; i < queue.size(); i++)
		if (queue[i].tag == QItem::kQMsg && isSetViewAction(queue[i].msg.action))
			return true;
	return false;
}

/** H1122: the queue walk's test — the queued message's action is of type 4 (SetView) */
bool World::isSetViewAction(uint32 action) const {
	if (action == 0)
		return false;
	Opt<Record> r = h->read(0x41, action);
	return r && (r->u32("type") & 0x7f) == 4;
}

/** Type-3 effect on (`cls`, `target`) with `state`, run by action `action` (0 = an engine-built type-3 message, H97). */
void World::enableTarget(uint32 action, uint32 target, uint32 cls, byte state) {
	bool was = isEnabled(cls, target);
	enabled[key2(cls, target)] = state;
	if (cls == Cls::ASSET_REF && !(rules.h1122BgSkipOnQueuedSetView && setViewQueuedNow()))
		chooseBackground();
	if (cls == Cls::EXPLORABLE)
		enableExplorable(action, target, was, state != 0);
	if (cls == Cls::CHAR_VIEW)
		enableCharView(target, was, state != 0);
	// HYPOTHESIS H138: only on a flag change
	if (cls == Cls::CONVERSATION && rules.h138ConversationEnable && was != (state != 0))
		conversationEnable(target, state != 0);
	if (cls == Cls::INVENTORY && rules.h101InventoryEnable && was != (state != 0))
		enableInventory(action, target, state != 0);
	// HYPOTHESIS H72 (b) (fo-017 72.28 Enable 0x142ed → 72.38 REG 0x142d3 TL f48, 72.91 Act, 73.20 REG 0x14264 = its f44
	// asset, 73.76 Act): an enabled InterfaceItem of a shown layout gets its item object
	if (cls == Cls::INTERFACE_ITEM && state != 0 && !was && rules.h72SaveScreen) {
		Opt<uint32> layout;
		for (uint i = 0; i < _layouts.size(); i++)
			if (contains(h->listOf(Cls::IFACE_LAYOUT, _layouts[i].first), target)) {
				layout = _layouts[i].first;
				break;
			}
		if (layout) {
			bool built = false;
			for (uint i = 0; i < _layouts.size() && !built; i++)
				for (uint j = 0; j < _layouts[i].second.size(); j++)
					if (_layouts[i].second[j].first == target) {
						built = true;
						break;
					}
			if (!built) {
				Opt<uint32> tl = triggerListOf(target);
				out.push_back(Out::Reg(target, tl, RegCause::IfaceItem(*layout)));
				pendingChildren.push_back(target);
				out.push_back(Out::Fire(target, Event::ACTIVATION));
				uint pos = itemContainerPos(*layout, target);
				for (uint i = 0; i < _layouts.size(); i++)
					if (_layouts[i].first == *layout) {
						Common::Array<Tup2<uint32, Opt<uint32> > > &l = _layouts[i].second;
						l.insert_at(MIN<uint>(pos, l.size()), Tup2<uint32, Opt<uint32> >(target, Opt<uint32>()));
						break;
					}
			}
		}
	}
	// HYPOTHESIS H122 (static; post-hoc fo-030 0xe6bd 209.63 → removal of 0x855f 209.71, Deact 0x855f 210.06, asset 0x4900
	// 210.39; fo-029 0x1199f): a Disable that changes the flag removes the built item from every shown layout containing it
	// and removes its object → Deact item, then its asset
	if (cls == Cls::INTERFACE_ITEM && state == 0 && was && rules.h122IitemDisable) {
		Common::Array<Tup2<uint32, Opt<uint32> > > removed;
		// H1500: the Disable finds only an item that has run its Activation (its cmd 11 lists it)
		bool notActive = rules.h1500IitemDisableNeedsActive && contains(pendingChildren, target);
		if (!notActive) {
			for (uint i = 0; i < _layouts.size(); i++) {
				Common::Array<Tup2<uint32, Opt<uint32> > > &l = _layouts[i].second;
				for (uint j = 0; j < l.size(); j++)
					if (l[j].first == target) {
						removed.push_back(l[j]);
						l.remove_at(j);
						break;
					}
			}
		}
		for (uint k = 0; k < removed.size(); k++) {
			uint32 item = removed[k].first;
			retain(pendingChildren, [item](uint32 o) { return o != item; });
			out.push_back(Out::Fire(item, Event::DEACTIVATION));
			if (removed[k].second) {
				uint32 asset = *removed[k].second;
				// H123: the shared asset object stays while another shown item holds it
				bool heldBy = false;
				if (rules.h123SharedAssetObject && asset != 0) {
					for (uint i = 0; i < _layouts.size() && !heldBy; i++)
						for (uint j = 0; j < _layouts[i].second.size(); j++)
							if (_layouts[i].second[j].second == Opt<uint32>(asset)) {
								heldBy = true;
								break;
							}
				}
				if (!heldBy)
					out.push_back(Out::Fire(asset, Event::DEACTIVATION));
			}
		}
	}
	// HYPOTHESIS H203–H206 (classes 0x47–0x4a): only on a flag change
	bool icon3 = was != (state != 0) && iconType3(action, cls, target, state != 0);
	// HYPOTHESIS H61 (post-hoc fo-007/fo-008): Timer trigger 0x7a3f's 0x7a41/0x7a42/0x7a43 disable the icons 0x46fc/
	// 0x4700/0x6fde (VCEnabled 0x102/0x103/0x2d8); each is followed at once by Deact(icon), Deact(asset 1), Deact(asset 2)
	bool h204 = cls == Cls::EMOTION_ICON && rules.h204EmotionIconType3;
	if (cls == Cls::EMOTION_ICON && state == 0 && rules.h61IconDisable && !icon3 && !h204) {
		for (uint k = 0; k < iconsActive.size(); k++) {
			if (iconsActive[k].first == target) {
				Tup2<uint32, Common::Array<uint32> > x = iconsActive[k];
				iconsActive.remove_at(k);
				out.push_back(Out::Fire(x.first, Event::DEACTIVATION));
				for (uint j = 0; j < x.second.size(); j++)
					if (!iconAssetHeld(x.second[j], x.first))
						out.push_back(Out::Fire(x.second[j], Event::DEACTIVATION));
				break;
			}
		}
	}
	if (cls != Cls::NAV)
		return;
	if (state == 0 && (rules.h76EntryHotspotOrder || h89On())) {
		// H76: a built nav-hotspot (also one of a View being left, fo-021 276.80 Deact 0xd242 inside 0x159e9) is removed
		// and deactivated at once
		int i = indexOf(hotspots, target);
		if (i >= 0) {
			hotspots.remove_at(i);
			out.push_back(Out::HotspotRemoved(target));
			out.push_back(Out::Fire(target, Event::DEACTIVATION));
		}
		return;
	}
	if (!view)
		return;
	if (!contains(navList(*view), target))
		return;
	if (state != 0) {
		if (!contains(hotspots, target))
			buildHotspot(target, HotspotSrc::Enable(action));
	} else {
		int i = indexOf(hotspots, target);
		if (i >= 0) {
			hotspots.remove_at(i);
			out.push_back(Out::HotspotRemoved(target));
		}
	}
}

/** HYPOTHESIS H101 (static FUN_0049bbc0, post-hoc fo-025: 0x7c6b 402.85 → REG 0x7afb 402.96, Act 415.74 → REG + Act
 * 0x7af7 / 0x7af9 / 0xd53d). */
void World::enableInventory(uint32 action, uint32 target, bool on) {
	if (!on) {
		if (rules.h199InventoryDisable)
			inventoryDisable(target);
		else
			out.push_back(Out::Unimplemented(action, Common::String::format("H101: Disable of VCInventory 0x%x not modelled", target)));
		return;
	}
	if (target == PDA && rules.h167PdaEnable) {
		pdaEnable(action);
		return;
	}
	if (target == 0x442b) {
		out.push_back(Out::Unimplemented(action, "H101: Enable of VCInventory 0x442b not decoded"));
		return;
	}
	Opt<uint32> tl = triggerListOf(target);
	out.push_back(Out::Reg(target, tl, RegCause::InventoryEnable(action)));
	pendingChildren.push_back(target);
	out.push_back(Out::Fire(target, Event::ACTIVATION));
}

/** HYPOTHESIS H55 (post-hoc fo-005..fo-009): an Enable turning on a member of the current View's f38 list registers it
 * (fo-005 0xf493 → REG 0xac5d, Act at once); a Disable of an active one deactivates it at once (fo-009 0x15a10 → Deact
 * 0x13f2e). Before the View's activation nothing (the activation picks the enabled members up). */
void World::enableExplorable(uint32 action, uint32 target, bool was, bool on) {
	// H76: while a transition's tail is held, the old View's Explorables are still active (fo-009 322.50 Disable 0x15a10
	// → 322.71 Deact 0x13f2e, posted by the old background's Deactivation)
	bool leaving = (rules.h76EntryHotspotOrder || h89On()) && !on && contains(_explorables, target);
	if (!rules.h55Explorable || (pendingEntry && !leaving))
		return;
	if (!view)
		return;
	if (on && !was && !contains(_explorables, target) && contains(explorableList(*view), target)) {
		registerExplorable(target, Opt<uint32>(action));
		out.push_back(Out::Fire(target, Event::ACTIVATION));
	} else if (!on) {
		int i = indexOf(_explorables, target);
		if (i >= 0) {
			_explorables.remove_at(i);
			out.push_back(Out::Fire(target, Event::DEACTIVATION));
		}
	}
}

/** View.f38 (VCExplorableList) members, list order. */
Common::Array<uint32> World::explorableList(uint32 viewId) const {
	Opt<Record> r = h->read(Cls::VIEW, viewId);
	if (r)
		return h->listOf(Cls::EXPLORABLE_LIST, r->u32("f38"));
	return Common::Array<uint32>();
}

void World::registerExplorable(uint32 x, Opt<uint32> action) {
	_explorables.push_back(x);
	Opt<uint32> tl = triggerListOf(x);
	out.push_back(Out::Reg(x, tl, RegCause::Explorable(action)));
}

/** type 4: Set View (C18; blob [View][Node][Location][ViewPoint]); the current View -> no transition. */
void World::execSetView(const Action &a, Slice<byte> body) {
	Opt<uint32> ov = be32(body, 0), vp = be32(body, 12);
	if (!ov) {
		out.push_back(Out::Unimplemented(a.id, "type 4: short blob"));
		return;
	}
	uint32 dest = *ov;
	if (rules.h860SetViewLocation) {
		Opt<uint32> nd = be32(body, 4);
		if (nd && !h->has(Cls::NODE, *nd))
			nd.reset();
		Opt<uint32> loc = be32(body, 8);
		if (loc && !h->has(Cls::LOCATION, *loc))
			loc.reset();
		bool nodeCh = nd.isSome() && node.isSome() && node != nd;
		bool locCh = nodeCh || (loc.isSome() && location.isSome() && location != loc);
		if (locCh && loc.isSome()) {
			h76Release();
			h89FlushAll();
			Arr<Opt<uint32>, 3> old = {viewpoint, location, node};
			if (nodeCh) {
				uint32 n = *nd;
				Opt<uint32> tl = triggerListOf(n);
				out.push_back(Out::Reg(n, tl, RegCause::TravelNode(a.id)));
			}
			uint32 l = *loc;
			Opt<uint32> tl = triggerListOf(l);
			out.push_back(Out::Reg(l, tl, RegCause::TravelLocation(a.id)));
			travel = Arr<Opt<uint32>, 5>({old[0], old[1], nodeCh ? old[2] : Opt<uint32>(), nodeCh ? nd : Opt<uint32>(), loc});
			px.keepPlayers = true;
			if (nodeCh)
				node = nd;
			location = loc;
			// H860: a changed Location rebuilds the ViewPoint even with the same objId
			viewpoint.reset();
			Opt<uint32> v = vp ? vp : viewpointOf(dest);
			transition(dest, 0, TransSrc::SetView(a.id), v, Slice<uint32>());
			return;
		}
	}
	if (view != Opt<uint32>(dest))
		transition(dest, 0, TransSrc::SetView(a.id), vp, Slice<uint32>());
}

/** type 6: named procedure (C25). Only procedures whose effect is trace-backed are run.
 * H96: the PDA address list = enabled AssetRefs of InterfaceItem 0xb0fb's f44 list, in list order. */
void World::pdaCollect() {
	Opt<Record> r = h->read(Cls::INTERFACE_ITEM, 0xb0fb);
	uint32 list = r ? r->u32("f44") : 0;
	Common::Array<uint32> l;
	if (list != 0)
		l = h->listOf(Cls::ASSET_REF_LIST, list);
	pdaAddrs.clear();
	for (uint i = 0; i < l.size(); i++)
		if (isEnabled(Cls::ASSET_REF, l[i]))
			pdaAddrs.push_back(l[i]);
}

/** H96: show the current address card in InterfaceItem 0x89f8 if its object exists: same asset → nothing; else the old
 * asset is removed (Deact) and the new one built (REG TL 0, posted). An empty list shows a text asset (owner 0, as H72 a). */
void World::pdaShow() {
	const uint32 ITEM = 0x89f8;
	Opt<uint32> fresh;
	if (pdaIndex < pdaAddrs.size())
		fresh = pdaAddrs[pdaIndex];
	Opt<uint32> *slot = nullptr;
	for (uint i = 0; i < _layouts.size() && !slot; i++)
		for (uint j = 0; j < _layouts[i].second.size(); j++)
			if (_layouts[i].second[j].first == ITEM) {
				slot = &_layouts[i].second[j].second;
				break;
			}
	if (!slot)
		return;
	Opt<uint32> old = *slot;
	if (fresh.isSome() && old == fresh)
		return;
	*slot = fresh;
	if (fresh) {
		uint32 asset = *fresh;
		Opt<uint32> tl = triggerListOf(asset);
		out.push_back(Out::Reg(asset, tl, RegCause::ObjectAsset(ITEM)));
		if (old)
			out.push_back(Out::Fire(*old, Event::DEACTIVATION));
		out.push_back(Out::Fire(asset, Event::ACTIVATION));
	} else {
		if (old)
			out.push_back(Out::Fire(*old, Event::DEACTIVATION));
		out.push_back(Out::Reg(0, Opt<uint32>(0), RegCause::ObjectAsset(ITEM)));
		out.push_back(Out::Fire(0, Event::ACTIVATION));
	}
}

/** H72 / H95: load mode = the load screen 0x142ca is shown */
bool World::loadScreen() const {
	for (uint i = 0; i < _layouts.size(); i++)
		if (_layouts[i].first == LOAD_SCREEN)
			return true;
	return false;
}

/** H2280: the selection bar of the shown save / load screen moved to `saveSlot` (its rect: the bar's picture and hit rect
 * follow, H179's `itemRects`): top-left at x 194, y 164 + 58 per slot, the size of its HDB region. A bar item that is
 * not built is left alone. */
void World::saveBarFollow() {
	const int16 LEFT = 194;
	const int16 FIRST_ROW_TOP = 164;
	const int16 ROW_PITCH = 58;
	if (!rules.h2280SaveSlotBar)
		return;
	uint32 bar = loadScreen() ? 0x14578 : 0x14572;
	bool built = false;
	for (uint i = 0; i < _layouts.size() && !built; i++)
		for (uint j = 0; j < _layouts[i].second.size(); j++)
			if (_layouts[i].second[j].first == bar) {
				built = true;
				break;
			}
	if (!built)
		return;
	Opt<Record> r = h->read(Cls::INTERFACE_ITEM, bar);
	const Value *v = r ? r->field("region") : nullptr;
	if (!v || v->tag != Value::kRegionv)
		return;
	int16 w = (int16)(v->rect[2] - v->rect[0]), hh = (int16)(v->rect[3] - v->rect[1]);
	int16 x = LEFT, y = (int16)(FIRST_ROW_TOP + ROW_PITCH * (int16)(saveSlot % SAVE_SLOTS));
	px.itemRects[bar] = Arr<int16, 4>({x, y, (int16)(x + w), (int16)(y + hh)});
}

/** H148: SetIsNode3Done — the RegNode3Vars result variable := "node 3 done": the current node is 3, VCVariable 0x1402 is
 * 1, the first bound variable is 1 and the second exceeds the threshold the third selects. Needs the RegCurrNode /
 * RegNode3Vars bindings and 0x1402; unknown inputs → unknown result. */
void World::setNode3Done() {
	const uint32 GATE = 0x1402;
	if (!nodeVars.first || !nodeVars.second)
		return;
	uint32 nodeVar = *nodeVars.first;
	uint32 met = (*nodeVars.second)[0], count = (*nodeVars.second)[1], mode = (*nodeVars.second)[2], result = (*nodeVars.second)[3];
	if (!vars.has(GATE))
		return;
	Opt<int32> done;
	{
		Opt<int32> n = vars.get(nodeVar), g = vars.get(GATE), m = vars.get(met), c = vars.get(count), md = vars.get(mode);
		if (n && g && m && c && md) {
			Opt<int32> threshold;
			if (*md == 1)
				threshold = 2;
			else if (*md == 0)
				threshold = 1;
			bool d = *n == 3 && *g == 1 && *m == 1 && threshold.isSome() && *c > *threshold;
			done = (int32)d;
		}
	}
	vars.setNative(result, done, 2);
}

/** H148: SetIsNode6Done — the RegNode6Vars result variable := the current node is 6 and its first variable is 1. */
void World::setNode6Done() {
	if (!nodeVars.first || !nodeVars.third)
		return;
	uint32 nodeVar = *nodeVars.first;
	uint32 met = (*nodeVars.third)[0], result = (*nodeVars.third)[1];
	Opt<int32> n = vars.get(nodeVar), m = vars.get(met);
	Opt<int32> done;
	if (n && m)
		done = (int32)(*n == 6 && *m == 1);
	vars.setNative(result, done, 2);
}

/** H97 / C52: PDAFlipAddr on the address card list — nothing with fewer than two cards. */
void World::pdaFlip(PdaFlip flip) {
	/** the two cards PDAFlipAddr(2) / (3) enable / disable (engine-built type-3 messages) */
	static const uint32 SWITCHED_CARDS[2] = {0xa79a, 0xa79c};
	uint n = pdaAddrs.size();
	if (n < 2)
		return;
	switch (flip.tag) {
	case PdaFlip::kPdaRefresh:
		pdaCollect();
		break;
	case PdaFlip::kPdaSwitch:
		for (uint i = 0; i < 2; i++) {
			engineEnables.push_back(Tup3<uint32, uint32, byte>(Cls::ASSET_REF, SWITCHED_CARDS[i], (byte)flip.on));
			post(Msg(0, 0), PostSrc::Engine());
		}
		break;
	case PdaFlip::kPdaTurn: {
		int v = ((int)pdaIndex + flip.dir) % (int)n;
		if (v < 0)
			v += (int)n;
		pdaIndex = (uint)v;
		pdaShow();
		break;
	}
	default:
		break;
	}
}

/** H93 / H1042 / H1603: SetFLightProps(n, c1, c2) stores the flashlight's dark mode (n = 2), wide beam (c1 = 'O') and
 * brightness class (c2: 'B' 0, 'D' 2, else 1). With the flashlight value (8) current and an object held, H736 selects
 * the held item again (off: logged). */
void World::setFlashlightProps(uint32 action, Slice<uint32> args) {
	const int32 FLASHLIGHT_VALUE = 8;
	auto arg = [&args](uint i) { return args.get(i) ? *args.get(i) : 0u; };
	uint32 c2 = arg(2) & 0xff;
	byte brightness = c2 == 'B' ? 0 : (c2 == 'D' ? 2 : 1);
	dev.flight = {(byte)(arg(0) == 2), (byte)(arg(1) == (uint32)'O'), brightness};
	dev.flightKnown = true;
	Opt<int32> cur;
	if (currInvVar)
		cur = vars.get(*currInvVar);
	if (cur != Opt<int32>(FLASHLIGHT_VALUE))
		return;
	if (!rules.h736FlightReselect)
		out.push_back(Out::Unimplemented(action, "SetFLightProps: current inventory = 8"));
	else if (dev.held)
		dev.requests.push_back(DevReq::ReselectHeld());
}

void World::itemTextAsset(uint32 item) {
	Opt<uint32> *slot = nullptr;
	for (uint i = 0; i < _layouts.size() && !slot; i++)
		for (uint j = 0; j < _layouts[i].second.size(); j++)
			if (_layouts[i].second[j].first == item) {
				slot = &_layouts[i].second[j].second;
				break;
			}
	if (!slot)
		return;
	Opt<uint32> old = *slot;
	*slot = Opt<uint32>(0);
	if (old)
		out.push_back(Out::Fire(*old, Event::DEACTIVATION));
	out.push_back(Out::Reg(0, Opt<uint32>(0), RegCause::ObjectAsset(item)));
	out.push_back(Out::Fire(0, Event::ACTIVATION));
}

void World::execProc(const Action &a, Slice<byte> body, uint32 trigger) {
	Opt<ProcCall> op = ProcCall::parse(body);
	if (!op) {
		out.push_back(Out::Unimplemented(a.id, "type 6: unparsable blob"));
		return;
	}
	const ProcCall p = *op;
	abNativeState(p.name, p.args); // H186 / H193 (`procs.cpp`)
	// H165–H174 (`devices.cpp`)
	if (deviceProc(a.id, p.name, p.args))
		return;
	if (pcProc(a.id, trigger, p.name, p.args))
		return; // H570–H578 (`computer.cpp`)
	// The Rust `match (name, args)` in arm order: each arm returns when it matches.
	const Common::String &name = p.name;
	const Common::Array<uint32> &args = p.args;
	const uint n = args.size();
	auto is = [&name](const char *s) { return name == s; };
	// fo-005/fo-006 0x13e55: DoActionList(trigger 0x12144, AL 0x12146) posted AL with that trigger
	if (is("DoActionList") && n >= 2) {
		uint32 trig = args[0], al = args[1];
		Common::Array<uint32> l = h->listOf(Cls::ACTION_LIST, al);
		for (uint i = 0; i < l.size(); i++)
			post(Msg(l[i], trig), PostSrc::Proc(a.id));
		return;
	}
	// fo-005/fo-006 0xcdbe: SetStartView(Node, Location, ViewPoint, View) -> trig_register of the Node, the Location and
	// the ViewPoint, then transition_new(View, kind 0)
	if (is("SetStartView") && n == 4) {
		// H65: a pending saved start replaces the four arguments and opens the restore window (type-0x14 command, value
		// 1, posted before the activations)
		bool load = false;
		Arr<uint32, 4> s = {args[0], args[1], args[2], args[3]};
		Opt<Arr<uint32, 4> > saved = pendingStart.take();
		if (saved && rules.h65Load) {
			restoring = true;
			load = true;
			out.push_back(Out::Restore(true));
			s = *saved;
		}
		uint32 nd = s[0], loc = s[1], vp = s[2], dest = s[3];
		Opt<uint32> tl = triggerListOf(nd);
		out.push_back(Out::Reg(nd, tl, RegCause::StartNode()));
		tl = triggerListOf(loc);
		out.push_back(Out::Reg(loc, tl, RegCause::StartLocation()));
		node = nd;
		location = loc;
		// fo-005, fo-006, fo-009: Act(Node), Act(Location) follow the View's registration, before Act(ViewPoint)
		const uint32 preAct[2] = {nd, loc};
		transition(dest, 0, TransSrc::StartView(a.id), Opt<uint32>(vp), Slice<uint32>(preAct));
		if (rules.h66StartIcons)
			startIcons(a.id, load);
		return;
	}
	// H125 (static FUN_005068b0; C40 fo-027 386.26..388.00, fo-028): the four objects are looked up, the current View /
	// ViewPoint / Location / Node get their removal commands (in that order), the new Node / Location / ViewPoint are
	// built and the View's transition object (kind 0); their posts go to a list the swap object appends to the queue
	// from the main loop once the queue has run empty — after it removed the media players. The variable (5th argument)
	// is read for the disc number and written back only if changed — the swap never changes it
	if (is("SwapDisc") && n >= 4 && rules.h125SwapDisc) {
		uint32 nd = args[0], loc = args[1], vp = args[2], dest = args[3];
		h76Release(); // an older step's held fires run first (as in `transition`)
		h89FlushAll();
		Arr<Opt<uint32>, 3> old = {viewpoint, location, node};
		Opt<uint32> tl = triggerListOf(nd);
		out.push_back(Out::Reg(nd, tl, RegCause::TravelNode(a.id)));
		tl = triggerListOf(loc);
		out.push_back(Out::Reg(loc, tl, RegCause::TravelLocation(a.id)));
		node = nd;
		location = loc;
		// the current ViewPoint object is removed even if the new one has the same objId: a new one is built
		viewpoint.reset();
		travel = Arr<Opt<uint32>, 5>({old[0], old[1], old[2], Opt<uint32>(nd), Opt<uint32>(loc)});
		transition(dest, 0, TransSrc::SwapDisc(a.id), Opt<uint32>(vp), Slice<uint32>());
		return;
	}
	// H126 (static; post-hoc fo-027 576.05 / fo-028): DisplayDBox(CharView)
	if (is("DisplayDBox") && n >= 1 && rules.h126DialogBox) {
		displayDbox(args[0]);
		return;
	}
	// H52 (static FUN_0047d090): PDAEscape(VCVariable) — value == 1 → posts (trigger 0x1270c, AL 0x1270d), else (0x12704,
	// 0x1270a); the ids are constants in the code
	if (is("PDAEscape") && n >= 1) {
		uint32 var = args[0];
		Opt<int32> v = vars.get(var);
		if (v) {
			uint32 trig = *v == 1 ? 0x1270c : 0x12704, al = *v == 1 ? 0x1270d : 0x1270a;
			Common::Array<uint32> l = h->listOf(Cls::ACTION_LIST, al);
			for (uint i = 0; i < l.size(); i++)
				post(Msg(l[i], trig), PostSrc::Proc(a.id));
		} else {
			out.push_back(Out::Unimplemented(a.id, Common::String::format("PDAEscape: variable 0x%x unknown", var)));
		}
		return;
	}
	// H60 (static FUN_0049c1f0): unless an EmotionIcon object with that objId exists, build one (REG TL f40) and post it
	// H72 (a) (fo-017 63.24–65.43): every slot item of the shown screen (load or save list, `exetables`) that is on
	// screen gets a new ownerless text asset (REG TL 0, posted, Act), its old asset dropped first
	if (is("SaveLoadInit") && rules.h72SaveScreen) {
		bool load = loadScreen();
		if (rules.h403SaveScreenData) {
			// H403: buffer cleared, slot 0; load mode: the first named slot
			saveEdit.reset();
			saveNameUnknown = false;
			saveSlot = 0;
			if (load) {
				for (uint i = 0; i < SAVE_SLOTS; i++)
					if (!saveNames[i].empty()) {
						saveSlot = i;
						break;
					}
			}
			if (load)
				saveBarFollow(); // H2280 (save mode: only the caret 0x14281 moves, not modelled)
		}
		Common::Array<uint32> items = slotItems(load);
		for (uint k = 0; k < items.size(); k++) {
			uint32 item = items[k];
			if (rules.h142SaveSlotText) {
				// H142: the asset is held by the item → replaced by the next text, removed by the hide
				itemTextAsset(item);
			} else {
				bool shownItem = false;
				for (uint i = 0; i < _layouts.size() && !shownItem; i++)
					for (uint j = 0; j < _layouts[i].second.size(); j++)
						if (_layouts[i].second[j].first == item) {
							shownItem = true;
							break;
						}
				if (shownItem) {
					out.push_back(Out::Reg(0, Opt<uint32>(0), RegCause::ObjectAsset(item)));
					out.push_back(Out::Fire(0, Event::ACTIVATION));
				}
			}
		}
		return;
	}
	// H102 (static FUN_00468f00; post-hoc fo-025 809.2: REG owner 0 809.74 / 810.01, Act 810.83 / 811.31; the hide of
	// 0x3b99 Deacts them right after 0xc68c (835.55) and 0xc67b (836.19))
	if (is("LoginInit") && n >= 1 && args[0] == 0x43 && rules.h102LoginInit) {
		if (vars.has(0x1352)) {
			itemTextAsset(0xc67b);
			itemTextAsset(0xc68c);
		}
		return;
	}
	if (is("LoginInit") && n >= 1 && rules.h102LoginInit && args[0] != 0x50)
		return;
	if (is("PreloadEmIcon") && n >= 1 && rules.h60PreloadEmIcon) {
		uint32 icon = args[0];
		if (!contains(icons, icon) && h->has(Cls::EMOTION_ICON, icon)) {
			icons.push_back(icon);
			pendingChildren.push_back(icon);
			Opt<uint32> tl = triggerListOf(icon);
			out.push_back(Out::Reg(icon, tl, RegCause::EmotionIcon(a.id)));
			out.push_back(Out::Fire(icon, Event::ACTIVATION));
		}
		return;
	}
	// H58 (static FUN_0041afe0): finds the layout's runtime object and marks it as View; no registration, event or post
	// follows in fo-009 (334.88, 388.20). H130: the mark moves the layout's items to the as-View hit-test category (after
	// the other layouts'); only a shown layout is found
	if (is("SetIFLAsView") && n >= 1 && rules.h58IfaceLayout) {
		uint32 layout = args[0];
		bool shownL = false;
		for (uint i = 0; i < _layouts.size(); i++)
			if (_layouts[i].first == layout)
				shownL = true;
		if (rules.h130HitChain && shownL && !contains(layoutsAsView, layout))
			layoutsAsView.push_back(layout);
		return;
	}
	// H80 (static; the procedure name table's handlers, FUN_00472c50): every Reg* handler resolves its arguments as
	// VCVariables. RegCurrInvVar(a, b): a set to b's value (type 1), a bound, that value kept as the "no item" default
	if (is("RegCurrInvVar") && n >= 2 && rules.h80RegVars) {
		uint32 va = args[0], vb = args[1];
		if (vars.has(va) && vars.has(vb)) {
			Opt<int32> v = vars.get(vb);
			vars.setNative(va, v, 1);
		}
		currInvVar = vars.has(va) ? Opt<uint32>(va) : Opt<uint32>();
		currInvNone = vars.get(va).unwrapOr(0); // the "no item" default
		return;
	}
	// H80: RegViewState(a): a set to 0 (type 0), a bound
	if (is("RegViewState") && n >= 1 && rules.h80RegVars) {
		vars.setNative(args[0], Opt<int32>(0), 0);
		viewStateVar = args[0];
		return;
	}
	// H80: pure bindings of VCVariables to native globals (refcount +1, no variable write, no event): RegCurrNode (1),
	// RegDayNight (empty handler), RegNode2Vars (3), RegNode3Vars (4), RegNode4Vars (2), RegNode5Vars (3), RegNode6Vars
	// (2), RegLink2Vars (2), RegLink3Vars (2), RegShanksNode2 (20), RegShanksNode3 (18), RegShanksNode6 (5), RegUberVars
	// (3), RegViewSpecial (1), RegCookEmail (2). The native code that later reads/writes them is not modelled
	// H148: the bindings SetIsNode3Done / SetIsNode6Done read (each binds only when every variable exists)
	// H1420: RegViewSpecial binds the variable (bind only)
	if (is("RegViewSpecial") && n >= 1 && rules.h1420BinocViewSwap && rules.h80RegVars) {
		viewSpecialVar = vars.has(args[0]) ? Opt<uint32>(args[0]) : Opt<uint32>();
		return;
	}
	if (is("RegCurrNode") && n >= 1 && rules.h148NodeDone && rules.h80RegVars) {
		if (vars.has(args[0]))
			nodeVars.first = args[0];
		return;
	}
	if (is("RegNode3Vars") && n >= 4 && rules.h148NodeDone && rules.h80RegVars) {
		if (vars.has(args[0]) && vars.has(args[1]) && vars.has(args[2]) && vars.has(args[3]))
			nodeVars.second = Arr<uint32, 4>({args[0], args[1], args[2], args[3]});
		return;
	}
	if (is("RegNode6Vars") && n >= 2 && rules.h148NodeDone && rules.h80RegVars) {
		if (vars.has(args[0]) && vars.has(args[1]))
			nodeVars.third = Arr<uint32, 2>({args[0], args[1]});
		return;
	}
	if (is("SetIsNode3Done") && rules.h148NodeDone) {
		setNode3Done();
		return;
	}
	if (is("SetIsNode6Done") && rules.h148NodeDone) {
		setNode6Done();
		return;
	}
	// H146
	if (is("StopAllTimers") && rules.h146StopAllTimers) {
		Common::Array<Tup2<byte, bool> > running = timersRunning;
		for (uint i = 0; i < running.size(); i++) {
			engineTimerStops.push_back(running[i].first);
			post(Msg(0, 0), PostSrc::Engine());
		}
		return;
	}
	// H147: random value
	if (is("RandGen") && n >= 2 && rules.h147RandGen) {
		Opt<int32> v = liveRandValue(0, (int32)args[1]);
		vars.setNative(args[0], v, 1);
		return;
	}
	if (is("RandGen") && n >= 1 && rules.h147RandGen) {
		vars.setNative(args[0], Opt<int32>(), 1);
		return;
	}
	// H149
	if (is("DispEvIcons") && n >= 1 && rules.h149DispEvIcons && rules.h205EvidenceIconType3) {
		dispEvIcons(args[0]);
		return;
	}
	if (is("DispEvIcons") && rules.h149DispEvIcons)
		return;
	if ((is("RegCurrNode") || is("RegDayNight") || is("RegNode2Vars") || is("RegNode3Vars") || is("RegNode4Vars") ||
	     is("RegNode5Vars") || is("RegNode6Vars") || is("RegLink2Vars") || is("RegLink3Vars") || is("RegShanksNode2") ||
	     is("RegShanksNode3") || is("RegShanksNode6") || is("RegUberVars") || is("RegViewSpecial") || is("RegCookEmail")) &&
	    rules.h80RegVars)
		return;
	// H81 (the preferences object, FUN_004ccda0): its state 0 (and a cleared flag) → the 24 variables' values are written
	// to the preferences (no variable change); state 5 → read back into the variables (not modelled); state 0 with the
	// flag set → another path (not decoded)
	if (is("RegPreferences") && rules.h81RegPreferences)
		return;
	// H82 (FUN_0050a570): if the held inventory item is the argument (or the argument is 0): only when a held-item object
	// exists it is deactivated and removed and the selection cleared. The core holds no item
	if (is("DeselectInv") && rules.h82DeselectInv)
		return;
	// H153 (`icons.cpp`): OnInvClick(var) → RegCurrInvVar's variable set to var's value (held object not modelled)
	if (is("OnInvClick") && n >= 1 && rules.h153OnInvClick) {
		onInvClick(args[0]);
		return;
	}
	// H83 (FUN_0040be40): a fade call with the variable's value on the runtime objects of the app's kinds 4, 0xc, 0xe, 0xf,
	// 0x12, 0x1f, 0x22, 0x10, 0x1b — no registration / event / post in fo-021 (481.90). Static (H83 update): each posts a
	// type-21 command; its handler adds / removes a display filter — traced as command dispatches only
	if (is("FadeBack") && rules.h83FadeBack)
		return;
	// H91 (FUN_0046b6b0): the three arguments as VCVariables are bound to the shootout's three variable slots, the six
	// shootout globals zeroed, then each variable set to 0 as type 2 (the variable's high type bit kept); three random
	// permutations of 1..3 are drawn — native state, not modelled
	if (is("InitSmShootout") && rules.h91InitSmShootout) {
		for (uint i = 0; i < n && i < 3; i++)
			if (vars.has(args[i]))
				vars.setNative(args[i], Opt<int32>(0), 2);
		return;
	}
	// H92: SetLanguage(text AssetRef, string variable), SendEmail, EmailFlushMess, StartVideoText(text, day var, time
	// var, flag var): a text overlay object + a native timer (fo-010 139.03), RollHdCredits: a native timer (fo-010
	// 303.91). No registration / event / post between proc6 and the action's removal in any trace
	if (is("StartVideoText") && n >= 4 && rules.h92NativeDisplayProcs) {
		uint32 text = args[0], day = args[1], tm = args[2], flag = args[3];
		// H308: display record only (StartVideoText returns early when a variable argument is 0)
		if (day != 0 && tm != 0 && flag != 0) {
			VideoText t;
			t.action = a.id;
			t.asset = text;
			t.day = vars.get(day).unwrapOr(0);
			t.timeVal = vars.get(tm).unwrapOr(0);
			t.flag = vars.get(flag).unwrapOr(0);
			t.serial = (videoText ? videoText->serial : 0) + 1;
			t.at = clockMs;
			videoText = t;
		}
		return;
	}
	// H650: SetLanguage(asset, var) (FUN_0048b680): var set to the AssetRef's text, written only when it differs; 0x10dec
	// = SetLanguage(0x10dea = XfilesT.dll 1091 'english', 0xf9d)
	// H2390: the text from the string table of the language whose interface pictures are drawn
	if (is("SetLanguage") && n >= 2 && rules.h650StringCompare) {
		uint32 asset = args[0], var = args[1];
		setLanguage = Tup2<uint32, uint32>(asset, var);
		if (!setLanguageText(asset, var))
			out.push_back(Out::Unimplemented(a.id, Common::String::format("H650: SetLanguage text of 0x%x / variable 0x%x unknown", asset, var)));
		return;
	}
	if ((is("SetLanguage") || is("SendEmail") || is("EmailFlushMess") || is("StartVideoText") || is("RollHdCredits")) &&
	    rules.h92NativeDisplayProcs)
		return;
	// H93 / H736 / H1042
	if (is("SetFLightProps") && rules.h93FlightProps) {
		setFlashlightProps(a.id, args);
		return;
	}
	// H94: SetAIList(trigger, action list) / ClearAIList (FUN_00469160): binds the VCTrigger (class 0x51) / VCActionList
	// (0x42), then the AI icon's update: the EvidenceIcon object (built and posted only if missing) gets state 0/1 by
	// whether the list's action applies. SetAIGlow: the icon's glow + two native values. fo-007/fo-010/fo-023: no
	// lifecycle event of 0xdb79 follows
	if ((is("SetAIList") || is("ClearAIList") || is("SetAIGlow")) && rules.h94AiList) {
		if (rules.h621AiIcon)
			aiProc(name, args); // H621 / H622 (ai.cpp)
		return;
	}
	// H95: SetIItemFocus: the InterfaceItem's object gets the keyboard focus; SaveSlotSelect: load mode and a non-empty
	// slot → the slot selected, marker item 0x14578 moved; SaveLoadComit: arg ≠ 0 in load mode → the Load (H65). Save
	// mode / cancel not traced
	if (is("SetIItemFocus") && rules.h95SaveScreenProcs)
		return;
	// H142 (save mode; post-hoc fo-030 457.37: the three slot texts shown anew, Deact / Act pairs 458.74–460.61)
	if (is("SaveSlotSelect") && n >= 1 && rules.h142SaveSlotText && !loadScreen()) {
		showSlotTexts();
		saveSlot = (uint)args[0] % SAVE_SLOTS;
		if (rules.h403SaveScreenData)
			saveEdit.reset();
		saveBarFollow(); // H2280
		return;
	}
	// H403: SaveKeyPress with the key of the event (H174): navigation, Enter / Esc, editing
	if (is("SaveKeyPress") && rules.h403SaveScreenData && dev.key.isSome()) {
		uint32 key = dev.key.unwrapOr(0);
		saveKey(a.id, key);
		return;
	}
	// H142 (save mode, key unknown; post-hoc fo-030 462.37 ×10: the selected slot's text shown anew each time) — the
	// bot's keys (8 × Backspace, "30") are character keys
	if (is("SaveKeyPress") && rules.h142SaveSlotText && !loadScreen()) {
		saveNameUnknown = true;
		showSelectedSlotText();
		return;
	}
	// H143 (static; post-hoc fo-030 496.48–496.72: the four engine-built hides posted)
	if (is("SaveLoadComit") && n >= 1 && rules.h143SaveComit && (args[0] == 0 || !loadScreen())) {
		saveComit(a.id, args[0]);
		return;
	}
	// H95 / H403: load mode — SaveSlotSelect on a named slot selects it; SaveLoadComit(1) loads it
	if (is("SaveSlotSelect") && n >= 1 && rules.h403SaveScreenData && loadScreen()) {
		uint slot = (uint)args[0] % SAVE_SLOTS;
		if (!saveNames[slot].empty()) {
			saveSlot = slot;
			saveBarFollow(); // H2280
		}
		return;
	}
	if (is("SaveLoadComit") && n >= 1 && args[0] == 1 && rules.h403SaveScreenData && loadScreen()) {
		saveComit(a.id, 1);
		return;
	}
	if ((is("SaveSlotSelect") || (is("SaveLoadComit") && n >= 1 && args[0] == 1)) && rules.h95SaveScreenProcs) {
		bool shownL = false;
		for (uint i = 0; i < _layouts.size(); i++)
			if (_layouts[i].first == 0x142ca)
				shownL = true;
		if (shownL)
			return;
	}
	// H96 (FUN_004ad130): the address list = the enabled AssetRefs of InterfaceItem 0xb0fb's AssetRefList, and its count;
	// non-empty → the current entry shown in item 0x89f8, else a text asset (as H72 a). fo-023 568.56: old asset removed,
	// REG 0xb09e TL 0, posted; Deact 0x89f6 569.30, Act 0xb09e 569.78
	if (is("PDAInitAddr") && rules.h96PdaInitAddr) {
		pdaCollect();
		pdaShow();
		return;
	}
	// H97 / C52 (fo-023 603.79, fo-039)
	if (is("PDAFlipAddr") && n >= 1 && rules.h97PdaFlipAddr) {
		pdaFlip(PdaFlip::of(args[0]));
		return;
	}
	// H175–H198 (`procs.cpp`)
	if (abProc(a.id, trigger, name, args))
		return;
	Common::String list = "[";
	for (uint i = 0; i < n; i++)
		list += Common::String::format(i ? ", %x" : "%x", args[i]);
	list += "]";
	out.push_back(Out::Unimplemented(a.id, Common::String::format("type 6: %s%s", name.c_str(), list.c_str())));
}

// ---- navigation (C1–C3, C6, C15, C16, C23) ------------------------------------------------

/** Click on a nav-hotspot (C1–C3): dest = the VCNav's destView, kind from its HotSpot (C6). */
void World::clickNav(uint32 vcnav) {
	Opt<Record> r = h->read(Cls::NAV, vcnav);
	if (!r) {
		out.push_back(Out::Unimplemented(0, Common::String::format("nav click: VCNav 0x%x unknown", vcnav)));
		return;
	}
	uint32 dest = r->u32("destView");
	if (rules.h75NavSameView && view == Opt<uint32>(dest))
		return; // H75: same View, no transition object
	uint32 kind = navKind(vcnav);
	Opt<uint32> vp = viewpointOf(dest);
	transition(dest, kind, TransSrc::Nav(vcnav), vp, Slice<uint32>());
	h89Pump(); // H89
}

/** transition_new(dest, kind) and the lifecycle of C23. `vp` = the ViewPoint of `dest` if known; `preAct` = owners
 * activated after the View's registration and before the ViewPoint (SetStartView: Node, Location). */
void World::transition(uint32 dest, uint32 kind, const TransSrc &src, Opt<uint32> vp, Slice<uint32> preAct) {
	h76Release();  // H76: a new step runs whatever an older one still holds first
	h89FlushAll(); // H89: the same fallback
	bool vpChanges = vp.isSome() && vp != viewpoint;
	if (vpChanges) {
		Opt<uint32> tl = triggerListOf(*vp);
		out.push_back(Out::Reg(*vp, tl, RegCause::ViewPoint()));
	}
	out.push_back(Out::Transition(dest, kind, src));
	Opt<uint32> tl = triggerListOf(dest);
	out.push_back(Out::Reg(dest, tl, RegCause::TransitionView()));
	// C23: Deactivation(old View) ... Deactivation of old VCNavs and old ViewPoint, Activation(new ViewPoint),
	// Activation(new View)
	for (uint i = 0; i < preAct.size(); i++)
		out.push_back(Out::Fire(preAct[i], Event::ACTIVATION));
	// H53 background of the old View: deactivated right after the View (fo-005 0x115bc, fo-009 0x97c0, 0x9840, …)
	Opt<uint32> oldBg = background.take();
	Opt<uint32> vpNew = vpChanges ? vp : Opt<uint32>();
	if (h89On()) {
		// H89: the old View's Deactivation (+ its background's, A1) is one command, the rest of the exit another
		Common::Array<Tup2<uint32, byte> > deacts;
		if (view)
			deacts.push_back(Tup2<uint32, byte>(*view, Event::DEACTIVATION));
		if (oldBg)
			deacts.push_back(Tup2<uint32, byte>(*oldBg, Event::DEACTIVATION));
		view = dest;
		pendingEntry = dest;
		if (!deacts.empty())
			postCmd(WCmd::Fires(deacts));
		postCmd(WCmd::ExitTail(dest, vpNew));
		return;
	}
	if (view)
		out.push_back(Out::Fire(*view, Event::DEACTIVATION));
	if (oldBg)
		out.push_back(Out::Fire(*oldBg, Event::DEACTIVATION));
	view = dest;
	pendingEntry = dest;
	if (h76HoldExit(dest, vpNew, oldBg))
		return;
	exitTail(dest, vpNew);
}

/** C23 after the old View's (and background's) Deactivation: old nav-hotspots, old Explorables, ViewPoint change,
 * Activation of the new View. */
void World::exitTail(uint32 dest, Opt<uint32> vp) {
	Common::Array<uint32> hs = hotspots;
	hotspots.clear();
	for (uint i = 0; i < hs.size(); i++)
		fireCmd(hs[i], Event::DEACTIVATION);
	// H88 (static, the View's exit FUN_00438770): removal of the app lists kind 5, 6, 0x14, 0x1d in that order →
	// CharViews before Explorables; without H88 the earlier assumption (Explorables first) is kept
	if (rules.h88ExitRemoveOrder)
		exitCharViews();
	// H55: the old View's active Explorables after its nav-hotspots (fo-005 137.85 0x15620, 0x15621; fo-009 327.19)
	Common::Array<uint32> xs = _explorables;
	_explorables.clear();
	for (uint i = 0; i < xs.size(); i++)
		fireCmd(xs[i], Event::DEACTIVATION);
	// H74: the old View's CharViews after its nav-hotspots (fo-020 239.93 after 0x31c / 0x31e 239.39 / 239.65)
	exitCharViews();
	Opt<Arr<Opt<uint32>, 5> > tr = travel.take();
	if (vp) {
		Opt<uint32> oldVp = tr ? (*tr)[0] : viewpoint;
		if (oldVp)
			fireCmd(*oldVp, Event::DEACTIVATION);
		if (tr)
			travelTail((*tr)[1], (*tr)[2], (*tr)[3], (*tr)[4]);
		fireCmd(*vp, Event::ACTIVATION);
		viewpoint = vp;
	}
	fireCmd(dest, Event::ACTIVATION);
}

/** HYPOTHESIS H125 — the rest of a SwapDisc travel after the old ViewPoint's Deactivation (fo-027: Deact 0x2b2 390.67,
 * Location 0x12f 390.96 → its 26 posts run, Node 0x12d 451.62, player 0x76bf 452.96 (every media player removed once the
 * queue is empty), then the swap object's list: Act Node 0x6af 455.01, Location 0x2a21 455.39 → its 46 posts run,
 * ViewPoint 0x2a23 493.21 (then the View, after the Location's video, C28: 500.73). */
void World::travelTail(Opt<uint32> oldLoc, Opt<uint32> oldNode, Opt<uint32> nd, Opt<uint32> loc) {
	if (oldLoc)
		fireCmd(*oldLoc, Event::DEACTIVATION);
	if (oldNode)
		fireCmd(*oldNode, Event::DEACTIVATION);
	// H183: a CharTeleport travel keeps the players (no player removal)
	bool keep = px.keepPlayers;
	px.keepPlayers = false;
	Common::Array<uint32> players;
	if (!keep) {
		for (Common::HashMap<uint32, bool>::const_iterator it = loopingPlayers.begin(); it != loopingPlayers.end(); ++it)
			players.push_back(it->_key);
		loopingPlayers.clear();
	}
	stableSort(players);
	for (uint i = 0; i < players.size(); i++)
		fireCmd(players[i], Event::DEACTIVATION);
	// H1060: the played (non-looping) players still alive go too
	if (!keep && rules.h1060TravelStopsPlayed)
		out.push_back(Out::TravelStopPlayers());
	if (nd)
		fireCmd(*nd, Event::ACTIVATION);
	if (loc)
		fireCmd(*loc, Event::ACTIVATION);
}

/** H74: deactivate (and forget) the old View's CharViews. */
void World::exitCharViews() {
	cvClick.clear();
	Common::Array<uint32> cvs = _charViews;
	_charViews.clear();
	for (uint i = 0; i < cvs.size(); i++) {
		uint32 c = cvs[i];
		retain(pendingChildren, [c](uint32 o) { return o != c; });
		retain(cvWrapperRegs, [c](uint32 o) { return o != c; }); // runner mode: nothing consumes the wrapper's registration
		fireCmd(c, Event::DEACTIVATION);
	}
}

/** H74: build CharView `c` of `viewId` (TL f54) and post its activation. */
void World::buildCharView(uint32 c, uint32 viewId) {
	_charViews.push_back(c);
	pendingChildren.push_back(c);
	Opt<uint32> tl = triggerListOf(c);
	out.push_back(Out::Reg(c, tl, RegCause::CharView(viewId)));
	fireCmd(c, Event::ACTIVATION);
}

/** HYPOTHESIS H87 (static FUN_00492170; no traced case): a changed CharView flag. Enable: the current View's f30 list;
 * the member with that objId is built and posted. Disable: the kind-6 runtime object with that id gets a state-0
 * command if active and is removed — as a built nav-hotspot (kind 5, H76 (c)), its Deactivation is modelled at once */
void World::enableCharView(uint32 target, bool was, bool on) {
	if (!rules.h74CharView || !rules.h87CharViewEnable || was == on)
		return;
	if (on) {
		// before the View's activation (pending entry) the activation itself builds the enabled members
		if (!view || pendingEntry.isSome())
			return;
		uint32 v = *view;
		Opt<Record> r = h->read(Cls::VIEW, v);
		uint32 list = r ? r->u32("f30") : 0;
		if (contains(h->listOf(Cls::CHAR_VIEW_LIST, list), target) && !contains(_charViews, target))
			buildCharView(target, v);
	} else {
		int i = indexOf(_charViews, target);
		if (i >= 0) {
			_charViews.remove_at(i);
			retain(pendingChildren, [target](uint32 o) { return o != target; });
			retain(cvWrapperRegs, [target](uint32 o) { return o != target; });
			out.push_back(Out::Fire(target, Event::DEACTIVATION));
		}
	}
}

/** The new View was activated: build nav-hotspots of its enabled VCNavs (C15, C23). */
void World::viewActivated(uint32 viewId) {
	pendingEntry.reset();
	// H74: the View activation: after the View's Activation, every enabled (C15, class 0x2d) member of View.f30
	// (VCCharViewList 0x2e) is built (TL f54) and posted — before the nav-hotspots (f34) and the Explorables (f38) of the
	// same function (fo-020 186.41: 0x55e9 of [0x55e9, 0x14ec0], 0x14ec0 disabled in the save; Act 190.53)
	if (rules.h74CharView) {
		Opt<Record> r = h->read(Cls::VIEW, viewId);
		uint32 list = r ? r->u32("f30") : 0;
		Common::Array<uint32> cvs;
		Common::Array<uint32> l = h->listOf(Cls::CHAR_VIEW_LIST, list);
		for (uint i = 0; i < l.size(); i++)
			if (h->has(Cls::CHAR_VIEW, l[i]) && isEnabled(Cls::CHAR_VIEW, l[i]))
				cvs.push_back(l[i]);
		// H601: the View's teleport target CharView gets the teleport-click flag
		Opt<Tup2<uint32, uint32> > t = teleportCv.take();
		Opt<uint32> target;
		if (t && t->first == viewId)
			target = t->second;
		for (uint i = 0; i < cvs.size(); i++) {
			if (rules.h601TeleportClick && target == Opt<uint32>(cvs[i]))
				cvClick.push_back(cvs[i]);
			buildCharView(cvs[i], viewId);
		}
	}
	uint mark = out.size();
	Common::Array<uint32> navs = navList(viewId);
	for (uint i = 0; i < navs.size(); i++)
		if (isEnabled(Cls::NAV, navs[i]) && !contains(hotspots, navs[i]))
			buildHotspot(navs[i], HotspotSrc::ViewEntry(viewId));
	// H55: enabled members of View.f38 after the nav-hotspots' registrations, before the background (fo-005 138.66,
	// fo-009 303.97, 328.73..329.04); their Activations follow the hotspots' (fo-005 139.58)
	if (rules.h55Explorable) {
		Common::Array<uint32> xs;
		Common::Array<uint32> l = explorableList(viewId);
		for (uint i = 0; i < l.size(); i++)
			if (isEnabled(Cls::EXPLORABLE, l[i]))
				xs.push_back(l[i]);
		for (uint i = 0; i < xs.size(); i++)
			registerExplorable(xs[i], Opt<uint32>());
		for (uint i = 0; i < xs.size(); i++)
			fireCmd(xs[i], Event::ACTIVATION);
	}
	if (h89On())
		return; // H89: the background was built by View cmd 11 (`WCmd::ViewBuild`), queued ahead
	// C23 step 8: the background (View.f2c) after the nav-hotspots
	Opt<uint32> bg = background;
	chooseBackground();
	h76HoldEntry(mark, bg);
}

/** HYPOTHESIS H53: (re)choose the current View's background — first enabled AssetRef of View.f2c. */
void World::chooseBackground() {
	if (!rules.h53Background || pendingEntry.isSome())
		return; // before C23 step 6 (View activation) the new View has no background yet
	if (!view)
		return;
	uint32 v = *view;
	Opt<Record> r = h->read(Cls::VIEW, v);
	uint32 list = r ? r->u32("f2c") : 0;
	Opt<uint32> pick;
	Common::Array<uint32> l = h->listOf(Cls::ASSET_REF_LIST, list);
	for (uint i = 0; i < l.size(); i++)
		if (isEnabled(Cls::ASSET_REF, l[i])) {
			pick = l[i];
			break;
		}
	if (pick.isSome() && pick != background) {
		// fo-006/fo-009: the previous background is deactivated first (Deact 0x432 → REG 0x6453 → Act 0x6453)
		if (background)
			out.push_back(Out::Fire(*background, Event::DEACTIVATION));
		uint32 asset = *pick;
		Opt<uint32> tl = triggerListOf(asset);
		out.push_back(Out::Reg(asset, tl, RegCause::Background(v)));
		fireCmd(asset, Event::ACTIVATION); // H89: its cmd 0, posted behind its cmd 11
	} else if (pick.isNone() && rules.h1220BgNoneDeact) {
		// H1220 (fo-168 183.799: Disable of the playing background 0x5268 with no other member of View 0x1b33's f2c list
		// enabled → removed → its Deactivation at once, before the trigger's next action)
		if (background)
			out.push_back(Out::Fire(*background, Event::DEACTIVATION));
	}
	background = pick;
}

/** nav-hotspot: registered with TL 0 (C20) and activated (C23). */
void World::buildHotspot(uint32 vcnav, const HotspotSrc &src) {
	hotspots.push_back(vcnav);
	bool entry = src.tag == HotspotSrc::kHotspotViewEntry;
	out.push_back(Out::Hotspot(vcnav, src));
	Opt<uint32> tl = triggerListOf(vcnav);
	out.push_back(Out::Reg(vcnav, tl, RegCause::NavHotspot()));
	if (entry)
		fireCmd(vcnav, Event::ACTIVATION); // H89: posted by View cmd 0
	else
		out.push_back(Out::Fire(vcnav, Event::ACTIVATION));
}

} // End of namespace XFiles
