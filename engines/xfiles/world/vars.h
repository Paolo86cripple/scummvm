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

#ifndef XFILES_WORLD_VARS_H
#define XFILES_WORLD_VARS_H

#include "xfiles/world/action.h"

namespace XFiles {

/**
 * Port of Shiloh `world/vars.rs`: variable store and operand evaluation (H46 decoding; confirmed by C22).
 * Initial values: VCVariable records (class 0x53) of XFiles.gam: value = f38, type = f41 & 0x7f (0 char, 1/2 int,
 * 3 string). Operand kind 4 = a key into the event-context map of the message's runtime trigger (HYPOTHESIS H90);
 * kind 1 = a trigger-local variable (HYPOTHESIS H73, `*In` methods).
 * File-local in vars.cpp: `LocalKind` (+ its `store`), `LOCAL_GROUPS`, `localSlot`, `singleChar`, `read`.
 */

struct Var {
	int32 value;
	byte typ;
	Var() : value(0), typ(0) {}
	Var(int32 v, byte t) : value(v), typ(t) {}
	bool operator==(const Var &o) const { return value == o.value && typ == o.typ; }
};

/** Result of a type-0 (variable) action (Rust enum with data). */
struct SetResult {
	enum Tag {
		kSetOk,             ///< Ok { var, value }
		kSetLhsNotVariable, ///< lhs is not a VCVariable (kind 1 without a trigger context, kind 4, immediates) { kind }
		kSetLocal,          ///< H73: write of a trigger-local variable (operand kind 1) { trigger, id, value }
		kSetUnknownVariable, ///< UnknownVariable(var)
		kSetRhsUnknown,     ///< rhs not evaluable; the variable becomes unknown (tainted): RhsUnknown(var)
		kSetDivByZero,      ///< DivByZero(var)
		kSetUnknownOp       ///< UnknownOp(op)
	} tag;
	uint32 var;   ///< Ok, UnknownVariable, RhsUnknown, DivByZero
	int32 value;  ///< Ok, Local
	byte kind;    ///< LhsNotVariable
	uint32 trigger, id; ///< Local
	byte op;      ///< UnknownOp
	SetResult() : tag(kSetOk), var(0), value(0), kind(0), trigger(0), id(0), op(0) {}
	bool operator==(const SetResult &o) const {
		return tag == o.tag && var == o.var && value == o.value && kind == o.kind && trigger == o.trigger && id == o.id &&
		       op == o.op;
	}
	bool operator!=(const SetResult &o) const { return !(*this == o); }
	static SetResult Ok(uint32 var_, int32 value_) { SetResult r; r.tag = kSetOk; r.var = var_; r.value = value_; return r; }
	static SetResult LhsNotVariable(byte kind_) { SetResult r; r.tag = kSetLhsNotVariable; r.kind = kind_; return r; }
	static SetResult Local(uint32 trigger_, uint32 id_, int32 value_) {
		SetResult r; r.tag = kSetLocal; r.trigger = trigger_; r.id = id_; r.value = value_; return r;
	}
	static SetResult UnknownVariable(uint32 var_) { SetResult r; r.tag = kSetUnknownVariable; r.var = var_; return r; }
	static SetResult RhsUnknown(uint32 var_) { SetResult r; r.tag = kSetRhsUnknown; r.var = var_; return r; }
	static SetResult DivByZero(uint32 var_) { SetResult r; r.tag = kSetDivByZero; r.var = var_; return r; }
	static SetResult UnknownOp(byte op_) { SetResult r; r.tag = kSetUnknownOp; r.op = op_; return r; }
};

/** One side of an `==` / `!=` as the string comparison sees it (H650). */
struct Side {
	enum Tag {
		kSideText,      ///< a string variable with a known text: Text(bytes)
		kSideValue,     ///< a variable that is not a string (None = unknown): Value(Option<i32>)
		kSideImmediate, ///< an immediate (operand kinds 2, 3, 5): Immediate(i32)
		kSideOther      ///< a trigger-local or event-context operand: outside the string rule
	} tag;
	Bytes text;
	Opt<int32> value;
	int32 immediate;
	Side() : tag(kSideOther), immediate(0) {}
	static Side Text(const Bytes &t) { Side s; s.tag = kSideText; s.text = t; return s; }
	static Side Value(Opt<int32> v) { Side s; s.tag = kSideValue; s.value = v; return s; }
	static Side Immediate(int32 v) { Side s; s.tag = kSideImmediate; s.immediate = v; return s; }
	static Side Other() { return Side(); }
};

/** H73: number of trigger-local slots (Integer A..H, Boolean A..L, Character A..D, flattened). */
const uint LOCAL_SLOTS = 24;

class Vars {
public:
	// --- private in Rust ---
	Common::HashMap<uint32, Var> vars;
	/** variables whose value is unknown after an unevaluable write (Rust HashSet) */
	Common::HashMap<uint32, bool> tainted;
	/** H73: trigger-local variables of each runtime trigger (the slots of `LOCAL_GROUPS`, flattened) */
	Common::HashMap<uint32, Arr<int32, LOCAL_SLOTS> > locals;
	/** H90: event-context map (key -> value) copied into each runtime trigger when its event fires; absent = unknown */
	Common::HashMap<uint32, Common::Array<Tup2<uint32, int32> > > eventCtx;
	// --- public in Rust ---
	/** H90 switch: evaluate operand kind 4 */
	bool h90EventCtx;
	// --- private in Rust ---
	/** H650: VCString texts of the gam (class 0x50 objId -> text without the trailing NUL) */
	Common::HashMap<uint32, Bytes> strings;
	/** H650: texts the session gave a string variable (SetLanguage); the raw value keeps the old VCString objId (H475) */
	Common::HashMap<uint32, Bytes> texts;
	// --- public in Rust ---
	/** H650 switch: `==` / `!=` with a string variable operand compare texts (FUN_005cf870) */
	bool h650StringCompare;

	/** Rust `Vars::default()` */
	Vars() : h90EventCtx(false), h650StringCompare(false) {}


	// ---- world/vars.rs -> world/vars.cpp ----
	static Vars fromGam(const Hdb &gam);
	/** H650: the text of a string variable (type 3): the session's text, else its VCString's (missing → ""); `None` for other variables and unknown ... */
	Opt<Common::Array<byte> > text(uint32 id) const;
	/** H650: the string variables whose text the session changed (variable, text without NUL), objId order */
	Common::Array<Tup2<uint32, Common::Array<byte> > > changedTexts() const;
	/** H650 / H92: SetLanguage's write (FUN_0048b680; only when the text differs): the string variable `id` gets `text`. Returns false when `id` is not a ... */
	bool setText(uint32 id, Slice<byte> text);
	Opt<int32> get(uint32 id) const;
	Opt<int32> operand(uint32 v, byte kind) const;
	/** Every VCVariable as stored (raw value, type & 0x7f), objId order; `None` = unknown (tainted) — the save writer keeps the base file's value for those ... */
	Common::Array<Tup3<uint32, Opt<int32>, byte> > stored() const;
	/** the stored type (& 0x7f) of a VCVariable */
	Opt<byte> typ(uint32 id) const;
	/** a VCVariable record with this id exists (its value may be unknown) */
	bool has(uint32 id) const;
	/** Native write of a VCVariable (FUN_005ce4a0): value and type replaced, the type's 0x80 bit kept. `None` value = unknown (tainted). Returns false for ... */
	bool setNative(uint32 id, Opt<int32> value, byte typ);
	/** HYPOTHESIS H73: an event that fires `trigger` zeroes its locals before its ActionList is posted (DoActionList does not). */
	void resetLocals(uint32 trigger);
	/** HYPOTHESIS H90: the event dispatch (FUN_004d2710) copies the event's context map into every trigger it fires before posting the ActionList; `None` = ... */
	void setEventCtx(uint32 trigger, const Opt<Common::Array<Tup2<uint32, int32> > > &map);
	/** H90 operand kind 4 (the original's operand getter, FUN_005d54f0): no context (trigger 0) → 0; else the trigger's context map looked up with key = the ... */
	Opt<int32> eventValue(uint32 trigger, uint32 key) const;
	/** H73: a trigger-local value (no context, trigger 0 → 0; never written → 0) */
	int32 local(uint32 trigger, uint32 id) const;
	/** H73: write a trigger-local value as its slot keeps it (no context → no write); returns the stored value */
	int32 setLocal(uint32 trigger, uint32 id, int32 v);
	/** operand value; `trigger` = the runtime trigger of the message (H73), None = no context known */
	Opt<int32> operandIn(uint32 v, byte kind, Opt<uint32> trigger) const;
	/** Condition (C21/C22): ops 0 ==, 1 !=, 2 >, 3 <, 4 >=, 5 <=, 6 and, 7 or. `None` = not evaluable. */
	Opt<bool> condition(const Operands &c) const;
	Opt<bool> conditionIn(const Operands &c, Opt<uint32> trigger) const;
	/** How an operand takes part in a string comparison (H650). */
	Side side(uint32 v, byte kind) const;
	/** HYPOTHESIS H650: `==` when an operand is a string variable. `None` = no string variable takes part (the integer rule applies); `Some(None)` = not ... */
	Opt<Opt<bool> > stringEqual(const Operands &c) const;
	/** Type-0 action (H46, C22): ops 0 =, 1 ++, 2 --, 3 +=, 4 -=, 5 *=, 6 /=, 7 %=. */
	SetResult apply(const Operands &p);
	SetResult applyIn(const Operands &p, Opt<uint32> trigger);
};

} // End of namespace XFiles

#endif
