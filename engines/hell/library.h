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


#ifndef HELL_LIBRARY_H
#define HELL_LIBRARY_H

#include "common/array.h"
#include "common/noncopyable.h"
#include "common/path.h"
#include "common/str.h"

namespace Common {
class SeekableReadStream;
}

namespace Hell {

/**
 * A library (.ML, .PL, .SL, .TL, .GL): a 16-bit member count, the 32-bit offset
 * of the directory, then for each member a 32-bit offset and an 8-byte name.
 */
class Library : Common::NonCopyable {
public:
	struct Entry {
		Common::String name;
		uint32 offset, size;
	};

	Library() : _stream(nullptr) {}
	~Library() { close(); }

	bool open(const Common::Path &path);
	bool open(Common::SeekableReadStream *stream);
	void close();

	/** Open a member; an extension in the name is ignored, as the original does. */
	Common::SeekableReadStream *openMember(const Common::String &name) const;
	const Common::Array<Entry> &entries() const { return _entries; }

private:
	Common::SeekableReadStream *_stream;
	Common::Array<Entry> _entries;
};

} // End of namespace Hell

#endif
