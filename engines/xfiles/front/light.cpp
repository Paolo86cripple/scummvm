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
 * Portions ported from Shiloh (https://github.com/Asterber/shiloh, commit e3dfde0),
 * Copyright (c) 2026 The Shiloh contributors, licensed MIT OR Apache-2.0.
 * See engines/xfiles/SHILOH-LICENSE-MIT.txt. Changed: translated from Rust to C++ for ScummVM.
 */


#include <math.h>

#include "xfiles/front/light.h"
#include "xfiles/front/front.h"
#include "xfiles/front/text.h"
#include "xfiles/media/media.h"
#include "xfiles/world/dbox.h"

namespace XFiles {

namespace {

/** light-mode blend weight measured at grey 0x80 (C-BX3); other greys scale linearly (H1042) */
const float BLEND_AT_0X80 = 0.124f;

/** The View band (x1, y1, x2, y2), exclusive. */
const uint BAND_X1 = (uint)MOVIE_X;
const uint BAND_Y1 = (uint)MOVIE_Y;
const uint BAND_X2 = (uint)MOVIE_X + FRAME_W;
const uint BAND_Y2 = (uint)MOVIE_Y + FRAME_H;

/** Rust `f32::round().clamp(0.0, 255.0) as u8` */
byte roundClampU8(float v) {
	float r = roundf(v);
	if (r != r)
		return 0;
	return (byte)CLIP(r, 0.0f, 255.0f);
}

/** Rust `f32 as usize` (saturating; NaN and negatives -> 0) */
uint f32AsUsize(float f) {
	if (!(f > 0.0f))
		return 0;
	if (f >= 4294967295.0f)
		return 0xffffffffu;
	return (uint)f;
}

} // End of anonymous namespace

float beamScale(byte beamPref, bool c1O) {
	if (!c1O && beamPref == 'M')
		return 0.72f;
	if (beamPref == 'S')
		return 0.45f;
	if (c1O && (beamPref == 'M' || beamPref == 'W'))
		return 0.6f;
	return 1.0f;
}

uint beamLevel(byte c2, byte brightPref) {
	switch (c2) {
	case 0:
		return brightPref == 'B' ? 0 : (brightPref == 'D' ? 2 : 1);
	case 1:
		return brightPref == 'B' ? 1 : (brightPref == 'D' ? 3 : 2);
	case 2:
		return brightPref == 'B' ? 2 : (brightPref == 'D' ? 4 : 3);
	default:
		return 2;
	}
}

Lighting Session::lighting() const {
	const World &w = r.w;
	if (!w.rules.h1040LboxTint)
		return Lighting();
	const Opt<byte> held = w.dev.held;
	const bool nightVision = held == Opt<byte>(HELD_NIGHT_VISION);
	Lighting l;
	l.tint = nightVision ? Opt<Arr<byte, 3> >(NIGHT_VISION_TINT) : w.dev.lboxTint;
	l.nightVision = nightVision;
	if (held == Opt<byte>(HELD_FLASHLIGHT) && mouse.isSome()) {
		const byte n2 = w.dev.flight[0], c1O = w.dev.flight[1], c2 = w.dev.flight[2];
		auto pref = [&w](uint32 v, byte d) -> byte {
			Opt<int32> x = w.vars.get(v);
			return x.isSome() ? (byte)*x : d;
		};
		Beam b;
		b.at = *mouse;
		b.scale = beamScale(pref(VAR_FLASH_BEAM, 'M'), c1O != 0);
		b.dark = n2 != 0;
		b.level = beamLevel(c2, pref(VAR_FLASH_BRIGHTNESS, 'M'));
		l.beam = Opt<Beam>(b);
	}
	auto overlay = [&](byte t) -> Opt<Tup2<int32, int32> > {
		if (held == Opt<byte>(t) && w.dev.heldOverlay)
			return mouse;
		return Opt<Tup2<int32, int32> >();
	};
	l.binoc = overlay(HELD_BINOCULARS);
	Opt<Tup2<int32, int32> > vf = overlay(HELD_CAMERA);
	if (vf.isSome())
		l.viewfinder = Opt<Tup2<Tup2<int32, int32>, uint32> >(
			Tup2<Tup2<int32, int32>, uint32>(*vf, satSub(CAMERA_EXPOSURES, w.pc.camera)));
	return l;
}

Bytes bandCopy(const Bytes &fb) {
	Bytes out;
	out.reserve((BAND_X2 - BAND_X1) * (BAND_Y2 - BAND_Y1) * 3);
	for (uint y = BAND_Y1; y < BAND_Y2; y++) {
		const uint a = (y * (uint)SCREEN_W + BAND_X1) * 3, b = (y * (uint)SCREEN_W + BAND_X2) * 3;
		assert(b <= fb.size());
		for (uint i = a; i < b; i++)
			out.push_back(fb[i]);
	}
	return out;
}

void tintBand(Bytes &fb, Arr<byte, 3> c) {
	for (uint y = BAND_Y1; y < BAND_Y2; y++) {
		const uint a = (y * (uint)SCREEN_W + BAND_X1) * 3, b = (y * (uint)SCREEN_W + BAND_X2) * 3;
		assert(b <= fb.size());
		for (uint p = a; p + 3 <= b; p += 3)
			for (uint i = 0; i < 3; i++)
				fb[p + i] = (byte)(((uint32)fb[p + i] * (uint32)c[i] + 127) / 255);
	}
}

Tup3<uint, uint, Bytes> scaledMask(const Picture &p, float scale) {
	if (scale >= 1.0f) {
		Bytes g;
		for (uint i = 0; i + 3 <= p.rgb.size(); i += 3)
			g.push_back(p.rgb[i]);
		return Tup3<uint, uint, Bytes>(p.width, p.height, g);
	}
	uint w = f32AsUsize((float)p.width * scale);
	uint h = f32AsUsize((float)p.height * scale);
	if (w & 1) {
		w += 1;
		h += 1;
	}
	Bytes out;
	out.reserve(w * h);
	for (uint y = 0; y < h; y++) {
		const uint sy = MIN<uint>(y * p.height / h, p.height - 1);
		for (uint x = 0; x < w; x++) {
			const uint sx = MIN<uint>(x * p.width / w, p.width - 1);
			out.push_back(p.rgb[(sy * p.width + sx) * 3]);
		}
	}
	return Tup3<uint, uint, Bytes>(w, h, out);
}

void drawBeam(Bytes &fb, const Beam &b, const Picture &mask, const Bytes *untinted) {
	const Tup3<uint, uint, Bytes> sm = scaledMask(mask, b.scale);
	const uint mw = sm.first, mh = sm.second;
	const Bytes &m = sm.third;
	const int32 x0 = b.at.first - (int32)mw / 2, y0 = b.at.second - (int32)mh / 2;
	const int32 bx1 = (int32)BAND_X1, by1 = (int32)BAND_Y1, bx2 = (int32)BAND_X2, by2 = (int32)BAND_Y2;
	const float k = BLEND_AT_0X80 * (float)LEVEL_GREY[MIN<uint>(b.level, 4)] / 128.0f;
	// H1043: dark-mode brightness factors (the original changes the mask per level; not decoded)
	static const float DARK_GAIN[5] = {0.6f, 0.8f, 1.0f, 1.2f, 1.4f};
	const float darkGain = DARK_GAIN[MIN<uint>(b.level, 4)];
	for (uint my = 0; my < mh; my++) {
		const int32 sy = y0 + (int32)my;
		if (sy < by1 || sy >= by2)
			continue;
		for (uint mx = 0; mx < mw; mx++) {
			const int32 sx = x0 + (int32)mx;
			if (sx < bx1 || sx >= bx2)
				continue;
			const float g = (float)m[my * mw + mx];
			if (g == 0.0f)
				continue;
			const uint d = ((uint)sy * (uint)SCREEN_W + (uint)sx) * 3;
			assert(d + 3 <= fb.size());
			if (b.dark) {
				if (untinted != nullptr) {
					const Bytes &u = *untinted;
					const uint ui = ((uint)(sy - by1) * FRAME_W + (uint)(sx - bx1)) * 3;
					const float a = MIN(g / 255.0f * darkGain, 1.0f);
					for (uint i = 0; i < 3; i++) {
						const float t = (float)fb[d + i];
						fb[d + i] = roundClampU8(t + a * ((float)u[ui + i] - t));
					}
				}
			} else {
				for (uint i = 0; i < 3; i++) {
					const float t = (float)fb[d + i];
					fb[d + i] = roundClampU8(t + k * (g - t));
				}
			}
		}
	}
}

void drawBinoc(Bytes &fb, Tup2<int32, int32> at, const Picture &mask) {
	const int32 x0 = at.first - (int32)mask.width / 2, y0 = at.second - (int32)mask.height / 2;
	const int32 bx1 = (int32)BAND_X1, by1 = (int32)BAND_Y1, bx2 = (int32)BAND_X2, by2 = (int32)BAND_Y2;
	for (uint my = 0; my < mask.height; my++) {
		const int32 sy = y0 + (int32)my;
		if (sy < by1 || sy >= by2)
			continue;
		for (uint mx = 0; mx < mask.width; mx++) {
			const int32 sx = x0 + (int32)mx;
			if (sx < bx1 || sx >= bx2)
				continue;
			const uint32 g = mask.rgb[(my * mask.width + mx) * 3];
			const uint d = ((uint)sy * (uint)SCREEN_W + (uint)sx) * 3;
			assert(d + 3 <= fb.size());
			for (uint i = d; i < d + 3; i++)
				fb[i] = (byte)(((uint32)fb[i] * g + 127) / 255);
		}
	}
}

void drawViewfinder(Bytes &fb, Tup2<int32, int32> at, uint32 left, const Picture &vf) {
	const int32 x0 = at.first - (int32)vf.width / 2, y0 = at.second - (int32)vf.height / 2;
	const int32 bx1 = (int32)BAND_X1, by1 = (int32)BAND_Y1, bx2 = (int32)BAND_X2, by2 = (int32)BAND_Y2;
	for (uint py = 0; py < vf.height; py++) {
		const int32 sy = y0 + (int32)py;
		if (sy < by1 || sy >= by2)
			continue;
		for (uint px = 0; px < vf.width; px++) {
			const int32 sx = x0 + (int32)px;
			if (sx < bx1 || sx >= bx2)
				continue;
			const uint s = (py * vf.width + px) * 3;
			assert(s + 3 <= vf.rgb.size());
			if (vf.rgb[s] != KEY[0] || vf.rgb[s + 1] != KEY[1] || vf.rgb[s + 2] != KEY[2]) {
				const uint d = ((uint)sy * (uint)SCREEN_W + (uint)sx) * 3;
				assert(d + 3 <= fb.size());
				fb[d] = vf.rgb[s];
				fb[d + 1] = vf.rgb[s + 1];
				fb[d + 2] = vf.rgb[s + 2];
			}
		}
	}
	// the counter (font not decoded: the port's Arial 12), clipped to its 25×25 box and the band
	const TextFace *f = arial12();
	if (f != nullptr) {
		const int32 tx = x0 + COUNTER_AT.first, ty = y0 + COUNTER_AT.second;
		if (ty >= by1 && tx >= bx1)
			f->drawClipRect(fb, tx, ty, Common::String::format("%u", left), COUNTER_RGB, MIN<int32>(tx + 25, bx2),
			                MIN<int32>(ty + 25, by2));
	}
}

} // End of namespace XFiles
