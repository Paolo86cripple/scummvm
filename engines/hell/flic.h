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


#ifndef HELL_FLIC_H
#define HELL_FLIC_H

#include "common/noncopyable.h"
#include "common/rect.h"
#include "graphics/surface.h"

namespace Common {
class SeekableReadStream;
}

namespace Hell {

/**
 * Player for FLI and FLC animations. Frames are drawn straight onto the target
 * surface, because an animation starts on top of the picture that is there.
 */
class Flic : Common::NonCopyable {
public:
	Flic() : _stream(nullptr), _target(nullptr), _frameCount(0), _frame(0), _width(0), _height(0), _x(0), _y(0), _paletteChanged(false) {}
	~Flic() { close(); }

	/** Takes the stream. x or y of -1 centres the animation. */
	bool open(Common::SeekableReadStream *stream, const Graphics::Surface &target, int x = -1, int y = -1);
	void close();
	bool isOpen() const { return _stream != nullptr; }

	uint frameCount() const { return _frameCount; }
	/** The number of frames drawn so far. */
	uint frame() const { return _frame; }

	/**
	 * Draw the next frame. The caller checks frame() against frameCount() first.
	 * @param palette  256 RGB entries that palette chunks change
	 * @return false when the data is not valid
	 */
	bool drawFrame(Graphics::Surface &target, byte *palette);

	const Common::Rect &dirtyRect() const { return _dirty; }
	bool paletteChanged() const { return _paletteChanged; }

private:
	bool decodePalette(Common::SeekableReadStream &s, byte *palette, int shift);
	bool decodeByteRun(Common::SeekableReadStream &s);
	bool decodeLineDelta(Common::SeekableReadStream &s);
	bool decodeWordDelta(Common::SeekableReadStream &s);
	bool put(int x, int y, byte color);

	Common::SeekableReadStream *_stream;
	Graphics::Surface *_target;
	Common::Rect _dirty;
	uint _frameCount, _frame;
	int _width, _height, _x, _y;
	bool _paletteChanged;
};

} // End of namespace Hell

#endif
