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

#include "common/endian.h"
#include "xfiles/media/pcmcache.h"

namespace XFiles {

const char *const PCMCACHE_SUBDIR = "qdmc-v1";

static Opt<Common::Path> g_cacheDir;

void pcmCacheSetDir(const Common::Path &p) {
	g_cacheDir = p;
}

Opt<Common::Path> pcmCacheDir() {
	return g_cacheDir;
}

Common::String pcmCacheKey(const Common::Path &movie) {
	const Common::String name = pathFileName(movie);
	const Common::Path parent = pathParent(movie);
	const Common::String d = pathFileName(parent);
	Common::String k = (!parent.empty() && !d.empty()) ? d + "/" + name : name;
	k.toLowercase();
	return k;
}

uint64 fnv64(const byte *b, uint len) {
	uint64 h = 0xcbf29ce484222325ULL;
	for (uint i = 0; i < len; i++) {
		h ^= b[i];
		h *= 0x00000100000001b3ULL;
	}
	return h;
}

void pcmCachePaths(const Common::Path &dir, const Common::String &key, Common::Path &wav, Common::Path &json) {
	Common::Path base = pathJoin(dir, PCMCACHE_SUBDIR).join(Common::Path(key, '/'));
	wav = base.append(".wav");
	json = base.append(".json");
}

static void put16(Bytes &b, uint16 v) {
	b.push_back((byte)v);
	b.push_back((byte)(v >> 8));
}

static void put32(Bytes &b, uint32 v) {
	put16(b, (uint16)v);
	put16(b, (uint16)(v >> 16));
}

static void putTag(Bytes &b, const char *t) {
	for (uint i = 0; t[i]; i++)
		b.push_back((byte)t[i]);
}

Bytes wavBytes(const Pcm &p) {
	const uint32 ch = MAX<uint16>(p.channels, 1);
	const uint32 data = p.samples.size() * 2;
	Bytes b;
	b.reserve(44 + data);
	putTag(b, "RIFF");
	put32(b, 36 + data);
	putTag(b, "WAVEfmt ");
	put32(b, 16);
	put16(b, 1);
	put16(b, (uint16)ch);
	put32(b, p.rate);
	put32(b, p.rate * ch * 2);
	put16(b, (uint16)(ch * 2));
	put16(b, 16);
	putTag(b, "data");
	put32(b, data);
	for (uint i = 0; i < p.samples.size(); i++)
		put16(b, (uint16)p.samples[i]);
	return b;
}

bool parseWav(const byte *b, uint len, Pcm &out) {
	if (len < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4))
		return false;
	uint64 o = 12;
	bool fmt = false;
	uint16 channels = 0;
	uint32 rate = 0;
	while (o + 8 <= len) {
		const byte *id = b + o;
		const uint32 n = READ_LE_UINT32(b + o + 4);
		const uint64 body = o + 8;
		if (!memcmp(id, "fmt ", 4)) {
			if (body + 16 > len)
				return false;
			const uint16 tag = READ_LE_UINT16(b + body), ch = READ_LE_UINT16(b + body + 2), bits = READ_LE_UINT16(b + body + 14);
			const uint32 r = READ_LE_UINT32(b + body + 4);
			if (tag != 1 || bits != 16 || ch == 0)
				return false;
			fmt = true;
			channels = ch;
			rate = r;
		} else if (!memcmp(id, "data", 4)) {
			if (!fmt)
				return false;
			const uint64 end = MIN<uint64>(body + n, len);
			out = Pcm();
			out.rate = rate;
			out.channels = channels;
			for (uint64 k = body; k + 2 <= end; k += 2)
				out.samples.push_back((int16)READ_LE_UINT16(b + k));
			return true;
		}
		o = body + n + (n & 1);
	}
	return false;
}

} // End of namespace XFiles
