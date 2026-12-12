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


#include "xfiles/front/pad.h"
#include "xfiles/front/front.h"
#include "xfiles/front/menu.h"
#include "xfiles/front/rewind.h"
#include "xfiles/front/settings.h"
#include "xfiles/world/devices.h"

namespace XFiles {

namespace {

/** Rust `f32::clamp` (NaN stays NaN). */
float padClampF(float v, float lo, float hi) {
	if (v < lo)
		v = lo;
	if (v > hi)
		v = hi;
	return v;
}

/** Rust `f32::min` / `f32::max` (a NaN operand gives the other one). */
float padMinF(float a, float b) {
	if (a != a)
		return b;
	if (b != b)
		return a;
	return a < b ? a : b;
}

float padMaxF(float a, float b) {
	if (a != a)
		return b;
	if (b != b)
		return a;
	return a > b ? a : b;
}

/** Rust's `f32 as i32` (saturating, NaN = 0). */
int32 padF32AsI32(float f) {
	if (f != f)
		return 0;
	if (f >= 2147483647.0f)
		return 0x7fffffff;
	if (f <= -2147483648.0f)
		return (int32)(-0x7fffffff - 1);
	return (int32)f;
}

/** Rust `f32::is_finite`. */
bool padFinite(float f) {
	return f == f && f - f == 0.0f;
}

/** Rust `str::parse::<f32>()`: [+-] (inf | infinity | nan | digits [. digits] | . digits) [(e|E) [+-] digits], nothing
 * else; the validated text is converted by strtod. */
bool padParseF32(const Common::String &s, float &out) {
	const char *p = s.c_str();
	const uint n = s.size();
	uint i = 0;
	if (i < n && (p[i] == '+' || p[i] == '-'))
		i++;
	Common::String rest(p + i, n - i);
	if (rest.equalsIgnoreCase("inf") || rest.equalsIgnoreCase("infinity") || rest.equalsIgnoreCase("nan")) {
		const bool neg = i > 0 && p[0] == '-';
		if (rest.equalsIgnoreCase("nan")) {
			out = (float)NAN;
		} else {
			out = (float)HUGE_VAL;
			if (neg)
				out = -out;
		}
		return true;
	}
	uint digits = 0;
	while (i < n && p[i] >= '0' && p[i] <= '9') {
		i++;
		digits++;
	}
	if (i < n && p[i] == '.') {
		i++;
		while (i < n && p[i] >= '0' && p[i] <= '9') {
			i++;
			digits++;
		}
	}
	if (digits == 0)
		return false;
	if (i < n && (p[i] == 'e' || p[i] == 'E')) {
		i++;
		if (i < n && (p[i] == '+' || p[i] == '-'))
			i++;
		uint ed = 0;
		while (i < n && p[i] >= '0' && p[i] <= '9') {
			i++;
			ed++;
		}
		if (ed == 0)
			return false;
	}
	if (i != n)
		return false;
	out = (float)strtod(p, nullptr);
	return true;
}

/** Rust `Dir::v`: the unit vector. */
Tup2<float, float> dirV(PadDir d) {
	switch (d) {
	case kDirUp:
		return Tup2<float, float>(0.0f, -1.0f);
	case kDirDown:
		return Tup2<float, float>(0.0f, 1.0f);
	case kDirLeft:
		return Tup2<float, float>(-1.0f, 0.0f);
	case kDirRight:
	default:
		return Tup2<float, float>(1.0f, 0.0f);
	}
}

Tup2<float, float> clampPicture(Tup2<float, float> p) {
	return Tup2<float, float>(padClampF(p.first, 0.0f, (float)SCREEN_W - 1.0f), padClampF(p.second, 0.0f, (float)SCREEN_H - 1.0f));
}

/** A point of `c`'s rect where the hit test finds `c` on top: its centre if so, else the nearest such point to it on
 * an 8-pixel grid. */
Opt<Tup2<int32, int32> > reachable(const Session &s, const Common::Array<Clickable> &list, const Clickable &c) {
	int32 x1 = (int32)c.rect[0], y1 = (int32)c.rect[1], x2 = (int32)c.rect[2], y2 = (int32)c.rect[3];
	x1 = MAX<int32>(x1, 0);
	y1 = MAX<int32>(y1, 0);
	x2 = MIN<int32>(x2, SCREEN_W);
	y2 = MIN<int32>(y2, SCREEN_H);
	if (x2 <= x1 || y2 <= y1)
		return Opt<Tup2<int32, int32> >();
	auto onTop = [&](int32 x, int32 y) {
		const Clickable *h = s.r.hitIn(Slice<Clickable>(list), x, y);
		return h != nullptr && *h == c;
	};
	const int32 cx = (x1 + x2) / 2, cy = (y1 + y2) / 2;
	if (onTop(cx, cy))
		return Opt<Tup2<int32, int32> >(Tup2<int32, int32>(cx, cy));
	Opt<Tup2<int32, Tup2<int32, int32> > > best;
	for (int32 y = y1 + 2; y < y2; y += 8) {
		for (int32 x = x1 + 2; x < x2; x += 8) {
			const int32 d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
			if ((best.isNone() || d < best->first) && onTop(x, y))
				best = Opt<Tup2<int32, Tup2<int32, int32> > >(Tup2<int32, Tup2<int32, int32> >(d, Tup2<int32, int32>(x, y)));
		}
	}
	if (best.isNone())
		return Opt<Tup2<int32, int32> >();
	return Opt<Tup2<int32, int32> >(best->second);
}

} // End of anonymous namespace

/** Anything pressed or deflected past the dead zone (the host picks the pad that is used). */
bool PadIn::active() const {
	return buttons != 0 || fabsf(lx) > PAD_DEADZONE || fabsf(ly) > PAD_DEADZONE || fabsf(rx) > PAD_DEADZONE ||
	       fabsf(ry) > PAD_DEADZONE || lt > PAD_TRIGGER || rt > PAD_TRIGGER;
}

/** From the settings (`pad` = off / free / centred, `pad_speed` = percent); None = the controller is off. */
Opt<PadCfg> PadCfg::fromSettings(const Settings &set) {
	PadMode mode;
	const Common::String &p = set.get("pad");
	if (p == "free")
		mode = kPadFree;
	else if (p == "centred")
		mode = kPadCentred;
	else
		// no "off": a pad that switched itself off could only be switched back with the mouse
		mode = kPadFree;
	float sp;
	if (!padParseF32(set.get("pad_speed"), sp))
		sp = 100.0f;
	const float speed = sp / 100.0f;
	return Opt<PadCfg>(PadCfg(mode, speed));
}

PadTarget PadTarget::ofRect(Arr<int32, 4> r) {
	PadTarget t;
	t.rect = r;
	t.at = Tup2<int32, int32>((r[0] + r[2]) / 2, (r[1] + r[3]) / 2);
	return t;
}

bool PadTarget::contains(Tup2<int32, int32> p) const {
	return p.first >= rect[0] && p.first < rect[2] && p.second >= rect[1] && p.second < rect[3];
}

/** The stick past the radial dead zone, its length rescaled to 0..1 between PAD_DEADZONE and PAD_OUTER (direction
 * kept). */
Tup2<float, float> padDeadzone(float x, float y) {
	const float m = sqrtf(x * x + y * y);
	if (m <= PAD_DEADZONE || !padFinite(m))
		return Tup2<float, float>(0.0f, 0.0f);
	const float k = padMinF((m - PAD_DEADZONE) / (PAD_OUTER - PAD_DEADZONE), 1.0f) / m;
	return Tup2<float, float>(x * k, y * k);
}

/** Free pointer: the speed (px/s) of a dead-zoned stick of length `m`, held near full for `heldMs`. */
float freeSpeed(float m, float heldMs, float speed, bool precision) {
	const float ramp = padClampF((heldMs - PAD_ACCEL_AFTER_MS) / PAD_ACCEL_RAMP_MS, 0.0f, 1.0f);
	const float accel = 1.0f + (PAD_ACCEL_MAX - 1.0f) * ramp;
	return PAD_BASE_SPEED * speed * m * m * accel * (precision ? PAD_PRECISION : 1.0f);
}

/** Free pointer: `pos` moved `dtMs` by the dead-zoned stick `s`, kept on the picture. */
Tup2<float, float> freeStep(Tup2<float, float> pos, Tup2<float, float> s, float dtMs, float heldMs, float speed,
                            bool precision) {
	const float m = sqrtf(s.first * s.first + s.second * s.second);
	if (m == 0.0f)
		return pos;
	const float d = freeSpeed(m, heldMs, speed, precision) * dtMs / 1000.0f;
	return clampPicture(Tup2<float, float>(pos.first + s.first / m * d, pos.second + s.second / m * d));
}

/** Centred pointer: where a dead-zoned stick `s` places the pointer — around PAD_CENTRE, the stick's circle stretched
 * to the picture's rectangle PAD_PICTURE (a full diagonal reaches its corner). */
Tup2<float, float> centredTarget(Tup2<float, float> s) {
	const float m = sqrtf(s.first * s.first + s.second * s.second);
	const float big = padMaxF(fabsf(s.first), fabsf(s.second));
	if (big == 0.0f)
		return PAD_CENTRE;
	const float k = m / big;
	const float reachX = s.first < 0.0f ? PAD_CENTRE.first - PAD_PICTURE[0] : PAD_PICTURE[2] - PAD_CENTRE.first;
	const float reachY = s.second < 0.0f ? PAD_CENTRE.second - PAD_PICTURE[1] : PAD_PICTURE[3] - PAD_CENTRE.second;
	const float x = PAD_CENTRE.first + s.first * k * reachX, y = PAD_CENTRE.second + s.second * k * reachY;
	return Tup2<float, float>(padClampF(x, PAD_PICTURE[0], PAD_PICTURE[2]), padClampF(y, PAD_PICTURE[1], PAD_PICTURE[3]));
}

/** Centred pointer: `pos` glides `dtMs` towards `to` (exponential, PAD_GLIDE_MS; there within half a pixel). */
Tup2<float, float> glide(Tup2<float, float> pos, Tup2<float, float> to, float dtMs) {
	const float k = 1.0f - expf(-dtMs / PAD_GLIDE_MS);
	const Tup2<float, float> p(pos.first + (to.first - pos.first) * k, pos.second + (to.second - pos.second) * k);
	if (fabsf(p.first - to.first) < 0.5f && fabsf(p.second - to.second) < 0.5f)
		return to;
	return p;
}

/** The target a snap from `from` towards `dir` lands on: one whose point lies ahead (not the one under `from`) within
 * the cone of twice as far across as along (else anywhere ahead), the distance along the direction plus 2.5 × the
 * distance across it smallest. None = nothing that way. */
Opt<uint> padSnap(Tup2<int32, int32> from, PadDir dir, Slice<PadTarget> targets) {
	const Tup2<float, float> dv = dirV(dir);
	const float dx = dv.first, dy = dv.second;
	auto best = [&](bool cone) {
		Opt<Tup2<float, uint> > b;
		for (uint i = 0; i < targets.size(); i++) {
			const PadTarget &t = targets[i];
			if (t.contains(from))
				continue;
			const float vx = (float)(t.at.first - from.first), vy = (float)(t.at.second - from.second);
			const float along = vx * dx + vy * dy;
			const float across = fabsf(vx * dy - vy * dx);
			if (along < 1.0f || (cone && across > 2.0f * along))
				continue;
			const float score = along + 2.5f * across;
			if (b.isNone() || score < b->first)
				b = Opt<Tup2<float, uint> >(Tup2<float, uint>(score, i));
		}
		return b.isSome() ? Opt<uint>(b->second) : Opt<uint>();
	};
	const Opt<uint> r = best(true);
	if (r.isSome())
		return r;
	return best(false);
}

/** LB / RB: the next (`forward`) or previous target in reading order (rows top to bottom, then left to right) from the
 * one under `from` (or from the point itself), wrapping around. */
Opt<uint> padCycle(Tup2<int32, int32> from, bool forward, Slice<PadTarget> targets) {
	if (targets.empty())
		return Opt<uint>();
	auto key = [](Tup2<int32, int32> p) { return Tup2<int32, int32>(p.second, p.first); };
	Common::Array<uint> order;
	for (uint i = 0; i < targets.size(); i++)
		order.push_back(i);
	stableSort(order, [&](uint a, uint b) { return key(targets[a].at) < key(targets[b].at); });
	// the target the pointer is on: the one snapped to, else the smallest one under it
	auto area = [](const PadTarget &t) { return (int64)(t.rect[2] - t.rect[0]) * (int64)(t.rect[3] - t.rect[1]); };
	Opt<uint> cur;
	for (uint k = 0; k < order.size(); k++)
		if (targets[order[k]].at == from) {
			cur = Opt<uint>(k);
			break;
		}
	if (cur.isNone()) {
		// min_by_key: the first of equal minima
		Opt<uint> mi;
		for (uint k = 0; k < order.size(); k++) {
			const uint i = order[k];
			if (!targets[i].contains(from))
				continue;
			if (mi.isNone() || area(targets[i]) < area(targets[*mi]))
				mi = Opt<uint>(i);
		}
		if (mi.isSome()) {
			for (uint k = 0; k < order.size(); k++)
				if (order[k] == *mi) {
					cur = Opt<uint>(k);
					break;
				}
		}
	}
	const uint n = order.size();
	uint pos;
	if (cur.isSome()) {
		pos = forward ? (*cur + 1) % n : (*cur + n - 1) % n;
	} else if (forward) {
		pos = 0;
		for (uint k = 0; k < n; k++)
			if (key(from) < key(targets[order[k]].at)) {
				pos = k;
				break;
			}
	} else {
		pos = n - 1;
		for (uint k = n; k-- > 0;)
			if (key(targets[order[k]].at) < key(from)) {
				pos = k;
				break;
			}
	}
	return Opt<uint>(order[pos]);
}

/** The click targets on screen now: the menu screen's items (and the port's settings button under them), the "Try
 * again?" box's buttons, else every clickable of the hit test at a point where it is the one hit (the engine's band
 * objects the held gun / camera / a playing video stand for are left out: they take the whole View). None during the
 * intro. */
Common::Array<PadTarget> padTargets(const Session &s) {
	if (s.intro.isSome() || s.alt.msgbox.isSome())
		return Common::Array<PadTarget>();
	if (s.r.menuOpen) {
		Common::Array<PadTarget> v;
		for (uint i = 0; i < MENU_ITEMS.size(); i++)
			if (MENU_ITEMS[i].choice != kMenuSave || s.r.gameRunning)
				v.push_back(PadTarget::ofRect(MENU_ITEMS[i].rect));
		v.push_back(PadTarget::ofRect(MENU_BUTTON));
		return v;
	}
	if (s.r.rewindBox) {
		Common::Array<PadTarget> v;
		v.push_back(PadTarget::ofRect(YES_RECT));
		v.push_back(PadTarget::ofRect(NO_RECT));
		return v;
	}
	const Common::Array<Clickable> list = s.r.clickables();
	Common::Array<PadTarget> out;
	for (uint i = 0; i < list.size(); i++) {
		const Clickable &c = list[i];
		if (c.owner == GUN_OWNER || c.owner == CAMERA_OWNER || c.owner == VIDEO_OWNER)
			continue;
		// one target per point (an owner listed twice, e.g. in two bands, is one stop)
		const Opt<Tup2<int32, int32> > at = reachable(s, list, c);
		if (at.isNone())
			continue;
		bool dup = false;
		for (uint k = 0; k < out.size(); k++)
			if (out[k].at == *at) {
				dup = true;
				break;
			}
		if (dup)
			continue;
		PadTarget t;
		t.rect = Arr<int32, 4>{(int32)c.rect[0], (int32)c.rect[1], (int32)c.rect[2], (int32)c.rect[3]};
		t.at = *at;
		out.push_back(t);
	}
	return out;
}

Tup2<int32, int32> Pad::point() const {
	return Tup2<int32, int32>(padF32AsI32(roundf(pos.first)), padF32AsI32(roundf(pos.second)));
}

/** The mouse moved to `at` (last input wins: the pad goes on from there). */
void Pad::mouseMoved(Tup2<int32, int32> at) {
	pos = Tup2<float, float>((float)at.first, (float)at.second);
	sent = Opt<Tup2<int32, int32> >(at);
	driving = false;
	parked = true;
}

/** One reading `inp`, `dtMs` after the last: the inputs to make. `targets` is asked only for a snap. */
Common::Array<PadOut> Pad::update(const PadIn &inp, uint64 dtMs, const PadCfg &cfg,
                                  FnRef<Common::Array<PadTarget>()> targets) {
	const float dt = (float)MIN<uint64>(dtMs, 250);
	const uint32 pressed = inp.buttons & ~prev;
	const uint32 released = prev & ~inp.buttons;
	prev = inp.buttons;
	Common::Array<PadOut> out;
	const Tup2<float, float> start = pos;
	const Tup2<float, float> stick = padDeadzone(inp.lx, inp.ly);
	const float m = sqrtf(stick.first * stick.first + stick.second * stick.second);
	switch (cfg.mode) {
	case kPadFree: {
		heldMs = m > 0.9f ? heldMs + dt : 0.0f;
		const bool precision = inp.lt > PAD_TRIGGER || inp.rt > PAD_TRIGGER;
		pos = freeStep(pos, stick, dt, heldMs, cfg.speed, precision);
		break;
	}
	case kPadCentred: {
		if (m > 0.0f)
			parked = false;
		const Tup2<float, float> to = m > 0.0f ? centredTarget(stick) : (parked ? pos : PAD_CENTRE);
		pos = glide(pos, to, dt);
		break;
	}
	}
	// snaps: the D-pad, else the right stick's main axis
	auto dpad = [&](uint32 b) { return (inp.buttons & b) != 0; };
	const Tup2<float, float> rs = padDeadzone(inp.rx, inp.ry);
	Opt<PadDir> held;
	if (dpad(PAD_UP))
		held = Opt<PadDir>(kDirUp);
	else if (dpad(PAD_DOWN))
		held = Opt<PadDir>(kDirDown);
	else if (dpad(PAD_LEFT))
		held = Opt<PadDir>(kDirLeft);
	else if (dpad(PAD_RIGHT))
		held = Opt<PadDir>(kDirRight);
	else if (padMaxF(fabsf(inp.rx), fabsf(inp.ry)) > PAD_SNAP_STICK && !(rs.first == 0.0f && rs.second == 0.0f)) {
		if (fabsf(inp.rx) > fabsf(inp.ry))
			held = Opt<PadDir>(inp.rx > 0.0f ? kDirRight : kDirLeft);
		else if (inp.ry > 0.0f)
			held = Opt<PadDir>(kDirDown);
		else
			held = Opt<PadDir>(kDirUp);
	}
	Opt<PadDir> fire;
	if (held.isNone()) {
		repeat = Opt<Tup2<PadDir, int64> >();
	} else if (repeat.isSome() && repeat->first == *held) {
		const PadDir d = *held;
		const int64 next = repeat->second - (int64)dt;
		if (next <= 0) {
			repeat = Opt<Tup2<PadDir, int64> >(Tup2<PadDir, int64>(d, next + PAD_REPEAT_MS));
			fire = Opt<PadDir>(d);
		} else {
			repeat = Opt<Tup2<PadDir, int64> >(Tup2<PadDir, int64>(d, next));
		}
	} else {
		const PadDir d = *held;
		repeat = Opt<Tup2<PadDir, int64> >(Tup2<PadDir, int64>(d, PAD_REPEAT_FIRST_MS));
		fire = Opt<PadDir>(d);
	}
	const Tup2<int32, int32> from = point();
	auto jump = [this](Opt<uint> i, const Common::Array<PadTarget> &ts) {
		if (i.isSome() && *i < ts.size()) {
			const PadTarget &t = ts[*i];
			pos = Tup2<float, float>((float)t.at.first, (float)t.at.second);
			parked = true;
		}
	};
	if (fire.isSome()) {
		const Common::Array<PadTarget> ts = targets();
		jump(padSnap(from, *fire, ts), ts);
	}
	if ((pressed & (PAD_LB | PAD_RB)) != 0) {
		const Common::Array<PadTarget> ts = targets();
		jump(padCycle(from, (pressed & PAD_RB) != 0, ts), ts);
	}
	if ((pressed & PAD_X) != 0) {
		if (from.second < PAD_STRIP_TOP) {
			back = Opt<Tup2<float, float> >(pos);
			pos = Tup2<float, float>(pos.first, (float)PAD_STRIP_Y);
		} else {
			pos = back.take().unwrapOr(PAD_CENTRE);
		}
		parked = true;
	}
	if (pos != start)
		driving = true;
	const Tup2<int32, int32> p = point();
	const Opt<Tup2<int32, int32> > sp(p);
	if (driving && sent != sp) {
		sent = sp;
		out.push_back(PadOut::Move(p.first, p.second));
	}
	static const uint32 BITS[2] = {PAD_A, PAD_B};
	static const MouseButton BUTTONS[2] = {kButtonLeft, kButtonRight};
	for (uint k = 0; k < 2; k++) {
		if ((pressed & BITS[k]) != 0) {
			if (sent != sp) {
				sent = sp;
				out.push_back(PadOut::Move(p.first, p.second));
			}
			out.push_back(PadOut::Down(BUTTONS[k]));
		}
		if ((released & BITS[k]) != 0)
			out.push_back(PadOut::Up(BUTTONS[k]));
	}
	static const uint32 KEY_BITS[3] = {PAD_Y, PAD_START, PAD_BACK};
	static const PadKey KEYS[3] = {kPadKeyHotspots, kPadKeyMenu, kPadKeySettings};
	for (uint k = 0; k < 3; k++)
		if ((pressed & KEY_BITS[k]) != 0)
			out.push_back(PadOut::Key(KEYS[k]));
	return out;
}

/** The pad was switched off / unplugged: the buttons it holds go up. */
Common::Array<PadOut> Pad::releaseAll() {
	Common::Array<PadOut> out;
	if ((prev & PAD_A) != 0)
		out.push_back(PadOut::Up(kButtonLeft));
	if ((prev & PAD_B) != 0)
		out.push_back(PadOut::Up(kButtonRight));
	prev = 0;
	repeat = Opt<Tup2<PadDir, int64> >();
	return out;
}

/** The session side of a PadOut — what the mouse's own events do (front::host): a move, a button down / up at the
 * pointer. Keys and the hosts' own layers (the settings screen, the menu screen's settings button) stay the host's.
 * Returns a log line. */
Opt<Common::String> padApply(Session &s, const PadOut &o, Tup2<int32, int32> at) {
	switch (o.tag) {
	case PadOut::kPadOutMove:
		hostMotion(s, Opt<Tup2<int32, int32> >(Tup2<int32, int32>(o.x, o.y)));
		return Opt<Common::String>();
	case PadOut::kPadOutDown:
		return hostButton(s, o.button, Opt<Tup2<int32, int32> >(at));
	case PadOut::kPadOutUp:
		return hostRelease(s, o.button, Opt<Tup2<int32, int32> >(at));
	case PadOut::kPadOutKey:
	default:
		return Opt<Common::String>();
	}
}

/** The pointer the host draws when the pad drives it and no cursor of the game shows there (the menu screen, the
 * settings, the "Try again?" box): an arrow, its tip at (x, y); `hot` = over something clickable (yellow). */
void drawPointer(Bytes &fb, int32 x, int32 y, bool hot) {
	static const char *const ARROW[17] = {
		"X",
		"XX",
		"X.X",
		"X..X",
		"X...X",
		"X....X",
		"X.....X",
		"X......X",
		"X.......X",
		"X........X",
		"X.....XXXXX",
		"X..X..X",
		"X.X X..X",
		"XX  X..X",
		"X    X..X",
		"     X..X",
		"      XX",
	};
	const Arr<byte, 3> fillc = hot ? Arr<byte, 3>{255, 220, 90} : Arr<byte, 3>{255, 255, 255};
	for (uint dy = 0; dy < 17; dy++) {
		const char *row = ARROW[dy];
		for (uint dx = 0; row[dx] != '\0'; dx++) {
			Arr<byte, 3> c;
			if (row[dx] == 'X')
				c = Arr<byte, 3>{0, 0, 0};
			else if (row[dx] == '.')
				c = fillc;
			else
				continue;
			const int32 px = x + (int32)dx, py = y + (int32)dy;
			if (px >= 0 && px < SCREEN_W && py >= 0 && py < SCREEN_H) {
				const uint o = ((uint)py * (uint)SCREEN_W + (uint)px) * 3;
				assert(o + 3 <= fb.size());
				fb[o] = c[0];
				fb[o + 1] = c[1];
				fb[o + 2] = c[2];
			}
		}
	}
}

} // End of namespace XFiles
