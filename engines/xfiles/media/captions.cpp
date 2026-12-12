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

#include "xfiles/media/captions.h"
#include "xfiles/media/qt.h"

namespace XFiles {

TextDesc::TextDesc() : displayFlags(0), justify(0), lineH(0), ascent(0), fontId(0), face(0), size(0) {
	bg[0] = bg[1] = bg[2] = 0;
	fg[0] = fg[1] = fg[2] = 0;
	textBox[0] = textBox[1] = textBox[2] = textBox[3] = 0;
}

bool TextDesc::operator==(const TextDesc &o) const {
	return displayFlags == o.displayFlags && justify == o.justify && !memcmp(bg, o.bg, 3) &&
	       !memcmp(textBox, o.textBox, sizeof(textBox)) && lineH == o.lineH && ascent == o.ascent && fontId == o.fontId &&
	       face == o.face && size == o.size && !memcmp(fg, o.fg, 3) && fontName == o.fontName;
}

Caption::Caption() : justify(0), keyed(false), ascent(0), lineH(0), size(0), layer(0) {
	for (int i = 0; i < 4; i++)
		track[i] = textBox[i] = 0;
	for (int i = 0; i < 3; i++)
		fg[i] = bg[i] = 0;
}

bool Caption::operator==(const Caption &o) const {
	return text == o.text && !memcmp(track, o.track, sizeof(track)) && !memcmp(textBox, o.textBox, sizeof(textBox)) &&
	       justify == o.justify && !memcmp(fg, o.fg, 3) && !memcmp(bg, o.bg, 3) && keyed == o.keyed &&
	       ascent == o.ascent && lineH == o.lineH && size == o.size && layer == o.layer;
}

static void rgb(const byte *b, uint len, uint o, byte *out) {
	out[0] = (byte)(qtBe16(b, len, o) >> 8);
	out[1] = (byte)(qtBe16(b, len, o + 2) >> 8);
	out[2] = (byte)(qtBe16(b, len, o + 4) >> 8);
}

static void rect(const byte *b, uint len, uint o, int32 *out) {
	// QuickDraw Rect: top, left, bottom, right
	int32 v[4];
	for (uint i = 0; i < 4; i++)
		v[i] = (int16)qtBe16(b, len, o + 2 * i);
	out[0] = v[1];
	out[1] = v[0];
	out[2] = v[3];
	out[3] = v[2];
}

void appendUtf8(Common::String &s, uint32 cp) {
	if (cp < 0x80) {
		s += (char)cp;
	} else if (cp < 0x800) {
		s += (char)(0xc0 | (cp >> 6));
		s += (char)(0x80 | (cp & 0x3f));
	} else if (cp < 0x10000) {
		s += (char)(0xe0 | (cp >> 12));
		s += (char)(0x80 | ((cp >> 6) & 0x3f));
		s += (char)(0x80 | (cp & 0x3f));
	} else {
		s += (char)(0xf0 | (cp >> 18));
		s += (char)(0x80 | ((cp >> 12) & 0x3f));
		s += (char)(0x80 | ((cp >> 6) & 0x3f));
		s += (char)(0x80 | (cp & 0x3f));
	}
}

static bool isUnicodeWs(uint32 c) {
	return (c >= 0x09 && c <= 0x0d) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
	       c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

/** Decode the UTF-8 character starting at byte i (its length in n); invalid bytes count as one non-space character. */
static uint32 utf8At(const Common::String &s, uint i, uint &n) {
	const byte c = (byte)s[i];
	uint need = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
	if (need == 0 || i + need > s.size()) {
		n = 1;
		return 0xfffd;
	}
	uint32 cp = need == 1 ? c : need == 2 ? (c & 0x1f) : need == 3 ? (c & 0x0f) : (c & 0x07);
	for (uint k = 1; k < need; k++)
		cp = (cp << 6) | ((byte)s[i + k] & 0x3f);
	n = need;
	return cp;
}

Common::String trimUnicode(const Common::String &s) {
	uint a = 0, z = s.size();
	while (a < z) {
		uint n;
		uint32 c = utf8At(s, a, n);
		if (!isUnicodeWs(c))
			break;
		a += n;
	}
	while (z > a) {
		// find the start of the last character
		uint st = z - 1;
		while (st > a && ((byte)s[st] & 0xc0) == 0x80)
			st--;
		uint n;
		uint32 c = utf8At(s, st, n);
		if (st + n != z || !isUnicodeWs(c))
			break;
		z = st;
	}
	return Common::String(s.c_str() + a, z - a);
}

Common::String replaceAll(const Common::String &s, const char *from, const char *to) {
	const uint fl = strlen(from);
	Common::String out;
	uint i = 0;
	while (i < s.size()) {
		if (fl && i + fl <= s.size() && !memcmp(s.c_str() + i, from, fl)) {
			out += to;
			i += fl;
		} else {
			out += s[i];
			i++;
		}
	}
	return out;
}

Opt<TextDesc> TextDesc::parse(const byte *e, uint len) {
	if (len < 58 || READ_BE_UINT32(e + 4) != MKTAG('t', 'e', 'x', 't'))
		return Opt<TextDesc>();
	if (len < 59) // Shiloh indexes e[58]
		return Opt<TextDesc>();
	uint n = e[58];
	TextDesc d;
	if (59 + n <= len)
		for (uint i = 0; i < n; i++)
			appendUtf8(d.fontName, macRoman(e[59 + i]));
	d.displayFlags = qtBe32(e, len, 16);
	d.justify = (int32)qtBe32(e, len, 20);
	rgb(e, len, 24, d.bg);
	rect(e, len, 30, d.textBox);
	d.lineH = qtBe16(e, len, 42);
	d.ascent = qtBe16(e, len, 44);
	d.fontId = qtBe16(e, len, 46);
	d.face = e[48];
	d.size = qtBe16(e, len, 50);
	rgb(e, len, 52, d.fg);
	return d;
}

uint32 macRoman(byte c) {
	static const uint16 HI[128] = {
		0x00c4, 0x00c5, 0x00c7, 0x00c9, 0x00d1, 0x00d6, 0x00dc, 0x00e1,
		0x00e0, 0x00e2, 0x00e4, 0x00e3, 0x00e5, 0x00e7, 0x00e9, 0x00e8,
		0x00ea, 0x00eb, 0x00ed, 0x00ec, 0x00ee, 0x00ef, 0x00f1, 0x00f3,
		0x00f2, 0x00f4, 0x00f6, 0x00f5, 0x00fa, 0x00f9, 0x00fb, 0x00fc,
		0x2020, 0x00b0, 0x00a2, 0x00a3, 0x00a7, 0x2022, 0x00b6, 0x00df,
		0x00ae, 0x00a9, 0x2122, 0x00b4, 0x00a8, 0x2260, 0x00c6, 0x00d8,
		0x221e, 0x00b1, 0x2264, 0x2265, 0x00a5, 0x00b5, 0x2202, 0x2211,
		0x220f, 0x03c0, 0x222b, 0x00aa, 0x00ba, 0x03a9, 0x00e6, 0x00f8,
		0x00bf, 0x00a1, 0x00ac, 0x221a, 0x0192, 0x2248, 0x2206, 0x00ab,
		0x00bb, 0x2026, 0x00a0, 0x00c0, 0x00c3, 0x00d5, 0x0152, 0x0153,
		0x2013, 0x2014, 0x201c, 0x201d, 0x2018, 0x2019, 0x00f7, 0x25ca,
		0x00ff, 0x0178, 0x2044, 0x20ac, 0x2039, 0x203a, 0xfb01, 0xfb02,
		0x2021, 0x00b7, 0x201a, 0x201e, 0x2030, 0x00c2, 0x00ca, 0x00c1,
		0x00cb, 0x00c8, 0x00cd, 0x00ce, 0x00cf, 0x00cc, 0x00d3, 0x00d4,
		0xf8ff, 0x00d2, 0x00da, 0x00db, 0x00d9, 0x0131, 0x02c6, 0x02dc,
		0x00af, 0x02d8, 0x02d9, 0x02da, 0x00b8, 0x02dd, 0x02db, 0x02c7,
	};
	if (c < 0x80)
		return c;
	return HI[c - 0x80];
}

TextSample decodeSample(const byte *b, uint len) {
	TextSample r;
	uint n = qtBe16(b, len, 0);
	if (2 + n <= len)
		for (uint i = 0; i < n; i++)
			appendUtf8(r.text, macRoman(b[2 + i]));
	if (2 + n <= len) {
		Common::Array<Atom> as = qtAtoms(b + 2 + n, len - 2 - n);
		for (uint i = 0; i < as.size(); i++) {
			const Atom &a = as[i];
			if (a.type == MKTAG('t', 'b', 'o', 'x') && a.len >= 8) {
				r.hasTbox = true;
				rect(a.body, a.len, 0, r.tbox);
			} else if (a.type == MKTAG('s', 't', 'y', 'l') && a.len >= 22) {
				// count, then ScrpSTElement records (start char 4, height 2, ascent 2, font 2, face 1+1, size 2, colour 6)
				r.hasStyle = true;
				r.styleSize = qtBe16(a.body, a.len, 2 + 14);
				rgb(a.body, a.len, 2 + 16, r.styleFg);
			}
		}
	}
	return r;
}

namespace {
struct DataReader : SampleReader {
	const byte *data;
	uint len;
	Bytes read(uint64 o, uint32 n) override {
		Bytes b;
		if (o + n <= len) {
			b.resize(n);
			if (n)
				memcpy(b.data(), data + o, n);
		}
		return b;
	}
};
struct Layered {
	int16 layer;
	uint idx;
	Caption c;
};
}

Common::Array<Caption> textCaptions(const Movie &movie, const byte *data, uint len, uint64 tMs) {
	DataReader rd;
	rd.data = data;
	rd.len = len;
	return textCaptionsBy(movie, tMs, rd);
}

Common::Array<Caption> textCaptionsBy(const Movie &movie, uint64 tMs, SampleReader &sample) {
	const uint64 t = tMs * movie.timescale / 1000;
	Common::Array<Layered> out;
	for (uint i = 0; i < movie.tracks.size(); i++) {
		const Track &tr = movie.tracks[i];
		if (tr.handler != kHandlerText || tr.samples.empty())
			continue;
		if (tr.text.isNone())
			continue;
		const TextDesc &d = *tr.text;
		if (d.displayFlags & DF_DONT_DISPLAY)
			continue;
		Opt<uint64> mt = tr.mediaTimeAt(t, movie.timescale);
		if (mt.isNone())
			continue;
		uint s = tr.sampleAt(*mt);
		if (s + 1 >= tr.times.size() && *mt >= MAX<uint64>(tr.duration, 1))
			continue;
		const QtRange &smp = tr.samples[s];
		Bytes bytes = sample.read(smp.off, smp.n);
		TextSample ts = decodeSample(bytes.data(), bytes.size());
		const int32 *b = ts.hasTbox ? ts.tbox : d.textBox;
		Layered l;
		l.layer = tr.layer;
		l.idx = i;
		Caption &c = l.c;
		c.text = ts.text;
		c.track[0] = tr.tx;
		c.track[1] = tr.ty;
		c.track[2] = tr.tx + (int32)tr.trackW;
		c.track[3] = tr.ty + (int32)tr.trackH;
		c.textBox[0] = tr.tx + b[0];
		c.textBox[1] = tr.ty + b[1];
		c.textBox[2] = tr.tx + b[2];
		c.textBox[3] = tr.ty + b[3];
		c.justify = d.justify;
		c.size = ts.hasStyle ? ts.styleSize : d.size;
		memcpy(c.fg, ts.hasStyle ? ts.styleFg : d.fg, 3);
		memcpy(c.bg, d.bg, 3);
		c.keyed = (d.displayFlags & DF_KEYED_TEXT) != 0;
		c.ascent = d.ascent;
		c.lineH = d.lineH;
		c.layer = tr.layer;
		out.push_back(l);
	}
	stableSort(out, [](const Layered &x, const Layered &y) {
		if (x.layer != y.layer)
			return x.layer > y.layer;
		return x.idx < y.idx;
	});
	Common::Array<Caption> r;
	for (uint i = 0; i < out.size(); i++)
		r.push_back(out[i].c);
	return r;
}

bool hasCaptions(const Movie &movie) {
	for (uint i = 0; i < movie.tracks.size(); i++)
		if (movie.tracks[i].handler == kHandlerText && movie.tracks[i].text.isSome())
			return true;
	return false;
}

/** Rust `str::trim().parse::<u64>()`. */
static bool parseU64(const Common::String &s0, uint64 &out) {
	Common::String s = trimUnicode(s0);
	uint i = 0;
	if (i < s.size() && s[i] == '+')
		i++;
	if (i >= s.size())
		return false;
	uint64 v = 0;
	for (; i < s.size(); i++) {
		if (s[i] < '0' || s[i] > '9')
			return false;
		uint64 nv = v * 10 + (uint64)(s[i] - '0');
		if (v > 0xffffffffffffffffULL / 10 || nv < v * 10)
			return false;
		v = nv;
	}
	out = v;
	return true;
}

static Opt<uint64> srtTime(const Common::String &s0) {
	Common::String s = replaceAll(trimUnicode(s0), ".", ",");
	Common::String hms = s, ms = "0";
	const char *comma = strchr(s.c_str(), ',');
	if (comma) {
		hms = Common::String(s.c_str(), comma);
		ms = Common::String(comma + 1);
	}
	Common::Array<uint64> p;
	{
		uint st = 0;
		for (uint i = 0; i <= hms.size(); i++) {
			if (i == hms.size() || hms[i] == ':') {
				uint64 v;
				if (!parseU64(Common::String(hms.c_str() + st, i - st), v))
					return Opt<uint64>();
				p.push_back(v);
				st = i + 1;
			}
		}
	}
	uint64 h, m, sec;
	if (p.size() == 3) {
		h = p[0];
		m = p[1];
		sec = p[2];
	} else if (p.size() == 2) {
		h = 0;
		m = p[0];
		sec = p[1];
	} else {
		return Opt<uint64>();
	}
	uint64 msv;
	if (!parseU64(ms, msv))
		return Opt<uint64>();
	return ((h * 60 + m) * 60 + sec) * 1000 + msv;
}

/** Rust `str::lines()`: split at '\n', a trailing '\r' stripped, no empty last line. */
static Common::StringArray lines(const Common::String &s) {
	Common::StringArray out;
	uint st = 0;
	for (uint i = 0; i < s.size(); i++)
		if (s[i] == '\n') {
			Common::String l(s.c_str() + st, i - st);
			if (!l.empty() && l.lastChar() == '\r')
				l.deleteLastChar();
			out.push_back(l);
			st = i + 1;
		}
	if (st < s.size()) {
		Common::String l(s.c_str() + st, s.size() - st);
		if (!l.empty() && l.lastChar() == '\r')
			l.deleteLastChar();
		out.push_back(l);
	}
	return out;
}

static Common::String joinLines(const Common::StringArray &v, uint from) {
	Common::String r;
	for (uint i = from; i < v.size(); i++) {
		if (i > from)
			r += '\n';
		r += v[i];
	}
	return r;
}

Common::Array<Cue> parseSrt(const Common::String &src0) {
	Common::String src = src0;
	// trim_start_matches('\u{feff}')
	while (src.size() >= 3 && (byte)src[0] == 0xef && (byte)src[1] == 0xbb && (byte)src[2] == 0xbf)
		src = Common::String(src.c_str() + 3);
	src = replaceAll(replaceAll(src, "\r\n", "\n"), "\r", "\n");
	Common::Array<Cue> out;
	uint st = 0;
	for (;;) {
		const char *nn = strstr(src.c_str() + st, "\n\n");
		uint end = nn ? (uint)(nn - src.c_str()) : src.size();
		Common::String block(src.c_str() + st, end - st);
		Common::StringArray all = lines(block), ls;
		for (uint i = 0; i < all.size(); i++)
			if (!trimUnicode(all[i]).empty())
				ls.push_back(all[i]);
		int ti = -1;
		for (uint i = 0; i < ls.size(); i++)
			if (strstr(ls[i].c_str(), "-->")) {
				ti = (int)i;
				break;
			}
		if (ti >= 0) {
			const char *arrow = strstr(ls[ti].c_str(), "-->");
			Common::String a(ls[ti].c_str(), arrow);
			Common::String b0(arrow + 3);
			// a position spec after the end time ("X1:...") is ignored
			Common::String bt = trimUnicode(b0), b;
			for (uint i = 0; i < bt.size(); i++) {
				uint n;
				if (isUnicodeWs(utf8At(bt, i, n)))
					break;
				b += bt[i];
			}
			Opt<uint64> start = srtTime(a), stop = srtTime(b);
			if (start.isSome() && stop.isSome())
				out.push_back(Cue(*start, *stop, joinLines(ls, ti + 1)));
		}
		if (!nn)
			break;
		st = end + 2;
	}
	return out;
}

Opt<Common::String> cueAt(const Common::Array<Cue> &cues, uint64 tMs) {
	Common::String r;
	bool any = false;
	for (uint i = 0; i < cues.size(); i++) {
		const Cue &c = cues[i];
		if (c.start <= tMs && tMs < c.end) {
			if (any)
				r += '\n';
			r += c.text;
			any = true;
		}
	}
	if (!any)
		return Opt<Common::String>();
	return r;
}

namespace {
struct EditSpan {
	uint64 at;
	int64 mt0;
	uint64 dur;
};
}

Common::Array<Cue> movieCues(const Movie &movie, const byte *data, uint len) {
	const uint64 mts = MAX<uint32>(movie.timescale, 1);
	Common::Array<Cue> out;
	for (uint k = 0; k < movie.tracks.size(); k++) {
		const Track &tr = movie.tracks[k];
		if (tr.handler != kHandlerText)
			continue;
		// walk the edit list: each non-empty edit shows media [media_time, media_time + dur) at movie time `at`
		Common::Array<EditSpan> edits;
		if (tr.edits.empty()) {
			EditSpan e = {0, 0, tr.duration * mts / tr.timescale};
			edits.push_back(e);
		} else {
			uint64 at = 0;
			for (uint i = 0; i < tr.edits.size(); i++) {
				EditSpan e = {at, tr.edits[i].mediaTime, tr.edits[i].dur};
				edits.push_back(e);
				at += tr.edits[i].dur;
			}
		}
		for (uint ei = 0; ei < edits.size(); ei++) {
			const EditSpan &e = edits[ei];
			if (e.mt0 < 0)
				continue;
			const uint64 ts = tr.timescale;
			const uint64 m0 = (uint64)e.mt0, m1 = (uint64)e.mt0 + e.dur * ts / mts;
			for (uint s = 0; s < tr.samples.size(); s++) {
				const uint64 s0 = tr.times[s];
				const uint64 s1 = s + 1 < tr.times.size() ? tr.times[s + 1] : tr.duration;
				const uint64 a = MAX(s0, m0), b = MIN(s1, m1);
				if (a >= b)
					continue;
				const QtRange &smp = tr.samples[s];
				const byte *bytes = nullptr;
				uint n = 0;
				if (smp.off + smp.n <= len) {
					bytes = data + smp.off;
					n = smp.n;
				}
				Common::String text = trimUnicode(replaceAll(decodeSample(bytes, n).text, "\r", "\n"));
				if (text.empty())
					continue;
				const uint64 sa = (e.at * 1000 / mts) + (a - m0) * 1000 / ts;
				const uint64 sb = (e.at * 1000 / mts) + (b - m0) * 1000 / ts;
				out.push_back(Cue(sa, sb, text));
			}
		}
	}
	stableSort(out, [](const Cue &x, const Cue &y) {
		if (x.start != y.start)
			return x.start < y.start;
		return x.end < y.end;
	});
	return out;
}

static Common::String srtStamp(uint64 ms) {
	return Common::String::format("%02u:%02u:%02u,%03u", (uint)(ms / 3600000), (uint)(ms / 60000 % 60), (uint)(ms / 1000 % 60),
	                              (uint)(ms % 1000));
}

Common::String writeSrt(const Common::Array<Cue> &cues) {
	Common::String s;
	for (uint i = 0; i < cues.size(); i++) {
		const Cue &c = cues[i];
		s += Common::String::format("%u\n", i + 1);
		s += srtStamp(c.start);
		s += " --> ";
		s += srtStamp(c.end);
		s += "\n";
		s += c.text;
		s += "\n\n";
	}
	return s;
}

} // End of namespace XFiles
