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

#ifndef XFILES_MEDIA_QDMC_H
#define XFILES_MEDIA_QDMC_H

#include "xfiles/media/audio.h"

namespace XFiles {

struct QdmcState;

/**
 * QDesign Music 1 ('QDMC') decoder, a port of FFmpeg's. Shiloh does not decode QDMC itself (it plays the PCM its
 * `xf-prep` tool made with `ffmpeg -ignore_editlist 1 -i FILE -map 0:a:0 -f s16le -c:a pcm_s16le -`); the engine
 * decodes the track here into that same media PCM and places it by the edit list (audioPlace) as Shiloh does with
 * the cached PCM. FFmpeg's float FFT is replaced by a double-precision one: samples may differ by ±1 (see qdmc.cpp).
 */
class QdmcDecoder {
public:
	QdmcDecoder();
	~QdmcDecoder();

	/** `extradata` = the track's sample description (it holds the `frma`/`QDCA` configuration atoms). */
	bool init(const byte *extradata, uint len, Common::String *err = nullptr);
	/** Decode one demuxer packet; appends `frameSize() * channels()` samples per decoded frame. False = an invalid
	 * packet (nothing appended for the frame, as FFmpeg drops it). */
	bool decodePacket(const byte *pkt, uint len, Common::Array<int16> &out);

	int channels() const;
	int sampleRate() const;
	int frameSize() const;

private:
	QdmcState *_s;
};

/** The media PCM of a QDMC sound track (all packets, media time 0 first; the edit list not applied). */
bool qdmcDecodeTrack(const Track &t, const byte *data, uint len, Pcm &out, Common::String *err = nullptr);

} // End of namespace XFiles

#endif
