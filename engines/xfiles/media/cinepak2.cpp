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

#include "xfiles/media/cinepak2.h"

namespace XFiles {

/** Big-endian reads that return 0 past the end of the buffer. */
static uint32 get(const byte *b, uint len, uint at, uint n) {
	uint32 v = 0;
	for (uint k = 0; k < n; k++)
		v = (v << 8) | (at + k < len ? b[at + k] : 0);
	return v;
}

namespace {
/** MSB-first reader of 32-bit flag words embedded in a byte stream. */
struct Flags {
	uint32 word;
	uint32 left;
	Flags() : word(0), left(0) {}
	/** Next flag bit, refilling from `data[*pos..]` when the current word is used up. -1 = None. */
	int bit(const byte *data, uint len, uint &pos) {
		if (left == 0) {
			if (pos + 4 > len)
				return -1;
			word = get(data, len, pos, 4);
			pos += 4;
			left = 32;
		}
		left -= 1;
		return (int)((word >> left) & 1);
	}
};
}

static byte clamp(int32 v) {
	return (byte)CLIP<int32>(v, 0, 255);
}

/** Cinepak colour: R = Y + 2V, G = Y − U/2 − V, B = Y + 2U (U, V signed). */
static void toRgb(byte y8, int8 u8, int8 v8, byte *out) {
	int32 y = y8, u = u8, v = v8;
	out[0] = clamp(y + 2 * v);
	out[1] = clamp(y - u / 2 - v);
	out[2] = clamp(y + 2 * u);
}

Cinepak::Cinepak(uint w, uint h) : width(w), height(h) {
	rgb.resize(w * h * 3);
	for (uint i = 0; i < rgb.size(); i++)
		rgb[i] = 0;
}

void Cinepak::plot(uint x, uint y, const byte *c) {
	if (x < width && y < height) {
		uint o = (y * width + x) * 3;
		rgb[o] = c[0];
		rgb[o + 1] = c[1];
		rgb[o + 2] = c[2];
	}
}

void Cinepak::blockV1(uint x, uint y, const Vector &e) {
	for (uint dy = 0; dy < 4; dy++)
		for (uint dx = 0; dx < 4; dx++) {
			byte l = e.luma[(dy / 2) * 2 + dx / 2];
			byte c[3];
			toRgb(l, e.cb, e.cr, c);
			plot(x + dx, y + dy, c);
		}
}

void Cinepak::blockV4(uint x, uint y, const Vector *q) {
	for (uint k = 0; k < 4; k++) {
		const Vector &e = q[k];
		uint qx = x + (k & 1) * 2, qy = y + (k >> 1) * 2;
		for (uint p = 0; p < 4; p++) {
			byte c[3];
			toRgb(e.luma[p], e.cb, e.cr, c);
			plot(qx + (p & 1), qy + (p >> 1), c);
		}
	}
}

bool Cinepak::decode(const byte *f, uint len, Common::String *err) {
	if (len < 10) {
		if (err)
			*err = Common::String::format("cvid: frame of %u bytes", len);
		return false;
	}
	const byte flags = f[0];
	const uint declared = get(f, len, 1, 3);
	const uint flen = CLIP<uint>(declared, 10, len);
	const uint nstrips = get(f, flen, 8, 2);
	uint pos = 10;
	uint prevBottom = 0;
	for (uint s = 0; s < nstrips; s++) {
		if (pos + 12 > flen)
			break;
		const uint size = get(f, flen, pos + 2, 2);
		uint top = get(f, flen, pos + 4, 2);
		const uint left = get(f, flen, pos + 6, 2);
		uint bottom = get(f, flen, pos + 8, 2);
		const uint right = get(f, flen, pos + 10, 2);
		if (top == 0 && s > 0) {
			// relative form: the stored bottom is the strip height
			top = prevBottom;
			bottom += top;
		}
		prevBottom = bottom;
		const uint end = MIN<uint>(pos + MAX<uint>(size, 12), flen);
		if (_strips.size() <= s)
			_strips.push_back(Books());
		if (s > 0 && (flags & 1) == 0)
			_strips[s] = _strips[s - 1];
		strip(s, f + pos + 12, end - (pos + 12), left, top, right, bottom);
		pos = end;
	}
	return true;
}

void Cinepak::strip(uint s, const byte *data, uint len, uint left, uint top, uint right, uint bottom) {
	while (len >= 4) {
		const uint32 id = get(data, len, 0, 2);
		const uint size = CLIP<uint>(get(data, len, 2, 2), 4, len);
		const byte *body = data + 4;
		const uint blen = size - 4;
		switch (id >> 8) {
		case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27:
			codebook(s, (byte)(id >> 8) & 7, body, blen);
			break;
		case 0x30:
			vectors(s, body, blen, left, top, right, bottom, false, true);
			break;
		case 0x31:
			vectors(s, body, blen, left, top, right, bottom, true, true);
			break;
		case 0x32:
			vectors(s, body, blen, left, top, right, bottom, false, false);
			break;
		default:
			break;
		}
		data += size;
		len -= size;
	}
}

void Cinepak::codebook(uint s, byte kind, const byte *body, uint len) {
	const uint entryLen = (kind & 4) ? 4 : 6;
	const bool selective = (kind & 1) != 0;
	Books &books = _strips[s];
	Vector *book = (kind & 2) ? books.v1 : books.v4;
	uint pos = 0;
	Flags flags;
	for (uint i = 0; i < 256; i++) {
		if (selective) {
			int b = flags.bit(body, len, pos);
			if (b < 0)
				break;
			if (b == 0)
				continue;
		}
		if (pos + entryLen > len)
			break;
		const byte *e = body + pos;
		Vector v;
		v.luma[0] = e[0];
		v.luma[1] = e[1];
		v.luma[2] = e[2];
		v.luma[3] = e[3];
		v.cb = entryLen == 6 ? (int8)e[4] : 0;
		v.cr = entryLen == 6 ? (int8)e[5] : 0;
		book[i] = v;
		pos += entryLen;
	}
}

void Cinepak::vectors(uint s, const byte *body, uint len, uint left, uint top, uint right, uint bottom, bool skippable, bool choose) {
	uint pos = 0;
	Flags flags;
	for (uint y = top; y < bottom; y += 4) {
		uint x = left;
		while (x < right) {
			if (skippable) {
				int b = flags.bit(body, len, pos);
				if (b < 0)
					return;
				if (b == 0) {
					x += 4;
					continue;
				}
			}
			bool v4 = false;
			if (choose) {
				int b = flags.bit(body, len, pos);
				if (b < 0)
					return;
				v4 = b == 1;
			}
			if (v4) {
				if (pos + 4 > len)
					return;
				const Vector *b = _strips[s].v4;
				Vector q[4] = {b[body[pos]], b[body[pos + 1]], b[body[pos + 2]], b[body[pos + 3]]};
				pos += 4;
				blockV4(x, y, q);
			} else {
				if (pos >= len)
					return;
				byte i = body[pos];
				pos += 1;
				Vector e = _strips[s].v1[i];
				blockV1(x, y, e);
			}
			x += 4;
		}
	}
}

} // End of namespace XFiles
