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

// Port of Shiloh `world/h76.rs` — HYPOTHESIS H76 (`Rules::h76EntryHotspotOrder`, RE_NOTES H76; post-hoc fo-009 0x4be,
// fo-021 0x3ef): the lifecycle fires that follow a View step run as queued commands behind every action already
// queued — including the actions the step's own synchronous fires post (A1: the background's Activation / Deactivation).
//
// - Entry: the Activations of the nav-hotspots (and Explorables, H55) built by the View's Activation wait for the View's
//   and its new background's posts to run (fo-009 304.61..310.44 0x15a09..0x15a0d, then 310.90 Act 0x4c4..; fo-021
//   258.86 0x159e5/0x159e6 -> Enable-built 0xd242 / 0xd244 Act at once (C24 front), then 263.30 Act 0x3f4, 0x3f9).
// - Exit: after Deact(old View), Deact(old background) their posts run first (C23 "its posts run"), then the remaining
//   old nav-hotspots' Deactivations, the old Explorables', the ViewPoint change and the new View's Activation (fo-021
//   275.48 0x159e9 / 0x159ea Disable 0xd242 / 0xd244 -> Deact at once, 278.90 Deact 0x3f4, 0x3f9, 279.62 Act 0xd237).
//
// The world has no command queue for fires (the replay feeds the trace's fires; the closed-loop runner orders its own,
// A2), so the held fires carry a marker into the action queue: `at` = number of queued messages ahead of them (front
// insertions, C24, before the marker move it back), `wait` = owners whose fire (whose posts) is still to come. When
// nothing is ahead and nothing is awaited, the fires are emitted.

#include "xfiles/world/world.h"

namespace XFiles {

bool World::h76On() const {
	return rules.h76EntryHotspotOrder && !rules.h89QueueModel; // H89 replaces the hold
}

bool World::h76HoldExit(uint32 dest, Opt<uint32> vp, Opt<uint32> oldBg) {
	if (!h76On())
		return false;
	Common::Array<Tup2<uint32, byte> > wait;
	// the old View's Deactivation is the one pushed by `transition` (C23); its background's goes with it (A1)
	Opt<uint32> oldView;
	for (uint i = out.size(); i > 0; i--) {
		const Out &o = out[i - 1];
		if (o.tag == Out::kOutFire && o.event == Event::DEACTIVATION && h->has(Cls::VIEW, o.owner)) {
			oldView = Opt<uint32>(o.owner);
			break;
		}
	}
	Common::Array<uint32> owners;
	if (oldView)
		owners.push_back(*oldView);
	if (oldBg)
		owners.push_back(*oldBg);
	for (uint i = 0; i < owners.size(); i++)
		if (registered.contains(owners[i]))
			wait.push_back(tup(owners[i], Event::DEACTIVATION));
	// the tail steps are posted by the transition's command: C24 front insertion, ahead of older pending actions
	// (fo-005 160.24..160.44 Deact 0x396 .. 0x2e0 before 0xac67 / 0x119eb, posted at 157.87 / 157.98)
	uint at = started ? MIN<uint>(ins, queue.size()) : queue.size();
	h76Seq += 1;
	Held hd;
	hd.id = h76Seq;
	hd.step = Step::Exit(dest, vp);
	hd.at = at;
	hd.wait = wait;
	held = Opt<Held>(hd);
	h76Settle();
	return true;
}

void World::h76HoldEntry(uint mark, Opt<uint32> bgBefore) {
	if (!h76On())
		return;
	Opt<uint32> bg;
	if (background && !(bgBefore && *bgBefore == *background))
		bg = background;
	Common::Array<uint32> fires;
	uint i = mark;
	while (i < out.size()) {
		const Out &o = out[i];
		if (o.tag == Out::kOutFire && o.event == Event::ACTIVATION && !(bg && *bg == o.owner)) {
			fires.push_back(o.owner);
			out.remove_at(i);
		} else {
			i += 1;
		}
	}
	// (not filtered by `registered`: the replay registers the background only when the trace does, after this)
	Common::Array<Tup2<uint32, byte> > wait;
	if (bg)
		wait.push_back(tup(*bg, Event::ACTIVATION));
	// posted by the View's Activation command after its own posts: C24 front insertion, ahead of older pending
	// actions (fo-013 132.19..133.82 the gated Acts of 0x2b9, 0x2c2, 0x4f0, 0x1432c before the restored timer message
	// 135.44, H67) — not behind everything queued (A2 of the runner)
	uint at = started ? MIN<uint>(ins, queue.size()) : queue.size();
	h76Seq += 1;
	Held hd;
	hd.id = h76Seq;
	hd.step = Step::Entry(fires);
	hd.at = at;
	hd.wait = wait;
	held = Opt<Held>(hd);
	h76Settle();
}

void World::h76Fired(uint32 owner, byte ev) {
	if (held) {
		const Tup2<uint32, byte> x = tup(owner, ev);
		retain(held->wait, [&](const Tup2<uint32, byte> &w) { return w != x; });
	}
	h76Settle();
}

void World::h76Inserted(uint i) {
	if (held) {
		if (i <= held->at)
			held->at += 1;
	}
}

void World::h76Removed(uint i) {
	if (held) {
		if (i < held->at)
			held->at -= 1;
	}
}

bool World::h76Behind(uint i) const {
	return held.isSome() && i >= held->at;
}

void World::h76Settle() {
	if (h76External)
		return; // the runner releases it (`h76ReleaseId`)
	if (held.isSome() && held->at == 0 && held->wait.empty())
		h76Release();
}

void World::h76SetExternal() {
	h76External = true;
}

Opt<uint64> World::h76Held() const {
	if (held)
		return Opt<uint64>(held->id);
	return Opt<uint64>();
}

void World::h76ReleaseId(uint64 id) {
	if (h76Held() == Opt<uint64>(id))
		h76Release();
}

void World::h76Release() {
	if (held.isNone())
		return;
	Held hd = held.take().val;
	switch (hd.step.tag) {
	case Step::kStepEntry:
		for (uint i = 0; i < hd.step.entry.size(); i++)
			out.push_back(Out::Fire(hd.step.entry[i], Event::ACTIVATION));
		break;
	case Step::kStepExit:
		exitTail(hd.step.dest, hd.step.vp);
		break;
	default:
		break;
	}
}

} // End of namespace XFiles
