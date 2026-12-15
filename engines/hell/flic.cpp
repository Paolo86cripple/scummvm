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


#include "common/memstream.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "hell/flic.h"

namespace Hell {

enum {
	kFileFLI = 0xAF11,
	kFileFLC = 0xAF12,
	kFrame = 0xF1FA,

	kChunkPalette256 = 4,
	kChunkWordDelta = 7,
	kChunkPalette64 = 11,
	kChunkLineDelta = 12,
	kChunkBlack = 13,
	kChunkByteRun = 15,
	kChunkCopy = 16
};

bool Flic::open(Common::SeekableReadStream *stream, const Graphics::Surface &target, int x, int y) {
	close();
	_stream = stream;
	stream->seek(4);
	const uint16 type = stream->readUint16LE();
	_frameCount = stream->readUint16LE();
	_width = stream->readUint16LE();
	_height = stream->readUint16LE();

	uint32 first = 128;
	if (type == kFileFLC) {
		stream->seek(80);
		first = stream->readUint32LE();
		if (!first)
			first = 128;
	} else if (type != kFileFLI) {
		close();
		return false;
	}

	_x = x == -1 ? (target.w - _width) / 2 : x;
	_y = y == -1 ? (target.h - _height) / 2 : y;
	_frame = 0;
	stream->seek(first);
	return true;
}

void Flic::close() {
	delete _stream;
	_stream = nullptr;
}

bool Flic::put(int x, int y, byte color) {
	if (x < 0 || y < 0 || x >= _width || y >= _height)
		return false;
	x += _x;
	y += _y;
	if (x >= 0 && y >= 0 && x < _target->w && y < _target->h)
		*(byte *)_target->getBasePtr(x, y) = color;
	return true;
}

bool Flic::decodePalette(Common::SeekableReadStream &s, byte *palette, int shift) {
	int packets = s.readUint16LE();
	int index = 0;
	while (packets--) {
		index += s.readByte();
		int count = s.readByte();
		if (!count)
			count = 256;
		if (s.eos() || index + count > 256)
			return false;
		for (int i = 0; i < count * 3; i++) {
			// The DAC has 6 bits for each colour.
			const byte value = (s.readByte() >> shift) & 63;
			palette[index * 3 + i] = value << 2 | value >> 4;
		}
		index += count;
	}
	_paletteChanged = true;
	return !s.eos();
}

bool Flic::decodeByteRun(Common::SeekableReadStream &s) {
	for (int y = 0; y < _height; y++) {
		s.readByte();
		for (int x = 0; x < _width;) {
			int count = s.readSByte();
			if (count > 0) {
				const byte color = s.readByte();
				while (count--)
					if (!put(x++, y, color))
						return false;
			} else {
				if (!count || s.eos())
					return false;
				while (count++)
					if (!put(x++, y, s.readByte()))
						return false;
			}
		}
	}
	return !s.eos();
}

bool Flic::decodeLineDelta(Common::SeekableReadStream &s) {
	int y = s.readUint16LE();
	for (int lines = s.readUint16LE(); lines > 0; lines--, y++) {
		int x = 0;
		for (int packets = s.readByte(); packets > 0; packets--) {
			x += s.readByte();
			int count = s.readSByte();
			if (s.eos())
				return false;
			if (count >= 0) {
				while (count--)
					if (!put(x++, y, s.readByte()))
						return false;
			} else {
				const byte color = s.readByte();
				while (count++)
					if (!put(x++, y, color))
						return false;
			}
		}
	}
	return !s.eos();
}

bool Flic::decodeWordDelta(Common::SeekableReadStream &s) {
	int y = 0;
	for (int lines = s.readUint16LE(); lines > 0;) {
		const int16 op = s.readSint16LE();
		if (s.eos())
			return false;
		if (op < 0) {
			if (op & 0x4000)
				y -= op; // skip lines
			else if (!put(_width - 1, y, op & 0xFF)) // last pixel of an odd width
				return false;
			continue;
		}

		int x = 0;
		for (int packets = op; packets > 0; packets--) {
			x += s.readByte();
			int count = s.readSByte();
			if (s.eos())
				return false;
			if (count >= 0) {
				for (count *= 2; count > 0; count--)
					if (!put(x++, y, s.readByte()))
						return false;
			} else {
				const byte a = s.readByte(), b = s.readByte();
				while (count++) {
					if (!put(x, y, a) || !put(x + 1, y, b))
						return false;
					x += 2;
				}
			}
		}
		y++;
		lines--;
	}
	return !s.eos();
}

bool Flic::drawFrame(Graphics::Surface &target, byte *palette) {
	_target = &target;
	_dirty = Common::Rect();
	_paletteChanged = false;

	const uint32 start = _stream->pos();
	const uint32 size = _stream->readUint32LE();
	const uint16 type = _stream->readUint16LE();
	const uint16 chunks = _stream->readUint16LE();
	if (type != kFrame || size < 16 || size > _stream->size() - start)
		return false;
	_stream->seek(start + 16);

	for (uint i = 0; i < chunks; i++) {
		const uint32 chunkStart = _stream->pos();
		uint32 chunkSize = _stream->readUint32LE();
		const uint16 chunkType = _stream->readUint16LE();
		// The files give copy chunks a size that is 2 too small.
		if (chunkType == kChunkCopy)
			chunkSize = _width * _height + 6;
		if (chunkSize < 6 || chunkSize > start + size - chunkStart)
			return false;
		// A black chunk has no data, and readStream() does not take a size of 0.
		Common::SeekableReadStream *s = chunkSize > 6 ? _stream->readStream(chunkSize - 6) : new Common::MemoryReadStream(nullptr, 0);

		bool ok = true, drawn = true;
		switch (chunkType) {
		case kChunkPalette256:
			ok = decodePalette(*s, palette, 2);
			drawn = false;
			break;
		case kChunkPalette64:
			ok = decodePalette(*s, palette, 0);
			drawn = false;
			break;
		case kChunkWordDelta:
			ok = decodeWordDelta(*s);
			break;
		case kChunkLineDelta:
			ok = decodeLineDelta(*s);
			break;
		case kChunkBlack:
			for (int y = 0; y < _height; y++)
				for (int x = 0; x < _width; x++)
					put(x, y, 0);
			break;
		case kChunkByteRun:
			ok = decodeByteRun(*s);
			break;
		case kChunkCopy:
			for (int y = 0; y < _height; y++)
				for (int x = 0; x < _width; x++)
					put(x, y, s->readByte());
			ok = !s->eos();
			break;
		default:
			drawn = false;
			break;
		}
		delete s;
		if (!ok) {
			warning("Flic::drawFrame(): bad chunk of type %d in frame %d", chunkType, _frame + 1);
			return false;
		}
		if (drawn)
			_dirty = Common::Rect(_x, _y, _x + _width, _y + _height);
		_stream->seek(chunkStart + chunkSize);
	}

	_dirty.clip(Common::Rect(target.w, target.h));
	_stream->seek(start + size);
	_frame++;
	return true;
}

} // End of namespace Hell
