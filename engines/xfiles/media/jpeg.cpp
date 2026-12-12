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
 * Portions ported from jpeg-decoder 0.3.2 (https://github.com/image-rs/jpeg-decoder), the JPEG decoder Shiloh
 * (https://github.com/Asterber/shiloh, commit e3dfde0) uses, licensed MIT OR Apache-2.0:
 *
 *   Copyright (c) 2016 The jpeg-decoder Developers
 *
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 *   documentation files (the "Software"), to deal in the Software without restriction, including without limitation
 *   the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to the following conditions:
 *   The above copyright notice and this permission notice shall be included in all copies or substantial portions of
 *   the Software.
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
 *   WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS
 *   OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 *   OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Changed: translated from Rust to C++ for ScummVM; only the sequential (baseline / extended) Huffman process is
 * ported; the SSSE3 IDCT and YCbCr conversion that Shiloh runs on x86 are emulated in portable code.
 */

#include "xfiles/media/jpeg.h"

namespace XFiles {

namespace {

const uint MAX_COMPONENTS = 4;
const byte LUT_BITS = 8;

const byte UNZIGZAG[64] = {
	 0,  1,  8, 16,  9,  2,  3, 10,
	17, 24, 32, 25, 18, 11,  4,  5,
	12, 19, 26, 33, 40, 48, 41, 34,
	27, 20, 13,  6,  7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36,
	29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46,
	53, 60, 61, 54, 47, 55, 62, 63,
};

// markers (the second byte of `FF xx`)
enum {
	M_SOF0 = 0xc0, M_DHT = 0xc4, M_JPG = 0xc8, M_DAC = 0xcc, M_RST0 = 0xd0, M_SOI = 0xd8, M_EOI = 0xd9, M_SOS = 0xda,
	M_DQT = 0xdb, M_DNL = 0xdc, M_DRI = 0xdd, M_DHP = 0xde, M_EXP = 0xdf, M_APP0 = 0xe0, M_COM = 0xfe
};

bool isSof(byte m) {
	return m >= 0xc0 && m <= 0xcf && m != M_DHT && m != M_JPG && m != M_DAC;
}
bool isRst(byte m) {
	return m >= 0xd0 && m <= 0xd7;
}
bool isApp(byte m) {
	return m >= 0xe0 && m <= 0xef;
}

enum CodingProcess { kDctSequential, kDctProgressive, kLossless };
enum ColorTransform { kCtNone, kCtUnknown, kCtGrayscale, kCtRGB, kCtYCbCr, kCtCMYK, kCtYCCK, kCtJcsBgYcc, kCtJcsBgRgb };
enum AdobeColorTransform { kAdobeNone = -1, kAdobeUnknown = 0, kAdobeYCbCr = 1, kAdobeYCCK = 2 };

struct Dimensions {
	uint16 width;
	uint16 height;
	Dimensions() : width(0), height(0) {}
};

struct Component {
	byte identifier;
	byte hsf;
	byte vsf;
	uint qtIndex;
	uint dctScale;
	Dimensions size;
	Dimensions blockSize;
	Component() : identifier(0), hsf(0), vsf(0), qtIndex(0), dctScale(8) {}
};

struct FrameInfo {
	bool isBaseline;
	bool isDifferential;
	CodingProcess codingProcess;
	bool arithmetic;
	byte precision;
	Dimensions imageSize;
	Dimensions outputSize;
	Dimensions mcuSize;
	Common::Array<Component> components;
	FrameInfo() : isBaseline(false), isDifferential(false), codingProcess(kDctSequential), arithmetic(false), precision(0) {}
};

struct ScanInfo {
	Common::Array<uint> componentIndices;
	Common::Array<uint> dcTableIndices;
	Common::Array<uint> acTableIndices;
	byte ssStart;
	byte ssEnd; // exclusive
	byte ah;
	byte al;
	ScanInfo() : ssStart(0), ssEnd(0), ah(0), al(0) {}
};

/** Section F.2.2.1, Figure F.12 */
int16 extend(uint16 value, byte count) {
	const uint16 vt = (uint16)(1u << (count - 1));
	if (value < vt)
		return (int16)((int16)value + (int16)(-1 * (1 << count)) + 1);
	return (int16)value;
}

struct HuffmanTable {
	Common::Array<byte> values;
	int32 delta[16];
	int32 maxcode[16];
	byte lutValue[1 << LUT_BITS];
	byte lutSize[1 << LUT_BITS];
	bool hasAcLut;
	int16 acValue[1 << LUT_BITS];
	byte acRunSize[1 << LUT_BITS];

	/** class: 0 DC, 1 AC */
	bool init(const byte *bits, const byte *vals, uint nvals, int cls, Common::String &err) {
		// Section C.2, Figure C.1
		Common::Array<byte> huffsize;
		for (uint i = 0; i < 16; i++)
			for (uint k = 0; k < bits[i]; k++)
				huffsize.push_back((byte)(i + 1));
		if (huffsize.empty()) {
			err = "empty huffman table";
			return false;
		}
		// Figure C.2
		Common::Array<uint16> huffcode;
		huffcode.resize(huffsize.size());
		byte codeSize = huffsize[0];
		uint32 code = 0;
		for (uint i = 0; i < huffsize.size(); i++) {
			const byte size = huffsize[i];
			while (codeSize < size) {
				code <<= 1;
				codeSize++;
			}
			if (code >= (1u << size)) {
				err = "bad huffman code length";
				return false;
			}
			huffcode[i] = (uint16)code;
			code++;
		}
		// Section F.2.2.3, Figure F.15: delta[i] is set to VALPTR(I) - MINCODE(I)
		uint j = 0;
		for (uint i = 0; i < 16; i++) {
			delta[i] = 0;
			maxcode[i] = -1;
			if (bits[i] != 0) {
				delta[i] = (int32)j - (int32)huffcode[j];
				j += bits[i];
				maxcode[i] = huffcode[j - 1];
			}
		}
		values.resize(nvals);
		for (uint i = 0; i < nvals; i++)
			values[i] = vals[i];
		// Build a lookup table for faster decoding.
		for (uint i = 0; i < (1u << LUT_BITS); i++) {
			lutValue[i] = 0;
			lutSize[i] = 0;
		}
		for (uint i = 0; i < huffsize.size(); i++) {
			const byte size = huffsize[i];
			if (size > LUT_BITS)
				continue;
			const byte bitsRemaining = LUT_BITS - size;
			const uint start = (uint)huffcode[i] << bitsRemaining;
			if (i >= values.size()) {
				err = "huffman table too short"; // Rust: index out of bounds
				return false;
			}
			for (uint b = 0; b < (1u << bitsRemaining); b++) {
				lutValue[start + b] = values[i];
				lutSize[start + b] = size;
			}
		}
		// Build a lookup table for small AC coefficients which both decodes the value and does the
		// equivalent of receive_extend.
		hasAcLut = cls == 1;
		for (uint i = 0; i < (1u << LUT_BITS); i++) {
			acValue[i] = 0;
			acRunSize[i] = 0;
		}
		if (hasAcLut) {
			for (uint i = 0; i < (1u << LUT_BITS); i++) {
				const byte value = lutValue[i], size = lutSize[i];
				const byte runLength = value >> 4;
				const byte magnitude = value & 0x0f;
				if (magnitude > 0 && size + magnitude <= LUT_BITS) {
					const uint16 unextended = (uint16)(((i << size) & ((1u << LUT_BITS) - 1)) >> (LUT_BITS - magnitude));
					acValue[i] = extend(unextended, magnitude);
					acRunSize[i] = (byte)((runLength << 4) | (size + magnitude));
				}
			}
		}
		return true;
	}
};

/** The decoder state of one image (Rust `Decoder<&[u8]>` + `HuffmanDecoder`). */
class Decoder {
public:
	Decoder(const byte *d, uint len) : _d(d), _len(len), _pos(0), _hasFrame(false), _restartInterval(0),
		_adobe(kAdobeNone), _isJfif(false), _isMjpeg(false) {
		for (uint i = 0; i < 4; i++) {
			_dc[i] = _ac[i] = nullptr;
			_hasQt[i] = false;
			_coefficientsFinished[i] = 0;
		}
	}
	~Decoder() {
		for (uint i = 0; i < 4; i++) {
			delete _dc[i];
			delete _ac[i];
		}
	}

	bool decode(Bytes &out);
	bool info(JpegInfo &info) const;
	Common::String err;

private:
	const byte *_d;
	uint _len;
	uint _pos;

	bool _hasFrame;
	FrameInfo _frame;
	HuffmanTable *_dc[4];
	HuffmanTable *_ac[4];
	bool _hasQt[4];
	uint16 _qt[4][64];
	uint16 _restartInterval;
	int _adobe;
	bool _isJfif;
	bool _isMjpeg;
	uint64 _coefficientsFinished[MAX_COMPONENTS];

	// HuffmanDecoder
	uint64 _bits;
	byte _numBits;
	int _hmarker; // -1 = None

	// the worker (immediate): one result plane per scan-local component index
	Bytes _results[MAX_COMPONENTS];
	uint _offsets[MAX_COMPONENTS];
	Component _wcomp[MAX_COMPONENTS];
	uint _wqt[MAX_COMPONENTS];

	bool fail(const char *m) {
		err = m;
		return false;
	}
	bool readU8(byte &b) {
		if (_pos >= _len)
			return fail("unexpected end of file");
		b = _d[_pos++];
		return true;
	}
	bool readU16(uint16 &v) {
		byte a, b;
		if (!readU8(a) || !readU8(b))
			return false;
		v = (uint16)((a << 8) | b);
		return true;
	}
	bool readLength(uint &len) {
		uint16 l;
		if (!readU16(l))
			return false;
		if (l < 2)
			return fail("marker with invalid length");
		len = l - 2;
		return true;
	}
	bool skipBytes(uint n) {
		if ((uint64)_pos + n > _len) {
			_pos = _len;
			return fail("unexpected end of file");
		}
		_pos += n;
		return true;
	}
	bool readMarker(byte &m);

	bool parseSof(byte marker);
	bool updateComponentSizes(Dimensions size, Common::Array<Component> &components, Dimensions &mcu);
	bool parseSos(ScanInfo &scan);
	bool parseDqt();
	bool parseDht();
	bool parseApp(byte marker);

	bool decodeScan(const ScanInfo &scan, const bool *finished, int &marker, bool &hasData, Bytes *data);
	bool decodeBlock(int16 *coefficients, const HuffmanTable *dc, const HuffmanTable *ac, byte ssStart, byte ssEnd, byte al,
	                 uint16 &eobRun, int16 &dcPredictor);
	void fillDefaultMjpegTables(const ScanInfo &scan);
	ColorTransform determineColorTransform() const;
	bool computeImage(Bytes *planes, Bytes &out);

	// HuffmanDecoder
	void hReset() {
		_bits = 0;
		_numBits = 0;
	}
	bool hReadBits();
	uint16 hPeek(byte count) const {
		if (count == 0)
			return 0;
		return (uint16)((_bits >> (64 - count)) & ((1u << count) - 1));
	}
	void hConsume(byte count) {
		_bits <<= count;
		_numBits -= count;
	}
	bool hDecode(const HuffmanTable &t, byte &out);
	bool hDecodeFastAc(const HuffmanTable &t, bool &got, int16 &value, byte &run);
	bool hGetBits(byte count, uint16 &out) {
		if (_numBits < count && !hReadBits())
			return false;
		out = hPeek(count);
		hConsume(count);
		return true;
	}
	bool hReceiveExtend(byte count, int16 &out) {
		uint16 v;
		if (!hGetBits(count, v))
			return false;
		out = extend(v, count);
		return true;
	}
	bool hTakeMarker(int &m) {
		if (!hReadBits())
			return false;
		m = _hmarker;
		_hmarker = -1;
		return true;
	}

	void workerStart(uint index, const Component &c, uint qt);
	bool workerAppendRow(uint index, const Common::Array<int16> &data);
};

bool Decoder::readMarker(byte &m) {
	for (;;) {
		// This should be an error as the JPEG spec doesn't allow extraneous data between marker segments.
		// libjpeg allows this though and there are images in the wild utilising it, so we are
		// forced to support this behavior.
		byte b;
		do {
			if (!readU8(b))
				return false;
		} while (b != 0xff);
		// Section B.1.1.2: "Any marker may optionally be preceded by any number of fill bytes, which are bytes
		// assigned code X'FF'."
		if (!readU8(b))
			return false;
		while (b == 0xff)
			if (!readU8(b))
				return false;
		if (b != 0x00 && b != 0xff) {
			m = b;
			return true;
		}
	}
}

bool Decoder::hReadBits() {
	while (_numBits <= 56) {
		// Fill with zero bits if we have reached the end.
		byte b = 0;
		if (_hmarker < 0 && !readU8(b))
			return false;
		if (b == 0xff) {
			byte next;
			if (!readU8(next))
				return false;
			// Check for byte stuffing.
			if (next != 0x00) {
				// We seem to have reached the end of entropy-coded data and encountered a marker.
				while (next == 0xff)
					if (!readU8(next))
						return false;
				if (next == 0x00)
					return fail("FF 00 found where marker was expected");
				_hmarker = next;
				continue;
			}
		}
		_bits |= (uint64)b << (56 - _numBits);
		_numBits += 8;
	}
	return true;
}

bool Decoder::hDecode(const HuffmanTable &t, byte &out) {
	if (_numBits < 16 && !hReadBits())
		return false;
	const uint16 p = hPeek(LUT_BITS);
	const byte size = t.lutSize[p];
	if (size > 0) {
		hConsume(size);
		out = t.lutValue[p];
		return true;
	}
	const uint16 bits = hPeek(16);
	for (byte i = LUT_BITS; i < 16; i++) {
		const int32 code = (int32)(bits >> (15 - i));
		if (code <= t.maxcode[i]) {
			hConsume(i + 1);
			const int32 index = code + t.delta[i];
			if (index < 0 || (uint)index >= t.values.size())
				return fail("huffman value out of range"); // Rust: index out of bounds
			out = t.values[index];
			return true;
		}
	}
	return fail("failed to decode huffman code");
}

bool Decoder::hDecodeFastAc(const HuffmanTable &t, bool &got, int16 &value, byte &run) {
	got = false;
	if (t.hasAcLut) {
		if (_numBits < LUT_BITS && !hReadBits())
			return false;
		const uint16 p = hPeek(LUT_BITS);
		const byte runSize = t.acRunSize[p];
		if (runSize != 0) {
			run = runSize >> 4;
			const byte size = runSize & 0x0f;
			hConsume(size);
			value = t.acValue[p];
			got = true;
		}
	}
	return true;
}

bool Decoder::updateComponentSizes(Dimensions size, Common::Array<Component> &components, Dimensions &mcu) {
	uint32 hMax = 0, vMax = 0;
	for (uint i = 0; i < components.size(); i++) {
		hMax = MAX<uint32>(hMax, components[i].hsf);
		vMax = MAX<uint32>(vMax, components[i].vsf);
	}
	struct CeilDiv {
		static bool f(uint32 x, uint32 y, uint16 &out) {
			if (x == 0 || y == 0)
				return false;
			out = (uint16)(1 + ((x - 1) / y));
			return true;
		}
	};
	if (!CeilDiv::f(size.width, hMax * 8, mcu.width) || !CeilDiv::f(size.height, vMax * 8, mcu.height))
		return fail("invalid dimensions");
	for (uint i = 0; i < components.size(); i++) {
		Component &c = components[i];
		if (!CeilDiv::f((uint32)size.width * c.hsf * (uint32)c.dctScale, hMax * 8, c.size.width) ||
		    !CeilDiv::f((uint32)size.height * c.vsf * (uint32)c.dctScale, vMax * 8, c.size.height))
			return fail("invalid dimensions");
		c.blockSize.width = (uint16)(mcu.width * c.hsf);
		c.blockSize.height = (uint16)(mcu.height * c.vsf);
	}
	return true;
}

bool Decoder::parseSof(byte marker) {
	uint length;
	if (!readLength(length))
		return false;
	if (length <= 6)
		return fail("invalid length in SOF");
	FrameInfo f;
	const byte n = marker - 0xc0;
	f.isBaseline = n == 0;
	f.isDifferential = (n >= 5 && n <= 7) || n >= 13;
	if (n == 0 || n == 1 || n == 5 || n == 9 || n == 13)
		f.codingProcess = kDctSequential;
	else if (n == 2 || n == 6 || n == 10 || n == 14)
		f.codingProcess = kDctProgressive;
	else
		f.codingProcess = kLossless;
	f.arithmetic = n >= 9;
	if (!readU8(f.precision))
		return false;
	if (f.precision == 8) {
	} else if (f.precision == 12) {
		if (f.isBaseline)
			return fail("12 bit sample precision is not allowed in baseline");
	} else if (f.codingProcess != kLossless || f.precision > 16) {
		return fail("invalid precision in frame header");
	}
	uint16 height, width;
	if (!readU16(height) || !readU16(width))
		return false;
	if (height == 0)
		return fail("DNL is not supported");
	if (width == 0)
		return fail("zero width in frame header");
	byte count;
	if (!readU8(count))
		return false;
	if (count == 0)
		return fail("zero component count in frame header");
	if (f.codingProcess == kDctProgressive && count > 4)
		return fail("progressive frame with more than 4 components");
	if (length != 6 + 3 * (uint)count)
		return fail("invalid length in SOF");
	for (uint k = 0; k < count; k++) {
		Component c;
		if (!readU8(c.identifier))
			return false;
		for (uint i = 0; i < f.components.size(); i++)
			if (f.components[i].identifier == c.identifier)
				return fail("duplicate frame component identifier");
		byte b, q;
		if (!readU8(b))
			return false;
		c.hsf = b >> 4;
		c.vsf = b & 0x0f;
		if (c.hsf == 0 || c.hsf > 4)
			return fail("invalid horizontal sampling factor");
		if (c.vsf == 0 || c.vsf > 4)
			return fail("invalid vertical sampling factor");
		if (!readU8(q))
			return false;
		if (q > 3 || (f.codingProcess == kLossless && q != 0))
			return fail("invalid quantization table index");
		c.qtIndex = q;
		f.components.push_back(c);
	}
	f.imageSize.width = width;
	f.imageSize.height = height;
	if (!updateComponentSizes(f.imageSize, f.components, f.mcuSize))
		return false;
	f.outputSize = f.imageSize;
	_frame = f;
	_hasFrame = true;
	return true;
}

bool Decoder::parseSos(ScanInfo &scan) {
	uint length;
	if (!readLength(length))
		return false;
	if (length == 0)
		return fail("zero length in SOS");
	byte count;
	if (!readU8(count))
		return false;
	if (count == 0 || count > 4)
		return fail("invalid component count in scan header");
	if (length != 4 + 2 * (uint)count)
		return fail("invalid length in SOS");
	for (uint k = 0; k < count; k++) {
		byte id;
		if (!readU8(id))
			return false;
		int ci = -1;
		for (uint i = 0; i < _frame.components.size(); i++)
			if (_frame.components[i].identifier == id) {
				ci = (int)i;
				break;
			}
		if (ci < 0)
			return fail("scan component identifier does not match any of the component identifiers defined in the frame");
		uint mx = 0;
		for (uint i = 0; i < scan.componentIndices.size(); i++) {
			if (scan.componentIndices[i] == (uint)ci)
				return fail("duplicate scan component identifier");
			mx = MAX(mx, scan.componentIndices[i]);
		}
		if ((uint)ci < mx)
			return fail("the scan component order does not follow the order in the frame header");
		byte b;
		if (!readU8(b))
			return false;
		const byte dc = b >> 4, ac = b & 0x0f;
		if (dc > 3 || (_frame.isBaseline && dc > 1))
			return fail("invalid dc table index");
		if (ac > 3 || (_frame.isBaseline && ac > 1))
			return fail("invalid ac table index");
		scan.componentIndices.push_back((uint)ci);
		scan.dcTableIndices.push_back(dc);
		scan.acTableIndices.push_back(ac);
	}
	uint32 blocksPerMcu = 0;
	for (uint i = 0; i < scan.componentIndices.size(); i++) {
		const Component &c = _frame.components[scan.componentIndices[i]];
		blocksPerMcu += (uint32)c.hsf * c.vsf;
	}
	if (count > 1 && blocksPerMcu > 10)
		return fail("scan with more than one component and more than 10 blocks per MCU");
	byte ss, se, b;
	if (!readU8(ss) || !readU8(se) || !readU8(b))
		return false;
	const byte ah = b >> 4, al = b & 0x0f;
	if (al >= _frame.precision)
		return fail("invalid point transform, must be less than the frame precision");
	// sequential only (progressive and lossless frames are refused at their SOF)
	if (se == 0)
		se = 63;
	if (ss != 0 || se != 63)
		return fail("spectral selection is not allowed in non-progressive scan");
	if (ah != 0 || al != 0)
		return fail("successive approximation is not allowed in non-progressive scan");
	scan.ssStart = ss;
	scan.ssEnd = se + 1;
	scan.ah = ah;
	scan.al = al;
	return true;
}

bool Decoder::parseDqt() {
	uint length;
	if (!readLength(length))
		return false;
	bool has[4] = {false, false, false, false};
	uint16 tables[4][64];
	while (length > 0) {
		byte b;
		if (!readU8(b))
			return false;
		const uint precision = b >> 4, index = b & 0x0f;
		if (precision > 1)
			return fail("invalid precision in DQT");
		if (index > 3)
			return fail("invalid destination identifier in DQT");
		if (length < 65 + 64 * precision)
			return fail("invalid length in DQT");
		for (uint i = 0; i < 64; i++) {
			if (precision == 0) {
				byte v;
				if (!readU8(v))
					return false;
				tables[index][i] = v;
			} else {
				if (!readU16(tables[index][i]))
					return false;
			}
		}
		for (uint i = 0; i < 64; i++)
			if (tables[index][i] == 0)
				return fail("quantization table contains element with a zero value");
		has[index] = true;
		length -= 65 + 64 * precision;
	}
	for (uint i = 0; i < 4; i++)
		if (has[i]) {
			for (uint j = 0; j < 64; j++)
				_qt[i][UNZIGZAG[j]] = tables[i][j];
			_hasQt[i] = true;
		}
	return true;
}

bool Decoder::parseDht() {
	uint length;
	if (!readLength(length))
		return false;
	HuffmanTable *dc[4] = {nullptr, nullptr, nullptr, nullptr}, *ac[4] = {nullptr, nullptr, nullptr, nullptr};
	bool ok = true;
	while (length > 17) {
		byte b;
		if (!readU8(b)) {
			ok = false;
			break;
		}
		const byte cls = b >> 4;
		const uint index = b & 0x0f;
		if (cls != 0 && cls != 1) {
			ok = fail("invalid class in DHT");
			break;
		}
		if (_hasFrame && _frame.isBaseline && index > 1) {
			ok = fail("a maximum of two huffman tables per class are allowed in baseline");
			break;
		}
		if (index > 3) {
			ok = fail("invalid destination identifier in DHT");
			break;
		}
		byte counts[16];
		for (uint i = 0; i < 16 && ok; i++)
			ok = readU8(counts[i]);
		if (!ok)
			break;
		uint size = 0;
		for (uint i = 0; i < 16; i++)
			size += counts[i];
		if (size == 0) {
			ok = fail("encountered table with zero length in DHT");
			break;
		} else if (size > 256) {
			ok = fail("encountered table with excessive length in DHT");
			break;
		} else if (size > length - 17) {
			ok = fail("invalid length in DHT");
			break;
		}
		byte values[256];
		for (uint i = 0; i < size && ok; i++)
			ok = readU8(values[i]);
		if (!ok)
			break;
		HuffmanTable *t = new HuffmanTable();
		if (!t->init(counts, values, size, cls, err)) {
			delete t;
			ok = false;
			break;
		}
		HuffmanTable *&slot = cls == 0 ? dc[index] : ac[index];
		delete slot;
		slot = t;
		length -= 17 + size;
	}
	if (ok && length != 0)
		ok = fail("invalid length in DHT");
	if (!ok) {
		for (uint i = 0; i < 4; i++) {
			delete dc[i];
			delete ac[i];
		}
		return false;
	}
	for (uint i = 0; i < 4; i++) {
		if (dc[i]) {
			delete _dc[i];
			_dc[i] = dc[i];
		}
		if (ac[i]) {
			delete _ac[i];
			_ac[i] = ac[i];
		}
	}
	return true;
}

bool Decoder::parseApp(byte marker) {
	uint length;
	if (!readLength(length))
		return false;
	uint bytesRead = 0;
	const uint m = marker - M_APP0;
	if (m == 0) {
		if (length >= 5) {
			if (_pos + 5 > _len)
				return fail("unexpected end of file");
			const byte *b = _d + _pos;
			_pos += 5;
			bytesRead = 5;
			if (!memcmp(b, "JFIF\0", 5))
				_isJfif = true;
			else if (!memcmp(b, "AVI1\0", 5))
				_isMjpeg = true;
		}
	} else if (m == 1) {
		if (_pos + length > _len)
			return fail("unexpected end of file");
		_pos += length; // Exif / XMP: not used
		bytesRead = length;
	} else if (m == 2 || m == 13) {
		const uint need = m == 2 ? 15 : 14; // APP2: length > 14; APP13: length >= 14
		if (length >= need) {
			if (_pos + 14 > _len)
				return fail("unexpected end of file");
			const byte *b = _d + _pos;
			_pos += 14;
			bytesRead = 14;
			if ((m == 2 && !memcmp(b, "ICC_PROFILE\0", 12)) || (m == 13 && !memcmp(b, "Photoshop 3.0\0", 14))) {
				if (_pos + (length - bytesRead) > _len)
					return fail("unexpected end of file");
				_pos += length - bytesRead; // ICC profile / Photoshop resources: not used
				bytesRead = length;
			}
		}
	} else if (m == 14) {
		if (length >= 12) {
			if (_pos + 12 > _len)
				return fail("unexpected end of file");
			const byte *b = _d + _pos;
			_pos += 12;
			bytesRead = 12;
			if (!memcmp(b, "Adobe\0", 6)) {
				if (b[11] > 2)
					return fail("invalid color transform in adobe app segment");
				_adobe = b[11];
			}
		}
	}
	return skipBytes(length - bytesRead);
}

void Decoder::fillDefaultMjpegTables(const ScanInfo &scan) {
	// Section K.3.3
	static const byte dc0Bits[16] = {0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
	static const byte dc1Bits[16] = {0x00, 0x03, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
	static const byte dcVals[12] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B};
	static const byte ac0Bits[16] = {0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05, 0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7D};
	static const byte ac0Vals[162] = {
		0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
		0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0,
		0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28,
		0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
		0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
		0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
		0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7,
		0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5,
		0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2,
		0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8,
		0xF9, 0xFA
	};
	static const byte ac1Bits[16] = {0x00, 0x02, 0x01, 0x02, 0x04, 0x04, 0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77};
	static const byte ac1Vals[162] = {
		0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
		0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0,
		0x15, 0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26,
		0x27, 0x28, 0x29, 0x2A, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
		0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
		0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
		0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5,
		0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3,
		0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA,
		0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8,
		0xF9, 0xFA
	};
	Common::String e;
	struct Uses {
		static bool f(const Common::Array<uint> &v, uint i) {
			for (uint k = 0; k < v.size(); k++)
				if (v[k] == i)
					return true;
			return false;
		}
	};
	if (!_dc[0] && Uses::f(scan.dcTableIndices, 0)) {
		_dc[0] = new HuffmanTable();
		_dc[0]->init(dc0Bits, dcVals, 12, 0, e); // Table K.3
	}
	if (!_dc[1] && Uses::f(scan.dcTableIndices, 1)) {
		_dc[1] = new HuffmanTable();
		_dc[1]->init(dc1Bits, dcVals, 12, 0, e); // Table K.4
	}
	if (!_ac[0] && Uses::f(scan.acTableIndices, 0)) {
		_ac[0] = new HuffmanTable();
		_ac[0]->init(ac0Bits, ac0Vals, 162, 1, e); // Table K.5
	}
	if (!_ac[1] && Uses::f(scan.acTableIndices, 1)) {
		_ac[1] = new HuffmanTable();
		_ac[1]->init(ac1Bits, ac1Vals, 162, 1, e); // Table K.6
	}
}

bool Decoder::decodeBlock(int16 *coefficients, const HuffmanTable *dc, const HuffmanTable *ac, byte ssStart, byte ssEnd, byte al,
                          uint16 &eobRun, int16 &dcPredictor) {
	if (ssStart == 0) {
		// Section F.2.2.1, Figure F.12
		byte value;
		if (!hDecode(*dc, value))
			return false;
		int16 diff = 0;
		if (value == 0) {
			diff = 0;
		} else if (value <= 11) {
			if (!hReceiveExtend(value, diff))
				return false;
		} else {
			// Section F.1.2.1.1, Table F.1
			return fail("invalid DC difference magnitude category");
		}
		// Malicious JPEG files can cause this add to overflow, therefore wrapping_add.
		dcPredictor = (int16)(uint16)((uint16)dcPredictor + (uint16)diff);
		coefficients[0] = (int16)(uint16)((uint16)dcPredictor << al);
	}
	byte index = MAX<byte>(ssStart, 1);
	if (index < ssEnd && eobRun > 0) {
		eobRun -= 1;
		return true;
	}
	// Section F.1.2.2.1
	while (index < ssEnd) {
		bool got;
		int16 value;
		byte run;
		if (!hDecodeFastAc(*ac, got, value, run))
			return false;
		if (got) {
			index += run;
			if (index >= ssEnd)
				break;
			coefficients[UNZIGZAG[index]] = (int16)(uint16)((uint16)value << al);
			index += 1;
		} else {
			byte b;
			if (!hDecode(*ac, b))
				return false;
			const byte r = b >> 4, s = b & 0x0f;
			if (s == 0) {
				if (r == 15) {
					index += 16; // Run length of 16 zero coefficients.
				} else {
					eobRun = (uint16)((1u << r) - 1);
					if (r > 0) {
						uint16 v;
						if (!hGetBits(r, v))
							return false;
						eobRun = (uint16)(eobRun + v);
					}
					break;
				}
			} else {
				index += r;
				if (index >= ssEnd)
					break;
				int16 v;
				if (!hReceiveExtend(s, v))
					return false;
				coefficients[UNZIGZAG[index]] = (int16)(uint16)((uint16)v << al);
				index += 1;
			}
		}
	}
	return true;
}

// --- the SSSE3 IDCT of jpeg-decoder (arch/ssse3.rs), lane by lane ---

inline int16 adds(int16 a, int16 b) {
	return (int16)CLIP<int32>((int32)a + b, -32768, 32767);
}
inline int16 subs(int16 a, int16 b) {
	return (int16)CLIP<int32>((int32)a - b, -32768, 32767);
}
/** _mm_mulhrs_epi16: (a * b + 0x4000) >> 15, low 16 bits */
inline int16 mulhrs(int16 a, int16 b) {
	return (int16)(uint16)(uint32)((((int32)a * (int32)b) + 0x4000) >> 15);
}
inline byte packus(int16 v) {
	return (byte)CLIP<int32>(v, 0, 255);
}

/** One 1-D IDCT over the 8 lanes of data[0..8] (each an 8-lane vector). */
void idct8(int16 data[8][8]) {
	for (uint l = 0; l < 8; l++) {
		int16 p2 = data[2][l];
		int16 p3 = data[6][l];
		int16 p1 = mulhrs(adds(p2, p3), 17734); // 0.5411961
		int16 t2 = subs(subs(p1, p3), mulhrs(p3, 27779)); // 0.847759065
		int16 t3 = adds(p1, mulhrs(p2, 25079)); // 0.765366865

		p2 = data[0][l];
		p3 = data[4][l];
		int16 t0 = adds(p2, p3);
		int16 t1 = subs(p2, p3);

		const int16 x0 = adds(t0, t3);
		const int16 x3 = subs(t0, t3);
		const int16 x1 = adds(t1, t2);
		const int16 x2 = subs(t1, t2);

		t0 = data[7][l];
		t1 = data[5][l];
		t2 = data[3][l];
		t3 = data[1][l];

		p3 = adds(t0, t2);
		int16 p4 = adds(t1, t3);
		p1 = adds(t0, t3);
		p2 = adds(t1, t2);
		int16 p5 = adds(p3, p4);
		p5 = adds(p5, mulhrs(p5, 5763)); // 0.175875602

		t0 = mulhrs(t0, 9786); // 0.298631336
		t1 = adds(adds(t1, t1), mulhrs(t1, 1741)); // 0.053119869
		t2 = adds(adds(t2, adds(t2, t2)), mulhrs(t2, 2383)); // 0.072711026
		t3 = adds(t3, mulhrs(t3, 16427)); // 0.501321110

		p1 = subs(p5, mulhrs(p1, 29490)); // 0.899976223
		p2 = subs(subs(subs(p5, p2), p2), mulhrs(p2, 18446)); // 0.562915447

		p3 = subs(mulhrs(p3, -31509), p3); // -0.961570560
		p4 = mulhrs(p4, -12785); // -0.390180644

		t3 = adds(adds(p1, p4), t3);
		t2 = adds(adds(p2, p3), t2);
		t1 = adds(adds(p2, p4), t1);
		t0 = adds(adds(p1, p3), t0);

		data[0][l] = adds(x0, t3);
		data[7][l] = subs(x0, t3);
		data[1][l] = adds(x1, t2);
		data[6][l] = subs(x1, t2);
		data[2][l] = adds(x2, t1);
		data[5][l] = subs(x2, t1);
		data[3][l] = adds(x3, t0);
		data[4][l] = subs(x3, t0);
	}
}

void transpose8(int16 data[8][8]) {
	for (uint i = 0; i < 8; i++)
		for (uint j = i + 1; j < 8; j++) {
			int16 t = data[i][j];
			data[i][j] = data[j][i];
			data[j][i] = t;
		}
}

void dequantizeAndIdctBlock8x8(const int16 *coefficients, const uint16 *qt, uint stride, byte *output) {
	const int SHIFT = 3;
	// Read the DCT coefficients, scale them up and dequantize them.
	int16 data[8][8];
	for (uint i = 0; i < 8; i++)
		for (uint l = 0; l < 8; l++) {
			const uint16 prod = (uint16)((uint32)(uint16)coefficients[i * 8 + l] * qt[i * 8 + l]); // _mm_mullo_epi16
			data[i][l] = (int16)(uint16)(prod << SHIFT);
		}
	// Usual column IDCT - transpose - column IDCT - transpose approach.
	idct8(data);
	transpose8(data);
	idct8(data);
	transpose8(data);
	// The two passes give a factor of 8; values are 128-centered with a rounding bias.
	const int16 OFFSET = 128 << (SHIFT + 3);
	const int16 ROUNDING_BIAS = (1 << (SHIFT + 3)) >> 1;
	for (uint i = 0; i < 8; i++)
		for (uint l = 0; l < 8; l++) {
			const int16 v = adds(data[i][l], OFFSET + ROUNDING_BIAS);
			output[stride * i + l] = packus((int16)(v >> (SHIFT + 3)));
		}
}

void Decoder::workerStart(uint index, const Component &c, uint qt) {
	_offsets[index] = 0;
	_results[index].clear();
	_results[index].resize((uint)c.blockSize.width * c.blockSize.height * c.dctScale * c.dctScale);
	memset(_results[index].data(), 0, _results[index].size());
	_wcomp[index] = c;
	_wqt[index] = qt;
}

bool Decoder::workerAppendRow(uint index, const Common::Array<int16> &data) {
	// Convert coefficients from a MCU row to samples.
	const Component &c = _wcomp[index];
	const uint blockCount = (uint)c.blockSize.width * c.vsf;
	const uint lineStride = (uint)c.blockSize.width * c.dctScale;
	for (uint i = 0; i < blockCount; i++) {
		const uint x = (i % c.blockSize.width) * c.dctScale;
		const uint y = (i / c.blockSize.width) * c.dctScale;
		const uint o = _offsets[index] + y * lineStride + x;
		if ((uint64)o + lineStride * 7 + 7 >= _results[index].size())
			return fail("image data past the end of the plane"); // Rust: panics
		dequantizeAndIdctBlock8x8(&data[i * 64], _qt[_wqt[index]], lineStride, _results[index].data() + o);
	}
	_offsets[index] += blockCount * c.dctScale * c.dctScale;
	return true;
}

bool Decoder::decodeScan(const ScanInfo &scan, const bool *finished, int &marker, bool &hasData, Bytes *data) {
	const FrameInfo &frame = _frame;
	Common::Array<Component> components;
	for (uint i = 0; i < scan.componentIndices.size(); i++)
		components.push_back(frame.components[scan.componentIndices[i]]);
	// Verify that all required quantization tables has been set.
	for (uint i = 0; i < components.size(); i++)
		if (!_hasQt[components[i].qtIndex])
			return fail("use of unset quantization table");
	if (_isMjpeg)
		fillDefaultMjpegTables(scan);
	// Verify that all required huffman tables has been set.
	if (scan.ssStart == 0)
		for (uint i = 0; i < scan.dcTableIndices.size(); i++)
			if (!_dc[scan.dcTableIndices[i]])
				return fail("scan makes use of unset dc huffman table");
	if (scan.ssEnd > 1)
		for (uint i = 0; i < scan.acTableIndices.size(); i++)
			if (!_ac[scan.acTableIndices[i]])
				return fail("scan makes use of unset ac huffman table");
	// Prepare the worker for the work to come.
	for (uint i = 0; i < components.size(); i++)
		if (finished[i])
			workerStart(i, components[i], components[i].qtIndex);

	const bool isInterleaved = components.size() > 1;
	int16 dummyBlock[64];
	_bits = 0;
	_numBits = 0;
	_hmarker = -1;
	int16 dcPredictors[MAX_COMPONENTS] = {0, 0, 0, 0};
	uint16 mcusLeftUntilRestart = _restartInterval;
	byte expectedRstNum = 0;
	uint16 eobRun = 0;
	Common::Array<int16> mcuRowCoefficients[MAX_COMPONENTS];
	for (uint i = 0; i < components.size(); i++)
		if (finished[i]) {
			const uint n = (uint)components[i].blockSize.width * components[i].vsf * 64;
			mcuRowCoefficients[i].resize(n);
			for (uint k = 0; k < n; k++)
				mcuRowCoefficients[i][k] = 0;
		}
	// 4.8.2: When reading from the stream, if the data is non-interleaved then an MCU consists of exactly one block.
	uint16 mcuH[MAX_COMPONENTS], mcuV[MAX_COMPONENTS];
	for (uint i = 0; i < components.size(); i++) {
		mcuH[i] = isInterleaved ? components[i].hsf : 1;
		mcuV[i] = isInterleaved ? components[i].vsf : 1;
	}
	const uint16 maxMcuX = isInterleaved ? frame.mcuSize.width : components[0].blockSize.width;
	const uint16 maxMcuY = isInterleaved ? frame.mcuSize.height : components[0].blockSize.height;

	for (uint16 mcuY = 0; mcuY < maxMcuY; mcuY++) {
		if ((uint32)mcuY * 8 >= frame.imageSize.height)
			break;
		for (uint16 mcuX = 0; mcuX < maxMcuX; mcuX++) {
			if ((uint32)mcuX * 8 >= frame.imageSize.width)
				break;
			if (_restartInterval > 0) {
				if (mcusLeftUntilRestart == 0) {
					int m;
					if (!hTakeMarker(m))
						return false;
					if (m >= 0 && isRst((byte)m)) {
						if ((byte)(m - M_RST0) != expectedRstNum)
							return fail("found RST where another RST was expected");
						hReset();
						// Section F.2.1.3.1
						for (uint k = 0; k < MAX_COMPONENTS; k++)
							dcPredictors[k] = 0;
						// Section G.1.2.2
						eobRun = 0;
						expectedRstNum = (expectedRstNum + 1) % 8;
						mcusLeftUntilRestart = _restartInterval;
					} else if (m >= 0) {
						return fail("found marker inside scan where RST was expected");
					} else {
						return fail("no marker found where RST was expected");
					}
				}
				mcusLeftUntilRestart -= 1;
			}
			for (uint i = 0; i < components.size(); i++) {
				const Component &component = components[i];
				for (uint16 vPos = 0; vPos < mcuV[i]; vPos++)
					for (uint16 hPos = 0; hPos < mcuH[i]; hPos++) {
						int16 *coefficients;
						if (finished[i]) {
							// The worker operates in batches as if we were always interleaved: distinguish between a
							// single-shot buffer and one that's currently in process (for a non-interleaved stream)
							const uint16 batchRow = isInterleaved ? 0 : (uint16)(mcuY % component.vsf);
							const uint blockY = (uint)batchRow * mcuV[i] + vPos;
							const uint blockX = (uint)mcuX * mcuH[i] + hPos;
							const uint blockOffset = (blockY * component.blockSize.width + blockX) * 64;
							if (blockOffset + 64 > mcuRowCoefficients[i].size())
								return fail("block past the end of the MCU row"); // Rust: panics
							coefficients = &mcuRowCoefficients[i][blockOffset];
						} else {
							coefficients = dummyBlock;
						}
						// successive_approximation_high == 0 in a sequential scan
						if (!decodeBlock(coefficients, _dc[scan.dcTableIndices[i]], _ac[scan.acTableIndices[i]], scan.ssStart,
						                 scan.ssEnd, scan.al, eobRun, dcPredictors[i]))
							return false;
					}
			}
		}
		// Send the coefficients from this MCU row to the worker for dequantization and idct.
		for (uint i = 0; i < components.size(); i++) {
			if (!finished[i])
				continue;
			const Component &component = components[i];
			// In the event of non-interleaved streams, if we're still building the buffer out, keep going; don't send
			// it yet. We also need to ensure we don't skip over the last row(s) of the image.
			if (!isInterleaved && ((uint32)mcuY + 1) * 8 < frame.imageSize.height && (mcuY + 1) % component.vsf > 0)
				continue;
			if (!workerAppendRow(i, mcuRowCoefficients[i]))
				return false;
			for (uint k = 0; k < mcuRowCoefficients[i].size(); k++)
				mcuRowCoefficients[i][k] = 0;
		}
	}
	int m;
	if (!hTakeMarker(m))
		return false;
	while (m >= 0 && isRst((byte)m)) {
		byte mm;
		const Common::String keep = err;
		if (readMarker(mm)) {
			m = mm;
		} else {
			err = keep; // read_marker().ok()
			m = -1;
		}
	}
	marker = m;
	hasData = false;
	for (uint i = 0; i < components.size(); i++)
		if (finished[i])
			hasData = true;
	if (hasData) {
		for (uint i = 0; i < scan.componentIndices.size(); i++)
			if (finished[i]) {
				data[scan.componentIndices[i]] = _results[i];
				_results[i].clear();
			}
	}
	return true;
}

ColorTransform Decoder::determineColorTransform() const {
	const FrameInfo &frame = _frame;
	if (frame.components.size() == 1)
		return kCtGrayscale;
	// https://entropymine.wordpress.com/2018/10/22/how-is-a-jpeg-images-color-type-determined/
	if (frame.components.size() == 3) {
		const byte a = frame.components[0].identifier, b = frame.components[1].identifier, c = frame.components[2].identifier;
		if (a == 1 && b == 2 && c == 3)
			return kCtYCbCr;
		if (a == 1 && b == 34 && c == 35)
			return kCtJcsBgYcc;
		if (a == 82 && b == 71 && c == 66)
			return kCtRGB;
		if (a == 114 && b == 103 && c == 98)
			return kCtJcsBgRgb;
		if (_isJfif)
			return kCtYCbCr;
	}
	if (_adobe != kAdobeNone) {
		switch (_adobe) {
		case kAdobeUnknown:
			if (frame.components.size() == 3)
				return kCtRGB;
			else if (frame.components.size() == 4)
				return kCtCMYK;
			break;
		case kAdobeYCbCr:
			return kCtYCbCr;
		case kAdobeYCCK:
			return kCtYCCK;
		default:
			break;
		}
	} else if (frame.components.size() == 4) {
		return kCtCMYK;
	}
	if (frame.components.size() == 4)
		return kCtYCCK;
	else if (frame.components.size() == 3)
		return kCtYCbCr;
	return kCtUnknown;
}

// --- colour conversion and upsampling ---

const int32 FIXED_POINT_OFFSET = 20;
const int32 HALF = (1 << FIXED_POINT_OFFSET) / 2;

int32 stbiF2f(float x) {
	return (int32)(x * (float)(1 << FIXED_POINT_OFFSET) + 0.5f);
}

byte clampFixedPoint(int32 value) {
	return (byte)CLIP<int32>(value >> FIXED_POINT_OFFSET, 0, 255);
}

/** ITU-R BT.601, based on libjpeg-turbo's jdcolext.c */
void ycbcrToRgb(byte y8, byte cb8, byte cr8, byte *out) {
	const int32 y = (int32)y8 * (1 << FIXED_POINT_OFFSET) + HALF;
	const int32 cb = (int32)cb8 - 128;
	const int32 cr = (int32)cr8 - 128;
	out[0] = clampFixedPoint(y + stbiF2f(1.40200f) * cr);
	out[1] = clampFixedPoint(y - stbiF2f(0.34414f) * cb - stbiF2f(0.71414f) * cr);
	out[2] = clampFixedPoint(y + stbiF2f(1.77200f) * cb);
}

/** arch/ssse3.rs color_convert_line_ycbcr: the first (num / 8 - 1) * 8 pixels in 16-bit fixed point. */
uint colorConvertLineYcbcrSsse3(const byte *y, const byte *cb, const byte *cr, byte *output, uint num) {
	const uint numVecs = num / 8 >= 1 ? num / 8 - 1 : 0;
	const int SHIFT = 6;
	for (uint k = 0; k < numVecs * 8; k++) {
		const int16 yy = adds((int16)(y[k] << SHIFT), (int16)((1 << SHIFT) >> 1));
		const int16 cbb = subs((int16)(cb[k] << SHIFT), (int16)(128 << SHIFT));
		const int16 crr = subs((int16)(cr[k] << SHIFT), (int16)(128 << SHIFT));
		// Compute cr * 1.402, cb * 0.34414, cr * 0.71414, cb * 1.772
		const int16 cr140200 = adds(mulhrs(crr, 13173), crr);
		const int16 cb034414 = mulhrs(cbb, 11276);
		const int16 cr071414 = mulhrs(crr, 23401);
		const int16 cb177200 = adds(mulhrs(cbb, 25297), cbb);
		const int16 r = adds(yy, cr140200);
		const int16 g = subs(yy, adds(cb034414, cr071414));
		const int16 b = adds(yy, cb177200);
		output[3 * k] = packus((int16)(r >> SHIFT));
		output[3 * k + 1] = packus((int16)(g >> SHIFT));
		output[3 * k + 2] = packus((int16)(b >> SHIFT));
	}
	return numVecs * 8;
}

/** `lines[c]` = component c's upsampled line; output = `width` pixels. */
bool colorConvertLine(ColorTransform ct, uint ncomp, Bytes *lines, byte *output, uint width) {
	if (ncomp == 3) {
		switch (ct) {
		case kCtNone:
			for (uint c = 0, o = 0; c < 3; c++)
				for (uint i = 0; i < lines[c].size() && o < width * 3; i++)
					output[o++] = lines[c][i];
			return true;
		case kCtRGB:
			for (uint i = 0; i < width; i++) {
				output[3 * i] = lines[0][i];
				output[3 * i + 1] = lines[1][i];
				output[3 * i + 2] = lines[2][i];
			}
			return true;
		case kCtYCbCr: {
			const uint arch = colorConvertLineYcbcrSsse3(lines[0].data(), lines[1].data(), lines[2].data(), output, width);
			for (uint i = arch; i < width; i++)
				ycbcrToRgb(lines[0][i], lines[1][i], lines[2][i], output + 3 * i);
			return true;
		}
		default:
			return false;
		}
	} else if (ncomp == 4) {
		switch (ct) {
		case kCtNone:
			for (uint c = 0, o = 0; c < 4; c++)
				for (uint i = 0; i < lines[c].size() && o < width * 4; i++)
					output[o++] = lines[c][i];
			return true;
		case kCtCMYK:
			for (uint i = 0; i < width; i++) {
				output[4 * i] = 255 - lines[0][i];
				output[4 * i + 1] = 255 - lines[1][i];
				output[4 * i + 2] = 255 - lines[2][i];
				output[4 * i + 3] = 255 - lines[3][i];
			}
			return true;
		case kCtYCCK:
			for (uint i = 0; i < width; i++) {
				ycbcrToRgb(lines[0][i], lines[1][i], lines[2][i], output + 4 * i);
				output[4 * i + 3] = 255 - lines[3][i];
			}
			return true;
		default:
			return false;
		}
	}
	return false;
}

enum UpKind { kUpH1V1, kUpH2V1, kUpH1V2, kUpH2V2, kUpGeneric };

struct UpComp {
	UpKind kind;
	uint hScale;
	uint vScale;
	uint width;
	uint height;
	uint rowStride;
};

/** upsampler.rs: one row `row` of a component into `output`. */
void upsampleRow(const UpComp &u, const Bytes &plane, uint row, uint outputWidth, byte *output) {
	const byte *input = plane.data();
	switch (u.kind) {
	case kUpH1V1:
		memcpy(output, input + row * u.rowStride, outputWidth);
		break;
	case kUpH2V1: {
		const byte *in = input + row * u.rowStride;
		const uint w = u.width;
		if (w == 1) {
			output[0] = in[0];
			output[1] = in[0];
			break;
		}
		output[0] = in[0];
		output[1] = (byte)(((uint32)in[0] * 3 + in[1] + 2) >> 2);
		for (uint i = 1; i < w - 1; i++) {
			const uint32 sample = 3 * (uint32)in[i] + 2;
			output[i * 2] = (byte)((sample + in[i - 1]) >> 2);
			output[i * 2 + 1] = (byte)((sample + in[i + 1]) >> 2);
		}
		output[(w - 1) * 2] = (byte)(((uint32)in[w - 1] * 3 + in[w - 2] + 2) >> 2);
		output[(w - 1) * 2 + 1] = in[w - 1];
		break;
	}
	case kUpH1V2:
	case kUpH2V2: {
		// row_far: the previous row for an even row, the next one for an odd row (f32 arithmetic in Rust)
		const uint rowNear = row / 2;
		uint rowFar;
		if (row % 2 == 0)
			rowFar = rowNear == 0 ? 0 : rowNear - 1;
		else
			rowFar = MIN<uint>(rowNear + 1, u.height - 1);
		const byte *near = input + rowNear * u.rowStride;
		const byte *far = input + rowFar * u.rowStride;
		if (u.kind == kUpH1V2) {
			for (uint i = 0; i < outputWidth; i++)
				output[i] = (byte)((3 * (uint32)near[i] + far[i] + 2) >> 2);
			break;
		}
		const uint w = u.width;
		if (w == 1) {
			const byte value = (byte)((3 * (uint32)near[0] + far[0] + 2) >> 2);
			output[0] = value;
			output[1] = value;
			break;
		}
		uint32 t1 = 3 * (uint32)near[0] + far[0];
		output[0] = (byte)((t1 + 2) >> 2);
		for (uint i = 1; i < w; i++) {
			const uint32 t0 = t1;
			t1 = 3 * (uint32)near[i] + far[i];
			output[i * 2 - 1] = (byte)((3 * t0 + t1 + 8) >> 4);
			output[i * 2] = (byte)((3 * t1 + t0 + 8) >> 4);
		}
		output[w * 2 - 1] = (byte)((t1 + 2) >> 2);
		break;
	}
	case kUpGeneric: {
		// Uses nearest neighbor sampling
		uint index = 0;
		const uint start = (row / u.vScale) * u.rowStride;
		for (uint i = 0; i < u.width; i++)
			for (uint k = 0; k < u.hScale; k++)
				output[index++] = input[start + i];
		break;
	}
	}
}

bool Decoder::computeImage(Bytes *planes, Bytes &out) {
	const Common::Array<Component> &components = _frame.components;
	const Dimensions outputSize = _frame.outputSize;
	const uint n = components.size();
	for (uint i = 0; i < n; i++)
		if (planes[i].empty())
			return fail("not all components have data");
	if (n == 1) {
		const Component &component = components[0];
		out = planes[0];
		const uint width = component.size.width, height = component.size.height;
		const uint lineStride = (uint)component.blockSize.width * component.dctScale;
		// if the image width is a multiple of the block size, then we don't have to move bytes in the decoded data
		if (outputSize.width != lineStride)
			for (uint y = 1; y < height; y++)
				memmove(out.data() + y * width, out.data() + y * lineStride, width);
		const uint size = width * height;
		const uint old = out.size();
		out.resize(size);
		for (uint i = old; i < size; i++)
			out[i] = 0;
		return true;
	}
	const ColorTransform ct = determineColorTransform();
	if (!((n == 3 && (ct == kCtNone || ct == kCtRGB || ct == kCtYCbCr)) || (n == 4 && (ct == kCtNone || ct == kCtCMYK || ct == kCtYCCK))))
		return fail("unsupported colour transform");
	// Upsampler::new
	byte hMax = 0, vMax = 0;
	uint maxW = 0;
	for (uint i = 0; i < n; i++) {
		hMax = MAX(hMax, components[i].hsf);
		vMax = MAX(vMax, components[i].vsf);
		maxW = MAX<uint>(maxW, components[i].size.width);
	}
	UpComp ups[MAX_COMPONENTS];
	for (uint i = 0; i < n; i++) {
		const Component &c = components[i];
		UpComp &u = ups[i];
		const bool h1 = c.hsf == hMax || outputSize.width == 1;
		const bool v1 = c.vsf == vMax || outputSize.height == 1;
		const bool h2 = c.hsf * 2 == hMax;
		const bool v2 = c.vsf * 2 == vMax;
		u.hScale = u.vScale = 1;
		if (h1 && v1) {
			u.kind = kUpH1V1;
		} else if (h2 && v1) {
			u.kind = kUpH2V1;
		} else if (h1 && v2) {
			u.kind = kUpH1V2;
		} else if (h2 && v2) {
			u.kind = kUpH2V2;
		} else if (hMax % c.hsf != 0 || vMax % c.vsf != 0) {
			return fail("non-integer subsampling ratio");
		} else {
			u.kind = kUpGeneric;
			u.hScale = hMax / c.hsf;
			u.vScale = vMax / c.vsf;
		}
		u.width = c.size.width;
		u.height = c.size.height;
		u.rowStride = (uint)c.blockSize.width * c.dctScale;
	}
	const uint lineBufferSize = maxW * hMax;
	const uint lineSize = (uint)outputSize.width * n;
	out.resize(lineSize * outputSize.height);
	Bytes lines[MAX_COMPONENTS];
	for (uint i = 0; i < n; i++)
		lines[i].resize(lineBufferSize);
	for (uint row = 0; row < outputSize.height; row++) {
		for (uint i = 0; i < n; i++) {
			memset(lines[i].data(), 0, lineBufferSize);
			upsampleRow(ups[i], planes[i], row, outputSize.width, lines[i].data());
		}
		if (!colorConvertLine(ct, n, lines, out.data() + row * lineSize, outputSize.width))
			return fail("unsupported colour transform");
	}
	return true;
}

bool Decoder::decode(Bytes &out) {
	byte b0, b1;
	if (!readU8(b0) || !readU8(b1) || b0 != 0xff || b1 != M_SOI)
		return fail("first two bytes are not an SOI marker");
	byte previousMarker = M_SOI;
	int pendingMarker = -1;
	uint scansProcessed = 0;
	Bytes planes[MAX_COMPONENTS];
	for (;;) {
		byte marker;
		if (pendingMarker >= 0) {
			marker = (byte)pendingMarker;
			pendingMarker = -1;
		} else if (!readMarker(marker)) {
			return false;
		}
		if (isSof(marker)) {
			// Section 4.10: only one frame in the sequential and progressive processes
			if (_hasFrame)
				return fail("hierarchical JPEG is not supported");
			if (!parseSof(marker))
				return false;
			const uint count = _frame.components.size();
			if (_frame.isDifferential)
				return fail("hierarchical JPEG is not supported");
			if (_frame.arithmetic)
				return fail("arithmetic entropy coding is not supported");
			if (_frame.codingProcess != kDctSequential)
				return fail("progressive / lossless JPEG is not supported"); // not ported: no such file in the game
			if (_frame.precision != 8)
				return fail("unsupported sample precision");
			if (count != 1 && count != 3 && count != 4)
				return fail("unsupported component count");
			// Make sure we support the subsampling ratios used.
			{
				byte hMax = 0, vMax = 0;
				for (uint i = 0; i < count; i++) {
					hMax = MAX(hMax, _frame.components[i].hsf);
					vMax = MAX(vMax, _frame.components[i].vsf);
				}
				for (uint i = 0; i < count; i++) {
					const Component &c = _frame.components[i];
					const bool h1 = c.hsf == hMax || _frame.imageSize.width == 1;
					const bool v1 = c.vsf == vMax || _frame.imageSize.height == 1;
					const bool h2 = c.hsf * 2 == hMax, v2 = c.vsf * 2 == vMax;
					if (!((h1 || h2) && (v1 || v2)) && (hMax % c.hsf != 0 || vMax % c.vsf != 0))
						return fail("non-integer subsampling ratio");
				}
			}
			for (uint i = 0; i < MAX_COMPONENTS; i++)
				planes[i].clear();
		} else if (marker == M_SOS) {
			if (!_hasFrame)
				return fail("scan encountered before frame");
			ScanInfo scan;
			if (!parseSos(scan))
				return false;
			// which components this scan completes
			bool finished[MAX_COMPONENTS] = {false, false, false, false};
			if (scan.al == 0) {
				for (uint k = 0; k < scan.componentIndices.size(); k++) {
					const uint i = scan.componentIndices[k];
					if (_coefficientsFinished[i] == ~(uint64)0)
						continue;
					for (uint j = scan.ssStart; j < scan.ssEnd; j++)
						_coefficientsFinished[i] |= (uint64)1 << j;
					if (_coefficientsFinished[i] == ~(uint64)0)
						finished[k] = true;
				}
			}
			int m;
			bool hasData;
			Bytes data[MAX_COMPONENTS];
			if (!decodeScan(scan, finished, m, hasData, data))
				return false;
			if (hasData)
				for (uint i = 0; i < _frame.components.size(); i++)
					if (!data[i].empty() && _coefficientsFinished[i] == ~(uint64)0)
						planes[i] = data[i];
			pendingMarker = m;
			scansProcessed++;
		} else if (marker == M_DQT) {
			if (!parseDqt())
				return false;
		} else if (marker == M_DHT) {
			if (!parseDht())
				return false;
		} else if (marker == M_DAC) {
			return fail("arithmetic entropy coding is not supported");
		} else if (marker == M_DRI) {
			uint length;
			if (!readLength(length))
				return false;
			if (length != 2)
				return fail("DRI with invalid length");
			if (!readU16(_restartInterval))
				return false;
		} else if (marker == M_COM) {
			uint length;
			if (!readLength(length) || !skipBytes(length))
				return false;
		} else if (isApp(marker)) {
			if (!parseApp(marker))
				return false;
		} else if (isRst(marker)) {
			// Some encoders emit a final RST marker after entropy-coded data, which decode_scan does not take care
			// of. So if we encounter one, we ignore it.
			if (previousMarker != M_SOS)
				return fail("RST found outside of entropy-coded data");
		} else if (marker == M_DNL) {
			// Section B.2.1: "If a DNL segment (see B.2.5) is present, it shall immediately follow the first scan."
			if (previousMarker != M_SOS || scansProcessed != 1)
				return fail("DNL is only allowed immediately after the first scan");
			return fail("DNL is not supported");
		} else if (marker == M_DHP || marker == M_EXP) {
			return fail("hierarchical JPEG is not supported");
		} else if (marker == M_EOI) {
			break;
		} else {
			return fail("marker found where not allowed");
		}
		previousMarker = marker;
	}
	if (!_hasFrame)
		return fail("end of image encountered before frame");
	const uint64 sz = (uint64)_frame.components.size() * _frame.outputSize.width * _frame.outputSize.height;
	if (sz > 0x7fffffffULL)
		return fail("size of decoded image exceeds maximum allowed size");
	return computeImage(planes, out);
}

bool Decoder::info(JpegInfo &info) const {
	if (!_hasFrame)
		return false;
	info.width = _frame.outputSize.width;
	info.height = _frame.outputSize.height;
	switch (_frame.components.size()) {
	case 1:
		info.pixelFormat = _frame.precision <= 8 ? kJpegL8 : kJpegL16;
		break;
	case 3:
		info.pixelFormat = kJpegRGB24;
		break;
	default:
		info.pixelFormat = kJpegCMYK32;
		break;
	}
	return true;
}

} // End of anonymous namespace

bool jpegDecode(const byte *data, uint len, Bytes &pixels, JpegInfo &info, Common::String *err) {
	Decoder d(data, len);
	if (!d.decode(pixels) || !d.info(info)) {
		if (err)
			*err = d.err.empty() ? Common::String("no info") : d.err;
		pixels.clear();
		return false;
	}
	return true;
}

} // End of namespace XFiles
