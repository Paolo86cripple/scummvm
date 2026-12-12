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

#ifndef XFILES_NEODB_H
#define XFILES_NEODB_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `neodb.rs`: editing a NeoAccess 5.x database (XFiles.gam / a `.x` save): class directory, objId index
 * trees, the class list, the free list and 8-aligned appends — what the save builder (saveBuild(), save.h) needs to
 * make a save without a save of the original as template.
 *
 * Derived in part from Zeffuro/x-files-pc-enhancement-patch, `src/saves/database.h` (MIT License, Copyright (c) 2026
 * Zeffuro; licence text in SHILOH-THIRD-PARTY.txt): the container checks (Db::validate: header 5 / 0x501, 43-byte
 * class-directory entries, index leaves of at most 32 `[mark][objId]` entries flagged 0x80, interior nodes of 4-byte
 * child marks, record sizes of the save classes), the 8-aligned append (Db::alloc) and the index rebuild
 * (Db::rebuildIndex, 264-byte leaves / 136-byte interior nodes). Rewritten in Rust by Shiloh, generalised to trees of
 * any depth; not a transliteration. Everything else here (the class list of class 1, adding a class, the free list,
 * in-place re-keying) is Shiloh's, decoded from a byte comparison of XFiles.gam with the original's Temp.gam / saves
 * (RE_NOTES H470–H476) — all **hypotheses**, static, not traced.
 *
 * Offsets of a class-directory entry (`p` = where Hdb starts an entry): p+8 u16 (class 1: number of classes − 1),
 * p+10 u8 number of indexes (1), p+11 class id, p+15 record count, p+19 / p+23 two marks (class 1: p+19 = root of the
 * class list), then per index 16 bytes: u32 7, u32 root, u32 class id, 4-byte tag. Zeffuro counts the same entry from
 * p+7 (`entry+0 == 1`, `+4` id, `+8` count, `+24` root, `+28` id).
 */

/**
 * Index leaf / interior node capacities and sizes (Zeffuro database.h; the original's 0x46 tree agrees: leaves of
 * <= 0x1f entries, H471).
 */
static const uint LEAF_CAP = 32;
static const uint LEAF_SIZE = 8 + 8 * LEAF_CAP;
static const uint NODE_CAP = 32;
static const uint NODE_SIZE = 8 + 4 * NODE_CAP;
/** H472: the class list (class 1, p+19) — leaves of at most 8 u32 class ids (40 bytes), interior nodes as above. */
static const uint CLASS_LEAF_CAP = 8;
static const uint CLASS_LEAF_SIZE = 8 + 4 * CLASS_LEAF_CAP;
/** Size of a class-directory entry with one index. */
static const uint32 DIR_ENTRY = 43;

/**
 * Node flag byte 0 (stored as written; the reader bit-reverses it, so 0x80 = fLeaf): 0x80 leaf, 0x40 root. The
 * original's files carry more bits in both flag bytes (0xca31, 0x8b70, 0x5230 …); Zeffuro writes 0x80 / 0xc0 / 0x40
 * and 0 — so does this module (H471: only 0x80 / 0x40 matter on load — untested on the original, check AZ1).
 */
static const byte F_LEAF = 0x80;
static const byte F_ROOT = 0x40;

/**
 * Rust `BTreeMap<u32, u32>` (objId -> record mark): entries sorted by key, unique keys.
 */
class IdMap {
public:
	typedef Common::Pair<uint32, uint32> Entry;
	/** Insert or replace. */
	void insert(uint32 k, uint32 v);
	/** Remove `k`; its value, or none. */
	Opt<uint32> remove(uint32 k);
	const uint32 *get(uint32 k) const;
	uint size() const { return _v.size(); }
	bool empty() const { return _v.empty(); }
	/** The i-th entry in key order. */
	const Entry &operator[](uint i) const { return _v[i]; }
	bool operator==(const IdMap &o) const;
	bool operator!=(const IdMap &o) const { return !(*this == o); }

private:
	/** lower bound of `k` */
	uint lower(uint32 k) const;
	Common::Array<Entry> _v;
};

struct DirEntry {
	/** file offset of the entry (the reader's `p`) */
	uint32 at;
	uint32 cls;
	uint32 count;
	/** root of the first (objId) index, 0 = none */
	uint32 root;
	DirEntry() : at(0), cls(0), count(0), root(0) {}
	bool operator==(const DirEntry &o) const { return at == o.at && cls == o.cls && count == o.count && root == o.root; }
	bool operator!=(const DirEntry &o) const { return !(*this == o); }
};

/** Rust Result<_, String> errors: the functions return false and set `*err` (when non-null). */
class Db {
public:
	Bytes d;

	Db() {}
	explicit Db(const Bytes &data) : d(data) {}

	uint32 be32(uint32 o) const;
	uint16 be16(uint32 o) const;
	void put32(uint32 o, uint32 v);
	void put16(uint32 o, uint16 v);
	void put(uint32 o, const byte *b, uint32 n);
	void put(uint32 o, const Bytes &b) { put(o, b.data(), b.size()); }

	/**
	 * Zeffuro `allocate`: `n` zero bytes at the end of the file rounded up to 8; unlike Zeffuro the size is rounded up
	 * too, so the file stays a multiple of 8 bytes long, as every file of the original is (48 / 48, H470).
	 */
	uint32 alloc(uint n);

	/** The class directory (header +8, one root-leaf node: entries in file order). */
	bool dir(Common::Array<DirEntry> &out, Common::String *err = nullptr) const;
	Opt<DirEntry> entry(uint32 cls) const;

	/** Leaf offsets of the tree at `root`, in order (depth <= 8, as Zeffuro checks). */
	bool leaves(uint32 root, Common::Array<uint32> &out, Common::String *err = nullptr) const;
	/** (objId, record mark) of a class index, file order. */
	bool index(uint32 root, Common::Array<Common::Pair<uint32, uint32> > &out, Common::String *err = nullptr) const;
	/** Records of class `cls` by objId. */
	bool records(uint32 cls, IdMap &out, Common::String *err = nullptr) const;

	/**
	 * H473: rewrite the entries of a class index in the existing leaves (same count per leaf; interior nodes hold only
	 * child marks, no keys, so any sorted spread over the same leaves is a valid tree). This is what the original did
	 * when VCString 0xf9c became 0x14d1 (XFiles.gam -> Temp.gam: the 0x50 leaf rewritten in place).
	 */
	bool rewriteIndex(uint32 cls, const IdMap &entries, Common::String *err = nullptr);
	/**
	 * Zeffuro `rebuild_index`, any depth: new leaves of <= 32 entries appended (264 bytes each), interior nodes of
	 * <= 32 children (136 bytes) above them until one root; the class entry's count and root updated. The old nodes
	 * leak (as Zeffuro's; the original's free list is not touched). `root` = the new root.
	 */
	bool rebuildIndex(uint32 cls, const IdMap &entries, uint32 *root = nullptr, Common::String *err = nullptr);
	/** GUESS (H982, no file of the original shows an empty class): the class keeps a new empty root leaf, count 0. */
	bool emptyIndex(uint32 cls, Common::String *err = nullptr);

	/** Header +0x10: the next objId to hand out (H470: 0x14cb in XFiles.gam, 0x14d2 / 0x14d9 in the saves). */
	uint32 nextId() const { return be32(0x10); }
	uint32 takeId();

	/**
	 * H472: the class list — class ids in creation order (XFiles.gam: 0x46 0x53 0x50; saves: + 0x57 0x56 0x58 0x5a
	 * 0x5b 0x5c), a tree at class 1's p+19.
	 */
	bool classList(Common::Array<uint32> &out, Common::String *err = nullptr) const;

	/**
	 * H470 / H472: add class `cls` holding one record `rec` with objId `id`, in the original's order (Temp.gam):
	 * class-list entry, then a 264-byte root leaf, then the record, both appended 8-aligned; the class-directory entry
	 * goes in class-id order into the directory node (the entries after it move up 43 bytes; the room after the last
	 * one must be zero — XFiles.gam has zeros from 39044 to 40840); header +0x0c and class 1's p+8 count it. `mark` =
	 * the record's mark.
	 */
	bool addClass(uint32 cls, uint32 id, const byte *rec, uint32 recLen, uint32 &mark, Common::String *err = nullptr);

	/** The NeoAccess free list (header +4: node, u16 count, count x [mark][length]) (H400). */
	Common::Array<Common::Pair<uint32, uint32> > freeList() const;
	/**
	 * H474: take the first free chunk of exactly `n` rounded up to 8 bytes (XFiles.gam -> Temp.gam: 'english\0' went
	 * to the first chunk, 0x14de0 / 8, and the list lost it); none if there is none.
	 */
	Opt<uint32> freeTake(uint n);

	/**
	 * Zeffuro's `Container` checks (database.h), re-implemented, with Shiloh's class set: header 5 / 0x501; the class
	 * directory a root leaf whose count = header +0x0c, class 1 first with p+8 = count − 1; every other entry one index
	 * whose class id repeats; every index: nodes of version 1 and 1..=32 entries, objIds strictly ascending and unique
	 * over the file, record marks unique, records of version 1, the class count = the entries; header +0x10 > every
	 * objId; record sizes 0x46 12, 0x53 24 (name blob non-empty, NUL-terminated), 0x57 132 (5 blobs of 4-byte
	 * multiples), 0x59 32, the others 14 (data blob a 4-byte multiple except 0x50); every blob in the file.
	 */
	bool validate(Common::String *err = nullptr) const;

private:
	bool inRange(uint32 o, uint32 n) const;
	/** A node header: flags (byte 0, byte 1 = 0), version 1, count. */
	void nodeHeader(uint32 at, byte flag, uint count);
	bool isLeaf(uint32 at) const;
	bool walk(uint32 at, uint32 depth, Common::Array<uint32> &out, Common::String *err) const;
	bool classListPush(uint32 cls, Common::String *err);
	bool checkNodes(uint32 at, uint32 depth, Common::HashMap<uint32, bool> &seen, Common::String *err) const;
	bool blob(uint32 at, uint32 &m, uint32 &l, Common::String *err) const;
	bool checkRecord(uint32 cls, uint32 at, Common::String *err) const;
};

} // End of namespace XFiles

#endif
