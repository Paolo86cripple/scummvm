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

#ifndef XFILES_WORLD_AI_H
#define XFILES_WORLD_AI_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `world/ai.rs` — HYPOTHESES H621–H623: the artificial-intuition ("AI") icon, the game's
 * EvidenceIcon 0xdb79 (bar 6 at (530,48), picture 0xdd7c). SetAIList(trigger, list) remembers a hint ActionList and the
 * trigger its actions are posted with; SetAIGlow(n): 0 stops the animation, 1 starts it, n > 1 also names the View a
 * click goes to (H622). The save keeps the list: VCGameState f54 = action list, f58 = trigger.
 * The `World` methods of ai.rs are declared in world.h and implemented in ai.cpp.
 */

/** The AI icon (EvidenceIcon record built at game start, H71) */
const uint32 AI_ICON = 0xdb79;
/** Pref_bArtificialIntuition (the port keeps the preferences as their variables, H81) */
const uint32 PREF_AI = 0x369;

/** The AI icon's native state. */
struct Ai {
	/** the VCTrigger the list's actions are posted with (0 = none) */
	uint32 trigger;
	/** the VCActionList of hints (0 = none) */
	uint32 list;
	/** the position in the list the next click starts from */
	uint cursor;
	/** SetAIGlow >= 1: the icon's animation runs */
	bool glow;
	/** SetAIGlow's View (> 1), the click's destination */
	uint32 target;
	Ai() : trigger(0), list(0), cursor(0), glow(false), target(0) {}
	bool operator==(const Ai &o) const {
		return trigger == o.trigger && list == o.list && cursor == o.cursor && glow == o.glow && target == o.target;
	}
};

} // End of namespace XFiles

#endif
