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

#ifndef XFILES_FRONT_TEXT_H
#define XFILES_FRONT_TEXT_H

#include "common/path.h"
#include "common/ptr.h"
#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `front/text.rs`: text drawing for the UI — TrueType fonts hinted for monochrome output (as GDI's
 * non-anti-aliased text), drawn into the 640×480 RGB24 frame.
 *
 * HYPOTHESIS H301 (fo-055 k01 / k02 screenshots): the original draws the dialogue rows as GDI text without
 * anti-aliasing (every text pixel of k01 is one colour, (205,205,205)) on a transparent background; the cell advance is
 * the font's advance rounded to whole pixels (Courier New 12 px: 7.2 → 7, as H262); the glyphs are the 12-ppem outlines
 * hinted by the font's own TrueType instructions for monochrome output, filled by pixel centres; the baseline is the top
 * of the row's rect + **12** (measured: k01 text pixels match at +12 — 1151 of 1164 identical, the 13 others are
 * dropout pixels of diagonals —, not the font's rounded ascent 10; the 15-px row height (H262) = 12 + descent 3).
 * The glyph shapes come from macOS's Courier New, which the bottle maps the face to.
 *
 * Without the font file the 3×5 debug font (font.h) is used (Latin only; Cyrillic letters are skipped).
 *
 * C++: Shiloh hints with `skrifa`'s TrueType interpreter (Target::Mono) and fills the hinted outline by pixel centres
 * (non-zero winding, file-local `Poly`, `winding`). The port hints with FreeType's TrueType bytecode interpreter
 * (ScummVM's `graphics/fonts/freetype.h` wrapper, FT_LOAD_TARGET_MONO = GDI's monochrome hinting) and keeps Shiloh's
 * own fill of the hinted outline (`Poly` / `winding` ported): FreeType's monochrome rasteriser adds dropout pixels
 * that Shiloh's fill does not have. The charmap, the advances (hmtx) and the ascent are read from the font file as
 * skrifa does. File-local in text.cpp: the font directory set by setFontDir(), the shared FT_Library, `Poly`,
 * `winding`, the sfnt table readers.
 */

/**
 * Port of `set_web_font_dir` (the web front's font dir): a directory searched for the system font files after the
 * user's own (fontDirs()). Set once, before the first text is drawn (the engine sets ScummVM's `extrapath`).
 */
void setFontDir(const Common::Path &dir);

/**
 * Places searched for a system font file (Courier New, Arial) by name. Rust: `XF_FONT_DIR`, the web front's font dir,
 * then the system font dirs ("/System/Library/Fonts/Supplemental", "/Library/Fonts",
 * "/usr/share/fonts/truetype/msttcorefonts", "C:\\Windows\\Fonts"). C++ (no getenv in ScummVM): the dir of
 * setFontDir(), then the system dirs. Every system font load goes through this list (text.cpp, computer.cpp, doc.cpp).
 */
Common::Array<Common::Path> fontDirs();

/** Rust `text::Face`: a TrueType face at one pixel size (renamed: `Face` is world/computer.h's enum). Not copyable. */
class TextFace {
public:
	/** cell advance, whole pixels */
	int32 advance;
	/** ascent, whole pixels (baseline = top + ascent) */
	int32 ascent;
	/** per-glyph advances (Arial) instead of the fixed cell (Courier New) */
	bool proportional;

	~TextFace();

	/** The first of `files` found in fontDirs(), at `px` pixels; nullptr = none found / not a font. The caller owns it. */
	static TextFace *load(const Common::StringArray &files, float px);
	/** A face from the bytes of a TrueType file (e.g. the game's own .ttr fonts, read from the install directory);
	 * nullptr = not a font. advance = the rounded advance of 'M' (px × 0.6 without one), ascent = the rounded ascent,
	 * proportional = false. The caller owns it. */
	static TextFace *fromBytes(const Bytes &data, float px);

	/** Draw `s` (UTF-8) with its text rect's top-left at (x, top); returns the x after the text. */
	int32 draw(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c) const;
	/** draw(), pixels at y ≥ `bottom` left out (a panel's clip rect). */
	int32 drawClip(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 bottom) const;
	/** draw(), pixels at x ≥ `right` or y ≥ `bottom` left out (DrawText's clip to its rect). */
	int32 drawClipRect(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 right,
	                   int32 bottom) const;
	/** drawClipRect(), pixels above `clipTop` left out too (a scrolled panel's view rect, H1810). */
	int32 drawClipBox(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 clipTop,
	                  int32 right, int32 bottom) const;
	/** Width of `s` in pixels (sum of advances). */
	int32 width(const Common::String &s) const;

	/** Port: the font file's bytes (doc.cpp reads its VDMX / head / OS/2 tables — Rust reads them through skrifa). */
	const Bytes &data() const { return _data; }
	/** Port: the pixel size (Rust's private `px`). */
	float px() const { return _px; }

private:
	/** A monochrome glyph: `w`×`h` coverage bits with the top-left at (x, −y_top) from the pen point on the baseline */
	struct Glyph {
		int32 x;
		int32 top;
		uint w;
		uint h;
		Common::Array<bool> bits;
		/** advance, whole pixels */
		int32 adv;
		Glyph() : x(0), top(0), w(0), h(0), adv(0) {}
	};

	TextFace();
	TextFace(const TextFace &);
	TextFace &operator=(const TextFace &);

	/** The glyph of `ch` (a Unicode scalar value), rasterised once (Rust: a Mutex'd HashMap cache). */
	Glyph glyph(uint32 ch) const;

	/** the font file (kept: the FreeType face reads from it) */
	Bytes _data;
	/** the loaded FreeType face (an FT_Face, owned; Rust: skrifa's FontRef + HintingInstance) */
	void *_ftFace;
	float _px;
	mutable Common::HashMap<uint32, Glyph> _glyphs;
};

/** H301: baseline of a Courier New −12 row below the row's top (fo-055 k01) */
const int32 COURIER12_BASELINE = 12;

/** Courier New, 12 px (lfHeight −12: the dialogue panels, H161 / H262): files "Courier New.ttf", "cour.ttf",
 * "Courier_New.ttf", ascent COURIER12_BASELINE. Loaded once (nullptr = missing). */
const TextFace *courier12();
/** Draw with Courier New 12, or the debug font if it is missing (then 7 px per character so rects still line up). */
int32 drawCourier(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c);
/** drawCourier() clipped below `bottom`. */
int32 drawCourierClip(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 bottom);
/** drawCourierClip() clipped above `clipTop` too (H1810: a scrolled dialogue-box panel). */
int32 drawCourierClipRows(Bytes &fb, int32 x, int32 top, const Common::String &s, Arr<byte, 3> c, int32 clipTop,
                          int32 bottom);
/**
 * HYPOTHESIS H865: the phone display's style (set up by PhoneInit, FUN_004c7f00: Courier New, lfHeight −15, then
 * weight 700): Courier New Bold 15 px, advance 9; baseline at the row's top + 12 (fo-100 k08..k12: caps' bottom row
 * 150 / 167 / 184 under the display's top 139). Loaded once.
 */
const TextFace *courier15Bold();
/** H310: Arial, 12 px (text style 3 at size 12: the icons' roll-over text style). Loaded once. */
const TextFace *arial12();

/** Port: free the faces loaded by courier12(), courier15Bold(), arial12() (Rust leaks them; the engine calls this on
 * shutdown). */
void textFacesFree();

} // End of namespace XFiles

#endif
