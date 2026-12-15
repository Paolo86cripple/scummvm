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


#include "common/algorithm.h"
#include "common/file.h"
#include "common/memstream.h"

#include "hell/library.h"

namespace Hell {

bool Library::open(const Common::Path &path) {
	Common::File *file = new Common::File();
	if (!file->open(path)) {
		delete file;
		return false;
	}
	return open(file);
}

bool Library::open(Common::SeekableReadStream *stream) {
	close();
	_stream = stream;

	const uint16 count = stream->readUint16LE();
	const uint32 directory = stream->readUint32LE();
	if (stream->size() < 6 || directory > stream->size() || stream->size() - directory < count * 12u) {
		close();
		return false;
	}

	stream->seek(directory);
	Common::Array<uint32> offsets;
	for (uint i = 0; i < count; i++) {
		char name[9];
		Entry entry;
		entry.offset = stream->readUint32LE();
		stream->read(name, 8);
		name[8] = 0;
		entry.name = name;
		entry.size = 0;
		_entries.push_back(entry);
		offsets.push_back(entry.offset);
	}
	offsets.push_back(directory);
	Common::sort(offsets.begin(), offsets.end());

	// The directory has no sizes. A member ends where the next one starts.
	for (Entry &entry : _entries) {
		if (entry.offset > directory) {
			close();
			return false;
		}
		for (uint32 offset : offsets) {
			if (offset > entry.offset) {
				entry.size = offset - entry.offset;
				break;
			}
		}
	}
	return true;
}

void Library::close() {
	delete _stream;
	_stream = nullptr;
	_entries.clear();
}

Common::SeekableReadStream *Library::openMember(const Common::String &name) const {
	const Common::String base(name.begin(), Common::find(name.begin(), name.end(), '.'));
	for (const Entry &entry : _entries) {
		if (entry.name.equalsIgnoreCase(base)) {
			if (!entry.size)
				return new Common::MemoryReadStream(nullptr, 0);
			_stream->seek(entry.offset);
			return _stream->readStream(entry.size);
		}
	}
	return nullptr;
}

} // End of namespace Hell
