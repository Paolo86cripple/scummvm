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
 */

#include "texmurphy/block_video.h"

#include "common/endian.h"
#include "common/util.h"

#include "graphics/surface.h"

namespace TexMurphy {

bool decodeBlockFrame(Graphics::Surface &surface, const byte *data, uint32 size) {
	const byte *end = data + size;

	// Each row of 4x4 blocks has a flag byte that names the passes over it.
	// A pass is a list of skips and runs that start with a run, or with a skip
	// when the list's length is stored negative.
	for (int y = 0; y + 4 <= surface.h && data < end; y += 4) {
		const byte passes = *data++;
		if (passes > 15)
			return true;
		for (uint pass = 1; pass <= 8; pass <<= 1) {
			if (!(passes & pass))
				continue;
			if (end - data < 2)
				return false;
			int count = (int16)READ_LE_UINT16(data);
			data += 2;
			int x = 0;
			bool skip = count < 0;
			count = ABS(count);
			if (!count || count > surface.w / 4 + 1)
				return false;
			for (; count > 0; count--, skip = !skip) {
				if (data >= end)
					return false;
				const int blocks = *data++;
				if (skip) {
					x += blocks * 4;
					continue;
				}
				const int blockBytes = pass == 1 ? 1 : pass == 2 ? 4 : pass == 4 ? 16 : 3;
				if (blocks * 4 > surface.w - x || end - data < blocks * blockBytes)
					return false;
				for (int b = 0; b < blocks; b++, x += 4, data += blockBytes) {
					byte color0 = 0, color1 = 0;
					uint16 mask = 0;
					if (pass == 1) {
						color0 = data[0];
					} else if (pass == 2) {
						color0 = data[0];
						color1 = data[1];
						mask = READ_LE_UINT16(data + 2);
					} else if (pass == 8) {
						color0 = data[0] & 15;
						color1 = data[0] >> 4;
						mask = READ_LE_UINT16(data + 1);
					}
					for (int row = 0; row < 4; row++) {
						byte *dst = (byte *)surface.getBasePtr(x, y + row);
						if (pass == 4) {
							memcpy(dst, data + row * 4, 4);
							continue;
						}
						// The low nibble is the top row, its low bit the left pixel.
						for (int col = 0; col < 4; col++)
							dst[col] = (mask >> (row * 4 + col)) & 1 ? color1 : color0;
					}
				}
			}
		}
	}
	return true;
}

} // End of namespace TexMurphy
