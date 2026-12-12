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

#include "texmurphy/overseer/ac3.h"

#include "common/debug.h"
#include "common/endian.h"
#include "common/textconsole.h"
#include "common/util.h"

namespace TexMurphy {

static const byte kFirstBin[51] = {
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
	28, 31, 34, 37, 40, 43, 46, 49, 55, 61, 67, 73, 79, 85, 97, 109, 121, 133, 157, 181, 205, 229, 253
};

/** The thresholds of hearing for 48000, 44100 and 32000 Hz. */
static const uint16 kHearing[50][3] = {
	{0x4d0, 0x4f0, 0x580}, {0x4d0, 0x4f0, 0x580}, {0x440, 0x460, 0x4b0}, {0x400, 0x410, 0x450}, {0x3e0, 0x3e0, 0x420},
	{0x3c0, 0x3d0, 0x3f0}, {0x3b0, 0x3c0, 0x3e0}, {0x3b0, 0x3b0, 0x3d0}, {0x3a0, 0x3b0, 0x3c0}, {0x3a0, 0x3a0, 0x3b0},
	{0x3a0, 0x3a0, 0x3b0}, {0x3a0, 0x3a0, 0x3b0}, {0x3a0, 0x3a0, 0x3a0}, {0x390, 0x3a0, 0x3a0}, {0x390, 0x390, 0x3a0},
	{0x390, 0x390, 0x3a0}, {0x380, 0x390, 0x3a0}, {0x380, 0x380, 0x3a0}, {0x370, 0x380, 0x3a0}, {0x370, 0x380, 0x3a0},
	{0x360, 0x370, 0x390}, {0x360, 0x370, 0x390}, {0x350, 0x360, 0x390}, {0x350, 0x360, 0x390}, {0x340, 0x350, 0x380},
	{0x340, 0x350, 0x380}, {0x330, 0x340, 0x380}, {0x320, 0x340, 0x370}, {0x310, 0x320, 0x360}, {0x300, 0x310, 0x350},
	{0x2f0, 0x300, 0x340}, {0x2f0, 0x2f0, 0x330}, {0x2f0, 0x2f0, 0x320}, {0x2f0, 0x2f0, 0x310}, {0x300, 0x2f0, 0x300},
	{0x310, 0x300, 0x2f0}, {0x340, 0x320, 0x2f0}, {0x390, 0x350, 0x2f0}, {0x3e0, 0x390, 0x300}, {0x420, 0x3e0, 0x310},
	{0x460, 0x420, 0x330}, {0x490, 0x450, 0x350}, {0x4a0, 0x4a0, 0x3c0}, {0x460, 0x490, 0x410}, {0x440, 0x460, 0x470},
	{0x440, 0x440, 0x4a0}, {0x520, 0x480, 0x460}, {0x800, 0x630, 0x440}, {0x840, 0x840, 0x450}, {0x840, 0x840, 0x4e0}
};

static const byte kLogAdd[212] = {
	64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 52, 51, 50, 49, 48, 47, 47,
	46, 45, 44, 44, 43, 42, 41, 41, 40, 39, 38, 38, 37, 36, 36, 35, 35, 34, 33, 33,
	32, 32, 31, 30, 30, 29, 29, 28, 28, 27, 27, 26, 26, 25, 25, 24, 24, 23, 23, 22,
	22, 21, 21, 21, 20, 20, 19, 19, 19, 18, 18, 18, 17, 17, 17, 16, 16, 16, 15, 15,
	15, 14, 14, 14, 13, 13, 13, 13, 12, 12, 12, 12, 11, 11, 11, 11, 10, 10, 10, 10,
	10, 9, 9, 9, 9, 9, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 6, 6,
	6, 6, 6, 6, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4,
	4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2,
	2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1,
	1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
	1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0
};

static const byte kBap[64] = {
	0, 1, 1, 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7, 8, 8, 8, 8, 9, 9, 9, 9, 10,
	10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12, 13, 13, 13, 13, 14, 14, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 15, 15
};

AC3Decoder::AC3Decoder() : _rate(0), _seed(1), _data(nullptr), _bit(0), _bits(0) {
	for (int i = 0; i < 2048; i++)
		_cos[i] = cos(i * M_PI / 1024.0);
	// A Kaiser-Bessel window with alpha 5.
	double sum = 0.0, sums[257];
	for (int i = 0; i <= 256; i++) {
		const double x = 2.0 * i / 256 - 1.0, z = 5.0 * M_PI * sqrt(MAX(0.0, 1.0 - x * x));
		double b = 1.0, t = 1.0;
		for (int k = 1; k < 50; k++) {
			t *= z / 2 / k;
			b += t * t;
		}
		sum += b;
		sums[i] = sum;
	}
	for (int i = 0; i < 256; i++)
		_window[i] = sqrt(sums[i] / sum);
	for (int b = 0; b < 50; b++)
		for (int i = kFirstBin[b]; i < kFirstBin[b + 1]; i++)
			_bandOf[i] = b;
	for (int i = 253; i < 256; i++)
		_bandOf[i] = 49;
	reset();
}

void AC3Decoder::reset() {
	_input.clear();
	memset(_channels, 0, sizeof(_channels));
}

uint AC3Decoder::bits(int n) {
	uint v = 0;
	for (; n; n--, _bit++)
		v = v << 1 | (_bit < _bits ? (_data[_bit >> 3] >> (7 - (_bit & 7))) & 1 : 0);
	return v;
}

void AC3Decoder::decode(const byte *data, uint32 size, Common::Array<int16> &out) {
	static const uint16 kRates[19] = {32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 448, 512, 576, 640};
	for (uint32 i = 0; i < size; i++)
		_input.push_back(data[i]);
	uint32 at = 0;
	while (at + 7 < _input.size()) {
		if (_input[at] != 0x0b || _input[at + 1] != 0x77) {
			at++;
			continue;
		}
		const int rate = _input[at + 4] >> 6, code = _input[at + 4] & 0x3f;
		if (rate == 3 || code >= 38 || _input[at + 5] >> 3 > 8) {
			at++;
			continue;
		}
		const uint32 k = kRates[code >> 1];
		const uint32 n = rate == 0 ? k * 4 : rate == 2 ? k * 6 : (k * 320 / 147 + (code & 1)) * 2;
		if (at + n > _input.size())
			break;
		readFrame(&_input[at], n, out);
		at += n;
	}
	if (at)
		_input.erase(_input.begin(), _input.begin() + at);
}

void AC3Decoder::readFrame(const byte *data, uint32 size, Common::Array<int16> &out) {
	static const int kFull[8] = {2, 1, 2, 3, 3, 4, 4, 5};
	_data = data;
	_bits = size * 8;
	_bit = 32;
	_rateCode = bits(2);
	_rate = _rateCode == 0 ? 48000 : _rateCode == 1 ? 44100 : 32000;
	bits(6 + 5 + 3);
	_mode = bits(3);
	_full = kFull[_mode];
	_centre = (_mode & 1) && _mode != 1 ? bits(2) : 0;
	_surround = (_mode & 4) ? bits(2) : 0;
	if (_mode == 2)
		bits(2);
	_lfe = bits(1);
	for (int i = 0; i < (_mode ? 1 : 2); i++) {
		bits(5);
		if (bits(1))
			bits(8);
		if (bits(1))
			bits(8);
		if (bits(1))
			bits(7);
	}
	bits(2);
	if (bits(1))
		bits(14);
	if (bits(1))
		bits(14);
	if (bits(1)) {
		const int n = bits(6) + 1;
		for (int i = 0; i < n; i++)
			bits(8);
	}
	_range[0] = _range[1] = 1.0f;
	_couplingUsed = false;
	for (int i = 0; i < kChannels; i++)
		_channels[i].deltaMode = 2;
	for (int b = 0; b < 6; b++) {
		if (!readBlock(b, out)) {
			warning("A bad frame of AC-3");
			out.resize(out.size() + (6 - b) * 512);
			return;
		}
	}
}

void AC3Decoder::readExponents(Channel &c, int count, int step, int first, int at) {
	int e = first;
	for (int g = 0; g < count; g++) {
		const int v = bits(7), d[3] = {v / 25, v % 25 / 5, v % 5};
		for (int i = 0; i < 3; i++) {
			e += d[i] - 2;
			for (int j = 0; j < step && at < 256; j++)
				c.exponents[at++] = CLIP(e, 0, 24);
		}
	}
}

static int logAdd(int a, int b) {
	const int d = ABS(a - b) >> 1;
	return MAX(a, b) + (d < 212 ? kLogAdd[d] : 0);
}

static int lowCompensation(int a, int b0, int b1, int band) {
	if (band >= 20)
		return MAX(0, a - 128);
	if (b0 + 256 == b1)
		return band < 7 ? 384 : 320;
	return b0 > b1 ? MAX(0, a - 64) : a;
}

void AC3Decoder::allocate(Channel &c, bool coupling) {
	int psd[256], band[51], excite[50];
	if (c.end <= c.start)
		return;
	for (int i = c.start; i < c.end; i++)
		psd[i] = 3072 - (c.exponents[i] << 7);
	const int first = _bandOf[c.start], last = _bandOf[c.end - 1] + 1;
	for (int b = first, i = c.start; b < last; b++) {
		const int e = MIN<int>(kFirstBin[b + 1], c.end);
		band[b] = psd[i++];
		for (; i < e; i++)
			band[b] = logAdd(band[b], psd[i]);
	}
	band[last] = 0;

	int begin, low = 0, fast = 0, slow = 0;
	if (first == 0) {
		// The low frequency channel has 7 bands; its last one has no neighbour.
		for (int b = 0; b < 2; b++) {
			low = lowCompensation(low, band[b], band[b + 1], b);
			excite[b] = band[b] - c.fastGain - low;
		}
		begin = 7;
		for (int b = 2; b < 7; b++) {
			const bool more = last != 7 || b != 6;
			if (more)
				low = lowCompensation(low, band[b], band[b + 1], b);
			fast = band[b] - c.fastGain;
			slow = band[b] - _slowGain;
			excite[b] = fast - low;
			if (more && band[b] <= band[b + 1]) {
				begin = b + 1;
				break;
			}
		}
		for (int b = begin; b < MIN(last, 22); b++) {
			if (last != 7 || b != 6)
				low = lowCompensation(low, band[b], band[b + 1], b);
			fast = MAX(fast - _fastDecay, band[b] - c.fastGain);
			slow = MAX(slow - _slowDecay, band[b] - _slowGain);
			excite[b] = MAX(fast - low, slow);
		}
		begin = 22;
	} else {
		begin = first;
		fast = (_fastLeak << 8) + 768;
		slow = (_slowLeak << 8) + 768;
	}
	for (int b = begin; b < last; b++) {
		fast = MAX(fast - _fastDecay, band[b] - c.fastGain);
		slow = MAX(slow - _slowDecay, band[b] - _slowGain);
		excite[b] = MAX(fast, slow);
	}

	int mask[50];
	for (int b = first; b < last; b++) {
		if (band[b] < _knee)
			excite[b] += (_knee - band[b]) >> 2;
		mask[b] = MAX<int>(excite[b], kHearing[b][_rateCode]);
	}
	if (c.deltaMode == 0 || c.deltaMode == 1) {
		int b = first;
		for (int s = 0; s < c.deltaCount; s++) {
			b += c.deltaOffset[s];
			const int d = c.deltaValue[s] >= 4 ? (c.deltaValue[s] - 3) << 7 : (c.deltaValue[s] - 4) * 128;
			for (int i = 0; i < c.deltaLength[s]; i++, b++)
				if (b < 50 && b < last)
					mask[b] += d;
		}
	}
	const int snr = (((_coarseSNR - 15) << 4) + c.fineSNR) * 4;
	for (int b = first, i = c.start; b < last; b++) {
		const int m = (MAX(0, mask[b] - snr - _floor) & 0x1fe0) + _floor;
		for (; i < MIN<int>(kFirstBin[b + 1], c.end); i++)
			c.bap[i] = kBap[CLIP((psd[i] - m) >> 5, 0, 63)];
	}
}

float AC3Decoder::mantissa(int bap) {
	static const byte kSizes[16] = {0, 0, 0, 3, 0, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16};
	switch (bap) {
	case 1:
		if (!_left1) {
			const int g = bits(5);
			_group1[0] = (g % 9 / 3 * 2 - 2) / 3.0f;
			_group1[1] = (g % 3 * 2 - 2) / 3.0f;
			_left1 = 2;
			return (g / 9 * 2 - 2) / 3.0f;
		}
		return _group1[2 - _left1--];
	case 2:
		if (!_left2) {
			const int g = bits(7);
			_group2[0] = (g % 25 / 5 * 2 - 4) / 5.0f;
			_group2[1] = (g % 5 * 2 - 4) / 5.0f;
			_left2 = 2;
			return (g / 25 * 2 - 4) / 5.0f;
		}
		return _group2[2 - _left2--];
	case 3:
		return ((int)bits(3) * 2 - 6) / 7.0f;
	case 4:
		if (!_left4) {
			const int g = bits(7);
			_group4 = (g % 11 * 2 - 10) / 11.0f;
			_left4 = 1;
			return (g / 11 * 2 - 10) / 11.0f;
		}
		_left4 = 0;
		return _group4;
	case 5:
		return ((int)bits(4) * 2 - 14) / 15.0f;
	default: {
		const int n = kSizes[bap];
		return (float)((int32)(bits(n) << (32 - n)) / 2147483648.0);
	}
	}
}

void AC3Decoder::readMantissas(Channel &c, bool dither) {
	for (int i = c.start; i < c.end; i++) {
		const float m = c.bap[i] ? mantissa(c.bap[i]) : dither ? noise() : 0.0f;
		c.coefficients[i] = m / (float)(1 << c.exponents[i]);
	}
}

bool AC3Decoder::readBlock(int block, Common::Array<int16> &out) {
	Channel &cpl = _channels[kCoupling], &lfe = _channels[kLFE];
	for (int i = 0; i < _full; i++)
		_channels[i].blockSwitch = bits(1);
	for (int i = 0; i < _full; i++)
		_channels[i].dither = bits(1);
	for (int i = 0; i < (_mode ? 1 : 2); i++) {
		if (bits(1)) {
			const int v = bits(8), x = (int8)v >> 5;
			_range[i] = (32 + (v & 31)) / 32.0f * (x < 0 ? 1.0f / (1 << -x) : (float)(1 << x));
			if (_mode)
				_range[1] = _range[0];
		}
	}

	bool allocation = false;
	if (bits(1)) {
		allocation = true;
		_couplingUsed = bits(1);
		for (int i = 0; i < _full; i++)
			_channels[i].coupled = false;
		if (_couplingUsed) {
			for (int i = 0; i < _full; i++)
				_channels[i].coupled = bits(1);
			_phaseFlagsUsed = _mode == 2 ? bits(1) : false;
			_couplingBegin = bits(4);
			_couplingEnd = bits(4) + 3;
			if (_couplingEnd <= _couplingBegin)
				return false;
			_couplingBands = 1;
			_couplingBandOf[0] = 0;
			for (int i = 1; i < _couplingEnd - _couplingBegin; i++) {
				if (!bits(1))
					_couplingBands++;
				_couplingBandOf[i] = _couplingBands - 1;
			}
			cpl.start = 37 + 12 * _couplingBegin;
			cpl.end = 37 + 12 * _couplingEnd;
		}
	} else if (block == 0) {
		return false;
	}
	if (_couplingUsed) {
		bool changed = false;
		for (int i = 0; i < _full; i++) {
			Channel &c = _channels[i];
			if (!c.coupled || !bits(1))
				continue;
			changed = true;
			const int master = bits(2) * 3;
			for (int b = 0; b < _couplingBands; b++) {
				const int e = bits(4), m = bits(4);
				c.coupling[b] = (e == 15 ? m / 16.0f : (m + 16) / 32.0f) / (float)(1 << (e + master)) * 8.0f;
			}
		}
		if (_mode == 2 && changed) {
			for (int b = 0; b < _couplingBands; b++)
				_phaseFlags[b] = _phaseFlagsUsed ? bits(1) : false;
		}
	}
	if (_mode == 2 && bits(1)) {
		const int n = !_couplingUsed || _couplingBegin > 2 ? 4 : _couplingBegin == 0 ? 2 : 3;
		memset(_rematrix, 0, sizeof(_rematrix));
		for (int i = 0; i < n; i++)
			_rematrix[i] = bits(1);
	}

	// The exponents.
	cpl.strategy = _couplingUsed ? bits(2) : 0;
	for (int i = 0; i < _full; i++)
		_channels[i].strategy = bits(2);
	lfe.strategy = _lfe ? bits(1) : 0;
	for (int i = 0; i < _full; i++) {
		Channel &c = _channels[i];
		c.start = 0;
		if (c.strategy) {
			if (c.coupled) {
				c.end = cpl.start;
			} else {
				const int code = bits(6);
				if (code > 60)
					return false;
				c.end = 37 + 3 * (code + 12);
			}
		}
	}
	if (cpl.strategy) {
		const int step = 1 << (cpl.strategy - 1), first = bits(4) << 1;
		readExponents(cpl, (cpl.end - cpl.start) / (3 * step), step, first, cpl.start);
	}
	for (int i = 0; i < _full; i++) {
		Channel &c = _channels[i];
		if (!c.strategy)
			continue;
		const int step = 1 << (c.strategy - 1);
		c.exponents[0] = bits(4);
		readExponents(c, (c.end - 1 + 3 * (step - 1)) / (3 * step), step, c.exponents[0], 1);
		bits(2);
	}
	if (lfe.strategy) {
		lfe.start = 0;
		lfe.end = 7;
		lfe.exponents[0] = bits(4);
		readExponents(lfe, 2, 1, lfe.exponents[0], 1);
	}

	// The allocation of bits.
	if (bits(1)) {
		static const byte kSlow[4] = {0x0f, 0x11, 0x13, 0x15}, kFast[4] = {0x3f, 0x53, 0x67, 0x7b};
		static const uint16 kGain[4] = {0x540, 0x4d8, 0x478, 0x410}, kKnee[4] = {0, 0x700, 0x900, 0xb00};
		static const int16 kFloor[8] = {0x2f0, 0x2b0, 0x270, 0x230, 0x1f0, 0x170, 0xf0, -0x800};
		_slowDecay = kSlow[bits(2)];
		_fastDecay = kFast[bits(2)];
		_slowGain = kGain[bits(2)];
		_knee = kKnee[bits(2)];
		_floor = kFloor[bits(3)];
		allocation = true;
	} else if (block == 0) {
		return false;
	}
	if (bits(1)) {
		_coarseSNR = bits(6);
		for (int i = _couplingUsed ? -1 : 0; i < _full; i++) {
			Channel &c = i < 0 ? cpl : _channels[i];
			c.fineSNR = bits(4);
			c.fastGain = (bits(3) + 1) << 7;
		}
		if (_lfe) {
			lfe.fineSNR = bits(4);
			lfe.fastGain = (bits(3) + 1) << 7;
		}
		allocation = true;
	} else if (block == 0) {
		return false;
	}
	if (_couplingUsed && bits(1)) {
		_fastLeak = bits(3);
		_slowLeak = bits(3);
		allocation = true;
	}
	if (bits(1)) {
		Channel *list[6];
		int n = 0;
		if (_couplingUsed)
			list[n++] = &cpl;
		for (int i = 0; i < _full; i++)
			list[n++] = &_channels[i];
		for (int i = 0; i < n; i++) {
			list[i]->deltaMode = bits(2);
			if (list[i]->deltaMode == 3)
				return false;
		}
		for (int i = 0; i < n; i++) {
			Channel &c = *list[i];
			if (c.deltaMode != 1)
				continue;
			c.deltaCount = bits(3) + 1;
			for (int s = 0; s < c.deltaCount; s++) {
				c.deltaOffset[s] = bits(5);
				c.deltaLength[s] = bits(4);
				c.deltaValue[s] = bits(3);
			}
		}
		allocation = true;
	} else if (block == 0) {
		for (int i = 0; i < kChannels; i++)
			_channels[i].deltaMode = 2;
	}
	if (bits(1)) {
		const int n = bits(9);
		_bit += n * 8;
	}

	bool silent = _coarseSNR == 0;
	for (int i = 0; i < kChannels; i++) {
		Channel &c = _channels[i];
		if (i == kLFE ? !_lfe : i == kCoupling ? !_couplingUsed : i >= _full)
			continue;
		if (c.fineSNR)
			silent = false;
		allocation = allocation || c.strategy;
	}
	if (allocation) {
		for (int i = 0; i < kChannels; i++) {
			Channel &c = _channels[i];
			if (i == kLFE ? !_lfe : i == kCoupling ? !_couplingUsed : i >= _full)
				continue;
			if (silent)
				memset(c.bap, 0, sizeof(c.bap));
			else
				allocate(c, i == kCoupling);
		}
	}

	// The coefficients.
	_left1 = _left2 = _left4 = 0;
	bool gotCoupling = false;
	for (int i = 0; i < _full; i++) {
		Channel &c = _channels[i];
		memset(c.coefficients, 0, sizeof(c.coefficients));
		readMantissas(c, c.dither);
		if (_couplingUsed && c.coupled && !gotCoupling) {
			gotCoupling = true;
			readMantissas(cpl, false);
		}
	}
	if (_lfe) {
		memset(lfe.coefficients, 0, sizeof(lfe.coefficients));
		readMantissas(lfe, false);
	}
	if (_bit > _bits)
		return false;
	if (_couplingUsed) {
		for (int i = 0; i < _full; i++) {
			Channel &c = _channels[i];
			if (!c.coupled)
				continue;
			for (int k = cpl.start; k < cpl.end; k++) {
				const int b = _couplingBandOf[(k - cpl.start) / 12];
				float v = cpl.coefficients[k];
				if (!cpl.bap[k])
					v = c.dither ? noise() / (float)(1 << cpl.exponents[k]) : 0.0f;
				v *= c.coupling[b];
				c.coefficients[k] = i == 1 && _mode == 2 && _phaseFlags[b] ? -v : v;
			}
		}
	}
	if (_mode == 2) {
		static const int kFirst[5] = {13, 25, 37, 61, 253};
		const int end = MIN(_channels[0].coupled ? cpl.start : _channels[0].end, _channels[1].coupled ? cpl.start : _channels[1].end);
		for (int b = 0; b < 4; b++) {
			for (int k = kFirst[b]; _rematrix[b] && k < MIN(kFirst[b + 1], end); k++) {
				const float l = _channels[0].coefficients[k], r = _channels[1].coefficients[k];
				_channels[0].coefficients[k] = l + r;
				_channels[1].coefficients[k] = l - r;
			}
		}
	}

	// The samples. The low frequency channel is not part of two channels.
	static const float kCentre[4] = {0.70710678f, 0.59460356f, 0.5f, 0.59460356f}, kSurround[4] = {0.70710678f, 0.5f, 0.0f, 0.5f};
	float left[256], right[256], samples[256];
	memset(left, 0, sizeof(left));
	memset(right, 0, sizeof(right));
	const float centre = kCentre[_centre], surround = kSurround[_surround];
	for (int i = 0; i < _full; i++) {
		float l = 0.0f, r = 0.0f;
		switch (_mode) {
		case 0:
			l = i == 0 ? 1.0f : 0.0f;
			r = 1.0f - l;
			break;
		case 1:
			l = r = 0.70710678f;
			break;
		default: {
			const int rear = i - ((_mode & 1) ? 3 : 2);
			const bool one = !(_mode & 2);
			float sum = 1.0f;
			if (_mode & 1)
				sum += centre;
			if (_mode & 4)
				sum += one ? surround * 0.70710678f : surround;
			if (rear >= 0) {
				if (one)
					l = r = surround * 0.70710678f;
				else if (rear == 0)
					l = surround;
				else
					r = surround;
			} else if (i == 0) {
				l = 1.0f;
			} else if ((_mode & 1) && i == 1) {
				l = r = centre;
			} else {
				r = 1.0f;
			}
			l /= sum;
			r /= sum;
		}
		}
		transform(_channels[i], samples);
		const float g = _mode == 0 ? _range[i] : _range[0];
		for (int k = 0; k < 256; k++) {
			left[k] += samples[k] * l * g;
			right[k] += samples[k] * r * g;
		}
	}
	const uint at = out.size();
	out.resize(at + 512);
	for (int k = 0; k < 256; k++) {
		out[at + k * 2] = (int16)CLIP(roundf(left[k] * 32768.0f), -32768.0f, 32767.0f);
		out[at + k * 2 + 1] = (int16)CLIP(roundf(right[k] * 32768.0f), -32768.0f, 32767.0f);
	}
	return true;
}

void AC3Decoder::transform(Channel &c, float *out) {
	const float *x = c.coefficients;
	float y[512];
	if (c.blockSwitch) {
		for (int n = 0; n < 256; n++) {
			float a = 0.0f, b = 0.0f;
			const uint s0 = 2 * (2 * n + 1), s1 = s0 + 512;
			uint i0 = s0, i1 = s1;
			for (int k = 0; k < 256; k += 2, i0 += 2 * s0, i1 += 2 * s1) {
				a += x[k] * _cos[i0 & 2047];
				b += x[k + 1] * _cos[i1 & 2047];
			}
			y[n] = -a;
			y[256 + n] = -b;
		}
	} else {
		// The halves are odd and even.
		for (int n = 0; n < 384; n = n == 127 ? 256 : n + 1) {
			float a = 0.0f;
			const uint s = 2 * n + 257;
			uint i = s;
			for (int k = 0; k < 256; k++, i += 2 * s)
				a += x[k] * _cos[i & 2047];
			y[n] = -a;
			if (n < 128)
				y[255 - n] = a;
			else
				y[767 - n] = -a;
		}
	}
	for (int n = 0; n < 256; n++) {
		out[n] = 2.0f * (y[n] * _window[n] + c.delay[n]);
		c.delay[n] = y[256 + n] * _window[255 - n];
	}
}

} // End of namespace TexMurphy
