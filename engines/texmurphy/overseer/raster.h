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

#ifndef TEXMURPHY_OVERSEER_RASTER_H
#define TEXMURPHY_OVERSEER_RASTER_H

#include "common/scummsys.h"

namespace TexMurphy {
namespace Overseer {

/** A projected vertex. */
struct ScreenVertex {
	float x, y;
	float rhw;   ///< 1 / z
	int32 iy;    ///< First row at or below the vertex; filled in by the raster.
	float u, v;
};

/** An 8-bit texture with its colours already in the format of the screen. */
struct RasterTexture {
	const byte *pixels;
	const uint16 *palette;
	int w, h;
	bool transparent; ///< Colour 0 is not drawn.
	bool skip;        ///< Polygons with this texture are not drawn.
};

/** The software rasteriser of the game: perspective-correct every 16 pixels. */
class Raster {
public:
	/** Nothing is read outside of the memory of the program. */
	Raster(uint16 *buffer, int pitch, int rows, const byte *memory, const byte *memoryEnd)
		: _buffer(buffer), _pitch(pitch), _rows(rows), _memory(memory), _memoryEnd(memoryEnd) {}

	/** Draw one convex polygon. Changes the vertices. */
	void polygon(ScreenVertex *v, int count, const RasterTexture &tex);

private:
	struct Edge {
		float x, dx;
		int iy, rows;
		float z, dz, u, du, v, dv;
	};
	struct Gradients {
		float zx, ux, vx, zy, uy, vy;
	};
	enum {
		kMaxEdges = 100
	};

	uint16 *_buffer;
	int _pitch; ///< In pixels.
	int _rows;
	const byte *_memory, *_memoryEnd;

	byte texel(const byte *s) const { return s >= _memory && s < _memoryEnd ? *s : 0; }

	static bool gradients(const ScreenVertex *v, int count, Gradients &g);
	static void edge(Edge &e, const ScreenVertex &a, const ScreenVertex &b, const Gradients &g);
	template<bool transparent>
	void fill(const Edge *left, int lefts, const Edge *right, int rights, int y, const Gradients &g, const RasterTexture &tex);
};

} // End of namespace Overseer
} // End of namespace TexMurphy

#endif
