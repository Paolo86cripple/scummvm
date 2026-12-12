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

#ifndef TEXMURPHY_OVERSEER_AC3_H
#define TEXMURPHY_OVERSEER_AC3_H

#include "common/array.h"
#include "common/scummsys.h"

namespace TexMurphy {

/** A decoder of AC-3 (ATSC A/52), which gives two channels. */
class AC3Decoder {
public:
	AC3Decoder();

	/** Forget what was not decoded, after a jump. */
	void reset();
	/** Add a part of the stream. The samples of the frames that are complete come at the end of out. */
	void decode(const byte *data, uint32 size, Common::Array<int16> &out);
	/** The rate of the last frame, 0 if there was none. */
	int rate() const { return _rate; }

private:
	enum {
		kCoupling = 5,
		kLFE = 6,
		kChannels = 7
	};

	struct Channel {
		byte exponents[256], bap[256];
		float coefficients[256];
		float delay[256];
		float coupling[18];
		bool blockSwitch, dither, coupled;
		int strategy, start, end;
		int fineSNR, fastGain;
		int deltaMode, deltaCount;
		byte deltaOffset[8], deltaLength[8], deltaValue[8];
	};

	Common::Array<byte> _input;
	Channel _channels[kChannels];
	int _rate;
	float _cos[2048], _window[256];
	byte _bandOf[256];
	uint32 _seed;

	// The bits of a frame.
	const byte *_data;
	uint32 _bit, _bits;

	// What lasts for a frame.
	int _rateCode, _mode, _full, _centre, _surround;
	bool _lfe;
	float _range[2];
	bool _couplingUsed, _phaseFlagsUsed;
	int _couplingBegin, _couplingEnd, _couplingBands;
	int _couplingBandOf[18];
	bool _phaseFlags[18];
	bool _rematrix[4];
	int _slowDecay, _fastDecay, _slowGain, _knee, _floor, _coarseSNR, _fastLeak, _slowLeak;
	// Groups of mantissas.
	float _group1[2], _group2[2], _group4;
	int _left1, _left2, _left4;

	uint bits(int n);
	void readFrame(const byte *data, uint32 size, Common::Array<int16> &out);
	bool readBlock(int block, Common::Array<int16> &out);
	void readExponents(Channel &c, int count, int step, int first, int at);
	void allocate(Channel &c, bool coupling);
	float mantissa(int bap);
	void readMantissas(Channel &c, bool dither);
	void transform(Channel &c, float *out);
	float noise() {
		_seed = _seed * 1664525 + 1013904223;
		return (int32)_seed * (0.70710678f / 2147483648.0f);
	}
};

} // End of namespace TexMurphy

#endif
