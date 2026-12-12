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

#ifndef XFILES_MEDIA_CINEPAK2_H
#define XFILES_MEDIA_CINEPAK2_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `media/cinepak2.rs`: Cinepak ('cvid') decoder, RGB24 output.
 *
 * Clean-room implementation. Sources used: Dr. Tim Ferguson, "Cinepak (CVID) stream format for AVI and QT"
 * (2001, mirrored at <https://multimedia.cx/mirror/cinepak.txt>) and the MultimediaWiki page "Cinepak"
 * (<https://wiki.multimedia.cx/index.php/Cinepak>: relative strip coordinates, the inferred YUV->RGB matrix).
 * The game plays .xmv through QuickTime (C9).
 *
 * Layout: frame header (10 bytes), then per strip a 12-byte header and a list of chunks `[u16 id][u16 size]`.
 * Codebook chunk ids are read as bit fields of `0x2X00`: X&1 selective update, X&2 V1 (else V4), X&4 8-bit
 * luma-only entries (else 12-bit Y0..Y3,U,V). Vector chunks: 0x3000 V1/V4 by flag bit, 0x3100 skip/V1/V4,
 * 0x3200 V1 only. Each strip slot keeps its own codebook pair across frames.
 */
class Cinepak {
public:
	struct Vector {
		byte luma[4];
		int8 cb;
		int8 cr;
		Vector() : cb(0), cr(0) { luma[0] = luma[1] = luma[2] = luma[3] = 0; }
	};
	struct Books {
		Vector v1[256];
		Vector v4[256];
	};

	uint width;
	uint height;
	/** RGB24, top-down; persists between frames (inter frames update it) */
	Bytes rgb;

	Cinepak(uint w, uint h);
	/** Decode one frame into `rgb`. False (err set) on a frame shorter than its header. */
	bool decode(const byte *f, uint len, Common::String *err = nullptr);

private:
	Common::Array<Books> _strips;

	void plot(uint x, uint y, const byte *c);
	void blockV1(uint x, uint y, const Vector &e);
	void blockV4(uint x, uint y, const Vector *q);
	void strip(uint s, const byte *data, uint len, uint left, uint top, uint right, uint bottom);
	void codebook(uint s, byte kind, const byte *body, uint len);
	void vectors(uint s, const byte *body, uint len, uint left, uint top, uint right, uint bottom, bool skippable, bool choose);
};

} // End of namespace XFiles

#endif
