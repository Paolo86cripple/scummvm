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

#include "xfiles/front/computer.h"
#include "xfiles/front/cursor.h"
#include "xfiles/front/doc.h"
#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/front/text.h"
#include "xfiles/io.h"

namespace XFiles {

namespace {

/** face()'s cache: (Arial, bold, size) -> the face (null = None) */
Common::HashMap<uint32, TextFace *> *g_faces = nullptr;
/** fileText()'s cache: (asset, game language) -> the text */
Common::HashMap<uint64, Opt<Common::String>, Hash64> *g_fileTexts = nullptr;

/** A face of `style` (Courier New / Arial Bold at its size), loaded once per (face, bold, size) */
const TextFace *face(const Style &st) {
	const bool arial = st.face == kFaceArial;
	const uint32 key = ((uint32)arial << 9) | ((uint32)st.bold << 8) | st.size;
	if (!g_faces)
		g_faces = new Common::HashMap<uint32, TextFace *>();
	if (!g_faces->contains(key)) {
		Common::StringArray files;
		if (arial && st.bold) {
			files.push_back("Arial Bold.ttf");
			files.push_back("arialbd.ttf");
		} else if (arial) {
			files.push_back("Arial.ttf");
			files.push_back("arial.ttf");
		} else if (st.bold) {
			files.push_back("Courier New Bold.ttf");
			files.push_back("courbd.ttf");
		} else {
			files.push_back("Courier New.ttf");
			files.push_back("cour.ttf");
			files.push_back("Courier_New.ttf");
		}
		TextFace *f = TextFace::load(files, (float)st.size);
		if (f)
			f->proportional = arial;
		(*g_faces)[key] = f;
	}
	return (*g_faces)[key];
}

int32 roundF(float v) { return (int32)(v < 0 ? -floorf(-v + 0.5f) : floorf(v + 0.5f)); }

/** Line height of a face at `size` px: GDI tmAscent + tmDescent (Courier New 1705 + 615, Arial 1854 + 434 units of
 * 2048) */
int32 lineH(const Style &st) {
	const float a = st.face == kFaceArial ? 1854.0f : 1705.0f;
	const float d = st.face == kFaceArial ? 434.0f : 615.0f;
	const float s = (float)st.size / 2048.0f;
	return roundF(a * s) + roundF(d * s);
}

uint charCount(const Common::String &t) { return t.decode(Common::kUtf8).size(); }

int32 width(const TextFace *f, const Style &st, const Common::String &t) {
	if (f)
		return f->width(t);
	return (int32)charCount(t) * ((int32)st.size * 6 / 10);
}

/** Rust `str::split(sep)` (empty pieces kept) */
Common::StringArray split(const Common::String &s, char sep) {
	Common::StringArray out;
	Common::String cur;
	for (uint i = 0; i < s.size(); i++) {
		if (s[i] == sep) {
			out.push_back(cur);
			cur.clear();
		} else {
			cur += s[i];
		}
	}
	out.push_back(cur);
	return out;
}

/** Rust `char::is_whitespace` (Unicode White_Space) */
bool isWhitespace(uint32 c) {
	return (c >= 0x9 && c <= 0xd) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
	       c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

/** Rust `l.trim().is_empty()` */
bool isBlank(const Common::String &s) {
	const Common::U32String u = s.decode(Common::kUtf8);
	for (uint i = 0; i < u.size(); i++)
		if (!isWhitespace(u[i]))
			return false;
	return true;
}

Common::String srcText(const Session &s, const Src &src) {
	switch (src.tag) {
	case Src::kSrcStr:
		return src.str;
	case Src::kSrcAsset:
		return computerAssetText(s, src.asset).unwrapOr(Common::String());
	case Src::kSrcMailLine: {
		const Common::String t = computerAssetText(s, src.asset).unwrapOr(Common::String());
		const Tup3<Common::String, Common::String, Common::String> h = mailHeader(t);
		return src.line == 0 ? h.first : h.second;
	}
	case Src::kSrcNotes:
	default: {
		// H797: one scroller entry per note (GUESS: entries separated by a line break)
		Common::String out;
		bool any = false;
		for (uint i = 0; i < src.notes.size(); i++) {
			const Opt<Common::String> t = computerAssetText(s, src.notes[i]);
			if (!t)
				continue;
			if (any)
				out += "\n";
			out += *t;
			any = true;
		}
		return out;
	}
	}
}

/** The item's region, or where a RelocateIFace moved it (H179; H2401: the ING record's labels in French over RU data) */
Opt<Arr<int32, 4> > itemRect(const Session &s, uint32 item) {
	if (s.r.w.px.itemRects.contains(item)) {
		const Arr<int16, 4> r = s.r.w.px.itemRects[item];
		return Opt<Arr<int32, 4> >(Arr<int32, 4>{r[0], r[1], r[2], r[3]});
	}
	const Opt<Record> rec = s.r.w.h->read(Cls::INTERFACE_ITEM, item);
	if (!rec)
		return Opt<Arr<int32, 4> >();
	const Value *v = rec->field("region");
	if (!v || v->tag != Value::kRegionv)
		return Opt<Arr<int32, 4> >();
	return Opt<Arr<int32, 4> >(Arr<int32, 4>{v->rect[0], v->rect[1], v->rect[2], v->rect[3]});
}

typedef Common::HashMap<uint32, Opt<uint32> > ShownItems;

/** Items of the shown layouts (with the AssetRef each shows; a later layout's entry wins, as Rust's collect) */
ShownItems shownItems(const Session &s) {
	ShownItems m;
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
	for (uint i = 0; i < ls.size(); i++)
		for (uint k = 0; k < ls[i].second.size(); k++)
			m[ls[i].second[k].first] = ls[i].second[k].second;
	return m;
}

/** Word-wrap at spaces to `w` px (a word wider than the box stays whole) */
Common::StringArray wrap(const TextFace *f, const Style &st, const Common::String &line, int32 w) {
	Common::StringArray out;
	Common::String cur;
	const Common::StringArray words = split(line, ' ');
	for (uint i = 0; i < words.size(); i++) {
		const Common::String &word = words[i];
		const Common::String cand = cur.empty() ? word : cur + " " + word;
		if (!cur.empty() && width(f, st, cand) > w) {
			out.push_back(cur);
			cur = word;
		} else {
			cur = cand;
		}
	}
	out.push_back(cur);
	return out;
}

DocFont docFontOf(const Style &st) {
	return st.face == kFaceArial ? kDocFontArial : kDocFontCourier;
}

/** A wrapped text (text panels, SetIItemText 'y') through the DrawText model (doc.h, H530 / H533) */
bool drawWrapped(const Session &s, Bytes &fb, Arr<int32, 4> r, const Common::String &text, const Style &st) {
	const DocFont font = docFontOf(st);
	DocAlign align;
	switch (st.align) {
	case 0:
		align = kAlignCenter;
		break;
	case 2:
		align = kAlignRight;
		break;
	default:
		align = kAlignLeft;
		break;
	}
	const DocStyle ds(font, (uint32)st.size, st.colour, false, align);
	const DocFace *f = faceLang(s, font, (uint32)st.size);
	if (!f)
		return false;
	docDrawText(fb, *f, r, text, ds);
	return true;
}

/** HYPOTHESIS H791 (display): a text panel = the main scroller's entries laid out as DrawText's DT_WORDBREAK (H533) at
 * the rect's width, one font line per line, half a line between entries, drawn from row `first`, clipped to the rect.
 * Returns the largest first line, a page in lines (the panel's height less one line), and the largest first row from
 * which a page up goes to the top (H892). */
Opt<Tup3<uint, uint, uint> > drawScrolled(const Session &s, Bytes &fb, Arr<int32, 4> r,
                                           const Common::StringArray &entries, const Style &st, uint first) {
	const DocFont font = docFontOf(st);
	const DocFace *f = faceLang(s, font, (uint32)st.size);
	if (!f)
		return Opt<Tup3<uint, uint, uint> >();
	const TextFace &tf = *f->face;
	const int32 lh = MAX<int32>(f->lineH, 1);
	// rows: the entries' lines, a half-line gap (half the font line) between entries
	Common::Array<Opt<Common::String> > lines;
	for (uint k = 0; k < entries.size(); k++) {
		if (k > 0)
			lines.push_back(Opt<Common::String>());
		const Common::StringArray ls = docLayout(entries[k], r[2] - r[0], [&](const Common::String &x) { return tf.width(x); });
		for (uint i = 0; i < ls.size(); i++)
			lines.push_back(Opt<Common::String>(ls[i]));
	}
	auto height = [&](const Opt<Common::String> &l) { return l.isSome() ? lh : lh / 2; };
	const int32 view = r[3] - r[1];
	uint max = lines.size();
	int32 below = 0;
	while (max > 0 && below + height(lines[max - 1]) <= view) {
		max -= 1;
		below += height(lines[max]);
	}
	const uint rows = (uint)MAX<int32>(view / lh, 1);
	uint toTop = 0;
	int32 above = 0;
	for (uint k = 0; k < lines.size(); k++) {
		above += height(lines[k]);
		if (above > view - MIN<int32>(lh, lh / 2))
			break;
		toTop = k + 1;
	}
	first = MIN(first, max);
	int32 top = r[1];
	for (uint k = first; k < lines.size(); k++) {
		if (top >= r[3])
			break;
		if (lines[k].isNone()) {
			top += lh / 2;
			continue;
		}
		const Common::String &l = *lines[k];
		const int32 w = tf.width(l);
		int32 x;
		switch (st.align) {
		case 0:
			x = r[0] + (r[2] - r[0] - w) / 2;
			break;
		case 2:
			x = r[2] - w;
			break;
		default:
			x = r[0];
			break;
		}
		// whole glyphs inside the rect's right edge (DrawText clips to the rect)
		const Common::U32String u = l.decode(Common::kUtf8);
		Common::U32String fit;
		for (uint i = 0; i < u.size(); i++) {
			Common::U32String t = fit;
			t += u[i];
			if (x + tf.width(t.encode(Common::kUtf8)) > r[2] + 1)
				break;
			fit = t;
		}
		tf.drawClip(fb, x, top, fit.encode(Common::kUtf8), st.colour, r[3]);
		top += lh;
	}
	const uint page = MAX<uint>(rows > 0 ? rows - 1 : 0, 1);
	return Opt<Tup3<uint, uint, uint> >(Tup3<uint, uint, uint>(max, page, toTop));
}

/** HYPOTHESIS H793 (display, static, the photo album's draw routine FUN_004e3c50): the album's thumbnails are the
 * photos' pictures scaled to 80×60 at the slot items' top-left (the album's slot table, row-major), the enlarged one
 * scaled to 160×120 at 0xc8c4's top-left (420,32); nearest-pixel scaling (StretchBlt COLORONCOLOR is a GUESS) */
void drawPhotos(Session &s, Bytes &fb, const ShownItems &items) {
	if (!s.r.w.rules.h793PhotoAlbum || !s.r.w.pc.albumOpen)
		return;
	struct Draw {
		uint p;
		uint32 slot;
		int32 w, h;
	};
	Common::Array<Draw> draws;
	const Common::Array<uint> shown = s.r.w.albumShown();
	for (uint k = 0; k < shown.size(); k++) {
		const Opt<uint32> slot = s.r.w.albumSlot(k);
		if (slot) {
			const Draw d = {shown[k], *slot, 80, 60};
			draws.push_back(d);
		}
	}
	if (s.r.w.pc.enlarged && *s.r.w.pc.enlarged < s.r.w.pc.photos.size()) {
		const Draw d = {*s.r.w.pc.enlarged, PHOTO_ENLARGED, 160, 120};
		draws.push_back(d);
	}
	for (uint di = 0; di < draws.size(); di++) {
		const uint p = draws[di].p;
		const int32 w = draws[di].w, h = draws[di].h;
		if (!items.contains(draws[di].slot))
			continue;
		const Opt<Arr<int32, 4> > rr = itemRect(s, draws[di].slot);
		if (!rr)
			continue;
		const Arr<int32, 4> r = *rr;
		// C306: a camera shot's photo is its video frame's crop
		Opt<Tup2<uint32, Arr<int16, 4> > > frame;
		if (p < s.r.w.pc.photoFrames.size())
			frame = s.r.w.pc.photoFrames[p];
		const Opt<Picture> pic = s.photoPicture(s.r.w.pc.photos[p].first, frame);
		if (!pic)
			continue;
		if (pic->width == 0 || pic->height == 0)
			continue;
		for (int32 y = 0; y < h; y++)
			for (int32 x = 0; x < w; x++) {
				const uint sx = ((uint)x * pic->width) / (uint)w, sy = ((uint)y * pic->height) / (uint)h;
				const int32 dx = r[0] + x, dy = r[1] + y;
				if (dx < 0 || dy < 0 || dx >= SCREEN_W || dy >= SCREEN_H)
					continue;
				const uint so = (sy * pic->width + sx) * 3;
				const uint d = ((uint)dy * SCREEN_W + (uint)dx) * 3;
				fb[d] = pic->rgb[so];
				fb[d + 1] = pic->rgb[so + 1];
				fb[d + 2] = pic->rgb[so + 2];
			}
	}
}

} // End of anonymous namespace

Opt<Common::String> fileText(const Session &s, uint32 asset) {
	if (!g_fileTexts)
		g_fileTexts = new Common::HashMap<uint64, Opt<Common::String>, Hash64>();
	const uint64 key = key2(asset, (uint32)s.gameLang);
	if (!g_fileTexts->contains(key)) {
		Opt<Common::String> res;
		if (isTextFile(s.r.w, asset)) {
			const Opt<Clip> clip = s.lib.resolve(*s.r.w.h, asset);
			Bytes b;
			if (clip && ioRead(s.langFile(*clip, s.gameLang), b)) {
				// H2306 / H2323: an English or German file is cp1252
				const bool en = gameLangCp1252(s.fileLang(s.gameLang));
				res = Opt<Common::String>(normalize(en ? cp1252(Slice<byte>(b)) : cp1251(Slice<byte>(b))));
			}
		}
		(*g_fileTexts)[key] = res;
	}
	return (*g_fileTexts)[key];
}

Opt<Common::String> computerAssetText(const Session &s, uint32 asset) {
	const Opt<Common::String> t = assetString(s.r.w, asset);
	if (t)
		return Opt<Common::String>(normalize(*t));
	return fileText(s, asset);
}

void computerDrawText(Bytes &fb, Arr<int32, 4> r, const Common::String &text, const Style &st, bool panel) {
	const TextFace *f = face(st);
	Common::StringArray lines;
	const Common::StringArray parts = split(text, '\n');
	for (uint i = 0; i < parts.size(); i++) {
		if (st.wrap || panel) {
			const Common::StringArray w = wrap(f, st, parts[i], r[2] - r[0]);
			for (uint k = 0; k < w.size(); k++)
				lines.push_back(w[k]);
		} else {
			lines.push_back(parts[i]);
		}
	}
	while (!lines.empty() && isBlank(lines.back()) && lines.size() > 1)
		lines.pop_back();
	const int32 lh = lineH(st);
	// H574: a single line 1 px below the rect's top (fo-069: name rect top 225 → caps from 230 = top 226 + 4; password
	// rect top 286 → '*' rows 290..294 = top 287 + 3; vertical centring would give 288 there)
	const int32 top = lines.size() == 1 && !panel ? r[1] + 1 : r[1];
	for (uint i = 0; i < lines.size(); i++) {
		const int32 y = top + (int32)i * lh;
		if (y >= r[3])
			break;
		const Common::String &l = lines[i];
		const int32 w = width(f, st, l);
		int32 x;
		switch (st.align) {
		case 0:
			x = r[0] + (r[2] - r[0] - w) / 2;
			break;
		case 2:
			x = r[2] - w;
			break;
		default:
			x = r[0];
			break;
		}
		// whole characters inside the rect's right edge (the bitmap fallback font); a face is clipped to the rect's
		// right edge pixel-wise, as DrawText (H893 / R36: fo-115 k14's message ends in a half-drawn 'а' at x 606)
		const Common::U32String u = l.decode(Common::kUtf8);
		Common::U32String fit;
		for (uint k = 0; k < u.size(); k++) {
			Common::U32String t = fit;
			t += u[k];
			if (!f && x + width(f, st, t.encode(Common::kUtf8)) > r[2] + 1)
				break;
			fit = t;
		}
		if (f)
			f->drawClipRect(fb, x, y, fit.encode(Common::kUtf8), st.colour, r[2], r[3]);
		else
			fontText(fb, x, y + 2, fit.encode(Common::kUtf8), st.colour);
	}
}

uint32 caretAsset(Session &s, uint32 owner, uint32 asset) {
	if (!s.r.w.rules.h792CaretBlink)
		return asset;
	{
		const Opt<Clip> c = s.clip(asset);
		if (!(c && c->ext() == "pff" && c->end > c->start))
			return asset;
	}
	const uint64 now = s.now, frame = s.ui.frame;
	uint64 t0;
	{
		if (!s.ui.carets.contains(owner))
			s.ui.carets[owner] = Tup2<uint64, uint64>(now, frame);
		Tup2<uint64, uint64> &e = s.ui.carets[owner];
		if (now < e.first || e.second + 1 < frame)
			e = Tup2<uint64, uint64>(now, frame);
		e.second = frame;
		t0 = e.first;
	}
	const Opt<Clip> c = s.clip(asset);
	if (!(c && c->ext() == "pff" && c->end > c->start))
		return asset;
	if (!s.pffs.contains(c->file)) {
		Common::SharedPtr<Pff> p(new Pff());
		if (!Pff::open(c->file, *p))
			p.reset();
		s.pffs[c->file] = p;
	}
	const Common::SharedPtr<Pff> pff = s.pffs[c->file];
	if (!pff)
		return asset;
	const uint a = c->start, b = MIN<uint>(c->end, pff->len() > 0 ? pff->len() - 1 : 0);
	const Common::Array<uint32> d = pff->durations();
	Common::Array<uint32> durs;
	for (uint i = a; i <= b; i++)
		durs.push_back(i < d.size() ? d[i] : 0);
	const uint i = a + frameAt(Slice<uint32>(durs), now - t0);
	if (i == a)
		return asset;
	const uint32 key = 0x80000000u | ((uint32)i << 20) | (asset & 0xfffff);
	if (!s.pictures.contains(key)) {
		Picture pic;
		s.pictures[key] = pff->picture(i, pic) ? Opt<Picture>(pic) : Opt<Picture>();
	}
	return key;
}

bool computerHandles(const Session &s, uint32 item) {
	const World &w = s.r.w;
	if (w.rules.h578Carets && (item == 0xc67b || item == 0xc68c))
		return true;
	for (uint i = 0; i < w.pc.texts.size(); i++)
		if (w.pc.texts[i].first == item)
			return true;
	for (uint i = 0; i < w.pc.styles.size(); i++)
		if (w.pc.styles[i].first == item)
			return true;
	return false;
}

void computerDraw(Session &s, Bytes &fb) {
	computerDrawOnly(s, fb, [](uint32) { return true; });
}

void computerDrawOnly(Session &s, Bytes &fb, FnRef<bool(uint32)> only) {
	ShownItems all = shownItems(s);
	ShownItems items;
	for (ShownItems::const_iterator it = all.begin(); it != all.end(); ++it)
		if (only(it->_key))
			items[it->_key] = it->_value;
	if (items.empty())
		return;
	auto enabled = [](const Session &ss, uint32 it) { return ss.r.w.isEnabled(Cls::INTERFACE_ITEM, it); };
	// native item texts (the original's item-text procedures)
	const Common::Array<Tup3<uint32, Src, Style> > texts = s.r.w.pc.texts;
	for (uint i = 0; i < texts.size(); i++) {
		const uint32 item = texts[i].first;
		if (!items.contains(item) || !enabled(s, item))
			continue;
		const Opt<Arr<int32, 4> > r = itemRect(s, item);
		if (!r)
			continue;
		const Common::String t = srcText(s, texts[i].second);
		computerDrawText(fb, *r, t, texts[i].third, false);
	}
	// SetIItemText texts in their style (H574): the item's shown AssetRef (H176 / H573)
	const Common::Array<Tup2<uint32, Style> > styles = s.r.w.pc.styles;
	for (uint i = 0; i < styles.size(); i++) {
		const uint32 item = styles[i].first;
		if (!items.contains(item) || items[item].isNone())
			continue;
		const uint32 a = *items[item];
		if (a == 0 || !contains(s.r.active, a) || !enabled(s, item))
			continue;
		const Opt<Arr<int32, 4> > r = itemRect(s, item);
		if (!r)
			continue;
		const Common::String t = computerAssetText(s, a).unwrapOr(Common::String());
		computerDrawText(fb, *r, t, styles[i].second, false);
	}
	// the login fields (H578: Courier New 14, the password as '*')
	if (s.r.w.rules.h578Carets) {
		const Arr<Tup2<uint32, Common::String>, 2> login = s.r.w.pcLoginTexts();
		for (uint i = 0; i < 2; i++) {
			const uint32 item = login[i].first;
			if (!(items.contains(item) && items[item] == Opt<uint32>(0)))
				continue;
			const Opt<Arr<int32, 4> > r = itemRect(s, item);
			if (!r)
				continue;
			computerDrawText(fb, *r, login[i].second, COURIER14, false);
		}
	}
	// text panels (H576); H791: from the main scroller's first line
	const Common::Array<Tup3<uint32, Src, Style> > panels = s.r.w.pc.panels;
	const Opt<uint32> current = s.r.w.pc.panelItem;
	for (uint i = 0; i < panels.size(); i++) {
		const uint32 item = panels[i].first;
		const Src &src = panels[i].second;
		const Style &st = panels[i].third;
		if (!items.contains(item))
			continue;
		const Opt<Arr<int32, 4> > r = itemRect(s, item);
		if (!r)
			continue;
		const Common::String t = srcText(s, src);
		if (s.r.w.rules.h791TextScroll) {
			// one scroller entry per text (H797: a day's notes = several)
			Common::StringArray entries;
			if (src.tag == Src::kSrcNotes) {
				for (uint k = 0; k < src.notes.size(); k++) {
					const Opt<Common::String> e = computerAssetText(s, src.notes[k]);
					if (e)
						entries.push_back(*e);
				}
			} else {
				entries.push_back(t);
			}
			const uint first = current == Opt<uint32>(item) ? s.r.w.pc.scroll : 0;
			const Opt<Tup3<uint, uint, uint> > res = drawScrolled(s, fb, *r, entries, st, first);
			if (res) {
				if (current == Opt<uint32>(item)) {
					Pc &pc = s.r.w.pc;
					pc.scrollMax = Opt<uint>(res->first);
					pc.scrollPage = res->second;
					pc.scrollToTop = res->third;
					pc.scroll = MIN(pc.scroll, res->first);
				}
				continue;
			}
		}
		if (!drawWrapped(s, fb, *r, t, st))
			computerDrawText(fb, *r, t, st, true);
	}
	drawPhotos(s, fb, items); // H793
}

void computerCachesFree() {
	if (g_faces) {
		for (Common::HashMap<uint32, TextFace *>::iterator it = g_faces->begin(); it != g_faces->end(); ++it)
			delete it->_value;
		delete g_faces;
		g_faces = nullptr;
	}
	delete g_fileTexts;
	g_fileTexts = nullptr;
}

} // End of namespace XFiles
