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

#ifndef XFILES_FRONT_COMPUTER_H
#define XFILES_FRONT_COMPUTER_H

#include "xfiles/world/computer.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/computer.rs`: the FBI computer's texts on screen (H570–H578 — static decode, the looks measured
 * on the original's login screenshots fo-069 k22 / k23 only): the native item texts and SetIItemText styles of
 * `world::procs::computer` (world/computer.h: Style, Src, Pc), the login fields, text panels (ING field notes, the
 * e-mail reader) and the inbox rows.
 *
 * HYPOTHESIS H574 (display): an item text = GDI text without anti-aliasing (as H301) in the style's face (Courier New /
 * Arial Bold) at `size` px, origin = the item rect's left (fo-069 k23: the 14-character user name's glyph cells from x
 * 260 = rect left of 0xc67b, 8 px apart), one line 1 px below the rect's top (name field rect 225..243 → line top 226,
 * password field 286..306 → top 287; ascent 12), wrapped text from the rect's top (`doc.h`); clipped to the rect. Text
 * panels (H576) wrap at spaces to the rect width.
 *
 * The text of a kind-1 / 3 AssetRef is its XT/n.xtx file (cp1251, FUN_00447430 normalisation). Wrapped texts (the
 * panels: ING field notes, the e-mail reader) are laid out and drawn by the DrawText model (`doc.h`); single lines
 * (wrap mode 0) are drawn here, placed as measured on fo-069.
 *
 * Renamed: `asset_text` -> computerAssetText (world/devices.h has assetText), `draw_text` -> computerDrawText,
 * `handles` -> computerHandles, `draw` -> computerDraw, `draw_only` -> computerDrawOnly. File-local in computer.cpp:
 * `face(st)` (a TextFace per (Arial, bold, size), loaded once: Courier New / Arial, bold or not), `line_h(st)` (GDI
 * tmAscent + tmDescent: Courier New 1705 + 615, Arial 1854 + 434 units of 2048), `width(f, st, t)`, `src_text(s, src)`,
 * `item_rect(s, item)`, `shown_items(s)` (-> HashMap<uint32, Opt<uint32>>), `wrap(f, st, line, w)`,
 * `draw_wrapped(s, fb, r, text, st)`, `draw_scrolled(s, fb, r, entries, st, first)` (H791 / H892), `draw_photos(s, fb,
 * items)` (H793); the fileText() cache.
 */

/** The text file of a kind-1 / 3 AssetRef, read once per language (cp1251 → Unicode, the original's text normalisation;
 * H1836: the game language's XT file). Cached per (asset, game language) for the program's life. */
Opt<Common::String> fileText(const Session &s, uint32 asset);

/** Rust `computer::asset_text`: the text an AssetRef shows (kind 4 / 0 from the HDB / XfilesT.dll, kind 1 / 3 from its
 * file). */
Opt<Common::String> computerAssetText(const Session &s, uint32 asset);

/** Rust `computer::draw_text`: draw `text` into rect `r` in `st` (H574): one line centred vertically, else from the
 * top; aligned; clipped. H574: a single line 1 px below the rect's top unless `panel`. */
void computerDrawText(Bytes &fb, Arr<int32, 4> r, const Common::String &text, const Style &st, bool panel);

/**
 * HYPOTHESIS H792 (static, the item display routine FUN_0040b6c0 case 2: an item showing a multi-entry PFF range resets
 * it to frame 0, sets the loop flag and starts it; XG/69328.pff = 2 entries, 500 ms each, black bar / white): an item's
 * picture that is a PFF range of more than one entry (the 11 such items: the carets 0xfbba / 0xfbbc / 0xfbe1 / 0xfbe5 /
 * 0xfbe9 / 0x14281, the mail reader's paper clips 0x11c09 / 0x11c25 — "the flashing paper clip" of the walkthroughs —,
 * 0xcc22, 0xcc24, 0xd01e) is the animation's current frame, timed from the first rendered frame that drew the item (not
 * drawn by the previous render = shown anew). The returned key is `asset` for entry `start`, else a cached synthetic
 * key (bit 31 + entry) holding that entry's picture (in Session::pictures).
 */
uint32 caretAsset(Session &s, uint32 owner, uint32 asset);

/** Rust `computer::handles`: items whose text this module draws (the generic H306 item texts of ui.h skip them). */
bool computerHandles(const Session &s, uint32 item);

/** Rust `computer::draw`: draw the computer's texts (after the region pictures, with the other UI texts). */
void computerDraw(Session &s, Bytes &fb);

/** Rust `computer::draw_only`: computerDraw() for the items `only` accepts (H799: one layout's texts with its
 * pictures). */
void computerDrawOnly(Session &s, Bytes &fb, FnRef<bool(uint32)> only);

/** Port: free the faces and the fileText() cache (Rust leaks them; the engine calls this on shutdown). */
void computerCachesFree();

} // End of namespace XFiles

#endif
