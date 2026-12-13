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

#ifndef RIANA_PICT_H
#define RIANA_PICT_H

#include "common/array.h"
#include "graphics/surface.h"

namespace Riana {

/** A picture in the pixel format of the screen, with a mask of its solid pixels. */
struct Picture {
	Graphics::Surface surface;
	/** One byte for each pixel; 0 is transparent. Empty when all pixels are solid. */
	Common::Array<byte> mask;

	Picture() {}
	Picture(const Picture &) = delete;
	Picture &operator=(const Picture &) = delete;
	~Picture() { surface.free(); }
	bool solid(int x, int y) const;
};

/**
 * Decode the picture records of the scene files: two rectangles, a size, a
 * QuickDraw picture and a word. With transparent set, pixels that equal the
 * first pixel are transparent.
 */
bool decodePicture(const Common::Array<byte> &data, const Graphics::PixelFormat &format, bool transparent, Picture &out);

} // End of namespace Riana

#endif
