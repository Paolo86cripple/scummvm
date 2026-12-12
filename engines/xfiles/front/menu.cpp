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


#include "xfiles/front/menu.h"
#include "xfiles/front/front.h"
#include "xfiles/front/intro.h"
#include "xfiles/world/dbox.h"

namespace XFiles {

namespace {

bool inside(const Arr<int32, 4> &r, int32 x, int32 y) {
	return x >= r[0] && x < r[2] && y >= r[1] && y < r[3];
}

/** Rust's `{:?}` of a MenuChoice. */
const char *choiceName(MenuChoice c) {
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

} // End of anonymous namespace

Opt<uint> MenuUi::itemAt(int32 x, int32 y, bool gameRunning) {
	for (uint i = 0; i < MENU_ITEMS.size(); i++)
		if (inside(MENU_ITEMS[i].rect, x, y) && (MENU_ITEMS[i].choice != kMenuSave || gameRunning))
			return Opt<uint>(i);
	return Opt<uint>();
}

uint64 MenuUi::restStart() const {
	return opened + (first ? LEFT_INTRO_MS : 0);
}

bool MenuUi::opening() const {
	return first && clockMs < restStart() + IDLE_MS;
}

uint64 MenuUi::leftTime() const {
	const uint64 end = LEFT_INTRO_MS - 1;
	if (first)
		return MIN<uint64>(clockMs - opened, end);
	return end;
}

uint64 MenuUi::rightTime() const {
	// a click seeks to the item's chosen time
	if (chosen.isSome())
		return MENU_ITEMS[chosen->first].chosen;
	if (hover.isSome()) {
		const MenuItem &it = MENU_ITEMS[hover->first];
		return MIN<uint64>(it.hover + (clockMs - hover->second), it.chosen);
	}
	if (first)
		return MIN<uint64>(satSub64(clockMs, restStart()), IDLE_MS);
	return IDLE_MS;
}

Opt<Tup3<uint64, uint64, uint64> > MenuUi::rightPlaying() const {
	if (chosen.isSome())
		return Opt<Tup3<uint64, uint64, uint64> >();
	if (hover.isSome()) {
		const MenuItem &it = MENU_ITEMS[hover->first];
		const uint64 at = it.hover + (clockMs - hover->second);
		if (at < it.chosen)
			return Opt<Tup3<uint64, uint64, uint64> >(Tup3<uint64, uint64, uint64>(it.hover, it.chosen, at));
		return Opt<Tup3<uint64, uint64, uint64> >();
	}
	const uint64 r0 = restStart();
	if (first && clockMs >= r0 && clockMs - r0 < IDLE_MS)
		return Opt<Tup3<uint64, uint64, uint64> >(Tup3<uint64, uint64, uint64>(0, IDLE_MS, clockMs - r0));
	return Opt<Tup3<uint64, uint64, uint64> >();
}

Opt<MenuChoice> Session::menuHover(int32 x, int32 y) {
	// H2344: no hover (no item / TOPro reaction, no hover sound) during the first opening; the last position counts
	// at its end (the queued WM_MOUSEMOVE)
	if (menu.opening()) {
		if (!menu.pending.empty() && menu.pending.back().tag == MenuInput::kMenuInputMove) {
			menu.pending.back().x = x;
			menu.pending.back().y = y;
		} else {
			menu.pending.push_back(MenuInput::Move(x, y));
		}
		return Opt<MenuChoice>();
	}
	const uint64 t = menu.clockMs;
	Opt<uint> it = MenuUi::itemAt(x, y, r.gameRunning);
	Opt<uint> cur;
	if (menu.hover.isSome())
		cur = Opt<uint>(menu.hover->first);
	if (it != cur) {
		if (it.isSome())
			menu.hover = Opt<Tup2<uint, uint64> >(Tup2<uint, uint64>(*it, t));
		else
			menu.hover = Opt<Tup2<uint, uint64> >();
	}
	const bool top = inside(TOP_RECT, x, y);
	if (top != menu.top.isSome())
		menu.top = top ? Opt<uint64>(t) : Opt<uint64>();
	if (it.isNone())
		return Opt<MenuChoice>();
	return Opt<MenuChoice>(MENU_ITEMS[*it].choice);
}

Opt<MenuChoice> Session::menuClick(int32 x, int32 y) {
	// H2344: a click during the first opening is held and handled at its end (fo-226: the bot's click at 59.8 reached
	// the window proc at 62.367, RIGHT.mov's wait end, and started the New Game)
	if (menu.opening()) {
		menu.pending.push_back(MenuInput::Click(x, y));
		return Opt<MenuChoice>();
	}
	Opt<uint> i = MenuUi::itemAt(x, y, r.gameRunning);
	if (i.isNone())
		return Opt<MenuChoice>();
	const MenuChoice c = MENU_ITEMS[*i].choice;
	menu.chosen = Opt<Tup2<uint, uint64> >(Tup2<uint, uint64>(*i, menu.clockMs));
	menu.sounds.push_back(Tup2<uint32, uint64>(CLICK_SOUND, menu.clockMs));
	menuChoose(c);
	return Opt<MenuChoice>(c);
}

void Session::menuChoose(MenuChoice c0) {
	// C243 (H1625 REFUTED, H1662 REFUTED for a game end): with no game running "Return" starts a new game — PrefClick,
	// the startup list 0x66d6, transition_new 0x2b3, 0x6298 (C240's New Game); H1701: the cold start's menu (no
	// game ever ran) the same (not traced)
	MenuChoice c = c0;
	if (c0 == kMenuResume && !r.gameRunning) {
		log.push_back("menu: Return with no game running → New Game (C243)");
		c = kMenuNew;
	}
	if (c == kMenuNew || c == kMenuQuit)
		menu.request = Opt<MenuChoice>(c);
	r.menuChoose(c);
	log.push_back(Common::String::format("menu: %s", choiceName(c)));
}

void Session::menuTick(uint64 dt) {
	const bool open = r.menuOpen;
	if (open && !menu.shown) {
		const uint64 clock = menu.clockMs;
		// C290: the opening movies only at the program's first menu (the flag is set after them; no game ran: the
		// cold start's menu) and not with PrefSkipIntro
		Opt<int32> sk = r.w.vars.get(VAR_SKIP_INTRO);
		const bool skip = sk.isSome() && *sk != 0;
		const bool first = !menu.seen && !r.gameRunning && !skip;
		MenuUi m;
		m.clockMs = clock;
		m.opened = clock;
		m.shown = true;
		m.first = first;
		m.seen = true;
		m.request = menu.request;
		menu = m;
	}
	menu.shown = open;
	if (open)
		menu.clockMs += dt;
	// H2344: the opening's end delivers the input held during it, in order (the rest dropped once the menu closes)
	if (open && !menu.pending.empty() && !menu.opening()) {
		Common::Array<MenuInput> evs;
		evs.swap(menu.pending);
		for (uint i = 0; i < evs.size(); i++) {
			if (!r.menuOpen)
				break;
			const MenuInput ev = evs[i];
			if (ev.tag == MenuInput::kMenuInputMove)
				menuHover(ev.x, ev.y);
			else
				menuClick(ev.x, ev.y);
		}
	}
	const uint64 c = menu.clockMs;
	retain(menu.sounds, [c](const Tup2<uint32, uint64> &s) { return c - s.second < 3000; });
}

Opt<Tup3<Bytes, uint, uint> > Session::menuMovie(uint32 asset, uint64 t, bool looped) {
	Opt<Clip> c = clip(asset);
	if (c.isNone())
		return Opt<Tup3<Bytes, uint, uint> >();
	const Common::Path f = langFile(*c, gameLang);
	MoviePlayer *p = player(f);
	if (p == nullptr)
		return Opt<Tup3<Bytes, uint, uint> >();
	if (!p->hasVideo())
		return Opt<Tup3<Bytes, uint, uint> >();
	const uint64 mt = movieTime(*c, t, looped, p->durationMs());
	bool shown = false;
	if (p->seek(mt, shown) && shown)
		return Opt<Tup3<Bytes, uint, uint> >(Tup3<Bytes, uint, uint>(p->rgb, p->width, p->height));
	return Opt<Tup3<Bytes, uint, uint> >();
}

Bytes Session::renderMenu() {
	Bytes fb;
	fb.resize((uint)(SCREEN_W * SCREEN_H * 3));
	for (uint i = 0; i < fb.size(); i++)
		fb[i] = 0;
	const uint64 since = menu.clockMs - menu.opened;
	const uint64 topT = menu.top.isSome() ? menu.clockMs - *menu.top : 0;
	const uint64 rightT = menu.rightTime();
	const uint64 midT = satSub64(menu.clockMs, menu.restStart());
	// H2341: during the first opening's LEFTmain.mov intro only LEFTmain (and RIGHT.mov at its start, black) shows —
	// MIDloop.mov and TOPro.mov come with the rest at LEFTmain's end (C290; the original's shot fo-226 c049.9)
	const bool introPhase = menu.first && menu.clockMs < menu.restStart();
	struct Layer {
		uint32 asset;
		int32 x, y;
		uint64 t;
		bool looped;
	};
	const Layer layers[4] = {
		{MENU_LEFT.first, MENU_LEFT.second, MENU_LEFT.third, menu.leftTime(), false},
		{MENU_MID.first, MENU_MID.second, MENU_MID.third, midT, true},
		{MENU_TOP.first, MENU_TOP.second, MENU_TOP.third, topT, true},
		{MENU_RIGHT.first, MENU_RIGHT.second, MENU_RIGHT.third, rightT, false},
	};
	for (uint i = 0; i < 4; i++) {
		const Layer &l = layers[i];
		if (introPhase && (l.asset == MENU_MID.first || l.asset == MENU_TOP.first))
			continue;
		Opt<Tup3<Bytes, uint, uint> > m = menuMovie(l.asset, l.t, l.looped);
		if (m.isSome())
			menuPut(fb, l.x, l.y, Slice<byte>(m->first), m->second, m->third);
	}
	// H823: return.pic ("Return", English in this build) only while a game runs (fo-086 k01: "Return" in
	// the Esc menu); after a game end RIGHT.mov's own label "Return" shows (fo-091 k14)
	const bool idle = !menu.first || since >= LEFT_INTRO_MS + IDLE_MS;
	if (r.gameRunning && menu.hover.isNone() && menu.chosen.isNone() && idle) {
		const Picture *pp = picture(RETURN_PIC.first);
		if (pp != nullptr) {
			const Picture p = *pp;
			blit(fb, RETURN_PIC.second, RETURN_PIC.third, p);
		}
	}
	return fb;
}

Common::Array<AudioCue> Session::menuAudio() {
	Common::Array<AudioCue> out;
	const MenuUi &m = menu;
	const uint64 clock = m.clockMs;
	const uint64 r0 = m.restStart();
	// (asset, range start ms, range end ms or None = the whole track, time in the range ms, looped)
	struct Want {
		uint32 a;
		uint64 s0;
		Opt<uint64> s1;
		uint64 t;
		bool looped;
		Want(uint32 a_, uint64 s0_, Opt<uint64> s1_, uint64 t_, bool l_) : a(a_), s0(s0_), s1(s1_), t(t_), looped(l_) {}
	};
	Common::Array<Want> v;
	if (clock >= r0)
		v.push_back(Want(MID_SOUND, 0, Opt<uint64>(), clock - r0, true));
	for (uint i = 0; i < m.sounds.size(); i++)
		v.push_back(Want(m.sounds[i].first, 0, Opt<uint64>(), clock - m.sounds[i].second, false));
	if (m.first && clock - m.opened < LEFT_INTRO_MS)
		v.push_back(Want(MENU_LEFT.first, 0, Opt<uint64>(LEFT_INTRO_MS), clock - m.opened, false));
	Opt<Tup3<uint64, uint64, uint64> > rp = m.rightPlaying();
	if (rp.isSome())
		v.push_back(Want(MENU_RIGHT.first, rp->first, Opt<uint64>(rp->second), rp->third - rp->first, false));
	if (m.top.isSome())
		v.push_back(Want(MENU_TOP.first, 0, Opt<uint64>(), clock - *m.top, true));
	for (uint i = 0; i < v.size(); i++) {
		const Want &w = v[i];
		Common::SharedPtr<Pcm> pcm = sound(w.a);
		if (!pcm)
			continue;
		const uint64 total = pcm->frames();
		const uint64 rate = pcm->rate;
		// Rust usize is 64-bit on Shiloh's hosts: keep the arithmetic in uint64
		const uint64 start = MIN<uint64>(w.s0 * rate / 1000, total);
		const uint64 end = w.s1.isSome() ? MIN<uint64>(*w.s1 * rate / 1000, total) : total;
		if (end <= start)
			continue;
		const uint64 t = w.t * rate / 1000;
		const uint64 pos = start + (w.looped ? t % (end - start) : t);
		if (pos >= end)
			continue;
		AudioCue cue;
		cue.asset = w.a;
		cue.pcm = pcm;
		cue.pos = (uint)pos;
		cue.start = (uint)start;
		cue.end = (uint)end;
		cue.looped = w.looped;
		out.push_back(cue);
	}
	return out;
}

void menuPut(Bytes &fb, int32 x, int32 y, Slice<byte> px, uint w, uint h) {
	for (uint row = 0; row < h; row++) {
		const int32 sy = y + (int32)row;
		if (sy < 0 || sy >= SCREEN_H)
			continue;
		const int32 x0 = MAX<int32>(x, 0);
		const int32 x1 = MIN<int32>(x + (int32)w, SCREEN_W);
		if (x1 <= x0)
			continue;
		const uint s = (row * w + (uint)(x0 - x)) * 3;
		const uint d = ((uint)sy * (uint)SCREEN_W + (uint)x0) * 3;
		const uint n = (uint)(x1 - x0) * 3;
		assert(d + n <= fb.size());
		const Slice<byte> src = px.sub(s, s + n);
		memcpy(&fb[d], src.ptr, n);
	}
}

} // End of namespace XFiles
