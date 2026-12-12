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

#include "texmurphy/bic_decoder.h"
#include "texmurphy/block_video.h"

#include "audio/audiostream.h"
#include "audio/decoders/raw.h"

#include "common/endian.h"
#include "common/stream.h"
#include "common/textconsole.h"

namespace TexMurphy {

enum {
	kHeaderSize = 0x340,
	kPaletteOffset = 0x40,
	kSilentHeaderSize = 0x30c,
	kSilentPaletteOffset = 0xc,
	kWaveOffset = 0x14,
	kAudioAhead = 10 ///< Frames of sound before the first picture (0x1044b).
};

BICDecoder::BICDecoder() : _stream(nullptr), _videoTrack(nullptr), _audioTrack(nullptr), _firstColor(0),
		_ticksPerFrame(6), _audioLeft(0), _audioPerFrame(0), _audioFrames(0) {
}

BICDecoder::~BICDecoder() {
	close();
}

void BICDecoder::close() {
	VideoDecoder::close();
	delete _stream;
	_stream = nullptr;
	_videoTrack = nullptr;
	_audioTrack = nullptr;
	_audioLeft = 0;
}

bool BICDecoder::loadStream(Common::SeekableReadStream *stream) {
	close();
	_stream = stream;

	byte header[kHeaderSize];
	if (stream->read(header, kSilentHeaderSize) != kSilentHeaderSize) {
		close();
		return false;
	}
	if (READ_BE_UINT32(header) != MKTAG('B', 'I', 'C', '+')) {
		const uint silentFrames = READ_LE_UINT16(header + 4);
		const uint silentWidth = READ_LE_UINT16(header + 6);
		const uint silentHeight = READ_LE_UINT16(header + 8);
		if (READ_LE_UINT32(header) != (uint32)(stream->size() - kSilentHeaderSize) || READ_LE_UINT16(header + 10) != 8
				|| !silentFrames || !silentWidth || !silentHeight || silentWidth > 1024 || silentHeight > 768) {
			close();
			return false;
		}
		_videoTrack = new BICVideoTrack(silentWidth, silentHeight, silentFrames, _ticksPerFrame, header + kSilentPaletteOffset, _firstColor);
		addTrack(_videoTrack);
		return true;
	}
	if (stream->read(header + kSilentHeaderSize, kHeaderSize - kSilentHeaderSize) != kHeaderSize - kSilentHeaderSize) {
		close();
		return false;
	}

	const uint frames = READ_LE_UINT16(header + 8);
	const uint width = READ_LE_UINT16(header + 10);
	const uint height = READ_LE_UINT16(header + 12);
	const uint audioStart = READ_LE_UINT16(header + 0x12);
	_audioPerFrame = READ_LE_UINT16(header + 0x10);
	if (!frames || !width || !height || width > 1024 || height > 768) {
		close();
		return false;
	}
	_videoTrack = new BICVideoTrack(width, height, frames, _ticksPerFrame, header + kPaletteOffset, _firstColor);
	addTrack(_videoTrack);

	const byte *wave = header + kWaveOffset;
	const uint channels = READ_LE_UINT16(wave + 22), bits = READ_LE_UINT16(wave + 34);
	const uint32 rate = READ_LE_UINT32(wave + 24);
	if (READ_BE_UINT32(wave) == MKTAG('R', 'I', 'F', 'F') && rate && (channels == 1 || channels == 2) && (bits == 8 || bits == 16)) {
		byte flags = bits == 16 ? Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN : Audio::FLAG_UNSIGNED;
		if (channels == 2)
			flags |= Audio::FLAG_STEREO;
		_audioLeft = READ_LE_UINT32(wave + 40);
		_audioTrack = new BICAudioTrack(rate, flags);

		// The sound starts after this frame is on the screen (0x10718).
		if (audioStart > 1) {
			const uint32 size = (uint64)rate * (audioStart - 1) * _ticksPerFrame / 60 * channels * (bits / 8);
			byte *silence = (byte *)malloc(size);
			memset(silence, bits == 16 ? 0 : 0x80, size);
			_audioTrack->queue(silence, size);
		}
		_audioFrames = kAudioAhead - (int)audioStart;
		if (_audioFrames > 0)
			queueAudio(_audioFrames * _audioPerFrame);
		addTrack(_audioTrack);
	}
	return true;
}

void BICDecoder::queueAudio(uint32 size) {
	size = MIN(size, _audioLeft);
	if (!size)
		return;
	byte *data = (byte *)malloc(size);
	const uint32 got = _stream->read(data, size);
	if (got != size)
		warning("BICDecoder: sound is cut off");
	_audioLeft = got == size ? _audioLeft - size : 0;
	_audioTrack->queue(data, got);
	if (!_audioLeft)
		_audioTrack->finish();
}

void BICDecoder::readNextPacket() {
	if (_videoTrack->getCurFrame() + 1 >= _videoTrack->getFrameCount()) {
		if (_audioTrack)
			queueAudio(_audioLeft);
		return;
	}

	const uint32 size = _stream->readUint32LE();
	if (size > (uint32)(_stream->size() - _stream->pos())) {
		warning("BICDecoder: frame %d is cut off", _videoTrack->getCurFrame() + 1);
		static const byte nothing = 0;
		_videoTrack->decode(&nothing, 0);
		return;
	}
	byte *data = (byte *)malloc(MAX<uint32>(size, 1));
	_stream->read(data, size);
	_videoTrack->decode(data, size);
	free(data);
	if (_audioTrack && ++_audioFrames > 0)
		queueAudio(_audioPerFrame);
}

BICDecoder::BICVideoTrack::BICVideoTrack(uint width, uint height, int frameCount, uint ticksPerFrame, const byte *palette,
		uint firstColor) : _dirtyPalette(true), _curFrame(-1), _frameCount(frameCount), _ticksPerFrame(ticksPerFrame) {
	_surface.create(width, height, Graphics::PixelFormat::createFormatCLUT8());
	memset(_palette, 0, sizeof(_palette));
	for (uint i = firstColor * 3; i < sizeof(_palette); i++)
		_palette[i] = (palette[i] & 0x3f) << 2 | (palette[i] & 0x3f) >> 4;
}

BICDecoder::BICVideoTrack::~BICVideoTrack() {
	_surface.free();
}

void BICDecoder::BICVideoTrack::decode(const byte *data, uint32 size) {
	_curFrame++;
	if (!decodeBlockFrame(_surface, data, size))
		warning("BICDecoder: bad data in frame %d", _curFrame);
}

BICDecoder::BICAudioTrack::BICAudioTrack(uint rate, byte flags) : AudioTrack(Audio::Mixer::kSFXSoundType), _flags(flags) {
	_stream = Audio::makeQueuingAudioStream(rate, (flags & Audio::FLAG_STEREO) != 0);
}

BICDecoder::BICAudioTrack::~BICAudioTrack() {
	delete _stream;
}

void BICDecoder::BICAudioTrack::queue(byte *data, uint32 size) {
	_stream->queueBuffer(data, size, DisposeAfterUse::YES, _flags);
}

void BICDecoder::BICAudioTrack::finish() {
	_stream->finish();
}

Audio::AudioStream *BICDecoder::BICAudioTrack::getAudioStream() const {
	return _stream;
}

} // End of namespace TexMurphy
