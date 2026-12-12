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

#include "texmurphy/overseer/overseer.h"

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/textconsole.h"

// Functions of OVERSEER.EXE that are done here instead, because the interpreter spends most
// of its time in them. With tex_check the program does them too, and both have to agree.

namespace TexMurphy {

using Host::CPU;
using Host::Windows;

typedef uint32 (*Native)(Windows &w);

struct Replacement {
	uint32 address;
	const char *name;
	int args; ///< As for an API: -1 if the caller takes them from the stack.
	Native native, check;
	byte code[16]; ///< Of the program.
	uint32 checks, differences;
};

/** A block of points: into the space of the camera, and where they are outside of the view. */
static uint32 transform(Windows &w) {
	CPU &c = w.cpu();
	uint32 to = w.arg(0), from = w.arg(1);
	const uint32 camera = w.arg(3), planes = w.arg(4);
	auto r = [&](double v) { return c.round(v); };
	double m[16], p[20];
	for (int i = 0; i < 16; i++)
		m[i] = c.readFloat(camera + i * 4);
	for (int i = 0; i < 20; i++)
		p[i] = c.readFloat(planes + i * 4);
	for (uint32 count = w.arg(2); count; count--, from += 12, to += 48) {
		const byte *f = c.pointer(from, 12);
		byte *t = c.pointer(to, 48);
		const double x = r(READ_LE_FLOAT32(f) - m[12]), y = r(READ_LE_FLOAT32(f + 4) - m[13]), z = r(READ_LE_FLOAT32(f + 8) - m[14]);
		double v[3];
		for (int i = 0; i < 3; i++)
			v[i] = r(r(r(m[i * 4] * x) + r(m[i * 4 + 1] * y)) + r(m[i * 4 + 2] * z));
		uint32 outside = 0;
		for (int i = 0; i < 5; i++) {
			const double d = r(r(r(v[0] * p[i * 4]) + r(v[1] * p[i * 4 + 1])) + r(v[2] * p[i * 4 + 2]));
			WRITE_LE_FLOAT32(t + 24 + i * 4, c.toSingle(d));
			if (!(d >= p[i * 4 + 3]))
				outside |= 1 << i;
		}
		WRITE_LE_UINT32(t + 44, outside);
		for (int i = 0; i < 3; i++)
			WRITE_LE_FLOAT32(t + i * 4, c.toSingle(v[i]));
	}
	return c._r[CPU::kEAX];
}

/** Is a box in the view: 0 = no, 1 = all of it, -1 = perhaps. */
static uint32 boxInView(CPU &c, uint32 planes, uint32 box) {
	const float two = c.readFloat(0x52f490);
	double a[6];
	for (int i = 0; i < 6; i++)
		a[i] = c.readFloat(box + i * 4);
	auto r = [&](double v) { return c.round(v); };
	auto s = [&](double v) { return c.toSingle(v); };
	float middle[3], size[3];
	for (int i = 0; i < 3; i++) {
		middle[i] = s(r(a[i + 3] + a[i]));
		middle[i] = s(r((double)middle[i] / two));
		size[i] = s(r(a[i + 3] - a[i]));
	}
	float most = size[0] >= size[1] ? size[0] : size[1];
	if (most < size[2])
		most = size[2];
	const float radius = s(r(r(most * READ_LE_FLOAT64(c.pointer(0x52f498, 8))) / READ_LE_FLOAT64(c.pointer(0x52f4a0, 8))));
	uint32 inside = 0;
	for (int i = 0; i < 5; i++) {
		const uint32 p = planes + i * 16;
		const float d = s(r(r(r(r((double)c.readFloat(p + 4) * middle[1]) + r((double)c.readFloat(p + 8) * middle[2]))
				+ r((double)c.readFloat(p) * middle[0])) - c.readFloat(p + 12)));
		if (-radius > d)
			return 0;
		if (d > radius)
			inside |= 1 << i;
	}
	return inside == 0x1f ? 1 : 0xffffffff;
}

static uint32 boxInView(Windows &w) {
	CPU &c = w.cpu();
	return boxInView(c, c.read32(c._r[CPU::kECX] + 0x7c), c._r[CPU::kESP] + 4);
}

/** The polygons of a room that can be seen, from the farthest to the nearest. */
class RoomWalk {
public:
	RoomWalk(CPU &c, uint32 self) : _c(c), _self(self), _planes(c.read32(self + 0x7c)), _visible(c.read32(c.read32(self + 0x88) + 8)) {
		for (int i = 0; i < 3; i++)
			_eye[i] = c.readFloat(self + 0x70 + i * 4);
		_nodes = c.read32(self + 0x2c);
		_nodePlanes = c.read32(self + 0x1c);
		_polygons = c.read32(self + 0x24);
		_leaves = c.read32(self + 0x68);
		_leafPlanes = c.read32(self + 0x5c);
		_near = c.readFloat(0x52f4a8);
		_front = c.readFloat(0x52f4ac);
		_behind = c.readFloat(0x52f4b0);
	}

	void node(int32 n, uint32 clip) {
		const uint32 at = _nodes + n * 36;
		if (clip) {
			const uint32 in = boxInView(_c, _planes, at + 12);
			if (!in)
				return;
			if (in == 1)
				clip = 0;
		}
		const byte *p = _c.pointer(at, 12);
		const int32 a = (int16)READ_LE_UINT16(p + 2), b = (int16)READ_LE_UINT16(p + 4), count = (int16)READ_LE_UINT16(p + 6);
		const uint32 first = READ_LE_UINT32(p + 8);
		const uint32 plane = _nodePlanes + (int16)READ_LE_UINT16(p) * 20;
		const double d = distance(plane, 2, 0, 1);
		const float f = _c.toSingle(d);
		const bool before = !(d >= _near);
		child(before ? a : b, clip);
		if (before ? !(f >= _behind) : f > _front) {
			for (int32 i = 0; i < count; i++) {
				const uint32 from = _polygons + (first + i) * 12;
				if (((_c.read16(from + 4) & 0x8000) != 0) == before)
					add(from);
			}
		}
		child(before ? b : a, clip);
	}

private:
	CPU &_c;
	uint32 _self, _planes, _visible, _nodes, _nodePlanes, _polygons, _leaves, _leafPlanes;
	float _eye[3], _near, _front, _behind;

	/** In the order of the program. */
	double distance(uint32 plane, int x, int y, int z) {
		const byte *p = _c.pointer(plane, 16);
		float v[4];
		for (int i = 0; i < 4; i++)
			v[i] = READ_LE_FLOAT32(p + i * 4);
		auto m = [&](int i) { return _c.round((double)_eye[i] * v[i]); };
		return _c.round(_c.round(_c.round(m(x) + m(y)) + m(z)) - v[3]);
	}

	void add(uint32 from) {
		const uint32 n = _c.read32(from + 8);
		if (!((_c.read32(_visible + ((n & 0x7fe0) >> 5) * 4) >> (n & 0x1f)) & 1))
			return;
		const uint32 to = _c.read32(_self + 0x84);
		for (int i = 0; i < 12; i += 4)
			_c.write32(to + i, _c.read32(from + i));
		_c.write32(_self + 0x84, to + 12);
	}

	void child(int32 n, uint32 clip) {
		if (n > 0)
			node(n, clip);
		else if (n)
			leaf(n);
	}

	void leaf(int32 n) {
		const uint32 at = _leaves + (n & 0x7fff) * 18;
		const byte *p = _c.pointer(at, 18);
		const int32 a = (int16)READ_LE_UINT16(p), b = (int16)READ_LE_UINT16(p + 2);
		const double d = distance(_leafPlanes + (int16)READ_LE_UINT16(p + 10) * 20, 1, 2, 0);
		if (!(d >= _near)) {
			if (a)
				leaf(a);
			if (b)
				leaf(b);
		} else {
			if (b)
				leaf(b);
			if (_c.toSingle(d) > _front)
				add(at + 6);
			if (a)
				leaf(a);
		}
	}
};

static uint32 walkRoom(Windows &w) {
	CPU &c = w.cpu();
	RoomWalk(c, c._r[CPU::kECX]).node(w.arg(0), w.arg(1));
	return c._r[CPU::kEAX];
}

/** On which side of a plane is a polygon: 1 or 2 are the places of the arguments, 0 = on both. */
static int sideOf(CPU &c, uint32 self, uint32 polygon, uint32 plane) {
	const int n = (int16)c.read16(polygon);
	const byte *index = c.pointer(c.read32(self + 0x44) + c.read16(polygon + 2) * 2, MAX(n, 1) * 2);
	const uint32 points = c.read32(self + 0x38);
	float v[4], sum = 0;
	for (int i = 0; i < 4; i++)
		v[i] = c.readFloat(plane + i * 4);
	const float least = c.readFloat(0x561b48);
	bool first = false, second = false;
	for (int i = 0; i < n; i++) {
		const byte *q = c.pointer(points + READ_LE_UINT16(index + i * 2) * 12, 12);
		auto m = [&](int k) { return c.round((double)READ_LE_FLOAT32(q + k * 4) * v[k]); };
		const double x = m(0), y = m(1), z = m(2);
		const double d = c.round(c.round(z + c.round(y + x)) - v[3]);
		if (fabs(d) < least)
			sum = c.toSingle(c.round(d + sum));
		else if (c.toSingle(d) < 0)
			second = true;
		else
			first = true;
		if (first && second)
			return 0;
	}
	if (!first && !second)
		return sum < 0 ? 2 : 1;
	return first ? 1 : 2;
}

static uint32 original(Windows &w, const Replacement &r, int count);
static uint32 split(Windows &w);

/** The pictures of rooms: LZW, with codes of up to 13 bits. */
static uint32 unpack(Windows &w) {
	CPU &c = w.cpu();
	enum {
		kFill = 0x4a1040,
		kStart = 0x4a11bc,
		kFirstBits = 0x5420c8,
		kStack = 0x569840,
		kFromMemory = 0x56b840
	};
	const uint32 to = w.arg(2), links = w.arg(4);
	c.write32(0x5697f0, w.arg(0));
	c.write32(0x569838, w.arg(1));
	c.write32(0x569814, w.arg(5));
	c.write32(kFromMemory, w.arg(6) & 0xffff);
	if (!(w.arg(6) & 0xffff))
		c.write32(0x569804, w.arg(3));
	c.write32(0x5697fc, to);
	c.write32(0x569834, w.arg(8) & 0xffff);
	c.write32(0x5697f8, links);
	c.write32(0x569824, links + 0x4000);
	c.call(kStart, nullptr, 0);

	byte *link = c.pointer(links, 0x4000), *last = c.pointer(links + 0x4000, 0x2000), *stack = c.pointer(kStack, 0x2000);
	const uint32 clear = c.read32(0x56981c), end = c.read32(0x56980c);
	int32 bits = c.read32(0x569808), next = c.read32(0x5697ec), limit = c.read32(0x5697e8);
	int32 bitAt = 0, bitEnd = 0, read = 2;
	uint32 buffer = c.read32(0x569804), first = 0, previous = 0, n = 0, out = to;
	bool start = true;

	auto code = [&]() -> uint32 {
		if (bits + bitAt > bitEnd) {
			if (!c.read32(kFromMemory)) {
				c.write8(buffer, c.read8(buffer + read - 2));
				c.write8(buffer + 1, c.read8(buffer + read - 1));
			}
			const int32 got = c.call(kFill, nullptr, 0);
			buffer = c.read32(0x569804);
			bitAt += 16 - bitEnd;
			read = got + 2;
			bitEnd = read << 3;
		}
		const byte *b = c.pointer(buffer + (bitAt >> 3), 3);
		const uint32 v = (READ_LE_UINT16(b) | (uint32)b[2] << 16) >> (bitAt & 7) & ((1 << bits) - 1);
		bitAt += bits;
		return v;
	};

	for (;;) {
		uint32 v = code();
		if (!start && v == end)
			break;
		if (start || v == clear) {
			if (!start) {
				bits = c.read32(kFirstBits) + 1;
				limit = clear + clear;
				next = clear + 2;
			}
			while (v == clear)
				v = code();
			start = false;
			first = previous = v;
			c.write8(out++, (byte)v);
			continue;
		}
		const uint32 whole = v;
		if ((int32)v >= next) {
			stack[n++] = (byte)first;
			v = previous;
		}
		while (v >= clear) {
			if (n >= 0x2000 || v >= 0x2000)
				error("A packed picture is damaged");
			stack[n++] = last[v];
			v = READ_LE_UINT16(link + v * 2);
		}
		first = v;
		if (next < 0x2000) {
			WRITE_LE_UINT16(link + next * 2, (uint16)previous);
			last[next] = (byte)first;
			next++;
			if (next >= limit && bits < 13) {
				bits++;
				limit <<= 1;
			}
		}
		previous = whole;
		c.write8(out++, (byte)first);
		while (n)
			c.write8(out++, stack[--n]);
	}

	const uint32 state[][2] = {
		{0x569808, (uint32)bits}, {0x5697ec, (uint32)next}, {0x5697e8, (uint32)limit}, {0x569818, (uint32)bitAt},
		{0x569830, (uint32)bitEnd}, {0x569828, (uint32)read}, {0x569820, previous}, {0x569810, first},
		{0x5697fc, out}, {0x569800, 0}
	};
	for (int i = 0; i < ARRAYSIZE(state); i++)
		c.write32(state[i][0], state[i][1]);
	return out - to;
}

/** The parts of the object that draws. */
enum {
	kScaleX = 0x10,
	kScaleY = 0x14,
	kCenterX = 0x18,
	kCenterY = 0x1c,
	kCamera = 0x20,
	kPlanes = 0x330,
	kFocus = 0x380,
	kScreenPoints = 0x384, ///< How many.
	kScreenPointList = 0x3b4,
	kPolygonStarts = 0x3bc,
	kPolygonCounts = 0x3c0,
	kPolygonList = 0x3c8,
	kPolygons = 0x3c4, ///< How many.
	kPoints = 0x3cc,
	kDrawerSize = 0x3d0
};

/** Points in the space of the camera to the screen; all of them in their order or by numbers. */
static void project(CPU &c, uint32 drawer, uint32 from, int count, uint32 numbers) {
	auto r = [&](double v) { return c.round(v); };
	const double scaleX = c.readFloat(drawer + kScaleX), scaleY = c.readFloat(drawer + kScaleY);
	const double centerX = c.readFloat(drawer + kCenterX), centerY = c.readFloat(drawer + kCenterY);
	const double focus = c.readFloat(drawer + kFocus);
	const uint32 list = c.read32(drawer + kScreenPointList);
	uint32 n = c.read32(drawer + kScreenPoints);
	for (int i = 0; i < count; i++, n++) {
		const byte *p = c.pointer(from + (numbers ? (int16)c.read16(numbers + i * 2) : i) * 48, 48);
		byte *t = c.pointer(list + n * 32, 32);
		const double inverse = r(1.0 / READ_LE_FLOAT32(p + 8));
		const double scale = c.toSingle(r(inverse * focus));
		WRITE_LE_FLOAT32(t, c.toSingle(r(r(r(READ_LE_FLOAT32(p) * scaleX) * scale) + centerX)));
		WRITE_LE_FLOAT32(t + 4, c.toSingle(r(r(r(READ_LE_FLOAT32(p + 4) * scaleY) * scale) + centerY)));
		WRITE_LE_FLOAT32(t + 12, c.toSingle(inverse));
		WRITE_LE_UINT32(t + 16, 0);
		memcpy(t + 24, p + 16, 8);
	}
	c.write32(drawer + kScreenPoints, n);
}

static uint32 projectNumbered(Windows &w) {
	CPU &c = w.cpu();
	project(c, c._r[CPU::kECX], w.arg(0), w.arg(1), w.arg(2));
	return c._r[CPU::kEAX];
}

static uint32 projectAll(Windows &w) {
	CPU &c = w.cpu();
	project(c, c._r[CPU::kECX], w.arg(0), w.arg(1), 0);
	return c._r[CPU::kEAX];
}

/** An object: its points to the camera and the polygons of it that can be seen to the list. */
static uint32 drawObject(Windows &w) {
	CPU &c = w.cpu();
	const uint32 drawer = c._r[CPU::kECX], object = w.arg(0);
	const int count = (int32)w.arg(1);
	uint32 polygon = w.arg(2);
	const uint32 points = c.read32(drawer + kPoints), first = c.read32(object);
	const uint32 a[] = {points, c.read32(object + 4), first, drawer + kCamera, drawer + kPlanes};
	c.call(0x529e00, a, 5);
	uint32 offset = 0;
	if ((int32)c.read32(object + 0x34) > 0) {
		const uint32 b[] = {points + first * 48, c.read32(object + 0x38), c.read32(object + 0x34), drawer + kCamera, drawer + kPlanes};
		c.call(0x529e00, b, 5);
		offset = first;
	}
	for (int i = 0; i < count; i++, polygon += 12) {
		const bool second = (c.read8(polygon + 9) & 0x80) != 0;
		const uint32 at = c.read16(polygon + 2), base = second ? offset : 0;
		const uint32 texture = c.read32(object + (second ? 0x50 : 0x14)) + at * 8;
		const uint32 numbers = c.read32(object + (second ? 0x44 : 0xc)) + at * 2;
		const int corners = (int16)c.read16(polygon);
		uint32 all = 0xff, any = 0;
		for (int k = 0; k < corners; k++) {
			byte *p = c.pointer(points + ((int16)c.read16(numbers + k * 2) + base) * 48, 48);
			memcpy(p + 16, c.pointer(texture + k * 8, 8), 8);
		}
		for (int k = 0; k < corners; k++) {
			const uint32 outside = c.read32(points + ((int16)c.read16(numbers + k * 2) + base) * 48 + 44);
			all &= outside;
			any |= outside;
		}
		if (all)
			continue;
		int n = corners;
		uint32 clipped = 0;
		if (any) {
			// The address of the new points comes to the stack.
			c.push(0);
			const uint32 result = c._r[CPU::kESP];
			const uint32 b[] = {result, points + base * 48, polygon, numbers};
			n = (int32)c.call(0x50ea22, b, 4, drawer);
			clipped = c.pop();
			if (n <= 2)
				continue;
		}
		const uint32 slot = c.read32(drawer + kPolygons) * 4;
		c.write32(c.read32(drawer + kPolygonStarts) + slot, c.read32(drawer + kScreenPoints));
		c.write32(c.read32(drawer + kPolygonCounts) + slot, n);
		c.write32(c.read32(drawer + kPolygonList) + slot, polygon);
		if (any)
			project(c, drawer, clipped, n, 0);
		else
			project(c, drawer, points + base * 48, n, numbers);
		c.write32(drawer + kPolygons, c.read32(drawer + kPolygons) + 1);
	}
	return c._r[CPU::kEAX];
}

static uint32 checkProjectNumbered(Windows &w);
static uint32 checkProjectAll(Windows &w);
static uint32 checkDraw(Windows &w);
static uint32 checkWalk(Windows &w);
static uint32 checkSplit(Windows &w);
static uint32 checkTransform(Windows &w);
static uint32 checkBox(Windows &w);
static uint32 checkUnpack(Windows &w);

static Replacement sReplacements[] = {
	{0x529e00, "transform", -1, transform, checkTransform, {}, 0, 0},
	{0x514711, "box in view", 6, boxInView, checkBox, {}, 0, 0},
	{0x4a110b, "unpack", -1, unpack, checkUnpack, {}, 0, 0},
	{0x50fc2c, "project by numbers", 5, projectNumbered, checkProjectNumbered, {}, 0, 0},
	{0x50fd98, "project", 4, projectAll, checkProjectAll, {}, 0, 0},
	{0x50fef7, "draw object", 3, drawObject, checkDraw, {}, 0, 0},
	{0x514adc, "walk room", 2, walkRoom, checkWalk, {}, 0, 0},
	{0x51506e, "split", 4, split, checkSplit, {}, 0, 0}
};

/** What the program does itself. */
static uint32 original(Windows &w, const Replacement &r, int count) {
	CPU &c = w.cpu();
	byte patch[16];
	uint32 args[16];
	for (int i = 0; i < count; i++)
		args[i] = w.arg(i);
	memcpy(patch, c.pointer(r.address, 16), 16);
	memcpy(c.pointer(r.address, 16), r.code, 16);
	const uint32 result = c.call(r.address, args, count, c._r[CPU::kECX]);
	memcpy(c.pointer(r.address, 16), patch, 16);
	return result;
}

static void report(Replacement &r, bool same) {
	r.checks++;
	if (!same)
		r.differences++;
	if (!same || r.checks % (r.args == 4 ? 2000 : 200) == 1 || &r == &sReplacements[5])
		debug(1, "check %s: %u of %u differ", r.name, r.differences, r.checks);
}

static uint32 checkTransform(Windows &w) {
	CPU &c = w.cpu();
	const uint32 n = w.arg(2) * 48, to = w.arg(0);
	Common::Array<byte> before, mine;
	before.resize(n);
	mine.resize(n);
	memcpy(&before[0], c.pointer(to, n), n);
	transform(w);
	memcpy(&mine[0], c.pointer(to, n), n);
	memcpy(c.pointer(to, n), &before[0], n);
	original(w, sReplacements[0], 5);
	report(sReplacements[0], !memcmp(&mine[0], c.pointer(to, n), n));
	return 0;
}

static uint32 checkBox(Windows &w) {
	const uint32 mine = boxInView(w), result = original(w, sReplacements[1], 6);
	report(sReplacements[1], mine == result);
	return result;
}

static uint32 checkUnpack(Windows &w) {
	Host::File *f = (w.arg(6) & 0xffff) ? nullptr : dynamic_cast<Host::File *>(w.object(w.arg(0)));
	const uint32 position = f ? f->position : 0;
	CPU &c = w.cpu();
	// Other threads run too, so not all of the memory.
	const uint32 areas[][2] = {
		{w.arg(2), 0x100000}, {w.arg(4), 0x6000}, {0x5697e8, 0x58}, {0x56b840, 4}, {w.arg(3), f ? 0x2002u : 0u}
	};
	Common::Array<byte> before[ARRAYSIZE(areas)], after[ARRAYSIZE(areas)];
	for (int k = 0; k < ARRAYSIZE(areas); k++)
		if (areas[k][1])
			before[k] = Common::Array<byte>(c.pointer(areas[k][0], areas[k][1]), areas[k][1]);
	const uint32 mine = unpack(w);
	for (int k = 0; k < ARRAYSIZE(areas); k++) {
		if (areas[k][1]) {
			after[k] = Common::Array<byte>(c.pointer(areas[k][0], areas[k][1]), areas[k][1]);
			memcpy(c.pointer(areas[k][0], areas[k][1]), &before[k][0], areas[k][1]);
		}
	}
	if (f)
		f->position = position;
	const uint32 result = original(w, sReplacements[2], 9);
	uint32 d = 0;
	for (int k = 0; k < ARRAYSIZE(areas); k++)
		for (uint32 i = 0; i < (k ? areas[k][1] : result + 64); i++)
			if (after[k][i] != c.read8(areas[k][0] + i) && d++ < 20)
				debug(1, "check unpack: %08x is %02x, not %02x", areas[k][0] + i, after[k][i], c.read8(areas[k][0] + i));
	if (d)
		debug(1, "check unpack: %u bytes differ, %u and %u bytes; %d %d %08x %08x %08x %08x %d %d", d, mine, result, w.arg(0), w.arg(1), w.arg(2), w.arg(3), w.arg(4), w.arg(5), w.arg(6), w.arg(8));
	report(sReplacements[2], mine == result && !d);
	return result;
}

/** The list that a walk makes, compared. */
static uint32 checkWalk(Windows &w) {
	CPU &c = w.cpu();
	const uint32 self = c._r[CPU::kECX], at = self + 0x84, start = c.read32(at);
	walkRoom(w);
	const uint32 end = c.read32(at);
	Common::Array<byte> mine;
	if (end != start)
		mine = Common::Array<byte>(c.pointer(start, end - start), end - start);
	c.write32(at, start);
	c._r[CPU::kECX] = self;
	const uint32 result = original(w, sReplacements[6], 2);
	report(sReplacements[6], c.read32(at) == end && (end == start || !memcmp(&mine[0], c.pointer(start, end - start), end - start)));
	return result;
}

static uint32 checkSplit(Windows &w) {
	CPU &c = w.cpu();
	const uint32 polygon = w.arg(0), first = w.arg(2), second = w.arg(3);
	const int side = sideOf(c, c._r[CPU::kECX], polygon, w.arg(1));
	const uint32 result = original(w, sReplacements[7], 4);
	const bool one = c.read32(first) && !c.read32(second), two = !c.read32(first) && c.read32(second);
	report(sReplacements[7], side == 1 ? one && c.read32(first) == polygon : side == 2 ? two && c.read32(second) == polygon : !one && !two);
	return result;
}

/** Cuts a polygon in two, or tells where it is. The program does it when there is something to cut. */
static uint32 split(Windows &w) {
	CPU &c = w.cpu();
	const uint32 polygon = w.arg(0);
	const int side = sideOf(c, c._r[CPU::kECX], polygon, w.arg(1));
	if (!side)
		return original(w, sReplacements[7], 4);
	c.write32(w.arg(2), side == 1 ? polygon : 0);
	c.write32(w.arg(3), side == 2 ? polygon : 0);
	return c._r[CPU::kEAX];
}

/** The points and polygons that a function makes, compared. */
static uint32 checkDrawer(Windows &w, Replacement &r, Native native, int args) {
	CPU &c = w.cpu();
	const uint32 d = c._r[CPU::kECX];
	const uint32 p0 = c.read32(d + kScreenPoints), n0 = c.read32(d + kPolygons), points = c.read32(d + kPoints);
	const uint32 list = c.read32(d + kScreenPointList) + p0 * 32, starts = c.read32(d + kPolygonStarts) + n0 * 4;
	const uint32 counts = c.read32(d + kPolygonCounts) + n0 * 4, polygons = c.read32(d + kPolygonList) + n0 * 4;
	uint32 n = 0;
	if (native == drawObject)
		n = c.read32(w.arg(0)) + MAX<int32>(0, c.read32(w.arg(0) + 0x34));
	uint32 areas[][2] = {{d, kDrawerSize}, {list, 0x40000}, {starts, 0x2000}, {counts, 0x2000}, {polygons, 0x2000}, {points, n * 48}};
	Common::Array<byte> before[ARRAYSIZE(areas)], after[ARRAYSIZE(areas)];
	for (int k = 0; k < ARRAYSIZE(areas); k++)
		if (areas[k][1])
			before[k] = Common::Array<byte>(c.pointer(areas[k][0], areas[k][1]), areas[k][1]);
	native(w);
	// Only what it has written.
	areas[1][1] = (c.read32(d + kScreenPoints) - p0) * 32;
	areas[2][1] = areas[3][1] = areas[4][1] = (c.read32(d + kPolygons) - n0) * 4;
	for (int k = 0; k < ARRAYSIZE(areas); k++)
		if (areas[k][1])
			after[k] = Common::Array<byte>(c.pointer(areas[k][0], areas[k][1]), areas[k][1]);
	for (int k = 0; k < ARRAYSIZE(areas); k++)
		if (areas[k][1])
			memcpy(c.pointer(areas[k][0], areas[k][1]), &before[k][0], areas[k][1]);
	const uint32 result = original(w, r, args);
	bool same = true;
	for (int k = 0; k < ARRAYSIZE(areas); k++) {
		const bool ok = !areas[k][1] || !memcmp(&after[k][0], c.pointer(areas[k][0], areas[k][1]), areas[k][1]);
		if (!ok && r.differences < 5)
			for (uint32 i = 0; i < areas[k][1]; i += 4)
				if (READ_LE_UINT32(&after[k][i]) != c.read32(areas[k][0] + i)) {
					debug(1, "check %s: area %d of %x at %x: %08x, not %08x", r.name, k, areas[k][1], i, READ_LE_UINT32(&after[k][i]), c.read32(areas[k][0] + i));
					break;
				}
		same = same && ok;
	}
	report(r, same);
	return result;
}

static uint32 checkProjectNumbered(Windows &w) { return checkDrawer(w, sReplacements[3], projectNumbered, 5); }
static uint32 checkProjectAll(Windows &w) { return checkDrawer(w, sReplacements[4], projectAll, 4); }
static uint32 checkDraw(Windows &w) { return checkDrawer(w, sReplacements[5], drawObject, 3); }

void installNative(Windows &w) {
	if (ConfMan.hasKey("tex_native") && !ConfMan.getBool("tex_native"))
		return;
	const bool check = ConfMan.hasKey("tex_check_native");
	for (int i = 0; i < ARRAYSIZE(sReplacements); i++) {
		Replacement &r = sReplacements[i];
		memcpy(r.code, w.cpu().pointer(r.address, 16), 16);
		if (r.code[0] != 0x55 || r.code[1] != 0x8b || r.code[2] != 0xec)
			error("This is another version of OVERSEER.EXE");
		w.replace(r.address, r.name, r.args, check ? r.check : r.native);
	}
}

} // End of namespace TexMurphy
