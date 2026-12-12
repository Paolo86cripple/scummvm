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

#include "xfiles/media/asset.h"

namespace XFiles {

namespace {

struct Rd {
	const byte *b;
	uint len;
	uint p;

	bool pstr(const byte *&s, uint &n) {
		if (p >= len)
			return false;
		n = b[p];
		if (p + 1 + n > len)
			return false;
		s = b + p + 1;
		p += 1 + n;
		return true;
	}

	/** Rust `str::trim().parse::<u32>()` on the bytes (from_utf8 failing = None). */
	static bool parseU32(const byte *s, uint n, uint32 &out) {
		uint i = 0, j = n;
		while (i < j && (s[i] == ' ' || (s[i] >= 0x09 && s[i] <= 0x0d)))
			i++;
		while (j > i && (s[j - 1] == ' ' || (s[j - 1] >= 0x09 && s[j - 1] <= 0x0d)))
			j--;
		if (i < j && s[i] == '+')
			i++;
		if (i >= j)
			return false;
		uint64 v = 0;
		for (uint k = i; k < j; k++) {
			if (s[k] < '0' || s[k] > '9')
				return false;
			v = v * 10 + (s[k] - '0');
			if (v > 0xffffffffULL)
				return false;
		}
		out = (uint32)v;
		return true;
	}

	bool num(uint32 &out) {
		const byte *s;
		uint n;
		if (!pstr(s, n))
			return false;
		if (n == 0) {
			out = 0;
			return true;
		}
		return parseU32(s, n, out);
	}

	bool lstr(Common::String &out) {
		uint32 n;
		if (!num(n))
			return false;
		if ((uint64)p + n > len)
			return false;
		out.clear();
		for (uint k = 0; k < n; k++) {
			byte c = b[p + k];
			// `c as char`: the byte is a Latin-1 code point, held as UTF-8
			if (c == 0x7f) {
				out += '/';
			} else if (c < 0x80) {
				out += (char)c;
			} else {
				out += (char)(0xc0 | (c >> 6));
				out += (char)(0x80 | (c & 0x3f));
			}
		}
		p += n;
		return true;
	}
};

} // End of anonymous namespace

bool AssetBlob::parse(const byte *blob, uint len, uint32 f40, AssetBlob &out) {
	Rd r = {blob, len, 0};
	out = AssetBlob();
	if (!r.lstr(out.path))
		return false;
	if ((f40 & 7) == 3) {
		uint32 a, b;
		if (!r.num(a) || !r.num(b))
			return false;
		out.range = Common::Pair<uint32, uint32>(a, b);
	}
	Common::String skip;
	if (!r.lstr(skip))
		return false;
	while (r.p < len) {
		// a trailing empty token ends the list (e.g. 0x4d64 ends with 00); variant "0" is a real entry (0x8c96)
		if (blob[r.p] == 0)
			break;
		AssetEntry e;
		if (!r.num(e.variant))
			break;
		if (!r.lstr(e.file) || !r.num(e.start) || !r.num(e.end))
			break;
		out.entries.push_back(e);
	}
	return true;
}

} // End of namespace XFiles
