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
#include "xfiles/media/lang.h"
#include "xfiles/pe.h"
#include "xfiles/vfs.h"

namespace XFiles {

/** Rust to_ascii_lowercase (non-ASCII bytes unchanged). */
static Common::String asciiLower(const Common::String &s) {
	Common::String r;
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		r += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
	}
	return r;
}

static Common::String asciiUpper(const Common::String &s) {
	Common::String r;
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		r += (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
	}
	return r;
}

Opt<GameLang> gameLangParse(const Common::String &s) {
	Common::String k = asciiLower(s);
	if (k == "ru" || k == "rus" || k == "russian")
		return Opt<GameLang>(kLangRu);
	if (k == "en" || k == "eng" || k == "english")
		return Opt<GameLang>(kLangEn);
	if (k == "de" || k == "deu" || k == "ger" || k == "german" || k == "deutsch")
		return Opt<GameLang>(kLangDe);
	if (k == "fr" || k == "fra" || k == "fre" || k == "french" || k == "francais" || k == "fran\xc3\xa7" "ais")
		return Opt<GameLang>(kLangFr);
	return Opt<GameLang>();
}

const char *gameLangCode(GameLang l) {
	switch (l) {
	case kLangRu:
		return "ru";
	case kLangEn:
		return "en";
	case kLangDe:
		return "de";
	case kLangFr:
	default:
		return "fr";
	}
}

const char *gameLangName(GameLang l) {
	switch (l) {
	case kLangRu:
		return "Russian";
	case kLangEn:
		return "English";
	case kLangDe:
		return "German";
	case kLangFr:
	default:
		return "French";
	}
}

Common::String edition(GameLang lang, Opt<Build> build) {
	if (lang == kLangRu)
		return "RU 1.00";
	if (build && *build == kBuildEnDvd)
		return "EN DVD Edition 2.05";
	if (lang == kLangEn && build && *build == kBuildRu100)
		return "EN CD 1.00";
	if ((build && *build == kBuildDe10019) || (lang == kLangDe && !build))
		return "DE CD 1.00.19";
	return asciiUpper(gameLangCode(lang));
}

Common::String label(GameLang lang, Opt<Build> build, const Common::String &source) {
	Common::String e = edition(lang, build);
	if (source.empty())
		return Common::String::format("%s \xe2\x80\x94 %s", gameLangName(lang), e.c_str());
	return Common::String::format("%s \xe2\x80\x94 %s (%s)", gameLangName(lang), e.c_str(), source.c_str());
}

Common::String sourceName(const Common::Array<Common::Path> &sources, const Common::String &folder) {
	// Rust: the file name, else the file name of the absolute path (`.` -> the current folder's name)
	auto name = [](const Common::Path &p) -> Common::String {
		Common::String n = pathFileName(p);
		if (!n.empty() && n != "." && n != "..")
			return n;
		return Common::FSNode(p).getName();
	};
	Common::String s;
	if (sources.size() == 1)
		s = name(sources[0]);
	else if (sources.size() > 1)
		s = Common::String::format("%s +%u", name(sources[0]).c_str(), sources.size() - 1);
	if (!folder.empty()) {
		if (!s.empty())
			s += ", ";
		s += folder;
	}
	return s;
}

bool isLangKey(const Common::String &rel) {
	Common::String k = asciiLower(rel);
	const char *slash = strchr(k.c_str(), '/');
	if (!slash)
		return false;
	Common::String dir(k.c_str(), slash);
	Common::String name(slash + 1);
	const char *dot = strrchr(name.c_str(), '.');
	Common::String ext = dot ? Common::String(dot + 1) : Common::String();
	if (dir == "xv" || dir == "xg" || dir == "xs")
		return ext == "xmv" || ext == "amv" || ext == "dmv" || ext == "mus";
	if (dir == "xt")
		return ext == "xtx";
	return false;
}

bool isPicKey(const Common::String &rel) {
	Common::String k = asciiLower(rel);
	for (uint i = 0; i < k.size(); i++)
		if (k[i] == '\\')
			k.setChar('/', i);
	return k == "x.pff" || k == "x7.pff" || (k.hasPrefix("xg/") && k.hasSuffix(".pff"));
}

bool swapsPictures(GameLang a, GameLang b) {
	return (a == kLangEn && b == kLangFr) || (a == kLangFr && b == kLangEn);
}

Common::Array<Common::Path> layers(const Common::Path &dir) {
	// `dir/English` when present (the disc root holds `English/` and `Francais/`); through io.h
	Common::Path root = dir;
	Common::Array<IoEntry> rd;
	if (ioReadDir(dir, rd))
		for (uint i = 0; i < rd.size(); i++)
			if (rd[i].isDir && rd[i].name.equalsIgnoreCase("english")) {
				root = rd[i].path;
				break;
			}
	Common::Array<Common::Path> v;
	if (ioReadDir(root, rd)) {
		static const char *const WANT[2] = {"mininst", "medinst"};
		for (uint w = 0; w < 2; w++)
			for (uint i = 0; i < rd.size(); i++)
				if (rd[i].isDir && rd[i].name.equalsIgnoreCase(WANT[w])) {
					v.push_back(rd[i].path);
					break;
				}
	}
	v.push_back(root);
	return v;
}

/**
 * The index MediaLib::new (media/mod.rs) builds for `dir`: lower-case `name` / `dir/name` (one sub-directory level,
 * junk dirs skipped, H2380) -> path; a later entry of the same key replaces an earlier one, as there.
 * (Written out here so this file does not depend on media.h; same rules.)
 */
static void mediaLibIndex(const Common::Path &dir, Common::HashMap<Common::String, Common::Path> &index) {
	Common::Array<IoEntry> rd;
	if (!ioReadDir(dir, rd))
		return;
	for (uint i = 0; i < rd.size(); i++) {
		const IoEntry &e = rd[i];
		if (e.isDir && isJunkDir(e.name))
			continue; // H2380: a disc's recycle bin (`Francais/RECYCLED/`)
		if (e.isDir) {
			Common::Array<IoEntry> sub;
			if (ioReadDir(e.path, sub))
				for (uint k = 0; k < sub.size(); k++)
					index[asciiLower(e.name + "/" + sub[k].name)] = sub[k].path;
		} else {
			index[asciiLower(e.name)] = e.path;
		}
	}
}

EnIndex::EnIndex(const Common::Path &dir) : root(dir) {
	Common::Array<Common::Path> ls = layers(dir);
	for (uint i = 0; i < ls.size(); i++) {
		Common::HashMap<Common::String, Common::Path> lib;
		mediaLibIndex(ls[i], lib);
		for (Common::HashMap<Common::String, Common::Path>::const_iterator it = lib.begin(); it != lib.end(); ++it)
			if (!_index.contains(it->_key))
				_index[it->_key] = it->_value;
	}
}

const Common::Path *EnIndex::find(const Common::String &rel) const {
	Common::HashMap<Common::String, Common::Path>::const_iterator it = _index.find(asciiLower(rel));
	return it == _index.end() ? nullptr : &it->_value;
}

const Common::Path *EnIndex::langPath(const Common::String &rel) const {
	return isLangKey(rel) ? find(rel) : nullptr;
}

const Common::Path *EnIndex::picPath(const Common::String &rel) const {
	return isPicKey(rel) ? find(rel) : nullptr;
}

Common::HashMap<uint32, Common::String> EnIndex::strings() const {
	Common::HashMap<uint32, Common::String> t;
	const Common::Path *p = find("xfilest.dll");
	if (!p)
		return t;
	Bytes d;
	if (!ioRead(*p, d) || !peStringTable(d.data(), d.size(), t))
		t.clear();
	return t;
}

bool EnIndex::anyKeyStartsWith(const char *prefix) const {
	for (Common::HashMap<Common::String, Common::Path>::const_iterator it = _index.begin(); it != _index.end(); ++it)
		if (it->_key.hasPrefix(prefix))
			return true;
	return false;
}

/** dataLang()'s cache: folder -> language by its string table (none: no strings). */
static Common::HashMap<Common::String, Opt<GameLang> > *g_dataLangCache = nullptr;

GameLang dataLang(const Hdb &h, const Common::Path &dir) {
	if (!g_dataLangCache)
		g_dataLangCache = new Common::HashMap<Common::String, Opt<GameLang> >();
	Common::String key = dir.toString('/');
	Opt<GameLang> byDll;
	Common::HashMap<Common::String, Opt<GameLang> >::const_iterator it = g_dataLangCache->find(key);
	if (it != g_dataLangCache->end()) {
		byDll = it->_value;
	} else {
		byDll = dllLang(textDllStrings(dir));
		(*g_dataLangCache)[key] = byDll;
	}
	if (byDll)
		return *byDll;
	if (h.exe->build && *h.exe->build == kBuildEnDvd)
		return kLangEn;
	if (h.exe->build && *h.exe->build == kBuildDe10019)
		return kLangDe;
	return kLangRu;
}

void dataLangClearCache() {
	delete g_dataLangCache;
	g_dataLangCache = nullptr;
}

/** Whether UTF-8 `s` holds a char of U+0410..=U+044F (Cyrillic А..я). */
static bool hasCyrillic(const Common::String &s) {
	for (uint i = 0; i + 1 < s.size(); i++) {
		byte a = (byte)s[i], b = (byte)s[i + 1];
		if ((a == 0xd0 && b >= 0x90 && b <= 0xbf) || (a == 0xd1 && b >= 0x80 && b <= 0x8f))
			return true;
	}
	return false;
}

/** Rust str::trim + eq_ignore_ascii_case */
static bool trimmedIs(const Common::String &s, const char *want) {
	Common::String t = s;
	t.trim();
	return t.equalsIgnoreCase(want);
}

Opt<GameLang> dllLang(const Common::HashMap<uint32, Common::String> &t) {
	if (t.empty())
		return Opt<GameLang>();
	for (Common::HashMap<uint32, Common::String>::const_iterator it = t.begin(); it != t.end(); ++it)
		if (hasCyrillic(it->_value))
			return Opt<GameLang>(kLangRu);
	Common::HashMap<uint32, Common::String>::const_iterator g = t.find(1091);
	if (g != t.end() && trimmedIs(g->_value, "german"))
		return Opt<GameLang>(kLangDe);
	if (g != t.end() && trimmedIs(g->_value, "french"))
		return Opt<GameLang>(kLangFr);
	return Opt<GameLang>(kLangEn);
}

GameLang hdbLang(const Hdb &h) {
	if (h.exe->build && *h.exe->build == kBuildEnDvd)
		return kLangEn;
	if (h.exe->build && *h.exe->build == kBuildDe10019)
		return kLangDe;
	return kLangRu;
}

bool EnData::open(const Common::Path &dir, EnData &out, Common::String *err) {
	EnIndex index(dir);
	Common::HashMap<uint32, Common::String> strings = index.strings();
	if (strings.empty() || !index.anyKeyStartsWith("xv/")) {
		if (err)
			*err = Common::String::format("%s: no English game data (XfilesT.dll + XV/ movies; the DVD's English/ or an "
			                              "installed English game)",
			                              dir.toString(Common::Path::kNativeSeparator).c_str());
		return false;
	}
	Opt<GameLang> dl = dllLang(strings);
	GameLang lang = dl ? *dl : kLangEn;
	Opt<Build> build;
	const Common::Path *exe = index.find("xfiles.exe");
	if (exe) {
		Bytes head;
		if (ioReadRange(*exe, 0, 4096, head))
			build = identifyHead(head.data(), head.size());
	}
	EnData e;
	e.index = index;
	e.strings = Common::SharedPtr<Common::HashMap<uint32, Common::String> >(
	    new Common::HashMap<uint32, Common::String>(strings));
	e.lang = lang;
	e.build = build;
	e.source = Common::String();
	out = e;
	return true;
}

bool EnData::openFrom(const Common::Path &dir, const Common::String &source, EnData &out, Common::String *err) {
	if (!open(dir, out, err))
		return false;
	out.source = source;
	return true;
}

Common::String EnData::label() const {
	return XFiles::label(lang, build, source);
}

} // End of namespace XFiles
