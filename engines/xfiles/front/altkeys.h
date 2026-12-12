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

#ifndef XFILES_FRONT_ALTKEYS_H
#define XFILES_FRONT_ALTKEYS_H

#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/altkeys.rs`: the original's Alt hotkeys (WM_SYSKEYDOWN → the app's Alt-key handler
 * FUN_0046c390, H1868) for both fronts: altKey() does what the key does to the Session and tells the host what is its
 * part (volume, exit, the settings that follow). Static only (a static pass + this module's, H2060–H2069), NOT traced.
 *
 * | keys | original (the handler's case) | port |
 * |---|---|---|
 * | Alt+0…9 | 0x30–0x39: the master volume preference = (max / 9) × digit | the port's volume setting := digit × 100 / 9 % (H2061) |
 * | Alt+A | 0x41: the Artificial Intuition preference and variable 0x369 := its negation, then the AI icon is refreshed | var 0x369 flipped (H2062) |
 * | Alt+M / R / T / V | 0x4d / 0x52 / 0x54 / 0x56: the matching preference flipped (no variable written) | vars 0x3d9 / 0x3d6 / 0x3da / 0x1072 flipped (H2062) |
 * | Alt+C | 0x43: closed captions (H343) | the F3 toggle |
 * | Alt+P | 0x50: pause — freeze + layout 0xf5e8, again = resume | the same; any key / click resumes too (H2063) |
 * | Alt+S | 0x53: the save screen | the save screen (H2064) |
 * | Alt+X | 0x58: freeze, then exit | the window quits; the web does nothing (H2065) |
 * | Shift+Alt+F | 0x46: FPS counter (20 frame times, 1000 / avg) | drawn top-left (H2067) |
 * | Shift+Alt+H | 0x48: hotspot overlay (likely) | F1's overlay (H2068) |
 * | Shift+Alt+I | 0x49: a MessageBox with the current node and the four scores (Asta, Loss, Paranoia, XTrack) | a port-drawn box (H2066) |
 *
 * Not done: Alt+L (an empty function), Shift+Alt+J (the Typist text effect off — not modelled).
 *
 * Renamed: `resume` -> altResume, `draw` -> altDraw. File-local in altkeys.cpp: `draw_box(fb, text)` (the state box in
 * the port's dialog style, its colours BG / LINE / FG / ACCENT).
 */

/** H2062: Alt+letter → the boolean Preference variable it flips, with its name (PREF_VARS, H189): (vk, var, name). */
const Arr<Tup3<uint32, uint32, const char *>, 5> PREF_KEYS = {
	Tup3<uint32, uint32, const char *>(0x41, 0x369, "Artificial Intuition"),
	Tup3<uint32, uint32, const char *>(0x4d, 0x3d9, "Subliminal Messages"),
	Tup3<uint32, uint32, const char *>(0x52, 0x3d6, "Rollover Text"),
	Tup3<uint32, uint32, const char *>(0x54, 0x3da, "Transitions"),
	Tup3<uint32, uint32, const char *>(0x56, 0x1072, "High Quality Video"),
};

/** H2066: the state box's variables — iCurrNode, iAstaScore, iUberLoss, iUberParanoia, iUberXTrack (names from
 * XFiles.gam). */
const Arr<uint32, 5> STATE_VARS = {0x4c3, 0x583, 0x35c, 0x35b, 0x35a};

/** H2067: the FPS counter's ring of frame times (20 entries). */
const uint FPS_SAMPLES = 20;

/** H2067: a ring of the last FPS_SAMPLES frame times. */
struct Fps {
	// --- private in Rust ---
	Common::Array<uint64> ring;
	uint next;

	Fps() : next(0) {}
	bool operator==(const Fps &o) const { return ring == o.ring && next == o.next; }
	void push(uint64 ms);
	/** 1000 / the average frame time (0 with no samples / zero times). */
	uint32 fps() const;
};

/** The Alt keys' display state (port side). The default constructor = Rust `Default`. */
struct AltState {
	/** H2063: Alt+P's pause is on (the core's freeze + layout 0xf5e8) */
	bool paused;
	/** H2066: the Shift+Alt+I box's text (shown until a key / a click; the game stands still meanwhile) */
	Opt<Common::String> msgbox;
	/** H2067: the FPS counter (Shift+Alt+F) — the last frame times, ms */
	Opt<Fps> fps;

	AltState() : paused(false) {}
};

/** What an Alt key did — the host's part is in the variant. Rust `enum AltOut` (tagged struct; build with the
 * factories). */
struct AltOut {
	enum Tag {
		/** nothing (not an Alt hotkey, or not now) */
		kAltNone,
		/** H2061: the host's volume setting := this percent: Volume(pct) */
		kAltVolume,
		/** H2062: a Preference flipped (its name, its new value): Pref(name, on) */
		kAltPref,
		/** closed captions on / off (the host's `captions` setting follows): Captions(on) */
		kAltCaptions,
		/** H2063: paused / resumed: Pause(on) */
		kAltPause,
		/** H2064: the save screen opened */
		kAltSaveScreen,
		/** H2065: exit (the window quits; the web ignores it) */
		kAltExit,
		/** H2067: the FPS counter on / off: Fps(on) */
		kAltFps,
		/** H2068: the hotspot overlay on / off (the host's `overlay` setting follows): Hotspots(on) */
		kAltHotspots,
		/** H2066: the state box shows */
		kAltStateBox
	} tag;
	uint32 pct;       ///< Volume
	const char *name; ///< Pref (a static string)
	bool on;          ///< Pref, Captions, Pause, Fps, Hotspots

	AltOut() : tag(kAltNone), pct(0), name(nullptr), on(false) {}
	/** Field-wise (`name` by string content, as Rust's &str ==). */
	bool operator==(const AltOut &o) const;
	bool operator!=(const AltOut &o) const { return !(*this == o); }

	static AltOut make(Tag t) { AltOut a; a.tag = t; return a; }
	static AltOut None() { return make(kAltNone); }
	static AltOut Volume(uint32 pct_) { AltOut a = make(kAltVolume); a.pct = pct_; return a; }
	static AltOut Pref(const char *name_, bool on_) { AltOut a = make(kAltPref); a.name = name_; a.on = on_; return a; }
	static AltOut Captions(bool on_) { AltOut a = make(kAltCaptions); a.on = on_; return a; }
	static AltOut Pause(bool on_) { AltOut a = make(kAltPause); a.on = on_; return a; }
	static AltOut SaveScreen() { return make(kAltSaveScreen); }
	static AltOut Exit() { return make(kAltExit); }
	static AltOut Fps(bool on_) { AltOut a = make(kAltFps); a.on = on_; return a; }
	static AltOut Hotspots(bool on_) { AltOut a = make(kAltHotspots); a.on = on_; return a; }
	static AltOut StateBox() { return make(kAltStateBox); }

	/** A log line ("" for None). */
	Common::String describe() const;
};

/** H2061: Alt+digit's volume in percent — the original's (max / 9) × digit with the port's max 100, rounded (Alt+0 =
 * silence, Alt+9 = full). */
uint32 volumePct(uint32 digit);

/** H2066: the state box's text — the same five values as the original's box, in the port's own wording. */
Common::String stateText(const Session &s);

/** The key `vk` (a Windows virtual-key code: '0'–'9', 'A'–'Z') pressed with Alt (and Shift when `shift`): what it does.
 * The session's part is done here; the host does its part from the result. */
AltOut altKey(Session &s, uint32 vk, bool shift);

/** Rust `altkeys::resume`: H2063: Alt+P's pause ends (Alt+P again, any key, a click). */
void altResume(Session &s);

/** Rust `altkeys::draw`: H2066 / H2067: the state box and the FPS counter over a frame. */
void altDraw(const Session &s, Bytes &fb);

} // End of namespace XFiles

#endif
