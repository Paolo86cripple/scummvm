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

#include "xfiles/neodb.h"

namespace XFiles {

// ---- IdMap ----

uint IdMap::lower(uint32 k) const {
	uint lo = 0, hi = _v.size();
	while (lo < hi) {
		uint mid = lo + (hi - lo) / 2;
		if (_v[mid].first < k)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

void IdMap::insert(uint32 k, uint32 v) {
	uint i = lower(k);
	if (i < _v.size() && _v[i].first == k)
		_v[i].second = v;
	else
		_v.insert_at(i, Entry(k, v));
}

Opt<uint32> IdMap::remove(uint32 k) {
	uint i = lower(k);
	if (i < _v.size() && _v[i].first == k) {
		uint32 v = _v[i].second;
		_v.remove_at(i);
		return Opt<uint32>(v);
	}
	return Opt<uint32>();
}

const uint32 *IdMap::get(uint32 k) const {
	uint i = lower(k);
	if (i < _v.size() && _v[i].first == k)
		return &_v[i].second;
	return nullptr;
}

bool IdMap::operator==(const IdMap &o) const {
	if (_v.size() != o._v.size())
		return false;
	for (uint i = 0; i < _v.size(); i++)
		if (_v[i].first != o._v[i].first || _v[i].second != o._v[i].second)
			return false;
	return true;
}

// ---- Db ----

static bool fail(Common::String *err, const Common::String &s) {
	if (err)
		*err = s;
	return false;
}

uint32 Db::be32(uint32 o) const {
	if ((uint64)o + 4 > d.size())
		return 0;
	return ((uint32)d[o] << 24) | ((uint32)d[o + 1] << 16) | ((uint32)d[o + 2] << 8) | d[o + 3];
}

uint16 Db::be16(uint32 o) const {
	if ((uint64)o + 2 > d.size())
		return 0;
	return (uint16)((d[o] << 8) | d[o + 1]);
}

bool Db::inRange(uint32 o, uint32 n) const {
	return ((uint64)o + (uint64)n) <= (uint64)d.size();
}

void Db::put32(uint32 o, uint32 v) {
	assert((uint64)o + 4 <= d.size());
	d[o] = (byte)(v >> 24);
	d[o + 1] = (byte)(v >> 16);
	d[o + 2] = (byte)(v >> 8);
	d[o + 3] = (byte)v;
}

void Db::put16(uint32 o, uint16 v) {
	assert((uint64)o + 2 <= d.size());
	d[o] = (byte)(v >> 8);
	d[o + 1] = (byte)v;
}

void Db::put(uint32 o, const byte *b, uint32 n) {
	assert((uint64)o + n <= d.size());
	if (n)
		memcpy(d.data() + o, b, n);
}

uint32 Db::alloc(uint n) {
	uint at = (d.size() + 7) & ~7u;
	d.resize(at + ((n + 7) & ~7u), 0);
	return (uint32)at;
}

void Db::nodeHeader(uint32 at, byte flag, uint count) {
	d[at] = flag;
	d[at + 1] = 0;
	put32(at + 2, 1);
	put16(at + 6, (uint16)count);
}

bool Db::isLeaf(uint32 at) const {
	return at < d.size() && (d[at] & F_LEAF) != 0;
}

bool Db::dir(Common::Array<DirEntry> &v, Common::String *err) const {
	v.clear();
	uint32 root = be32(8);
	if (!inRange(root, 8) || !isLeaf(root))
		return fail(err, "class directory: root is not a leaf");
	uint32 p = root + 8;
	uint16 n = be16(root + 6);
	for (uint k = 0; k < n; k++) {
		if (!inRange(p, 27))
			return fail(err, "class directory out of range");
		uint32 nidx = d[p + 10];
		DirEntry e;
		e.at = p;
		e.cls = be32(p + 11);
		e.count = be32(p + 15);
		e.root = nidx > 0 ? be32(p + 31) : 0;
		v.push_back(e);
		p += 27 + 16 * nidx;
	}
	return true;
}

Opt<DirEntry> Db::entry(uint32 cls) const {
	Common::Array<DirEntry> v;
	if (!dir(v))
		return Opt<DirEntry>();
	for (uint i = 0; i < v.size(); i++)
		if (v[i].cls == cls)
			return Opt<DirEntry>(v[i]);
	return Opt<DirEntry>();
}

bool Db::leaves(uint32 root, Common::Array<uint32> &out, Common::String *err) const {
	out.clear();
	return walk(root, 0, out, err);
}

bool Db::walk(uint32 at, uint32 depth, Common::Array<uint32> &out, Common::String *err) const {
	if (at == 0)
		return true;
	if (depth > 8 || !inRange(at, 8))
		return fail(err, Common::String::format("tree node %u out of range / too deep", at));
	if (isLeaf(at)) {
		out.push_back(at);
		return true;
	}
	uint32 n = be16(at + 6);
	for (uint32 i = 0; i < n; i++)
		if (!walk(be32(at + 8 + 4 * i), depth + 1, out, err))
			return false;
	return true;
}

bool Db::index(uint32 root, Common::Array<Common::Pair<uint32, uint32> > &v, Common::String *err) const {
	v.clear();
	Common::Array<uint32> lv;
	if (!leaves(root, lv, err))
		return false;
	for (uint k = 0; k < lv.size(); k++) {
		uint32 l = lv[k];
		uint32 n = be16(l + 6);
		for (uint32 i = 0; i < n; i++)
			v.push_back(Common::Pair<uint32, uint32>(be32(l + 12 + 8 * i), be32(l + 8 + 8 * i)));
	}
	return true;
}

bool Db::records(uint32 cls, IdMap &out, Common::String *err) const {
	out = IdMap();
	Opt<DirEntry> e = entry(cls);
	if (!e)
		return fail(err, Common::String::format("class %#x missing", cls));
	Common::Array<Common::Pair<uint32, uint32> > v;
	if (!index(e->root, v, err))
		return false;
	for (uint i = 0; i < v.size(); i++)
		out.insert(v[i].first, v[i].second);
	return true;
}

bool Db::rewriteIndex(uint32 cls, const IdMap &entries, Common::String *err) {
	Opt<DirEntry> e = entry(cls);
	if (!e)
		return fail(err, Common::String::format("class %#x missing", cls));
	Common::Array<uint32> lv;
	if (!leaves(e->root, lv, err))
		return false;
	uint total = 0;
	for (uint k = 0; k < lv.size(); k++)
		total += be16(lv[k] + 6);
	if (total != entries.size())
		return fail(err, "rewrite_index: count differs (use rebuild_index)");
	uint it = 0;
	for (uint k = 0; k < lv.size(); k++) {
		uint32 l = lv[k];
		uint32 n = be16(l + 6);
		for (uint32 i = 0; i < n; i++) {
			const IdMap::Entry &x = entries[it++]; // counted
			put32(l + 8 + 8 * i, x.second);
			put32(l + 12 + 8 * i, x.first);
		}
	}
	return true;
}

bool Db::rebuildIndex(uint32 cls, const IdMap &entries, uint32 *rootOut, Common::String *err) {
	Opt<DirEntry> e = entry(cls);
	if (!e)
		return fail(err, Common::String::format("class %#x missing", cls));
	if (entries.empty())
		return fail(err, "rebuild_index: no records");
	Common::Array<uint32> level;
	for (uint c = 0; c < entries.size(); c += LEAF_CAP) {
		uint n = MIN(LEAF_CAP, entries.size() - c);
		uint32 at = alloc(LEAF_SIZE);
		nodeHeader(at, F_LEAF, n);
		for (uint i = 0; i < n; i++) {
			put32(at + 8 + 8 * i, entries[c + i].second);
			put32(at + 12 + 8 * i, entries[c + i].first);
		}
		level.push_back(at);
	}
	while (level.size() > 1) {
		Common::Array<uint32> up;
		for (uint c = 0; c < level.size(); c += NODE_CAP) {
			uint n = MIN(NODE_CAP, level.size() - c);
			uint32 at = alloc(NODE_SIZE);
			nodeHeader(at, 0, n);
			for (uint i = 0; i < n; i++)
				put32(at + 8 + 4 * i, level[c + i]);
			up.push_back(at);
		}
		level = up;
	}
	uint32 root = level[0];
	d[root] |= F_ROOT;
	put32(e->at + 15, (uint32)entries.size());
	put32(e->at + 31, root);
	if (rootOut)
		*rootOut = root;
	return true;
}

bool Db::emptyIndex(uint32 cls, Common::String *err) {
	Opt<DirEntry> e = entry(cls);
	if (!e)
		return fail(err, Common::String::format("class %#x missing", cls));
	uint32 at = alloc(LEAF_SIZE);
	nodeHeader(at, F_LEAF | F_ROOT, 0);
	put32(e->at + 15, 0);
	put32(e->at + 31, at);
	return true;
}

uint32 Db::takeId() {
	uint32 id = nextId();
	put32(0x10, id + 1);
	return id;
}

bool Db::classList(Common::Array<uint32> &v, Common::String *err) const {
	v.clear();
	Opt<DirEntry> c1 = entry(1);
	if (!c1)
		return fail(err, "class 1 missing");
	Common::Array<uint32> lv;
	if (!leaves(be32(c1->at + 19), lv, err))
		return false;
	for (uint k = 0; k < lv.size(); k++) {
		uint32 l = lv[k];
		uint32 n = be16(l + 6);
		for (uint32 i = 0; i < n; i++)
			v.push_back(be32(l + 8 + 4 * i));
	}
	return true;
}

/**
 * H472: append a class id to the class list as the original did for 0x5c (Temp.gam): the last leaf takes it while it
 * has fewer than 8; a full root leaf gets a new interior root (136 bytes, flag 0x40) and a new leaf (40 bytes) holding
 * the id, allocated in that order; a full leaf under an interior root gets a sibling leaf.
 */
bool Db::classListPush(uint32 cls, Common::String *err) {
	Opt<DirEntry> c1 = entry(1);
	if (!c1)
		return fail(err, "class 1 missing");
	uint32 root = be32(c1->at + 19);
	Common::Array<uint32> lv;
	if (!leaves(root, lv, err))
		return false;
	if (lv.empty())
		return fail(err, "class list empty");
	uint32 last = lv.back();
	uint n = be16(last + 6);
	if (n < CLASS_LEAF_CAP) {
		put32(last + 8 + 4 * n, cls);
		put16(last + 6, (uint16)(n + 1));
		return true;
	}
	if (isLeaf(root)) {
		uint32 node = alloc(NODE_SIZE);
		uint32 leaf = alloc(CLASS_LEAF_SIZE);
		nodeHeader(leaf, F_LEAF, 1);
		put32(leaf + 8, cls);
		nodeHeader(node, F_ROOT, 2);
		put32(node + 8, root);
		put32(node + 12, leaf);
		d[root] &= (byte)~F_ROOT;
		put32(c1->at + 19, node);
		return true;
	}
	uint k = be16(root + 6);
	if (!isLeaf(be32(root + 8)) || k >= NODE_CAP)
		return fail(err, "class list deeper than two levels: not supported");
	uint32 leaf = alloc(CLASS_LEAF_SIZE);
	nodeHeader(leaf, F_LEAF, 1);
	put32(leaf + 8, cls);
	put32(root + 8 + 4 * k, leaf);
	put16(root + 6, (uint16)(k + 1));
	return true;
}

bool Db::addClass(uint32 cls, uint32 id, const byte *rec, uint32 recLen, uint32 &mark, Common::String *err) {
	Common::Array<DirEntry> dr;
	if (!dir(dr, err))
		return false;
	for (uint i = 0; i < dr.size(); i++)
		if (dr[i].cls == cls)
			return fail(err, Common::String::format("class %#x exists", cls));
	if (dr.empty())
		return fail(err, "empty class directory");
	const DirEntry last = dr.back();
	uint32 end = last.at + 27 + 16 * (uint32)d[last.at + 10];
	bool room = inRange(end, DIR_ENTRY);
	if (room)
		for (uint32 i = end; i < end + DIR_ENTRY; i++)
			if (d[i] != 0) {
				room = false;
				break;
			}
	if (!room)
		return fail(err, "no free room in the class directory node");
	// H470: the directory is kept in class-id order (saves: 0x56 before 0x57, though 0x57 is created first)
	uint32 at = end;
	for (uint i = 1; i < dr.size(); i++)
		if (dr[i].cls > cls) {
			at = dr[i].at;
			break;
		}
	memmove(d.data() + at + DIR_ENTRY, d.data() + at, end - at);
	memset(d.data() + at, 0, DIR_ENTRY);
	if (!classListPush(cls, err))
		return false;
	uint32 leaf = alloc(LEAF_SIZE);
	mark = alloc(recLen);
	put(mark, rec, recLen);
	nodeHeader(leaf, F_LEAF | F_ROOT, 1);
	put32(leaf + 8, mark);
	put32(leaf + 12, id);
	// the entry: p+10 one index, p+11 class, p+15 count, p+19/p+23 0, index: 7, root, class, "ID  "
	d[at + 10] = 1;
	put32(at + 11, cls);
	put32(at + 15, 1);
	put32(at + 27, 7);
	put32(at + 31, leaf);
	put32(at + 35, cls);
	put(at + 39, (const byte *)"ID  ", 4);
	uint32 root = be32(8);
	uint16 n = (uint16)(be16(root + 6) + 1);
	put16(root + 6, n);
	put32(0x0c, n);
	Opt<DirEntry> c1 = entry(1);
	if (!c1)
		return fail(err, "class 1 missing");
	put16(c1->at + 8, (uint16)(n - 1));
	return true;
}

Common::Array<Common::Pair<uint32, uint32> > Db::freeList() const {
	Common::Array<Common::Pair<uint32, uint32> > v;
	uint32 f = be32(4);
	if (f == 0 || !inRange(f, 8))
		return v;
	uint32 n = be16(f + 6);
	for (uint32 i = 0; i < n; i++)
		v.push_back(Common::Pair<uint32, uint32>(be32(f + 8 + 8 * i), be32(f + 12 + 8 * i)));
	return v;
}

Opt<uint32> Db::freeTake(uint n) {
	uint32 want = (uint32)((n + 7) & ~7u);
	Common::Array<Common::Pair<uint32, uint32> > list = freeList();
	int idx = -1;
	for (uint i = 0; i < list.size(); i++)
		if (list[i].second == want && list[i].first != 0) {
			idx = (int)i;
			break;
		}
	if (idx < 0)
		return Opt<uint32>();
	uint32 f = be32(4);
	uint32 mark = list[idx].first;
	Common::Array<Common::Pair<uint32, uint32> > rest;
	for (uint j = 0; j < list.size(); j++)
		if ((int)j != idx)
			rest.push_back(list[j]);
	for (uint32 j = 0; j < rest.size(); j++) {
		put32(f + 8 + 8 * j, rest[j].first);
		put32(f + 12 + 8 * j, rest[j].second);
	}
	uint32 k = rest.size();
	put32(f + 8 + 8 * k, 0);
	put32(f + 12 + 8 * k, 0);
	put16(f + 6, (uint16)k);
	return Opt<uint32>(mark);
}

bool Db::validate(Common::String *err) const {
	if (be32(0) != 5 || be32(0x14) != 0x501)
		return fail(err, "header: not 5 / 0x501");
	uint32 root = be32(8);
	Common::Array<DirEntry> dr;
	if (!dir(dr, err))
		return false;
	if (be32(root + 2) != 1 || dr.size() != be32(0x0c) || !(dr.size() >= 4 && dr.size() <= 11))
		return fail(err, "class directory: count / version");
	if (dr[0].cls != 1 || (uint)be16(dr[0].at + 8) != dr.size() - 1)
		return fail(err, "class directory: class 1");
	Common::HashMap<uint32, bool> ids, marks;
	bool anyId = false;
	uint32 maxId = 0;
	for (uint k = 1; k < dr.size(); k++) {
		const DirEntry &e = dr[k];
		bool okCls = e.cls == 0x46 || e.cls == 0x50 || e.cls == 0x53 || (e.cls >= 0x56 && e.cls <= 0x5c);
		if (!okCls || d[e.at + 10] != 1 || be32(e.at + 35) != e.cls || be32(e.at + 27) != 7)
			return fail(err, Common::String::format("class entry %#x", e.cls));
		uint32 prev = 0, n = 0;
		Common::HashMap<uint32, bool> nodes;
		if (!checkNodes(e.root, 0, nodes, err))
			return false;
		Common::Array<Common::Pair<uint32, uint32> > ix;
		if (!index(e.root, ix, err))
			return false;
		for (uint i = 0; i < ix.size(); i++) {
			uint32 id = ix[i].first, mark = ix[i].second;
			bool bad = id <= prev;
			if (!bad) {
				if (ids.contains(id))
					bad = true;
				else
					ids[id] = true;
			}
			if (!bad) {
				if (marks.contains(mark))
					bad = true;
				else
					marks[mark] = true;
			}
			if (!bad && be32(mark + 2) != 1)
				bad = true;
			if (bad)
				return fail(err, Common::String::format("class %#x: objId %#x / mark %u", e.cls, id, mark));
			if (!anyId || id > maxId)
				maxId = id;
			anyId = true;
			prev = id;
			n++;
			Common::String s;
			if (!checkRecord(e.cls, mark, &s))
				return fail(err, Common::String::format("class %#x record %#x: %s", e.cls, id, s.c_str()));
		}
		if (n != e.count)
			return fail(err, Common::String::format("class %#x: count %u != %u entries", e.cls, e.count, n));
	}
	if (anyId && nextId() <= maxId)
		return fail(err, "header +0x10 not above every objId");
	return true;
}

bool Db::checkNodes(uint32 at, uint32 depth, Common::HashMap<uint32, bool> &seen, Common::String *err) const {
	bool bad = depth > 8 || !inRange(at, 8);
	if (!bad) {
		if (seen.contains(at))
			bad = true;
		else
			seen[at] = true;
	}
	if (bad || be32(at + 2) != 1)
		return fail(err, Common::String::format("index node %u", at));
	uint32 n = be16(at + 6);
	bool leaf = isLeaf(at);
	if ((n == 0 && !(depth == 0 && leaf)) || n > LEAF_CAP || !inRange(at, 8 + n * (leaf ? 8 : 4)))
		return fail(err, Common::String::format("index node %u: %u entries", at, n));
	if (!leaf)
		for (uint32 i = 0; i < n; i++)
			if (!checkNodes(be32(at + 8 + 4 * i), depth + 1, seen, err))
				return false;
	return true;
}

bool Db::blob(uint32 at, uint32 &m, uint32 &l, Common::String *err) const {
	m = be32(at);
	l = be32(at + 4);
	if ((m == 0) != (l == 0) || !inRange(m, l))
		return fail(err, Common::String::format("blob %u/%u", m, l));
	return true;
}

bool Db::checkRecord(uint32 cls, uint32 at, Common::String *err) const {
	uint32 size;
	switch (cls) {
	case 0x46:
		size = 12;
		break;
	case 0x53:
		size = 24;
		break;
	case 0x57:
		size = 132;
		break;
	case 0x59:
		size = 32;
		break;
	default:
		size = 14;
		break;
	}
	if (!inRange(at, size))
		return fail(err, "record out of range");
	uint32 m, l;
	switch (cls) {
	case 0x46:
		break;
	case 0x53:
		if (!blob(at + 6, m, l, err))
			return false;
		if (l == 0 || l > 1024 || d[m + l - 1] != 0)
			return fail(err, "variable name");
		break;
	case 0x57:
		for (uint32 i = 0; i < 5; i++) {
			if (!blob(at + 66 + 8 * i, m, l, err))
				return false;
			if (l % 4 != 0)
				return fail(err, "VCGameState list length");
		}
		break;
	case 0x59:
		if (!blob(at + 6, m, l, err))
			return false;
		break;
	default:
		if (!blob(at + 6, m, l, err))
			return false;
		if (cls != 0x50 && l % 4 != 0)
			return fail(err, "data length");
		break;
	}
	return true;
}

} // End of namespace XFiles
