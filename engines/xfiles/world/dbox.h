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

#ifndef XFILES_WORLD_DBOX_H
#define XFILES_WORLD_DBOX_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of the types / free functions of Shiloh `world/dbox.rs` (H126, H136, H161, H262, H502, H1810): the dialogue
 * box's geometry, text wrapping and scroller. The `World` methods of dbox.rs are declared in world.h and implemented
 * in dbox.cpp. File-local in dbox.cpp: `cp1251(char)` (a blob byte read as a char -> its cp1251 letter), `r16`,
 * `sameMovie(const Hdb &, uint32, uint32)` (H1409).
 */

/** H136: dialogue box picture size (x.pff entry 247, AssetRef 0x87c9) */
const int32 BOX_W = 246;
const int32 BOX_H = 120;
/** H136: the box's top (the placement of FUN_004819b0) */
const int32 BOX_Y = 0x11d;
/** H136 (hypothesis): the clamp rectangle = the 640-pixel-wide screen */
const int32 SCREEN_W = 640;
/** H136: talk panel = point (0xb, 0x14), size (0xd4, 0x5a), relative to the box */
const Arr<int32, 4> TALK = {11, 20, 11 + 212, 20 + 90};
/** H136: close box = (0xea, 0x10)–(0xf1, 0x18), relative to the box */
const Arr<int32, 4> CLOSE = {234, 16, 241, 24};
/** H161 HYPOTHESIS (static + font metrics): height of a one-row text block = Courier New -12 tmHeight + tmExternalLeading */
const int32 LINE_H = 14;
/** H161: gap between two blocks = line height / 2 */
const int32 LINE_GAP = LINE_H / 2;
/** H262 (fo-055 k01 / k02: lines of one block 15 px apart, blocks 22 px = 15 + 7): DrawText line height of the talk panel */
const int32 LINE_H_262 = 15;
/** H262: Courier New -12 advance (fo-055 k01: 28 characters span 196 px) */
const int32 CHAR_W = 7;
/** H262: the box is clamped to the View rect (fo-055: CharView 0x579c → box x 20; 0x5684 → box x 374 = 620 − 246) */
const Arr<int32, 2> VIEW_X = {20, 620};

/** H262: DrawText(DT_WORDBREAK | DT_CALCRECT) of `text` at `wrap` px: lines broken at spaces (greedy), the rect as wide as
 * the longest line (trailing spaces not counted). Returns (width px, line count). */
Tup2<int32, int32> wrapBlock(Slice<uint32> text, int32 wrap, int32 charW);
/** H262: the lines of `wrapBlock` themselves (greedy break at spaces, the space at a break dropped; a word longer than a
 * row stays whole) — the front-end draws them, the layout counts them. */
Common::Array<Chars> wrapLines(Slice<uint32> text, int32 wrap, int32 charW);

/** Clickable kinds of the box (`Clickable::kind` with `cls` = VCConversationList) */
const uint32 KIND_CLOSE = 1;
const uint32 KIND_BODY = 2;
/** H502: the TALK / HISTORY tabs (a click selects the panel whose tab rect holds the point) */
const uint32 KIND_TAB_TALK = 3;
const uint32 KIND_TAB_HISTORY = 4;
/** H136 / H502: TALK tab = (10,0) 92×12, HISTORY tab = (110,0) 92×12, relative to the box */
const Arr<int32, 4> TAB_TALK = {10, 0, 102, 12};
const Arr<int32, 4> TAB_HISTORY = {110, 0, 202, 12};
/** H1810: the scroller's parts, box-relative (bar = (0xe8, 0x29), up arrow = bar - (0, 10), down arrow = bar + (0, 0x44));
 * sizes = their pictures (x.pff 245 / 248 / 249 / 250: arrows and thumb 12x10, bar 12x68). The thumb starts at the bar's top. */
const Arr<int32, 4> SCROLL_UP = {232, 31, 244, 41};
const Arr<int32, 4> SCROLL_BAR = {232, 41, 244, 109};
const Arr<int32, 4> SCROLL_DOWN = {232, 109, 244, 119};
const int32 THUMB_H = 10;
/** Clickable kinds of the scroller (H1810) */
const uint32 KIND_SCROLL_UP = 5;
const uint32 KIND_SCROLL_DOWN = 6;
const uint32 KIND_SCROLL_BAR = 7;

/** A scroller step (line up / down, page up / down). */
enum Scroll {
	kScrollLineUp,
	kScrollLineDown,
	kScrollPageUp,
	kScrollPageDown
};

/** The selected panel's scroller (H1810-H1813), screen coordinates. */
struct DboxScroller {
	/** the first row shown and the largest (the number of positions - 1, HYPOTHESIS H1811) */
	uint first, max;
	/** pixels the text is scrolled up by */
	int32 offset;
	Arr<int16, 4> up, bar, down;
	/** the thumb (bar top + (bar height - thumb height) x first / (positions - 1)) */
	Arr<int16, 4> thumb;
	DboxScroller() : first(0), max(0), offset(0) {}
	bool operator==(const DboxScroller &o) const {
		return first == o.first && max == o.max && offset == o.offset && up == o.up && bar == o.bar && down == o.down &&
		       thumb == o.thumb;
	}
};

/** Where the open, shown dialogue box is on screen (H136). */
struct DboxLayout {
	/** the VCConversationList (box object owner) */
	uint32 list;
	Arr<int16, 4> rect, close;
	/** (Conversation, rect of its line), top first — the selected panel's lines (H502: TALK or HISTORY) */
	Common::Array<Tup2<uint32, Arr<int16, 4> > > lines;
	/** H502: the selected panel (0 TALK, 1 HISTORY) */
	byte tab;
	/** H502: the TALK and HISTORY tab rects (screen) */
	Arr<Arr<int16, 4>, 2> tabs;
	/** H1810: the selected panel's scroller when its text does not fit (more than one position) */
	Opt<DboxScroller> scroll;
	/** H1810: the talk panel's rect (screen) - the lines are clipped to it */
	Arr<int16, 4> panel;
	/** H1810: each line's text top (screen; above the panel when scrolled partly out), parallel to `lines` */
	Common::Array<int32> tops;
	DboxLayout() : list(0), tab(0) {}
	bool operator==(const DboxLayout &o) const {
		return list == o.list && rect == o.rect && close == o.close && lines == o.lines && tab == o.tab && tabs == o.tabs &&
		       scroll == o.scroll && panel == o.panel && tops == o.tops;
	}
};

/** H791 / H1810: the scroller's rows - each entry's text lines (`line` px), the half-line gap between two entries - as heights, top first. */
Common::Array<int32> scrollRows(Slice<int32> entries, int32 line);
/** H1810: the largest first row - a line down scrolls only while the text's bottom is below the view's bottom. */
uint scrollMax(Slice<int32> rows, int32 viewH);
/** H1810 / H892: the first row after a step from `first` (clamped to 0..=`max`). Page down = the view's height less a line; page up = to the top when scrolled by ... */
uint scrollStep(Slice<int32> rows, int32 viewH, int32 line, uint first, uint max, Scroll step);

} // End of namespace XFiles

#endif
