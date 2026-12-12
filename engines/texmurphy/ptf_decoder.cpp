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

#include "texmurphy/ptf_decoder.h"
#include "texmurphy/block_video.h"
#include "texmurphy/detection.h"

#include "audio/decoders/raw.h"

#include "common/debug.h"
#include "common/endian.h"
#include "common/stream.h"
#include "common/textconsole.h"

namespace TexMurphy {

enum {
	kPTFHeaderSize = 0x40,
	kChunkHeaderSize = 6,
	kFrameFlic = 0xF1FA,
	kFrameBlocks = 0x0B1C,
	kChunkWave = 0x5657, // "WV"
	kWaveHeaderSize = 44,
	kPaletteSize = 256 * 3
};

PTFDecoder::PTFDecoder() : _stream(nullptr), _nextAudio(0), _audioLeft(0), _audioQueued(0), _videoTrack(nullptr),
		_audioTrack(nullptr), _firstColor(0), _ticksPerFrame(6) {
}

PTFDecoder::~PTFDecoder() {
	close();
}

void PTFDecoder::close() {
	VideoDecoder::close();
	delete _stream;
	_stream = nullptr;
	_video.clear();
	_audio.clear();
	_audioFrame.clear();
	_nextAudio = 0;
	_audioLeft = 0;
	_audioQueued = 0;
	_videoTrack = nullptr;
	_audioTrack = nullptr;
}

bool PTFDecoder::loadStream(Common::SeekableReadStream *stream) {
	close();
	_stream = stream;

	byte header[kPTFHeaderSize];
	if (stream->read(header, sizeof(header)) != sizeof(header) || READ_BE_UINT32(header + 4) != MKTAG('.', 'P', 'T', 'F')) {
		close();
		return false;
	}

	const uint32 size = MIN<uint32>(READ_LE_UINT32(header), stream->size());
	const uint frames = READ_LE_UINT16(header + 10);
	const uint width = READ_LE_UINT16(header + 12);
	const uint height = READ_LE_UINT16(header + 14);

	if (!readChunkList(size) || (!_video.empty() && (!width || !height || width > 1024 || height > 768))) {
		close();
		return false;
	}
	if (_video.size() != frames)
		warning("PTFDecoder: header has %u frames, data has %u", frames, _video.size());

	if (!_video.empty()) {
		_videoTrack = new PTFVideoTrack(width, height, _video.size(), _ticksPerFrame, _firstColor);
		addTrack(_videoTrack);
	}
	if (!_audio.empty() && createAudioTrack() && !_videoTrack)
		queueAudio(0);

	debugC(1, kDebugVideo, "PTF %ux%u, %u frames, %u audio chunks", width, height, _video.size(), _audio.size());
	return true;
}

bool PTFDecoder::readChunkList(uint32 size) {
	uint32 pos = kPTFHeaderSize;
	while (pos + kChunkHeaderSize <= size) {
		_stream->seek(pos);
		const int32 stored = _stream->readSint32LE();
		Chunk chunk;
		chunk.type = _stream->readUint16LE();
		chunk.offset = pos + kChunkHeaderSize;
		chunk.hasPalette = false;

		if (chunk.type == kFrameFlic) {
			if (stored < kChunkHeaderSize)
				return false;
			chunk.size = stored - kChunkHeaderSize;
		} else if (chunk.type == kFrameBlocks) {
			chunk.hasPalette = stored < 0;
			chunk.size = chunk.hasPalette ? (uint32)(-(int64)stored) + kPaletteSize : stored;
		} else if (chunk.type == kChunkWave && stored >= 0) {
			chunk.size = stored;
		} else {
			warning("PTFDecoder: unknown chunk %04x at %x", chunk.type, pos);
			return false;
		}
		if (chunk.size > size - chunk.offset) {
			warning("PTFDecoder: chunk at %x is cut off", pos);
			return false;
		}

		if (chunk.type == kChunkWave) {
			_audio.push_back(chunk);
			_audioFrame.push_back(_video.size());
		} else {
			_video.push_back(chunk);
		}
		pos = chunk.offset + chunk.size;
	}
	return !_video.empty() || !_audio.empty();
}

bool PTFDecoder::readWaveHeader(Chunk &chunk, WaveFormat &format) {
	byte header[kWaveHeaderSize];
	_stream->seek(chunk.offset);
	if (chunk.size < kWaveHeaderSize || _stream->read(header, sizeof(header)) != sizeof(header) ||
			READ_BE_UINT32(header) != MKTAG('R', 'I', 'F', 'F'))
		return false;
	if (READ_BE_UINT32(header + 36) != MKTAG('d', 'a', 't', 'a') || READ_LE_UINT16(header + 20) != 1) {
		warning("PTFDecoder: audio is not plain PCM");
		return false;
	}

	format.channels = READ_LE_UINT16(header + 22);
	format.rate = READ_LE_UINT32(header + 24);
	format.bits = READ_LE_UINT16(header + 34);
	format.dataSize = READ_LE_UINT32(header + 40);
	chunk.offset += kWaveHeaderSize;
	chunk.size -= kWaveHeaderSize;
	return format.rate && (format.channels == 1 || format.channels == 2) && (format.bits == 8 || format.bits == 16);
}

bool PTFDecoder::createAudioTrack() {
	if (!readWaveHeader(_audio[0], _format)) {
		_audio.clear();
		return false;
	}

	byte flags = 0;
	if (_format.bits == 16)
		flags |= Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN;
	else
		flags |= Audio::FLAG_UNSIGNED;
	if (_format.channels == 2)
		flags |= Audio::FLAG_STEREO;

	_audioTrack = new PTFAudioTrack(_format.rate, flags);
	startWave(_audioFrame[0]);
	addTrack(_audioTrack);
	return true;
}

void PTFDecoder::startWave(int frame) {
	_audioLeft = _format.dataSize;

	// In a capture of the original's title movie the second WAVE file, whose
	// first chunk comes after 368 frames, starts with the display of frame 366.
	const uint32 samples = (uint64)_format.rate * MAX(frame - 2, 0) * _ticksPerFrame / 60;
	const uint32 target = samples * _format.channels * (_format.bits / 8);
	if (target > _audioQueued) {
		const uint32 bytes = target - _audioQueued;
		byte *silence = (byte *)malloc(bytes);
		memset(silence, _format.bits == 16 ? 0 : 0x80, bytes);
		_audioTrack->queue(silence, bytes);
		_audioQueued = target;
	}
}

void PTFDecoder::queueAudio(int untilFrame) {
	while (_audioTrack && _nextAudio < _audio.size() && _audioFrame[_nextAudio] <= untilFrame) {
		// A movie can hold more than one WAVE file.
		Chunk &chunk = _audio[_nextAudio];
		WaveFormat format;
		if (_nextAudio && readWaveHeader(chunk, format)) {
			if (format.rate != _format.rate || format.channels != _format.channels || format.bits != _format.bits) {
				warning("PTFDecoder: audio format changes in the movie");
				_nextAudio = _audio.size();
				_audioTrack->finish();
				return;
			}
			_format = format;
			startWave(_audioFrame[_nextAudio]);
		}
		_nextAudio++;

		const uint32 size = MIN(chunk.size, _audioLeft);
		if (size) {
			byte *data = (byte *)malloc(size);
			_stream->seek(chunk.offset);
			_stream->read(data, size);
			_audioTrack->queue(data, size);
			_audioLeft -= size;
			_audioQueued += size;
		}
		if (_nextAudio == _audio.size())
			_audioTrack->finish();
	}
}
void PTFDecoder::readNextPacket() {
	if (!_videoTrack) {
		queueAudio(0);
		return;
	}

	const int frame = _videoTrack->getCurFrame() + 1;
	if (frame >= (int)_video.size()) {
		queueAudio(frame);
		return;
	}

	const Chunk &chunk = _video[frame];
	byte *data = (byte *)malloc(MAX<uint32>(chunk.size, 1));
	_stream->seek(chunk.offset);
	const uint32 got = _stream->read(data, chunk.size);
	if (chunk.type == kFrameFlic)
		_videoTrack->decodeFlic(data, got);
	else
		_videoTrack->decodeBlocks(data, got, chunk.hasPalette);
	free(data);

	// Keep one second of sound ahead of the picture.
	queueAudio(frame + 1 + 60 / _ticksPerFrame);
}

PTFDecoder::PTFVideoTrack::PTFVideoTrack(uint16 width, uint16 height, int frameCount, uint ticksPerFrame, uint firstColor) :
		_dirtyPalette(false), _curFrame(-1), _frameCount(frameCount), _ticksPerFrame(ticksPerFrame), _firstColor(firstColor) {
	_surface.create(width, height, Graphics::PixelFormat::createFormatCLUT8());
	memset(_palette, 0, sizeof(_palette));
}

PTFDecoder::PTFVideoTrack::~PTFVideoTrack() {
	_surface.free();
}

void PTFDecoder::PTFVideoTrack::setColors(const byte *rgb, uint first, uint count, uint shift) {
	for (uint i = 0; i < count && first + i < 256; i++) {
		if (first + i < _firstColor)
			continue;
		for (uint c = 0; c < 3; c++) {
			const byte v = (rgb[i * 3 + c] >> shift) & 0x3f; // 6-bit VGA DAC value
			_palette[(first + i) * 3 + c] = (v << 2) | (v >> 4);
		}
	}
	_dirtyPalette = true;
}

void PTFDecoder::PTFVideoTrack::decodePalette(const byte *data, const byte *end, uint shift) {
	if (end - data < 2)
		return;
	uint packets = READ_LE_UINT16(data);
	data += 2;
	uint color = 0;
	while (packets-- && end - data >= 2) {
		color += data[0];
		const uint count = data[1] ? data[1] : 256;
		data += 2;
		if ((uint)(end - data) < count * 3)
			return;
		setColors(data, color, count, shift);
		data += count * 3;
		color += count;
	}
}

void PTFDecoder::PTFVideoTrack::decodeBrun(const byte *data, const byte *end) {
	for (int y = 0; y < _surface.h; y++) {
		byte *dst = (byte *)_surface.getBasePtr(0, y);
		int x = 0;
		data++; // packet count, not used
		while (x < _surface.w) {
			if (end - data < 2)
				return;
			const int8 n = (int8)*data++;
			const int count = ABS<int>(n);
			if (!count || count > _surface.w - x)
				return;
			if (n < 0) {
				if (end - data < count)
					return;
				memcpy(dst + x, data, count);
				data += count;
			} else {
				memset(dst + x, *data++, count);
			}
			x += count;
		}
	}
}

void PTFDecoder::PTFVideoTrack::decodeLC(const byte *data, const byte *end) {
	if (end - data < 4)
		return;
	int y = READ_LE_UINT16(data);
	uint lines = READ_LE_UINT16(data + 2);
	data += 4;
	for (; lines-- && y < _surface.h && data < end; y++) {
		byte *dst = (byte *)_surface.getBasePtr(0, y);
		uint packets = *data++;
		int x = 0;
		while (packets--) {
			if (end - data < 2)
				return;
			x += data[0];
			const int8 n = (int8)data[1];
			const int count = ABS<int>(n);
			data += 2;
			if (count > _surface.w - x || end - data < (n < 0 ? 1 : count))
				return;
			if (n < 0) {
				memset(dst + x, *data++, count);
			} else {
				memcpy(dst + x, data, count);
				data += count;
			}
			x += count;
		}
	}
}

void PTFDecoder::PTFVideoTrack::decodeDelta(const byte *data, const byte *end) {
	if (end - data < 2)
		return;
	uint lines = READ_LE_UINT16(data);
	data += 2;
	int y = 0;
	while (lines--) {
		uint packets;
		int lastPixel = -1;
		while (true) {
			if (end - data < 2)
				return;
			const uint16 op = READ_LE_UINT16(data);
			data += 2;
			if (!(op & 0x8000)) {
				packets = op;
				break;
			}
			if (op & 0x4000)
				y += (uint16)-(int16)op;
			else
				lastPixel = op & 0xff;
		}
		if (y >= _surface.h)
			return;

		byte *dst = (byte *)_surface.getBasePtr(0, y);
		int x = 0;
		while (packets--) {
			if (end - data < 2)
				return;
			x += data[0];
			const int8 n = (int8)data[1];
			data += 2;
			const int count = ABS<int>(n) * 2;
			if (count > _surface.w - x || end - data < (n < 0 ? 2 : count))
				return;
			if (n < 0) {
				// The original fills dwords (0x20d30) and then the last one or
				// two pixels with the first byte of the pair only.
				for (int i = 0; i < count; i++)
					dst[x + i] = data[i < (count & ~3) ? (i & 1) : 0];
				data += 2;
			} else {
				memcpy(dst + x, data, count);
				data += count;
			}
			x += count;
		}
		// The original writes the last pixel where the packets ended.
		if (lastPixel >= 0 && x < _surface.w)
			dst[x] = lastPixel;
		y++;
	}
}

void PTFDecoder::PTFVideoTrack::decodeFlic(const byte *data, uint32 size) {
	_curFrame++;
	if (size < 10)
		return;

	const byte *end = data + size;
	uint chunks = READ_LE_UINT16(data);
	data += 10;
	while (chunks-- && end - data >= 6) {
		const uint32 chunkSize = READ_LE_UINT32(data);
		const uint type = READ_LE_UINT16(data + 4);
		if (chunkSize < 6 || chunkSize > (uint32)(end - data)) {
			warning("PTFDecoder: bad FLIC chunk size in frame %d", _curFrame);
			return;
		}
		const byte *body = data + 6;
		const byte *bodyEnd = data + chunkSize;
		switch (type) {
		case 4:
			decodePalette(body, bodyEnd, 2);
			break;
		case 11:
			decodePalette(body, bodyEnd, 0);
			break;
		case 7:
			decodeDelta(body, bodyEnd);
			break;
		case 12:
			decodeLC(body, bodyEnd);
			break;
		case 13:
			_surface.fillRect(Common::Rect(_surface.w, _surface.h), 0);
			break;
		case 15:
			decodeBrun(body, bodyEnd);
			break;
		case 16:
			if (chunkSize - 6 >= (uint32)_surface.w * _surface.h)
				_surface.copyRectToSurface(body, _surface.w, 0, 0, _surface.w, _surface.h);
			break;
		default:
			warning("PTFDecoder: unknown FLIC chunk %u in frame %d", type, _curFrame);
			break;
		}
		data += chunkSize;
	}
}

void PTFDecoder::PTFVideoTrack::decodeBlocks(const byte *data, uint32 size, bool hasPalette) {
	_curFrame++;
	const byte *end = data + size;
	if (hasPalette) {
		if (size < kPaletteSize)
			return;
		setColors(data, 0, 256, 0);
		if (!_firstColor)
			memset(_palette, 0, 3); // the original forces colour 0 to black
		data += kPaletteSize;
	}

	if (!decodeBlockFrame(_surface, data, end - data))
		warning("PTFDecoder: bad block data in frame %d", _curFrame);
}

PTFDecoder::PTFAudioTrack::PTFAudioTrack(uint rate, byte flags) : AudioTrack(Audio::Mixer::kSFXSoundType), _flags(flags) {
	_stream = Audio::makeQueuingAudioStream(rate, (flags & Audio::FLAG_STEREO) != 0);
}

PTFDecoder::PTFAudioTrack::~PTFAudioTrack() {
	delete _stream;
}

void PTFDecoder::PTFAudioTrack::queue(byte *data, uint32 size) {
	_stream->queueBuffer(data, size, DisposeAfterUse::YES, _flags);
}

} // End of namespace TexMurphy
