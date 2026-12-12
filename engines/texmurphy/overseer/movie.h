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

#ifndef TEXMURPHY_OVERSEER_MOVIE_H
#define TEXMURPHY_OVERSEER_MOVIE_H

#include "audio/mixer.h"

#include "common/array.h"
#include "common/list.h"
#include "common/rect.h"

#include "texmurphy/host/windows.h"
#include "texmurphy/overseer/ac3.h"

namespace Audio {
class QueuingAudioStream;
}

namespace TexMurphy {

class MovieVideo;

/** A movie of a DVD: MPEG-2 with AC-3. */
class Movie : public Host::Object {
public:
	Movie(Common::SeekableReadStream *stream);
	~Movie() override;

	/** Whether the file was one. */
	bool isValid() const { return _video != nullptr; }
	int width() const;
	int height() const;
	void play(uint32 now);
	void pause(uint32 now);
	void stop(uint32 now);
	void seek(uint32 now, uint32 ms);
	bool isPlaying() const { return _playing; }
	bool hasEnded() const { return _ended; }
	uint32 position(uint32 now) const { return _playing ? now - _start : _at; }
	void setVolume(int v);
	/** Decode what is due; true if there is another picture. */
	bool service(uint32 now);
	/** The picture, as 3 bytes for each point. */
	const byte *pixels() const { return &_pixels[0]; }

private:
	struct Packet {
		Common::Array<byte> data;
		uint32 time;
	};

	Common::SeekableReadStream *_stream;
	MovieVideo *_video;
	AC3Decoder _sound;
	Common::List<Packet> _packets;
	Packet _pending;
	Audio::QueuingAudioStream *_queue;
	Audio::SoundHandle _handle;
	uint32 _queued;
	Common::Array<byte> _pixels;
	bool _playing, _ended, _fileEnded, _havePicture;
	uint32 _start, _at, _firstTime, _firstSound, _shown;
	uint64 _due; ///< In 27 MHz.
	int _volume;

	bool readPacket(bool &isVideo, Packet &p);
	void fill(bool first);
	void addSound(const Packet &p);
	void restart();
	bool nextPicture();
	void convert();
	void startSound();
	void stopSound();
};

/** TexDll.dll, which plays the movies in the version of GOG. */
void addTexDll(Host::Windows &w);
void serviceMovie(Host::Windows &w);
/** For tests: the movies end after this time; 0 = they do not. */
void limitMovies(uint32 ms);

} // End of namespace TexMurphy

#endif
