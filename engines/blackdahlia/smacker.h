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

#ifndef BLACKDAHLIA_SMACKER_H
#define BLACKDAHLIA_SMACKER_H

#include "common/memstream.h"
#include "video/smk_decoder.h"

namespace BlackDahlia {

/**
 * A TSH movie is cut into several Smacker segments, but the frames run on
 * across the cuts: the first frame of a segment only redraws the blocks
 * that change, and its palette may copy entries of the one before. A fresh
 * SmackerDecoder starts from a black frame and palette, which leaves black
 * 4x4 blocks wherever the picture did not change. This decoder starts its
 * frame buffer and palette from the last frame of the previous segment.
 */
class SegmentSmackerDecoder : public Video::SmackerDecoder {
public:
	SegmentSmackerDecoder(const Graphics::Surface *frame, const byte *pal) : _seedFrame(frame), _seedPal(pal) {}

protected:
	class SeededTrack : public SmackerVideoTrack {
	public:
		SeededTrack(uint32 width, uint32 height, uint32 frameCount, const Common::Rational &frameRate, uint32 flags, uint32 version)
			: SmackerVideoTrack(width, height, frameCount, frameRate, flags, version) {}
		void seed(const Graphics::Surface *frame, const byte *pal) {
			if (frame && frame->w == _surface->w && frame->h == _surface->h)
				_surface->copyRectToSurface(*frame, 0, 0, Common::Rect(frame->w, frame->h));
			if (pal) {
				// a palette record that sets all 256 entries (6 bits each)
				byte rec[1 + 768];
				rec[0] = 768 / 4;
				for (int i = 0; i < 768; i++)
					rec[1 + i] = pal[i] >> 2;
				Common::MemoryReadStream ms(rec, sizeof(rec));
				unpackPalette(&ms);
			}
		}
	};

	SmackerVideoTrack *createVideoTrack(uint32 width, uint32 height, uint32 frameCount, const Common::Rational &frameRate, uint32 flags, uint32 version) const override {
		SeededTrack *t = new SeededTrack(width, height, frameCount, frameRate, flags, version);
		t->seed(_seedFrame, _seedPal);
		return t;
	}

private:
	const Graphics::Surface *_seedFrame;
	const byte *_seedPal;
};

} // End of namespace BlackDahlia

#endif
