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

// Port of Shiloh `world/run.rs`. Closed-loop runner: drives a `World` without a trace — the world's own outputs
// (registrations, lifecycle fires, posts) are fed back as inputs, a command queue orders them, a media player turns
// "asset started" into "asset ended". A front-end only adds user input (clicks) and the media clock
// (`Runner::mediaEnded`).
//
// Rules used (RE_NOTES):
// - C19/C20: firing an event on a registered owner posts its triggers' ActionLists (`World::fire`).
// - C24: one command queue; whatever is posted while a command runs goes before the older pending commands, in post
//   order. Action messages, lifecycle fires, user clicks are commands.
// - C23: a transition's lifecycle runs as queued steps (Deact old View -> its posts run -> Deact old VCNavs, old
//   ViewPoint -> Act new ViewPoint -> Act new View -> ...); type-1 assets are registered and activated, a video's
//   Deactivation fires when it ends.
// - C26 + C28: the View's Activation is command type 0 on the View object (kind 4) and is not dispatched while a video
//   raises the media block (cells (0,4)...); action messages (kind 0x17) are never blocked by it.
// - C21/C22: conditions; operand kinds 1/4 are not evaluable -> value from `Runner::uneval` (default false, logged).
// - HYPOTHESIS H59 (when `Rules::h59Timer`): type-2 timers run on the runner clock (`Runner::advance`); an expiry is a
//   queued command firing Timer (7) on the subscribed owners. H58/H60 objects (layouts, items, icons, their assets)
//   are ordinary registrations + Act/Deact fires of the world and need nothing here (their assets are not media).
//
// Scheduling details that are NOT decoded (the original's scheduler FUN_00402830, H47) and are approximated here —
// each is observed in fo-005/fo-009 but not derived from code:
// - A1: Act/Deact of the View background is synchronous (fo-005 Deact 0x115bc right after Deact 0x2b3, before its
//   posts run; fo-009 Act 0x9852 before the View's posts run).
// - A2: nav-hotspot Activations of a View entry run after everything already queued (fo-009 0x4be: Act 0x4c4.. after
//   the background's posts 0x15a09..0x15a0d); hotspots built by an Enable action are activated at once (fo-009 0x2b9).
//   Only with `Rules::h76EntryHotspotOrder` off (ablation); with it on, H76 replaces A2: the world holds a View step's
//   follow-up fires and the runner places them with `Cmd::Held` at the C24 insert point (RE_NOTES H76). With
//   `Rules::h89QueueModel` (H89) there is no hold: the world hands out View cmd 11 and the exit's rest as commands
//   (`Cmd::World`) in post order, the background's Act is queued like any fire (A1 only for the exit Deactivation).
// - A3: one media player, FIFO: a played asset is activated at once but plays after the previous one ends (fo-009
//   0x4d6a -> 0x6455 -> 0x13b94, fba5 -> 76bf); when one ends the next starts, then the ended one's Deactivation fires.
//   The Activations of a View entry's VCExplorables (H55) are queued like the nav-hotspots' (A2, fo-005 139.58).
//
// Not ported: `Runner::uneval_from_trace`, `uneval_random_from_trace`, `uneval_random_seq_from_trace` (trace replay,
// `crate::replay`); the `#[cfg(test)]` module.

#include "common/textconsole.h"
#include "xfiles/world/run.h"

namespace XFiles {

namespace {

/** H130: the View rect's top / bottom (the View rect is (20, 90)–(620, 330), set at static init) */
const int32 VIEW_TOP = 90;
const int32 VIEW_BOTTOM = 330;

/** Rust `fn trim<T>(v, max)` of `trim_history`: a list longer than `max` keeps its newest `max / 2` entries. */
template<class T>
void trim(Common::Array<T> &v, uint max) {
	if (v.size() > max) {
		uint n = v.size() - max / 2;
		Common::Array<T> keep;
		for (uint i = n; i < v.size(); i++)
			keep.push_back(v[i]);
		v = keep;
	}
}

/** Rust `fn pre<T>(new, old)` of `continue_history`: `old` in front of `new`. */
template<class T>
void pre(Common::Array<T> &nw, const Common::Array<T> &old) {
	Common::Array<T> r = old;
	for (uint i = 0; i < nw.size(); i++)
		r.push_back(nw[i]);
	nw = r;
}

/** Rust `std::mem::take` of a Vec. */
template<class T>
Common::Array<T> takeVec(Common::Array<T> &v) {
	Common::Array<T> r = v;
	v.clear();
	return r;
}

const char *boolStr(bool b) {
	return b ? "true" : "false";
}

/** Rust `{:x?}` of an Option<u32> */
Common::String optHex(Opt<uint32> v) {
	if (v)
		return Common::String::format("Some(%x)", *v);
	return "None";
}

/** Rust `{:?}` of a String (quotes and backslashes escaped) */
Common::String debugStr(const Common::String &s) {
	Common::String r = "\"";
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		if (c == '"' || c == '\\')
			r += '\\';
		r += c;
	}
	r += "\"";
	return r;
}

/** Rust `i32::clamp(lo, hi)` (Rust panics on lo > hi; here the same comparisons without the assert) */
int32 clampI(int32 x, int32 lo, int32 hi) {
	if (x < lo)
		return lo;
	if (x > hi)
		return hi;
	return x;
}

/** The (kind, rect) of an HDB region field (`Value::Region`), None if the record or field is missing / not a region. */
Opt<Tup2<uint32, Arr<int16, 4> > > regionOf(const Hdb &h, uint32 cls, uint32 id, const char *field) {
	Opt<Record> r = h.read(cls, id);
	if (!r)
		return Opt<Tup2<uint32, Arr<int16, 4> > >();
	const Value *v = r->field(field);
	if (!v || v->tag != Value::kRegionv)
		return Opt<Tup2<uint32, Arr<int16, 4> > >();
	Arr<int16, 4> rect = {v->rect[0], v->rect[1], v->rect[2], v->rect[3]};
	return Opt<Tup2<uint32, Arr<int16, 4> > >(tup(v->i, rect));
}

} // End of anonymous namespace

Runner::Runner(const Hdb &h, const Hdb &gam, const Rules &rules)
	: w(h, gam, rules), buttonDown(false), ins(0), seen(0), regN(0), dispatched(0), now(0), _started(false),
	  invPanel(false), menuOpen(false), menuScreen(false), seqEndMark(0), gameRunning(true), rewindBox(false),
	  frozen(false) {
	// H76 (when on): the world holds a View step's follow-up fires, the runner's queue places them (`Cmd::Held`)
	w.h76SetExternal();
}

/**
 * New game. What runs between the menu and the first View is not decoded; every trace (fo-005..fo-009) shows the same
 * entry: VCTitle 0x12b is registered with TriggerList 0x5bdd (= its field fa0, H56) and activated; its trigger 0x66d6
 * posts 26 actions ending with SetStartView 0xcdbe (C25). HYPOTHESIS H65 (C30, C31): game started from a save — the
 * runner's world must have been built with the save as its gam. Returns the saved (Node, Location, ViewPoint, View),
 * None if the gam is not a save (then: a new game).
 */
Opt<Arr<uint32, 4> > Runner::loadGame() {
	Opt<Arr<uint32, 4> > start = w.loadSavedStart();
	newGame();
	return start;
}

/** HYPOTHESIS H1661 (static): the application's cold start up to the main menu — the startup (FUN_0041b060, C33 /
 * H69) and the scheduler's run of its queue, then the main-menu object posted with no game running. The menu is not
 * opened here: the front opens it after the intro (`Runner::openMainMenu`). */
void Runner::boot() {
	if (w.rules.h69Startup && !_started) {
		_started = true;
		w.startup();
		drain();
		run(10000);
	}
	gameRunning = false;
}

void Runner::openMainMenu() {
	gameRunning = false;
	menuOpen = true;
}

void Runner::newGame() {
	// C33 (H69): the application start runs before the menu, once
	if (w.rules.h69Startup && !_started) {
		_started = true;
		w.startup();
		drain();
		// the scheduler runs the start's queue (cursor pictures) before the menu appears
		run(10000);
	}
	// C33 (H71): the game start — EvidenceIcon 0xdb79, VCGameState, VCTitle 0x12b (activated)
	if (w.rules.h71GameStart) {
		w.gameStart();
		drain();
		return;
	}
	Opt<uint32> tl = w.triggerListOf(0x12b);
	if (!tl)
		error("VCTitle 0x12b");
	w.registerTl(0x12b, *tl);
	pushBack(Cmd::Fire(0x12b, Event::ACTIVATION));
}

void Runner::externalRegister(uint32 owner, uint32 tl) {
	externals.push_back(owner);
	noteReg(owner);
	w.registerTl(owner, tl);
	pushBack(Cmd::Fire(owner, Event::ACTIVATION));
}

void Runner::externalFire(uint32 owner, byte ev) {
	pushBack(Cmd::Fire(owner, ev));
}

void Runner::noteReg(uint32 owner) {
	regN += 1;
	regSeq[owner] = regN;
	regs.push_back(owner);
}

void Runner::pushBack(const Cmd &c) {
	q.push_back(c);
}

void Runner::post(const Cmd &c) {
	uint i = MIN<uint>(ins, q.size());
	q.insert_at(i, c);
	ins += 1;
}

uint Runner::pending() const {
	return q.size();
}

bool Runner::blocked(const Cmd &c) const {
	switch (c.tag) {
	case Cmd::kCmdActView:
		return blocks.blocked(0, Sched::Kind::K4);
	default:
		return false;
	}
}

uint Runner::run(uint budget) {
	uint n = 0;
	while (n < budget) {
		// H733: the main loop is busy
		if (stallUntil) {
			if (now < *stallUntil)
				break;
			stallUntil.reset();
		}
		int ii = -1;
		for (uint k = 0; k < q.size(); k++)
			if (!blocked(q[k])) {
				ii = (int)k;
				break;
			}
		if (ii < 0) {
			pdaResumeCheck();
			break;
		}
		Cmd c = q[(uint)ii];
		q.remove_at((uint)ii);
		ins = 0;
		dispatch(c);
		n += 1;
	}
	dispatched += n;
	return n;
}

void Runner::dispatch(const Cmd &cmd) {
	const Cmd c = cmd; // (a copy: `cmd` may be an element of a container the dispatch changes)
	switch (c.tag) {
	case Cmd::kCmdAction: {
		Msg m = c.msg;
		Opt<bool> cv = w.condition(m);
		conds.push_back(tup(m.action, m.trigger, cv));
		bool v;
		if (cv) {
			v = *cv;
		} else {
			Opt<bool> s;
			Common::HashMap<uint32, Common::Array<bool> >::iterator it = unevalSeq.find(m.action);
			if (it != unevalSeq.end() && !it->_value.empty()) {
				s = Opt<bool>(it->_value[0]);
				it->_value.remove_at(0);
			}
			if (s) {
				v = *s;
			} else {
				Common::HashMap<uint32, bool>::const_iterator u = uneval.find(m.action);
				v = u != uneval.end() ? u->_value : false;
			}
			log.push_back(Common::String::format("condition of 0x%x not evaluable (operand kind 1/4) -> %s", m.action, boolStr(v)));
		}
		if (v) {
			execs.push_back(m.action);
			// H1122: SetView's handler sees the queue behind the running message
			bool any = false;
			for (uint k = 0; k < q.size(); k++)
				if (q[k].tag == Cmd::kCmdAction && w.isSetViewAction(q[k].msg.action)) {
					any = true;
					break;
				}
			w.setViewQueued = any;
			w.execute(m);
			w.setViewQueued = false;
		}
		break;
	}
	case Cmd::kCmdFire:
		fire(c.owner, c.ev);
		break;
	case Cmd::kCmdFires:
		for (uint i = 0; i < c.fires.size(); i++) {
			uint32 o = c.fires[i].first;
			byte e = c.fires[i].second;
			if (i > 0 && e == Event::DEACTIVATION && w.rules.h124DeactOwnDispatch) {
				// H124: the background's Deactivation is its own (later) dispatch — its posts go to the head
				drain();
				ins = 0;
			}
			fire(o, e);
		}
		break;
	case Cmd::kCmdActView:
		fire(c.view, Event::ACTIVATION);
		break;
	case Cmd::kCmdNavClick:
		w.fire(c.vcnav, Event::MOUSE_CLICK);
		w.clickNav(c.vcnav);
		break;
	case Cmd::kCmdClick: {
		uint32 o = c.owner;
		// H701 (provisional): an IdeaIcon dropped on a CharView replaces the CharView's click
		// C107: the button-down on an IdeaIcon of the box (Mouse Click, drag, box state 0); its answer comes with the
		// button-up — at once for a click without a held button (headless steps)
		if (w.ideaIconPress(o)) {
			if (!buttonDown) {
				Opt<Opt<uint32> > rt = releaseTarget.take();
				Opt<uint32> t = rt ? *rt : Opt<uint32>(o);
				w.ideaIconRelease(t);
			}
		} else if (!w.ideaClick(o)) {
			w.fire(o, Event::MOUSE_CLICK);
			if (w.rules.h623AiClick && o == AI_ICON)
				w.aiClick(); // H623 (ai.cpp)
			if (w.rules.h155CharViewClick)
				w.charViewClicked(o); // H155
		}
		break;
	}
	case Cmd::kCmdGunClick:
		// H821: the shot first — with a game-over video it plays to its end before the View's Mouse Click (fo-082:
		// 1.845 s), without one it is only restarted
		if (w.gunViewVideo() != 0) {
			if (!gunShotStart(Opt<Cmd>(Cmd::GunShotDone())))
				w.gunViewClick();
		} else {
			gunShotStart(Opt<Cmd>());
			w.gunViewClick();
		}
		break;
	case Cmd::kCmdGunShotDone:
		w.gunViewClick();
		break;
	case Cmd::kCmdMovieHot:
		movieHotClick(c.id, c.movie);
		break;
	case Cmd::kCmdMouseAt: {
		// H601: dispatched like the user's mouse command (command type 2 -> hit test): the click's own commands run
		// next, ahead of the older pending ones
		uint n = q.size();
		Opt<Clickable> hc = hit(c.x, c.y);
		if (hc)
			clickClickable(*hc);
		Common::Array<Cmd> nw;
		for (uint k = n; k < q.size(); k++)
			nw.push_back(q[k]);
		q.resize(n);
		while (!nw.empty()) {
			q.insert_at(0, nw.back());
			nw.pop_back();
		}
		break;
	}
	case Cmd::kCmdInvClick: {
		uint32 item = c.item;
		// H152 (the original's inventory click, FUN_0049c180): dialogue box removed, held object dropped, selection,
		// then Mouse Click
		if (w.dboxLayout().isSome())
			w.dboxClose();
		if (w.rules.h362DropResetsInvVar)
			dropHeld(); // the held object dropped: cursor removed, variable reset (H362)
		Opt<uint32> old = invSelected;
		invSelected = Opt<uint32>(item);
		Common::Array<uint32> act = active;
		w.inventorySelect(old, item, [&](uint32 o) { return contains(act, o); });
		w.fire(item, Event::MOUSE_CLICK);
		break;
	}
	case Cmd::kCmdTimer: {
		Common::Array<uint32> subs = w.timerSubscribers(c.timer);
		for (uint k = 0; k < subs.size(); k++) {
			uint32 o = subs[k];
			if (w.rules.h261TimerPeriodicAlive && !contains(active, o))
				continue; // H261 (a): the command reaches live objects only
			w.timerCtxNext(c.timer); // H90: the fire's event context
			fire(o, Event::TIMER);
		}
		break;
	}
	case Cmd::kCmdRestoreEnd:
		w.endRestore();
		break;
	case Cmd::kCmdPlayer:
		w.runPlayer();
		break;
	case Cmd::kCmdIconOff:
		w.iconOff(c.icon);
		break;
	case Cmd::kCmdCharViewPlayer:
		w.charViewPlayer(c.charView);
		break;
	case Cmd::kCmdDbox:
		w.dboxRun();
		break;
	case Cmd::kCmdIdeaDrop:
		w.ideaIconRelease(c.target);
		break;
	case Cmd::kCmdDboxClose:
		w.dboxClose();
		break;
	case Cmd::kCmdDboxSeqEnd: {
		// H1123: cell (10,4) — a player started by the posts that ran ahead of this command (the last asset's Deactivation)
		reshowWait.clear();
		for (uint k = MIN<uint>(seqEndMark, plays.size()); k < plays.size(); k++)
			if (contains(media, plays[k].second))
				reshowWait.push_back(plays[k].second);
		w.mediaBusy = !reshowWait.empty();
		w.dboxSeqEnd(c.conv);
		w.mediaBusy = false;
		break;
	}
	case Cmd::kCmdDboxReshow:
		w.dboxReshowAfterMedia();
		break;
	case Cmd::kCmdDboxShow:
		w.dboxShowCmd(c.list);
		break;
	case Cmd::kCmdHeld:
		w.h76ReleaseId(c.hold);
		break;
	case Cmd::kCmdWorld:
		w.runCmd(c.wcmd);
		break;
	default:
		break;
	}
	deviceRequests(); // H165 / H167 / H168
	drain();
}

void Runner::fire(uint32 owner, byte ev) {
	if (ev == Event::ACTIVATION || ev == Event::DEACTIVATION)
		lifecycle.push_back(tup(owner, ev));
	if (ev == Event::ACTIVATION) {
		retain(active, [&](uint32 o) { return o != owner; });
		active.push_back(owner);
		activations.push_back(owner);
	} else if (ev == Event::DEACTIVATION) {
		retain(active, [&](uint32 o) { return o != owner; });
		// H125: a player removed by the world (the SwapDisc travel removes every media player) leaves the loop set and
		// the FIFO (a media end already took it out of the FIFO: no-op)
		retain(looped, [&](uint32 a) { return a != owner; });
		int i = indexOf(media, owner);
		if (i >= 0)
			mediaRemove((uint)i);
	}
	if (w.rules.h150IconBars && (ev == Event::ACTIVATION || ev == Event::DEACTIVATION))
		iconLifecycle(owner, ev);
	if (backgrounds.contains(owner)) {
		if (ev == Event::ACTIVATION) {
			background = Opt<uint32>(owner);
			movieStart[owner] = now; // H1281: a View movie with hotspots (the goon Views)
		} else if (ev == Event::DEACTIVATION && background == Opt<uint32>(owner)) {
			background.reset();
			movieStart.erase(owner);
		}
	}
	w.fire(owner, ev);
	if (ev == Event::ROLL_INTO)
		w.charViewRolledInto(owner); // H820
}

void Runner::viewerShowLayout(uint32 layout) {
	w.engineLayout(layout, 0);
	drain();
}

void Runner::drain() {
	while (seen < w.out.size()) {
		const Out o = w.out[seen];
		seen += 1;
		switch (o.tag) {
		case Out::kOutPost:
			posts.push_back(o.msg);
			post(Cmd::Action(o.msg));
			break;
		case Out::kOutReg: {
			uint32 owner = o.owner;
			const RegCause &cause = o.cause;
			noteReg(owner);
			// H74: the CharView's media wrapper (TL 0) is a second object; the CharView keeps its TL
			if (cause.tag == RegCause::kRegCharViewPlayer) {
			} else if (o.tl) {
				w.registerTl(owner, *o.tl);
			} else {
				log.push_back(Common::String::format("register 0x%x: TriggerList rule unknown (C20)", owner));
			}
			if (cause.tag == RegCause::kRegPlayAsset || cause.tag == RegCause::kRegConversationPlay ||
			    cause.tag == RegCause::kRegCharViewAsset)
				plays.push_back(tup(now, owner, cause));
			switch (cause.tag) {
			case RegCause::kRegBackground:
				backgrounds[owner] = true;
				break;
			case RegCause::kRegPlayAsset:
			case RegCause::kRegConversationPlay:
				mediaPush(owner);
				break;
			case RegCause::kRegRestoredPlayer:
				// H1601: a restored player plays from its saved position
				if (w.rules.h1601RestoredPlayerPlays) {
					Opt<uint32> pos = w.takeRestoredPosition(owner);
					if (pos)
						startOffset[owner] = (uint64)*pos;
					mediaPush(owner);
				}
				break;
			case RegCause::kRegCharViewAsset:
				// H263: the CharView wrapper's player ends at its media end like any other
				if (w.rules.h263CharViewPlayerEnd)
					mediaPush(owner);
				break;
			case RegCause::kRegExplorable:
				if (cause.optAction.isNone())
					entryExplorables[owner] = true;
				break;
			case RegCause::kRegInventoryEnable:
				invEnabled[owner] = true; // H170
				break;
			default:
				break;
			}
			break;
		}
		case Out::kOutFire: {
			uint32 owner = o.owner;
			byte ev = o.event;
			bool afterViewDeact = false;
			if (ins > 0 && ins - 1 < q.size()) {
				const Cmd &p = q[ins - 1];
				afterViewDeact = p.tag == Cmd::kCmdFire && p.ev == Event::DEACTIVATION && w.h->has(Cls::VIEW, p.owner);
			}
			if (backgrounds.contains(owner) && ev == Event::DEACTIVATION && afterViewDeact) {
				// A1: the old View's background goes with the View's Deactivation step
				if (q[ins - 1].tag == Cmd::kCmdFire) {
					uint32 v = q[ins - 1].owner;
					Common::Array<Tup2<uint32, byte> > f;
					f.push_back(tup(v, Event::DEACTIVATION));
					f.push_back(tup(owner, ev));
					q[ins - 1] = Cmd::Fires(f);
				}
			} else if (backgrounds.contains(owner) && !w.rules.h89QueueModel) {
				fire(owner, ev); // A1: background Act/Deact synchronous (H89: its cmd 0, queued)
			} else if (ev == Event::ACTIVATION && w.h->has(Cls::VIEW, owner)) {
				post(Cmd::ActView(owner));
			} else if (w.rules.h76EntryHotspotOrder || w.rules.h89QueueModel) {
				// H76: entry Activations come released by `Cmd::Held` (the hold's place replaces A2)
				entryExplorables.erase(owner);
				post(Cmd::Fire(owner, ev));
			} else if (ev == Event::ACTIVATION && contains(w.hotspots, owner) && lastHotspotSrc.isSome() &&
			           lastHotspotSrc->tag == HotspotSrc::kHotspotViewEntry) {
				pushBack(Cmd::Fire(owner, ev)); // A2
			} else if (ev == Event::ACTIVATION && entryExplorables.contains(owner)) {
				entryExplorables.erase(owner);
				pushBack(Cmd::Fire(owner, ev)); // A2 for a View entry's Explorables (fo-005 139.58)
			} else {
				post(Cmd::Fire(owner, ev));
			}
			break;
		}
		case Out::kOutHotspot:
			lastHotspotSrc = Opt<HotspotSrc>(o.hotspotSrc);
			break;
		case Out::kOutTimer: {
			// H59: a type-2 action (re)starts or stops a timer; expiries come from the clock (`Runner::advance`)
			byte id = o.id;
			retain(timers, [&](const Timer &t) { return t.id != id; });
			const Cmd tc = Cmd::Timer(id);
			retain(q, [&](const Cmd &x) { return x != tc; }); // H59: pending expirations dropped (mode 1)
			if (o.start) {
				uint64 ms = (uint64)o.start->first;
				bool periodic = o.start->second;
				Timer t;
				t.id = id;
				t.due = now + ms;
				if (periodic)
					t.period = Opt<uint64>(MAX<uint64>(ms, 1));
				if (noNativeTimer(ms)) {
					// H1203: timeSetEvent refused the delay — the timer stays listed with no handle (as paused)
					t.paused = Opt<uint64>(ms);
				}
				timers.push_back(t);
			}
			break;
		}
		case Out::kOutTransition:
			transitions.push_back(tup(o.view, o.kind));
			if (w.rules.h890TimerPause && o.kind >= 1 && o.kind <= 4) {
				// H890: the transition effect (FUN_00464330) pauses the timers, then resumes them (fo-118: a re-arm
				// after every kind-1..3 transition, the 45-s timer fired 45.0 s after the last one)
				timersPause();
				timersResume();
			}
			break;
		case Out::kOutRestore:
			if (o.on)
				pushBack(Cmd::RestoreEnd());
			break;
		case Out::kOutPlayerPost:
			post(Cmd::Player(o.asset));
			break;
		case Out::kOutPlayerStop:
			playerStop(o.asset);
			break;
		case Out::kOutTravelStopPlayers: {
			// H1060: the travel's removal of every player — those of the FIFO (playing or queued) get their
			// Deactivation like the world's looping ones (taken out of the FIFO when it runs, `fire`)
			Opt<uint32> gun;
			if (gunShot)
				gun = Opt<uint32>(gunShot->first);
			Common::Array<uint32> v;
			for (uint k = 0; k < media.size(); k++)
				if (!(gun && *gun == media[k]))
					v.push_back(media[k]);
			dedup(v);
			for (uint k = 0; k < v.size(); k++)
				post(Cmd::Fire(v[k], Event::DEACTIVATION));
			break;
		}
		case Out::kOutIconOff:
			post(Cmd::IconOff(o.icon));
			break;
		case Out::kOutIconState:
			// H203–H206: the icon's state command places / takes it out (approximated at once)
			if (w.rules.h150IconBars) {
				if (o.iconState)
					placeIcon(o.icon);
				else
					iconBars.remove(o.icon);
			}
			break;
		case Out::kOutCharViewPlayer:
			post(Cmd::CharViewPlayer(o.charView));
			break;
		case Out::kOutDboxPost:
			post(Cmd::Dbox(o.list));
			break;
		case Out::kOutDboxSeqEndPost:
			seqEndMark = plays.size();
			post(Cmd::DboxSeqEnd(o.conv));
			break;
		case Out::kOutDboxShowPost:
			post(Cmd::DboxShow(o.list));
			break;
		case Out::kOutCommand:
			post(Cmd::World(o.cmd));
			break;
		case Out::kOutMouseCommand:
			post(Cmd::MouseAt(o.x, o.y));
			break;
		// H182 / H191: the game ended / a menu object was posted — the front-end decides what follows
		case Out::kOutGameEnd:
			log.push_back(Common::String::format("action 0x%x: H182 game end (rewind box %s)", o.action, boolStr(o.rewind)));
			if (o.rewind && w.rules.h1700RewindBox) {
				// H1700 (C244): the box (FUN_004d66e0) — its null-owner REG, then its modal loop
				rewindBox = true;
				regs.push_back(0);
			}
			if (!o.rewind && w.rules.h823GameEndMainMenu) {
				// H823 / C71: the game-running flags cleared, the game-end object -> the main menu (fo-091 0xc0f2)
				gameRunning = false;
				menuOpen = true;
			}
			break;
		case Out::kOutSaveGameState: {
			// H1700 (C245): the rewind snapshot — the whole game state as a save over the session's gam
			SaveState base = SaveState::fromGam(*w.gam);
			rewindSnap = Opt<SaveState>(saveState(base));
			log.push_back(Common::String::format("action 0x%x: H1700 SaveGameState: rewind snapshot at View %s", o.action,
			                                     optHex(w.view).c_str()));
			break;
		}
		case Out::kOutFreeze:
			// H1703: the freeze pauses the timers; the front stops the game's clock
			timersPause();
			frozen = true;
			log.push_back(Common::String::format("H1703: hotspot %u: the game frozen", o.hotspot));
			break;
		case Out::kOutSaveGame:
			log.push_back(Common::String::format("H403: SaveGame { slot: %u, name: %s }", o.slot, debugStr(o.name).c_str()));
			saveReq.push_back(o);
			break;
		case Out::kOutLoadGame:
			log.push_back(Common::String::format("H403: LoadGame { slot: %u }", o.slot));
			saveReq.push_back(o);
			break;
		case Out::kOutMainMenu:
			menuOpen = true;
			menuScreen = false;
			log.push_back(Common::String::format("action 0x%x: H191 menu object posted", o.action));
			break;
		case Out::kOutStall:
			stallUntil = Opt<uint64>(now + (uint64)o.ms);
			log.push_back(Common::String::format("action 0x%x: H733 main loop busy %u ms", o.action, o.ms));
			break;
		case Out::kOutUnimplemented:
			log.push_back(Common::String::format("action 0x%x: %s", o.action, o.what.c_str()));
			break;
		case Out::kOutUnknownType:
			log.push_back(Common::String::format("action 0x%x: type 0x%x not implemented", o.action, (uint)o.typ));
			break;
		default:
			break;
		}
	}
	// H76: a new hold of the world gets its place now, behind everything this command posted (incl. the background's
	// synchronous Act/Deact posts, A1)
	Opt<uint64> id = w.h76Held();
	if (id) {
		if (marked != id) {
			marked = id;
			post(Cmd::Held(*id));
		}
	}
	while (w.next().isSome()) {
	}
	w.out.clear();
	seen = 0;
}

void Runner::trimHistory(uint max) {
	trim(execs, max);
	trim(conds, max);
	trim(posts, max);
	trim(lifecycle, max);
	trim(activations, max);
	trim(regs, max);
	trim(plays, max);
	trim(mediaLog, max);
	trim(transitions, max);
	trim(externals, max);
	trim(log, max);
}

void Runner::advance(uint64 t) {
	now = MAX<uint64>(now, t);
	w.clockMs = now; // display aid (H312)
	Common::Array<Timer> due;
	for (uint i = 0; i < timers.size(); i++)
		if (timers[i].paused.isNone() && timers[i].due <= now)
			due.push_back(timers[i]);
	stableSort(due, [](const Timer &a, const Timer &b) { return a.due < b.due; });
	for (uint i = 0; i < due.size(); i++) {
		const Timer tm = due[i];
		pushBack(Cmd::Timer(tm.id));
		if (tm.period) {
			for (uint k = 0; k < timers.size(); k++)
				if (timers[k].id == tm.id) {
					timers[k].due = now + *tm.period;
					break;
				}
		} else {
			retain(timers, [&](const Timer &x) { return x.id != tm.id; });
		}
	}
	panelTick();       // H170
	toolCommentTick(); // H451
}

bool Runner::rewindAnswer(bool yes) {
	bool box = rewindBox;
	rewindBox = false;
	if (!box)
		return false;
	log.push_back(Common::String::format("H1700: \"Try again?\" %s", yes ? "YES" : "NO"));
	if (!yes) {
		w.px.gameEndObject = true;
		gameRunning = false;
		menuOpen = true;
	}
	return true;
}

void Runner::unfreeze() {
	bool f = frozen;
	frozen = false;
	if (f) {
		timersResume();
		log.push_back("H1703: the menu's Return: the game unfrozen");
	}
}

Opt<bool> Runner::altTogglePref(uint32 var) {
	if (!w.rules.h2060AltKeys)
		return Opt<bool>();
	Opt<int32> cur = w.vars.get(var);
	if (!cur)
		return Opt<bool>();
	bool on = *cur == 0;
	byte t = w.vars.typ(var).unwrapOr(2);
	w.vars.setNative(var, Opt<int32>((int32)on), t);
	log.push_back(Common::String::format("H2062: Alt key: var 0x%x := %d", var, (int)on));
	if (var == PREF_AI)
		aiIconRefresh(); // C299: the AI icon refreshed after the flip
	return Opt<bool>(on);
}

bool Runner::altPause(bool on) {
	if (!w.rules.h2060AltKeys || !gameRunning || menuOpen || rewindBox)
		return false;
	if (on) {
		if (frozen)
			return false;
		timersPause();
		frozen = true;
		w.engineLayout(ALT_PAUSE_LAYOUT, 0);
	} else {
		w.engineLayout(ALT_PAUSE_LAYOUT, 1);
		bool f = frozen;
		frozen = false;
		if (f)
			timersResume();
	}
	log.push_back(Common::String::format("H2063: Alt+P: %s", on ? "paused (layout 0xf5e8)" : "resumed"));
	drain();
	return true;
}

bool Runner::altSaveScreen() {
	bool shown = false;
	for (uint i = 0; i < w.layouts().size(); i++)
		if (w.layouts()[i].first == 0x14269 || w.layouts()[i].first == 0x142ca) {
			shown = true;
			break;
		}
	if (!w.rules.h2060AltKeys || !gameRunning || menuOpen || rewindBox || frozen || shown)
		return false;
	w.menuScreen(0x14269, false);
	log.push_back("H2064: Alt+S: the save screen");
	drain();
	return true;
}

History Runner::takeHistory() {
	History hs;
	hs.transitions = takeVec(transitions);
	hs.posts = takeVec(posts);
	hs.execs = takeVec(execs);
	hs.conds = takeVec(conds);
	hs.regs = takeVec(regs);
	hs.lifecycle = takeVec(lifecycle);
	hs.activations = takeVec(activations);
	hs.log = takeVec(log);
	return hs;
}

void Runner::continueHistory(const History &hs) {
	pre(transitions, hs.transitions);
	pre(posts, hs.posts);
	pre(execs, hs.execs);
	pre(conds, hs.conds);
	pre(regs, hs.regs);
	pre(lifecycle, hs.lifecycle);
	pre(activations, hs.activations);
	pre(log, hs.log);
}

void Runner::timersPause() {
	for (uint i = 0; i < timers.size(); i++) {
		Timer &t = timers[i];
		if (t.paused.isSome())
			continue;
		t.paused = Opt<uint64>(t.period ? *t.period : satSub64(t.due, now));
	}
}

void Runner::timersResume() {
	bool rule = w.rules.h1203TimerMaxDelay;
	for (uint i = 0; i < timers.size(); i++) {
		Timer &t = timers[i];
		if (!t.paused)
			continue;
		uint64 d = *t.paused;
		// H1203: the re-arm is refused again — still no handle (fo-168 206.496, fo-170 191.418)
		if (rule && d > TIMER_MAX_DELAY)
			continue;
		t.paused.reset();
		t.due = now + d;
	}
}

bool Runner::noNativeTimer(uint64 ms) const {
	return w.rules.h1203TimerMaxDelay && ms > TIMER_MAX_DELAY;
}

void Runner::pdaResumeCheck() {
	if (w.dev.pdaPaused && w.layouts().empty()) {
		w.dev.pdaPaused = false;
		timersResume();
	}
}

uint Runner::oneShotTimers() const {
	// H1700 / H1703: the box's modal loop / the frozen game — no timer expires
	if (rewindBox || frozen)
		return 0;
	// H1203: a timer with no native handle never expires — nothing to wait for
	uint n = 0;
	for (uint i = 0; i < timers.size(); i++) {
		const Timer &t = timers[i];
		if (t.period.isNone() && !(t.paused.isSome() && noNativeTimer(*t.paused)))
			n++;
	}
	return n + (toolCommentAt.isSome() ? 1 : 0);
}

// ---- media player (A3, C23, C26) ---------------------------------------------------------------------------

void Runner::mediaPush(uint32 asset) {
	Common::Array<uint32> before = startedFifo();
	media.push_back(asset);
	mediaStarts(before);
}

bool Runner::mediaHolds(uint32 asset) const {
	if (!w.rules.h280SoundNoHold)
		return true;
	Opt<Tup2<bool, bool> > in = mediaInputsH51(*w.h, asset);
	return in ? in->first : true;
}

Common::Array<uint32> Runner::started() const {
	Common::Array<uint32> out = startedFifo();
	// H821: the gun's shot plays alongside (its player is the gun's own, not in the FIFO)
	if (gunShot) {
		uint32 a = gunShot->first;
		if (!contains(out, a))
			out.push_back(a);
	}
	return out;
}

Common::Array<uint32> Runner::startedFifo() const {
	Common::Array<uint32> out;
	for (uint i = 0; i < media.size(); i++) {
		uint32 a = media[i];
		out.push_back(a);
		if (mediaHolds(a))
			break;
	}
	return out;
}

bool Runner::gunShotStart(const Opt<Cmd> &then) {
	const Opt<Cmd> th = then; // (a copy: `then` may live in `gunShot`)
	uint32 asset = w.gunShotAsset();
	if (!w.rules.h821GunShotSound || asset == 0)
		return false;
	Opt<Tup2<uint32, Opt<Cmd> > > old = gunShot.take();
	if (old && old->second)
		pushBack(*old->second);
	shots.push_back(tup(now, asset));
	gunShot = Opt<Tup2<uint32, Opt<Cmd> > >(tup(asset, th));
	return true;
}

void Runner::mediaStarts(Slice<uint32> before) {
	Common::Array<uint32> st = startedFifo();
	for (uint i = 0; i < st.size(); i++)
		if (!before.contains(st[i]))
			mediaState(st[i], 1);
}

void Runner::mediaRemove(uint i) {
	Common::Array<uint32> before = startedFifo();
	if (i >= media.size())
		return;
	uint32 a = media[i];
	media.remove_at(i);
	if (contains(before, a))
		mediaState(a, 0);
	mediaStarts(before);
}

void Runner::mediaState(uint32 asset, uint32 state) {
	mediaLog.push_back(tup(now, asset, state));
	if (state == 1)
		movieStart[asset] = now; // H1281
	else
		movieStart.erase(asset);
	// H51 (confirmed C27): video kind from the file extension, f090 = f40 & 0x40
	Opt<Tup2<bool, bool> > in = mediaInputsH51(*w.h, asset);
	if (in)
		blocks.media(state, in->first, in->second);
}

/** The video-kind player playing now (H280: a sound alongside it is not one), if any. */
Opt<uint32> Runner::videoPlaying() const {
	Common::Array<uint32> st = started();
	for (uint i = 0; i < st.size(); i++) {
		Opt<Tup2<bool, bool> > in = mediaInputsH51(*w.h, st[i]);
		if (in ? in->first : true)
			return Opt<uint32>(st[i]);
	}
	return Opt<uint32>();
}

Opt<uint32> Runner::playing() const {
	Common::Array<uint32> st = started();
	for (uint i = 0; i < st.size(); i++)
		if (mediaHolds(st[i]))
			return Opt<uint32>(st[i]);
	if (!st.empty())
		return Opt<uint32>(st[0]);
	return Opt<uint32>();
}

uint64 Runner::takeStartOffset(uint32 asset) {
	Common::HashMap<uint32, uint64>::iterator it = startOffset.find(asset);
	if (it == startOffset.end())
		return 0;
	uint64 v = it->_value;
	startOffset.erase(asset);
	return v;
}

Common::Array<uint32> Runner::looping() const {
	Common::Array<uint32> r;
	for (uint i = 0; i < looped.size(); i++)
		if (w.playerLoops(looped[i]) && contains(active, looped[i]))
			r.push_back(looped[i]);
	return r;
}

void Runner::mediaEnded(uint32 asset) {
	if (gunShot.isSome() && gunShot->first == asset) {
		// H821: the gun's shot ended — no removal, no Deactivation (the player stays with the gun); the shot's wait
		// returns
		Opt<Tup2<uint32, Opt<Cmd> > > g = gunShot.take();
		if (g->second)
			pushBack(*g->second);
		return;
	}
	int i = indexOf(media, asset);
	if (i < 0)
		return;
	mediaRemove((uint)i);
	if (w.playerLoops(asset)) {
		if (!contains(looped, asset))
			looped.push_back(asset);
		return;
	}
	pushBack(Cmd::Fire(asset, Event::DEACTIVATION));
	// H1123: after the last player the View's reshow command runs (behind the Deactivation's posts)
	bool waited = contains(reshowWait, asset);
	retain(reshowWait, [&](uint32 a) { return a != asset; });
	if (waited && reshowWait.empty() && w.dboxReshowWaiting)
		pushBack(Cmd::DboxReshow());
}

/** HYPOTHESIS H100 mode 3: a stopped player (in the FIFO, or a looping one past its media end) ends like a media end:
 * it leaves the FIFO / the loop set and its Deactivation goes to the back of the queue (fo-025: Deact 0xcc41 after the
 * actions 0xd281's trigger had queued). The world has already cleared its looping flag. */
void Runner::playerStop(uint32 asset) {
	int i = indexOf(looped, asset);
	if (i >= 0) {
		looped.remove_at((uint)i);
		pushBack(Cmd::Fire(asset, Event::DEACTIVATION));
	} else if (contains(media, asset)) {
		mediaEnded(asset);
	}
}

// ---- input --------------------------------------------------------------------------------------------------

void Runner::hover(Opt<uint32> owner) {
	if (owner == hovered)
		return;
	Opt<uint32> prev = hovered.take();
	if (prev) {
		if (contains(active, *prev))
			pushBack(Cmd::Fire(*prev, Event::ROLL_OUT_OF));
	}
	if (owner)
		pushBack(Cmd::Fire(*owner, Event::ROLL_INTO));
	hovered = owner;
}

bool Runner::clickClickable(const Clickable &c) {
	if (c.cls == Cls::CONVERSATION_LIST) {
		switch (c.kind) {
		case KIND_CLOSE:
			pushBack(Cmd::DboxClose());
			break;
		case KIND_TAB_TALK:
			w.dboxSelectTab(0); // H502
			break;
		case KIND_TAB_HISTORY:
			w.dboxSelectTab(1);
			break;
		// H1810 / H1812: the scroller (display only)
		case KIND_SCROLL_UP:
			w.dboxScrollStep(kScrollLineUp);
			break;
		case KIND_SCROLL_DOWN:
			w.dboxScrollStep(kScrollLineDown);
			break;
		// KIND_SCROLL_BAR needs the point: `Session::click_hit` -> `World::dboxBarPress`
		default:
			break;
		}
		return true;
	}
	return click(c.owner);
}

void Runner::pointerOff() {
	hover(Opt<uint32>());
	lastHover.reset();
}

void Runner::buttonPress() {
	buttonDown = true;
	releaseTarget.reset();
}

void Runner::buttonRelease(Opt<uint32> target) {
	if (!buttonDown)
		return;
	buttonDown = false;
	if (w.ideaDrag.isSome()) {
		pushBack(Cmd::IdeaDrop(target));
	} else {
		bool anyClick = false;
		for (uint i = 0; i < q.size(); i++)
			if (q[i].tag == Cmd::kCmdClick) {
				anyClick = true;
				break;
			}
		if (anyClick)
			releaseTarget = Opt<Opt<uint32> >(target); // the press's command has not run yet
	}
}

bool Runner::click(uint32 owner) {
	if (engineClick(owner))
		return true; // H169 / H170
	Opt<DboxLayout> dl = w.dboxLayout();
	if (dl.isSome() && dl->list == owner && !contains(w.hotspots, owner)) {
		pushBack(Cmd::DboxClose());
		return true;
	} else if (contains(w.hotspots, owner)) {
		pushBack(Cmd::NavClick(owner));
		return true;
	} else if (w.rules.h152InvClick && w.h->has(Cls::INVENTORY, owner) && contains(active, owner)) {
		// H152: a click on the selected item does nothing
		if (invSelected != Opt<uint32>(owner))
			pushBack(Cmd::InvClick(owner));
		return true;
	} else if (contains(active, owner)) {
		pushBack(Cmd::Click(owner));
		return true;
	} else {
		return false;
	}
}

/**
 * What can be clicked now, topmost first: active nav-hotspots of the current View (rect of the VCNav's HotSpot) and
 * active owners that have a region (VCExplorable, VCInterfaceItem).
 * A4 (hypothesis for overlapping rects): topmost = most recently *registered*. "Most recently activated" is REFUTED by
 * fo-009: in View 0x4cc Explorable 0x7fca (rect 85,102–465,277, Act 337.10) covers drawer item 0xe4bf (Act 331.25),
 * yet the user's click at 340.55 went to 0xe4bf — registered later (330.31) than 0x7fca (328.73).
 */
Common::Array<Clickable> Runner::clickables() const {
	const Hdb &h = *w.h;
	Common::Array<Clickable> out;
	Common::Array<uint32> order;
	for (uint i = active.size(); i > 0; i--)
		order.push_back(active[i - 1]);
	auto seqOf = [&](uint32 o) -> uint {
		Common::HashMap<uint32, uint>::const_iterator it = regSeq.find(o);
		return it != regSeq.end() ? it->_value : 0;
	};
	// sort_by_key(Reverse(seq)): stable, descending
	stableSort(order, [&](uint32 a, uint32 b) { return seqOf(a) > seqOf(b); });
	for (uint i = 0; i < order.size(); i++) {
		uint32 o = order[i];
		if (contains(w.hotspots, o)) {
			Opt<Record> r = h.read(Cls::NAV, o);
			uint32 hs = r ? r->u32("hotSpot") : 0;
			Opt<Tup2<uint32, Arr<int16, 4> > > rg = regionOf(h, Cls::HOTSPOT, hs, "region");
			if (rg)
				out.push_back(Clickable(o, Cls::NAV, rg->second, rg->first));
		} else {
			const uint32 clss[2] = {Cls::EXPLORABLE, Cls::INTERFACE_ITEM};
			for (uint k = 0; k < 2; k++) {
				uint32 cls = clss[k];
				Opt<Tup2<uint32, Arr<int16, 4> > > rg = regionOf(h, cls, o, "region");
				if (rg) {
					// H179: RelocateIFace / RelocateIFacID moved the item's hit rect
					Arr<int16, 4> rect = rg->second;
					Common::HashMap<uint32, Arr<int16, 4> >::const_iterator ir = w.px.itemRects.find(o);
					if (ir != w.px.itemRects.end() && cls == Cls::INTERFACE_ITEM)
						rect = ir->_value;
					out.push_back(Clickable(o, cls, rect, rg->first));
				}
			}
		}
	}
	auto findIn = [](const Common::Array<Clickable> &list, uint32 cls, bool anyCls, uint32 owner) -> const Clickable * {
		for (uint i = 0; i < list.size(); i++)
			if ((anyCls || list[i].cls == cls) && list[i].owner == owner)
				return &list[i];
		return nullptr;
	};
	auto ownerIn = [](const Common::Array<Clickable> &list, uint32 owner) {
		for (uint i = 0; i < list.size(); i++)
			if (list[i].owner == owner)
				return true;
		return false;
	};
	auto byKey = [&](const Clickable &a, const Clickable &b) { return w.itemKey(a.owner) < w.itemKey(b.owner); };
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &lays = w.layouts();
	if (w.rules.h130HitChain) {
		// H130 (the original's hit-test chain, FUN_00519e40): InterfaceItems of layouts not set as View, then of layouts
		// set as View — each: layouts from the most recently shown, inside one smallest key, ties container order
		// (H121); then Explorables, then nav-hotspots, each earliest added to its kind list (cmd 11 = Activation
		// order) first. The View-band test (y in 90..330) is in `hit`
		Common::Array<Clickable> ordered;
		for (uint av = 0; av < 2; av++) {
			bool asView = av == 1;
			for (uint li = lays.size(); li > 0; li--) {
				uint32 l = lays[li - 1].first;
				const Common::Array<Tup2<uint32, Opt<uint32> > > &items = lays[li - 1].second;
				if (w.layoutAsView(l) != asView)
					continue;
				Common::Array<Clickable> v;
				for (uint k = 0; k < items.size(); k++) {
					const Clickable *c = findIn(out, Cls::INTERFACE_ITEM, false, items[k].first);
					if (c)
						v.push_back(*c);
				}
				stableSort(v, byKey); // stable: ties keep container order
				for (uint k = 0; k < v.size(); k++)
					ordered.push_back(v[k]);
			}
			if (!asView) {
				// H2170 (category 3): the held camera, after the InterfaceItems of non-View layouts
				Opt<Clickable> cam = cameraClickable();
				if (cam)
					ordered.push_back(*cam);
				// H136: the dialogue box's category comes after the non-View layouts' items and before the View ones'
				Common::Array<Clickable> d = dboxClickables();
				for (uint k = 0; k < d.size(); k++)
					ordered.push_back(d[k]);
				// H1281 (category 6): movie-hotspot targets (kind 0x1d)
				Common::Array<Clickable> mh = movieHotClickables();
				for (uint k = 0; k < mh.size(); k++)
					ordered.push_back(mh[k]);
				// H452 (category 7): a playing video player's display rect, before the View layouts' items
				Opt<Clickable> vp = videoPlayerClickable();
				if (vp)
					ordered.push_back(*vp);
			}
		}
		// items of no shown layout (not expected): after, earliest registered first (H77)
		Common::Array<Clickable> loose;
		for (uint k = 0; k < out.size(); k++)
			if (out[k].cls == Cls::INTERFACE_ITEM && !ownerIn(ordered, out[k].owner))
				loose.push_back(out[k]);
		for (uint k = loose.size(); k > 0; k--)
			ordered.push_back(loose[k - 1]);
		if (w.rules.h155CharViewClick) {
			// H155: CharViews (kind 6) come before Explorables in the View band, list order; rect = f2c
			const Common::Array<uint32> &cvs = w.charViews();
			for (uint k = 0; k < cvs.size(); k++) {
				uint32 o = cvs[k];
				if (!contains(active, o))
					continue;
				Opt<Tup2<uint32, Arr<int16, 4> > > rg = regionOf(h, Cls::CHAR_VIEW, o, "f2c");
				if (rg)
					ordered.push_back(Clickable(o, Cls::CHAR_VIEW, rg->second, rg->first));
			}
		}
		const uint32 clss[2] = {Cls::EXPLORABLE, Cls::NAV};
		for (uint ci = 0; ci < 2; ci++) {
			for (uint k = 0; k < active.size(); k++) {
				const Clickable *c = findIn(out, clss[ci], false, active[k]);
				if (c)
					ordered.push_back(*c);
			}
		}
		// H450: the held object of type 7 (the gun) after the nav-hotspots, in the View band
		Opt<Clickable> gun = gunClickable();
		if (gun)
			ordered.push_back(*gun);
		if (w.rules.h150IconBars) {
			Common::Array<Clickable> ic = iconClickables(); // H150: the bands' icon categories (band test in `hit`)
			for (uint k = 0; k < ic.size(); k++)
				ordered.push_back(ic[k]);
		}
		Common::Array<Clickable> ec = engineClickables(); // H169 / H170: engine objects with no HDB owner
		for (uint k = 0; k < ec.size(); k++)
			ordered.push_back(ec[k]);
		out = ordered;
	} else if (w.rules.h121IitemKeyOrder) {
		// H121: layouts from the most recently shown; inside one, smallest key first, ties in container order. Every
		// InterfaceItem stays above the View's clickables (H77)
		Common::Array<Clickable> items, rest;
		for (uint k = 0; k < out.size(); k++)
			(out[k].cls == Cls::INTERFACE_ITEM ? items : rest).push_back(out[k]);
		Common::Array<Clickable> ordered;
		for (uint li = lays.size(); li > 0; li--) {
			const Common::Array<Tup2<uint32, Opt<uint32> > > &litems = lays[li - 1].second;
			Common::Array<Clickable> v;
			for (uint k = 0; k < litems.size(); k++) {
				const Clickable *c = findIn(items, 0, true, litems[k].first);
				if (c)
					v.push_back(*c);
			}
			stableSort(v, byKey); // stable: ties keep container order
			for (uint k = 0; k < v.size(); k++)
				ordered.push_back(v[k]);
		}
		// items of no shown layout (not expected): after, earliest registered first (H77)
		Common::Array<Clickable> loose;
		for (uint k = 0; k < items.size(); k++)
			if (!ownerIn(ordered, items[k].owner))
				loose.push_back(items[k]);
		for (uint k = loose.size(); k > 0; k--)
			ordered.push_back(loose[k - 1]);
		Common::Array<Clickable> d = dboxClickables(); // H136: the box's category comes after the layouts' items
		for (uint k = 0; k < d.size(); k++)
			ordered.push_back(d[k]);
		for (uint k = 0; k < rest.size(); k++)
			ordered.push_back(rest[k]);
		out = ordered;
	} else if (w.rules.h77IitemHitOrder) {
		// H77 (fo-022 546.46 / 558.49): InterfaceItems above the View's clickables, the earliest registered on top
		Common::Array<Clickable> items, rest;
		for (uint k = 0; k < out.size(); k++)
			(out[k].cls == Cls::INTERFACE_ITEM ? items : rest).push_back(out[k]);
		Common::Array<Clickable> r;
		for (uint k = items.size(); k > 0; k--) // `out` is most-recent-first (A4); stable for equal sequence numbers
			r.push_back(items[k - 1]);
		Common::Array<Clickable> d = dboxClickables();
		for (uint k = 0; k < d.size(); k++)
			r.push_back(d[k]);
		for (uint k = 0; k < rest.size(); k++)
			r.push_back(rest[k]);
		out = r;
	} else {
		Common::Array<Clickable> d = dboxClickables();
		for (uint k = 0; k < out.size(); k++)
			d.push_back(out[k]);
		out = d;
	}
	return out;
}

/** HYPOTHESIS H150: an Activation places an icon in its bar (the icon's state 1), a Deactivation takes it out. An
 * EmotionIcon is placed only while enabled (C15: its rect is set by the Enable's state 1, H61 / H68 switch it off) */
void Runner::iconLifecycle(uint32 owner, byte ev) {
	Opt<uint> ob = barOf(w, owner);
	if (!ob)
		return;
	uint bar = *ob;
	if (ev == Event::DEACTIVATION) {
		iconBars.remove(owner);
		return;
	}
	// H203–H206: with the icon states tracked, the state commands (`Out::IconState`) place these classes
	const Rules &r = w.rules;
	bool byState;
	switch (bar) {
	case 0:
		byState = r.h206IdeaIconType3;
		break;
	case 1:
		byState = r.h203ActionIconType3;
		break;
	case 3:
		byState = r.h204EmotionIconType3;
		break;
	case 4:
	case 5:
		byState = r.h205EvidenceIconType3;
		break;
	default:
		byState = false;
		break;
	}
	if (byState)
		return;
	if (bar == 3 && !w.isEnabled(Cls::EMOTION_ICON, owner))
		return;
	if (panelActivation(owner))
		return; // H170: placed by the panel (or not while it is hidden)
	placeIcon(owner);
}

void Runner::setClosedCaptioning(bool on) {
	if (w.closedCaptioning() == on)
		return;
	w.vars.setNative(VAR_CLOSED_CAPTIONING, Opt<int32>((int32)on), 2);
	ccRelayout();
}

void Runner::ccRelayout() {
	if (!w.rules.h343CcRelayout || !w.rules.h150IconBars)
		return;
	Common::Array<uint32> again;
	for (uint i = 0; i < iconBars.placed.size(); i++) {
		uint32 o = iconBars.placed[i];
		Opt<uint> b = barOf(w, o);
		if (b && *b >= 1 && *b <= 3)
			again.push_back(o);
	}
	for (uint i = 0; i < again.size(); i++)
		iconBars.remove(again[i]);
	for (uint i = 0; i < again.size(); i++)
		placeIcon(again[i]);
}

void Runner::applyPrefs() {
	if (!w.rules.c311MenuReturnPrefs)
		return;
	aiIconRefresh();
	ccRelayout();
	if (w.rules.h170InvPanel) {
		bool shown = !w.inventoryHides();
		// the row follows the pref: 'V' every active item placed, 'H' the row hidden (the selected item stays)
		invPanel = !shown;
		panelSet(shown);
	}
}

void Runner::aiIconRefresh() {
	if (!w.rules.h2083AiIconPref)
		return;
	uint32 ai = AI_ICON;
	if (w.aiPrefOn()) {
		if (contains(active, ai))
			placeIcon(ai);
	} else {
		iconBars.remove(ai);
	}
}

void Runner::placeIcon(uint32 owner) {
	if (owner == AI_ICON && w.rules.h2083AiIconPref && !w.aiPrefOn())
		return; // C299: no AI icon while Pref_bArtificialIntuition is off
	Opt<uint> ob = barOf(w, owner);
	if (!ob)
		return;
	uint bar = *ob;
	Opt<uint32> pic = w.iconPicture(owner);
	if (!pic)
		return;
	Common::HashMap<uint32, Tup2<int16, int16> >::const_iterator sz = assetSizes.find(*pic);
	if (sz == assetSizes.end())
		return;
	int16 wd = sz->_value.first, ht = sz->_value.second;
	Tup2<bool, bool> modes = w.barModes();
	bool cc = modes.first, rollover = modes.second;
	bool alt = bar == 0 ? rollover : cc;
	iconBars.place(bar, owner, tup((int32)wd, (int32)ht), alt);
}

Common::Array<Clickable> Runner::iconClickables() const {
	Common::Array<Clickable> v;
	// H623: bar 6 (the AI icon) after the IdeaIcons — the original tests it first in the top band, but only the AI icon
	// lies at (530,48), so the order there does not matter
	static const uint kBarsAi[6] = {1, 4, 3, 2, 0, 6};
	static const uint kBarsNoAi[5] = {1, 4, 3, 2, 0};
	const uint *bars = w.rules.h623AiClick ? kBarsAi : kBarsNoAi;
	const uint nb = w.rules.h623AiClick ? 6 : 5;
	const uint32 clss[5] = {Cls::ACTION_ICON, Cls::EVIDENCE_ICON, Cls::EMOTION_ICON, Cls::INVENTORY, 0x4a};
	for (uint bi = 0; bi < nb; bi++) {
		uint bar = bars[bi];
		for (uint i = 0; i < iconBars.placed.size(); i++) {
			uint32 o = iconBars.placed[i];
			Common::HashMap<uint32, Tup2<uint, Arr<int16, 4> > >::const_iterator it = iconBars.rects.find(o);
			if (it != iconBars.rects.end() && it->_value.first == bar && contains(active, o)) {
				uint32 cls = 0;
				for (uint k = 0; k < 5; k++)
					if (w.h->has(clss[k], o)) {
						cls = clss[k];
						break;
					}
				v.push_back(Clickable(o, cls, it->_value.second, ICON_KIND));
			}
		}
	}
	return v;
}

Common::Array<Clickable> Runner::dboxClickables() const {
	Common::Array<Clickable> v;
	Opt<DboxLayout> ol = w.dboxLayout();
	if (!ol)
		return v;
	const DboxLayout &l = *ol;
	for (uint i = 0; i < l.lines.size(); i++)
		if (contains(active, l.lines[i].first))
			v.push_back(Clickable(l.lines[i].first, Cls::CONVERSATION, l.lines[i].second, 0));
	// H1810: after the view's lines, the scroller's arrows and bar (only with more than one position)
	if (l.scroll) {
		const DboxScroller &sc = *l.scroll;
		v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, sc.up, KIND_SCROLL_UP));
		v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, sc.down, KIND_SCROLL_DOWN));
		v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, sc.bar, KIND_SCROLL_BAR));
	}
	// H502: after the selected panel's lines, the panels' tab rects. While the talk panel is empty the box's hit test
	// leaves the HISTORY tab's point to another engine widget (not decoded) — assumed to select the HISTORY panel as
	// well (AG check BB4)
	if (w.rules.h502DboxHistoryTab) {
		v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, l.tabs[0], KIND_TAB_TALK));
		v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, l.tabs[1], KIND_TAB_HISTORY));
	}
	v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, l.close, KIND_CLOSE));
	v.push_back(Clickable(l.list, Cls::CONVERSATION_LIST, l.rect, KIND_BODY));
	return v;
}

/** HYPOTHESIS H1815 (port choice, the mouse wheel): the clickable InterfaceItem nearest to `(x, y)` whose Mouse Click
 * calls a line step of a scrolled list — MainScroll 0 / 1, ScrollHeaders 0 / 1, ScrollAddrs (k, 0 / 1), PhotoScroll
 * 0 / 1 (`down` = the second of each pair). */
Opt<uint32> Runner::wheelItem(int32 x, int32 y, bool down) const {
	const Hdb &h = *w.h;
	const int32 want = (int32)down;
	auto steps = [&](uint32 owner) -> bool {
		Opt<Record> r = h.read(Cls::INTERFACE_ITEM, owner);
		if (!r)
			return false;
		Common::Array<uint32> tl = h.listOf(Cls::TRIGGER_LIST, r->u32("f48"));
		for (uint i = 0; i < tl.size(); i++) {
			Opt<Record> tr = h.read(Cls::TRIGGER, tl[i]);
			if (!tr)
				continue;
			if (tr->u32("fe8") != (uint32)Event::MOUSE_CLICK)
				continue;
			Common::Array<uint32> al = h.listOf(Cls::ACTION_LIST, tr->u32("fe4"));
			for (uint k = 0; k < al.size(); k++) {
				Opt<Action> a = Action::load(h, al[k]);
				if (!a || a->kind() != 6)
					continue;
				Opt<ProcCall> p = ProcCall::parse(a->body());
				if (!p)
					continue;
				const Common::String &nm = p->name;
				const Common::Array<uint32> &args = p->args;
				bool ok;
				if ((nm == "MainScroll" || nm == "ScrollHeaders" || nm == "PhotoScroll") && args.size() >= 1)
					ok = (int32)args[0] == want;
				else if (nm == "ScrollAddrs" && args.size() >= 2)
					ok = (int32)args[1] == want;
				else
					ok = false;
				if (ok)
					return true;
			}
		}
		return false;
	};
	auto dist = [&](const Arr<int16, 4> &r) -> int32 {
		int32 cx = clampI(x, (int32)r[0], (int32)r[2] - 1);
		int32 cy = clampI(y, (int32)r[1], (int32)r[3] - 1);
		return (cx - x) * (cx - x) + (cy - y) * (cy - y);
	};
	Common::Array<Clickable> cl = clickables();
	Opt<uint32> best;
	int32 bestD = 0;
	for (uint i = 0; i < cl.size(); i++) {
		const Clickable &c = cl[i];
		if (!(c.cls == Cls::INTERFACE_ITEM && steps(c.owner)))
			continue;
		int32 d = dist(c.rect);
		// min_by_key: the first of equal minima
		if (best.isNone() || d < bestD) {
			best = Opt<uint32>(c.owner);
			bestD = d;
		}
	}
	return best;
}

/** Topmost clickable containing screen point (x, y). */
Opt<Clickable> Runner::hit(int32 x, int32 y) const {
	lastHit.set(Opt<Tup2<int32, int32> >(tup(x, y))); // H2170: the camera's shot needs the point
	Common::Array<Clickable> list = clickables();
	const Clickable *c = hitIn(Slice<Clickable>(list), x, y);
	if (c)
		return Opt<Clickable>(*c);
	return Opt<Clickable>();
}

const Clickable *Runner::hitIn(Slice<Clickable> list, int32 x, int32 y) const {
	// H130: CharViews / Explorables / nav-hotspots are tested only when the point's y is inside the View rect (top 90,
	// bottom 330)
	bool band = !w.rules.h130HitChain || (y >= VIEW_TOP && y < VIEW_BOTTOM);
	for (uint i = 0; i < list.size(); i++) {
		const Clickable &c = list[i];
		int32 x1 = c.rect[0], y1 = c.rect[1], x2 = c.rect[2], y2 = c.rect[3];
		bool inBand;
		if (c.cls == Cls::INTERFACE_ITEM || c.cls == Cls::CONVERSATION || c.cls == Cls::CONVERSATION_LIST) {
			inBand = true;
		} else if (c.owner == PANEL_OWNER || c.owner == MENU_OWNER) {
			inBand = true;
		} else if (iconBars.rects.contains(c.owner) && c.kind == ICON_KIND) {
			// H150: icons only in their band (bottom y >= 330, top y < 90)
			Opt<uint> b = barOf(w, c.owner);
			if (b)
				inBand = barBottom(*b) ? y >= VIEW_BOTTOM : y < VIEW_TOP;
			else
				inBand = false;
		} else {
			inBand = band;
		}
		if (inBand && x >= x1 && x < x2 && y >= y1 && y < y2)
			return &list[i];
	}
	return nullptr;
}

// uneval_from_trace / uneval_random_from_trace / uneval_random_seq_from_trace: trace replay (crate::replay), not ported

/** H603: the RandGen / RandGenRange actions of the HDB -> the variable each writes (first argument) */
Common::HashMap<uint32, uint32> randomActions(const Hdb &h) {
	Common::HashMap<uint32, uint32> v;
	if (const Class *c = h.cls(0x41)) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 id = c->objects[i].first;
			Opt<Action> a = Action::load(h, id);
			if (!a)
				continue;
			if (a->kind() != 6)
				continue;
			Opt<ProcCall> p = ProcCall::parse(a->body());
			if (p) {
				if (p->name == "RandGen" || p->name == "RandGenRange") {
					if (!p->args.empty())
						v[id] = p->args[0];
				}
			}
		}
	}
	return v;
}

} // End of namespace XFiles
