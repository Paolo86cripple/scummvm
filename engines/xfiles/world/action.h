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

#ifndef XFILES_WORLD_ACTION_H
#define XFILES_WORLD_ACTION_H

#include "xfiles/hdb.h"
#include "xfiles/world/types.h"

namespace XFiles {

/**
 * Port of Shiloh `world/action.rs`: VCAction decoding: type byte, optional condition prefix, operand pairs, type-6
 * procedure calls. Sources (RE_NOTES): C17 (type byte, dispatch = type & 0x7f), C21 (bit 0x80 = 12-byte condition
 * prefix; the action runs iff the condition is true), H46/C22 (operand pair layout), C25 (type-6 blob = procedure call).
 */

/** Rust `be32(b, o)`: big-endian u32 at `o`, None if out of range. */
Opt<uint32> be32(Slice<byte> b, uint o);

/**
 * Operand pair (H46; the original's operand reader, FUN_0043e090): `[u32 lhs][u32 rhs][u8 lhsKind][u8 rhsKind][u8 op][u8]`.
 * Kinds: 0 VCVariable objId, 2/3/5 immediate, 1 system value, 4 event-context object.
 */
struct Operands {
	uint32 lhs, rhs;
	byte lhsKind, rhsKind, op;
	Operands() : lhs(0), rhs(0), lhsKind(0), rhsKind(0), op(0) {}
	bool operator==(const Operands &o) const {
		return lhs == o.lhs && rhs == o.rhs && lhsKind == o.lhsKind && rhsKind == o.rhsKind && op == o.op;
	}
	bool operator!=(const Operands &o) const { return !(*this == o); }
	/** Needs 11 bytes: type-0 bodies end after `op` (e.g. 0x11fdc `000027120000025e010000`). */
	static Opt<Operands> parse(Slice<byte> b);
};

/** One VCAction record (class 0x41): `data` blob + `type` byte. */
struct Action {
	uint32 id;
	/** raw type byte (bit 0x80 = condition prefix) */
	byte typ;
	Bytes data;
	Action() : id(0), typ(0) {}
	static Opt<Action> load(const Hdb &h, uint32 id);
	/** dispatch value of the interpreter switch (C17) */
	byte kind() const { return typ & 0x7f; }
	/** 12-byte condition prefix (C21), if bit 0x80 is set */
	Opt<Operands> condition() const;
	/** blob after the optional condition prefix (a view into `data`) */
	Slice<byte> body() const;
};

/**
 * Type-6 action body (C25): a named procedure call. Layout (fo-005/fo-006 blobs): name in a 14-byte NUL-terminated
 * field, u16 BE argument count, count x u32 BE arguments, count x u8 argument kinds.
 */
struct ProcCall {
	Common::String name;
	Common::Array<uint32> args;
	Common::Array<byte> kinds;
	bool operator==(const ProcCall &o) const { return name == o.name && args == o.args && kinds == o.kinds; }
	static Opt<ProcCall> parse(Slice<byte> body);
};

} // End of namespace XFiles

#endif
