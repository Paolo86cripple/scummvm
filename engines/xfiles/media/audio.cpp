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

#include "xfiles/media/audio.h"

namespace XFiles {

static const int32 STEP[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
	143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282,
	1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630,
	9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};
static const int32 INDEX[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

namespace {
struct Ima {
	int32 pred;
	int32 idx;
	Ima() : pred(0), idx(0) {}

	void header(uint16 h) {
		const int32 p = (int16)(h & 0xff80);
		const int32 i = MIN<int32>(h & 0x7f, 88);
		// ffmpeg adpcm_ima_qt: keep the running state when the header repeats it closely
		if (i != idx || ABS(p - pred) > 0x7f) {
			pred = p;
			idx = i;
		}
	}
	int16 nibble(byte n) {
		const int32 step = STEP[idx];
		int32 diff = step >> 3;
		if (n & 4)
			diff += step;
		if (n & 2)
			diff += step >> 1;
		if (n & 1)
			diff += step >> 2;
		const int32 p = (n & 8) ? pred - diff : pred + diff;
		pred = CLIP<int32>(p, -32768, 32767);
		idx = CLIP<int32>(idx + INDEX[n], 0, 88);
		return (int16)pred;
	}
};
}

/** Decode IMA4 packets (34 bytes per channel and packet) into interleaved PCM, continuing the channel states `st`. */
static void ima4(const byte *b, uint len, uint ch, Common::Array<Ima> &st, Common::Array<int16> &out) {
	const uint pk = 34 * ch;
	for (uint po = 0; po + pk <= len; po += pk) {
		const byte *p = b + po;
		const uint base = out.size();
		pcmGrow(out, base + 64 * ch);
		for (uint c = 0; c < ch; c++) {
			const byte *q = p + 34 * c;
			st[c].header(READ_BE_UINT16(q));
			for (uint i = 0; i < 32; i++) {
				const byte x = q[2 + i];
				out[base + (2 * i) * ch + c] = st[c].nibble(x & 15);
				out[base + (2 * i + 1) * ch + c] = st[c].nibble(x >> 4);
			}
		}
	}
}

void pcmGrow(Common::Array<int16> &a, uint n) {
	// (push_back grows the capacity to the next power of two)
	while (a.size() < n)
		a.push_back(0);
	a.resize(n);
}

const Track *soundTrack(const Movie &movie) {
	for (uint i = 0; i < movie.tracks.size(); i++)
		if (movie.tracks[i].handler == kHandlerSound)
			return &movie.tracks[i];
	return nullptr;
}

Pcm audioPlace(const Movie &movie, Pcm pcm) {
	const Track *t = soundTrack(movie);
	if (!t)
		return pcm;
	const uint ch = MAX<uint16>(pcm.channels, 1);
	const uint32 rate = pcm.rate;
	// the last packet may carry padding past the track's length (media duration in sample frames)
	if (t->timescale == rate && t->duration > 0) {
		const uint64 n = t->duration * ch;
		if (n < pcm.samples.size())
			pcm.samples.resize((uint)n);
	}
	// edit list -> movie time: XV sound tracks start at media time 30–60 frames (e.g. 20193.xmv: one edit, media time 34,
	// 680/600 s), so frame 0 of the result is movie time 0
	if (!t->edits.empty() && t->timescale == rate) {
		Common::Array<int16> out;
		for (uint i = 0; i < t->edits.size(); i++) {
			const Edit &e = t->edits[i];
			const uint n = (uint)(e.dur * rate / MAX<uint32>(movie.timescale, 1)) * ch;
			if (e.mediaTime < 0) {
				const uint base = out.size();
				pcmGrow(out, base + n);
				for (uint k = base; k < out.size(); k++)
					out[k] = 0;
			} else {
				const uint s0 = (uint)MIN<uint64>((uint64)e.mediaTime * ch, pcm.samples.size());
				const uint s1 = MIN<uint>(s0 + n, pcm.samples.size());
				for (uint k = s0; k < s1; k++)
					out.push_back(pcm.samples[k]);
			}
		}
		pcm.samples = out;
	}
	return pcm;
}

bool audioDecode(const Movie &movie, const byte *data, uint len, Pcm &out, Common::String *err) {
	const Track *t = soundTrack(movie);
	if (!t) {
		if (err)
			*err = "no sound track";
		return false;
	}
	if (t->snd.isNone()) {
		if (err)
			*err = "no sound description";
		return false;
	}
	const SoundDesc &sd = *t->snd;
	const uint ch = MAX<uint16>(sd.channels, 1);
	Pcm pcm;
	pcm.rate = sd.rate;
	pcm.channels = (uint16)ch;
	Common::Array<Ima> st;
	st.resize(ch);
	for (uint ci = 0; ci < t->chunks.size(); ci++) {
		const uint64 o = t->chunks[ci].off;
		const uint frames = t->chunks[ci].n;
		switch (t->fourcc) {
		case MKTAG('i', 'm', 'a', '4'): {
			const uint64 n = (uint64)((frames + 63) / 64) * 34 * ch;
			if (o + n > len) {
				if (err)
					*err = "ima4 chunk past the end of the file";
				return false;
			}
			ima4(data + o, (uint)n, ch, st, pcm.samples);
			break;
		}
		case MKTAG('t', 'w', 'o', 's'):
		case MKTAG('s', 'o', 'w', 't'):
		case MKTAG('r', 'a', 'w', ' '): {
			const uint bits = sd.bits;
			const uint64 n = (uint64)frames * ch * bits / 8;
			if (o + n > len) {
				if (err)
					*err = "pcm chunk past the end of the file";
				return false;
			}
			const byte *b = data + o;
			if (bits == 8 && t->fourcc == MKTAG('r', 'a', 'w', ' ')) {
				for (uint k = 0; k < n; k++)
					pcm.samples.push_back((int16)(((int16)b[k] - 128) << 8));
			} else if (bits == 8) {
				for (uint k = 0; k < n; k++)
					pcm.samples.push_back((int16)((int16)(int8)b[k] << 8));
			} else if (bits == 16 && t->fourcc == MKTAG('s', 'o', 'w', 't')) {
				for (uint k = 0; k + 2 <= n; k += 2)
					pcm.samples.push_back((int16)READ_LE_UINT16(b + k));
			} else if (bits == 16) {
				for (uint k = 0; k + 2 <= n; k += 2)
					pcm.samples.push_back((int16)READ_BE_UINT16(b + k));
			} else {
				if (err)
					*err = Common::String::format("%u-bit PCM not supported", bits);
				return false;
			}
			break;
		}
		default: {
			if (err) {
				Common::String f;
				for (int k = 3; k >= 0; k--) {
					const byte c = (byte)(t->fourcc >> (8 * k));
					if (c < 0x80)
						f += (char)c;
					else
						f += "\xef\xbf\xbd"; // from_utf8_lossy
				}
				*err = Common::String::format("sound codec \"%s\" not supported", f.c_str());
			}
			return false;
		}
		}
	}
	out = audioPlace(movie, pcm);
	return true;
}

} // End of namespace XFiles
