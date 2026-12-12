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

#ifndef XFILES_MEDIA_MEDIA_H
#define XFILES_MEDIA_MEDIA_H

#include "common/ptr.h"
#include "xfiles/media/asset.h"
#include "xfiles/media/audio.h"
#include "xfiles/media/captions.h"
#include "xfiles/media/cinepak2.h"
#include "xfiles/media/hot.h"
#include "xfiles/media/jpeg.h"
#include "xfiles/media/qt.h"
#include "xfiles/media/rpza2.h"

namespace XFiles {

class Hdb;

/**
 * Port of Shiloh `media/mod.rs`. Media of the installed game: AssetRef blob -> file (asset.h), QuickTime movies
 * (qt.h), Cinepak / Photo-JPEG frames (cinepak2.h, jpeg.h). Display only — what plays and when is decided by the core
 * (`world`).
 *
 * Formats seen in data/InstalledGame (ffprobe + `qt`): NAV*.NMV / navm.nmv = QuickTime, 2 interleaved 'jpeg'
 * (Photo-JPEG) video tracks 600×240, movie timescale 600, media 1 frame per second; XV/XN/XG *.xmv = QuickTime
 * 'cvid' (Cinepak) 600×240 / 'rpza' (rpza2.h, XG icons 80×60) (+ 'ima4' sound in XV) or 'jpeg' (some XN loops); XS
 * *.amv = QuickTime 'ima4' sound; *.mus = music; sound tracks -> PCM (audio.h: ima4, twos, sowt; QDMC decoded by the
 * engine, qdmc.h — Shiloh reads it from the user's ffmpeg cache, `pcmcache`); *.pff = PICT picture containers (pict.h).
 */

/** Frame size of every view / video movie in the FO data (tkhd 600×240). */
const uint FRAME_W = 600;
const uint FRAME_H = 240;

/** A resolved asset: which file, which time range. */
struct Clip {
	uint32 asset;
	Common::Path file;
	/** file name as written in the HDB blob */
	Common::String name;
	uint32 start;
	uint32 end;

	Clip() : asset(0), start(0), end(0) {}
	bool operator==(const Clip &o) const {
		return asset == o.asset && file == o.file && name == o.name && start == o.start && end == o.end;
	}
	/** lower-case extension of `name` ("" if none) */
	Common::String ext() const;
	/** still picture: start == end != 0 (e.g. navm.nmv 54001..54001); HYPOTHESIS H981 (data: all 1212 .nmv AssetRefs
	 * are stills — 1208 at start == end != 0, 4 at 0..0 (0x432 View 0x2b3's fallback background, 0x1040, 0xe398,
	 * 0x1d6b), none a range): an .nmv 0..0 is its first still, not the whole movie (the port looped nav1.nmv through
	 * every Node-1 still: the "slideshow in the Field Office" bug report) */
	bool isStill() const;
};

/** Install directory with a case-insensitive file index (the game's names are mixed case: `nav1.nmv` -> NAV1.NMV). */
class MediaLib {
public:
	Common::Path dir;

	MediaLib() {}
	explicit MediaLib(const Common::Path &dir);

	/** nullptr if absent */
	const Common::Path *find(const Common::String &rel) const;
	/** Every indexed file: (lower-case key `dir/name` or `name`, path). Any order. */
	const Common::HashMap<Common::String, Common::Path> &entries() const { return _index; }
	/** H1280: the hotspots of a movie file (`XV/<n>.HOT` next to `XV/<n>.xmv`, as written in the blob); empty when the
	 * file is missing or not a `HSPT` file. */
	Common::Array<Hotspot> movieHotspots(const Common::String &movie) const;
	/** Asset -> clip: the first blob entry whose file exists. (the original asks its entry chooser for the first entry
	 * (variant −1) in install mode 2, i.e. when NAV1.NMV exists, which is the case for data/InstalledGame.) */
	Opt<Clip> resolve(const Hdb &h, uint32 asset) const;

private:
	Common::HashMap<Common::String, Common::Path> _index;
};

/** The sound track of a movie file as PCM (see audio.h; QDMC: qdmc.h). False (err set) if none / not decodable. */
bool sound(const Common::Path &path, Pcm &out, Common::String *err = nullptr);

/** A QDMC sound track: decoded by the engine (Shiloh: the PCM cached by `xf-prep`, pcmcache.rs) and placed by the
 * track's length and edit list (audioPlace). `data` = the whole file. */
bool qdmc(const Common::Path &path, const Movie &movie, const byte *data, uint len, Pcm &out, Common::String *err = nullptr);

/** One decoded field of a 'jpeg' / 'mjpa' sample: pixels + info. */
struct JpegField {
	Bytes px;
	JpegInfo info;
};

/** Decode one 'jpeg' / 'mjpa' video sample: one baseline JPEG, or (Motion-JPEG A) an interlaced frame of two fields,
 * the second at the APP1 'mjpg' header's "offset to next field" — field 1 on the even lines, field 2 on the odd ones. */
bool decodeJpegSample(const byte *bytes, uint len, Common::Array<JpegField> &out, Common::String *err = nullptr);

/** Decoder for one movie file (video track frames as RGB24, `width` × `height`, normally 600×240). */
class MoviePlayer {
public:
	Movie movie;
	Bytes rgb;
	uint width;
	uint height;

	MoviePlayer();
	static bool open(const Common::Path &path, MoviePlayer &out, Common::String *err = nullptr);

	bool hasVideo() const { return _dec.kind >= 0; }
	/** Bytes held in memory (the file + the frame buffer), for cache accounting. */
	uint memBytes() const;
	uint64 durationMs() const { return movie.durationMs(); }
	/** H340: the captions (text tracks) shown at movie time `t_ms`, back to front. A movie read by ranges reads each
	 * text sample once, on first show. */
	Common::Array<Caption> captionsAt(uint64 tMs);
	/** The movie's text tracks as SubRip cues (movie-file time). */
	Common::Array<Cue> captionCues() const;
	/** Decode the frame shown at movie time `t_ms` into `rgb`. `shown` = false if there is no video there. False
	 * (err set) on a decoding error. */
	bool seek(uint64 tMs, bool &shown, Common::String *err = nullptr);

private:
	/** a decoder: kind 0 'cvid', 1 'jpeg' / 'mjpa', 2 'rpza'; -1 = none */
	struct Dec {
		int kind;
		Common::SharedPtr<Cinepak> cvid;
		Common::SharedPtr<Rpza> rpza;
		Dec() : kind(-1) {}
		static Dec forFourcc(uint32 fourcc, uint w, uint h);
		/** Codecs of one kind share a decoder ('jpeg' and 'mjpa' are both kind 1); -1 = none */
		static int kindOf(uint32 fourcc);
	};

	/** the whole file; empty when the samples are read by ranges from `path` (ioRanged) */
	Bytes _data;
	Common::Path _path;
	Dec _dec;
	/** H1940: decoders of the other codecs a mixed-codec track's samples name (made on first use) */
	Common::Array<Dec> _alt;
	/** (track, sample) currently in `rgb` */
	bool _hasCur;
	uint _curTrack, _curSample;
	/** H340: text samples read by range (file offset -> bytes) when `_data` is empty */
	Common::HashMap<uint64, Bytes, Hash64> _textSamples;

	Bytes sample(uint tr, uint s) const;
};

} // End of namespace XFiles

#endif
