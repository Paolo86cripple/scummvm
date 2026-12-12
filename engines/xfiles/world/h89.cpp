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

// Port of Shiloh `world/h89.rs` — HYPOTHESIS H89 (`Rules::h89QueueModel`, RE_NOTES H89; static + H76's traces): the
// View steps' follow-up lifecycle fires are ordinary commands of the application's one depth-first queue: a post
// inserts right after the running message (the cursor moves onto it, so one dispatch's posts stay in post order) and
// the scheduler (FUN_00402830) restarts at the head after every dispatch. This is C24's insert point, so the world's
// queue (and the runner's) express it directly once the steps are commands instead of synchronous fires:
// - View cmd 0 posts View cmd 11 (`WCmd::ViewBuild`: builds the background object, whose cmd 0 = Activation is posted
//   right behind it) *before* its trigger actions, CharViews, View cmd 10, nav-hotspots, Explorables (each a command)
//   -> depth-first, the background's Activation and everything it posts run first;
// - the old View's Deactivation (with its background's, A1) is one command, the rest of the exit (`WCmd::ExitTail`:
//   obj_remove of the hotspots / CharViews / Explorables, ViewPoint change, new View cmd 0) another behind it, so the
//   Deactivation's posts run first.
//
// Replaces H76's hold (h76.cpp) when on. In the lock-step replay the trace supplies the fires: a fire command at the
// head emits its prediction and, if the owner's triggers post on that event, waits for the trace's fire (its posts go
// in front). A dispatch of a message that lies behind queued commands runs them first (fallback, counted in
// `World::h89Flushes`). In the closed-loop runner the world does not queue: commands go out in post order
// (`Out::Fire`, `Out::Command`) and the runner's C24 queue runs them (`World::runCmd`).

#include "xfiles/world/world.h"

namespace XFiles {

bool World::h89On() const {
	return rules.h89QueueModel;
}

void World::postCmd(const WCmd &c) {
	if (h76External) {
		if (c.tag == WCmd::kWCmdFires) {
			for (uint i = 0; i < c.fires.size(); i++)
				out.push_back(Out::Fire(c.fires[i].first, c.fires[i].second));
		} else {
			out.push_back(Out::Command(c));
		}
		return;
	}
	uint at = started ? MIN<uint>(ins, queue.size()) : queue.size();
	queue.insert_at(at, QItem::Cmd(c));
	if (started)
		ins += 1;
}

void World::fireCmd(uint32 o, byte ev) {
	if (h89On()) {
		Common::Array<Tup2<uint32, byte> > v;
		v.push_back(tup(o, ev));
		postCmd(WCmd::Fires(v));
	} else {
		out.push_back(Out::Fire(o, ev));
	}
}

bool World::h89WillPost(uint32 o, byte ev) const {
	if (ev == Event::ACTIVATION && restoring)
		return false; // C30: a gated Activation fires no trigger
	uint32 tl;
	Common::HashMap<uint32, uint32>::const_iterator r = registered.find(o);
	if (r != registered.end())
		tl = r->_value;
	else
		tl = triggerListOf(o).unwrapOr(0);
	if (tl == 0)
		return false;
	Common::Array<Tup3<uint32, byte, uint32> > ts = triggers(tl);
	for (uint i = 0; i < ts.size(); i++)
		if (ts[i].second == ev)
			return true;
	return false;
}

void World::runCmd(const WCmd &c) {
	switch (c.tag) {
	case WCmd::kWCmdFires: {
		// (a copy: `c` may live in a container this call changes)
		Common::Array<Tup2<uint32, byte> > v = c.fires;
		for (uint k = 0; k < v.size(); k++) {
			uint32 o = v[k].first;
			byte ev = v[k].second;
			out.push_back(Out::Fire(o, ev));
			if (!h76External && h89WillPost(o, ev)) {
				int i = indexOf(h89Prefired, tup(o, ev));
				if (i >= 0)
					h89Prefired.remove_at((uint)i);
				else
					h89Await.push_back(tup(o, ev));
			}
		}
		break;
	}
	case WCmd::kWCmdViewBuild:
		if (view == Opt<uint32>(c.view))
			chooseBackground();
		break;
	case WCmd::kWCmdExitTail: {
		uint32 dest = c.dest;
		Opt<uint32> vp = c.vp;
		// a newer transition took over (runner: stale command)
		if (pendingEntry == Opt<uint32>(dest))
			exitTail(dest, vp);
		break;
	}
	default:
		break;
	}
}

void World::h89Fired(uint32 owner, byte ev) {
	if (!h89On() || h76External)
		return;
	const Tup2<uint32, byte> x = tup(owner, ev);
	int i = indexOf(h89Await, x);
	if (i >= 0) {
		h89Await.remove_at((uint)i);
		return;
	}
	for (uint q = 0; q < queue.size(); q++) {
		if (queue[q].tag == QItem::kQCmd && queue[q].cmd.tag == WCmd::kWCmdFires && contains(queue[q].cmd.fires, x)) {
			h89Prefired.push_back(x);
			return;
		}
	}
}

void World::h89Pump() {
	if (!h89On() || h76External)
		return;
	while (h89Await.empty()) {
		if (queue.empty() || queue[0].tag != QItem::kQCmd)
			break;
		WCmd c = queue[0].cmd;
		queue.remove_at(0);
		beginDispatch();
		runCmd(c);
	}
}

void World::h89FlushTo(Opt<uint32> action) {
	if (!h89On() || h76External)
		return;
	for (;;) {
		uint i = queue.size();
		for (uint q = 0; q < queue.size(); q++)
			if (queue[q].tag == QItem::kQMsg && (action.isNone() || queue[q].msg.action == *action)) {
				i = q;
				break;
			}
		int jj = -1;
		for (uint j = 0; j < i; j++)
			if (queue[j].tag == QItem::kQCmd) {
				jj = (int)j;
				break;
			}
		if (jj < 0)
			break;
		uint j = (uint)jj;
		WCmd c = queue[j].cmd;
		queue.remove_at(j);
		h89Flushes += 1;
		h89Await.clear();
		started = true;
		ins = j;
		runCmd(c);
	}
}

void World::h89FlushAll() {
	if (!h89On() || h76External)
		return;
	// the running dispatch's insert point, counted in messages (commands only post commands: the messages stay)
	uint k = 0;
	const uint lim = MIN<uint>(ins, queue.size());
	for (uint q = 0; q < lim; q++)
		if (queue[q].tag == QItem::kQMsg)
			k++;
	bool wasStarted = started;
	for (;;) {
		int jj = -1;
		for (uint q = 0; q < queue.size(); q++)
			if (queue[q].tag == QItem::kQCmd) {
				jj = (int)q;
				break;
			}
		if (jj < 0)
			break;
		uint j = (uint)jj;
		WCmd c = queue[j].cmd;
		queue.remove_at(j);
		h89Flushes += 1;
		h89Await.clear();
		started = true;
		ins = j;
		runCmd(c);
	}
	started = wasStarted;
	ins = k;
}

} // End of namespace XFiles
