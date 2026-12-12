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

#ifndef TEXMURPHY_BLOCK_VIDEO_H
#define TEXMURPHY_BLOCK_VIDEO_H

#include "common/scummsys.h"

namespace Graphics {
struct Surface;
}

namespace TexMurphy {

/**
 * Draw a frame of 4x4 blocks (TEX197.EXE 0x10c7b) over the last frame. PTF
 * chunk 0x0B1C and BIC+ movies use it.
 * @return false when the data is bad
 */
bool decodeBlockFrame(Graphics::Surface &surface, const byte *data, uint32 size);

} // End of namespace TexMurphy

#endif
