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

#ifndef XFILES_FRONT_MENU_H
#define XFILES_FRONT_MENU_H

#include "xfiles/world/devices.h"
#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types and free functions of Shiloh `front/menu.rs`: the game's menu screen (Esc / the top-right object,
 * H169; also the main menu): a native object of the original (FUN_0048f670), drawn by the front-end — the core only
 * knows it is open (`Runner::menuOpen`) and what was chosen (`Runner::menuChoose`). The `Session` methods of menu.rs
 * are declared in front.h and implemented in menu.cpp.
 *
 * HYPOTHESIS H404 (static, not traced — screenshots of the original's menu exist only as the bot's E9 notes: "New"
 * (570,101), "Load" (555,145), "Save" (555,195), "Return"):
 * - pictures: the object's activation builds players of four AssetRefs and one picture — 0xc1af LEFTmain.mov
 *   (XG/49583.xmv) in (0,0)–(472,480), 0xc1b1 MIDloop.mov (XG/49585) in (61,103)–(449,413), 0xc1b5 TOPro.mov (XG/49589)
 *   in (57,0)–(409,60), 0xc1b3 RIGHT.mov (XG/49587, the item labels) in (472,0)–(640,480), the sound 0x17070
 *   MIDloop.amv, and — while a game runs — 0x11cbf return.pic (x.pff 610) at (472,215)–(640,273). The rects are static
 *   constants of the original.
 * - items (hit rects all x 472..638, height 36): New y 78, Load 126, Save 175 (only while a game runs), Return 225,
 *   Options 275, Help 330, Quit 385. A click (FUN_004978a0) plays the click sound 0x107be, seeks RIGHT.mov to the
 *   item's "chosen" time, then New → a new game, Load → the load screen (H70), Save → the save screen (H140), Return →
 *   the menu removed and the game unpaused, Options → the preferences page + show 0xc24a, Help → show 0xc51c, Quit →
 *   the program's exit request.
 * - hover (FUN_0045eac0): an item plays RIGHT.mov from its "hover" time to its "chosen" time (the label turns into a
 *   description, e.g. the New item's description at 6700) and holds there; no item → the idle frame 5000; TOPro plays
 *   while the pointer is in its rect, else stops and rewinds. Times (ms, static): New 6200→6700, Load 7000→7500, Save
 *   7800→8300, Return 8600→9100, Options 9400→9900, Help 10200→10700, Quit 11000→11500. return.pic shows when no item
 *   is hovered.
 * - Opening (C290, fo-225 / fo-226 / fo-224 / fo-228 / fo-242): the **first** menu of the program (no menu shown
 *   before, PrefSkipIntro off) plays LEFTmain.mov 0→5400 alone (a blocking wait), then RIGHT.mov 0→5000 (the items fade
 *   in), MIDloop.mov and MIDloop.amv start together at LEFTmain's end (mv_start +5.42 s); every later opening (the Esc
 *   menu, the menu after a game end) starts only MIDloop.mov / MIDloop.amv, the others shown at their end frames.
 *   H2344: the first opening's two waits (LEFTmain, then RIGHT.mov 0→5000) take no pointer input (no message pump;
 *   fo-224 / fo-226); what came meanwhile is handled at their end. The game is paused while the menu shows (the front's
 *   clock stops; queued commands still run); Esc while the menu shows = Return (port choice).
 * - Sound (H1770, static + data, not traced — the bottle has no audio driver): the menu's players are QuickTime movies
 *   with their sound tracks (each gets its volume, mv_vol, at its creation in every trace): LEFTmain.mov, RIGHT.mov and
 *   TOPro.mov have ima4 tracks, MIDloop.mov none. RIGHT.mov's track has a short sound in each item's hover range, so the
 *   hover (a play range hover → chosen) **is** the hover sound; a click (stop, seek to the chosen time) and the idle
 *   seek (no item: a range 5000 → 5000) are silent; TOPro's sound loops with its picture while the pointer is in its
 *   rect; LEFTmain's / RIGHT.mov's opening ranges sound at the first opening.
 *
 * Renamed: `LEFT` / `MID` / `TOP` / `RIGHT` / `ITEMS` -> MENU_LEFT / MENU_MID / MENU_TOP / MENU_RIGHT / MENU_ITEMS,
 * `put` (pub(super)) -> menuPut. File-local in menu.cpp: `inside(r, x, y)`.
 */

/** (asset, x, y) of the menu's pictures */
const Tup3<uint32, int32, int32> MENU_LEFT(0xc1af, 0, 0);
const Tup3<uint32, int32, int32> MENU_MID(0xc1b1, 61, 103);
const Tup3<uint32, int32, int32> MENU_TOP(0xc1b5, 57, 0);
const Tup3<uint32, int32, int32> MENU_RIGHT(0xc1b3, 472, 0);
const Tup3<uint32, int32, int32> RETURN_PIC(0x11cbf, 472, 215);
const uint32 MID_SOUND = 0x17070;
const uint32 CLICK_SOUND = 0x107be;
const Arr<int32, 4> TOP_RECT = {57, 0, 409, 60};
/** RIGHT.mov time of the idle labels (H404) */
const uint64 IDLE_MS = 5000;
/** LEFTmain.mov intro length (C290) */
const uint64 LEFT_INTRO_MS = 5400;

/** One of MENU_ITEMS — Rust's tuple (choice, hit rect x1 y1 x2 y2, RIGHT.mov hover start, chosen time). */
struct MenuItem {
	MenuChoice choice;
	Arr<int32, 4> rect;
	uint64 hover;
	uint64 chosen;
	MenuItem() : choice(kMenuNew), hover(0), chosen(0) {}
	MenuItem(MenuChoice c, const Arr<int32, 4> &r, uint64 h, uint64 ch) : choice(c), rect(r), hover(h), chosen(ch) {}
};

/** (choice, hit rect x1 y1 x2 y2, RIGHT.mov hover start, chosen time) */
const Arr<MenuItem, 7> MENU_ITEMS = {
	MenuItem(kMenuNew, Arr<int32, 4>{472, 78, 638, 114}, 6200, 6700),
	MenuItem(kMenuLoad, Arr<int32, 4>{472, 126, 638, 162}, 7000, 7500),
	MenuItem(kMenuSave, Arr<int32, 4>{472, 175, 638, 211}, 7800, 8300),
	MenuItem(kMenuResume, Arr<int32, 4>{472, 225, 638, 261}, 8600, 9100),
	MenuItem(kMenuOptions, Arr<int32, 4>{472, 275, 638, 311}, 9400, 9900),
	MenuItem(kMenuHelp, Arr<int32, 4>{472, 330, 638, 366}, 10200, 10700),
	MenuItem(kMenuQuit, Arr<int32, 4>{472, 385, 638, 421}, 11000, 11500),
};

/** A pointer event held back during the first opening (H2344). Rust `enum MenuInput` (tagged struct). */
struct MenuInput {
	enum Tag {
		/** Move(x, y) */
		kMenuInputMove,
		/** Click(x, y) */
		kMenuInputClick
	} tag;
	int32 x, y;

	MenuInput() : tag(kMenuInputMove), x(0), y(0) {}
	bool operator==(const MenuInput &o) const { return tag == o.tag && x == o.x && y == o.y; }
	bool operator!=(const MenuInput &o) const { return !(*this == o); }
	static MenuInput Move(int32 x_, int32 y_) { MenuInput m; m.tag = kMenuInputMove; m.x = x_; m.y = y_; return m; }
	static MenuInput Click(int32 x_, int32 y_) { MenuInput m; m.tag = kMenuInputClick; m.x = x_; m.y = y_; return m; }
};

/** The menu's display state (its own clock: the game's is stopped while it shows). Default constructor = Rust
 * `Default`. */
struct MenuUi {
	/** menu clock, ms (advances while the menu shows; Rust `clock`: a forbidden symbol in ScummVM) */
	uint64 clockMs;
	/** the menu was open at the last tick */
	bool shown;
	uint64 opened;
	/** this opening plays the opening movies (C290: only the program's first menu, no game running) */
	bool first;
	/** a menu was shown before in this program (C290; kept across a new game / a load) */
	bool seen;
	/** hovered item (index into MENU_ITEMS) and since when */
	Opt<Tup2<uint, uint64> > hover;
	/** TOPro hovered since */
	Opt<uint64> top;
	/** the item clicked last (RIGHT.mov holds its chosen time) and when */
	Opt<Tup2<uint, uint64> > chosen;
	/** one-shot sounds (asset, start clock) */
	Common::Array<Tup2<uint32, uint64> > sounds;
	/** New / Quit chosen: the host's to act on (a new session / the end of the program) */
	Opt<MenuChoice> request;
	/** H2344: pointer input that came during the first opening (the original's blocking waits pump no messages), in
	 * order, consecutive moves merged; handled at the opening's end */
	Common::Array<MenuInput> pending;

	MenuUi() : clockMs(0), shown(false), opened(0), first(false), seen(false) {}

	/** The item at a screen point (Save only while a game runs). */
	static Opt<uint> itemAt(int32 x, int32 y, bool gameRunning);
	/** When RIGHT.mov / MIDloop start (C290): LEFTmain's end at the first opening, else at once. */
	uint64 restStart() const;
	/** H2344: the first opening's two blocking waits run (C290: LEFTmain.mov 0→5400, then RIGHT.mov 0→5000 inside the
	 * menu opening routine FUN_0044e060, no message pump) — the menu takes no pointer input yet. */
	bool opening() const;
	/** LEFTmain.mov time now (its last frame after the opening). */
	uint64 leftTime() const;
	/** RIGHT.mov time now. */
	uint64 rightTime() const;
	/** RIGHT.mov's playing range now (H1770: its sound): (range start, range end, time), ms. None while it stands
	 * still. */
	Opt<Tup3<uint64, uint64, uint64> > rightPlaying() const;
};

/** Rust `menu::put` (pub(super)): copy a `w`×`h` RGB24 picture `px` with its top-left at (x, y), clipped to the
 * screen. */
void menuPut(Bytes &fb, int32 x, int32 y, Slice<byte> px, uint w, uint h);

} // End of namespace XFiles

#endif
