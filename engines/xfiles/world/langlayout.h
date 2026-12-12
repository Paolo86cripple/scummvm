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

#ifndef XFILES_WORLD_LANGLAYOUT_H
#define XFILES_WORLD_LANGLAYOUT_H

#include "xfiles/world/action.h"

namespace XFiles {

/**
 * Port of the types of Shiloh `world/langlayout.rs` — H2401 (port feature): the 2.05 HDB's InterfaceItem layout that
 * differs from the game data's (French pictures over RU data). The `World` method of langlayout.rs is declared in
 * world.h and implemented in langlayout.cpp. File-local in langlayout.cpp: ACTION (0x41), `isRelocate`, `region`.
 */

/** The 2.05 layout of the game's InterfaceItems that differ there. Rust `LangRelocs::default()` = default ctor. */
struct LangRelocs {
	/** per item: the action lists (variable writes and RelocateIFace, in order) of the other HDB's Activation triggers
	 * that hold a RelocateIFace the game's HDB has no action for */
	Common::HashMap<uint32, Common::Array<Common::Array<Action> > > items;
	/** per item: the other HDB's region where it differs from the game's */
	Common::HashMap<uint32, Arr<int16, 4> > regions;

	// ---- world/langlayout.rs -> world/langlayout.cpp ----
	/** `own` = the game data's HDB, `other` = the HDB of the language whose pictures are drawn (the 2.05 HDB) */
	static LangRelocs fromHdbs(const Hdb &own, const Hdb &other);
};

/** The trigger-local context the 2.05 lists run in (no RU trigger has this id) */
const uint32 LOCALS_CTX = 0xfffffff0;

} // End of namespace XFiles

#endif
