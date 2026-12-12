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

#ifndef XFILES_FRONT_DOC_H
#define XFILES_FRONT_DOC_H

#include "common/ptr.h"
#include "xfiles/front/text.h"
#include "xfiles/media/lang.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Hdb;
class MediaLib;
class Session;

/**
 * Port of Shiloh `front/doc.rs`: document text — XT/n.xtx texts (journal and Bible pages, notes, letters, e-mails)
 * drawn into the InterfaceItem that shows them, as the original's text object does (static decode, RE_NOTES H530–H536
 * — hypotheses, no trace).
 *
 * The original (all static, `XFiles.exe`):
 * - a text AssetRef shown by an item stores the item's text settings (colour, font style, shadow, alignment, wrap
 *   mode); the item's display routine (FUN_0040b6c0, case 3) hands them to the text object and sets its draw rect to
 *   the item's region;
 * - the text object draws with **DrawTextA(format = alignment | DT_WORDBREAK | DT_NOPREFIX)** (FUN_004052c0),
 *   alignment 0 → DT_CENTER, 1 → DT_LEFT, 2 → DT_RIGHT, transparent background, into the item's rect (DrawText clips to
 *   it); with the shadow flag first in black one pixel right and down;
 * - fonts: CreateFontIndirectA(lfHeight = −size, weight 400, no italic, DEFAULT_QUALITY) (FUN_00430c00); the journal
 *   style = "ZonkersHand" 14 (Jrn.ttr), the Bible style = Arial 12 (BibleInit); both pass black, no shadow, left, wrap
 *   mode 1 (JournalFlip / BibleInit push 1, 1, 0, style, colour). The game registers Dlg / Jrn / Phn / Hcd .ttr with
 *   AddFontResourceA.
 *
 * The port never ships game fonts: the .ttr files are read from the install directory at run time.
 *
 * Renamed: enum `Align` -> DocAlign, `DEFAULT` -> DOC_DEFAULT, `face` -> docFace, `layout` -> docLayout, `draw_text` ->
 * docDrawText. File-local in doc.cpp: `vdmx_metrics(data, ppem)` (H891), `gdi_metrics(data, px)` (reads head / OS/2
 * from TextFace::data()), `system_font_files(font)`, `font_bytes(lib, font, alt)`, `game_font_file(font)`,
 * `face_from(lib, font, size, alt)` (the face cache, keyed (font, size, font file)), `CP1251_HI`, `CP1252_C1`,
 * `shown_text_items(s)`, `item_region(s, item)`.
 */

/** Text alignment of the item: 0 centre, 1 left, 2 right (the draw routine's DT_ mapping). Rust `doc::Align`. */
enum DocAlign {
	kAlignCenter,
	kAlignLeft,
	kAlignRight
};

/** Font faces the documents use. */
enum DocFont {
	/** Jrn.ttr, "ZonkersHand" (handwriting: the journal, the suicide notes) */
	kDocFontJrn,
	/** Hcd.ttr, "Typist" (typewriter; used by an app object whose documents are not decoded) */
	kDocFontHcd,
	/** Arial (the font-style switch's case 3) */
	kDocFontArial,
	/** Courier New (case 4) */
	kDocFontCourier,
	/** GetStockObject(SYSTEM_FONT) (case 0): an item's default style. GUESS for its looks under Wine: Arial bold 16 px
	 * cell (H534). */
	kDocFontSystem
};

/** The text settings an item hands to its text object. */
struct DocStyle {
	DocFont font;
	/** lfHeight = −size (character height in pixels) */
	uint32 size;
	Arr<byte, 3> colour;
	bool shadow;
	DocAlign align;

	DocStyle() : font(kDocFontSystem), size(0), shadow(false), align(kAlignLeft) {}
	DocStyle(DocFont f, uint32 sz, const Arr<byte, 3> &c, bool sh, DocAlign a) : font(f), size(sz), colour(c), shadow(sh), align(a) {}
	bool operator==(const DocStyle &o) const {
		return font == o.font && size == o.size && colour == o.colour && shadow == o.shadow && align == o.align;
	}
};

/** HYPOTHESIS H531: the journal pages (JournalInit / JournalFlip into items 0xb522 / 0xb523) */
const DocStyle JOURNAL(kDocFontJrn, 14, Arr<byte, 3>{0, 0, 0}, false, kAlignLeft);
/** HYPOTHESIS H532: the Bible pages (BibleInit / BibleFlip into items 0x13be4 / 0x13be5) */
const DocStyle BIBLE(kDocFontArial, 12, Arr<byte, 3>{0, 0, 0}, false, kAlignLeft);
/** HYPOTHESIS H534: an item's default text settings (colour 0x12 black, stock SYSTEM_FONT, no shadow, left) — used for
 * text files shown by an item's own asset list. Rust `doc::DEFAULT`. */
const DocStyle DOC_DEFAULT(kDocFontSystem, 16, Arr<byte, 3>{0, 0, 0}, false, kAlignLeft);

/** The text settings of `item` when it shows a text file: the procedures that set them (H531 / H532), else the item's
 * default (H534). */
DocStyle itemStyle(uint32 item);

/** A face at a pixel size with GDI's text metrics (owned by docFace()'s cache: never copied). */
struct DocFace {
	Common::SharedPtr<TextFace> face;
	/** tmHeight = tmAscent + tmDescent: DrawText's line advance (no DT_EXTERNALLEADING) */
	int32 lineH;
	DocFace() : lineH(0) {}
};

/** Rust `doc::face`: the face for `font` at `size` px (cached for the program's life; nullptr if the file is missing).
 * GDI metrics: the VDMX record for the ppem if the font has one (H891), else round(usWinAscent × ppem / upem) /
 * round(usWinDescent × ppem / upem); SYSTEM_FONT at size × 0.8 px (GUESS 13 px em); proportional advances. */
const DocFace *docFace(const MediaLib &lib, DocFont font, uint32 size);

/** docFace() in the session's game language: H1835 — the EN .ttr fonts are other files than the RU ones (other upem /
 * metrics, no Cyrillic), so English texts use the English data set's font (any data set laid over: its language's,
 * H2374). */
const DocFace *faceLang(const Session &s, DocFont font, uint32 size);

/** Port: free docFace()'s cache (Rust leaks it; the engine calls this on shutdown). */
void docFacesFree();

/** The game's texts are cp1251 bytes (the RU build) -> UTF-8. */
Common::String decodeCp1251(Slice<byte> b);
/** H2306: the English data's texts are cp1252 bytes (e.g. the EN DVD's XT files: 'é', curly quotes) -> UTF-8. */
Common::String decodeCp1252(Slice<byte> b);
/** A text file's bytes in its data set's code page (H2306): cp1251 for Russian data, cp1252 for English. */
Common::String decodeText(Slice<byte> b, GameLang lang);

/** Text of a text-file AssetRef (XT/n.xtx), decoded in the data set's code page (H2329: by its string table); None for
 * other assets or a missing file. */
Opt<Common::String> xtxText(const MediaLib &lib, const Hdb &h, uint32 asset);
/** xtxText() in the session's game language (H1836: the English data set's XT file of the same name). */
Opt<Common::String> xtxTextLang(const Session &s, uint32 asset);

/** Rust `doc::layout`: HYPOTHESIS H533: DrawTextA's DT_WORDBREAK line breaking (Wine's TEXT_NextLine /
 * TEXT_WordBreak): a line ends at CR LF / LF CR / a lone CR or LF; a line wider than `width` breaks after the last space
 * that still fits, the spaces at the break are dropped; a single word wider than the box stays whole (clipped by the
 * rect); spaces at a paragraph's start are kept. */
Common::StringArray docLayout(const Common::String &text, int32 width, FnRef<int32(const Common::String &)> measure);

/** Rust `doc::draw_text`: draw `text` into `rect` (x1, y1, x2, y2) with `style` as DrawText does (H530 / H533);
 * returns the laid-out lines. */
Common::StringArray docDrawText(Bytes &fb, const DocFace &f, Arr<int32, 4> rect, const Common::String &text,
                                const DocStyle &style);

/** Text files shown by items: (item, asset) of every shown layout item whose current asset is an active text file.
 *
 * HYPOTHESIS H535: one asset object per AssetRef (reused on every show) and one draw rect per text object (each show
 * sets it to the showing item's rect): a text shown by several items is drawn once, at the item that showed it last —
 * the page items of JournalFlip / BibleInit (their procedure runs after the pool item's own Activation, e.g. 0x13c0b's
 * first page moves to 0x13be4), else the first item in layout order. */
Common::Array<Tup2<uint32, uint32> > shownDocuments(const Session &s);

/** Draw every document text on screen (called by uiDraw() after the item pictures). */
void drawDocuments(Session &s, Bytes &fb);

} // End of namespace XFiles

#endif
