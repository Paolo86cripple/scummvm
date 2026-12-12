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

// Port of Shiloh `world/vars.rs`: variable store and operand evaluation (H46 decoding; confirmed by C22: 70/70
// evaluable conditions on fo-005 replay and 70/70 pre-registered on fo-006).
//
// Initial values: VCVariable records (class 0x53) of XFiles.gam: value = f38, type = f41 & 0x7f (0 char, 1/2 int,
// 3 string). Operand kind 4 = a key into the event-context map of the message's runtime trigger (HYPOTHESIS H90,
// `setEventCtx`); without a known map it evaluates to None ("not evaluable"). Operand kind 1 is a trigger-local
// variable (HYPOTHESIS H73, `*In` methods); without a trigger context it is None as before.
// Not ported: the `#[cfg(test)]` module.

#include "xfiles/world/vars.h"

namespace XFiles {

namespace {

/** H73: the kind of value a trigger-local slot keeps. */
enum LocalKind {
	kLocalInteger,
	/** stored as 0 / 1 */
	kLocalBoolean,
	/** stored as a signed 8-bit value */
	kLocalCharacter
};

int32 localStore(LocalKind k, int32 v) {
	switch (k) {
	case kLocalInteger:
		return v;
	case kLocalBoolean:
		return (int32)(v != 0);
	case kLocalCharacter:
	default:
		return (int32)(int8)(byte)v;
	}
}

struct LocalGroup {
	uint32 firstId;
	uint n;
	LocalKind kind;
};

/** HYPOTHESIS H73: the trigger-local groups as (first operand id, slot count, kind): Integer A..H, Boolean A..L,
 * Character A..D. The flattened slot array keeps the groups in this order. */
const LocalGroup LOCAL_GROUPS[3] = {{0, 8, kLocalInteger}, {10000, 12, kLocalBoolean}, {20000, 4, kLocalCharacter}};

/** The flattened slot and kind of a kind-1 operand id; an id outside every group addresses Integer A. */
Tup2<uint, LocalKind> localSlot(uint32 id) {
	uint firstSlot = 0;
	for (uint g = 0; g < 3; g++) {
		const LocalGroup &lg = LOCAL_GROUPS[g];
		if (id >= lg.firstId) {
			uint32 k = id - lg.firstId;
			if ((uint)k < lg.n)
				return Tup2<uint, LocalKind>(firstSlot + (uint)k, lg.kind);
		}
		firstSlot += lg.n;
	}
	return Tup2<uint, LocalKind>(0, kLocalInteger);
}

/** A text that stands for a character: exactly one byte, compared as a signed value. */
Opt<int32> singleChar(Slice<byte> t) {
	if (t.size() == 1)
		return Opt<int32>((int32)(int8)t[0]);
	return Opt<int32>();
}

/** value of a variable as the engine reads it: char sign-extended from 8 bits, else 32-bit */
int32 read(Var v) {
	if (v.typ == 0)
		return (int32)(int8)(byte)v.value;
	return v.value;
}

} // End of anonymous namespace

Vars Vars::fromGam(const Hdb &gam) {
	Vars out;
	if (const Class *c = gam.cls(0x53)) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 id = c->objects[i].first;
			Opt<Record> r = gam.read(0x53, id);
			if (r)
				out.vars[id] = Var((int32)r->u32("f38"), (byte)(r->u32("f41") & 0x7f));
		}
	}
	if (const Class *c = gam.cls(0x50)) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 id = c->objects[i].first;
			Bytes t;
			Opt<Record> r = gam.read(0x50, id);
			if (r) {
				Opt<BlobRef> b = r->blob("text");
				if (b && b->len > 0) {
					Opt<Bytes> bb = gam.blobCopy(*b);
					if (bb)
						t = *bb;
				}
			}
			for (uint n = 0; n < t.size(); n++)
				if (t[n] == 0) {
					t.resize(n);
					break;
				}
			out.strings[id] = t;
		}
	}
	return out;
}

Opt<Common::Array<byte> > Vars::text(uint32 id) const {
	Common::HashMap<uint32, Var>::const_iterator v = vars.find(id);
	if (v == vars.end() || !(v->_value.typ == 3 && !tainted.contains(id)))
		return Opt<Common::Array<byte> >();
	Common::HashMap<uint32, Bytes>::const_iterator t = texts.find(id);
	if (t != texts.end())
		return Opt<Common::Array<byte> >(t->_value);
	Common::HashMap<uint32, Bytes>::const_iterator s = strings.find((uint32)v->_value.value);
	if (s != strings.end())
		return Opt<Common::Array<byte> >(s->_value);
	return Opt<Common::Array<byte> >(Bytes());
}

Common::Array<Tup2<uint32, Common::Array<byte> > > Vars::changedTexts() const {
	Common::Array<Tup2<uint32, Common::Array<byte> > > v;
	for (Common::HashMap<uint32, Bytes>::const_iterator it = texts.begin(); it != texts.end(); ++it)
		v.push_back(tup(it->_key, it->_value));
	// keys are unique: sorting the tuples = sorting by key
	stableSort(v, [](const Tup2<uint32, Bytes> &a, const Tup2<uint32, Bytes> &b) { return a.first < b.first; });
	return v;
}

bool Vars::setText(uint32 id, Slice<byte> text) {
	Opt<Bytes> cur = this->text(id);
	if (cur.isNone())
		return false;
	if (!(Slice<byte>(*cur) == text))
		texts[id] = text.toVec();
	return true;
}

Opt<int32> Vars::get(uint32 id) const {
	if (tainted.contains(id))
		return Opt<int32>();
	Common::HashMap<uint32, Var>::const_iterator v = vars.find(id);
	if (v == vars.end())
		return Opt<int32>();
	return Opt<int32>(read(v->_value));
}

Opt<int32> Vars::operand(uint32 v, byte kind) const {
	return operandIn(v, kind, Opt<uint32>());
}

Common::Array<Tup3<uint32, Opt<int32>, byte> > Vars::stored() const {
	Common::Array<Tup3<uint32, Opt<int32>, byte> > v;
	for (Common::HashMap<uint32, Var>::const_iterator it = vars.begin(); it != vars.end(); ++it) {
		Opt<int32> val;
		if (!tainted.contains(it->_key))
			val = Opt<int32>(it->_value.value);
		v.push_back(tup(it->_key, val, it->_value.typ));
	}
	stableSort(v, [](const Tup3<uint32, Opt<int32>, byte> &a, const Tup3<uint32, Opt<int32>, byte> &b) {
		return a.first < b.first;
	});
	return v;
}

Opt<byte> Vars::typ(uint32 id) const {
	Common::HashMap<uint32, Var>::const_iterator v = vars.find(id);
	if (v == vars.end())
		return Opt<byte>();
	return Opt<byte>(v->_value.typ);
}

bool Vars::has(uint32 id) const {
	return vars.contains(id);
}

bool Vars::setNative(uint32 id, Opt<int32> value, byte typ_) {
	Common::HashMap<uint32, Var>::iterator v = vars.find(id);
	if (v == vars.end())
		return false;
	v->_value.typ = typ_;
	texts.erase(id);
	if (value) {
		v->_value.value = *value;
		tainted.erase(id);
	} else {
		tainted[id] = true;
	}
	return true;
}

void Vars::resetLocals(uint32 trigger) {
	locals[trigger] = Arr<int32, LOCAL_SLOTS>();
}

void Vars::setEventCtx(uint32 trigger, const Opt<Common::Array<Tup2<uint32, int32> > > &map) {
	if (map)
		eventCtx[trigger] = *map;
	else
		eventCtx.erase(trigger);
}

Opt<int32> Vars::eventValue(uint32 trigger, uint32 key) const {
	if (trigger == 0)
		return Opt<int32>(0);
	Common::HashMap<uint32, Common::Array<Tup2<uint32, int32> > >::const_iterator m = eventCtx.find(trigger);
	if (m == eventCtx.end())
		return Opt<int32>();
	for (uint i = 0; i < m->_value.size(); i++)
		if (m->_value[i].first == key)
			return Opt<int32>(m->_value[i].second);
	return Opt<int32>();
}

int32 Vars::local(uint32 trigger, uint32 id) const {
	if (trigger == 0)
		return 0;
	Common::HashMap<uint32, Arr<int32, LOCAL_SLOTS> >::const_iterator l = locals.find(trigger);
	if (l == locals.end())
		return 0;
	return l->_value[localSlot(id).first];
}

int32 Vars::setLocal(uint32 trigger, uint32 id, int32 v) {
	Tup2<uint, LocalKind> sk = localSlot(id);
	v = localStore(sk.second, v);
	if (trigger != 0) {
		if (!locals.contains(trigger))
			locals[trigger] = Arr<int32, LOCAL_SLOTS>();
		locals[trigger][sk.first] = v;
	}
	return v;
}

Opt<int32> Vars::operandIn(uint32 v, byte kind, Opt<uint32> trigger) const {
	switch (kind) {
	case 0:
		return get(v);
	case 1:
		if (trigger)
			return Opt<int32>(local(*trigger, v));
		return Opt<int32>();
	case 2:
	case 3:
	case 5:
		return Opt<int32>((int32)v);
	case 4:
		if (h90EventCtx) {
			if (trigger)
				return eventValue(*trigger, v);
			return Opt<int32>();
		}
		return Opt<int32>(); // 4 without H90: not modelled
	default:
		return Opt<int32>();
	}
}

Opt<bool> Vars::condition(const Operands &c) const {
	return conditionIn(c, Opt<uint32>());
}

Opt<bool> Vars::conditionIn(const Operands &c, Opt<uint32> trigger) const {
	if (h650StringCompare && (c.op == 0 || c.op == 1)) {
		Opt<Opt<bool> > eq = stringEqual(c);
		if (eq) {
			if (eq->isSome())
				return Opt<bool>(**eq == (c.op == 0));
			return Opt<bool>();
		}
	}
	Opt<int32> oa = operandIn(c.lhs, c.lhsKind, trigger);
	if (!oa)
		return Opt<bool>();
	Opt<int32> ob = operandIn(c.rhs, c.rhsKind, trigger);
	if (!ob)
		return Opt<bool>();
	int32 a = *oa, b = *ob;
	switch (c.op) {
	case 0:
		return Opt<bool>(a == b);
	case 1:
		return Opt<bool>(a != b);
	case 2:
		return Opt<bool>(a > b);
	case 3:
		return Opt<bool>(a < b);
	case 4:
		return Opt<bool>(a >= b);
	case 5:
		return Opt<bool>(a <= b);
	case 6:
		return Opt<bool>(a != 0 && b != 0);
	case 7:
		return Opt<bool>(a != 0 || b != 0);
	default:
		return Opt<bool>();
	}
}

Side Vars::side(uint32 v, byte kind) const {
	switch (kind) {
	case 0: {
		Opt<Bytes> t = text(v);
		if (t)
			return Side::Text(*t);
		return Side::Value(get(v));
	}
	case 2:
	case 3:
	case 5:
		return Side::Immediate((int32)v);
	default:
		return Side::Other();
	}
}

/**
 * HYPOTHESIS H650: `==` when an operand is a string variable. None = no string variable takes part (the integer
 * rule applies); Some(None) = not evaluable.
 * - two texts: byte-equal (case-sensitive);
 * - a text and a variable (either side) or a text left of an immediate: the text must be one character, equal to the value;
 * - an immediate left of a text: the text may be at most one character, its first (0 for "") equal to the value.
 * A local or event-context operand next to a text keeps the integer rule (no HDB condition has one).
 */
Opt<Opt<bool> > Vars::stringEqual(const Operands &c) const {
	Side lhs = side(c.lhs, c.lhsKind);
	Side rhs = side(c.rhs, c.rhsKind);
	auto charIs = [](const Bytes &t, Opt<int32> v) -> Opt<bool> {
		Opt<int32> ch = singleChar(Slice<byte>(t));
		if (ch.isNone())
			return Opt<bool>(false);
		if (v)
			return Opt<bool>(*v == *ch);
		return Opt<bool>();
	};
	if (lhs.tag == Side::kSideText && rhs.tag == Side::kSideText)
		return Opt<Opt<bool> >(Opt<bool>(lhs.text == rhs.text));
	if (lhs.tag == Side::kSideText && rhs.tag == Side::kSideValue)
		return Opt<Opt<bool> >(charIs(lhs.text, rhs.value));
	if (lhs.tag == Side::kSideValue && rhs.tag == Side::kSideText)
		return Opt<Opt<bool> >(charIs(rhs.text, lhs.value));
	if (lhs.tag == Side::kSideText && rhs.tag == Side::kSideImmediate)
		return Opt<Opt<bool> >(charIs(lhs.text, Opt<int32>(rhs.immediate)));
	if (lhs.tag == Side::kSideImmediate && rhs.tag == Side::kSideText) {
		const Bytes &t = rhs.text;
		int32 first = t.empty() ? 0 : (int32)(int8)t[0];
		return Opt<Opt<bool> >(Opt<bool>(t.size() < 2 && first == lhs.immediate));
	}
	return Opt<Opt<bool> >();
}

SetResult Vars::apply(const Operands &p) {
	return applyIn(p, Opt<uint32>());
}

SetResult Vars::applyIn(const Operands &p, Opt<uint32> trigger) {
	if (p.lhsKind == 1 && trigger) {
		uint32 t = *trigger;
		// H73: the same ops (=, ++, +=, ...) on a local; the rhs read like any operand
		Opt<int32> ob = (p.op == 1 || p.op == 2) ? Opt<int32>(0) : operandIn(p.rhs, p.rhsKind, trigger);
		int32 a = local(t, p.lhs);
		if (!ob)
			return SetResult::LhsNotVariable(1);
		int32 b = *ob;
		int32 n;
		switch (p.op) {
		case 0:
			n = b;
			break;
		case 1:
			n = (int32)((uint32)a + 1u);
			break;
		case 2:
			n = (int32)((uint32)a - 1u);
			break;
		case 3:
			n = (int32)((uint32)a + (uint32)b);
			break;
		case 4:
			n = (int32)((uint32)a - (uint32)b);
			break;
		case 5:
			n = (int32)((uint32)a * (uint32)b);
			break;
		case 6:
			if (b == 0)
				return SetResult::DivByZero(p.lhs);
			n = (int32)((uint32)a / (uint32)b);
			break;
		case 7:
			if (b == 0)
				return SetResult::DivByZero(p.lhs);
			n = (int32)((uint32)a % (uint32)b);
			break;
		default:
			return SetResult::UnknownOp(p.op);
		}
		int32 value = setLocal(t, p.lhs, n);
		return SetResult::Local(t, p.lhs, value);
	}
	if (p.lhsKind != 0)
		return SetResult::LhsNotVariable(p.lhsKind);
	Common::HashMap<uint32, Var>::const_iterator ci = vars.find(p.lhs);
	if (ci == vars.end()) {
		tainted[p.lhs] = true;
		return SetResult::UnknownVariable(p.lhs);
	}
	Var cur = ci->_value;
	Opt<int32> ob = (p.op == 1 || p.op == 2) ? Opt<int32>(0) : operandIn(p.rhs, p.rhsKind, trigger);
	// the old value is needed by every op except '='; a tainted lhs stays unknown
	Opt<int32> oa = p.op == 0 ? Opt<int32>(0) : get(p.lhs);
	if (!ob || !oa) {
		tainted[p.lhs] = true;
		return SetResult::RhsUnknown(p.lhs);
	}
	int32 b = *ob, a = *oa;
	if ((p.op == 6 || p.op == 7) && b == 0) {
		tainted[p.lhs] = true;
		return SetResult::DivByZero(p.lhs);
	}
	int32 n;
	switch (p.op) {
	case 0:
		n = b;
		break;
	case 1:
		n = (int32)((uint32)a + 1u);
		break;
	case 2:
		n = (int32)((uint32)a - 1u);
		break;
	case 3:
		n = (int32)((uint32)a + (uint32)b);
		break;
	case 4:
		n = (int32)((uint32)a - (uint32)b);
		break;
	case 5:
		n = (int32)((uint32)a * (uint32)b);
		break;
	// unsigned in the exe (H46 note); values seen are small and non-negative
	case 6:
		n = (int32)((uint32)a / (uint32)b);
		break;
	case 7:
		n = (int32)((uint32)a % (uint32)b);
		break;
	default:
		return SetResult::UnknownOp(p.op);
	}
	vars[p.lhs] = Var(n, cur.typ);
	texts.erase(p.lhs);
	tainted.erase(p.lhs);
	return SetResult::Ok(p.lhs, n);
}

} // End of namespace XFiles
