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

#include "xfiles/media/media.h"
#include "xfiles/hdb.h"
#include "xfiles/io.h"
#include "xfiles/media/qdmc.h"
#include "xfiles/vfs.h"
#include "xfiles/world/world.h"

namespace XFiles {

static Common::String asciiLower(const Common::String &s) {
	Common::String r;
	for (uint i = 0; i < s.size(); i++) {
		char c = s[i];
		r += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
	}
	return r;
}

static Common::String pathDisplay(const Common::Path &p) {
	return p.toString(Common::Path::kNativeSeparator);
}

Common::String Clip::ext() const {
	for (int i = (int)name.size() - 1; i >= 0; i--)
		if (name[i] == '.')
			return asciiLower(Common::String(name.c_str() + i + 1));
	return Common::String();
}

bool Clip::isStill() const {
	return start == end && (start != 0 || ext() == "nmv");
}

MediaLib::MediaLib(const Common::Path &d) : dir(d) {
	Common::Array<IoEntry> rd;
	if (ioReadDir(dir, rd)) {
		for (uint i = 0; i < rd.size(); i++) {
			const IoEntry &e = rd[i];
			if (e.isDir && isJunkDir(e.name))
				continue; // H2380: a disc's recycle bin (`Francais/RECYCLED/`)
			if (e.isDir) {
				Common::Array<IoEntry> sub;
				if (ioReadDir(e.path, sub)) {
					for (uint j = 0; j < sub.size(); j++)
						_index[asciiLower(e.name + "/" + sub[j].name)] = sub[j].path;
				}
			} else {
				_index[asciiLower(e.name)] = e.path;
			}
		}
	}
}

const Common::Path *MediaLib::find(const Common::String &rel) const {
	Common::HashMap<Common::String, Common::Path>::const_iterator it = _index.find(asciiLower(rel));
	return it == _index.end() ? nullptr : &it->_value;
}

Common::Array<Hotspot> MediaLib::movieHotspots(const Common::String &movie) const {
	Common::Array<Hotspot> out;
	const Common::Path *p = find(hotName(movie));
	Bytes b;
	if (!p || !ioRead(*p, b))
		return out;
	if (!hotParse(b.data(), b.size(), out))
		out.clear();
	return out;
}

Opt<Clip> MediaLib::resolve(const Hdb &h, uint32 asset) const {
	Opt<Record> r = h.read(Cls::ASSET_REF, asset);
	if (!r)
		return Opt<Clip>();
	Opt<BlobRef> bref = r->blob("asset");
	if (!bref)
		return Opt<Clip>();
	const byte *bb = h.blobBytes(*bref);
	if (!bb)
		return Opt<Clip>();
	AssetBlob blob;
	if (!AssetBlob::parse(bb, bref->len, r->u32("f40"), blob))
		return Opt<Clip>();
	for (uint i = 0; i < blob.entries.size(); i++) {
		const AssetEntry &e = blob.entries[i];
		const Common::Path *p = find(e.file);
		if (p) {
			Clip c;
			c.asset = asset;
			c.file = *p;
			c.name = e.file;
			c.start = e.start;
			c.end = e.end;
			return Opt<Clip>(c);
		}
	}
	return Opt<Clip>();
}

static bool fail(Common::String *err, const Common::String &msg) {
	if (err)
		*err = msg;
	return false;
}

bool sound(const Common::Path &path, Pcm &out, Common::String *err) {
	// remote files: only the header when there is no sound track (same error as `audioDecode`)
	if (ioRanged()) {
		Movie hm;
		if (!Movie::openHeader(path, hm, err))
			return false;
		bool any = false;
		for (uint i = 0; i < hm.tracks.size(); i++)
			any = any || hm.tracks[i].handler == kHandlerSound;
		if (!any)
			return fail(err, pathDisplay(path) + ": no sound track");
	}
	Bytes data;
	Common::String e;
	if (!ioRead(path, data, &e))
		return fail(err, pathDisplay(path) + ": " + e);
	Movie movie;
	if (!Movie::parse(data.data(), data.size(), movie))
		return fail(err, pathDisplay(path) + ": not a QuickTime movie");
	const Track *st = soundTrack(movie);
	if (st && st->fourcc == MKTAG('Q', 'D', 'M', 'C'))
		return qdmc(path, movie, data.data(), data.size(), out, err);
	if (!audioDecode(movie, data.data(), data.size(), out, &e))
		return fail(err, pathDisplay(path) + ": " + e);
	return true;
}

bool qdmc(const Common::Path &path, const Movie &movie, const byte *data, uint len, Pcm &out, Common::String *err) {
	const Track *st = soundTrack(movie);
	if (!st)
		return fail(err, pathDisplay(path) + ": no sound track");
	Pcm p;
	Common::String e;
	if (!qdmcDecodeTrack(*st, data, len, p, &e))
		return fail(err, pathDisplay(path) + ": QDMC sound: " + e);
	out = audioPlace(movie, p);
	return true;
}

MoviePlayer::Dec MoviePlayer::Dec::forFourcc(uint32 fourcc, uint w, uint h) {
	Dec d;
	if (fourcc == MKTAG('c', 'v', 'i', 'd')) {
		d.kind = 0;
		d.cvid.reset(new Cinepak(w, h));
	} else if (fourcc == MKTAG('j', 'p', 'e', 'g') || fourcc == MKTAG('m', 'j', 'p', 'a')) {
		// Motion-JPEG A (the system dialog box XG/54200, AssetRef 0xd3b8): one baseline JPEG per sample
		d.kind = 1;
	} else if (fourcc == MKTAG('r', 'p', 'z', 'a')) {
		d.kind = 2;
		d.rpza.reset(new Rpza(w, h));
	}
	return d;
}

int MoviePlayer::Dec::kindOf(uint32 fourcc) {
	if (fourcc == MKTAG('c', 'v', 'i', 'd'))
		return 0;
	if (fourcc == MKTAG('j', 'p', 'e', 'g') || fourcc == MKTAG('m', 'j', 'p', 'a'))
		return 1;
	if (fourcc == MKTAG('r', 'p', 'z', 'a'))
		return 2;
	return -1;
}

MoviePlayer::MoviePlayer() : width(FRAME_W), height(FRAME_H), _hasCur(false), _curTrack(0), _curSample(0) {}

bool MoviePlayer::open(const Common::Path &path, MoviePlayer &out, Common::String *err) {
	out = MoviePlayer();
	if (ioRanged()) {
		if (!Movie::openHeader(path, out.movie, err))
			return false;
	} else {
		Common::String e;
		if (!ioRead(path, out._data, &e))
			return fail(err, pathDisplay(path) + ": " + e);
		if (!Movie::parse(out._data.data(), out._data.size(), out.movie))
			return fail(err, pathDisplay(path) + ": not a QuickTime movie");
	}
	const Track *v = nullptr;
	for (uint i = 0; i < out.movie.tracks.size() && !v; i++)
		if (out.movie.tracks[i].handler == kHandlerVideo)
			v = &out.movie.tracks[i];
	uint w = v ? v->width : FRAME_W, h = v ? v->height : FRAME_H;
	if (v)
		out._dec = Dec::forFourcc(v->fourcc, w, h);
	out._path = path;
	out.rgb.resize(w * h * 3);
	for (uint i = 0; i < out.rgb.size(); i++)
		out.rgb[i] = 0;
	out.width = w;
	out.height = h;
	return true;
}

uint MoviePlayer::memBytes() const {
	uint n = _data.size() + rgb.size();
	for (Common::HashMap<uint64, Bytes, Hash64>::const_iterator it = _textSamples.begin(); it != _textSamples.end(); ++it)
		n += it->_value.size();
	return n;
}

namespace {
/** The ranged reader of captionsAt: each text sample read once (file offset -> bytes). */
struct CachedReader : SampleReader {
	const Common::Path &path;
	Common::HashMap<uint64, Bytes, Hash64> &cache;
	CachedReader(const Common::Path &p, Common::HashMap<uint64, Bytes, Hash64> &c) : path(p), cache(c) {}
	Bytes read(uint64 off, uint32 n) override {
		if (!cache.contains(off)) {
			Bytes b;
			if (!ioReadRange(path, off, n, b))
				b.clear();
			cache[off] = b;
		}
		return cache[off];
	}
};
} // End of anonymous namespace

Common::Array<Caption> MoviePlayer::captionsAt(uint64 tMs) {
	if (!_data.empty() || !ioRanged())
		return textCaptions(movie, _data.data(), _data.size(), tMs);
	CachedReader rd(_path, _textSamples);
	return textCaptionsBy(movie, tMs, rd);
}

Common::Array<Cue> MoviePlayer::captionCues() const {
	return movieCues(movie, _data.data(), _data.size());
}

Bytes MoviePlayer::sample(uint tr, uint s) const {
	const QtRange &r = movie.tracks[tr].samples[s];
	Bytes out;
	if (_data.empty() && ioRanged()) {
		if (!ioReadRange(_path, r.off, r.n, out))
			out.clear();
		return out;
	}
	uint64 end = r.off + (uint64)r.n;
	if (end > _data.size())
		return out;
	out.resize(r.n);
	if (r.n)
		memcpy(out.data(), _data.data() + r.off, r.n);
	return out;
}

bool MoviePlayer::seek(uint64 tMs, bool &shown, Common::String *err) {
	shown = false;
	uint tr, s;
	if (!movie.videoSampleAt(tMs, tr, s))
		return true;
	if (_hasCur && _curTrack == tr && _curSample == s) {
		shown = true;
		return true;
	}
	if (_dec.kind < 0)
		return true;
	// H1940: the sample's own codec (a mixed-codec track: NAV2..NAV6.NMV track 1 sample 2 is 'cvid' in a 'jpeg'
	// track); a codec without a decoder = no video there
	uint32 fourcc = movie.tracks[tr].sampleFourcc(s);
	int kind = Dec::kindOf(fourcc);
	if (kind < 0)
		return true;
	int di = -1;
	if (_dec.kind != kind) {
		for (uint i = 0; i < _alt.size() && di < 0; i++)
			if (_alt[i].kind == kind)
				di = (int)i;
		if (di < 0) {
			Dec d = Dec::forFourcc(fourcc, width, height);
			if (d.kind < 0)
				return true;
			_alt.push_back(d);
			di = (int)_alt.size() - 1;
		}
	}
	bool isJpeg = kind == Dec::kindOf(MKTAG('j', 'p', 'e', 'g'));
	if (isJpeg) {
		Bytes bytes = sample(tr, s);
		Common::Array<JpegField> fields;
		if (!decodeJpegSample(bytes.data(), bytes.size(), fields, err))
			return false;
		rgb.resize(width * height * 3);
		for (uint fi = 0; fi < fields.size(); fi++) {
			const Bytes &px = fields[fi].px;
			const JpegInfo &info = fields[fi].info;
			uint w = info.width, h = info.height;
			for (uint y = 0; y < h; y++) {
				const uint NONE = 0xffffffffu;
				uint rows[2];
				if (fields.size() == 2) {
					rows[0] = y * 2 + fi;
					rows[1] = NONE;
				} else if (h * 2 == height) {
					rows[0] = y * 2;
					rows[1] = y * 2 + 1;
				} else {
					rows[0] = y;
					rows[1] = NONE;
				}
				for (uint ri = 0; ri < 2; ri++) {
					uint dy = rows[ri];
					if (dy >= height)
						continue;
					for (uint x = 0; x < MIN(w, width); x++) {
						uint o = (dy * width + x) * 3;
						switch (info.pixelFormat) {
						case kJpegRGB24:
							memcpy(&rgb[o], &px[(y * w + x) * 3], 3);
							break;
						case kJpegL8:
							rgb[o] = rgb[o + 1] = rgb[o + 2] = px[y * w + x];
							break;
						default:
							break;
						}
					}
				}
			}
		}
	} else {
		// inter frames: decode forward from the current sample, or from the start of the run of samples of
		// this codec (0 in a one-codec track) when seeking back / other track / after a sample of another codec
		const Track &t = movie.tracks[tr];
		uint run = s;
		while (run > 0 && Dec::kindOf(t.sampleFourcc(run - 1)) == kind)
			run--;
		uint from = (_hasCur && _curTrack == tr && _curSample < s && _curSample >= run) ? _curSample + 1 : run;
		Dec &d = di < 0 ? _dec : _alt[di];
		for (uint i = from; i <= s; i++) {
			Bytes bytes = sample(tr, i);
			if (d.cvid) {
				if (!d.cvid->decode(bytes.data(), bytes.size(), err))
					return false;
			} else if (d.rpza) {
				if (!d.rpza->decode(bytes.data(), bytes.size(), err))
					return false;
			}
		}
		// (Rust copy_from_slice: the decoder's frame has the player's size)
		if (d.cvid)
			rgb = d.cvid->rgb;
		else if (d.rpza)
			rgb = d.rpza->rgb;
	}
	_hasCur = true;
	_curTrack = tr;
	_curSample = s;
	shown = true;
	return true;
}

/** Motion-JPEG A: the APP1 'mjpg' header of a field (QuickTime File Format, "Motion-JPEG"): reserved (4), tag 'mjpg',
 * field size, padded field size, offset to next field — the last one when it is not 0 */
static Opt<uint> mjpaNextField(const byte *b, uint len) {
	uint i = 2;
	while (i + 4 <= len && b[i] == 0xff) {
		byte m = b[i + 1];
		uint l = ((uint)b[i + 2] << 8) | b[i + 3];
		if (m == 0xe1 && i + 12 <= len && memcmp(b + i + 8, "mjpg", 4) == 0) {
			if (i + 24 > len)
				return Opt<uint>();
			uint o = READ_BE_UINT32(b + i + 20);
			return o != 0 ? Opt<uint>(o) : Opt<uint>();
		}
		if (m == 0xda)
			return Opt<uint>();
		i += 2 + l;
	}
	return Opt<uint>();
}

bool decodeJpegSample(const byte *bytes, uint len, Common::Array<JpegField> &out, Common::String *err) {
	out.clear();
	Opt<uint> next = mjpaNextField(bytes, len);
	uint offs[2] = {0, len}, ends[2] = {len, len};
	uint nf = 1;
	if (next && *next < len) {
		ends[0] = *next;
		offs[1] = *next;
		nf = 2;
	}
	for (uint f = 0; f < nf; f++) {
		JpegField jf;
		Common::String e;
		if (!jpegDecode(bytes + offs[f], ends[f] - offs[f], jf.px, jf.info, &e))
			return fail(err, "jpeg: " + e);
		out.push_back(jf);
	}
	return true;
}

} // End of namespace XFiles
