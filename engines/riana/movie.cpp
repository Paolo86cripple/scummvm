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

#include "audio/audiostream.h"
#include "audio/decoders/quicktime.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "video/qt_decoder.h"

#include "riana/movie.h"
#include "riana/riana.h"

namespace Riana {

Movie::Movie(RianaEngine *vm) : _vm(vm), _video(nullptr), _playing(false),
	_width(0), _height(0), _duration(0), _pos(0), _startTime(0) {
}

Movie::~Movie() {
	g_system->getMixer()->stopHandle(_sound);
	delete _video;
	_frame.free();
}

bool Movie::open(const Common::String &name) {
	_name = name;
	Common::SeekableReadStream *file = _vm->openFile(name);
	if (!file)
		return false;
	_video = new Video::QuickTimeDecoder();
	_video->setSoundType(Audio::Mixer::kSFXSoundType);
	if (_video->loadStream(file) && _video->getWidth() > 0 && _video->getFrameCount() > 0) {
		_width = _video->getWidth();
		_height = _video->getHeight();
		_duration = _video->getDuration().msecs();
		_video->setOutputPixelFormat(_vm->format());
		return true;
	}
	delete _video;
	_video = nullptr;
	file = _vm->openFile(name);
	Audio::SeekableAudioStream *stream = file ? Audio::makeQuickTimeStream(file) : nullptr;
	if (!stream)
		return false;
	_duration = stream->getLength().msecs();
	delete stream;
	return true;
}

uint32 Movie::position() const {
	return _playing ? MIN<uint32>(_duration, _pos + _vm->millis() - _startTime) : _pos;
}

void Movie::start() {
	if (_playing)
		return;
	_playing = true;
	_startTime = _vm->millis();
	if (_vm->isFast())
		return;
	if (_video) {
		_video->start();
	} else if (_pos < _duration) {
		Common::SeekableReadStream *file = _vm->openFile(_name);
		Audio::SeekableAudioStream *stream = file ? Audio::makeQuickTimeStream(file) : nullptr;
		if (!stream)
			return;
		if (_pos)
			stream->seek(Audio::Timestamp(_pos, 1000));
		g_system->getMixer()->playStream(Audio::Mixer::kSFXSoundType, &_sound, stream);
	}
}

void Movie::stop() {
	if (!_playing)
		return;
	_pos = position();
	_playing = false;
	if (_video) {
		if (_vm->isFast()) {
			// Take the frame at which the movie stopped.
			const uint last = _video->getFrameCount() - 1;
			if (_video->seekToFrame(_duration ? MIN<uint>(last, (uint64)_pos * last / _duration) : last))
				takeFrame(_video->decodeNextFrame());
		}
		if (_video->isPlaying())
			_video->stop();
	}
	g_system->getMixer()->stopHandle(_sound);
}

void Movie::rewind() {
	const bool playing = _playing;
	if (playing) {
		if (_video && _video->isPlaying())
			_video->stop();
		g_system->getMixer()->stopHandle(_sound);
		_playing = false;
	}
	_pos = 0;
	if (_video)
		_video->rewind();
	if (playing)
		start();
}

bool Movie::done() {
	if (_vm->isFast())
		return position() >= _duration;
	if (_video) {
		if (_video->endOfVideo())
			return true;
		// Guard against a track that never reports its end.
		return _playing && _vm->millis() - _startTime + _pos > _duration + 1000;
	}
	return position() >= _duration && !g_system->getMixer()->isSoundHandleActive(_sound);
}

void Movie::takeFrame(const Graphics::Surface *frame) {
	if (!frame)
		return;
	if (frame->format == _vm->format()) {
		_frame.copyFrom(*frame);
	} else {
		Graphics::Surface *conv = frame->convertTo(_vm->format(), _video->getPalette());
		_frame.copyFrom(*conv);
		conv->free();
		delete conv;
	}
}

void Movie::update() {
	if (_video && _playing && !_vm->isFast() && _video->needsUpdate())
		takeFrame(_video->decodeNextFrame());
}

const Graphics::Surface *Movie::frame() const {
	return _frame.getPixels() ? &_frame : nullptr;
}

void Movie::pause(bool on) {
	if (_video && _video->isPlaying())
		_video->pauseVideo(on);
}

} // End of namespace Riana
