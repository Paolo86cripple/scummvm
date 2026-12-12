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

// Port of Shiloh `world/action.rs`: VCAction decoding: type byte, optional condition prefix, operand pairs, type-6
// procedure calls. Sources (RE_NOTES): C17 (type byte, dispatch = type & 0x7f), C21 (bit 0x80 = 12-byte condition
// prefix; the action runs iff the condition is true), H46/C22 (operand pair layout, condition and variable ops),
// C25 (type-6 blob = named procedure call).
// Not ported: the `#[cfg(test)]` module.

#include "xfiles/world/action.h"

namespace XFiles {

namespace {

/** Rust `String::from_utf8_lossy`: valid UTF-8 kept, each maximal invalid subpart replaced by U+FFFD. */
Common::String fromUtf8Lossy(const byte *p, uint n) {
	Common::String out;
	uint i = 0;
	while (i < n) {
		byte c = p[i];
		if (c < 0x80) {
			out += (char)c;
			i++;
			continue;
		}
		uint need = 0;
		byte lo = 0x80, hi = 0xbf;
		if (c >= 0xc2 && c <= 0xdf) {
			need = 1;
		} else if (c >= 0xe0 && c <= 0xef) {
			need = 2;
			if (c == 0xe0)
				lo = 0xa0;
			else if (c == 0xed)
				hi = 0x9f;
		} else if (c >= 0xf0 && c <= 0xf4) {
			need = 3;
			if (c == 0xf0)
				lo = 0x90;
			else if (c == 0xf4)
				hi = 0x8f;
		} else {
			out += "\xef\xbf\xbd";
			i++;
			continue;
		}
		uint j = i + 1;
		bool ok = true;
		for (uint k = 0; k < need; k++) {
			if (j >= n) {
				ok = false;
				break;
			}
			byte d = p[j];
			byte l = k == 0 ? lo : 0x80, h = k == 0 ? hi : 0xbf;
			if (d < l || d > h) {
				ok = false;
				break;
			}
			j++;
		}
		if (ok) {
			for (uint k = i; k < j; k++)
				out += (char)p[k];
		} else {
			out += "\xef\xbf\xbd";
		}
		i = j;
	}
	return out;
}

} // End of anonymous namespace

Opt<Action> Action::load(const Hdb &h, uint32 id) {
	Opt<Record> r = h.read(0x41, id);
	if (!r)
		return Opt<Action>();
	Opt<BlobRef> b = r->blob("data");
	if (!b)
		return Opt<Action>();
	Opt<Bytes> data = h.blobCopy(*b);
	if (!data)
		return Opt<Action>();
	Action a;
	a.id = id;
	a.typ = (byte)r->u32("type");
	a.data = *data;
	return Opt<Action>(a);
}

Opt<Operands> Action::condition() const {
	if (typ & 0x80)
		return Operands::parse(Slice<byte>(data));
	return Opt<Operands>();
}

Slice<byte> Action::body() const {
	Slice<byte> d(data);
	if (typ & 0x80) {
		Opt<Slice<byte> > r = d.getRange(12, d.size() < 12 ? 0 : d.size());
		return r ? *r : Slice<byte>();
	}
	return d;
}

Opt<uint32> be32(Slice<byte> b, uint o) {
	if ((uint64)o + 4 > b.size())
		return Opt<uint32>();
	return Opt<uint32>(((uint32)b[o] << 24) | ((uint32)b[o + 1] << 16) | ((uint32)b[o + 2] << 8) | (uint32)b[o + 3]);
}

Opt<Operands> Operands::parse(Slice<byte> b) {
	if (b.size() < 11)
		return Opt<Operands>();
	Opt<uint32> lhs = be32(b, 0);
	if (!lhs)
		return Opt<Operands>();
	Opt<uint32> rhs = be32(b, 4);
	if (!rhs)
		return Opt<Operands>();
	Operands o;
	o.lhs = *lhs;
	o.rhs = *rhs;
	o.lhsKind = b[8];
	o.rhsKind = b[9];
	o.op = b[10];
	return Opt<Operands>(o);
}

Opt<ProcCall> ProcCall::parse(Slice<byte> body) {
	if (body.size() < 14)
		return Opt<ProcCall>();
	uint end = 14;
	for (uint i = 0; i < 14; i++)
		if (body[i] == 0) {
			end = i;
			break;
		}
	ProcCall p;
	p.name = fromUtf8Lossy(body.ptr, end);
	const byte *c14 = body.get(14);
	if (!c14)
		return Opt<ProcCall>();
	const byte *c15 = body.get(15);
	if (!c15)
		return Opt<ProcCall>();
	uint n = (uint)(uint16)(((uint16)*c14 << 8) | *c15);
	for (uint i = 0; i < n; i++) {
		Opt<uint32> a = be32(body, 16 + 4 * i);
		if (!a)
			return Opt<ProcCall>();
		p.args.push_back(*a);
	}
	Opt<Slice<byte> > k = body.getRange(16 + 4 * n, 16 + 5 * n);
	if (k)
		p.kinds = k->toVec();
	return Opt<ProcCall>(p);
}

} // End of namespace XFiles
