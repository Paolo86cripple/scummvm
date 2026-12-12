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

#ifndef XFILES_WORLD_H89_H
#define XFILES_WORLD_H89_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `world/h89.rs` — HYPOTHESIS H89 (`Rules::h89QueueModel`): the View steps' follow-up
 * lifecycle fires are ordinary commands of the application's one depth-first queue (C24's insert point).
 * The `World` methods of h89.rs are declared in world.h and implemented in h89.cpp.
 * `QItem` (h89.rs) is defined in world.h, after `Msg`, which it holds by value.
 */

/** An engine command (not an action message) of the H89 queue model (Rust enum with data). */
struct WCmd {
	enum Tag {
		/** lifecycle fires run as one command, in order (one owner; or the old View's Deactivation + its background's, A1) */
		kWCmdFires,
		/** View cmd 11 (command 0xb of the View): chooses and builds the View's background (H53) */
		kWCmdViewBuild,
		/** the rest of a transition after the old View's Deactivation: old nav-hotspots', CharViews', Explorables'
		 * Deactivations, the ViewPoint change and the new View's Activation, each its own command */
		kWCmdExitTail
	} tag;
	/** Fires: (owner, event) */
	Common::Array<Tup2<uint32, byte> > fires;
	/** ViewBuild(view) */
	uint32 view;
	/** ExitTail { dest, vp } */
	uint32 dest;
	Opt<uint32> vp;

	WCmd() : tag(kWCmdFires), view(0), dest(0) {}
	bool operator==(const WCmd &o) const {
		return tag == o.tag && fires == o.fires && view == o.view && dest == o.dest && vp == o.vp;
	}
	bool operator!=(const WCmd &o) const { return !(*this == o); }
	static WCmd Fires(const Common::Array<Tup2<uint32, byte> > &f) { WCmd c; c.tag = kWCmdFires; c.fires = f; return c; }
	static WCmd ViewBuild(uint32 view_) { WCmd c; c.tag = kWCmdViewBuild; c.view = view_; return c; }
	static WCmd ExitTail(uint32 dest_, Opt<uint32> vp_) { WCmd c; c.tag = kWCmdExitTail; c.dest = dest_; c.vp = vp_; return c; }
};

} // End of namespace XFiles

#endif
