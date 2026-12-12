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
#include "xfiles/world/pda.h"
#include "xfiles/world/world.h"

namespace XFiles {

// HYPOTHESIS H624 (static, NOT traced) — the PDA note pad (layout 0x8035).
//
// The notes are AssetRefs in the game state's VCPDANotes list (EnablePDANote, H178: `Procs::notes`; H1602: an ordered
// insert by objId — ascending unless a loaded list was not). They are grouped by day: the exe lists 23 InterfaceItems
// of layout 0x8035 (never shown) whose AssetRefLists hold the notes of day 1..23, a key note per day and two extra
// notes for day 3 (`exetables`: `noteDays`, `noteKeys`, `noteDay3Extra`). Procedures:
// - NotePadInit (the panel item 0xc8f4's Activation): the text panel (Courier New 12) in item 0xc8f4 (213,90)–(411,344);
//   days := the number of leading days with at least one note in the list (at least 1); the current day is kept
//   (initially 0); the day number (current + 1) is shown in item 0x1079e; the panel lists every note of the list, in
//   list order, that belongs to the current day; the address link 0xf7bf is enabled (engine type 3) iff the day's key
//   note is in the list — on day 3 also both extra notes.
// - NoteFlipDay(0) next day (only while current < days − 1), NoteFlipDay(1) previous day (only while current > 0): on a
//   change the panel is rebuilt; then the day number and 0xf7bf as above.
// - EnableAllNotes: every day item's notes added to the list.
// - MainScroll(0) / MainScroll(1) (items 0xace6 / 0xace7, repeated while held by their Timer triggers): the panel one
//   line up / down (the step is not decoded — one text line assumed).

namespace {

/** the address link (303,365)–(335,381) */
const uint32 NOTE_ADDR_LINK = 0xf7bf;

} // End of anonymous namespace

bool World::noteProc(const Common::String &name, Slice<uint32> args) {
	if (name == "NotePadInit") {
		notesUi.days = MAX<uint>(noteDays(), 1);
		notesUi.scroll = 0;
		notesUi.open = true;
		noteLink();
	} else if (name == "NoteFlipDay" && args.size() >= 1) {
		const uint32 dir = args[0];
		NotePad &n = notesUi;
		bool changed;
		if (dir == 0 && n.day + 1 < n.days) {
			n.day += 1;
			changed = true;
		} else if (dir == 1 && n.day > 0) {
			n.day -= 1;
			changed = true;
		} else {
			changed = false;
		}
		if (changed)
			n.scroll = 0;
		noteLink();
	} else if (name == "EnableAllNotes") {
		const Common::Array<uint32> &days = h->exe->noteDays;
		for (uint i = 0; i < days.size(); i++) {
			Opt<Record> r = h->read(Cls::INTERFACE_ITEM, days[i]);
			const uint32 list = r.isSome() ? r->u32("f44") : 0;
			Common::Array<uint32> as = h->listOf(Cls::ASSET_REF_LIST, list);
			for (uint j = 0; j < as.size(); j++) {
				if (!contains(px.notes, as[j]))
					listAdd(px.notes, as[j], rules.h1602SortedLists);
			}
		}
		notesUi.days = h->exe->noteDays.size();
	} else if (name == "MainScroll" && args.size() >= 1 && notesUi.open) {
		const uint32 dir = args[0];
		// the front clamps the line to the laid-out text
		if (dir == 0)
			notesUi.scroll = notesUi.scroll > 0 ? notesUi.scroll - 1 : 0;
		else
			notesUi.scroll += 1;
	} else if (name == "ScrollTextKill" && notesUi.open) {
		notesUi.open = false;
	} else {
		return false;
	}
	return true;
}

Common::Array<uint32> World::dayNotes(uint day) const {
	if (day >= h->exe->noteDays.size())
		return Common::Array<uint32>();
	const uint32 item = h->exe->noteDays[day];
	Opt<Record> r = h->read(Cls::INTERFACE_ITEM, item);
	const uint32 list = r.isSome() ? r->u32("f44") : 0;
	return h->listOf(Cls::ASSET_REF_LIST, list);
}

uint World::noteDays() const {
	uint n = 0;
	for (uint d = 0; d < h->exe->noteDays.size(); d++) {
		Common::Array<uint32> dn = dayNotes(d);
		bool any = false;
		for (uint i = 0; i < dn.size(); i++)
			if (contains(px.notes, dn[i])) {
				any = true;
				break;
			}
		if (!any)
			break;
		n++;
	}
	return n;
}

void World::noteLink() {
	const uint day = notesUi.day;
	const ExeTables &exe = *h->exe;
	bool on = day < exe.noteKeys.size() && contains(px.notes, exe.noteKeys[day]);
	if (day == 2) {
		bool all = true;
		for (uint i = 0; i < exe.noteDay3Extra.size(); i++)
			if (!contains(px.notes, exe.noteDay3Extra[i])) {
				all = false;
				break;
			}
		on = on && all;
	}
	// an engine-built type-3 message on the InterfaceItem (as procs.cpp engineEnable, H97)
	engineEnables.push_back(Tup3<uint32, uint32, byte>(Cls::INTERFACE_ITEM, NOTE_ADDR_LINK, (byte)on));
	post(Msg(0, 0), PostSrc::Engine());
}

Common::Array<uint32> World::noteAssets() const {
	Common::Array<uint32> day = dayNotes(notesUi.day);
	Common::Array<uint32> r;
	for (uint i = 0; i < px.notes.size(); i++)
		if (contains(day, px.notes[i]))
			r.push_back(px.notes[i]);
	return r;
}

} // End of namespace XFiles
