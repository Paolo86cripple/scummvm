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

#ifndef XFILES_FRONT_FONT_H
#define XFILES_FRONT_FONT_H

#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `front/font.rs`: tiny 3×5 bitmap font (digits, letters, a few signs) for overlay labels, drawn at 2×
 * scale. File-local in font.cpp: the glyph table GLYPHS.
 */

/** Rust `font::text`: draw `s` at (x, y) in colour `c` into a 640×480 RGB24 buffer; returns the x after the text. */
int32 fontText(Bytes &fb, int32 x, int32 y, const Common::String &s, Arr<byte, 3> c);

} // End of namespace XFiles

#endif
