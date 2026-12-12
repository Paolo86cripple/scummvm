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

#include "common/endian.h"
#include "xfiles/media/hot.h"

namespace XFiles {

bool hotParse(const byte *b, uint len, Common::Array<Hotspot> &out) {
	out.clear();
	if (len < 4 || memcmp(b, "HSPT", 4) != 0)
		return false;
	// the original reads only the count's first byte; the other three are 0 in every file of the game
	if (len < 5)
		return false;
	const uint n = b[4];
	for (uint i = 0; i < n; i++) {
		const uint o = 8 + 20 * i;
		if (o + 20 > len) {
			out.clear();
			return false;
		}
		Hotspot h;
		h.id = READ_LE_UINT32(b + o);
		h.rect[0] = (int16)READ_LE_UINT16(b + o + 4);
		h.rect[1] = (int16)READ_LE_UINT16(b + o + 6);
		h.rect[2] = (int16)READ_LE_UINT16(b + o + 8);
		h.rect[3] = (int16)READ_LE_UINT16(b + o + 10);
		h.t0 = READ_LE_UINT32(b + o + 12);
		h.t1 = READ_LE_UINT32(b + o + 16);
		out.push_back(h);
	}
	return true;
}

Common::String hotName(const Common::String &movie) {
	const char *dot = strrchr(movie.c_str(), '.');
	if (dot)
		return Common::String(movie.c_str(), dot) + ".HOT";
	return movie + ".HOT";
}

} // End of namespace XFiles
