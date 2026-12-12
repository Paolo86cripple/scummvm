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

#ifndef XFILES_MEDIA_INFLATE_H
#define XFILES_MEDIA_INFLATE_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `media/inflate.rs`: zlib / DEFLATE decompression (RFC 1950 / RFC 1951, public specs) — for
 * QuickTime's compressed movie header (`moov` -> `cmov` -> `dcom` 'zlib' + `cmvd`, H2210: XN/25949.XMV, the only such
 * file of the game).
 */

/** Raw DEFLATE stream -> bytes; false on a malformed stream. */
bool inflate(const byte *data, uint len, Bytes &out);
/** zlib stream (2-byte header, DEFLATE, Adler-32) -> bytes; false on a bad header, stream or checksum. */
bool zlib(const byte *data, uint len, Bytes &out);

} // End of namespace XFiles

#endif
