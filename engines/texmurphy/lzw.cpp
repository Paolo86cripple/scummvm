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

#include "texmurphy/lzw.h"

#include "common/endian.h"
#include "common/memstream.h"
#include "common/stream.h"
#include "common/textconsole.h"

namespace TexMurphy {

bool isPackedBlock(const byte *header, uint32 size) {
	if (size < kPackedHeaderSize)
		return false;

	const uint32 magic = READ_BE_UINT32(header);
	return magic == MKTAG('D', 'B', 'E', 1) || magic == MKTAG('A', 'C', 'C', 1);
}

bool unpackLZW(const byte *src, uint32 srcSize, byte *dst, uint32 dstSize) {
	enum {
		kClear = 256,
		kEnd = 257,
		kFirstFree = 258,
		kMinBits = 9,
		kMaxBits = 13,
		kTableSize = 1 << kMaxBits
	};

	// Each entry is a copy of earlier output: the string of the code before
	// it plus the byte after that string.
	Common::Array<uint32> start(kTableSize, 0);
	Common::Array<uint32> length(kTableSize, 0);

	uint64 bitPos = 0;
	const uint64 bitEnd = (uint64)srcSize * 8;
	uint bits = kMinBits;
	uint next = kFirstFree;
	bool havePrev = false;
	uint32 prevStart = 0, prevLength = 0;
	uint32 out = 0;

	while (bitPos + bits <= bitEnd) {
		const uint32 pos = (uint32)(bitPos >> 3);
		uint32 value = 0;
		for (uint i = 0; i < 4 && pos + i < srcSize; i++)
			value |= (uint32)src[pos + i] << (8 * i);
		const uint code = (value >> (bitPos & 7)) & ((1 << bits) - 1);
		bitPos += bits;

		if (code == kClear) {
			bits = kMinBits;
			next = kFirstFree;
			havePrev = false;
			continue;
		}
		if (code == kEnd)
			break;

		const uint32 outStart = out;
		if (code < 256) {
			if (out >= dstSize)
				return false;
			dst[out++] = code;
		} else {
			uint32 from, len;
			if (code < next) {
				from = start[code];
				len = length[code];
			} else if (code == next && havePrev) {
				from = prevStart;
				len = prevLength + 1;
			} else {
				return false;
			}
			if (len > dstSize - out)
				return false;
			// Byte by byte: the source can overlap the destination.
			for (uint32 i = 0; i < len; i++)
				dst[out++] = dst[from + i];
		}

		if (havePrev && next < kTableSize) {
			start[next] = prevStart;
			length[next] = prevLength + 1;
			next++;
		}
		havePrev = true;
		prevStart = outStart;
		prevLength = out - outStart;
		if (next >= (1u << bits) && bits < kMaxBits)
			bits++;
	}

	return out == dstSize;
}

Common::SeekableReadStream *unpackBlock(Common::SeekableReadStream &stream) {
	byte header[kPackedHeaderSize];
	if (stream.read(header, sizeof(header)) != sizeof(header) || !isPackedBlock(header, sizeof(header)))
		return nullptr;

	const uint32 unpackedSize = READ_LE_UINT32(header + 4);
	const uint32 packedSize = READ_LE_UINT32(header + 8);
	if ((int64)packedSize > stream.size() - stream.pos() || unpackedSize > 64 * 1024 * 1024) {
		warning("TexMurphy: bad packed block header");
		return nullptr;
	}

	byte *packed = (byte *)malloc(MAX<uint32>(packedSize, 1));
	byte *unpacked = (byte *)malloc(MAX<uint32>(unpackedSize, 1));
	const bool ok = packed && unpacked && stream.read(packed, packedSize) == packedSize &&
		unpackLZW(packed, packedSize, unpacked, unpackedSize);
	free(packed);
	if (!ok) {
		warning("TexMurphy: packed block did not unpack to %u bytes", unpackedSize);
		free(unpacked);
		return nullptr;
	}
	return new Common::MemoryReadStream(unpacked, unpackedSize, DisposeAfterUse::YES);
}

} // End of namespace TexMurphy
