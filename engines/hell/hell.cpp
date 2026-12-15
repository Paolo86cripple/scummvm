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


#include "audio/mixer.h"
#include "common/archive.h"
#include "common/config-manager.h"
#include "common/events.h"
#include "common/system.h"
#include "engines/util.h"
#include "graphics/paletteman.h"

#include "hell/cutscene.h"
#include "hell/hell.h"
#include "hell/machine.h"
#include "hell/music.h"
#include "hell/test_script.h"

namespace Hell {

HellEngine::HellEngine(OSystem *syst, const ADGameDescription *desc) : Engine(syst), _desc(desc), _machine(nullptr), _music(nullptr),
		_test(nullptr), _abort(false), _paused(false), _fast(false), _fastTicks(0) {
	SearchMan.addSubDirectoryMatching(Common::FSNode(ConfMan.getPath("path")), "cd");
}

HellEngine::~HellEngine() {
	delete _test;
	delete _machine;
	delete _music;
	_screen.free();
}

bool HellEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher;
}

void HellEngine::updateScreen(const Common::Rect &rect) {
	if (!rect.isEmpty())
		_system->copyRectToScreen(_screen.getBasePtr(rect.left, rect.top), _screen.pitch, rect.left, rect.top, rect.width(), rect.height());
	_system->updateScreen();
}

uint32 HellEngine::ticks() const {
	if (_fast)
		return _fastTicks;
	return (uint32)((uint64)_system->getMillis() * 1193182 / 65536000);
}

void HellEngine::waitTicks(uint32 start, uint32 count) {
	if (_fast) {
		_fastTicks = MAX(_fastTicks, start + count);
		poll();
		return;
	}
	while (ticks() < start + count && !aborted()) {
		if (poll())
			break;
		_system->updateScreen();
		_system->delayMillis(5);
	}
}

bool HellEngine::poll() {
	bool key = false;
	do {
		Common::Event event;
		while (_eventMan->pollEvent(event)) {
			bool pressed = false;
			if (event.type == Common::EVENT_RBUTTONDOWN) {
				_abort = true;
			} else if (event.type == Common::EVENT_LBUTTONDOWN) {
				pressed = true;
			} else if (event.type == Common::EVENT_KEYDOWN) {
				if (event.kbd.keycode == Common::KEYCODE_ESCAPE) {
					_abort = true;
				} else if (event.kbd.keycode == Common::KEYCODE_p && !_paused) {
					_paused = true;
					_mixer->pauseAll(true);
					if (_music)
						_music->pause(true);
				} else if (event.kbd.keycode != Common::KEYCODE_INVALID && (event.kbd.keycode < Common::KEYCODE_NUMLOCK || event.kbd.keycode > Common::KEYCODE_COMPOSE)) {
					// Any key but a modifier, as a key press for DOS.
					pressed = true;
				}
			}
			if (_paused && (pressed || _abort)) {
				_paused = false;
				_mixer->pauseAll(false);
				if (_music)
					_music->pause(false);
			} else {
				key = key || pressed || _abort;
			}
		}
		if (_paused) {
			_system->updateScreen();
			_system->delayMillis(10);
		}
	} while (_paused && !shouldQuit());
	return key;
}

Common::Error HellEngine::run() {
	initGraphics(640, 480);
	_screen.create(640, 480, Graphics::PixelFormat::createFormatCLUT8());

	Cutscene cutscene(this);
	if (ConfMan.hasKey("hell_test")) {
		_test = new TestScript(this);
		_test->run(cutscene);
		return Common::kNoError;
	}

	if (!startGame())
		return Common::kNoGameDataFoundError;
	playGame();
	return Common::kNoError;
}

Music *HellEngine::music() {
	// The machine has an FM chip of its own, and there can be one only.
	if (!_music)
		_music = new Music();
	return _music;
}

bool HellEngine::startGame() {
	delete _music;
	_music = nullptr;
	delete _machine;
	_machine = nullptr;
	_machine = new Machine(Common::FSNode(ConfMan.getPath("path")));
	_machine->setTrace(ConfMan.hasKey("hell_trace") && ConfMan.getBool("hell_trace"));
	return _machine->start("HELL.COM", "");
}

void HellEngine::showMachine() {
	_machine->draw(_screen);
	_system->getPaletteManager()->setPalette(_machine->palette(), 0, 256);
	updateScreen(Common::Rect(_screen.w, _screen.h));
}

uint16 HellEngine::scancode(Common::KeyCode key) {
	static const char row1[] = "1234567890-=", row2[] = "qwertyuiop[]", row3[] = "asdfghjkl;'`", row4[] = "\\zxcvbnm,./";
	if (key > 32 && key < 127) {
		if (const char *p = strchr(row1, key))
			return 2 + (p - row1);
		if (const char *p = strchr(row2, key))
			return 0x10 + (p - row2);
		if (const char *p = strchr(row3, key))
			return 0x1e + (p - row3);
		if (const char *p = strchr(row4, key))
			return 0x2b + (p - row4);
	}
	if (key >= Common::KEYCODE_F1 && key <= Common::KEYCODE_F10)
		return 0x3b + (key - Common::KEYCODE_F1);
	switch (key) {
	case Common::KEYCODE_ESCAPE:
		return 0x01;
	case Common::KEYCODE_BACKSPACE:
		return 0x0e;
	case Common::KEYCODE_TAB:
		return 0x0f;
	case Common::KEYCODE_RETURN:
		return 0x1c;
	case Common::KEYCODE_KP_ENTER:
		return 0x11c;
	case Common::KEYCODE_LCTRL:
		return 0x1d;
	case Common::KEYCODE_RCTRL:
		return 0x11d;
	case Common::KEYCODE_LSHIFT:
		return 0x2a;
	case Common::KEYCODE_RSHIFT:
		return 0x36;
	case Common::KEYCODE_LALT:
		return 0x38;
	case Common::KEYCODE_RALT:
		return 0x138;
	case Common::KEYCODE_SPACE:
		return 0x39;
	case Common::KEYCODE_HOME:
		return 0x147;
	case Common::KEYCODE_UP:
		return 0x148;
	case Common::KEYCODE_PAGEUP:
		return 0x149;
	case Common::KEYCODE_LEFT:
		return 0x14b;
	case Common::KEYCODE_RIGHT:
		return 0x14d;
	case Common::KEYCODE_END:
		return 0x14f;
	case Common::KEYCODE_DOWN:
		return 0x150;
	case Common::KEYCODE_PAGEDOWN:
		return 0x151;
	case Common::KEYCODE_INSERT:
		return 0x152;
	case Common::KEYCODE_DELETE:
		return 0x153;
	case Common::KEYCODE_KP7:
		return 0x47;
	case Common::KEYCODE_KP8:
		return 0x48;
	case Common::KEYCODE_KP9:
		return 0x49;
	case Common::KEYCODE_KP_MINUS:
		return 0x4a;
	case Common::KEYCODE_KP4:
		return 0x4b;
	case Common::KEYCODE_KP5:
		return 0x4c;
	case Common::KEYCODE_KP6:
		return 0x4d;
	case Common::KEYCODE_KP_PLUS:
		return 0x4e;
	case Common::KEYCODE_KP1:
		return 0x4f;
	case Common::KEYCODE_KP2:
		return 0x50;
	case Common::KEYCODE_KP3:
		return 0x51;
	case Common::KEYCODE_KP0:
		return 0x52;
	case Common::KEYCODE_KP_PERIOD:
		return 0x53;
	default:
		return 0;
	}
}

void HellEngine::handleInput() {
	Common::Event event;
	while (_eventMan->pollEvent(event)) {
		switch (event.type) {
		case Common::EVENT_KEYDOWN:
		case Common::EVENT_KEYUP: {
			const uint16 code = scancode(event.kbd.keycode);
			if (code)
				_machine->key(code & 0x7f, event.type == Common::EVENT_KEYDOWN, (code & 0x100) != 0);
			break;
		}
		case Common::EVENT_MOUSEMOVE:
			_machine->mouseTo(event.mouse.x, event.mouse.y);
			break;
		case Common::EVENT_LBUTTONDOWN:
		case Common::EVENT_LBUTTONUP:
			_machine->mouseButton(0, event.type == Common::EVENT_LBUTTONDOWN);
			break;
		case Common::EVENT_RBUTTONDOWN:
		case Common::EVENT_RBUTTONUP:
			_machine->mouseButton(1, event.type == Common::EVENT_RBUTTONDOWN);
			break;
		default:
			break;
		}
	}
}

void HellEngine::playGame() {
	uint32 last = _system->getMillis(), shown = 0;
	while (!_machine->ended() && !shouldQuit()) {
		handleInput();
		const uint32 now = _system->getMillis();
		uint32 passed = now - last;
		last = now;
		if (passed > 100)
			passed = 100; // the game was stopped for a while, do not catch up
		if (passed)
			_machine->advance(passed * 1000);
		if (now - shown >= 16) {
			shown = now;
			showMachine();
		}
		if (_system->getMillis() == now)
			_system->delayMillis(2);
	}
	if (!_machine->console().empty())
		debugN("%s\n", _machine->console().c_str());
}

} // End of namespace Hell
