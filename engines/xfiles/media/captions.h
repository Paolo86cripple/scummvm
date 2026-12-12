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

#ifndef XFILES_MEDIA_CAPTIONS_H
#define XFILES_MEDIA_CAPTIONS_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `media/captions.rs`. Closed captions (RE_NOTES H340–H344): the game's captions are QuickTime **text
 * tracks** inside the movies, drawn by QuickTime itself; the engine only switches them on or off
 * (Pref_bClosedCaptioning, var 0xa0d) and makes room for them under the View. This module reads them (display only)
 * and reads user-supplied `.srt` files in the same form.
 *
 * Text sample description ('text' stsd entry, Apple QuickTime File Format): display flags, justification, background
 * colour, default text box, default style (start char, line height, ascent, font id, face, size, colour), font name.
 * Every text track of the installed (RU) data has: flags 0, justification 1 (centred), background black, box
 * (2,2)–(598,18) in a 600×20 track translated to (0,240) of the movie (just under the 600×240 picture), Geneva (font 3)
 * 12, plain, white, line height 16, ascent 12. A sample = u16 text length + the text (Mac Roman) + optional atoms
 * ('tbox' overrides the box; 'styl' style runs — only the first run's size / colour is used here).
 *
 * User subtitles (`--subtitles-dir DIR`, H344): `DIR/<movie path>.srt` (e.g. `DIR/XV/23434.srt` for `XV/23434.xmv`),
 * UTF-8 SubRip: blocks of an optional counter line, `HH:MM:SS,mmm --> HH:MM:SS,mmm`, text lines, a blank line. Times
 * are the movie **file's** time (as the text tracks), not the asset's range. Or `DIR/<movie path>` itself: a movie with
 * text tracks (e.g. the English retail CD's XV folder copied there) whose captions replace the installed movie's.
 *
 * Strings are UTF-8 (Rust `String`).
 */

/** QuickTime display flags (Movies.h) the drawing honours */
enum {
	DF_DONT_DISPLAY = 0x1,
	DF_KEYED_TEXT = 0x4000
};

/** A text track's sample description. */
struct TextDesc {
	uint32 displayFlags;
	/** 0 = left (teFlushDefault), 1 = centre, −1 = right, −2 = left */
	int32 justify;
	byte bg[3];
	/** default text box (left, top, right, bottom), track coordinates */
	int32 textBox[4];
	int32 lineH;
	int32 ascent;
	uint16 fontId;
	byte face;
	uint16 size;
	byte fg[3];
	Common::String fontName;

	TextDesc();
	bool operator==(const TextDesc &o) const;
	/** `e` = the stsd entry from its size field. */
	static Opt<TextDesc> parse(const byte *e, uint len);
};

/** One caption on screen: what a text track shows at a movie time. */
struct Caption {
	/** lines (a CR / LF in the sample breaks the line); may be blank — the box is still drawn */
	Common::String text;
	/** the track's rect in movie coordinates (left, top, right, bottom): filled with `bg` unless keyed */
	int32 track[4];
	/** the text box in movie coordinates */
	int32 textBox[4];
	int32 justify;
	byte fg[3];
	byte bg[3];
	bool keyed;
	int32 ascent;
	int32 lineH;
	uint16 size;
	int16 layer;

	Caption();
	bool operator==(const Caption &o) const;
};

/** A SubRip cue: movie-file time range (ms), text (lines joined by '\n'). */
struct Cue {
	uint64 start;
	uint64 end;
	Common::String text;
	Cue() : start(0), end(0) {}
	Cue(uint64 s, uint64 e, const Common::String &t) : start(s), end(e), text(t) {}
	bool operator==(const Cue &o) const { return start == o.start && end == o.end && text == o.text; }
	bool operator!=(const Cue &o) const { return !(*this == o); }
};

struct Movie;

/** Mac Roman -> Unicode code point (0x80..0xff by the Apple table; control characters kept). */
uint32 macRoman(byte c);
/** Append code point `cp` to `s` as UTF-8. */
void appendUtf8(Common::String &s, uint32 cp);
/** Rust `str::trim()` on UTF-8 text: strips Unicode White_Space at both ends. */
Common::String trimUnicode(const Common::String &s);
/** Rust `str::replace` of every `from` by `to`. */
Common::String replaceAll(const Common::String &s, const char *from, const char *to);

/** A decoded text sample: text, 'tbox' override, first 'styl' run's (size, colour). */
struct TextSample {
	Common::String text;
	bool hasTbox;
	int32 tbox[4];
	bool hasStyle;
	uint16 styleSize;
	byte styleFg[3];
	TextSample() : hasTbox(false), hasStyle(false), styleSize(0) {
		tbox[0] = tbox[1] = tbox[2] = tbox[3] = 0;
		styleFg[0] = styleFg[1] = styleFg[2] = 0;
	}
};
TextSample decodeSample(const byte *b, uint len);

/** Reads a sample's bytes by (file offset, size) — `text_captions_by`'s closure. */
struct SampleReader {
	virtual ~SampleReader() {}
	virtual Bytes read(uint64 off, uint32 n) = 0;
};

/** The captions every text track of `movie` shows at movie time `t_ms` (all text tracks are on: the engine enables
 * every text track when captions are on, FUN_0046b560 — H341), in drawing order: back to front (higher layer first,
 * then track order — H342). `data` = the whole file. */
Common::Array<Caption> textCaptions(const Movie &movie, const byte *data, uint len, uint64 tMs);
/** textCaptions with the samples read by `sample` — a movie whose file is not held in memory. */
Common::Array<Caption> textCaptionsBy(const Movie &movie, uint64 tMs, SampleReader &sample);
/** Does the movie have any text track (captions)? */
bool hasCaptions(const Movie &movie);

/** Parse a SubRip (.srt) file (UTF-8, optional BOM, LF or CRLF). Malformed blocks are skipped. */
Common::Array<Cue> parseSrt(const Common::String &src);
/** Text of the cues covering movie time `t_ms` (several overlapping cues: joined by '\n'), None if none. */
Opt<Common::String> cueAt(const Common::Array<Cue> &cues, uint64 tMs);
/** Captions of a movie file as SubRip cues (for .srt files made from the user's own discs: the port never ships the
 * game's text). Blank samples are left out; each track's cues are listed in time order. */
Common::Array<Cue> movieCues(const Movie &movie, const byte *data, uint len);
/** Write cues as SubRip text. */
Common::String writeSrt(const Common::Array<Cue> &cues);

} // End of namespace XFiles

#endif
