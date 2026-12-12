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

#include "xfiles/media/pict.h"
#include "xfiles/save.h"

namespace XFiles {

const DataClass DATA_CLASSES[5] = {{0x56, "f38"}, {0x58, "f3c"}, {0x5a, "f40"}, {0x5b, "f44"}, {0x5c, "f48"}};

/** H982: the fixed parts of the one VCPhoto record the original wrote (fo-127-end.x): header, f68, rect, f94. */
static const byte PHOTO_TEMPLATE[32] = {0xce, 0xce, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                        0, 0, 0, 0, 0x02, 0x69, 0, 0, 0, 0, 0x01, 0x2c, 0, 0xf0, 2, 0};

static const byte REC_HEADER[6] = {0xc0, 0, 0, 0, 0, 1};

static uint32 rdBe32(const byte *p) {
	return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) | p[3];
}

static void wrBe32(byte *p, uint32 v) {
	p[0] = (byte)(v >> 24);
	p[1] = (byte)(v >> 16);
	p[2] = (byte)(v >> 8);
	p[3] = (byte)v;
}

static bool fail(Common::String *err, const Common::String &s) {
	if (err)
		*err = s;
	return false;
}

// ---- Photo ----

uint32 Photo::picture() const {
	return rdBe32(rec + 14);
}

uint32 Photo::f68() const {
	return rdBe32(rec + 18);
}

void Photo::rect(int16 out[4]) const {
	for (uint k = 0; k < 4; k++)
		out[k] = (int16)(((uint16)rec[22 + 2 * k] << 8) | rec[23 + 2 * k]);
}

void Photo::setFrame(uint32 f68v, const int16 r[4]) {
	wrBe32(rec + 18, f68v);
	for (uint k = 0; k < 4; k++) {
		rec[22 + 2 * k] = (byte)((uint16)r[k] >> 8);
		rec[23 + 2 * k] = (byte)r[k];
	}
}

Photo Photo::make(uint32 picture, bool downloaded) {
	Photo p;
	memcpy(p.rec, PHOTO_TEMPLATE, 32);
	wrBe32(p.rec + 14, picture);
	p.rec[31] = downloaded ? 1 : 0;
	return p;
}

Bytes Photo::thumbnail(const Picture *pic) {
	if (pic)
		return encode(scale(*pic, 80, 60));
	Picture black;
	black.width = 80;
	black.height = 60;
	black.rgb.resize(80 * 60 * 3, 0);
	return encode(black);
}

// ---- GsExtra ----

GsExtra::GsExtra() : f198(0), b19c(0), f1a0(0), f1a8(0), mode(1) {
	static const uint32 F4C[6] = {1, 0, 0, 0, 0, 0xffffffffu};
	static const byte B190[7] = {0, 0, 1, 0, 0, 0, 0};
	memcpy(f4c, F4C, sizeof(f4c));
	memcpy(b190, B190, sizeof(b190));
}

bool GsExtra::operator==(const GsExtra &o) const {
	return !memcmp(f4c, o.f4c, sizeof(f4c)) && !memcmp(b190, o.b190, sizeof(b190)) && f198 == o.f198 &&
	       b19c == o.b19c && f1a0 == o.f1a0 && f1a8 == o.f1a8 && mode == o.mode;
}

static const char *const GS_U32[6] = {"f4c", "f50", "f54", "f58", "f5c", "f60"};
static const char *const GS_U8[7] = {"b190", "b191", "b192", "b193", "b194", "b195", "b196"};

struct KindOff {
	Kind kind;
	uint32 off;
};

static Opt<KindOff> offset(const Hdb &g, uint32 cls, uint32 id, const char *name) {
	Opt<Common::Array<FieldOffset> > fo = g.fieldOffsets(cls, id);
	if (!fo)
		return Opt<KindOff>();
	for (uint i = 0; i < fo->size(); i++)
		if (!strcmp((*fo)[i].name, name)) {
			KindOff k;
			k.kind = (*fo)[i].kind;
			k.off = (*fo)[i].off;
			return Opt<KindOff>(k);
		}
	return Opt<KindOff>();
}

Opt<GsExtra> GsExtra::read(const Hdb &g, uint32 gs) {
	GsExtra e;
	Opt<KindOff> o;
	for (uint i = 0; i < 6; i++) {
		if (!(o = offset(g, SAVE_GAME_STATE, gs, GS_U32[i])))
			return Opt<GsExtra>();
		e.f4c[i] = g.be32(o->off);
	}
	for (uint i = 0; i < 7; i++) {
		if (!(o = offset(g, SAVE_GAME_STATE, gs, GS_U8[i])))
			return Opt<GsExtra>();
		e.b190[i] = g.byte_(o->off);
	}
	if (!(o = offset(g, SAVE_GAME_STATE, gs, "f198")))
		return Opt<GsExtra>();
	e.f198 = g.be32(o->off);
	if (!(o = offset(g, SAVE_GAME_STATE, gs, "b19c")))
		return Opt<GsExtra>();
	e.b19c = g.byte_(o->off);
	if (!(o = offset(g, SAVE_GAME_STATE, gs, "f1a0")))
		return Opt<GsExtra>();
	e.f1a0 = g.be32(o->off);
	if (!(o = offset(g, SAVE_GAME_STATE, gs, "f1a8")))
		return Opt<GsExtra>();
	e.f1a8 = g.be32(o->off);
	if (!(o = offset(g, SAVE_GAME_STATE, gs, "mode")))
		return Opt<GsExtra>();
	e.mode = g.be16(o->off);
	return Opt<GsExtra>(e);
}

// ---- little-endian lists ----

static Common::Array<Common::Array<uint32> > leList(const Bytes &b, uint size) {
	Common::Array<Common::Array<uint32> > out;
	for (uint c = 0; c + size <= b.size(); c += size) {
		Common::Array<uint32> v;
		for (uint w = 0; w + 4 <= size; w += 4) {
			const byte *p = b.data() + c + w;
			v.push_back((uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24));
		}
		out.push_back(v);
	}
	return out;
}

static void pushLe(Bytes &out, uint32 x) {
	out.push_back((byte)x);
	out.push_back((byte)(x >> 8));
	out.push_back((byte)(x >> 16));
	out.push_back((byte)(x >> 24));
}

template<uint N>
static Bytes leBytes(const Common::Array<U32Row<N> > &v) {
	Bytes out;
	for (uint i = 0; i < v.size(); i++)
		for (uint k = 0; k < N; k++)
			pushLe(out, v[i][k]);
	return out;
}

static Bytes leIds(const Common::Array<uint32> &v) {
	Bytes out;
	for (uint i = 0; i < v.size(); i++)
		pushLe(out, v[i]);
	return out;
}

static Bytes blobOf(const Hdb &g, uint32 cls, uint32 id, const char *field) {
	Opt<Record> r = g.read(cls, id);
	if (!r)
		return Bytes();
	Opt<BlobRef> b = r->blob(field);
	if (!b || b->len == 0)
		return Bytes();
	Opt<Bytes> c = g.blobCopy(*b);
	return c ? *c : Bytes();
}

Opt<uint32> gameStateId(const Hdb &g) {
	const Class *c = g.cls(SAVE_GAME_STATE);
	if (!c || c->objects.empty())
		return Opt<uint32>();
	return Opt<uint32>(c->objects[0].first);
}

/** H475: a string variable of a gam: VCVariable objId -> (VCString objId, text). Rust BTreeMap entry. */
struct StrVar {
	uint32 var;
	uint32 sid;
	Bytes text;
};

/**
 * H475: string variables of `g`: VCVariable objId -> (VCString objId, text); text empty when the VCString is missing
 * or its blob is 0 / 0. Sorted by VCVariable objId (Rust BTreeMap).
 */
static Common::Array<StrVar> stringsOf(const Hdb &g) {
	Common::Array<StrVar> m;
	const Class *c = g.cls(SAVE_VARIABLE);
	if (c) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 id = c->objects[i].first;
			Opt<Record> r = g.read(SAVE_VARIABLE, id);
			if (r && (r->u32("f41") & 0x7f) == 3) {
				StrVar s;
				s.var = id;
				s.sid = r->u32("f38");
				s.text = blobOf(g, SAVE_STRING, s.sid, "text");
				// BTreeMap insert: replace an equal key, keep the order
				bool done = false;
				for (uint k = 0; k < m.size() && !done; k++) {
					if (m[k].var == id) {
						m[k] = s;
						done = true;
					} else if (m[k].var > id) {
						m.insert_at(k, s);
						done = true;
					}
				}
				if (!done)
					m.push_back(s);
			}
		}
	}
	return m;
}

static const StrVar *findStrVar(const Common::Array<StrVar> &m, uint32 var) {
	for (uint i = 0; i < m.size(); i++)
		if (m[i].var == var)
			return &m[i];
	return nullptr;
}

// ---- SaveState ----

bool SaveState::operator==(const SaveState &o) const {
	return enabled == o.enabled && vars == o.vars && !memcmp(start, o.start, sizeof(start)) &&
	       inventories == o.inventories && players == o.players && evidence == o.evidence && kit == o.kit &&
	       timers == o.timers && charView == o.charView && convHistory == o.convHistory && notes == o.notes &&
	       inbox == o.inbox && read == o.read && pending == o.pending && extra == o.extra && strings == o.strings &&
	       photos == o.photos && nextId == o.nextId;
}

SaveState SaveState::fromGam(const Hdb &g) {
	SaveState st;
	st.nextId = g.d.size() >= 0x14 ? g.be32(0x10) : 0;
	Common::Array<StrVar> sv = stringsOf(g);
	for (uint i = 0; i < sv.size(); i++)
		st.strings.push_back(SaveString(sv[i].var, sv[i].text));
	const Class *c = g.cls(SAVE_ENABLED);
	if (c) {
		for (uint i = 0; i < c->objects.size(); i++) {
			Opt<Record> r = g.read(SAVE_ENABLED, c->objects[i].first);
			if (r)
				st.enabled.push_back(SaveEnabled(r->u32("f2c"), r->u32("f28"), (byte)r->u32("f2d")));
		}
	}
	c = g.cls(SAVE_VARIABLE);
	if (c) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 id = c->objects[i].first;
			Opt<Record> r = g.read(SAVE_VARIABLE, id);
			if (r)
				st.vars.push_back(SaveVar(id, (int32)r->u32("f38"), (byte)(r->u32("f41") & 0x7f)));
		}
	}
	c = g.cls(Photo::CLASS);
	if (c) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 mark = c->objects[i].second;
			if ((uint64)mark + 32 > g.d.size())
				continue;
			Photo ph;
			memcpy(ph.rec, g.d.data() + mark, 32);
			uint32 m = g.be32(mark + 6), l = g.be32(mark + 10);
			uint32 e = m + l; // u32 arithmetic as in Rust (m + l) as usize
			if (m <= e && e <= g.d.size() && l > 0)
				ph.thumb = Bytes(g.d.data() + m, l);
			memset(ph.rec + 6, 0, 8);
			st.photos.push_back(ph);
		}
	}
	Opt<uint32> gso = gameStateId(g);
	if (!gso)
		return st;
	uint32 gs = *gso;
	Opt<Record> r = g.read(SAVE_GAME_STATE, gs);
	if (!r)
		return st;
	st.start[0] = r->u32("node");
	st.start[1] = r->u32("location");
	st.start[2] = r->u32("viewpoint");
	st.start[3] = r->u32("view");
	Common::Array<Common::Array<uint32> > l;
	l = leList(blobOf(g, SAVE_GAME_STATE, gs, "la0"), 4);
	for (uint i = 0; i < l.size(); i++)
		st.inventories.push_back(l[i][0]);
	l = leList(blobOf(g, SAVE_GAME_STATE, gs, "l64"), 12);
	for (uint i = 0; i < l.size(); i++) {
		U32Row<3> x;
		x[0] = l[i][0];
		x[1] = l[i][1];
		x[2] = l[i][2];
		st.players.push_back(x);
	}
	l = leList(blobOf(g, SAVE_GAME_STATE, gs, "ldc"), 8);
	for (uint i = 0; i < l.size(); i++)
		st.evidence.push_back(u32Pair(l[i][0], l[i][1]));
	l = leList(blobOf(g, SAVE_GAME_STATE, gs, "l118"), 4);
	for (uint i = 0; i < l.size(); i++)
		st.kit.push_back(l[i][0]);
	l = leList(blobOf(g, SAVE_GAME_STATE, gs, "l154"), 12);
	for (uint i = 0; i < l.size(); i++) {
		U32Row<3> x;
		x[0] = l[i][0];
		x[1] = l[i][1];
		x[2] = l[i][2];
		st.timers.push_back(x);
	}
	st.charView = r->u32("f1a4");
	Opt<GsExtra> ex = GsExtra::read(g, gs);
	st.extra = ex ? *ex : GsExtra();
	Common::Array<uint32> *dst[5] = {&st.convHistory, &st.notes, &st.inbox, &st.read, &st.pending};
	for (uint k = 0; k < 5; k++) {
		l = leList(blobOf(g, DATA_CLASSES[k].cls, r->u32(DATA_CLASSES[k].field), "data"), 4);
		for (uint i = 0; i < l.size(); i++)
			dst[k]->push_back(l[i][0]);
	}
	return st;
}

// ---- the writer ----

namespace {

struct Patch {
	Db db;
	WriteMode mode;
	WriteReport rep;

	void put32(uint32 o, uint32 v) { db.put32(o, v); }
	uint32 get32(uint32 o) const { return db.be32(o); }

	uint32 append(uint n) {
		if (mode.align)
			return db.alloc(n);
		uint end = db.d.size();
		db.d.resize(end + n, 0);
		return (uint32)end;
	}

	/** A blob field at `o` (mark, length) gets `bytes` (H400 placement; `free` = try the free list before appending, H474). */
	void blob(uint32 o, const Bytes &bytes, const Common::String &what, bool free) {
		uint32 mark = get32(o), len = get32(o + 4);
		if (bytes.empty()) {
			put32(o, 0);
			put32(o + 4, 0);
			return;
		}
		uint32 n = bytes.size();
		uint32 at;
		Opt<uint32> fm;
		if (mark != 0 && n <= len && (uint32)(mark + len) <= db.d.size()) {
			at = mark;
		} else if (free && (fm = db.freeTake(bytes.size()))) {
			at = *fm;
		} else {
			rep.appended.push_back(what);
			at = append(bytes.size());
		}
		db.put(at, bytes);
		put32(o, at);
		put32(o + 4, n);
	}
};

/**
 * HYPOTHESIS H475 (static: XFiles.gam / Temp.gam / the 47 saves): a string variable's value is the objId of a VCString
 * (0x50) holding its text. When the text changes the original gives the VCString a **new objId** (header +0x10) in the
 * **same record** (same mark; the 0x50 index leaf rewritten in place, H473) and the variable the new id:
 * ` scGameLanguage` 0xf9d: VCString 0xf9c '' -> 0x14d1 'english' (every save), IFL_scPhoneNumber 0xa3e: 0xa3d '' ->
 * 0x14d8 (a 7-digit number; 4 saves, ids 0x14d2..0x14d7 used and gone). The text goes to the old blob when it fits,
 * else a free-list chunk (H474), else the end. A text equal to the base's keeps the base's VCString.
 */
bool writeStrings(Patch &p, const Hdb &base, const SaveState &st, Common::String *err) {
	Common::Array<StrVar> old = stringsOf(base);
	bool haveRecs = false;
	IdMap recs;
	for (uint i = 0; i < st.strings.size(); i++) {
		uint32 var = st.strings[i].var;
		const Bytes &text = st.strings[i].text;
		const StrVar *o = findStrVar(old, var);
		if (!o) {
			p.rep.missingStrings.push_back(var);
			continue;
		}
		Opt<KindOff> vo = offset(base, SAVE_VARIABLE, var, "f38");
		if (!vo)
			return fail(err, "VCVariable f38");
		if (o->text == text) {
			p.put32(vo->off, o->sid);
			continue;
		}
		if (!haveRecs) {
			if (!p.db.records(SAVE_STRING, recs, err))
				return false;
			haveRecs = true;
		}
		uint32 nw = p.db.takeId();
		uint32 mark;
		Opt<uint32> m = recs.remove(o->sid);
		if (m) {
			mark = *m;
		} else {
			// no record to reuse: a new one (H475 extension, not seen in the original's files)
			mark = p.db.alloc(14);
			p.db.put(mark, REC_HEADER, 6);
		}
		recs.insert(nw, mark);
		p.blob(mark + 6, text, Common::String::format("VCString %#x text", nw), true);
		p.put32(vo->off, nw);
		p.rep.strings.push_back(u32Pair(var, nw));
	}
	if (haveRecs) {
		Opt<DirEntry> e = p.db.entry(SAVE_STRING);
		uint n = e ? e->count : 0;
		if (n == recs.size()) {
			if (!p.db.rewriteIndex(SAVE_STRING, recs, err))
				return false;
		} else {
			if (!p.db.rebuildIndex(SAVE_STRING, recs, nullptr, err))
				return false;
		}
	}
	return true;
}

/**
 * H982: the VCPhoto class holds exactly `photos`: the base's records are reused in objId order (their marks), new ones
 * get the next objId and a 32-byte record (fo-127-end.x: the photo is objId 0x14d2 = header +0x10 at the time), the
 * class is added when the base has none (after the game-start classes: the original's class list ends in 0x59).
 */
bool writePhotos(Patch &p, const Common::Array<Photo> &photos, Common::String *err) {
	bool exists = p.db.entry(Photo::CLASS).isSome();
	IdMap old;
	if (exists && !p.db.records(Photo::CLASS, old, err))
		return false;
	IdMap recs;
	for (uint i = 0; i < photos.size(); i++) {
		const Photo &ph = photos[i];
		uint32 id, mark;
		if (i < old.size()) {
			id = old[i].first;
			mark = old[i].second;
			uint32 b0 = p.get32(mark + 6), b1 = p.get32(mark + 10);
			p.db.put(mark, ph.rec, 32);
			p.put32(mark + 6, b0);
			p.put32(mark + 10, b1);
		} else if (!exists && i == 0) {
			id = p.db.takeId();
			if (!p.db.addClass(Photo::CLASS, id, ph.rec, 32, mark, err))
				return false;
		} else {
			id = p.db.takeId();
			mark = p.db.alloc(32);
			p.db.put(mark, ph.rec, 32);
		}
		// C130 (fo-154): a VCPhoto without its thumbnail blob freezes the original (PhotoEnlarge) — never written so
		Bytes thumb = ph.thumb.empty() ? Photo::thumbnail(nullptr) : ph.thumb;
		p.blob(mark + 6, thumb, Common::String::format("VCPhoto %#x thumbnail", id), true);
		recs.insert(id, mark);
	}
	if (!exists && recs.size() <= 1)
		return true;
	if (recs.empty()) {
		// GUESS (no file of the original shows it): the last photo deleted -> the class stays with an empty root leaf
		return p.db.emptyIndex(Photo::CLASS, err);
	}
	if (exists && recs.size() == old.size())
		return p.db.rewriteIndex(Photo::CLASS, recs, err);
	return p.db.rebuildIndex(Photo::CLASS, recs, nullptr, err);
}

/**
 * HYPOTHESIS H477 (no file of the original shows it): a VCEnabled flag of an object without a record gets a new record
 * (12 bytes: header, f28 target objId, f2d flag, f2c target class) with the next objId, appended, and the 0x46 index
 * rebuilt (Db::rebuildIndex, Zeffuro's algorithm).
 */
bool addEnabled(Patch &p, const Common::Array<SaveEnabled> &add, Common::String *err) {
	IdMap recs;
	if (!p.db.records(SAVE_ENABLED, recs, err))
		return false;
	for (uint i = 0; i < add.size(); i++) {
		uint32 id = p.db.takeId();
		uint32 m = p.db.alloc(12);
		p.db.put(m, REC_HEADER, 6);
		p.db.put32(m + 6, add[i].obj);
		p.db.d[m + 10] = add[i].flag;
		p.db.d[m + 11] = (byte)add[i].cls;
		recs.insert(id, m);
		p.rep.addedEnabled.push_back(u32Pair(add[i].cls, add[i].obj));
	}
	return p.db.rebuildIndex(SAVE_ENABLED, recs, nullptr, err);
}

} // End of anonymous namespace

bool saveWrite(const Hdb &base, const SaveState &st, Bytes &out, WriteReport &rep, Common::String *err) {
	return saveWriteWith(base, st, WriteMode(), out, rep, err);
}

bool saveWriteWith(const Hdb &base, const SaveState &st, WriteMode mode, Bytes &out, WriteReport &rep,
                   Common::String *err) {
	Opt<uint32> gso = gameStateId(base);
	if (!gso)
		return fail(err, "the base gam has no VCGameState (0x57): use save::build (H470)");
	uint32 gs = *gso;
	Patch p;
	p.db = Db(base.d);
	p.mode = mode;
	// VCEnabled flags (f2d) by target
	Common::HashMap<uint64, uint32, Hash64> flagAt;
	const Class *c = base.cls(SAVE_ENABLED);
	if (c) {
		for (uint i = 0; i < c->objects.size(); i++) {
			uint32 id = c->objects[i].first;
			Opt<Record> r = base.read(SAVE_ENABLED, id);
			Opt<KindOff> o = offset(base, SAVE_ENABLED, id, "f2d");
			if (r && o)
				flagAt[key2(r->u32("f2c"), r->u32("f28"))] = o->off;
		}
	}
	Common::Array<SaveEnabled> add;
	for (uint i = 0; i < st.enabled.size(); i++) {
		const SaveEnabled &e = st.enabled[i];
		Common::HashMap<uint64, uint32, Hash64>::const_iterator it = flagAt.find(key2(e.cls, e.obj));
		if (it != flagAt.end())
			p.db.d[it->_value] = e.flag;
		else if (mode.addMissing && e.cls <= 0xff)
			add.push_back(e);
		else
			p.rep.missingEnabled.push_back(u32Pair(e.cls, e.obj));
	}
	// VCVariable value (f38) and type (f41 & 0x7f, the 0x80 bit kept)
	for (uint i = 0; i < st.vars.size(); i++) {
		const SaveVar &v = st.vars[i];
		Opt<KindOff> vo = offset(base, SAVE_VARIABLE, v.id, "f38"), to = offset(base, SAVE_VARIABLE, v.id, "f41");
		if (vo && to) {
			p.put32(vo->off, (uint32)v.value);
			p.db.d[to->off] = (byte)((p.db.d[to->off] & 0x80) | (v.type & 0x7f));
		} else {
			p.rep.missingVars.push_back(v.id);
		}
	}
	// VCGameState
	uint32 o;
	Common::String ferr;
	auto f = [&](const char *name) -> bool {
		Opt<KindOff> k = offset(base, SAVE_GAME_STATE, gs, name);
		if (!k) {
			ferr = Common::String::format("VCGameState field %s", name);
			return false;
		}
		o = k->off;
		return true;
	};
	static const char *const START[4] = {"node", "location", "viewpoint", "view"};
	for (uint i = 0; i < 4; i++) {
		if (!f(START[i]))
			return fail(err, ferr);
		p.put32(o, st.start[i]);
	}
	if (!f("f1a4"))
		return fail(err, ferr);
	p.put32(o, st.charView);
	for (uint i = 0; i < 6; i++) {
		if (!f(GS_U32[i]))
			return fail(err, ferr);
		p.put32(o, st.extra.f4c[i]);
	}
	for (uint i = 0; i < 7; i++) {
		if (!f(GS_U8[i]))
			return fail(err, ferr);
		p.db.d[o] = st.extra.b190[i];
	}
	if (!f("f198"))
		return fail(err, ferr);
	p.put32(o, st.extra.f198);
	if (!f("b19c"))
		return fail(err, ferr);
	p.db.d[o] = st.extra.b19c;
	if (!f("f1a0"))
		return fail(err, ferr);
	p.put32(o, st.extra.f1a0);
	if (!f("f1a8"))
		return fail(err, ferr);
	p.put32(o, st.extra.f1a8);
	if (!f("mode"))
		return fail(err, ferr);
	p.db.put16(o, st.extra.mode);
	Common::Array<U32Row<1> > inv, kit;
	for (uint i = 0; i < st.inventories.size(); i++) {
		U32Row<1> x;
		x[0] = st.inventories[i];
		inv.push_back(x);
	}
	for (uint i = 0; i < st.kit.size(); i++) {
		U32Row<1> x;
		x[0] = st.kit[i];
		kit.push_back(x);
	}
	if (!f("l64"))
		return fail(err, ferr);
	p.blob(o, leBytes(st.players), "VCGameState l64", false);
	if (!f("la0"))
		return fail(err, ferr);
	p.blob(o, leBytes(inv), "VCGameState la0", false);
	if (!f("ldc"))
		return fail(err, ferr);
	p.blob(o, leBytes(st.evidence), "VCGameState ldc", false);
	if (!f("l118"))
		return fail(err, ferr);
	p.blob(o, leBytes(kit), "VCGameState l118", false);
	if (!f("l154"))
		return fail(err, ferr);
	p.blob(o, leBytes(st.timers), "VCGameState l154", false);
	// the data records named by the VCGameState
	Opt<Record> r = base.read(SAVE_GAME_STATE, gs);
	if (!r)
		return fail(err, "VCGameState unreadable");
	const Common::Array<uint32> *lists[5] = {&st.convHistory, &st.notes, &st.inbox, &st.read, &st.pending};
	for (uint k = 0; k < 5; k++) {
		uint32 cls = DATA_CLASSES[k].cls;
		uint32 id = r->u32(DATA_CLASSES[k].field);
		Opt<KindOff> d = offset(base, cls, id, "data");
		if (d)
			p.blob(d->off, leIds(*lists[k]), Common::String::format("%#x data", cls), false);
		else if (lists[k]->empty())
			continue;
		else
			return fail(err, Common::String::format("class %#x record %#x missing in the base", cls, id));
	}
	if (!writeStrings(p, base, st, err))
		return false;
	if (SaveState::fromGam(base).photos != st.photos)
		if (!writePhotos(p, st.photos, err))
			return false;
	if (!add.empty())
		if (!addEnabled(p, add, err))
			return false;
	// C190: the counter the state's session reached (ids used and gone stay used)
	if (st.nextId > p.db.nextId())
		p.db.put32(0x10, st.nextId);
	out = p.db.d;
	rep = p.rep;
	return true;
}

/** The data classes in the order the original adds them at game start (Temp.gam's layout, H470). */
static const uint32 START_CLASSES[5] = {0x56, 0x58, 0x5a, 0x5b, 0x5c};

bool saveBuild(const Hdb &gam, const SaveState &st0, Bytes &out, WriteReport &rep, Common::String *err) {
	if (gameStateId(gam))
		return fail(err, "build: the gam already holds a VCGameState (use save::write)");
	Db db(gam.d);
	uint32 gs = db.takeId();
	uint32 data[5];
	for (uint i = 0; i < 5; i++)
		data[i] = db.takeId();
	byte rec[132];
	memset(rec, 0, sizeof(rec));
	memcpy(rec, REC_HEADER, 6);
	for (uint i = 0; i < 5; i++)
		wrBe32(rec + 22 + 4 * i, data[i]);
	uint32 mark;
	if (!db.addClass(SAVE_GAME_STATE, gs, rec, 132, mark, err))
		return false;
	for (uint i = 0; i < 5; i++) {
		byte r[14];
		memset(r, 0, sizeof(r));
		memcpy(r, REC_HEADER, 6);
		if (!db.addClass(START_CLASSES[i], data[i], r, 14, mark, err))
			return false;
	}
	Common::SharedPtr<Hdb> base = Hdb::fromBytes(db.d);
	SaveState st = st0;
	for (uint i = 0; i < st.strings.size(); i++) {
		if (st.strings[i].var == VAR_GAME_LANGUAGE) {
			if (st.strings[i].text.empty())
				st.strings[i].text = Bytes((const byte *)"english\0", 8);
			break;
		}
	}
	Bytes bytes;
	if (!saveWriteWith(*base, st, WriteMode(true, true), bytes, rep, err))
		return false;
	Db o(bytes);
	Common::String e;
	if (!o.validate(&e))
		return fail(err, Common::String::format("built save fails the container checks: %s", e.c_str()));
	out = o.d;
	return true;
}

bool isSave(const Common::Path &path) {
	Common::SharedPtr<Hdb> g = Hdb::open(path);
	return g && gameStateId(*g).isSome();
}

static bool isAsciiAlnum(char c) {
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

Common::String saveSanitize(const Common::String &name) {
	// Rust iterates chars: a non-ASCII char is never kept, so skipping its UTF-8 bytes one by one is the same
	Common::String s;
	for (uint i = 0; i < name.size() && s.size() < 21; i++) {
		char c = name[i];
		if (isAsciiAlnum(c) || c == ' ' || c == '-' || c == '(' || c == ')' || c == ',')
			s += (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
	}
	s.trim();
	return s;
}

bool isSlotFile(const Common::String &file) {
	if (file == "slots.txt")
		return true;
	if (!file.hasSuffix(".x"))
		return false;
	Common::String n(file.c_str(), file.size() - 2);
	return !n.empty() && saveSanitize(n) == n;
}

} // End of namespace XFiles
