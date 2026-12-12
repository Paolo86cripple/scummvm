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

#ifndef XFILES_FRONT_INTRO_H
#define XFILES_FRONT_INTRO_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `front/intro.rs`: the application's cold start (port side): the intro movies before the
 * main menu, then the menu with no game running. The `Session` methods of intro.rs are declared in front.h and
 * implemented in intro.cpp.
 *
 * CONFIRMED C240 / C241 (fo-225 / fo-226, AG18: `traces/fo-225.jsonl`, `traces/fo-226.jsonl`, shots
 * `traces/fo-225.jsonl.burst/`); static side H1660 / H1661 (RE_NOTES). After the startup (C33) the app start calls the
 * intro routine (**FUN_004721a0**), which — unless PrefSkipIntro (var 0x3e2; static only) — plays four movies natively
 * (no REG / View / trigger in the trace; the port resolves their files through the AssetRefs the routine names), each
 * at the previous one's end:
 * **0xdac3** XV/56003.xmv Fox Interactive (9.04 s, 140×144 at (250,168)), **0xdac2** XV/56002.xmv HyperBole (10.01 s,
 * 560×400 at (40,40)), **0x4cd4** XV/19668.xmv the opening cinematic (72.375 s, 600×240 at (20,120)), **0xdac1**
 * XV/56001.xmv the title (45.02 s, 560×400 at (40,40)) — each centred on black; without input the menu comes 136.6 s
 * after the first logo (C240).
 * - Skip (C241): one left or right **button down** ends the current movie only, the next starts at once; after the 4th
 *   the main menu is built at once. Esc / Space / Enter and pointer moves skip nothing, and the keys are never
 *   delivered later. Static (not traced): Alt+X (WM_SYSKEYDOWN 'X' in the intro's message loop) ends the intro with 0
 *   → the program exits.
 * - Static (not traced): the intro routine checks 0xdac3's media first — not found → no intro.
 * - Then (C240) the main menu (0xc1af / 0xc1b1 / 0x17070 / 0xc1b5 / 0xc1b3 within 0.3 s; H404's screen) with no game
 *   running; no attract loop.
 * Port assumption: each movie's sound track plays with it (the bottle had no audio driver, E7).
 *
 * Renamed: `MOVIES` -> INTRO_MOVIES, enum `Start` -> IntroStart.
 */

/** The intro routine's movies in play order (AssetRefs). */
const Arr<uint32, 4> INTRO_MOVIES = {0xdac3, 0xdac2, 0x4cd4, 0xdac1};
/** PrefSkipIntro (H1660, static) */
const uint32 VAR_SKIP_INTRO = 0x3e2;

/** How the program starts (the window's / the web page's choice). Rust `intro::Start`. */
enum IntroStart {
	/** as the original: the intro movies (unless PrefSkipIntro), then the main menu */
	kStartIntro,
	/** the main menu at once (`--skip-intro`) */
	kStartMenu,
	/** straight into New Game (the port's old start; `--new-game`) */
	kStartNewGame
};

/** The intro's state: which movie plays and since when (the intro's own clock; the game's does not run). */
struct Intro {
	/** index into INTRO_MOVIES */
	uint i;
	/** intro clock, ms (Rust `clock`: a forbidden symbol in ScummVM) */
	uint64 clockMs;
	/** intro clock when the current movie started */
	uint64 t0;

	Intro() : i(0), clockMs(0), t0(0) {}
	bool operator==(const Intro &o) const { return i == o.i && clockMs == o.clockMs && t0 == o.t0; }
};

} // End of namespace XFiles

#endif
