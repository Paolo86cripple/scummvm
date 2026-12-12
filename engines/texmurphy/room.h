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

#ifndef TEXMURPHY_ROOM_H
#define TEXMURPHY_ROOM_H

#include "common/array.h"

#include "texmurphy/vr_renderer.h"
#include "texmurphy/vr_world.h"

namespace TexMurphy {

struct SceneRecord;

/** A position in a room as the scripts have it: whole units, angles in 1/10 degree. */
struct RoomPosition {
	int16 x, y, height, pitch, angle;
};

/** A real-time 3D room: what its script and the player can change. */
class Room {
public:
	enum {
		kKeep = -1,        ///< In a position: keep the current value.
		kNoItem = 0xff,
		kNoLabel = 0x6d    ///< The label for a point without an object.
	};

	Room(const SceneRecord &record);

	/** Elements 0 to 5 of the 3D data, and the colours it has from 0x30 on. */
	bool load(const Common::Array<byte> *elements, byte *palette);

	RoomPosition position() const;
	/** 0x3ab8f */
	void setPosition(const RoomPosition &position);
	/** 0x3e394 */
	void enter(const RoomPosition &position);

	/** 0x3a52d: the state of an item, or kNoItem when it is not in the room. */
	byte itemState(byte slot) const;
	void addItem(byte slot);    ///< 0x3a548
	void removeItem(byte slot); ///< 0x3a592
	void refreshItems();        ///< 0x3a45d
	/** 0x3e63d: stop the movement of the player. */
	void stop() { _world.stop(); }
	void showObject(byte index, bool visible); ///< 0x3ac21 and 0x3ac3f
	/** 0x3abf9: the script label for the object at a point of the window. */
	uint16 labelAt(int x, int y);
	/** Where the polygons of a label are, for the control file. */
	int labelPosition(uint index, int32 &x, int32 &y, int32 &h) const;

	/** One frame: the animations run, then the player moves. Returns false when nothing moved. */
	void walk(const VRWorld::Input &input, uint ticks);
	bool look();
	bool animate() { return _world.runAnimations(); }
	/** Once for each 1/60 s. */
	void tick() { _world.tick(); }
	/** Draw the room in the window. */
	const byte *render();
	VRWorld &world() { return _world; }
	/** The place of an object of the room's list, 16.16 (0x48e96). */
	void objectPosition(byte index, int32 &x, int32 &y) const;
	/** 0x48ec8, in whole units. */
	int distanceTo(int32 x, int32 y) const { return _world.distanceTo(x, y); }
	bool canSee(int32 x, int32 y) { return _world.canSee(x, y); }
	VRRenderer &renderer() { return _renderer; }
	/** If there is an object for a script label that the player can see. */
	bool hasObject(uint index) const { return index < _objects.size() && _renderer.canPick(_objects[index]); }
	uint objectCount() const { return _objects.size(); }

private:
	struct Item {
		byte id = 0;
		int actor = VRWorld::kNoActor;
		byte state = 0;
	};
	VRRenderer _renderer;
	VRWorld _world;
	Common::Array<Item> _items;
	Common::Array<uint32> _objects;
};

} // End of namespace TexMurphy

#endif
