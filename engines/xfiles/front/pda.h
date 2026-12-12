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

#ifndef XFILES_FRONT_PDA_H
#define XFILES_FRONT_PDA_H

#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/pda.rs`: display of the screens opened from the inventory: the darkened scene under a
 * full-screen layout (H620) and the PDA note pad's text (H624). Display only — the state is the core's (`world::pda`).
 *
 * Renamed: `dim` -> pdaDim. File-local in pda.cpp: `item_rect(s, item)`.
 */

/**
 * HYPOTHESIS H620 — the scene darkened under a shown layout. Static (the layout show, FUN_0042b250; RE_NOTES H83
 * update): before its items are built, a shown layout dims every runtime object of kinds 4 (the View with its picture /
 * video), 0xc / 0xe / 0xf / 0x12 (icons), 0x1f (InterfaceItems of layouts shown before), 0x22 (the AI icon), 0x10
 * (inventory) and 0x1b (players) with a filter (command type 21) — unless the layout is one of 0xc24a, 0xc275, 0xc277,
 * 0xc279, 0x11ce5, 0xc51c (or in the AddIFLExcept list, not modelled); the layout's hide removes the filters.
 * Explorables and the dialogue box (other kinds) are not dimmed. The as-View close-ups (0xdefa, 0x14968, 0x14992,
 * 0xe4b9, 0x11b38 — the ids the layout show tests first) are exempted here although the static path dims for them:
 * `traces/fo-060.jsonl.shots/k11.png` and fo-063 k00 / k01 show the drawer close-up 0x14968 with the AI icon at full
 * brightness (AG check BH2). The filter's look, measured: each channel v → (15·v + 32) >> 6 (≈ 0.234) —
 * `traces/fo-076.jsonl.shots/k04.png` → `k05.png` (photo layout 0x1095d over View 0x4d5, 63 000 channel samples: 32 →
 * 8, 64 → 15, 128 → 30, 200 → 47, 248 → 58), fo-057 k13 (PDA map 0x84dc over View 0x2bb), fo-077 k28 → k29. An
 * already dimmed AI icon (H621, the same filter) is not darkened twice (fo-057 k13 = fo-064 k12 at the icon).
 */
byte pdaDim(byte v);

/** Darken a whole frame (H620). */
void dimFrame(Bytes &fb);

/** layouts whose show does not dim the scene (H620) */
const Arr<uint32, 6> NO_DIM_LAYOUTS = {0xc24a, 0xc275, 0xc277, 0xc279, 0x11ce5, 0xc51c};
/** the as-View close-up layouts (exempted, see H620) */
const Arr<uint32, 5> AS_VIEW_LAYOUTS = {0xdefa, 0x14968, 0x14992, 0xe4b9, 0x11b38};

/** H620: the index (in show order, `World::layouts`) of the dimming layout, if the rule is on: the most recently shown
 * one, or with H894 the first one — a second dimming layout over it does not darken it (R37: the address picker 0x9dd3
 * over the compose screen 0x9516, `traces/fo-116.jsonl.burst/k15-0.png` = k14-0 outside the picker). */
Opt<uint> dimLayout(const Session &s);

/** H620: compose everything after the movie area with the dimmed objects darkened (replaces the region pictures +
 * uiDraw() of `Session::render`): items of earlier layouts and the icon bars, then the darkening, then the Explorable
 * pictures and the dialogue box (not dimmed), the dimming layout's and later layouts' items, texts, cursor (H799: each
 * layout's texts with its pictures; H500). Returns false (nothing drawn) when no layout dims. */
bool composeDimmed(Session &s, Bytes &fb);

/** H624 display (GUESS for the looks — no screenshot of the note pad): black Courier New 12 (the panel style style 4
 * at size 12), one entry per note, word-wrapped to the panel item's width, a blank half line between notes, from the
 * scroller's first line, clipped to the panel; the day number centred in item 0x1079e. */
const Arr<byte, 3> NOTE_TEXT = {0, 0, 0};

/** The text of a note: a kind-0 string resource (H260) / kind-4 text, or a kind-1 .xtx file (xtxTextLang(), cp1251). */
Opt<Common::String> noteText(Session &s, uint32 a);

/** H624: the panel's laid-out lines (None = a half-line gap between notes). */
Common::Array<Opt<Common::String> > noteLines(Session &s, int32 width);

/** H624: draw the note pad's text. */
void drawNotePad(Session &s, Bytes &fb);

} // End of namespace XFiles

#endif
