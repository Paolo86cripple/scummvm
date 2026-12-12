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

#ifndef XFILES_MEDIA_RPZA2_H
#define XFILES_MEDIA_RPZA2_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `media/rpza2.rs`: QuickTime 'rpza' (Apple Video, "Road Pizza") decoder, RGB555 -> RGB24.
 *
 * Clean-room implementation. Sources used: the MultimediaWiki page "Apple RPZA"
 * (<https://wiki.multimedia.cx/index.php/Apple_RPZA>, itself based on Roberto Togni's
 * "Description of the Apple Video (rpza) Codec").
 *
 * Format summary: a frame is `[0xe1][u24 length]` followed by opcodes that walk the 4×4 blocks left->right,
 * top->bottom. Upper three bits of an opcode byte select the operation, the low five give `count - 1`:
 * `100` skip (block keeps the previous frame), `101` one colour, `110` a colour pair + 2-bit index maps.
 * A byte with bit 7 clear is the high half of a colour; the following byte decides between a one-block
 * colour-pair block (its bit 7 set) and a block of 16 literal colours.
 * In the FO data: the dialogue EmotionIcon movies XG/27698, 28647, 28649.xmv (80×60).
 */
class Rpza {
public:
	uint width;
	uint height;
	Bytes rgb;

	Rpza(uint w, uint h);
	/** The current frame as RGB555 (bit 15 clear), `width × height`. */
	Common::Array<uint16> rgb555() const;
	/** Decode one frame (one sample) into `rgb`. False (err set) on a malformed frame. */
	bool decode(const byte *b, uint len, Common::String *err = nullptr);

private:
	/** the frame as RGB555 words, `cols*4` wide, `rows*4` high */
	Common::Array<uint16> _canvas;
	uint _cols;
	uint _rows;

	void put(uint blk, uint i, uint16 c);
	void paintIndexed(uint blk, const uint16 *pal, const byte *rows);
	void toRgb();
};

} // End of namespace XFiles

#endif
