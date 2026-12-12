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

#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/front/menu.h"
#include "xfiles/front/rewind.h"
#include "xfiles/front/text.h"

namespace XFiles {

namespace {

bool inside(Arr<int32, 4> r, int32 x, int32 y) {
	return x >= r[0] && x < r[2] && y >= r[1] && y < r[3];
}

/** A button: a 1-px border, filled inside. Rust `rewind::rect`. */
void buttonRect(Bytes &fb, Arr<int32, 4> r, Arr<byte, 3> border, Arr<byte, 3> fillC) {
	for (int32 y = MAX<int32>(r[1], 0); y < MIN<int32>(r[3], SCREEN_H); y++) {
		for (int32 x = MAX<int32>(r[0], 0); x < MIN<int32>(r[2], SCREEN_W); x++) {
			bool edge = x == r[0] || y == r[1] || x == r[2] - 1 || y == r[3] - 1;
			uint o = ((uint)y * SCREEN_W + (uint)x) * 3;
			const Arr<byte, 3> &c = edge ? border : fillC;
			fb[o] = c[0];
			fb[o + 1] = c[1];
			fb[o + 2] = c[2];
		}
	}
}

} // End of anonymous namespace

Opt<bool> rewindButtonAt(int32 x, int32 y) {
	if (inside(YES_RECT, x, y))
		return Opt<bool>(true);
	if (inside(NO_RECT, x, y))
		return Opt<bool>(false);
	return Opt<bool>();
}

/** Clock hook (from tick): true when the game does not run this tick. H1700: the box's modal loop — the game's queue
 * and clock stand still, the session clock runs on (the box's movie). H1703: the frozen game — its timers are paused
 * (the core), the players hold their frames (their start times move with the clock), the queue still runs. */
bool Session::rewindTick(uint64 dt) {
	if (r.rewindBox) {
		if (rewindT0.isNone())
			rewindT0 = now;
		now += dt;
		return true;
	}
	rewindT0.reset();
	if (r.frozen) {
		now += dt;
		for (uint i = 0; i < heads.size(); i++)
			heads[i].second += dt;
		for (uint i = 0; i < loops.size(); i++)
			loops[i].second += dt;
		if (bg.isSome())
			bg->second += dt;
		r.advance(now);
		r.run(100000);
		return true;
	}
	return false;
}

/** A click while the box shows: YES / NO, elsewhere nothing. */
void Session::rewindClick(int32 x, int32 y) {
	Opt<bool> b = rewindButtonAt(x, y);
	if (b.isNone())
		return;
	if (*b)
		rewindYes();
	else
		rewindNo();
}

/** NO (C255): the core's game end (no game running, the main menu), PrefClick 0x107be on the menu. */
void Session::rewindNo() {
	if (!r.rewindAnswer(false))
		return;
	menuTick(0);
	menu.sounds.push_back(tup(CLICK_SOUND, menu.clockMs));
	log.push_back("\"Try again?\": NO \xe2\x86\x92 the main menu (C255)");
}

/** YES (C244 / C245): a Load of the rewind snapshot — the last SaveGameState's state written as a save over the
 * session's gam (H1700), else the loaded save itself; a new game from its gam when the session neither loaded a save
 * nor took a snapshot (H1700, not traced). The new core continues the old one's histories and harness inputs. */
void Session::rewindYes() {
	if (!r.rewindAnswer(true))
		return;
	const Hdb *gam = r.w.gam;
	bool saved = gameStateId(*gam).isSome();
	Opt<SaveState> snap = r.rewindSnap.take();
	const char *what = saved ? "a Load of the loaded save (no SaveGameState since)" : "a new game (no save, no snapshot)";
	const Hdb *g = gam;
	bool load = saved;
	if (snap.isSome()) {
		Bytes b;
		Common::String e;
		if (snapshotBytes(*snap, b, &e)) {
			what = "a Load of the last SaveGameState's snapshot";
			ownedGams.push_back(Hdb::fromBytes(b));
			g = ownedGams.back().get();
			load = true;
		} else {
			log.push_back(Common::String::format("\"Try again?\": the snapshot could not be written (%s)", e.c_str()));
		}
	}
	History hist = r.takeHistory();
	Common::HashMap<uint32, Common::Array<bool> > seq = r.unevalSeq;
	r.unevalSeq.clear();
	Common::Array<uint32> picks = r.w.smolTracePicks;
	r.w.smolTracePicks.clear();
	Common::Array<bool> will = r.w.smolTraceWill;
	r.w.smolTraceWill.clear();
	reload(*g, load);
	r.continueHistory(hist);
	r.unevalSeq = seq;
	r.w.smolTracePicks = picks;
	r.w.smolTraceWill = will;
	log.push_back(Common::String::format("\"Try again?\": YES \xe2\x86\x92 %s", what));
}

/** The bytes of the rewind snapshot as a save (as saveBytes over the session's gam). */
bool Session::snapshotBytes(SaveState st, Bytes &out, Common::String *err) {
	for (uint i = 0; i < st.photos.size(); i++) {
		Photo &ph = st.photos[i];
		if (ph.thumb.empty()) {
			int16 rc[4];
			ph.rect(rc);
			Arr<int16, 4> ra = {rc[0], rc[1], rc[2], rc[3]};
			Opt<Tup2<uint32, Arr<int16, 4> > > frame(tup(ph.f68(), ra));
			Opt<Picture> pic = photoPicture(ph.picture(), frame);
			ph.thumb = Photo::thumbnail(pic.isSome() ? &*pic : nullptr);
		}
	}
	const Hdb *gam = r.w.gam;
	WriteReport rep;
	if (gameStateId(*gam).isSome())
		return saveWrite(*gam, st, out, rep, err);
	if (r.w.rules.h470SaveBuilder)
		return saveBuild(*gam, st, out, rep, err);
	if (_template.isNone()) {
		if (err)
			*err = "no save of the original to use as a template (H401)";
		return false;
	}
	Common::Path p = *_template;
	Common::SharedPtr<Hdb> tpl = Hdb::open(p, err);
	if (!tpl)
		return false;
	return saveWrite(*tpl, st, out, rep, err);
}

/** Compose the box screen (H1700). */
Bytes Session::renderRewind() {
	Bytes fb;
	fb.resize(SCREEN_W * SCREEN_H * 3);
	memset(fb.data(), 0, fb.size());
	uint64 t = satSub64(now, rewindT0.unwrapOr(now));
	Opt<Tup3<Bytes, uint, uint> > bf = boxFrame(t);
	if (bf.isSome())
		menuPut(fb, REWIND_BOX_X, REWIND_BOX_Y, bf->first, bf->second, bf->third);
	const TextFace *face = courier15Bold();
	auto tw = [face](const Common::String &s) -> int32 { return face ? face->width(s) : (int32)s.size() * 9; };
	auto draw = [face](Bytes &f, int32 x, int32 y, const Common::String &s) {
		const Arr<byte, 3> black = {0, 0, 0};
		if (face)
			face->draw(f, x, y, s, black);
		else
			fontText(f, x, y + 3, s, black);
	};
	draw(fb, (SCREEN_W - tw(REWIND_CAPTION)) / 2, 213, REWIND_CAPTION);
	Opt<bool> hover;
	if (mouse.isSome())
		hover = rewindButtonAt(mouse->first, mouse->second);
	struct Button {
		Arr<int32, 4> r;
		const char *label;
		bool yes;
	};
	const Button buttons[2] = {{YES_RECT, "YES", true}, {NO_RECT, "NO", false}};
	for (uint i = 0; i < 2; i++) {
		const Button &b = buttons[i];
		Arr<byte, 3> fillC = hover == Opt<bool>(b.yes) ? Arr<byte, 3>{70, 160, 210} : Arr<byte, 3>{40, 120, 175};
		buttonRect(fb, b.r, Arr<byte, 3>{120, 200, 235}, fillC);
		draw(fb, (b.r[0] + b.r[2] - tw(b.label)) / 2, b.r[1] + 5, b.label);
	}
	return fb;
}

/** The box movie's frame at `t` ms (held at its last frame): (rgb, w, h). */
Opt<Tup3<Bytes, uint, uint> > Session::boxFrame(uint64 t) {
	Opt<Clip> c = clip(REWIND_BOX);
	if (c.isNone())
		return Opt<Tup3<Bytes, uint, uint> >();
	Common::Path f = langFile(*c, gameLang);
	MoviePlayer *p = player(f);
	if (!p || !p->hasVideo())
		return Opt<Tup3<Bytes, uint, uint> >();
	uint64 d = MAX<uint64>(p->durationMs(), 1);
	bool shown = false;
	if (p->seek(MIN(t, d - 1), shown) && shown)
		return Opt<Tup3<Bytes, uint, uint> >(tup(p->rgb, p->width, p->height));
	return Opt<Tup3<Bytes, uint, uint> >();
}

} // End of namespace XFiles
