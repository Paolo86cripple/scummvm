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

#ifndef XFILES_FRONT_PAD_H
#define XFILES_FRONT_PAD_H

#include "xfiles/front/host.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Session;
class Settings;

/**
 * Port of Shiloh `front/pad.rs`: game controller support (a port feature: the original has none) — one model for both
 * fronts (Shiloh: the SDL window's GameController, the browser's Gamepad API; here ScummVM's joystick events). The pad
 * only makes the input the mouse and the keys already make: a pointer move, a left / right button down / up at the
 * pointer, Esc, F1, F10 (PadOut); the host feeds those through its own mouse / key paths, so the game sees nothing new
 * (headless runs, traces and the e2e never use it).
 *
 * HYPOTHESIS H2410 (port choice, comfort — no original behaviour to match). The map:
 * - left stick: the pointer. kPadFree: a speed curve (radial dead zone, the deflection squared, a ramp to twice the
 *   speed after holding the stick near full), slower while a trigger (LT / RT) is held. kPadCentred (as the game's
 *   PlayStation version): the pointer rests at the View's centre, the stick's position places it around that centre
 *   (full deflection = the View's edges), let go it glides back to the centre; a snap or a mouse move parks it where it
 *   went until the stick moves again.
 * - D-pad / right stick: snap the pointer to the next live click target in that direction (padSnap(); held: repeats);
 *   LB / RB: the previous / next target in reading order (padCycle()). The targets are the hit test's own list
 *   (padTargets(): `Runner::clickables`, each at a point where the hit test finds it on top), so a snap lands only on
 *   something that reacts; the menu screen, the "Try again?" box and the window's settings screen have theirs.
 * - A = the left button (down / up: a held arrow repeats, an idea icon drags), B = the right button (skips a video).
 * - X = the pointer to the inventory strip at the bottom (the panel shows as for the mouse) and back.
 * - Y = hotspots (F1), Start = the game's menu (Esc), Back / View = the port settings (F10).
 *
 * Renamed (the constants are generic names in namespace XFiles): every `pad::` constant gets a `PAD_` prefix (`A` ->
 * PAD_A, `DEADZONE` -> PAD_DEADZONE, ...); enums `Mode` -> PadMode, `Dir` -> PadDir; `Target` -> PadTarget; free
 * functions `deadzone` / `snap` / `cycle` / `targets` / `apply` -> padDeadzone / padSnap / padCycle / padTargets /
 * padApply. File-local in pad.cpp: `Dir::v` (-> `dirV(d)`, the unit vector), `clamp_picture(p)`, `reachable(s, list,
 * c)` (a point of `c`'s rect where the hit test finds `c` on top: its centre if so, else the nearest such point to it
 * on an 8-pixel grid).
 */

/** Buttons (PadIn::buttons bits; the SDL GameController / the browser's "standard" gamepad layout). */
const uint32 PAD_A = 1 << 0;
const uint32 PAD_B = 1 << 1;
const uint32 PAD_X = 1 << 2;
const uint32 PAD_Y = 1 << 3;
const uint32 PAD_LB = 1 << 4;
const uint32 PAD_RB = 1 << 5;
const uint32 PAD_BACK = 1 << 6;
const uint32 PAD_START = 1 << 7;
const uint32 PAD_L3 = 1 << 8;
const uint32 PAD_R3 = 1 << 9;
const uint32 PAD_UP = 1 << 10;
const uint32 PAD_DOWN = 1 << 11;
const uint32 PAD_LEFT = 1 << 12;
const uint32 PAD_RIGHT = 1 << 13;

/** The stick's radial dead zone (of full deflection) */
const float PAD_DEADZONE = 0.18f;
/** The stick's outer dead zone: past this length it counts as full deflection (real sticks rarely report 1.0 — a
 * DualShock 4 tops out around 0.9 on some axes, less on the diagonals) */
const float PAD_OUTER = 0.9f;
/** free pointer: pixels per second at full deflection, normal speed */
const float PAD_BASE_SPEED = 420.0f;
/** free pointer: held near full deflection this long (ms), the speed ramps up ... */
const float PAD_ACCEL_AFTER_MS = 350.0f;
/** ... over this long to PAD_ACCEL_MAX times */
const float PAD_ACCEL_RAMP_MS = 600.0f;
const float PAD_ACCEL_MAX = 2.0f;
/** a trigger held past this: the precision speed (PAD_PRECISION times) */
const float PAD_TRIGGER = 0.5f;
const float PAD_PRECISION = 0.3f;
/** centred pointer: the rest point (the View's centre: the movie area (20, 90)–(620, 330)); a full deflection reaches
 * the picture's edges (the inventory bar, the icons and the menus lie outside the View), so the reach differs above
 * and below the rest point */
const Tup2<float, float> PAD_CENTRE(320.0f, 210.0f);
const Arr<float, 4> PAD_PICTURE = {0.0f, 0.0f, 639.0f, 479.0f};
/** centred pointer: the glide's time constant (ms) */
const float PAD_GLIDE_MS = 30.0f;
/** snaps: the right stick counts past this deflection; a held direction repeats after PAD_REPEAT_FIRST_MS, then every
 * PAD_REPEAT_MS */
const float PAD_SNAP_STICK = 0.55f;
const int64 PAD_REPEAT_FIRST_MS = 380;
const int64 PAD_REPEAT_MS = 170;
/** X: the point in the inventory strip (the panel's rect is y 420..480) */
const int32 PAD_STRIP_Y = 452;
const int32 PAD_STRIP_TOP = 420;

/** One reading of the pad: sticks −1..1 (y down), triggers 0..1, PAD_A… bits. Default = all zero. */
struct PadIn {
	float lx, ly, rx, ry, lt, rt;
	uint32 buttons;

	PadIn() : lx(0.0f), ly(0.0f), rx(0.0f), ry(0.0f), lt(0.0f), rt(0.0f), buttons(0) {}
	bool operator==(const PadIn &o) const {
		return lx == o.lx && ly == o.ly && rx == o.rx && ry == o.ry && lt == o.lt && rt == o.rt && buttons == o.buttons;
	}
	/** Anything pressed or deflected past the dead zone (the host picks the pad that is used). */
	bool active() const;
};

/** How the left stick moves the pointer (settings `pad`). Rust `pad::Mode`. */
enum PadMode {
	kPadFree,
	kPadCentred
};

struct PadCfg {
	PadMode mode;
	/** the free pointer's speed, 1.0 = normal */
	float speed;

	/** Rust `Default`: free, speed 1.0 */
	PadCfg() : mode(kPadFree), speed(1.0f) {}
	PadCfg(PadMode m, float s) : mode(m), speed(s) {}
	bool operator==(const PadCfg &o) const { return mode == o.mode && speed == o.speed; }
	/** From the settings (`pad` = off / free / centred, `pad_speed` = percent); None = the controller is off. */
	static Opt<PadCfg> fromSettings(const Settings &set);
};

/** A key the pad stands for. */
enum PadKey {
	/** Esc: the game's menu */
	kPadKeyMenu,
	/** F10: the port settings */
	kPadKeySettings,
	/** F1: the hotspot overlay */
	kPadKeyHotspots
};

/** What the host does: the mouse's and the keys' own inputs. Rust `enum PadOut` (tagged struct). */
struct PadOut {
	enum Tag {
		/** the pointer moved to a picture point: Move(x, y) */
		kPadOutMove,
		/** a button went down at the pointer: Down(button) */
		kPadOutDown,
		/** Up(button) */
		kPadOutUp,
		/** Key(key) */
		kPadOutKey
	} tag;
	int32 x, y;
	MouseButton button;
	PadKey key;

	PadOut() : tag(kPadOutMove), x(0), y(0), button(kButtonLeft), key(kPadKeyMenu) {}
	bool operator==(const PadOut &o) const {
		return tag == o.tag && x == o.x && y == o.y && button == o.button && key == o.key;
	}
	bool operator!=(const PadOut &o) const { return !(*this == o); }
	static PadOut Move(int32 x_, int32 y_) { PadOut p; p.tag = kPadOutMove; p.x = x_; p.y = y_; return p; }
	static PadOut Down(MouseButton b) { PadOut p; p.tag = kPadOutDown; p.button = b; return p; }
	static PadOut Up(MouseButton b) { PadOut p; p.tag = kPadOutUp; p.button = b; return p; }
	static PadOut Key(PadKey k) { PadOut p; p.tag = kPadOutKey; p.key = k; return p; }
};

/** Rust `pad::Dir` */
enum PadDir {
	kDirUp,
	kDirDown,
	kDirLeft,
	kDirRight
};

/** A click target: its rect (x1, y1, x2, y2, exclusive) and the point a snap goes to. Rust `pad::Target`. */
struct PadTarget {
	Arr<int32, 4> rect;
	Tup2<int32, int32> at;

	PadTarget() {}
	bool operator==(const PadTarget &o) const { return rect == o.rect && at == o.at; }
	/** The rect's centre as its point. */
	static PadTarget ofRect(Arr<int32, 4> r);
	/** (private in Rust) the point lies in the rect */
	bool contains(Tup2<int32, int32> p) const;
};

/** Rust `pad::deadzone`: the stick past the radial dead zone, its length rescaled to 0..1 between PAD_DEADZONE and
 * PAD_OUTER (direction kept). */
Tup2<float, float> padDeadzone(float x, float y);
/** Free pointer: the speed (px/s) of a dead-zoned stick of length `m`, held near full for `heldMs`. */
float freeSpeed(float m, float heldMs, float speed, bool precision);
/** Free pointer: `pos` moved `dtMs` by the dead-zoned stick `s`, kept on the picture. */
Tup2<float, float> freeStep(Tup2<float, float> pos, Tup2<float, float> s, float dtMs, float heldMs, float speed,
                            bool precision);
/** Centred pointer: where a dead-zoned stick `s` places the pointer — around PAD_CENTRE, the stick's circle stretched
 * to the picture's rectangle PAD_PICTURE (a full diagonal reaches its corner). */
Tup2<float, float> centredTarget(Tup2<float, float> s);
/** Centred pointer: `pos` glides `dtMs` towards `to` (exponential, PAD_GLIDE_MS; there within half a pixel). */
Tup2<float, float> glide(Tup2<float, float> pos, Tup2<float, float> to, float dtMs);
/** Rust `pad::snap`: the target a snap from `from` towards `dir` lands on: one whose point lies ahead (not the one
 * under `from`) within the cone of twice as far across as along (else anywhere ahead), the distance along the
 * direction plus 2.5 × the distance across it smallest. None = nothing that way. */
Opt<uint> padSnap(Tup2<int32, int32> from, PadDir dir, Slice<PadTarget> targets);
/** Rust `pad::cycle`: LB / RB: the next (`forward`) or previous target in reading order (rows top to bottom, then left
 * to right) from the one under `from` (or from the point itself), wrapping around. */
Opt<uint> padCycle(Tup2<int32, int32> from, bool forward, Slice<PadTarget> targets);
/** Rust `pad::targets`: the click targets on screen now: the menu screen's items (and the port's settings button under
 * them), the "Try again?" box's buttons, else every clickable of the hit test at a point where it is the one hit (the
 * engine's band objects the held gun / camera / a playing video stand for are left out: they take the whole View).
 * None during the intro (or the state box). */
Common::Array<PadTarget> padTargets(const Session &s);

/** The pad's state between readings. */
struct Pad {
	/** the pointer (picture point) */
	Tup2<float, float> pos;
	/** the pad moved the pointer last (the host hides its system pointer and draws one where none of the game's
	 * shows) */
	bool driving;
	// --- private in Rust ---
	uint32 prev;
	/** free pointer: how long the stick has been near full deflection */
	float heldMs;
	/** the snap direction held and the time to its next repeat */
	Opt<Tup2<PadDir, int64> > repeat;
	/** centred pointer: parked where a snap / the mouse put it (no glide back) until the stick moves */
	bool parked;
	/** X: where the pointer was before it went to the inventory strip */
	Opt<Tup2<float, float> > back;
	Opt<Tup2<int32, int32> > sent;

	/** Rust `Default`: at PAD_CENTRE, nothing held. */
	Pad() : pos(PAD_CENTRE), driving(false), prev(0), heldMs(0.0f), parked(false) {}

	Tup2<int32, int32> point() const;
	/** The mouse moved to `at` (last input wins: the pad goes on from there). */
	void mouseMoved(Tup2<int32, int32> at);
	/** One reading `inp`, `dtMs` after the last: the inputs to make. `targets` is asked only for a snap. */
	Common::Array<PadOut> update(const PadIn &inp, uint64 dtMs, const PadCfg &cfg,
	                             FnRef<Common::Array<PadTarget>()> targets);
	/** The pad was switched off / unplugged: the buttons it holds go up. */
	Common::Array<PadOut> releaseAll();
};

/** Rust `pad::apply`: the session side of a PadOut — what the mouse's own events do (host.h): a move, a button down /
 * up at the pointer. Keys and the hosts' own layers (the settings screen, the menu screen's settings button) stay the
 * host's. Returns a log line. */
Opt<Common::String> padApply(Session &s, const PadOut &o, Tup2<int32, int32> at);

/** The pointer the host draws when the pad drives it and no cursor of the game shows there (the menu screen, the
 * settings, the "Try again?" box): an arrow, its tip at (x, y); `hot` = over something clickable (yellow). */
void drawPointer(Bytes &fb, int32 x, int32 y, bool hot);

} // End of namespace XFiles

#endif
