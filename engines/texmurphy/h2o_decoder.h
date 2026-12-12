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

#ifndef TEXMURPHY_H2O_DECODER_H
#define TEXMURPHY_H2O_DECODER_H

#include "common/array.h"
#include "common/rational.h"

#include "graphics/surface.h"

#include "video/video_decoder.h"

namespace Audio {
class QueuingAudioStream;
}

namespace TexMurphy {

/**
 * H2O movies and speech of The Pandora Directive (TEX4.EXE 0x58997). After a
 * 0x40 byte header each frame has an u32 with the size and, in the top byte,
 * the parts that follow:
 *  - 0x80: new size of the picture, 0x14 bytes
 *  - 0x40: Huffman table of the pictures from here on
 *  - 0x01: changes of the palette
 *  - 0x02: picture of 4x4 blocks over the last one, coded with that table
 *  - 0x04: sound, as it is or coded in differences; the first has a WAVE header
 * Each part but the first starts with its u32 size. Speech has the size 0x0.
 */
class H2ODecoder : public Video::VideoDecoder {
public:
	H2ODecoder();
	~H2ODecoder() override;

	/** Palette entries below this one are left alone. */
	void setFirstColor(uint color) { _firstColor = color; }

	bool loadStream(Common::SeekableReadStream *stream) override;
	void close() override;

	/** False after a frame with data that could not be read. */
	bool isGood() const { return _good; }

protected:
	void readNextPacket() override;

private:
	/** Canonical Huffman codes of 16-bit values, first bit at the top (0x587d2, 0x32080). */
	class Huffman {
	public:
		Huffman() : _minBits(0) {}
		bool load(const byte *data, uint32 size);
		void decode(const byte *data, uint32 size, Common::Array<uint16> &values) const;

	private:
		struct Level {
			uint32 first, count;
			uint32 index;
		};
		Common::Array<Level> _levels; ///< For each length from the shortest one on.
		Common::Array<uint16> _values;
		uint _minBits;
	};

	class H2OVideoTrack : public FixedRateVideoTrack {
	public:
		H2OVideoTrack(uint width, uint height, int frameCount, uint frameTime);
		~H2OVideoTrack() override;

		uint16 getWidth() const override { return _surface.w; }
		uint16 getHeight() const override { return _surface.h; }
		Graphics::PixelFormat getPixelFormat() const override { return _surface.format; }
		int getCurFrame() const override { return _curFrame; }
		int getFrameCount() const override { return _frameCount; }
		const Graphics::Surface *decodeNextFrame() override { return &_surface; }
		const byte *getPalette() const override { _dirtyPalette = false; return _palette; }
		bool hasDirtyPalette() const override { return _dirtyPalette; }

		void next() { _curFrame++; }
		void resize(uint width, uint height);
		bool setPalette(const byte *data, uint32 size, uint firstColor);
		/** Draw a picture (0x3212d). */
		bool draw(const Common::Array<uint16> &values);

	protected:
		Common::Rational getFrameRate() const override { return Common::Rational(1000, _frameTime); }

	private:
		Graphics::Surface _surface;
		byte _palette[256 * 3];
		mutable bool _dirtyPalette;
		int _curFrame, _frameCount;
		uint _frameTime;
	};

	class H2OAudioTrack : public AudioTrack {
	public:
		H2OAudioTrack(uint rate, byte flags);
		~H2OAudioTrack() override;
		void queue(byte *data, uint32 size);
		void finish();

	protected:
		Audio::AudioStream *getAudioStream() const override;

	private:
		Audio::QueuingAudioStream *_stream;
		byte _flags;
	};

	bool findSound(uint frames, uint frameTime);
	bool readFrame(const byte *data, uint32 size, uint parts);
	bool readSound(const byte *data, uint32 size);
	/** Decode the differences of a part of the sound (0x5a7d8). */
	static byte *unpackSound(const byte *data, uint32 size, uint32 &unpacked);

	Common::SeekableReadStream *_stream;
	H2OVideoTrack *_videoTrack;
	H2OAudioTrack *_audioTrack;
	Huffman _huffman;
	uint _firstColor;
	bool _packedSound, _good;
};

} // End of namespace TexMurphy

#endif
