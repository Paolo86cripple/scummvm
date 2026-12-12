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

#ifndef XFILES_FRONT_REWIND_H
#define XFILES_FRONT_REWIND_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `front/rewind.rs`: the "Try again?" box of a game over (H1700) and the frozen game of a suicide note
 * (H1703), drawn and answered by the front-end — the core only knows the box shows (`Runner::rewindBox`), holds the
 * rewind snapshot (`Runner::rewindSnap`) and closes the box (`Runner::rewindAnswer`). The `Session` methods of
 * rewind.rs are declared in front.h and implemented in rewind.cpp.
 *
 * Traced (C244 / C245 / C247–C250 / C253 / C254 / C255, `traces/fo-229.jsonl` … `traces/fo-242.jsonl`): EndGame with
 * var 0xa15 ≠ 0 shows AssetRef 0xd3b8 (`Graphics/Game/system dialogs/systemBOXmovie.mov`, XG/54200) with "Try
 * again?", YES at (273,278) and NO at (365,278) (the bot's points); YES → PrefClick 0x107be, the startup list 0x66d6,
 * transition_new to the snapshot's View (the last SaveGameState since the Load, else the loaded save's View); NO →
 * PrefClick, the main menu.
 *
 * HYPOTHESIS H1700 (port, display): the box movie (340×140, Motion-JPEG A) centred on a black screen (the original's
 * box routine FUN_004d72a0 centres it; the screen black as `traces/fo-229.jsonl.shots/end.png`), its frame at the time
 * since the box opened (held at the last); the caption and the two buttons are drawn by the port (Courier New bold,
 * the buttons' rects measured on that shot: YES (238,266)–(309,290), NO (330,266)–(401,290)) — the original's button
 * pictures and the caption's font are not decoded.
 *
 * Renamed: `BOX` -> REWIND_BOX, `BOX_W` / `BOX_H` / `BOX_X` / `BOX_Y` -> REWIND_BOX_* (world/dbox.h has BOX_W / H /
 * Y), `CAPTION` -> REWIND_CAPTION, `button_at` -> rewindButtonAt. File-local in rewind.cpp:
 * `inside(r, x, y)`, `rect(fb, r, border, fill)` (a button: a 1-px border, filled inside — name it `buttonRect`,
 * front.h has a `rect`).
 */

/** AssetRef of the box movie (the box routine opens it in category 0x35) */
const uint32 REWIND_BOX = 0xd3b8;
/** the box movie's size and its centred place */
const int32 REWIND_BOX_W = 340;
const int32 REWIND_BOX_H = 140;
const int32 REWIND_BOX_X = (640 - REWIND_BOX_W) / 2; // (SCREEN_W - REWIND_BOX_W) / 2
const int32 REWIND_BOX_Y = (480 - REWIND_BOX_H) / 2; // (SCREEN_H - REWIND_BOX_H) / 2
/** the buttons' hit rects (x1, y1, x2, y2), measured on `traces/fo-229.jsonl.shots/end.png` */
const Arr<int32, 4> YES_RECT = {238, 266, 309, 290};
const Arr<int32, 4> NO_RECT = {330, 266, 401, 290};
const char *const REWIND_CAPTION = "Try again?";

/** The box's button at a screen point: true = YES, false = NO, none = neither. */
Opt<bool> rewindButtonAt(int32 x, int32 y);

} // End of namespace XFiles

#endif
