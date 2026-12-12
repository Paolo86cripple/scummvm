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

#ifndef XFILES_WORLD_SCHED_H
#define XFILES_WORLD_SCHED_H

#include "xfiles/hdb.h"
#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `world/sched.rs`: scheduler block matrix (C26, fo-008; static layout H47; addresses in RE_NOTES).
 * The scheduler does not dispatch a command of type T to a target of kind K while the counter of cell (T, K) is not
 * zero (a row-wide change hits every column of the row). Only a media player's state change moves the counters.
 * File-local in sched.cpp: `EXTRA_HOLD_CELLS`, `VIDEO_CELLS`.
 */
namespace Sched {
/** Number of target kinds per row. */
const uint KINDS = 0x27;
/** Row-wide pseudo kind: +1 / -1 on every column of the row. */
const uint32 ROW = 0x29;
/** Number of command types (rows). */
const uint TYPES = 23;

/** Target kinds (C26) — Rust `sched::kind`. */
namespace Kind {
const uint32 TRANSITION = 3;
/** a View's runtime object (C28: a transition's View Activation is a type-0 command on it) */
const uint32 VIEW = 4;
const uint32 K4 = VIEW;
const uint32 NAV = 5;
const uint32 ACTION_MSG = 0x17;
const uint32 MEDIA_PLAYER = 0x1b;
} // End of namespace Kind

/** Command types (C24) — Rust `sched::cmd`. */
namespace Cmd {
const uint32 RUN = 0;
const uint32 C10 = 10;
const uint32 C11 = 11;
} // End of namespace Cmd
} // End of namespace Sched

/** One counter change: +1 (`inc`) or -1 on a cell. */
struct CellOp {
	uint32 typ, kind;
	bool inc;
	CellOp() : typ(0), kind(0), inc(false) {}
	CellOp(uint32 t, uint32 k, bool i) : typ(t), kind(k), inc(i) {}
	bool operator==(const CellOp &o) const { return typ == o.typ && kind == o.kind && inc == o.inc; }
};

class Blocks {
public:
	// --- private in Rust ---
	Arr<Arr<int32, Sched::KINDS>, Sched::TYPES> m;
	/** the media state last applied by `Blocks::media` */
	uint32 mediaState;

	/** Rust `Blocks::default()`: every counter 0, media state 0 */
	Blocks() : mediaState(0) {}

	// ---- world/sched.rs -> world/sched.cpp ----
	/** Every counter back to zero (startup). */
	void reset();
	/** One counter change; kind [`ROW`] changes the whole row. */
	void apply(CellOp op);
	int32 get(uint32 typ, uint32 kind) const;
	/** A command (typ, kind) must wait. */
	bool blocked(uint32 typ, uint32 kind) const;
	/** Any counter negative (never seen in the original). */
	bool negative() const;
	/** The player is already in `state` (a switch to it changes nothing). */
	bool mediaStateIs(uint32 state) const;
	bool isZero() const;
	/** A media player's state change (C26): a video entering a non-zero state raises its cells, entering state 0 lowers them; the same state again or a ... */
	Common::Array<CellOp> media(uint32 state, bool video, bool extraHold);
};

/** HYPOTHESIS H51 (static + post-hoc on fo-008, 5/5; confirmed by fo-009, C27): the media-block inputs of [`Blocks::media`] from the AssetRef record: `video` = ... */
Opt<Tup2<bool, bool> > mediaInputsH51(const Hdb &h, uint32 assetRef);

} // End of namespace XFiles

#endif
