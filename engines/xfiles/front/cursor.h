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

#ifndef XFILES_FRONT_CURSOR_H
#define XFILES_FRONT_CURSOR_H

#include "xfiles/media/pict.h"
#include "xfiles/pe.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/cursor.rs`: the game's cursor drawn into the frame (H307, H330–H333). Display only: which
 * object is under the pointer is the core's (`Runner::hit`).
 *
 * HYPOTHESIS H331 (static) — **the cursor over nothing is the Win32 crosshair of XFiles.exe**. The original's cursor
 * message handler (FUN_004468d0) asks the object hit at the pointer (the H130 chain) for its cursor; with **no hit**
 * the *null cursor* (an ownerless cursor object built after the 12 of the cursor table) is activated. A VCCursor is
 * drawn by the engine into the app's sprite layer with the system cursor hidden; the null cursor clears that layer and
 * sets the Win32 cursor: resource **0x81** by default, resource **0x84** while the app's gunsight flag is set.
 * XFiles.exe group 0x81 = a 32×32 monochrome crosshair, hot spot (7,7): a 7×7 cross (white 1-px bars, black outline,
 * black centre pixel); group 0x84 = a gunsight ring, hot (16,15). A player's recollection of the original's default
 * cursor is "a simple crosshair" — consistent. Icons name their cursor by record field f34, which is 0 in every icon
 * record (classes 0x47..0x4b) → the null cursor too. The dialogue box rows / body (kind 0) have no VCCursor →
 * crosshair (their cursor pick is not decoded).
 *
 * HYPOTHESIS H332 (static) — **the selected inventory item's cursor shows only over an object that reacts to it**. An
 * Explorable's cursor pick (FUN_0046e050): if the held value has a Mouse Click reaction (H155's test) → the selected
 * item's f38 VCCursor — or, for held type 9 (the gun), the gunsight flag set and the null cursor (= the 0x84
 * gunsight); else the Explorable's own region kind. A CharView's pick is the same shape. C302 (`traces/fo-253.jsonl`):
 * over an Explorable the port tests the reaction (`World::reactsToHeld`, Mouse Click) — no reaction → the Explorable's
 * own cursor; over a CharView (its refusal-class tests not modelled) the item's cursor while an item is selected; over
 * nothing → the crosshair (not the item).
 *
 * C301 (`traces/fo-253.jsonl`) — **the gunsight**: with the gun held (value 9) the held gun's cursor pick and a
 * movie-hotspot target's set the gunsight flag, so over the View band (the held gun hit, H450), a goon's target, a
 * playing video there and a reacting Explorable / CharView the null cursor is resource 0x84.
 *
 * C312 (`traces/fo-268.jsonl` .. `traces/fo-271.jsonl`, the pick decoded in H2393) — **a CharView's cursor, nothing
 * selected**: the crosshair while that CharView's dialogue box exists; the lips (the region cursor) of the CharView its
 * Mouse Click's CharTeleport leads to when that one has an enabled Conversation / IdeaIcon; else its own lips when it
 * has one itself; else the pick sets no cursor and the one shown stays (the crosshair, or the hand of a hotspot just
 * left) — no lips over a character a click would not talk to.
 *
 * HYPOTHESIS H2350 (static decode of the target's cursor pick; fo-264 / fo-265 / fo-220 hold) — **a movie-hotspot
 * target picks the cursor by its hotspot id**: the fist 0x4454 over 441 / 451 / 463 (the 'trap Mulder' red button is
 * 451), with the stiletto held 0x7cbb over 433 / 461 / 470 and the animated stiletto 0xe2ef over 462 (Cook at the
 * blast door); else the gunsight with the gun, else the cursor is left as it was (`hoverCursor`, world/moviehot.h).
 *
 * HYPOTHESIS H330 (static) — **animated cursors**: a VCCursor whose f38 picture is an XG/n.pff range `0..k` (kind 2,
 * the original's cursor builder FUN_00448230) gets one display frame per PFF entry with that entry's duration from the
 * PFF header (ms, rescaled to 1000 per second), and loops forever (loop count −1); each activation rebuilds the frames,
 * so the animation restarts at frame 0 when the cursor becomes current. Animated: 0x1bfc eye (XG/07093.pff: 2000, 120,
 * 1000, 1000 ms — open, blink, open, look aside; region kind of 411 hotspots / items / Explorables), 0x4454 fist
 * (XG/17477.pff, 5 × 100 ms; 181 regions), 0x63c5 blue X (XG/25538.pff, 11 × 100 + 1000; the cursor table only — no
 * region names it), 0xe2ef stiletto (XG/58092.pff, 4 × 100). Every other cursor (hands, lips, inventory items,
 * gunsights) is a single x.pff still.
 *
 * Renamed: enum `Shape` -> CursorShape, `Frame` -> CursorFrame, `shape` -> cursorShape, `frames` -> cursorFrames,
 * `draw` -> cursorDraw. File-local in cursor.cpp: `win_cursor(s, group)` (H331: a Win32 cursor resource of XFiles.exe,
 * 32×32 entry, cached in CursorState::win), `builtin_crosshair()` (port feature: the crosshair drawn when XFiles.exe is
 * not beside the data), `draw_win(fb, x, y, c)` (a monochrome Win32 cursor: AND 1 / XOR 0 transparent, AND 1 / XOR 1
 * inverts, AND 0 → black (XOR 0) / white (1)).
 */

/** H331: XFiles.exe cursor groups — the default and the one while the gunsight flag is set */
const uint32 WIN_CROSSHAIR = 0x81;
const uint32 WIN_GUNSIGHT = 0x84;

/** What the pointer shows. Rust `cursor::Shape` (tagged struct). */
struct CursorShape {
	enum Tag {
		/** a VCCursor (engine-drawn, H307): Game(id) */
		kShapeGame,
		/** the null cursor: a Win32 cursor resource of XFiles.exe (H331): Win(group) */
		kShapeWin
	} tag;
	/** Game: the VCCursor id; Win: the cursor group */
	uint32 id;

	CursorShape() : tag(kShapeGame), id(0) {}
	bool operator==(const CursorShape &o) const { return tag == o.tag && id == o.id; }
	bool operator!=(const CursorShape &o) const { return !(*this == o); }
	static CursorShape Game(uint32 id_) { CursorShape s; s.tag = kShapeGame; s.id = id_; return s; }
	static CursorShape Win(uint32 group) { CursorShape s; s.tag = kShapeWin; s.id = group; return s; }
};

/** One frame of a cursor's picture and how long it stays (ms). Rust `cursor::Frame`. */
struct CursorFrame {
	Picture pic;
	uint32 ms;
	CursorFrame() : ms(0) {}
};

/** The cursor shown and its frames. Default constructor = Rust `Default`. */
struct CursorState {
	/** the shape shown and since when (`Session::now`): an activation restarts the animation (H330) */
	Opt<Tup2<CursorShape, uint64> > current;
	/** pub(crate): VCCursor id -> its frames (cursorFrames()) */
	Common::HashMap<uint32, Common::Array<CursorFrame> > frames;
	// --- private in Rust ---
	/** cursor group -> the exe's cursor (None: not in the exe / no exe) */
	Common::HashMap<uint32, Opt<WinCursor> > win;
};

/** H307 / H331 / H332 / C301 / C312 / H2350: the shape for the pointer now (None: no pointer). */
Opt<CursorShape> cursorShape(const Session &s);

/** H330: the frames of a VCCursor's picture (its f38 list's first AssetRef): one per PFF entry `start..=end` with the
 * header's durations; a still is one frame. Cached in `s.cursor.frames`. */
Common::Array<CursorFrame> cursorFrames(Session &s, uint32 id);

/** H330: the frame index shown `t` ms after the activation — the frames in order, each for its duration, looped
 * forever (a frame of duration 0 is skipped; all 0 → frame 0). */
uint frameAt(Slice<uint32> durations, uint64 t);

/** Draw the cursor for the pointer (H307 / H330 / H331); the animation clock is `Session::now`. */
void cursorDraw(Session &s, Bytes &fb);

} // End of namespace XFiles

#endif
