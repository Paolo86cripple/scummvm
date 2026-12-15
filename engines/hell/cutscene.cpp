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
#include "audio/decoders/wave.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "graphics/paletteman.h"

#include "hell/cutscene.h"
#include "hell/hell.h"
#include "hell/music.h"
#include "hell/test_script.h"

namespace Hell {

Cutscene::Cutscene(HellEngine *engine) : _engine(engine), _pos(0), _line(1), _frame(0), _rate(0), _lastTick(0) {
	memset(_palette, 0, sizeof(_palette));
	if (!_scripts.open("SCRIPT.ML") || !_flics.open("COMBAT.PL") || !_sounds.open("SOUND.SL") || !_songs.open("MUSIC.ML"))
		error("Cutscene: a library is missing");
}

Cutscene::~Cutscene() {
	stopSounds();
}

void Cutscene::badWord(const Common::String &word) {
	warning("Cutscene %s: bad word '%s', line %u", _name.c_str(), word.c_str(), _line);
	if (_engine->test())
		_engine->test()->log("FAILED bad word " + word + " in " + _name);
}

bool Cutscene::endOfLine() {
	while (_pos < _text.size() && _text[_pos] != '\n' && Common::isSpace(_text[_pos]))
		_pos++;
	return _pos >= _text.size() || _text[_pos] == '\n' || _text[_pos] == 0x1A;
}

Common::String Cutscene::nextWord() {
	for (;;) {
		while (_pos < _text.size() && Common::isSpace(_text[_pos]))
			if (_text[_pos++] == '\n')
				_line++;
		if (_pos >= _text.size() || _text[_pos] != ';')
			break;
		while (_pos < _text.size() && _text[_pos] != '\n')
			_pos++;
	}
	Common::String word;
	while (_pos < _text.size() && !Common::isSpace(_text[_pos]) && _text[_pos] != ';' && _text[_pos] != 0x1A)
		word += _text[_pos++];
	return word;
}

Common::String Cutscene::nextArgument() {
	Common::String word = nextWord();
	if (word.hasPrefix("@")) {
		waitForFrame(number(word.substr(1)));
		word = nextWord();
	}
	return word;
}

int Cutscene::number(const Common::String &word) {
	for (uint i = word.hasPrefix("-") ? 1 : 0; i < word.size(); i++) {
		if (!Common::isDigit(word[i])) {
			badWord(word);
			break;
		}
	}
	return atoi(word.c_str());
}

bool Cutscene::step() {
	if (!_flic.isOpen())
		return false;
	_engine->waitTicks(_lastTick, _rate);
	_lastTick = _engine->ticks();

	if (!_flic.drawFrame(*_engine->screen(), _palette)) {
		warning("Cutscene %s: bad frame %u in %s", _name.c_str(), _frame, _flicName.c_str());
		if (_engine->test())
			_engine->test()->log("FAILED bad frame in " + _flicName);
		_flic.close();
		return false;
	}
	if (_flic.paletteChanged())
		g_system->getPaletteManager()->setPalette(_palette, 0, 256);
	_engine->updateScreen(_flic.dirtyRect());
	_frame++;
	if (_engine->test())
		_engine->test()->onFrame(_name, _flicName, _flic.frame());
	if (_flic.frame() >= _flic.frameCount()) {
		_flic.close();
		return false;
	}
	return true;
}

void Cutscene::waitForFrame(uint frame) {
	while (_frame < frame && !_engine->aborted() && step())
		;
	if (_frame < frame && !_engine->aborted() && _engine->test())
		_engine->test()->log(Common::String::format("note %s line %u waits for frame %u of %s, which has %u",
			_name.c_str(), _line, frame, _flicName.c_str(), _frame));
}

void Cutscene::finishFlic() {
	while (!_engine->aborted() && step())
		;
	_flic.close();
}

void Cutscene::startFlic() {
	finishFlic();
	Common::String name = nextWord();
	int x = -1, y = -1;
	if (name.equalsIgnoreCase("at")) {
		x = number(nextWord());
		y = number(nextWord());
		name = nextWord();
	}
	Common::SeekableReadStream *stream = _flics.openMember(name);
	if (!stream || !_flic.open(stream, *_engine->screen(), x, y)) {
		badWord(name);
		return;
	}
	_flicName = name;
	_frame = 0;
	_lastTick = _engine->ticks();
}

void Cutscene::waitForSound() {
	while (!_engine->aborted() && !_engine->isFast()) {
		bool active = false;
		for (const Audio::SoundHandle &handle : _handles)
			active = active || g_system->getMixer()->isSoundHandleActive(handle);
		if (!active || _engine->poll())
			break;
		g_system->updateScreen();
		g_system->delayMillis(5);
	}
}

void Cutscene::wait() {
	const Common::String word = nextArgument();
	if (!word.empty() && Common::isDigit(word[0])) {
		_engine->waitTicks(_lastTick, number(word));
		_lastTick = _engine->ticks();
	} else if (word.equalsIgnoreCase("flic")) {
		finishFlic();
	} else if (word.equalsIgnoreCase("sound")) {
		waitForSound();
	} else if (word.equalsIgnoreCase("key")) {
		while (!_engine->aborted() && !_engine->isFast() && !_engine->poll()) {
			g_system->updateScreen();
			g_system->delayMillis(5);
		}
	} else {
		badWord(word);
	}
}

void Cutscene::clear() {
	Graphics::Surface *screen = _engine->screen();
	const Common::Rect rect(screen->w, screen->h);
	screen->fillRect(rect, 0);
	_engine->updateScreen(rect);
}

void Cutscene::music() {
	const Common::String word = nextArgument();
	if (word.equalsIgnoreCase("continue")) {
		_engine->music()->continueSong();
	} else if (word.equalsIgnoreCase("pause")) {
		_engine->music()->pause(true);
	} else if (word.equalsIgnoreCase("resume")) {
		_engine->music()->pause(false);
	} else if (word.equalsIgnoreCase("wait")) {
		while (!_engine->aborted() && !_engine->isFast() && _engine->music()->isPlaying() && !_engine->poll()) {
			g_system->updateScreen();
			g_system->delayMillis(5);
		}
	} else {
		// Two names: the FM song and the Sound Canvas song, which is also the
		// Roland song with another prefix.
		Common::String name = nextWord();
		if (name.size() > 2)
			name = Common::String(_engine->music()->prefix()) + name.substr(2);
		Common::SeekableReadStream *stream = _songs.openMember(name);
		if (stream)
			_engine->music()->play(stream);
		else
			badWord(name);
		delete stream;
	}
}

void Cutscene::playSound(const Common::String &name, int loops) {
	Common::SeekableReadStream *stream = _sounds.openMember(name);
	if (!stream) {
		badWord(name);
		return;
	}
	Audio::RewindableAudioStream *audio = Audio::makeWAVStream(stream, DisposeAfterUse::YES);
	if (!audio) {
		badWord(name);
		return;
	}
	for (Audio::SoundHandle &handle : _handles) {
		if (!g_system->getMixer()->isSoundHandleActive(handle)) {
			Audio::AudioStream *play = audio;
			if (loops != 1)
				play = Audio::makeLoopingAudioStream(audio, MAX(loops, 0));
			g_system->getMixer()->playStream(Audio::Mixer::kSFXSoundType, &handle, play);
			if (_engine->test())
				_engine->test()->log(Common::String::format("sound %s frame %u %s", _flicName.c_str(), _frame, name.c_str()));
			return;
		}
	}
	// All channels are busy: the original does not play the sound.
	delete audio;
}

void Cutscene::stopSounds() {
	for (Audio::SoundHandle &handle : _handles)
		g_system->getMixer()->stopHandle(handle);
}

void Cutscene::sound() {
	Common::String word = nextArgument();
	int loops = 1;
	if (word.equalsIgnoreCase("repeat")) {
		loops = number(nextWord());
		word = nextWord();
	}
	if (word.equalsIgnoreCase("wait")) {
		waitForSound();
	} else if (word.equalsIgnoreCase("stop")) {
		stopSounds();
	} else if (word.equalsIgnoreCase("unload")) {
		if (!endOfLine())
			nextWord();
	} else if (word.equalsIgnoreCase("load") || word.equalsIgnoreCase("emm")) {
		const int slot = number(nextWord());
		word = nextWord();
		if (slot < 0 || slot >= kSlots)
			badWord(word);
		else
			_slots[slot] = word;
	} else if (word.hasPrefix("#")) {
		const int slot = number(word.substr(1));
		if (slot >= 0 && slot < kSlots && !_slots[slot].empty())
			playSound(_slots[slot], loops);
		else
			badWord(word);
	} else {
		playSound(word, loops);
	}
}

bool Cutscene::play(const Common::String &name) {
	Common::SeekableReadStream *stream = _scripts.openMember(name);
	if (!stream)
		return false;
	_text = stream->readString(0, stream->size());
	delete stream;
	_name = name;
	_flicName.clear();
	_pos = 0;
	_line = 1;
	_frame = 0;
	for (Common::String &slot : _slots)
		slot.clear();
	_lastTick = _engine->ticks();
	_engine->clearAbort();
	clear();

	while (!_engine->aborted()) {
		_engine->poll();
		const Common::String word = nextWord();
		if (word.empty())
			break;
		if (word.equalsIgnoreCase("flic"))
			startFlic();
		else if (word.equalsIgnoreCase("sound"))
			sound();
		else if (word.equalsIgnoreCase("music"))
			music();
		else if (word.equalsIgnoreCase("wait"))
			wait();
		else if (word.equalsIgnoreCase("framerate"))
			_rate = number(nextArgument());
		else if (word.equalsIgnoreCase("emm"))
			number(nextWord());
		else if (word.equalsIgnoreCase("clear"))
			clear();
		else if (word.equalsIgnoreCase("reset"))
			_frame = 0;
		else if (word.equalsIgnoreCase("artlib") || word.equalsIgnoreCase("musiclib") || word.equalsIgnoreCase("soundlib") || word.equalsIgnoreCase("run"))
			while (!endOfLine())
				_pos++;
		else
			badWord(word);
	}

	finishFlic();
	stopSounds();
	_engine->music()->stop();
	return true;
}

} // End of namespace Hell
