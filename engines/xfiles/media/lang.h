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

#ifndef XFILES_MEDIA_LANG_H
#define XFILES_MEDIA_LANG_H

#include "common/ptr.h"
#include "xfiles/exetables.h"
#include "xfiles/io.h"
#include "xfiles/util.h"

namespace XFiles {

class Hdb;

/**
 * Port of Shiloh `media/lang.rs`. Port feature (not the original's): the game language — voice-over and the game's
 * own text — switched between the installed RU 1.00 data and an English data set (e.g. an English DVD Edition image),
 * live (H1830–H1840, RE_NOTES "Game language").
 *
 * The RU HDB stays the one the core runs on (its object graph = the traces'; saves and the e2e stay valid). Only the
 * language resources are taken from the English data set, by file name (same keys in both, H1832):
 * - movies and sounds `XV/`, `XG/`, `XS/` (`xmv` / `amv` / `dmv` / `mus`): video frames + sound of the playing media
 *   (EnIndex::langPath); the core's media lengths (`Session::duration`) and `.HOT` hotspots stay the RU files';
 * - the text documents `XT/<n>.xtx` (journal, notes, computer files);
 * - the string table of `XfilesT.dll` (dialogue lines, PDA notes, item names, ING texts; same ids, EnIndex::strings).
 *
 * Not swapped: `x.pff` / `X7.PFF` / XG pictures (English in both; the RU `x.pff` matches the RU HDB's preferences
 * screen, H1834), NAV*.NMV / XN (identical). The `.ttr` game fonts differ (H1835): `front::doc::face_lang` takes the EN
 * one.
 */

/** The game language: which data set's voice-over and texts play. */
enum GameLang {
	/** the installed RU 1.00 data (the default; nothing swapped) */
	kLangRu,
	/** the English data set (`--en-data DIR`) */
	kLangEn,
	/** the German retail CD set as the game data (H2323; never a data set laid over another) */
	kLangDe,
	/** the EN DVD Edition's `Francais/` (H2373): the game data, or laid over the disc's English data (H2374) */
	kLangFr
};

Opt<GameLang> gameLangParse(const Common::String &s);
const char *gameLangCode(GameLang l);
/** The language's name in English (the settings' labels, H2380) */
const char *gameLangName(GameLang l);
/**
 * H2306 / H2323: the code page of this language's text files (`XT/<n>.xtx`, the computer's files): cp1251 for Russian,
 * cp1252 for English, German and French (H2373)
 */
inline bool gameLangCp1252(GameLang l) { return l != kLangRu; }

/**
 * H2380: the edition a data set of `lang` comes from, by the build of its exe (identifyHead(); none: no known exe):
 * the RU 1.00 build, the EN DVD Edition's 2.05 (its English and French folders, H2373), the German CDs' 1.00.19; the
 * English CDs carry the RU 1.00 exe (H2329).
 */
Common::String edition(GameLang lang, Opt<Build> build);

/**
 * H2380: a game language's label in the settings: language — edition (source), e.g. "French — EN DVD Edition 2.05
 * (XFILES1.mdf, Francais)" (UTF-8); the source only by file / folder names (sourceName()), never a full path.
 */
Common::String label(GameLang lang, Opt<Build> build, const Common::String &source);

/**
 * H2380: the source of a data set as the user gave it, by names only: the image file's or the folder's name (the
 * first of several and how many more), plus the language folder taken from it when not the disc's default (`folder`,
 * e.g. `Francais`; empty = none).
 */
Common::String sourceName(const Common::Array<Common::Path> &sources, const Common::String &folder);

/**
 * Whether the file key `rel` (`xv/19812.xmv`, as written in an AssetRef blob, any case) is a language resource taken
 * from the English data set.
 */
bool isLangKey(const Common::String &rel);

/**
 * H2374: whether the file key `rel` is one of the picture containers (`x.pff`, `X7.PFF`, `XG/<n>.pff`): swapped with the
 * language between the EN DVD's English and French data (the same HDB, H2373) — the French ones hold the French
 * interface pictures; never between RU and English data (the RU `x.pff` fits the RU HDB, H1834).
 */
bool isPicKey(const Common::String &rel);

/**
 * H2374: whether the picture containers swap between data of `a` and a data set of `b` laid over it: only between
 * English and French (one HDB); RU and German keep their own (other HDBs, H1834 / H2325).
 */
bool swapsPictures(GameLang a, GameLang b);

/**
 * The layers of an English data set, first wins: an installed English game dir is a single layer (like the RU
 * install); the DVD Edition's `English/` holds the hard-disk part in `MININST/` (XFILES.HDB, XFILEST.DLL, `XT/`, part
 * of `XV/` …), `MEDINST/XV` and the rest on the disc root (`XV/`, `XN/`, `XG/`, `XS/`) — repeats are the same files
 * (H950).
 */
Common::Array<Common::Path> layers(const Common::Path &dir);

/**
 * The English data set: a case-insensitive file index over its layers() (top-level files + one sub-directory level,
 * as MediaLib).
 */
class EnIndex {
public:
	Common::Path root;

	EnIndex() {}
	explicit EnIndex(const Common::Path &dir);

	uint len() const { return _index.size(); }
	bool isEmpty() const { return _index.empty(); }
	/** nullptr if absent */
	const Common::Path *find(const Common::String &rel) const;
	/** The English file for the RU file key `rel` when it is a language resource (isLangKey()) and present. */
	const Common::Path *langPath(const Common::String &rel) const;
	/** H2374: this data set's picture file for the key `rel` when it is a picture container (isPicKey()) and present. */
	const Common::Path *picPath(const Common::String &rel) const;
	/** The `XfilesT.dll` string table of the English data set (empty if none). */
	Common::HashMap<uint32, Common::String> strings() const;
	/** Whether some key starts with `prefix` (lower case). */
	bool anyKeyStartsWith(const char *prefix) const;

private:
	Common::HashMap<Common::String, Common::Path> _index;
};

/**
 * H2305 / H2329 (port): the language of the game data the session runs on (`--data`), by its `XfilesT.dll` string
 * table: Cyrillic strings -> Russian; else string 1091 (scGameLanguage) "german" -> German, "french" -> French
 * (H2373); else English. The exe is not the sign: the English retail CDs carry the very exe (and HDB) of RU 1.00
 * (H2329), and the RU DLL keeps scGameLanguage "english". Without a string table: by the exe (EN DVD -> English,
 * German 1.00.19 -> German, else Russian, the port's default). Cached per folder (read once).
 */
GameLang dataLang(const Hdb &h, const Common::Path &dir);
/** Drop dataLang()'s per-folder cache (the engine calls it on shutdown). */
void dataLangClearCache();

/** dataLang() from a string table alone (none: no strings) */
Opt<GameLang> dllLang(const Common::HashMap<uint32, Common::String> &t);

/**
 * The language of an HDB's own data by the exe beside it alone (no file reads; Russian unless the EN DVD Edition's or
 * the German build's)
 */
GameLang hdbLang(const Hdb &h);

/**
 * The data set laid over the game data as the session uses it (H1836: English over RU data; H2374: the EN DVD's
 * French folder over its English one): the file index + its string table + its language.
 */
struct EnData {
	EnIndex index;
	Common::SharedPtr<Common::HashMap<uint32, Common::String> > strings;
	/** the data set's language, by its string table (dllLang(); English without one) */
	GameLang lang;
	/** H2380: the build of its exe by the PE header (identifyHead(); none: none / unknown) */
	Opt<Build> build;
	/** H2380: where it comes from, by names (sourceName(): `XFILES1.mdf, Francais`); set by the front */
	Common::String source;

	EnData() : strings(new Common::HashMap<uint32, Common::String>()), lang(kLangEn) {}

	/** False (err set) when `dir` holds no English data (no `XfilesT.dll`, no `XV/` movies). */
	static bool open(const Common::Path &dir, EnData &out, Common::String *err = nullptr);
	/** open() with its source */
	static bool openFrom(const Common::Path &dir, const Common::String &source, EnData &out,
	                     Common::String *err = nullptr);
	/** H2380: its label in the settings (label()) */
	Common::String label() const;
};

} // End of namespace XFiles

#endif
