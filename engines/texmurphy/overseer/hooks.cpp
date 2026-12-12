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
#include "texmurphy/overseer/raster.h"

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/textconsole.h"

namespace TexMurphy {

using namespace Overseer;

/** The dialog before the game, which looks for screen savers and old drivers. */
static uint32 startDialog(Host::Windows &) {
	return 1;
}

enum {
	kDrawSlot = 0x52f274,
	kDrawPolygons = 0x4fe6c8,
	kFinishFrame = 0x4ff7be,
	kPump = 0x42ac75,
	kStopDrawing = 0x53ea1c,
	kPolygonsPerPump = 300
};

/** The polygons of a frame, each in front of those before it. */
static void drawPolygons(Host::Windows &w, uint32 self, const uint32 *a, uint16 *buffer, bool pump) {
	Host::CPU &c = w.cpu();
	const uint32 starts = a[1], counts = a[2], polygons = a[3], textures = c.read32(self + 0x190);
	const int n = a[4];
	const byte *memory = c.pointer(0x10000, 1);
	Raster raster(buffer, 640, 480, memory, memory + c.memorySize() - 0x10000);
	Common::Array<ScreenVertex> v;
	for (int i = 0; i < n; i++) {
		if (pump && i % kPolygonsPerPump == kPolygonsPerPump - 1) {
			const uint32 all = 0xffffffff;
			w._drawing = true;
			c.call(kPump, &all, 1, 0);
			w._drawing = false;
			if (c.read32(kStopDrawing))
				return;
		}
		const uint32 t = textures + (int16)c.read16(c.read32(polygons + i * 4) + 6) * 32;
		RasterTexture tex;
		tex.skip = c.read32(t + 24) != 0;
		if (tex.skip)
			continue;
		tex.w = c.read32(t + 8);
		tex.h = c.read32(t + 12);
		tex.transparent = (c.read32(t + 16) & 1) != 0;
		tex.pixels = c.pointer(c.read32(t), 1);
		tex.palette = (const uint16 *)c.pointer(c.read32(t + 4), 512);
		const int count = c.read32(counts + i * 4);
		if (count < 3)
			continue;
		v.resize(count);
		const uint32 from = a[0] + c.read32(starts + i * 4) * 32;
		for (int k = 0; k < count; k++) {
			const byte *p = c.pointer(from + k * 32, 32);
			v[k].x = READ_LE_FLOAT32(p);
			v[k].y = READ_LE_FLOAT32(p + 4);
			v[k].rhw = READ_LE_FLOAT32(p + 12);
			v[k].u = READ_LE_FLOAT32(p + 24);
			v[k].v = READ_LE_FLOAT32(p + 28);
		}
		raster.polygon(&v[0], count, tex);
	}
}

/** The only function of the software renderer that is slow in the interpreter. */
static uint32 draw(Host::Windows &w) {
	Host::CPU &c = w.cpu();
	const uint32 self = c._r[Host::CPU::kECX];
	static int frames = 0;
	static uint32 since = 0;
	if (++frames % 100 == 0) {
		debug(1, "100 pictures in %d ms", w.now() - since);
		since = w.now();
	}
	uint32 a[5];
	for (int i = 0; i < 5; i++)
		a[i] = w.arg(i);
	if ((int32)a[4] > 0) {
		const bool native = ConfMan.getBool("tex_native") || !ConfMan.hasKey("tex_native");
		// It draws every other row in another mode.
		if (c.read32(self + 12) || !native) {
			c.call(kDrawPolygons, a, 5, self);
		} else if (ConfMan.hasKey("tex_check")) {
			const uint32 size = 640 * 480 * 2;
			Common::Array<byte> copy;
			copy.resize(size);
			memcpy(&copy[0], c.pointer(c.read32(self + 0x160), size), size);
			drawPolygons(w, self, a, (uint16 *)&copy[0], false);
			c.call(kDrawPolygons, a, 5, self);
			const byte *o = c.pointer(c.read32(self + 0x160), size);
			int d = 0;
			for (uint32 i = 0; i < size; i += 2)
				d += READ_UINT16(o + i) != READ_UINT16(&copy[i]);
			debug(1, "check draw: %d polygons, %d pixels differ", a[4], d);
		} else {
			drawPolygons(w, self, a, (uint16 *)c.pointer(c.read32(self + 0x160), 640 * 480 * 2), true);
		}
		if (c.read32(kStopDrawing))
			return 0;
	}
	return c.call(kFinishFrame, nullptr, 0, self);
}

void installOverseerHooks(Host::Windows &w) {
	Host::CPU &c = w.cpu();
	installNative(w);
	w.replace(0x465200, "start dialog", -1, startDialog);
	// Through its table, so that the original can still be called to check this.
	c.write32(kDrawSlot, w.makeFunction("draw", 5, draw));

	// The 32-bit modes are for hardware that draws with that depth; the software
	// renderer needs 16 bits. Each mode is: push depth, push height.
	int changed = 0;
	for (uint32 a = 0x4631d5; a < 0x4631d5 + 0x380; a++) {
		if (c.read8(a) == 0x6a && c.read8(a + 1) == 0x20 && c.read8(a + 2) == 0x68) {
			c.write8(a + 1, 0x10);
			changed++;
		}
	}
	if (changed == 0)
		error("This is another version of OVERSEER.EXE");
}

} // End of namespace TexMurphy
