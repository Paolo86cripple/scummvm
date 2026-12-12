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

#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "texmurphy/overseer/movie.h"
#include "texmurphy/overseer/test.h"
#include "texmurphy/host/windows.h"

#include "common/config-manager.h"
#include "common/fs.h"
#include "common/system.h"
#include "common/tokenizer.h"

#include "graphics/surface.h"

#include "image/png.h"

namespace TexMurphy {

enum {
	kPuzzles = 29,
	kPuzzleTable = 0x53a7d0,
	kPuzzleEntry = 5,
	kPuzzleResult = 0x5677f7
};

static int _puzzle, _solve;
static uint32 _originals[kPuzzles];

/** A puzzle, which counts as solved after it has been closed. */
template<int n>
static uint32 puzzle(Host::Windows &w) {
	const uint32 a[2] = {w.arg(0), w.arg(1)};
	const int before = _puzzle;
	_puzzle = n;
	const uint32 r = w.cpu().call(_originals[n], a, 2);
	_puzzle = before;
	if (_solve)
		w.cpu().write8(kPuzzleResult, _solve);
	return r;
}

template<int n>
static void replacePuzzles(Host::Windows &w) {
	const uint32 e = kPuzzleTable + (n - 1) * kPuzzleEntry;
	_originals[n - 1] = w.cpu().read32(e);
	w.cpu().write32(e, w.makeFunction("puzzle", -1, puzzle<n - 1>));
	replacePuzzles<n - 1>(w);
}

template<>
void replacePuzzles<0>(Host::Windows &) {
}

OverseerTest::OverseerTest(Host::Windows &windows) : _w(windows), _line(0), _wake(0), _end(0), _step(0), _arg(0), _address(0), _value(0), _self(0), _calls(0), _ended(0), _remote(false), _ready(false), _player(false) {
	if (!ConfMan.hasKey("tex_test"))
		return;
	_out = ConfMan.get("tex_test_out") + "/";
	_player = ConfMan.hasKey("tex_test_player") && ConfMan.getBool("tex_test_player");
	_log.open(Common::Path(_out + "state.log", Common::Path::kNativeSeparator));
	Common::File file;
	if (!file.open(Common::FSNode(ConfMan.getPath("tex_test")))) {
		log("FAILED cannot open the script");
		return;
	}
	while (!file.eos()) {
		Common::String line = file.readLine();
		line.trim();
		if (!line.empty() && line[0] != '#')
			_lines.push_back(line);
	}
	_wake = _w.now();
	_w.setRealInput(false);
	_w._mouse.x = 400;
	_w._mouse.y = 300;
}

void OverseerTest::log(const Common::String &text) {
	if (!_log.isOpen())
		return;
	_log.writeString(Common::String::format("%u ", _w.now()) + text + "\n");
	_log.flush();
}

bool OverseerTest::address(const Common::String &text, uint32 &a, uint32 size) {
	const uint32 limit = _w.cpu().memorySize();
	if (text.hasPrefix("[")) {
		char *end;
		a = strtoul(text.c_str() + 1, &end, 16);
		if (a < Host::CPU::kLowest || a > limit - 4)
			return false;
		a = _w.cpu().read32(a);
		if (*end == ']')
			end++;
		if (*end == '+')
			a += strtoul(end + 1, nullptr, 16);
	} else {
		a = strtoul(text.c_str(), nullptr, 16);
	}
	return size <= limit && a >= Host::CPU::kLowest && a <= limit - size;
}

void OverseerTest::mouse(uint32 message) {
	const uint32 w = (_w._keys[1] ? 1 : 0) | (_w._keys[2] ? 2 : 0);
	_w.postMessage(_w._window, message, w, ((uint32)(uint16)_w._mouse.y << 16) | (uint16)_w._mouse.x);
}

void OverseerTest::button(int b, bool down) {
	_w._keys[b] = down;
	_w._pressed[b] = down;
	mouse(b == 1 ? (down ? 0x201 : 0x202) : (down ? 0x204 : 0x205));
}

void OverseerTest::key(int vk, bool down) {
	_w._keys[vk] = down;
	_w._pressed[vk] = down;
	_w.postMessage(_w._window, down ? 0x100 : 0x101, vk, 1 | (Host::scanCode(vk) << 16) | (down ? 0 : 0xc0000000));
}

void OverseerTest::shot(const Common::String &name) {
	const Host::Picture &p = _w.primary();
	if (!p.pixels) {
		log("shot " + name + ": no primary");
		return;
	}
	Graphics::Surface s;
	s.init(p.w, p.h, p.pitch, _w.cpu().pointer(p.pixels, p.pitch * p.h), Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0));
	Graphics::Surface rgb;
	rgb.create(p.w, p.h, Graphics::PixelFormat(3, 8, 8, 8, 0, 16, 8, 0, 0));
	for (int y = 0; y < p.h; y++) {
		byte *o = (byte *)rgb.getBasePtr(0, y);
		for (int x = 0; x < p.w; x++, o += 3) {
			const uint v = s.getPixel(x, y);
			o[0] = (v & 31) * 255 / 31;
			o[1] = ((v >> 5) & 63) * 255 / 63;
			o[2] = (v >> 11) * 255 / 31;
		}
	}
	Common::DumpFile out;
	const bool ok = out.open(Common::Path(_out + name + ".png", Common::Path::kNativeSeparator)) && Image::writePNG(out, rgb);
	rgb.free();
	log((ok ? "shot " : "FAILED shot ") + name + Common::String::format(" %dx%dx%d", p.w, p.h, p.depth));
}

void OverseerTest::service() {
	while ((_remote || !_lines.empty()) && (int32)(_w.now() - _wake) >= 0 && !_w.cpu().hasQuit()) {
		switch (_step) {
		case kClickDown:
			button(_arg, true);
			_step = kClickUp;
			_wake = _w.now() + 100;
			continue;
		case kClickUp:
			button(_arg, false);
			break;
		case kKeyUp:
			key(_arg, false);
			break;
		case kUntil:
			if (_w.cpu().read32(_address) != _value && (int32)(_w.now() - _end) < 0) {
				_wake = _w.now() + 5;
				return;
			}
			if (_w.cpu().read32(_address) != _value)
				log("until: never");
			break;
		case kCall:
			// The idle function does it.
			if ((int32)(_w.now() - _end) < 0)
				return;
			log("call: not taken");
			break;
		default:
			break;
		}
		_step = 0;
		if (_line >= _lines.size() && _remote) {
			char buffer[4096];
			const uint32 since = g_system->getMillis();
			puts("ready");
			fflush(stdout);
			Common::String text = "quit";
			if (fgets(buffer, sizeof(buffer), stdin))
				text = buffer;
			text.trim();
			_w.stopTime(since);
			_wake = _w.now();
			_lines.push_back(text);
		}
		if (_line >= _lines.size()) {
			_lines.clear();
			return;
		}
		execute(_lines[_line++]);
	}
}

void OverseerTest::idle() {
	// A call while a frame is drawn may free the scene of that frame.
	if (_w._drawing)
		return;
	if (!_queue.empty()) {
		const Call q = _queue[0];
		_queue.remove_at(0);
		const uint32 r = _w.cpu().call(q.function, q.args.data(), q.args.size(), q.self);
		_ended++;
		log(Common::String::format("call %x = %x", q.function, r));
		return;
	}
	if (_step != kCall)
		return;
	_step = 0;
	const uint32 r = _w.cpu().call(_address, _args.data(), _args.size(), _self);
	if (_remote)
		printf("result %x\n", r);
	log(Common::String::format("call %x = %x", _address, r));
}

void OverseerTest::execute(const Common::String &line) {
	Common::StringTokenizer t(line);
	Common::Array<Common::String> s;
	while (!t.empty())
		s.push_back(t.nextToken());
	while (s.size() < 8)
		s.push_back("");
	const Common::String &c = s[0];
	const int x = atoi(s[1].c_str()), y = atoi(s[2].c_str());
	uint32 a = 0;
	// With tex_test_player only what a player can do (and reading) is allowed.
	if (_player && (c == "poke" || c == "call" || c == "ask" || c == "speed" || c == "movies" || c == "puzzles")) {
		log("REFUSED " + line);
		if (_remote)
			puts("REFUSED");
		return;
	}
	if (c == "wait") {
		_wake = _w.now() + x;
	} else if (c == "move") {
		_w._mouse.x = x;
		_w._mouse.y = y;
		mouse(0x200);
	} else if (c == "click" || c == "rclick") {
		_w._mouse.x = x;
		_w._mouse.y = y;
		mouse(0x200);
		_arg = c == "click" ? 1 : 2;
		_step = kClickDown;
		_wake = _w.now() + 120;
	} else if (c == "down" || c == "up") {
		button(x, c == "down");
	} else if (c == "key" || c == "hold") {
		_arg = strtol(s[1].c_str(), nullptr, 16) & 255;
		key(_arg, true);
		_step = kKeyUp;
		_wake = _w.now() + (c == "key" ? 80 : y);
	} else if (c == "shot") {
		shot(s[1]);
	} else if (c == "outputshot") {
		// What the backend shows, in its folder for screenshots.
		g_system->saveScreenshot();
	} else if (c == "dump") {
		const uint32 n = strtoul(s[3].c_str(), nullptr, 16);
		Common::DumpFile out;
		if (address(s[2], a, n) && out.open(Common::Path(_out + s[1] + ".bin", Common::Path::kNativeSeparator)))
			out.write(_w.cpu().pointer(a, n), n);
		else
			log("FAILED dump " + s[1]);
	} else if (c == "peek") {
		if (address(s[1], a, 4))
			log(Common::String::format("peek %s = %08x", s[1].c_str(), _w.cpu().read32(a)));
	} else if (c == "poke") {
		const uint32 v = strtoul(s[2].c_str(), nullptr, 16);
		if (address(s[1], a, 4)) {
			if (s[3] == "1")
				_w.cpu().write8(a, v);
			else if (s[3] == "2")
				_w.cpu().write16(a, v);
			else
				_w.cpu().write32(a, v);
		}
	} else if (c == "until") {
		_value = strtoul(s[2].c_str(), nullptr, 16);
		if (address(s[1], _address, 4)) {
			_step = kUntil;
			_end = _w.now() + (s[3].empty() ? 60000 : atoi(s[3].c_str()));
		}
	} else if (c == "call") {
		_address = strtoul(s[1].c_str(), nullptr, 16);
		_self = 0;
		address(s[2], _self, 4);
		_args.clear();
		for (int i = 3; i < 7; i++)
			_args.push_back(strtoul(s[i].c_str(), nullptr, 16));
		_step = kCall;
		_end = _w.now() + 10000;
	} else if (c == "ask") {
		Call q;
		q.function = strtoul(s[1].c_str(), nullptr, 16);
		q.self = 0;
		address(s[2], q.self, 4);
		for (int i = 3; i < 7; i++)
			q.args.push_back(strtoul(s[i].c_str(), nullptr, 16));
		_queue.push_back(q);
		_calls++;
	} else if (c == "read") {
		const uint32 n = strtoul(s[2].c_str(), nullptr, 16);
		Common::String text;
		if (address(s[1], a, n))
			for (uint32 i = 0; i < n; i++)
				text += Common::String::format("%02x", _w.cpu().read8(a + i));
		puts(text.c_str());
	} else if (c == "status") {
		printf("calls %d ended %d time %u puzzle %d\n", _calls, _ended, _w.now(), _originals[0] ? _puzzle : -1);
	} else if (c == "speed") {
		_w.setSpeed(x);
		_wake = _w.now();
	} else if (c == "movies") {
		limitMovies(x);
	} else if (c == "puzzles") {
		_solve = x;
		if (!_originals[0]) {
			_puzzle = -1;
			replacePuzzles<kPuzzles>(_w);
		}
	} else if (c == "stack") {
		// The places the program returns to.
		Common::String text = "stack";
		const uint32 sp = _w.cpu()._r[Host::CPU::kESP];
		for (uint32 i = 0; i < 0x1000; i += 4) {
			const uint32 v = _w.cpu().read32(sp + i);
			if (v >= 0x401000 && v < 0x52e000 && _w.cpu().read8(v - 5) == 0xe8)
				text += Common::String::format(" %x", v);
		}
		puts(text.c_str());
	} else if (c == "remote") {
		_remote = true;
	} else if (c == "profile") {
		// The first time it begins, the second time it ends.
		if (_w.cpu()._profile)
			log(Common::String::format("profile %u flips, %u million", _w._flips, (uint32)(_w.cpu().count() / 1000000)) + _w.cpu().stopProfile());
		else
		{
			_w.cpu()._profile = new Host::CPU::Profile();
			log(Common::String::format("profile %u flips, %u million", _w._flips, (uint32)(_w.cpu().count() / 1000000)));
		}
	} else if (c == "log") {
		log(line);
	} else if (c == "quit") {
		log("quit");
		_w.cpu().quit();
	} else if (c != "button" && c != "windows" && c != "frame") {
		log("what? " + line);
	}
}

} // End of namespace TexMurphy
