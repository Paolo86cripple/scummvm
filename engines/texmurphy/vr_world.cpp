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
#include "common/intrinsics.h"
#include "common/serializer.h"
#include "common/textconsole.h"
#include "common/util.h"

#include "texmurphy/room.h"
#include "texmurphy/vr_world.h"

namespace TexMurphy {

enum {
	kRadius = 0xaaaa,          ///< The player is this far from a wall at least.
	kRadiusSquared = 0x71c6,
	kBackOff = 0x100,
	kSmallMovement = 0x155,
	kFullCircle = 3600 << 16,
	kMouseScale = 0x2000,      ///< [0x9f261]
	kHeightStep = 0x6000,      ///< [0x9f4bd]
	kPitchStep = 0x20,
	kMaxPitch = 900,
	kFrameTicks = 4,           ///< What the original takes for a frame without a time.
	kRamp = 0x3333,
	kNormalEyes = 0x60000,
	kEnd = -1,
	kAutoStart = 1,
	kOnce = 4,
	kStairs = 8,
	kItemHeader = 12,
	kWallHeader = 0x70,
	kWallDisabled = 1 << 31,
	kNoEdge = -1
};

// 0x9f269 and 0x9f2b1
static const int32 kMoveSpeeds[16] = {
	0, 0x1000, 0x2000, 0x3000, 0x4000, 0x6000, 0x8000, 0xa000,
	0xc000, 0xe000, 0x10000, 0x14000, 0x18000, 0x1c000, 0x20000, 0x28000
};
static const int32 kTurnSpeeds[16] = {
	0, 0x8000, 0x10000, 0x20000, 0x30000, 0x40000, 0x60000, 0x80000,
	0xa0000, 0xc0000, 0xe0000, 0x100000, 0x180000, 0x200000, 0x280000, 0x300000
};

static int32 mul16(int32 a, int32 b) {
	return (int32)(((int64)a * b) >> 16);
}

static int32 div16(int32 a, int32 b) {
	return b ? (int32)((int64)a * 65536 / b) : 0;
}

/** 0x5a328 */
static uint32 rootOfInteger(uint32 value) {
	if (!value)
		return 0;
	uint64 guess = (uint64)value << ((32 - Common::intLog2(value)) >> 1);
	uint32 root = (uint32)guess, odd;
	while (true) {
		const uint64 sum = (uint64)root + (uint32)(((uint64)value << 32) / root);
		const uint32 quotient = (uint32)(((uint64)value << 32) / root);
		root = (uint32)(sum >> 1);
		odd = sum & 1;
		if ((uint32)ABS((int64)quotient - (int64)root) <= 1)
			return root + odd;
	}
}

/** 0x5a2d6 */
static int32 rootOfFixed(int32 value) {
	if (!value)
		return 0;
	const uint32 v = ABS((int64)value);
	const int shift = Common::intLog2(v) - 16;
	uint32 root;
	if (shift < 0)
		root = v << (-shift >> 1);
	else
		root = v >> ((shift >> 1) + (shift & 1));
	while (true) {
		const uint32 quotient = (uint32)(((uint64)v << 16) / root);
		const uint32 sum = root + quotient;
		root = sum >> 1;
		if (ABS((int64)quotient - (int64)root) <= 1)
			return root + (sum & 1);
	}
}

VRWorld::VRWorld(VRRenderer &renderer) : _renderer(renderer), _x(0), _y(0), _height(0), _angle(0), _glanceAngle(0),
		_pitch(0), _keptPitch(0), _pitchReturn(0), _glancing(false), _minHeight(0x18000), _maxHeight(0x900000),
		_normalHeight(0x48000), _mouseX(0), _mouseY(0), _turn(0), _forward(0), _strafing(false), _tilting(false), _level(0), _oldX(0), _oldY(0),
		_directionX(0), _directionY(0), _contactX(0), _contactY(0), _slideX(0), _slideY(0), _onStairs(false),
		_stairsAlongX(false), _stairsLeft(0), _stairsRight(0), _stairsTop(0), _stairsBottom(0), _stepSize(0),
		_stepLength(0), _nextActor(0) {
	memset(_stairs, 0, sizeof(_stairs));
}

// --- Loading ---

uint32 VRWorld::value(uint32 offset) const {
	if (offset > _data.size() || _data.size() - offset < 4)
		error("TexMurphy: the animations of a 3D room end at %u, offset %u needed", _data.size(), offset);
	return READ_LE_UINT32(&_data[offset]);
}

bool VRWorld::loadAnimations(const Common::Array<byte> &data) {
	_data = data;
	if (_data.size() < 4)
		return _data.empty();
	const uint32 count = value(0);
	for (uint i = 0; i < count; i++) {
		if (value(value(8 + i * 8) + 8) & kAutoStart)
			startAnimation(i);
	}
	return true;
}

bool VRWorld::loadWalls(const Common::Array<byte> &data) {
	if (data.size() < 4)
		return data.empty();
	const uint32 count = READ_LE_UINT32(&data[0]);
	if (!count || count > data.size() / 12)
		return false;
	uint32 vertices = 4 + count * 12 + kWallHeader;
	const uint32 headers = 4 + count * 12;
	_levels.resize(count);
	uint32 vertexTotal = 0;
	for (uint i = 0; i < count; i++)
		vertexTotal += READ_LE_UINT32(&data[4 + (count + i) * 4]);
	// All vertices are in front of all polygons; the header says how many there are.
	uint32 walls = headers + kWallHeader + READ_LE_UINT16(&data[headers + 8]) * 12;
	for (uint i = 0; i < count; i++) {
		Level &level = _levels[i];
		level.height = (int32)READ_LE_UINT32(&data[4 + i * 4]);
		const uint32 vertexCount = READ_LE_UINT32(&data[4 + (count + i) * 4]);
		const uint32 wallCount = READ_LE_UINT32(&data[4 + (count * 2 + i) * 4]);
		if (vertexCount > data.size() / 12 || vertices + vertexCount * 12 > data.size())
			return false;
		for (uint k = 0; k < vertexCount; k++, vertices += 12) {
			WallVertex vertex;
			vertex.x = (int32)READ_LE_UINT32(&data[vertices]);
			vertex.y = (int32)READ_LE_UINT32(&data[vertices + 8]);
			vertex.side = vertex.forward = 0;
			level.vertices.push_back(vertex);
		}
		for (uint k = 0; k < wallCount; k++) {
			if (walls + 0x15 > data.size())
				return false;
			Wall wall;
			const uint32 size = READ_LE_UINT32(&data[walls + 4]);
			const uint corners = READ_LE_UINT16(&data[walls + 8]);
			wall.disabled = data[walls + 0xd] & 0x80;
			wall.id = READ_LE_UINT32(&data[walls + 0xe]);
			if (walls + 0x15 + corners * 2 > data.size() || !size)
				return false;
			for (uint n = 0; n < corners; n++) {
				wall.vertices.push_back(READ_LE_UINT16(&data[walls + 0x15 + n * 2]));
				if (wall.vertices.back() >= vertexCount)
					return false;
			}
			level.walls.push_back(wall);
			walls += size;
		}
	}
	return true;
}

// --- The player ---

void VRWorld::enter(const RoomPosition &position) {
	setPosition(position);
	const int32 floor = position.pitch << 12;
	const int32 unit = div16(_height - floor, kNormalEyes);
	_maxHeight = unit * 8 + floor;
	_minHeight = (unit >> 1) + unit + floor;
	_normalHeight = _height - _minHeight;

	// 0x49803: the level under the eyes.
	_level = 0;
	while (_level < _levels.size() && _height <= _levels[_level].height)
		_level++;
	_level = _level ? _level - 1 : 0;
	buildEdges();
}

void VRWorld::setPosition(const RoomPosition &position) {
	_x = position.x << 12;
	_y = position.y << 12;
	_height = position.height << 12;
	_angle = position.angle << 16;
	stop();
	updateCamera();
}

void VRWorld::synchronize(Common::Serializer &s) {
	s.syncAsSint32LE(_x);
	s.syncAsSint32LE(_y);
	s.syncAsSint32LE(_height);
	s.syncAsSint32LE(_angle);
	s.syncAsSint32LE(_pitch);
	s.syncAsSint32LE(_keptPitch);
	s.syncAsSint32LE(_minHeight);
	s.syncAsSint32LE(_maxHeight);
	s.syncAsSint32LE(_normalHeight);
	s.syncAsUint32LE(_level);
	if (s.isLoading()) {
		if (_level >= _levels.size())
			_level = 0;
		buildEdges();
		stop();
		updateCamera();
	}
}

void VRWorld::setView(int32 x, int32 y, int32 height, int32 angle, int32 pitch) {
	_x = x;
	_y = y;
	_height = height;
	_angle = angle;
	_pitch = _keptPitch = pitch;
	stop();
}

RoomPosition VRWorld::position() const {
	RoomPosition position;
	position.x = _x >> 12;
	position.y = _y >> 12;
	position.height = _height >> 12;
	position.pitch = _pitch;
	position.angle = _angle >> 16;
	return position;
}

Common::String VRWorld::describeWalls() const {
	if (_levels.empty())
		return "walls none";
	const Level &level = _levels[_level];
	Common::String text = Common::String::format("walls level %u", _level);
	for (uint i = 0; i < level.walls.size(); i++) {
		const Wall &wall = level.walls[i];
		if (wall.disabled || wall.vertices.empty())
			continue;
		text += Common::String::format(" w%x:", wall.id);
		for (uint k = 0; k < wall.vertices.size(); k++) {
			const WallVertex &v = level.vertices[wall.vertices[k]];
			text += Common::String::format("%s%d,%d", k ? ";" : "", v.x >> 12, v.y >> 12);
		}
	}
	return text;
}

void VRWorld::stop() {
	_mouseX = _mouseY = 0;
	_turn = _forward = 0;
}

bool VRWorld::isMoving() const {
	return ABS(_turn) >= (_strafing ? 0x2000 : 0x28000) || ABS(_forward) >= 0x1200 || _pitchReturn || _tilting;
}

void VRWorld::updateCamera() {
	_renderer.setCamera(_x, _y, _height, (_angle + _glanceAngle) >> 16, _pitch);
}

void VRWorld::look() {
	_keptPitch = _pitch;
	_angle += _glanceAngle;
	_glanceAngle = 0;
	_pitchReturn = 0;
	_glancing = true;
	stop();
	_angle = (_angle % kFullCircle + kFullCircle) % kFullCircle;
	updateCamera();
}

/** A part of the step of one frame of the original. */
static int32 partOfStep(int32 step, uint ticks) {
	return step * (int32)ticks / kFrameTicks;
}

void VRWorld::glance(const Input &input, int32 step) {
	_tilting = input.lookUp || input.lookDown;
	if (input.lookStraight)
		_pitchReturn = _pitch < 0 ? step : -step;
	if (input.lookUp) {
		_pitchReturn = 0;
		_pitch = MIN<int32>(_pitch + step, kMaxPitch);
		_keptPitch = _pitch;
	}
	if (input.lookDown) {
		_pitchReturn = 0;
		_pitch = MAX<int32>(_pitch - step, -kMaxPitch);
		_keptPitch = _pitch;
	}
	if (_pitchReturn) {
		_pitch += _pitchReturn;
		if ((_pitchReturn ^ _pitch) >= 0)
			_pitch = _pitchReturn = 0;
		_keptPitch = _pitch;
	}
	_glanceAngle = 0;
	if (_glancing) {
		if (!input.glance && !input.glancePitch)
			_glancing = false;
		return;
	}
	_glanceAngle = input.glance << 16;
	if (input.glancePitch) {
		_pitch = input.glancePitch;
		_pitchReturn = 0;
	} else {
		_pitch = _keptPitch;
	}
}

void VRWorld::walk(const Input &input, uint ticks) {
	_strafing = input.left;
	// 0x4674f: the place of the mouse from where it was at first gives the speed.
	if (input.right) {
		stop();
	} else {
		_mouseY = CLIP(_mouseY + input.dy, -0xff, 0xff);
		_mouseX = CLIP(_mouseX + input.dx, -0xff, 0xff);
		_forward = mul16(kMoveSpeeds[ABS(_mouseY) >> 4], kMouseScale);
		if (_mouseY < 0)
			_forward = -_forward;
		if (input.left)
			_turn = mul16(kMoveSpeeds[ABS(_mouseX) >> 4], kMouseScale);
		else
			_turn = kTurnSpeeds[ABS(_mouseX) >> 4];
		if (_mouseX < 0)
			_turn = -_turn;
	}

	// 0x4835b
	if (input.lower)
		_height = MAX(_height - partOfStep(kHeightStep, ticks), _minHeight);
	if (input.raise && !input.lookUp && !input.lookDown)
		_height = MIN(_height + partOfStep(kHeightStep, ticks), _maxHeight);
	if (input.resetHeight)
		_height = _minHeight + _normalHeight;

	// 0x484c5
	const int32 oldX = _x, oldY = _y;
	glance(input, partOfStep(kPitchStep, ticks));
	const int32 turn = (_turn >> 2) * (int32)ticks;
	if (input.left) {
		_x += mul16(turn, VRRenderer::cosine(_angle >> 16));
		_y -= mul16(turn, VRRenderer::sine(_angle >> 16));
	} else {
		_angle += turn;
		while (_angle >= kFullCircle)
			_angle -= kFullCircle;
		while (_angle < 0)
			_angle += kFullCircle;
	}
	int32 forward = _forward;
	if (!input.run)
		forward >>= 2 - input.speed;
	forward = -(forward * (int32)ticks);
	_x += mul16(forward, VRRenderer::sine(_angle >> 16));
	_y += mul16(forward, VRRenderer::cosine(_angle >> 16));
	if (!_levels.empty() && !input.walkThrough)
		collide(oldX, oldY);
	updateDoors();
	updateCamera();
}

// --- Walls ---

/** 0x5b9d9 */
void VRWorld::buildEdges() {
	_edges.clear();
	if (_levels.empty())
		return;
	const Level &level = _levels[_level];
	for (uint i = 0; i < level.walls.size(); i++) {
		const Wall &wall = level.walls[i];
		if (wall.disabled || wall.vertices.empty())
			continue;
		uint previous = wall.vertices.back();
		for (uint k = 0; k < wall.vertices.size(); k++) {
			Edge edge;
			edge.first = previous;
			edge.second = wall.vertices[k];
			const int32 dx = level.vertices[edge.first].x - level.vertices[edge.second].x;
			const int32 dy = level.vertices[edge.first].y - level.vertices[edge.second].y;
			edge.length = rootOfFixed(mul16(dx, dx) + mul16(dy, dy));
			_edges.push_back(edge);
			previous = edge.second;
		}
	}
}

/** 0x5c594 */
void VRWorld::ignoreSmallMovement() {
	if (ABS(_oldX - _x) < kSmallMovement)
		_x = _oldX;
	if (ABS(_oldY - _y) < kSmallMovement)
		_y = _oldY;
}

/** 0x49a6e: returns the length of the movement; without one the direction stays. */
int32 VRWorld::setDirection() {
	const int32 dx = _x - _oldX, dy = _y - _oldY;
	const uint64 square = (uint64)((int64)dx * dx) + (uint64)((int64)dy * dy);
	if (!square)
		return 0;
	int32 length;
	if (square >> 31)
		length = rootOfFixed((int32)(square >> 16));
	else
		length = rootOfInteger((uint32)square) >> 16;
	if (!length)
		return 0;
	_directionX = div16(dx, length);
	_directionY = div16(dy, length);
	return length;
}

/** 0x49876 */
void VRWorld::transformWalls(int32 oldX, int32 oldY) {
	Common::Array<WallVertex> &vertices = _levels[_level].vertices;
	for (uint i = 0; i < vertices.size(); i++) {
		const int32 dx = vertices[i].x - oldX, dy = vertices[i].y - oldY;
		vertices[i].side = mul16(dx, _directionY) - mul16(dy, _directionX);
		vertices[i].forward = mul16(dx, _directionX) + mul16(dy, _directionY);
	}
}

/** 0x49908 */
void VRWorld::collide(int32 oldX, int32 oldY) {
	_oldX = oldX;
	_oldY = oldY;
	ignoreSmallMovement();
	int32 length = setDirection();
	transformWalls(_oldX, _oldY);
	if (findCollision(length)) {
		_x = _slideX;
		_y = _slideY;
		_oldX = _contactX;
		_oldY = _contactY;
		ignoreSmallMovement();
		length = setDirection();
		transformWalls(_oldX, _oldY);
		findCollision(length);
	}
	_x = _contactX;
	_y = _contactY;
	climb();
}

/** 0x5bb47: the next edge in the way; the end at the left is the first one then. */
int VRWorld::nextEdge(int index, int32 distance) {
	const Common::Array<WallVertex> &vertices = _levels[_level].vertices;
	distance += kRadius;
	for (index++; index < (int)_edges.size(); index++) {
		Edge &edge = _edges[index];
		const WallVertex a = vertices[edge.first], b = vertices[edge.second];
		if (a.side < -kRadius && b.side < -kRadius)
			continue;
		if (a.side > kRadius && b.side > kRadius)
			continue;
		if (a.forward < 0 && b.forward < 0)
			continue;
		if (a.forward > distance && b.forward > distance)
			continue;
		int32 cross;
		if (b.side < a.side) {
			SWAP(edge.first, edge.second);
			cross = mul16(a.side, b.forward) - mul16(b.side, a.forward);
		} else {
			cross = mul16(b.side, a.forward) - mul16(a.side, b.forward);
		}
		if (cross >= 0)
			return index;
	}
	return kNoEdge;
}

/** 0x5c0f1 */
bool VRWorld::findCollision(int32 length) {
	const Common::Array<WallVertex> &vertices = _levels[_level].vertices;
	_slideX = _contactX = _x;
	_slideY = _contactY = _y;
	int index = nextEdge(kNoEdge, length);
	if (index == kNoEdge)
		return false;
	int32 bestContactX = _x, bestContactY = _y, bestSlideX = _x, bestSlideY = _y;
	int32 best = length;
	// As in the original, this is not reset for the next edge.
	bool narrow = false;
	for (; index != kNoEdge; index = nextEdge(index, best)) {
		const Edge &edge = _edges[index];
		const WallVertex a = vertices[edge.first], b = vertices[edge.second];
		bool aNear = a.side > -kRadius && a.side < kRadius && a.forward >= 0 && length + kRadius >= a.forward;
		bool bNear = b.side > -kRadius && b.side < kRadius && b.forward >= 0 && length + kRadius >= b.forward;
		if (aNear && bNear) {
			if (b.side - a.side < kBackOff)
				narrow = true;
			if (a.forward < b.forward)
				bNear = false;
			else
				aNear = false;
		}
		int32 distance;
		if (narrow) {
			distance = hitCorner(length, a.forward < b.forward ? edge.first : edge.second);
		} else if (aNear || bNear) {
			const WallVertex &corner = aNear ? a : b, &other = aNear ? b : a;
			const uint vertex = aNear ? edge.first : edge.second;
			if ((a.side < 0) != (b.side < 0)) {
				const int32 d = mul16(-corner.side, other.side - corner.side) + mul16(-corner.forward, other.forward - corner.forward);
				distance = d > 0 ? hitEdge(length, edge) : hitCorner(length, vertex);
			} else {
				distance = hitCorner(length, vertex);
				const int32 d = mul16(-corner.side, other.side - corner.side) + mul16(distance - corner.forward, other.forward - corner.forward);
				if (d > 0)
					distance = hitEdge(length, edge);
			}
		} else {
			distance = hitEdge(length, edge);
		}
		if (distance < best) {
			best = distance;
			bestContactX = _contactX;
			bestContactY = _contactY;
			bestSlideX = _slideX;
			bestSlideY = _slideY;
		}
	}
	_contactX = bestContactX;
	_contactY = bestContactY;
	_slideX = bestSlideX;
	_slideY = bestSlideY;
	return best != length;
}

/** 0x5bd94 */
int32 VRWorld::hitCorner(int32 length, uint index) {
	const WallVertex &corner = _levels[_level].vertices[index];
	const int32 b = -corner.forward * 2;
	const int32 c = mul16(corner.side, corner.side) + mul16(corner.forward, corner.forward) - kRadiusSquared;
	const int32 root = rootOfFixed(mul16(b, b) - c * 4);
	int32 distance = (-b - root) >> 1;
	if (distance >= length)
		return length;
	if (distance < kBackOff) {
		distance = 0;
		_contactX = _oldX;
		_contactY = _oldY;
	} else {
		distance -= kBackOff;
		_contactX = mul16(distance, _directionX) + _oldX;
		_contactY = mul16(distance, _directionY) + _oldY;
	}
	const int32 amount = div16(mul16(-corner.side, length - distance), kRadius);
	_slideX = _contactX + mul16(div16(corner.y - _contactY, kRadius), amount);
	_slideY = _contactY + mul16(div16(_contactX - corner.x, kRadius), amount);
	return distance;
}

/** 0x5bf3c */
int32 VRWorld::hitEdge(int32 length, const Edge &edge) {
	const Common::Array<WallVertex> &vertices = _levels[_level].vertices;
	const WallVertex &a = vertices[edge.first], &b = vertices[edge.second];
	const int32 width = b.side - a.side;
	if (width < kBackOff)
		return length;
	const int32 cross = mul16(b.side, a.forward - length) - mul16(a.side, b.forward - length);
	const int32 gap = div16(cross, edge.length);
	if (gap >= kRadius)
		return length;
	const int32 missing = kRadius + kBackOff - gap;
	const int32 distance = length - div16(mul16(missing, edge.length), width);
	_contactX = mul16(distance, _directionX) + _oldX;
	_contactY = mul16(distance, _directionY) + _oldY;
	_slideX = mul16(missing, div16(b.y - a.y, edge.length)) + _x;
	_slideY = _y - mul16(missing, div16(b.x - a.x, edge.length));
	return distance;
}

/** 0x5c5eb: the player is in the polygon. */
bool VRWorld::isInside(const Wall &wall) const {
	const Common::Array<WallVertex> &vertices = _levels[_level].vertices;
	int count = 0;
	uint previous = wall.vertices.back();
	for (uint i = 0; i < wall.vertices.size(); i++) {
		const WallVertex &a = vertices[previous], &b = vertices[wall.vertices[i]];
		if ((a.side ^ b.side) < 0) {
			const int32 dx = b.side - a.side, dy = b.forward - a.forward;
			const int32 edge = rootOfFixed(mul16(dx, dx) + mul16(dy, dy));
			const int32 side = div16(mul16(b.side, a.forward) - mul16(a.side, b.forward), edge);
			if (side < 0)
				count++;
			else if (side > 0)
				count--;
		}
		previous = wall.vertices[i];
	}
	return count != 0;
}

/** 0x49ca1 */
void VRWorld::updateDoors() {
	bool changed = false;
	for (uint i = 0; i < _doors.size();) {
		if (isInside(*_doors[i])) {
			i++;
			continue;
		}
		_doors[i]->disabled = false;
		_doors.remove_at(i);
		changed = true;
	}
	if (changed)
		buildEdges();
}

/** 0x4b313 */
void VRWorld::enableWall(uint32 id, bool enabled) {
	if (_levels.empty())
		return;
	Level &level = _levels[0];
	for (uint i = 0; i < level.walls.size(); i++) {
		Wall &wall = level.walls[i];
		if (wall.id != id)
			continue;
		if (enabled && !wall.vertices.empty() && isInside(wall)) {
			// It is closed when the player is out of it (0x49c7a).
			_doors.push_back(&wall);
			continue;
		}
		if (!enabled) {
			for (uint k = 0; k < _doors.size(); k++) {
				if (_doors[k] == &wall) {
					_doors.remove_at(k);
					break;
				}
			}
		}
		wall.disabled = !enabled;
	}
	buildEdges();
}

// --- Stairs (0x48bf4) ---

void VRWorld::climb() {
	if (_onStairs) {
		_onStairs = onStairs();
		setFloor(_onStairs ? stepHeight() : exitHeight());
		if (_onStairs)
			return;
	}
	if (_data.size() < 4)
		return;
	const uint32 count = value(0);
	for (uint i = 0; i < count; i++) {
		const uint32 item = value(8 + i * 8);
		if ((value(item + 8) & kStairs) && enterStairs(item + kItemHeader)) {
			_onStairs = true;
			setFloor(stepHeight());
			return;
		}
	}
}

/** The floor the player stands on gives the limits for the height of the eyes. */
void VRWorld::setFloor(int32 bottom) {
	const int32 change = bottom - _minHeight;
	_minHeight += change;
	_maxHeight += change;
	_height += change;
}

/** 0x5b8da and 0x5b56b */
bool VRWorld::enterStairs(uint32 offset) {
	enum {
		kBoxWidth = 8, kStepCount = 9
	};
	int32 box[10];
	for (uint i = 0; i < ARRAYSIZE(box); i++)
		box[i] = (int32)value(offset + i * 4);
	const int32 half = box[kBoxWidth];
	_stairsAlongX = box[5] == box[2];
	int32 length;
	if (_stairsAlongX) {
		_stairsLeft = MIN(box[3], box[0]);
		_stairsRight = MAX(box[3], box[0]);
		_stairsTop = box[5] - half;
		_stairsBottom = box[5] + half;
		length = _stairsRight - _stairsLeft;
	} else {
		_stairsTop = MIN(box[5], box[2]);
		_stairsBottom = MAX(box[5], box[2]);
		_stairsLeft = box[3] - half;
		_stairsRight = box[3] + half;
		length = _stairsBottom - _stairsTop;
	}
	if (!onStairs())
		return false;
	memcpy(_stairs, box, sizeof(_stairs));
	_stepSize = div16(ABS(box[4] - box[1]), box[kStepCount] << 16);
	_stepLength = div16(length, box[kStepCount] << 16);
	return true;
}

bool VRWorld::onStairs() const {
	return _x >= _stairsLeft && _x <= _stairsRight && _y >= _stairsTop && _y <= _stairsBottom;
}

/** 0x5b777: there is a short ramp in front of each step. */
int32 VRWorld::stepHeight() const {
	const int32 distance = _stairsAlongX ? _x - _stairs[0] : _y - _stairs[2];
	const int32 steps = ABS(div16(distance, _stepLength)) + 0x10000;
	const int32 part = steps & 0xffff;
	const int32 ramp = part < kRamp ? mul16(0x50000, kRamp - part) : 0;
	return _stairs[1] + mul16(_stepSize, (int32)(steps & 0xffff0000) - ramp);
}

/** 0x5b844 */
int32 VRWorld::exitHeight() const {
	if (_stairsAlongX)
		return ABS(_x - _stairs[0]) < ABS(_x - _stairs[3]) ? _stairs[1] : _stairs[4];
	return ABS(_y - _stairs[2]) < ABS(_y - _stairs[5]) ? _stairs[1] : _stairs[4];
}

// --- Animations ---

int VRWorld::startAnimation(uint item) {
	if (_data.size() < 4 || item >= value(0))
		return kNoActor;
	const uint32 record = value(8 + item * 8);
	const uint32 type = value(record);
	switch (type) {
	case 1:
	case 2:
	case 3:
	case 4:
	case 14:
	case 15:
		break;
	default:
		return kNoActor;
	}

	// 0x4b71c
	uint index = _nextActor;
	for (uint i = 0; i < kActorCount && _actors[index].used; i++)
		index = (index + 1) % kActorCount;
	if (_actors[index].used)
		return kNoActor;
	_nextActor = index;

	Actor actor;
	actor.used = true;
	actor.item = item;
	actor.type = type;
	const int32 object = (int32)value(4 + value(record + 4) * 8);
	actor.object = object;
	actor.position = record + kItemHeader;
	if (type == 1 || type == 15) {
		actor.polygon = value(actor.position);
		actor.position += 4;
	}
	if (type == 3) {
		actor.object = value(actor.position);
	} else if (type == 14) {
		actor.once = value(record + 8) & kOnce;
		actor.frameTexture = value(actor.position);
		actor.texture = value(actor.position + 4);
		actor.period = value(actor.position + 8);
		actor.frameCount = actor.frames = _renderer.deltaFrameCount(actor.frameTexture) - 1; // 0x4b4f4
		actor.framePosition = VRRenderer::kDeltaHeader;
	} else if (type == 15) {
		actor.frameCount = value(actor.position);
		actor.position += 4;
		_renderer.polygonPosition(actor.object, actor.polygon, actor.x, actor.y);
	}
	if (type != 4 && actor.object >= _renderer.objectCount())
		error("TexMurphy: animation %u of a 3D room is for object %u", item, actor.object);
	_actors[index] = actor;
	_running.push_back(index);
	return index;
}

void VRWorld::stopAnimation(int actor) {
	if (actor != kNoActor)
		_actors[actor].done = true;
}

bool VRWorld::isAnimationActive(int actor, uint item) const {
	return actor != kNoActor && _actors[actor].used && !_actors[actor].done && _actors[actor].item == item;
}

void VRWorld::tick() {
	for (uint i = 0; i < _running.size(); i++) {
		if (_actors[_running[i]].delay)
			_actors[_running[i]].delay--;
	}
}

bool VRWorld::runAnimations() {
	if (_running.empty())
		return false;
	for (uint i = 0; i < _running.size(); i++)
		runActor(_running[i]);
	for (uint i = 0; i < _running.size();) {
		Actor &actor = _actors[_running[i]];
		if (!actor.done) {
			i++;
			continue;
		}
		actor.used = false;
		// The last one takes its place.
		_running[i] = _running.back();
		_running.pop_back();
	}
	return true;
}

/** 0xa1344 */
bool VRWorld::runControl(Actor &actor) {
	const uint32 position = actor.position + 4;
	switch (value(position)) {
	case 0: { // Repeat.
		int32 counter = (int32)value(position + 8);
		if (counter == -1) {
			counter = (int32)value(position + 4);
			if (counter == -1)
				counter--;
		}
		counter--;
		WRITE_LE_UINT32(&_data[position + 8], counter ? counter : -1);
		if (counter)
			actor.position = position + 12 - value(position + 12);
		else
			actor.position = position + 16;
		return false;
	}
	case 1: // Jump back.
		actor.position = position + 4 - value(position + 4);
		return false;
	case 2:
		actor.done = true;
		return true;
	case 3:
		actor.delay = value(position + 4);
		actor.position = position + 8;
		actor.count++;
		return true;
	case 4:
		actor.position = position + 8;
		return false;
	default:
		error("TexMurphy: control %u in animation %u of a 3D room", value(position), actor.item);
	}
}

void VRWorld::runActor(int index) {
	Actor &actor = _actors[index];
	if (actor.waitingFor != kNoActor) // 0x4b3e1
		return;
	if (actor.type == 15) {
		runDirection(actor);
		return;
	}
	if (actor.delay)
		return;
	if (actor.type == 14) {
		runDeltaFrame(actor);
		return;
	}

	for (uint steps = 0; ; steps++) {
		if (steps > 10000)
			error("TexMurphy: animation %u of a 3D room does not end", actor.item);
		const int32 first = (int32)value(actor.position);
		if (first == kEnd) {
			if (runControl(actor))
				break;
			continue;
		}
		if (actor.type == 4) {
			if (runOperation(index))
				break;
			continue;
		}
		switch (actor.type) {
		case 1:
			_renderer.setTexture(actor.object, actor.polygon, first);
			actor.delay = value(actor.position + 4);
			actor.position += 8;
			break;
		case 2:
			_renderer.moveObject(actor.object, first, (int32)value(actor.position + 4), (int32)value(actor.position + 8));
			actor.delay = value(actor.position + 12);
			actor.position += 16;
			break;
		default:
			_renderer.showObject(actor.object, false);
			_renderer.showObject(first, true);
			actor.object = first;
			actor.delay = value(actor.position + 4);
			actor.position += 8;
			break;
		}
		actor.count++;
		break;
	}

	// 0x4b3ca: the one that waits for this one goes on.
	if (actor.done && actor.waiter != kNoActor) {
		_actors[actor.waiter].waitingFor = kNoActor;
		actor.waiter = kNoActor;
	}
}

/** 0xa1358 */
bool VRWorld::runOperation(int index) {
	Actor &actor = _actors[index];
	const uint32 position = actor.position;
	const uint32 operation = value(position);
	switch (operation) {
	case 1:
		_renderer.setTexture(value(position + 4), value(position + 8), value(position + 12));
		actor.position += 16;
		break;
	case 2:
		_renderer.moveObject(value(position + 4), (int32)value(position + 8), (int32)value(position + 12), (int32)value(position + 16));
		actor.position += 24;
		break;
	case 3:
		_renderer.showObject(value(position + 4), value(position + 8) & 1);
		actor.position += 12;
		break;
	case 5:
		_renderer.showPolygon(value(position + 4), value(position + 8), value(position + 12) & 1);
		actor.position += 16;
		break;
	case 6:
		actor.position += 8;
		startAnimation(value(position + 4));
		break;
	case 7: {
		actor.position += 8;
		const int other = startAnimation(value(position + 4));
		if (other == kNoActor)
			break;
		_actors[other].waiter = index;
		actor.waitingFor = other;
		return true;
	}
	case 8:
		enableWall(value(position + 4), value(position + 8) & 1);
		actor.position += 12;
		break;
	default:
		error("TexMurphy: operation %u in animation %u of a 3D room", operation, actor.item);
	}
	return false;
}

/** 0x4b53b */
void VRWorld::runDeltaFrame(Actor &actor) {
	actor.framePosition = _renderer.applyDeltaFrame(actor.frameTexture, actor.framePosition, actor.texture);
	if ((int)--actor.frames <= 0) {
		actor.framePosition = VRRenderer::kDeltaHeader;
		actor.frames = actor.frameCount;
		if (actor.once)
			actor.done = true;
	}
	actor.delay = actor.period;
}

/** 0x4b654: the picture for the direction to the player. */
void VRWorld::runDirection(Actor &actor) {
	// 0xa1398: tangent of 2.5, 7.5, ... degrees.
	static const uint32 kTangents[18] = {
		0xb2d, 0x21b3, 0x38c0, 0x50b7, 0x6a09, 0x8543, 0xa317, 0xc46f, 0xea94,
		0x1175f, 0x14da0, 0x191d6, 0x1ebc5, 0x26a09, 0x32bed, 0x482bd, 0x79883, 0x578000
	};
	const int32 dx = _x - actor.x, dy = _y - actor.y;
	int angle = 90;
	if (dx) {
		const uint64 tangent = ((uint64)ABS(dy) << 16) / ABS(dx);
		uint i = tangent < 0x10000 ? 0 : 9;
		while (i < ARRAYSIZE(kTangents) && tangent >= kTangents[i])
			i++;
		angle = i * 5;
	}
	if (dx < 0 && dy < 0)
		angle += 180;
	else if (dx < 0)
		angle = 180 - angle;
	else if (dy < 0)
		angle = 360 - angle;
	uint frame = angle / (360 / actor.frameCount);
	if (frame >= actor.frameCount)
		frame = 0;
	_renderer.setTexture(actor.object, actor.polygon, value(actor.position + frame * 4));
}

int VRWorld::distanceTo(int32 x, int32 y) const {
	const double dx = (_x - x) / 65536.0, dy = (_y - y) / 65536.0;
	return (int)sqrt(dx * dx + dy * dy);
}

bool VRWorld::canSee(int32 x, int32 y) {
	buildEdges();
	if (_level >= _levels.size())
		return true;
	const Common::Array<WallVertex> &vertices = _levels[_level].vertices;
	for (uint i = 0; i < _edges.size(); i++) {
		const WallVertex &a = vertices[_edges[i].first], &b = vertices[_edges[i].second];
		// 0x48cc7: both lines have the ends of the other one on different sides.
		const double wx = b.x - a.x, wy = b.y - a.y, px = x - _x, py = y - _y;
		const double s1 = wx * (_y - a.y) - wy * (_x - a.x), s2 = wx * (y - a.y) - wy * (x - a.x);
		const double s3 = px * (a.y - _y) - py * (a.x - _x), s4 = px * (b.y - _y) - py * (b.x - _x);
		if ((s1 < 0) != (s2 < 0) && (s3 < 0) != (s4 < 0))
			return false;
	}
	return true;
}

} // End of namespace TexMurphy
