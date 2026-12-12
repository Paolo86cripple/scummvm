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
#include "texmurphy/host/dos_test.h"
#include "texmurphy/host/dos.h"

#include "common/config-manager.h"
#include "common/fs.h"
#include "common/md5.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/tokenizer.h"

#include "graphics/surface.h"

#include "image/png.h"

namespace TexMurphy {

enum {
	kWaitForInput = 0x440e3,
	kWaitReturn = 0x55cb5,
	kWaitForRegion = 0x55b5c,
	kNothing = 0x23b29 ///< A function without effect, with room for more than a call.
};

static DosTest *s_test;

static void loopHook(Host::Dos &d) {
	s_test->waits(d.hookReturn() == Host::Dos::kProgram + kWaitReturn);
	d.callOriginal(kWaitForInput);
}

// What is asked for happens as if one had clicked: the wait gives a region whose handler does it.
static void regionHook(Host::Dos &d) {
	switch (d.hookReturn() - Host::Dos::kProgram) {
	case 0x16ab9:
	case 0x25a09:
	case 0x25b46:
	case 0x65678:
	case 0x65758:
		// No handlers here.
		break;
	default:
		if (!s_test->asked())
			break;
		d.cpu().write8(Host::Dos::kProgram + 0xd0ba0, 0);
		d.cpu().write16(Host::Dos::kProgram + 0xd0ba2, 0);
		d.cpu().write32(Host::Dos::kProgram + 0xd0ba4, Host::Dos::kProgram + 0x55d24);
		d.cpu()._r[Host::CPU::kEBX] = Host::Dos::kProgram + kNothing + 5;
		d.cpu().write32(Host::Dos::kProgram + 0xf912a, Host::Dos::kProgram + kNothing + 5);
		s_test->arm();
		return;
	}
	d.callOriginal(kWaitForRegion);
}

static void handlerHook(Host::Dos &d) {
	s_test->loopTurn();
}

static void answerHook(Host::Dos &d) {
	s_test->answer(d.hookAddress());
}

DosTest::DosTest(Host::Dos &dos, uint32 cursor) : _d(dos), _cursor(cursor + Host::Dos::kProgram), _asked(0), _done(0), _turns(0), _waits(0), _movieFrames(0), _answered(0), _lastAnswer(0), _hooked(false), _line(0), _wake(0), _end(0), _step(0), _arg(0), _calling(false), _turn(false), _armed(false), _remote(false), _frames(false), _address(0), _value(0) {
	if (!ConfMan.hasKey("tex_test"))
		return;
	_out = ConfMan.get("tex_test_out") + "/";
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
	if (ConfMan.hasKey("tex_ips"))
		_d.pc().setInstructions(ConfMan.getInt("tex_ips"));
	_d.setRealInput(false);
}

void DosTest::log(const Common::String &text) {
	if (!_log.isOpen())
		return;
	_log.writeString(Common::String::format("%u ", _d.pc().now()) + text + "\n");
	_log.flush();
}

bool DosTest::address(const Common::String &text, uint32 &a, uint32 size) {
	const uint32 limit = _d.cpu().memorySize();
	Common::String s = text;
	const bool pointer = s.hasPrefix("[");
	if (pointer)
		s.deleteChar(0);
	const bool linear = s.hasPrefix("l");
	if (linear)
		s.deleteChar(0);
	char *end;
	a = strtoul(s.c_str(), &end, 16) + (linear ? 0 : Host::Dos::kProgram);
	if (pointer) {
		if (a > limit - 4)
			return false;
		a = _d.cpu().read32(a);
		if (*end == ']')
			end++;
	}
	if (*end == '+')
		a += strtoul(end + 1, nullptr, 16);
	return size <= limit && a <= limit - size;
}

void DosTest::shot(const Common::String &name) {
	int pitch = 0;
	const byte *s = _d.screen(pitch);
	if (!s) {
		log("shot " + name + ": text mode");
		return;
	}
	byte palette[768];
	_d.palette(palette);
	const int w = _d.videoMode()->w, h = _d.videoMode()->h;
	Graphics::Surface rgb;
	rgb.create(w, h, Graphics::PixelFormat(3, 8, 8, 8, 0, 16, 8, 0, 0));
	for (int y = 0; y < h; y++) {
		byte *o = (byte *)rgb.getBasePtr(0, y);
		for (int x = 0; x < w; x++, o += 3) {
			const byte *c = palette + s[y * pitch + x] * 3;
			// The order of the bytes is that of the format.
			o[0] = c[2];
			o[1] = c[1];
			o[2] = c[0];
		}
	}
	Common::DumpFile out;
	const bool ok = out.open(Common::Path(_out + name + ".png", Common::Path::kNativeSeparator)) && Image::writePNG(out, rgb);
	rgb.free();
	log((ok ? "shot " : "FAILED shot ") + name + Common::String::format(" %dx%d", w, h));
}

uint32 DosTest::callNow(const Common::Array<Common::String> &s) {
	Host::CPU &cpu = _d.cpu();
	uint32 f = 0;
	if (!address(s[1], f, 4))
		return 0;
	// What is asked for may take long, and commands go on meanwhile.
	const bool asked = _turn;
	_turn = false;
	const Host::CPU::State state = cpu.save();
	const uint32 flags = cpu.flags();
	if (!cpu.interruptsOn())
		log("interrupts are off: " + cpu.describe());
	static const int registers[] = { Host::CPU::kEAX, Host::CPU::kEDX, Host::CPU::kEBX, Host::CPU::kECX };
	for (int i = 0; i < 4; i++)
		cpu._r[registers[i]] = strtoul(s[2 + i].c_str(), nullptr, 16);
	_calling = !asked;
	cpu.callFunction(f);
	_calling = false;
	const uint32 result = cpu._r[Host::CPU::kEAX];
	cpu.restore(state);
	cpu.setFlags(flags);
	return result;
}

static Common::Array<Common::String> words(const Common::String &line) {
	Common::StringTokenizer t(line);
	Common::Array<Common::String> s;
	while (!t.empty())
		s.push_back(t.nextToken());
	while (s.size() < 8)
		s.push_back("");
	return s;
}

void DosTest::loopTurn() {
	if (!_armed || _asks.empty())
		return;
	_armed = false;
	// What has no "ask" belongs to the one before.
	do {
		const Common::String line = _asks.remove_at(0);
		const Common::Array<Common::String> s = words(line);
		if (s[0] != "ask") {
			_turn = true;
			execute(line.substr(3));
			_turn = false;
			continue;
		}
		uint32 f = 0;
		if (!address(s[1], f, 4)) {
			// Counted as ended, so that status does not wait for it forever.
			_done++;
			log("FAILED " + line + ": no function there");
			continue;
		}
		_turn = true;
		const uint32 result = callNow(s);
		_turn = false;
		_done++;
		log(Common::String::format("%s = %x", line.c_str(), result));
	} while (!_asks.empty() && !_asks[0].hasPrefix("ask"));
}

void DosTest::answer(uint32 function) {
	for (Answer &a : _answers) {
		if (a.function != function)
			continue;
		_answered++;
		_lastAnswer = function;
		log(Common::String::format("answer %x: %x", function, a.value));
		if (a.value == 0xffffffff)
			_d.callOriginal(function);
		else
			_d.cpu().write8(Host::Dos::kProgram + a.address, a.value);
		return;
	}
}

void DosTest::hook() {
	if (_hooked)
		return;
	_hooked = true;
	s_test = this;
	_d.replace(kWaitForInput, "wait for input", loopHook);
	_d.replace(kWaitForRegion, "wait for a region", regionHook);
	_d.replace(kNothing, "handler", handlerHook);
	_d.cpu().write32(Host::Dos::kProgram + kNothing + 15, Host::Dos::kProgram + kNothing);
}

void DosTest::movieFrame() {
	_movieFrames++;
	int pitch = 0;
	const byte *s = _frames ? _d.screen(pitch) : nullptr;
	if (!s)
		return;
	byte palette[768];
	_d.palette(palette);
	const int w = _d.videoMode()->w, h = _d.videoMode()->h;
	Common::Array<byte> rgb(w * h * 3);
	byte *o = rgb.data();
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++, o += 3)
			memcpy(o, palette + s[y * pitch + x] * 3, 3);
	Common::MemoryReadStream stream(rgb.data(), rgb.size());
	log("frame " + Common::computeStreamMD5AsString(stream));
}

void DosTest::service() {
	while (!_calling && (_remote || !_lines.empty()) && (int32)(_d.pc().now() - _wake) >= 0 && !_d.cpu().hasQuit()) {
		switch (_step) {
		case kButtonUp:
			_d.setButton(_arg, false);
			break;
		case kKeyUp:
			_d.pc().pushKey(_arg, false);
			break;
		case kUntil:
			if (_d.cpu().read32(_address) != _value && (int32)(_d.pc().now() - _end) < 0) {
				_wake = _d.pc().now() + 5;
				return;
			}
			if (_d.cpu().read32(_address) != _value)
				log("until: never");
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
			_d.pc().stopTime(since);
			_wake = _d.pc().now();
			_lines.push_back(text);
		}
		if (_line >= _lines.size()) {
			_lines.clear();
			return;
		}
		execute(_lines[_line++]);
	}
}

void DosTest::execute(const Common::String &line) {
	const Common::Array<Common::String> s = words(line);
	const Common::String &c = s[0];
	const int x = atoi(s[1].c_str()), y = atoi(s[2].c_str());
	const uint32 now = _d.pc().now();
	uint32 a = 0;
	if (c == "wait") {
		_wake = now + x;
	} else if (c == "move") {
		_d.moveMouse(x, y);
	} else if (c == "at") {
		_d.moveMouse(x - (int16)_d.cpu().read16(_cursor), y - (int16)_d.cpu().read16(_cursor + 2));
		_wake = now + 100;
	} else if (c == "mouse") {
		_d.setMouse(x, y);
	} else if (c == "click" || c == "rclick") {
		_arg = c == "click" ? 0 : 1;
		_d.setButton(_arg, true);
		_step = kButtonUp;
		_wake = now + (x ? x : 120);
	} else if (c == "down" || c == "up") {
		_d.setButton(x, c == "down");
	} else if (c == "key" || c == "hold") {
		_arg = Host::pcScanCodeOfWindows(strtol(s[1].c_str(), nullptr, 16));
		_d.pc().pushKey(_arg, true);
		_step = kKeyUp;
		_wake = now + (c == "key" ? 80 : y);
	} else if (c == "shot") {
		shot(s[1]);
	} else if (c == "dump") {
		const uint32 n = strtoul(s[3].c_str(), nullptr, 16);
		Common::DumpFile out;
		if (address(s[2], a, n) && out.open(Common::Path(_out + s[1] + ".bin", Common::Path::kNativeSeparator)))
			out.write(_d.cpu().pointer(a, n), n);
		else
			log("FAILED dump " + s[1]);
	} else if (c == "peek") {
		if (address(s[1], a, 4))
			log(Common::String::format("peek %s = %08x", s[1].c_str(), _d.cpu().read32(a)));
	} else if (c == "poke") {
		const uint32 v = strtoul(s[2].c_str(), nullptr, 16);
		if (address(s[1], a, 4)) {
			if (s[3] == "1")
				_d.cpu().write8(a, v);
			else if (s[3] == "2")
				_d.cpu().write16(a, v);
			else
				_d.cpu().write32(a, v);
		}
	} else if (c == "until") {
		_value = strtoul(s[2].c_str(), nullptr, 16);
		if (address(s[1], _address, 4)) {
			_step = kUntil;
			_end = now + (s[3].empty() ? 60000 : atoi(s[3].c_str()));
		}
	} else if (c == "read") {
		const uint32 n = strtoul(s[2].c_str(), nullptr, 16);
		Common::String text;
		if (address(s[1], a, n))
			for (uint32 i = 0; i < n; i++)
				text += Common::String::format("%02x", _d.cpu().read8(a + i));
		puts(text.c_str());
	} else if (c == "call") {
		if (!address(s[1], a, 4))
			puts("FAILED no function there");
		else
			puts(Common::String::format("result %x", callNow(s)).c_str());
	} else if (c == "ask") {
		hook();
		_asks.push_back(line);
		_asked++;
	} else if (c == "do") {
		_asks.push_back(line);
	} else if (c == "answer") {
		hook();
		Answer n;
		n.function = strtoul(s[1].c_str(), nullptr, 16);
		n.value = strtoul(s[2].c_str(), nullptr, 16);
		n.address = strtoul(s[3].c_str(), nullptr, 16);
		bool known = false;
		for (Answer &o : _answers) {
			if (o.function == n.function) {
				o = n;
				known = true;
			}
		}
		if (!known) {
			_answers.push_back(n);
			_d.replace(n.function, "answer", answerHook);
		}
	} else if (c == "stack") {
		// Where the program is, and what may be return addresses.
		Common::String text = Common::String::format("stack %x flags %x irq %s", _d.cpu()._eip - Host::Dos::kProgram, _d.cpu().flags(), _d.pc().describe().c_str());
		const uint32 sp = _d.cpu()._r[Host::CPU::kESP];
		for (uint32 i = 0; i < 800 && text.size() < 400; i++) {
			if (!address(Common::String::format("l%x", sp + 2 * i), a, 4))
				break;
			const uint32 v = _d.cpu().read32(a) - Host::Dos::kProgram;
			if (v >= 0x10000 && v < 0x90000 && _d.cpu().read8(v + Host::Dos::kProgram - 5) == 0xe8)
				text += Common::String::format(" %x", v);
		}
		puts(text.c_str());
	} else if (c == "status") {
		puts(Common::String::format("calls %u done %u frames %u answers %u last %x quit %d turns %u waits %u", _asked, _done, _movieFrames, _answered, _lastAnswer, _d.cpu().hasQuit() ? 1 : 0, _turns, _waits).c_str());
	} else if (c == "frames") {
		// What is on the screen before each picture of a movie.
		_frames = x != 0;
	} else if (c == "check") {
		_d.checkReplaced(x != 0);
	} else if (c == "stats") {
		log(Common::String::format("stats: %u blocks of sound, %u bytes of MIDI, %u million instructions, real %u ms, mouse %d %d", _d.pc()._blocks, _d.pc()._midiBytes,
			(uint32)(_d.cpu().count() / 1000000), g_system->getMillis(), _d.mouse().x, _d.mouse().y));
	} else if (c == "profile") {
		// The first time it begins, the second time it ends.
		if (_d.cpu()._profile)
			log("profile" + _d.cpu().stopProfile());
		else
			_d.cpu()._profile = new Host::CPU::Profile();
	} else if (c == "state") {
		log(_d.cpu().describe());
	} else if (c == "speed") {
		_d.pc().setSpeed(x);
		_wake = _d.pc().now();
	} else if (c == "remote") {
		_remote = true;
	} else if (c == "log") {
		log(line);
	} else if (c == "quit") {
		log("quit");
		_d.cpu().quit();
	} else {
		log("what? " + line);
	}
}

} // End of namespace TexMurphy
