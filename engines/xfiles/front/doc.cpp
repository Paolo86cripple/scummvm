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


#include <math.h>

#include "common/ustr.h"

#include "xfiles/front/doc.h"
#include "xfiles/front/computer.h"
#include "xfiles/front/front.h"
#include "xfiles/io.h"

namespace XFiles {

namespace {

uint16 rd16(const Bytes &d, uint o, bool &ok) {
	if (o + 2 > d.size()) {
		ok = false;
		return 0;
	}
	return (uint16)((d[o] << 8) | d[o + 1]);
}

/** H891: the font's VDMX record for `ppem` (first ratio group for a 1:1 device or any ratio): (yMax, −yMin). GDI (and
 * Wine's freetype backend, load_VDMX) take tmAscent / tmDescent from it when present — Arial 12 ppem: 12 / 3 →
 * tmHeight 15 (R34), not the OS/2 scaling's 11 + 3. */
Opt<Tup2<int32, int32> > vdmxMetrics(const Bytes &data, uint32 ppem) {
	typedef Opt<Tup2<int32, int32> > R;
	bool ok = true;
	const uint n = rd16(data, 4, ok);
	if (!ok)
		return R();
	bool found = false;
	uint off = 0;
	for (uint i = 0; i < n && !found; i++) {
		const uint r = 12 + 16 * i;
		if (r + 4 > data.size())
			continue;
		if (memcmp(&data[r], "VDMX", 4) == 0) {
			if (r + 12 > data.size())
				return R();
			off = ((uint)data[r + 8] << 24) | ((uint)data[r + 9] << 16) | ((uint)data[r + 10] << 8) | data[r + 11];
			found = true;
		}
	}
	if (!found)
		return R();
	const uint ratios = rd16(data, off + 4, ok);
	if (!ok)
		return R();
	for (uint r = 0; r < ratios; r++) {
		const uint rr = off + 6 + 4 * r;
		if (rr + 4 > data.size())
			return R();
		const byte x = data[rr + 1], ys = data[rr + 2], ye = data[rr + 3];
		if (!(x == 0 || (ys <= x && x <= ye)))
			continue; // Windows matches the device ratio 1:1 (or a record for every ratio, xRatio 0)
		const uint g = off + rd16(data, off + 6 + 4 * ratios + 2 * r, ok);
		if (!ok)
			return R();
		const uint recs = rd16(data, g, ok);
		if (!ok)
			return R();
		for (uint k = 0; k < recs; k++) {
			const uint e = g + 4 + 6 * k;
			const uint16 p = rd16(data, e, ok);
			if (!ok)
				return R();
			if ((uint32)p == ppem) {
				const int16 yMax = (int16)rd16(data, e + 2, ok);
				const int16 yMin = (int16)rd16(data, e + 4, ok);
				if (!ok)
					return R();
				return R(Tup2<int32, int32>((int32)yMax, -(int32)yMin));
			}
		}
		return R();
	}
	return R();
}

/** Offset of table `tag` with at least `minLen` bytes (0 = none) — port: skrifa's table access. */
uint tableOf(const Bytes &d, const char *tag, uint minLen) {
	bool ok = true;
	const uint n = rd16(d, 4, ok);
	for (uint i = 0; ok && i < n; i++) {
		const uint r = 12 + 16 * i;
		if (r + 16 > d.size())
			return 0;
		if (memcmp(&d[r], tag, 4) == 0) {
			const uint off = ((uint)d[r + 8] << 24) | ((uint)d[r + 9] << 16) | ((uint)d[r + 10] << 8) | d[r + 11];
			const uint len = ((uint)d[r + 12] << 24) | ((uint)d[r + 13] << 16) | ((uint)d[r + 14] << 8) | d[r + 15];
			if (len < minLen || off + minLen > d.size())
				return 0;
			return off;
		}
	}
	return 0;
}

int32 roundF(float v) { return (int32)(v < 0 ? -floorf(-v + 0.5f) : floorf(v + 0.5f)); }

/** GDI-style metrics: the VDMX record for the ppem if the font has one (H891), else from the OS/2 table: tmAscent =
 * round(usWinAscent × ppem / upem), tmDescent likewise. */
Opt<Tup2<int32, int32> > gdiMetrics(const Bytes &data, float px) {
	typedef Opt<Tup2<int32, int32> > R;
	if (px - floorf(px) == 0.0f) {
		const R m = vdmxMetrics(data, (uint32)px);
		if (m)
			return m;
	}
	const uint head = tableOf(data, "head", 54);
	if (!head)
		return R();
	const uint os2 = tableOf(data, "OS/2", 78);
	if (!os2)
		return R();
	bool ok = true;
	const float upem = (float)rd16(data, head + 18, ok);
	const float s = px / upem;
	const float wa = (float)rd16(data, os2 + 74, ok), wd = (float)rd16(data, os2 + 76, ok);
	return R(Tup2<int32, int32>(roundF(wa * s), roundF(wd * s)));
}

Common::StringArray systemFontFiles(DocFont font) {
	Common::StringArray v;
	switch (font) {
	case kDocFontArial:
		v.push_back("Arial.ttf");
		v.push_back("arial.ttf");
		break;
	case kDocFontCourier:
		v.push_back("Courier New.ttf");
		v.push_back("cour.ttf");
		v.push_back("Courier_New.ttf");
		break;
	case kDocFontSystem:
		v.push_back("Arial Bold.ttf");
		v.push_back("arialbd.ttf");
		v.push_back("Arial.ttf");
		v.push_back("arial.ttf");
		break;
	case kDocFontJrn:
	case kDocFontHcd:
		break;
	}
	return v;
}

/** The game's own font file of `font` (.ttr in the install dir), nullptr for system fonts. */
const char *gameFontFile(DocFont font) {
	switch (font) {
	case kDocFontJrn:
		return "Jrn.ttr";
	case kDocFontHcd:
		return "Hcd.ttr";
	default:
		return nullptr;
	}
}

/** Bytes of the font file: the game's .ttr from the install dir, system fonts from the font directories. */
bool fontBytes(const MediaLib &lib, DocFont font, const Common::Path *alt, Bytes &out) {
	const char *n = gameFontFile(font);
	if (n) {
		const Common::Path *p = alt ? alt : lib.find(n);
		if (!p)
			return false;
		return ioRead(*p, out);
	}
	// the same dirs as the UI faces (text.h): the font dir, the system dirs
	const Common::Array<Common::Path> dirs = fontDirs();
	const Common::StringArray files = systemFontFiles(font);
	for (uint i = 0; i < files.size(); i++)
		for (uint k = 0; k < dirs.size(); k++)
			if (ioRead(pathJoin(dirs[k], files[i]), out))
				return true;
	return false;
}

/** face_from's cache: (font, size, font file) -> the face (null = None) */
Common::HashMap<Common::String, Common::SharedPtr<DocFace> > *g_faceCache = nullptr;

const DocFace *faceFrom(const MediaLib &lib, DocFont font, uint32 size, const Opt<Common::Path> &alt0) {
	// keyed by the font file itself: the RU and the EN data sets' .ttr differ (H1835)
	Opt<Common::Path> alt = alt0;
	if (!alt) {
		const char *n = gameFontFile(font);
		const Common::Path *p = n ? lib.find(n) : nullptr;
		if (p)
			alt = Opt<Common::Path>(*p);
	}
	if (!g_faceCache)
		g_faceCache = new Common::HashMap<Common::String, Common::SharedPtr<DocFace> >();
	const Common::String key = Common::String::format("%d|%u|", (int)font, size) +
	                           (alt ? Common::String("S") + alt->toString() : Common::String("N"));
	if (!g_faceCache->contains(key)) {
		Common::SharedPtr<DocFace> res;
		Bytes data;
		if (fontBytes(lib, font, alt ? &*alt : nullptr, data)) {
			// SYSTEM_FONT: a 16-px cell font (lfHeight > 0 = cell height) — the em is smaller; GUESS 13 px em
			const float px = font == kDocFontSystem ? (float)size * 0.8f : (float)size;
			const Opt<Tup2<int32, int32> > m = gdiMetrics(data, px);
			if (m) {
				TextFace *face = TextFace::fromBytes(data, px);
				if (face) {
					face->ascent = m->first;
					face->proportional = true;
					res.reset(new DocFace());
					res->face.reset(face);
					res->lineH = m->first + m->second;
				}
			}
		}
		(*g_faceCache)[key] = res;
	}
	return (*g_faceCache)[key].get();
}

/** Windows-1251 → Unicode for 0x80..0xbf (0x98 unused); 0xc0..0xff = А..я. */
const uint32 CP1251_HI[64] = {
	0x402, 0x403, 0x201a, 0x453, 0x201e, 0x2026, 0x2020, 0x2021, 0x20ac, 0x2030, 0x409, 0x2039, 0x40a, 0x40c, 0x40b, 0x40f,
	0x452, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x459, 0x203a, 0x45a, 0x45c, 0x45b, 0x45f,
	0xa0, 0x40e, 0x45e, 0x408, 0xa4, 0x490, 0xa6, 0xa7, 0x401, 0xa9, 0x404, 0xab, 0xac, 0xad, 0xae, 0x407,
	0xb0, 0xb1, 0x406, 0x456, 0x491, 0xb5, 0xb6, 0xb7, 0x451, 0x2116, 0x454, 0xbb, 0x458, 0x405, 0x455, 0x457,
};

/** cp1252 bytes 0x80..=0x9f (Windows Latin 1; 0xa0.. = Latin-1) */
const uint32 CP1252_C1[32] = {
	0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
	0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178,
};

Common::String utf8(const Common::U32String &u) { return u.encode(Common::kUtf8); }

Common::Array<Tup2<uint32, uint32> > shownTextItems(const Session &s) {
	Common::Array<Tup2<uint32, uint32> > out;
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
	for (uint li = 0; li < ls.size(); li++)
		for (uint k = 0; k < ls[li].second.size(); k++) {
			const uint32 i = ls[li].second[k].first;
			const Opt<uint32> a = ls[li].second[k].second;
			if (!a || *a == 0 || !contains(s.r.active, *a))
				continue;
			// the FBI computer's item texts carry their own style (H574, computer.h)
			if (computerHandles(s, i))
				continue;
			const Opt<Clip> c = s.lib.resolve(*s.r.w.h, *a);
			if (!c)
				continue;
			const Common::String e = c->ext();
			if (e != "xtx" && e != "txt")
				continue;
			out.push_back(Tup2<uint32, uint32>(i, *a));
		}
	return out;
}

/** The item's region rect (x1, y1, x2, y2), screen pixels. */
Opt<Arr<int32, 4> > itemRegion(const Session &s, uint32 item) {
	const Opt<Record> r = s.r.w.h->read(Cls::INTERFACE_ITEM, item);
	if (!r)
		return Opt<Arr<int32, 4> >();
	const Value *v = r->field("region");
	if (!v || v->tag != Value::kRegionv)
		return Opt<Arr<int32, 4> >();
	return Opt<Arr<int32, 4> >(Arr<int32, 4>{v->rect[0], v->rect[1], v->rect[2], v->rect[3]});
}

} // End of anonymous namespace

DocStyle itemStyle(uint32 item) {
	switch (item) {
	case 0xb522:
	case 0xb523:
		return JOURNAL;
	case 0x13be4:
	case 0x13be5:
		return BIBLE;
	default:
		return DOC_DEFAULT;
	}
}

const DocFace *docFace(const MediaLib &lib, DocFont font, uint32 size) {
	return faceFrom(lib, font, size, Opt<Common::Path>());
}

const DocFace *faceLang(const Session &s, DocFont font, uint32 size) {
	Opt<Common::Path> alt;
	const Common::SharedPtr<EnData> en = s.overlay(s.gameLang);
	const char *n = gameFontFile(font);
	if (en && n) {
		const Common::Path *p = en->index.find(n);
		if (p)
			alt = Opt<Common::Path>(*p);
	}
	return faceFrom(s.lib, font, size, alt);
}

void docFacesFree() {
	delete g_faceCache;
	g_faceCache = nullptr;
}

Common::String decodeCp1251(Slice<byte> b) {
	Common::U32String u;
	for (uint i = 0; i < b.size(); i++) {
		const byte c = b[i];
		if (c <= 0x7f)
			u += (Common::u32char_type_t)c;
		else if (c <= 0xbf)
			u += (Common::u32char_type_t)CP1251_HI[c - 0x80];
		else
			u += (Common::u32char_type_t)(0x410 + (uint32)(c - 0xc0));
	}
	return utf8(u);
}

Common::String decodeCp1252(Slice<byte> b) {
	Common::U32String u;
	for (uint i = 0; i < b.size(); i++) {
		const byte c = b[i];
		if (c >= 0x80 && c < 0xa0)
			u += (Common::u32char_type_t)CP1252_C1[c - 0x80];
		else
			u += (Common::u32char_type_t)c;
	}
	return utf8(u);
}

Common::String decodeText(Slice<byte> b, GameLang lang) {
	switch (lang) {
	case kLangRu:
		return decodeCp1251(b);
	case kLangEn:
	case kLangDe:
	case kLangFr:
	default:
		return decodeCp1252(b);
	}
}

Opt<Common::String> xtxText(const MediaLib &lib, const Hdb &h, uint32 asset) {
	const Opt<Clip> clip = lib.resolve(h, asset);
	if (!clip)
		return Opt<Common::String>();
	const Common::String e = clip->ext();
	if (e != "xtx" && e != "txt")
		return Opt<Common::String>();
	Bytes b;
	if (!ioRead(clip->file, b))
		return Opt<Common::String>();
	return Opt<Common::String>(decodeText(Slice<byte>(b), dataLang(h, lib.dir)));
}

Opt<Common::String> xtxTextLang(const Session &s, uint32 asset) {
	const Opt<Clip> clip = s.lib.resolve(*s.r.w.h, asset);
	if (!clip)
		return Opt<Common::String>();
	const Common::String e = clip->ext();
	if (e != "xtx" && e != "txt")
		return Opt<Common::String>();
	Bytes b;
	if (!ioRead(s.langFile(*clip, s.gameLang), b))
		return Opt<Common::String>();
	return Opt<Common::String>(decodeText(Slice<byte>(b), s.fileLang(s.gameLang)));
}

Common::StringArray docLayout(const Common::String &text, int32 width, FnRef<int32(const Common::String &)> measure) {
	Common::StringArray out;
	const Common::U32String chars = text.decode(Common::kUtf8);
	uint i = 0;
	const uint n = chars.size();
	// paragraphs
	Common::Array<Common::U32String> paras;
	Common::U32String cur;
	while (i < n) {
		const uint32 c = chars[i];
		if (c == '\r' || c == '\n') {
			paras.push_back(cur);
			cur.clear();
			const uint32 pair = c == '\r' ? '\n' : '\r';
			i += (i + 1 < n && (uint32)chars[i + 1] == pair) ? 2 : 1;
		} else {
			cur += (Common::u32char_type_t)c;
			i += 1;
		}
	}
	if (!cur.empty())
		paras.push_back(cur);
	for (uint pi = 0; pi < paras.size(); pi++) {
		const Common::U32String &pc = paras[pi];
		const uint len = pc.size();
		uint s = 0;
		if (len == 0) {
			out.push_back(Common::String());
			continue;
		}
		while (s < len) {
			// the longest prefix that fits
			uint fit = s;
			while (fit < len && measure(utf8(Common::U32String(pc.c_str() + s, fit + 1 - s))) <= width)
				fit += 1;
			if (fit == len) {
				out.push_back(utf8(Common::U32String(pc.c_str() + s, len - s)));
				break;
			}
			// break at the last space within [s, fit]: the char that does not fit may itself be the space
			Opt<uint> brk;
			for (uint k = fit + 1; k-- > s;)
				if (pc[k] == ' ' && k > s) {
					brk = Opt<uint>(k);
					break;
				}
			uint end, next;
			if (brk) {
				uint e = *brk;
				while (e > s && pc[e - 1] == ' ')
					e -= 1;
				end = e;
				next = *brk;
			} else {
				// the word does not fit: keep it whole up to the next space
				uint e = len;
				for (uint k = fit; k < len; k++)
					if (pc[k] == ' ') {
						e = k;
						break;
					}
				end = e;
				next = e;
			}
			out.push_back(utf8(Common::U32String(pc.c_str() + s, end - s)));
			uint k = next;
			while (k < len && pc[k] == ' ')
				k += 1;
			s = k;
		}
	}
	return out;
}

Common::StringArray docDrawText(Bytes &fb, const DocFace &f, Arr<int32, 4> rect, const Common::String &text,
                                const DocStyle &style) {
	const int32 w = rect[2] - rect[0];
	const TextFace &face = *f.face;
	const Common::StringArray lines = docLayout(text, w, [&](const Common::String &s) { return face.width(s); });
	// the glyphs go to a scratch frame (marker colours), then the pixels inside the rect are copied: DrawText clips
	Bytes scratch;
	scratch.resize(SCREEN_W * SCREEN_H * 3);
	const Arr<byte, 3> TEXT = {255, 0, 0};
	const Arr<byte, 3> SHADOW = {0, 255, 0};
	const Arr<byte, 3> passes[2] = {SHADOW, TEXT};
	for (uint pi = 0; pi < 2; pi++) {
		const Arr<byte, 3> pass = passes[pi];
		if (pass == SHADOW && !style.shadow)
			continue;
		const int32 d = pass == SHADOW ? 1 : 0;
		for (uint i = 0; i < lines.size(); i++) {
			const int32 top = rect[1] + (int32)i * f.lineH;
			if (top >= rect[3])
				break;
			const int32 lw = face.width(lines[i]);
			int32 x;
			switch (style.align) {
			case kAlignLeft:
				x = rect[0];
				break;
			case kAlignRight:
				x = rect[2] - lw;
				break;
			case kAlignCenter:
			default:
				x = rect[0] + (w - lw) / 2;
				break;
			}
			face.draw(scratch, x + d, top + d, lines[i], pass);
		}
	}
	for (int32 y = MAX<int32>(rect[1], 0); y < MIN<int32>(rect[3], SCREEN_H); y++)
		for (int32 x = MAX<int32>(rect[0], 0); x < MIN<int32>(rect[2], SCREEN_W); x++) {
			const uint o = ((uint)y * SCREEN_W + (uint)x) * 3;
			const Arr<byte, 3> px = {scratch[o], scratch[o + 1], scratch[o + 2]};
			if (px == TEXT) {
				fb[o] = style.colour[0];
				fb[o + 1] = style.colour[1];
				fb[o + 2] = style.colour[2];
			} else if (px == SHADOW) {
				fb[o] = 0;
				fb[o + 1] = 0;
				fb[o + 2] = 0;
			}
		}
	return lines;
}

Common::Array<Tup2<uint32, uint32> > shownDocuments(const Session &s) {
	const Common::Array<Tup2<uint32, uint32> > all = shownTextItems(s);
	Common::Array<Tup2<uint32, uint32> > out;
	for (uint k = 0; k < all.size(); k++) {
		const uint32 asset = all[k].second;
		bool seen = false;
		for (uint j = 0; j < out.size(); j++)
			if (out[j].second == asset)
				seen = true;
		if (seen)
			continue;
		Opt<Tup2<uint32, uint32> > paged;
		for (uint j = 0; j < all.size(); j++)
			if (all[j].second == asset && !(itemStyle(all[j].first) == DOC_DEFAULT)) {
				paged = Opt<Tup2<uint32, uint32> >(all[j]);
				break;
			}
		out.push_back(paged.unwrapOr(all[k]));
	}
	return out;
}

void drawDocuments(Session &s, Bytes &fb) {
	const Common::Array<Tup2<uint32, uint32> > docs = shownDocuments(s);
	for (uint k = 0; k < docs.size(); k++) {
		const uint32 item = docs[k].first, asset = docs[k].second;
		const Opt<Arr<int32, 4> > rect = itemRegion(s, item);
		if (!rect)
			continue;
		const Opt<Common::String> text = xtxTextLang(s, asset);
		if (!text)
			continue;
		const DocStyle style = itemStyle(item);
		const DocFace *f = faceLang(s, style.font, style.size);
		if (!f)
			continue;
		docDrawText(fb, *f, *rect, *text, style);
	}
}

} // End of namespace XFiles
