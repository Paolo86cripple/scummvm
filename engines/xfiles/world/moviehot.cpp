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

#include "xfiles/media/hot.h"
#include "xfiles/exetables.h"
#include "xfiles/world/moviehot.h"
#include "xfiles/world/run.h"
#include "xfiles/world/sched.h"
#include "xfiles/world/world.h"

namespace XFiles {

// Movie hotspots and what shooting them does (H1280–H1283, H1322, H1520, H1703).
//
// A video's `.HOT` file (H1280, `media::hot`) lists hotspots: id, rect in movie pixels, active window t0..t1 of movie
// time. While its window is open a hotspot is a click target (H1281), placed at the movie rect + (20, 90) and resized
// by the action-scene difficulty. A click on it is a shot: depending on the id and on what the player holds, one or
// two reactions run (`reactions`). Each reaction is a `Hit` of some scene: the current View goes, a cViewState
// value is written, a "kill movie" plays, and the scene continues (re-entered, another View, nothing).
//
// The front supplies the hotspots of the movies it plays (`Runner::movieHotspots`, times relative to the asset's
// start); the runner times them on its clock from the player's start (state 1).

namespace {

const uint32 TAG_MASK = 0xffff0000;

/** H450: the held object's type of the gun */
const byte GUN_TYPE = 7;
/** H1543: the current inventory value of the stiletto */
const int32 STILETTO = 0x17;
/** The ids traced first (H1322: the Smolnikoff goons, the stairs gunman, the barricade) — the only ones that react
 * with `Rules::h1520MovieHotAllCases` off */
const uint32 FIRST_TRACED_IDS[5] = {201, 211, 221, 222, 223};

/** Rust `Man::survivor`: the position in the View's asset list of the movie with the other man still standing, and its
 * cViewState */
Tup2<uint, byte> manSurvivor(Man m) {
	switch (m) {
	case kManOne: return Tup2<uint, byte>(2, 't');
	default: return Tup2<uint, byte>(1, 'd');
	}
}

Hit nsa(Man man, uint32 k, const char *evidence) {
	TwoMen done;
	done.man = man;
	done.doneViewState = Opt<byte>('a');
	done.done = Then::SetView(0x1fca);
	Hit h;
	h.scene = "NSA porch";
	h.evidence = evidence;
	h.twoMen = Opt<TwoMen>(done);
	h.kill = Opt<uint32>(k);
	h.then = Then::ReEnter();
	return h;
}

Hit pair(Man man, uint32 k) {
	TwoMen done;
	done.man = man;
	done.done = Then::Play(0x9630);
	Hit h;
	h.scene = "two-man scene";
	h.twoMen = Opt<TwoMen>(done);
	h.kill = Opt<uint32>(k);
	h.then = Then::ReEnter();
	return h;
}

Hit goon(uint32 k, const char *evidence) {
	Hit h;
	h.scene = "Smolnikoff goon";
	h.evidence = evidence;
	h.kill = Opt<uint32>(k);
	return h;
}

/** A guard-like hit: cViewState 'r', the kill movie, then `then` */
Hit guard(const char *scene, uint32 k, const Then &then, const char *evidence) {
	Hit h;
	h.scene = scene;
	h.evidence = evidence;
	h.viewState = Opt<byte>('r');
	h.kill = Opt<uint32>(k);
	h.then = then;
	return h;
}

/** Kill movie only */
Hit kill(const char *scene, uint32 k, const char *evidence) {
	Hit h;
	h.scene = scene;
	h.evidence = evidence;
	h.kill = Opt<uint32>(k);
	return h;
}

Hit withViewState(Hit h, byte c) {
	h.viewState = Opt<byte>(c);
	return h;
}

Hit makeSuicide() {
	Hit h;
	h.scene = "shot at the wrong moment (suicide note)";
	h.evidence = "C251";
	h.viewState = Opt<byte>('S');
	h.freeze = true;
	h.layouts = Opt<Layouts>(kLayoutsSuicideNote);
	return h;
}

Hit makeIncompc(const char *evidence, uint32 k) {
	Hit h;
	h.scene = "INCOMPC";
	h.evidence = evidence;
	h.viewState = Opt<byte>('z');
	h.stopPlayers = true;
	h.kill = Opt<uint32>(k);
	return h;
}

Hit makeTrapMulder() {
	Hit h;
	h.scene = "'trap Mulder', red button";
	h.evidence = "C308";
	h.viewState = Opt<byte>('t');
	return h;
}

Hit makeScene470() {
	Hit h;
	h.scene = "470";
	h.viewState = Opt<byte>('b');
	h.clearsObjects = true;
	return h;
}

Hit makeArrest() {
	Hit h;
	h.scene = "shot at anything (arrest)";
	h.freeze = true;
	h.kill = Opt<uint32>(0x4cc8);
	return h;
}

Hit makeMel() {
	Hit h;
	h.scene = "Mel shot";
	h.viewState = Opt<byte>('m');
	h.stopPlayers = true;
	h.layouts = Opt<Layouts>(kLayoutsMelShot);
	h.then = Then::ReEnter();
	return h;
}

const Hit SUICIDE = makeSuicide();
const Hit NSA_ONE = nsa(kManOne, 0x54a0, "C210 / C211");
const Hit NSA_TWO = nsa(kManTwo, 0x549e, "C211");
const Hit PAIR_ONE = pair(kManOne, 0x54d6);
const Hit PAIR_TWO = pair(kManTwo, 0x54d4);
const Hit STAIRS_GUNMAN = guard("Smolnikoff stairs gunman", 0x6f28, Then::ReEnter(), "C170");
const Hit BARRICADE = guard("Smolnikoff barricade", 0x52f6, Then::SetView(0x157d), "C171");
const Hit GOON_1 = goon(0x52ee, "C167 / C168");
const Hit GOON_2 = goon(0x52f0, "C166 / C167 / C168");
const Hit GOON_3 = goon(0x52f2, "C167 / C168");
const Hit GUARD_1 = guard("Secret Base guard 1", 0x5534, Then::ReEnter(), "C214");
const Hit GUARD_2 = guard("Secret Base guard 2", 0x553a, Then::ReEnter(), "C222");
const Hit GUARD_3 = guard("Secret Base guard 3", 0x5530, Then::ReEnter(), "");
const Hit BASE_431 = guard("Secret Base 431", 0xadc3, Then::SetView(0xacfb), "C219");
const Hit BASE_432 = guard("Secret Base 432", 0xbf76, Then::SetView(0x38b7), "");
const Hit INCOMPC_STILETTO = makeIncompc("", 0xbf75);
const Hit INCOMPC_GUN = makeIncompc("C254", 0x138da);
const Hit SCULLY = withViewState(guard("keyguard, Scully", 0xbf7e, Then::SetView(0xc0de), "C253"), 'w');
const Hit COOK_AUTOPSY_441 = withViewState(kill("autopsy room, Cook", 0x5516, "C252"), 'z');
const Hit COOK_AUTOPSY_442 = guard("autopsy room, Cook", 0x5518, Then::Stay(), "C224");
const Hit TRAP_MULDER = makeTrapMulder();
const Hit SCENE_461 = kill("461", 0x138da, "");
const Hit COOK_BLAST_STILETTO = kill("blast door, Cook", 0x5b8a, "C220");
const Hit COOK_BLAST_GUN = withViewState(guard("blast door, Cook", 0xbf7e, Then::SetView(0xc0de), ""), 'd');
const Hit COOK_BLAST_463 = kill("blast door, Cook", 0x5b86, "C256");
const Hit SCENE_470 = makeScene470();
const Hit ARREST = makeArrest();
const Hit MEL = makeMel();

/** What a hotspot needs and does (Rust enum with data). */
struct Response {
	enum Tag {
		/** With the gun; `shot` = the gun fires first: Gun { shot, hit } */
		kGun,
		/** Whatever is held: Anything(hit) */
		kAnything,
		/** With the stiletto `stiletto` only, otherwise `Gun`: StilettoElseGun { stiletto, shot, gun } */
		kStilettoElseGun,
		/** With the gun: shot + the hit; then with the stiletto the hit once more: GunThenStiletto(hit) */
		kGunThenStiletto
	} tag;
	bool shot;
	const Hit *hit;
	const Hit *stiletto;
	const Hit *gun;
};

Response gun(const Hit *hit) {
	Response r = {Response::kGun, false, hit, nullptr, nullptr};
	return r;
}
Response gunShot(const Hit *hit) {
	Response r = {Response::kGun, true, hit, nullptr, nullptr};
	return r;
}
Response anything(const Hit *hit) {
	Response r = {Response::kAnything, false, hit, nullptr, nullptr};
	return r;
}
Response stilettoElseGun(const Hit *stiletto, bool shot, const Hit *g) {
	Response r = {Response::kStilettoElseGun, shot, nullptr, stiletto, g};
	return r;
}
Response gunThenStiletto(const Hit *hit) {
	Response r = {Response::kGunThenStiletto, false, hit, nullptr, nullptr};
	return r;
}

struct HotspotEntry {
	uint32 ids[5];
	uint n;
	Response resp;
};

/** The hotspot ids of the game's `.HOT` files that react, in id order. */
const HotspotEntry HOTSPOTS[] = {
	{{100, 500}, 2, gunShot(&SUICIDE)},
	{{101, 103}, 2, gun(&NSA_ONE)},
	{{102, 104}, 2, gun(&NSA_TWO)},
	{{111, 113, 121, 131, 141}, 5, gun(&PAIR_ONE)},
	{{112, 114, 122, 132, 142}, 5, gun(&PAIR_TWO)},
	{{201}, 1, gun(&STAIRS_GUNMAN)},
	{{211}, 1, gun(&BARRICADE)},
	{{221}, 1, gun(&GOON_1)},
	{{222}, 1, gun(&GOON_2)},
	{{223}, 1, gun(&GOON_3)},
	{{401}, 1, gun(&GUARD_1)},
	{{411}, 1, gun(&GUARD_2)},
	{{421}, 1, gun(&GUARD_3)},
	{{431}, 1, gun(&BASE_431)},
	{{432}, 1, gun(&BASE_432)},
	{{433}, 1, stilettoElseGun(&INCOMPC_STILETTO, true, &INCOMPC_GUN)},
	{{434}, 1, gun(&SCULLY)},
	{{441}, 1, anything(&COOK_AUTOPSY_441)},
	{{442}, 1, gun(&COOK_AUTOPSY_442)},
	{{451}, 1, anything(&TRAP_MULDER)},
	{{461}, 1, gunThenStiletto(&SCENE_461)},
	{{462}, 1, stilettoElseGun(&COOK_BLAST_STILETTO, false, &COOK_BLAST_GUN)},
	{{463}, 1, anything(&COOK_BLAST_463)},
	{{470}, 1, gunThenStiletto(&SCENE_470)},
	{{600}, 1, gunShot(&ARREST)},
	{{666}, 1, gunShot(&MEL)},
};

} // End of anonymous namespace

Common::Array<Reaction> reactions(uint32 id, bool gunHeld, bool stiletto) {
	const Response *resp = nullptr;
	for (uint i = 0; i < ARRAYSIZE(HOTSPOTS) && !resp; i++)
		for (uint k = 0; k < HOTSPOTS[i].n; k++)
			if (HOTSPOTS[i].ids[k] == id) {
				resp = &HOTSPOTS[i].resp;
				break;
			}
	Common::Array<Reaction> v;
	if (!resp)
		return v;
	switch (resp->tag) {
	case Response::kGun:
		if (gunHeld)
			v.push_back(Reaction(resp->shot, resp->hit));
		break;
	case Response::kAnything:
		v.push_back(Reaction(false, resp->hit));
		break;
	case Response::kStilettoElseGun:
		if (stiletto)
			v.push_back(Reaction(false, resp->stiletto));
		else if (gunHeld)
			v.push_back(Reaction(resp->shot, resp->gun));
		break;
	case Response::kGunThenStiletto:
		if (gunHeld)
			v.push_back(Reaction(true, resp->hit));
		if (stiletto)
			v.push_back(Reaction(false, resp->hit));
		break;
	}
	return v;
}

bool isMovieHot(uint32 owner) {
	return (owner & TAG_MASK) == MOVIE_HOT_TAG;
}

HoverCursor hoverCursor(uint32 id, Opt<int32> held) {
	const uint32 FIST = 0x4454;
	const uint32 STILETTO_ITEM = 0x7cbb;
	const uint32 STILETTO_ANIM = 0xe2ef;
	const int32 GUN = 9;
	if (id == 441 || id == 451 || id == 463)
		return HoverCursor::Cursor(FIST);
	if ((id == 433 || id == 461 || id == 470) && held == Opt<int32>(STILETTO))
		return HoverCursor::Cursor(STILETTO_ITEM);
	if (id == 462 && held == Opt<int32>(STILETTO))
		return HoverCursor::Cursor(STILETTO_ANIM);
	if (held == Opt<int32>(GUN))
		return HoverCursor::Gunsight();
	return HoverCursor::Keep();
}

Arr<int16, 4> targetRect(Arr<int16, 4> r, byte difficulty) {
	int32 l = r[0], t = r[1], rt = r[2], b = r[3];
	int32 w = rt - l, hh = b - t;
	auto shrink = [](int32 side) -> int32 { return side > 10 ? -((int32)((double)side * 0.125)) : 0; };
	int32 dx, dy;
	bool clip;
	switch (difficulty) {
	case 'E':
		dx = (int32)((double)w * 0.15);
		dy = (int32)((double)hh * 0.15);
		clip = true;
		break;
	case 'H':
		dx = shrink(w);
		dy = shrink(hh);
		clip = false;
		break;
	default:
		dx = 0;
		dy = 0;
		clip = false;
		break;
	}
	l = l - dx;
	t = t - dy;
	rt = rt + dx;
	b = b + dy;
	if (rt - l < 1 || b - t < 1)
		return Arr<int16, 4>();
	if (clip) {
		l = MAX<int32>(l, 0);
		t = MAX<int32>(t, 0);
		rt = MIN<int32>(rt, 600);
		b = MIN<int32>(b, 240);
		if (rt <= l || b <= t)
			return Arr<int16, 4>();
	}
	return Arr<int16, 4>{(int16)l, (int16)t, (int16)rt, (int16)b};
}

void World::postPlayer(uint32 asset) {
	if (h->has(Cls::ASSET_REF, asset)) {
		cvAssets.push_back(tup(asset, (uint32)0));
		out.push_back(Out::PlayerPost(asset));
	}
}

Opt<uint32> World::removeViewAtHit() {
	Opt<uint32> v = view.take();
	if (v.isSome())
		out.push_back(Out::Fire(*v, Event::DEACTIVATION));
	Opt<uint32> bg = background.take();
	if (bg.isSome())
		out.push_back(Out::Fire(*bg, Event::DEACTIVATION));
	Common::Array<uint32> hs;
	hs.swap(hotspots);
	for (uint i = 0; i < hs.size(); i++)
		fireCmd(hs[i], Event::DEACTIVATION);
	Common::Array<uint32> xs;
	xs.swap(_explorables);
	for (uint i = 0; i < xs.size(); i++)
		fireCmd(xs[i], Event::DEACTIVATION);
	exitCharViews();
	return v;
}

void World::writeViewState(byte c) {
	if (viewStateVar.isSome())
		vars.setNative(*viewStateVar, Opt<int32>((int32)c), 0);
}

bool World::twoMenHit(uint32 v, Man man) {
	Opt<Record> rec = h->read(Cls::VIEW, v);
	uint32 list = rec.isSome() ? rec->u32("f2c") : 0;
	Common::Array<uint32> items = h->listOf(Cls::ASSET_REF_LIST, list);
	bool bothStanding = !items.empty() && isEnabled(Cls::ASSET_REF, items[0]);
	Opt<uint> survivor;
	if (bothStanding) {
		Tup2<uint, byte> s = manSurvivor(man);
		writeViewState(s.second);
		survivor = Opt<uint>(s.first);
	}
	for (uint k = 0; k < items.size(); k++)
		enabled[key2(Cls::ASSET_REF, items[k])] = (byte)(Opt<uint>(k) == survivor);
	return survivor.isNone();
}

void World::gunHit(const Hit &hit, uint32 hotspot, Common::Array<Common::String> &log) {
	if (!rules.h1322MovieHotViewRemoval) {
		if (hit.kill.isSome())
			postPlayer(*hit.kill);
		return;
	}
	Then then = hit.then;
	if (hit.twoMen.isSome() && view.isSome()) {
		const TwoMen &tm = *hit.twoMen;
		if (twoMenHit(*view, tm.man)) {
			if (tm.doneViewState.isSome())
				writeViewState(*tm.doneViewState);
			then = tm.done;
		}
	}
	Opt<uint32> removed = removeViewAtHit();
	if (hit.viewState.isSome())
		writeViewState(*hit.viewState);
	if (hit.stopPlayers)
		out.push_back(Out::TravelStopPlayers());
	if (hit.freeze) {
		if (rules.h1703SuicideFreeze) {
			out.push_back(Out::Freeze(hotspot));
			log.push_back(Common::String::format("H1703: hotspot %u: the game frozen (the command drop / screen fade not modelled)", hotspot));
		} else {
			log.push_back(Common::String::format("H1520: hotspot %u: the freeze (commands dropped, screen fade, objects frozen) not modelled", hotspot));
		}
	}
	if (hit.layouts.isSome()) {
		const Common::Array<uint32> &set = *hit.layouts == kLayoutsMelShot ? h->exe->melShotLayouts : h->exe->suicideNoteLayouts;
		if (!set.empty()) {
			int32 last = (int32)(set.size() - 1);
			int32 k = CLIP<int32>(liveRandValue(0, last).unwrapOr(0), 0, last);
			uint32 layout = set[(uint)k];
			engineLayout(layout, 0); // an engine type-5 show (H70)
		}
	}
	if (hit.clearsObjects)
		log.push_back(Common::String::format("H1520: hotspot %u: the removal of some app objects not modelled", hotspot));
	if (hit.kill.isSome())
		postPlayer(*hit.kill);
	switch (then.tag) {
	case Then::kThenStay:
		break;
	case Then::kThenReEnter:
		if (removed.isSome()) {
			uint32 v = *removed;
			Opt<uint32> vp = viewpointOf(v);
			transition(v, 0, TransSrc::SetView(0), vp, Slice<uint32>());
		}
		break;
	case Then::kThenSetView:
		engineSetView(then.view);
		break;
	case Then::kThenPlay:
		postPlayer(then.asset);
		break;
	}
}

Common::Array<Clickable> Runner::movieHotClickables() const {
	if (!w.rules.h1281MovieHotspots || movieHotspots.empty())
		return Common::Array<Clickable>();
	byte d = w.actionDifficulty();
	Common::Array<Tup2<uint64, Clickable> > v;
	// the View's background movie (H53: a goon View's movie is its f2c asset) and the started players
	Common::Array<uint32> assets;
	if (background.isSome())
		assets.push_back(*background);
	Common::Array<uint32> st = started();
	for (uint i = 0; i < st.size(); i++)
		assets.push_back(st[i]);
	for (uint ai = 0; ai < assets.size(); ai++) {
		uint32 a = assets[ai];
		if (!movieHotspots.contains(a) || !movieStart.contains(a))
			continue;
		const Common::Array<Hotspot> &hs = movieHotspots.getVal(a);
		uint64 t0 = movieStart.getVal(a);
		Opt<Tup2<bool, bool> > in = mediaInputsH51(*w.h, a);
		if (!(in.isSome() && in->first))
			continue;
		uint64 t = satSub64(now, t0);
		for (uint k = 0; k < hs.size(); k++) {
			const Hotspot &hp = hs[k];
			if (!((uint64)hp.t0 <= t && t < (uint64)hp.t1))
				continue;
			Arr<int16, 4> tr = targetRect(Arr<int16, 4>{hp.rect[0], hp.rect[1], hp.rect[2], hp.rect[3]}, d);
			int16 l = tr[0], tp = tr[1], r = tr[2], b = tr[3];
			if (r <= l || b <= tp)
				continue;
			Arr<int16, 4> rect = {(int16)(l + 20), (int16)(tp + 90), (int16)(r + 20), (int16)(b + 90)};
			v.push_back(tup(t0 + (uint64)hp.t0, Clickable(MOVIE_HOT_TAG | (hp.id & 0xffff), 0, rect, a)));
		}
	}
	stableSort(v, [](const Tup2<uint64, Clickable> &x, const Tup2<uint64, Clickable> &y) { return x.first < y.first; });
	Common::Array<Clickable> res;
	for (uint i = 0; i < v.size(); i++)
		res.push_back(v[i].second);
	return res;
}

void Runner::movieHotClick(uint32 id, uint32 movie) {
	bool gunHeld = w.dev.held == Opt<byte>(GUN_TYPE) || !w.rules.h1282MovieHotGun;
	bool traced = false;
	for (uint i = 0; i < ARRAYSIZE(FIRST_TRACED_IDS); i++)
		if (FIRST_TRACED_IDS[i] == id)
			traced = true;
	if (!w.rules.h1520MovieHotAllCases && !traced) {
		log.push_back(Common::String::format("H1282: movie hotspot %u of 0x%x clicked — not modelled (H1520 off)", id, movie));
		return;
	}
	bool stiletto = w.inventoryValue() == STILETTO;
	Common::Array<Reaction> rs = reactions(id, gunHeld, stiletto);
	if (rs.empty()) {
		log.push_back(Common::String::format("H1282: movie hotspot %u of 0x%x clicked — nothing (no reaction; without the gun: C165)", id, movie));
		return;
	}
	for (uint i = 0; i < rs.size(); i++) {
		const Reaction &r = rs[i];
		const char *evidence = r.hit->evidence[0] == '\0' ? "untraced" : r.hit->evidence;
		log.push_back(Common::String::format("H1520: hotspot %u hit → %s (%s)%s (gunsight cursor not modelled)", id,
		                                     r.hit->scene, evidence, r.shot ? " after the gun's shot" : ""));
		if (r.shot)
			gunShotStart(Opt<Cmd>());
		Common::Array<Common::String> l;
		w.gunHit(*r.hit, id, l);
		for (uint k = 0; k < l.size(); k++)
			log.push_back(l[k]);
	}
}

bool Runner::movieHotEngineClick(uint32 owner) {
	if (!isMovieHot(owner))
		return false;
	// the playing movie that holds this id now (the topmost target's asset)
	uint32 movie = 0;
	Common::Array<Clickable> cs = movieHotClickables();
	for (uint i = 0; i < cs.size(); i++)
		if (cs[i].owner == owner) {
			movie = cs[i].kind;
			break;
		}
	pushBack(Cmd::MovieHot(owner & 0xffff, movie));
	return true;
}

Common::Array<Hotspot> relativeToStart(Slice<Hotspot> hs, uint32 start) {
	Common::Array<Hotspot> v;
	for (uint i = 0; i < hs.size(); i++) {
		if (!(hs[i].t1 > start))
			continue;
		Hotspot n = hs[i];
		n.t0 = satSub(hs[i].t0, start);
		n.t1 = hs[i].t1 - start;
		v.push_back(n);
	}
	return v;
}

} // End of namespace XFiles
