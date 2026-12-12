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

#ifndef TEXMURPHY_BIC_DECODER_H
#define TEXMURPHY_BIC_DECODER_H

#include "common/rational.h"

#include "graphics/surface.h"

#include "video/video_decoder.h"

namespace Audio {
class QueuingAudioStream;
}

namespace TexMurphy {

/**
 * BIC+ movies of Under a Killing Moon (TEX197.EXE 0x10314): a 0x340 byte header
 * with the palette and a WAVE header, the first part of the sound, then for each
 * frame u32 size, the 4x4 block data and the sound for a later frame.
 *
 * Movies without sound and without a tag (0x108dc): a 0x30c byte header with the
 * size, the frame count and the palette, then u32 size and block data per frame.
 */
class BICDecoder : public Video::VideoDecoder {
public:
	BICDecoder();
	~BICDecoder() override;

	void setFirstColor(uint color) { _firstColor = color; }
	void setTicksPerFrame(uint ticks) { _ticksPerFrame = ticks; }

	bool loadStream(Common::SeekableReadStream *stream) override;
	void close() override;

protected:
	void readNextPacket() override;

private:
	class BICVideoTrack : public FixedRateVideoTrack {
	public:
		BICVideoTrack(uint width, uint height, int frameCount, uint ticksPerFrame, const byte *palette, uint firstColor);
		~BICVideoTrack() override;

		uint16 getWidth() const override { return _surface.w; }
		uint16 getHeight() const override { return _surface.h; }
		Graphics::PixelFormat getPixelFormat() const override { return _surface.format; }
		int getCurFrame() const override { return _curFrame; }
		int getFrameCount() const override { return _frameCount; }
		const Graphics::Surface *decodeNextFrame() override { return &_surface; }
		const byte *getPalette() const override { _dirtyPalette = false; return _palette; }
		bool hasDirtyPalette() const override { return _dirtyPalette; }
		void decode(const byte *data, uint32 size);

	protected:
		Common::Rational getFrameRate() const override { return Common::Rational(60, _ticksPerFrame); }

	private:
		Graphics::Surface _surface;
		byte _palette[256 * 3];
		mutable bool _dirtyPalette;
		int _curFrame, _frameCount;
		uint _ticksPerFrame;
	};

	class BICAudioTrack : public AudioTrack {
	public:
		BICAudioTrack(uint rate, byte flags);
		~BICAudioTrack() override;
		void queue(byte *data, uint32 size);
		void finish();

	protected:
		Audio::AudioStream *getAudioStream() const override;

	private:
		Audio::QueuingAudioStream *_stream;
		byte _flags;
	};

	/** Queue up to this many bytes of sound from the current stream position. */
	void queueAudio(uint32 size);

	Common::SeekableReadStream *_stream;
	BICVideoTrack *_videoTrack;
	BICAudioTrack *_audioTrack;
	uint _firstColor, _ticksPerFrame;
	uint32 _audioLeft, _audioPerFrame;
	int _audioFrames;
};

} // End of namespace TexMurphy

#endif
