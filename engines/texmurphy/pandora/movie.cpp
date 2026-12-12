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
 */

#include "texmurphy/pandora/pandora.h"

// The decoder of the movies of TEX4.EXE. It leaves everything as the program does: all
// registers but the flags, and the variables, because the rest of the player uses them.

namespace TexMurphy {

using Host::CPU;
using Host::Dos;

enum {
	// Huffman codes.
	kRingSize = 0xd0fc5,
	kShortest = 0xd0fd1,
	kLevels = 0xf97e4,
	kSize = 0xf97f0,
	kRead = 0xc43ac,
	kRingEnd = 0xc43b0,

	// Pictures.
	kPitch = 0xc4398,
	kRunLeft = 0xc43a0,
	kRowLeft = 0xc43a4,
	kPart = 0xc43b4,
	kEndOfRow = 0x321e2,

	// Sound.
	kEscape = 0xd602c,
	kSoundStart = 0xd6030,
	kWidth = 0xd6034,
	kMask = 0xd6040,
	kAbove = 0xd604c,
	kSign = 0xd6058,
	kBelow = 0xd6064,
	kLast = 0xd6070,
	kRepeat = 0xd607c,
	kBytes = 0xd6088,
	kBits = 0xd608c,
	kChannels = 0xd6090,
	kSigned = 0xd6094,
	kPosition = 0xd6098,
	kShift = 0xd609c,

	// The sound driver.
	kDrivers = 0xeba20,
	kStartSound = 0x39e16, ///< Where it asks for the count.
	kMovieSound = 0x16
};

static uint32 get(Dos &d, uint32 a) {
	return d.cpu().read32(a + Dos::kProgram);
}

static void put(Dos &d, uint32 a, uint32 v) {
	d.cpu().write32(a + Dos::kProgram, v);
}

/** 0x32080: from the ring at ESI that ends at EDX to words at EDI, until ECX bytes are read. */
static void decode(Dos &d) {
	if (d.listener())
		d.listener()->onMovieFrame();
	CPU &c = d.cpu();
	uint32 from = c._r[CPU::kESI], to = c._r[CPU::kEDI];
	const uint32 end = c._r[CPU::kEDX], ring = get(d, kRingSize), shortest = get(d, kShortest);
	const uint32 levels = get(d, kLevels);
	const int32 size = c._r[CPU::kECX];
	if (shortest - 1 > 31)
		c.fail("shortest code", shortest);
	put(d, kRingEnd, end);
	put(d, kSize, size);
	int32 read = 0;
	uint32 next = c.read32(from), have = 32;
	from += 4;
	auto more = [&]() {
		next = c.read32(from);
		from += 4;
		read += 4;
		have = 32;
		if (from >= end)
			from -= ring;
	};
	do {
		uint32 code = 0, bits = shortest;
		if (have <= bits) {
			bits -= have;
			code = next >> (32 - have);
			more();
		}
		have -= bits;
		code = (uint32)(((uint64)code << 32 | next) >> (32 - bits));
		next = bits == 32 ? next : next << bits;
		uint32 level = levels;
		while ((int32)code > (int32)c.read32(level + 4)) {
			level += 12;
			code = code << 1 | next >> 31;
			next <<= 1;
			if (--have == 0)
				more();
		}
		code -= c.read32(level);
		const uint16 value = c.read16(c.read32(level + 8) + code * 2);
		c.write16(to, value);
		c._r[CPU::kEAX] = (code & 0xffff0000) | value;
		to += 2;
	} while (read <= size);
	put(d, kRead, read);
	c._r[CPU::kECX] = read;
	c._r[CPU::kEDX] = next;
	c._r[CPU::kESI] = from;
	c._r[CPU::kEDI] = to;
}

static uint32 endOfRow(Dos &d, uint32 to) {
	d.cpu()._r[CPU::kEDI] = to;
	d.cpu().callFunction(kEndOfRow + Dos::kProgram);
	return d.cpu()._r[CPU::kEDI];
}

/** 0x322f3: blocks of the color AL, or blocks that stay as they are; AH is how many. */
static void fill(Dos &d) {
	CPU &c = d.cpu();
	uint32 to = c._r[CPU::kEDI];
	const uint32 value = c._r[CPU::kEAX];
	const uint32 high = (value >> 8) & 0xff;
	uint32 run = high < 0x3b ? high + 1 : 0x80 << ((high - 0x3b) & 31);
	if (!(value & 0xff)) {
		while ((int32)run > 0) {
			const uint32 left = get(d, kRowLeft);
			if ((int32)run < (int32)left) {
				put(d, kRowLeft, left - run);
				to += run * 4;
				break;
			}
			to = endOfRow(d, to + left * 4);
			run -= left;
		}
		c._r[CPU::kEDI] = to;
		return;
	}
	const uint32 color = (value & 0xff) * 0x1010101;
	c._r[CPU::kEAX] = color;
	put(d, kRunLeft, run);
	do {
		const uint32 left = get(d, kRowLeft), n = MIN(run, left), pitch = get(d, kPitch);
		for (int i = 0; i < 4; i++)
			memset(c.pointer(to + i * (pitch & ~3), n * 4), color & 0xff, n * 4);
		to += n * 4 + 3 * ((pitch & ~3) - pitch);
		c._r[CPU::kEBP] = pitch * 3;
		put(d, kRowLeft, left - n);
		if (left == n)
			to = endOfRow(d, to);
		run -= n;
		put(d, kRunLeft, run);
	} while (run);
	c._r[CPU::kEDI] = to;
}

/** 0x323b1: blocks with two colors. */
static void twoColors(Dos &d) {
	CPU &c = d.cpu();
	uint32 to = c._r[CPU::kEDI], from = c._r[CPU::kESI], run = (c._r[CPU::kEAX] & 0xfff) + 1;
	do {
		const uint32 left = get(d, kRowLeft), n = MIN(run, left), pitch = get(d, kPitch);
		c._r[CPU::kEBP] = pitch;
		put(d, kPart, n);
		put(d, kRowLeft, left - n);
		run -= n;
		put(d, kRunLeft, run);
		for (uint32 i = 0; i < n; i++, from += 4, to += 4) {
			const uint32 pair = c.read32(from);
			uint32 mask = pair & 0xffff;
			const byte color[2] = {(byte)(pair >> 16), (byte)(pair >> 24)};
			for (int y = 0; y < 4; y++, mask >>= 4) {
				byte *o = c.pointer(to + y * pitch, 4);
				o[0] = color[mask & 1];
				o[1] = color[mask >> 1 & 1];
				o[2] = color[mask >> 2 & 1];
				o[3] = color[mask >> 3 & 1];
				if (y == 3)
					c._r[CPU::kEAX] = READ_LE_UINT32(o);
			}
		}
		put(d, kPart, 0);
		if (left == n)
			to = endOfRow(d, to);
	} while (run);
	c._r[CPU::kEBP] = get(d, kPitch);
	c._r[CPU::kESI] = from;
	c._r[CPU::kEDI] = to;
}

/** 0x3258b: blocks of which some pixels change. */
static void somePixels(Dos &d) {
	CPU &c = d.cpu();
	uint32 to = c._r[CPU::kEDI], from = c._r[CPU::kESI], run = (c._r[CPU::kEAX] & 0xfff) + 1;
	do {
		const uint32 left = get(d, kRowLeft), n = MIN(run, left), pitch = get(d, kPitch);
		put(d, kRowLeft, left - n);
		run -= n;
		put(d, kRunLeft, run);
		for (uint32 i = 0; i < n; i++, to += 4) {
			uint32 mask = c.read16(from);
			from += 2;
			uint32 count = 0;
			for (int y = 0; y < 4; y++) {
				for (int x = 0; x < 4; x++, mask >>= 1) {
					if (mask & 1) {
						c.write8(to + y * pitch + x, c.read8(from + count));
						count++;
					}
				}
			}
			from += (count + 1) & ~1;
			c._r[CPU::kEAX] = count & 1;
		}
		if (left == n)
			to = endOfRow(d, to);
	} while (run);
	c._r[CPU::kEBP] = get(d, kPitch);
	c._r[CPU::kESI] = from;
	c._r[CPU::kEDI] = to;
}

/** 0x5a7d8: sound in differences, from EAX to EDX. EAX is the size then. */
static void unpackSound(Dos &d) {
	CPU &c = d.cpu();
	const uint32 from = c._r[CPU::kEAX], start = c._r[CPU::kEDX];
	uint32 to = start, position = 0;
	uint32 width[3], mask[3], above[3], sign[3], below[3];
	for (int i = 0; i < 3; i++) {
		width[i] = get(d, kWidth + i * 4);
		mask[i] = get(d, kMask + i * 4);
		above[i] = get(d, kAbove + i * 4);
		sign[i] = get(d, kSign + i * 4);
		below[i] = get(d, kBelow + i * 4);
	}
	bool escape = false;
	auto setWidth = [&](int i, uint32 bits) {
		if (bits - 1 > 31)
			c.fail("width of a sample", bits);
		width[i] = bits;
		sign[i] = 1u << (bits - 1);
		below[i] = sign[i] - 1;
		mask[i] = bits == 32 ? 0xffffffff : (1u << bits) - 1;
		above[i] = ~mask[i];
	};
	auto read = [&](int i) {
		uint32 v = (c.read32(from + (position >> 3)) >> (position & 7)) & mask[i];
		escape = false;
		if (v & sign[i]) {
			escape = !(v & below[i]);
			v |= above[i];
		}
		position += width[i];
		return v;
	};
	auto readBits = [&](uint32 bits) {
		setWidth(2, bits);
		return read(2);
	};
	put(d, kSoundStart, start);
	const uint32 flags = readBits(4);
	const uint32 channels = flags & 2 ? 2 : 1, bytes = flags & 4 ? 1 : 2, bits = bytes * 8;
	put(d, kChannels, channels);
	put(d, kSigned, (flags & 3) == 3);
	put(d, kBytes, bytes);
	put(d, kBits, bits);
	const uint32 shift = readBits(4) & 15;
	put(d, kShift, shift);
	uint32 last[2] = {get(d, kLast), get(d, kLast + 4)}, repeat[2] = {0, 0};
	auto out = [&](uint32 v) {
		v <<= shift;
		if (bytes == 2)
			c.write16(to, (uint16)v);
		else
			c.write8(to, (byte)v);
		to += bytes;
	};
	for (uint32 i = 0; i < channels; i++) {
		setWidth(i, (readBits(4) & 15) + 1);
		const uint32 v = readBits(bits);
		last[i] = bytes == 2 ? v : v & 0xff;
		out(v);
	}
	uint32 channel = 0;
	for (bool done = false; !done;) {
		uint32 v = 0;
		bool again = false;
		if (repeat[channel]) {
			repeat[channel]--;
			v = last[channel];
		} else {
			do {
				again = false;
				v = read(channel);
				if (width[channel] != bits)
					v += last[channel];
				else if (bytes == 1)
					v &= 0xff;
				if (!escape)
					break;
				const uint32 kind = readBits(2) & 3;
				if (kind == 3)
					break;
				again = true;
				if (kind) {
					setWidth(channel, width[channel] + (kind == 1 ? 1 : -1));
					continue;
				}
				const uint32 what = readBits(4) & 15;
				if (what == 0) {
					done = true;
				} else if (what == 1) {
					// A value that comes some more times.
					repeat[channel] = readBits(8) & 0xff;
				} else {
					setWidth(channel, what + 1);
					continue;
				}
				break;
			} while (true);
		}
		if (again)
			continue;
		last[channel] = v;
		out(v);
		channel = (channel + 1) % channels;
	}
	for (int i = 0; i < 3; i++) {
		put(d, kWidth + i * 4, width[i]);
		put(d, kMask + i * 4, mask[i]);
		put(d, kAbove + i * 4, above[i]);
		put(d, kSign + i * 4, sign[i]);
		put(d, kBelow + i * 4, below[i]);
	}
	for (int i = 0; i < 2; i++) {
		put(d, kLast + i * 4, last[i]);
		put(d, kRepeat + i * 4, repeat[i]);
	}
	put(d, kEscape, escape);
	put(d, kPosition, position);
	c._r[CPU::kEAX] = to - start;
}

/**
 * 0x6f597: how many sounds the driver EAX plays. The program starts none when there are 8, and then a
 * movie waits for ever for its own. The driver can play 32, so a movie may always start its sound.
 */
static void countSounds(Dos &d) {
	CPU &c = d.cpu();
	const uint32 driver = get(d, kDrivers + c._r[CPU::kEAX] * 4);
	const bool movie = d.hookReturn() - Dos::kProgram == kStartSound && c.read32(c._r[CPU::kEBP] - 0x14) == kMovieSound;
	c._r[CPU::kEAX] = !driver ? 10 : movie ? 0 : c.read32(driver + 0x54);
}

/**
 * 0x6f67d: start a sound. It goes through the list of the sounds that play and adds its own at the end. The
 * interrupt takes those that have ended out of the same list; if that happens between, the new sound is lost,
 * and a movie waits for ever for it.
 */
static void startSound(Dos &d) {
	CPU &c = d.cpu();
	const bool on = c.interruptsOn();
	c.setInterrupts(false);
	d.callOriginal(0x6f67d);
	c.setInterrupts(on);
}

void replacePandoraMovies(Dos &d) {
	d.replace(0x32080, "decode", decode);
	d.replace(0x322f3, "fill", fill);
	d.replace(0x323b1, "two colors", twoColors);
	d.replace(0x3258b, "some pixels", somePixels);
	d.replace(0x5a7d8, "unpack sound", unpackSound);
	d.replace(0x6f597, "count sounds", countSounds);
	d.replace(0x6f67d, "start sound", startSound);
}

} // End of namespace TexMurphy
