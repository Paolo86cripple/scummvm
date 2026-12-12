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

#include "xfiles/media/inflate.h"

namespace XFiles {

namespace {

/** Bit reader, LSB first (RFC 1951 3.1.1). */
struct Bits {
	const byte *b;
	uint len;
	uint pos;
	uint32 bit;
	uint32 nbits;

	bool need(uint32 n) {
		while (nbits < n) {
			if (pos >= len)
				return false;
			byte by = b[pos];
			pos++;
			bit |= (uint32)by << nbits;
			nbits += 8;
		}
		return true;
	}
	bool get(uint32 n, uint32 &v) {
		if (n == 0) {
			v = 0;
			return true;
		}
		if (!need(n))
			return false;
		v = bit & ((1u << n) - 1);
		bit >>= n;
		nbits -= n;
		return true;
	}
	void align() {
		uint32 r = nbits % 8;
		bit >>= r;
		nbits -= r;
	}
};

/** Canonical Huffman code: counts per length and the symbols in code order. */
struct Huff {
	uint16 counts[16];
	Common::Array<uint16> syms;

	Huff(const byte *lens, uint n) {
		for (uint i = 0; i < 16; i++)
			counts[i] = 0;
		for (uint i = 0; i < n; i++)
			counts[lens[i]]++;
		counts[0] = 0;
		uint16 offs[16];
		offs[0] = 0;
		for (uint i = 1; i < 16; i++)
			offs[i] = offs[i - 1] + counts[i - 1];
		syms.resize(n);
		for (uint i = 0; i < n; i++)
			syms[i] = 0;
		for (uint s = 0; s < n; s++) {
			byte l = lens[s];
			if (l != 0) {
				syms[offs[l]] = (uint16)s;
				offs[l]++;
			}
		}
	}

	bool decode(Bits &r, uint16 &out) const {
		int32 code = 0, first = 0, index = 0;
		for (uint len = 1; len < 16; len++) {
			uint32 b;
			if (!r.get(1, b))
				return false;
			code |= (int32)b;
			int32 count = counts[len];
			if (code - count < first) {
				int32 k = index + code - first;
				if (k < 0 || (uint)k >= syms.size())
					return false;
				out = syms[k];
				return true;
			}
			index += count;
			first += count;
			first <<= 1;
			code <<= 1;
		}
		return false;
	}
};

const uint16 LBASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const byte LEXT[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16 DBASE[30] = {
	1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289,
	16385, 24577,
};
const byte DEXT[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool codes(Bits &r, Bytes &out, const Huff &lit, const Huff &dist) {
	for (;;) {
		uint16 s16;
		if (!lit.decode(r, s16))
			return false;
		uint s = s16;
		if (s < 256) {
			out.push_back((byte)s);
		} else if (s == 256) {
			return true;
		} else {
			uint i = s - 257;
			if (i >= 29)
				return false;
			uint32 e;
			if (!r.get(LEXT[i], e))
				return false;
			uint len = LBASE[i] + e;
			uint16 d16;
			if (!dist.decode(r, d16))
				return false;
			uint d = d16;
			if (d >= 30)
				return false;
			if (!r.get(DEXT[d], e))
				return false;
			uint dd = DBASE[d] + e;
			if (dd > out.size())
				return false;
			uint from = out.size() - dd;
			for (uint k = 0; k < len; k++)
				out.push_back(out[from + k]);
		}
	}
}

} // End of anonymous namespace

bool inflate(const byte *data, uint len, Bytes &out) {
	Bits r = {data, len, 0, 0, 0};
	out.clear();
	for (;;) {
		uint32 last, type;
		if (!r.get(1, last) || !r.get(2, type))
			return false;
		switch (type) {
		case 0: {
			r.align();
			uint32 ln, nlen;
			if (!r.get(16, ln) || !r.get(16, nlen))
				return false;
			if (ln != (~nlen & 0xffff) || r.nbits != 0)
				return false;
			if ((uint64)r.pos + ln > r.len)
				return false;
			for (uint k = 0; k < ln; k++)
				out.push_back(r.b[r.pos + k]);
			r.pos += ln;
			break;
		}
		case 1: {
			byte l[288];
			for (uint i = 0; i < 144; i++)
				l[i] = 8;
			for (uint i = 144; i < 256; i++)
				l[i] = 9;
			for (uint i = 256; i < 280; i++)
				l[i] = 7;
			for (uint i = 280; i < 288; i++)
				l[i] = 8;
			byte d[30];
			for (uint i = 0; i < 30; i++)
				d[i] = 5;
			if (!codes(r, out, Huff(l, 288), Huff(d, 30)))
				return false;
			break;
		}
		case 2: {
			uint32 v;
			if (!r.get(5, v))
				return false;
			uint hlit = v + 257;
			if (!r.get(5, v))
				return false;
			uint hdist = v + 1;
			if (!r.get(4, v))
				return false;
			uint hclen = v + 4;
			static const uint ORD[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
			byte cl[19];
			for (uint i = 0; i < 19; i++)
				cl[i] = 0;
			for (uint i = 0; i < hclen && i < 19; i++) {
				if (!r.get(3, v))
					return false;
				cl[ORD[i]] = (byte)v;
			}
			Huff ch(cl, 19);
			Bytes lens;
			while (lens.size() < hlit + hdist) {
				uint16 s;
				if (!ch.decode(r, s))
					return false;
				if (s <= 15) {
					lens.push_back((byte)s);
				} else if (s == 16) {
					if (lens.empty())
						return false;
					byte p = lens.back();
					if (!r.get(2, v))
						return false;
					for (uint k = 0; k < 3 + v; k++)
						lens.push_back(p);
				} else if (s == 17) {
					if (!r.get(3, v))
						return false;
					for (uint k = 0; k < 3 + v; k++)
						lens.push_back(0);
				} else {
					if (!r.get(7, v))
						return false;
					for (uint k = 0; k < 11 + v; k++)
						lens.push_back(0);
				}
			}
			if (lens.size() != hlit + hdist)
				return false;
			if (!codes(r, out, Huff(lens.data(), hlit), Huff(lens.data() + hlit, hdist)))
				return false;
			break;
		}
		default:
			return false;
		}
		if (last == 1)
			return true;
	}
}

bool zlib(const byte *data, uint len, Bytes &out) {
	if (len < 2)
		return false;
	byte cmf = data[0], flg = data[1];
	if ((cmf & 0x0f) != 8 || (((uint16)cmf << 8) | flg) % 31 != 0 || (flg & 0x20) != 0)
		return false;
	if (!inflate(data + 2, len - 2, out))
		return false;
	if (len >= 4) {
		const byte *c = data + len - 4;
		uint32 want = ((uint32)c[0] << 24) | ((uint32)c[1] << 16) | ((uint32)c[2] << 8) | c[3];
		uint32 a = 1, b = 0;
		for (uint i = 0; i < out.size(); i++) {
			a = (a + out[i]) % 65521;
			b = (b + a) % 65521;
		}
		if (((b << 16) | a) != want)
			return false;
	}
	return true;
}

} // End of namespace XFiles
