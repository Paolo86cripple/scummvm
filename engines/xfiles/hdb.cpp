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

#include "xfiles/hdb.h"
#include "xfiles/exetables.h"
#include "xfiles/pe.h"

namespace XFiles {

bool Value::operator==(const Value &o) const {
	if (tag != o.tag)
		return false;
	switch (tag) {
	case kInt: return i == o.i;
	case kI16v: return s == o.s;
	case kBlobv: return blob == o.blob;
	case kRectv: return !memcmp(rect, o.rect, sizeof(rect));
	case kPointv: return rect[0] == o.rect[0] && rect[1] == o.rect[1];
	case kRegionv: return i == o.i && !memcmp(rect, o.rect, sizeof(rect));
	case kListv: return list == o.list;
	case kArr: return arr == o.arr;
	}
	return false;
}

const Value *Record::field(const char *name) const {
	for (uint k = 0; k < fields.size(); k++)
		if (!strcmp(fields[k].name, name))
			return &fields[k].value;
	return nullptr;
}

uint32 Record::u32(const char *name) const {
	const Value *v = field(name);
	return (v && v->tag == Value::kInt) ? v->i : 0;
}

Opt<BlobRef> Record::blob(const char *name) const {
	const Value *v = field(name);
	if (v && v->tag == Value::kBlobv)
		return Opt<BlobRef>(v->blob);
	return Opt<BlobRef>();
}

const ListPart *Record::list() const {
	const Value *v = field("list");
	return (v && v->tag == Value::kListv) ? &v->list : nullptr;
}

#define F(n, k) { n, k, -1 }
#define FM(n, k, m) { n, k, m }

static const FieldSpec S_LIST[] = { F("list", kList) };
static const FieldSpec S_ICON[] = {
	F("f28", kU32), F("f2c", kU32), F("f30", kU32), F("f34", kU32), F("f3c", kU32), F("f40", kU32), FM("f38", kU32, 3)
};
static const FieldSpec S_DATA[] = { F("data", kBlob) };
// VCTitle: tags 0x65 list (app version > 1), 0x66 blob, 0x68 u32, 0x67 blob, 0x69 blob, 0x6a f9c,
// 0x6b fa0 (TriggerList), 0x6c fa4, 0x6d fa6
static const FieldSpec S_27[] = {
	FM("list", kList, 1), F("f64", kBlob), F("f84", kU32), F("f74", kBlob), F("f8c", kBlob), F("f9c", kU32),
	F("fa0", kU32), F("fa4", kU16), F("fa6", kU16)
};
static const FieldSpec S_28[] = { F("list", kList), F("f64", kU32), F("f68", kU32) }; // VCNode
static const FieldSpec S_29[] = { F("list", kList), F("f64", kU32), F("f68", kU32), F("f6c", kU32), F("f74", kU8) }; // VCLocaton
static const FieldSpec S_2A[] = { F("list", kList), F("f64", kPoint), F("f70", kU32), F("f74", kU32) }; // VCViewPoint
static const FieldSpec S_2B[] = { F("f28", kU32), F("f2c", kU32), F("f30", kU32), F("navList", kU32), F("f38", kU32), F("f3c", kU32) }; // VCView
static const FieldSpec S_2C[] = { F("f28", kU32) }; // VCCharacter
static const FieldSpec S_2D[] = { F("f28", kU32), F("f2c", kRegion), F("f48", kU32), F("f4c", kU32), F("f50", kU32), F("f54", kU32) }; // VCCharView
static const FieldSpec S_2F[] = { F("name", kBlob), F("f38", kBlob) }; // VCName
static const FieldSpec S_31[] = {
	F("f28", kU32), F("f2c", kU32), F("f34", kU32), F("f3c", kU32), FM("f30", kU32, 2), FM("f38", kU32, 2), FM("f40", kBool, 3)
}; // VCConversation
static const FieldSpec S_33[] = { F("destView", kU32), F("hotSpot", kU32), F("f30", kU32) }; // VCNav
static const FieldSpec S_35[] = { F("asset", kBlob), F("f38", kU32), F("f3c", kU32), F("f40", kU8), F("f41", kU8) }; // VCAssetRef
static const FieldSpec S_37[] = { F("region", kRegion), F("f44", kU32) }; // VCExplorable / VCHotSpot
static const FieldSpec S_3C[] = { F("f28", kU32), F("f2c", kU8) }; // VCAssetCategory
static const FieldSpec S_3D[] = { F("hotPoint", kPoint), F("f34", kU32), F("f38", kU32) }; // VCCursor
static const FieldSpec S_3E[] = { F("cursors", kU32x2) }; // VCDefaultCursors (array len: HYPOTHESIS)
static const FieldSpec S_40[] = { F("hotSpots", kU32x3) }; // VCDefaultHotSpots (array len: HYPOTHESIS)
static const FieldSpec S_41[] = { F("data", kBlob), F("type", kU8) }; // VCAction
static const FieldSpec S_44[] = { F("f28", kU32) }; // VCPlayer
static const FieldSpec S_46[] = { F("f28", kU32), F("f2d", kU8), F("f2c", kU8) }; // VCEnabled
static const FieldSpec S_4C[] = { F("f28", kU32), F("f2c", kU32) }; // VCIdeaMap
static const FieldSpec S_4E[] = { F("list", kList), F("f64", kU32), F("f68", kU8) }; // VCIFaceLayout
static const FieldSpec S_4F[] = { F("region", kRegion), F("f44", kU32), F("f48", kU32), F("f4c", kU16), FM("f50", kU16, 4) }; // VCInterfaceItem
static const FieldSpec S_50[] = { F("text", kBlob) }; // VCString
static const FieldSpec S_51[] = { F("fe4", kU32), F("fe8", kU8) }; // VCTrigger
static const FieldSpec S_53[] = { F("name", kBlob), F("f38", kU32), F("f3c", kU32), F("f40", kU8), F("f41", kU8) }; // VCVariable
static const FieldSpec S_54[] = { F("f28", kU32), F("f2c", kU32), F("f30", kU32) }; // VCStdAction
// VCGameState (tags 0x65..0x85; RE_NOTES H65): Node, Location, ViewPoint, View (SetStartView's pending start,
// FUN_00486a10), f38..f48 = ids of the 0x56/0x58/0x5a/0x5b/0x5c records, 5 blobs (mark + length), then the restore
// mode (read in FUN_00607a00).
static const FieldSpec S_57[] = {
	F("node", kU32), F("location", kU32), F("viewpoint", kU32), F("view", kU32), F("f38", kU32), F("f3c", kU32),
	F("f40", kU32), F("f44", kU32), F("f48", kU32), F("f4c", kU32), F("f50", kU32), F("f54", kU32), F("f58", kU32),
	F("f5c", kU32), F("f60", kU32), F("l64", kBlob), F("la0", kBlob), F("ldc", kBlob), F("l118", kBlob),
	F("l154", kBlob), F("b190", kU8), F("b191", kU8), F("b192", kU8), F("b193", kU8), F("b194", kU8), F("b195", kU8),
	F("b196", kU8), F("f198", kU32), F("b19c", kU8), F("f1a0", kU32), F("f1a4", kU32), F("f1a8", kU32), F("mode", kI16)
};
static const FieldSpec S_59[] = { F("data", kBlob), F("f64", kU32), F("f68", kU32), F("rect", kRect), F("f94", kU8), F("f95", kU8) }; // VCPhoto

#undef F
#undef FM

#define RET(a) do { n = ARRAYSIZE(a); return a; } while (0)

const FieldSpec *schema(uint32 cls, uint &n) {
	switch (cls) {
	case 0x1e: RET(S_LIST); // PersistentList
	case 0x27: RET(S_27);
	case 0x28: RET(S_28);
	case 0x29: RET(S_29);
	case 0x2a: RET(S_2A);
	case 0x2b: RET(S_2B);
	case 0x2c: RET(S_2C);
	case 0x2d: RET(S_2D);
	case 0x2e: RET(S_LIST); // VCCharViewList
	case 0x2f: RET(S_2F);
	case 0x31: RET(S_31);
	case 0x32: RET(S_LIST); // VCConversationList
	case 0x33: RET(S_33);
	case 0x34: RET(S_LIST); // VCNav_List
	case 0x35: RET(S_35);
	case 0x36: RET(S_LIST); // VCAssetRefList
	case 0x37: RET(S_37);   // VCExplorable
	case 0x38: RET(S_LIST); // VCExplorableList
	case 0x39: RET(S_37);   // VCHotSpot
	case 0x3a: RET(S_LIST); // VCHotSpotList
	case 0x3b: RET(S_LIST); // VCStdHotSpotList
	case 0x3c: RET(S_3C);
	case 0x3d: RET(S_3D);
	case 0x3e: RET(S_3E);
	case 0x40: RET(S_40);
	case 0x41: RET(S_41);
	case 0x42: RET(S_LIST); // VCActionList
	case 0x43: RET(S_DATA); // VCBlob
	case 0x44: RET(S_44);
	case 0x46: RET(S_46);
	case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: RET(S_ICON); // icons
	case 0x4c: RET(S_4C);
	case 0x4d: RET(S_LIST); // VCIdeaMapList
	case 0x4e: RET(S_4E);
	case 0x4f: RET(S_4F);
	case 0x50: RET(S_50);
	case 0x51: RET(S_51);
	case 0x52: RET(S_LIST); // VCTriggerList
	case 0x53: RET(S_53);
	case 0x54: RET(S_54);
	case 0x55: RET(S_LIST); // VCStdActionList
	case 0x56: RET(S_DATA); // VCConversationHistory
	case 0x57: RET(S_57);
	case 0x58: RET(S_DATA); // VCPDANotes
	case 0x59: RET(S_59);
	case 0x5a: case 0x5b: case 0x5c: RET(S_DATA); // VCEmail*
	default:
		n = 0;
		return nullptr;
	}
}

#undef RET

static inline byte rev8(byte b) {
	byte r = 0;
	for (int k = 0; k < 8; k++)
		if (b & (1 << k))
			r |= (byte)(0x80 >> k);
	return r;
}

Hdb::Hdb() : root(0), nclasses(0), version(0), appVersion(0), exe(new ExeTables()) {}

Common::SharedPtr<Hdb> Hdb::open(const Common::Path &p, Common::String *err) {
	Bytes d;
	if (!ioRead(p, d, err))
		return Common::SharedPtr<Hdb>();
	Common::SharedPtr<Hdb> h = fromBytes(d);
	if (pathExtLower(p) == "hdb") {
		Common::Path dir = pathParent(p);
		h->resStrings = textDllStrings(dir);
		h->exe = Common::SharedPtr<ExeTables>(new ExeTables(ExeTables::beside(dir)));
	}
	return h;
}

Common::SharedPtr<Hdb> Hdb::fromBytes(const Bytes &d) {
	Common::SharedPtr<Hdb> h(new Hdb());
	h->d = d;
	h->parse();
	return h;
}

void Hdb::parse() {
	appVersion = be32(0);
	root = be32(8);
	nclasses = be32(0xc);
	version = be32(0x14);
	classes.clear();
	Common::Array<uint32> lv = leaves(root);
	for (uint li = 0; li < lv.size(); li++) {
		uint32 leaf = lv[li];
		uint16 n = be16(leaf + 6);
		uint32 p = leaf + 8;
		for (uint k = 0; k < n; k++) {
			uint32 nidx = byte_(p + 10);
			Class c;
			c.id = be32(p + 11);
			c.count = be32(p + 15);
			c.mark1 = be32(p + 19);
			c.mark2 = be32(p + 23);
			uint32 q = p + 27;
			if (nidx > 0)
				c.indexRoot = be32(q + 4);
			classes.push_back(c);
			p = q + 16 * nidx;
		}
	}
	for (uint ci = 0; ci < classes.size(); ci++) {
		Class &c = classes[ci];
		Common::Array<Common::Pair<uint32, uint32> > objs;
		if (c.indexRoot != 0) {
			Common::Array<uint32> il = leaves(c.indexRoot);
			for (uint li = 0; li < il.size(); li++) {
				uint32 leaf = il[li];
				uint16 n = be16(leaf + 6);
				for (uint32 i = 0; i < n; i++) {
					uint32 mark = be32(leaf + 8 + 8 * i);
					uint32 id = be32(leaf + 12 + 8 * i);
					objs.push_back(Common::Pair<uint32, uint32>(id, mark));
				}
			}
		}
		// stable sort, then keep the LAST entry of each duplicate id (hdb.py dict semantics)
		stableSort(objs, [](const Common::Pair<uint32, uint32> &a, const Common::Pair<uint32, uint32> &b) { return a.first < b.first; });
		Common::Array<Common::Pair<uint32, uint32> > out;
		out.reserve(objs.size());
		for (uint k = 0; k < objs.size(); k++) {
			if (!out.empty() && out.back().first == objs[k].first)
				out.back() = objs[k];
			else
				out.push_back(objs[k]);
		}
		c.objects = out;
	}
}

uint32 Hdb::be32(uint32 o) const {
	if ((uint64)o + 4 > d.size())
		return 0;
	return ((uint32)d[o] << 24) | ((uint32)d[o + 1] << 16) | ((uint32)d[o + 2] << 8) | d[o + 3];
}

uint16 Hdb::be16(uint32 o) const {
	if ((uint64)o + 2 > d.size())
		return 0;
	return (uint16)(((uint16)d[o] << 8) | d[o + 1]);
}

byte Hdb::byte_(uint32 o) const {
	return o < d.size() ? d[o] : 0;
}

uint16 Hdb::flags(uint32 o) const {
	if ((uint64)o + 2 > d.size())
		return 0;
	return (uint16)(rev8(byte_(o)) | ((uint16)rev8(byte_(o + 1)) << 8));
}

Common::Array<uint32> Hdb::leaves(uint32 mark) const {
	Common::Array<uint32> out;
	walk(mark, 0, out);
	return out;
}

void Hdb::walk(uint32 mark, uint32 depth, Common::Array<uint32> &out) const {
	if (mark == 0 || (uint64)mark + 8 > d.size() || depth > 32)
		return;
	if (flags(mark) & 1) {
		out.push_back(mark);
		return;
	}
	uint32 n = be16(mark + 6);
	for (uint32 i = 0; i < n; i++)
		walk(be32(mark + 8 + 4 * i), depth + 1, out);
}

const Class *Hdb::cls(uint32 c) const {
	for (uint k = 0; k < classes.size(); k++)
		if (classes[k].id == c)
			return &classes[k];
	return nullptr;
}

Opt<uint32> Hdb::find(uint32 c, uint32 id) const {
	const Class *k = cls(c);
	if (!k)
		return Opt<uint32>();
	int i = binarySearchBy(k->objects, id, [](const Common::Pair<uint32, uint32> &o) { return o.first; });
	if (i < 0)
		return Opt<uint32>();
	return Opt<uint32>(k->objects[i].second);
}

Opt<Record> Hdb::read(uint32 c, uint32 id) const {
	uint n;
	const FieldSpec *s = schema(c, n);
	if (!s)
		return Opt<Record>();
	Opt<uint32> m = find(c, id);
	if (!m)
		return Opt<Record>();
	uint32 mark = *m;
	if ((uint64)mark + 6 > d.size())
		return Opt<Record>();
	Record r;
	r.cls = c;
	r.id = id;
	r.mark = mark;
	r.flags = flags(mark);
	r.vers = be32(mark + 2);
	r.fields.reserve(n);
	uint32 p = mark + 6;
	for (uint k = 0; k < n; k++) {
		if (s[k].min >= 0 && appVersion <= (uint32)s[k].min)
			continue;
		Field f;
		f.name = s[k].name;
		f.kind = s[k].kind;
		p = readValue(p, s[k].kind, f.value);
		r.fields.push_back(f);
	}
	r.end = p;
	return Opt<Record>(r);
}

Opt<Common::Array<FieldOffset> > Hdb::fieldOffsets(uint32 c, uint32 id) const {
	uint n;
	const FieldSpec *s = schema(c, n);
	if (!s)
		return Opt<Common::Array<FieldOffset> >();
	Opt<uint32> m = find(c, id);
	if (!m)
		return Opt<Common::Array<FieldOffset> >();
	uint32 p = *m + 6;
	Common::Array<FieldOffset> v;
	for (uint k = 0; k < n; k++) {
		if (s[k].min >= 0 && appVersion <= (uint32)s[k].min)
			continue;
		FieldOffset fo;
		fo.name = s[k].name;
		fo.kind = s[k].kind;
		fo.off = p;
		v.push_back(fo);
		Value tmp;
		p = readValue(p, s[k].kind, tmp);
	}
	return Opt<Common::Array<FieldOffset> >(v);
}

void Hdb::rect(uint32 p, int16 *out) const {
	for (int i = 0; i < 4; i++)
		out[i] = (int16)be16(p + 2 * i);
}

uint32 Hdb::readValue(uint32 p, Kind kind, Value &v) const {
	v = Value();
	switch (kind) {
	case kU32: v.tag = Value::kInt; v.i = be32(p); return p + 4;
	case kU16: v.tag = Value::kInt; v.i = be16(p); return p + 2;
	case kI16: v.tag = Value::kI16v; v.s = (int16)be16(p); return p + 2;
	case kU8:
	case kBool: v.tag = Value::kInt; v.i = byte_(p); return p + 1;
	case kBlob: v.tag = Value::kBlobv; v.blob = BlobRef(be32(p), be32(p + 4)); return p + 8;
	case kRect: v.tag = Value::kRectv; rect(p, v.rect); return p + 8;
	case kPoint: v.tag = Value::kPointv; v.rect[0] = (int16)be16(p); v.rect[1] = (int16)be16(p + 2); return p + 4;
	case kRegion: v.tag = Value::kRegionv; v.i = be32(p); rect(p + 4, v.rect); return p + 12;
	case kList: {
		v.tag = Value::kListv;
		ListPart &l = v.list;
		l.count = be32(p);
		l.mark = be32(p + 4);
		l.cls = be32(p + 8);
		for (int i = 0; i < 4; i++)
			l.tag[i] = byte_(p + 12 + i);
		l.npto = be32(p + 16);
		l.nprn = byte_(p + 20);
		l.npdu = byte_(p + 21);
		l.id = be32(p + 22);
		return p + 26;
	}
	case kU32x2:
	case kU32x3: {
		uint32 n = kind == kU32x2 ? 2 : 3;
		v.tag = Value::kArr;
		for (uint32 i = 0; i < n; i++)
			v.arr.push_back(be32(p + 4 * i));
		return p + 4 * n;
	}
	}
	return p;
}

Common::Array<uint32> Hdb::idlist(const ListPart &list) const {
	Common::Array<uint32> out;
	if (list.mark == 0)
		return out;
	Common::Array<uint32> lv = leaves(list.mark);
	for (uint li = 0; li < lv.size(); li++) {
		uint32 n = be16(lv[li] + 6);
		for (uint32 i = 0; i < n; i++)
			out.push_back(be32(lv[li] + 8 + 4 * i));
	}
	return out;
}

Common::Array<uint32> Hdb::listOf(uint32 c, uint32 id) const {
	Opt<Record> r = read(c, id);
	if (!r)
		return Common::Array<uint32>();
	const ListPart *l = r->list();
	return l ? idlist(*l) : Common::Array<uint32>();
}

const byte *Hdb::bytes(uint32 mark, uint32 len) const {
	if ((uint64)mark + len > d.size())
		return nullptr;
	return d.data() + mark;
}

Opt<Bytes> Hdb::blobCopy(const BlobRef &b) const {
	const byte *p = blobBytes(b);
	if (!p)
		return Opt<Bytes>();
	Bytes out;
	out.resize(b.len);
	if (b.len)
		memcpy(out.data(), p, b.len);
	return Opt<Bytes>(out);
}

} // End of namespace XFiles
