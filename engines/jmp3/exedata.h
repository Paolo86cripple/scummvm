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

#ifndef JMP3_EXEDATA_H
#define JMP3_EXEDATA_H

#include "common/array.h"
#include "common/rect.h"
#include "common/str.h"

namespace JMP3 {

/**
 * One walk or animation segment of a room. Read from the 24-byte records
 * that each room struct in Legacy.exe points to at +0x0c.
 * Angles are in degrees; frames are 15 fps frame numbers in the room's
 * <code>walk.mov (id < 1000) or <code>anim.mov (id >= 1000).
 */
struct Walk {
	int16 fromRoom, fromNode;
	float fromPitch, fromYaw;
	bool fromView;         // false: the record keeps the current view
	int16 toRoom, toNode;  // 0: current room / default destination
	float toPitch, toYaw;
	bool toView;
	int16 startFrame, endFrame;
	int16 digits;          // packed digits of the views, or a ride's sound frame
	int16 id;
	bool isAnim() const { return id >= 1000; }
};

/** A clickable area of a node: rects in panorama pixels (1536x768). */
struct Hotspot {
	int16 cond;                        // flag test, see GameFlags::test
	Common::Array<Common::Rect> rects;
	int16 type;                        // cursor / click kind
	uint32 actions;                    // VA of the action list
	bool contains(int px, int py) const;
};

/** A node's entry in its room's script stream (room struct +4). */
struct NodeScript {
	struct Entry {
		int16 cond;
		uint32 actions;
	};
	Common::Array<Entry> onEnter;
	Common::Array<Hotspot> hotspots;
};

struct Room {
	int16 id;
	int16 worldId;
	Common::String code;   // two letters, e.g. "AP": data/AP/APnodes.arc
	uint32 va;             // address of the room struct in Legacy.exe
	Common::Array<Walk> walks;
};

struct World {
	int16 id;
	uint32 va;
	Common::Array<Room> rooms;
};

/** Static game tables read straight out of Legacy.exe (GOG build). */
class ExeData {
public:
	bool load(const Common::Path &exeName);

	const Common::Array<World> &worlds() const { return _worlds; }
	const Room *findRoom(const Common::String &code) const;
	const Room *findRoom(int world, int room) const;
	const World *findWorld(int world) const;
	bool readNodeScript(const Room &room, int node, NodeScript &out) const;
	uint32 skipActions(uint32 va) const;
	/** Blocks of {condition, entries until 0} with no hotspot list (room +8, room +0x14). */
	bool readEntryScript(uint32 stream, int key, Common::Array<NodeScript::Entry> &out) const;
	/** Sound table at 0x44c5f8: {id, char name[8]} (FUN_0040a110). */
	Common::String soundName(int16 id) const;
	/** The NUL-terminated string at <va>. */
	Common::String cstr(uint32 va) const;

	uint32 u32(uint32 va) const;
	int16 s16(uint32 va) const;
	const World *findWorldOfRoom(const Common::String &code) const;

private:
	struct Section {
		uint32 va, vsize, raw, rsize;
	};

	const byte *ptr(uint32 va, uint32 size) const;

	Common::Array<byte> _image;
	Common::Array<Section> _sections;
	uint32 _base = 0;
	Common::Array<World> _worlds;
};

} // End of namespace JMP3

#endif
