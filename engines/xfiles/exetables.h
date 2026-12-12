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

#ifndef XFILES_EXETABLES_H
#define XFILES_EXETABLES_H

#include "xfiles/io.h"
#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `exetables.rs`: content tables read at runtime from the user's own `XFiles.exe`.
 *
 * The port keeps only each table's virtual address and row layout; the values (HDB object ids the developers listed
 * in the exe's read-only data) come from the exe beside the opened `XFiles.hdb`. Three builds are mapped, identified
 * by size, PE timestamp and a 64-bit FNV-1a of the whole file: the RU 1.00 exe (FileVersion 1.00.12, the traced one),
 * the English DVD Edition's (FileVersion 2.05.00, H2300: the same tables, row for row, at other addresses — located
 * statically, not traced) and the German retail CD set's (FileVersion 1.00.19, H2320: likewise). Any other exe or no
 * exe at all gives empty tables: the features that read them (ING records, media search, cheat codes, phone numbers
 * and refusals, suicide notes, e-mail replies, volume bars, the media kinds of file extensions, the shootout's pick
 * Views, the gun-hit layouts, the computer's lists, cursors, save slots, note days) do nothing, and one warning says so.
 */

/** A row of N dwords (Rust `[u32; N]`; also used for the tuples `(u32, u32)` / `(u32, u32, u32)`: `.0` = `[0]`). */
template<uint N>
struct U32Row {
	uint32 v[N];
	U32Row() {
		for (uint i = 0; i < N; i++)
			v[i] = 0;
	}
	uint32 &operator[](uint i) { return v[i]; }
	const uint32 &operator[](uint i) const { return v[i]; }
	bool operator==(const U32Row &o) const {
		for (uint i = 0; i < N; i++)
			if (v[i] != o.v[i])
				return false;
		return true;
	}
	bool operator!=(const U32Row &o) const { return !(*this == o); }
};

typedef U32Row<2> U32Pair;
typedef U32Row<3> U32Triple;

inline U32Pair u32Pair(uint32 a, uint32 b) {
	U32Pair p;
	p[0] = a;
	p[1] = b;
	return p;
}

/** A mapped PE32 image: image base + (rva, virtual size, raw size, raw offset) per section. */
class Image {
public:
	Image() : _d(nullptr), _len(0), base(0), timestamp(0) {}
	static bool create(const byte *d, uint32 len, Image &out);
	/** The dword at virtual address `va` (only bytes present in the file; .bss reads as None). */
	Opt<uint32> u32At(uint32 va) const;
	/** The NUL-terminated byte string at virtual address `va` (at most 256 bytes, all present in the file). */
	Opt<Bytes> cstrAt(uint32 va) const;
	/** `n` rows of `W` dwords from `va`, rows `stride` bytes apart. */
	template<uint W>
	bool rows(uint32 va, uint n, uint32 stride, Common::Array<U32Row<W> > &out) const {
		out.clear();
		for (uint32 r = 0; r < (uint32)n; r++) {
			U32Row<W> row;
			for (uint k = 0; k < W; k++) {
				Opt<uint32> x = u32At(va + r * stride + 4 * k);
				if (!x)
					return false;
				row[k] = *x;
			}
			out.push_back(row);
		}
		return true;
	}

private:
	struct Sec {
		uint32 sva, vs, rs, ro;
	};
	const byte *_d;
	uint32 _len;

public:
	uint32 base;
	uint32 timestamp;

private:
	Common::Array<Sec> _secs;
};

/** The build an exe is. */
enum Build {
	/** RU 1.00 (the addresses in `va` / `pc_va`) */
	kBuildRu100,
	/** the English DVD Edition, 2.05.00 (the RU addresses moved by EN_DVD_VA) */
	kBuildEnDvd,
	/** the German retail CD set, 1.00.19 (the RU addresses moved by DE_10019_VA) */
	kBuildDe10019
};

/** The address of the RU 1.00 table at `ru` in build `b` */
Opt<uint32> buildVa(Build b, uint32 ru);

/**
 * H2380: the build of an exe by its PE header alone (`MZ`, the PE offset, the PE timestamp of the file's first bytes)
 * — a label for a language's data set, not a check: identify() decides what the tables are read from.
 */
Opt<Build> identifyHead(const byte *head, uint32 len);

/** The build of an exe image; false (err set) for an unknown build. */
bool identify(const byte *d, uint32 len, Build &out, Common::String *err = nullptr);

/** (phone-number text, target) — target = a record position, or -1 the warehouse, -2 Seattle PD (H575) */
struct IngPhone {
	uint32 text;
	int32 target;
	IngPhone() : text(0), target(0) {}
	bool operator==(const IngPhone &o) const { return text == o.text && target == o.target; }
	bool operator!=(const IngPhone &o) const { return !(*this == o); }
};

/** (upper-case extension, media kind) (H51) */
struct ExtKind {
	Common::String ext;
	uint32 kind;
	ExtKind() : kind(0) {}
	bool operator==(const ExtKind &o) const { return ext == o.ext && kind == o.kind; }
	bool operator!=(const ExtKind &o) const { return !(*this == o); }
};

/** The FBI computer's lists (empty without a known exe) */
struct PcTables {
	Common::Array<IngPhone> ingPhones;
	/** (rental plate, rental file, NSA plate, restricted text); empty when missing */
	Common::Array<uint32> ingPlates;
	Common::Array<uint32> ingLabels;
	Common::Array<uint32> ingValues;
	Common::Array<uint32> sbaseDots;
	Common::Array<uint32> photoSlots;
	Common::Array<U32Row<4> > noteLetters;
	Common::Array<uint32> recipients;
	/** the enclosure file names, ".DAT" already appended */
	Common::StringArray enclosures;
	/** the media Forward's subject: a literal (RU 1.00) or an AssetRef's text (EN, H2301) */
	Common::String articleSubject;
	Opt<uint32> articleSubjectAsset;
	/** the note-pad letter's fallback subject: a literal (RU 1.00) or an AssetRef's text (EN, H2301) */
	Common::String fieldNotes;
	Opt<uint32> fieldNotesAsset;
	Common::Array<uint32> addrToBox;
	Common::Array<uint32> addrCcBox;
	Common::Array<uint32> addrPdaOne;
	Common::Array<uint32> addrPdaRows;
	Common::Array<uint32> addrToRows;
	Common::Array<uint32> addrToMarks;
	Common::Array<uint32> addrCcRows;
	Common::Array<uint32> addrCcMarks;
	/** [From items, Subject items, read markers] x 8 */
	Common::Array<U32Row<8> > mailRowsPc;
	Common::Array<U32Row<8> > mailRowsPda;
};

/** The typed tables. Empty (default-constructed) when no known exe was found (the features that use them then do nothing). */
struct ExeTables {
	Opt<Build> build;
	Common::Array<U32Row<5> > ingRecords;
	Common::Array<uint32> mediaKeys;
	Common::Array<U32Pair> cheats;
	Common::Array<U32Triple> phones;
	Common::Array<uint32> suicideNotes;
	Common::Array<U32Pair> ingReplies;
	Common::Array<U32Pair> mediaReplies;
	Common::Array<U32Pair> noteReplies;
	Common::Array<uint32> melShotLayouts;
	Common::Array<uint32> suicideNoteLayouts;
	Common::Array<U32Row<3> > smolPickViews;
	/** the FBI computer's item lists and directories (world/computer) */
	PcTables pc;
	Common::Array<uint32> cursors;
	Common::Array<uint32> saveSlotItems;
	Common::Array<uint32> loadSlotItems;
	Common::Array<uint32> noteDays;
	Common::Array<uint32> noteKeys;
	Common::Array<uint32> noteDay3Extra;
	Common::Array<U32Row<10> > volumeBars;
	Common::Array<uint32> ingValueItems;
	Common::Array<uint32> ingLabelItems;
	Common::Array<U32Pair> phoneRefusals;
	Opt<U32Pair> phoneLongDistance;
	/** (upper-case extension, media kind) */
	Common::Array<ExtKind> extKinds;

	/** The tables of an exe image; false (err set) = not a known build (or a table outside the file). */
	static bool parse(const byte *d, uint32 len, ExeTables &out, Common::String *err = nullptr);

	/**
	 * The tables of `XFiles.exe` in `dir` (any letter case); empty, with one warning, when it is missing or not a known
	 * build.
	 */
	static ExeTables beside(const Common::Path &dir);
};

} // End of namespace XFiles

#endif
