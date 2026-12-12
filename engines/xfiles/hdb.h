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

#ifndef XFILES_HDB_H
#define XFILES_HDB_H

#include "common/ptr.h"
#include "xfiles/io.h"
#include "xfiles/util.h"

namespace XFiles {

struct ExeTables;

/**
 * Port of Shiloh `hdb.rs`: structural reader for XFiles.hdb / XFiles.gam (NeoAccess 5.x database, big-endian).
 *
 * File header: +0x08 root mark (CNeoInode of the class tree), +0x0c number of classes, +0x14 database version.
 * Every record starts with the CNeoPersist header (FUN_00413910): u16 flags (each byte bit-reversed; bit0 = fLeaf)
 * + u32 vers. Tree nodes (FUN_004138e0) add u16 count, payload at +8.
 */

/** Field kinds of the per-class schemas. */
enum Kind {
	kU32, kU16, kI16, kU8, kBool, kBlob, kRect, kPoint, kRegion, kList, kU32x2, kU32x3
};

/** PersistentList part (FUN_00413a50, 26 bytes): CNeoIDList tree at `mark`. */
struct ListPart {
	uint32 count, mark, cls;
	byte tag[4];
	uint32 npto;
	byte nprn, npdu;
	uint32 id;
	ListPart() : count(0), mark(0), cls(0), npto(0), nprn(0), npdu(0), id(0) { tag[0] = tag[1] = tag[2] = tag[3] = 0; }
	bool operator==(const ListPart &o) const {
		return count == o.count && mark == o.mark && cls == o.cls && !memcmp(tag, o.tag, 4) && npto == o.npto &&
		       nprn == o.nprn && npdu == o.npdu && id == o.id;
	}
};

/** Blob reference (FUN_00413990): mark + length. */
struct BlobRef {
	uint32 mark, len;
	BlobRef() : mark(0), len(0) {}
	BlobRef(uint32 m, uint32 l) : mark(m), len(l) {}
	bool operator==(const BlobRef &o) const { return mark == o.mark && len == o.len; }
};

/** Rust `enum Value` as a tagged struct. */
struct Value {
	enum Tag { kInt, kI16v, kBlobv, kRectv, kPointv, kRegionv, kListv, kArr } tag;
	uint32 i;          // Int (u32/u16/u8/bool widened); Region kind
	int16 s;           // I16
	BlobRef blob;      // Blob
	int16 rect[4];     // Rect / Region rect; Point uses rect[0..1]
	ListPart list;     // List
	Common::Array<uint32> arr; // Arr
	Value() : tag(kInt), i(0), s(0) { rect[0] = rect[1] = rect[2] = rect[3] = 0; }
	bool operator==(const Value &o) const;
};

struct Field {
	const char *name;
	Kind kind;
	Value value;
};

struct Record {
	uint32 cls, id, mark, end;
	uint16 flags;
	uint32 vers;
	Common::Array<Field> fields;
	Record() : cls(0), id(0), mark(0), end(0), flags(0), vers(0) {}

	const Value *field(const char *name) const;
	/** Integer field (u32/u16/u8/bool); 0 if absent or not an integer. */
	uint32 u32(const char *name) const;
	Opt<BlobRef> blob(const char *name) const;
	const ListPart *list() const;
};

struct Class {
	uint32 id, count, mark1, mark2;
	/** root of the first (objId) index, 0 if none */
	uint32 indexRoot;
	/** (objId, mark), sorted by objId; duplicate ids keep the last index entry */
	Common::Array<Common::Pair<uint32, uint32> > objects;
	Class() : id(0), count(0), mark1(0), mark2(0), indexRoot(0) {}
};

/** One field of a class schema: name, kind, and the app version the field needs (`app > min`, min < 0 = none). */
struct FieldSpec {
	const char *name;
	Kind kind;
	int min;
};

/** classId -> fields (nullptr if unknown); n = field count. */
const FieldSpec *schema(uint32 cls, uint &n);

struct FieldOffset {
	const char *name;
	Kind kind;
	uint32 off;
};

class Hdb {
public:
	Bytes d;
	uint32 root, nclasses, version;
	/** HYPOTHESIS (RE_NOTES §8): app schema version = header u32 @0. */
	uint32 appVersion;
	/** classes in class-tree order */
	Common::Array<Class> classes;
	/** HYPOTHESIS H260: string resources of XfilesT.dll beside an opened `.hdb` (kind-0 AssetRefs, pe.h) */
	Common::HashMap<uint32, Common::String> resStrings;
	/** The content tables of the `XFiles.exe` beside an opened `.hdb` (exetables.h; empty without one). Never null. */
	Common::SharedPtr<ExeTables> exe;

	Hdb();
	/** Open a file: for `.hdb`, also reads the string DLL and exe tables beside it. */
	static Common::SharedPtr<Hdb> open(const Common::Path &p, Common::String *err = nullptr);
	static Common::SharedPtr<Hdb> fromBytes(const Bytes &d);
	void parse();

	uint32 be32(uint32 o) const;
	uint16 be16(uint32 o) const;
	byte byte_(uint32 o) const;
	/** CNeoPersist flags: each byte stored bit-reversed; bit0 = fLeaf. */
	uint16 flags(uint32 o) const;
	/** Leaf node offsets of the NeoAccess tree at `mark`, in order. */
	Common::Array<uint32> leaves(uint32 mark) const;

	const Class *cls(uint32 c) const;
	/** record mark of (cls, id) */
	Opt<uint32> find(uint32 cls, uint32 id) const;
	bool has(uint32 cls, uint32 id) const { return find(cls, id).isSome(); }
	/** Parse one record per the class schema. */
	Opt<Record> read(uint32 cls, uint32 id) const;
	/** File offset and kind of every field of record (cls, id), schema order (used by the save writer). */
	Opt<Common::Array<FieldOffset> > fieldOffsets(uint32 cls, uint32 id) const;
	/** Contents of a list part: the CNeoIDList tree at `list.mark`. */
	Common::Array<uint32> idlist(const ListPart &list) const;
	/** Elements of the list object (cls, id) (classes whose schema starts with a list part). */
	Common::Array<uint32> listOf(uint32 cls, uint32 id) const;
	/** Raw bytes [mark, mark+len), nullptr if out of range. */
	const byte *bytes(uint32 mark, uint32 len) const;
	const byte *blobBytes(const BlobRef &b) const { return bytes(b.mark, b.len); }
	/** Copy of blob bytes (empty Opt if out of range). */
	Opt<Bytes> blobCopy(const BlobRef &b) const;

private:
	void walk(uint32 mark, uint32 depth, Common::Array<uint32> &out) const;
	void rect(uint32 p, int16 *out) const;
	uint32 readValue(uint32 p, Kind kind, Value &v) const;
};

} // End of namespace XFiles

#endif
