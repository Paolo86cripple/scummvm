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

#ifndef XFILES_WORLD_ICONS_H
#define XFILES_WORLD_ICONS_H

#include "xfiles/world/types.h"

namespace XFiles {

class World;

/**
 * Port of the types / free functions of Shiloh `world/icons.rs` (H130, H150, H203–H206, H360, H450): the icon bars
 * of the display manager and the icon objects. The `World` methods of icons.rs are declared in world.h and
 * implemented in icons.cpp. File-local in icons.cpp: `Refusal`, `REFUSALS`, `IDEA_ICON`, `IDEA_MAP`, `IDEA_MAP_LIST`.
 */

/** H130 (9): the View band's top / bottom */
const int32 BAND_TOP = 90;
const int32 BAND_BOTTOM = 330;

/**
 * One bar of the display manager (H150): start (normal, alternative mode), fixed (else bottom-aligned), direction
 * (0 down, 1 up, 2 right, 3 left), spacing.
 */
struct BarCfg {
	Arr<Tup2<int32, int32>, 2> start;
	bool fixed;
	byte dir;
	int32 spacing;
};

const BarCfg BARS[7] = {
	{{{20, 80}, {20, 74}}, false, 2, 5},     // 0 IdeaIcon (mode: rollover text)
	{{{520, 340}, {520, 351}}, true, 3, 20}, // 1 ActionIcon
	{{{10, 420}, {10, 425}}, true, 2, 5},    // 2 Inventory
	{{{180, 340}, {180, 351}}, true, 2, 20}, // 3 EmotionIcon
	{{{20, 390}, {20, 390}}, false, 2, 5},   // 4 EvidenceIcon, not kit
	{{{10, 418}, {10, 422}}, false, 1, 5},   // 5 EvidenceIcon, kit
	{{{530, 48}, {530, 48}}, true, 2, 5},    // 6 kind 0x22 (0xdb79)
};

/** H450: a group of Locations and the game-over video a gun shot into their Views plays. */
struct GunScene {
	Slice<uint32> locations;
	uint32 video;
	/** only at the story points `gunViewVideo` names (the warehouse) */
	bool storyGated;
};

// Field Office, Comity Inn, Wong's Boat, Coroner's Office, Crime Lab, Hospital: Willmore shot
static const uint32 GUN_SCENE_LOCATIONS_0[] = {0x12f, 0x197b, 0x11b7, 0x2973, 0x2a21, 0x5cff};
// Willmore's apartment: the arrest
static const uint32 GUN_SCENE_LOCATIONS_1[] = {0xef1};
// Warehouse interior, link 1, link 2, exterior
static const uint32 GUN_SCENE_LOCATIONS_2[] = {0x6b1, 0xa0c, 0xaaf, 0xbf3};

/** H450: the gun-shot scenes. */
const GunScene GUN_SCENES[3] = {
	{Slice<uint32>(GUN_SCENE_LOCATIONS_0), 0x4cc6, false},
	{Slice<uint32>(GUN_SCENE_LOCATIONS_1), 0x4cc8, false},
	{Slice<uint32>(GUN_SCENE_LOCATIONS_2), 0xa83e, true},
};

/** The game's own EvidenceIcon (H71), kind 0x22 (bar 6) */
const uint32 GAME_ICON = 0xdb79;
/** Pref_bClosedCaptioning (RegPreferences arg 4) and Pref_bRolloverText (arg 5) */
const uint32 VAR_CLOSED_CAPTIONING = 0xa0d;
const uint32 VAR_ROLLOVER_TEXT = 0x3d6;
/** VCIdeaIcon class id (0x4a), VCIdeaMap (0x4c), VCIdeaMapList (0x4d) */
const uint32 IDEA_ICON_CLASS = 0x4a;
const uint32 IDEA_MAP_CLASS = 0x4c;
const uint32 IDEA_MAP_LIST_CLASS = 0x4d;

/** Bar of an icon owner (by its HDB class), None for non-icons. */
Opt<uint> barOf(const World &w, uint32 owner);
/** Hit band of a bar: true = bottom (y ≥ 330), false = top (y < 90). */
bool barBottom(uint bar);

/** Placement state of the bars (count, cursor) and the rect each placed icon got. */
class Bars {
public:
	// --- private in Rust ---
	Arr<uint32, 7> count;
	Arr<Opt<Tup2<int32, int32> >, 7> cur;
	// --- public in Rust ---
	/** owner -> (bar, rect) */
	Common::HashMap<uint32, Tup2<uint, Arr<int16, 4> > > rects;
	/** icons placed and not removed, placement order per bar (= the app kind list order, H131) */
	Common::Array<uint32> placed;

	// ---- world/icons.rs -> world/icons.cpp ----
	/** The display manager with state 1: place `owner` (size w×h) in `bar`. */
	void place(uint bar, uint32 owner, Tup2<int32, int32> wh, bool alt);
	/** The display manager with state 0: the count drops; at 0 the cursor goes back to the start. The rect is kept (the hit test needs the object to be ... */
	void remove(uint32 owner);
};

/**
 * The world tracks: built objects (`iconObjs`, list order; EmotionIcons keep their own `icons` list, H60), the ids in
 * state 1 (`iconState1`) and the EvidenceIcon display flag (`evIconsShown`); `Out::IconState` tells the runner.
 */
struct IconObj {
	uint32 cls, id;
	/** EvidenceIcon kind (set when the object is built): true = kit icon (bar 5) */
	bool kit;
	IconObj() : cls(0), id(0), kit(false) {}
	IconObj(uint32 c, uint32 i, bool k) : cls(c), id(i), kit(k) {}
	bool operator==(const IconObj &o) const { return cls == o.cls && id == o.id && kit == o.kit; }
};

} // End of namespace XFiles

#endif
