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

#include "xfiles/front/ui.h"
#include "xfiles/front/ai.h"
#include "xfiles/front/computer.h"
#include "xfiles/front/cursor.h"
#include "xfiles/front/doc.h"
#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/front/pda.h"
#include "xfiles/front/text.h"
#include "xfiles/media/media.h"
#include "xfiles/world/dbox.h"
#include "xfiles/world/devices.h"

namespace XFiles {

namespace {

typedef Opt<Arr<byte, 3> > OptPx;

/** Rust `f32::round` (half away from zero) */
float roundHalf(float v) { return v < 0 ? -floorf(-v + 0.5f) : floorf(v + 0.5f); }

/** Rust `f32 as u8` (saturating, NaN → 0) */
byte f2u8(float v) {
	if (!(v > 0.0f))
		return 0;
	if (v >= 255.0f)
		return 255;
	return (byte)v;
}

Arr<byte, 3> mix(Arr<byte, 3> src, Arr<byte, 3> dst, float a) {
	Arr<byte, 3> r;
	for (uint i = 0; i < 3; i++)
		r[i] = f2u8(roundHalf((float)src[i] * a + (float)dst[i] * (1.0f - a)));
	return r;
}

/** Draw picture `(asset, x, y)` (box-relative) with opacity `a`; blue = transparent */
void boxPart(Session &s, Bytes &fb, Tup3<uint32, int32, int32> part, int32 bx, int32 by, float a) {
	const Picture *pp = s.picture(part.first);
	if (!pp)
		return;
	const Picture p = *pp;
	blitFn(fb, bx + part.second, by + part.third, p, [&](int32, int32, Arr<byte, 3> src, Arr<byte, 3> dst) -> OptPx {
		if (src == KEY)
			return OptPx();
		return OptPx(a >= 1.0f ? src : mix(src, dst, a));
	});
}

/** H300: darken to a third */
byte darken(byte v) {
	return v / 3;
}

Common::String charsToString(const Chars &c) {
	return Common::U32String((const Common::u32char_type_t *)c.data(), c.size()).encode(Common::kUtf8);
}

uint charCount(const Common::String &s) { return s.decode(Common::kUtf8).size(); }

/** The first `n` characters of `s` (Rust `s.chars().take(n).collect()`) */
Common::String takeChars(const Common::String &s, uint n) {
	const Common::U32String u = s.decode(Common::kUtf8);
	if (n >= u.size())
		return s;
	return Common::U32String(u.c_str(), n).encode(Common::kUtf8);
}

/** Rust `str::split(sep)` (empty pieces kept) */
Common::StringArray splitStr(const Common::String &s, const char *sep) {
	Common::StringArray out;
	const uint n = strlen(sep);
	uint start = 0;
	for (uint i = 0; i + n <= s.size();) {
		if (memcmp(s.c_str() + i, sep, n) == 0) {
			out.push_back(Common::String(s.c_str() + start, i - start));
			i += n;
			start = i;
		} else {
			i++;
		}
	}
	out.push_back(Common::String(s.c_str() + start, s.size() - start));
	return out;
}

/** Rust `char::is_whitespace` (Unicode White_Space) */
bool isWhitespace(uint32 c) {
	return (c >= 0x9 && c <= 0xd) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
	       c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

/** Rust `str::trim_end` */
Common::String trimEnd(const Common::String &s) {
	const Common::U32String u = s.decode(Common::kUtf8);
	uint n = u.size();
	while (n > 0 && isWhitespace(u[n - 1]))
		n--;
	return Common::U32String(u.c_str(), n).encode(Common::kUtf8);
}

/** HYPOTHESIS H1923 (refines H311; C292): an icon without a roll-over picture whose picture is a movie (kind 0) plays
 * it only while the pointer is on it — Roll Into sets the display's loop flag and starts it (FUN_0043bcb0); Roll Out
 * Of stops it, no rewind. The movie stands at its first frame until the first Roll Into. A PFF picture stays as
 * assetFrame() draws it. */
Opt<Picture> iconMovieFrame(Session &s, uint32 owner, uint32 a, bool hovered) {
	const Picture *p = s.picture(a);
	if (p)
		return Opt<Picture>(*p);
	const Opt<Clip> c = s.clip(a);
	if (!c)
		return Opt<Picture>();
	const uint64 now = s.now;
	if (!s.ui.iconMovies.contains(owner))
		s.ui.iconMovies[owner] = Tup2<uint64, Opt<uint64> >(0, Opt<uint64>());
	Tup2<uint64, Opt<uint64> > &e = s.ui.iconMovies[owner];
	if (hovered && e.second.isNone())
		e.second = Opt<uint64>(now);
	else if (!hovered && e.second.isSome())
		e = Tup2<uint64, Opt<uint64> >(e.first + satSub64(now, *e.second), Opt<uint64>());
	const uint64 t = e.first + (e.second ? satSub64(now, *e.second) : 0);
	return s.frame(*c, t, true, s.gameLang);
}

void drawRolloverText(Session &s, Bytes &fb, uint32 o, Arr<int16, 4> r) {
	if (!s.r.w.barModes().second)
		return;
	const Opt<uint32> ta = s.r.w.iconRollover(o).second;
	if (!ta)
		return;
	const Opt<Chars> tc = s.r.w.lineText(*ta);
	if (!tc)
		return;
	const Common::String t = charsToString(*tc);
	const TextFace *f = arial12();
	if (!f) {
		const int32 w = (int32)charCount(t) * 8;
		const int32 x = CLIP<int32>(((int32)r[0] + (int32)r[2]) / 2 - w / 2, 3, MAX<int32>(SCREEN_W - w, 3));
		fontText(fb, x, (int32)r[3] + 2, t, ROLLOVER_TEXT);
		return;
	}
	const int32 w = f->width(t);
	const int32 x = CLIP<int32>(((int32)r[0] + (int32)r[2]) / 2 - w / 2, 3, MAX<int32>(SCREEN_W - w, 3));
	f->draw(fb, x, (int32)r[3] + 2, t, ROLLOVER_TEXT);
}

const uint32 SLOT_ITEMS[6] = {0x1427c, 0x1427d, 0x1427e, 0x1438a, 0x1438b, 0x1438c};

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

void drawTextIn(Bytes &fb, Arr<int32, 4> r, const Common::StringArray &lines, bool caret, bool phone, Arr<byte, 3> ink) {
	if (phone) {
		const TextFace *f = courier15Bold();
		if (f) {
			const uint fit = (uint)MAX<int32>((r[2] - r[0] - 1) / MAX<int32>(f->advance, 1), 0);
			for (uint i = 0; i < lines.size(); i++) {
				const int32 y = r[1] + (int32)i * PHONE_LINE_H;
				if (y >= r[3])
					break;
				f->drawClip(fb, r[0], y, takeChars(lines[i], fit), PHONE_TEXT, r[3]);
			}
			return;
		}
	}
	const int32 n = (int32)MAX<uint>(lines.size(), 1);
	const int32 top = (n * LINE_H_262 <= r[3] - r[1] && n == 1) ? r[1] + (r[3] - r[1] - LINE_H_262) / 2 : r[1];
	int32 end = r[0] + 1;
	for (uint i = 0; i < lines.size(); i++) {
		const int32 y = top + (int32)i * LINE_H_262;
		if (y >= r[3])
			break;
		// clip to the region's right: whole characters
		const uint fit = (uint)MAX<int32>((r[2] - r[0] - 1) / CHAR_W, 0);
		end = drawCourierClip(fb, r[0] + 1, y, takeChars(lines[i], fit), ink, r[3]);
	}
	if (caret) {
		const int32 y = top + 1;
		fill(fb, end, y, end + 1, MIN<int32>(y + LINE_H_262 - 2, r[3]), ink);
	}
}

/** The calendar date of a day variable's value: values above 10 count from 10, the index is clamped to 0..=7; day
 * index 0 is March 29, 1996, index k is April k + 1 (the first day of the case is April 2). */
Common::String gameDate(int32 day) {
	const int32 index = CLIP<int32>(day > 10 ? day - 10 : day, 0, 7);
	if (index == 0)
		return "March 29, 1996";
	return Common::String::format("April %d, 1996", (int)(index + 1));
}

/** A time variable's value (hours · 100 + minutes) on a 12-hour clock, wrapping past midnight. */
Common::String clockTime(int32 time) {
	const int32 DAY_MINUTES = 24 * 60;
	int32 minutes = (time / 100 * 60 + time % 100) % DAY_MINUTES;
	if (minutes < 0)
		minutes += DAY_MINUTES; // rem_euclid
	const int32 hour = minutes / 60, minute = minutes % 60;
	const int32 shownHour = hour % 12 == 0 ? 12 : hour % 12;
	return Common::String::format("%d:%02d %s", (int)shownHour, (int)minute, hour < 12 ? "AM" : "PM");
}

bool fullScreenShown(const Session &s) {
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
	for (uint i = 0; i < ls.size(); i++)
		if (FULL_SCREEN_LAYOUTS.contains(ls[i].first))
			return true;
	return false;
}

} // End of anonymous namespace

void drawDbox(Session &s, Bytes &fb) {
	const Opt<DboxLayout> ol = s.r.w.dboxLayout();
	if (!ol)
		return;
	const DboxLayout &l = *ol;
	const int32 bx = l.rect[0], by = l.rect[1];
	// H502: the HISTORY panel selected → folder-history.pic (0x87c8), else folder-talk.pic
	const uint32 pic = (l.tab == 1 && s.picture(BOX_HISTORY) != nullptr) ? BOX_HISTORY : BOX_TALK;
	const Picture *pp = s.picture(pic);
	if (pp) {
		blitFn(fb, bx, by, *pp, [](int32 px, int32 py, Arr<byte, 3> src, Arr<byte, 3> dst) -> OptPx {
			if (src == KEY)
				return OptPx();
			if (src == Arr<byte, 3>{0, 0, 0} && py >= BODY_TOP) {
				(void)px;
				return OptPx(Arr<byte, 3>{darken(dst[0]), darken(dst[1]), darken(dst[2])});
			}
			return OptPx(src);
		});
	} else {
		// no picture file: a plain frame where the box is
		fill(fb, bx, by + BODY_TOP, bx + BOX_W, by + BOX_H, Arr<byte, 3>{0, 0, 0});
		rect(fb, bx, by + BODY_TOP, bx + BOX_W - 1, by + BOX_H - 1, Arr<byte, 3>{30, 30, 30});
		const Arr<int32, 4> c = {l.close[0], l.close[1], l.close[2], l.close[3]};
		rect(fb, c[0], c[1], c[2] - 1, c[3] - 1, Arr<byte, 3>{191, 191, 191});
	}
	// H305: no line in the HISTORY panel → its tab is covered by the dimmed patch
	if (!s.r.w.dboxHasHistory() && l.tab == 0) {
		const Picture *pa = s.picture(HISTORY_PATCH.first);
		const Opt<Picture> patch = pa ? Opt<Picture>(*pa) : Opt<Picture>();
		const Picture *pb = s.picture(BOX_TALK);
		const Opt<Picture> boxpic = pb ? Opt<Picture>(*pb) : Opt<Picture>();
		if (patch && boxpic) {
			const Picture &bp = *boxpic;
			const int32 px0 = bx + HISTORY_PATCH.second, py0 = by + HISTORY_PATCH.third;
			blitFn(fb, px0, py0, *patch, [&](int32 x, int32 y, Arr<byte, 3> src, Arr<byte, 3>) -> OptPx {
				if (src == KEY)
					return OptPx();
				const uint sx = (uint)(HISTORY_PATCH.second + x + HISTORY_PATCH_SHIFT);
				const uint sy = (uint)(HISTORY_PATCH.third + y);
				const uint o = (sy * bp.width + MIN<uint>(sx, bp.width - 1)) * 3;
				Arr<byte, 3> c = {bp.rgb[o], bp.rgb[o + 1], bp.rgb[o + 2]};
				if (c == KEY)
					c = Arr<byte, 3>{30, 30, 30};
				return OptPx(Arr<byte, 3>{f2u8((float)c[0] * HISTORY_PATCH_KEEP), f2u8((float)c[1] * HISTORY_PATCH_KEEP),
				                          f2u8((float)c[2] * HISTORY_PATCH_KEEP)});
			});
		}
	}
	const Common::Array<Tup3<uint32, Arr<int16, 4>, Common::String> > rowsAll = s.r.w.dboxLineTexts();
	const int32 panelTop = by + TALK[1];
	const int32 panelBottom = by + TALK[3];
	// H304: the scrollbar appears when the rows do not fit the talk panel; H1810: the thumb at the scroller's position
	if (l.scroll) {
		const DboxScroller &sc = *l.scroll;
		boxPart(s, fb, DBOX_SCROLL_UP, bx, by, SCROLL_ALPHA);
		boxPart(s, fb, DBOX_SCROLL_BAR, bx, by, 1.0f);
		boxPart(s, fb, Tup3<uint32, int32, int32>(DBOX_SCROLL_THUMB.first, DBOX_SCROLL_THUMB.second, (int32)sc.thumb[1] - by),
		        bx, by, SCROLL_ALPHA);
		boxPart(s, fb, DBOX_SCROLL_DOWN, bx, by, SCROLL_ALPHA);
	}
	Opt<uint32> hover;
	if (s.mouse) {
		const Opt<Clickable> c = s.r.hit(s.mouse->first, s.mouse->second);
		if (c)
			hover = Opt<uint32>(c->owner);
	}
	for (uint k = 0; k < rowsAll.size(); k++) {
		const uint32 conv = rowsAll[k].first;
		const Arr<int16, 4> &r = rowsAll[k].second;
		const Common::U32String u = rowsAll[k].third.decode(Common::kUtf8);
		Chars chars;
		for (uint i = 0; i < u.size(); i++)
			chars.push_back(u[i]);
		const bool history = l.tab == 1 && s.r.w.rules.h2120HistoryRowColour;
		const bool hovered = hover == Opt<uint32>(conv);
		const Arr<byte, 3> col = !history ? (hovered ? TEXT_HOVER : DBOX_TEXT) : (hovered ? TEXT_HISTORY_HOVER : TEXT_HISTORY);
		const Common::Array<Chars> rows = wrapLines(Slice<uint32>(chars), TALK[2] - TALK[0], CHAR_W);
		const int32 top0 = k < l.tops.size() ? l.tops[k] : (int32)r[1];
		for (uint i = 0; i < rows.size(); i++) {
			const int32 top = top0 + (int32)i * LINE_H_262;
			if (top >= panelBottom)
				break; // H304: text below the panel is scrolled out of view (clipped at its bottom)
			if (top + LINE_H_262 <= panelTop)
				continue; // H1810: scrolled out above the panel
			drawCourierClipRows(fb, r[0], top, charsToString(rows[i]), col, panelTop, panelBottom);
		}
	}
}

void drawBars(Session &s, Bytes &fb) {
	Common::Array<Tup2<uint32, Arr<int16, 4> > > placed;
	for (uint i = 0; i < s.r.iconBars.placed.size(); i++) {
		const uint32 o = s.r.iconBars.placed[i];
		if (!contains(s.r.active, o) || !s.r.iconBars.rects.contains(o))
			continue;
		placed.push_back(Tup2<uint32, Arr<int16, 4> >(o, s.r.iconBars.rects[o].second));
	}
	const Opt<uint32> hovered = hoveredIcon(s);
	// H309: a Roll Into lights the icon (FUN_004631b0); a re-display of the bar (a state change rebuilds the icon's
	// display with frame 0) puts it out until the next Roll Into
	if (hovered != s.ui.prevHover) {
		s.ui.prevHover = hovered;
		s.ui.lit = hovered;
	}
	const Common::Array<uint32> nowPlaced = s.r.iconBars.placed;
	if (s.ui.placed && !(*s.ui.placed == nowPlaced))
		s.ui.lit = Opt<uint32>();
	s.ui.placed = Opt<Common::Array<uint32> >(nowPlaced);
	if (hovered.isNone())
		s.ui.lit = Opt<uint32>();
	for (uint i = 0; i < placed.size(); i++) {
		const uint32 o = placed[i].first;
		const Arr<int16, 4> r = placed[i].second;
		const Opt<uint32> ro = s.r.w.iconRollover(o).first;
		// H309: the roll-over picture while the pointer is on the icon. The original also keeps an inventory item lit
		// after Roll Out Of when it is the held object's item — not modelled: fo-060 k11 shows the selected badge with
		// its normal picture
		const bool lit = s.ui.lit == Opt<uint32>(o);
		if (aiDraw(s, fb, o, r[0], r[1]))
			continue; // H621 / H622: the AI icon (ai.h)
		const Opt<uint32> a = (ro && lit) ? ro : s.r.w.iconPicture(o);
		if (!a)
			continue;
		const Opt<Picture> p = (ro.isNone() && s.r.w.rules.h1923IconMovieOnHover)
		                           ? iconMovieFrame(s, o, *a, hovered == Opt<uint32>(o))
		                           : assetFrame(s, *a);
		if (p)
			blit(fb, r[0], r[1], *p);
	}
	Common::Array<uint32> gone;
	for (Common::HashMap<uint32, Tup2<uint64, Opt<uint64> > >::const_iterator it = s.ui.iconMovies.begin();
	     it != s.ui.iconMovies.end(); ++it) {
		bool keep = false;
		for (uint i = 0; i < placed.size(); i++)
			if (placed[i].first == it->_key)
				keep = true;
		if (!keep)
			gone.push_back(it->_key);
	}
	for (uint i = 0; i < gone.size(); i++)
		s.ui.iconMovies.erase(gone[i]);
	if (s.ui.lit) {
		for (uint i = 0; i < placed.size(); i++)
			if (placed[i].first == *s.ui.lit) {
				drawRolloverText(s, fb, placed[i].first, placed[i].second);
				break;
			}
	}
}

Opt<uint32> hoveredIcon(const Session &s) {
	if (!s.mouse)
		return Opt<uint32>();
	const Opt<Clickable> c = s.r.hit(s.mouse->first, s.mouse->second);
	if (!c)
		return Opt<uint32>();
	return s.r.iconBars.rects.contains(c->owner) ? Opt<uint32>(c->owner) : Opt<uint32>();
}

Opt<Picture> assetFrame(Session &s, uint32 a) {
	const Picture *p = s.picture(a);
	if (p)
		return Opt<Picture>(*p);
	const Opt<Clip> c = s.clip(a);
	if (!c)
		return Opt<Picture>();
	const uint64 now = s.now;
	return s.frame(*c, now, true, s.gameLang);
}

void drawItemTexts(Session &s, Bytes &fb) {
	const Common::Array<Tup3<uint32, Common::String, bool> > typed = s.r.w.typedTexts();
	for (uint i = 0; i < typed.size(); i++) {
		const uint32 item = typed[i].first;
		if (computerHandles(s, item))
			continue;
		const Opt<Arr<int32, 4> > r = itemRect(s, item);
		if (!r)
			continue;
		Common::String shown;
		if (item == 0xc68c || item == 0xc898) {
			const uint n = charCount(typed[i].second);
			for (uint k = 0; k < n; k++)
				shown += '*';
		} else {
			shown = typed[i].second;
		}
		bool slot = false;
		for (uint k = 0; k < ARRAYSIZE(SLOT_ITEMS); k++)
			if (SLOT_ITEMS[k] == item)
				slot = true;
		const Arr<byte, 3> ink = slot ? SLOT_TEXT : ITEM_TEXT;
		Common::StringArray one;
		one.push_back(shown);
		drawTextIn(fb, *r, one, typed[i].third, item == PHONE_DISPLAY, ink);
	}
	// text AssetRefs shown by items (H176, phone cards): every shown layout item whose asset has a text
	Common::Array<Tup2<uint32, uint32> > items;
	{
		const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
		for (uint li = 0; li < ls.size(); li++)
			for (uint k = 0; k < ls[li].second.size(); k++) {
				const Opt<uint32> a = ls[li].second[k].second;
				if (a && *a != 0)
					items.push_back(Tup2<uint32, uint32>(ls[li].second[k].first, *a));
			}
	}
	for (uint i = 0; i < items.size(); i++) {
		const uint32 item = items[i].first, a = items[i].second;
		if (!contains(s.r.active, a))
			continue;
		if (computerHandles(s, item))
			continue;
		const Opt<Chars> tc = s.r.w.lineText(a);
		if (!tc)
			continue;
		const Opt<Arr<int32, 4> > r = itemRect(s, item);
		if (!r)
			continue;
		const Common::String t = charsToString(*tc);
		Common::StringArray lines;
		const Common::StringArray crlf = splitStr(t, "\r\n");
		for (uint k = 0; k < crlf.size(); k++) {
			const Common::StringArray lf = splitStr(crlf[k], "\n");
			for (uint j = 0; j < lf.size(); j++)
				lines.push_back(lf[j]);
		}
		drawTextIn(fb, *r, lines, false, item == PHONE_DISPLAY, ITEM_TEXT);
	}
}

Opt<uint32> cursorId(const Session &s) {
	const Opt<CursorShape> sh = cursorShape(s);
	if (!sh)
		return Opt<uint32>();
	if (sh->tag == CursorShape::kShapeGame)
		return Opt<uint32>(sh->id);
	return Opt<uint32>();
}

void drawCursor(Session &s, Bytes &fb) {
	cursorDraw(s, fb);
}

Common::StringArray videoTextLines(const Common::String &text, int32 day, int32 time, int32 flag) {
	Common::StringArray lines;
	lines.push_back(text);
	Common::String d = gameDate(day);
	d.toUppercase();
	lines.push_back(d);
	if (flag == 1)
		lines.push_back(clockTime(time));
	return lines;
}

Opt<uint> videoTextShown(uint len, uint64 elapsed) {
	if (elapsed < VT_POST_MS)
		return Opt<uint>();
	const uint ticks = (uint)((elapsed - VT_POST_MS) / VT_TICK_MS);
	const uint64 fullTicks = (uint64)((len + VT_CHARS_PER_TICK - 1) / VT_CHARS_PER_TICK);
	// the tick after the text is complete arms the removal
	const uint64 end = VT_POST_MS + VT_TICK_MS * (fullTicks + 1) + VT_HOLD_MS;
	if (elapsed >= end)
		return Opt<uint>();
	return Opt<uint>(MIN<uint>(ticks * VT_CHARS_PER_TICK, len));
}

void drawVideoText(Session &s, Bytes &fb) {
	if (!s.r.w.videoText)
		return;
	const VideoText vt = *s.r.w.videoText;
	const Opt<Common::String> t = assetText(s.r.w, vt.asset);
	if (!t)
		return;
	const Common::StringArray vl = videoTextLines(*t, vt.day, vt.timeVal, vt.flag);
	Common::String full;
	for (uint i = 0; i < vl.size(); i++) {
		if (i > 0)
			full += "\n";
		full += vl[i];
	}
	const Opt<uint> n = videoTextShown(charCount(full), satSub64(s.now, vt.at));
	if (!n)
		return;
	const Common::String shown = takeChars(full, *n);
	const Common::StringArray lines = splitStr(full, "\n");
	// the object's rect is measured on the whole text (before the empty text is set): the position is fixed
	const int32 h = (int32)lines.size() * LINE_H_262;
	const int32 x = MOVIE_X + 15, y = (MOVIE_Y + (int32)FRAME_H) - 15 - h;
	const Common::StringArray sl = splitStr(shown, "\n");
	for (uint i = 0; i < sl.size(); i++)
		drawCourier(fb, x, y + (int32)i * LINE_H_262, sl[i], VIDEO_TEXT_COLOR);
}

void uiDraw(Session &s, Bytes &fb) {
	// Rust: debug_assert_eq!(fb.len(), SCREEN_W * SCREEN_H * 3) (a no-op in release builds)
	// H2340: the captions / video texts of the paused game's movie stay under a full-screen menu layout (H407) — its
	// picture covers the movie area
	const bool screen = fullScreenShown(s);
	if (!(screen && s.r.w.rules.h2340MenuScreenPauses)) {
		drawCaptions(s, fb);
		drawVideoText(s, fb);
	}
	drawItemTexts(s, fb);
	computerDraw(s, fb);  // H570–H578: the FBI computer's texts
	drawDocuments(s, fb); // H530: XT/n.xtx document texts (journal, Bible, notes)
	drawNotePad(s, fb);   // H624
	// HYPOTHESIS H407 (display, not traced): the menu's full-screen layouts (save 0x14269, load 0x142ca, options
	// 0xc24a, help 0xc51c) cover the icon bars and the dialogue box
	if (!screen) {
		drawBars(s, fb);
		if (!s.r.w.rules.h500LayoutsOverDbox)
			drawDbox(s, fb);
	}
	if (s.gameCursor)
		drawCursor(s, fb);
}

void drawDboxLayer(Session &s, Bytes &fb) {
	if (!fullScreenShown(s))
		drawDbox(s, fb);
}

Common::StringArray wrapWords(const Common::String &line, int32 width, FnRef<int32(const Common::String &)> measure) {
	Common::StringArray rows;
	Common::String cur;
	const Common::StringArray words = splitStr(line, " ");
	for (uint i = 0; i < words.size(); i++) {
		const Common::String &w = words[i];
		const Common::String cand = cur.empty() ? w : cur + " " + w;
		if (!cur.empty() && measure(cand) > width) {
			rows.push_back(cur);
			cur = w;
		} else {
			cur = cand;
		}
	}
	rows.push_back(cur);
	return rows;
}

void drawCaptions(Session &s, Bytes &fb) {
	const Common::Array<Caption> caps = s.captions();
	if (caps.empty())
		return;
	const int32 ox = MOVIE_X, oy = MOVIE_Y;
	const TextFace *face = arial12();
	auto measure = [&](const Common::String &t) -> int32 { return face ? face->width(t) : (int32)charCount(t) * 6; };
	for (uint ci = 0; ci < caps.size(); ci++) {
		const Caption &c = caps[ci];
		const int32 tl = c.track[0] + ox, tr = c.track[2] + ox;
		const int32 tt = MAX<int32>(c.track[1] + oy, 0), tb = MIN<int32>(c.track[3] + oy, SCREEN_H);
		if (tt >= tb)
			continue;
		if (!c.keyed)
			fill(fb, MAX<int32>(tl, 0), tt, MIN<int32>(tr, SCREEN_W), tb, Arr<byte, 3>{c.bg[0], c.bg[1], c.bg[2]});
		const int32 bl = c.textBox[0] + ox, bt = c.textBox[1] + oy, br = c.textBox[2] + ox;
		Common::StringArray rows;
		{
			// Rust `split(['\r', '\n'])`
			Common::StringArray parts;
			Common::String cur;
			for (uint i = 0; i < c.text.size(); i++) {
				if (c.text[i] == '\r' || c.text[i] == '\n') {
					parts.push_back(cur);
					cur.clear();
				} else {
					cur += c.text[i];
				}
			}
			parts.push_back(cur);
			for (uint i = 0; i < parts.size(); i++) {
				const Common::StringArray w = wrapWords(trimEnd(parts[i]), br - bl, measure);
				for (uint k = 0; k < w.size(); k++)
					rows.push_back(w[k]);
			}
		}
		const Arr<byte, 3> fg = {c.fg[0], c.fg[1], c.fg[2]};
		for (uint i = 0; i < rows.size(); i++) {
			const int32 base = bt + c.ascent + (int32)i * c.lineH;
			if (base > tb)
				break; // below the track: clipped
			const int32 w = measure(rows[i]);
			int32 x;
			if (c.justify == 1)
				x = bl + (br - bl - w) / 2;
			else if (c.justify == -1)
				x = br - w;
			else
				x = bl;
			if (face)
				face->drawClip(fb, x, base - face->ascent, rows[i], fg, tb);
			else
				fontText(fb, x, base - 6, rows[i], fg);
		}
	}
}

} // End of namespace XFiles
