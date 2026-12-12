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

#ifndef TEXMURPHY_PTF_DECODER_H
#define TEXMURPHY_PTF_DECODER_H

#include "audio/audiostream.h"

#include "common/array.h"
#include "common/rational.h"

#include "graphics/surface.h"

#include "video/video_decoder.h"

namespace TexMurphy {

/**
 * PTF movies of Under a Killing Moon. After a 0x40 byte header comes a list of
 * chunks, each with a s32 size and an u16 type:
 *  - 0xF1FA: FLIC frame. The size includes the 6 byte header.
 *  - 0x0B1C: frame of 4x4 blocks. The size excludes the 6 byte header; a
 *    negative size means that a 768 byte palette comes before the -size bytes.
 *  - "WV": part of a RIFF WAVE file; there can be several files. The size excludes the 6 byte header.
 * This is not a FLIC file (Video::FlicDecoder cannot read it): the FLIC frames
 * use a 6-bit palette chunk and are mixed with the other two chunk types.
 */
class PTFDecoder : public Video::VideoDecoder {
public:
	PTFDecoder();
	~PTFDecoder() override;

	/** Palette entries below this one are left alone (the original's UI colours). */
	void setFirstColor(uint color) { _firstColor = color; }

	/** Frame time in 1/60 s; the original passes 6 for its movies. */
	void setTicksPerFrame(uint ticks) { _ticksPerFrame = ticks; }

	bool loadStream(Common::SeekableReadStream *stream) override;
	void close() override;

protected:
	void readNextPacket() override;

private:
	struct Chunk {
		uint32 offset; ///< Of the data after the 6 byte header.
		uint32 size;
		uint16 type;
		bool hasPalette;
	};

	struct WaveFormat {
		uint32 rate, channels, bits, dataSize;
	};

	class PTFVideoTrack : public FixedRateVideoTrack {
	public:
		PTFVideoTrack(uint16 width, uint16 height, int frameCount, uint ticksPerFrame, uint firstColor);
		~PTFVideoTrack() override;

		uint16 getWidth() const override { return _surface.w; }
		uint16 getHeight() const override { return _surface.h; }
		Graphics::PixelFormat getPixelFormat() const override { return _surface.format; }
		int getCurFrame() const override { return _curFrame; }
		int getFrameCount() const override { return _frameCount; }
		const Graphics::Surface *decodeNextFrame() override { return &_surface; }
		const byte *getPalette() const override { _dirtyPalette = false; return _palette; }
		bool hasDirtyPalette() const override { return _dirtyPalette; }

		void decodeFlic(const byte *data, uint32 size);
		void decodeBlocks(const byte *data, uint32 size, bool hasPalette);

	protected:
		Common::Rational getFrameRate() const override { return Common::Rational(60, _ticksPerFrame); }

	private:
		void setColors(const byte *rgb, uint first, uint count, uint shift);
		void decodePalette(const byte *data, const byte *end, uint shift);
		void decodeBrun(const byte *data, const byte *end);
		void decodeLC(const byte *data, const byte *end);
		void decodeDelta(const byte *data, const byte *end);

		Graphics::Surface _surface;
		byte _palette[256 * 3];
		mutable bool _dirtyPalette;
		int _curFrame, _frameCount;
		uint _ticksPerFrame, _firstColor;
	};

	class PTFAudioTrack : public AudioTrack {
	public:
		PTFAudioTrack(uint rate, byte flags);
		~PTFAudioTrack() override;

		void queue(byte *data, uint32 size);
		void finish() { _stream->finish(); }

	protected:
		Audio::AudioStream *getAudioStream() const override { return _stream; }

	private:
		Audio::QueuingAudioStream *_stream;
		byte _flags;
	};

	bool readChunkList(uint32 size);
	bool readWaveHeader(Chunk &chunk, WaveFormat &format);
	bool createAudioTrack();
	void startWave(int frame);
	void queueAudio(int untilFrame);

	Common::SeekableReadStream *_stream;
	Common::Array<Chunk> _video;
	Common::Array<Chunk> _audio;
	Common::Array<int> _audioFrame; ///< Number of video frames before each audio chunk.
	uint _nextAudio;
	uint32 _audioLeft, _audioQueued;
	WaveFormat _format;
	PTFVideoTrack *_videoTrack;
	PTFAudioTrack *_audioTrack;
	uint _firstColor, _ticksPerFrame;
};

} // End of namespace TexMurphy

#endif
