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

// Headless self-tests used to compare the port with Shiloh (engine option xf_selftest). Not part of play.

#include "common/config-manager.h"
#include "common/file.h"
#include "common/savefile.h"
#include "common/system.h"

#include "xfiles/hdb.h"
#include "xfiles/selftest.h"
#include "xfiles/vfs.h"
#include "xfiles/front/front.h"
#include "xfiles/front/host.h"
#include "xfiles/front/intro.h"
#include "xfiles/front/script.h"
#include "xfiles/world/run.h"
#include "xfiles/world/world.h"

namespace XFiles {

static void fnv(uint64 &h, const byte *b, uint n) {
	for (uint i = 0; i < n; i++) {
		h ^= b[i];
		h *= 0x100000001b3ULL;
	}
}

/** The same walk as Shiloh `examples/world_walk.rs`: settle, click a deterministic clickable, print state. */
static void worldWalk(const Hdb &h, const Hdb &g, uint steps, uint64 seed, bool withLog, Common::String &out) {
	Runner r(h, g, Rules::all());
	r.newGame();
	uint64 now = 0;
	for (uint step = 0; step < steps; step++) {
		for (int k = 0; k < 64; k++) {
			r.run(100000);
			Opt<uint32> m = r.playing();
			if (m)
				r.mediaEnded(*m);
			else if (r.pending() == 0)
				break;
		}
		now += 500;
		r.advance(now);
		r.run(100000);
		uint64 hl = 0xcbf29ce484222325ULL, he = 0xcbf29ce484222325ULL;
		for (uint i = 0; i < r.log.size(); i++) {
			fnv(hl, (const byte *)r.log[i].c_str(), r.log[i].size());
			fnv(hl, (const byte *)"\n", 1);
		}
		for (uint i = 0; i < r.execs.size(); i++) {
			byte b[4] = { (byte)r.execs[i], (byte)(r.execs[i] >> 8), (byte)(r.execs[i] >> 16), (byte)(r.execs[i] >> 24) };
			fnv(he, b, 4);
		}
		Common::Array<Clickable> cl = r.clickables();
		Common::String owners;
		for (uint i = 0; i < cl.size(); i++) {
			if (i)
				owners += ",";
			owners += Common::String::format("%x", cl[i].owner);
		}
		Common::String view = r.w.view ? Common::String::format("Some(\"%x\")", *r.w.view) : Common::String("None");
		out += Common::String::format("%u view=%s disp=%u execs=%u %08x%08x trans=%u log=%u %08x%08x click=[%s]\n", step,
		                              view.c_str(), r.dispatched, r.execs.size(), (uint32)(he >> 32), (uint32)he,
		                              r.transitions.size(), r.log.size(), (uint32)(hl >> 32), (uint32)hl, owners.c_str());
		if (cl.empty())
			continue;
		uint idx;
		if (seed == 0)
			idx = (step * 7 + 3) % cl.size();
		else {
			seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
			idx = (uint)((seed >> 33) % cl.size());
		}
		Clickable c = cl[idx];
		r.hover(Opt<uint32>(c.owner));
		r.clickClickable(c);
	}
	if (withLog)
		for (uint i = 0; i < r.log.size(); i++)
			out += "LOG " + r.log[i] + "\n";
}


/** Shiloh `xf --frames N --dump DIR [--hyp] [--steps S] [--every MS]` (bin/xf.rs `headless`, no trace / route). */
static Common::Array<Common::SharedPtr<Hdb> > g_keep;

static bool frameHostRequest(Session &s, const Common::Path &data) {
	Opt<HostReq> req = hostRequest(s);
	if (!req)
		return false;
	Common::Path path;
	bool load = false;
	switch (req->tag) {
	case HostReq::kHostReqQuit:
		return true;
	case HostReq::kHostReqNew:
		path = data.appendComponent("XFiles.gam");
		break;
	default:
		path = req->path;
		load = true;
		break;
	}
	Common::SharedPtr<Hdb> g = Hdb::open(path);
	if (g) {
		g_keep.push_back(g);
		s.reload(*g, load);
	}
	return false;
}

static void frames(const Hdb &h, const Hdb &g, const Common::Path &data, Common::String &out) {
	uint n = ConfMan.hasKey("xf_frames") ? (uint)ConfMan.getInt("xf_frames") : 100;
	uint64 every = ConfMan.hasKey("xf_every") ? (uint64)ConfMan.getInt("xf_every") : 500;
	bool hyp = ConfMan.hasKey("xf_hyp") && ConfMan.getBool("xf_hyp");
	Common::Path dir = ConfMan.getPath("xf_dump");
	Session s(h, g, data, hyp ? rulesHyp() : rules());
	s.setSaves(Slots::open("xf-")); // as Shiloh's headless run (bin/xf.rs set_saves)
	s.boot(kStartNewGame);
	if (ConfMan.hasKey("xf_script")) {
		Common::Array<ScriptInput> inputs;
		Common::String err;
		if (!scriptParse(ConfMan.get("xf_script"), inputs, &err)) {
			out += "script: " + err + "\n";
			return;
		}
		settleTimers(s, 100, 900000);
		for (uint i = 0; i < inputs.size(); i++) {
			scriptApply(s, inputs[i]);
			settleTimers(s, 100, 900000);
			if (frameHostRequest(s, data)) {
				out += "quit requested by the menu\n";
				break;
			}
		}
	}
	for (uint written = 0; written < n; written++) {
		s.tick(every);
		Bytes fb = s.render();
		Common::DumpFile f;
		if (!f.open(dir.appendComponent(Common::String::format("%05u.ppm", written)), true)) {
			out += "cannot write frames\n";
			return;
		}
		writePpm(f, Slice<byte>(fb.data(), fb.size()));
	}
	out += Common::String::format("frames %u, game time %u ms\n", n, (uint32)s.now);
	Common::String views;
	for (uint i = 0; i < s.r.transitions.size(); i++)
		views += Common::String::format("%s0x%x/%u", i ? " -> " : "", s.r.transitions[i].first, s.r.transitions[i].second);
	out += "views: " + views + "\n";
}

bool runSelfTest(const Common::String &name, Common::String &out) {
	Common::Path game = ConfMan.getPath("path");
	DataSet ds;
	Common::String err;
	if (!DataSet::open(game, "", ds, err)) {
		out = "vfs: " + err + "\n";
		return false;
	}
	vfsMount(ds);
	Common::SharedPtr<Hdb> h = Hdb::open(game.appendComponent("XFiles.hdb"), &err);
	Common::SharedPtr<Hdb> g = Hdb::open(game.appendComponent("XFiles.gam"), &err);
	if (!h || !g) {
		out = "hdb: " + err + "\n";
		return false;
	}
	if (name.hasPrefix("world_walk")) {
		uint steps = ConfMan.hasKey("xf_steps") ? (uint)ConfMan.getInt("xf_steps") : 200;
		uint64 seed = ConfMan.hasKey("xf_seed") ? (uint64)ConfMan.getInt("xf_seed") : 0;
		worldWalk(*h, *g, steps, seed, ConfMan.hasKey("xf_log") && ConfMan.getBool("xf_log"), out);
		return true;
	}
	if (name == "frames") {
		frames(*h, *g, game, out);
		return true;
	}
	out = "unknown self-test " + name + "\n";
	return false;
}

} // End of namespace XFiles
