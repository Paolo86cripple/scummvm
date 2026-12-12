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

#ifndef XFILES_WORLD_MOVIEHOT_H
#define XFILES_WORLD_MOVIEHOT_H

#include "xfiles/world/types.h"

namespace XFiles {

struct Hotspot; // xfiles/media/hot.h (Shiloh media/hot.rs)

/**
 * Port of the types / free functions of Shiloh `world/moviehot.rs` — H1281 / H1282 / H1520 / H2350: the movie
 * hotspots (the `.HOT` files' shoot targets) and what a shot at them does. The `World` and `Runner` methods of
 * moviehot.rs are declared in world.h / run.h and implemented in moviehot.cpp.
 * File-local in moviehot.cpp: TAG_MASK, GUN_TYPE, STILETTO, FIRST_TRACED_IDS, `manSurvivor` (Rust `Man::survivor`),
 * HIT, `nsa`/`pair`/`goon`/`guard`/`kill`, the Hit constants (SUICIDE, NSA_ONE, ...), Response (+ `gun`, `gunShot`),
 * HOTSPOTS.
 */

/** Owner of a movie-hotspot target (no HDB object): this tag | the hotspot id (ids are < 0x10000) */
const uint32 MOVIE_HOT_TAG = 0xfd1d0000;

/** How a scene goes on after a hit (Rust enum with data). */
struct Then {
	enum Tag {
		kThenStay,
		/** The removed View is entered again */
		kThenReEnter,
		/** An engine Set View (H192): SetView(view) */
		kThenSetView,
		/** An AssetRef posted as a player: Play(asset) */
		kThenPlay
	} tag;
	uint32 view;
	uint32 asset;
	Then() : tag(kThenStay), view(0), asset(0) {}
	bool operator==(const Then &o) const { return tag == o.tag && view == o.view && asset == o.asset; }
	static Then Stay() { return Then(); }
	static Then ReEnter() { Then t; t.tag = kThenReEnter; return t; }
	static Then SetView(uint32 v) { Then t; t.tag = kThenSetView; t.view = v; return t; }
	static Then Play(uint32 a) { Then t; t.tag = kThenPlay; t.asset = a; return t; }
};

/** The two gunmen of a two-man scene. */
enum Man {
	kManOne,
	kManTwo
};

/** A hit in a two-man scene: which man, and what happens once both are down. */
struct TwoMen {
	Man man;
	Opt<byte> doneViewState;
	Then done;
	TwoMen() : man(kManOne) {}
	bool operator==(const TwoMen &o) const { return man == o.man && doneViewState == o.doneViewState && done == o.done; }
};

/** A random layout set read from `XFiles.exe`. */
enum Layouts {
	kLayoutsMelShot,
	kLayoutsSuicideNote
};

/** One hit reaction of a scene. */
struct Hit {
	const char *scene;
	/** Trace entries the reaction holds on ("" = static reading only) */
	const char *evidence;
	Opt<TwoMen> twoMen;
	Opt<byte> viewState;
	bool stopPlayers;
	bool freeze;
	Opt<Layouts> layouts;
	/** Some app objects are removed (not modelled, logged) */
	bool clearsObjects;
	Opt<uint32> kill;
	Then then;
	/** = Rust's `HIT` template (every field empty / false / None, then = Stay) */
	Hit() : scene(""), evidence(""), stopPlayers(false), freeze(false), clearsObjects(false) {}
};

/** One reaction to a shot: the gun fires first (`shot`, not waited for, H821), then the hit. */
struct Reaction {
	bool shot;
	const Hit *hit;
	Reaction() : shot(false), hit(nullptr) {}
	Reaction(bool s, const Hit *h) : shot(s), hit(h) {}
	bool operator==(const Reaction &o) const { return shot == o.shot && hit == o.hit; }
};

/** What a movie-hotspot target does to the cursor when the pointer is over it (H2350) — Rust enum with data. */
struct HoverCursor {
	enum Tag {
		/** This VCCursor: Cursor(cursor) */
		kHoverCursor,
		/** The gunsight flag set, the null cursor (= the Win32 gunsight, C301) */
		kHoverGunsight,
		/** Nothing set: the cursor stays as it was */
		kHoverKeep
	} tag;
	uint32 cursor;
	HoverCursor() : tag(kHoverKeep), cursor(0) {}
	bool operator==(const HoverCursor &o) const { return tag == o.tag && cursor == o.cursor; }
	static HoverCursor Cursor(uint32 c) { HoverCursor h; h.tag = kHoverCursor; h.cursor = c; return h; }
	static HoverCursor Gunsight() { HoverCursor h; h.tag = kHoverGunsight; return h; }
	static HoverCursor Keep() { return HoverCursor(); }
};

/** The reactions, in order, to a click on hotspot `id` with the gun held (`gun`) and / or the stiletto as the current inventory value (`stiletto`). Empty = ... */
Common::Array<Reaction> reactions(uint32 id, bool gun, bool stiletto);
/** Is `owner` a movie-hotspot target? */
bool isMovieHot(uint32 owner);
/** HYPOTHESIS H2350 (static decode of the target's cursor pick, vt 0x6549c0 +0x68; fo-264 / fo-265 / fo-220 hold) — the cursor over the target of hotspot `id` for ... */
HoverCursor hoverCursor(uint32 id, Opt<int32> held);
/** H1281: the target's rect in movie pixels for the difficulty char — 'E' grown by trunc(15 %) of the width / height on each side and clipped to the 600 × 240 ... */
Arr<int16, 4> targetRect(Arr<int16, 4> r, byte difficulty);
/** The front's input for one asset: its movie file's hotspots with the times made relative to the asset's start in the file (`start` ms; a window ending before it ... */
Common::Array<Hotspot> relativeToStart(Slice<Hotspot> hs, uint32 start);

} // End of namespace XFiles

#endif
