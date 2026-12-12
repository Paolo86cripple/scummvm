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

#include "texmurphy/exe_data.h"

#include "common/endian.h"
#include "common/file.h"
#include "common/textconsole.h"

namespace TexMurphy {

enum {
	kDataBase = 0x80000,
	kDataFileOffset = 0xacc54,
	kFileTable = 0x80240
};

bool ExeData::load() {
	Common::File exe;
	if (!exe.open("TEX197.EXE") || !exe.seek(kDataFileOffset))
		return false;
	_data.resize(exe.size() - kDataFileOffset);
	return exe.read(_data.data(), _data.size()) == _data.size();
}

const byte *ExeData::data(uint32 address, uint32 size) const {
	if (address < kDataBase || address - kDataBase + size > _data.size())
		error("No data at %x in TEX197.EXE", address);
	return _data.data() + (address - kDataBase);
}

uint16 ExeData::u16(uint32 address) const {
	return READ_LE_UINT16(data(address, 2));
}

uint32 ExeData::u32(uint32 address) const {
	return READ_LE_UINT32(data(address, 4));
}

uint32 ExeData::pointer(uint32 address) const {
	return u32(address) + kDataBase;
}

Common::String ExeData::string(uint32 address) const {
	Common::String text;
	for (byte c = u8(address); c; c = u8(++address))
		text += (char)c;
	return text;
}

Common::Path ExeData::fileName(uint index) const {
	return Common::Path(string(pointer(kFileTable + index * 4)));
}

} // End of namespace TexMurphy
