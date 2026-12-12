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

#ifndef XFILES_FRONT_LIGHT_H
#define XFILES_FRONT_LIGHT_H

#include "xfiles/media/pict.h"
#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `front/light.rs`: the View tint (SetLBoxTint), the night-vision goggles and the flashlight beam
 * (H1040–H1044). `Session::lighting` is declared in front.h and implemented in light.cpp.
 *
 * Decode (static, XFiles.exe; addresses and object layout in RE_NOTES H1040–H1044, H1772, H1773):
 * - The renderer holds a small set of tint slots and the slot in use. SetLBoxTint(r, g, b) (FUN_00517ea0) fills slot
 *   0, ClearLBoxTint empties it. The tint multiplies the View's movies per channel by colour / 255 — **confirmed
 *   post-hoc** (C-BX1): `traces/fo-132.jsonl.shots/k05.png` (SetLBoxTint(50, 50, 50) at 69.87) = the port's untinted
 *   View 0x1994 × 0.195 (rms 0.3 per channel).
 * - Night vision (held type 4): its state change switches the renderer to slot 1 = RGB(0, 150, 100) (a static
 *   initialiser) and adds the scene's media to the tinted list; its Activation shows AssetRef **0x87bf** (fixed at
 *   startup) = x.pff #243 "nightvisiongogmask", 600×241, blue = transparent, over the View. **Confirmed post-hoc**
 *   (C-BX2) by `traces/fo-080.jsonl.shots/k02.png` vs `k01.png`: View × (0, 150, 100) / 255 (fit G 0.584, B 0.389,
 *   R 0) and the HUD picture.
 * - Flashlight (held type 3): its Activation shows AssetRef **0x87b9** (fixed at startup) = x.pff #241
 *   "flashlightmask", 243×240 grey, centred on the pointer and re-placed on every pointer move. Size by
 *   Pref_cFlashlightBeam (var 0x3de) and SetFLightProps' c1: c1 ≠ 'O': 'M' × 0.72, 'S' × 0.45, else (W) unscaled;
 *   c1 = 'O': 'M' / 'W' × 0.6, 'S' × 0.45; an odd width gets +1 in both. Brightness index by
 *   Pref_cFlashlightBrightness (var 0x3dd) and c2: grey 0x50 / 0x80 / 0xa0 / 200 / 0xdc. Light mode (n ≠ 2): the beam
 *   is blended over the View — **confirmed post-hoc** (C-BX3) by `traces/fo-079.jsonl.shots/k03.png` vs `fo-080
 *   k01.png` (no SetFLightProps in that session → index 1 = 0x80, beam 'W' unscaled): out = dst + 0.124·(mask − dst),
 *   top-left = pointer − (121, 120), clipped to the View band, over the dialogue box too (rms 2.9). HYPOTHESIS H1043
 *   (dark mode, n = 2, not traced): no blend filter is attached in dark mode; the beam shows the untinted View through
 *   the mask (out = tinted + mask'·(untinted − tinted)).
 * - Binoculars (held type 1, a subclass of the flashlight; H1772, static, NOT traced): AssetRef **0x87c1** (fixed at
 *   startup) = x.pff #244 "binocularmask", 600×275 grey. What it does depends on the View's binocular kind at the
 *   selection (OnBinocClick, FUN_0051bc70's kind): only kind 0 (a View without a binocular special) builds the mask
 *   (the flashlight's placement with the band rect (20, 90, 620, 330), so centred on the pointer like C-BX3's beam)
 *   with a blend filter (mode 2 — not decoded; the port multiplies the band by mask / 255 under the mask, the rest of
 *   the band unchanged); kind 1 hides it, kind 2 (the railyard pair, H1420: the movie shows the binocular view itself,
 *   C230's shot) builds none.
 * - Camera (held type 2, the goggles' base class; H1773): when the View has no camera special at the selection its
 *   Activation shows AssetRef **0x87bd** = x.pff #242 "moveableviewfinder", 320×241, blue transparent, and builds
 *   Camera.amv 0x87bb / DeadShtr.amv 0xdf10; every pointer move draws the exposures left, 24 − the photos, in a 25×25
 *   box at (3, 5) of the viewfinder. **Confirmed post-hoc** by `traces/fo-127.jsonl.shots/k14.png` (during the NSA
 *   video 0x5bbe, 115.145–119.925, pointer at the camera icon (211, 440)): the viewfinder's white frame at (51, 320) =
 *   pointer − (160, 120), clipped to the band, the counter red (255, 0, 0) at (+4, +8) — the viewfinder lies over a
 *   playing video.
 * - Neither tool class overrides the inventory objects' hit test: hotspots are not gated by the beam or the goggles
 *   (H1044, static).
 *
 * File-local in light.cpp: `BLEND_AT_0X80` (0.124: light-mode blend weight measured at grey 0x80, C-BX3; other greys
 * scale linearly, H1042), `BAND` (the View band (x1, y1, x2, y2) = (MOVIE_X, MOVIE_Y, MOVIE_X + FRAME_W, MOVIE_Y +
 * FRAME_H), exclusive).
 */

/** AssetRef of the flashlight's beam mask (fixed at startup, C-BX3) */
const uint32 FLASHLIGHT_MASK = 0x87b9;
/** AssetRef of the night-vision goggles' HUD (fixed at startup, C-BX2) */
const uint32 NIGHT_VISION_HUD = 0x87bf;
/** the renderer's tint slot 1 used while the goggles are held (C-BX2) */
const Arr<byte, 3> NIGHT_VISION_TINT = {0, 150, 100};
/** held-object types (H171) */
const byte HELD_FLASHLIGHT = 3;
const byte HELD_NIGHT_VISION = 4;
const byte HELD_BINOCULARS = 1;
const byte HELD_CAMERA = 2;
/** AssetRef of the binoculars' mask (H1772) and of the camera's viewfinder (H1773) */
const uint32 BINOCULAR_MASK = 0x87c1;
const uint32 VIEWFINDER = 0x87bd;
/** the camera holds 24 photos (the viewfinder's counter shows 24 − taken) */
const uint32 CAMERA_EXPOSURES = 24;
/** the counter's place in the viewfinder (H1773) and its colour (fo-127 k14) */
const Tup2<int32, int32> COUNTER_AT(3, 5);
const Arr<byte, 3> COUNTER_RGB = {255, 0, 0};
/** Pref_cFlashlightBrightness (M / B / D) and Pref_cFlashlightBeam (M / W / S) */
const uint32 VAR_FLASH_BRIGHTNESS = 0x3dd;
const uint32 VAR_FLASH_BEAM = 0x3de;

/** The flashlight beam at the pointer: (pointer, scale, dark mode, brightness index 0..4) */
struct Beam {
	Tup2<int32, int32> at;
	float scale;
	bool dark;
	uint level;
	Beam() : scale(0.0f), dark(false), level(0) {}
	bool operator==(const Beam &o) const { return at == o.at && scale == o.scale && dark == o.dark && level == o.level; }
};

/** The View band's lighting for this frame. */
struct Lighting {
	/** per-channel multiplier of the View's content (colour / 255) */
	Opt<Arr<byte, 3> > tint;
	bool nightVision;
	/** the flashlight beam at the pointer */
	Opt<Beam> beam;
	/** H1772: the binoculars' mask centred on this point */
	Opt<Tup2<int32, int32> > binoc;
	/** H1773: the camera's viewfinder centred on this point, with the exposures left */
	Opt<Tup2<Tup2<int32, int32>, uint32> > viewfinder;
	Lighting() : nightVision(false) {}
	bool operator==(const Lighting &o) const {
		return tint == o.tint && nightVision == o.nightVision && beam == o.beam && binoc == o.binoc &&
		       viewfinder == o.viewfinder;
	}
};

/** The beam's scale by Pref_cFlashlightBeam and c1 ('O') (FUN_004d8300). */
float beamScale(byte beamPref, bool c1O);
/** The brightness index (0..4) by SetFLightProps' c2 and Pref_cFlashlightBrightness (FUN_004d7e80). */
uint beamLevel(byte c2, byte brightPref);

/** The light-mode grey of each brightness index (a grey colour v, v, v per index). */
const Arr<byte, 5> LEVEL_GREY = {0x50, 0x80, 0xa0, 200, 0xdc};

/** Copy of the View band (for the dark-mode beam). */
Bytes bandCopy(const Bytes &fb);
/** Multiply the View band by `c` / 255 per channel (H1040). */
void tintBand(Bytes &fb, Arr<byte, 3> c);
/** The mask scaled (nearest neighbour; the engine's scaler is not decoded): (width, height, grey). */
Tup3<uint, uint, Bytes> scaledMask(const Picture &p, float scale);
/** Draw the beam over the View band. Light mode: dst + k·(mask − dst), k = 0.124 · grey / 0x80 (C-BX3 / H1042). Dark
 * mode (H1043): tinted + m·(untinted − tinted), m = mask / 255 × the level's factor. `untinted`: nullptr = None. */
void drawBeam(Bytes &fb, const Beam &b, const Picture &mask, const Bytes *untinted);
/** H1772: the binoculars' mask (grey) centred on `at`, multiplying the band under it by grey / 255 (clipped to the
 * band). */
void drawBinoc(Bytes &fb, Tup2<int32, int32> at, const Picture &mask);
/** H1773: the camera's viewfinder centred on `at` (blue transparent, clipped to the band) and the exposures left. */
void drawViewfinder(Bytes &fb, Tup2<int32, int32> at, uint32 left, const Picture &vf);

} // End of namespace XFiles

#endif
