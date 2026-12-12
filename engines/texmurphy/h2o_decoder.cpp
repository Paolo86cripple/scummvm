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

#include "texmurphy/h2o_decoder.h"

#include "audio/audiostream.h"
#include "audio/decoders/raw.h"

#include "common/endian.h"
#include "common/stream.h"
#include "common/textconsole.h"

namespace TexMurphy {

enum {
	kHeaderSize = 0x40,
	kWaveHeaderSize = 0x2c,
	kSizePart = 0x14,
	kPartSize = 0x80,
	kPartHuffman = 0x40,
	kPartSound = 4,
	kPartPicture = 2,
	kPartPalette = 1
};

static const byte kPartOrder[] = { kPartHuffman, kPartPalette, kPartPicture, kPartSound };

H2ODecoder::H2ODecoder() : _stream(nullptr), _videoTrack(nullptr), _audioTrack(nullptr), _firstColor(0),
		_packedSound(false), _good(true) {
}

H2ODecoder::~H2ODecoder() {
	close();
}

void H2ODecoder::close() {
	VideoDecoder::close();
	delete _stream;
	_stream = nullptr;
	_videoTrack = nullptr;
	_audioTrack = nullptr;
	_huffman = Huffman();
	_good = true;
}

bool H2ODecoder::loadStream(Common::SeekableReadStream *stream) {
	close();
	_stream = stream;

	byte header[kHeaderSize];
	if (stream->read(header, kHeaderSize) != kHeaderSize || READ_LE_UINT32(header) != 0x14f3248) {
		close();
		return false;
	}
	const uint32 width = READ_LE_UINT32(header + 4), height = READ_LE_UINT32(header + 8);
	const uint32 frames = READ_LE_UINT32(header + 12), frameTime = READ_LE_UINT32(header + 16);
	if (!frames || !frameTime || width > 640 || height > 480) {
		close();
		return false;
	}
	_packedSound = READ_LE_UINT32(header + 0x2c) != 0;
	_videoTrack = new H2OVideoTrack(width, height, frames, frameTime);
	addTrack(_videoTrack);

	// The format of the sound is in its first part.
	if (READ_LE_UINT32(header + 0x24) && !findSound(frames, frameTime))
		warning("H2ODecoder: no sound");
	stream->seek(kHeaderSize);
	return true;
}

bool H2ODecoder::findSound(uint frames, uint frameTime) {
	for (uint i = 0; i < frames; i++) {
		const uint32 frame = _stream->readUint32LE();
		const int64 next = _stream->pos() + (frame & 0xffffff);
		if (next > _stream->size())
			return false;
		const uint parts = frame >> 24;
		if (parts & kPartSound) {
			if (parts & kPartSize)
				_stream->skip(kSizePart);
			for (uint j = 0; kPartOrder[j] != kPartSound; j++) {
				if (parts & kPartOrder[j])
					_stream->skip(_stream->readUint32LE());
			}
			byte wave[kWaveHeaderSize];
			_stream->readUint32LE();
			if (_stream->read(wave, sizeof(wave)) != sizeof(wave) || READ_BE_UINT32(wave) != MKTAG('R', 'I', 'F', 'F'))
				return false;
			const uint channels = READ_LE_UINT16(wave + 22), bits = READ_LE_UINT16(wave + 34);
			const uint32 rate = READ_LE_UINT32(wave + 24);
			if (!rate || (channels != 1 && channels != 2) || (bits != 8 && bits != 16))
				return false;
			byte flags = bits == 16 ? Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN : Audio::FLAG_UNSIGNED;
			if (channels == 2)
				flags |= Audio::FLAG_STEREO;
			_audioTrack = new H2OAudioTrack(rate, flags);
			const uint32 size = (uint64)rate * frameTime * i / 1000 * channels * (bits / 8);
			if (size) {
				byte *silence = (byte *)malloc(size);
				memset(silence, bits == 16 ? 0 : 0x80, size);
				_audioTrack->queue(silence, size);
			}
			addTrack(_audioTrack);
			return true;
		}
		_stream->seek(next);
	}
	return false;
}

void H2ODecoder::readNextPacket() {
	if (_videoTrack->getCurFrame() + 1 >= _videoTrack->getFrameCount()) {
		if (_audioTrack)
			_audioTrack->finish();
		return;
	}
	_videoTrack->next();
	const uint32 frame = _stream->readUint32LE(), size = frame & 0xffffff;
	if (size > (uint32)(_stream->size() - _stream->pos())) {
		_good = false;
		warning("H2ODecoder: frame %d is cut off", _videoTrack->getCurFrame());
		_stream->seek(0, SEEK_END);
		return;
	}
	byte *data = (byte *)malloc(MAX<uint32>(size, 1));
	_stream->read(data, size);
	if (!readFrame(data, size, frame >> 24)) {
		_good = false;
		warning("H2ODecoder: bad data in frame %d", _videoTrack->getCurFrame());
	}
	free(data);
}

bool H2ODecoder::readFrame(const byte *data, uint32 size, uint parts) {
	if (parts & ~(kPartSize | kPartHuffman | kPartSound | kPartPicture | kPartPalette))
		return false;
	if (parts & kPartSize) {
		if (size < kSizePart)
			return false;
		const uint32 width = READ_LE_UINT32(data + 4), height = READ_LE_UINT32(data + 8);
		if (width > 640 || height > 480)
			return false;
		_videoTrack->resize(width, height);
		data += kSizePart;
		size -= kSizePart;
	}
	for (uint i = 0; i < ARRAYSIZE(kPartOrder); i++) {
		if (!(parts & kPartOrder[i]))
			continue;
		if (size < 4)
			return false;
		const uint32 length = READ_LE_UINT32(data);
		data += 4;
		size -= 4;
		if (length > size)
			return false;
		bool good = true;
		switch (kPartOrder[i]) {
		case kPartHuffman:
			good = _huffman.load(data, length);
			break;
		case kPartPalette:
			good = _videoTrack->setPalette(data, length, _firstColor);
			break;
		case kPartPicture: {
			Common::Array<uint16> values;
			_huffman.decode(data, length, values);
			good = _videoTrack->draw(values);
			break;
		}
		default:
			good = !_audioTrack || readSound(data, length);
			break;
		}
		if (!good) {
			warning("H2ODecoder: bad part %x", kPartOrder[i]);
			return false;
		}
		data += length;
		size -= length;
	}
	return !size;
}

bool H2ODecoder::readSound(const byte *data, uint32 size) {
	if (size >= kWaveHeaderSize && READ_BE_UINT32(data) == MKTAG('R', 'I', 'F', 'F')) {
		data += kWaveHeaderSize;
		size -= kWaveHeaderSize;
	}
	uint32 length = size;
	byte *sound;
	if (_packedSound) {
		sound = unpackSound(data, size, length);
		if (!sound)
			return false;
	} else {
		sound = (byte *)malloc(MAX<uint32>(size, 1));
		memcpy(sound, data, size);
	}
	if (length)
		_audioTrack->queue(sound, length);
	else
		free(sound);
	return true;
}

byte *H2ODecoder::unpackSound(const byte *data, uint32 size, uint32 &unpacked) {
	uint32 pos = 0;
	bool bad = false, escape = false;
	auto read = [&](uint bits) -> int32 {
		escape = false;
		if (pos + bits > size * 8) {
			bad = true;
			return 0;
		}
		uint32 value = 0;
		for (uint i = 0; i < bits; i++, pos++)
			value |= (uint32)(data[pos >> 3] >> (pos & 7) & 1) << i;
		// The most negative value of each width is an escape.
		if (value >> (bits - 1)) {
			escape = !(value & ((1 << (bits - 1)) - 1));
			return (int32)value - (1 << bits);
		}
		return value;
	};

	const uint flags = read(4), shift = read(4) & 15;
	const uint channels = flags & 2 ? 2 : 1, bits = flags & 4 ? 8 : 16;
	uint width[2] = { 0, 0 }, repeat[2] = { 0, 0 };
	int32 last[2] = { 0, 0 };
	Common::Array<byte> out;
	auto put = [&](int32 value) {
		const uint32 sample = (uint32)value << shift;
		out.push_back(sample & 0xff);
		if (bits == 16)
			out.push_back(sample >> 8 & 0xff);
	};
	for (uint i = 0; i < channels; i++) {
		width[i] = (read(4) & 15) + 1;
		last[i] = read(bits);
		put(last[i]);
	}
	uint channel = 0;
	while (!bad) {
		int32 value;
		if (repeat[channel]) {
			repeat[channel]--;
			value = last[channel];
		} else {
			value = read(width[channel]);
			if (width[channel] != bits)
				value += last[channel];
			if (escape) {
				const uint kind = read(2) & 3;
				if (kind == 0) {
					const uint what = read(4) & 15;
					if (what == 0)
						break;
					if (what == 1)
						repeat[channel] = read(8) & 0xff;
					else
						width[channel] = what + 1;
					continue;
				}
				if (kind < 3) {
					width[channel] += kind == 1 ? 1 : -1;
					if (width[channel] < 1 || width[channel] > 16)
						bad = true;
					continue;
				}
			}
			last[channel] = value;
		}
		put(value);
		if (++channel == channels)
			channel = 0;
	}
	if (bad || (pos + 7) / 8 != size)
		return nullptr;
	unpacked = out.size();
	byte *result = (byte *)malloc(MAX<uint32>(unpacked, 1));
	memcpy(result, out.data(), unpacked);
	return result;
}

bool H2ODecoder::Huffman::load(const byte *data, uint32 size) {
	_levels.clear();
	_values.clear();
	if (size < 2 || data[0] < 1 || data[1] > 32)
		return false;
	_minBits = data[0];
	uint32 pos = 2, code = 0;
	for (uint bits = _minBits; bits <= data[1]; bits++) {
		if (pos + 2 > size)
			return false;
		Level level;
		level.first = code;
		level.count = READ_LE_UINT16(data + pos);
		level.index = _values.size();
		pos += 2;
		if (pos + level.count * 2 > size)
			return false;
		for (uint i = 0; i < level.count; i++, pos += 2)
			_values.push_back(READ_LE_UINT16(data + pos));
		_levels.push_back(level);
		code = (code + level.count) << 1;
	}
	return true;
}

void H2ODecoder::Huffman::decode(const byte *data, uint32 size, Common::Array<uint16> &values) const {
	uint64 buffer = 0; // the next bits, at the top
	int have = 0;
	uint32 pos = 0;
	uint level = 0;
	while (level < _levels.size()) {
		const int bits = _minBits + level;
		if (have < bits) {
			if (pos >= size)
				return;
			byte next[4] = { 0, 0, 0, 0 };
			memcpy(next, data + pos, MIN<uint32>(size - pos, 4));
			pos += 4;
			buffer |= (uint64)READ_LE_UINT32(next) << (32 - have);
			have += 32;
		}
		const uint32 code = (uint32)(buffer >> (64 - bits));
		if (code - _levels[level].first < _levels[level].count) {
			values.push_back(_values[_levels[level].index + code - _levels[level].first]);
			buffer <<= bits;
			have -= bits;
			level = 0;
		} else {
			level++;
		}
	}
}

H2ODecoder::H2OVideoTrack::H2OVideoTrack(uint width, uint height, int frameCount, uint frameTime) : _dirtyPalette(false),
		_curFrame(-1), _frameCount(frameCount), _frameTime(frameTime) {
	_surface.create(width, height, Graphics::PixelFormat::createFormatCLUT8());
	memset(_palette, 0, sizeof(_palette));
}

H2ODecoder::H2OVideoTrack::~H2OVideoTrack() {
	_surface.free();
}

void H2ODecoder::H2OVideoTrack::resize(uint width, uint height) {
	_surface.free();
	_surface.create(width, height, Graphics::PixelFormat::createFormatCLUT8());
}

bool H2ODecoder::H2OVideoTrack::setPalette(const byte *data, uint32 size, uint firstColor) {
	if (size < 2)
		return false;
	uint32 pos = 2;
	uint color = 0;
	for (uint runs = READ_LE_UINT16(data); runs; runs--) {
		if (pos + 2 > size)
			return false;
		color += data[pos];
		const uint count = data[pos + 1] ? data[pos + 1] : 256;
		pos += 2;
		if (pos + count * 3 > size || color + count > 256)
			return false;
		for (uint i = 0; i < count * 3; i++, pos++) {
			if (color * 3 + i >= firstColor * 3)
				_palette[color * 3 + i] = (data[pos] & 0x3f) << 2 | (data[pos] & 0x3f) >> 4;
		}
		color += count;
	}
	_dirtyPalette = true;
	return true;
}

bool H2ODecoder::H2OVideoTrack::draw(const Common::Array<uint16> &values) {
	const uint columns = _surface.w / 4, rows = _surface.h / 4;
	uint x = 0, y = 0, pos = 0;
	const uint count = values.size();
	if (!columns)
		return false;
	auto advance = [&](uint blocks) {
		x += blocks;
		y += x / columns;
		x %= columns;
	};

	while (y < rows) {
		if (pos >= count)
			return false;
		const uint16 value = values[pos++];
		if (value < 0x4000) {
			const uint high = value >> 8;
			uint run = high < 0x3b ? high + 1 : 0x80 << (high - 0x3b);
			const byte color = value & 0xff;
			if (!color) {
				advance(run);
				continue;
			}
			for (; run && y < rows; run--) {
				for (int line = 0; line < 4; line++)
					memset(_surface.getBasePtr(x * 4, y * 4 + line), color, 4);
				advance(1);
			}
		} else if (value < 0x5000) {
			for (uint run = (value & 0xfff) + 1; run && y < rows; run--) {
				if (pos + 2 > count)
					return false;
				const uint16 mask = values[pos], colors = values[pos + 1];
				pos += 2;
				for (int i = 0; i < 16; i++)
					*(byte *)_surface.getBasePtr(x * 4 + (i & 3), y * 4 + (i >> 2)) = mask >> i & 1 ? colors >> 8 : colors & 0xff;
				advance(1);
			}
		} else if (value < 0x6000) {
			for (uint run = (value & 0xfff) + 1; run && y < rows; run--) {
				if (pos >= count)
					return false;
				const uint16 mask = values[pos++];
				uint used = 0;
				for (int i = 0; i < 16; i++) {
					if (!(mask >> i & 1))
						continue;
					if (pos + used / 2 >= count)
						return false;
					const uint16 pair = values[pos + used / 2];
					*(byte *)_surface.getBasePtr(x * 4 + (i & 3), y * 4 + (i >> 2)) = used & 1 ? pair >> 8 : pair & 0xff;
					used++;
				}
				pos += (used + 1) / 2;
				advance(1);
			}
		} else {
			break;
		}
	}
	return true;
}

H2ODecoder::H2OAudioTrack::H2OAudioTrack(uint rate, byte flags) : AudioTrack(Audio::Mixer::kSFXSoundType), _flags(flags) {
	_stream = Audio::makeQueuingAudioStream(rate, (flags & Audio::FLAG_STEREO) != 0);
}

H2ODecoder::H2OAudioTrack::~H2OAudioTrack() {
	delete _stream;
}

void H2ODecoder::H2OAudioTrack::queue(byte *data, uint32 size) {
	_stream->queueBuffer(data, size, DisposeAfterUse::YES, _flags);
}

void H2ODecoder::H2OAudioTrack::finish() {
	_stream->finish();
}

Audio::AudioStream *H2ODecoder::H2OAudioTrack::getAudioStream() const {
	return _stream;
}

} // End of namespace TexMurphy
