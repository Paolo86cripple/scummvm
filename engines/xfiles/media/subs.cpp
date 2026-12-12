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

#include "common/formats/json.h"
#include "xfiles/io.h"
#include "xfiles/media/media.h"
#include "xfiles/media/pcmcache.h"
#include "xfiles/media/subs.h"

namespace XFiles {

const char *const SUBS_SUBDIR = "subs-v1";
const char *const SUBS_LANGS[2] = {"en", "ru"};
const char *const SUBS_AUTO_ORDER[2] = {"ru", "en"};

bool subsIsLang(const Common::String &l) {
	for (uint i = 0; i < 2; i++)
		if (l == SUBS_LANGS[i])
			return true;
	return false;
}

Common::StringArray subsPacksIn(const Common::Path *cache) {
	Common::StringArray out;
	for (uint i = 0; i < 2; i++)
		if (cache && ioIsFile(subsPackPath(*cache, SUBS_LANGS[i])))
			out.push_back(SUBS_LANGS[i]);
	return out;
}

Common::Path subsPackPath(const Common::Path &cache, const Common::String &lang) {
	return pathJoin(pathJoin(cache, SUBS_SUBDIR), lang + ".json");
}

/** Movie-time boundaries (ms) of every text sample of every text track (edit lists applied), sorted, deduplicated. */
static Common::Array<uint64> boundaries(const Movie &movie) {
	const uint64 mts = MAX<uint32>(movie.timescale, 1);
	Common::Array<uint64> out;
	out.push_back(0);
	out.push_back(movie.durationMs());
	for (uint ti = 0; ti < movie.tracks.size(); ti++) {
		const Track &tr = movie.tracks[ti];
		if (tr.handler != kHandlerText)
			continue;
		const uint64 ts = MAX<uint32>(tr.timescale, 1);
		struct E {
			uint64 at;
			int64 mt0;
			uint64 dur;
		};
		Common::Array<E> edits;
		if (tr.edits.empty()) {
			E e = {0, 0, tr.duration * mts / ts};
			edits.push_back(e);
		} else {
			uint64 at = 0;
			for (uint i = 0; i < tr.edits.size(); i++) {
				E e = {at, tr.edits[i].mediaTime, tr.edits[i].dur};
				edits.push_back(e);
				at += tr.edits[i].dur;
			}
		}
		for (uint i = 0; i < edits.size(); i++) {
			const E &e = edits[i];
			out.push_back(e.at * 1000 / mts);
			out.push_back((e.at + e.dur) * 1000 / mts);
			if (e.mt0 < 0)
				continue;
			const uint64 m0 = (uint64)e.mt0, m1 = (uint64)e.mt0 + e.dur * ts / mts;
			for (uint k = 0; k < tr.times.size(); k++) {
				uint64 s0 = tr.times[k];
				if (s0 > m0 && s0 < m1)
					out.push_back(e.at * 1000 / mts + (s0 - m0) * 1000 / ts);
			}
		}
	}
	Common::sort(out.begin(), out.end());
	dedup(out);
	return out;
}

Common::Array<Cue> visibleCues(const Movie &movie, const byte *data, uint len) {
	Common::Array<uint64> b = boundaries(movie);
	Common::Array<Cue> out;
	for (uint i = 0; i + 1 < b.size(); i++) {
		uint64 a = b[i], z = b[i + 1];
		if (z <= a)
			continue;
		Common::Array<Caption> caps = textCaptions(movie, data, len, (a + z) / 2);
		Common::String raw;
		if (!caps.empty())
			raw = replaceAll(replaceAll(caps.back().text, "\r\n", "\n"), "\r", "\n");
		// Rust str::lines (on '\n' only now), trimmed, blank lines dropped, joined by '\n'
		Common::String text;
		uint st = 0;
		for (uint k = 0; k <= raw.size(); k++) {
			if (k == raw.size() || raw[k] == '\n') {
				if (k == raw.size() && st == k)
					break;
				Common::String l = trimUnicode(Common::String(raw.c_str() + st, k - st));
				if (!l.empty()) {
					if (!text.empty())
						text += '\n';
					text += l;
				}
				st = k + 1;
			}
		}
		if (text.empty())
			continue;
		if (!out.empty() && out.back().end == a && out.back().text == text)
			out.back().end = z;
		else
			out.push_back(Cue(a, z, text));
	}
	return out;
}

/** A JSON string as serde_json writes it. */
static void jsonString(Common::String &o, const Common::String &s) {
	static const char hex[] = "0123456789abcdef";
	o += '"';
	for (uint i = 0; i < s.size(); i++) {
		byte c = (byte)s[i];
		switch (c) {
		case '"':
			o += "\\\"";
			break;
		case '\\':
			o += "\\\\";
			break;
		case '\b':
			o += "\\b";
			break;
		case '\f':
			o += "\\f";
			break;
		case '\n':
			o += "\\n";
			break;
		case '\r':
			o += "\\r";
			break;
		case '\t':
			o += "\\t";
			break;
		default:
			if (c < 0x20) {
				o += "\\u00";
				o += hex[c >> 4];
				o += hex[c & 15];
			} else {
				o += (char)c;
			}
		}
	}
	o += '"';
}

static Common::String u64Str(uint64 v) {
	char buf[24];
	int i = 23;
	buf[i] = 0;
	do {
		buf[--i] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	return Common::String(buf + i);
}

Common::String Pack::toJson() const {
	// serde_json (no preserve_order): object keys sorted, compact
	Common::String o = "{\"format\":\"xf-subs\",\"lang\":";
	jsonString(o, lang);
	o += ",\"movies\":{";
	for (uint i = 0; i < movies.items.size(); i++) {
		const PackMovie &m = movies.items[i].second;
		if (i)
			o += ',';
		jsonString(o, movies.items[i].first);
		o += ":{\"cues\":[";
		for (uint k = 0; k < m.cues.size(); k++) {
			if (k)
				o += ',';
			o += '[';
			o += u64Str(m.cues[k].start);
			o += ',';
			o += u64Str(m.cues[k].end);
			o += ',';
			jsonString(o, m.cues[k].text);
			o += ']';
		}
		o += "],\"dur_ms\":";
		o += u64Str(m.durMs);
		o += ",\"src\":";
		jsonString(o, m.src);
		o += '}';
	}
	o += "},\"version\":1}";
	return o;
}

static bool fail(Common::String *err, const Common::String &msg) {
	if (err)
		*err = msg;
	return false;
}

static Common::String asciiLower(const Common::String &s) {
	Common::String r;
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		r += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
	}
	return r;
}

static Common::JSONValue *parseJson(const byte *b, uint len) {
	Common::String s((const char *)b, len);
	return Common::JSON::parse(s.c_str());
}

/** serde_json's v[key] on an object (nullptr = Null). */
static const Common::JSONValue *jget(const Common::JSONValue *v, const char *key) {
	if (!v || !v->isObject())
		return nullptr;
	const Common::JSONObject &o = v->asObject();
	Common::JSONObject::const_iterator it = o.find(key);
	return it == o.end() ? nullptr : it->_value;
}

static const Common::JSONValue *jat(const Common::JSONValue *v, uint i) {
	if (!v || !v->isArray() || i >= v->asArray().size())
		return nullptr;
	return v->asArray()[i];
}

/** as_u64 */
static bool jU64(const Common::JSONValue *v, uint64 &out) {
	if (!v || !v->isIntegerNumber() || v->asIntegerNumber() < 0)
		return false;
	out = (uint64)v->asIntegerNumber();
	return true;
}

/** The keys of a JSON object in serde_json's (BTreeMap, byte) order. */
static Common::StringArray sortedKeys(const Common::JSONObject &o) {
	Common::StringArray keys;
	for (Common::JSONObject::const_iterator it = o.begin(); it != o.end(); ++it)
		keys.push_back(it->_key);
	Common::sort(keys.begin(), keys.end(), [](const Common::String &a, const Common::String &b) {
		return strcmp(a.c_str(), b.c_str()) < 0;
	});
	return keys;
}

bool Pack::parse(const byte *b, uint len, Pack &out, Common::String *err) {
	Common::JSONValue *v = parseJson(b, len);
	if (!v)
		return fail(err, "invalid JSON");
	const Common::JSONValue *fmt = jget(v, "format"), *ver = jget(v, "version");
	if (!fmt || !fmt->isString() || fmt->asString() != "xf-subs" || !ver || !ver->isIntegerNumber() ||
	    ver->asIntegerNumber() != 1) {
		delete v;
		return fail(err, "not an xf-subs v1 pack");
	}
	Pack p;
	const Common::JSONValue *l = jget(v, "lang");
	p.lang = l && l->isString() ? l->asString() : Common::String();
	const Common::JSONValue *mv = jget(v, "movies");
	if (!mv || !mv->isObject()) {
		delete v;
		return fail(err, "no movies");
	}
	const Common::JSONObject &mo = mv->asObject();
	Common::StringArray keys = sortedKeys(mo);
	for (uint i = 0; i < keys.size(); i++) {
		const Common::JSONValue *m = mo.getVal(keys[i]);
		const Common::JSONValue *cs = jget(m, "cues");
		if (!cs || !cs->isArray()) {
			delete v;
			return fail(err, "cues");
		}
		PackMovie pm;
		for (uint k = 0; k < cs->asArray().size(); k++) {
			const Common::JSONValue *c = cs->asArray()[k];
			Cue cue;
			const Common::JSONValue *t = jat(c, 2);
			if (!jU64(jat(c, 0), cue.start) || !jU64(jat(c, 1), cue.end) || !t || !t->isString())
				continue;
			cue.text = t->asString();
			pm.cues.push_back(cue);
		}
		const Common::JSONValue *src = jget(m, "src");
		pm.src = src && src->isString() ? src->asString() : Common::String();
		if (!jU64(jget(m, "dur_ms"), pm.durMs))
			pm.durMs = 0;
		p.movies.insert(asciiLower(keys[i]), pm);
	}
	delete v;
	out = p;
	return true;
}

bool Pack::load(const Common::Path &path, Pack &out, Common::String *err) {
	Bytes b;
	Common::String e;
	const Common::String disp = path.toString(Common::Path::kNativeSeparator);
	if (!ioRead(path, b, &e))
		return fail(err, disp + ": " + e);
	if (!Pack::parse(b.data(), b.size(), out, &e))
		return fail(err, disp + ": " + e);
	return true;
}

bool Pack::pick(const Common::Path &cache, const Common::String &mode, Opt<Pack> &out, Common::String *err) {
	return Pack::pickFor(cache, mode, kLangRu, out, err);
}

bool Pack::pickFor(const Common::Path &cache, const Common::String &mode, GameLang dataLang, Opt<Pack> &out,
                   Common::String *err) {
	out.reset();
	Pack p;
	if (mode == "auto" && dataLang == kLangEn)
		return true;
	// H2323: over German data auto = the English pack when there is one
	// H2375: French data the same (its movies keep only English sound-effect captions)
	if (mode == "auto" && (dataLang == kLangDe || dataLang == kLangFr)) {
		if (Pack::load(subsPackPath(cache, "en"), p))
			out = p;
		return true;
	}
	if (mode == "off")
		return true;
	if (mode == "auto") {
		for (uint i = 0; i < 2; i++)
			if (Pack::load(subsPackPath(cache, SUBS_AUTO_ORDER[i]), p)) {
				out = p;
				break;
			}
		return true;
	}
	if (subsIsLang(mode)) {
		if (!Pack::load(subsPackPath(cache, mode), p, err))
			return false;
		out = p;
		return true;
	}
	return fail(err, "subtitle language \"" + mode + "\": expected en, ru, auto or off");
}

const Common::Array<Cue> *Pack::cues(const Common::Path &file) const {
	const PackMovie *m = movies.get(pcmCacheKey(file));
	return m ? &m->cues : nullptr;
}

/** through io.h: a folder, or a disc image mounted by vfs.h; `rel` = the path below the walked root ('/'). */
static void walk(const Common::Path &dir, const Common::String &rel, Common::Array<Common::Path> &out,
                 Common::StringArray &rels) {
	Common::Array<IoEntry> v;
	if (!ioReadDir(dir, v))
		return;
	// (Rust sorts by path: the entries share their parent, so by name)
	stableSort(v, [](const IoEntry &a, const IoEntry &b) { return strcmp(a.name.c_str(), b.name.c_str()) < 0; });
	for (uint i = 0; i < v.size(); i++) {
		const Common::String r = rel.empty() ? v[i].name : rel + "/" + v[i].name;
		if (v[i].isDir) {
			walk(v[i].path, r, out, rels);
		} else {
			out.push_back(v[i].path);
			rels.push_back(r);
		}
	}
}

Common::Path englishRoot(const Common::Path &dir) {
	Common::Array<IoEntry> rd;
	if (ioReadDir(dir, rd)) {
		for (uint i = 0; i < rd.size(); i++)
			if (rd[i].isDir && rd[i].name.equalsIgnoreCase("english"))
				return rd[i].path;
	}
	return dir;
}

SortedMap<SubsSource> subsScan(const Common::Path &dir, ScanStats &st) {
	Common::Array<Common::Path> files;
	Common::StringArray rels;
	walk(dir, Common::String(), files, rels);
	SortedMap<SubsSource> out;
	st = ScanStats();
	for (uint i = 0; i < files.size(); i++) {
		const Common::Path &f = files[i];
		Movie head;
		if (!Movie::openHeader(f, head))
			continue;
		st.movies++;
		if (!hasCaptions(head))
			continue;
		st.withText++;
		Bytes data;
		if (!ioRead(f, data))
			continue;
		Movie m;
		if (!Movie::parse(data.data(), data.size(), m))
			continue;
		Common::Array<Cue> cues = visibleCues(m, data.data(), data.size());
		if (cues.empty())
			continue;
		Common::String key = pcmCacheKey(f);
		const SubsSource *first = out.get(key);
		if (first) {
			st.dup++;
			st.conflicts += !(first->cues == cues);
			continue;
		}
		SubsSource s;
		s.key = key;
		s.rel = rels[i];
		s.durMs = m.durationMs();
		s.cues = cues;
		out.insert(key, s);
	}
	return out;
}

Pack subsBuild(const Common::Path &ru, const SortedMap<SubsSource> &sources, const Common::String &lang,
               SortedMap<SubsMatch> &out) {
	MediaLib lib(ru);
	Pack pack;
	pack.lang = lang;
	out = SortedMap<SubsMatch>();
	for (uint i = 0; i < sources.items.size(); i++) {
		const Common::String &key = sources.items[i].first;
		const SubsSource &s = sources.items[i].second;
		const Common::Path *f = lib.find(key);
		if (!f)
			continue;
		Movie m;
		if (!Movie::openHeader(*f, m))
			continue;
		uint64 ruMs = m.durationMs();
		uint64 diff = ruMs > s.durMs ? ruMs - s.durMs : s.durMs - ruMs;
		SubsMatch mt;
		if (diff > SUBS_DUR_TOL_MS) {
			mt.kind = SubsMatch::kDurationDiffers;
			mt.ruMs = ruMs;
			mt.enMs = s.durMs;
			out.insert(key, mt);
			continue;
		}
		PackMovie pm;
		pm.src = s.rel;
		pm.durMs = s.durMs;
		pm.cues = s.cues;
		pack.movies.insert(key, pm);
		mt.kind = SubsMatch::kUsed;
		out.insert(key, mt);
	}
	return pack;
}

bool subsParseTable(const byte *b, uint len, SortedMap<Common::String> &out, Common::String *err) {
	Common::JSONValue *v = parseJson(b, len);
	if (!v)
		return fail(err, "invalid JSON");
	if (!v->isObject()) {
		delete v;
		return fail(err, "a translation table is a JSON object {\"English\": \"translation\"}");
	}
	const Common::JSONObject &o = v->asObject();
	Common::StringArray keys = sortedKeys(o);
	SortedMap<Common::String> t;
	for (uint i = 0; i < keys.size(); i++) {
		const Common::JSONValue *x = o.getVal(keys[i]);
		if (!x || !x->isString()) {
			delete v;
			return fail(err, "\"" + keys[i] + "\": translation is not a string");
		}
		t.items.push_back(Common::Pair<Common::String, Common::String>(keys[i], x->asString()));
	}
	delete v;
	out = t;
	return true;
}

Pack subsTranslate(const Pack &en, const SortedMap<Common::String> &table, const Common::String &lang,
                   Common::StringArray &missing) {
	missing.clear();
	Pack out;
	out.lang = lang;
	for (uint i = 0; i < en.movies.items.size(); i++) {
		const PackMovie &m = en.movies.items[i].second;
		PackMovie pm;
		pm.src = m.src;
		pm.durMs = m.durMs;
		for (uint k = 0; k < m.cues.size(); k++) {
			const Cue &c = m.cues[k];
			const Common::String *t = table.get(c.text);
			if (t) {
				pm.cues.push_back(Cue(c.start, c.end, *t));
			} else {
				missing.push_back(c.text);
				pm.cues.push_back(c);
			}
		}
		out.movies.items.push_back(Common::Pair<Common::String, PackMovie>(en.movies.items[i].first, pm));
	}
	// BTreeSet: sorted, once each
	Common::sort(missing.begin(), missing.end(), [](const Common::String &a, const Common::String &b) {
		return strcmp(a.c_str(), b.c_str()) < 0;
	});
	dedup(missing);
	return out;
}

Common::StringArray subsTexts(const Pack &pack) {
	Common::HashMap<Common::String, bool> seen;
	Common::StringArray out;
	for (uint i = 0; i < pack.movies.items.size(); i++) {
		const Common::Array<Cue> &cs = pack.movies.items[i].second.cues;
		for (uint k = 0; k < cs.size(); k++)
			if (!seen.contains(cs[k].text)) {
				seen[cs[k].text] = true;
				out.push_back(cs[k].text);
			}
	}
	return out;
}

} // End of namespace XFiles
