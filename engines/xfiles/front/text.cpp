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


// FreeType includes setjmp declarations in its public headers.
#define FORBIDDEN_SYMBOL_EXCEPTION_setjmp
#define FORBIDDEN_SYMBOL_EXCEPTION_longjmp

#include <math.h>

#include "common/ustr.h"
#include "graphics/fonts/freetype.h"

#include "xfiles/front/text.h"
#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/io.h"

namespace XFiles {

namespace {

/** The web front's font dir (Rust `WEB_FONT_DIR`, a OnceLock: the first set wins). */
Common::Path g_fontDir;
bool g_fontDirSet = false;

const TextFace *g_courier12 = nullptr;
bool g_courier12Init = false;
const TextFace *g_courier15Bold = nullptr;
bool g_courier15BoldInit = false;
const TextFace *g_arial12 = nullptr;
bool g_arial12Init = false;

// ---- port: the few sfnt tables Shiloh reads through skrifa (charmap, hmtx advances, line metrics) ----

uint16 be16(const Bytes &d, uint o) { return o + 2 <= d.size() ? (uint16)((d[o] << 8) | d[o + 1]) : 0; }
uint32 be32(const Bytes &d, uint o) {
	return o + 4 <= d.size() ? ((uint32)d[o] << 24) | ((uint32)d[o + 1] << 16) | ((uint32)d[o + 2] << 8) | d[o + 3] : 0;
}

/** Offset of table `tag` in the font file (0 = none). */
uint32 sfntTable(const Bytes &d, const char *tag) {
	const uint n = be16(d, 4);
	for (uint i = 0; i < n; i++) {
		const uint r = 12 + 16 * i;
		if (r + 16 > d.size())
			break;
		if (memcmp(&d[r], tag, 4) == 0) {
			const uint32 off = be32(d, r + 8);
			return off < d.size() ? off : 0;
		}
	}
	return 0;
}

/** skrifa's charmap: the glyph of `ch` from the best cmap subtable (symbol, else Unicode full / BMP); 0 = none. */
uint32 cmapLookup(const Bytes &d, uint32 ch) {
	const uint32 cmap = sfntTable(d, "cmap");
	if (!cmap)
		return 0;
	const uint n = be16(d, cmap + 2);
	uint32 sym = 0, full = 0, bmp = 0;
	for (uint i = 0; i < n; i++) {
		const uint r = cmap + 4 + 8 * i;
		const uint16 pid = be16(d, r), eid = be16(d, r + 2);
		const uint32 off = cmap + be32(d, r + 4);
		const uint16 fmt = be16(d, off);
		if (fmt != 4 && fmt != 12)
			continue;
		if (pid == 3 && eid == 0) {
			if (!sym)
				sym = off;
		} else if ((pid == 0 && (eid == 4 || eid == 6)) || (pid == 3 && eid == 10)) {
			if (!full && fmt == 12)
				full = off;
		} else if (pid == 0 || (pid == 3 && eid == 1)) {
			if (!bmp)
				bmp = off;
		}
	}
	uint32 st = sym ? sym : (full ? full : bmp);
	if (!st)
		return 0;
	if (be16(d, st) == 12) {
		const uint32 groups = be32(d, st + 12);
		for (uint32 i = 0; i < groups; i++) {
			const uint g = st + 16 + 12 * i;
			const uint32 a = be32(d, g), b = be32(d, g + 4);
			if (ch >= a && ch <= b)
				return be32(d, g + 8) + (ch - a);
		}
		return 0;
	}
	// format 4 (a symbol subtable: the code in the PUA, 0xf000 + code, then the code itself)
	if (ch > 0xffff)
		return 0;
	uint32 code = ch;
	if (sym && ch <= 0xff)
		code = 0xf000 + ch;
	const uint segX2 = be16(d, st + 6);
	const uint ends = st + 14, starts = ends + segX2 + 2, deltas = starts + segX2, ranges = deltas + segX2;
	for (int pass = 0; pass < 2; pass++) {
		for (uint s = 0; s < segX2; s += 2) {
			const uint16 end = be16(d, ends + s);
			if (code > end)
				continue;
			const uint16 start = be16(d, starts + s);
			if (code < start)
				break;
			const uint16 delta = be16(d, deltas + s), ro = be16(d, ranges + s);
			if (ro == 0)
				return (uint16)(code + delta);
			const uint gi = ranges + s + ro + 2 * (code - start);
			const uint16 g = be16(d, gi);
			return g ? (uint16)(g + delta) : 0;
		}
		if (!(sym && ch <= 0xff && code != ch))
			break;
		code = ch; // the symbol font's code itself
	}
	return 0;
}

/** skrifa's GlyphMetrics::advance_width at `px` (FreeType's fixed-point scaling, in pixels); None past the glyphs. */
Opt<float> advanceWidth(const Bytes &d, uint32 gid, float px) {
	const uint32 head = sfntTable(d, "head"), hhea = sfntTable(d, "hhea"), hmtx = sfntTable(d, "hmtx"),
	             maxp = sfntTable(d, "maxp");
	if (!head || !hhea || !hmtx)
		return Opt<float>();
	const uint32 glyphs = maxp ? be16(d, maxp + 4) : 0;
	if (gid >= glyphs)
		return Opt<float>();
	const uint16 upem = be16(d, head + 18);
	const uint nm = be16(d, hhea + 34);
	if (nm == 0 || upem == 0)
		return Opt<float>(0.0f);
	const int32 adv = be16(d, hmtx + 4 * (gid < nm ? gid : nm - 1));
	// Fixed::from_bits(ppem * 64) / Fixed::from_bits(upem), then mul_div(value, 64) (FreeType's metric scaling)
	const uint64 px64 = (uint64)(int32)(px * 64.0f);
	const uint64 scale = ((px64 << 16) + (upem >> 1)) / upem;
	const uint64 v = (scale * (uint64)adv + 32) / 64;
	return Opt<float>((float)((double)(int32)v / 65536.0));
}

/** skrifa's Metrics::ascent at `px` (OS/2 typo metrics with USE_TYPO_METRICS, else hhea, else OS/2). */
float fontAscent(const Bytes &d, float px) {
	const uint32 head = sfntTable(d, "head"), hhea = sfntTable(d, "hhea"), os2 = sfntTable(d, "OS/2");
	const uint16 upem = head ? be16(d, head + 18) : 0;
	const float scale = upem ? px / (float)upem : 1.0f;
	if (os2 && (be16(d, os2 + 62) & 0x80))
		return (float)(int16)be16(d, os2 + 68) * scale;
	float asc = 0.0f, desc = 0.0f;
	if (hhea) {
		asc = (float)(int16)be16(d, hhea + 4) * scale;
		desc = (float)(int16)be16(d, hhea + 6) * scale;
	}
	if (asc == 0.0f && desc == 0.0f && os2) {
		const int16 ta = (int16)be16(d, os2 + 68), td = (int16)be16(d, os2 + 70);
		if (ta != 0 || td != 0)
			asc = (float)ta * scale;
		else
			asc = (float)be16(d, os2 + 74) * scale;
	}
	return asc;
}

/** Rust `f32::round` (half away from zero) then `as i32`. */
int32 roundI(float v) { return (int32)(v < 0 ? -floorf(-v + 0.5f) : floorf(v + 0.5f)); }

Common::U32String chars(const Common::String &s) { return s.decode(Common::kUtf8); }

/** The FreeType library the faces share (created with the first face, freed with the last). */
FT_Library g_ftLib = nullptr;
uint g_ftFaces = 0;

/** A 2-D point of a flattened outline (pixel units, y up) */
struct Pt {
	float x, y;
	Pt() : x(0), y(0) {}
	Pt(float x_, float y_) : x(x_), y(y_) {}
};

/** Outline pen collecting flattened contours (pixel units, y up) */
struct Poly {
	Common::Array<Common::Array<Pt> > contours;

	Pt last() const {
		if (contours.empty() || contours.back().empty())
			return Pt(0.0f, 0.0f);
		return contours.back().back();
	}
	void moveTo(float x, float y) {
		contours.push_back(Common::Array<Pt>());
		contours.back().push_back(Pt(x, y));
	}
	void lineTo(float x, float y) {
		if (!contours.empty())
			contours.back().push_back(Pt(x, y));
	}
	void quadTo(float cx, float cy, float x, float y) {
		const Pt p0 = last();
		for (int i = 1; i <= 8; i++) {
			const float t = (float)i / 8.0f;
			const float u = 1.0f - t;
			lineTo(u * u * p0.x + 2.0f * u * t * cx + t * t * x, u * u * p0.y + 2.0f * u * t * cy + t * t * y);
		}
	}
	void curveTo(float c0x, float c0y, float c1x, float c1y, float x, float y) {
		const Pt p0 = last();
		for (int i = 1; i <= 12; i++) {
			const float t = (float)i / 12.0f;
			const float u = 1.0f - t;
			const float a = u * u * u, b = 3.0f * u * u * t, c = 3.0f * u * t * t, d = t * t * t;
			lineTo(a * p0.x + b * c0x + c * c1x + d * x, a * p0.y + b * c0y + c * c1y + d * y);
		}
	}
};

/** Non-zero winding at point (px, py) (the TrueType fill rule), every contour closed */
int32 winding(const Poly &p, float px, float py) {
	int32 w = 0;
	for (uint k = 0; k < p.contours.size(); k++) {
		const Common::Array<Pt> &c = p.contours[k];
		for (uint i = 0; i < c.size(); i++) {
			const Pt a = c[i], b = c[(i + 1) % c.size()];
			if ((a.y <= py) != (b.y <= py)) {
				const float x = a.x + (py - a.y) / (b.y - a.y) * (b.x - a.x);
				if (x > px)
					w += b.y > a.y ? 1 : -1;
			}
		}
	}
	return w;
}

/** Port: the hinted FT_Outline into the pen, as FT_Outline_Decompose walks it (skrifa draws its hinted outline into
 * the pen the same way: implied on-curve midpoints between two off-curve points). False on a malformed outline. */
bool decompose(const FT_Outline &o, Poly &pen) {
	const float k = 1.0f / 64.0f;
	int first = 0;
	for (int n = 0; n < o.n_contours; n++) {
		const int last = o.contours[n];
		if (last < first || last >= o.n_points)
			return false;
		Pt vStart(o.points[first].x * k, o.points[first].y * k);
		const Pt vLast(o.points[last].x * k, o.points[last].y * k);
		int limit = last;
		int point = first;
		int tag = FT_CURVE_TAG(o.tags[first]);
		if (tag == FT_CURVE_TAG_CUBIC)
			return false;
		if (tag == FT_CURVE_TAG_CONIC) {
			if (FT_CURVE_TAG(o.tags[last]) == FT_CURVE_TAG_ON) {
				vStart = vLast;
				limit--;
			} else {
				vStart = Pt((vStart.x + vLast.x) / 2.0f, (vStart.y + vLast.y) / 2.0f);
			}
			point--;
		}
		pen.moveTo(vStart.x, vStart.y);
		bool closed = false;
		while (point < limit && !closed) {
			point++;
			tag = FT_CURVE_TAG(o.tags[point]);
			const Pt v(o.points[point].x * k, o.points[point].y * k);
			if (tag == FT_CURVE_TAG_ON) {
				pen.lineTo(v.x, v.y);
			} else if (tag == FT_CURVE_TAG_CONIC) {
				Pt ctl = v;
				for (;;) {
					if (point < limit) {
						point++;
						tag = FT_CURVE_TAG(o.tags[point]);
						const Pt w(o.points[point].x * k, o.points[point].y * k);
						if (tag == FT_CURVE_TAG_ON) {
							pen.quadTo(ctl.x, ctl.y, w.x, w.y);
							break;
						}
						if (tag != FT_CURVE_TAG_CONIC)
							return false;
						const Pt mid((ctl.x + w.x) / 2.0f, (ctl.y + w.y) / 2.0f);
						pen.quadTo(ctl.x, ctl.y, mid.x, mid.y);
						ctl = w;
						continue;
					}
					pen.quadTo(ctl.x, ctl.y, vStart.x, vStart.y);
					closed = true;
					break;
				}
			} else {
				if (point + 1 > limit || FT_CURVE_TAG(o.tags[point + 1]) != FT_CURVE_TAG_CUBIC)
					return false;
				const Pt c1(o.points[point + 1].x * k, o.points[point + 1].y * k);
				point += 2;
				if (point <= limit) {
					const Pt w(o.points[point].x * k, o.points[point].y * k);
					pen.curveTo(v.x, v.y, c1.x, c1.y, w.x, w.y);
				} else {
					pen.curveTo(v.x, v.y, c1.x, c1.y, vStart.x, vStart.y);
					closed = true;
				}
			}
		}
		if (!closed)
			pen.lineTo(vStart.x, vStart.y);
		first = last + 1;
	}
	return true;
}

} // End of anonymous namespace

void setFontDir(const Common::Path &dir) {
	if (!g_fontDirSet) {
		g_fontDir = dir;
		g_fontDirSet = true;
	}
}

Common::Array<Common::Path> fontDirs() {
	Common::Array<Common::Path> v;
	// Rust: XF_FONT_DIR first (no getenv in ScummVM engines)
	if (g_fontDirSet)
		v.push_back(g_fontDir);
	v.push_back(Common::Path("/System/Library/Fonts/Supplemental", '/'));
	v.push_back(Common::Path("/Library/Fonts", '/'));
	v.push_back(Common::Path("/usr/share/fonts/truetype/msttcorefonts", '/'));
	v.push_back(Common::Path("C:\\Windows\\Fonts", '\\'));
	return v;
}

TextFace::TextFace() : advance(0), ascent(0), proportional(false), _ftFace(nullptr), _px(0) {}

TextFace::~TextFace() {
	if (_ftFace) {
		Graphics::FreeType::Done_Face((FT_Face)_ftFace);
		_ftFace = nullptr;
		if (--g_ftFaces == 0) {
			Graphics::FreeType::Done_FreeType(g_ftLib);
			g_ftLib = nullptr;
		}
	}
}

TextFace *TextFace::load(const Common::StringArray &files, float px) {
	const Common::Array<Common::Path> dirs = fontDirs();
	for (uint i = 0; i < files.size(); i++)
		for (uint k = 0; k < dirs.size(); k++) {
			Bytes data;
			if (ioRead(pathJoin(dirs[k], files[i]), data))
				return fromBytes(data, px);
		}
	return nullptr;
}

TextFace *TextFace::fromBytes(const Bytes &data, float px) {
	if (data.empty())
		return nullptr;
	if (!g_ftLib && Graphics::FreeType::Init_FreeType(&g_ftLib)) {
		g_ftLib = nullptr;
		return nullptr;
	}
	TextFace *f = new TextFace();
	f->_data = data;
	f->_px = px;
	FT_Face face = nullptr;
	if (Graphics::FreeType::New_Memory_Face(g_ftLib, f->_data.data(), (FT_Long)f->_data.size(), 0, &face)) {
		delete f;
		if (g_ftFaces == 0) {
			Graphics::FreeType::Done_FreeType(g_ftLib);
			g_ftLib = nullptr;
		}
		return nullptr;
	}
	f->_ftFace = face;
	g_ftFaces++;
	// Rust: Size::new(px) — the ppem in 26.6 (skrifa's fixed scale truncates px × 64 the same way)
	FT_Size_RequestRec req;
	req.type = FT_SIZE_REQUEST_TYPE_NOMINAL;
	req.width = (FT_Long)(px * 64.0f);
	req.height = (FT_Long)(px * 64.0f);
	req.horiResolution = 0;
	req.vertResolution = 0;
	if (Graphics::FreeType::Request_Size(face, &req)) {
		delete f;
		return nullptr;
	}
	const uint32 m = cmapLookup(f->_data, 'M');
	if (!m) {
		delete f;
		return nullptr;
	}
	f->advance = roundI(advanceWidth(f->_data, m, px).unwrapOr(px * 0.6f));
	f->ascent = roundI(fontAscent(f->_data, px));
	f->proportional = false;
	return f;
}

TextFace::Glyph TextFace::glyph(uint32 ch) const {
	const uint32 gid = cmapLookup(_data, ch);
	if (!gid)
		return Glyph();
	Glyph g;
	g.adv = roundI(advanceWidth(_data, gid, _px).unwrapOr(0.0f));
	// Rust: the outline drawn hinted (Target::Mono), else unhinted when there is no hinting instance
	FT_Face face = (FT_Face)_ftFace;
	Poly poly;
	bool ok = !Graphics::FreeType::Load_Glyph(face, gid, FT_LOAD_TARGET_MONO | FT_LOAD_NO_BITMAP) ||
	          !Graphics::FreeType::Load_Glyph(face, gid, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
	if (ok)
		ok = face->glyph->format == FT_GLYPH_FORMAT_OUTLINE && decompose(face->glyph->outline, poly);
	if (!ok || poly.contours.empty())
		return g;
	float x0 = 3.402823466e+38f, y0 = 3.402823466e+38f, x1 = -3.402823466e+38f, y1 = -3.402823466e+38f;
	for (uint k = 0; k < poly.contours.size(); k++)
		for (uint i = 0; i < poly.contours[k].size(); i++) {
			const Pt &p = poly.contours[k][i];
			x0 = MIN(x0, p.x);
			y0 = MIN(y0, p.y);
			x1 = MAX(x1, p.x);
			y1 = MAX(y1, p.y);
		}
	const int32 gx0 = (int32)floorf(x0), gx1 = (int32)ceilf(x1);
	const int32 gy0 = (int32)floorf(y0), gy1 = (int32)ceilf(y1);
	const uint w = (uint)MAX<int32>(gx1 - gx0, 0), h = (uint)MAX<int32>(gy1 - gy0, 0);
	g.bits.resize(w * h);
	for (uint row = 0; row < h; row++) {
		// row 0 = the top pixel row (y up in font space)
		const float cy = (float)(gy1 - (int32)row) - 0.5f;
		for (uint col = 0; col < w; col++) {
			const float cx = (float)(gx0 + (int32)col) + 0.5f;
			g.bits[row * w + col] = winding(poly, cx, cy) != 0;
		}
	}
	g.x = gx0;
	g.top = gy1;
	g.w = w;
	g.h = h;
	return g;
}

int32 TextFace::draw(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c) const {
	return drawClip(fb, x, top, s, c, 0x7fffffff);
}

int32 TextFace::drawClip(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 bottom) const {
	return drawClipRect(fb, x, top, s, c, 0x7fffffff, bottom);
}

int32 TextFace::drawClipRect(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 right,
                             int32 bottom) const {
	return drawClipBox(fb, x, top, s, c, (int32)(-0x7fffffff - 1), right, bottom);
}

int32 TextFace::drawClipBox(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 clipTop,
                            int32 right, int32 bottom) const {
	const int32 base = top + ascent;
	const Common::U32String u = chars(s);
	for (uint k = 0; k < u.size(); k++) {
		const uint32 ch = u[k];
		if (!_glyphs.contains(ch))
			_glyphs[ch] = glyph(ch);
		const Glyph &gl = _glyphs[ch];
		const int32 gx = x + gl.x, gy = base - gl.top;
		for (uint row = 0; row < gl.h; row++)
			for (uint col = 0; col < gl.w; col++)
				if (gl.bits[row * gl.w + col]) {
					const int32 px = gx + (int32)col, py = gy + (int32)row;
					if (py < bottom && px < right && py >= clipTop)
						fill(fb, px, py, px + 1, py + 1, c);
				}
		x += proportional ? gl.adv : advance;
	}
	return x;
}

int32 TextFace::width(const Common::String &s) const {
	const Common::U32String u = chars(s);
	if (!proportional)
		return (int32)u.size() * advance;
	int32 w = 0;
	for (uint k = 0; k < u.size(); k++) {
		const uint32 ch = u[k];
		if (!_glyphs.contains(ch))
			_glyphs[ch] = glyph(ch);
		w += _glyphs[ch].adv;
	}
	return w;
}

namespace {

Common::StringArray strs(const char *a, const char *b, const char *c) {
	Common::StringArray v;
	v.push_back(a);
	v.push_back(b);
	if (c)
		v.push_back(c);
	return v;
}

} // End of anonymous namespace

const TextFace *courier12() {
	if (!g_courier12Init) {
		g_courier12Init = true;
		TextFace *f = TextFace::load(strs("Courier New.ttf", "cour.ttf", "Courier_New.ttf"), 12.0f);
		if (f)
			f->ascent = COURIER12_BASELINE;
		g_courier12 = f;
	}
	return g_courier12;
}

int32 drawCourier(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c) {
	return drawCourierClip(fb, x, top, s, c, 0x7fffffff);
}

int32 drawCourierClip(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 bottom) {
	const TextFace *f = courier12();
	if (f)
		return f->drawClip(fb, x, top, s, c, bottom);
	const Common::U32String u = chars(s);
	if (top + 12 <= bottom)
		for (uint i = 0; i < u.size(); i++)
			fontText(fb, x + (int32)i * 7, top + 2, Common::U32String(u.c_str() + i, 1).encode(Common::kUtf8), c);
	return x + (int32)u.size() * 7;
}

int32 drawCourierClipRows(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 clipTop,
                          int32 bottom) {
	const TextFace *f = courier12();
	if (f)
		return f->drawClipBox(fb, x, top, s, c, clipTop, 0x7fffffff, bottom);
	if (top >= clipTop)
		return drawCourierClip(fb, x, top, s, c, bottom);
	return x + (int32)chars(s).size() * 7;
}

const TextFace *courier15Bold() {
	if (!g_courier15BoldInit) {
		g_courier15BoldInit = true;
		TextFace *f = TextFace::load(strs("Courier New Bold.ttf", "courbd.ttf", "Courier_New_Bold.ttf"), 15.0f);
		if (f)
			f->ascent = 12;
		g_courier15Bold = f;
	}
	return g_courier15Bold;
}

const TextFace *arial12() {
	if (!g_arial12Init) {
		g_arial12Init = true;
		TextFace *f = TextFace::load(strs("Arial.ttf", "arial.ttf", nullptr), 12.0f);
		if (f)
			f->proportional = true;
		g_arial12 = f;
	}
	return g_arial12;
}

void textFacesFree() {
	delete g_courier12;
	delete g_courier15Bold;
	delete g_arial12;
	g_courier12 = g_courier15Bold = g_arial12 = nullptr;
	g_courier12Init = g_courier15BoldInit = g_arial12Init = false;
}

} // End of namespace XFiles
