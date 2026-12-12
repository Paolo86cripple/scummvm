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

#ifndef XFILES_FRONT_HOST_H
#define XFILES_FRONT_HOST_H

#include "common/path.h"
#include "common/ptr.h"
#include "xfiles/front/altkeys.h"
#include "xfiles/media/audio.h"
#include "xfiles/world/types.h"

namespace XFiles {

class Session;
struct AudioCue;

/**
 * Port of Shiloh `front/host.rs`: the platform-independent part of an interactive front (Shiloh's SDL window and web
 * worker; here the ScummVM engine's event loop): what a key, a mouse button or a pointer move does to the Session, and
 * the software sound mixer that follows Session::audioCues. The platform only maps its events to these calls and moves
 * frames / samples out.
 *
 * Renamed against clashes in namespace XFiles: `key` -> hostKey, `alt` -> hostAlt, `request` -> hostRequest,
 * `volume` -> hostVolume, `button` -> hostButton, `release` -> hostRelease, `wheel` -> hostWheel, `motion` ->
 * hostMotion; enums `Button` -> MouseButton, `Pointer` -> PointerShape.
 * File-local in host.cpp: `save_screen_shown(s)` (the save / load screens 0x14269 / 0x142ca are shown), `alt_modal(s)`
 * (-> `const char *`, nullptr = None).
 */

/**
 * A key by name → the Windows virtual-key code the game receives (H174): Enter / Backspace / Tab / Space / Delete,
 * letters and digits (also keypad digits). `name` is an SDL key name ("Return", "A", "Keypad 7") or a DOM
 * `KeyboardEvent.key` ("Enter", "a", "7").
 */
Opt<uint32> vk(const Common::String &name);

/**
 * HYPOTHESIS H867 (static, the original's key filter FUN_00458280 / H660 + post-hoc `traces/fo-088.jsonl` k25: a `t:`
 * step typing a 12-character number with two '-', the ING field's KeyPress action 0xc69f executed 14 times): a typed
 * '-' / '.' / ',' is a WM_KEYDOWN of VK_OEM_MINUS / PERIOD / COMMA (not in that filter's ignore list → a key event with
 * key 0xbd / 0xbe / 0xbc, which the ING / login filter drops) and TranslateMessage's WM_CHAR (a second key event with
 * the character, kept) — two key events. Letters, digits and the space come as one (their keydown is ignored). The key
 * events of one typed character (`c` a Unicode scalar value), in order.
 */
Common::Array<uint32> keyEventsOfChar(uint32 c);
/** The WM_CHAR byte TranslateMessage adds after a keydown of VK_OEM_MINUS / PERIOD / COMMA (H867). */
Opt<uint32> charOfOemVk(uint32 vk);
/** The virtual key of a typed character (VkKeyScanA on a US layout): letters upper-cased, '-' / '.' / ',' → VK_OEM_* */
uint32 vkOfChar(uint32 c);

/** Space / Enter while media plays: end it now (fallback when a file cannot be decoded). False if nothing plays.
 * H2066 / H2063: the key closes the state box / ends Alt+P's pause instead; C241: keys skip no intro movie. */
bool endPlaying(Session &s);

/** H1660: Alt+X while the intro plays (WM_SYSKEYDOWN 'X' in the intro's loop FUN_00408cf0) ends the program (the
 * intro routine returns 0). False (nothing done) when no intro plays. */
bool introAbort(Session &s);

/** What the host must do after an input: the menu's New / Quit (H404) or a Load chosen on the load screen (H403).
 * Rust `enum HostReq` (tagged struct; build with the factories). */
struct HostReq {
	enum Tag {
		kHostReqNew,
		kHostReqQuit,
		/** Load(path): the save to switch the session to (a savefile name, see Slots in front.h) */
		kHostReqLoad
	} tag;
	Common::Path path; ///< Load

	HostReq() : tag(kHostReqNew) {}
	bool operator==(const HostReq &o) const { return tag == o.tag && path == o.path; }
	bool operator!=(const HostReq &o) const { return !(*this == o); }
	static HostReq New() { HostReq r; r.tag = kHostReqNew; return r; }
	static HostReq Quit() { HostReq r; r.tag = kHostReqQuit; return r; }
	static HostReq Load(const Common::Path &p) { HostReq r; r.tag = kHostReqLoad; r.path = p; return r; }
};

/** Rust `request`: take the session's pending host request (a host polls it after its inputs / ticks). */
Opt<HostReq> hostRequest(Session &s);

/**
 * Rust `key`: a key press (virtual-key code) to the focused InterfaceItem (H174); returns a log line.
 *
 * Esc (H169: the original's menu key path FUN_004525f0) opens the game's menu; on the save / load screens it goes to
 * the focused slot item (SaveKeyPress → SaveLoadComit(0), H403 — which of the two the original does there is not
 * traced); while the menu shows it is "Return" (port choice, H404). Other keys are ignored while the menu shows.
 * C241 (H1660): the intro's loop takes no key; H2066 / H2063: the state box closes / Alt+P's pause ends; H1700: the
 * "Try again?" box takes no key; H867: the keydown's WM_CHAR is a second key event.
 */
Common::String hostKey(Session &s, uint32 code);

/** Rust `alt`: an Alt key (H1868 / H2060: WM_SYSKEYDOWN, the original's Alt-key handler) — `vk` the key's virtual-key
 * code ('0'–'9', 'A'–'Z'), `shift` = Shift held too: altKey(). Alt keys never reach the focused item as key presses. */
AltOut hostAlt(Session &s, uint32 vk, bool shift);

/** Rust `volume`: HYPOTHESIS H406: the sound gain the game's preferences ask for — Pref Volume (var 0x3d3, 0..100,
 * H189; the dialogue / music / effect volumes 0x3d0..0x3d2 are not applied: which sounds they scale is not decoded);
 * 1.0 when unknown. */
float hostVolume(const Session &s);

/** Rust `host::Button` */
enum MouseButton {
	kButtonLeft,
	kButtonRight
};

/**
 * Rust `button`: a mouse button pressed at `at` (a 640×480 picture point; None = outside the picture). Returns a log
 * line.
 *
 * Right button while a video plays: skip it to its media end (Deactivation fires) — the user's way of skipping in the
 * original (E9: fo-010 intro, 0x204); whether in-game videos skip too is not traced. H322: a left click while a video
 * plays is not delivered (no Mouse Click in the traces) and does not end it — H1900: it goes through the hit chain,
 * where the playing video takes the movie area (H452, the band's full width H1901) and the dialogue box, the
 * movie-hotspot targets and the icon / inventory bands keep working (C220, C132). H1680 (hypothesis, port choice): not
 * while the save / load screen shows — it covers the video (menu → Load during the intro), and its Load / Save /
 * Cancel must take the click. C241: during the intro either button down ends the current movie only; H1700 / H1703 /
 * H2340: the rewind box, the frozen game, a menu screen.
 */
Opt<Common::String> hostButton(Session &s, MouseButton b, Opt<Tup2<int32, int32> > at);

/** Rust `release`: a mouse button released at `at` (None = outside the picture): the left button's up drops a dragged
 * IdeaIcon (C107: released on the icon → its idea's answer plays; H921 elsewhere). A log line when it dropped one. */
Opt<Common::String> hostRelease(Session &s, MouseButton b, Opt<Tup2<int32, int32> > at);

/** Rust `wheel`: the mouse wheel turned by `lines` notches at `at` (picture point; None = off the picture), `lines` < 0
 * = up (away from the user). HYPOTHESIS H1815 — a port convenience, the original has no wheel: Session::wheel. A log
 * line when something scrolled. */
Opt<Common::String> hostWheel(Session &s, Opt<Tup2<int32, int32> > at, int32 lines);

/** Rust `host::Pointer`: what the platform shows as its own pointer after a move (hostMotion()). */
enum PointerShape {
	/** H307 / H331: the game's cursor is drawn into the frame — hide the system pointer */
	kPointerHidden,
	/** over a clickable */
	kPointerHand,
	kPointerArrow
};

/** Rust `motion`: the pointer moved to `at` (picture point; None = outside the picture): hover goes to the core. */
PointerShape hostMotion(Session &s, Opt<Tup2<int32, int32> > at);

/** The game's cursor is drawn into the frame at the pointer now (hostMotion()'s kPointerHidden case, asked without a
 * move): a host whose pointer the controller drives draws its own only where this is false (front::pad). */
bool gameCursorShown(const Session &s);

/** One voice per sounding asset, nearest-sample resampling to the output rate. */
struct Voice {
	uint32 asset;
	// --- private in Rust ---
	Common::SharedPtr<Pcm> pcm;
	/** position in source frames (fractional) — Rust `pos` (a method has that name) */
	double _pos;
	uint start;
	uint end;
	bool looped;
	/** H1795: rate trim (1.0 = the source's rate) — a voice a little off its cue is pulled back gently, not moved */
	double trim;

	Voice() : asset(0), _pos(0.0), start(0), end(0), looped(false), trim(1.0) {}
	/** The position in source frames (the next frame mixed) and the source's sample rate (for the A/V sync probe). */
	Tup2<double, uint32> pos() const;
};

/** Software mixer (interleaved stereo int16 output). The default constructor = Rust `Default` (rate 0, volume 0). */
struct Mix {
	Common::Array<Voice> voices;
	uint32 rate;
	/** output gain, 0.0..=1.0 */
	float volume;

	Mix() : rate(0), volume(0.0f) {}
	/** Mix the voices into `out` (`n` int16 values, interleaved stereo); finished voices are dropped. */
	void fill(int16 *out, uint n);
	/** Make the voices follow the session's cues: new cues start at their position, voices without a cue stop, a voice
	 * more than 200 ms away from its cue is moved to it; a cue with another range (e.g. the menu's RIGHT.mov hover range
	 * of another item, H1770) restarts its voice. */
	void sync(const Common::Array<AudioCue> &cues);
	/** sync() with the cues taken `offsetS` later (H1795: the next frame mixed is heard that much after the picture of
	 * the cue's time is seen; clamped to the sound's range, wrapped for a loop) and a tolerance `tolS`. Within it, a
	 * non-looped voice's rate is trimmed by at most `maxTrim` (0.003 = 0.3 %, inaudible) towards its cue — the audio
	 * device's clock drifts from the wall clock the cues follow (H1795). */
	void syncTo(const Common::Array<AudioCue> &cues, double offsetS, double tolS, double maxTrim);
};

} // End of namespace XFiles

#endif
