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

#ifndef XFILES_MEDIA_HOT_H
#define XFILES_MEDIA_HOT_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `media/hot.rs`. HYPOTHESIS H1280 (static decode — NOT traced): a movie's hotspot file
 * `<movie dir>/<base name>.HOT` (read by FUN_00445e30): the tag `HSPT`, a u32 count, then `count` records of 20 bytes,
 * all little-endian — u32 id, u16 left, top, right, bottom (movie pixels), u32 t0, u32 t1 (ms of movie time; the player
 * arms a callback at each). A movie without the file has no hotspots.
 */

/** One record of a `.HOT` file. */
struct Hotspot {
	/** what a click does (FUN_004b4470's switch, H1282): 221 / 222 / 223 = the Smolnikoff goons */
	uint32 id;
	/** left, top, right, bottom in movie pixels (the View movie is drawn at (20, 90)) */
	int16 rect[4];
	/** active window, ms of movie time */
	uint32 t0;
	uint32 t1;

	Hotspot() : id(0), t0(0), t1(0) { rect[0] = rect[1] = rect[2] = rect[3] = 0; }
	bool operator==(const Hotspot &o) const {
		return id == o.id && rect[0] == o.rect[0] && rect[1] == o.rect[1] && rect[2] == o.rect[2] && rect[3] == o.rect[3] &&
		       t0 == o.t0 && t1 == o.t1;
	}
};

/** Parse a `.HOT` file; false if the tag is not `HSPT` or the file is shorter than its count says. */
bool hotParse(const byte *b, uint len, Common::Array<Hotspot> &out);
/** The `.HOT` file name of a movie file name (`XV/47749.xmv` -> `XV/47749.HOT`). */
Common::String hotName(const Common::String &movie);

} // End of namespace XFiles

#endif
