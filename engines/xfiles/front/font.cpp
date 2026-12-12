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

#include "xfiles/front/font.h"
#include "xfiles/front/front.h"

namespace XFiles {

namespace {

struct FontGlyph {
	uint32 ch;
	byte rows[5];
};

/** Tiny 3×5 bitmap font (digits, letters, a few signs) for overlay labels, drawn at 2× scale. */
const FontGlyph GLYPHS[] = {
	{'0', {7, 5, 5, 5, 7}}, {'1', {2, 6, 2, 2, 7}}, {'2', {7, 1, 7, 4, 7}}, {'3', {7, 1, 3, 1, 7}},
	{'4', {5, 5, 7, 1, 1}}, {'5', {7, 4, 7, 1, 7}}, {'6', {7, 4, 7, 5, 7}}, {'7', {7, 1, 1, 2, 2}},
	{'8', {7, 5, 7, 5, 7}}, {'9', {7, 5, 7, 1, 7}}, {'A', {2, 5, 7, 5, 5}}, {'B', {6, 5, 6, 5, 6}},
	{'C', {3, 4, 4, 4, 3}}, {'D', {6, 5, 5, 5, 6}}, {'E', {7, 4, 6, 4, 7}}, {'F', {7, 4, 6, 4, 4}},
	{'G', {3, 4, 5, 5, 3}}, {'H', {5, 5, 7, 5, 5}}, {'I', {7, 2, 2, 2, 7}}, {'J', {1, 1, 1, 5, 2}},
	{'K', {5, 5, 6, 5, 5}}, {'L', {4, 4, 4, 4, 7}}, {'M', {5, 7, 7, 5, 5}}, {'N', {6, 5, 5, 5, 5}},
	{'O', {2, 5, 5, 5, 2}}, {'P', {6, 5, 6, 4, 4}}, {'Q', {2, 5, 5, 6, 3}}, {'R', {6, 5, 6, 5, 5}},
	{'S', {3, 4, 2, 1, 6}}, {'T', {7, 2, 2, 2, 2}}, {'U', {5, 5, 5, 5, 7}}, {'V', {5, 5, 5, 5, 2}},
	{'W', {5, 5, 7, 7, 5}}, {'X', {5, 5, 2, 5, 5}}, {'Y', {5, 5, 2, 2, 2}}, {'Z', {7, 1, 2, 4, 7}},
	{'-', {0, 0, 7, 0, 0}}, {':', {0, 2, 0, 2, 0}}, {'.', {0, 0, 0, 0, 2}}, {'/', {1, 1, 2, 4, 4}},
	{'>', {4, 2, 1, 2, 4}}, {'<', {1, 2, 4, 2, 1}}, {'#', {5, 7, 5, 7, 5}}, {'(', {1, 2, 2, 2, 1}},
	{')', {4, 2, 2, 2, 4}}, {'=', {0, 7, 0, 7, 0}}, {'+', {0, 2, 7, 2, 0}}, {',', {0, 0, 0, 2, 4}},
};

} // End of anonymous namespace

int32 fontText(Bytes &fb, int32 x, int32 y, const Common::String &s, Arr<byte, 3> c) {
	const Common::U32String u = s.decode(Common::kUtf8);
	for (uint k = 0; k < u.size(); k++) {
		uint32 ch = u[k];
		// to_ascii_uppercase
		if (ch >= 'a' && ch <= 'z')
			ch -= 32;
		for (uint g = 0; g < ARRAYSIZE(GLYPHS); g++) {
			if (GLYPHS[g].ch != ch)
				continue;
			for (int32 row = 0; row < 5; row++) {
				const byte bits = GLYPHS[g].rows[row];
				for (int32 col = 0; col < 3; col++) {
					if (bits & (4 >> col)) {
						const int32 px = x + col * 2, py = y + row * 2;
						fill(fb, px, py, px + 2, py + 2, c);
					}
				}
			}
			break;
		}
		x += 8;
	}
	return x;
}

} // End of namespace XFiles
