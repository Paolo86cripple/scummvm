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

#ifndef TEXMURPHY_AP_ARCHIVE_H
#define TEXMURPHY_AP_ARCHIVE_H

#include "common/array.h"
#include "common/path.h"
#include "common/ptr.h"
#include "common/stream.h"

namespace TexMurphy {

/**
 * Access Software .AP archive: u16 count, count u32 offsets. The first offset
 * follows the table and the last one is the end of the archive, so there are
 * count - 1 elements. Elements have no name or type; an unused slot holds one
 * zero byte. An element can be packed (DBE/ACC) or be an .AP archive itself.
 */
class APArchive {
public:
	bool open(const Common::Path &name);
	bool open(Common::SeekableReadStream *stream, DisposeAfterUse::Flag dispose);
	void close();

	uint size() const { return _offsets.empty() ? 0 : _offsets.size() - 1; }
	uint32 elementSize(uint index) const;
	bool isEmpty(uint index) const { return elementSize(index) <= 1; }

	/** Element bytes as stored. The stream is valid while the archive is open. */
	Common::SeekableReadStream *createRawStream(uint index) const;

	/** Element bytes, unpacked when the element is a DBE/ACC block. */
	Common::SeekableReadStream *createStream(uint index) const;

	/** Open an element that is an archive. Valid while this archive is open. */
	APArchive *openNested(uint index) const;

private:
	Common::DisposablePtr<Common::SeekableReadStream> _stream{nullptr, DisposeAfterUse::NO};
	Common::Array<uint32> _offsets;
};

} // End of namespace TexMurphy

#endif
