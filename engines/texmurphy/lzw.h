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
 */

#ifndef TEXMURPHY_LZW_H
#define TEXMURPHY_LZW_H

#include "common/array.h"
#include "common/scummsys.h"

namespace Common {
class SeekableReadStream;
}

namespace TexMurphy {

enum {
	kPackedHeaderSize = 16
};

/** True when the bytes start with the "DBE\x01" or "ACC\x01" block header. */
bool isPackedBlock(const byte *header, uint32 size);

/**
 * Unpack the LZW data of a DBE/ACC block: codes are LSB first, 9 to 13 bits,
 * 256 clears the table, 257 ends the data.
 * @return true when exactly dstSize bytes came out.
 */
bool unpackLZW(const byte *src, uint32 srcSize, byte *dst, uint32 dstSize);

/** Return the unpacked content of a block stream (or .LZ file), or nullptr. */
Common::SeekableReadStream *unpackBlock(Common::SeekableReadStream &stream);

} // End of namespace TexMurphy

#endif
