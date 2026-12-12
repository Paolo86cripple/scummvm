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

#ifndef XFILES_MEDIA_ASSET_H
#define XFILES_MEDIA_ASSET_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `media/asset.rs`: VCAssetRef `asset` blob (HDB field f28) -> file references.
 *
 * Layout determined from the original's asset-entry chooser (FUN_00450220, static) and its token readers:
 * - `pstr`: `[u8 n][n bytes]`;
 * - `num`: a `pstr` holding a decimal number;
 * - `lstr`: `[pstr = decimal length L][L bytes]`;
 * - body: `lstr path`; if `f40 & 7 == 3`: `num, num`; `lstr`; then while bytes remain:
 *   `num variant, lstr file, num start, num end`.
 *
 * The chooser returns the entry whose variant == the requested one (`-1` = the first entry); the clip lookup asks
 * for `-1` when the install mode (NAV1.NMV present -> 2) is 2 and the asset is not of the two special kinds (not
 * decoded). Path separators inside names are 0x7f.
 */
struct AssetEntry {
	uint32 variant;
	/** file name relative to the install dir, 0x7f replaced by '/' */
	Common::String file;
	/** start / end (milliseconds of movie time — HYPOTHESIS: fits every FO asset seen: navm.nmv still frames
	 * at whole seconds (R17/H17), XN loop 7000..7090 inside a 7.3 s movie) */
	uint32 start;
	uint32 end;
	AssetEntry() : variant(0), start(0), end(0) {}
	bool operator==(const AssetEntry &o) const {
		return variant == o.variant && file == o.file && start == o.start && end == o.end;
	}
};

struct AssetBlob {
	/** authoring path (e.g. `Navs/Field OfficeR/02/014-Fo-2n_door_closed.mov`) */
	Common::String path;
	/** the two numbers present when `f40 & 7 == 3` */
	Opt<Common::Pair<uint32, uint32> > range;
	Common::Array<AssetEntry> entries;

	/** None (false) when the blob is malformed before the entries. */
	static bool parse(const byte *blob, uint len, uint32 f40, AssetBlob &out);
};

} // End of namespace XFiles

#endif
