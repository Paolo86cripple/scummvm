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

#ifndef XFILES_FRONT_UI_H
#define XFILES_FRONT_UI_H

#include "xfiles/media/pict.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/ui.rs`: the game's own interface drawn over the View: the dialogue box (H136 / H262 layout from
 * the core). Nothing here decides anything — positions, rows and texts are the core's (`World::dboxLayout`,
 * `World::dboxLineTexts`).
 *
 * HYPOTHESIS H300 (fo-055 k01 / k02 screenshots vs k00): the box picture (x.pff 247, AssetRef 0x87c9) is drawn with its
 * pure-blue pixels transparent (H63) and its other pixels opaque, except the pure-black pixels of its body (box rows
 * ≥ 12, below the tab strip), which darken what is under them to about a third (k00 → k01 in the View band: 25 → 8,
 * 41 → 14, 30 → 10); the tab strip's black rows (0..11) are opaque. Below the View band the screen is black, so the
 * body looks opaque there.
 *
 * Renamed: `TEXT` -> DBOX_TEXT, `SCROLL_UP` / `SCROLL_BAR` / `SCROLL_THUMB` / `SCROLL_DOWN` -> DBOX_SCROLL_* (world/dbox.h
 * has SCROLL_UP / BAR / DOWN rects), `draw` -> uiDraw. File-local in ui.cpp: `mix(src, dst, a)`, `box_part(s, fb, (asset,
 * x, y), bx, by, a)`, `darken(v)` (H300: v / 3), `icon_movie_frame(s, owner, a, hovered)` (H1923),
 * `draw_rollover_text(s, fb, o, r)` (H310), `SLOT_ITEMS` ([0x1427c, 0x1427d, 0x1427e, 0x1438a, 0x1438b, 0x1438c]),
 * `item_rect(s, item)`, `draw_text_in(fb, r, lines, caret, phone, ink)`, `game_date(day)`, `clock_time(time)`.
 */

/** H136: the box picture (folder-talk.pic) and the HISTORY variant (folder-history.pic, shown while the core's box has
 * its HISTORY panel selected, H502) */
const uint32 BOX_TALK = 0x87c9;
const uint32 BOX_HISTORY = 0x87c8;
/** H300: box rows above this are the tab strip (height 12) */
const int32 BODY_TOP = 12;
/** H301: text colour of the rows (fo-055 k01) — Rust `ui::TEXT` */
const Arr<byte, 3> DBOX_TEXT = {205, 205, 205};
/** H302 HYPOTHESIS (no screenshot of a hovered row): a row under the pointer is drawn white */
const Arr<byte, 3> TEXT_HOVER = {255, 255, 255};
/** C76 / H2120: text colour of the HISTORY panel's rows (fo-097 k01-0 / k07: every row pixel (46,107,140)) */
const Arr<byte, 3> TEXT_HISTORY = {46, 107, 140};
/** H2120 (static only, no shot with a hovered history row): the HISTORY panel's hover colour */
const Arr<byte, 3> TEXT_HISTORY_HOVER = {65, 140, 175};

/** H304: scrollbar pictures (0x87c7 up, 0x87ca bar, 0x87cb thumb, 0x87cc down) and their places in the box (fo-056
 * k20): (asset, x, y) */
const Tup3<uint32, int32, int32> DBOX_SCROLL_UP(0x87c7, 232, 31);
const Tup3<uint32, int32, int32> DBOX_SCROLL_BAR(0x87ca, 232, 41);
const Tup3<uint32, int32, int32> DBOX_SCROLL_THUMB(0x87cb, 232, 41);
const Tup3<uint32, int32, int32> DBOX_SCROLL_DOWN(0x87cc, 232, 109);
/** H304: opacity of the arrows and the thumb (fo-056 k20: down arrow 102 → 41, 76 → 31 on black; thumb 143 / 55 / 24
 * → 118 / 82 / 69 over the bar's 102) */
const float SCROLL_ALPHA = 0.41f;
/** H305: historyNONpatch (x.pff 711) and its place (over the HISTORY tab); covered pixels show the box picture × 0.37 */
const Tup3<uint32, int32, int32> HISTORY_PATCH(0x14d87, 109, 0);
const int32 HISTORY_PATCH_SHIFT = 0;
const float HISTORY_PATCH_KEEP = 0.37f;

/** Draw the shown dialogue box with its rows (no-op when no box is shown). */
void drawDbox(Session &s, Bytes &fb);

/** Display state the UI keeps between frames. Default constructor = Rust `Default`. */
struct UiState {
	/** H309: the icon lit by the last Roll Into (cleared when the bars are re-placed) */
	Opt<uint32> lit;
	// --- private in Rust ---
	Opt<uint32> prevHover;
	Opt<Common::Array<uint32> > placed;
	// --- public in Rust ---
	/** H792: caret item → (blink start in ms of the session clock, the last render that drew it) */
	Common::HashMap<uint32, Tup2<uint64, uint64> > carets;
	/** renders so far (`Session::render`) */
	uint64 frame;
	/** H1923: a movie-kind icon picture's clock — owner → (movie position in ms when it last stopped, playing since) */
	Common::HashMap<uint32, Tup2<uint64, Opt<uint64> > > iconMovies;

	UiState() : frame(0) {}
};

/**
 * HYPOTHESIS H303 — the icon bars (H150) and the inventory (H170): every icon the core has placed in a bar and that is
 * active is drawn with its shown picture (H150: first enabled AssetRef of f30) at its rect's top-left, blue =
 * transparent (H63). With prefs 'H' the core keeps only the selected inventory item in the bar while the panel is
 * hidden (H170), as the screenshots show (fo-060 k11: the selected badge alone at (301,420), k12: the gun at
 * (336,420)). H309: a Roll Into lights the icon (FUN_004631b0); a re-display of the bar puts it out.
 */
void drawBars(Session &s, Bytes &fb);

/** The icon under the pointer (a placed icon the hit test returns there), if any. */
Opt<uint32> hoveredIcon(const Session &s);

/** A picture asset as a still: a PFF entry, or the current frame of a movie (looped on the session clock — H311: icon
 * movies such as the EmotionIcons' XG/ *.xmv loop while shown). */
Opt<Picture> assetFrame(Session &s, uint32 a);

/** HYPOTHESIS H310 — the roll-over text (FUN_00437600, only while Pref_bRolloverText (var 0x3d6) ≠ 0): the icon's f3c
 * text in Arial 12 (text style 3 at size 12), centred under the icon's rect, its top 2 px below the rect's bottom, x
 * kept ≥ 3 and inside the screen's right edge. Colour: white (not decoded). */
const Arr<byte, 3> ROLLOVER_TEXT = {255, 255, 255};

/** HYPOTHESIS H306 (GUESS for the looks — no screenshot of these screens): texts of InterfaceItems — the typed login
 * name / password (H191 / H260) and the phone number (H166) from `World::typedTexts`, and text AssetRefs an item shows
 * (H176 SetIItemText, the phone-book cards) — drawn in Courier New 12, black, from the item region's left + 1, centred
 * in its height when one line fits, else from its top; one line per "\r\n", clipped to the region; the password as
 * '*'s; a 1-px caret after the text of the focused field. */
const Arr<byte, 3> ITEM_TEXT = {0, 0, 0};

/** H1960 (fo-086 k05.png, the original's save screen: the names are exactly (255,255,255) on every row — black rows 2
 * / 3 and the blue selected row 1): the slot names of the save screen 0x14279 / the load screen 0x142ca are white.
 * Black (ITEM_TEXT) on the black rows 2 and 3 was invisible — only the highlighted row 1 showed its name (H1735). */
const Arr<byte, 3> SLOT_TEXT = {255, 255, 255};

/** HYPOTHESIS H865 (fo-100 k08..k12 of the original; C79 / R32): the phone display 0x9a59 — Courier New Bold 15 px
 * (PhoneInit's style), ink (27,48,15), from the item's top (not centred) and left + 1, rows 17 px apart */
const Arr<byte, 3> PHONE_TEXT = {27, 48, 15};
const int32 PHONE_LINE_H = 17;

/** H306 / H865 / H1960: the item texts (typed fields, text AssetRefs shown by items). */
void drawItemTexts(Session &s, Bytes &fb);

/** HYPOTHESIS H307 — the game's cursor: the VCCursor whose id is the region kind of the clickable under the pointer
 * (nav hotspots 0x11c / 0x11d / 0x11e = left / right / forward hands, CharViews 0x122 = lips; the selected inventory
 * item's f38 cursor over Explorables / CharViews, H332); None where the null cursor (the Win32 crosshair, H331) shows.
 * Drawn by cursor.h (H330 animation). */
Opt<uint32> cursorId(const Session &s);
void drawCursor(Session &s, Bytes &fb);

/** HYPOTHESIS H308 — the StartVideoText caption: the text AssetRef's string, the game's date in upper case and, when
 * the flag variable is 1, the time on a 12-hour clock. Courier New 12, white, at the View rect's left + 15, its bottom −
 * 15 − the text height. Month names: English (the bottle's locale is assumed en-US). */
const Arr<byte, 3> VIDEO_TEXT_COLOR = {255, 255, 255};

/** H308: the caption's lines for (text, day value, time value, flag value) */
Common::StringArray videoTextLines(const Common::String &text, int32 day, int32 time, int32 flag);

/** HYPOTHESIS H312 — the caption types itself out (static decode of the StartVideoText handler, FUN_00484340, and a
 * player's memory of a white typewriter caption): the text object starts empty; a 200 ms one-shot timer posts it and
 * starts a 50 ms ticker (run from the main loop); every tick shows 3 more characters (a prefix of the text; the "\n"s
 * count) and re-arms; the first tick that finds the whole text shown arms a 4000 ms one-shot that hides and removes it.
 * No caret, no sound. */
const uint64 VT_POST_MS = 200;
const uint64 VT_TICK_MS = 50;
const uint VT_CHARS_PER_TICK = 3;
const uint64 VT_HOLD_MS = 4000;

/** H312: the characters shown `elapsed` ms after the call (`len` characters in all), None = not on screen. */
Opt<uint> videoTextShown(uint len, uint64 elapsed);
/** H308 / H312: draw the StartVideoText caption. */
void drawVideoText(Session &s, Bytes &fb);

/** H407: layouts the menu opens over the whole screen */
const Arr<uint32, 4> FULL_SCREEN_LAYOUTS = {0x14269, 0x142ca, 0xc24a, 0xc51c};

/** Rust `ui::draw`: draw every UI layer (called by `Session::render` after the View and its region pictures). H2340:
 * the captions / video texts stay under a full-screen menu layout (H407); H407: those layouts cover the icon bars and
 * the dialogue box. */
void uiDraw(Session &s, Bytes &fb);

/** H500: the dialogue box as its own layer, under the shown layouts' items (called by `Session::render` between the
 * View's pictures and the layouts' pictures); H407: not while a full-screen menu layout is up. */
void drawDboxLayer(Session &s, Bytes &fb);

/** Word-wrap `line` to `width` pixels with `measure` (a word wider than the box stays whole on its own row). */
Common::StringArray wrapWords(const Common::String &line, int32 width, FnRef<int32(const Common::String &)> measure);

/** HYPOTHESIS H342 — draw the closed captions (Session::captions, movie coordinates + the View origin): each caption's
 * track rect filled with its background (unless keyed), its text word-wrapped in the text box, every row justified (1
 * = centred), baseline = row top + ascent, rows `lineH` apart, clipped to the track rect. The movies' font is Geneva 12
 * (font id 3); QuickTime for Windows draws it with a Windows face — Arial 12 assumed, monochrome as H301 (no
 * anti-aliasing flag in the samples). */
void drawCaptions(Session &s, Bytes &fb);

} // End of namespace XFiles

#endif
