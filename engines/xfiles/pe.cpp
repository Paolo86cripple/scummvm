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

#include "xfiles/pe.h"

namespace XFiles {

static bool u16le(const byte *d, uint32 len, uint64 o, uint16 &v) {
	if (o + 2 > len)
		return false;
	v = (uint16)(d[o] | (d[o + 1] << 8));
	return true;
}

static bool u32le(const byte *d, uint32 len, uint64 o, uint32 &v) {
	if (o + 4 > len)
		return false;
	v = (uint32)d[o] | ((uint32)d[o + 1] << 8) | ((uint32)d[o + 2] << 16) | ((uint32)d[o + 3] << 24);
	return true;
}

/** UTF-16 -> UTF-8, unpaired surrogates as U+FFFD (Rust String::from_utf16_lossy). */
static Common::String utf16Lossy(const Common::Array<uint16> &w) {
	Common::String s;
	for (uint i = 0; i < w.size(); i++) {
		uint32 c = w[i];
		if (c >= 0xd800 && c <= 0xdbff && i + 1 < w.size() && w[i + 1] >= 0xdc00 && w[i + 1] <= 0xdfff) {
			c = 0x10000 + ((c - 0xd800) << 10) + (w[i + 1] - 0xdc00);
			i++;
		} else if (c >= 0xd800 && c <= 0xdfff) {
			c = 0xfffd;
		}
		if (c < 0x80) {
			s += (char)c;
		} else if (c < 0x800) {
			s += (char)(0xc0 | (c >> 6));
			s += (char)(0x80 | (c & 0x3f));
		} else if (c < 0x10000) {
			s += (char)(0xe0 | (c >> 12));
			s += (char)(0x80 | ((c >> 6) & 0x3f));
			s += (char)(0x80 | (c & 0x3f));
		} else {
			s += (char)(0xf0 | (c >> 18));
			s += (char)(0x80 | ((c >> 12) & 0x3f));
			s += (char)(0x80 | ((c >> 6) & 0x3f));
			s += (char)(0x80 | (c & 0x3f));
		}
	}
	return s;
}

namespace {

struct Sec {
	uint64 va, sz, ro;
};

struct DirEnt {
	uint32 id, off;
};

/** The resource section of a PE image: (file offset of the root directory, rva -> file offset map). */
struct Rsrc {
	const byte *d;
	uint32 len;
	uint64 base;
	Common::Array<Sec> secs;

	Rsrc() : d(nullptr), len(0), base(0) {}

	bool init(const byte *data, uint32 n) {
		d = data;
		len = n;
		uint32 pe32, rsrcRva;
		uint16 nsec16, opt16;
		if (!u32le(d, len, 0x3c, pe32))
			return false;
		uint64 pe = pe32;
		if (!u16le(d, len, pe + 6, nsec16) || !u16le(d, len, pe + 20, opt16))
			return false;
		uint64 opt = opt16;
		// optional header: data directory 2 (resources) at +96 (PE32)
		if (!u32le(d, len, pe + 24 + 96 + 16, rsrcRva))
			return false;
		secs.clear();
		for (uint i = 0; i < nsec16; i++) {
			uint64 s = pe + 24 + opt + 40 * i;
			uint32 vs, va, rs, ro;
			if (!u32le(d, len, s + 8, vs) || !u32le(d, len, s + 12, va) || !u32le(d, len, s + 16, rs) ||
			    !u32le(d, len, s + 20, ro))
				return false;
			Sec sec;
			sec.va = va;
			sec.sz = MAX(vs, rs);
			sec.ro = ro;
			secs.push_back(sec);
		}
		return off(rsrcRva, base);
	}

	bool off(uint64 rva, uint64 &out) const {
		for (uint i = 0; i < secs.size(); i++)
			if (secs[i].va <= rva && rva < secs[i].va + secs[i].sz) {
				out = rva - secs[i].va + secs[i].ro;
				return true;
			}
		return false;
	}

	/** (name/id, offset) entries of the directory at `p` */
	Common::Array<DirEnt> entries(uint64 p) const {
		uint16 a = 0, b = 0;
		u16le(d, len, p + 12, a);
		u16le(d, len, p + 14, b);
		uint n = (uint)a + (uint)b;
		Common::Array<DirEnt> v;
		for (uint i = 0; i < n; i++) {
			DirEnt e;
			if (u32le(d, len, p + 16 + 8 * (uint64)i, e.id) && u32le(d, len, p + 20 + 8 * (uint64)i, e.off))
				v.push_back(e);
		}
		return v;
	}

	uint64 sub(uint32 o) const {
		return base + (o & 0x7fffffffu);
	}

	/** The data of resource (type, id), first language found */
	bool data(uint32 ty, uint32 id, const byte *&out, uint32 &outLen) const {
		Common::Array<DirEnt> e1 = entries(base);
		const DirEnt *f1 = nullptr;
		for (uint i = 0; i < e1.size() && !f1; i++)
			if (e1[i].id == ty && (e1[i].off & 0x80000000u) != 0)
				f1 = &e1[i];
		if (!f1)
			return false;
		Common::Array<DirEnt> e2 = entries(sub(f1->off));
		const DirEnt *f2 = nullptr;
		for (uint i = 0; i < e2.size() && !f2; i++)
			if (e2[i].id == id && (e2[i].off & 0x80000000u) != 0)
				f2 = &e2[i];
		if (!f2)
			return false;
		Common::Array<DirEnt> e3 = entries(sub(f2->off));
		if (e3.empty())
			return false;
		uint64 leaf = base + e3[0].off;
		uint32 rva, size;
		if (!u32le(d, len, leaf, rva) || !u32le(d, len, leaf + 4, size))
			return false;
		uint64 p;
		if (!off(rva, p))
			return false;
		if (p > len || p + size > len)
			return false;
		out = d + p;
		outLen = size;
		return true;
	}
};

} // End of anonymous namespace

bool peStringTable(const byte *d, uint32 len, Common::HashMap<uint32, Common::String> &out) {
	out.clear();
	Rsrc r;
	if (!r.init(d, len))
		return false;
	Common::Array<DirEnt> e1 = r.entries(r.base);
	for (uint a = 0; a < e1.size(); a++) {
		uint32 ty = e1[a].id, o1 = e1[a].off;
		if (ty != 6 || (o1 & 0x80000000u) == 0)
			continue;
		Common::Array<DirEnt> e2 = r.entries(r.sub(o1));
		for (uint b = 0; b < e2.size(); b++) {
			uint32 block = e2[b].id, o2 = e2[b].off;
			Common::Array<DirEnt> e3 = r.entries(r.sub(o2));
			if (e3.empty())
				continue;
			uint64 leaf = r.base + e3[0].off;
			uint32 x;
			uint64 p;
			if (!u32le(d, len, leaf, x) || !r.off(x, p))
				continue;
			for (uint32 k = 0; k < 16; k++) {
				uint16 n16;
				if (!u16le(d, len, p, n16))
					break;
				p += 2;
				uint n = n16;
				if (n > 0) {
					Common::Array<uint16> w;
					for (uint i = 0; i < n; i++) {
						uint16 c;
						if (u16le(d, len, p + 2 * (uint64)i, c))
							w.push_back(c);
					}
					out[(block - 1) * 16 + k] = utf16Lossy(w);
				}
				p += 2 * (uint64)n;
			}
		}
	}
	return true;
}

bool peCursor(const byte *d, uint32 len, uint32 groupId, uint want, WinCursor &out) {
	Rsrc r;
	if (!r.init(d, len))
		return false;
	const byte *g;
	uint32 glen;
	if (!r.data(12, groupId, g, glen))
		return false;
	uint16 n16;
	if (!u16le(g, glen, 4, n16))
		return false;
	uint n = n16;
	uint pick = 0;
	for (uint i = 0; i < n; i++) {
		uint16 w;
		if (u16le(g, glen, 6 + 14 * (uint64)i, w) && w == (uint16)want) {
			pick = i;
			break;
		}
	}
	uint16 cid16;
	if (!u16le(g, glen, 6 + 14 * (uint64)pick + 12, cid16))
		return false;
	const byte *c;
	uint32 clen;
	if (!r.data(1, cid16, c, clen))
		return false;
	uint16 hx, hy;
	if (!u16le(c, clen, 0, hx) || !u16le(c, clen, 2, hy))
		return false;
	if (clen < 4)
		return false;
	const byte *bi = c + 4;
	uint32 bilen = clen - 4;
	uint32 hs32, w32, h32;
	uint16 bpp;
	if (!u32le(bi, bilen, 0, hs32) || !u32le(bi, bilen, 4, w32) || !u32le(bi, bilen, 8, h32))
		return false;
	uint64 hs = hs32, w = w32, h = h32 / 2;
	if (!u16le(bi, bilen, 14, bpp))
		return false;
	if (bpp != 1)
		return false; // colour cursors are not used by the game
	uint64 stride = (w + 31) / 32 * 4;
	uint64 xor0 = hs + 8; // 2-entry palette
	uint64 and0 = xor0 + stride * h;
	WinCursor cur;
	cur.width = (uint)w;
	cur.height = (uint)h;
	cur.hotX = hx;
	cur.hotY = hy;
	for (uint64 row = 0; row < h; row++) {
		uint64 y = h - 1 - row; // bottom-up
		for (uint64 x = 0; x < w; x++) {
			uint64 oa = and0 + y * stride + x / 8, ox = xor0 + y * stride + x / 8;
			if (oa >= bilen)
				return false;
			cur.and_.push_back(((bi[oa] >> (7 - x % 8)) & 1) == 1);
			if (ox >= bilen)
				return false;
			cur.xor_.push_back(((bi[ox] >> (7 - x % 8)) & 1) == 1);
		}
	}
	out = cur;
	return true;
}

Common::HashMap<uint32, Common::String> textDllStrings(const Common::Path &dir) {
	Common::Array<IoEntry> rd;
	if (!ioReadDir(dir, rd))
		return Common::HashMap<uint32, Common::String>();
	for (uint i = 0; i < rd.size(); i++) {
		if (rd[i].name.equalsIgnoreCase("XfilesT.dll")) {
			Bytes d;
			Common::HashMap<uint32, Common::String> t;
			if (ioRead(rd[i].path, d) && peStringTable(d.data(), d.size(), t))
				return t;
		}
	}
	return Common::HashMap<uint32, Common::String>();
}

} // End of namespace XFiles
