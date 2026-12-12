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

#ifndef TEXMURPHY_EXE_DATA_H
#define TEXMURPHY_EXE_DATA_H

#include "common/array.h"
#include "common/path.h"
#include "common/str.h"

namespace TexMurphy {

/**
 * Read access to the initialised data of TEX197.EXE by the addresses the
 * original program has in memory (object 3 starts at 0x80000). The detection
 * entry fixes the size and MD5 of the file.
 */
class ExeData {
public:
	bool load();

	const byte *data(uint32 address, uint32 size) const;
	byte u8(uint32 address) const { return *data(address, 1); }
	uint16 u16(uint32 address) const;
	uint32 u32(uint32 address) const;
	/** A pointer to the data object, as an address. */
	uint32 pointer(uint32 address) const;
	Common::String string(uint32 address) const;

	/** Name in the file table (0x80240). */
	Common::Path fileName(uint index) const;

private:
	Common::Array<byte> _data;
};

} // End of namespace TexMurphy

#endif
