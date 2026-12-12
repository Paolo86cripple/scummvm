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
 * Ported from FFmpeg's QDMC decoder (libavcodec/qdmc.c, https://ffmpeg.org):
 *
 *   QDMC compatible decoder
 *   Copyright (c) 2017 Paul B Mahol
 *
 *   FFmpeg is free software; you can redistribute it and/or modify it under the terms of the GNU Lesser General
 *   Public License as published by the Free Software Foundation; either version 2.1 of the License, or (at your
 *   option) any later version.
 *
 * Changed: translated to C++ for ScummVM (used under the LGPL's terms as part of this GPLv3+ program); FFmpeg's
 * bitstream reader, VLC tables and AVTX FFT replaced by local code; the packet loop of libavformat's mov demuxer
 * and libavcodec's decode loop (as `ffmpeg -ignore_editlist 1 ... -f s16le` runs them) added.
 */

#include "common/endian.h"
#include "xfiles/media/qdmc.h"

#include <math.h>

namespace XFiles {

namespace {

const double QDMC_PI = 3.14159265358979323846;

struct QDMCTone {
	byte mode;
	byte phase;
	byte offset;
	int16 freq;
	int16 amplitude;
};

const unsigned code_prefix[] = {
	0x0, 0x1, 0x2, 0x3, 0x4, 0x6, 0x8, 0xA,
	0xC, 0x10, 0x14, 0x18, 0x1C, 0x24, 0x2C, 0x34,
	0x3C, 0x4C, 0x5C, 0x6C, 0x7C, 0x9C, 0xBC, 0xDC,
	0xFC, 0x13C, 0x17C, 0x1BC, 0x1FC, 0x27C, 0x2FC, 0x37C,
	0x3FC, 0x4FC, 0x5FC, 0x6FC, 0x7FC, 0x9FC, 0xBFC, 0xDFC,
	0xFFC, 0x13FC, 0x17FC, 0x1BFC, 0x1FFC, 0x27FC, 0x2FFC, 0x37FC,
	0x3FFC, 0x4FFC, 0x5FFC, 0x6FFC, 0x7FFC, 0x9FFC, 0xBFFC, 0xDFFC,
	0xFFFC, 0x13FFC, 0x17FFC, 0x1BFFC, 0x1FFFC, 0x27FFC, 0x2FFFC, 0x37FFC,
	0x3FFFC
};

const float amplitude_tab[64] = {
	1.18750000f, 1.68359380f, 2.37500000f, 3.36718750f, 4.75000000f,
	6.73437500f, 9.50000000f, 13.4687500f, 19.0000000f, 26.9375000f,
	38.0000000f, 53.8750000f, 76.0000000f, 107.750000f, 152.000000f,
	215.500000f, 304.000000f, 431.000000f, 608.000000f, 862.000000f,
	1216.00000f, 1724.00000f, 2432.00000f, 3448.00000f, 4864.00000f,
	6896.00000f, 9728.00000f, 13792.0000f, 19456.0000f, 27584.0000f,
	38912.0000f, 55168.0000f, 77824.0000f, 110336.000f, 155648.000f,
	220672.000f, 311296.000f, 441344.000f, 622592.000f, 882688.000f,
	1245184.00f, 1765376.00f, 2490368.00f, 3530752.00f, 4980736.00f,
	7061504.00f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

const uint16 qdmc_nodes[112] = {
	0, 1, 2, 4, 6, 8, 12, 16, 24, 32, 48, 56, 64,
	80, 96, 120, 144, 176, 208, 240, 256,
	0, 2, 4, 8, 16, 24, 32, 48, 56, 64, 80, 104,
	128, 160, 208, 256, 0, 0, 0, 0, 0,
	0, 2, 4, 8, 16, 32, 48, 64, 80, 112, 160, 208,
	256, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 4, 8, 16, 32, 48, 64, 96, 144, 208, 256,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 4, 16, 32, 64, 256, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

const byte noise_bands_size[] = {
	19, 14, 11, 9, 4, 2, 0
};

const byte noise_bands_selector[] = {
	4, 3, 2, 1, 0, 0, 0,
};

const byte qdmc_hufftab[][2] = {
	/* Noise value - 27 entries */
	{  1,  2 }, { 10,  7 }, { 26,  9 }, { 22,  9 }, { 24,  9 }, { 14,  9 },
	{  8,  6 }, {  6,  5 }, {  7,  5 }, {  9,  7 }, { 30,  9 }, { 32, 10 },
	{ 13, 10 }, { 20,  9 }, { 28,  9 }, { 12,  7 }, { 15, 11 }, { 36, 12 },
	{  0, 12 }, { 34, 10 }, { 18,  9 }, { 11,  9 }, { 16,  9 }, {  5,  3 },
	{  2,  3 }, {  4,  3 }, {  3,  2 },
	/* Noise segment length - 12 entries */
	{  1,  1 }, {  2,  2 }, {  3,  4 }, {  8,  9 }, {  9, 10 }, {  0, 10 },
	{ 13,  8 }, {  7,  7 }, {  6,  6 }, { 17,  5 }, {  4,  4 }, {  5,  4 },
	/* Amplitude - 28 entries */
	{ 18,  3 }, { 16,  3 }, { 22,  7 }, {  8, 10 }, {  4, 10 }, {  3,  9 },
	{  2,  8 }, { 23,  8 }, { 10,  8 }, { 11,  7 }, { 21,  5 }, { 20,  4 },
	{  1,  7 }, {  7, 10 }, {  5, 10 }, {  9,  9 }, {  6, 10 }, { 25, 11 },
	{ 26, 12 }, { 27, 13 }, {  0, 13 }, { 24,  9 }, { 12,  6 }, { 13,  5 },
	{ 14,  4 }, { 19,  3 }, { 15,  3 }, { 17,  2 },
	/* Frequency differences - 47 entries */
	{  2,  4 }, { 14,  6 }, { 26,  7 }, { 31,  8 }, { 32,  9 }, { 35,  9 },
	{  7,  5 }, { 10,  5 }, { 22,  7 }, { 27,  7 }, { 19,  7 }, { 20,  7 },
	{  4,  5 }, { 13,  5 }, { 17,  6 }, { 15,  6 }, {  8,  5 }, {  5,  4 },
	{ 28,  7 }, { 33,  9 }, { 36, 11 }, { 38, 12 }, { 42, 14 }, { 45, 16 },
	{ 44, 18 }, {  0, 18 }, { 46, 17 }, { 43, 15 }, { 40, 13 }, { 37, 11 },
	{ 39, 12 }, { 41, 12 }, { 34,  8 }, { 16,  6 }, { 11,  5 }, {  9,  4 },
	{  1,  2 }, {  3,  4 }, { 30,  7 }, { 29,  7 }, { 23,  6 }, { 24,  6 },
	{ 18,  6 }, {  6,  4 }, { 12,  5 }, { 21,  6 }, { 25,  6 },
	/* Amplitude differences - 9 entries */
	{  1,  2 }, {  3,  3 }, {  4,  4 }, {  5,  5 }, {  6,  6 }, {  7,  7 },
	{  8,  8 }, {  0,  8 }, {  2,  1 },
	/* Phase differences - 9 entries */
	{  2,  2 }, {  1,  2 }, {  3,  4 }, {  7,  4 }, {  6,  5 }, {  5,  6 },
	{  0,  6 }, {  4,  4 }, {  8,  2 },
};

const byte huff_sizes[] = {
	27, 12, 28, 47, 9, 9
};

/**
 * One VLC of the table (ff_vlc_init_from_lengths, VLC_INIT_LE, symbol offset -1): codes assigned in table order from
 * the lengths (each code = the previous + 2^(32 - len), MSB first), read from the little-endian bitstream first bit
 * = code MSB; the symbol is the table's minus 1 (symbol 0 -> -1: the escape of qdmc_get_vlc). Every table is a
 * complete prefix code, so a code always matches.
 */
struct Vlc {
	uint n;
	uint32 code[47]; // MSB-aligned
	byte len[47];
	int sym[47];
};

Vlc vtable[6];
float sin_table[512];
bool staticInit = false;

void qdmc_init_static_data() {
	if (staticInit)
		return;
	const byte (*hufftab)[2] = qdmc_hufftab;
	for (uint i = 0; i < 6; i++) {
		Vlc &v = vtable[i];
		v.n = huff_sizes[i];
		uint32 code = 0;
		for (uint k = 0; k < v.n; k++) {
			v.sym[k] = (int)hufftab[k][0] - 1;
			v.len[k] = hufftab[k][1];
			v.code[k] = code;
			code += 1U << (32 - v.len[k]);
		}
		hufftab += huff_sizes[i];
	}
	for (int i = 0; i < 512; i++)
		sin_table[i] = (float)sin(2.0f * i * QDMC_PI * 0.001953125f);
	staticInit = true;
}

/** FFmpeg's checked little-endian GetBitContext (BITSTREAM_READER_LE) over a buffer followed by zero padding. */
struct GetBits {
	Bytes buf; // the data + 8 bytes of zeros
	int sizeInBits;
	int index;

	void init(const byte *d, uint n) {
		buf.resize(n + 16);
		memcpy(buf.data(), d, n);
		memset(buf.data() + n, 0, 16);
		sizeInBits = (int)n * 8;
		index = 0;
	}
	int left() const { return sizeInBits - index; }
	uint32 bitAt(int i) const { return (buf[i >> 3] >> (i & 7)) & 1; }
	void skip(int n) { index = MIN(sizeInBits + 8, index + n); }
	/** get_bits / get_bits_long (n <= 32) */
	uint32 get(int n) {
		uint64 v = 0;
		for (int k = 0; k < n; k++)
			v |= (uint64)bitAt(index + k) << k;
		skip(n);
		return (uint32)v;
	}
	int vlc(const Vlc &t) {
		uint32 code = 0;
		for (int l = 1; l <= 32; l++) {
			code = (code << 1) | bitAt(index + l - 1);
			for (uint k = 0; k < t.n; k++)
				if (t.len[k] == l && (t.code[k] >> (32 - l)) == code) {
					skip(l);
					return t.sym[k];
				}
		}
		return -1; // (not reached: complete codes)
	}
};

} // End of anonymous namespace

struct QdmcState {
	byte frame_bits;
	int band_index;
	int frame_size;
	int subframe_size;
	int fft_offset;
	int buffer_offset;
	int nb_channels;
	int checksum_size;
	int sample_rate;
	int bit_rate;
	int fft_n;

	byte noise[2][19][17];
	QDMCTone tones[5][8192];
	int nb_tones[5];
	int cur_tone[5];
	float alt_sin[5][31];
	float fft_buffer[4 * 8192 * 2]; // [4][8192 * 2], flat: FFmpeg's pointers run across rows
	float noise2_buffer[4096 * 2];
	float noise_buffer[4096 * 2];
	float buffer[2 * 32768];
	int buffer_ptr; // index into buffer
	int rndval;

	float cmplx_in_re[2][512], cmplx_in_im[2][512];
	float cmplx_out_re[2][512], cmplx_out_im[2][512];
	// the inverse FFT (size fft_n): bit reversal and twiddles exp(+2*pi*i*k/n)
	uint16 rev[512];
	double tw_re[256], tw_im[256];

	float &fft(int row, int idx) { return fft_buffer[row * 16384 + idx]; }
};

static const uint FFT_ROW = 16384;

static void make_noises(QdmcState *s) {
	int i, j, n0, n1, n2, diff;
	float *nptr;

	for (j = 0; j < noise_bands_size[s->band_index]; j++) {
		n0 = qdmc_nodes[j + 21 * s->band_index];
		n1 = qdmc_nodes[j + 21 * s->band_index + 1];
		n2 = qdmc_nodes[j + 21 * s->band_index + 2];
		nptr = s->noise_buffer + 256 * j;

		for (i = 0; i + n0 < n1; i++, nptr++)
			nptr[0] = i / (float)(n1 - n0);

		diff = n2 - n1;
		nptr = s->noise_buffer + (j << 8) + n1 - n0;

		for (i = n1; i < n2; i++, nptr++, diff--)
			nptr[0] = diff / (float)(n2 - n1);
	}
}

/** av_tx float FFT, inverse, unscaled: out[k] = sum in[j] * exp(+2*pi*i*j*k/n). Computed in double. */
static void inverseFft(QdmcState *s, int ch) {
	const int n = s->fft_n;
	double re[512], im[512];
	for (int i = 0; i < n; i++) {
		re[s->rev[i]] = s->cmplx_in_re[ch][i];
		im[s->rev[i]] = s->cmplx_in_im[ch][i];
	}
	for (int len = 2; len <= n; len <<= 1) {
		const int half = len >> 1, step = n / len;
		for (int b = 0; b < n; b += len)
			for (int k = 0; k < half; k++) {
				const double wr = s->tw_re[k * step], wi = s->tw_im[k * step];
				const int a = b + k, c = b + k + half;
				const double xr = re[c] * wr - im[c] * wi;
				const double xi = re[c] * wi + im[c] * wr;
				re[c] = re[a] - xr;
				im[c] = im[a] - xi;
				re[a] += xr;
				im[a] += xi;
			}
	}
	for (int i = 0; i < n; i++) {
		s->cmplx_out_re[ch][i] = (float)re[i];
		s->cmplx_out_im[ch][i] = (float)im[i];
	}
}

static int qdmc_get_vlc(GetBits *gb, const Vlc *table, int flag) {
	int v;

	if (gb->left() < 1)
		return -1;
	v = gb->vlc(*table);
	if (v < 0)
		v = (int)gb->get((int)gb->get(3) + 1);

	if (flag) {
		if (v >= (int)ARRAYSIZE(code_prefix))
			return -1;

		v = (int)code_prefix[v] + (int)((v >> 2) ? gb->get(v >> 2) : 0);
	}

	return v;
}

static int skip_label(QdmcState *s, GetBits *gb) {
	uint32 label = gb->get(32);
	uint16 sum = 226, checksum = (uint16)gb->get(16);
	const byte *ptr = gb->buf.data() + 6;
	int i;

	// FFmpeg's MKTAG('Q', 'M', 'C', 1) is little-endian: the bytes 'Q' 'M' 'C' 1
	if (label != ((uint32)'Q' | ((uint32)'M' << 8) | ((uint32)'C' << 16) | (1u << 24)))
		return -1;

	for (i = 0; i < s->checksum_size - 6; i++)
		sum += ptr[i];

	return sum != checksum;
}

static int read_noise_data(QdmcState *s, GetBits *gb) {
	int ch, j, k, v, idx, band, lastval, newval, len;

	for (ch = 0; ch < s->nb_channels; ch++) {
		for (band = 0; band < noise_bands_size[s->band_index]; band++) {
			v = qdmc_get_vlc(gb, &vtable[0], 0);
			if (v < 0)
				return -1;

			if (v & 1)
				v = v + 1;
			else
				v = -v;

			lastval = v / 2;
			s->noise[ch][band][0] = (byte)(lastval - 1);
			for (j = 0; j < 15;) {
				len = qdmc_get_vlc(gb, &vtable[1], 1);
				if (len < 0)
					return -1;
				len += 1;

				v = qdmc_get_vlc(gb, &vtable[0], 0);
				if (v < 0)
					return -1;

				if (v & 1)
					newval = lastval + (v + 1) / 2;
				else
					newval = lastval - v / 2;

				idx = j + 1;
				if (len + idx > 16)
					return -1;

				for (k = 1; idx <= j + len; k++, idx++)
					s->noise[ch][band][idx] = (byte)(lastval + k * (newval - lastval) / len - 1);

				lastval = newval;
				j += len;
			}
		}
	}

	return 0;
}

static void add_tone(QdmcState *s, int group, int offset, int freq, int stereo_mode, int amplitude, int phase) {
	const int index = s->nb_tones[group];

	if (index >= (int)ARRAYSIZE(s->tones[group]))
		return; // "Too many tones already in buffer, ignoring tone!"

	s->tones[group][index].offset = (byte)offset;
	s->tones[group][index].freq = (int16)freq;
	s->tones[group][index].mode = (byte)stereo_mode;
	s->tones[group][index].amplitude = (int16)amplitude;
	s->tones[group][index].phase = (byte)phase;
	s->nb_tones[group]++;
}

static int read_wave_data(QdmcState *s, GetBits *gb) {
	int amp, phase, stereo_mode = 0, i, group, freq, group_size, group_bits;
	int amp2 = 0, phase2 = 0, pos2, off;

	for (group = 0; group < 5; group++) {
		group_size = 1 << (s->frame_bits - group - 1);
		group_bits = 4 - group;
		pos2 = 0;
		off = 0;

		for (i = 1;; i = freq + 1) {
			int v;

			v = qdmc_get_vlc(gb, &vtable[3], 1);
			if (v < 0)
				return -1;

			freq = i + v;
			while (freq >= group_size - 1) {
				freq += 2 - group_size;
				pos2 += group_size;
				off += 1 << group_bits;
			}

			if (pos2 >= s->frame_size)
				break;

			if (s->nb_channels > 1)
				stereo_mode = (int)gb->get(2);

			amp = qdmc_get_vlc(gb, &vtable[2], 0);
			if (amp < 0)
				return -1;
			phase = (int)gb->get(3);

			if (stereo_mode > 1) {
				amp2 = qdmc_get_vlc(gb, &vtable[4], 0);
				if (amp2 < 0)
					return -1;
				amp2 = amp - amp2;

				phase2 = qdmc_get_vlc(gb, &vtable[5], 0);
				if (phase2 < 0)
					return -1;
				phase2 = phase - phase2;

				if (phase2 < 0)
					phase2 += 8;
			}

			if ((freq >> group_bits) + 1 < s->subframe_size) {
				add_tone(s, group, off, freq, stereo_mode & 1, amp, phase);
				if (stereo_mode > 1)
					add_tone(s, group, off, freq, ~stereo_mode & 1, amp2, phase2);
			}
		}
	}

	return 0;
}

static void lin_calc(QdmcState *s, float amplitude, int node1, int node2, int index) {
	int subframe_size, i, j, k, length;
	float scale, *noise_ptr;

	scale = (float)(0.5 * amplitude);
	subframe_size = s->subframe_size;
	if (subframe_size >= node2)
		subframe_size = node2;
	length = (subframe_size - node1) & 0xFFFC;
	j = node1;
	noise_ptr = &s->noise_buffer[256 * index];

	for (i = 0; i < length; i += 4, j += 4, noise_ptr += 4) {
		s->noise2_buffer[j] += scale * noise_ptr[0];
		s->noise2_buffer[j + 1] += scale * noise_ptr[1];
		s->noise2_buffer[j + 2] += scale * noise_ptr[2];
		s->noise2_buffer[j + 3] += scale * noise_ptr[3];
	}

	k = length + node1;
	noise_ptr = s->noise_buffer + length + (index << 8);
	for (i = length; i < subframe_size - node1; i++, k++, noise_ptr++)
		s->noise2_buffer[k] += scale * noise_ptr[0];
}

static void add_noise(QdmcState *s, int ch, int current_subframe) {
	int i, j, aindex;
	float amplitude;
	float *im = &s->fft_buffer[(0 + ch) * FFT_ROW + s->fft_offset + s->subframe_size * current_subframe];
	float *re = &s->fft_buffer[(2 + ch) * FFT_ROW + s->fft_offset + s->subframe_size * current_subframe];

	memset(s->noise2_buffer, 0, 4 * s->subframe_size);

	for (i = 0; i < noise_bands_size[s->band_index]; i++) {
		if (qdmc_nodes[i + 21 * s->band_index] > s->subframe_size - 1)
			break;

		aindex = s->noise[ch][i][current_subframe / 2];
		amplitude = aindex > 0 ? amplitude_tab[aindex & 0x3F] : 0.0f;

		lin_calc(s, amplitude, qdmc_nodes[21 * s->band_index + i], qdmc_nodes[21 * s->band_index + i + 2], i);
	}

	for (j = 2; j < s->subframe_size - 1; j++) {
		float rnd_re, rnd_im;

		s->rndval = (int)(214013U * (unsigned)s->rndval + 2531011);
		rnd_im = ((s->rndval & 0x7FFF) - 16384.0f) * 0.000030517578f * s->noise2_buffer[j];
		s->rndval = (int)(214013U * (unsigned)s->rndval + 2531011);
		rnd_re = ((s->rndval & 0x7FFF) - 16384.0f) * 0.000030517578f * s->noise2_buffer[j];
		im[j] += rnd_im;
		re[j] += rnd_re;
		im[j + 1] -= rnd_im;
		re[j + 1] -= rnd_re;
	}
}

static void add_wave(QdmcState *s, int offset, int freqs, int group, int stereo_mode, int amp, int phase) {
	int j, group_bits, pos, pindex;
	float im, re, amplitude, level, *imptr, *reptr;

	if (s->nb_channels == 1)
		stereo_mode = 0;

	group_bits = 4 - group;
	pos = freqs >> (4 - group);
	amplitude = amplitude_tab[amp & 0x3F];
	imptr = &s->fft_buffer[stereo_mode * FFT_ROW + s->fft_offset + s->subframe_size * offset + pos];
	reptr = &s->fft_buffer[(2 + stereo_mode) * FFT_ROW + s->fft_offset + s->subframe_size * offset + pos];
	pindex = (phase << 6) - ((2 * (freqs >> (4 - group)) + 1) << 7);
	for (j = 0; j < (1 << (group_bits + 1)) - 1; j++) {
		pindex += (2 * freqs + 1) << (7 - group_bits);
		level = amplitude * s->alt_sin[group][j];
		im = level * sin_table[pindex & 0x1FF];
		re = level * sin_table[(pindex + 128) & 0x1FF];
		imptr[0] += im;
		imptr[1] -= im;
		reptr[0] += re;
		reptr[1] -= re;
		imptr += s->subframe_size;
		reptr += s->subframe_size;
		if (imptr >= &s->fft_buffer[stereo_mode * FFT_ROW + 2 * s->frame_size]) {
			imptr = &s->fft_buffer[(0 + stereo_mode) * FFT_ROW + pos];
			reptr = &s->fft_buffer[(2 + stereo_mode) * FFT_ROW + pos];
		}
	}
}

static void add_wave0(QdmcState *s, int offset, int freqs, int stereo_mode, int amp, int phase) {
	float level, im, re;
	int pos;

	if (s->nb_channels == 1)
		stereo_mode = 0;

	level = amplitude_tab[amp & 0x3F];
	im = level * sin_table[(phase << 6) & 0x1FF];
	re = level * sin_table[((phase << 6) + 128) & 0x1FF];
	pos = s->fft_offset + freqs + s->subframe_size * offset;
	s->fft_buffer[stereo_mode * FFT_ROW + pos] += im;
	s->fft_buffer[(2 + stereo_mode) * FFT_ROW + pos] += re;
	s->fft_buffer[stereo_mode * FFT_ROW + pos + 1] -= im;
	s->fft_buffer[(2 + stereo_mode) * FFT_ROW + pos + 1] -= re;
}

static void add_waves(QdmcState *s, int current_subframe) {
	int w, g;

	for (g = 0; g < 4; g++) {
		for (w = s->cur_tone[g]; w < s->nb_tones[g]; w++) {
			QDMCTone *t = &s->tones[g][w];

			if (current_subframe < t->offset)
				break;
			add_wave(s, t->offset, t->freq, g, t->mode, t->amplitude, t->phase);
		}
		s->cur_tone[g] = w;
	}
	for (w = s->cur_tone[4]; w < s->nb_tones[4]; w++) {
		QDMCTone *t = &s->tones[4][w];

		if (current_subframe < t->offset)
			break;
		add_wave0(s, t->offset, t->freq, t->mode, t->amplitude, t->phase);
	}
	s->cur_tone[4] = w;
}

static int decode_frame(QdmcState *s, GetBits *gb, int16 *out) {
	int ret, ch, i, n;

	if (skip_label(s, gb))
		return -1;

	s->fft_offset = s->frame_size - s->fft_offset;
	s->buffer_ptr = s->nb_channels * s->buffer_offset;

	ret = read_noise_data(s, gb);
	if (ret < 0)
		return ret;

	ret = read_wave_data(s, gb);
	if (ret < 0)
		return ret;

	for (n = 0; n < 32; n++) {
		float *r;

		for (ch = 0; ch < s->nb_channels; ch++)
			add_noise(s, ch, n);

		add_waves(s, n);

		for (ch = 0; ch < s->nb_channels; ch++) {
			for (i = 0; i < s->subframe_size; i++) {
				s->cmplx_in_re[ch][i] = s->fft(ch + 2, s->fft_offset + n * s->subframe_size + i);
				s->cmplx_in_im[ch][i] = s->fft(ch + 0, s->fft_offset + n * s->subframe_size + i);
				s->cmplx_in_re[ch][s->subframe_size + i] = 0;
				s->cmplx_in_im[ch][s->subframe_size + i] = 0;
			}
		}

		for (ch = 0; ch < s->nb_channels; ch++)
			inverseFft(s, ch);

		r = &s->buffer[s->buffer_ptr + s->nb_channels * n * s->subframe_size];
		for (i = 0; i < 2 * s->subframe_size; i++) {
			for (ch = 0; ch < s->nb_channels; ch++) {
				*r++ += s->cmplx_out_re[ch][i];
			}
		}

		r = &s->buffer[s->buffer_ptr + n * s->subframe_size * s->nb_channels];
		for (i = 0; i < s->nb_channels * s->subframe_size; i++) {
			out[i] = (int16)CLIP<float>(r[i], -32768.0f, 32767.0f);
		}
		out += s->subframe_size * s->nb_channels;

		for (ch = 0; ch < s->nb_channels; ch++) {
			memset(&s->fft_buffer[(ch + 0) * FFT_ROW + s->fft_offset + n * s->subframe_size], 0, 4 * s->subframe_size);
			memset(&s->fft_buffer[(ch + 2) * FFT_ROW + s->fft_offset + n * s->subframe_size], 0, 4 * s->subframe_size);
		}
		memset(s->buffer + s->nb_channels * (n * s->subframe_size + s->frame_size + s->buffer_offset), 0,
		       4 * s->subframe_size * s->nb_channels);
	}

	s->buffer_offset += s->frame_size;
	if (s->buffer_offset >= 32768 - s->frame_size) {
		memcpy(s->buffer, &s->buffer[s->nb_channels * s->buffer_offset], 4 * s->frame_size * s->nb_channels);
		s->buffer_offset = 0;
	}

	return 0;
}

static void qdmc_flush(QdmcState *s) {
	memset(s->buffer, 0, sizeof(s->buffer));
	memset(s->fft_buffer, 0, sizeof(s->fft_buffer));
	s->fft_offset = 0;
	s->buffer_offset = 0;
}

QdmcDecoder::QdmcDecoder() : _s(nullptr) {}

QdmcDecoder::~QdmcDecoder() {
	delete _s;
}

int QdmcDecoder::channels() const {
	return _s ? _s->nb_channels : 0;
}

int QdmcDecoder::sampleRate() const {
	return _s ? _s->sample_rate : 0;
}

int QdmcDecoder::frameSize() const {
	return _s ? _s->frame_size : 0;
}

bool QdmcDecoder::init(const byte *extradata, uint len, Common::String *err) {
	qdmc_init_static_data();
	delete _s;
	_s = nullptr;
#define QDMC_ERR(m) do { if (err) *err = m; return false; } while (0)
	if (!extradata || len < 48)
		QDMC_ERR("extradata missing or truncated");
	// bytestream2: scan for the 'frma' 'QDMC' atom body
	int64 p = 0;
	const int64 size = len;
	while (size - p > 8) {
		if (READ_BE_UINT32(extradata + p) == MKTAG('f', 'r', 'm', 'a') && READ_BE_UINT32(extradata + p + 4) == MKTAG('Q', 'D', 'M', 'C'))
			break;
		p += 1;
	}
	p += 8;
	if (size - p < 36)
		QDMC_ERR(Common::String::format("not enough extradata (%d)", (int)(size - p)));
	const byte *b = extradata + p;
	const uint32 asize = READ_BE_UINT32(b);
	if ((int64)asize > size - p - 4)
		QDMC_ERR("extradata size too small");
	if (READ_BE_UINT32(b + 4) != MKTAG('Q', 'D', 'C', 'A'))
		QDMC_ERR("invalid extradata, expecting QDCA");
	QdmcState *s = new QdmcState();
	memset(s, 0, sizeof(QdmcState));
	s->nb_channels = (int)READ_BE_UINT32(b + 12);
	if (s->nb_channels <= 0 || s->nb_channels > 2) {
		delete s;
		QDMC_ERR("invalid number of channels");
	}
	s->sample_rate = (int)READ_BE_UINT32(b + 16);
	s->bit_rate = (int)READ_BE_UINT32(b + 20);
	const int fft_size = (int)READ_BE_UINT32(b + 28);
	int lg = 0;
	for (uint32 v = (uint32)fft_size; v > 1; v >>= 1)
		lg++;
	const int fft_order = lg + 1; // av_log2(fft_size) + 1
	s->checksum_size = (int)READ_BE_UINT32(b + 32);
	if ((uint32)s->checksum_size >= 1U << 28) {
		delete s;
		QDMC_ERR("data block size too large");
	}
	int x;
	if (s->sample_rate >= 32000) {
		x = 28000;
		s->frame_bits = 13;
	} else if (s->sample_rate >= 16000) {
		x = 20000;
		s->frame_bits = 12;
	} else {
		x = 16000;
		s->frame_bits = 11;
	}
	s->frame_size = 1 << s->frame_bits;
	s->subframe_size = s->frame_size >> 5;

	if (s->nb_channels == 2)
		x = 3 * x / 2;
	s->band_index = noise_bands_selector[MIN<int64>(6, (int64)llrint(floor(s->bit_rate * 3.0 / (double)x + 0.5)))];

	if ((fft_order < 7) || (fft_order > 9)) {
		delete s;
		QDMC_ERR(Common::String::format("Unknown FFT order %d", fft_order));
	}
	if (fft_size != (1 << (fft_order - 1))) {
		delete s;
		QDMC_ERR("FFT size not power of 2");
	}
	s->fft_n = 1 << fft_order;
	for (int i = 0; i < s->fft_n; i++) {
		int r = 0;
		for (int k = 0; k < fft_order; k++)
			if (i & (1 << k))
				r |= 1 << (fft_order - 1 - k);
		s->rev[i] = (uint16)r;
	}
	for (int k = 0; k < s->fft_n / 2; k++) {
		s->tw_re[k] = cos(2.0 * QDMC_PI * k / s->fft_n);
		s->tw_im[k] = sin(2.0 * QDMC_PI * k / s->fft_n);
	}

	for (int g = 5; g > 0; g--) {
		for (int j = 0; j < (1 << g) - 1; j++)
			s->alt_sin[5 - g][j] = sin_table[(((j + 1) << (8 - g)) & 0x1FF)];
	}

	make_noises(s);
	_s = s;
	return true;
#undef QDMC_ERR
}

bool QdmcDecoder::decodePacket(const byte *pkt, uint len, Common::Array<int16> &out) {
	QdmcState *s = _s;
	if (!s)
		return false;
	// libavcodec's audio decode loop: a packet is fed until the decoder has consumed it (checksum_size bytes per
	// frame); a rest shorter than a frame is an error that drops it
	uint at = 0;
	while (at < len) {
		const uint rem = len - at;
		if ((int64)rem < s->checksum_size)
			return false;
		GetBits gb;
		// init_get_bits8(checksum_size): the bytes after the frame are the packet's rest, then zero padding
		gb.init(pkt + at, rem);
		gb.sizeInBits = s->checksum_size * 8;

		memset(s->nb_tones, 0, sizeof(s->nb_tones));
		memset(s->cur_tone, 0, sizeof(s->cur_tone));

		const uint base = out.size();
		const uint need = base + s->frame_size * s->nb_channels;
		pcmGrow(out, need);
		if (decode_frame(s, &gb, out.data() + base) < 0) {
			out.resize(base);
			qdmc_flush(s);
			return false;
		}
		if (s->checksum_size == 0)
			break;
		at += s->checksum_size;
	}
	return true;
}

bool qdmcDecodeTrack(const Track &t, const byte *data, uint len, Pcm &out, Common::String *err) {
	QdmcDecoder dec;
	if (!dec.init(t.stsdEntry.data(), t.stsdEntry.size(), err))
		return false;
	// libavformat mov.c (mov_build_index): a sound description v1 with samples per frame >= 160 is split into one
	// packet per frame of `bytes per frame` bytes (stsd entry +44), samples per frame (+36)
	const byte *e = t.stsdEntry.data();
	const uint elen = t.stsdEntry.size();
	const uint32 spf = qtBe32(e, elen, 36);
	const uint32 bpf = qtBe32(e, elen, 44);
	if (qtBe16(e, elen, 16) < 1 || spf < 160 || bpf == 0) {
		if (err)
			*err = "QDMC: no version-1 sound description";
		return false;
	}
	out = Pcm();
	out.rate = (uint32)dec.sampleRate();
	out.channels = (uint16)dec.channels();
	uint64 packets = 0;
	for (uint ci = 0; ci < t.chunks.size(); ci++)
		packets += (t.chunks[ci].n + spf - 1) / spf;
	out.samples.reserve((uint)MIN<uint64>(packets * dec.frameSize() * dec.channels(), 1u << 28));
	for (uint ci = 0; ci < t.chunks.size(); ci++) {
		uint64 off = t.chunks[ci].off;
		int64 samples = t.chunks[ci].n;
		while (samples > 0) {
			// av_read_frame: a packet past the end of the file is cut short (or not read)
			if (off < len) {
				const uint n = (uint)MIN<uint64>(bpf, len - off);
				dec.decodePacket(data + off, n, out.samples);
			}
			off += bpf;
			samples -= spf;
		}
	}
	return true;
}

} // End of namespace XFiles
