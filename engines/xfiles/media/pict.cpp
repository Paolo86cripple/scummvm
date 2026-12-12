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
#include "xfiles/media/pict.h"
#include "xfiles/media/jpeg.h"

namespace XFiles {

static bool le32(const byte *b, uint len, uint o, uint32 &v) {
	if ((uint64)o + 4 > len)
		return false;
	v = READ_LE_UINT32(b + o);
	return true;
}

bool Pff::open(const Common::Path &path, Pff &out, Common::String *err) {
	Bytes data;
	if (!ioRead(path, data, err))
		return false;
	Common::String e;
	if (!Pff::parse(data, out, &e)) {
		if (err)
			*err = Common::String::format("%s: %s", path.toString(Common::Path::kNativeSeparator).c_str(), e.c_str());
		return false;
	}
	return true;
}

bool Pff::parse(const Bytes &data, Pff &out, Common::String *err) {
	if (data.size() < 4 || memcmp(data.data(), "PFF ", 4) != 0) {
		if (err)
			*err = "not a PFF file";
		return false;
	}
	uint32 n, hs;
	if (!le32(data.data(), data.size(), 4, n) || !le32(data.data(), data.size(), 8, hs)) {
		if (err)
			*err = "short header";
		return false;
	}
	if ((uint64)hs != 12 + 8 * (uint64)n || hs > data.size()) {
		if (err)
			*err = Common::String::format("header size %u != 12 + 8 × %u", hs, n);
		return false;
	}
	Common::Array<Common::Pair<uint, uint> > ranges;
	uint start = hs;
	for (uint i = 0; i < n; i++) {
		uint32 end;
		if (!le32(data.data(), data.size(), 12 + 4 * i, end)) {
			if (err)
				*err = "short header";
			return false;
		}
		if (end < start || end > data.size()) {
			if (err)
				*err = Common::String::format("entry %u: bad range %u..%u", i, start, end);
			return false;
		}
		ranges.push_back(Common::Pair<uint, uint>(start, end));
		start = end;
	}
	out._data = data;
	out._ranges = ranges;
	return true;
}

const byte *Pff::entry(uint i, uint &n) const {
	if (i >= _ranges.size()) {
		n = 0;
		return nullptr;
	}
	n = _ranges[i].second - _ranges[i].first;
	return _data.data() + _ranges[i].first;
}

bool Pff::rangesOf(const Common::Path &path, Common::Array<Common::Pair<uint64, uint64> > &out) {
	out.clear();
	Bytes h;
	if (!ioReadRange(path, 0, 12, h))
		return false;
	if (h.size() < 4 || memcmp(h.data(), "PFF ", 4) != 0)
		return false;
	uint32 n, hs;
	if (!le32(h.data(), h.size(), 4, n) || !le32(h.data(), h.size(), 8, hs))
		return false;
	if ((uint64)hs != 12 + 8 * (uint64)n)
		return false;
	Bytes t;
	if (!ioReadRange(path, 12, 4 * n, t))
		return false;
	uint64 start = hs;
	for (uint i = 0; i < n; i++) {
		uint32 end;
		if (!le32(t.data(), t.size(), 4 * i, end) || end < start) {
			out.clear();
			return false;
		}
		out.push_back(Common::Pair<uint64, uint64>(start, end));
		start = end;
	}
	return true;
}

Common::Array<uint32> Pff::durations() const {
	const uint n = _ranges.size();
	Common::Array<uint32> v;
	for (uint i = 0; i < n; i++) {
		uint32 d = 0;
		if (!le32(_data.data(), _data.size(), 12 + 4 * n + 4 * i, d))
			d = 0;
		v.push_back(d);
	}
	return v;
}

bool Pff::picture(uint i, Picture &out, Common::String *err) const {
	uint n;
	const byte *e = entry(i, n);
	if (!e) {
		if (err)
			*err = Common::String::format("no entry %u (of %u)", i, len());
		return false;
	}
	return pictDecode(e, n, out, err);
}

namespace {

/** Big-endian reads of the picture that fail ("pict: truncated at o") past its end. */
struct Rd {
	const byte *p;
	uint len;
	Common::String err;
	bool be16(uint o, uint16 &v) {
		if ((uint64)o + 2 > len) {
			err = Common::String::format("pict: truncated at %u", o);
			return false;
		}
		v = READ_BE_UINT16(p + o);
		return true;
	}
	bool be32(uint o, uint32 &v) {
		if ((uint64)o + 4 > len) {
			err = Common::String::format("pict: truncated at %u", o);
			return false;
		}
		v = READ_BE_UINT32(p + o);
		return true;
	}
	bool i16(uint o, int32 &v) {
		uint16 x;
		if (!be16(o, x))
			return false;
		v = (int16)x;
		return true;
	}
	bool fail(const Common::String &e) {
		err = e;
		return false;
	}
};

/** PackBits over units of `u` bytes (packType 3 = 16-bit pixels packs words); counts are in units. */
bool unpackUnits(const byte *src, uint srcLen, uint n, uint u, Bytes &out, Common::String &err) {
	out.clear();
	uint i = 0;
	while (out.size() < n && i < srcLen) {
		const int8 h = (int8)src[i];
		i += 1;
		if (h >= 0) {
			const uint c = ((uint)h + 1) * u;
			if ((uint64)i + c > srcLen) {
				err = "packbits: literal past the end";
				return false;
			}
			for (uint k = 0; k < c; k++)
				out.push_back(src[i + k]);
			i += c;
		} else if (h != -128) {
			const uint c = (uint)(1 - (int)h);
			if ((uint64)i + u > srcLen) {
				err = "packbits: run past the end";
				return false;
			}
			const byte *v = src + i;
			i += u;
			for (uint k = 0; k < c; k++)
				for (uint j = 0; j < u; j++)
					out.push_back(v[j]);
		}
	}
	if (out.size() < n) {
		err = Common::String::format("packbits: %u of %u bytes", out.size(), n);
		return false;
	}
	out.resize(n);
	return true;
}

struct PixMap {
	uint rowBytes;
	int32 top;
	int32 left;
	uint w;
	uint h;
	uint16 packType;
	uint16 pixelSize;
	uint16 cmpCount;
	PixMap() : rowBytes(0), top(0), left(0), w(0), h(0), packType(0), pixelSize(0), cmpCount(0) {}
};

/** PixMap record after rowBytes (bounds .. pmReserved), 44 bytes. */
bool pixmap(Rd &r, uint o, uint rowBytes, PixMap &pm) {
	int32 top, left, bottom, right;
	if (!r.i16(o, top) || !r.i16(o + 2, left) || !r.i16(o + 4, bottom) || !r.i16(o + 6, right))
		return false;
	pm.rowBytes = rowBytes;
	pm.top = top;
	pm.left = left;
	pm.w = (uint)MAX<int32>(right - left, 0);
	pm.h = (uint)MAX<int32>(bottom - top, 0);
	return r.be16(o + 10, pm.packType) && r.be16(o + 26, pm.pixelSize) && r.be16(o + 28, pm.cmpCount);
}

/** Rows of pixel data at `o` (each row PackBits-compressed with a byte / word count when rowBytes >= 8 and the pixmap
 * is packed). Returns the rows and the offset after them. */
bool rows(Rd &r, uint &o, const PixMap &pm, uint rowLen, Common::Array<Bytes> &out) {
	out.clear();
	const bool unpacked = pm.rowBytes < 8 || pm.packType == 1 || (pm.pixelSize == 32 && pm.packType == 2);
	for (uint y = 0; y < pm.h; y++) {
		if (unpacked) {
			if ((uint64)o + pm.rowBytes > r.len)
				return r.fail("pict: pixel data past the end");
			out.push_back(Bytes(r.p + o, pm.rowBytes));
			o += pm.rowBytes;
		} else {
			uint n;
			if (pm.rowBytes > 250) {
				o += 2;
				uint16 v;
				if (!r.be16(o - 2, v))
					return false;
				n = v;
			} else {
				o += 1;
				if (o - 1 >= r.len)
					return r.fail("pict: truncated");
				n = r.p[o - 1];
			}
			const uint unit = pm.pixelSize == 16 ? 2 : 1;
			if ((uint64)o + n > r.len)
				return r.fail("pict: row past the end");
			Bytes row;
			if (!unpackUnits(r.p + o, n, rowLen, unit, row, r.err))
				return false;
			out.push_back(row);
			o += n;
		}
	}
	return true;
}

bool regionSize(Rd &r, uint o, uint &n) {
	uint16 v;
	if (!r.be16(o, v))
		return false;
	n = v;
	return true;
}

inline byte rowAt(const Bytes &r, uint i) {
	return i < r.size() ? r[i] : 0;
}

/** Blit an image whose top-left is (x0, y0) in picture coordinates; `px(x, y, out)` gives the colour. */
template<class F>
void blit(Picture &pic, int32 ft, int32 fl, int32 x0, int32 y0, uint iw, uint ih, F px) {
	const int32 w = (int32)pic.width, h = (int32)pic.height;
	for (uint y = 0; y < ih; y++) {
		const int32 ty = y0 + (int32)y - ft;
		if (ty < 0 || ty >= h)
			continue;
		for (uint x = 0; x < iw; x++) {
			const int32 tx = x0 + (int32)x - fl;
			if (tx < 0 || tx >= w)
				continue;
			const uint o = ((uint)ty * pic.width + (uint)tx) * 3;
			px(x, y, &pic.rgb[o]);
		}
	}
}

/** The opcode loop: false = an error (r.err). `qt` is set once a 0x8200 band is drawn. */
bool opcodes(Rd &r, Picture &pic, int32 ft, int32 fl, bool &qt) {
	const uint w = pic.width, h = pic.height;
	const byte *p = r.p;
	uint o = 14;
	for (;;) {
		o = (o + 1) & ~1u; // opcodes are word aligned in v2
		if (o >= r.len)
			break; // no OpEndPic (x.pff 283, 284, ... end right after the last band's fallback text)
		uint16 op;
		if (!r.be16(o, op))
			return false;
		o += 2;
		uint n;
		uint16 v16;
		// drawing state and vector / text opcodes (QuickTime's fallback text after each 0x8200, pen placeholders):
		// skipped by their data length (Inside Macintosh: Imaging With QuickDraw, table A-2); not drawn
		if (op == 0x0c00) {
			o += 24;
		} else if (op == 0x0000 || op == 0x001c || op == 0x001e || (op >= 0x0038 && op <= 0x003f) || (op >= 0x0048 && op <= 0x004f) ||
		           (op >= 0x0058 && op <= 0x005f) || (op >= 0x0078 && op <= 0x007f) || (op >= 0x0088 && op <= 0x008f)) {
		} else if (op == 0x0004 || op == 0x0011) {
			o += 1;
		} else if (op == 0x0003 || op == 0x0005 || op == 0x0008 || op == 0x000d || op == 0x0015 || op == 0x0016 || op == 0x0023 ||
		           op == 0x00a0) {
			o += 2;
		} else if (op == 0x0006 || op == 0x0007 || op == 0x000b || op == 0x000c || op == 0x000e || op == 0x000f || op == 0x0021 ||
		           (op >= 0x0068 && op <= 0x006f)) {
			o += 4;
		} else if (op == 0x001a || op == 0x001b || op == 0x001d || op == 0x001f || op == 0x0022) {
			o += 6;
		} else if (op == 0x0002 || op == 0x0009 || op == 0x000a || op == 0x0010 || op == 0x0020 || (op >= 0x0030 && op <= 0x0037) ||
		           (op >= 0x0040 && op <= 0x0047) || (op >= 0x0050 && op <= 0x0057)) {
			o += 8;
		} else if (op >= 0x0060 && op <= 0x0067) {
			o += 12;
		} else if (op == 0x0001 || (op >= 0x0070 && op <= 0x0077) || (op >= 0x0080 && op <= 0x0087)) {
			if (!regionSize(r, o, n))
				return false;
			o += n;
		} else if (op == 0x0028) {
			if (o + 4 >= r.len)
				return r.fail("pict: truncated text");
			o += 5 + p[o + 4];
		} else if (op == 0x0029 || op == 0x002a) {
			if (o + 1 >= r.len)
				return r.fail("pict: truncated text");
			o += 2 + p[o + 1];
		} else if (op == 0x002b) {
			if (o + 2 >= r.len)
				return r.fail("pict: truncated text");
			o += 3 + p[o + 2];
		} else if (op >= 0x002c && op <= 0x002f) {
			if (!r.be16(o, v16))
				return false;
			o += 2 + v16;
		} else if (op == 0x00a1) {
			if (!r.be16(o + 2, v16))
				return false;
			o += 4 + v16;
		} else if (op == 0x00ff) {
			break;
		} else if (op == 0x009a || op == 0x009b) {
			if (!r.be16(o + 4, v16))
				return false;
			const uint rb = v16 & 0x3fff;
			PixMap pm;
			if (!pixmap(r, o + 6, rb, pm))
				return false;
			o += 4 + 2 + 44;
			o += 18; // srcRect, dstRect, mode
			if (op == 0x009b) {
				if (!regionSize(r, o, n))
					return false;
				o += n;
			}
			const uint rowLen = (pm.pixelSize == 32 && pm.packType == 4) ? pm.w * pm.cmpCount : pm.rowBytes;
			Common::Array<Bytes> rws;
			if (!rows(r, o, pm, rowLen, rws))
				return false;
			const uint iw = pm.w, cmp = pm.cmpCount;
			const uint16 ps = pm.pixelSize, pt = pm.packType;
			blit(pic, ft, fl, pm.left, pm.top, pm.w, pm.h, [&](uint x, uint y, byte *out) {
				const Bytes &rr = rws[y];
				if (ps == 32 && pt == 4) {
					const uint s = cmp == 4 ? 1 : 0;
					for (uint c = 0; c < 3; c++)
						out[c] = rowAt(rr, (s + c) * iw + x);
				} else if (ps == 32) {
					for (uint c = 0; c < 3; c++)
						out[c] = rowAt(rr, x * 4 + 1 + c);
				} else if (ps == 16) {
					const uint16 v = (uint16)((rowAt(rr, 2 * x) << 8) | rowAt(rr, 2 * x + 1));
					out[0] = (byte)(((v >> 10) & 31) * 255 / 31);
					out[1] = (byte)(((v >> 5) & 31) * 255 / 31);
					out[2] = (byte)((v & 31) * 255 / 31);
				} else {
					out[0] = out[1] = out[2] = 0;
				}
			});
			if (ps == 32 && pt == 4 && cmp == 4) {
				// H1023: the A plane (first of the four planes of each row); pixels outside the image stay opaque
				if (pic.alpha.isNone()) {
					Bytes a;
					a.resize(w * h);
					for (uint i = 0; i < a.size(); i++)
						a[i] = 255;
					pic.alpha = a;
				}
				Bytes &a = *pic.alpha;
				for (uint y = 0; y < pm.h; y++) {
					const int32 ty = pm.top + (int32)y - ft;
					if (ty < 0 || ty >= (int32)h)
						continue;
					for (uint x = 0; x < pm.w; x++) {
						const int32 tx = pm.left + (int32)x - fl;
						if (tx >= 0 && tx < (int32)w)
							a[(uint)ty * w + (uint)tx] = rowAt(rws[y], x);
					}
				}
			}
		} else if ((op == 0x0098 || op == 0x0099) && r.be16(o, v16) && (v16 & 0x8000) == 0) {
			// a 1-bit BitMap (rowBytes without the PixMap flag): bounds, srcRect, dstRect, mode, [maskRgn], rows — no
			// PixMap record or colour table. H2400: the QuickTime logo of a band's fallback (RU / EN x.pff: 25 / 26
			// entries, the French x.pff 26, e.g. its e-mail background 530); read as a PixMap it ran past the entry and
			// ended decoding, so the later bands stayed black. After a QuickTime band it is skipped, else drawn black
			// on white
			const uint rb = v16 & 0x3fff;
			int32 top, left, bottom, right;
			if (!r.i16(o + 2, top) || !r.i16(o + 4, left) || !r.i16(o + 6, bottom) || !r.i16(o + 8, right))
				return false;
			PixMap pm;
			pm.rowBytes = rb;
			pm.top = top;
			pm.left = left;
			pm.w = (uint)MAX<int32>(right - left, 0);
			pm.h = (uint)MAX<int32>(bottom - top, 0);
			pm.packType = 0;
			pm.pixelSize = 1;
			pm.cmpCount = 1;
			o += 2 + 8 + 18;
			if (op == 0x0099) {
				if (!regionSize(r, o, n))
					return false;
				o += n;
			}
			Common::Array<Bytes> rws;
			if (!rows(r, o, pm, pm.rowBytes, rws))
				return false;
			if (!qt) {
				blit(pic, ft, fl, pm.left, pm.top, pm.w, pm.h, [&](uint x, uint y, byte *out) {
					const byte b = (rowAt(rws[y], x / 8) >> (7 - x % 8)) & 1;
					out[0] = out[1] = out[2] = b == 1 ? 0 : 255;
				});
			}
		} else if (op == 0x0098 || op == 0x0099) {
			if (!r.be16(o, v16))
				return false;
			const uint rb = v16 & 0x3fff;
			PixMap pm;
			if (!pixmap(r, o + 2, rb, pm))
				return false;
			o += 2 + 44;
			// colour table: seed u32, flags u16, size u16 (n-1), entries (value, r, g, b) u16
			uint16 flags, sz;
			if (!r.be16(o + 4, flags) || !r.be16(o + 6, sz))
				return false;
			const uint cn = (uint)sz + 1;
			byte pal[256][3];
			memset(pal, 0, sizeof(pal));
			for (uint i = 0; i < cn; i++) {
				const uint e = o + 8 + 8 * i;
				uint idx;
				if (flags & 0x8000) {
					idx = i;
				} else {
					if (!r.be16(e, v16))
						return false;
					idx = v16 & 0xff;
				}
				uint16 cr, cg, cb;
				if (!r.be16(e + 2, cr) || !r.be16(e + 4, cg) || !r.be16(e + 6, cb))
					return false;
				idx = MIN<uint>(idx, 255);
				pal[idx][0] = (byte)(cr >> 8);
				pal[idx][1] = (byte)(cg >> 8);
				pal[idx][2] = (byte)(cb >> 8);
			}
			o += 8 + 8 * cn;
			o += 18;
			if (op == 0x0099) {
				if (!regionSize(r, o, n))
					return false;
				o += n;
			}
			Common::Array<Bytes> rws;
			if (!rows(r, o, pm, pm.rowBytes, rws))
				return false;
			const uint bits = MAX<uint16>(pm.pixelSize, 1);
			bool overflow = false;
			blit(pic, ft, fl, pm.left, pm.top, pm.w, pm.h, [&](uint x, uint y, byte *out) {
				const uint bit = x * bits;
				const uint by = rowAt(rws[y], bit / 8);
				if (bits > 8) { // Rust: shift overflow / index past the palette panics
					overflow = true;
					return;
				}
				const uint v = (by >> (8 - bits - bit % 8)) & ((1u << bits) - 1);
				out[0] = pal[v][0];
				out[1] = pal[v][1];
				out[2] = pal[v][2];
			});
			if (overflow)
				return r.fail("pict: unsupported pixel size");
		} else if (op == 0x8200) {
			uint32 bn;
			if (!r.be32(o, bn))
				return false;
			if ((uint64)o + 4 + bn > r.len)
				return r.fail("pict: QuickTime data past the end");
			Rd body = {p + o + 4, bn, Common::String()};
			// version u16, matrix 36, matteSize u32, matteRect 8, mode u16, srcRect 8, accuracy u32, maskSize u32
			uint32 matte, mask, mtx, mty;
			int32 src0, src1;
			if (!body.be32(38, matte) || !body.be32(64, mask) || !body.i16(52, src0) || !body.i16(54, src1) ||
			    !body.be32(26, mtx) || !body.be32(30, mty)) {
				r.err = body.err;
				return false;
			}
			// matrix translation (Fixed 16.16): the band offset (x.pff 57: ty = 0, 55, 110, ...)
			const int32 tx = (int32)mtx >> 16, ty = (int32)mty >> 16;
			const uint64 id = 68 + (uint64)matte + mask;
			uint32 idsz;
			if (id > 0xffffffffULL || !body.be32((uint)id, idsz)) {
				r.err = body.err;
				return false;
			}
			if (id + 8 > bn)
				return r.fail("pict: short image description");
			const uint32 codec = READ_BE_UINT32(body.p + id + 4);
			if (codec != MKTAG('j', 'p', 'e', 'g')) {
				Common::String c;
				for (int k = 3; k >= 0; k--) {
					const byte ch = (byte)(codec >> (8 * k));
					if (ch < 0x80)
						c += (char)ch;
					else
						c += "\xef\xbf\xbd";
				}
				return r.fail(Common::String::format("pict: QuickTime codec \"%s\" not supported", c.c_str()));
			}
			if (id + idsz > bn)
				return r.fail("pict: no image data");
			Bytes px;
			JpegInfo info;
			Common::String je;
			if (!jpegDecode(body.p + id + idsz, bn - (uint)(id + idsz), px, info, &je))
				return r.fail("pict jpeg: " + je);
			const uint iw = info.width, ih = info.height;
			const bool gray = info.pixelFormat == kJpegL8;
			// the matrix is a pure translation in every installed file
			blit(pic, ft, fl, src1 + tx, src0 + ty, iw, ih, [&](uint x, uint y, byte *out) {
				if (gray) {
					out[0] = out[1] = out[2] = rowAt(px, y * iw + x);
				} else {
					const uint i = (y * iw + x) * 3;
					out[0] = rowAt(px, i);
					out[1] = rowAt(px, i + 1);
					out[2] = rowAt(px, i + 2);
				}
			});
			// what follows is QuickTime's fallback drawing ("QuickTime and a ... decompressor are needed ..."), then
			// possibly the next band (x.pff 57: a 640×480 picture in 55-row JPEG bands)
			o += 4 + bn;
			qt = true;
		} else {
			return r.fail(Common::String::format("pict: opcode %#06x at %u not supported", op, o - 2));
		}
	}
	return true;
}

} // End of anonymous namespace

bool pictDecode(const byte *p, uint len, Picture &out, Common::String *err) {
	Rd r = {p, len, Common::String()};
	int32 ft, fl, fb, fr;
	uint16 v1, v2;
	if (!r.i16(2, ft) || !r.i16(4, fl) || !r.i16(6, fb) || !r.i16(8, fr) || !r.be16(10, v1) || !r.be16(12, v2)) {
		if (err)
			*err = r.err;
		return false;
	}
	if (v1 != 0x0011 || v2 != 0x02ff) {
		if (err)
			*err = "pict: not version 2";
		return false;
	}
	const uint w = (uint)MAX<int32>(fr - fl, 0), h = (uint)MAX<int32>(fb - ft, 0);
	Picture pic;
	pic.width = w;
	pic.height = h;
	pic.rgb.resize(w * h * 3);
	for (uint i = 0; i < pic.rgb.size(); i++)
		pic.rgb[i] = 0;
	// set once a 0x8200 band is drawn: whatever follows is fallback drawing for systems without QuickTime (text, or a
	// 1-bit QuickTime logo BitMap, H2400), possibly followed by the next band — an error there ends decoding
	bool qt = false;
	if (!opcodes(r, pic, ft, fl, qt) && !qt) {
		if (err)
			*err = r.err;
		return false;
	}
	// H1024: an alpha plane that never reaches 255 is not a coverage mask (the cursors x.pff 30–34 / 344–363, the box
	// 246 / 247 and its patch 711: 105 / 140 / 153 on every drawn pixel; H300 measured the box's black body leaving the
	// View × 0.33, not × (1 − 105/255) = 0.59) — dropped, those pictures stay keyed by blue as before
	if (pic.alpha.isSome()) {
		bool full = false;
		for (uint i = 0; i < pic.alpha->size(); i++)
			if ((*pic.alpha)[i] == 255) {
				full = true;
				break;
			}
		if (!full)
			pic.alpha.reset();
	}
	// no image opcode (x.pff 133, 317–319: 1×1 pen-pattern placeholders): the picture stays black
	out = pic;
	return true;
}

/** PackBits (Apple TN1023) of one row: runs of 3..128 equal bytes as (1 − n, v), the rest as literals of ≤ 128. */
static Bytes packBits(const Bytes &src) {
	Bytes out;
	Bytes lit;
	auto flush = [](Bytes &o, Bytes &l) {
		for (uint s = 0; s < l.size(); s += 128) {
			const uint c = MIN<uint>(128, l.size() - s);
			o.push_back((byte)(c - 1));
			for (uint k = 0; k < c; k++)
				o.push_back(l[s + k]);
		}
		l.clear();
	};
	uint i = 0;
	while (i < src.size()) {
		uint n = 1;
		while (i + n < src.size() && n < 128 && src[i + n] == src[i])
			n++;
		if (n >= 3) {
			flush(out, lit);
			out.push_back((byte)(int8)(1 - (int32)n));
			out.push_back(src[i]);
		} else {
			for (uint k = 0; k < n; k++)
				lit.push_back(src[i + k]);
		}
		i += n;
	}
	flush(out, lit);
	return out;
}

static void push16(Bytes &b, uint16 v) {
	b.push_back((byte)(v >> 8));
	b.push_back((byte)v);
}

static void push32(Bytes &b, uint32 v) {
	push16(b, (uint16)(v >> 16));
	push16(b, (uint16)v);
}

Bytes encode(const Picture &pic) {
	const uint16 w = (uint16)pic.width, h = (uint16)pic.height;
	auto frame = [&](Bytes &b) {
		push16(b, 0);
		push16(b, 0);
		push16(b, h);
		push16(b, w);
	};
	Bytes b;
	b.push_back(0);
	b.push_back(0);
	frame(b);
	static const byte v2[] = {0x00, 0x11, 0x02, 0xff, 0x0c, 0x00, 0xff, 0xfe, 0, 0};
	for (uint i = 0; i < sizeof(v2); i++)
		b.push_back(v2[i]);
	push32(b, 0x00480000);
	push32(b, 0x00480000);
	frame(b);
	push32(b, 0);
	static const byte hilite[] = {0x00, 0x1e, 0x00, 0x01, 0x00, 0x0a};
	for (uint i = 0; i < sizeof(hilite); i++)
		b.push_back(hilite[i]);
	frame(b);
	const uint rowBytes = 4 * (uint)w;
	static const byte dbr[] = {0x00, 0x9a, 0, 0, 0, 0xff};
	for (uint i = 0; i < sizeof(dbr); i++)
		b.push_back(dbr[i]);
	push16(b, (uint16)(0x8000 | rowBytes));
	frame(b);
	static const byte pm1[] = {0, 0, 0, 4, 0, 0, 0, 0}; // pmVersion, packType 4, packSize
	for (uint i = 0; i < sizeof(pm1); i++)
		b.push_back(pm1[i]);
	push32(b, 0x00480000);
	push32(b, 0x00480000);
	static const byte pm2[] = {0, 0x10, 0, 0x20, 0, 3, 0, 8}; // pixelType, pixelSize, cmpCount, cmpSize
	for (uint i = 0; i < sizeof(pm2); i++)
		b.push_back(pm2[i]);
	for (uint i = 0; i < 12; i++) // planeBytes, pmTable, pmReserved
		b.push_back(0);
	frame(b);
	frame(b);
	b.push_back(0x00);
	b.push_back(0x40);
	const uint pw = pic.width, ph = pic.height;
	for (uint y = 0; y < ph; y++) {
		Bytes row;
		row.resize(3 * pw);
		for (uint x = 0; x < pw; x++)
			for (uint c = 0; c < 3; c++)
				row[c * pw + x] = pic.rgb[(y * pw + x) * 3 + c];
		const Bytes pk = rowBytes < 8 ? row : packBits(row);
		if (rowBytes > 250)
			push16(b, (uint16)pk.size());
		else if (rowBytes >= 8)
			b.push_back((byte)pk.size());
		for (uint i = 0; i < pk.size(); i++)
			b.push_back(pk[i]);
	}
	if (b.size() % 2 == 1)
		b.push_back(0);
	b.push_back(0x00);
	b.push_back(0xff);
	const uint16 n = (uint16)(b.size() & 0xffff);
	b[0] = (byte)(n >> 8);
	b[1] = (byte)n;
	return b;
}

Picture scale(const Picture &pic, uint w, uint h) {
	Picture out;
	out.width = w;
	out.height = h;
	out.rgb.resize(w * h * 3);
	for (uint i = 0; i < out.rgb.size(); i++)
		out.rgb[i] = 0;
	if (pic.width > 0 && pic.height > 0) {
		for (uint y = 0; y < h; y++)
			for (uint x = 0; x < w; x++) {
				const uint sx = x * pic.width / w, sy = y * pic.height / h;
				const uint s = (sy * pic.width + sx) * 3;
				out.rgb[(y * w + x) * 3] = pic.rgb[s];
				out.rgb[(y * w + x) * 3 + 1] = pic.rgb[s + 1];
				out.rgb[(y * w + x) * 3 + 2] = pic.rgb[s + 2];
			}
	}
	return out;
}

} // End of namespace XFiles
