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

#include "xfiles/media/rpza2.h"

namespace XFiles {

namespace {
/** Big-endian byte cursor over one frame; reads past the end fail. */
struct Cursor {
	const byte *data;
	uint len;
	uint at;
	bool byte_(byte &v) {
		if (at >= len)
			return false;
		v = data[at];
		at++;
		return true;
	}
	bool word(uint16 &v) {
		byte hi, lo;
		if (!byte_(hi) || !byte_(lo))
			return false;
		v = (uint16)((hi << 8) | lo);
		return true;
	}
	bool peek(byte &v) const {
		if (at >= len)
			return false;
		v = data[at];
		return true;
	}
	bool more() const { return at < len; }
};
}

/** Mix two 5-bit-per-channel colours channel by channel: `(wa*a + wb*b) / 32`. */
static uint16 mix(uint16 a, uint16 b, uint16 wa, uint16 wb) {
	uint16 out = 0;
	static const uint16 shifts[3] = {0, 5, 10};
	for (uint k = 0; k < 3; k++) {
		uint16 shift = shifts[k];
		uint16 ca = (a >> shift) & 31;
		uint16 cb = (b >> shift) & 31;
		out |= (uint16)((uint16)(wa * ca + wb * cb) >> 5) << shift;
	}
	return out;
}

/** The 4-entry palette of a colour-pair block, indexed by the 2-bit pixel codes. */
static void quad(uint16 a, uint16 b, uint16 *pal) {
	pal[0] = b;
	pal[1] = mix(a, b, 11, 21);
	pal[2] = mix(a, b, 21, 11);
	pal[3] = a;
}

Rpza::Rpza(uint w, uint h) : width(w), height(h) {
	_cols = (w + 3) / 4;
	_rows = (h + 3) / 4;
	_canvas.resize(_cols * 4 * _rows * 4);
	for (uint i = 0; i < _canvas.size(); i++)
		_canvas[i] = 0;
	rgb.resize(w * h * 3);
	for (uint i = 0; i < rgb.size(); i++)
		rgb[i] = 0;
}

Common::Array<uint16> Rpza::rgb555() const {
	const uint stride = _cols * 4;
	Common::Array<uint16> out;
	out.reserve(width * height);
	for (uint y = 0; y < height; y++)
		for (uint x = 0; x < width; x++)
			out.push_back(_canvas[y * stride + x]);
	return out;
}

void Rpza::put(uint blk, uint i, uint16 c) {
	const uint stride = _cols * 4;
	const uint bx = blk % _cols, by = blk / _cols;
	const uint x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
	_canvas[y * stride + x] = c & 0x7fff;
}

void Rpza::paintIndexed(uint blk, const uint16 *pal, const byte *rows) {
	for (uint r = 0; r < 4; r++) {
		const byte bits = rows[r];
		for (uint col = 0; col < 4; col++) {
			const byte code = (bits >> (6 - 2 * col)) & 3;
			put(blk, r * 4 + col, pal[code]);
		}
	}
}

bool Rpza::decode(const byte *b, uint len, Common::String *err) {
	if (len < 4) {
		if (err)
			*err = Common::String::format("rpza: frame of %u bytes", len);
		return false;
	}
	const uint declared = ((uint)b[1] << 16) | ((uint)b[2] << 8) | b[3];
	const uint end = MIN(declared, len);
	Cursor cur = {b, MAX<uint>(end, 4), 4};
	const uint total = _cols * _rows;
	uint blk = 0;
#define RPZA_FAIL(msg) do { if (err) *err = msg; return false; } while (0)
	while (blk < total && cur.more()) {
		byte op;
		cur.byte_(op);
		if ((op & 0x80) == 0) {
			// a colour word starts here (op is its high byte)
			byte lo;
			if (!cur.byte_(lo))
				RPZA_FAIL("rpza: truncated colour");
			const uint16 a = (uint16)((op << 8) | lo);
			byte pk;
			if (!cur.peek(pk))
				RPZA_FAIL("rpza: truncated block");
			if (pk & 0x80) {
				uint16 bcol;
				if (!cur.word(bcol))
					RPZA_FAIL("rpza: truncated colour");
				uint16 pal[4];
				quad(a, bcol, pal);
				byte rows[4];
				for (uint k = 0; k < 4; k++)
					if (!cur.byte_(rows[k]))
						RPZA_FAIL("rpza: truncated index map");
				paintIndexed(blk, pal, rows);
			} else {
				put(blk, 0, a);
				for (uint i = 1; i < 16; i++) {
					uint16 c;
					if (!cur.word(c))
						RPZA_FAIL("rpza: truncated 16-colour block");
					put(blk, i, c);
				}
			}
			blk += 1;
			continue;
		}
		const uint n = (op & 0x1f) + 1;
		switch (op >> 5) {
		case 4: // 0b100
			blk += n;
			break;
		case 5: { // 0b101
			uint16 c;
			if (!cur.word(c))
				RPZA_FAIL("rpza: truncated fill");
			for (uint k = 0; k < n; k++) {
				if (blk >= total)
					break;
				for (uint i = 0; i < 16; i++)
					put(blk, i, c);
				blk += 1;
			}
			break;
		}
		case 6: { // 0b110
			uint16 a, bcol;
			if (!cur.word(a))
				RPZA_FAIL("rpza: truncated colour");
			if (!cur.word(bcol))
				RPZA_FAIL("rpza: truncated colour");
			uint16 pal[4];
			quad(a, bcol, pal);
			for (uint k = 0; k < n; k++) {
				if (blk >= total)
					break;
				byte rows[4];
				for (uint j = 0; j < 4; j++)
					if (!cur.byte_(rows[j]))
						RPZA_FAIL("rpza: truncated index map");
				paintIndexed(blk, pal, rows);
				blk += 1;
			}
			break;
		}
		default:
			RPZA_FAIL(Common::String::format("rpza: unknown opcode %#04x", op));
		}
	}
#undef RPZA_FAIL
	toRgb();
	return true;
}

static byte expand(uint16 c0) {
	const byte c = (byte)(c0 & 31);
	return (byte)((c << 3) | (c >> 2));
}

void Rpza::toRgb() {
	const uint stride = _cols * 4;
	for (uint y = 0; y < height; y++)
		for (uint x = 0; x < width; x++) {
			const uint16 p = _canvas[y * stride + x];
			const uint o = (y * width + x) * 3;
			rgb[o] = expand(p >> 10);
			rgb[o + 1] = expand(p >> 5);
			rgb[o + 2] = expand(p);
		}
}

} // End of namespace XFiles
