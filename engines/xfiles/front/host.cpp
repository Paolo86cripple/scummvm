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

#include "xfiles/front/host.h"
#include "xfiles/front/cursor.h"
#include "xfiles/front/front.h"
#include "xfiles/front/rewind.h"
#include "xfiles/world/devices.h"

namespace XFiles {

namespace {

/** The save / load screens (H140 / H70) are shown: Esc goes to their focused item (SaveKeyPress, H403). */
bool saveScreenShown(const Session &s) {
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &ls = s.r.w.layouts();
	for (uint i = 0; i < ls.size(); i++)
		if (ls[i].first == 0x14269 || ls[i].first == 0x142ca)
			return true;
	return false;
}

/** The Alt keys' modal states take an input: the state box closes, Alt+P's pause ends. nullptr = neither shows. */
const char *altModal(Session &s) {
	if (s.alt.msgbox.take().isSome())
		return "state box closed";
	if (s.alt.paused) {
		altResume(s);
		return "Alt+P pause ended";
	}
	return nullptr;
}

/** Rust's `{:?}` of a MenuChoice. */
const char *menuChoiceDebug(MenuChoice c) {
	switch (c) {
	case kMenuNew:
		return "New";
	case kMenuLoad:
		return "Load";
	case kMenuSave:
		return "Save";
	case kMenuResume:
		return "Resume";
	case kMenuOptions:
		return "Options";
	case kMenuHelp:
		return "Help";
	case kMenuQuit:
		return "Quit";
	default:
		return "?";
	}
}

/** Rust `f64 as usize` (saturating; NaN and negatives -> 0). */
uint f64AsUsize(double d) {
	if (!(d > 0.0))
		return 0;
	if (d >= 4294967295.0)
		return 0xffffffffu;
	return (uint)d;
}

/** Rust `f32 as i32` (saturating; NaN -> 0). */
int32 f32AsI32(float f) {
	if (f != f)
		return 0;
	if (f >= 2147483647.0f)
		return 0x7fffffff;
	if (f <= -2147483648.0f)
		return (int32)(-0x7fffffff - 1);
	return (int32)f;
}

/** Rust `f64::rem_euclid`. */
double remEuclid(double a, double b) {
	double r = fmod(a, b);
	if (r < 0.0)
		r += fabs(b);
	return r;
}

bool isAsciiAlnum(uint32 c) {
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

uint32 toAsciiUpper(uint32 c) {
	return (c >= 'a' && c <= 'z') ? c - 0x20 : c;
}

} // End of anonymous namespace

Opt<uint32> vk(const Common::String &name) {
	if (name == "Return" || name == "Keypad Enter" || name == "Enter")
		return Opt<uint32>(0x0d);
	if (name == "Backspace")
		return Opt<uint32>(0x08);
	if (name == "Tab")
		return Opt<uint32>(0x09);
	if (name == "Space" || name == " ")
		return Opt<uint32>(0x20);
	if (name == "Delete")
		return Opt<uint32>(0x2e);
	if (name == "Escape" || name == "Esc")
		return Opt<uint32>(0x1b);
	if (name == "Up" || name == "ArrowUp")
		return Opt<uint32>(0x26);
	if (name == "Down" || name == "ArrowDown")
		return Opt<uint32>(0x28);
	// VK_OEM_MINUS / VK_OEM_PERIOD / VK_OEM_COMMA (the ING / login filter FUN_00486e60 keeps '-', '.', ',')
	if (name == "-" || name == "Minus" || name == "Keypad -")
		return Opt<uint32>(0xbd);
	if (name == "." || name == "Period" || name == "Keypad .")
		return Opt<uint32>(0xbe);
	if (name == "," || name == "Comma")
		return Opt<uint32>(0xbc);
	// a single char: (Some(c), None); an ASCII alphanumeric is one byte, so a 1-byte string is exactly that case
	if (name.size() == 1 && isAsciiAlnum((byte)name[0]))
		return Opt<uint32>(toAsciiUpper((byte)name[0]));
	// strip_prefix("Keypad ") + parse::<u32>() (ASCII digits, an optional leading '+') + filter(< 10)
	if (!name.hasPrefix("Keypad "))
		return Opt<uint32>();
	Common::String d(name.c_str() + 7);
	uint i = 0;
	if (d.size() > 0 && d[0] == '+')
		i = 1;
	if (i >= d.size())
		return Opt<uint32>();
	uint64 v = 0;
	for (; i < d.size(); i++) {
		if (d[i] < '0' || d[i] > '9')
			return Opt<uint32>();
		v = v * 10 + (uint64)(d[i] - '0');
		if (v > 0xffffffffULL)
			return Opt<uint32>();
	}
	if (v >= 10)
		return Opt<uint32>();
	return Opt<uint32>(0x30 + (uint32)v);
}

Common::Array<uint32> keyEventsOfChar(uint32 c) {
	Common::Array<uint32> r;
	r.push_back(vkOfChar(c));
	if (c == '-' || c == '.' || c == ',')
		r.push_back(c);
	return r;
}

Opt<uint32> charOfOemVk(uint32 code) {
	switch (code) {
	case 0xbd:
		return Opt<uint32>('-');
	case 0xbe:
		return Opt<uint32>('.');
	case 0xbc:
		return Opt<uint32>(',');
	default:
		return Opt<uint32>();
	}
}

uint32 vkOfChar(uint32 c) {
	switch (c) {
	case '-':
		return 0xbd;
	case '.':
		return 0xbe;
	case ',':
		return 0xbc;
	default:
		return toAsciiUpper(c);
	}
}

bool endPlaying(Session &s) {
	// H2066 / H2063: the key closes the state box / ends Alt+P's pause instead
	if (altModal(s) != nullptr)
		return true;
	// C241: keys skip no intro movie
	if (s.introPlaying())
		return false;
	Opt<uint32> m = s.r.playing();
	if (m.isSome()) {
		s.r.mediaEnded(*m);
		return true;
	}
	return false;
}

bool introAbort(Session &s) {
	if (!s.introPlaying())
		return false;
	s.intro = Opt<Intro>();
	s.menu.request = Opt<MenuChoice>(kMenuQuit);
	return true;
}

Opt<HostReq> hostRequest(Session &s) {
	Opt<Common::Path> p = s.loadReq.take();
	if (p.isSome())
		return Opt<HostReq>(HostReq::Load(*p));
	Opt<MenuChoice> c = s.menu.request.take();
	if (c.isSome() && *c == kMenuNew)
		return Opt<HostReq>(HostReq::New());
	if (c.isSome() && *c == kMenuQuit)
		return Opt<HostReq>(HostReq::Quit());
	return Opt<HostReq>();
}

Common::String hostKey(Session &s, uint32 code) {
	// C241 (H1660): the intro's loop takes no key (keys are never delivered later); Alt+X: introAbort
	if (s.introPlaying())
		return Common::String::format("key 0x%x (intro plays: ignored)", code);
	// H2066: the state box (Shift+Alt+I) closes on a key; H2063 (port choice): any key ends Alt+P's pause
	const char *l = altModal(s);
	if (l != nullptr)
		return Common::String::format("key 0x%x: %s", code, l);
	// H1700: the "Try again?" box's modal loop takes no key (port choice: only its buttons answer)
	if (s.r.rewindBox)
		return Common::String::format("key 0x%x (\"Try again?\" box: ignored)", code);
	if (s.r.menuOpen) {
		// Esc = Return only in a running game (port choice, H404): with no game, Return is a New Game (C243)
		if (code == 0x1b && s.r.gameRunning) {
			s.menuChoose(kMenuResume);
			return "Esc: menu → Return";
		}
		return Common::String::format("key 0x%x (menu shows: ignored)", code);
	}
	if (code == 0x1b && !(saveScreenShown(s) && s.r.keyPress(code))) {
		s.r.openMenu();
		return "Esc: menu";
	}
	bool taken = s.r.keyPress(code);
	// H867: the keydown's WM_CHAR is a second key event
	Opt<uint32> ch = charOfOemVk(code);
	if (ch.isSome())
		s.r.keyPress(*ch);
	return Common::String::format("key 0x%x%s", code, taken ? "" : " (no focus)");
}

AltOut hostAlt(Session &s, uint32 code, bool shift) {
	return altKey(s, code, shift);
}

float hostVolume(const Session &s) {
	Opt<int32> v = s.r.w.vars.get(0x3d3);
	if (v.isNone())
		return 1.0f;
	return CLIP((float)*v / 100.0f, 0.0f, 1.0f);
}

Opt<Common::String> hostButton(Session &s, MouseButton b, Opt<Tup2<int32, int32> > at) {
	// C241 (H1660): during the intro either button down ends the current movie only (WM_LBUTTONDOWN / WM_RBUTTONDOWN)
	if (s.introPlaying()) {
		(void)b;
		return s.introSkip();
	}
	// H2066 / H2063: a click closes the state box / ends Alt+P's pause (and goes no further)
	const char *l = altModal(s);
	if (l != nullptr)
		return Opt<Common::String>(Common::String::format("click: %s", l));
	if (s.r.menuOpen) {
		if (at.isNone())
			return Opt<Common::String>();
		int32 x = at->first, y = at->second;
		switch (b) {
		case kButtonLeft: {
			Opt<MenuChoice> c = s.menuClick(x, y);
			if (c.isNone())
				return Opt<Common::String>();
			return Opt<Common::String>(Common::String::format("menu: %s", menuChoiceDebug(*c)));
		}
		case kButtonRight:
		default:
			return Opt<Common::String>();
		}
	}
	// H1700: the "Try again?" box takes the left button only; H1703: the frozen game takes no button (no video skip)
	if (s.r.rewindBox || s.r.frozen) {
		if (at.isNone())
			return Opt<Common::String>();
		int32 x = at->first, y = at->second;
		if (b == kButtonLeft) {
			s.clickAt(x, y);
			return Opt<Common::String>(Common::String::format("click (%d,%d) on the %s", x, y,
			                                                  s.r.frozen ? "frozen game" : "\"Try again?\" box"));
		}
		return Opt<Common::String>();
	}
	// H2340: nor under a screen the menu opened (the game is paused there; its video takes no click, no right-click skip)
	Opt<uint32> vp = s.r.videoPlaying();
	if (vp.isSome() && !saveScreenShown(s) && !s.r.menuScreenUp()) {
		uint32 v = *vp;
		// H1900: the left click goes through the hit chain, whose playing player (H452) takes the movie area
		const Rules &rules = s.r.w.rules;
		bool chain = rules.h1900VideoClickHitChain && rules.h452VideoPlayerHit && rules.h130HitChain;
		if (b == kButtonRight) {
			s.r.mediaEnded(v);
			return Opt<Common::String>(Common::String::format("skip video 0x%x", v));
		}
		if (chain) {
			if (at.isNone())
				return Opt<Common::String>();
			int32 x = at->first, y = at->second;
			Opt<Clickable> c = s.pressAt(x, y);
			if (c.isNone())
				return Opt<Common::String>();
			if (c->owner == VIDEO_OWNER)
				return Opt<Common::String>(Common::String::format(
					"click (%d,%d) ignored: video 0x%x playing there (H452; right click skips)", x, y, v));
			return Opt<Common::String>(
				Common::String::format("click 0x%x (class 0x%x) while video 0x%x plays", c->owner, c->cls, v));
		}
		return Opt<Common::String>(Common::String("click ignored: video playing (right click skips)"));
	}
	if (at.isNone())
		return Opt<Common::String>();
	int32 x = at->first, y = at->second;
	Opt<Clickable> c;
	if (b == kButtonRight)
		c = s.r.rightClick(x, y);
	else
		// C107: the button-up follows (hostRelease) — an IdeaIcon's answer waits for it
		c = s.pressAt(x, y);
	if (c.isNone())
		return Opt<Common::String>();
	return Opt<Common::String>(Common::String::format(b == kButtonRight ? "right click 0x%x (class 0x%x)" : "click 0x%x (class 0x%x)",
	                                                  c->owner, c->cls));
}

Opt<Common::String> hostRelease(Session &s, MouseButton b, Opt<Tup2<int32, int32> > at) {
	if (b != kButtonLeft || !s.r.buttonDown)
		return Opt<Common::String>();
	Opt<uint32> icon = s.r.w.ideaDrag;
	s.releaseAt(at);
	if (icon.isNone())
		return Opt<Common::String>();
	return Opt<Common::String>(Common::String::format("idea icon 0x%x released", *icon));
}

Opt<Common::String> hostWheel(Session &s, Opt<Tup2<int32, int32> > at, int32 lines) {
	if (at.isNone())
		return Opt<Common::String>();
	int32 x = at->first, y = at->second;
	if (!s.wheel(x, y, lines))
		return Opt<Common::String>();
	return Opt<Common::String>(Common::String::format("wheel %d at (%d,%d)", lines, x, y));
}

PointerShape hostMotion(Session &s, Opt<Tup2<int32, int32> > at) {
	// the intro: no cursor of the game is decoded there (port: the system pointer)
	if (s.introPlaying())
		return kPointerArrow;
	if (s.alt.msgbox.isSome())
		return kPointerArrow; // H2066: the state box (the system pointer)
	if (s.r.menuOpen) {
		// the menu: the system pointer (the game's cursor over the menu is not decoded)
		bool over = at.isSome() && s.menuHover(at->first, at->second).isSome();
		return over ? kPointerHand : kPointerArrow;
	}
	if (s.r.rewindBox) {
		// H1700: the box's buttons (the system pointer; the game's cursor over the box is not decoded)
		s.mouse = at;
		bool over = at.isSome() && rewindButtonAt(at->first, at->second).isSome();
		return over ? kPointerHand : kPointerArrow;
	}
	bool over = at.isSome() && s.hoverAt(at->first, at->second).isSome();
	if (at.isSome() && cursorShape(s).isSome())
		return kPointerHidden;
	else if (over)
		return kPointerHand;
	else
		return kPointerArrow;
}

bool gameCursorShown(const Session &s) {
	return !s.introPlaying()
		&& s.alt.msgbox.isNone()
		&& !s.r.menuOpen
		&& !s.r.rewindBox
		&& s.mouse.isSome()
		&& cursorShape(s).isSome();
}

Tup2<double, uint32> Voice::pos() const {
	return Tup2<double, uint32>(_pos, pcm->rate);
}

void Mix::fill(int16 *out, uint n) {
	const double outRate = (double)MAX<uint32>(rate, 1);
	const float vol = volume;
	for (uint k = 0; k < n; k++)
		out[k] = 0;
	for (uint vi = 0; vi < voices.size(); vi++) {
		Voice &v = voices[vi];
		const uint ch = (uint)MAX<uint16>(v.pcm->channels, 1);
		const double step = (double)v.pcm->rate / outRate * v.trim;
		const Common::Array<int16> &smp = v.pcm->samples;
		for (uint k = 0; k + 2 <= n; k += 2) {
			int16 *o = out + k;
			uint i = f64AsUsize(v._pos);
			if (i >= v.end) {
				if (!v.looped)
					break;
				v._pos = (double)v.start + (v._pos - (double)v.end);
				i = f64AsUsize(v._pos);
			}
			const uint li = i * ch;
			const int32 l = f32AsI32((float)(li < smp.size() ? smp[li] : 0) * vol);
			int32 r = l;
			if (ch > 1) {
				const uint ri = i * ch + 1;
				r = f32AsI32((float)(ri < smp.size() ? smp[ri] : 0) * vol);
			}
			o[0] = (int16)CLIP<int32>((int32)o[0] + l, -32768, 32767);
			o[1] = (int16)CLIP<int32>((int32)o[1] + r, -32768, 32767);
			v._pos += step;
		}
	}
	retain(voices, [](const Voice &v) { return v.looped || f64AsUsize(v._pos) < v.end; });
}

void Mix::sync(const Common::Array<AudioCue> &cues) {
	syncTo(cues, 0.0, 0.2, 0.0);
}

void Mix::syncTo(const Common::Array<AudioCue> &cues, double offsetS, double tolS, double maxTrim) {
	retain(voices, [&cues](const Voice &v) {
		for (uint i = 0; i < cues.size(); i++)
			if (cues[i].asset == v.asset)
				return true;
		return false;
	});
	for (uint ci = 0; ci < cues.size(); ci++) {
		const AudioCue &c = cues[ci];
		const double crate = (double)c.pcm->rate;
		const double tol = crate * tolS;
		double want = (double)c.pos + offsetS * crate;
		if (c.looped && c.end > c.start) {
			const double len = (double)(c.end - c.start);
			want = (double)c.start + remEuclid(want - (double)c.start, len);
		}
		want = CLIP(want, (double)c.start, (double)c.end);
		Voice *v = nullptr;
		for (uint i = 0; i < voices.size(); i++)
			if (voices[i].asset == c.asset) {
				v = &voices[i];
				break;
			}
		Voice nv;
		nv.asset = c.asset;
		nv.pcm = c.pcm;
		nv._pos = want;
		nv.start = c.start;
		nv.end = c.end;
		nv.looped = c.looped;
		nv.trim = 1.0;
		if (v != nullptr) {
			if (v->start != c.start || v->end != c.end || v->looped != c.looped || v->pcm.get() != c.pcm.get()) {
				*v = nv;
			} else if (fabs(v->_pos - want) > tol && !(c.looped && v->looped)) {
				v->_pos = want;
				v->trim = 1.0;
			} else if (!c.looped && !v->looped) {
				// a quarter of the error (s) per second, capped
				const double err = (want - v->_pos) / crate;
				v->trim = 1.0 + CLIP(err * 0.25, -maxTrim, maxTrim);
			}
		} else {
			voices.push_back(nv);
		}
	}
}

} // End of namespace XFiles
