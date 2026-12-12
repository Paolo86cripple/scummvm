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


#include "xfiles/front/altkeys.h"
#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/front/host.h"
#include "xfiles/front/settings.h"
#include "xfiles/world/dbox.h"

namespace XFiles {

namespace {

/** Rust `str::lines()`: split at '\n', a trailing "\r" stripped, no final empty line. */
Common::StringArray strLines(const Common::String &text) {
	Common::StringArray out;
	uint start = 0;
	const uint n = text.size();
	while (start < n) {
		uint e = start;
		while (e < n && text[e] != '\n')
			e++;
		uint le = e;
		if (le > start && text[le - 1] == '\r')
			le--;
		out.push_back(Common::String(text.c_str() + start, le - start));
		start = e + 1;
	}
	return out;
}

/** The state box in the port's dialog style (the settings screen's colours, Arial 12), centred, with an OK button. */
void drawBox(Bytes &fb, const Common::String &text) {
	const Arr<byte, 3> BG = {10, 16, 20};
	const Arr<byte, 3> LINE = {40, 70, 90};
	const Arr<byte, 3> FG = {200, 215, 220};
	const Arr<byte, 3> ACCENT = {120, 200, 240};
	const Common::StringArray lines = strLines(text);
	const int32 w = 360, h = 52 + 18 * (int32)lines.size() + 30;
	const int32 x0 = (SCREEN_W - w) / 2, y0 = (SCREEN_H - h) / 2;
	fill(fb, x0, y0, x0 + w, y0 + h, BG);
	rect(fb, x0, y0, x0 + w - 1, y0 + h - 1, LINE);
	settingsLabel(fb, x0 + 14, y0 + 10, "The X-Files", ACCENT);
	for (uint i = 0; i < lines.size(); i++)
		settingsLabel(fb, x0 + 14, y0 + 36 + 18 * (int32)i, lines[i], FG);
	const int32 bx = x0 + w / 2 - 30, by = y0 + h - 34;
	rect(fb, bx, by, bx + 60, by + 22, ACCENT);
	settingsLabel(fb, bx + 22, by + 4, "OK", FG);
}

const char *onOff(bool b) {
	return b ? "on" : "off";
}

} // End of anonymous namespace

void Fps::push(uint64 ms) {
	if (ring.size() < FPS_SAMPLES)
		ring.push_back(ms);
	else
		ring[next] = ms;
	next = (next + 1) % FPS_SAMPLES;
}

uint32 Fps::fps() const {
	uint64 sum = 0;
	for (uint i = 0; i < ring.size(); i++)
		sum += ring[i];
	if (sum == 0)
		return 0;
	return (uint32)(1000 * (uint64)ring.size() / sum);
}

bool AltOut::operator==(const AltOut &o) const {
	if (tag != o.tag || pct != o.pct || on != o.on)
		return false;
	if (name == nullptr || o.name == nullptr)
		return name == o.name;
	return strcmp(name, o.name) == 0;
}

Common::String AltOut::describe() const {
	switch (tag) {
	case kAltNone:
		return Common::String();
	case kAltVolume:
		return Common::String::format("Alt: volume %u %%", pct);
	case kAltPref:
		return Common::String::format("Alt: %s %s", name ? name : "", onOff(on));
	case kAltCaptions:
		return Common::String::format("Alt+C: captions %s", onOff(on));
	case kAltPause:
		return Common::String::format("Alt+P: %s", on ? "paused (any key resumes)" : "resumed");
	case kAltSaveScreen:
		return "Alt+S: the save screen";
	case kAltExit:
		return "Alt+X: exit";
	case kAltFps:
		return Common::String::format("Shift+Alt+F: FPS counter %s", onOff(on));
	case kAltHotspots:
		return Common::String::format("Shift+Alt+H: hotspots %s", onOff(on));
	case kAltStateBox:
		return "Shift+Alt+I: state box";
	default:
		return Common::String();
	}
}

uint32 volumePct(uint32 digit) {
	return MIN<uint32>((MIN<uint32>(digit, 9) * 100 + 4) / 9, 100);
}

Common::String stateText(const Session &s) {
	int32 v[5];
	for (uint i = 0; i < 5; i++)
		v[i] = s.r.w.vars.get(STATE_VARS[i]).unwrapOr(0);
	return Common::String::format("Node %u\nScores: Asta %d, Loss %d, Paranoia %d, X-Track %d", (uint32)v[0], v[1], v[2],
	                              v[3], v[4]);
}

AltOut altKey(Session &s, uint32 vk, bool shift) {
	// C241: the intro's loop takes Alt+X only (introAbort)
	if (s.introPlaying()) {
		if (vk == 0x58 && introAbort(s))
			return AltOut::Exit();
		return AltOut::None();
	}
	// the state box is modal: its key closes it (hostKey)
	if (s.alt.msgbox.isSome()) {
		s.alt.msgbox = Opt<Common::String>();
		return AltOut::None();
	}
	// H2063: while paused only Alt+P / Alt+X act; other keys resume (hostKey)
	if (s.alt.paused && vk != 0x50 && vk != 0x58) {
		altResume(s);
		return AltOut::Pause(false);
	}
	if (vk >= 0x30 && vk <= 0x39)
		return AltOut::Volume(volumePct(vk - 0x30));
	if (vk == 0x46 && shift) {
		const bool on = s.alt.fps.isNone();
		s.alt.fps = on ? Opt<Fps>(Fps()) : Opt<Fps>();
		return AltOut::Fps(on);
	}
	if (vk == 0x48 && shift) {
		s._overlay = !s._overlay;
		return AltOut::Hotspots(s._overlay);
	}
	if (vk == 0x49 && shift) {
		s.alt.msgbox = Opt<Common::String>(stateText(s));
		return AltOut::StateBox();
	}
	if (vk == 0x43) {
		const bool on = !s.r.w.closedCaptioning();
		s.r.setClosedCaptioning(on);
		return AltOut::Captions(on);
	}
	if (vk == 0x50) {
		const bool on = !s.alt.paused;
		if (s.r.altPause(on)) {
			s.alt.paused = on;
			return AltOut::Pause(on);
		}
		return AltOut::None();
	}
	if (vk == 0x53) {
		if (s.r.altSaveScreen())
			return AltOut::SaveScreen();
		return AltOut::None();
	}
	if (vk == 0x58) {
		if (s.alt.paused)
			altResume(s);
		return AltOut::Exit();
	}
	for (uint i = 0; i < PREF_KEYS.size(); i++) {
		if (PREF_KEYS[i].first == vk) {
			Opt<bool> on = s.r.altTogglePref(PREF_KEYS[i].second);
			if (on.isNone())
				return AltOut::None();
			return AltOut::Pref(PREF_KEYS[i].third, *on);
		}
	}
	return AltOut::None();
}

void altResume(Session &s) {
	const bool was = s.alt.paused;
	s.alt.paused = false;
	if (was)
		s.r.altPause(false);
}

void altDraw(const Session &s, Bytes &fb) {
	if (s.alt.fps.isSome()) {
		const Common::String t = Common::String::format("FPS %u", s.alt.fps->fps());
		fill(fb, 2, 2, 8 + (int32)t.size() * 8, 18, Arr<byte, 3>{0, 0, 0});
		fontText(fb, 6, 5, t, Arr<byte, 3>{255, 255, 0});
	}
	if (s.alt.msgbox.isSome())
		drawBox(fb, *s.alt.msgbox);
}

} // End of namespace XFiles
