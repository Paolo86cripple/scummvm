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

#include "common/endian.h"
#include "common/hashmap.h"
#include "common/textconsole.h"
#include "common/util.h"

#include "texmurphy/vr_renderer.h"

namespace TexMurphy {

enum {
	kEyeDistance = 0xaaaa,
	kNearPlane = 0x10000,
	kUnit = 1 << 12,        ///< One pixel on the screen.
	kSpriteList = (int32)0xa5a5a5a5,
	kSqzHeader = 16
};

static int32 mul16(int32 a, int32 b) {
	return (int32)(((int64)a * b) >> 16);
}

static int32 mul12(int32 a, int32 b) {
	return (int32)(((int64)a * b) >> 12);
}

static int32 div12(int32 a, int32 b) {
	return b ? (int32)((int64)a * 4096 / b) : 0;
}

static int32 div16(int32 a, int32 b) {
	return b ? (int32)((int64)a * 65536 / b) : 0;
}

static int32 add(int32 a, int32 b) {
	return (int32)((uint32)a + (uint32)b);
}

VRRenderer::VRRenderer() : _width(0), _height(0), _left(0), _top(0), _right(0), _bottom(0), _centerX(0), _centerY(0), _focal(0), _focalY(0),
		_cameraX(0), _cameraY(0), _cameraHeight(0), _cos(0), _sin(0),
		_pitch(0), _pitchCos(0x10000), _pitchSin(0) {
	memset(_eye, 0, sizeof(_eye));
}

// --- Loading ---

static uint32 read32(const Common::Array<byte> &data, uint32 offset) {
	if (offset > data.size() || data.size() - offset < 4)
		error("TexMurphy: 3D room data ends at %u, offset %u needed", data.size(), offset);
	return READ_LE_UINT32(&data[offset]);
}

bool VRRenderer::loadGeometry(const Common::Array<byte> &data) {
	enum {
		kHeaderSize = 0x30,
		kObjectSize = 0x28,
		kPolygonSize = 0x28,
		kSpriteSize = 0x1c,
		kPartSize = 0x20,
		kNodeSize = 0x1c,
		kTransformedSize = 0x10
	};
	if (data.size() < kHeaderSize)
		return false;
	const uint32 objectCount = read32(data, 0xc);
	const uint32 base = kHeaderSize;
	const uint32 positions = objectCount * 4, vertices = positions + objectCount * 12;

	for (uint i = 0; i < objectCount; i++) {
		const uint32 o = base + read32(data, base + i * 4);
		Object object;
		object.flags = read32(data, o);
		object.vertexCount = read32(data, o + 4);
		object.firstVertex = (read32(data, o + 8) - vertices) / 12;
		object.firstPolygon = _polygons.size();
		object.polygonCount = read32(data, o + 0xc);
		const uint32 position = base + read32(data, o + 0x10);
		for (uint k = 0; k < 3; k++)
			object.position[k] = read32(data, position + k * 4);
		object.radius = read32(data, o + 0x14);
		object.halfHeight = read32(data, o + 0x18);
		const uint32 root = read32(data, o + 0x1c);

		Common::HashMap<uint32, int> polygonAt;
		uint32 p = o + kObjectSize;
		for (uint j = 0; j < object.polygonCount; j++) {
			polygonAt[p - base] = _polygons.size();
			Polygon polygon;
			polygon.object = i;
			const uint32 count = read32(data, p + 4);
			polygon.flags = read32(data, p + 8);
			polygon.id = read32(data, p + 0xc);
			polygon.type = read32(data, p + 0x10);
			polygon.texture = read32(data, p + 0x24);
			polygon.width = polygon.height = polygon.textureWidth = polygon.textureHeight = 0;
			polygon.anchorX = polygon.anchorY = 0;
			polygon.visible = false;
			polygon.scaleX = polygon.scaleY = polygon.screenX = polygon.screenY = polygon.depth = 0;
			p += kPolygonSize;
			if (polygon.flags & kSprite) {
				polygon.width = read32(data, p);
				polygon.height = read32(data, p + 4);
				polygon.textureWidth = read32(data, p + 8);
				polygon.textureHeight = read32(data, p + 0xc);
				const uint32 partCount = read32(data, p + 0x10);
				polygon.anchorX = read32(data, p + 0x14);
				polygon.anchorY = read32(data, p + 0x18);
				p += kSpriteSize;
				for (uint k = 0; k < partCount; k++, p += kPartSize) {
					SpritePart part;
					part.x = read32(data, p);
					part.y = read32(data, p + 4);
					part.flags = read32(data, p + 0xc);
					part.u0 = read32(data, p + 0x10);
					part.v0 = read32(data, p + 0x14);
					part.u1 = read32(data, p + 0x18);
					part.v1 = read32(data, p + 0x1c);
					polygon.parts.push_back(part);
				}
				if (partCount && (polygon.anchorX >= partCount || polygon.anchorY >= partCount))
					return false;
			}
			for (uint k = 0; k < count; k++, p += 4)
				polygon.indices.push_back(read32(data, p) / kTransformedSize);
			if ((polygon.flags & kTextured) && !(polygon.flags & kSprite)) {
				for (uint k = 0; k < count * 2; k++, p += 4)
					polygon.uv.push_back(read32(data, p));
			}
			_polygons.push_back(polygon);
		}

		object.root = kNothing;
		if (object.flags & 1) {
			const uint firstNode = _nodes.size();
			Common::HashMap<uint32, int> nodeAt;
			for (uint j = 0; j < object.polygonCount; j++)
				nodeAt[p - base + j * kNodeSize] = firstNode + j;
			for (uint j = 0; j < object.polygonCount; j++, p += kNodeSize) {
				Node node;
				const uint32 polygon = read32(data, p), front = read32(data, p + 0x14), back = read32(data, p + 0x18);
				if (!polygonAt.contains(polygon) || (front && !nodeAt.contains(front)) || (back && !nodeAt.contains(back)))
					return false;
				node.polygon = polygonAt[polygon];
				node.front = front ? nodeAt[front] : (int)kNothing;
				node.back = back ? nodeAt[back] : (int)kNothing;
				for (uint k = 0; k < 3; k++)
					node.normal[k] = read32(data, p + 4 + k * 4);
				node.distance = read32(data, p + 0x10);
				_nodes.push_back(node);
			}
			if (root) {
				if (!nodeAt.contains(root))
					return false;
				object.root = nodeAt[root];
			}
		} else if (root) {
			return false;
		}
		_objects.push_back(object);
	}

	uint vertexCount = 0;
	for (uint i = 0; i < _objects.size(); i++)
		vertexCount = MAX(vertexCount, _objects[i].firstVertex + _objects[i].vertexCount);
	for (uint i = 0; i < vertexCount; i++) {
		Point3 point;
		point.x = read32(data, base + vertices + i * 12);
		point.y = read32(data, base + vertices + i * 12 + 4);
		point.z = read32(data, base + vertices + i * 12 + 8);
		_vertices.push_back(point);
	}
	_transformed.resize(vertexCount + 4);
	for (uint i = 0; i < _polygons.size(); i++) {
		for (uint k = 0; k < _polygons[i].indices.size(); k++) {
			if (_polygons[i].indices[k] >= vertexCount)
				return false;
		}
	}
	return true;
}

/** 0x47c63 */
static bool unpackSqz(const Common::Array<byte> &data, Common::Array<byte> &result) {
	uint32 pos = kSqzHeader;
	while (pos + 2 <= data.size()) {
		const int16 size = (int16)READ_LE_UINT16(&data[pos]);
		pos += 2;
		if (!size)
			break;
		const uint32 length = ABS((int)size);
		if (length > data.size() - pos)
			return false;
		const uint32 end = pos + length;
		if (size < 0) {
			const uint old = result.size();
			result.resize(old + length);
			memcpy(&result[old], &data[pos], length);
			pos = end;
			continue;
		}
		while (pos < end) {
			const byte code = data[pos++];
			if (!(code & 0x80)) {
				const uint32 count = code + 1;
				if (count > end - pos)
					return false;
				const uint old = result.size();
				result.resize(old + count);
				memcpy(&result[old], &data[pos], count);
				pos += count;
				continue;
			}
			if (pos >= end)
				return false;
			uint count = code & 0x7f, distance;
			const byte low = data[pos++];
			if (low & 0x80) {
				distance = ((low & 0x7f) << 8 | ((count << 4) & 0xff)) >> 4;
				count = (count >> 4) + 3;
			} else {
				if (pos >= end)
					return false;
				distance = low << 8 | data[pos++];
				count += 3;
			}
			if (!distance || distance > result.size())
				return false;
			const uint old = result.size();
			result.resize(old + count);
			for (uint i = 0; i < count; i++)
				result[old + i] = result[old + i - distance];
		}
	}
	return true;
}

bool VRRenderer::loadTextures(const Common::Array<byte> &data) {
	if (data.size() < kSqzHeader)
		return false;
	if (READ_LE_UINT32(&data[0]) == MKTAG('Z', 'Q', 'S', '.')) {
		_textureData.reserve(READ_LE_UINT32(&data[12]));
		if (!unpackSqz(data, _textureData))
			return false;
	} else {
		_textureData = data;
	}
	const uint32 count = read32(_textureData, 8);
	uint32 offset = 12 + count * 12;
	for (uint i = 0; i < count; i++) {
		Texture texture;
		texture.offset = offset;
		texture.width = read32(_textureData, offset);
		texture.height = read32(_textureData, offset + 4);
		offset += 12 + texture.height * 4 + texture.width * texture.height;
		if (offset > _textureData.size())
			return false;
		_textures.push_back(texture);
	}
	for (uint i = 0; i < _polygons.size(); i++) {
		if ((_polygons[i].flags & 3) && _polygons[i].texture >= _textures.size())
			return false;
	}
	return true;
}

uint32 VRRenderer::rowOffset(const Texture &texture, int32 row) const {
	const uint64 offset = (uint64)((int64)texture.offset + 12 + (int64)row * 4);
	return offset + 4 <= _textureData.size() ? READ_LE_UINT32(&_textureData[(uint32)offset]) : 0;
}

byte VRRenderer::texel(const Texture &texture, int32 position) const {
	const uint32 offset = texture.offset + 12 + texture.height * 4 + (position >> 12);
	return offset < _textureData.size() ? _textureData[offset] : 0;
}

// --- Camera ---

void VRRenderer::setWindow(int width, int height, bool lowResolution) {
	_width = width;
	_height = height;
	_left = _top = 0;
	_right = (width - 1) * kUnit;
	_bottom = (height - 1) * kUnit;
	_centerX = width * kUnit / 2;
	_centerY = height * kUnit / 2;
	_focal = mul12(_centerX, 0x1bb6);
	_focalY = lowResolution ? mul12(_focal, 0xd55) : _focal;
	_buffer.resize(width * height);
}

int32 VRRenderer::cosine(int angle) {
	angle %= 3600;
	if (angle < 0)
		angle += 3600;
	return (int32)floor(65536.0 * cos(angle * M_PI / 1800.0) + 0.5);
}

void VRRenderer::setCamera(int32 x, int32 y, int32 height, int angle, int pitch) {
	_cameraX = x;
	_cameraY = y;
	_cameraHeight = height;
	_cos = cosine(angle);
	_sin = sine(angle);
	// 0x48944
	_eye[0] = x + mul16(-kEyeDistance, _sin);
	_eye[1] = height;
	_eye[2] = y + mul16(-kEyeDistance, _cos);
	_pitch = pitch;
	_pitchCos = cosine(pitch);
	_pitchSin = sine(pitch);
	if (_pitch) {
		_eye[0] = x + mul16(mul16(-kEyeDistance, _sin), _pitchCos);
		_eye[1] = height + mul16(kEyeDistance, _pitchSin);
		_eye[2] = y + mul16(mul16(-kEyeDistance, _cos), _pitchCos);
	}
}

// --- Changes ---

/** 0x4b0f6 */
void VRRenderer::moveObject(uint index, int32 dx, int32 dh, int32 dy) {
	if (index >= _objects.size())
		error("TexMurphy: object %u in a 3D room", index);
	Object &object = _objects[index];
	for (uint i = object.firstVertex; i < object.firstVertex + object.vertexCount; i++) {
		_vertices[i].x += dx;
		_vertices[i].y += dh;
		_vertices[i].z += dy;
	}
	object.position[0] += dx;
	object.position[1] += dh;
	object.position[2] += dy;
}

void VRRenderer::showPolygon(uint index, uint id, bool visible) {
	if (index >= _objects.size())
		error("TexMurphy: object %u in a 3D room", index);
	const Object &object = _objects[index];
	for (uint i = object.firstPolygon; i < object.firstPolygon + object.polygonCount; i++) {
		if ((_polygons[i].id & 0xffff) != (id & 0xffff))
			continue;
		if (visible)
			_polygons[i].flags &= ~(uint32)kHidden;
		else
			_polygons[i].flags |= (uint32)kHidden;
	}
}

void VRRenderer::setTexture(uint index, uint id, uint texture) {
	if (index >= _objects.size() || texture >= _textures.size())
		error("TexMurphy: texture %u for object %u in a 3D room", texture, index);
	const Object &object = _objects[index];
	for (uint i = object.firstPolygon; i < object.firstPolygon + object.polygonCount; i++) {
		if ((_polygons[i].id & 0xffff) == (id & 0xffff))
			_polygons[i].texture = texture;
	}
}

void VRRenderer::polygonPosition(uint index, uint id, int32 &x, int32 &y) const {
	x = y = 0;
	if (index >= _objects.size())
		error("TexMurphy: object %u in a 3D room", index);
	const Object &object = _objects[index];
	for (uint i = object.firstPolygon; i < object.firstPolygon + object.polygonCount; i++) {
		if ((_polygons[i].id & 0xffff) == (id & 0xffff) && !_polygons[i].indices.empty()) {
			x = _vertices[_polygons[i].indices[0]].x;
			y = _vertices[_polygons[i].indices[0]].z;
			return;
		}
	}
}

uint32 VRRenderer::texturePixels(uint texture) const {
	if (texture >= _textures.size())
		error("TexMurphy: texture %u in a 3D room", texture);
	return _textures[texture].offset + 12 + _textures[texture].height * 4;
}

uint VRRenderer::deltaFrameCount(uint texture) const {
	return read32(_textureData, texturePixels(texture)) & 0xffff;
}

/** 0x4b53b */
uint32 VRRenderer::applyDeltaFrame(uint texture, uint32 position, uint target) {
	const uint32 source = texturePixels(texture);
	uint32 to = texturePixels(target);
	int32 left = (int16)(read32(_textureData, source + position) & 0xffff);
	position += 2;
	while (left > 0) {
		if (source + position >= _textureData.size())
			error("TexMurphy: picture %u of a 3D room ends too early", texture);
		const byte code = _textureData[source + position++];
		left--;
		if (code & 0x80) {
			to += code & 0x7f;
			continue;
		}
		if (source + position + code > _textureData.size() || to + code > _textureData.size())
			error("TexMurphy: picture %u of a 3D room ends too early", texture);
		memcpy(&_textureData[to], &_textureData[source + position], code);
		to += code;
		position += code;
		left -= code;
	}
	return position;
}

void VRRenderer::showObject(uint index, bool visible) {
	if (index >= _objects.size())
		return;
	if (visible)
		_objects[index].flags &= ~(uint32)kHidden;
	else
		_objects[index].flags |= (uint32)kHidden;
}

bool VRRenderer::canPick(uint32 value) const {
	for (uint i = 0; i < _polygons.size(); i++) {
		const Polygon &polygon = _polygons[i];
		if (pickValue(polygon) == value && !(polygon.flags & (uint32)kHidden) &&
				!(_objects[polygon.object].flags & (uint32)kHidden))
			return true;
	}
	return false;
}

int VRRenderer::pickPosition(uint32 value, int32 &x, int32 &y, int32 &h) const {
	int64 sx = 0, sy = 0, sh = 0;
	uint count = 0, polygons = 0, shown = 0;
	for (uint i = 0; i < _polygons.size(); i++) {
		const Polygon &polygon = _polygons[i];
		if (pickValue(polygon) != value)
			continue;
		polygons++;
		if (!(polygon.flags & (uint32)kHidden) && !(_objects[polygon.object].flags & (uint32)kHidden))
			shown++;
		for (uint k = 0; k < polygon.indices.size(); k++) {
			const Point3 &v = _vertices[polygon.indices[k]];
			sx += v.x;
			sy += v.z;
			sh += v.y;
			count++;
		}
	}
	x = count ? (int32)(sx / count) : 0;
	y = count ? (int32)(sy / count) : 0;
	h = count ? (int32)(sh / count) : 0;
	return polygons && !shown ? -1 : (int)polygons;
}

const byte *VRRenderer::render() {
	memset(_buffer.data(), 0, _buffer.size());
	findVisible();
	transform();
	project();
	clip();
	order();
	for (uint i = 0; i < _drawList.size(); i++)
		draw(_polygons[_drawList[i]]);
	return _buffer.data();
}

// --- Visibility ---

uint32 VRRenderer::sector(uint32 offset) const {
	return read32(_sectors, offset);
}

/** 0x5ae40 */
void VRRenderer::findVisible() {
	_visible.clear();
	const uint32 count = sector(0);
	_visited.clear();
	_visited.resize(count + 1);
	for (uint i = 1; i <= count; i++) {
		if (!_visited[i]) {
			_visited[i] = true;
			visitSector(sector(i * 4) + (count + 1) * 4);
		}
	}
}

void VRRenderer::visitSector(uint32 offset) {
	switch (sector(offset) & 0x1f) {
	case 0:
		visitObjects(offset, false);
		break;
	case 1:
		visitObjects(offset, true);
		break;
	case 2:
		visitObjectTree(offset + 4);
		break;
	case 3:
		visitSectorTree(offset + 4);
		break;
	default:
		error("TexMurphy: sector type %u in a 3D room", sector(offset));
	}
}

/** 0x5aece and 0x5af1b: a sorted list starts with the object that is farthest away. */
void VRRenderer::visitObjects(uint32 offset, bool sorted) {
	const uint32 count = sector(offset + 4);
	const uint first = _visible.size();
	offset += 8;
	for (uint i = 0; i < count; i++, offset += sorted ? 16 : 4) {
		VisibleObject entry;
		entry.object = sector(offset);
		if (!isVisible(entry.object, entry.depth))
			continue;
		uint pos = _visible.size();
		if (sorted) {
			while (pos > first && _visible[pos - 1].depth < entry.depth)
				pos--;
		}
		_visible.insert_at(pos, entry);
	}
}

/** The eye is behind the plane of a tree node. */
bool VRRenderer::isBehind(uint32 offset) const {
	int32 distance = 0;
	for (uint k = 0; k < 3; k++)
		distance = add(distance, mul16(_eye[k], (int32)sector(offset + k * 4)));
	return add(distance, (int32)sector(offset + 12)) < 0;
}

/** 0x5afa8 */
void VRRenderer::visitObjectTree(uint32 offset) {
	while (!sector(offset)) {
		uint32 first = sector(offset + 20), second = sector(offset + 24);
		if (isBehind(offset + 4))
			SWAP(first, second);
		const uint32 base = (sector(0) + 1) * 4;
		visitObjectTree(first + base);
		offset = second + base;
	}
	visitObjects(offset, true);
}

/** 0x5b01d */
void VRRenderer::visitSectorTree(uint32 offset) {
	const uint32 base = (sector(0) + 1) * 4;
	while (!sector(offset)) {
		uint32 first = sector(offset + 20), second = sector(offset + 24);
		if (isBehind(offset + 4))
			SWAP(first, second);
		visitSectorTree(first + base);
		offset = second + base;
	}
	const uint32 count = sector(offset + 4);
	for (uint i = 0; i < count; i++) {
		const uint32 index = sector(offset + 8 + i * 16);
		if (index >= _visited.size())
			error("TexMurphy: sector %u in a 3D room", index);
		_visited[index] = true;
		visitSector(sector(index * 4) + base);
	}
}

/** 0x5b111 */
bool VRRenderer::isVisible(uint index, int32 &depth) const {
	if (index >= _objects.size())
		error("TexMurphy: object %u in a 3D room", index);
	const Object &object = _objects[index];
	if (object.flags & kHidden)
		return false;
	const int32 dx = object.position[0] - _cameraX, dy = object.position[2] - _cameraY;
	depth = mul16(dy, _cos) + mul16(dx, _sin) + kEyeDistance;
	if (!_pitch && depth + object.radius <= kNearPlane)
		return false;
	const int32 side = ABS(mul16(dx, _cos) - mul16(dy, _sin));
	if (!_pitch)
		return side - object.radius <= depth + object.radius;

	// 0x5b1da: one of the corners is in the view.
	const int32 dh = object.position[1] - _cameraHeight, forward = depth - kEyeDistance;
	for (uint i = 0; i < 8; i++) {
		const int32 x = side + (i & 1 ? object.radius : -object.radius);
		const int32 h = dh + (i & 2 ? -object.halfHeight : object.halfHeight);
		const int32 z = forward + (i & 4 ? object.radius : -object.radius);
		const int32 d = mul16(z, _pitchCos) - mul16(h, _pitchSin) + kEyeDistance;
		if (d >= 0 && (((x >> 1) + x) >> 1) + x <= d)
			return true;
	}
	return false;
}

/** 0x58d47 */
VRRenderer::Point3 VRRenderer::toCamera(int32 x, int32 y, int32 z) const {
	const int32 dx = x - _cameraX, dy = z - _cameraY, dh = y - _cameraHeight;
	const int32 forward = mul16(dx, _sin) + mul16(dy, _cos);
	Point3 point;
	point.x = mul16(dx, _cos) - mul16(dy, _sin);
	if (_pitch) {
		point.y = mul16(dh, _pitchCos) + mul16(forward, _pitchSin);
		point.z = mul16(forward, _pitchCos) - mul16(dh, _pitchSin) + kEyeDistance;
	} else {
		point.y = dh;
		point.z = forward + kEyeDistance;
	}
	return point;
}

/** 0x58c88 */
void VRRenderer::transform() {
	for (uint i = 0; i < _visible.size(); i++) {
		const Object &object = _objects[_visible[i].object];
		for (uint k = object.firstVertex; k < object.firstVertex + object.vertexCount; k++) {
			_transformed[k] = toCamera(_vertices[k].x, _vertices[k].y, _vertices[k].z);
		}
	}
}

// --- Projection ---

VRRenderer::Vertex VRRenderer::projectVertex(const Polygon &polygon, uint index) const {
	const Point3 &point = _transformed[polygon.indices[index]];
	Vertex vertex;
	vertex.x = (int32)((int64)point.x * _focal / point.z) + _centerX;
	vertex.y = _centerY - (int32)((int64)point.y * _focalY / point.z);
	vertex.z = point.z;
	vertex.u = vertex.v = 0;
	if (polygon.flags & kTextured) {
		vertex.u = polygon.uv[index * 2];
		vertex.v = polygon.uv[index * 2 + 1];
	}
	return vertex;
}

/** 0x592d1: the point of an edge on the near plane. */
VRRenderer::Vertex VRRenderer::clipNear(const Polygon &polygon, uint previous, uint current) const {
	const Point3 &a = _transformed[polygon.indices[previous]], &b = _transformed[polygon.indices[current]];
	const int32 t = div16(b.z - kNearPlane, b.z - a.z);
	Vertex vertex;
	vertex.x = mul16(b.x + mul16(a.x - b.x, t), _focal) + _centerX;
	vertex.y = _centerY - mul16(b.y + mul16(a.y - b.y, t), _focalY);
	vertex.z = kNearPlane;
	vertex.u = vertex.v = 0;
	if (polygon.flags & kTextured) {
		vertex.u = polygon.uv[current * 2] + mul16(polygon.uv[previous * 2] - polygon.uv[current * 2], t);
		vertex.v = polygon.uv[current * 2 + 1] + mul16(polygon.uv[previous * 2 + 1] - polygon.uv[current * 2 + 1], t);
	}
	return vertex;
}

/** 0x58eb0 */
void VRRenderer::project() {
	for (uint i = 0; i < _visible.size(); i++) {
		const Object &object = _objects[_visible[i].object];
		for (uint j = object.firstPolygon; j < object.firstPolygon + object.polygonCount; j++) {
			projectPolygon(_polygons[j]);
		}
	}
}

void VRRenderer::projectPolygon(Polygon &polygon) {
	polygon.projected.resize(0);
	polygon.visible = false;
	if (!(polygon.flags & 0x202) || (polygon.flags & kHidden))
		return;
	if (polygon.flags & kSprite) {
		if (_pitch)
			polygon.visible = true;
		else
			projectSprite(polygon);
		return;
	}
	const uint count = polygon.indices.size();
	bool anyFront = false, anyBehind = false;
	for (uint k = 0; k < count; k++) {
		if (_transformed[polygon.indices[k]].z > kNearPlane)
			anyFront = true;
		else
			anyBehind = true;
	}
	if (!anyFront)
		return;
	if (!anyBehind) {
		for (uint k = 0; k < count; k++)
			polygon.projected.push_back(projectVertex(polygon, k));
	} else {
		const bool wall = (polygon.flags & kWall) && !_pitch;
		uint previous = wall ? 0 : count - 1;
		for (uint k = 0; k < count; k++) {
			const uint current = wall ? (k + 1) % count : k;
			const bool previousIn = _transformed[polygon.indices[previous]].z > kNearPlane;
			const bool currentIn = _transformed[polygon.indices[current]].z > kNearPlane;
			if (previousIn)
				polygon.projected.push_back(projectVertex(polygon, previous));
			if (previousIn != currentIn)
				polygon.projected.push_back(clipNear(polygon, previous, current));
			previous = current;
		}
	}
	int64 area = 0;
	const Common::Array<Vertex> &v = polygon.projected;
	for (uint k = 0, previous = v.size() - 1; k < v.size(); previous = k++)
		area += (int64)(v[previous].x - v[k].x) * (v[previous].y + v[k].y);
	polygon.visible = area >= 0;
}

/** 0x590dc */
void VRRenderer::projectSprite(Polygon &polygon) {
	const Point3 &point = _transformed[polygon.indices[0]];
	if (point.z <= kNearPlane)
		return;
	const int64 x = ((int64)point.x * _focal / point.z + _centerX) * 16;
	if (x != (int32)x)
		return;
	polygon.screenX = (int32)x;
	polygon.screenY = (int32)((_centerY - (int64)point.y * _focalY / point.z) * 16);
	polygon.scaleX = (int32)(((((int64)polygon.width * _focal / point.z) << 16) / polygon.textureWidth) * 16);
	polygon.scaleY = (int32)(((((int64)polygon.height * _focalY / point.z) << 16) / polygon.textureHeight) * 16);
	polygon.depth = point.z;
	polygon.visible = true;
}

// --- Clipping to the window ---

/** 0x5a368 */
void VRRenderer::clip() {
	for (uint i = 0; i < _visible.size(); i++) {
		const Object &object = _objects[_visible[i].object];
		for (uint j = object.firstPolygon; j < object.firstPolygon + object.polygonCount; j++) {
			clipPolygon(_polygons[j]);
		}
	}
}

void VRRenderer::clipPolygon(Polygon &polygon) {
	if (!polygon.visible)
		return;
	if (polygon.flags & kSprite) {
		if (_pitch)
			return;
		const int32 reach = (int32)(((uint64)(uint32)polygon.scaleX * (uint32)polygon.textureWidth) >> 15);
		polygon.visible = _left * 16 - reach <= polygon.screenX && _right * 16 + reach >= polygon.screenX;
		return;
	}
	polygon.clipped = polygon.projected;
	Common::Array<Vertex> &v = polygon.clipped;
	if ((polygon.flags & kWall) && !_pitch) {
		polygon.visible = clipWall(polygon, v);
		return;
	}
	bool anyLeft = false, anyRight = false, anyTop = false, anyBottom = false;
	bool allLeft = true, allRight = true, allTop = true, allBottom = true;
	for (uint k = 0; k < v.size(); k++) {
		const bool left = v[k].x < _left, right = !left && v[k].x >= _right;
		const bool top = v[k].y < _top, bottom = !top && v[k].y >= _bottom;
		anyLeft |= left;
		anyRight |= right;
		anyTop |= top;
		anyBottom |= bottom;
		allLeft &= left;
		allRight &= right;
		allTop &= top;
		allBottom &= bottom;
	}
	if (allLeft || allRight || allTop || allBottom) {
		polygon.visible = false;
		return;
	}
	if (anyLeft)
		clipEdge(polygon, v, false, _left, true);
	if (anyRight)
		clipEdge(polygon, v, false, _right, false);
	if (anyTop)
		clipEdge(polygon, v, true, _top, true);
	if (anyBottom)
		clipEdge(polygon, v, true, _bottom, false);
	polygon.visible = !v.empty();
}

/** The fraction of an edge, corrected for the perspective. */
static int32 correctFraction(int32 t, int32 from, int32 to) {
	if (!(t & 0xfffe))
		return t;
	const int32 d = mul16(from - to, t) + to;
	return d ? (int32)((int64)from * t / d) : 0;
}

/** 0x5a712 and 0x5a8e8 to 0x5aba1 */
void VRRenderer::clipEdge(const Polygon &polygon, Common::Array<Vertex> &vertices, bool vertical, int32 limit, bool keepGreater) const {
	Common::Array<Vertex> result;
	for (uint k = 0, previous = vertices.size() - 1; k < vertices.size(); previous = k++) {
		const Vertex &a = vertices[previous], &b = vertices[k];
		const int32 pa = vertical ? a.y : a.x, pb = vertical ? b.y : b.x;
		const bool aIn = keepGreater ? pa >= limit : pa <= limit, bIn = keepGreater ? pb >= limit : pb <= limit;
		if (aIn)
			result.push_back(a);
		if (aIn == bIn)
			continue;
		int32 t = div16(pa - limit, pa - pb);
		Vertex vertex;
		if (vertical) {
			vertex.x = a.x + mul16(b.x - a.x, t);
			vertex.y = limit;
		} else {
			vertex.x = limit;
			vertex.y = a.y + mul16(b.y - a.y, t);
		}
		if (!(polygon.flags & kAffineClip))
			t = correctFraction(t, a.z, b.z);
		vertex.z = a.z + mul16(b.z - a.z, t);
		vertex.u = a.u + mul16(b.u - a.u, t);
		vertex.v = a.v + mul16(b.v - a.v, t);
		result.push_back(vertex);
	}
	vertices = result;
}

/** 0x5a41d: a wall is clipped at the left and the right only. */
bool VRRenderer::clipWall(Polygon &, Common::Array<Vertex> &v) {
	if (v.size() < 4)
		return false;
	if (v[0].x >= _right || v[1].x <= _left)
		return false;
	if ((v[0].y > _bottom && v[1].y > _bottom) || (v[2].y <= _top && v[3].y <= _top))
		return false;
	if (v[1].x <= v[0].x)
		return false;
	if (v[0].x < _left) {
		int32 t = div16(v[0].x - _left, v[0].x - v[1].x);
		v[0].x = v[3].x = _left;
		v[0].y += mul16(v[1].y - v[0].y, t);
		v[3].y += mul16(v[2].y - v[3].y, t);
		t = correctFraction(t, v[0].z, v[1].z);
		v[0].z += mul16(v[1].z - v[0].z, t);
		v[3].z = v[0].z;
		v[0].u += mul16(v[1].u - v[0].u, t);
		v[0].v += mul16(v[1].v - v[0].v, t);
		v[3].u += mul16(v[2].u - v[3].u, t);
		v[3].v += mul16(v[2].v - v[3].v, t);
	}
	if (v[1].x > _right) {
		int32 t = div16(v[0].x - _right, v[0].x - v[1].x);
		v[1].x = v[2].x = _right;
		v[1].y = v[0].y + mul16(v[1].y - v[0].y, t);
		v[2].y = v[3].y + mul16(v[2].y - v[3].y, t);
		t = correctFraction(t, v[0].z, v[1].z);
		v[1].z = v[0].z + mul16(v[1].z - v[0].z, t);
		v[2].z = v[1].z;
		v[1].u = v[0].u + mul16(v[1].u - v[0].u, t);
		v[1].v = v[0].v + mul16(v[1].v - v[0].v, t);
		v[2].u = v[3].u + mul16(v[2].u - v[3].u, t);
		v[2].v = v[3].v + mul16(v[2].v - v[3].v, t);
	}
	return true;
}

// --- Order ---

/** 0x5ac74 */
void VRRenderer::order() {
	_drawList.clear();
	for (uint i = 0; i < _visible.size(); i++) {
		const Object &object = _objects[_visible[i].object];
		if (object.root == kNothing) {
			for (uint j = object.firstPolygon; j < object.firstPolygon + object.polygonCount; j++) {
				if (_polygons[j].visible)
					_drawList.push_back(j);
			}
		} else {
			Common::Array<VisibleObject> sprites;
			orderTree(object.root, sprites);
		}
	}
}

/** 0x5acfe */
void VRRenderer::orderTree(int index, Common::Array<VisibleObject> &sprites) {
	const Node &node = _nodes[index];
	if (node.distance == kSpriteList) {
		sprites.resize(0);
		for (int next = index; next != kNothing; next = _nodes[next].front) {
			if (!_polygons[_nodes[next].polygon].visible)
				continue;
			VisibleObject entry;
			entry.object = _nodes[next].polygon;
			entry.depth = _transformed[_polygons[entry.object].indices[0]].z;
			uint pos = sprites.size();
			while (pos > 0 && sprites[pos - 1].depth < entry.depth)
				pos--;
			sprites.insert_at(pos, entry);
		}
		for (uint i = 0; i < sprites.size(); i++)
			_drawList.push_back(sprites[i].object);
		return;
	}
	int32 distance = node.distance;
	for (uint k = 0; k < 3; k++)
		distance = add(distance, mul16(_eye[k], node.normal[k]));
	const int first = distance < 0 ? node.front : node.back, second = distance < 0 ? node.back : node.front;
	if (first != kNothing)
		orderTree(first, sprites);
	if (_polygons[node.polygon].visible)
		_drawList.push_back(node.polygon);
	if (second != kNothing)
		orderTree(second, sprites);
}

/** 0x4a75c: a part of a sprite as a polygon with four corners. */
VRRenderer::Polygon VRRenderer::spritePart(const Polygon &sprite, uint index) {
	const SpritePart &part = sprite.parts[index];
	Polygon polygon;
	polygon.object = sprite.object;
	polygon.flags = sprite.flags & ~(uint32)kSprite;
	polygon.id = sprite.id;
	polygon.type = sprite.flags & kTranslucentSprite ? 11 : 0;
	polygon.texture = sprite.texture;
	const int32 scaleX = div16(sprite.width, sprite.textureWidth), scaleY = div16(sprite.height, sprite.textureHeight);
	const Point3 &anchor = _vertices[sprite.indices[0]];
	const int32 dx = anchor.x - _cameraX, dy = anchor.z - _cameraY;
	const int32 forward = mul16(dy, _cos) + mul16(dx, _sin);
	const int32 left = mul16(part.x, scaleX) + mul16(dx, _cos) - mul16(dy, _sin);
	const int32 top = anchor.y - _cameraHeight - mul16(part.y, scaleY);
	const int32 right = mul16(part.u1 - part.u0, scaleX) + left, bottom = top - mul16(part.v1 - part.v0, scaleY);
	const int32 corners[4][4] = {
		{ left, top, part.u0, part.v0 }, { right, top, part.u1, part.v0 },
		{ right, bottom, part.u1, part.v1 }, { left, bottom, part.u0, part.v1 }
	};
	for (uint i = 0; i < 4; i++) {
		Point3 point;
		point.x = corners[i][0];
		point.y = corners[i][1];
		point.z = forward;
		if (_pitch) {
			point.y = mul16(corners[i][1], _pitchCos) + mul16(forward, _pitchSin);
			point.z = mul16(forward, _pitchCos) - mul16(corners[i][1], _pitchSin) + kEyeDistance;
		}
		polygon.uv.push_back(corners[i][2]);
		polygon.uv.push_back(corners[i][3]);
		// The places after the vertices of the room are for this.
		polygon.indices.push_back(_vertices.size() + i);
		_transformed[_vertices.size() + i] = point;
	}
	projectPolygon(polygon);
	if (polygon.visible)
		clipPolygon(polygon);
	return polygon;
}

/** 0x3e71f: the point is on the same side of all edges. */
static bool isInPolygon(const Common::Array<VRRenderer::Vertex> &vertices, int32 px, int32 py) {
	bool side = false;
	for (uint k = 0, previous = vertices.size() - 1; k < vertices.size(); previous = k++) {
		const int32 x0 = vertices[previous].x - px, y0 = vertices[previous].y - py;
		const int32 x1 = vertices[k].x - px, y1 = vertices[k].y - py;
		const bool sign = mul16(x1, y0) - mul16(x0, y1) < 0;
		if (k && sign != side)
			return false;
		side = sign;
	}
	return true;
}

/** The end of 0x3e66a: the object, or the name of its own that the polygon has. */
uint32 VRRenderer::pickValue(const Polygon &polygon) const {
	if (!(polygon.flags & 0x200))
		return polygon.object;
	return polygon.id & 0x8000000 ? polygon.id >> 16 : polygon.id;
}

/** 0x3e66a */
uint32 VRRenderer::pick(int x, int y) {
	const int32 px = x * kUnit, py = y * kUnit;
	for (int i = (int)_drawList.size() - 1; i >= 0; i--) {
		const Polygon &polygon = _polygons[_drawList[i]];
		bool hit = false;
		if (polygon.flags & kSprite) {
			for (uint k = 0; k < polygon.parts.size() && !hit; k++) {
				const Polygon part = spritePart(polygon, k);
				if (part.visible)
					hit = isInPolygon(part.clipped, px, py);
				else if (!k)
					break;
			}
		} else {
			hit = isInPolygon(polygon.clipped, px, py);
		}
		if (!hit)
			continue;
		return pickValue(polygon);
	}
	return kNothing;
}

// --- Drawing ---

void VRRenderer::draw(Polygon &polygon) {
	if (!(polygon.flags & 3))
		return;
	if (_pitch && (polygon.flags & kSprite)) { // 0x530f8
		for (uint i = 0; i < polygon.parts.size(); i++) {
			Polygon part = spritePart(polygon, i);
			if (part.visible)
				draw(part);
		}
		return;
	}
	switch (polygon.type) {
	case 0:
		drawAffine(polygon);
		break;
	case 1:
	case 2:
		drawSprite(polygon);
		break;
	case 3:
		if (_pitch)
			drawPerspective(polygon, false);
		else
			drawWall(polygon, false);
		break;
	case 4:
		if (_pitch)
			drawPerspective(polygon, true);
		else
			drawWall(polygon, true);
		break;
	case 5:
	case 6:
	case 9:
	case 10:
	case 13:
	case 14:
		drawFloor(polygon);
		break;
	case 7:
	case 16:
		drawPerspective(polygon, false);
		break;
	case 8:
	case 17:
		drawPerspective(polygon, true);
		break;
	case 11:
		drawTranslucent(polygon);
		break;
	case 12:
		break;
	case 15:
		drawFlat(polygon);
		break;
	default:
		error("TexMurphy: polygon type %u in a 3D room", polygon.type);
	}
}

/**
 * An edge of a polygon from the highest vertex to the lowest: x always changes
 * by the same value in each row, the texture coordinates do so (0x55e07) or
 * follow the perspective (0x567b4, 0x5456e).
 */
class VRRenderer::Edge {
public:
	Edge(const Common::Array<Vertex> &vertices, uint top, uint bottom, int direction, bool perspective) :
		x(0), u(0), v(0), z(0), y(0), _vertices(vertices), _current(top), _bottom(bottom), _direction(direction), _perspective(perspective), _rows(0) {}

	int32 x, u, v, z;
	int y;

	/** Go to the first row. */
	bool start() { return nextEdge(); }

	/** Go to the next row. Returns false below the lowest vertex. */
	bool step() {
		if (!--_rows)
			return nextEdge();
		y++;
		x = add(x, add(_stepX, _correctionX));
		_correctionX = 0;
		if (!_perspective) {
			u = add(u, add(_stepU, _correctionU));
			v = add(v, add(_stepV, _correctionV));
			_correctionU = _correctionV = 0;
			return true;
		}
		_a = add(_a, _stepA);
		_b = add(_b, _stepB);
		const int32 t = div16(_a, _b);
		u = add(_firstU, mul16(_stepU, t));
		v = add(_firstV, mul16(_stepV, t));
		z = add(_firstZ, mul16(_stepZ, t));
		return true;
	}

private:
	bool nextEdge() {
		for (;;) {
			if (_current == _bottom)
				return false;
			const Vertex &a = _vertices[_current];
			_current = (_current + _vertices.size() + _direction) % _vertices.size();
			const Vertex &b = _vertices[_current];
			_rows = (b.y >> 12) - (a.y >> 12);
			if (_rows <= 0)
				continue;
			y = a.y >> 12;
			x = a.x;
			const int32 height = b.y - a.y, safeHeight = MAX<int32>(height, kUnit);
			const int32 fraction = a.y & 0xfff;
			_stepX = div12(b.x - a.x, safeHeight);
			_correctionX = -mul12(_stepX, fraction);
			u = _firstU = a.u;
			v = _firstV = a.v;
			z = _firstZ = a.z;
			if (!_perspective) {
				_stepU = div12(b.u - a.u, safeHeight);
				_correctionU = -mul12(_stepU, fraction);
				_stepV = div12(b.v - a.v, safeHeight);
				_correctionV = -mul12(_stepV, fraction);
				return true;
			}
			_stepU = b.u - a.u;
			_stepV = b.v - a.v;
			_stepZ = b.z - a.z;
			const int32 difference = a.z - b.z;
			int32 e = div12(y * kUnit - a.y, height);
			_a = mul12(e, a.z);
			_b = add(mul12(e, difference), b.z);
			e = div12((y + _rows) * kUnit - a.y, height);
			_stepA = add(mul12(e, a.z), -_a) / _rows;
			_stepB = add(add(mul12(e, difference), b.z), -_b) / _rows;
			return true;
		}
	}

	const Common::Array<Vertex> &_vertices;
	uint _current, _bottom;
	int _direction;
	bool _perspective;
	int _rows;
	int32 _stepX, _correctionX, _stepU, _stepV, _stepZ, _correctionU, _correctionV;
	int32 _firstU, _firstV, _firstZ, _a, _b, _stepA, _stepB;
};

#define FIND_TOP_AND_BOTTOM \
	const Common::Array<Vertex> &vertices = polygon.clipped; \
	uint top = 0, bottom = 0; \
	for (uint k = 1; k < vertices.size(); k++) { \
		if (vertices[k].y < vertices[top].y) \
			top = k; \
		if (vertices[k].y > vertices[bottom].y) \
			bottom = k; \
	}

/** 0x54f8c */
void VRRenderer::drawAffine(const Polygon &polygon) {
	FIND_TOP_AND_BOTTOM
	const Texture &texture = _textures[polygon.texture];
	const bool transparent = polygon.flags & kTransparent;
	Edge left(vertices, top, bottom, -1, false), right(vertices, top, bottom, 1, false);
	if (!left.start() || !right.start())
		return;
	do {
		const int count = (right.x >> 12) - (left.x >> 12);
		if (count <= 0)
			continue;
		const int32 width = right.x - left.x + 0x2000;
		const int32 du = div12(right.u - left.u, width), dv = div12(right.v - left.v, width);
		const uint32 stepV = ABS(dv);
		int32 stride = texture.width << 12, step = rowOffset(texture, stepV >> 16) << 12;
		if (dv < 0) {
			stride = -stride;
			step = -step;
		}
		step += du >> 4;
		int32 position = (rowOffset(texture, (uint32)left.v >> 16) << 12) + ((uint32)left.u >> 4);
		const int fractionStep = (stepV >> 8) & 0xff;
		int fraction = (left.v >> 8) & 0xff;
		for (int x = left.x >> 12, end = x + count; x < end; x++) {
			plotTexel(x, left.y, texture, position, transparent);
			position = add(position, step);
			fraction += dv < 0 ? -fractionStep : fractionStep;
			if (fraction & ~0xff)
				position = add(position, stride);
			fraction &= 0xff;
		}
	} while (left.step() && right.step());
}

/** 0x55fd0 */
void VRRenderer::drawFloor(const Polygon &polygon) {
	FIND_TOP_AND_BOTTOM
	const Texture &texture = _textures[polygon.texture];
	Edge left(vertices, top, bottom, -1, true), right(vertices, top, bottom, 1, true);
	if (!left.start() || !right.start())
		return;
	do {
		const int count = (right.x >> 12) - (left.x >> 12);
		if (count <= 0)
			continue;
		const int32 width = right.x - left.x + 0x2000;
		const int32 du = div12(right.u - left.u, width), dv = div12(right.v - left.v, width);
		const uint32 stepV = ABS(dv);
		int32 stride = texture.width << 12, step = rowOffset(texture, stepV >> 16) << 16;
		if (dv < 0) {
			stride = -stride;
			step = -step;
		}
		step = add(step, du) >> 4;
		int32 position = (rowOffset(texture, (uint32)left.v >> 16) << 12) + ((uint32)left.u >> 4);
		const int fractionStep = stepV & 0xffff;
		int fraction = left.v & 0xffff;
		for (int x = left.x >> 12, end = x + count; x < end; x++) {
			plot(x, left.y, texel(texture, position));
			position = add(position, step);
			fraction += dv < 0 ? -fractionStep : fractionStep;
			if (fraction & ~0xffff)
				position = add(position, stride);
			fraction &= 0xffff;
		}
	} while (left.step() && right.step());
}

/** 0x53988 */
void VRRenderer::drawPerspective(const Polygon &polygon, bool transparent) {
	FIND_TOP_AND_BOTTOM
	const Texture &texture = _textures[polygon.texture];
	Edge left(vertices, top, bottom, -1, true), right(vertices, top, bottom, 1, true);
	if (!left.start() || !right.start())
		return;
	do {
		const int count = (right.x >> 12) - (left.x >> 12);
		if (count <= 0)
			continue;
		const int32 width = right.x - left.x, difference = left.z - right.z;
		int partial = count & 15;
		int32 e = div12((partial ? partial : 16) * kUnit - (left.x & 0xfff), width);
		int32 a = mul12(e, left.z), b = add(mul12(e, difference), right.z);
		e = div12(((left.x >> 12) + count) * kUnit - left.x, width);
		const int32 stepA = (mul12(e, left.z) / count) * 16, stepB = (mul12(e, difference) / count) * 16;
		a = add(a, -stepA);
		b = add(b, -stepB);
		// The rows of these textures run along u.
		int32 u = left.v, v = left.u;
		int x = left.x >> 12;
		for (const int end = x + count; x < end;) {
			const int32 u0 = u, v0 = v;
			a = add(a, stepA);
			b = add(b, stepB);
			const int32 t = div16(a, b);
			u = add(left.v, mul16(right.v - left.v, t));
			v = add(left.u, mul16(right.u - left.u, t));
			int32 position = (rowOffset(texture, (uint32)v0 >> 16) << 12) + ((uint32)u0 >> 4);
			int pixels = 16;
			int32 step, dv;
			if (partial) {
				step = (add(u, -u0) / partial) >> 4;
				dv = add(v, -v0) / partial;
				pixels = partial;
				partial = 0;
			} else {
				step = (add(u, -u0) >> 4) >> 4;
				dv = add(v, -v0) >> 4;
			}
			uint32 fraction = (uint32)v0 << 16;
			int32 stride = texture.width << 12;
			const uint32 stepV = dv < 0 ? 0 - (uint32)dv : dv;
			int32 row = rowOffset(texture, stepV >> 16) << 12;
			if (dv < 0) {
				stride = -stride;
				row = -row;
				fraction = 0 - fraction;
			}
			step = add(step, row);
			const uint32 fractionStep = stepV << 16;
			for (int k = 0; k < pixels; k++, x++) {
				plotTexel(x, left.y, texture, position, transparent);
				position = add(position, step);
				fraction += fractionStep;
				if (fraction < fractionStep)
					position = add(position, stride);
			}
		}
	} while (left.step() && right.step());
}

/** 0x58a0c: the texture is a table of colours that replace those on the screen. */
void VRRenderer::drawTranslucent(const Polygon &polygon) {
	FIND_TOP_AND_BOTTOM
	const Texture &texture = _textures[polygon.texture];
	Edge left(vertices, top, bottom, -1, false), right(vertices, top, bottom, 1, false);
	if (!left.start() || !right.start())
		return;
	do {
		for (int x = MAX<int32>(left.x >> 12, 0), end = MIN<int32>(right.x >> 12, _width); x < end; x++) {
			if (left.y >= 0 && left.y < _height)
				_buffer[left.y * _width + x] = texel(texture, _buffer[left.y * _width + x] << 12);
		}
	} while (left.step() && right.step());
}

/** 0x5b344 */
void VRRenderer::drawFlat(const Polygon &polygon) {
	FIND_TOP_AND_BOTTOM
	const byte color = texel(_textures[polygon.texture], 0);
	Edge left(vertices, top, bottom, -1, false), right(vertices, top, bottom, 1, false);
	if (!left.start() || !right.start())
		return;
	do {
		for (int x = left.x >> 12, end = right.x >> 12; x < end; x++)
			plot(x, left.y, color);
	} while (left.step() && right.step());
}

/** 0x53150 */
void VRRenderer::drawSprite(const Polygon &polygon) {
	const Texture &texture = _textures[polygon.texture];
	if (polygon.scaleX < 3 || polygon.scaleY < 3)
		return;
	const int32 inverseX = (int32)((1LL << 32) / polygon.scaleX), inverseY = (int32)((1LL << 32) / polygon.scaleY);
	if (polygon.parts.empty())
		return;
	const SpritePart &anchorX = polygon.parts[polygon.anchorX], &anchorY = polygon.parts[polygon.anchorY];
	const int32 originX = mul16(anchorX.x, polygon.scaleX) + polygon.screenX;
	const int32 originY = mul16(anchorY.y, polygon.scaleY) + polygon.screenY;
	for (uint i = 0; i < polygon.parts.size(); i++) {
		const SpritePart &part = polygon.parts[i];
		int32 x = mul16(part.x, polygon.scaleX) + polygon.screenX;
		int32 u = mul16(x - originX, inverseX) + anchorX.u0;
		int32 width = mul16(part.u1 - part.u0 + 0x10000, polygon.scaleX);
		int32 skip = _left * 16 - x;
		if (skip > 0) {
			width -= skip;
			if (width <= 0)
				continue;
			u += mul16(skip, inverseX);
			x = _left * 16;
		}
		skip = x + width - _right * 16;
		if (skip > 0) {
			width -= skip;
			if (width <= 0)
				continue;
		}
		const int columns = ((x + width) >> 16) - (x >> 16);
		if (columns <= 0)
			continue;
		int32 y = mul16(part.y, polygon.scaleY) + polygon.screenY;
		int32 v = mul16(y - originY, inverseY) + anchorY.v0;
		int32 height = mul16(part.v1 - part.v0 + 0x10000, polygon.scaleY);
		skip = _top * 16 - y;
		if (skip > 0) {
			height -= skip;
			if (height <= 0)
				continue;
			v += mul16(skip, inverseY);
			y = _top * 16;
		}
		skip = y + height - _bottom * 16;
		if (skip > 0) {
			height -= skip;
			if (height <= 0)
				continue;
		}
		const int rows = ((y + height) >> 16) - (y >> 16);
		const int32 correctionX = (-mul16(x & 0xffff, inverseX)) >> 4;
		int32 correctionY = -mul16(y & 0xffff, inverseY);
		const bool translucent = polygon.flags & kTranslucentSprite, transparent = part.flags & 0x10;
		for (int row = 0; row < rows; row++) {
			int32 position = (rowOffset(texture, (uint32)v >> 16) << 12) + ((uint32)u >> 4);
			v += correctionY + inverseY;
			correctionY = 0;
			for (int column = 0; column < columns; column++) {
				const int px = (x >> 16) + column, py = (y >> 16) + row;
				if (translucent) {
					if (px >= 0 && px < _width && py >= 0 && py < _height)
						plot(px, py, texel(texture, _buffer[py * _width + px] << 12));
				} else {
					plotTexel(px, py, texture, position, transparent);
				}
				position += (uint32)inverseX >> 4;
				if (!column)
					position += correctionX;
			}
		}
	}
}

/** 0x54874: columns. The rows of the texture are the columns of the wall. */
void VRRenderer::drawWall(const Polygon &polygon, bool transparent) {
	const Vertex *vertex = polygon.clipped.data();
	const Texture &texture = _textures[polygon.texture];
	const int64 height = (int64)(_transformed[polygon.indices[0]].y - _transformed[polygon.indices[2]].y) * _focalY * 16;
	const int32 limit = _bottom * 16;
	const int32 firstV = vertex[0].v, spanV = vertex[3].v - vertex[0].v;
	const int32 firstU = vertex[0].u, lastU = vertex[1].u, spanU = lastU - firstU;
	const int32 startX = vertex[0].x * 16;
	int x = startX >> 16;
	int columns = ((vertex[1].x * 16) >> 16) - x;
	if (columns <= 0)
		return;

	int32 width = vertex[1].x * 16 - startX;
	int32 topStep = 0, topCorrection = 0, bottomStep = 0, bottomCorrection = 0, stepU;
	int32 top = vertex[0].y * 16 - 0x10000, bottom = vertex[3].y * 16 + 0x10000;
	int32 u = firstU;
	enum { kLinear, kEvery4, kEveryN } mode = kLinear;
	int32 firstHeight = 0, firstRatio = 0, spanRatio = 0, blockWidth = 0, topBlock = 0, bottomBlock = 0;
	uint32 blockCounter = 0, blockStep = 0;
	// The u coordinate where the wall has the given height.
	#define U_AT(h) ((h) && spanRatio ? (int32)((int64)((int32)(height / (h)) - firstRatio) * spanU / spanRatio) + firstU : firstU)

	if (width - 0x10000 < 0) {
		stepU = div16(spanU, 0x10000);
	} else {
		stepU = div16(spanU, width);
		width = MAX<int32>(width - 0x10000, 0x10000);
		const int32 topRight = vertex[1].y * 16 - 0x10000;
		topStep = div16(topRight - top, width) - 1;
		topCorrection = -mul16(startX & 0xffff, topStep);
		const int32 bottomSpan = vertex[2].y * 16 + 0x10000 - bottom;
		bottomStep = div16(bottomSpan, width) + 1;
		if (bottomStep >= 0)
			bottom += bottomStep;
		const int32 bottomRight = bottomSpan + bottom;
		bottomCorrection = -mul16(startX & 0xffff, bottomStep);
		const int32 slope = ABS(topStep - bottomStep);
		if (slope > 0x200)
			mode = (uint32)slope * 5 >> 16 ? kEvery4 : kEveryN;
		if (mode != kLinear) {
			firstHeight = bottom - top;
			const int32 lastHeight = bottomRight - topRight;
			firstRatio = firstHeight ? (int32)(height / firstHeight) : 0;
			spanRatio = (lastHeight ? (int32)(height / lastHeight) : 0) - firstRatio;
			if (mode == kEvery4) {
				if (columns <= 8) {
					mode = kLinear;
				} else {
					int32 block = columns & 7;
					if (block < 4)
						block += 4;
					const int32 h = block * bottomStep + bottom + bottomCorrection - (block * topStep + top + topCorrection);
					stepU = (U_AT(h) - u) / block;
				}
			} else {
				blockStep = (ABS(firstHeight - lastHeight) / columns) & 0xffff;
				blockWidth = blockStep ? MIN<int32>(0x10000 / blockStep + 1, columns) : columns;
				topBlock = blockWidth * topStep;
				bottomBlock = blockWidth * bottomStep;
				const int32 h = bottomBlock + bottom + bottomCorrection - (topBlock + top + topCorrection);
				stepU = (U_AT(h) - u) / blockWidth;
			}
		}
	}

	for (bool first = true; columns > 0; columns--, x++, first = false) {
		if (!first && mode == kEvery4 && !(columns & 3)) {
			const int32 h = bottomStep * 4 + bottom - (topStep * 4 + top);
			stepU = (int32)((uint32)(U_AT(h) - u) >> 2);
		} else if (!first && mode == kEveryN) {
			blockCounter += blockStep;
			if (blockCounter & ~0xffff) {
				blockCounter = 0;
				const int32 h = bottom + bottomBlock - (top + topBlock);
				stepU = (U_AT(h) - u) / blockWidth;
			}
		}
		const int32 row = rowOffset(texture, MIN(u, lastU) >> 16);
		u = add(u, stepU);
		const int32 skipped = top < 0 ? -top : 0;
		int y = top < 0 ? 0 : top >> 16;
		if (bottom >= 0) {
			const int32 columnHeight = bottom - top;
			const int count = (MIN(bottom, limit) >> 16) - y;
			if (count > 0) {
				const int32 dv = div16(spanV, columnHeight + 0x20000);
				int32 position = row << 12;
				if (skipped)
					position += (int32)(((int64)skipped * dv) >> 20);
				position += (uint32)firstV >> 4;
				const int32 step = (uint32)dv >> 4;
				for (int k = 0; k < count; k++, y++) {
					plotTexel(x, y, texture, position, transparent);
					position += step;
				}
			}
		}
		top = add(top, add(topStep, topCorrection));
		bottom = add(bottom, add(bottomStep, bottomCorrection));
		topCorrection = bottomCorrection = 0;
	}
	#undef U_AT
}

} // End of namespace TexMurphy
