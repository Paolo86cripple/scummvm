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

#include "texmurphy/room.h"
#include "texmurphy/game.h"

namespace TexMurphy {

enum {
	kAnimationElement = 0,
	kWallElement = 1,
	kPaletteElement = 2,
	kSectorElement = 3,
	kGeometryElement = 4,
	kTextureElement = 5,
	kPaletteHeader = 2,
	kRoomFirstColor = 0x30,
	kObjectLimit = 0x800
};

Room::Room(const SceneRecord &record) : _world(_renderer), _objects(record.objects) {
	for (uint i = 0; i < record.items.size(); i++) {
		Item item;
		item.id = record.items[i];
		_items.push_back(item);
	}
}

bool Room::load(const Common::Array<byte> *elements, byte *palette) {
	if (elements[kPaletteElement].size() < kPaletteHeader + 768)
		return false;
	for (uint i = kRoomFirstColor * 3; i < 768; i++)
		palette[i] = elements[kPaletteElement][kPaletteHeader + i] >> 2;
	_renderer.loadSectors(elements[kSectorElement]);
	// The animations start with the room, so they come last.
	return _renderer.loadGeometry(elements[kGeometryElement]) && _renderer.loadTextures(elements[kTextureElement]) &&
		_world.loadWalls(elements[kWallElement]) && _world.loadAnimations(elements[kAnimationElement]);
}

RoomPosition Room::position() const {
	return _world.position();
}

void Room::enter(const RoomPosition &position) {
	_world.enter(position);
}

void Room::setPosition(const RoomPosition &position) {
	RoomPosition result = _world.position();
	if (position.x != kKeep)
		result.x = position.x;
	if (position.y != kKeep)
		result.y = position.y;
	if (position.height != kKeep)
		result.height = position.height;
	if (position.angle != kKeep)
		result.angle = position.angle;
	_world.setPosition(result);
}

byte Room::itemState(byte slot) const {
	return slot < _items.size() && _items[slot].actor != VRWorld::kNoActor ? _items[slot].state : kNoItem;
}

void Room::addItem(byte slot) {
	if (slot < _items.size()) {
		_items[slot].actor = _world.startAnimation(_items[slot].id);
		_items[slot].state = 0;
	}
}

void Room::removeItem(byte slot) {
	if (slot < _items.size() && _items[slot].actor != VRWorld::kNoActor) {
		_world.stopAnimation(_items[slot].actor);
		_items[slot].actor = VRWorld::kNoActor;
		_items[slot].state = 0;
	}
}

void Room::refreshItems() {
	for (uint i = 0; i < _items.size(); i++) {
		Item &item = _items[i];
		if (item.actor == VRWorld::kNoActor)
			continue;
		if (_world.isAnimationActive(item.actor, item.id))
			item.state = _world.animationCount(item.actor) & 0xff;
		else
			item.actor = VRWorld::kNoActor;
	}
}

void Room::showObject(byte index, bool visible) {
	// 0x3e1c7 and 0x3e216
	if (index >= _objects.size())
		return;
	const uint32 object = _objects[index];
	if (object & 0x80000000)
		_renderer.showPolygon((object & 0x7fffffff) >> 16, object & 0xffff, visible);
	else if (object < kObjectLimit)
		_renderer.showObject(object, visible);
}

void Room::objectPosition(byte index, int32 &x, int32 &y) const {
	if (index >= _objects.size() || _objects[index] >= _renderer.objectCount())
		return;
	const int32 *position = _renderer.objectPosition(_objects[index]);
	x = position[0];
	y = position[2];
}

int Room::labelPosition(uint index, int32 &x, int32 &y, int32 &h) const {
	x = y = h = 0;
	if (index >= _objects.size())
		return 0;
	return _renderer.pickPosition(_objects[index], x, y, h);
}

uint16 Room::labelAt(int x, int y) {
	_world.updateCamera();
	const uint32 object = _renderer.pick(x, y);
	for (uint i = 0; object != (uint32)VRRenderer::kNothing && i < _objects.size(); i++) {
		if (_objects[i] == object)
			return i;
	}
	return kNoLabel;
}

void Room::walk(const VRWorld::Input &input, uint ticks) {
	_world.runAnimations();
	_world.walk(input, ticks);
}

bool Room::look() {
	const bool changed = _world.runAnimations();
	_world.look();
	return changed;
}

const byte *Room::render() {
	_world.updateCamera();
	return _renderer.render();
}

} // End of namespace TexMurphy
