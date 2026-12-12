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

#include "xfiles/exetables.h"
#include "xfiles/world/shootout.h"
#include "xfiles/world/world.h"

namespace XFiles {

// HYPOTHESIS H730 (static reading, the rounds hold on C166–C168): the Smolnikoff shootout's native procedures (Node 6,
// "The Russians"). Three goons; each round DoSmolShootout picks a standing goon and sets the View of its next
// appearance (the pick Views are read from `XFiles.exe`), SmolGoonShot1 marks it shot and mirrors the shot flags into
// three game variables, SmIsWillShot1 / SmGoonShoots decide whether a goon's shot hits Willmore by a chance that
// depends on the action-scene difficulty and the goon's appearance.
//
// Draws use the H550 generator (`World::liveRandValue`). Outside live play a draw is unknown: the state then becomes
// unknown until the next InitSmShootout and the procedures fall back to H192's generic handling (logged). The e2e
// harness instead feeds the original's picks and outcomes from its trace (H1320).

namespace {

/** The View when every goon is down (first floor clear, C167) */
const uint32 ALL_DOWN_VIEW = 0x1458;
/** The AssetRef played when a goon hits Willmore */
const uint32 WILL_SHOT_ASSET = 0x52b0;
/** Pref_cActionSceneDifficulty (RegPreferences' 13th variable) */
const uint32 VAR_ACTION_DIFFICULTY = 0x3df;

/** Percent chance that a goon's shot hits Willmore: rows = appearance, columns = easy / normal / hard. */
const int32 HIT_PERCENT[2][3] = {{20, 40, 60}, {50, 65, 80}};

int32 hitPercent(Appearance appearance, Difficulty difficulty) {
	uint row = 0;
	switch (appearance) {
	case kAppearanceFirst: row = 0; break;
	case kAppearanceLater: row = 1; break;
	}
	uint col = 0;
	switch (difficulty) {
	case kDifficultyEasy: col = 0; break;
	case kDifficultyNormal: col = 1; break;
	case kDifficultyHard: col = 2; break;
	}
	return HIT_PERCENT[row][col];
}

} // End of anonymous namespace

Difficulty difficultyFromPref(byte c) {
	switch (c) {
	case 'E': return kDifficultyEasy;
	case 'H': return kDifficultyHard;
	default: return kDifficultyNormal;
	}
}

Opt<Appearance> Goon::appearance() const {
	switch (picks) {
	case 0: return Opt<Appearance>();
	case 1: return Opt<Appearance>(kAppearanceFirst);
	default: return Opt<Appearance>(kAppearanceLater);
	}
}

Opt<uint> Smol::standingFrom(uint drawn) const {
	for (uint k = 0; k < 3; k++) {
		uint i = (drawn + k) % 3;
		if (!goons[i].shot)
			return Opt<uint>(i);
	}
	return Opt<uint>();
}

uint32 Smol::appear(uint i, Slice<Arr<uint32, 3> > table) {
	Goon &g = goons[i];
	const Arr<uint32, 3> *row = table.get(i);
	uint32 view = row ? (*row)[g.picks] : 0;
	g.picks = MIN<uint32>(g.picks + 1, 2);
	if (view == 0)
		return ALL_DOWN_VIEW;
	return view;
}

byte World::actionDifficulty() const {
	return (byte)vars.get(VAR_ACTION_DIFFICULTY).unwrapOr(0);
}

Difficulty World::smolDifficulty() const {
	return difficultyFromPref(actionDifficulty());
}

void World::smolInit(Slice<uint32> args) {
	Smol s;
	for (uint k = 0; k < 3 && k < args.size(); k++) {
		uint32 v = args[k];
		if (vars.has(v))
			s.goons[k].var = v;
	}
	px.smol = s;
}

void World::smolTimerStop(uint32 n) {
	engineTimerStops.push_back((byte)n);
	post(Msg(0, 0), PostSrc::Engine());
}

bool World::smolProc(uint32 action, const Common::String &name, Slice<uint32> args) {
	if (name == "DoSmolShootout")
		return smolNextRound();
	if (name == "SmolGoonShot1")
		return smolGoonShot();
	if (name == "SmIsWillShot1" && args.size() >= 1)
		return smolTargetShoots(action, args[0]);
	if (name == "SmGoonShoots" && args.size() >= 3)
		return smolGoonShoots(args[0], args[1], args[2]);
	return false;
}

/** The exe's pick table as `[u32; 3]` rows */
static Common::Array<Arr<uint32, 3> > pickViews(const Hdb &h) {
	Common::Array<Arr<uint32, 3> > t;
	for (uint i = 0; i < h.exe->smolPickViews.size(); i++) {
		const U32Row<3> &r = h.exe->smolPickViews[i];
		t.push_back(Arr<uint32, 3>{r[0], r[1], r[2]});
	}
	return t;
}

bool World::smolNextRound() {
	if (px.smol.unknown || h->exe->smolPickViews.empty())
		return false;
	if (liveRand.isNone()) {
		if (!smolTracePicks.empty()) {
			uint32 pick = smolTracePicks.front();
			smolTracePicks.remove_at(0);
			smolPickFromTrace(pick);
			return true;
		}
	}
	Opt<uint> target;
	bool allShot = true;
	for (uint i = 0; i < 3; i++)
		if (!px.smol.goons[i].shot)
			allShot = false;
	if (!allShot) {
		Opt<int32> drawn = liveRandValue(1, 3);
		if (drawn.isNone()) {
			px.smol.unknown = true;
			return false;
		}
		target = px.smol.standingFrom((uint)*drawn - 1);
	}
	px.smol.target = target;
	uint32 v;
	if (target.isSome()) {
		Common::Array<Arr<uint32, 3> > table = pickViews(*h);
		v = px.smol.appear(*target, table);
	} else {
		v = ALL_DOWN_VIEW;
	}
	engineSetView(v);
	return true;
}

bool World::smolGoonShot() {
	if (px.smol.unknown)
		return false;
	if (px.smol.target.isSome())
		px.smol.goons[*px.smol.target].shot = true;
	for (uint i = 0; i < 3; i++) {
		Goon g = px.smol.goons[i];
		if (g.var != 0)
			vars.setNative(g.var, Opt<int32>((int32)g.shot), 2);
	}
	return true;
}

bool World::smolTargetShoots(uint32 action, uint32 timer) {
	if (px.smol.unknown)
		return false;
	if (px.smol.target.isNone())
		return true;
	uint i = *px.smol.target;
	bool hit;
	Opt<Appearance> a = px.smol.goons[i].appearance();
	if (a.isNone()) {
		hit = false;
	} else {
		int32 chance = hitPercent(*a, smolDifficulty());
		Opt<int32> r = liveRandValue(0, 100);
		if (r.isSome()) {
			hit = *r < chance;
		} else {
			// H1320: the original's outcome (e2e input)
			if (smolTraceWill.empty())
				return false;
			hit = smolTraceWill.front();
			smolTraceWill.remove_at(0);
		}
	}
	if (hit) {
		smolTimerStop(timer);
		smolPlay(action, WILL_SHOT_ASSET);
	}
	return true;
}

bool World::smolGoonShoots(uint32 result, uint32 appearance, uint32 timer) {
	Opt<int32> value = vars.get(appearance);
	if (value.isNone())
		return false;
	Opt<Appearance> app;
	if (*value == 2)
		app = Opt<Appearance>(kAppearanceFirst);
	else if (*value == 3)
		app = Opt<Appearance>(kAppearanceLater);
	bool hit;
	if (app.isNone()) {
		hit = false;
	} else {
		int32 chance = hitPercent(*app, smolDifficulty());
		Opt<int32> r = liveRandValue(0, 100);
		if (r.isNone())
			return false;
		hit = *r < chance;
	}
	if (!hit)
		smolTimerStop(timer);
	if (vars.get(result) != Opt<int32>((int32)hit))
		vars.setNative(result, Opt<int32>((int32)hit), 2);
	return true;
}

void World::smolPickFromTrace(uint32 v) {
	Smol &s = px.smol;
	s.target = Opt<uint>();
	const Common::Array<U32Row<3> > &rows = h->exe->smolPickViews;
	for (uint i = 0; i < rows.size(); i++) {
		for (uint j = 0; j < 3; j++) {
			if (rows[i][j] == v) {
				s.target = Opt<uint>(i);
				s.goons[i].picks = MIN<uint32>((uint32)j + 1, 2);
				break;
			}
		}
	}
	engineSetView(v);
}

void World::smolPlay(uint32 action, uint32 asset) {
	if (h->has(Cls::ASSET_REF, asset) && !loopingPlayers.contains(asset)) {
		Opt<uint32> tl = triggerListOf(asset);
		played[asset] = true;
		out.push_back(Out::Reg(asset, tl, RegCause::PlayAsset(action)));
		out.push_back(Out::Fire(asset, Event::ACTIVATION));
	}
}

// picks_from_trace: trace-replay only (crate::replay), not ported

} // End of namespace XFiles
