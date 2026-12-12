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

#include "texmurphy/host/windows.h"

#include "common/debug.h"
#include "common/system.h"
#include "common/textconsole.h"

// DDRAW: pictures in the memory of the program, without any hardware.

namespace TexMurphy {
namespace Host {

#define API(name, args) {#name, args, [](Windows &w) -> uint32
#define NOTHING(name, args, result) {#name, args, [](Windows &) -> uint32 { return result; }}
#define MISSING(name, args) {#name, args, nullptr}

static const uint32 kNoInterface = 0x80004002;
static const uint32 kNotFound = 0x887600ff;
static const uint32 kInvalidParams = 0x80070057;

static const uint32 kCapsSystem = 0x800;
static const uint32 kCapsVideo = 0x4000;
static const uint32 kCapsPrimary = 0x200;

static const uint32 kBltFill = 0x400;
static const uint32 kBltKeySource = 0x8000;
static const uint32 kBltKeyOverride = 0x10000;
static const uint32 kBltWait = 0x1000000;
static const uint32 kBltAsync = 0x200;

class Surface : public Object {
public:
	Picture p;
	uint32 caps, attached, clipper, palette;
	uint32 key[4][2]; ///< by the flags of SetColorKey: 1 2 4 8
	bool hasKey[4];
	uint32 bits[4];
	int references;
};

static Surface *surface(Windows &w, uint32 interface) {
	Surface *s = interface ? dynamic_cast<Surface *>(w.object(w.cpu().read32(interface + 4))) : nullptr;
	if (!s)
		w.unknown("not a surface");
	return s;
}

static uint32 addRef(Windows &w) {
	const uint32 a = w.arg(0) + 8;
	w.cpu().write32(a, w.cpu().read32(a) + 1);
	return w.cpu().read32(a);
}

static uint32 release(Windows &w) {
	const uint32 a = w.arg(0) + 8;
	if (w.cpu().read32(a))
		w.cpu().write32(a, w.cpu().read32(a) - 1);
	return w.cpu().read32(a);
}

static void describe(Windows &w, const Surface &s, uint32 to, uint32 pixels) {
	CPU &c = w.cpu();
	memset(c.pointer(to + 4, 0x68), 0, 0x68);
	c.write32(to + 4, 0x100f | (pixels ? 0x800 : 0));
	c.write32(to + 8, s.p.h);
	c.write32(to + 12, s.p.w);
	c.write32(to + 16, s.p.pitch);
	c.write32(to + 0x24, pixels);
	c.write32(to + 0x48, 32);
	c.write32(to + 0x4c, s.p.depth == 8 ? 0x60 : 0x40);
	c.write32(to + 0x54, s.p.depth);
	for (int i = 0; i < 4; i++)
		c.write32(to + 0x58 + i * 4, s.bits[i]);
	c.write32(to + 0x68, s.caps);
}

struct Box {
	int x0, y0, x1, y1;
};

static Box box(Windows &w, uint32 rect, const Surface &s) {
	Box b = {0, 0, s.p.w, s.p.h};
	if (rect) {
		b.x0 = (int32)w.cpu().read32(rect);
		b.y0 = (int32)w.cpu().read32(rect + 4);
		b.x1 = (int32)w.cpu().read32(rect + 8);
		b.y1 = (int32)w.cpu().read32(rect + 12);
	}
	return b;
}

static bool inside(const Box &b, const Surface &s) {
	return b.x0 >= 0 && b.y0 >= 0 && b.x1 <= s.p.w && b.y1 <= s.p.h && b.x0 < b.x1 && b.y0 < b.y1;
}

static uint32 getPixel(const byte *p, int depth) {
	return depth == 8 ? *p : depth == 16 ? READ_LE_UINT16(p) : READ_LE_UINT32(p);
}

static void setPixel(byte *p, int depth, uint32 v) {
	if (depth == 8)
		*p = v;
	else if (depth == 16)
		WRITE_LE_UINT16(p, v);
	else
		WRITE_LE_UINT32(p, v);
}

static uint32 copy(Windows &w, Surface &d, const Box &to, const Surface &s, const Box &from, bool hasKey, uint32 low, uint32 high) {
	if (!inside(to, d) || !inside(from, s))
		return 0x88760096; // invalid rectangle
	if (d.p.depth != s.p.depth)
		w.unknown("copy with another depth");
	const int bytes = d.p.depth / 8, dw = to.x1 - to.x0, dh = to.y1 - to.y0, sw = from.x1 - from.x0, sh = from.y1 - from.y0;
	byte *dst = w.cpu().pointer(d.p.pixels, d.p.pitch * d.p.h);
	byte *src = w.cpu().pointer(s.p.pixels, s.p.pitch * s.p.h);
	for (int y = 0; y < dh; y++) {
		byte *o = dst + (to.y0 + y) * d.p.pitch + to.x0 * bytes;
		const byte *i = src + (from.y0 + y * sh / dh) * s.p.pitch + from.x0 * bytes;
		if (!hasKey && dw == sw) {
			memmove(o, i, dw * bytes);
			continue;
		}
		for (int x = 0; x < dw; x++) {
			const uint32 v = getPixel(i + (x * sw / dw) * bytes, s.p.depth);
			if (!hasKey || v < low || v > high)
				setPixel(o + x * bytes, d.p.depth, v);
		}
	}
	return 0;
}

static void changed(Windows &w, const Surface &s) {
	if (s.p.pixels == w.primary().pixels)
		w.touch();
}

static const Api kSurface[] = {
	API(QueryInterface, 3) {
		w.cpu().write32(w.arg(2), 0);
		return (uint32)kNoInterface;
	}},
	{"AddRef", 1, addRef},
	{"Release", 1, release},
	NOTHING(AddAttachedSurface, 2, 0),
	MISSING(AddOverlayDirtyRect, 2),
	API(Blt, 6) {
		Surface &d = *surface(w, w.arg(0));
		const uint32 flags = w.arg(4);
		const Box to = box(w, w.arg(1), d);
		if (flags & ~(kBltFill | kBltKeySource | kBltWait | kBltAsync))
			w.unknown(Common::String::format("Blt %08x", flags).c_str());
		if (flags & kBltFill) {
			if (!inside(to, d))
				return 0x88760096;
			const uint32 v = w.cpu().read32(w.arg(5) + 0x50);
			byte *p = w.cpu().pointer(d.p.pixels, d.p.pitch * d.p.h);
			for (int y = to.y0; y < to.y1; y++)
				for (int x = to.x0; x < to.x1; x++)
					setPixel(p + y * d.p.pitch + x * (d.p.depth / 8), d.p.depth, v);
		} else {
			const Surface &s = *surface(w, w.arg(2));
			const uint32 r = copy(w, d, to, s, box(w, w.arg(3), s), (flags & kBltKeySource) && s.hasKey[3], s.key[3][0], s.key[3][1]);
			if (r)
				return r;
		}
		changed(w, d);
		return 0;
	}},
	MISSING(BltBatch, 4),
	API(BltFast, 6) {
		Surface &d = *surface(w, w.arg(0));
		const Surface &s = *surface(w, w.arg(3));
		const Box from = box(w, w.arg(4), s);
		Box to;
		to.x0 = w.arg(1);
		to.y0 = w.arg(2);
		to.x1 = to.x0 + from.x1 - from.x0;
		to.y1 = to.y0 + from.y1 - from.y0;
		const uint32 r = copy(w, d, to, s, from, (w.arg(5) & 1) && s.hasKey[3], s.key[3][0], s.key[3][1]);
		if (!r)
			changed(w, d);
		return r;
	}},
	MISSING(DeleteAttachedSurface, 3),
	MISSING(EnumAttachedSurfaces, 3),
	MISSING(EnumOverlayZOrders, 4),
	API(Flip, 3) {
		Surface &s = *surface(w, w.arg(0));
		if (!s.attached)
			w.unknown("Flip without a second surface");
		Surface &b = *surface(w, s.attached);
		SWAP(s.p.pixels, b.p.pixels);
		w.setPrimary(s.p);
		w.touch();
		w._flips++;
		w._flipped = true;
		w._lastFlip = w.now();
		return 0;
	}},
	API(GetAttachedSurface, 3) {
		Surface &s = *surface(w, w.arg(0));
		w.cpu().write32(w.arg(2), s.attached);
		return s.attached ? 0 : kNotFound;
	}},
	NOTHING(GetBltStatus, 2, 0),
	API(GetCaps, 2) {
		w.cpu().write32(w.arg(1), surface(w, w.arg(0))->caps);
		return 0;
	}},
	MISSING(GetClipper, 2),
	API(GetColorKey, 3) {
		const Surface &s = *surface(w, w.arg(0));
		for (int i = 0; i < 4; i++) {
			if (w.arg(1) == (1u << i)) {
				if (!s.hasKey[i])
					return 0x887600d7;
				w.cpu().write32(w.arg(2), s.key[i][0]);
				w.cpu().write32(w.arg(2) + 4, s.key[i][1]);
			}
		}
		return 0;
	}},
	MISSING(GetDC, 2),
	NOTHING(GetFlipStatus, 2, 0),
	MISSING(GetOverlayPosition, 3),
	MISSING(GetPalette, 2),
	API(GetPixelFormat, 2) {
		Surface &s = *surface(w, w.arg(0));
		const uint32 d = w.allocate(0x6c);
		describe(w, s, d, 0);
		memcpy(w.cpu().pointer(w.arg(1), 32), w.cpu().pointer(d + 0x48, 32), 32);
		w.release(d);
		return 0;
	}},
	API(GetSurfaceDesc, 2) {
		describe(w, *surface(w, w.arg(0)), w.arg(1), 0);
		return 0;
	}},
	MISSING(Initialize, 3),
	NOTHING(IsLost, 1, 0),
	API(Lock, 5) {
		Surface &s = *surface(w, w.arg(0));
		const Box b = box(w, w.arg(1), s);
		if (!inside(b, s))
			return (uint32)kInvalidParams;
		describe(w, s, w.arg(2), s.p.pixels + b.y0 * s.p.pitch + b.x0 * (s.p.depth / 8));
		return 0;
	}},
	MISSING(ReleaseDC, 2),
	NOTHING(Restore, 1, 0),
	API(SetClipper, 2) {
		surface(w, w.arg(0))->clipper = w.arg(1);
		return 0;
	}},
	API(SetColorKey, 3) {
		Surface &s = *surface(w, w.arg(0));
		for (int i = 0; i < 4; i++) {
			if (!(w.arg(1) & (1u << i)))
				continue;
			s.hasKey[i] = w.arg(2) != 0;
			if (w.arg(2)) {
				s.key[i][0] = w.cpu().read32(w.arg(2));
				s.key[i][1] = MAX(s.key[i][0], w.cpu().read32(w.arg(2) + 4));
			}
		}
		return 0;
	}},
	MISSING(SetOverlayPosition, 3),
	API(SetPalette, 2) {
		surface(w, w.arg(0))->palette = w.arg(1);
		return 0;
	}},
	API(Unlock, 2) {
		changed(w, *surface(w, w.arg(0)));
		return 0;
	}},
	MISSING(UpdateOverlay, 6),
	MISSING(UpdateOverlayDisplay, 2),
	MISSING(UpdateOverlayZOrder, 3)
};

static const Api kClipper[] = {
	MISSING(QueryInterface, 3),
	{"AddRef", 1, addRef},
	{"Release", 1, release},
	MISSING(GetClipList, 4),
	MISSING(GetHWnd, 2),
	NOTHING(Initialize, 3, 0),
	MISSING(IsClipListChanged, 2),
	NOTHING(SetClipList, 3, 0),
	NOTHING(SetHWnd, 3, 0)
};

static uint32 newSurface(Windows &w, int width, int height, int depth, uint32 caps) {
	Surface *s = new Surface();
	s->p.w = width;
	s->p.h = height;
	s->p.depth = depth;
	s->p.pitch = (width * depth / 8 + 7) & ~7;
	s->p.pixels = w.allocate(s->p.pitch * height + 64);
	s->caps = caps;
	s->attached = s->clipper = s->palette = 0;
	s->references = 1;
	memset(s->key, 0, sizeof(s->key));
	memset(s->hasKey, 0, sizeof(s->hasKey));
	static const uint32 bits16[4] = {0xf800, 0x7e0, 0x1f, 0}, bits32[4] = {0xff0000, 0xff00, 0xff, 0}, none[4] = {0, 0, 0, 0};
	memcpy(s->bits, depth == 8 ? none : depth == 16 ? bits16 : bits32, sizeof(s->bits));
	return w.newInterface(kSurface, API_COUNT(kSurface), w.addObject(s));
}

static uint32 createSurface(Windows &w) {
	CPU &c = w.cpu();
	const uint32 d = w.arg(1), flags = c.read32(d + 4);
	uint32 caps = c.read32(d + 0x68);
	int width = w._screenW, height = w._screenH, depth = w._screenDepth;
	if (!(caps & kCapsPrimary)) {
		if (!(flags & 2) || !(flags & 4))
			w.unknown("a surface without a size");
		width = c.read32(d + 12);
		height = c.read32(d + 8);
		if (flags & 0x1000) {
			if (!(c.read32(d + 0x4c) & 0x60))
				w.unknown("a surface with another format");
			depth = c.read32(d + 0x54);
		}
	}
	if (caps & 0x20000)
		w.unknown("a Z buffer");
	if (!(caps & kCapsSystem))
		caps |= kCapsVideo;
	const uint32 i = newSurface(w, width, height, depth, caps);
	debug(2, "surface %08x: %dx%dx%d caps %x", i, width, height, depth, caps);
	Surface *s = surface(w, i);
	if (caps & kCapsPrimary) {
		s->caps |= 0x10000000;
		w.setPrimary(s->p);
		w._primarySurface = i;
		w.touch();
		if ((flags & 0x20) && c.read32(d + 0x14)) {
			s->caps |= 0x20;
			s->attached = newSurface(w, width, height, depth, 0x4 | 0x8 | 0x10 | kCapsVideo);
		}
	}
	c.write32(w.arg(2), i);
	return 0;
}

static uint32 enumModes(Windows &w) {
	static const int modes[][3] = {{640, 480, 8}, {800, 600, 8}, {1024, 768, 8}, {640, 480, 16}, {800, 600, 16}, {1024, 768, 16},
			{640, 480, 32}, {800, 600, 32}, {1024, 768, 32}};
	const uint32 context = w.arg(3), proc = w.arg(4), d = w.allocate(0x6c);
	for (int i = 0; i < ARRAYSIZE(modes); i++) {
		Surface s;
		memset(&s.p, 0, sizeof(s.p));
		s.p.w = modes[i][0];
		s.p.h = modes[i][1];
		s.p.depth = modes[i][2];
		s.p.pitch = s.p.w * s.p.depth / 8;
		static const uint32 bits16[4] = {0xf800, 0x7e0, 0x1f, 0}, bits32[4] = {0xff0000, 0xff00, 0xff, 0}, none[4] = {0, 0, 0, 0};
		memcpy(s.bits, s.p.depth == 8 ? none : s.p.depth == 16 ? bits16 : bits32, sizeof(s.bits));
		s.caps = 0;
		w.cpu().write32(d, 0x6c);
		describe(w, s, d, 0);
		const uint32 args[2] = {d, context};
		if (!w.cpu().call(proc, args, 2))
			break;
	}
	w.release(d);
	return 0;
}

static uint32 getCaps(Windows &w) {
	for (int i = 1; i < 3; i++) {
		const uint32 a = w.arg(i);
		if (!a)
			continue;
		const uint32 n = w.cpu().read32(a);
		memset(w.cpu().pointer(a + 4, n - 4), 0, n - 4);
		w.cpu().write32(a + 4, 0x40 | 0x200 | 0x400000 | 0x4000000); // copy, stretch, color keys, fill
		w.cpu().write32(a + 0x3c, 0x800000);
		w.cpu().write32(a + 0x40, 0x800000);
	}
	return 0;
}

static uint32 setMode(Windows &w) {
	w.setMode(w.arg(1), w.arg(2), w.arg(3));
	return 0;
}

static uint32 getGDISurface(Windows &w) {
	w.cpu().write32(w.arg(1), w._primarySurface);
	return w._primarySurface ? 0 : kNotFound;
}

static uint32 queryDraw(Windows &w);

#define DRAW(modeArgs) \
	{"QueryInterface", 3, queryDraw}, \
	{"AddRef", 1, addRef}, \
	{"Release", 1, release}, \
	NOTHING(Compact, 1, 0), \
	{"CreateClipper", 4, [](Windows &w) -> uint32 { w.cpu().write32(w.arg(2), w.newInterface(kClipper, API_COUNT(kClipper))); return 0; }}, \
	MISSING(CreatePalette, 5), \
	{"CreateSurface", 4, createSurface}, \
	MISSING(DuplicateSurface, 3), \
	{"EnumDisplayModes", 5, enumModes}, \
	MISSING(EnumSurfaces, 5), \
	NOTHING(FlipToGDISurface, 1, 0), \
	{"GetCaps", 3, getCaps}, \
	MISSING(GetDisplayMode, 2), \
	MISSING(GetFourCCCodes, 3), \
{"GetGDISurface", 2, getGDISurface}, \
	MISSING(GetMonitorFrequency, 2), \
	MISSING(GetScanLine, 2), \
	MISSING(GetVerticalBlankStatus, 2), \
	NOTHING(Initialize, 2, 0), \
	NOTHING(RestoreDisplayMode, 1, 0), \
	NOTHING(SetCooperativeLevel, 3, 0), \
	{"SetDisplayMode", modeArgs, setMode}, \
	NOTHING(WaitForVerticalBlank, 3, 0)

static const Api kDraw[] = {DRAW(4)};
static const Api kDraw2[] = {
	DRAW(6),
	API(GetAvailableVidMem, 4) {
		// There is no 3D hardware, so there is no memory for textures (0x1000) and 3D targets (0x2000).
		const uint32 n = w.cpu().read32(w.arg(1)) & 0x3000 ? 0 : 0x800000;
		if (w.arg(2))
			w.cpu().write32(w.arg(2), n);
		if (w.arg(3))
			w.cpu().write32(w.arg(3), n);
		return 0;
	}}
};

static uint32 queryDraw(Windows &w) {
	// IDirectDraw2 is B3A6F3E0.
	const uint32 id = w.cpu().read32(w.arg(1));
	if (id != 0xb3a6f3e0) {
		debug(1, "DirectDraw: interface %08x is not there", id);
		w.cpu().write32(w.arg(2), 0);
		return (uint32)kNoInterface;
	}
	w.cpu().write32(w.arg(2), w.newInterface(kDraw2, API_COUNT(kDraw2)));
	return 0;
}

static const Api kLibrary[] = {
	API(DirectDrawCreate, 3) {
		w.cpu().write32(w.arg(1), w.newInterface(kDraw, API_COUNT(kDraw)));
		return 0;
	}},
	API(DirectDrawEnumerateA, 2) {
		const uint32 proc = w.arg(0), context = w.arg(1), a = w.allocate(128);
		w.setText(a, "Primary Display Driver", 64);
		w.setText(a + 64, "display", 64);
		w.call(proc, 0, a, a + 64, context);
		w.release(a);
		return 0;
	}}
};

void addDraw(Windows &w) {
	w.addLibrary("DDRAW.dll", kLibrary, API_COUNT(kLibrary));
}

} // End of namespace Host
} // End of namespace TexMurphy
