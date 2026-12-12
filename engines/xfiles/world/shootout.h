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

#ifndef XFILES_WORLD_SHOOTOUT_H
#define XFILES_WORLD_SHOOTOUT_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `world/shootout.rs` — HYPOTHESIS H730 (static reading; rounds hold on C166–C168): the
 * Smolnikoff shootout's native procedures (Node 6, "The Russians"). Draws use the H550 generator
 * (`World::liveRandValue`); outside live play a draw is unknown (state unknown until the next InitSmShootout).
 * The `World` methods of shootout.rs are declared in world.h and implemented in shootout.cpp.
 * File-local in shootout.cpp: ALL_DOWN_VIEW, WILL_SHOT_ASSET, VAR_ACTION_DIFFICULTY, HIT_PERCENT, `hitPercent`.
 * Not ported: `picks_from_trace` (trace replay, `crate::replay`).
 */

/** The action-scene difficulty preference (private in Rust). */
enum Difficulty {
	kDifficultyEasy,
	kDifficultyNormal,
	kDifficultyHard
};

/** Rust `Difficulty::from_pref`: 'E' easy, 'H' hard, else normal. */
Difficulty difficultyFromPref(byte c);

/** A goon's appearance on screen: its first, or its second or later (private in Rust). */
enum Appearance {
	kAppearanceFirst,
	kAppearanceLater
};

/** One goon's state (private in Rust). */
struct Goon {
	/** The game variable that mirrors `shot` (0 = not bound) */
	uint32 var;
	/** How often the goon was picked (0..=2; later picks stay at 2) */
	uint32 picks;
	bool shot;
	Goon() : var(0), picks(0), shot(false) {}

	// ---- world/shootout.rs -> world/shootout.cpp ----
	/** The appearance after its latest pick (None before the first) */
	Opt<Appearance> appearance() const;
};

/** H730: the shootout's state. */
struct Smol {
	// --- private in Rust ---
	Arr<Goon, 3> goons;
	/** The goon on screen (index), if any */
	Opt<uint> target;
	/** A draw was unknown since the last InitSmShootout (replay / trace: no live generator) */
	bool unknown;
	Smol() : unknown(false) {}

	// ---- world/shootout.rs -> world/shootout.cpp ----
	/** The first standing goon from `drawn` on, in the cyclic order 1 → 2 → 3 → 1 (None when all are down) */
	Opt<uint> standingFrom(uint drawn) const;
	/** Goon `i` appears: the View of its next appearance from the pick table, its pick count moved on */
	uint32 appear(uint i, Slice<Arr<uint32, 3> > table);
};

} // End of namespace XFiles

#endif
