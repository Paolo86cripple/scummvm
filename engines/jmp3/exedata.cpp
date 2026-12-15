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

#include "common/debug.h"
#include "common/endian.h"
#include "common/file.h"
#include "common/textconsole.h"

#include "jmp3/detection.h"
#include "jmp3/exedata.h"

namespace JMP3 {

// Legacy.exe (GOG, 443904 bytes): table of 9 world records, 36 bytes each.
// +0 id, +4 room count, +8 pointer to an array of room-struct pointers.
static const uint32 kWorldTableVA = 0x44c4a0;
static const int kWorldCount = 9;
static const int kWorldRecordSize = 36;
static const int kWalkRecordSize = 24;

// FUN_0040d6e0: angles of 1000 or more carry a tenth from the record's digit field.
static bool decodeView(int16 p, int16 y, int pd, int yd, float &pitch, float &yaw) {
	pitch = p >= 1000 ? p - 1000 + pd * 0.1f : (p <= -1000 ? p + 1000 - pd * 0.1f : p);
	yaw = y >= 1000 ? y - 1000 + yd * 0.1f : y;
	return y >= 0;
}

bool ExeData::load(const Common::Path &exeName) {
	Common::File f;
	if (!f.open(exeName))
		return false;
	_image.resize(f.size());
	f.read(_image.data(), _image.size());

	if (_image.size() < 0x200 || READ_LE_UINT16(_image.data()) != MKTAG16('Z', 'M'))
		return false;
	uint32 pe = READ_LE_UINT32(&_image[0x3c]);
	if (pe > _image.size() - 0x78)
		return false;
	uint16 nsec = READ_LE_UINT16(&_image[pe + 6]);
	uint16 optSize = READ_LE_UINT16(&_image[pe + 20]);
	_base = READ_LE_UINT32(&_image[pe + 24 + 28]);
	uint32 sec = pe + 24 + optSize;
	if (sec + 40 * nsec > _image.size())
		return false;
	for (uint i = 0; i < nsec; i++) {
		const byte *s = &_image[sec + 40 * i];
		Section x;
		x.vsize = READ_LE_UINT32(s + 8);
		x.va = _base + READ_LE_UINT32(s + 12);
		x.rsize = READ_LE_UINT32(s + 16);
		x.raw = READ_LE_UINT32(s + 20);
		_sections.push_back(x);
	}

	for (int w = 0; w < kWorldCount; w++) {
		uint32 wva = kWorldTableVA + w * kWorldRecordSize;
		World world;
		world.id = s16(wva);
		world.va = wva;
		int16 roomCount = s16(wva + 4);
		uint32 roomArray = u32(wva + 8);
		for (int r = 0; r < roomCount; r++) {
			uint32 rva = u32(roomArray + 4 * r);
			const byte *rp = ptr(rva, 16);
			if (!rp)
				continue;
			Room room;
			room.va = rva;
			room.id = (int16)READ_LE_UINT16(rp);
			room.worldId = world.id;
			room.code = Common::String((const char *)rp + 2, 2);
			uint32 walkVA = READ_LE_UINT32(rp + 12);
			for (int i = 0; walkVA && i < 1000; i++) {
				const byte *wp = ptr(walkVA + i * kWalkRecordSize, kWalkRecordSize);
				if (!wp || READ_LE_UINT16(wp) == 0)
					break;
				Walk wk;
				const int16 digits = wk.digits = READ_LE_INT16(wp + 20);
				wk.fromRoom = READ_LE_INT16(wp + 0);
				wk.fromNode = READ_LE_INT16(wp + 2);
				wk.fromView = decodeView(READ_LE_INT16(wp + 4), READ_LE_INT16(wp + 6), (digits / 1000) % 10, (digits / 100) % 10, wk.fromPitch, wk.fromYaw);
				wk.toRoom = READ_LE_INT16(wp + 8);
				wk.toNode = READ_LE_INT16(wp + 10);
				wk.toView = decodeView(READ_LE_INT16(wp + 12), READ_LE_INT16(wp + 14), (digits / 10) % 10, digits % 10, wk.toPitch, wk.toYaw);
				wk.startFrame = READ_LE_INT16(wp + 16);
				wk.endFrame = READ_LE_INT16(wp + 18);
				wk.id = READ_LE_INT16(wp + 22);
				room.walks.push_back(wk);
			}
			debugC(1, kDebugGeneral, "world %d room %d %s: %d walks", world.id, room.id, room.code.c_str(), room.walks.size());
			world.rooms.push_back(room);
		}
		_worlds.push_back(world);
	}
	return true;
}

const byte *ExeData::ptr(uint32 va, uint32 size) const {
	for (const Section &s : _sections) {
		if (va >= s.va && va + size <= s.va + s.rsize && s.raw + (va - s.va) + size <= _image.size())
			return &_image[s.raw + (va - s.va)];
	}
	return nullptr;
}

uint32 ExeData::u32(uint32 va) const {
	const byte *p = ptr(va, 4);
	return p ? READ_LE_UINT32(p) : 0;
}

int16 ExeData::s16(uint32 va) const {
	const byte *p = ptr(va, 2);
	return p ? (int16)READ_LE_UINT16(p) : 0;
}

const Room *ExeData::findRoom(const Common::String &code) const {
	for (const World &w : _worlds)
		for (const Room &r : w.rooms)
			if (r.code.equalsIgnoreCase(code))
				return &r;
	return nullptr;
}

const World *ExeData::findWorld(int world) const {
	for (const World &w : _worlds)
		if (w.id == world)
			return &w;
	return nullptr;
}

const Room *ExeData::findRoom(int world, int room) const {
	const World *w = findWorld(world);
	if (w)
		for (const Room &r : w->rooms)
			if (r.id == room)
				return &r;
	return nullptr;
}

bool ExeData::readEntryScript(uint32 p, int key, Common::Array<NodeScript::Entry> &out) const {
	// FUN_0040a030 / FUN_0040a400 with FUN_0040c3d0 for the condition.
	out.clear();
	if (!p)
		return false;
	for (int block = 0; block < 4096; block++) {
		int16 c = s16(p);
		if (c == 0)
			break;
		p += 2;
		bool match;
		if (c < -30 || c >= 0) {
			match = c == key;
		} else {
			match = false;
			for (int i = 0; i < -c; i++, p += 2)
				match |= s16(p) == key;
		}
		while (s16(p) != 0) {
			NodeScript::Entry e;
			e.cond = s16(p);
			e.actions = p + 2;
			p = skipActions(p + 2);
			if (match)
				out.push_back(e);
		}
		p += 2;
	}
	return !out.empty();
}

Common::String ExeData::cstr(uint32 va) const {
	Common::String s;
	for (const byte *p = ptr(va, 1); p && *p && s.size() < 256; p = ptr(++va, 1))
		s += (char)*p;
	return s;
}

Common::String ExeData::soundName(int16 id) const {
	for (uint32 va = 0x44c5f8; s16(va) != 0; va += 10) {
		if (s16(va) != id)
			continue;
		Common::String name;
		for (int i = 0; i < 8; i++) {
			char ch = (char)(s16(va + 2 + i) & 0xff);
			if (!ch)
				break;
			name += ch;
		}
		return name;
	}
	return Common::String();
}

uint32 ExeData::skipActions(uint32 va) const {
	// FUN_0040c5b0: opcodes until 0, (op >> 8) & 0xf arguments each.
	for (int guard = 0; guard < 4096; guard++) {
		uint16 op = (uint16)s16(va);
		va += 2;
		if (op == 0)
			break;
		va += ((op >> 8) & 0xf) * 2;
	}
	return va;
}

bool ExeData::readNodeScript(const Room &room, int node, NodeScript &out) const {
	out.onEnter.clear();
	out.hotspots.clear();
	uint32 p = u32(room.va + 4);
	if (!p)
		return false;
	for (int block = 0; block < 2048; block++) {
		int16 c = s16(p);
		if (c == 0)
			return false;
		p += 2;
		bool match;
		if (c < -30 || c >= 0) {
			match = c == node;
		} else {
			match = false;
			for (int i = 0; i < -c; i++, p += 2)
				match |= s16(p) == node;
		}
		// On-enter list: flag test + action list, until 0.
		while (s16(p) != 0) {
			NodeScript::Entry e;
			e.cond = s16(p);
			e.actions = p + 2;
			p = skipActions(p + 2);
			if (match)
				out.onEnter.push_back(e);
		}
		p += 2;
		// Hotspot list (FUN_0040c620), until 0.
		while (s16(p) != 0) {
			Hotspot h;
			h.cond = s16(p);
			h.type = 0;
			p += 2;
			if (h.cond != -1) {
				bool more;
				do {
					int16 y1 = s16(p + 2);
					more = y1 >= 1000;
					Common::Rect r; // no constructor: it asserts on inverted rects
					r.left = s16(p);
					r.top = more ? y1 - 1000 : y1;
					r.right = s16(p + 4);
					r.bottom = s16(p + 6);
					h.rects.push_back(r);
					p += 8;
				} while (more);
				h.type = s16(p);
				p += 2;
			}
			h.actions = p;
			p = skipActions(p);
			if (match)
				out.hotspots.push_back(h);
		}
		p += 2;
		if (match)
			return true;
	}
	return false;
}

bool Hotspot::contains(int px, int py) const {
	// FUN_0040c6a0: a rect reaching past the panorama edge (1536) wraps.
	for (const Common::Rect &r : rects) {
		int x = px;
		if (r.right >= 0x600 && x < r.left)
			x += 0x600;
		if (x >= r.left && x < r.right && py >= r.top && py < r.bottom)
			return true;
	}
	return false;
}

const World *ExeData::findWorldOfRoom(const Common::String &code) const {
	for (const World &w : _worlds)
		for (const Room &r : w.rooms)
			if (r.code.equalsIgnoreCase(code))
				return &w;
	return nullptr;
}

} // End of namespace JMP3
