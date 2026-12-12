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
#include "xfiles/world/dbox.h"
#include "xfiles/world/world.h"

namespace XFiles {

// Dialogue box interaction (H135–H139; all static decode + post-hoc, NOT traced: no trace up to fo-030 has a click on
// a VCConversation). H126 (in `world.cpp`) builds the box; this file models what a click on one of its lines does, how
// the list of lines changes, how the box closes, and where it is on screen (RE_NOTES H135–H139).
//
// - H135 — click on a Conversation line (FUN_0046d0d0): history bookkeeping if its history flag is 1; the box gets a
//   state-0 command; a play sequence is built of the first enabled AssetRef of f30, then of f34 (f38 only on the replay
//   path) and posted; then the Mouse Click fires on the Conversation (TL f3c event 0). Nothing to play → fire, removal
//   of the Conversation and box state 1.
// - H136 — box geometry / hit test: box picture = AssetRef 0x87c9 (x.pff 247, 246×120), placed at x = CharView region
//   left + (region width − 246) / 2 (clamped to the screen), y = 0x11d; talk panel rect = (11,20) size 212×90; close
//   box = (234,16)–(241,24); the TALK / HISTORY tabs. Lines: one wrapped text block per Conversation in build order
//   (fo-027 580.86–581.06). H161: the line height — Courier New −12 → 14 px (`LINE_H`), gap 7 (`LINE_GAP`).
// - H137 — close: a click in the close box → box state 0 and removal of every Conversation (Deact, then its asset).
// - H138 — list update: a type-3 Enable of a member of the open box's list builds its Conversation (TL f3c), posts it
//   and, if the box is active, gives it state 1; a Disable of a built one removes it at once.
// - H139 — end of the played sequence: the Conversation gets cmd 0xd: removed if it is disabled by then (C15); then
//   the View / CharViews / Explorables / nav-hotspots get the re-show command (fo-033 D3).
// - H160 — the View's re-show command (FUN_0041c740): when media cell (10,4) is not raised, the app's box, if inactive
//   and not to be removed, gets state 1 (fo-033 166.52 → 183.13).

namespace {

/** A blob byte read as a char (kind-4 texts) → its cp1251 letter (Cyrillic А..я, Ё, ё); other chars unchanged. */
uint32 cp1251(uint32 c) {
	if (c >= 0xc0 && c <= 0xff)
		return 0x410 + c - 0xc0;
	if (c == 0xa8)
		return 0x401; // 'Ё'
	if (c == 0xb8)
		return 0x451; // 'ё'
	return c;
}

Arr<int16, 4> r16(const Arr<int32, 4> &r) {
	return Arr<int16, 4>{(int16)r[0], (int16)r[1], (int16)r[2], (int16)r[3]};
}

/** Rust `str::parse::<usize>()` of the bytes [p, p + n) (optional '+', then decimal digits, no overflow). */
bool parseUsize(const byte *p, uint n, uint64 &out) {
	uint i = 0;
	if (n > 0 && p[0] == '+')
		i = 1;
	if (i >= n)
		return false;
	uint64 v = 0;
	for (; i < n; i++) {
		if (p[i] < '0' || p[i] > '9')
			return false;
		const uint64 d = p[i] - '0';
		if (v > (~(uint64)0 - d) / 10)
			return false;
		v = v * 10 + d;
	}
	out = v;
	return true;
}

/** Rust `str::chars()` of a (valid) UTF-8 Common::String. */
Chars utf8Chars(const Common::String &s) {
	Chars r;
	const byte *p = (const byte *)s.c_str();
	const uint n = s.size();
	uint i = 0;
	while (i < n) {
		const byte b = p[i];
		uint32 c;
		uint len;
		if (b < 0x80) {
			c = b;
			len = 1;
		} else if ((b & 0xe0) == 0xc0) {
			c = b & 0x1f;
			len = 2;
		} else if ((b & 0xf0) == 0xe0) {
			c = b & 0x0f;
			len = 3;
		} else {
			c = b & 0x07;
			len = 4;
		}
		for (uint k = 1; k < len && i + k < n; k++)
			c = (c << 6) | (p[i + k] & 0x3f);
		r.push_back(c);
		i += len;
	}
	return r;
}

/** Rust `chars.into_iter().collect::<String>()`: UTF-8 encoding of the code points. */
Common::String charsToString(const Chars &cs) {
	Common::String s;
	for (uint i = 0; i < cs.size(); i++) {
		const uint32 c = cs[i];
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

/** Rust `to_ascii_lowercase` */
Common::String asciiLower(const Common::String &s) {
	Common::String r;
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		r += c;
	}
	return r;
}

/** Rust `f64::round()` (half away from zero) then `as usize` (saturating, NaN -> 0). */
uint roundToUsize(double v) {
	if (!(v > 0.0))
		return 0;
	const double r = floor(v + 0.5);
	if (r >= 4294967295.0)
		return 0xffffffffu;
	return (uint)r;
}

/** H1409: the first blob entry's movie file of AssetRef `x` (lower case). */
Opt<Common::String> movieFile(const Hdb &h, uint32 x) {
	Opt<Record> r = h.read(Cls::ASSET_REF, x);
	if (r.isNone())
		return Opt<Common::String>();
	Opt<BlobRef> b = r->blob("asset");
	if (b.isNone())
		return Opt<Common::String>();
	const byte *bytes = h.blobBytes(*b);
	if (!bytes)
		return Opt<Common::String>();
	AssetBlob blob;
	if (!AssetBlob::parse(bytes, b->len, r->u32("f40"), blob) || blob.entries.empty())
		return Opt<Common::String>();
	return Opt<Common::String>(asciiLower(blob.entries[0].file));
}

/** H1409: the two AssetRefs' first blob entries name the same movie file */
bool sameMovie(const Hdb &h, uint32 a, uint32 b) {
	Opt<Common::String> x = movieFile(h, a), y = movieFile(h, b);
	return x.isSome() && y.isSome() && *x == *y;
}

} // End of anonymous namespace

Tup2<int32, int32> wrapBlock(Slice<uint32> text, int32 wrap, int32 charW) {
	Common::Array<Chars> lines = wrapLines(text, wrap, charW);
	const uint max = (uint)MAX<int32>(wrap / charW, 1);
	uint widest = 0;
	for (uint i = 0; i < lines.size(); i++)
		widest = MAX<uint>(widest, lines[i].size());
	return Tup2<int32, int32>((int32)MIN<uint>(widest, max) * charW, (int32)lines.size());
}

Common::Array<Chars> wrapLines(Slice<uint32> text, int32 wrap, int32 charW) {
	const uint max = (uint)MAX<int32>(wrap / charW, 1);
	Common::Array<Chars> lines;
	lines.push_back(Chars());
	// Rust `text.split(|&c| c == ' ')`: every run between spaces, empty ones included
	uint i = 0, from = 0;
	for (uint p = 0; p <= text.size(); p++) {
		if (p < text.size() && text[p] != ' ')
			continue;
		Slice<uint32> w = text.sub(from, p);
		Chars &cur = lines.back();
		if (i == 0) {
			for (uint k = 0; k < w.size(); k++)
				cur.push_back(w[k]);
		} else if (cur.size() + 1 + w.size() <= max) {
			cur.push_back(' ');
			for (uint k = 0; k < w.size(); k++)
				cur.push_back(w[k]);
		} else {
			lines.push_back(w.toVec());
		}
		i++;
		from = p + 1;
	}
	return lines;
}

Common::Array<int32> scrollRows(Slice<int32> entries, int32 line) {
	Common::Array<int32> v;
	for (uint i = 0; i < entries.size(); i++) {
		const int32 n = entries[i];
		if (i > 0)
			v.push_back(line / 2);
		for (int32 k = 0; k < MAX<int32>(n, 0); k++)
			v.push_back(line);
	}
	return v;
}

uint scrollMax(Slice<int32> rows, int32 viewH) {
	int32 total = 0;
	for (uint i = 0; i < rows.size(); i++)
		total += rows[i];
	int32 off = 0;
	for (uint k = 0; k < rows.size(); k++) {
		if (total - off <= viewH)
			return k;
		off += rows[k];
	}
	return rows.size();
}

uint scrollStep(Slice<int32> rows, int32 viewH, int32 line, uint first, uint max, Scroll step) {
	first = MIN(first, max);
	auto off = [&](uint k) {
		int32 s = 0;
		const uint e = MIN<uint>(k, rows.size());
		for (uint i = 0; i < e; i++)
			s += rows[i];
		return s;
	};
	const int32 page = viewH - line;
	switch (step) {
	case kScrollLineUp:
		return first > 0 ? first - 1 : 0;
	case kScrollLineDown:
		return MIN(first + 1, max);
	case kScrollPageDown: {
		uint k = first;
		while (k < max && off(k + 1) - off(first) <= page)
			k += 1;
		return MAX(k, MIN(first + 1, max));
	}
	case kScrollPageUp:
	default: {
		if (off(first) <= viewH - MIN(line, line / 2))
			return 0;
		uint k = first;
		while (k > 0 && off(first) - off(k - 1) <= page)
			k -= 1;
		return MIN(k, first > 0 ? first - 1 : 0);
	}
	}
}

Opt<DboxLayout> World::dboxLayout() const {
	if (!rules.h136DboxHit)
		return Opt<DboxLayout>();
	return layoutAny();
}

Opt<DboxLayout> World::layoutAny() const {
	if (!dboxShown)
		return Opt<DboxLayout>();
	if (dbox.isNone())
		return Opt<DboxLayout>();
	const uint32 cv = dbox->first, list = dbox->second;
	const Common::Array<Tup2<uint32, Opt<uint32> > > &convs = dbox->third;
	Arr<int32, 4> region;
	{
		Opt<Record> rec = h->read(Cls::CHAR_VIEW, cv);
		const Value *v = rec.isSome() ? rec->field("f2c") : nullptr;
		if (!v || v->tag != Value::kRegionv)
			return Opt<DboxLayout>();
		for (uint i = 0; i < 4; i++)
			region[i] = (int32)v->rect[i];
	}
	// H136: centred under the CharView's region (the division truncates toward 0), clamped to the screen
	const bool h262 = rules.h262DboxRows;
	const int32 lo = h262 ? VIEW_X[0] : 0, hi = h262 ? VIEW_X[1] : SCREEN_W;
	int32 x = region[0] + (region[2] - region[0] - BOX_W) / 2;
	if (x + BOX_W > hi)
		x = hi - BOX_W;
	x = MAX(x, lo);
	const int32 y = BOX_Y;
	auto at = [&](const Arr<int32, 4> &r) { return Arr<int32, 4>{x + r[0], y + r[1], x + r[2], y + r[3]}; };
	const Arr<int32, 4> panel = at(TALK);
	Common::Array<Tup2<uint32, Arr<int16, 4> > > lines;
	Common::Array<int32> tops;
	int32 top = panel[1];
	// H502: the selected panel — the HISTORY panel holds the history-set lines (same rect)
	const byte tab = rules.h502DboxHistoryTab ? dboxTab : 0;
	// H1810: the panel's entries (Conversation, width, line count), then the scroller's offset
	Common::Array<Tup3<uint32, int32, int32> > entries;
	// a line only for a Conversation whose f2c asset object exists (a text asset; FUN_0041c4d0)
	for (uint i = 0; i < convs.size(); i++) {
		const uint32 c = convs[i].first;
		const Opt<uint32> a = convs[i].second;
		if (a.isNone())
			continue;
		if (h262) {
			// a Conversation in the history set goes to the HISTORY panel, not the talk panel
			if (contains(convHistory, c) != (tab == 1))
				continue;
			const Chars text = lineText(*a).unwrapOr(Chars());
			const Tup2<int32, int32> wn = wrapBlock(text, TALK[2] - TALK[0], CHAR_W);
			entries.push_back(Tup3<uint32, int32, int32>(c, wn.first, wn.second));
			continue;
		}
		if (top + LINE_H > panel[3])
			break; // below the panel (scrolling not modelled)
		lines.push_back(Tup2<uint32, Arr<int16, 4> >(c, r16(Arr<int32, 4>{panel[0], top, panel[2], top + LINE_H})));
		tops.push_back(top);
		top += LINE_H + LINE_GAP;
	}
	Opt<DboxScroller> scroll;
	if (h262) {
		const int32 viewH = panel[3] - panel[1];
		Common::Array<int32> ns;
		for (uint i = 0; i < entries.size(); i++)
			ns.push_back(entries[i].third);
		const Common::Array<int32> rows = scrollRows(ns, LINE_H_262);
		const uint max = rules.h1810DboxScroll ? scrollMax(rows, viewH) : 0;
		const uint first = MIN(dboxScroll[(uint)tab & 1], max);
		int32 offset = 0;
		for (uint i = 0; i < MIN<uint>(first, rows.size()); i++)
			offset += rows[i];
		top -= offset;
		for (uint i = 0; i < entries.size(); i++) {
			const uint32 c = entries[i].first;
			const int32 w = entries[i].second, n = entries[i].third;
			const int32 bottom = top + n * LINE_H_262;
			if (top >= panel[3])
				break; // below the panel (clipped, H304)
			// H1810: the lines are hit-tested only inside the view rect: a line scrolled out above the panel is not
			// hit, a partly shown one only on its shown part
			if (bottom > panel[1]) {
				lines.push_back(Tup2<uint32, Arr<int16, 4> >(
					c, r16(Arr<int32, 4>{panel[0], MAX(top, panel[1]), panel[0] + w, MIN(bottom, panel[3])})));
				tops.push_back(top);
			}
			top = bottom + LINE_H_262 / 2; // the gap = line height / 2 (H161)
		}
		if (max > 0) {
			const int32 trav = (SCROLL_BAR[3] - SCROLL_BAR[1]) - THUMB_H;
			// (bar - thumb) / (positions - 1) x index, truncated (HYPOTHESIS H1811 for the operand order)
			const int32 ty = SCROLL_BAR[1] + (int32)((double)trav / (double)max * (double)first);
			DboxScroller sc;
			sc.first = first;
			sc.max = max;
			sc.offset = offset;
			sc.up = r16(at(SCROLL_UP));
			sc.bar = r16(at(SCROLL_BAR));
			sc.down = r16(at(SCROLL_DOWN));
			sc.thumb = r16(at(Arr<int32, 4>{SCROLL_BAR[0], ty, SCROLL_BAR[2], ty + THUMB_H}));
			scroll = Opt<DboxScroller>(sc);
		}
	}
	DboxLayout l;
	l.list = list;
	l.rect = r16(Arr<int32, 4>{x, y, x + BOX_W, y + BOX_H});
	l.close = r16(at(CLOSE));
	l.lines = lines;
	l.tab = tab;
	l.tabs[0] = r16(at(TAB_TALK));
	l.tabs[1] = r16(at(TAB_HISTORY));
	l.scroll = scroll;
	l.panel = r16(panel);
	l.tops = tops;
	return Opt<DboxLayout>(l);
}

Common::Array<int32> World::dboxRows() const {
	if (dbox.isNone())
		return Common::Array<int32>();
	const Common::Array<Tup2<uint32, Opt<uint32> > > &convs = dbox->third;
	const byte tab = rules.h502DboxHistoryTab ? dboxTab : 0;
	Common::Array<int32> n;
	for (uint i = 0; i < convs.size(); i++) {
		const uint32 c = convs[i].first;
		const Opt<uint32> a = convs[i].second;
		if (!(a.isSome() && contains(convHistory, c) == (tab == 1)))
			continue;
		const Chars text = lineText(*a).unwrapOr(Chars());
		n.push_back(wrapBlock(text, TALK[2] - TALK[0], CHAR_W).second);
	}
	return scrollRows(n, LINE_H_262);
}

uint World::dboxScrollTab() const {
	return (uint)(rules.h502DboxHistoryTab ? dboxTab : 0) & 1;
}

void World::dboxScrollStep(Scroll step) {
	Opt<DboxLayout> l = dboxLayout();
	if (l.isNone() || l->scroll.isNone())
		return;
	const DboxScroller sc = *l->scroll;
	const Common::Array<int32> rows = dboxRows();
	const uint tab = dboxScrollTab();
	dboxScroll[tab] = scrollStep(rows, TALK[3] - TALK[1], LINE_H_262, sc.first, sc.max, step);
}

void World::dboxBarPress(int32 y) {
	Opt<DboxLayout> l = dboxLayout();
	if (l.isNone() || l->scroll.isNone())
		return;
	const DboxScroller sc = *l->scroll;
	if (y >= (int32)sc.thumb[1] && y < (int32)sc.thumb[3])
		dboxDrag = Opt<int32>(y - (int32)sc.thumb[1]);
	else if (y < (int32)sc.thumb[1])
		dboxScrollStep(kScrollPageUp);
	else
		dboxScrollStep(kScrollPageDown);
}

void World::dboxDragTo(int32 x, int32 y) {
	if (dboxDrag.isNone())
		return;
	const int32 grab = *dboxDrag;
	Opt<DboxLayout> l = dboxLayout();
	if (l.isNone() || l->scroll.isNone())
		return;
	const DboxScroller sc = *l->scroll;
	if (x < (int32)sc.thumb[0] - 30 || x > (int32)sc.thumb[2] + 30)
		return;
	const int32 top = (int32)sc.bar[1], bottom = (int32)sc.bar[3] - THUMB_H;
	int32 want = y - grab;
	if (want < top)
		want = top;
	if (want > bottom)
		want = bottom;
	const double step = (double)(bottom - top) / (double)sc.max;
	const uint k = MIN(roundToUsize((double)(want - top) / step), sc.max);
	const uint tab = dboxScrollTab();
	dboxScroll[tab] = k;
}

Opt<Chars> World::lineText(uint32 a) const {
	Opt<Record> r = h->read(Cls::ASSET_REF, a);
	if (r.isNone())
		return Opt<Chars>();
	if ((r->u32("f40") & 7) == 4) {
		Opt<BlobRef> br = r->blob("asset");
		if (br.isNone())
			return Opt<Chars>();
		const byte *b = h->blobBytes(*br);
		if (!b)
			return Opt<Chars>();
		const uint64 blen = br->len;
		if (blen < 1)
			return Opt<Chars>();
		const uint64 n = b[0];
		if (1 + n > blen)
			return Opt<Chars>();
		uint64 len;
		if (!parseUsize(b + 1, (uint)n, len))
			return Opt<Chars>();
		if (len > blen || 1 + n + len > blen)
			return Opt<Chars>();
		Chars res;
		for (uint64 i = 0; i < len; i++)
			res.push_back(cp1251((uint32)b[1 + n + i]));
		return Opt<Chars>(res);
	}
	Opt<Common::String> t = assetText(*this, a);
	if (t.isNone())
		return Opt<Chars>();
	return Opt<Chars>(utf8Chars(*t));
}

Common::Array<Tup3<uint32, Arr<int16, 4>, Common::String> > World::dboxLineTexts() const {
	Common::Array<Tup3<uint32, Arr<int16, 4>, Common::String> > res;
	Opt<DboxLayout> l = dboxLayout();
	if (l.isNone())
		return res;
	if (dbox.isNone())
		return res;
	const Common::Array<Tup2<uint32, Opt<uint32> > > &convs = dbox->third;
	for (uint i = 0; i < l->lines.size(); i++) {
		const uint32 c = l->lines[i].first;
		Opt<uint32> a;
		for (uint k = 0; k < convs.size(); k++)
			if (convs[k].first == c) {
				a = convs[k].second;
				break;
			}
		Common::String t;
		if (a.isSome()) {
			Opt<Chars> v = lineText(*a);
			if (v.isSome())
				t = charsToString(*v);
		}
		res.push_back(Tup3<uint32, Arr<int16, 4>, Common::String>(c, l->lines[i].second, t));
	}
	return res;
}

bool World::dboxHasHistory() const {
	if (dbox.isNone())
		return false;
	for (uint i = 0; i < dbox->third.size(); i++)
		if (contains(convHistory, dbox->third[i].first))
			return true;
	return false;
}

uint World::dboxTalkLines() const {
	if (dbox.isNone())
		return 0;
	uint n = 0;
	for (uint i = 0; i < dbox->third.size(); i++) {
		const uint32 c = dbox->third[i].first;
		if (!isEnabled(Cls::CONVERSATION, c))
			continue;
		if (rules.h262DboxRows && contains(convHistory, c))
			continue;
		n++;
	}
	return n;
}

void World::dboxSelectTab(byte tab) {
	if (rules.h502DboxHistoryTab && dbox.isSome() && dboxShown)
		dboxTab = MIN<byte>(tab, 1);
}

bool World::dboxLine(uint32 conv) const {
	Opt<DboxLayout> l = layoutAny();
	if (l.isNone())
		return false;
	for (uint i = 0; i < l->lines.size(); i++)
		if (l->lines[i].first == conv)
			return true;
	return false;
}

bool World::conversationClicked(uint32 conv) {
	Opt<Record> r = h->read(Cls::CONVERSATION, conv);
	auto f = [&](const char *n) { return r.isSome() ? r->u32(n) : 0; };
	const uint32 f30 = f("f30"), f34 = f("f34"), f38 = f("f38");
	// H503: a line of the HISTORY panel (not in the talk list) is a replay
	const bool replay = rules.h503HistoryReplay && rules.h262DboxRows && contains(convHistory, conv);
	// history flag == 1 → talk/history bookkeeping, no registration or event; H262: a talk line moves to the history
	// with count 1; a history line only counts up (the count is not modelled)
	// C231: only a line whose HDB f40 is set (0xff; 0 → the line stays on the talk panel, e.g. the bum's hint row)
	const bool kept = rules.c231ConvHistoryFlag && f("f40") == 0;
	if (rules.h262DboxRows && !kept && !contains(convHistory, conv))
		listAdd(convHistory, conv, rules.h1602SortedLists);
	if (!ideaAnswerPlaying) {
		// C107: an idea's answer comes after the box's state 0 at the icon's button down (no second state command)
		dboxState(false); // the box's state 0 (lines leave the talk list)
	}
	// H503 / H863 (R31: fo-096 replays 0x590e as f30 0x4e75, f38 0x529a, no f34): the replay's count path
	// (FUN_004e9440) — the core takes the likeliest outcome (r1 < 9, r2 ≥ 4: p = 0.56, the traced one): f30, f38.
	// Without an f38 asset no draw is made and f34 is played
	const bool hasF38 = firstEnabledAsset(f38).isSome();
	const bool tailPath = !(replay && hasF38);
	Common::Array<uint32> lists;
	lists.push_back(f30);
	lists.push_back(replay && hasF38 ? f38 : f34);
	Common::Array<uint32> assets;
	for (uint i = 0; i < lists.size(); i++) {
		Opt<uint32> a = firstEnabledAsset(lists[i]);
		if (a.isSome())
			assets.push_back(*a);
	}
	if (assets.empty())
		return false;
	// H1409 (`traces/fo-119.jsonl` 84.509 …; fo-066 / fo-102 0xdcdc, fo-059, fo-164, fo-187, fo-190 alike): an f34 asset
	// in the f30 asset's movie file is played by the f30 player, which runs on to the f34 asset's end
	Opt<uint32> a30 = firstEnabledAsset(f30);
	if (a30.isSome()) {
		mediaTail.erase(*a30);
		if (rules.h1409ConvTailMerge && tailPath && assets.size() == 2 && assets[0] == *a30) {
			const uint32 a34 = assets[1];
			if (sameMovie(*h, *a30, a34)) {
				mediaTail[*a30] = a34;
				assets.resize(1);
			}
		}
	}
	for (uint i = 0; i < assets.size(); i++) {
		const uint32 a = assets[i];
		const Opt<uint32> tl = triggerListOf(a);
		played[a] = true; // H145: its player's media end deactivates it (fo-033 173.17 / 182.00)
		out.push_back(Out::Reg(a, tl, RegCause::ConversationPlay(conv)));
		out.push_back(Out::Fire(a, Event::ACTIVATION));
	}
	dboxSeq = Opt<Tup2<uint32, Common::Array<uint32> > >(Tup2<uint32, Common::Array<uint32> >(conv, assets));
	return true;
}

void World::conversationUnplayed(uint32 conv) {
	removeConversation(conv);
	if (dbox.isSome())
		dboxState(true);
}

void World::dboxSeqDeact(uint32 owner) {
	if (dboxSeq.isNone())
		return;
	const uint32 conv = dboxSeq->first;
	retain(dboxSeq->second, [&](uint32 a) { return a != owner; });
	if (!dboxSeq->second.empty())
		return;
	dboxSeq.reset();
	if (rules.h651DboxReshowQueued) {
		// H651: the sequence's end posts the Conversation's cmd 0xd and the View's re-show as queue commands; the last
		// asset's Deactivation posts its trigger actions in front of them (C24), so a line's follow-up questions
		// (type-3 Enables, H138) are built before the box decides to show or remove itself
		out.push_back(Out::DboxSeqEndPost(conv));
		return;
	}
	dboxSeqEnd(conv);
}

void World::dboxSeqEnd(uint32 conv) {
	if (dbox.isNone())
		return;
	// H701 (provisional): an idea's answer (not a member of the box's list) is removed after its sequence too
	const bool ideaAnswer = (rules.h701IdeaDrop || rules.c107IdeaClick) && dbox.isSome() &&
	                        !contains(h->listOf(Cls::CONVERSATION_LIST, dbox->second), conv);
	if (!isEnabled(Cls::CONVERSATION, conv) || ideaAnswer)
		removeConversation(conv);
	// H1123: the re-show does nothing while cell (10,4) is raised (a player started by the line's last Deactivation)
	if (rules.h1123DboxReshowAfterMedia && mediaBusy) {
		dboxReshowWaiting = true;
		return;
	}
	dboxViewReshow();
}

void World::dboxReshowAfterMedia() {
	const bool waiting = dboxReshowWaiting;
	dboxReshowWaiting = false;
	if (waiting && dbox.isSome())
		dboxViewReshow();
}

void World::dboxViewReshow() {
	if (rules.h160DboxReshow && !dboxShown) {
		// the box's built Conversations not in the history set whose HDB object is enabled (C15)
		const uint lines = dboxTalkLines();
		if (lines > 0) {
			dboxState(true);
		} else if (rules.h501DboxRemovedWhenEmpty) {
			// H501 — the first branch: on the TALK tab with no talk line and no enabled IdeaIcon of the box's CharView →
			// the box is removed; otherwise the inactive box gets state 1 (H502: on the HISTORY tab)
			Opt<uint32> cv;
			if (dbox.isSome())
				cv = Opt<uint32>(dbox->first);
			const byte tab = rules.h502DboxHistoryTab ? dboxTab : 0;
			if (tab == 0 && !(cv.isSome() && charViewHasIdeas(*cv)))
				removeDbox();
			else
				dboxState(true);
		}
		// without H501: the box stays hidden (the removal branch not modelled)
	}
}

void World::dboxState(bool shown) {
	dboxShown = shown;
	// H1810: the panels are built anew at state 1 (and emptied at state 0): the text at the top
	dboxScroll = Arr<uint, 2>();
	dboxDrag.reset();
	// H502 — state 1: the HISTORY panel (key 1) is selected iff there is no talk line, else TALK (key 0)
	if (shown && rules.h502DboxHistoryTab)
		dboxTab = (byte)(dboxTalkLines() == 0);
	if (dbox.isSome())
		out.push_back(Out::DboxState(dbox->second, (byte)shown));
	if (rules.h700DboxIdeaIcons)
		dboxIdeaIcons(shown);
}

void World::dboxIdeaIcons(bool shown) {
	Common::Array<uint32> ideas;
	for (uint i = 0; i < iconObjs.size(); i++)
		if (iconObjs[i].cls == IDEA_ICON_CLASS)
			ideas.push_back(iconObjs[i].id);
	if (!shown) {
		// the dragged icon (C107: the one being clicked) is spared
		const Opt<uint32> dragged = rules.c107IdeaClick ? ideaDrag : Opt<uint32>();
		for (uint i = 0; i < ideas.size(); i++)
			if (Opt<uint32>(ideas[i]) != dragged)
				iconRemove(ideas[i]);
		return;
	}
	if (dbox.isNone())
		return;
	const uint32 cv = dbox->first;
	const Common::Array<uint32> enabledIdeas = charViewEnabledIdeas(cv);
	for (uint i = 0; i < enabledIdeas.size(); i++) {
		const uint32 icon = enabledIdeas[i];
		if (contains(ideas, icon))
			continue;
		iconBuild(IDEA_ICON_CLASS, icon, false, RegCause::BoxIdea(cv));
		iconSetState(icon, true);
	}
}

bool World::ideaDrop(uint32 cv, uint32 icon) {
	if (dbox.isNone() || dbox->first != cv)
		return false;
	const uint32 list = dbox->second;
	Opt<Record> cvr = h->read(Cls::CHAR_VIEW, cv);
	const uint32 f4c = cvr.isSome() ? cvr->u32("f4c") : 0;
	uint32 conv = 0;
	const Common::Array<uint32> maps = h->listOf(IDEA_MAP_LIST_CLASS, f4c);
	for (uint i = 0; i < maps.size(); i++) {
		Opt<Record> m = h->read(IDEA_MAP_CLASS, maps[i]);
		if (m.isNone())
			continue;
		if (m->u32("f28") == icon) {
			conv = m->u32("f2c");
			break;
		}
	}
	if (conv == 0 || !h->has(Cls::CONVERSATION, conv))
		return false;
	const Opt<uint32> tl = triggerListOf(conv);
	out.push_back(Out::Reg(conv, tl, RegCause::Conversation(list)));
	if (dbox.isSome())
		dbox->third.push_back(Tup2<uint32, Opt<uint32> >(conv, Opt<uint32>()));
	out.push_back(Out::Fire(conv, Event::ACTIVATION));
	if (!conversationClicked(conv))
		conversationUnplayed(conv);
	return true;
}

bool World::ideaIconPress(uint32 icon) {
	bool isIdea = false;
	for (uint i = 0; i < iconObjs.size(); i++)
		if (iconObjs[i].cls == IDEA_ICON_CLASS && iconObjs[i].id == icon) {
			isIdea = true;
			break;
		}
	if (!rules.c107IdeaClick || dbox.isNone() || !isIdea)
		return false;
	fire(icon, Event::MOUSE_CLICK);
	ideaDrag = Opt<uint32>(icon);
	if (dboxShown)
		dboxState(false);
	return true;
}

void World::ideaIconRelease(Opt<uint32> target) {
	const Opt<uint32> taken = ideaDrag.take();
	if (taken.isNone())
		return;
	const uint32 icon = *taken;
	Opt<uint32> cv;
	if (dbox.isSome())
		cv = Opt<uint32>(dbox->first);
	const bool answer = target == Opt<uint32>(icon) || (target.isSome() && target == cv);
	uint32 conv = 0;
	if (cv.isSome() && answer) {
		Opt<Record> cvr = h->read(Cls::CHAR_VIEW, *cv);
		const uint32 f4c = cvr.isSome() ? cvr->u32("f4c") : 0;
		const Common::Array<uint32> maps = h->listOf(IDEA_MAP_LIST_CLASS, f4c);
		for (uint i = 0; i < maps.size(); i++) {
			Opt<Record> m = h->read(IDEA_MAP_CLASS, maps[i]);
			if (m.isNone())
				continue;
			if (m->u32("f28") == icon) {
				conv = m->u32("f2c");
				break;
			}
		}
	}
	Opt<uint32> list;
	if (dbox.isSome())
		list = Opt<uint32>(dbox->second);
	if (!(list.isSome() && conv != 0 && h->has(Cls::CONVERSATION, conv))) {
		// H921: no answer — the box comes back (the spared icon keeps its object; the others are rebuilt)
		if (dbox.isSome() && !dboxShown)
			dboxState(true);
		else
			iconRemove(icon);
		return;
	}
	const Opt<uint32> tl = triggerListOf(conv);
	out.push_back(Out::Reg(conv, tl, RegCause::Conversation(*list)));
	if (dbox.isSome())
		dbox->third.push_back(Tup2<uint32, Opt<uint32> >(conv, Opt<uint32>()));
	iconRemove(icon);
	out.push_back(Out::Fire(conv, Event::ACTIVATION));
	// the box is already in state 0 (button-down): H135's own state-0 command is not repeated
	ideaAnswerPlaying = true;
	if (!conversationClicked(conv))
		conversationUnplayed(conv);
	ideaAnswerPlaying = false;
}

void World::removeConversation(uint32 conv) {
	if (dbox.isNone())
		return;
	Common::Array<Tup2<uint32, Opt<uint32> > > &convs = dbox->third;
	int idx = -1;
	for (uint i = 0; i < convs.size(); i++)
		if (convs[i].first == conv) {
			idx = (int)i;
			break;
		}
	if (idx < 0)
		return;
	const Tup2<uint32, Opt<uint32> > ca = convs[idx];
	convs.remove_at(idx);
	const uint32 c = ca.first;
	retain(pendingChildren, [&](uint32 o) { return o != c; });
	out.push_back(Out::Fire(c, Event::DEACTIVATION));
	if (ca.second.isSome())
		out.push_back(Out::Fire(*ca.second, Event::DEACTIVATION));
}

bool World::dboxClose() {
	if (!rules.h137DboxClose || dbox.isNone() || !dboxShown)
		return false;
	removeDbox();
	return true;
}

void World::conversationEnable(uint32 target, bool on) {
	if (dbox.isNone())
		return;
	const uint32 list = dbox->second;
	if (on) {
		// a member of the box's list → built (no check for an existing object), posted, state 1 if the box is active
		const bool builtByBox = !contains(dboxPending, list);
		if (!builtByBox || !contains(h->listOf(Cls::CONVERSATION_LIST, list), target))
			return;
		const Opt<uint32> tl = triggerListOf(target);
		out.push_back(Out::Reg(target, tl, RegCause::Conversation(list)));
		pendingChildren.push_back(target);
		out.push_back(Out::Fire(target, Event::ACTIVATION));
		if (dbox.isSome())
			dbox->third.push_back(Tup2<uint32, Opt<uint32> >(target, Opt<uint32>()));
	} else {
		// a Disable: the built Conversation gets a state-0 command and is removed
		removeConversation(target);
	}
}

} // End of namespace XFiles
