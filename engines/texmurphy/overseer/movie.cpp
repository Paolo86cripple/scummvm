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

#include "texmurphy/overseer/movie.h"

#include "audio/audiostream.h"
#include "audio/decoders/raw.h"

#include "common/debug.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"

#ifdef USE_MPEG2
extern "C" {
#include <mpeg2dec/mpeg2.h>
}
#endif

namespace TexMurphy {

static const uint32 kNoTime = 0xffffffff;
static const uint32 kAhead = 48000 / 2; ///< How many samples of sound are read ahead.

/** The decoder of the pictures. */
class MovieVideo {
public:
	MovieVideo() : width(0), height(0), period(0), picture(nullptr) {
#ifdef USE_MPEG2
		_decoder = mpeg2_init();
		_info = mpeg2_info(_decoder);
#endif
	}
	~MovieVideo() {
#ifdef USE_MPEG2
		mpeg2_close(_decoder);
#endif
	}
	void reset() {
#ifdef USE_MPEG2
		mpeg2_reset(_decoder, 1);
#endif
		picture = nullptr;
	}

	/** Go on to the next picture; false if it needs more data. */
	bool next() {
#ifdef USE_MPEG2
		for (;;) {
			const mpeg2_state_t s = mpeg2_parse(_decoder);
			switch (s) {
			case STATE_BUFFER:
				return false;
			case STATE_SEQUENCE:
				width = _info->sequence->picture_width;
				height = _info->sequence->picture_height;
				break;
			case STATE_SLICE:
			case STATE_END:
			case STATE_INVALID_END:
				if (_info->display_fbuf) {
					picture = _info->display_fbuf->buf;
					stride = _info->sequence->width;
					chromaStride = _info->sequence->chroma_width;
					period = _info->sequence->frame_period;
					if (_info->display_picture) {
						progressive = (_info->display_picture->flags & PIC_FLAG_PROGRESSIVE_FRAME) != 0;
						if (_info->display_picture->nb_fields > 2)
							period += _info->sequence->frame_period / 2;
					}
					return true;
				}
				break;
			default:
				break;
			}
		}
#else
		return false;
#endif
	}
	void add(byte *data, uint32 size) {
#ifdef USE_MPEG2
		mpeg2_buffer(_decoder, data, data + size);
#endif
	}

	int width, height, stride, chromaStride;
	uint32 period; ///< In 27 MHz.
	bool progressive;
	byte *const *picture;

private:
#ifdef USE_MPEG2
	mpeg2dec_t *_decoder;
	const mpeg2_info_t *_info;
#endif
};

Movie::Movie(Common::SeekableReadStream *stream) : _stream(stream), _video(nullptr), _queue(nullptr), _queued(0),
		_playing(false), _ended(false), _fileEnded(false), _havePicture(false), _start(0), _at(0), _due(0),
		_firstTime(kNoTime), _firstSound(kNoTime), _shown(0), _volume(255) {
#ifndef USE_MPEG2
	warning("The movies need a ScummVM with MPEG-2");
	return;
#endif
	if (_stream->size() < 2048 || _stream->readUint32BE() != 0x1ba)
		return;
	_stream->seek(0);
	_video = new MovieVideo();
	_queue = Audio::makeQueuingAudioStream(48000, true);
	restart();
	_havePicture = nextPicture();
	if (_havePicture)
		convert();
}

Movie::~Movie() {
	stopSound();
	delete _queue;
	delete _video;
	delete _stream;
}

int Movie::width() const {
	return _video->width;
}

int Movie::height() const {
	return _video->height;
}

void Movie::restart() {
	_packets.clear();
	_sound.reset();
	_video->reset();
	_fileEnded = false;
	_ended = false;
	_at = 0;
	_due = 0;
	_queued = 0;
	fill(true);
}

bool Movie::readPacket(bool &isVideo, Packet &p) {
	byte head[6];
	for (;;) {
		if (_stream->read(head, 4) != 4)
			return false;
		uint32 code = READ_BE_UINT32(head);
		while (code >> 8 != 1) {
			const byte b = _stream->readByte();
			if (_stream->eos())
				return false;
			code = code << 8 | b;
		}
		if (code == 0x1b9)
			continue;
		if (code == 0x1ba) {
			_stream->skip(9);
			_stream->skip(_stream->readByte() & 7);
			continue;
		}
		const uint32 size = _stream->readUint16BE();
		if (_stream->eos())
			return false;
		isVideo = code == 0x1e0;
		if (!isVideo && code != 0x1bd) {
			_stream->skip(size);
			continue;
		}
		const int32 end = _stream->pos() + size;
		_stream->skip(1);
		const byte flags = _stream->readByte();
		const uint32 header = _stream->readByte();
		p.time = kNoTime;
		uint32 left = size - 3 - header;
		const int32 start = _stream->pos() + header;
		if (flags & 0x80) {
			byte t[5];
			_stream->read(t, 5);
			p.time = (t[0] & 0xe) << 29 | t[1] << 22 | (t[2] & 0xfe) << 14 | t[3] << 7 | t[4] >> 1;
		}
		_stream->seek(start);
		if (!isVideo) {
			// The first sound.
			if (left < 4 || _stream->readByte() != 0x80) {
				_stream->seek(end);
				continue;
			}
			_stream->skip(3);
			left -= 4;
		}
		p.data.resize(left);
		const uint32 n = left ? _stream->read(&p.data[0], left) : 0;
		p.data.resize(n);
		_stream->seek(end);
		return true;
	}
}

void Movie::addSound(const Packet &p) {
	Common::Array<int16> samples;
	if (_firstSound == kNoTime)
		_firstSound = p.time;
	_sound.decode(p.data.begin(), p.data.size(), samples);
	if (samples.empty())
		return;
	byte *b = (byte *)malloc(samples.size() * 2);
	memcpy(b, &samples[0], samples.size() * 2);
	byte flags = Audio::FLAG_16BITS | Audio::FLAG_STEREO;
#ifdef SCUMM_LITTLE_ENDIAN
	flags |= Audio::FLAG_LITTLE_ENDIAN;
#endif
	_queue->queueBuffer(b, samples.size() * 2, DisposeAfterUse::YES, flags);
	_queued += samples.size() / 2;
}

void Movie::fill(bool first) {
	// The sound that has to be there at this time.
	const uint32 wanted = (uint32)((uint64)_at * 48) + kAhead;
	while (!_fileEnded && (_packets.empty() || (_queued < wanted && _firstSound != kNoTime) ||
			(first && (_firstSound == kNoTime || _firstTime == kNoTime)))) {
		Packet p;
		bool isVideo;
		if (!readPacket(isVideo, p)) {
			_fileEnded = true;
			break;
		}
		if (isVideo) {
			if (_firstTime == kNoTime)
				_firstTime = p.time;
			_packets.push_back(p);
		} else {
			const bool start = _firstSound == kNoTime;
			addSound(p);
			if (start && _firstTime != kNoTime && _firstSound != kNoTime && _firstTime > _firstSound)
				_due = (uint64)((_firstTime - _firstSound) / 90) * 27000;
		}
		if (first && _packets.size() > 400)
			break;
	}
}

bool Movie::nextPicture() {
	while (!_video->next()) {
		if (_packets.empty())
			fill(false);
		if (_packets.empty())
			return false;
		// What the decoder reads has to stay.
		_pending = _packets.front();
		_packets.pop_front();
		_video->add(_pending.data.begin(), _pending.data.size());
	}
	return true;
}

/** To the colours of a screen. */
static void toRGB(byte *to, const byte *y, const byte *u, const byte *v, int w) {
	for (int x = 0; x < w; x++) {
		const int l = (y[x] - 16) * 76309, cr = v[x >> 1] - 128, cb = u[x >> 1] - 128;
		*to++ = CLIP((l + 104597 * cr + 32768) >> 16, 0, 255);
		*to++ = CLIP((l - 53279 * cr - 25675 * cb + 32768) >> 16, 0, 255);
		*to++ = CLIP((l + 132201 * cb + 32768) >> 16, 0, 255);
	}
}

void Movie::convert() {
	const int w = _video->width, h = _video->height;
	_pixels.resize(w * h * 3);
	byte *const *p = _video->picture;
	// As in TexDll.dll, the upper field stays and the other rows are between its rows.
	for (int y = 0; y < h; y += 2) {
		// The rows of the colours belong to one field too.
		const int c = _video->progressive ? y / 2 : MIN(y / 4 * 2, h / 2 - 1);
		toRGB(&_pixels[y * w * 3], p[0] + y * _video->stride, p[1] + c * _video->chromaStride, p[2] + c * _video->chromaStride, w);
	}
	for (int y = 1; y < h; y += 2) {
		byte *d = &_pixels[y * w * 3];
		const byte *a = d - w * 3, *b = y + 1 < h ? d + w * 3 : a;
		for (int i = 0; i < w * 3; i++)
			d[i] = (a[i] + b[i]) >> 1;
	}
}

void Movie::startSound() {
	g_system->getMixer()->playStream(Audio::Mixer::kPlainSoundType, &_handle, _queue, -1, _volume, 0, DisposeAfterUse::NO);
}

void Movie::stopSound() {
	g_system->getMixer()->stopHandle(_handle);
}

void Movie::play(uint32 now) {
	if (_playing)
		return;
	_playing = true;
	_start = now - _at;
	if (g_system->getMixer()->isSoundHandleActive(_handle))
		g_system->getMixer()->pauseHandle(_handle, false);
	else
		startSound();
}

void Movie::pause(uint32 now) {
	if (!_playing)
		return;
	_at = now - _start;
	_playing = false;
	g_system->getMixer()->pauseHandle(_handle, true);
}

void Movie::stop(uint32 now) {
	pause(now);
	stopSound();
}

void Movie::seek(uint32 now, uint32 ms) {
	const bool was = _playing;
	_playing = false;
	stopSound();
	delete _queue;
	_queue = Audio::makeQueuingAudioStream(48000, true);
	_stream->seek(0);
	if (ms) {
		// Until the first group of pictures at that time.
		for (;;) {
			Packet p;
			bool isVideo;
			const int32 pos = _stream->pos();
			if (!readPacket(isVideo, p))
				break;
			if (!isVideo || p.time == kNoTime || _firstTime == kNoTime || p.time < _firstTime + ms * 90 || p.data.size() < 4 ||
					READ_BE_UINT32(&p.data[0]) != 0x1b3)
				continue;
			_stream->seek(pos);
			break;
		}
	}
	_firstSound = kNoTime;
	restart();
	_havePicture = nextPicture();
	if (_havePicture)
		convert();
	_at = ms;
	if (was)
		play(now);
}

void Movie::setVolume(int v) {
	_volume = v;
	g_system->getMixer()->setChannelVolume(_handle, v);
}

bool Movie::service(uint32 now) {
	if (!_playing || _ended)
		return false;
	_at = now - _start;
	fill(false);
	const uint64 time = (uint64)_at * 27000;
	bool changed = false;
	while (_havePicture && time >= _due) {
		// Pictures that are late are left out, but not all of them.
		_due += _video->period;
		if (_due > time || now - _shown > 100) {
			convert();
			_shown = now;
			changed = true;
		}
		_havePicture = nextPicture();
	}
	if (!_havePicture && time >= _due) {
		_ended = true;
		_playing = false;
	}
	return changed;
}

} // End of namespace TexMurphy
