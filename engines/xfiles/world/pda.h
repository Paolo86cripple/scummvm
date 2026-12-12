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

#ifndef XFILES_WORLD_PDA_H
#define XFILES_WORLD_PDA_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `world/pda.rs` — HYPOTHESIS H624 (static, NOT traced): the PDA note pad (layout 0x8035).
 * The notes are AssetRefs in the game state's VCPDANotes list (EnablePDANote, H178: `Procs::notes`; H1602: ordered
 * insert by objId), grouped by day (`exetables`: note_days, note_keys, note_day3_extra). Procedures NotePadInit,
 * NoteFlipDay, EnableAllNotes, MainScroll. The `World` methods of pda.rs are declared in world.h and implemented in
 * pda.cpp. File-local in pda.cpp: NOTE_ADDR_LINK (0xf7bf).
 */

/** the note pad's text panel (213,90)–(411,344) */
const uint32 NOTE_PANEL = 0xc8f4;
/** the day number's item (365,365)–(380,380) */
const uint32 NOTE_DAY_TEXT = 0x1079e;

/** Native state of the note pad. */
struct NotePad {
	/** the day shown (0-based) */
	uint day;
	/** days with notes (>= 1 after NotePadInit) */
	uint days;
	/** the main scroller's first line shown (MainScroll) */
	uint scroll;
	/** NotePadInit ran and ScrollTextKill did not */
	bool open;
	NotePad() : day(0), days(0), scroll(0), open(false) {}
	bool operator==(const NotePad &o) const { return day == o.day && days == o.days && scroll == o.scroll && open == o.open; }
};

} // End of namespace XFiles

#endif
