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

#ifndef XFILES_MEDIA_AUDIO_H
#define XFILES_MEDIA_AUDIO_H

#include "xfiles/media/qt.h"

namespace XFiles {

/**
 * Port of Shiloh `media/audio.rs`: sound tracks of QuickTime movies (*.xmv, *.amv, *.mus, *.dmv) -> 16-bit PCM.
 *
 * Codecs in data/InstalledGame (ffprobe over XV and XS): 'ima4' (IMA ADPCM, QuickTime packing) in 1262+ XV movies and
 * 148 XS files, 'twos' (big-endian signed PCM, 8 or 16 bit) in 15 XS files, 'sowt' (little-endian 16 bit) in 8 XV
 * movies; 'QDMC' (14 files) is not decoded here — the engine decodes it in `qdmc.h` (Shiloh: from a PCM cache filled
 * with ffmpeg). Format: Apple QuickTime File Format (public spec) + Apple IMA4 packing: per channel and packet 34 bytes =
 * big-endian u16 header (predictor = high 9 bits as i16, step index = low 7 bits) + 32 bytes of 64 nibbles, low nibble
 * first; packets of the channels follow each other (ch0, ch1, ch0, ...). Decoding follows ffmpeg's `adpcm_ima_qt` (also
 * its rule of keeping the running predictor when a packet header has the same step index and a predictor within 0x7f
 * of it), so the output can be compared with `ffmpeg -f s16le` sample by sample. The game plays these through
 * QuickTime (C9): no engine code is involved.
 */

/** Interleaved 16-bit PCM. */
struct Pcm {
	uint32 rate;
	uint16 channels;
	Common::Array<int16> samples;

	Pcm() : rate(0), channels(0) {}
	uint frames() const { return samples.size() / MAX<uint16>(channels, 1); }
	uint64 durationMs() const { return (uint64)frames() * 1000 / MAX<uint32>(rate, 1); }
};

/** The first sound track of a movie (the one `audioDecode` plays); nullptr if none. */
const Track *soundTrack(const Movie &movie);
/** `a.resize(n)` with amortized growth (Common::Array::resize grows to the exact size: appending frame by frame would
 * copy the whole buffer each time). */
void pcmGrow(Common::Array<int16> &a, uint n);
/** Media PCM of the first sound track (all its samples, media time 0 first) -> movie time: cut to the track's length
 * and apply its edit list. Used for decoded tracks and for the decoded QDMC tracks (`media::qdmc`). */
Pcm audioPlace(const Movie &movie, Pcm pcm);
/** Decode the first sound track of a movie (`data` = the whole file). False (err set) if there is none or its codec
 * is not supported ('QDMC': see qdmc.h). */
bool audioDecode(const Movie &movie, const byte *data, uint len, Pcm &out, Common::String *err = nullptr);

} // End of namespace XFiles

#endif
