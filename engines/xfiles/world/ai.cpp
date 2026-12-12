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

#include "xfiles/world/ai.h"
#include "xfiles/world/world.h"

namespace XFiles {

// HYPOTHESES H621–H623: the artificial-intuition ("AI") icon, the game's EvidenceIcon 0xdb79 (bar 6 at (530,48),
// picture 0xdd7c = XG/56700.pff entries 0..7). XT/80249.xtx (the game's help): "the icon starts spinning when you are
// close to something important; a click on it then takes you to the important object".
//
// State (static reading, `RE_NOTES` H621–H623):
// - SetAIList(trigger, list) remembers a hint ActionList and the trigger its actions are posted with (list 0 clears
//   both); ClearAIList clears them and the glow (H621).
// - SetAIGlow(n): 0 stops the icon's animation; 1 starts it; n > 1 starts it and names the View a click goes to (H622).
// - The save keeps the list: VCGameState f54 = action list, f58 = trigger (data: fo-056-end.x 0xe324 / 0xe31d after
//   `traces/fo-056.jsonl` 152.82 SetAIList(0xe31d, 0xe324); fo-057-end.x 0 / 0 after 118.11 ClearAIList).

bool World::aiPrefOn() const {
	Opt<int32> v = vars.get(PREF_AI);
	return v.isNone() || *v != 0;
}

void World::aiProc(const Common::String &name, Slice<uint32> args) {
	if (name == "SetAIList" && args.size() >= 2 && args[1] != 0) {
		const uint32 trigger = args[0], list = args[1];
		if (ai.list != list)
			ai.cursor = 0;
		ai.trigger = trigger;
		ai.list = list;
	} else if (name == "SetAIList") {
		ai.trigger = 0;
		ai.list = 0;
		ai.cursor = 0;
	} else if (name == "ClearAIList") {
		ai = Ai();
	} else if (name == "SetAIGlow" && args.size() >= 1) {
		const uint32 n = args[0];
		ai.glow = n != 0;
		ai.target = n > 1 ? n : 0;
	}
}

Common::Array<uint32> World::aiActions() const {
	if (ai.list == 0)
		return Common::Array<uint32>();
	return h->listOf(Cls::ACTION_LIST, ai.list);
}

bool World::aiCond(uint32 action) const {
	Opt<Action> a = Action::load(*h, action);
	if (a.isNone())
		return false;
	Opt<Operands> c = a->condition();
	if (c.isNone())
		return true;
	return vars.conditionIn(*c, Opt<uint32>(ai.trigger)).unwrapOr(false);
}

bool World::aiLit() const {
	if (ai.glow)
		return true;
	Common::Array<uint32> as = aiActions();
	for (uint i = 0; i < as.size(); i++)
		if (aiCond(as[i]))
			return true;
	return false;
}

void World::aiClick() {
	if (ai.glow) {
		if (ai.target != 0 && h->has(Cls::VIEW, ai.target))
			engineSetView(ai.target);
		return;
	}
	Common::Array<uint32> hints = aiActions();
	if (hints.empty())
		return;
	const uint start = ai.cursor % hints.size();
	uint looked = 0;
	for (uint i = 0; i < hints.size(); i++) {
		const uint32 a = hints[(start + i) % hints.size()];
		looked += 1;
		if (!aiCond(a))
			continue;
		Opt<Action> x = Action::load(*h, a);
		const byte kind = x.isSome() ? x->kind() : 0;
		if (kind == 1 && dboxLayout().isSome())
			dboxClose();
		post(Msg(a, ai.trigger), PostSrc::Engine());
		if (kind != 0)
			break;
	}
	ai.cursor = (start + looked) % hints.size();
}

void World::aiSeed() {
	const Class *c = gam->cls(Cls::GAME_STATE);
	if (!c || c->objects.empty())
		return;
	const uint32 id = c->objects[0].first;
	Opt<Record> r = gam->read(Cls::GAME_STATE, id);
	if (r.isNone())
		return;
	const uint32 list = r->u32("f54"), trigger = r->u32("f58");
	if (list != 0 && h->has(Cls::ACTION_LIST, list)) {
		ai.list = list;
		ai.trigger = trigger;
	}
}

} // End of namespace XFiles
