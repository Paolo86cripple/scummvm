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

#include "xfiles/front/front.h"
#include "xfiles/front/intro.h"

namespace XFiles {

/** The cold start up to the first interactive screen: the startup (H69) and then the intro movies (H1660) or the main
 * menu at once. kStartNewGame runs New Game as before. */
void Session::boot(IntroStart start) {
	// C86: the application reads the host's Preferences before anything runs (the intro's PrefSkipIntro, the menu)
	applyHostPrefs();
	if (start == kStartNewGame) {
		r.newGame();
		return;
	}
	r.boot();
	Opt<int32> v = r.w.vars.get(VAR_SKIP_INTRO);
	bool skip = v.isSome() && *v != 0;
	// the first movie's media missing → no intro (H1660)
	if (start == kStartIntro && !skip && clip(INTRO_MOVIES[0]).isSome()) {
		intro = Intro();
		log.push_back(Common::String::format("H1660: intro movie 0x%x", INTRO_MOVIES[0]));
		introSettle();
	} else {
		introDone();
	}
}

bool Session::introPlaying() const {
	return intro.isSome();
}

Opt<uint32> Session::introMovie() const {
	if (intro.isNone())
		return Opt<uint32>();
	return Opt<uint32>(INTRO_MOVIES[intro->i]);
}

/** A button down (C241): the current movie ends, the next one starts. */
Opt<Common::String> Session::introSkip() {
	Opt<uint32> a = introMovie();
	if (a.isNone())
		return Opt<Common::String>();
	introNext();
	return Opt<Common::String>(Common::String::format("H1660: intro movie 0x%x skipped", *a));
}

void Session::introTick(uint64 dt) {
	if (intro.isNone())
		return;
	intro->clockMs += dt;
	introSettle();
}

/** Movies whose time is up (or that do not open) end; past the last, the main menu. */
void Session::introSettle() {
	while (intro.isSome()) {
		uint32 a = INTRO_MOVIES[intro->i];
		uint64 since = intro->clockMs - intro->t0, t0 = intro->t0;
		uint64 len = (clip(a).isSome() && introHasVideo(a)) ? duration(a) : 0;
		if (since < len)
			return;
		// C240: the next movie starts at the previous one's end (not at the tick that noticed it)
		uint64 end = t0 + len;
		introNext();
		if (intro.isSome())
			intro->t0 = end;
	}
}

bool Session::introHasVideo(uint32 a) {
	Opt<Clip> c = clip(a);
	if (c.isNone())
		return false;
	MoviePlayer *p = player(c->file);
	return p && p->hasVideo();
}

void Session::introNext() {
	if (intro.isNone())
		return;
	intro->i += 1;
	intro->t0 = intro->clockMs;
	if (intro->i >= INTRO_MOVIES.size()) {
		intro.reset();
		introDone();
	} else {
		uint32 a = INTRO_MOVIES[intro->i];
		log.push_back(Common::String::format("H1660: intro movie 0x%x", a));
	}
}

/** H1661: the intro is over — the main-menu object is built. */
void Session::introDone() {
	r.openMainMenu();
	log.push_back("H1661: main menu (no game running)");
}

/** The intro frame: the current movie centred on black. */
Bytes Session::renderIntro() {
	Bytes fb;
	fb.resize(SCREEN_W * SCREEN_H * 3);
	memset(fb.data(), 0, fb.size());
	if (intro.isNone())
		return fb;
	const Intro it = *intro;
	uint32 a = INTRO_MOVIES[it.i];
	Opt<Clip> c = clip(a);
	if (c.isNone())
		return fb;
	Opt<Picture> op = frame(*c, introPictureMs(it), false, gameLang);
	if (op.isSome()) {
		const Picture &p = *op;
		uint w = p.width;
		uint h = p.width * 3 != 0 ? MIN<uint>(p.rgb.size() / (p.width * 3), p.height) : 0;
		int32 x0 = (SCREEN_W - (int32)w) / 2;
		int32 y0 = (SCREEN_H - (int32)h) / 2;
		for (uint y = 0; y < h; y++) {
			int32 sy = y0 + (int32)y;
			if (!(sy >= 0 && sy < SCREEN_H))
				continue;
			int32 xa = MAX<int32>(x0, 0);
			int32 xb = MIN<int32>(x0 + (int32)w, SCREEN_W);
			if (xb <= xa)
				continue;
			uint s = (y * w + (uint)(xa - x0)) * 3;
			uint d = ((uint)sy * SCREEN_W + (uint)xa) * 3;
			uint n = (uint)(xb - xa) * 3;
			memcpy(&fb[d], &p.rgb[s], n);
		}
	}
	return fb;
}

/** H1795: the intro movie's time the picture shows — its clock less the picture delay (avDelay). */
uint64 Session::introPictureMs(const Intro &it) const {
	return satSub64(it.clockMs - it.t0, avDelay);
}

/** The intro movie's sound track (port assumption: it plays with the picture). */
Common::Array<AudioCue> Session::introAudio() {
	Common::Array<AudioCue> out;
	if (intro.isNone())
		return out;
	const Intro it = *intro;
	uint32 a = INTRO_MOVIES[it.i];
	Common::SharedPtr<Pcm> pcm = sound(a);
	if (!pcm)
		return out;
	uint total = pcm->frames();
	uint pos = (uint)((it.clockMs - it.t0) * (uint64)pcm->rate / 1000);
	if (pos >= total)
		return out;
	AudioCue cue;
	cue.asset = a;
	cue.pcm = pcm;
	cue.pos = pos;
	cue.start = 0;
	cue.end = total;
	cue.looped = false;
	out.push_back(cue);
	return out;
}

} // End of namespace XFiles
