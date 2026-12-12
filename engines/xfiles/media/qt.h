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

#ifndef XFILES_MEDIA_QT_H
#define XFILES_MEDIA_QT_H

#include "common/endian.h"
#include "xfiles/io.h"
#include "xfiles/media/captions.h"

namespace XFiles {

/**
 * Port of Shiloh `media/qt.rs`: minimal QuickTime movie reader (atoms moov/trak/edts/mdia/minf/stbl) — enough to find
 * the sample shown at a movie time and to read its bytes. Format: Apple QuickTime File Format (public spec); the game
 * opens these files through QuickTime itself (C9), so no engine code is involved here.
 *
 * Four-character codes (`[u8; 4]` in Shiloh) are held as big-endian packed uint32 (MKTAG('c','v','i','d')).
 */

enum Handler {
	kHandlerVideo,
	kHandlerSound,
	/** 'text' media: closed captions (H340) */
	kHandlerText,
	kHandlerOther
};

struct Edit {
	/** segment duration, movie timescale */
	uint64 dur;
	/** media time, media timescale; -1 = empty edit */
	int64 mediaTime;
	Edit() : dur(0), mediaTime(0) {}
	Edit(uint64 d, int64 m) : dur(d), mediaTime(m) {}
};

/** Shiloh's `(u64, u32)` pairs: a sample (file offset, size) or a chunk (file offset, samples). */
struct QtRange {
	uint64 off;
	uint32 n;
	QtRange() : off(0), n(0) {}
	QtRange(uint64 o, uint32 c) : off(o), n(c) {}
	bool operator==(const QtRange &o) const { return off == o.off && n == o.n; }
};

struct SoundDesc {
	uint16 channels;
	uint16 bits;
	uint32 rate;
	uint32 samplesPerPacket;
	uint32 bytesPerPacket;
	SoundDesc() : channels(0), bits(0), rate(0), samplesPerPacket(0), bytesPerPacket(0) {}
};

struct Track {
	Handler handler;
	uint32 fourcc;
	uint16 width;
	uint16 height;
	uint32 timescale;
	uint64 duration;
	Common::Array<Edit> edits;
	/** per sample: (file offset, size) */
	Common::Array<QtRange> samples;
	/** per sample: media time of its start */
	Common::Array<uint64> times;
	/** sound: channels, bits, sample rate, compression id, samples/packet, bytes/packet (version-1 desc) */
	Opt<SoundDesc> snd;
	/** sample-to-chunk derived: per chunk (offset, samples) — for sound tracks (samples counted in sound frames) */
	Common::Array<QtRange> chunks;
	/** tkhd: track enabled (flag bit 0) */
	bool enabled;
	/** tkhd: layer (lower = in front) */
	int16 layer;
	/** tkhd: matrix translation (whole pixels) and track size — where the track is drawn in the movie box */
	int32 tx;
	int32 ty;
	uint32 trackW;
	uint32 trackH;
	/** text tracks: the sample description (H340) */
	Opt<TextDesc> text;
	/** H1940: per sample, the codec of its sample description (stsc's description id -> stsd entry) — only when the
	 * track's stsd entries name more than one codec (NAV2..NAV6.NMV track 1: a 'cvid' still among the 'jpeg' ones);
	 * empty = every sample is `fourcc` */
	Common::Array<uint32> sampleCodecs;
	/** The whole first stsd entry (from its size field): QDMC's decoder configuration (qdmc.h) is read from it.
	 * Not in Shiloh, which leaves QDMC decoding to ffmpeg. */
	Bytes stsdEntry;

	Track() : handler(kHandlerOther), fourcc(0), width(0), height(0), timescale(1), duration(0), enabled(true), layer(0),
		tx(0), ty(0), trackW(0), trackH(0) {}

	static bool parse(const byte *trak, uint len, Track &out);
	/** The codec of sample `s` (H1940: its own sample description's, when the track mixes codecs). */
	uint32 sampleFourcc(uint s) const;
	/** Media time at movie time `t` (movie timescale `mts`), None = no media (empty edit or past the end). */
	Opt<uint64> mediaTimeAt(uint64 t, uint32 mts) const;
	/** Index of the sample covering media time `mt`. */
	uint sampleAt(uint64 mt) const;
};

struct Movie {
	uint32 timescale;
	uint64 duration;
	Common::Array<Track> tracks;

	Movie() : timescale(1), duration(0) {}

	static bool open(const Common::Path &path, Movie &out, Common::String *err = nullptr);
	/** The movie header read by ranges (ioReadRange): the top-level atom headers, then only the `moov` atom — for
	 * remote files, where the whole file would be a large download. */
	static bool openHeader(const Common::Path &path, Movie &out, Common::String *err = nullptr);
	/** Parse the movie header from the whole file (sample bytes are read later from the file by offset). */
	static bool parse(const byte *d, uint len, Movie &out);

	uint64 durationMs() const;
	/** The video sample shown at movie time `t_ms`: (track index, sample index). Tracks are walked in order and the
	 * first one with a non-empty edit at that time wins (the FO .nmv files interleave two tracks whose edits never
	 * overlap). False = none. */
	bool videoSampleAt(uint64 tMs, uint &track, uint &sample) const;
};

/** A child atom: type and body. */
struct Atom {
	uint32 type;
	const byte *body;
	uint len;
};

uint16 qtBe16(const byte *b, uint len, uint o);
uint32 qtBe32(const byte *b, uint len, uint o);
/** Child atoms of `b`. */
Common::Array<Atom> qtAtoms(const byte *b, uint len);

} // End of namespace XFiles

#endif
