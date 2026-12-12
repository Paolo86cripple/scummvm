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

#ifndef XFILES_MEDIA_PICT_H
#define XFILES_MEDIA_PICT_H

#include "xfiles/io.h"

namespace XFiles {

/**
 * Port of Shiloh `media/pict.rs`: `*.pff` picture containers and the QuickDraw PICT v2 pictures inside them.
 *
 * PFF (from the data, checked on x.pff, X7.PFF and every XG/{n}.pff): `"PFF "`, u32 LE count n,
 * u32 LE header size (= 12 + 8n), n × u32 LE end offsets (entry i spans `end[i-1] .. end[i]`, entry 0 starts at the
 * header size, the last end = file size), n × u32 LE per-entry frame durations (0 in x.pff; in the XG/{n}.pff
 * animations e.g. the eye cursor XG/07093.pff = 2000, 120, 1000, 1000). Every entry is a PICT v2
 * picture without the 512-byte file header. An AssetRef names an entry by its index: blob `start` = `end` = index for
 * x.pff / x7.pff stills, `0 .. k` for the XG/{n}.pff animations (frames).
 *
 * HYPOTHESIS H330 (static): the engine's PFF reader FUN_00445ba0 reads the count at +4, the n + 1
 * offsets from +8 (list +0x30; the first is the header size) and then n u32 values (list +0x48) — the frame durations,
 * in ms (FUN_00446100 -> the frame's time; the eye's 2000 / 120 (blink) / 1000 / 1000 fit milliseconds).
 *
 * PICT (Apple QuickDraw, public spec "Imaging With QuickDraw" App. A): `u16 size, rect picFrame` (always
 * `0,0,h,w` here — no screen position), `0x0011 0x02ff` version 2, `0x0c00` header (24 bytes), then opcodes. The
 * installed files use: 0x001e DefHilite, 0x0001 Clip, 0x00a1 LongComment (Photoshop `8BIM`), 0x009a DirectBitsRect
 * (32-bit, packType 4 = per-row PackBits of planar A?RGB), 0x0098 PackBitsRect (8-bit indexed + colour table;
 * 1-bit BitMap: the QuickTime logo after a band, H2400),
 * 0x8200 CompressedQuickTime ('jpeg' image description + Photo-JPEG data; the QuickTime fallback drawing after it is
 * ignored), 0x00ff end. Survey of x.pff (727 entries): 418 QuickTime JPEG, 301 DirectBitsRect, 3 PackBitsRect,
 * 4 with an unhandled pen opcode before any image (0x0009) — those are reported as errors.
 */

/** An RGB24 picture. */
struct Picture {
	uint width;
	uint height;
	Bytes rgb;
	/** The alpha plane of a 32-bit DirectBitsRect with cmpCount 4 (planar A R G B rows, packType 4), one byte per
	 * pixel (0 = transparent, 255 = opaque); None = no alpha in the file, or a plane that never reaches 255 (H1023 /
	 * H1024) */
	Opt<Bytes> alpha;

	Picture() : width(0), height(0) {}
	bool operator==(const Picture &o) const { return width == o.width && height == o.height && rgb == o.rgb && alpha == o.alpha; }
};

/** A PFF container held in memory. */
class Pff {
public:
	/** Bytes held in memory, for cache accounting. */
	uint memBytes() const { return _data.size(); }
	static bool open(const Common::Path &path, Pff &out, Common::String *err = nullptr);
	static bool parse(const Bytes &data, Pff &out, Common::String *err = nullptr);
	uint len() const { return _ranges.size(); }
	bool isEmpty() const { return _ranges.empty(); }
	/** Entry i's bytes (nullptr if none). */
	const byte *entry(uint i, uint &n) const;
	/** H2390: a PFF file's entry byte ranges from its header alone (two ranged reads, the entries not read); false
	 * when it is not a PFF file */
	static bool rangesOf(const Common::Path &path, Common::Array<Common::Pair<uint64, uint64> > &out);
	/** H330: the per-entry frame durations (ms) of the header's second table */
	Common::Array<uint32> durations() const;
	bool picture(uint i, Picture &out, Common::String *err = nullptr) const;

private:
	Bytes _data;
	Common::Array<Common::Pair<uint, uint> > _ranges;
};

/** Decode a PICT v2 picture (no 512-byte header) into RGB24 of its picFrame size (Rust `pict::decode`). */
bool pictDecode(const byte *p, uint len, Picture &out, Common::String *err = nullptr);
/** H1101: a PICT v2 (DirectBitsRect, packType 4, planar RGB) of `pic` (Rust `pict::encode`). */
Bytes encode(const Picture &pic);
/** `pic` scaled to `w`×`h` by nearest pixel (the album's scaling, H793) */
Picture scale(const Picture &pic, uint w, uint h);

} // End of namespace XFiles

#endif
