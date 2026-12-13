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

#ifndef RIANA_MOVIE_H
#define RIANA_MOVIE_H

#include "audio/mixer.h"
#include "common/str.h"
#include "graphics/surface.h"

namespace Video {
class QuickTimeDecoder;
}

namespace Riana {

class RianaEngine;

/** A QuickTime movie, with or without pictures. */
class Movie {
public:
	explicit Movie(RianaEngine *vm);
	~Movie();

	bool open(const Common::String &name);
	bool hasVideo() const { return _video != nullptr; }
	int width() const { return _width; }
	int height() const { return _height; }

	void start();
	void stop();
	void rewind();
	bool done();
	/** Decode a new frame when it is time for one. */
	void update();
	/** The present frame in the format of the screen, or null before the first. */
	const Graphics::Surface *frame() const;
	void pause(bool on);

private:
	uint32 position() const;
	void takeFrame(const Graphics::Surface *frame);

	RianaEngine *_vm;
	Common::String _name;
	Video::QuickTimeDecoder *_video;
	Audio::SoundHandle _sound;
	Graphics::Surface _frame;
	bool _playing;
	int _width, _height;
	uint32 _duration, _pos, _startTime;
};

} // End of namespace Riana

#endif
