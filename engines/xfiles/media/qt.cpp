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

#include "xfiles/media/qt.h"
#include "xfiles/media/inflate.h"

namespace XFiles {

uint16 qtBe16(const byte *b, uint len, uint o) {
	if ((uint64)o + 2 > len)
		return 0;
	return READ_BE_UINT16(b + o);
}

uint32 qtBe32(const byte *b, uint len, uint o) {
	if ((uint64)o + 4 > len)
		return 0;
	return READ_BE_UINT32(b + o);
}

static uint64 be64(const byte *b, uint len, uint o) {
	return ((uint64)qtBe32(b, len, o) << 32) | qtBe32(b, len, o + 4);
}

Common::Array<Atom> qtAtoms(const byte *b, uint len) {
	Common::Array<Atom> out;
	uint64 o = 0;
	while (o + 8 <= len) {
		uint64 sz = qtBe32(b, len, (uint)o);
		uint32 typ = READ_BE_UINT32(b + o + 4);
		uint64 hdr = 8;
		if (sz == 1) {
			sz = be64(b, len, (uint)o + 8);
			hdr = 16;
		} else if (sz == 0) {
			sz = len - o;
		}
		if (sz < hdr || o + sz > len)
			break;
		Atom a;
		a.type = typ;
		a.body = b + o + hdr;
		a.len = (uint)(sz - hdr);
		out.push_back(a);
		o += sz;
	}
	return out;
}

static bool child(const byte *b, uint len, uint32 t, const byte *&body, uint &blen) {
	Common::Array<Atom> a = qtAtoms(b, len);
	for (uint i = 0; i < a.size(); i++)
		if (a[i].type == t) {
			body = a[i].body;
			blen = a[i].len;
			return true;
		}
	return false;
}

bool Movie::open(const Common::Path &path, Movie &out, Common::String *err) {
	Bytes d;
	Common::String e;
	if (!ioRead(path, d, &e)) {
		if (err)
			*err = e;
		return false;
	}
	if (!Movie::parse(d.data(), d.size(), out)) {
		if (err)
			*err = Common::String::format("%s: not a QuickTime movie", path.toString(Common::Path::kNativeSeparator).c_str());
		return false;
	}
	return true;
}

bool Movie::openHeader(const Common::Path &path, Movie &out, Common::String *err) {
	const Common::String disp = path.toString(Common::Path::kNativeSeparator);
	int64 isize = ioSize(path);
	if (isize < 0) {
		if (err)
			*err = Common::String::format("%s: cannot open", disp.c_str());
		return false;
	}
	uint64 size = (uint64)isize;
	uint64 o = 0;
	while (o + 8 <= size) {
		Bytes h;
		if (!ioReadRange(path, o, 16, h)) {
			if (err)
				*err = Common::String::format("%s: read error", disp.c_str());
			return false;
		}
		if (h.size() < 8)
			break; // Shiloh indexes h[4..8] (a short read cannot happen below `size`)
		uint64 sz = qtBe32(h.data(), h.size(), 0);
		uint32 typ = READ_BE_UINT32(h.data() + 4);
		if (sz == 1) {
			sz = be64(h.data(), h.size(), 8);
		} else if (sz == 0) {
			sz = size - o;
		}
		if (sz < 8 || o + sz > size)
			break;
		if (typ == MKTAG('m', 'o', 'o', 'v')) {
			Bytes d;
			if (!ioReadRange(path, o, (uint32)sz, d)) {
				if (err)
					*err = Common::String::format("%s: read error", disp.c_str());
				return false;
			}
			if (!Movie::parse(d.data(), d.size(), out)) {
				if (err)
					*err = Common::String::format("%s: not a QuickTime movie", disp.c_str());
				return false;
			}
			return true;
		}
		o += sz;
	}
	if (err)
		*err = Common::String::format("%s: not a QuickTime movie", disp.c_str());
	return false;
}

bool Movie::parse(const byte *d, uint len, Movie &out) {
	const byte *moov;
	uint moovLen;
	if (!child(d, len, MKTAG('m', 'o', 'o', 'v'), moov, moovLen))
		return false;
	// H2210: a compressed movie header — moov holds cmov { dcom 'zlib', cmvd { u32 size, zlib stream } } whose
	// inflated bytes are the real moov atom (QuickTime File Format spec; XN/25949.XMV, Smolnikoff's lair View
	// 0x1549 background, is the game's only such file). Sample offsets stay file offsets.
	const byte *cmov;
	uint cmovLen;
	if (child(moov, moovLen, MKTAG('c', 'm', 'o', 'v'), cmov, cmovLen)) {
		const byte *dcom, *cmvd;
		uint dcomLen, cmvdLen;
		if (!child(cmov, cmovLen, MKTAG('d', 'c', 'o', 'm'), dcom, dcomLen) || dcomLen < 4)
			return false;
		if (READ_BE_UINT32(dcom) != MKTAG('z', 'l', 'i', 'b'))
			return false;
		if (!child(cmov, cmovLen, MKTAG('c', 'm', 'v', 'd'), cmvd, cmvdLen) || cmvdLen < 4)
			return false;
		Bytes inner;
		if (!zlib(cmvd + 4, cmvdLen - 4, inner))
			return false;
		if (inner.size() != qtBe32(cmvd, cmvdLen, 0))
			return false;
		const byte *m2, *c2;
		uint m2Len, c2Len;
		if (child(inner.data(), inner.size(), MKTAG('m', 'o', 'o', 'v'), m2, m2Len) &&
		    child(m2, m2Len, MKTAG('c', 'm', 'o', 'v'), c2, c2Len))
			return false;
		return Movie::parse(inner.data(), inner.size(), out);
	}
	const byte *mvhd;
	uint mvhdLen;
	if (!child(moov, moovLen, MKTAG('m', 'v', 'h', 'd'), mvhd, mvhdLen) || mvhdLen < 1)
		return false;
	uint32 timescale;
	uint64 duration;
	if (mvhd[0] == 1) {
		timescale = qtBe32(mvhd, mvhdLen, 20);
		duration = be64(mvhd, mvhdLen, 24);
	} else {
		timescale = qtBe32(mvhd, mvhdLen, 12);
		duration = qtBe32(mvhd, mvhdLen, 16);
	}
	out = Movie();
	Common::Array<Atom> as = qtAtoms(moov, moovLen);
	for (uint i = 0; i < as.size(); i++) {
		if (as[i].type == MKTAG('t', 'r', 'a', 'k')) {
			Track tr;
			if (Track::parse(as[i].body, as[i].len, tr))
				out.tracks.push_back(tr);
		}
	}
	out.timescale = MAX<uint32>(timescale, 1);
	out.duration = duration;
	return true;
}

uint64 Movie::durationMs() const {
	return duration * 1000 / timescale;
}

bool Movie::videoSampleAt(uint64 tMs, uint &track, uint &sample) const {
	uint64 t = tMs * timescale / 1000; // movie timescale
	for (uint i = 0; i < tracks.size(); i++) {
		const Track &tr = tracks[i];
		if (tr.handler != kHandlerVideo || tr.samples.empty())
			continue;
		Opt<uint64> mt = tr.mediaTimeAt(t, timescale);
		if (mt.isSome()) {
			track = i;
			sample = tr.sampleAt(*mt);
			return true;
		}
	}
	return false;
}

namespace {
struct Run {
	uint first;
	uint32 per;
	uint32 desc;
};
}

bool Track::parse(const byte *trak, uint len, Track &out) {
	const byte *mdia, *mdhd, *hdlr;
	uint mdiaLen, mdhdLen, hdlrLen;
	if (!child(trak, len, MKTAG('m', 'd', 'i', 'a'), mdia, mdiaLen))
		return false;
	if (!child(mdia, mdiaLen, MKTAG('m', 'd', 'h', 'd'), mdhd, mdhdLen) || mdhdLen < 1)
		return false;
	uint32 timescale;
	uint64 duration;
	if (mdhd[0] == 1) {
		timescale = qtBe32(mdhd, mdhdLen, 20);
		duration = be64(mdhd, mdhdLen, 24);
	} else {
		timescale = qtBe32(mdhd, mdhdLen, 12);
		duration = qtBe32(mdhd, mdhdLen, 16);
	}
	if (!child(mdia, mdiaLen, MKTAG('h', 'd', 'l', 'r'), hdlr, hdlrLen) || hdlrLen < 12)
		return false;
	Handler handler;
	switch (READ_BE_UINT32(hdlr + 8)) {
	case MKTAG('v', 'i', 'd', 'e'): handler = kHandlerVideo; break;
	case MKTAG('s', 'o', 'u', 'n'): handler = kHandlerSound; break;
	case MKTAG('t', 'e', 'x', 't'): handler = kHandlerText; break;
	default: handler = kHandlerOther; break;
	}
	Common::Array<Edit> edits;
	const byte *edts, *elst;
	uint edtsLen, elstLen;
	if (child(trak, len, MKTAG('e', 'd', 't', 's'), edts, edtsLen) && child(edts, edtsLen, MKTAG('e', 'l', 's', 't'), elst, elstLen)) {
		uint n = qtBe32(elst, elstLen, 4);
		for (uint i = 0; i < n; i++) {
			uint o = 8 + 12 * i;
			edits.push_back(Edit(qtBe32(elst, elstLen, o), (int64)(int32)qtBe32(elst, elstLen, o + 4)));
		}
	}
	const byte *minf, *stbl, *stsd;
	uint minfLen, stblLen, stsdLen;
	if (!child(mdia, mdiaLen, MKTAG('m', 'i', 'n', 'f'), minf, minfLen) || !child(minf, minfLen, MKTAG('s', 't', 'b', 'l'), stbl, stblLen))
		return false;
	if (!child(stbl, stblLen, MKTAG('s', 't', 's', 'd'), stsd, stsdLen) || stsdLen < 8)
		return false;
	const byte *e = stsd + 8;
	uint eLen = stsdLen - 8;
	if (eLen < 8) // Shiloh: `e.get(4)?` then e[5..7]
		return false;
	uint32 fourcc = READ_BE_UINT32(e + 4);
	uint16 width = 0, height = 0;
	Opt<SoundDesc> snd;
	Opt<TextDesc> text;
	switch (handler) {
	case kHandlerVideo:
		width = qtBe16(e, eLen, 32);
		height = qtBe16(e, eLen, 34);
		break;
	case kHandlerSound: {
		uint16 ver = qtBe16(e, eLen, 16);
		SoundDesc s;
		s.channels = qtBe16(e, eLen, 24);
		s.bits = qtBe16(e, eLen, 26);
		s.rate = qtBe32(e, eLen, 32) >> 16;
		s.samplesPerPacket = 1;
		s.bytesPerPacket = 0;
		if (ver >= 1) {
			s.samplesPerPacket = qtBe32(e, eLen, 36);
			s.bytesPerPacket = qtBe32(e, eLen, 40);
		}
		snd = s;
		break;
	}
	case kHandlerText:
		text = TextDesc::parse(e, eLen);
		break;
	default:
		break;
	}
	// sample sizes
	const byte *stsz;
	uint stszLen;
	if (!child(stbl, stblLen, MKTAG('s', 't', 's', 'z'), stsz, stszLen))
		return false;
	uint32 fixed = qtBe32(stsz, stszLen, 4);
	uint n = qtBe32(stsz, stszLen, 8);
	// a sound track counts every sound frame as a sample (XS/80788.mus: 4 276 224) and is read by chunks
	// (`audio::decode`): no per-sample table for it — robustness: the table took ~100 MB per parsed .mus, kept by
	// every cached MoviePlayer
	const bool perSample = handler != kHandlerSound;
	if (!perSample)
		n = 0;
	Common::Array<uint32> sizes;
	sizes.resize(n);
	for (uint i = 0; i < n; i++)
		sizes[i] = fixed != 0 ? fixed : qtBe32(stsz, stszLen, 12 + 4 * i);
	// chunk offsets
	Common::Array<uint64> offs;
	const byte *stco;
	uint stcoLen;
	if (child(stbl, stblLen, MKTAG('s', 't', 'c', 'o'), stco, stcoLen)) {
		uint c = qtBe32(stco, stcoLen, 4);
		for (uint i = 0; i < c; i++)
			offs.push_back(qtBe32(stco, stcoLen, 8 + 4 * i));
	} else if (child(stbl, stblLen, MKTAG('c', 'o', '6', '4'), stco, stcoLen)) {
		uint c = qtBe32(stco, stcoLen, 4);
		for (uint i = 0; i < c; i++)
			offs.push_back(be64(stco, stcoLen, 8 + 8 * i));
	} else {
		return false;
	}
	// sample-to-chunk
	const byte *stsc;
	uint stscLen;
	if (!child(stbl, stblLen, MKTAG('s', 't', 's', 'c'), stsc, stscLen))
		return false;
	Common::Array<Run> runs;
	{
		uint c = qtBe32(stsc, stscLen, 4);
		for (uint i = 0; i < c; i++) {
			Run r;
			r.first = qtBe32(stsc, stscLen, 8 + 12 * i);
			r.per = qtBe32(stsc, stscLen, 12 + 12 * i);
			r.desc = qtBe32(stsc, stscLen, 16 + 12 * i);
			runs.push_back(r);
		}
	}
	// every sample description's codec (stsd entries: size, data format, ...)
	Common::Array<uint32> descs;
	uint64 eo = 0;
	uint32 nd = qtBe32(stsd, stsdLen, 4);
	for (uint32 k = 0; k < nd; k++) {
		if (8 + eo > stsdLen)
			break;
		const byte *dd = stsd + 8 + eo;
		uint ddLen = stsdLen - 8 - (uint)eo;
		if (ddLen < 8)
			break;
		descs.push_back(READ_BE_UINT32(dd + 4));
		uint32 sz = qtBe32(dd, ddLen, 0);
		if (sz < 8)
			break;
		eo += sz;
	}
	bool mixed = false;
	if (perSample)
		for (uint k = 0; k < descs.size(); k++)
			if (descs[k] != fourcc)
				mixed = true;
	Common::Array<uint32> sampleCodecs;
	Common::Array<QtRange> samples;
	samples.reserve(n);
	Common::Array<QtRange> chunks;
	chunks.reserve(offs.size());
	uint si = 0;
	for (uint ci = 0; ci < offs.size(); ci++) {
		uint64 off = offs[ci];
		uint chunkNo = ci + 1;
		const Run *run = nullptr;
		for (int k = (int)runs.size() - 1; k >= 0; k--)
			if (runs[k].first <= chunkNo) {
				run = &runs[k];
				break;
			}
		uint32 per = run ? run->per : 1;
		uint32 codec = fourcc;
		if (run) {
			uint idx = (uint)(run->desc - 1); // wrapping_sub
			if (idx < descs.size())
				codec = descs[idx];
		}
		chunks.push_back(QtRange(off, per));
		uint64 o = off;
		for (uint32 k = 0; k < per; k++) {
			if (si >= n)
				break;
			if (mixed)
				sampleCodecs.push_back(codec);
			samples.push_back(QtRange(o, sizes[si]));
			o += sizes[si];
			si++;
		}
	}
	// sample times
	const byte *stts;
	uint sttsLen;
	if (!child(stbl, stblLen, MKTAG('s', 't', 't', 's'), stts, sttsLen))
		return false;
	Common::Array<uint64> times;
	times.reserve(n);
	uint64 t = 0;
	uint nt = perSample ? qtBe32(stts, sttsLen, 4) : 0;
	for (uint i = 0; i < nt; i++) {
		uint32 cnt = qtBe32(stts, sttsLen, 8 + 8 * i), delta = qtBe32(stts, sttsLen, 12 + 8 * i);
		for (uint32 k = 0; k < cnt; k++) {
			times.push_back(t);
			t += delta;
		}
	}
	// times.resize(samples.len(), t)
	if (times.size() > samples.size())
		times.resize(samples.size());
	while (times.size() < samples.size())
		times.push_back(t);
	const byte *tkhd;
	uint tkhdLen;
	if (!child(trak, len, MKTAG('t', 'k', 'h', 'd'), tkhd, tkhdLen)) {
		tkhd = nullptr;
		tkhdLen = 0;
	}
	out = Track();
	out.handler = handler;
	out.fourcc = fourcc;
	out.width = width;
	out.height = height;
	out.timescale = MAX<uint32>(timescale, 1);
	out.duration = duration;
	out.edits = edits;
	out.samples = samples;
	out.times = times;
	out.snd = snd;
	out.chunks = chunks;
	out.enabled = tkhdLen < 4 || (tkhd[3] & 1) != 0;
	out.layer = (int16)qtBe16(tkhd, tkhdLen, 32);
	out.tx = (int32)qtBe32(tkhd, tkhdLen, 64) >> 16;
	out.ty = (int32)qtBe32(tkhd, tkhdLen, 68) >> 16;
	out.trackW = qtBe32(tkhd, tkhdLen, 76) >> 16;
	out.trackH = qtBe32(tkhd, tkhdLen, 80) >> 16;
	out.text = text;
	out.sampleCodecs = sampleCodecs;
	{
		uint32 sz = qtBe32(e, eLen, 0);
		uint l = MIN<uint>(sz, eLen);
		out.stsdEntry.resize(l);
		if (l)
			memcpy(out.stsdEntry.data(), e, l);
	}
	return true;
}

uint32 Track::sampleFourcc(uint s) const {
	return s < sampleCodecs.size() ? sampleCodecs[s] : fourcc;
}

Opt<uint64> Track::mediaTimeAt(uint64 t, uint32 mts) const {
	if (edits.empty()) {
		uint64 m = t * timescale / mts;
		if (m < MAX<uint64>(duration, 1))
			return m;
		return Opt<uint64>();
	}
	uint64 start = 0;
	for (uint i = 0; i < edits.size(); i++) {
		const Edit &e = edits[i];
		if (t < start + e.dur) {
			if (e.mediaTime < 0)
				return Opt<uint64>();
			return (uint64)e.mediaTime + (t - start) * timescale / mts;
		}
		start += e.dur;
	}
	return Opt<uint64>();
}

uint Track::sampleAt(uint64 mt) const {
	// Rust's slice::binary_search (1.97): Ok(the last index whose time == mt), Err(insertion point); Err(0) -> 0,
	// Err(i) -> i - 1. Both: the last sample whose start <= mt, or 0.
	uint lo = 0, hi = times.size();
	while (lo < hi) {
		uint mid = lo + (hi - lo) / 2;
		if (times[mid] <= mt)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo == 0 ? 0 : lo - 1;
}

} // End of namespace XFiles
