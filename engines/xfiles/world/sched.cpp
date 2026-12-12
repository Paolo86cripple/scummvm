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

// Port of Shiloh `world/sched.rs`: scheduler block matrix (C26, fo-008; static layout H47; addresses in RE_NOTES).
//
// The scheduler does not dispatch a command of type T to a target of kind K while the counter of cell (T, K) is not
// zero (a row-wide change hits every column of the row). The counters start at zero and, on every traced path, only
// a media player's state change moves them.
//
// Not modelled (no trace): the other counter writers RE_NOTES H47 lists (0 hits on the traced paths). Which media
// are video and whether a media has the extra hold are inputs here (`mediaInputsH51`).
// Not ported: the `#[cfg(test)]` module.

#include "xfiles/world/sched.h"
#include "xfiles/world/world.h"
#include "xfiles/exetables.h"

namespace XFiles {

namespace {

/** C26 / H51: the cells a video's player holds while it plays, in the order the traces record them (fo-007..fo-009
 * `blk_inc` / `blk_dec`, 48 / 48 ops): first the extra-hold cells (only for a media with the AssetRef's 0x40 flag;
 * never on the FO path), then the cells every video holds. */
const Tup2<uint32, uint32> EXTRA_HOLD_CELLS[2] = {
	Tup2<uint32, uint32>(Sched::Cmd::RUN, Sched::Kind::MEDIA_PLAYER),
	Tup2<uint32, uint32>(Sched::Cmd::C11, Sched::Kind::MEDIA_PLAYER)};
const Tup2<uint32, uint32> VIDEO_CELLS[4] = {
	Tup2<uint32, uint32>(Sched::Cmd::C10, Sched::Kind::MEDIA_PLAYER),
	Tup2<uint32, uint32>(Sched::Cmd::RUN, Sched::Kind::VIEW),
	Tup2<uint32, uint32>(Sched::Cmd::C11, Sched::Kind::VIEW),
	Tup2<uint32, uint32>(Sched::Cmd::C10, Sched::Kind::VIEW)};

/** Rust `std::str::from_utf8(..).is_ok()` */
bool isUtf8(const byte *p, uint n) {
	uint i = 0;
	while (i < n) {
		byte c = p[i];
		if (c < 0x80) {
			i++;
			continue;
		}
		uint need;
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
			return false;
		}
		if (i + need >= n)
			return false;
		for (uint k = 1; k <= need; k++) {
			byte d = p[i + k];
			if (d < (k == 1 ? lo : 0x80) || d > (k == 1 ? hi : 0xbf))
				return false;
		}
		i += need + 1;
	}
	return true;
}

} // End of anonymous namespace

void Blocks::reset() {
	m = Arr<Arr<int32, Sched::KINDS>, Sched::TYPES>();
}

void Blocks::apply(CellOp op) {
	int32 d = op.inc ? 1 : -1;
	Arr<int32, Sched::KINDS> &row = m[op.typ];
	if (op.kind == Sched::ROW) {
		for (uint i = 0; i < Sched::KINDS; i++)
			row[i] += d;
	} else {
		row[op.kind] += d;
	}
}

int32 Blocks::get(uint32 typ, uint32 kind) const {
	return m[typ][kind];
}

bool Blocks::blocked(uint32 typ, uint32 kind) const {
	uint t = typ, k = kind;
	return t < Sched::TYPES && k < Sched::KINDS && m[t][k] != 0;
}

bool Blocks::negative() const {
	for (uint t = 0; t < Sched::TYPES; t++)
		for (uint k = 0; k < Sched::KINDS; k++)
			if (m[t][k] < 0)
				return true;
	return false;
}

bool Blocks::mediaStateIs(uint32 state) const {
	return mediaState == state;
}

bool Blocks::isZero() const {
	for (uint t = 0; t < Sched::TYPES; t++)
		for (uint k = 0; k < Sched::KINDS; k++)
			if (m[t][k] != 0)
				return false;
	return true;
}

/** A media player's state change (C26): a video entering a non-zero state raises its cells, entering state 0 lowers
 * them; the same state again or a non-video media changes nothing. `video` / `extraHold` = the media's inputs
 * (`mediaInputsH51`). Returns the counter changes in the traced order and applies them. */
Common::Array<CellOp> Blocks::media(uint32 state, bool video, bool extraHold) {
	Common::Array<CellOp> ops;
	if (mediaState == state || !video)
		return ops;
	bool inc = state != 0;
	if (extraHold)
		for (uint i = 0; i < 2; i++)
			ops.push_back(CellOp(EXTRA_HOLD_CELLS[i].first, EXTRA_HOLD_CELLS[i].second, inc));
	for (uint i = 0; i < 4; i++)
		ops.push_back(CellOp(VIDEO_CELLS[i].first, VIDEO_CELLS[i].second, inc));
	for (uint i = 0; i < ops.size(); i++)
		apply(ops[i]);
	mediaState = inc ? state : 0;
	return ops;
}

/** HYPOTHESIS H51 (static + post-hoc on fo-008, 5/5; confirmed by fo-009, C27): the media-block inputs of
 * `Blocks::media` from the AssetRef record: `video` = the file kind of the names in the `asset` blob (by extension,
 * the exe's table `Hdb::exe->extKinds`) is a video kind (0x16 NMV / 0x17 MOV-XMV-MOOV); None if the names disagree or
 * none is found; `extraHold` = the AssetRef's `f40` & 0x40. */
Opt<Tup2<bool, bool> > mediaInputsH51(const Hdb &h, uint32 assetRef) {
	Opt<Record> r = h.read(Cls::ASSET_REF, assetRef);
	if (!r)
		return Opt<Tup2<bool, bool> >();
	Opt<BlobRef> br = r->blob("asset");
	if (!br)
		return Opt<Tup2<bool, bool> >();
	const byte *blob = h.blobBytes(*br);
	if (!blob)
		return Opt<Tup2<bool, bool> >();
	const uint n = br->len;
	// blob.split(|c| c < 0x20 || c == 0x7f).filter_map(kind of the token's extension)
	Common::Array<uint32> kinds;
	uint start = 0;
	for (uint i = 0; i <= n; i++) {
		if (i < n && !(blob[i] < 0x20 || blob[i] == 0x7f))
			continue;
		const byte *tok = blob + start;
		uint len = i - start;
		start = i + 1;
		if (!isUtf8(tok, len))
			continue;
		int dot = -1;
		for (uint j = len; j > 0; j--)
			if (tok[j - 1] == '.') {
				dot = (int)j - 1;
				break;
			}
		if (dot < 0)
			continue;
		Common::String ext;
		for (uint j = (uint)dot + 1; j < len; j++) {
			byte c = tok[j];
			if (c >= 'a' && c <= 'z')
				c = (byte)(c - 'a' + 'A');
			ext += (char)c;
		}
		const Common::Array<ExtKind> &tab = h.exe->extKinds;
		for (uint j = 0; j < tab.size(); j++)
			if (tab[j].ext == ext) {
				kinds.push_back(tab[j].kind);
				break;
			}
	}
	if (kinds.empty())
		return Opt<Tup2<bool, bool> >();
	uint32 k = kinds[0];
	auto vk = [](uint32 x) { return x == 0x16 || x == 0x17; };
	bool mixedVideo = false;
	for (uint i = 1; i < kinds.size(); i++) {
		uint32 x = kinds[i];
		if (x != k) {
			// H1560 (C270, fo-220 57.825: the nav movie 0x7109 = '005-36s.mov' + '8nav7.nmv' raises the cells (0,4)
			// (11,4) (10,4) at its player's state 1): a MOV / NMV pair is a video kind either way
			if (vk(k) && vk(x)) {
				mixedVideo = true;
				continue;
			}
			return Opt<Tup2<bool, bool> >();
		}
	}
	return Opt<Tup2<bool, bool> >(tup(mixedVideo || vk(k), (r->u32("f40") & 0x40) != 0));
}

} // End of namespace XFiles
