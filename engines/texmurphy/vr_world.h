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

#ifndef TEXMURPHY_VR_WORLD_H
#define TEXMURPHY_VR_WORLD_H

#include "common/array.h"
#include "common/str.h"

#include "texmurphy/vr_renderer.h"

namespace Common {
class Serializer;
}

namespace TexMurphy {

struct RoomPosition;

/**
 * What moves in a 3D room: the player, with the walls that stop the player, and
 * the animations. 16.16 in the world, as in the original.
 */
class VRWorld {
public:
	VRWorld(VRRenderer &renderer);

	/** Element 0 of the 3D data: animations and stairs. */
	bool loadAnimations(const Common::Array<byte> &data);
	/** Element 1: the polygons that cannot be walked through. */
	bool loadWalls(const Common::Array<byte> &data);

	/** 0x3e394: also sets the limits for the height of the eyes. */
	void enter(const RoomPosition &position);
	/** 0x3e444 */
	void setPosition(const RoomPosition &position);
	RoomPosition position() const;
	/** The place and the view of the player in a saved game. */
	void synchronize(Common::Serializer &s);
	/** For tests: the exact place and view. */
	void setView(int32 x, int32 y, int32 height, int32 angle, int32 pitch);

	/** What the player does with the mouse and the keys in one frame. */
	struct Input {
		int dx = 0, dy = 0;        ///< Movement of the mouse.
		bool left = false, right = false;
		bool lower = false, raise = false, resetHeight = false;
		bool run = false, walkThrough = false;
		bool lookUp = false, lookDown = false, lookStraight = false;
		int glance = 0;            ///< In 1/10 degree.
		int glancePitch = 0;
		uint speed = 1;            ///< [0x86ff3]
	};
	/** 0x46710, 0x4835b and 0x484c5 */
	void walk(const Input &input, uint ticks);
	/** 0x3e63d */
	void stop();
	/** 0x48034: whether pictures with a half of the detail are enough. */
	bool isMoving() const;
	/** The view without a movement: ends a glance. */
	void look();
	/** The walls of the current level in the units of position(), for the control file: changes nothing. */
	Common::String describeWalls() const;
	void updateCamera();

	enum {
		kNoActor = -1
	};
	/** 0x3e1a3 */
	int startAnimation(uint item);
	void stopAnimation(int actor);
	bool isAnimationActive(int actor, uint item) const;
	/** The number of pictures of an animation that were shown. */
	uint animationCount(int actor) const { return _actors[actor].count; }
	/** Once for each frame (0x47f7c). */
	bool runAnimations();
	/** Once for each 1/60 s (0x46ad8). */
	void tick();
	bool hasAnimations() const { return !_running.empty(); }

	/** 0x48ec8: the distance of the player in whole units, and if no wall is between. */
	int distanceTo(int32 x, int32 y) const;
	bool canSee(int32 x, int32 y);

private:
	enum {
		kActorCount = 30
	};
	struct Actor {
		bool used = false, done = false, once = false;
		uint item = 0, type = 0, object = 0, polygon = 0;
		uint32 position = 0;
		uint delay = 0, count = 0;
		int waitingFor = kNoActor, waiter = kNoActor;
		uint frames = 0, frameCount = 0, frameTexture = 0, texture = 0, period = 0;
		uint32 framePosition = 0;
		int32 x = 0, y = 0;
	};
	struct WallVertex {
		int32 x, y, side, forward;
	};
	struct Wall {
		bool disabled;
		uint32 id;
		Common::Array<uint> vertices;
	};
	struct Level {
		int32 height;
		Common::Array<WallVertex> vertices;
		Common::Array<Wall> walls;
	};
	struct Edge {
		int32 length;
		uint first, second;
	};

	void glance(const Input &input, int32 step);
	void collide(int32 oldX, int32 oldY);
	bool findCollision(int32 length);
	void transformWalls(int32 oldX, int32 oldY);
	void ignoreSmallMovement();
	int32 setDirection();
	void buildEdges();
	bool isInside(const Wall &wall) const;
	void updateDoors();
	int nextEdge(int edge, int32 distance);
	int32 hitCorner(int32 length, uint vertex);
	int32 hitEdge(int32 length, const Edge &edge);
	void enableWall(uint32 id, bool enabled);

	void climb();
	bool enterStairs(uint32 offset);
	bool onStairs() const;
	int32 stepHeight() const;
	int32 exitHeight() const;
	void setFloor(int32 bottom);

	uint32 value(uint32 offset) const;
	void runActor(int index);
	/** Handles the controls in the stream of an actor; true when it has to stop for now. */
	bool runControl(Actor &actor);
	bool runOperation(int index);
	void runDeltaFrame(Actor &actor);
	void runDirection(Actor &actor);

	VRRenderer &_renderer;

	// The player.
	int32 _x, _y, _height, _angle;       ///< 0x9f4c9, 0x9f4cd, 0x9f3b8, 0x9f3fd
	int32 _glanceAngle, _pitch, _keptPitch, _pitchReturn; ///< 0x9f401, 0x9f405, 0x9f3e8, 0x9f409
	bool _glancing;                      ///< 0x9f3e7
	int32 _minHeight, _maxHeight, _normalHeight; ///< 0x9f4e1, 0x9f4dd, 0x9f3bc
	int32 _mouseX, _mouseY;              ///< 0x9f23d, 0x9f241
	int32 _turn, _forward;               ///< 0x9f235, 0x9f239
	bool _strafing, _tilting;            ///< 0x9f4b5, 0x9f41d

	// Walls.
	Common::Array<Level> _levels;
	uint _level;
	Common::Array<Edge> _edges;
	Common::Array<Wall *> _doors;        ///< 0xa1068: will be open when the player is out of the way.
	int32 _oldX, _oldY, _directionX, _directionY;
	int32 _contactX, _contactY, _slideX, _slideY;

	// Stairs.
	bool _onStairs, _stairsAlongX;
	int32 _stairs[8], _stairsLeft, _stairsRight, _stairsTop, _stairsBottom, _stepSize, _stepLength;

	// Animations.
	Common::Array<byte> _data;
	Actor _actors[kActorCount];
	uint _nextActor;                     ///< 0xa13e4
	Common::Array<int> _running;         ///< 0x9f330
};

} // End of namespace TexMurphy

#endif
