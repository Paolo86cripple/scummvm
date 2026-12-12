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

#include "xfiles/world/langlayout.h"
#include "xfiles/world/world.h"

namespace XFiles {

// H2401 (port feature, the game language; static HDB comparison + port runs, NOT traced): the EN DVD Edition 2.05
// HDB's own layout for the French pictures, run over RU 1.00 data. The 2.05 HDB holds 41 RelocateIFace actions the
// RU 1.00 HDB lacks (Q-ING1, H2392) and gives 32 shared items another region. The Activation of such an item takes
// the 2.05 region, then runs the 2.05 trigger's variable writes (its trigger locals) and RelocateIFace actions, in
// order, with the conditions evaluated on the session's variables (scGameLanguage follows the pictures, H2391).
// Nothing is written but trigger locals of a context the RU HDB does not use and the item's rect (`px.itemRects`,
// H179; dropped with the layout) — saves are unaffected.

namespace {

/** VCAction records */
const uint32 ACTION = 0x41;

bool isRelocate(const Action &a) {
	if (a.kind() != 6)
		return false;
	Opt<ProcCall> p = ProcCall::parse(a.body());
	return p.isSome() && p->name == "RelocateIFace";
}

Opt<Arr<int16, 4> > region(const Hdb &h, uint32 item) {
	Opt<Record> r = h.read(Cls::INTERFACE_ITEM, item);
	if (r.isNone())
		return Opt<Arr<int16, 4> >();
	const Value *v = r->field("region");
	if (!v)
		return Opt<Arr<int16, 4> >();
	if (v->tag == Value::kRegionv) {
		Arr<int16, 4> a;
		for (uint i = 0; i < 4; i++)
			a[i] = v->rect[i];
		return Opt<Arr<int16, 4> >(a);
	}
	return Opt<Arr<int16, 4> >();
}

} // End of anonymous namespace

LangRelocs LangRelocs::fromHdbs(const Hdb &own, const Hdb &other) {
	LangRelocs lr;
	const Class *c = other.cls(Cls::INTERFACE_ITEM);
	if (!c)
		return lr;
	for (uint oi = 0; oi < c->objects.size(); oi++) {
		const uint32 item = c->objects[oi].first;
		if (!own.has(Cls::INTERFACE_ITEM, item))
			continue;
		Opt<Arr<int16, 4> > a = region(own, item), b = region(other, item);
		if (a.isSome() && b.isSome()) {
			if (*a != *b)
				lr.regions[item] = *b;
		}
		Opt<Record> r = other.read(Cls::INTERFACE_ITEM, item);
		if (r.isNone())
			continue;
		Common::Array<uint32> tls = other.listOf(Cls::TRIGGER_LIST, r->u32("f48"));
		for (uint ti = 0; ti < tls.size(); ti++) {
			Opt<Record> tr = other.read(Cls::TRIGGER, tls[ti]);
			if (tr.isNone())
				continue;
			if (tr->u32("fe8") != (uint32)Event::ACTIVATION)
				continue;
			Common::Array<Action> list;
			Common::Array<uint32> ids = other.listOf(Cls::ACTION_LIST, tr->u32("fe4"));
			for (uint i = 0; i < ids.size(); i++) {
				Opt<Action> act = Action::load(other, ids[i]);
				if (act.isSome())
					list.push_back(*act);
			}
			bool any = false;
			for (uint i = 0; i < list.size(); i++)
				if (isRelocate(list[i]) && !own.has(ACTION, list[i].id)) {
					any = true;
					break;
				}
			if (!any)
				continue;
			Common::Array<Action> kept;
			for (uint i = 0; i < list.size(); i++)
				if (list[i].kind() == 0 || isRelocate(list[i]))
					kept.push_back(list[i]);
			lr.items[item].push_back(kept);
		}
	}
	return lr;
}

/** H2401: an Activation of `item` takes the other HDB's region and moves for it (`LangRelocs`); the last move that
 * holds wins */
void World::langRelocate(uint32 item) {
	Common::SharedPtr<LangRelocs> lr = langRelocs;
	if (!lr)
		return;
	if (lr->regions.contains(item))
		px.itemRects[item] = lr->regions.getVal(item);
	if (!lr->items.contains(item))
		return;
	const Common::Array<Common::Array<Action> > &lists = lr->items.getVal(item);
	for (uint li = 0; li < lists.size(); li++) {
		const Common::Array<Action> &list = lists[li];
		vars.resetLocals(LOCALS_CTX);
		for (uint k = 0; k < list.size(); k++) {
			const Action &a = list[k];
			Opt<Operands> c = a.condition();
			if (c.isSome()) {
				if (vars.conditionIn(*c, Opt<uint32>(LOCALS_CTX)) != Opt<bool>(true))
					continue;
			}
			if (a.kind() == 0) {
				Opt<Operands> p = Operands::parse(a.body());
				if (p.isSome())
					vars.applyIn(*p, Opt<uint32>(LOCALS_CTX));
			} else {
				Opt<ProcCall> p = ProcCall::parse(a.body());
				if (p.isSome() && p->args.size() >= 4) {
					const uint32 l = p->args[0], t = p->args[1], r0 = p->args[2], b = p->args[3];
					const int32 r = relocatedRight(item, (int32)(int16)l, (int32)(int16)r0);
					px.itemRects[item] = Arr<int16, 4>{(int16)l, (int16)t, (int16)r, (int16)b};
				}
			}
		}
	}
}

} // End of namespace XFiles
