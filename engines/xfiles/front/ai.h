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

#ifndef XFILES_FRONT_AI_H
#define XFILES_FRONT_AI_H

#include "xfiles/media/pict.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/ai.rs`: display of the AI icon (EvidenceIcon 0xdb79, bar 6) — H621 (dimmed while no hint
 * applies) and H622 (the spin). Display only: the state is the core's (`world::ai`, world/ai.h).
 *
 * Renamed: `frame` -> aiFrame, `draw` -> aiDraw. File-local in ai.cpp: `dim_keep_key(p)` (darken a picture's pixels
 * except the transparent key colour, H63).
 */

/** HYPOTHESIS H622 (static, the original's icon glow switch FUN_0043bcb0: an icon without a roll-over picture whose
 * shown asset is a kind-2 animation is set to loop and started; switched off it stops and goes back to frame 0): while
 * SetAIGlow ≥ 1 the icon plays the 8 entries of XG/56700.pff (0xdd7c's range 0..7) in a loop with the PFF header's
 * durations (as the cursors, H330); otherwise frame 0. No screenshot shows a glowing icon (every traced shot matches
 * entry 0 exactly or dimmed). */
Opt<Picture> aiFrame(Session &s, uint32 asset);

/** Draw the AI icon at `(x, y)` (its bar rect's top-left); false = not the AI icon / rule off (the caller draws it).
 * HYPOTHESIS H621 (display): while `World::aiLit` is false the icon is drawn darkened as H620's layer (each channel
 * (15·v + 32) >> 6) — 47 of the 48 screenshots of fo-055..fo-080 match (bright = entry 0 pixel for pixel, dim = the
 * same factor; the one miss, fo-060 k12, is the core's H212 divergence: it opened the PDA there). Under a dimming
 * layout (H620) the icon is drawn plain — the layer darkens it once. */
bool aiDraw(Session &s, Bytes &fb, uint32 owner, int32 x, int32 y);

} // End of namespace XFiles

#endif
