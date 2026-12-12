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

#ifndef TEXMURPHY_VR_RENDERER_H
#define TEXMURPHY_VR_RENDERER_H

#include "common/array.h"

namespace TexMurphy {

/**
 * The software renderer for real-time 3D rooms (0x47ef4). All numbers are fixed
 * point as in the original: 16.16 in the world, 20.12 on the screen.
 */
class VRRenderer {
public:
	VRRenderer();

	/** 0x46b08: objects with their polygons. */
	bool loadGeometry(const Common::Array<byte> &data);
	/** 0x46eb2 and 0x47c63 */
	bool loadTextures(const Common::Array<byte> &data);
	/** 0x473a9: which objects can be seen, and their order. */
	void loadSectors(const Common::Array<byte> &data) { _sectors = data; }

	/** 0x49531, and 0x493ec for a screen with 200 lines */
	void setWindow(int width, int height, bool lowResolution = false);
	int width() const { return _width; }
	int height() const { return _height; }
	/** The place of the player in world units and the direction in 1/10 degree. */
	void setCamera(int32 x, int32 y, int32 height, int angle, int pitch);

	/** Draw the room. The size of the result is width() x height(). */
	const byte *render();
	const byte *pixels() const { return _buffer.data(); }

	enum {
		kNothing = -1
	};
	/** 0x3e66a: the object at a point of the window, or kNothing. */
	uint32 pick(int x, int y);

	uint objectCount() const { return _objects.size(); }
	void showObject(uint index, bool visible);
	/** True when pick() can return this: an object, or the polygons with this name. */
	bool canPick(uint32 value) const;
	/** The mean of the vertices of the polygons that pick() gives as this value; returns how many polygons, -1 when all are hidden. */
	int pickPosition(uint32 value, int32 &x, int32 &y, int32 &h) const;
	uint visibleObjectCount() const { return _visible.size(); }
	uint drawnPolygonCount() const { return _drawList.size(); }
	const int32 *objectPosition(uint index) const { return _objects[index].position; }

	// For the animations. Polygons have an id with 16 bits in an object.
	void moveObject(uint index, int32 dx, int32 dh, int32 dy);
	void showPolygon(uint index, uint id, bool visible);
	void setTexture(uint index, uint id, uint texture);
	/** The place of the first vertex of a polygon. */
	void polygonPosition(uint index, uint id, int32 &x, int32 &y) const;

	enum {
		kDeltaHeader = 8
	};
	/** The number of pictures in a texture that has the changes for another one. */
	uint deltaFrameCount(uint texture) const;
	/** Returns the place of the next picture. */
	uint32 applyDeltaFrame(uint texture, uint32 position, uint target);

	static int32 cosine(int angle);
	static int32 sine(int angle) { return cosine(angle - 900); }

	struct Vertex {
		int32 x, y, z, u, v;
	};

private:
	enum {
		kTextured = 2,
		kSprite = 4,
		kWall = 8,
		kTransparent = 0x10,
		kAffineClip = 0x100,
		kTranslucentSprite = 1,
		kHidden = 1 << 31
	};
	struct Point3 {
		int32 x, y, z;
	};
	struct SpritePart {
		int32 x, y, flags, u0, v0, u1, v1;
	};
	struct Polygon {
		uint object;
		uint32 flags, id, type, texture;
		Common::Array<uint32> indices;
		Common::Array<int32> uv;
		// Sprites only.
		int32 width, height, textureWidth, textureHeight;
		uint32 anchorX, anchorY;
		Common::Array<SpritePart> parts;

		Common::Array<Vertex> projected, clipped;
		bool visible;
		int32 scaleX, scaleY, screenX, screenY, depth;
	};
	uint32 pickValue(const Polygon &polygon) const;

	struct Node {
		int polygon, front, back; ///< kNothing: none
		int32 normal[3], distance;
	};
	struct Object {
		uint32 flags;
		uint firstVertex, vertexCount;
		uint firstPolygon, polygonCount;
		int32 position[3], radius, halfHeight;
		int root;
	};
	struct VisibleObject {
		uint object;
		int32 depth;
	};
	struct Texture {
		uint32 offset, width, height;
	};

	// Visibility and transformation.
	void findVisible();
	void visitSector(uint32 offset);
	void visitObjects(uint32 offset, bool sorted);
	void visitObjectTree(uint32 offset);
	void visitSectorTree(uint32 offset);
	bool isBehind(uint32 offset) const;
	bool isVisible(uint object, int32 &depth) const;
	Point3 toCamera(int32 x, int32 y, int32 z) const;
	uint32 texturePixels(uint texture) const;
	uint32 sector(uint32 offset) const;
	void transform();
	void project();
	void projectPolygon(Polygon &polygon);
	Polygon spritePart(const Polygon &sprite, uint part);
	void projectSprite(Polygon &polygon);
	Vertex projectVertex(const Polygon &polygon, uint index) const;
	Vertex clipNear(const Polygon &polygon, uint previous, uint current) const;
	void clip();
	void clipPolygon(Polygon &polygon);
	bool clipWall(Polygon &polygon, Common::Array<Vertex> &vertices);
	void clipEdge(const Polygon &polygon, Common::Array<Vertex> &vertices, bool vertical, int32 limit, bool keepGreater) const;
	void order();
	void orderTree(int node, Common::Array<VisibleObject> &list);

	// Drawing.
	void draw(Polygon &polygon);
	void drawSprite(const Polygon &polygon);
	void drawWall(const Polygon &polygon, bool transparent);
	void drawAffine(const Polygon &polygon);
	void drawFloor(const Polygon &polygon);
	void drawPerspective(const Polygon &polygon, bool transparent);
	void drawTranslucent(const Polygon &polygon);
	void drawFlat(const Polygon &polygon);

	uint32 rowOffset(const Texture &texture, int32 row) const;
	byte texel(const Texture &texture, int32 position) const;
	void plot(int x, int y, byte color) {
		if (x >= 0 && x < _width && y >= 0 && y < _height)
			_buffer[y * _width + x] = color;
	}
	void plotTexel(int x, int y, const Texture &texture, int32 position, bool transparent) {
		byte color = texel(texture, position);
		if (color || !transparent)
			plot(x, y, color);
	}

	class Edge;

	int _width, _height;
	int32 _left, _top, _right, _bottom;  ///< Clip rectangle, 20.12.
	int32 _centerX, _centerY, _focal, _focalY;
	int32 _cameraX, _cameraY, _cameraHeight, _cos, _sin;
	int _pitch;
	int32 _pitchCos, _pitchSin;
	int32 _eye[3];

	Common::Array<byte> _buffer;
	Common::Array<Object> _objects;
	Common::Array<Polygon> _polygons;
	Common::Array<Node> _nodes;
	Common::Array<Point3> _vertices, _transformed;
	Common::Array<byte> _sectors, _textureData;
	Common::Array<Texture> _textures;

	Common::Array<VisibleObject> _visible;
	Common::Array<bool> _visited;
	Common::Array<uint> _drawList;
};

} // End of namespace TexMurphy

#endif
