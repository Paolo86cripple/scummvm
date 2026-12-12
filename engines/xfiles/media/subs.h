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

#ifndef XFILES_MEDIA_SUBS_H
#define XFILES_MEDIA_SUBS_H

#include "xfiles/media/captions.h"
#include "xfiles/media/lang.h"
#include "xfiles/media/qt.h"

namespace XFiles {

/**
 * Port of Shiloh `media/subs.rs`. Subtitle packs (H950–H959, port feature): the English captions of the user's own
 * English copy of the game (the DVD Edition or the retail CDs), taken once from the text tracks of its movies by
 * `xf-prep --en-subs DIR` and stored in the user cache dir next to the QDMC cache (`<cache>/subs-v1/en.json`), then
 * shown over the RU build's movies of the same file name. The port ships no game text: the pack is made locally from
 * the user's files.
 *
 * What a pack holds per movie: the captions a viewer of the English movie sees, as cues in movie-**file** time — the
 * composite of all its text tracks as QuickTime draws them (H342: every track fills its rect with black and draws its
 * text, back to front; all English text tracks share the strip (0,240)–(600,260), so the **front-most** track that has
 * a sample at a time is what shows — visibleCues, H952). Blank samples show nothing.
 *
 * Matching (H953): an English movie is used for the RU movie of the same directory and file name (`XV/23434.XMV` <->
 * `XV/23434.xmv`, pcmCacheKey), only when both durations agree within SUBS_DUR_TOL_MS (otherwise the cue times
 * would not fit the RU movie's picture and sound).
 *
 * File: JSON `{"format": "xf-subs", "version": 1, "lang": "en", "movies": {"xv/23434.xmv": {"src": "XV/23434.XMV",
 * "dur_ms": 27000, "cues": [[start_ms, end_ms, "text"], ...]}, ...}}`.
 *
 * Rust's BTreeMaps (sorted by key, byte order) are sorted arrays of pairs here (SortedMap).
 */

/** Sub-directory of the cache dir (bump when the layout changes). */
extern const char *const SUBS_SUBDIR;
/** Duration difference (ms) up to which an English movie is taken as the same cut as the RU one. */
const uint64 SUBS_DUR_TOL_MS = 40;
/** Languages a pack can be in (`<cache>/subs-v1/<lang>.json`) */
extern const char *const SUBS_LANGS[2];
/** `auto` takes the first of these that exists: the RU build's player reads Russian best, English is the source */
extern const char *const SUBS_AUTO_ORDER[2];

/** A BTreeMap<String, V>: kept sorted by key (strcmp = Rust's byte order). */
template<class V>
struct SortedMap {
	Common::Array<Common::Pair<Common::String, V> > items;

	int indexOf(const Common::String &k) const {
		int lo = 0, hi = (int)items.size() - 1;
		while (lo <= hi) {
			int mid = (lo + hi) / 2;
			int c = strcmp(items[mid].first.c_str(), k.c_str());
			if (c == 0)
				return mid;
			if (c < 0)
				lo = mid + 1;
			else
				hi = mid - 1;
		}
		return -1;
	}
	const V *get(const Common::String &k) const {
		int i = indexOf(k);
		return i < 0 ? nullptr : &items[i].second;
	}
	bool contains(const Common::String &k) const { return indexOf(k) >= 0; }
	/** insert or replace */
	void insert(const Common::String &k, const V &v) {
		uint lo = 0, hi = items.size();
		while (lo < hi) {
			uint mid = (lo + hi) / 2;
			int c = strcmp(items[mid].first.c_str(), k.c_str());
			if (c == 0) {
				items[mid].second = v;
				return;
			}
			if (c < 0)
				lo = mid + 1;
			else
				hi = mid;
		}
		items.insert_at(lo, Common::Pair<Common::String, V>(k, v));
	}
	uint size() const { return items.size(); }
	bool operator==(const SortedMap &o) const {
		if (items.size() != o.items.size())
			return false;
		for (uint i = 0; i < items.size(); i++)
			if (!(items[i].first == o.items[i].first) || !(items[i].second == o.items[i].second))
				return false;
		return true;
	}
};

bool subsIsLang(const Common::String &l);
/** H2305: the languages whose pack `cache` holds (none without a cache dir) */
Common::StringArray subsPacksIn(const Common::Path *cache);
/** `<cache>/subs-v1/<lang>.json` */
Common::Path subsPackPath(const Common::Path &cache, const Common::String &lang);

/** HYPOTHESIS H952 — the captions a viewer sees in `movie` (movie-file time): between each two sample boundaries, the
 * text of the front-most text track there (textCaptions is back to front), blank = nothing; equal neighbours merged. */
Common::Array<Cue> visibleCues(const Movie &movie, const byte *data, uint len);

/** One movie of a pack. */
struct PackMovie {
	/** the source movie's path relative to the English dir (information only) */
	Common::String src;
	uint64 durMs;
	Common::Array<Cue> cues;
	PackMovie() : durMs(0) {}
	bool operator==(const PackMovie &o) const { return src == o.src && durMs == o.durMs && cues == o.cues; }
};

/** A subtitle pack: language + cues per movie key (`xv/23434.xmv`). */
struct Pack {
	Common::String lang;
	SortedMap<PackMovie> movies;

	bool operator==(const Pack &o) const { return lang == o.lang && movies == o.movies; }
	Common::String toJson() const;
	static bool parse(const byte *b, uint len, Pack &out, Common::String *err = nullptr);
	/** Read a pack (io.h). */
	static bool load(const Common::Path &path, Pack &out, Common::String *err = nullptr);
	/** Pick the pack for a `--subs` / page choice: a language (`en`, `ru`) = that pack (false when missing); `auto` =
	 * the first of SUBS_AUTO_ORDER present in the cache dir (true, `out` None when none); `off` = none. */
	static bool pick(const Common::Path &cache, const Common::String &mode, Opt<Pack> &out, Common::String *err = nullptr);
	/** pick for game data in `dataLang` (H2305): over English data `auto` takes no pack (the movies' own English
	 * captions); a language asked for by name is still loaded. */
	static bool pickFor(const Common::Path &cache, const Common::String &mode, GameLang dataLang, Opt<Pack> &out,
	                    Common::String *err = nullptr);
	/** Cues for the movie file `file` (key = parent dir + file name, lower case); nullptr if none. */
	const Common::Array<Cue> *cues(const Common::Path &file) const;
};

/** An English movie with captions found by subsScan. */
struct SubsSource {
	Common::String key;
	/** relative to the scanned dir */
	Common::String rel;
	uint64 durMs;
	Common::Array<Cue> cues;
	SubsSource() : durMs(0) {}
};

/** The English root inside `dir`: `dir/English` when it exists (the DVD Edition's disc root holds `English/` and
 * `Francais/`), else `dir` itself. */
Common::Path englishRoot(const Common::Path &dir);

/** Counts of subsScan. */
struct ScanStats {
	/** QuickTime files read */
	uint movies;
	/** ... with text tracks */
	uint withText;
	/** files whose key was taken already (the DVD's `MININST/XV`, `MEDINST/XV` and `XV` repeat files) */
	uint dup;
	/** ... whose captions differ from the first one's */
	uint conflicts;
	ScanStats() : movies(0), withText(0), dup(0), conflicts(0) {}
};

/** Every QuickTime movie under `dir` (recursively) with at least one visible caption, keyed like the RU data
 * (`xv/23434.xmv`); the first one (path order) wins when two files share a key. */
SortedMap<SubsSource> subsScan(const Common::Path &dir, ScanStats &stats);

/** How an RU movie fared against the English sources. */
struct SubsMatch {
	/** kUsed: same name, durations within SUBS_DUR_TOL_MS: in the pack; kDurationDiffers (RU ms, EN ms): left out */
	enum Kind { kUsed, kDurationDiffers } kind;
	uint64 ruMs, enMs;
	SubsMatch() : kind(kUsed), ruMs(0), enMs(0) {}
};

/** Build the pack for the RU data dir `ru` (its top-level files and direct sub-directories, as the engine indexes
 * them) from the English `sources`: the pack, and per RU movie key the outcome. */
Pack subsBuild(const Common::Path &ru, const SortedMap<SubsSource> &sources, const Common::String &lang,
               SortedMap<SubsMatch> &outcome);
/** A translation table: JSON object `{"English cue text": "translated text", ...}`. */
bool subsParseTable(const byte *b, uint len, SortedMap<Common::String> &out, Common::String *err = nullptr);
/** A pack in language `lang` made from the English pack `en` by replacing every cue's text through `table`; same
 * movies and timings. Texts missing in the table stay English; they are returned in `missing` (sorted, once each). */
Pack subsTranslate(const Pack &en, const SortedMap<Common::String> &table, const Common::String &lang,
                   Common::StringArray &missing);
/** The distinct cue texts of `pack` in first-seen order: the list to translate. */
Common::StringArray subsTexts(const Pack &pack);

} // End of namespace XFiles

#endif
