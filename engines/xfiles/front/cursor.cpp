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


#include "xfiles/front/cursor.h"
#include "xfiles/front/front.h"
#include "xfiles/io.h"
#include "xfiles/world/devices.h"
#include "xfiles/world/moviehot.h"

namespace XFiles {

namespace {

/** Port feature: the crosshair drawn when XFiles.exe (and so its cursor resource) is not beside the data — the port's
 * own design, not the exe's bitmap: four white arms one pixel thick with a black outline, around a hollow centre; hot
 * spot at the centre. */
WinCursor builtinCrosshair() {
	const uint SIZE = 11;
	const int32 MID = (int32)SIZE / 2;
	const int32 GAP = 1;
	auto arm = [MID, GAP](int32 x, int32 y) {
		return (x == MID || y == MID) && MAX(ABS(x - MID), ABS(y - MID)) > GAP;
	};
	WinCursor c;
	c.width = SIZE;
	c.height = SIZE;
	c.hotX = MID;
	c.hotY = MID;
	static const int32 NB[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
	for (int32 y = 0; y < (int32)SIZE; y++) {
		for (int32 x = 0; x < (int32)SIZE; x++) {
			const bool white = arm(x, y);
			bool near = false;
			for (uint k = 0; k < 4; k++)
				if (arm(x + NB[k][0], y + NB[k][1])) {
					near = true;
					break;
				}
			const bool outline = !white && near;
			// AND 0 paints (XOR picks white / black); AND 1 with XOR 0 leaves the screen
			c.and_.push_back(!(white || outline));
			c.xor_.push_back(white);
		}
	}
	return c;
}

/** H331: a Win32 cursor resource of XFiles.exe (32×32 entry, as a 32×32 system metric picks) */
Opt<WinCursor> winCursor(Session &s, uint32 group) {
	if (!s.cursor.win.contains(group)) {
		Opt<WinCursor> c;
		const Common::Path *p = s.lib.find("XFiles.exe");
		if (p != nullptr) {
			Bytes d;
			if (ioRead(*p, d)) {
				WinCursor wc;
				if (peCursor(d.data(), d.size(), group, 32, wc))
					c = Opt<WinCursor>(wc);
			}
		}
		if (c.isNone() && group == WIN_CROSSHAIR)
			c = Opt<WinCursor>(builtinCrosshair());
		s.cursor.win[group] = c;
	}
	return s.cursor.win[group];
}

/** Draw a monochrome Win32 cursor: AND 1 / XOR 0 transparent, AND 1 / XOR 1 inverts, AND 0 → black (XOR 0) / white
 * (1). */
void drawWin(Bytes &fb, int32 x, int32 y, const WinCursor &c) {
	for (uint py = 0; py < c.height; py++) {
		for (uint px = 0; px < c.width; px++) {
			const int32 sx = x - c.hotX + (int32)px, sy = y - c.hotY + (int32)py;
			if (sx < 0 || sy < 0 || sx >= SCREEN_W || sy >= SCREEN_H)
				continue;
			const uint i = py * c.width + px;
			const uint o = ((uint)sy * (uint)SCREEN_W + (uint)sx) * 3;
			assert(o + 3 <= fb.size());
			if (c.and_[i]) {
				if (c.xor_[i])
					for (uint k = o; k < o + 3; k++)
						fb[k] = (byte)(255 - fb[k]);
			} else {
				const byte v = c.xor_[i] ? 255 : 0;
				fb[o] = fb[o + 1] = fb[o + 2] = v;
			}
		}
	}
}

/** `s.cursor.current.map_or(Shape::Win(WIN_CROSSHAIR), |(sh, _)| sh)` */
CursorShape currentOrCrosshair(const Session &s) {
	return s.cursor.current.isSome() ? s.cursor.current->first : CursorShape::Win(WIN_CROSSHAIR);
}

} // End of anonymous namespace

Opt<CursorShape> cursorShape(const Session &s) {
	const Hdb &h = *s.r.w.h;
	if (s.mouse.isNone())
		return Opt<CursorShape>();
	const int32 x = s.mouse->first, y = s.mouse->second;
	const Opt<Clickable> hit = s.r.hit(x, y);
	const Rules &rules = s.r.w.rules;
	// C301: the gun held = inventory value 9
	const bool gun = rules.c301GunsightCursor && s.r.w.inventoryHeld() && s.r.w.inventoryValue() == 9;
	// H2350: a movie-hotspot target picks the cursor by its hotspot id and the held value
	if (hit.isSome() && rules.h2350MovieHotCursor && isMovieHot(hit->owner)) {
		const Clickable &c = *hit;
		Opt<int32> held;
		if (s.r.w.inventoryHeld())
			held = Opt<int32>(s.r.w.inventoryValue());
		const HoverCursor hc = hoverCursor(c.owner & 0xffff, held);
		if (hc.tag == HoverCursor::kHoverCursor && h.has(Cls::CURSOR, hc.cursor))
			return Opt<CursorShape>(CursorShape::Game(hc.cursor));
		if (hc.tag == HoverCursor::kHoverGunsight && rules.c301GunsightCursor)
			return Opt<CursorShape>(CursorShape::Win(WIN_GUNSIGHT));
		// nothing set: the cursor shown stays (the original changes it only on a cursor message)
		return Opt<CursorShape>(currentOrCrosshair(s));
	}
	if (gun) {
		if (hit.isSome()) {
			const Clickable &c = *hit;
			if (c.owner == GUN_OWNER || c.owner == VIDEO_OWNER || isMovieHot(c.owner))
				return Opt<CursorShape>(CursorShape::Win(WIN_GUNSIGHT));
		}
	}
	if (s.r.invSelected.isSome() && hit.isSome()) {
		const uint32 item = *s.r.invSelected;
		const Clickable &c = *hit;
		// C302: an Explorable shows the item's cursor only when one of its Mouse Click triggers reacts to the held value
		bool reacts = c.cls != Cls::EXPLORABLE || !rules.c302ItemCursorReaction;
		if (!reacts) {
			const uint32 tl = s.r.w.triggerListOf(c.owner).unwrapOr(0);
			reacts = s.r.w.reactsToHeld(tl, Event::MOUSE_CLICK);
		}
		if ((c.cls == Cls::EXPLORABLE || c.cls == Cls::CHAR_VIEW) && reacts) {
			if (gun)
				return Opt<CursorShape>(CursorShape::Win(WIN_GUNSIGHT)); // C301 / H332: held value 9 → the gunsight flag, the null cursor
			Opt<Record> rec = h.read(Cls::INVENTORY, item);
			const uint32 cur = rec.isSome() ? rec->u32("f38") : 0;
			if (h.has(Cls::CURSOR, cur))
				return Opt<CursorShape>(CursorShape::Game(cur));
		}
	}
	// C312: a CharView's own pick — the crosshair while its box exists; the lips only where a click would talk (here
	// or at its CharTeleport's target); else nothing is set and the cursor shown stays
	if (hit.isSome() && rules.c312CharViewCursor && hit->cls == Cls::CHAR_VIEW) {
		const Clickable &c = *hit;
		const World &w = s.r.w;
		if (w.dboxCharView() == Opt<uint32>(c.owner))
			return Opt<CursorShape>(CursorShape::Win(WIN_CROSSHAIR));
		Opt<uint32> talker = w.charTeleportTalker(c.owner);
		if (talker.isNone() && w.charViewTalks(c.owner))
			talker = Opt<uint32>(c.owner);
		Opt<uint32> kind;
		if (talker.isSome()) {
			Opt<Record> rec = h.read(Cls::CHAR_VIEW, *talker);
			if (rec.isSome()) {
				const Value *v = rec->field("f2c");
				if (v != nullptr && v->tag == Value::kRegionv)
					kind = Opt<uint32>(v->i);
			}
		}
		if (kind.isSome() && h.has(Cls::CURSOR, *kind))
			return Opt<CursorShape>(CursorShape::Game(*kind));
		return Opt<CursorShape>(currentOrCrosshair(s));
	}
	if (hit.isSome() && h.has(Cls::CURSOR, hit->kind))
		return Opt<CursorShape>(CursorShape::Game(hit->kind));
	return Opt<CursorShape>(CursorShape::Win(WIN_CROSSHAIR));
}

Common::Array<CursorFrame> cursorFrames(Session &s, uint32 id) {
	if (s.cursor.frames.contains(id))
		return s.cursor.frames[id];
	const Hdb &h = *s.r.w.h;
	Opt<Record> rec = h.read(Cls::CURSOR, id);
	const uint32 list = rec.isSome() ? rec->u32("f38") : 0;
	Common::Array<CursorFrame> out;
	const Common::Array<uint32> refs = h.listOf(Cls::ASSET_REF_LIST, list);
	if (!refs.empty()) {
		const uint32 a = refs[0];
		Opt<Clip> c = s.clip(a);
		if (c.isSome() && c->ext() == "pff") {
			if (!s.pffs.contains(c->file)) {
				Common::SharedPtr<Pff> np(new Pff());
				if (!Pff::open(c->file, *np))
					np.reset();
				s.pffs[c->file] = np;
			}
			Common::SharedPtr<Pff> p = s.pffs[c->file];
			if (p) {
				const Common::Array<uint32> d = p->durations();
				const uint hi = MIN<uint>(MAX<uint32>(c->end, c->start), p->len() > 0 ? p->len() - 1 : 0);
				for (uint i = c->start; i <= hi; i++) {
					Picture pic;
					if (p->picture(i, pic)) {
						CursorFrame f;
						f.pic = pic;
						f.ms = i < d.size() ? d[i] : 0;
						out.push_back(f);
					}
				}
			}
		}
	}
	s.cursor.frames[id] = out;
	return out;
}

uint frameAt(Slice<uint32> durations, uint64 t) {
	uint64 total = 0;
	for (uint i = 0; i < durations.size(); i++)
		total += durations[i];
	if (total == 0)
		return 0;
	uint64 rest = t % total;
	for (uint i = 0; i < durations.size(); i++) {
		if (rest < (uint64)durations[i])
			return i;
		rest -= durations[i];
	}
	return 0;
}

void cursorDraw(Session &s, Bytes &fb) {
	const Opt<CursorShape> osh = cursorShape(s);
	if (osh.isNone() || s.mouse.isNone()) {
		s.cursor.current = Opt<Tup2<CursorShape, uint64> >();
		return;
	}
	const CursorShape sh = *osh;
	const int32 x = s.mouse->first, y = s.mouse->second;
	uint64 since;
	if (s.cursor.current.isSome() && s.cursor.current->first == sh) {
		since = s.cursor.current->second;
	} else {
		s.cursor.current = Opt<Tup2<CursorShape, uint64> >(Tup2<CursorShape, uint64>(sh, s.now));
		since = s.now;
	}
	if (sh.tag == CursorShape::kShapeWin) {
		Opt<WinCursor> c = winCursor(s, sh.id);
		if (c.isSome())
			drawWin(fb, x, y, *c);
	} else {
		const uint32 id = sh.id;
		Opt<Record> r = s.r.w.h->read(Cls::CURSOR, id);
		if (r.isNone())
			return;
		int32 hot[2] = {0, 0};
		const Value *v = r->field("hotPoint");
		if (v != nullptr && v->tag == Value::kPointv) {
			hot[0] = (int32)v->rect[0];
			hot[1] = (int32)v->rect[1];
		}
		const Common::Array<CursorFrame> f = cursorFrames(s, id);
		Common::Array<uint32> d;
		for (uint i = 0; i < f.size(); i++)
			d.push_back(f[i].ms);
		const uint fi = frameAt(Slice<uint32>(d), s.now - since);
		if (fi < f.size())
			blit(fb, x - hot[0], y - hot[1], f[fi].pic);
	}
}

} // End of namespace XFiles
