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

#include "common/file.h"
#include "common/savefile.h"
#include "common/system.h"
#include "xfiles/exetables.h"
#include "xfiles/front/computer.h"
#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/front/pda.h"
#include "xfiles/io.h"
#include "xfiles/world/dbox.h"
#include "xfiles/world/moviehot.h"

namespace XFiles {

namespace {

/** Rust `String::from_utf8_lossy` (`valid` = Rust `String::from_utf8` succeeded): every maximal invalid subsequence
 * becomes U+FFFD. */
Common::String utf8Lossy(const Bytes &b, bool *valid = nullptr) {
	Common::String s;
	bool ok = true;
	uint i = 0;
	const uint n = b.size();
	while (i < n) {
		byte c = b[i];
		if (c < 0x80) {
			s += (char)c;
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
		}
		uint j = 1;
		bool good = need > 0;
		if (good) {
			for (; j <= need; j++) {
				if (i + j >= n) {
					good = false;
					break;
				}
				byte d = b[i + j];
				byte l = j == 1 ? lo : 0x80, h = j == 1 ? hi : 0xbf;
				if (d < l || d > h) {
					good = false;
					break;
				}
			}
		}
		if (good) {
			for (uint k = 0; k <= need; k++)
				s += (char)b[i + k];
			i += need + 1;
		} else {
			ok = false;
			appendUtf8(s, 0xfffd);
			i += j;
		}
	}
	if (valid)
		*valid = ok;
	return s;
}

/** Rust `str::lines()`: lines split at '\n', a trailing '\r' stripped, no last empty line. */
Common::StringArray strLines(const Common::String &t) {
	Common::StringArray out;
	uint start = 0;
	const uint n = t.size();
	while (start < n) {
		uint e = start;
		while (e < n && t[e] != '\n')
			e++;
		Common::String l(t.c_str() + start, e - start);
		if (l.size() && l.lastChar() == '\r')
			l.deleteLastChar();
		out.push_back(l);
		start = e + 1;
	}
	return out;
}

Common::String hexOpt(const Opt<uint32> &v) {
	return v.isSome() ? Common::String::format("Some(%x)", *v) : Common::String("None");
}

Common::String pairsDebug(const Common::Array<U32Pair> &v) {
	Common::String s = "[";
	for (uint i = 0; i < v.size(); i++)
		s += Common::String::format("%s(%u, %u)", i ? ", " : "", v[i][0], v[i][1]);
	return s + "]";
}

Common::String idsDebug(const Common::Array<uint32> &v) {
	Common::String s = "[";
	for (uint i = 0; i < v.size(); i++)
		s += Common::String::format("%s%u", i ? ", " : "", v[i]);
	return s + "]";
}

/** Rust's `{:?}` of a WriteReport (the "saved" log line). */
Common::String reportDebug(const WriteReport &r) {
	Common::String app = "[";
	for (uint i = 0; i < r.appended.size(); i++)
		app += Common::String::format("%s\"%s\"", i ? ", " : "", r.appended[i].c_str());
	app += "]";
	return Common::String::format("WriteReport { missing_enabled: %s, missing_vars: %s, appended: %s, strings: %s, "
	                              "missing_strings: %s, added_enabled: %s }",
	                              pairsDebug(r.missingEnabled).c_str(), idsDebug(r.missingVars).c_str(), app.c_str(),
	                              pairsDebug(r.strings).c_str(), idsDebug(r.missingStrings).c_str(),
	                              pairsDebug(r.addedEnabled).c_str());
}

Common::String joinStrings(const Common::StringArray &v, const char *sep) {
	Common::String s;
	for (uint i = 0; i < v.size(); i++) {
		if (i)
			s += sep;
		s += v[i];
	}
	return s;
}

/** `n.unsigned_abs()` of an i32 */
uint32 unsignedAbs(int32 n) {
	return n < 0 ? (uint32)(-(int64)n) : (uint32)n;
}

Common::Path savePath(const Common::String &name) {
	return Common::Path(name, Common::Path::kNoSeparator);
}

} // End of anonymous namespace

// ---- save::Slots (on the savefile manager) ----

Slots Slots::open(const Common::String &dir) {
	Slots s;
	s.dir = dir;
	Common::SaveFileManager *sm = g_system->getSavefileManager();
	Common::InSaveFile *in = sm->openForLoading(dir + "slots.txt");
	if (in) {
		Bytes b;
		b.resize((uint)in->size());
		if (b.size())
			in->read(b.data(), b.size());
		bool ok = !in->err();
		delete in;
		bool valid = false;
		Common::String t = utf8Lossy(b, &valid);
		if (ok && valid) {
			Common::StringArray ls = strLines(t);
			for (uint i = 0; i < ls.size() && i < 3; i++)
				s.names[i] = trimUnicode(ls[i]);
		}
	}
	// FUN_00515dd0: a name without its file is cleared
	for (uint i = 0; i < 3; i++) {
		Common::String &n = s.names[i];
		if (!n.empty() && !sm->exists(s.dir + n + ".x"))
			n.clear();
	}
	return s;
}

Opt<Common::Path> Slots::path(uint slot) const {
	if (slot >= 3)
		return Opt<Common::Path>();
	const Common::String &n = names[slot];
	if (n.empty())
		return Opt<Common::Path>();
	return Opt<Common::Path>(savePath(dir + n + ".x"));
}

bool Slots::store(uint slot, const Common::String &name0, const Bytes &bytes, Common::Path &out, Common::String *err) {
	Common::String name = saveSanitize(name0);
	if (name.empty() || slot >= 3) {
		if (err)
			*err = "empty save name";
		return false;
	}
	Common::SaveFileManager *sm = g_system->getSavefileManager();
	Common::String file = dir + name + ".x";
	Common::OutSaveFile *f = sm->openForSaving(file, false);
	if (!f) {
		if (err)
			*err = Common::String::format("%s: cannot write", file.c_str());
		return false;
	}
	if (bytes.size())
		f->write(bytes.data(), bytes.size());
	f->finalize();
	bool ok = !f->err();
	delete f;
	if (!ok) {
		if (err)
			*err = Common::String::format("%s: write error", file.c_str());
		return false;
	}
	// FUN_00516ae0: a typed name that another slot holds is that slot's overwrite — the other slot keeps it too; the
	// port drops the duplicate so one file has one slot
	for (uint i = 0; i < 3; i++) {
		if (i != slot && names[i] == name)
			names[i].clear();
	}
	names[slot] = name;
	Common::String list = names[0] + "\n" + names[1] + "\n" + names[2] + "\n";
	Common::OutSaveFile *lf = sm->openForSaving(dir + "slots.txt", false);
	if (!lf) {
		if (err)
			*err = "slots.txt: cannot write";
		return false;
	}
	lf->write(list.c_str(), list.size());
	lf->finalize();
	ok = !lf->err();
	delete lf;
	if (!ok) {
		if (err)
			*err = "slots.txt: write error";
		return false;
	}
	out = savePath(file);
	return true;
}

// ---- free functions ----

Common::HashMap<uint32, Tup2<int16, int16> > iconAssetSizes(const Hdb &h, const MediaLib &lib) {
	Common::HashMap<uint32, Tup2<int16, int16> > out;
	PffCache pffs;
	for (uint32 cls = 0x47; cls <= 0x4b; cls++) {
		const Class *c = h.cls(cls);
		if (!c)
			continue;
		for (uint oi = 0; oi < c->objects.size(); oi++) {
			uint32 id = c->objects[oi].first;
			Opt<Record> r = h.read(cls, id);
			if (r.isNone())
				continue;
			Common::Array<uint32> list = h.listOf(Cls::ASSET_REF_LIST, r->u32("f30"));
			for (uint li = 0; li < list.size(); li++) {
				uint32 a = list[li];
				if (out.contains(a))
					continue;
				Opt<Clip> clip = lib.resolve(h, a);
				if (clip.isNone())
					continue;
				Opt<Tup2<uint, uint> > size;
				if (clip->ext() == "pff") {
					if (!pffs.contains(clip->file)) {
						Common::SharedPtr<Pff> p(new Pff());
						if (!Pff::open(clip->file, *p))
							p.reset();
						pffs[clip->file] = p;
					}
					const Common::SharedPtr<Pff> &p = pffs[clip->file];
					Picture pic;
					if (p && p->picture(clip->start, pic))
						size = tup(pic.width, pic.height);
				} else {
					MoviePlayer m;
					if (MoviePlayer::open(clip->file, m))
						size = tup(m.width, m.height);
				}
				if (size.isSome())
					out[a] = tup((int16)size->first, (int16)size->second);
			}
		}
	}
	return out;
}

Rules rules() {
	Rules r;
	r.h48PlayFirstEnabled = true;
	r.h53Background = true;
	return r;
}

Rules rulesHyp() {
	return Rules::all();
}

// ---- Session (front/mod.rs) ----

Session::Session(const Hdb &h, const Hdb &gam, const Common::Path &data) : Session(h, gam, data, rules()) {
}

Session::Session(const Hdb &h, const Hdb &gam, const Common::Path &data, const Rules &rules_)
	: r(h, gam, rules_), now(0), soundBudget(SOUND_CACHE_BYTES), _overlay(false), gameCursor(false), prefsSaved(false),
	  gameLang(kLangRu), dataLang(kLangRu), avDelay(0) {
	if (rules_.h150IconBars)
		r.assetSizes = iconAssetSizes(h, MediaLib(data));
	GameLang dl = XFiles::dataLang(h, data);
	lib = MediaLib(data);
	for (uint i = 0; i < C86_HOST_PREFS.size(); i++)
		hostPrefs.push_back(C86_HOST_PREFS[i]);
	gameLang = dl;
	dataLang = dl;
}

Session::Session(const Session &o) : r(o.r) {
	*this = o;
}

Session &Session::operator=(const Session &o) {
	if (this == &o)
		return *this;
	r = o.r;
	pressed = o.pressed;
	scrollHold = o.scrollHold;
	lib = o.lib;
	now = o.now;
	heads = o.heads;
	headOff = o.headOff;
	bg = o.bg;
	loops = o.loops;
	clips = o.clips;
	players.clear();
	pffs.clear();
	pffHeads = o.pffHeads;
	picAsEn = o.picAsEn;
	_langRelocs = o._langRelocs;
	pictures.clear();
	shotPictures.clear();
	sounds = o.sounds;
	soundOrder = o.soundOrder;
	soundBudget = o.soundBudget;
	log = o.log;
	mouse = o.mouse;
	_overlay = o._overlay;
	gameCursor = o.gameCursor;
	ui = o.ui;
	cursor = o.cursor;
	subs = o.subs;
	srts = o.srts;
	hostPrefs = o.hostPrefs;
	prefsSaved = o.prefsSaved;
	subPack = o.subPack;
	preview = o.preview;
	menu = o.menu;
	saves = o.saves;
	_template = o._template;
	loadReq = o.loadReq;
	intro = o.intro;
	rewindT0 = o.rewindT0;
	gameLang = o.gameLang;
	overlays = o.overlays;
	dataSource = o.dataSource;
	dataLang = o.dataLang;
	_slotLang = o._slotLang;
	avDelay = o.avDelay;
	alt = o.alt;
	ownedGams = o.ownedGams;
	return *this;
}

/** H1836: hand the session an English data set (EnData::open) — the only one laid over the game data (H2380: replaces
 * any given before); None also switches back to the game data's language. Ignored when the game data is English itself
 * (H2305) — H2374: when the data set is of the game data's own language. */
void Session::setEnData(const Common::SharedPtr<EnData> &en) {
	GameLang keep = gameLang;
	if (!en) {
		overlays.clear();
	} else {
		if (!langDataFits(*en))
			return;
		overlays.clear();
		overlays.push_back(en);
	}
	GameLang l = overlay(keep) ? keep : dataLang;
	setLang(l);
}

/** H2380: lay one more language's data set over the game data. Taken unless it is the game data's own language
 * (H2305) or a language already laid over (the first one stays). The game language is unchanged. */
bool Session::addLangData(const Common::SharedPtr<EnData> &en) {
	if (!langDataFits(*en))
		return false;
	for (uint i = 0; i < overlays.size(); i++) {
		if (overlays[i]->lang == en->lang) {
			log.push_back(Common::String::format("H2380: a %s data set is laid over already: %s is not used",
			                                     gameLangCode(en->lang), en->source.c_str()));
			return false;
		}
	}
	overlays.push_back(en);
	return true;
}

bool Session::langDataFits(const EnData &en) {
	if (dataLang == en.lang) {
		const char *l = en.lang == kLangEn ? "English" : gameLangCode(en.lang);
		log.push_back(Common::String::format("H2305: the game data is %s already: the %s data set is not used", l, l));
		return false;
	}
	return true;
}

/** H2380: the data set laid over for `lang` (None for the game data's own language or one without data) */
Common::SharedPtr<EnData> Session::overlay(GameLang lang) const {
	if (lang == dataLang)
		return Common::SharedPtr<EnData>();
	for (uint i = 0; i < overlays.size(); i++)
		if (overlays[i]->lang == lang)
			return overlays[i];
	return Common::SharedPtr<EnData>();
}

/** H1836 (port feature, the settings' "game language"): switch the voice-over and the game's own texts, live. Err
 * (language unchanged) for a language without a data set. The game data's own language (H2305) swaps nothing. */
bool Session::setLang(GameLang lang, Common::String *err) {
	Common::SharedPtr<Common::HashMap<uint32, Common::String> > strings;
	Common::SharedPtr<EnData> ov = overlay(lang);
	if (lang == dataLang) {
		// None
	} else if (ov) {
		strings = ov->strings;
	} else if (lang == kLangEn) {
		if (err)
			*err = "no English data set (xf --en-data DIR)";
		return false;
	} else {
		if (err)
			*err = Common::String::format("there is no %s data set (the game data is %s)", gameLangCode(lang),
			                              gameLangCode(dataLang));
		return false;
	}
	if (gameLang != lang) {
		log.push_back(Common::String::format("H1836: game language %s", gameLangCode(lang)));
		// H2374: the pictures decoded per asset / cursor come from the language's picture containers
		if (swapsPics(gameLang) || swapsPics(lang)) {
			pictures.clear();
			cursor.frames.clear();
		}
	}
	gameLang = lang;
	r.w.langStrings = strings;
	// H2390: scGameLanguage (SetLanguage) in the language of the pictures drawn — the HDB places the ING buttons by it
	Common::SharedPtr<EnData> po = overlay(picLang());
	r.w.layoutStrings = po ? po->strings : Common::SharedPtr<Common::HashMap<uint32, Common::String> >();
	// H2401: and the 2.05 HDB's own button moves for the French pictures over RU data
	r.w.langRelocs = mixesPics(gameLang) ? langRelocs() : Common::SharedPtr<LangRelocs>();
	if (r.w.setLanguage.isSome()) {
		Tup2<uint32, uint32> av = *r.w.setLanguage;
		r.w.setLanguageText(av.first, av.second);
	}
	return true;
}

bool Session::swapsPics(GameLang lang) const {
	return (swapsPictures(dataLang, lang) && overlay(lang)) || mixesPics(lang);
}

bool Session::mixesPics(GameLang lang) const {
	return dataLang == kLangRu && lang != kLangEn && swapsPictures(kLangEn, lang) && overlay(lang) && overlay(kLangEn);
}

Common::SharedPtr<LangRelocs> Session::langRelocs() {
	if (!_langRelocs) {
		Common::SharedPtr<EnData> o = overlay(gameLang);
		if (!o)
			return Common::SharedPtr<LangRelocs>();
		const Common::Path *pp = o->index.find("xfiles.hdb");
		if (!pp)
			return Common::SharedPtr<LangRelocs>();
		Common::Path p = *pp;
		Common::String e;
		Common::SharedPtr<Hdb> other = Hdb::open(p, &e);
		if (!other) {
			log.push_back(Common::String::format("H2401: %s: %s", p.toString().c_str(), e.c_str()));
			return Common::SharedPtr<LangRelocs>();
		}
		LangRelocs lr = LangRelocs::fromHdbs(*r.w.h, *other);
		log.push_back(Common::String::format("H2401: %u items moved by the laid-over HDB", (uint)lr.items.size()));
		_langRelocs = Common::SharedPtr<LangRelocs>(new LangRelocs(lr));
	}
	return _langRelocs;
}

GameLang Session::picLang() const {
	if (swapsPics(gameLang))
		return gameLang;
	return dataLang;
}

Common::Path Session::langFile(const Clip &c, GameLang lang) const {
	Common::SharedPtr<EnData> en = overlay(lang);
	if (en) {
		const Common::Path *p = en->index.langPath(c.name);
		if (p)
			return *p;
	}
	return c.file;
}

Common::Path Session::picFile(const Clip &c) {
	GameLang lang = gameLang;
	Common::SharedPtr<EnData> o = overlay(lang);
	const Common::Path *pp = o ? o->index.picPath(c.name) : nullptr;
	if (!pp)
		return c.file;
	Common::Path p = *pp;
	if (swapsPictures(dataLang, lang) || (mixesPics(lang) && picAsEnglish(c, p)))
		return p;
	return c.file;
}

bool Session::picAsEnglish(const Clip &c, const Common::Path &other) {
	Tup3<Common::Path, uint32, uint32> key(c.file, c.start, c.end);
	if (picAsEn.contains(key))
		return picAsEn[key];
	bool b = entriesAsEnglish(c, other).unwrapOr(false);
	picAsEn[key] = b;
	return b;
}

Opt<bool> Session::entriesAsEnglish(const Clip &c, const Common::Path &other) {
	Common::SharedPtr<EnData> eo = overlay(kLangEn);
	if (!eo)
		return Opt<bool>();
	const Common::Path *ep = eo->index.picPath(c.name);
	if (!ep)
		return Opt<bool>();
	Common::Path en = *ep;
	typedef Common::Array<Common::Pair<uint64, uint64> > Ranges;
	auto ranges = [this](const Common::Path &p) -> Opt<Ranges> {
		if (!pffHeads.contains(p)) {
			Ranges rr;
			pffHeads[p] = Pff::rangesOf(p, rr) ? Opt<Ranges>(rr) : Opt<Ranges>();
		}
		return pffHeads[p];
	};
	Opt<Ranges> enR = ranges(en);
	if (enR.isNone())
		return Opt<bool>();
	Opt<Ranges> otherR = ranges(other);
	if (otherR.isNone())
		return Opt<bool>();
	if (!pffs.contains(c.file)) {
		Common::SharedPtr<Pff> p(new Pff());
		if (!Pff::open(c.file, *p))
			p.reset();
		pffs[c.file] = p;
	}
	const Common::SharedPtr<Pff> own = pffs[c.file];
	if (!own)
		return Opt<bool>();
	if (own->len() != enR->size() || otherR->size() != enR->size() || own->isEmpty())
		return Opt<bool>(false);
	const uint hi = MIN<uint>(MAX(c.end, c.start), own->len() - 1);
	for (uint i = c.start; i <= hi; i++) {
		uint mlen = 0;
		const byte *mine = own->entry(i, mlen);
		if (!mine)
			return Opt<bool>();
		uint64 s = (*enR)[i].first, e = (*enR)[i].second;
		if (e - s == (uint64)mlen) {
			Bytes rb;
			if (!ioReadRange(en, s, mlen, rb))
				return Opt<bool>();
			if (rb.size() == mlen && (mlen == 0 || !memcmp(rb.data(), mine, mlen)))
				continue;
		}
		// H2402: an entry RU retouched (H1833: the preferences page with its CC line, a photo note's date) is the same
		// picture when its picFrame is the English and the French one's — the French one is drawn there too
		if (mlen < 10)
			return Opt<bool>();
		Bytes frame(mine + 2, 8);
		Bytes otherFrame;
		if (!ioReadRange(other, (*otherR)[i].first + 2, 8, otherFrame))
			return Opt<bool>();
		Bytes enFrame;
		if (!ioReadRange(en, s + 2, 8, enFrame))
			return Opt<bool>();
		if (enFrame != frame || otherFrame != frame)
			return Opt<bool>(false);
	}
	return Opt<bool>(true);
}

GameLang Session::fileLang(GameLang lang) const {
	if (overlay(lang))
		return lang;
	return dataLang;
}

GameLang Session::slotLang(uint32 a, uint64 t0) {
	if (_slotLang.size() > 256) {
		Common::Array<Tup3<uint32, uint64, bool> > slots = mediaSlots();
		Common::Array<Tup2<uint32, uint64> > live;
		for (uint i = 0; i < slots.size(); i++)
			live.push_back(tup(slots[i].first, slots[i].second));
		Common::Array<Tup2<uint32, uint64> > drop;
		for (Common::HashMap<Tup2<uint32, uint64>, GameLang, SlotKeyHash>::const_iterator it = _slotLang.begin();
		     it != _slotLang.end(); ++it)
			if (!contains(live, it->_key))
				drop.push_back(it->_key);
		for (uint i = 0; i < drop.size(); i++)
			_slotLang.erase(drop[i]);
	}
	GameLang l = gameLang;
	Tup2<uint32, uint64> k(a, t0);
	if (!_slotLang.contains(k))
		_slotLang[k] = l;
	return _slotLang[k];
}

void Session::reload(const Hdb &gam, bool load) {
	bool prefs = r.w.rules.c86NewGameHostPrefs;
	if (prefs)
		hostPrefs = r.w.prefValues();
	reloadCore(gam);
	if (load) {
		loadGame();
	} else {
		if (prefs)
			applyHostPrefs();
		r.newGame();
	}
}

void Session::loadGame() {
	if (r.w.rules.h2100LoadHostPrefs && r.w.rules.c86NewGameHostPrefs) {
		Common::Array<Tup2<uint32, int32> > p = hostPrefs;
		r.w.setPrefs(p);
	}
	r.loadGame();
}

void Session::saveHostPrefs() {
	if (r.w.rules.h2100LoadHostPrefs && r.w.rules.c86NewGameHostPrefs) {
		hostPrefs = r.w.prefValues();
		prefsSaved = true;
	}
}

void Session::applyHostPrefs() {
	if (r.w.rules.c86NewGameHostPrefs) {
		Common::Array<Tup2<uint32, int32> > p = hostPrefs;
		r.w.setPrefs(p);
	}
}

Common::StringArray Session::gameLangs() const {
	Common::StringArray v;
	v.push_back(gameLangCode(dataLang));
	for (uint i = 0; i < overlays.size(); i++) {
		const Common::SharedPtr<EnData> &o = overlays[i];
		Common::String code = gameLangCode(o->lang);
		if (o->lang != dataLang && !contains(v, code))
			v.push_back(code);
	}
	return v;
}

Common::Array<Tup2<Common::String, Common::String> > Session::gameLangLabels() const {
	Common::Array<Tup2<Common::String, Common::String> > out;
	Common::StringArray v = gameLangs();
	for (uint i = 0; i < v.size(); i++) {
		const Common::String &c = v[i];
		GameLang l = gameLangParse(c).unwrapOr(kLangRu);
		Common::SharedPtr<EnData> o = overlay(l);
		Common::String t = o ? o->label() : label(l, r.w.h->exe->build, dataSource);
		out.push_back(tup(c, t));
	}
	return out;
}

Opt<Common::String> Session::nextGameLang() const {
	Common::StringArray v = gameLangs();
	int p = indexOf(v, Common::String(gameLangCode(gameLang)));
	uint i = p < 0 ? 0 : (uint)p;
	if (v.size() > 1)
		return Opt<Common::String>(v[(i + 1) % v.size()]);
	return Opt<Common::String>();
}

bool Session::setGameLang(const Common::String &lang, Common::String *err) {
	Opt<GameLang> l = gameLangParse(lang);
	if (l.isSome() && contains(gameLangs(), Common::String(gameLangCode(*l))))
		return setLang(*l, err);
	if (err)
		*err = Common::String::format("%s: no data for it (languages here: %s)", lang.c_str(),
		                              joinStrings(gameLangs(), ", ").c_str());
	return false;
}

Common::StringArray Session::subLangs(const Common::StringArray &packs) const {
	Common::StringArray langs;
	switch (dataLang) {
	case kLangRu:
		langs.push_back("en");
		langs.push_back("ru");
		break;
	// H2375: French data as German (no French captions in its movies)
	case kLangDe:
	case kLangFr:
		langs.push_back("en");
		break;
	case kLangEn:
		break;
	}
	Common::StringArray offered;
	for (uint i = 0; i < langs.size(); i++)
		if (contains(packs, langs[i]))
			offered.push_back(langs[i]);
	Common::StringArray out;
	if (offered.empty()) {
		out.push_back("auto");
		return out;
	}
	out.push_back("auto");
	for (uint i = 0; i < offered.size(); i++)
		out.push_back(offered[i]);
	out.push_back("off");
	return out;
}

bool Session::noSubtitles(const Common::StringArray &packs) const {
	if (!(dataLang == kLangDe || dataLang == kLangFr) || overlay(kLangEn) || subPack)
		return false;
	Common::StringArray v = subLangs(packs);
	return v.size() == 1 && v[0] == "auto";
}

void Session::reloadCore(const Hdb &gam) {
	const Hdb *h = r.w.h;
	Rules rl = r.w.rules;
	Runner nr(*h, gam, rl);
	nr.uneval = r.uneval;
	nr.assetSizes = r.assetSizes;
	r.uneval.clear();
	r.assetSizes.clear();
	nr.w.liveRand = r.w.liveRand;             // H550
	nr.w.langStrings = r.w.langStrings;       // H1836
	nr.w.layoutStrings = r.w.layoutStrings;   // H2390
	nr.w.langRelocs = r.w.langRelocs;         // H2401
	r = nr;
	r.advance(now);
	heads.clear();
	headOff.clear();
	bg.reset();
	loops.clear();
	preview.reset();
	ui = UiState();
	MenuUi m;
	m.clockMs = menu.clockMs;
	m.seen = menu.seen;
	menu = m;
	loadReq.reset();
	intro.reset();
	rewindT0.reset();
	if (saves.isSome())
		r.w.saveNames = saves->names;
}

void Session::setSaves(const Slots &slots) {
	r.w.saveNames = slots.names;
	saves = slots;
}

SaveState Session::saveState(const SaveState &base) {
	SaveState st = r.saveState(base);
	// C130 / H1101: a photo without a thumbnail (taken in the port, or an older port save) gets its picture's 80×60
	// thumbnail (black when the picture cannot be read)
	for (uint i = 0; i < st.photos.size(); i++) {
		Photo &ph = st.photos[i];
		if (ph.thumb.empty()) {
			int16 rc[4];
			ph.rect(rc);
			Arr<int16, 4> ra = {rc[0], rc[1], rc[2], rc[3]};
			Opt<Tup2<uint32, Arr<int16, 4> > > frame(tup(ph.f68(), ra));
			Opt<Picture> pic = photoPicture(ph.picture(), frame);
			ph.thumb = Photo::thumbnail(pic.isSome() ? &*pic : nullptr);
		}
	}
	for (uint i = 0; i < st.players.size(); i++) {
		U32Row<3> &p = st.players[i];
		uint32 a = p[0];
		int li = -1;
		for (uint j = 0; j < loops.size(); j++)
			if (loops[j].first == a) {
				li = (int)j;
				break;
			}
		if (li >= 0) {
			uint64 t0 = loops[li].second;
			uint64 d = MAX<uint64>(duration(a), 1);
			p[2] = (uint32)((now - t0) % d);
			continue;
		}
		for (uint j = 0; j < heads.size(); j++)
			if (heads[j].first == a) {
				p[2] = (uint32)headT(a, heads[j].second);
				break;
			}
	}
	return st;
}

bool Session::saveBytes(Bytes &out, WriteReport &rep, Common::String *err) {
	const Hdb *gam = r.w.gam;
	if (gameStateId(*gam).isNone() && r.w.rules.h470SaveBuilder) {
		SaveState st = saveState(SaveState::fromGam(*gam));
		return saveBuild(*gam, st, out, rep, err);
	}
	Common::SharedPtr<Hdb> tpl;
	const Hdb *base;
	if (gameStateId(*gam).isSome()) {
		base = gam;
	} else {
		if (_template.isNone()) {
			if (err)
				*err = "no save of the original to use as a template (H401)";
			return false;
		}
		Common::Path p = *_template;
		tpl = Hdb::open(p, err);
		if (!tpl)
			return false;
		base = tpl.get();
	}
	SaveState st = saveState(SaveState::fromGam(*base));
	return saveWrite(*base, st, out, rep, err);
}

void Session::saveRequests() {
	// C311: the Options' "Return to main menu" wrote the Preferences to the host's (the original's registry)
	bool pw = r.w.prefsWritten;
	r.w.prefsWritten = false;
	if (pw)
		saveHostPrefs();
	Common::Array<Out> reqs = r.saveReq;
	r.saveReq.clear();
	for (uint i = 0; i < reqs.size(); i++) {
		const Out &req = reqs[i];
		if (req.tag == Out::kOutSaveGame) {
			Bytes bytes;
			WriteReport rep;
			Common::String e;
			Common::Path p;
			bool ok = saveBytes(bytes, rep, &e);
			if (ok) {
				if (saves.isNone()) {
					e = "no saves directory";
					ok = false;
				} else {
					ok = saves->store(req.slot, req.name, bytes, p, &e);
				}
			}
			if (ok) {
				log.push_back(Common::String::format("saved %s (%s)", p.toString().c_str(), reportDebug(rep).c_str()));
				saveHostPrefs();
				if (saves.isSome())
					r.w.saveNames = saves->names;
			} else {
				log.push_back(Common::String::format("save \"%s\" failed: %s", req.name.c_str(), e.c_str()));
			}
		} else if (req.tag == Out::kOutLoadGame) {
			loadReq = saves.isSome() ? saves->path(req.slot) : Opt<Common::Path>();
			if (loadReq.isNone())
				log.push_back(Common::String::format("load: slot %u has no file", (uint)req.slot));
		}
	}
}

Common::Array<Tup3<Common::String, uint, uint> > Session::cacheStats() const {
	Common::Array<Tup3<Common::String, uint, uint> > out;
	uint b = 0;
	for (PlayerCache::const_iterator it = players.begin(); it != players.end(); ++it)
		if (it->_value)
			b += it->_value->memBytes();
	out.push_back(tup(Common::String("players"), (uint)players.size(), b));
	b = 0;
	for (PffCache::const_iterator it = pffs.begin(); it != pffs.end(); ++it)
		if (it->_value)
			b += it->_value->memBytes();
	out.push_back(tup(Common::String("pffs"), (uint)pffs.size(), b));
	b = 0;
	for (Common::HashMap<uint32, Opt<Picture> >::const_iterator it = pictures.begin(); it != pictures.end(); ++it)
		if (it->_value.isSome())
			b += it->_value->rgb.size();
	out.push_back(tup(Common::String("pictures"), (uint)pictures.size(), b));
	b = 0;
	for (Common::HashMap<Common::Path, Common::SharedPtr<Pcm>, Common::Path::Hash>::const_iterator it = sounds.begin();
	     it != sounds.end(); ++it)
		if (it->_value)
			b += it->_value->samples.size() * 2;
	out.push_back(tup(Common::String("sounds"), (uint)sounds.size(), b));
	out.push_back(tup(Common::String("clips"), (uint)clips.size(), (uint)0));
	return out;
}

Opt<Clip> Session::clip(uint32 asset) {
	Opt<Clip> oc = baseClip(asset);
	if (oc.isNone())
		return oc;
	Clip c = *oc;
	// H1409: a line's f30 player runs on into the f34 range of the same movie file
	if (r.w.mediaTail.contains(asset)) {
		uint32 tail = r.w.mediaTail[asset];
		Opt<Clip> t = baseClip(tail);
		if (t.isSome() && t->file == c.file && c.end > c.start && t->end > c.end)
			c.end = t->end;
	}
	// H2374: a picture container of the game language (the EN DVD's French pictures over its English data)
	if (c.ext() == "pff")
		c.file = picFile(c);
	return Opt<Clip>(c);
}

Opt<Clip> Session::baseClip(uint32 asset) {
	if (!clips.contains(asset)) {
		Opt<Clip> c = lib.resolve(*r.w.h, asset);
		if (c.isNone())
			log.push_back(Common::String::format("asset 0x%x: no file found", asset));
		clips[asset] = c;
	}
	return clips[asset];
}

MoviePlayer *Session::player(const Common::Path &file) {
	if (!players.contains(file)) {
		if (players.size() > 12)
			players.clear();
		Common::SharedPtr<MoviePlayer> p(new MoviePlayer());
		Common::String e;
		if (!MoviePlayer::open(file, *p, &e)) {
			log.push_back(e);
			p.reset();
		}
		players[file] = p;
	}
	return players[file].get();
}

void Session::movieHotspotsOf(uint32 asset) {
	if (!r.w.rules.h1281MovieHotspots || r.movieHotspots.contains(asset))
		return;
	Common::Array<Hotspot> hs;
	Opt<Clip> c = clip(asset);
	if (c.isSome()) {
		Common::Array<Hotspot> all = lib.movieHotspots(c->name);
		hs = relativeToStart(all, c->start);
	}
	r.movieHotspots[asset] = hs;
}

uint64 Session::duration(uint32 asset) {
	Opt<Clip> oc = clip(asset);
	if (oc.isNone())
		return DEFAULT_MEDIA_MS;
	const Clip c = *oc;
	// H1561 (C270): a played still ends 3 s after its start — the player arms a 0xbb8 timer and its media end follows
	// +3.0 s (fo-220 0x7109 / 0x711b / 0x712b / 0x7158, fo-111 0xe2d)
	if (c.isStill())
		return STILL_MS;
	if (c.end > c.start)
		return (uint64)(c.end - c.start);
	MoviePlayer *p = player(c.file);
	if (p)
		return satSub64(p->durationMs(), (uint64)c.start);
	log.push_back(Common::String::format("asset 0x%x: length unknown, %llu ms assumed", asset,
	                                     (unsigned long long)DEFAULT_MEDIA_MS));
	return DEFAULT_MEDIA_MS;
}

uint64 Session::headT(uint32 a, uint64 t0) const {
	return satSub64(now, t0) + headOff.getValOrDefault(a, 0);
}

uint64 Session::pictureNow() const {
	return satSub64(now, avDelay);
}

Opt<Tup2<uint32, uint64> > Session::pictureHead() const {
	Opt<Tup2<uint32, uint64> > s = pictureHeadStart();
	if (s.isNone())
		return s;
	return Opt<Tup2<uint32, uint64> >(tup(s->first, headTShown(s->first, s->second)));
}

Opt<Tup2<uint32, uint64> > Session::pictureHeadStart() const {
	if (preview.isSome())
		return preview;
	Opt<uint32> p = r.playing();
	if (p.isNone())
		return Opt<Tup2<uint32, uint64> >();
	for (uint i = 0; i < heads.size(); i++)
		if (heads[i].first == *p)
			return Opt<Tup2<uint32, uint64> >(heads[i]);
	return Opt<Tup2<uint32, uint64> >();
}

uint64 Session::headTShown(uint32 a, uint64 t0) const {
	return satSub64(pictureNow(), t0) + headOff.getValOrDefault(a, 0);
}

void Session::tick(uint64 dt) {
	// H2067: the FPS counter's frame times; H2066: the state box (a MessageBox) holds the whole program
	if (alt.fps.isSome())
		alt.fps->push(dt);
	if (alt.msgbox.isSome())
		return;
	// H1660: the intro movies play in a loop of their own; the game's queue does not run (the virtual clock runs on,
	// so settling waits for the intro's end)
	if (intro.isSome()) {
		now += dt;
		introTick(dt);
		return;
	}
	// H404: while the menu shows, the game's clock stops (queued commands still run)
	menuTick(dt);
	// H2340: also under a screen the menu opened (Save / Load / Options / Help): the game stays paused
	if (r.gamePaused()) {
		r.run(100000);
		saveRequests();
		return;
	}
	// H1700 / H1703: the "Try again?" box's modal loop / the frozen game
	if (rewindTick(dt)) {
		saveRequests();
		return;
	}
	tickGame(dt);
	saveRequests();
}

void Session::tickGame(uint64 dt) {
	now += dt;
	scrollHoldTick();
	r.advance(now); // H59 timers
	for (uint iter = 0; iter < 64; iter++) {
		r.run(100000);
		Common::Array<uint32> started = r.started();
		retain(heads, [&](const Tup2<uint32, uint64> &h) { return contains(started, h.first); });
		{
			Common::Array<uint32> drop;
			for (Common::HashMap<uint32, uint64>::const_iterator it = headOff.begin(); it != headOff.end(); ++it)
				if (!contains(started, it->_key))
					drop.push_back(it->_key);
			for (uint i = 0; i < drop.size(); i++)
				headOff.erase(drop[i]);
		}
		for (uint i = 0; i < started.size(); i++) {
			uint32 a = started[i];
			bool have = false;
			for (uint j = 0; j < heads.size(); j++)
				if (heads[j].first == a) {
					have = true;
					break;
				}
			if (!have) {
				heads.push_back(tup(a, now));
				uint64 off = r.takeStartOffset(a); // H1601
				if (off > 0)
					headOff[a] = off;
			}
			movieHotspotsOf(a); // H1281
		}
		// the first started media whose time is up ends; then the queue runs again
		Opt<uint32> due;
		Common::Array<Tup2<uint32, uint64> > hs = heads;
		for (uint i = 0; i < hs.size(); i++) {
			uint32 a = hs[i].first;
			if (headT(a, hs[i].second) >= duration(a)) {
				due = a;
				break;
			}
		}
		if (due.isNone())
			break;
		uint32 a = *due;
		r.mediaEnded(a);
		retain(heads, [&](const Tup2<uint32, uint64> &h) { return h.first != a; });
		headOff.erase(a);
	}
	Opt<uint32> b = r.background;
	if (b.isSome())
		movieHotspotsOf(*b); // H1281: a View movie's hotspots (the goon Views)
	Opt<uint32> cur = bg.isSome() ? Opt<uint32>(bg->first) : Opt<uint32>();
	if (b != cur)
		bg = b.isSome() ? Opt<Tup2<uint32, uint64> >(tup(*b, now)) : Opt<Tup2<uint32, uint64> >();
	// H100: a looping player restarts at its media end (the clip loops from here on); stopped ones are dropped
	Common::Array<uint32> looping = r.looping();
	retain(loops, [&](const Tup2<uint32, uint64> &l) { return contains(looping, l.first); });
	for (uint i = 0; i < looping.size(); i++) {
		uint32 a = looping[i];
		bool have = false;
		for (uint j = 0; j < loops.size(); j++)
			if (loops[j].first == a) {
				have = true;
				break;
			}
		if (!have)
			loops.push_back(tup(a, now));
	}
}

bool Session::idle() const {
	return intro.isNone() &&
	       (r.gamePaused() || r.rewindBox || (r.pending() == 0 && (r.frozen || r.playing().isNone())));
}

Opt<Clickable> Session::hoverAt(int32 x, int32 y) {
	mouse = tup(x, y);
	if (r.menuOpen) {
		menuHover(x, y);
		return Opt<Clickable>();
	}
	if (r.rewindBox || r.frozen)
		return Opt<Clickable>(); // H1700: the modal box takes the pointer; H1703: the frozen objects get no Roll Into
	// H1812: a dragged thumb of the dialogue box follows the pointer while the button is down
	if (r.buttonDown && r.w.dboxDrag.isSome())
		r.w.dboxDragTo(x, y);
	Opt<Clickable> c = r.hoverAt(x, y); // H170: the inventory panel follows the point
	// H822: the original's main loop dispatches its queue between window messages — the Roll Into's commands run
	// before a click that follows the move
	r.run(100000);
	return c;
}

void Session::scrollHoldTick() {
	if (scrollHold.isNone())
		return;
	uint32 kind = scrollHold->first;
	uint64 next = scrollHold->second;
	if (!r.buttonDown) {
		scrollHold.reset();
		return;
	}
	// H1813: the arrow steps only while the pointer is still on it
	bool on = false;
	if (mouse.isSome()) {
		Opt<Clickable> c = r.hit(mouse->first, mouse->second);
		on = c.isSome() && c->kind == kind && c->cls == Cls::CONVERSATION_LIST;
	}
	while (next <= now) {
		if (on)
			r.w.dboxScrollStep(kind == KIND_SCROLL_UP ? kScrollLineUp : kScrollLineDown);
		next += SCROLL_REPEAT_MS;
	}
	scrollHold = tup(kind, next);
}

bool Session::wheel(int32 x, int32 y, int32 lines) {
	if (lines == 0 || r.menuOpen || r.rewindBox || r.frozen || intro.isSome())
		return false;
	Opt<DboxLayout> l = r.w.dboxLayout();
	if (l.isSome()) {
		int32 r0 = l->rect[0], r1 = l->rect[1], r2 = l->rect[2], r3 = l->rect[3];
		if (x >= r0 && x < r2 && y >= r1 && y < r3) {
			if (l->scroll.isNone())
				return false;
			uint32 n = unsignedAbs(lines);
			for (uint32 i = 0; i < n; i++)
				r.w.dboxScrollStep(lines < 0 ? kScrollLineUp : kScrollLineDown);
			return true;
		}
	}
	Opt<uint32> item = r.wheelItem(x, y, lines > 0);
	if (item.isNone())
		return false;
	uint32 n = unsignedAbs(lines);
	for (uint32 i = 0; i < n; i++) {
		r.click(*item);
		r.run(100000);
	}
	return true;
}

Opt<Clickable> Session::clickAt(int32 x, int32 y) {
	r.buttonDown = false; // a whole click (down + up at once): a stale press from a front ends here
	r.w.heldItem.reset();
	scrollHold.reset();
	r.w.dboxDrag.reset();
	return clickHit(x, y);
}

Opt<Clickable> Session::clickHit(int32 x, int32 y) {
	if (r.menuOpen) {
		menuClick(x, y);
		return Opt<Clickable>();
	}
	if (r.rewindBox) {
		rewindClick(x, y);
		return Opt<Clickable>();
	}
	if (r.frozen) {
		log.push_back(Common::String::format("H1703: click (%d,%d) on the frozen game (ignored)", x, y));
		return Opt<Clickable>();
	}
	Opt<Clickable> c = r.hit(x, y);
	if (c.isNone())
		return c;
	if (c->cls == Cls::CONVERSATION_LIST && c->kind == KIND_SCROLL_BAR)
		r.w.dboxBarPress(y); // H1812: page up / down or the thumb's drag
	else
		r.clickClickable(*c);
	return c;
}

Opt<Clickable> Session::pressAt(int32 x, int32 y) {
	if (r.menuOpen || r.rewindBox || r.frozen)
		return clickAt(x, y);
	r.buttonPress();
	Opt<Clickable> c = clickHit(x, y);
	if (c.isNone())
		r.buttonDown = false;
	pressed = c;
	// H1814: the app keeps the object the button-down hit, held until the button-up (IsIItemHeld, H184)
	r.w.heldItem = (c.isSome() && r.buttonDown) ? Opt<uint32>(c->owner) : Opt<uint32>();
	// H1813: a held arrow of the dialogue box repeats its step
	if (c.isSome() && c->cls == Cls::CONVERSATION_LIST && (c->kind == KIND_SCROLL_UP || c->kind == KIND_SCROLL_DOWN))
		scrollHold = tup(c->kind, now + SCROLL_REPEAT_FIRST_MS);
	else
		scrollHold.reset();
	return c;
}

void Session::releaseAt(Opt<Tup2<int32, int32> > at) {
	// the pressed owner keeps its place under the button (the original drags the icon along with the pointer; the
	// port's bar may re-place it once the other icons left)
	Opt<Clickable> p = pressed.take();
	r.w.heldItem.reset(); // H1814: the button-up clears the held object
	scrollHold.reset();
	r.w.dboxDrag.reset(); // H1812: the button-up ends the thumb's drag
	Opt<uint32> target;
	if (at.isSome()) {
		int32 x = at->first, y = at->second;
		bool in = false;
		if (p.isSome()) {
			int32 x1 = p->rect[0], y1 = p->rect[1], x2 = p->rect[2], y2 = p->rect[3];
			in = x >= x1 && x < x2 && y >= y1 && y < y2;
		}
		if (in) {
			target = p->owner;
		} else {
			Opt<Clickable> h = r.hit(x, y);
			if (h.isSome())
				target = h->owner;
		}
	}
	r.buttonRelease(target);
}

Opt<Picture> Session::frame(const Clip &clip, uint64 t, bool looped, GameLang lang) {
	Common::Path file = langFile(clip, lang);
	MoviePlayer *p = player(file);
	if (!p)
		return Opt<Picture>();
	if (!p->hasVideo())
		return Opt<Picture>();
	uint64 mt = movieTime(clip, t, looped, p->durationMs());
	bool shown = false;
	Common::String e;
	if (!p->seek(mt, shown, &e)) {
		log.push_back(Common::String::format("%s: %s", clip.name.c_str(), e.c_str()));
		return Opt<Picture>();
	}
	if (!shown)
		return Opt<Picture>();
	Picture pic;
	pic.width = p->width;
	pic.height = p->height;
	pic.rgb = p->rgb;
	return Opt<Picture>(pic);
}

void Session::playPreview(uint32 asset) {
	preview = tup(asset, now);
}

Common::Array<Tup3<uint32, uint64, bool> > Session::mediaSlots() const {
	Common::Array<Tup3<uint32, uint64, bool> > all, v;
	if (preview.isSome())
		all.push_back(tup(preview->first, preview->second, false));
	for (uint i = 0; i < heads.size(); i++)
		all.push_back(tup(heads[i].first, heads[i].second, false));
	for (uint i = 0; i < loops.size(); i++)
		all.push_back(tup(loops[i].first, loops[i].second, true));
	if (bg.isSome())
		all.push_back(tup(bg->first, bg->second, true));
	for (uint i = 0; i < all.size(); i++) {
		bool dup = false;
		for (uint j = 0; j < v.size(); j++)
			if (v[j].first == all[i].first) {
				dup = true;
				break;
			}
		if (!dup)
			v.push_back(all[i]);
	}
	return v;
}

Opt<Common::Array<Cue> > Session::srtCues(const Clip &clip) {
	if (subs.isNone())
		return Opt<Common::Array<Cue> >();
	Common::String rel;
	const char *dot = strrchr(clip.name.c_str(), '.');
	if (dot)
		rel = Common::String(clip.name.c_str(), dot) + ".srt";
	else
		rel = clip.name + ".srt";
	const Common::Path *pp = subs->find(rel);
	if (!pp)
		return Opt<Common::Array<Cue> >();
	Common::Path path = *pp;
	if (!srts.contains(path)) {
		Bytes b;
		Common::String e;
		Opt<Common::Array<Cue> > cues;
		if (ioRead(path, b, &e))
			cues = parseSrt(utf8Lossy(b));
		else
			log.push_back(Common::String::format("%s: %s", path.toString().c_str(), e.c_str()));
		srts[path] = cues;
	}
	return srts[path];
}

Common::Array<Caption> Session::captions() {
	Common::Array<Caption> out;
	if (!r.w.closedCaptioning())
		return out;
	Common::Array<Tup3<uint32, uint64, bool> > slots = mediaSlots();
	for (uint si = 0; si < slots.size(); si++) {
		uint32 a = slots[si].first;
		uint64 t0 = slots[si].second;
		bool looped = slots[si].third;
		Opt<Clip> oc = clip(a);
		if (oc.isNone())
			continue;
		const Clip c = *oc;
		if (c.ext() == "pff")
			continue;
		uint64 t = looped ? satSub64(pictureNow(), t0) : headTShown(a, t0);
		MoviePlayer *mp = player(c.file);
		if (!mp)
			continue;
		uint64 dur = mp->durationMs();
		uint64 mt = movieTime(c, t, looped, dur);
		Opt<Common::Array<Cue> > cues = srtCues(c);
		if (cues.isSome()) {
			Opt<Common::String> text = cueAt(*cues, mt);
			if (text.isSome())
				out.push_back(userCaption(*text));
			continue;
		}
		// H955: the subtitle pack's cues replace the movie's own text tracks
		const Common::Array<Cue> *pc = subPack ? subPack->cues(c.file) : nullptr;
		if (pc) {
			Opt<Common::String> text = cueAt(*pc, mt);
			if (text.isSome())
				out.push_back(userCaption(*text));
			continue;
		}
		const Common::Path *altFile = subs.isSome() ? subs->find(c.name) : nullptr;
		Common::Path file = altFile ? *altFile : c.file;
		MoviePlayer *p = player(file);
		if (p) {
			Common::Array<Caption> cs = p->captionsAt(mt);
			for (uint i = 0; i < cs.size(); i++)
				out.push_back(cs[i]);
		}
	}
	return out;
}

Opt<Picture> Session::photoPicture(uint32 asset, Opt<Tup2<uint32, Arr<int16, 4> > > frame) {
	const Picture *pp = picture(asset);
	if (pp)
		return Opt<Picture>(*pp);
	if (frame.isNone())
		return Opt<Picture>();
	uint32 f68 = frame->first;
	Arr<int16, 4> rc = frame->second;
	Tup3<uint32, uint32, Arr<int16, 4> > key(asset, f68, rc);
	if (!shotPictures.contains(key)) {
		Opt<Picture> pic;
		Opt<Clip> c = clip(asset);
		if (c.isSome() && c->ext() != "pff") {
			MoviePlayer m;
			if (MoviePlayer::open(c->file, m)) {
				uint64 len = c->end > c->start ? (uint64)(c->end - c->start) : m.durationMs();
				uint64 t = (uint64)c->start + ((uint64)f68 * 1000 / 600) % MAX<uint64>(len, 1);
				bool shown = false;
				if (m.seek(t, shown)) {
					uint x0 = (uint)MAX<int16>(rc[0], 0), y0 = (uint)MAX<int16>(rc[1], 0);
					uint x1 = (uint)MAX<int16>(rc[2], 0), y1 = (uint)MAX<int16>(rc[3], 0);
					uint w = MIN(x1, m.width), h = MIN(y1, m.height);
					w = w > x0 ? w - x0 : 0;
					h = h > y0 ? h - y0 : 0;
					if (w != 0 && h != 0) {
						Picture out;
						out.width = w;
						out.height = h;
						out.rgb.reserve(w * h * 3);
						for (uint y = y0; y < y0 + h; y++) {
							uint o = (y * m.width + x0) * 3;
							for (uint k = 0; k < w * 3; k++)
								out.rgb.push_back(m.rgb[o + k]);
						}
						pic = out;
					}
				}
			}
		}
		shotPictures[key] = pic;
	}
	return shotPictures[key];
}

const Picture *Session::picture(uint32 asset) {
	if (!pictures.contains(asset)) {
		Opt<Picture> pic;
		Opt<Clip> c = clip(asset);
		if (c.isSome() && c->ext() == "pff") {
			if (!pffs.contains(c->file)) {
				Common::SharedPtr<Pff> p(new Pff());
				if (!Pff::open(c->file, *p))
					p.reset();
				pffs[c->file] = p;
			}
			const Common::SharedPtr<Pff> pff = pffs[c->file];
			if (pff) {
				Picture out;
				Common::String e;
				if (pff->picture(c->start, out, &e))
					pic = out;
				else
					log.push_back(Common::String::format("asset 0x%x (%s #%u): %s", asset, c->name.c_str(), c->start,
					                                     e.c_str()));
			} else {
				log.push_back(Common::String::format("asset 0x%x: %s unreadable", asset, c->name.c_str()));
			}
		}
		pictures[asset] = pic;
	}
	Opt<Picture> &p = pictures[asset];
	return p.isSome() ? &*p : nullptr;
}

Common::Array<Tup3<int32, int32, uint32> > Session::regionPictures() {
	Common::Array<RegionPicture> v = regionPicturesOf();
	Common::Array<Tup3<int32, int32, uint32> > out;
	for (uint i = 0; i < v.size(); i++)
		out.push_back(tup(v[i].x, v[i].y, v[i].asset));
	return out;
}

Common::Array<RegionPicture> Session::regionPicturesOf() {
	const Hdb *h = r.w.h;
	Common::Array<RegionPicture> out;
	Common::Array<Clickable> cs = r.clickables();
	for (int i = (int)cs.size() - 1; i >= 0; i--) {
		const Clickable c = cs[i];
		if (c.cls != Cls::INTERFACE_ITEM && c.cls != Cls::EXPLORABLE)
			continue;
		Opt<Record> rec = h->read(c.cls, c.owner);
		uint32 list = rec.isSome() ? rec->u32("f44") : 0;
		Common::Array<uint32> as = h->listOf(Cls::ASSET_REF_LIST, list);
		for (uint j = 0; j < as.size(); j++) {
			uint32 a = as[j];
			if (contains(r.active, a) && picture(a)) {
				// H578: a caret item is drawn where its field's text ends; H792: blinking
				Tup2<int32, int32> xy = r.w.pcItemPos(c.owner).unwrapOr(tup((int32)c.rect[0], (int32)c.rect[1]));
				uint32 ca = caretAsset(*this, c.owner, a);
				out.push_back(RegionPicture(xy.first, xy.second, ca, c.cls));
			}
		}
	}
	return out;
}

Common::SharedPtr<Pcm> Session::sound(uint32 asset) {
	GameLang l = gameLang;
	return soundIn(asset, l);
}

Common::SharedPtr<Pcm> Session::soundIn(uint32 asset, GameLang lang) {
	Opt<Clip> oc = clip(asset);
	if (oc.isNone())
		return Common::SharedPtr<Pcm>();
	Clip c = *oc;
	if (c.ext() == "pff")
		return Common::SharedPtr<Pcm>();
	c.file = langFile(c, lang);
	if (!sounds.contains(c.file)) {
		Common::SharedPtr<Pcm> p(new Pcm());
		Common::String e;
		if (!XFiles::sound(c.file, *p, &e)) {
			if (!e.hasSuffix("no sound track"))
				log.push_back(e);
			p.reset();
		}
		if (p)
			soundOrder.push_back(c.file);
		sounds[c.file] = p;
		trimSounds(c.file);
	}
	return sounds[c.file];
}

void Session::trimSounds(const Common::Path &keep) {
	typedef Common::HashMap<Common::Path, Common::SharedPtr<Pcm>, Common::Path::Hash> SoundMap;
	uint total = 0;
	for (SoundMap::const_iterator it = sounds.begin(); it != sounds.end(); ++it)
		total += it->_value ? it->_value->samples.size() * 2 : 0;
	const uint n = soundOrder.size();
	for (uint i = 0; i < n; i++) {
		if (total <= soundBudget)
			break;
		if (soundOrder.empty())
			break;
		Common::Path f = soundOrder.front();
		soundOrder.remove_at(0);
		bool held = false;
		SoundMap::const_iterator it = sounds.find(f);
		if (it != sounds.end() && it->_value)
			held = it->_value.refCount() > 1;
		if (f == keep || held) {
			soundOrder.push_back(f);
			continue;
		}
		it = sounds.find(f);
		if (it != sounds.end()) {
			total -= it->_value ? it->_value->samples.size() * 2 : 0;
			sounds.erase(f);
		}
	}
}

Common::Array<AudioCue> Session::audioCues() {
	if (intro.isSome())
		return introAudio();
	if (r.menuOpen)
		return menuAudio();
	Common::Array<AudioCue> out;
	// H2340: under a screen the menu opened the game's players stand still too (the menu's own sound there: not
	// modelled)
	if (r.rewindBox || r.frozen || alt.msgbox.isSome() || r.menuScreenUp())
		return out; // H1700 / H1703: the players stand still (not traced: what the original's sound does)
	// H320: a View background is not a media player (no player state switch in any trace) — no sound; H520: except a
	// whole movie file (empty range, not a still), which runs as a movie with its sound track
	const Rules rl = r.w.rules;
	auto wholeMovie = [](const Clip &c) { return !c.isStill() && c.end <= c.start && c.ext() != "pff"; };
	Opt<Tup2<uint32, uint64> > bgs = bg;
	if (bg.isSome() && rl.h320BackgroundSilent) {
		bool keep = false;
		if (rl.h520WholeMovieBackgroundSound) {
			Opt<Clip> c = clip(bg->first);
			keep = c.isSome() && wholeMovie(*c);
		}
		bgs = keep ? bg : Opt<Tup2<uint32, uint64> >();
	}
	Common::Array<Tup2<Opt<Tup2<uint32, uint64> >, bool> > slots;
	for (uint i = 0; i < heads.size(); i++)
		slots.push_back(tup(Opt<Tup2<uint32, uint64> >(heads[i]), false));
	slots.push_back(tup(bgs, true));
	for (uint i = 0; i < loops.size(); i++)
		slots.push_back(tup(Opt<Tup2<uint32, uint64> >(loops[i]), true));
	for (uint si = 0; si < slots.size(); si++) {
		const Opt<Tup2<uint32, uint64> > slot = slots[si].first;
		bool looped = slots[si].second;
		if (slot.isNone())
			continue;
		uint32 a = slot->first;
		uint64 t0 = slot->second;
		Opt<Clip> oc = clip(a);
		if (oc.isNone() || oc->isStill())
			continue;
		const Clip c = *oc;
		GameLang l = slotLang(a, t0);
		Common::SharedPtr<Pcm> pcm = soundIn(a, l);
		if (!pcm)
			continue;
		uint64 rate = (uint64)pcm->rate;
		auto ms = [rate](uint64 t) { return (uint)(t * rate / 1000); };
		uint total = pcm->frames();
		uint start = MIN(ms((uint64)c.start), total);
		uint end = c.end > c.start ? MIN(ms((uint64)c.end), total) : total;
		if (end <= start)
			continue;
		uint t = ms(looped ? now - t0 : headT(a, t0));
		uint pos = looped ? start + t % (end - start) : start + t;
		if (pos >= end)
			continue;
		AudioCue cue;
		cue.asset = a;
		cue.pcm = pcm;
		cue.pos = pos;
		cue.start = start;
		cue.end = end;
		cue.looped = looped;
		out.push_back(cue);
	}
	return out;
}

Bytes Session::render() {
	Bytes fb = renderGame();
	altDraw(*this, fb);
	return fb;
}

Bytes Session::renderGame() {
	ui.frame += 1;
	if (intro.isSome())
		return renderIntro();
	if (r.menuOpen)
		return renderMenu();
	if (r.rewindBox)
		return renderRewind();
	Bytes fb;
	fb.resize(SCREEN_W * SCREEN_H * 3);
	memset(fb.data(), 0, fb.size());
	const Arr<byte, 3> plain = {40, 40, 48};
	// movie area: playing video, else background, else a plain fill
	Opt<Picture> shown;
	Opt<Tup2<uint32, uint64> > ph = pictureHead();
	if (ph.isSome()) {
		uint32 a = ph->first;
		uint64 t = ph->second;
		Opt<Clip> c = clip(a);
		if (c.isSome()) {
			Opt<Tup2<uint32, uint64> > hs = pictureHeadStart();
			uint64 t0 = hs.isSome() ? hs->second : 0;
			GameLang l = slotLang(a, t0);
			shown = frame(*c, t, false, l);
		}
	}
	// H100: a looping player's video (no media at the head), looped
	Common::Array<Tup2<uint32, uint64> > ls = loops;
	for (uint i = 0; i < ls.size(); i++) {
		if (shown.isSome())
			break;
		uint32 a = ls[i].first;
		uint64 t0 = ls[i].second;
		Opt<Clip> c = clip(a);
		if (c.isSome()) {
			GameLang l = slotLang(a, t0);
			shown = frame(*c, satSub64(pictureNow(), t0), true, l);
		}
	}
	if (shown.isNone() && bg.isSome()) {
		uint32 a = bg->first;
		uint64 t0 = bg->second;
		Opt<Clip> c = clip(a);
		if (c.isSome()) {
			uint64 t = satSub64(pictureNow(), t0);
			GameLang l = slotLang(a, t0);
			shown = frame(*c, t, true, l);
		}
	}
	if (shown.isSome()) {
		const Picture &px = *shown;
		// a movie of another size than 600×240 (XV/56003.xmv 140×144, XG/24465.xmv 80×60, XV/19666.xmv 600×400): its
		// top-left part inside the movie area, the rest of the area the plain fill (robustness: where the original
		// places such a movie is not decoded)
		uint w = px.width;
		uint h = px.width * 3 != 0 ? MIN<uint>(px.rgb.size() / (px.width * 3), px.height) : 0;
		if (!(w == FRAME_W && h == FRAME_H))
			fill(fb, MOVIE_X, MOVIE_Y, MOVIE_X + (int32)FRAME_W, MOVIE_Y + (int32)FRAME_H, plain);
		uint cw = MIN(w, FRAME_W), ch = MIN(h, FRAME_H);
		for (uint y = 0; y < ch; y++) {
			uint s = y * w * 3;
			uint d = ((MOVIE_Y + y) * SCREEN_W + MOVIE_X) * 3;
			if (cw)
				memcpy(&fb[d], &px.rgb[s], cw * 3);
		}
	} else {
		fill(fb, MOVIE_X, MOVIE_Y, MOVIE_X + (int32)FRAME_W, MOVIE_Y + (int32)FRAME_H, plain);
	}
	// H620: under a dimming layout the scene is darkened (pda.cpp, which keeps H500's box layer order)
	if (!composeDimmed(*this, fb)) {
		// HYPOTHESIS H500 (display): the dialogue box lies over the View's pictures (Explorables) and under the shown
		// layouts' items — a document layout shown at the end of an answer covers the box (fo-054 429.42, fo-067 65.47)
		bool under = r.w.rules.h500LayoutsOverDbox;
		Common::Array<RegionPicture> pics = regionPicturesOf();
		// H1040–H1043: with a tint / goggles / beam the View's own pictures go first, then the band is lit, then the
		// layouts' items (InterfaceItems) lie over it
		Lighting lit = lighting();
		bool lighting_ = lit.tint.isSome() || lit.nightVision || lit.beam.isSome() || lit.binoc.isSome();
		auto blitCached = [&](const RegionPicture &rp) {
			Common::HashMap<uint32, Opt<Picture> >::const_iterator it = pictures.find(rp.asset);
			if (it != pictures.end() && it->_value.isSome())
				blit(fb, rp.x, rp.y, *it->_value);
		};
		for (uint i = 0; i < pics.size(); i++) {
			if ((under || lighting_) && pics[i].cls == Cls::INTERFACE_ITEM)
				continue;
			blitCached(pics[i]);
		}
		Opt<Bytes> untinted;
		if (lighting_) {
			if (lit.tint.isSome()) {
				if (lit.beam.isSome() && lit.beam->dark)
					untinted = bandCopy(fb);
				tintBand(fb, *lit.tint);
			}
			if (lit.nightVision) {
				const Picture *p = picture(NIGHT_VISION_HUD);
				if (p)
					blit(fb, MOVIE_X, MOVIE_Y, *p);
			}
			if (!under) {
				for (uint i = 0; i < pics.size(); i++)
					if (pics[i].cls == Cls::INTERFACE_ITEM)
						blitCached(pics[i]);
			}
		}
		if (under) {
			drawDboxLayer(*this, fb);
			for (uint i = 0; i < pics.size(); i++) {
				if (pics[i].cls != Cls::INTERFACE_ITEM)
					continue;
				blitCached(pics[i]);
			}
		}
		// C-BX3: the beam lies over the View band's whole content (the dialogue box too)
		if (lit.beam.isSome()) {
			const Picture *pp = picture(FLASHLIGHT_MASK);
			if (pp) {
				Picture p = *pp;
				drawBeam(fb, *lit.beam, p, untinted.isSome() ? &*untinted : nullptr);
			}
		}
		// H1772 / H1773: the binoculars' mask and the camera's viewfinder, over a playing video too (fo-127 k14)
		if (lit.binoc.isSome()) {
			const Picture *pp = picture(BINOCULAR_MASK);
			if (pp) {
				Picture p = *pp;
				drawBinoc(fb, *lit.binoc, p);
			}
		}
		if (lit.viewfinder.isSome()) {
			const Picture *pp = picture(VIEWFINDER);
			if (pp) {
				Picture p = *pp;
				drawViewfinder(fb, lit.viewfinder->first, lit.viewfinder->second, p);
			}
		}
		uiDraw(*this, fb);
	}
	if (_overlay) {
		Opt<uint32> hover;
		if (mouse.isSome()) {
			Opt<Clickable> hc = r.hit(mouse->first, mouse->second);
			if (hc.isSome())
				hover = hc->owner;
		}
		Common::Array<Clickable> cs = r.clickables();
		for (uint i = 0; i < cs.size(); i++) {
			const Clickable &c = cs[i];
			Arr<byte, 3> col;
			if (c.cls == 0x33 && c.kind == 0x11c)
				col = {80, 160, 255};
			else if (c.cls == 0x33 && c.kind == 0x11d)
				col = {255, 160, 60};
			else if (c.cls == 0x33 && c.kind == 0x11e)
				col = {80, 230, 120};
			else if (c.cls == 0x33)
				col = {230, 230, 80};
			else
				col = {230, 90, 230};
			int32 x1 = c.rect[0], y1 = c.rect[1], x2 = c.rect[2], y2 = c.rect[3];
			rect(fb, x1, y1, x2 - 1, y2 - 1, col);
			if (hover == Opt<uint32>(c.owner))
				rect(fb, x1 + 1, y1 + 1, x2 - 2, y2 - 2, col);
			fontText(fb, x1 + 3, y1 + 3, Common::String::format("%x", c.owner), col);
		}
		Common::String view = r.w.view.isSome() ? Common::String::format("%x", *r.w.view) : Common::String("-");
		Opt<uint32> pl = r.playing();
		Common::String play = pl.isSome() ? Common::String::format("%x", *pl) : Common::String("-");
		Common::String bgs = r.background.isSome() ? Common::String::format("%x", *r.background) : Common::String("-");
		fontText(fb, 4, 4,
		         Common::String::format("VIEW %s  BG %s  MEDIA %s  Q %u  T %llu", view.c_str(), bgs.c_str(), play.c_str(),
		                                (uint)r.pending(), (unsigned long long)(now / 1000)),
		         Arr<byte, 3>{200, 200, 200});
	}
	return fb;
}

uint64 movieTime(const Clip &clip, uint64 t, bool looped, uint64 dur) {
	uint64 mt;
	if (clip.isStill()) {
		mt = (uint64)clip.start;
	} else if (clip.end > clip.start) {
		uint64 len = (uint64)(clip.end - clip.start);
		mt = (uint64)clip.start + (looped ? t % MAX<uint64>(len, 1) : MIN(t, len));
	} else {
		mt = t;
	}
	uint64 d = MAX<uint64>(dur, 1);
	if (looped && clip.end <= clip.start && !clip.isStill())
		return mt % d;
	return MIN(mt, d - 1);
}

Caption userCaption(const Common::String &text) {
	int32 n = (int32)MAX<uint>(strLines(text).size(), 1);
	int32 top = (int32)FRAME_H - 16 * (n - 1);
	Caption c;
	c.text = text;
	c.track[0] = 0;
	c.track[1] = top;
	c.track[2] = (int32)FRAME_W;
	c.track[3] = (int32)FRAME_H + 20;
	c.textBox[0] = 2;
	c.textBox[1] = top + 2;
	c.textBox[2] = (int32)FRAME_W - 2;
	c.textBox[3] = (int32)FRAME_H + 18;
	c.justify = 1;
	c.fg[0] = c.fg[1] = c.fg[2] = 255;
	c.bg[0] = c.bg[1] = c.bg[2] = 0;
	c.keyed = false;
	c.ascent = 12;
	c.lineH = 16;
	c.size = 12;
	c.layer = 0;
	return c;
}

void fill(Bytes &fb, int32 x1, int32 y1, int32 x2, int32 y2, Arr<byte, 3> c) {
	for (int32 y = MAX<int32>(y1, 0); y < MIN<int32>(y2, SCREEN_H); y++) {
		for (int32 x = MAX<int32>(x1, 0); x < MIN<int32>(x2, SCREEN_W); x++) {
			uint o = ((uint)y * SCREEN_W + (uint)x) * 3;
			fb[o] = c[0];
			fb[o + 1] = c[1];
			fb[o + 2] = c[2];
		}
	}
}

Arr<byte, 3> alphaPx(Arr<byte, 3> src, Arr<byte, 3> dst, byte a) {
	uint32 aa = a;
	Arr<byte, 3> out;
	for (uint i = 0; i < 3; i++)
		out[i] = (byte)(((uint32)src[i] * aa + (uint32)dst[i] * (256 - aa)) >> 8);
	return out;
}

void blit(Bytes &fb, int32 x, int32 y, const Picture &p) {
	if (p.alpha.isSome()) {
		const Bytes &al = *p.alpha;
		blitFn(fb, x, y, p, [&](int32 px, int32 py, Arr<byte, 3> src, Arr<byte, 3> dst) -> Opt<Arr<byte, 3> > {
			byte a = al[(uint)py * p.width + (uint)px];
			if (src == KEY)
				return Opt<Arr<byte, 3> >();
			if (a == 255)
				return Opt<Arr<byte, 3> >(src);
			if (a == 0)
				return Opt<Arr<byte, 3> >();
			return Opt<Arr<byte, 3> >(alphaPx(src, dst, a));
		});
		return;
	}
	blitKey(fb, x, y, p);
}

void blitKey(Bytes &fb, int32 x, int32 y, const Picture &p) {
	for (uint py = 0; py < p.height; py++) {
		int32 sy = y + (int32)py;
		if (sy < 0 || sy >= SCREEN_H)
			continue;
		for (uint px = 0; px < p.width; px++) {
			int32 sx = x + (int32)px;
			if (sx < 0 || sx >= SCREEN_W)
				continue;
			uint s = (py * p.width + px) * 3, d = ((uint)sy * SCREEN_W + (uint)sx) * 3;
			if (!(p.rgb[s] == KEY[0] && p.rgb[s + 1] == KEY[1] && p.rgb[s + 2] == KEY[2])) {
				fb[d] = p.rgb[s];
				fb[d + 1] = p.rgb[s + 1];
				fb[d + 2] = p.rgb[s + 2];
			}
		}
	}
}

void blitFn(Bytes &fb, int32 x, int32 y, const Picture &p,
            FnRef<Opt<Arr<byte, 3> >(int32, int32, Arr<byte, 3>, Arr<byte, 3>)> f) {
	for (uint py = 0; py < p.height; py++) {
		int32 sy = y + (int32)py;
		if (sy < 0 || sy >= SCREEN_H)
			continue;
		for (uint px = 0; px < p.width; px++) {
			int32 sx = x + (int32)px;
			if (sx < 0 || sx >= SCREEN_W)
				continue;
			uint s = (py * p.width + px) * 3, d = ((uint)sy * SCREEN_W + (uint)sx) * 3;
			Arr<byte, 3> src = {p.rgb[s], p.rgb[s + 1], p.rgb[s + 2]};
			Arr<byte, 3> dst = {fb[d], fb[d + 1], fb[d + 2]};
			Opt<Arr<byte, 3> > c = f((int32)px, (int32)py, src, dst);
			if (c.isSome()) {
				fb[d] = (*c)[0];
				fb[d + 1] = (*c)[1];
				fb[d + 2] = (*c)[2];
			}
		}
	}
}

void rect(Bytes &fb, int32 x1, int32 y1, int32 x2, int32 y2, Arr<byte, 3> c) {
	fill(fb, x1, y1, x2 + 1, y1 + 1, c);
	fill(fb, x1, y2, x2 + 1, y2 + 1, c);
	fill(fb, x1, y1, x1 + 1, y2 + 1, c);
	fill(fb, x2, y1, x2 + 1, y2 + 1, c);
}

bool writePpm(Common::WriteStream &out, Slice<byte> fb) {
	Common::String head = Common::String::format("P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
	if (out.write(head.c_str(), head.size()) != head.size())
		return false;
	if (fb.size() && out.write(fb.begin(), fb.size()) != fb.size())
		return false;
	return out.flush() && !out.err();
}

void settle(Session &s, uint64 dt, uint64 maxMs) {
	uint64 t0 = s.now;
	s.tick(0);
	while (!s.idle() && s.now - t0 < maxMs)
		s.tick(dt);
}

void settleTimers(Session &s, uint64 dt, uint64 maxMs) {
	uint64 t0 = s.now;
	s.tick(0);
	// the menu stops the game's clock (H404): its timers wait
	while ((!s.idle() || (!s.r.gamePaused() && s.r.oneShotTimers() > 0)) && s.now - t0 < maxMs)
		s.tick(dt);
}

SmokeResult smoke(Session &s, Slice<SmokeStep> steps, const Common::Path *dump) {
	SmokeResult res;
	auto shot = [&](const Common::String &name) {
		if (dump) {
			Bytes fb = s.render();
			Common::Path p = dump->join(name);
			Common::DumpFile f;
			if (f.open(p)) {
				bool ok = writePpm(f, fb);
				f.close();
				if (ok)
					res.frames.push_back(p);
			}
		}
	};
	s.r.newGame();
	settle(s, 100, 600000);
	shot("00-start.ppm");
	for (uint i = 0; i < steps.size(); i++) {
		const SmokeStep &st = steps[i];
		switch (st.tag) {
		case SmokeStep::kStepRegister:
			for (uint k = 0; k < st.regs.size(); k++)
				s.r.externalRegister(st.regs[k].first, st.regs[k].second);
			break;
		case SmokeStep::kStepTraced: {
			uint32 o = st.owner;
			if (!contains(s.r.active, o) && !contains(s.r.w.hotspots, o)) {
				s.r.externalRegister(o, st.tl);
				settle(s, 100, 600000);
			}
			Opt<Tup2<int32, int32> > pt = clickPoint(s, o);
			if (pt.isSome()) {
				s.hoverAt(pt->first, pt->second);
				s.clickAt(pt->first, pt->second);
			} else if (!s.r.click(o)) {
				res.failed.push_back(Common::String::format("step %u: 0x%x not active", i, o));
			}
			break;
		}
		case SmokeStep::kStepFire:
			s.r.externalFire(st.owner, st.ev);
			break;
		case SmokeStep::kStepUser:
			if (!userClick(s, st.owner))
				res.failed.push_back(Common::String::format("step %u: 0x%x not active", i, st.owner));
			break;
		case SmokeStep::kStepWaitTimers:
			settleTimers(s, 100, 600000);
			break;
		case SmokeStep::kStepClickOwner:
			if (!s.r.click(st.owner))
				res.failed.push_back(Common::String::format("step %u: 0x%x not active", i, st.owner));
			break;
		case SmokeStep::kStepClick: {
			uint32 o = st.owner;
			Common::Array<Clickable> cs = s.r.clickables();
			bool found = false;
			for (uint k = 0; k < cs.size(); k++)
				if (cs[k].owner == o) {
					found = true;
					break;
				}
			if (!found) {
				res.failed.push_back(Common::String::format("step %u: 0x%x not clickable in view %s", i, o,
				                                            hexOpt(s.r.w.view).c_str()));
				continue;
			}
			Opt<Tup2<int32, int32> > pt = clickPoint(s, o);
			if (pt.isSome()) {
				s.hoverAt(pt->first, pt->second);
				s.clickAt(pt->first, pt->second);
			} else {
				res.failed.push_back(Common::String::format("step %u: 0x%x covered by other clickables", i, o));
			}
			break;
		}
		}
		settle(s, 100, 600000);
		Common::String what;
		switch (st.tag) {
		case SmokeStep::kStepClick:
		case SmokeStep::kStepClickOwner:
		case SmokeStep::kStepTraced:
		case SmokeStep::kStepUser:
			what = Common::String::format("click-%x", st.owner);
			break;
		case SmokeStep::kStepRegister:
			what = "register";
			break;
		case SmokeStep::kStepFire:
			what = Common::String::format("event%u-%x", (uint)st.ev, st.owner);
			break;
		case SmokeStep::kStepWaitTimers:
			what = "wait-timers";
			break;
		}
		shot(Common::String::format("%02u-%s.ppm", i + 1, what.c_str()));
	}
	res.transitions = s.r.transitions;
	return res;
}

bool userClick(Session &s, uint32 owner) {
	Opt<Tup2<int32, int32> > pt = clickPoint(s, owner);
	if (pt.isSome()) {
		s.hoverAt(pt->first, pt->second);
		return s.clickAt(pt->first, pt->second).isSome();
	}
	return s.r.click(owner);
}

Opt<Tup2<int32, int32> > clickPoint(const Session &s, uint32 owner) {
	Common::Array<Clickable> cs = s.r.clickables();
	const Clickable *c = nullptr;
	for (uint i = 0; i < cs.size(); i++)
		if (cs[i].owner == owner) {
			c = &cs[i];
			break;
		}
	if (!c)
		return Opt<Tup2<int32, int32> >();
	int32 x1 = c->rect[0], y1 = c->rect[1], x2 = c->rect[2], y2 = c->rect[3];
	for (int32 y = y1; y < y2; y += 4) {
		for (int32 x = x1; x < x2; x += 4) {
			int32 px = x + 2, py = y + 2;
			Opt<Clickable> h = s.r.hit(px, py);
			if (h.isSome() && h->owner == owner)
				return Opt<Tup2<int32, int32> >(tup(px, py));
		}
	}
	return Opt<Tup2<int32, int32> >();
}

// Not ported: trace_route, trace_route_with, route_fo009_core, route_fo009 (`crate::replay` traces).

} // End of namespace XFiles
