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

#include "texmurphy/ap_archive.h"
#include "texmurphy/detection.h"
#include "texmurphy/lzw.h"

#include "common/debug.h"
#include "common/file.h"
#include "common/substream.h"
#include "common/textconsole.h"

namespace TexMurphy {

bool APArchive::open(const Common::Path &name) {
	Common::File *file = new Common::File();
	if (!file->open(name)) {
		delete file;
		return false;
	}
	return open(file, DisposeAfterUse::YES);
}

bool APArchive::open(Common::SeekableReadStream *stream, DisposeAfterUse::Flag dispose) {
	close();
	_stream = Common::DisposablePtr<Common::SeekableReadStream>(stream, dispose);

	const int64 size = stream->size();
	stream->seek(0);
	const uint count = stream->readUint16LE();
	bool ok = !stream->eos() && count >= 1 && 2 + 4 * (int64)count <= size;
	for (uint i = 0; ok && i < count; i++) {
		const uint32 offset = stream->readUint32LE();
		ok = offset <= size && (i ? offset >= _offsets.back() : offset == 2 + 4 * count);
		_offsets.push_back(offset);
	}
	if (!ok) {
		close();
		return false;
	}
	debugC(2, kDebugResources, "AP archive with %u elements, %d bytes", this->size(), (int)size);
	return true;
}

void APArchive::close() {
	_offsets.clear();
	_stream.reset();
}

uint32 APArchive::elementSize(uint index) const {
	return index < size() ? _offsets[index + 1] - _offsets[index] : 0;
}

Common::SeekableReadStream *APArchive::createRawStream(uint index) const {
	if (index >= size())
		return nullptr;
	return new Common::SafeSeekableSubReadStream(_stream.get(), _offsets[index], _offsets[index + 1]);
}

Common::SeekableReadStream *APArchive::createStream(uint index) const {
	Common::SeekableReadStream *raw = createRawStream(index);
	if (!raw)
		return nullptr;

	byte header[kPackedHeaderSize];
	const uint32 got = raw->read(header, sizeof(header));
	raw->seek(0);
	if (!isPackedBlock(header, got))
		return raw;

	Common::SeekableReadStream *unpacked = unpackBlock(*raw);
	delete raw;
	return unpacked;
}

APArchive *APArchive::openNested(uint index) const {
	Common::SeekableReadStream *stream = createStream(index);
	if (!stream)
		return nullptr;

	APArchive *archive = new APArchive();
	if (!archive->open(stream, DisposeAfterUse::YES)) {
		delete archive;
		return nullptr;
	}
	return archive;
}

} // End of namespace TexMurphy
