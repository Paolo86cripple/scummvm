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

#ifndef XFILES_PE_H
#define XFILES_PE_H

#include "xfiles/io.h"
#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `pe.rs`: Win32 PE resources: string tables (RT_STRING = 6) and monochrome cursors
 * (RT_GROUP_CURSOR = 12 / RT_CURSOR = 1).
 *
 * HYPOTHESIS H260 (static): an AssetRef of kind 0 (f40 & 7 == 0) is a string resource: the asset loader
 * (FUN_004553f0) reads the blob's two Pascal strings (resource type "6" = RT_STRING, id) and loads the string with
 * LoadStringA from the resource module the game opened at startup, the one it checks to be "XfilesT.dll".
 * E.g. AssetRef 0xe231 = blob "6" / "937" = XfilesT.dll string 937 (PswdConnect's user name).
 */

/** Every RT_STRING entry of a PE image: id -> text (UTF-16 decoded to UTF-8; the first language found per block). */
bool peStringTable(const byte *d, uint32 len, Common::HashMap<uint32, Common::String> &out);

/** A monochrome Win32 cursor (RT_CURSOR): per pixel the AND mask and the XOR bit, row-major top-down. */
struct WinCursor {
	uint width, height;
	int32 hotX, hotY;
	Common::Array<bool> and_;
	Common::Array<bool> xor_;
	WinCursor() : width(0), height(0), hotX(0), hotY(0) {}
	bool operator==(const WinCursor &o) const {
		return width == o.width && height == o.height && hotX == o.hotX && hotY == o.hotY && and_ == o.and_ &&
		       xor_ == o.xor_;
	}
};

/**
 * The cursor of group `groupId` (RT_GROUP_CURSOR = 12) in a PE image: the group's entry of width `want` (else the
 * first), its RT_CURSOR (1) data = u16 hotspot x, y + a 1-bit DIB (height = 2 x the cursor's: XOR rows then AND rows,
 * bottom-up). False = none.
 */
bool peCursor(const byte *d, uint32 len, uint32 groupId, uint want, WinCursor &out);

/** The string table of `XfilesT.dll` in `dir` (file name matched case-insensitively); empty if absent. */
Common::HashMap<uint32, Common::String> textDllStrings(const Common::Path &dir);

} // End of namespace XFiles

#endif
