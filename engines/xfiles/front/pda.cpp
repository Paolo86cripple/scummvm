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


#include "common/ustr.h"

#include "xfiles/front/pda.h"
#include "xfiles/front/computer.h"
#include "xfiles/front/doc.h"
#include "xfiles/front/front.h"
#include "xfiles/front/text.h"
#include "xfiles/front/ui.h"
#include "xfiles/world/dbox.h"
#include "xfiles/world/pda.h"

namespace XFiles {

namespace {

/** The item's region rect (x1, y1, x2, y2). */
Opt<Arr<int32, 4> > pdaItemRect(const Session &s, uint32 item) {
	const Opt<Record> r = s.r.w.h->read(Cls::INTERFACE_ITEM, item);
	if (!r)
		return Opt<Arr<int32, 4> >();
	const Value *v = r->field("region");
	if (!v || v->tag != Value::kRegionv)
		return Opt<Arr<int32, 4> >();
	return Opt<Arr<int32, 4> >(Arr<int32, 4>{v->rect[0], v->rect[1], v->rect[2], v->rect[3]});
}

Common::String charsToString(const Chars &c) {
	return Common::U32String((const Common::u32char_type_t *)c.data(), c.size()).encode(Common::kUtf8);
}

uint charCount(const Common::String &s) { return s.decode(Common::kUtf8).size(); }

typedef Tup3<int32, int32, uint32> At;

/** compose_dimmed's `draw`: the pictures `v` at their places */
void drawPics(Session &s, Bytes &fb, const Common::Array<At> &v) {
	for (uint k = 0; k < v.size(); k++) {
		const Picture *p = s.picture(v[k].third);
		if (p)
			blit(fb, v[k].first, v[k].second, *p);
	}
}

} // End of anonymous namespace

byte pdaDim(byte v) {
	return (byte)((15 * (uint32)v + 32) >> 6);
}

void dimFrame(Bytes &fb) {
	for (uint i = 0; i < fb.size(); i++)
		fb[i] = pdaDim(fb[i]);
}

Opt<uint> dimLayout(const Session &s) {
	if (!s.r.w.rules.h620DimUnderLayout)
		return Opt<uint>();
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
	if (s.r.w.rules.h894DimOnce) {
		for (uint i = 0; i < ls.size(); i++)
			if (!NO_DIM_LAYOUTS.contains(ls[i].first) && !AS_VIEW_LAYOUTS.contains(ls[i].first))
				return Opt<uint>(i);
	} else {
		for (uint i = ls.size(); i-- > 0;)
			if (!NO_DIM_LAYOUTS.contains(ls[i].first) && !AS_VIEW_LAYOUTS.contains(ls[i].first))
				return Opt<uint>(i);
	}
	return Opt<uint>();
}

bool composeDimmed(Session &s, Bytes &fb) {
	const Opt<uint> di = dimLayout(s);
	if (!di)
		return false;
	const uint idx = *di;
	Common::Array<Tup2<uint32, Common::Array<uint32> > > layouts;
	{
		const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
		for (uint i = 0; i < ls.size(); i++) {
			Common::Array<uint32> items;
			for (uint k = 0; k < ls[i].second.size(); k++)
				items.push_back(ls[i].second[k].first);
			layouts.push_back(Tup2<uint32, Common::Array<uint32> >(ls[i].first, items));
		}
	}
	Common::Array<uint32> above;
	for (uint i = idx; i < layouts.size(); i++)
		for (uint k = 0; k < layouts[i].second.size(); k++)
			above.push_back(layouts[i].second[k]);
	// H799: items of earlier layouts that are not as-View close-ups lie above the icon bars (a full-screen computer
	// layout keeps covering the AI icon when a second layout opens over it); each layout's texts are drawn with its
	// pictures (a later layout covers them)
	const bool layered = s.r.w.rules.h799LayoutsOverBars;
	auto asView = [](const Session &ss, uint32 l) { return AS_VIEW_LAYOUTS.contains(l) || ss.r.w.layoutAsView(l); };
	Common::HashMap<uint32, uint> layerOf;
	for (uint i = 0; i < layouts.size(); i++)
		for (uint k = 0; k < layouts[i].second.size(); k++)
			if (!layerOf.contains(layouts[i].second[k]))
				layerOf[layouts[i].second[k]] = i;
	auto screenLayer = [&](const Session &ss, uint i) { return layered && i < idx && !asView(ss, layouts[i].first); };
	Common::Array<At> low, mid;
	Common::Array<Common::Array<At> > byLayer;
	byLayer.resize(layouts.size());
	const Hdb *h = s.r.w.h;
	const Common::Array<Clickable> cl = s.r.clickables();
	for (uint ci = cl.size(); ci-- > 0;) {
		const Clickable &c = cl[ci];
		if (c.cls != Cls::INTERFACE_ITEM && c.cls != Cls::EXPLORABLE)
			continue;
		const Opt<Record> rec = h->read(c.cls, c.owner);
		const uint32 list = rec ? rec->u32("f44") : 0;
		const Common::Array<uint32> as = h->listOf(Cls::ASSET_REF_LIST, list);
		for (uint k = 0; k < as.size(); k++) {
			const uint32 a = as[k];
			if (contains(s.r.active, a) && s.picture(a) != nullptr) {
				// H578: a caret item is drawn where its field's text ends (as `Session::regionPicturesOf`)
				const Opt<Tup2<int32, int32> > pos = s.r.w.pcItemPos(c.owner);
				const int32 x = pos ? pos->first : (int32)c.rect[0];
				const int32 y = pos ? pos->second : (int32)c.rect[1];
				const At at(x, y, caretAsset(s, c.owner, a)); // H792
				const bool hasLayer = layerOf.contains(c.owner);
				const uint li = hasLayer ? layerOf[c.owner] : 0;
				if (c.cls == Cls::EXPLORABLE)
					mid.push_back(at);
				else if (hasLayer && (contains(above, c.owner) || screenLayer(s, li)))
					byLayer[li].push_back(at);
				else
					low.push_back(at);
			}
		}
	}
	Common::Array<uint> textsDone;
	// one layout: its pictures, then (H799) its texts
	auto layer = [&](Session &ss, Bytes &f, uint i, const Common::Array<At> &pics) {
		drawPics(ss, f, pics);
		if (layered) {
			Common::HashMap<uint32, bool> items;
			for (uint k = 0; k < layouts[i].second.size(); k++)
				items[layouts[i].second[k]] = true;
			computerDrawOnly(ss, f, [&](uint32 it) { return items.contains(it); });
			if (items.contains(NOTE_PANEL))
				drawNotePad(ss, f);
			textsDone.push_back(i);
		}
	};
	drawPics(s, fb, low);
	bool screen = false;
	{
		const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
		for (uint i = 0; i < ls.size(); i++)
			if (FULL_SCREEN_LAYOUTS.contains(ls[i].first))
				screen = true;
	}
	if (!screen)
		drawBars(s, fb);
	for (uint i = 0; i < idx; i++) {
		if (screenLayer(s, i)) {
			const Common::Array<At> pics = byLayer[i];
			byLayer[i].clear();
			layer(s, fb, i, pics);
		}
	}
	dimFrame(fb);
	drawPics(s, fb, mid);
	// H500: the box under the shown layouts' items (off: over them, as before H500)
	const bool under = s.r.w.rules.h500LayoutsOverDbox;
	if (!screen && under)
		drawDbox(s, fb);
	for (uint i = idx; i < layouts.size(); i++) {
		const Common::Array<At> pics = byLayer[i];
		byLayer[i].clear();
		layer(s, fb, i, pics);
	}
	if (!screen && !under)
		drawDbox(s, fb);
	drawCaptions(s, fb);
	drawVideoText(s, fb);
	drawItemTexts(s, fb);
	// texts of the layouts not drawn by layer (as-View close-ups; all of them without H799)
	const bool noteDone = layerOf.contains(NOTE_PANEL) && contains(textsDone, layerOf[NOTE_PANEL]);
	computerDrawOnly(s, fb, [&](uint32 it) { return !(layerOf.contains(it) && contains(textsDone, layerOf[it])); }); // H570–H578
	drawDocuments(s, fb); // H530
	if (!noteDone)
		drawNotePad(s, fb);
	if (s.gameCursor)
		drawCursor(s, fb);
	return true;
}

Opt<Common::String> noteText(Session &s, uint32 a) {
	const Opt<Chars> t = s.r.w.lineText(a);
	if (t) {
		// kind-4 blobs come decoded (cp1251), string resources are Unicode (H2376)
		return Opt<Common::String>(charsToString(*t));
	}
	return xtxTextLang(s, a);
}

Common::Array<Opt<Common::String> > noteLines(Session &s, int32 width) {
	auto w = [](const Common::String &t) -> int32 {
		const TextFace *f = courier12();
		if (f)
			return f->width(t);
		return (int32)charCount(t) * CHAR_W;
	};
	Common::Array<Opt<Common::String> > out;
	const Common::Array<uint32> notes = s.r.w.noteAssets();
	for (uint i = 0; i < notes.size(); i++) {
		const Opt<Common::String> t = noteText(s, notes[i]);
		if (!t)
			continue;
		if (i > 0)
			out.push_back(Opt<Common::String>());
		// H533 (doc.h): DrawText's DT_WORDBREAK line breaking
		const Common::StringArray ls = docLayout(*t, width, w);
		for (uint k = 0; k < ls.size(); k++)
			out.push_back(Opt<Common::String>(ls[k]));
	}
	return out;
}

void drawNotePad(Session &s, Bytes &fb) {
	if (!s.r.w.rules.h624NotePad || !s.r.w.notesUi.open || !contains(s.r.active, NOTE_PANEL))
		return;
	const int32 lh = LINE_H_262;
	const Opt<Arr<int32, 4> > rr = pdaItemRect(s, NOTE_PANEL);
	if (rr) {
		const Arr<int32, 4> r = *rr;
		const Common::Array<Opt<Common::String> > lines = noteLines(s, r[2] - r[0] - 2);
		// MainScroll: the first line shown, clamped so the last page stays full
		const uint rows = (uint)MAX<int32>((r[3] - r[1]) / lh, 1);
		const uint first = MIN<uint>(s.r.w.notesUi.scroll, lines.size() > rows ? lines.size() - rows : 0);
		int32 y = r[1];
		for (uint i = first; i < lines.size(); i++) {
			if (lines[i].isNone()) {
				y += lh / 2;
			} else {
				if (y + lh > r[3])
					break;
				drawCourierClip(fb, r[0] + 1, y, *lines[i], NOTE_TEXT, r[3]);
				y += lh;
			}
		}
	}
	if (contains(s.r.active, NOTE_DAY_TEXT)) {
		const Opt<Arr<int32, 4> > dr = pdaItemRect(s, NOTE_DAY_TEXT);
		if (dr) {
			const Arr<int32, 4> r = *dr;
			const Common::String t = Common::String::format("%u", s.r.w.notesUi.day + 1);
			const TextFace *f = courier12();
			const int32 w = f ? f->width(t) : (int32)t.size() * 7;
			const int32 x = CLIP<int32>((r[0] + r[2]) / 2 - w / 2, 0, SCREEN_W - 1);
			const int32 y = CLIP<int32>((r[1] + r[3]) / 2 - lh / 2, 0, SCREEN_H - 1);
			drawCourierClip(fb, x, y, t, NOTE_TEXT, r[3] + 2);
		}
	}
}

} // End of namespace XFiles
