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

#ifndef XFILES_WORLD_H76_H
#define XFILES_WORLD_H76_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `world/h76.rs` — HYPOTHESIS H76 (`Rules::h76EntryHotspotOrder`): the lifecycle fires
 * that follow a View step run as queued commands behind every action already queued. The held fires carry a marker
 * into the action queue: `at` = number of queued messages ahead of them, `wait` = owners whose fire is still to come.
 * The `World` methods of h76.rs are declared in world.h and implemented in h76.cpp.
 */

/** Rust `h76::Step` (enum with data). */
struct Step {
	enum Tag {
		/** Activations held at a View entry: Entry(owners) */
		kStepEntry,
		/** the rest of a transition after the old View's Deactivation (`World::exitTail`): Exit { dest, vp } */
		kStepExit
	} tag;
	Common::Array<uint32> entry;
	uint32 dest;
	Opt<uint32> vp;
	Step() : tag(kStepEntry), dest(0) {}
	static Step Entry(const Common::Array<uint32> &e) { Step s; s.tag = kStepEntry; s.entry = e; return s; }
	static Step Exit(uint32 dest_, Opt<uint32> vp_) { Step s; s.tag = kStepExit; s.dest = dest_; s.vp = vp_; return s; }
};

/** Rust `h76::Held` (fields private to h76.rs in Rust). */
struct Held {
	uint64 id;
	Step step;
	uint at;
	Common::Array<Tup2<uint32, byte> > wait;
	Held() : id(0), at(0) {}
};

} // End of namespace XFiles

#endif
