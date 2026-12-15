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


#include "common/config-manager.h"
#include "common/fs.h"
#include "common/events.h"
#include "common/md5.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/tokenizer.h"
#include "graphics/paletteman.h"
#include "image/png.h"

#include "hell/cutscene.h"
#include "hell/hell.h"
#include "hell/machine.h"
#include "hell/test_script.h"

namespace Hell {

TestScript::TestScript(HellEngine *engine) : _engine(engine), _frameLog(false), _hold(false) {
	if (ConfMan.hasKey("hell_test_out"))
		_outDir = ConfMan.get("hell_test_out") + "/";
	_log.open(Common::Path(_outDir + "state.log", Common::Path::kNativeSeparator), true);
}

void TestScript::log(const Common::String &text) {
	if (_log.isOpen()) {
		_log.writeString(text + "\n");
		_log.flush();
	}
}

void TestScript::screenshot(const Common::String &name) {
	byte palette[256 * 3];
	g_system->getPaletteManager()->grabPalette(palette, 0, 256);
	Common::DumpFile out;
	bool ok = out.open(Common::Path(_outDir + name + ".png", Common::Path::kNativeSeparator), true);
	if (ok)
		ok = Image::writePNG(out, *_engine->screen(), palette);
	log((ok ? "screenshot " : "FAILED screenshot ") + name);
}

void TestScript::onFrame(const Common::String &script, const Common::String &flic, uint frame) {
	if (_frameLog) {
		byte palette[256 * 3];
		g_system->getPaletteManager()->grabPalette(palette, 0, 256);
		const Graphics::Surface *screen = _engine->screen();
		Common::MemoryReadStream pixels((const byte *)screen->getPixels(), screen->pitch * screen->h);
		Common::MemoryReadStream colors(palette, sizeof(palette));
		log(Common::String::format("frame %s %s %u %s %s", script.c_str(), flic.c_str(), frame,
			Common::computeStreamMD5AsString(pixels).c_str(), Common::computeStreamMD5AsString(colors).c_str()));
	}
	for (const Shot &shot : _shots)
		if (shot.frame == frame && shot.flic.equalsIgnoreCase(flic))
			screenshot(Common::String::format("%s-%s-%u", script.c_str(), flic.c_str(), frame));
}

void TestScript::play(Cutscene &cutscene, const Common::String &name) {
	const uint32 start = _engine->ticks();
	log("begin " + name);
	if (!cutscene.play(name))
		log("FAILED no script " + name);
	log(Common::String::format("end %s %u ticks", name.c_str(), _engine->ticks() - start));
}

bool TestScript::machineCommand(const Common::Array<Common::String> &args) {
	Machine &m = *_engine->machine();
	const Common::String &c = args[0];
	if (c == "run" && args.size() > 1) {
		// Machine time, not limited to real time. "real" follows the clock, for sound recordings.
		const bool real = args.size() > 2 && args[2] == "real";
		const uint32 begin = g_system->getMillis();
		const uint32 length = atoi(args[1].c_str());
		for (uint32 t = 0; t < length && !m.ended() && !_engine->shouldQuit(); t += 10) {
			m.advance(10000);
			if (t % 100 == 0) {
				Common::Event event;
				while (g_system->getEventManager()->pollEvent(event))
					;
			}
			while (real && g_system->getMillis() - begin < t)
				g_system->delayMillis(2);
		}
		log(Common::String::format("run %u: %u ms of machine time in %u ms%s", length, (uint32)(m.microseconds() / 1000),
			g_system->getMillis() - begin, m.ended() ? ", ended" : ""));
	} else if (c == "key" && args.size() > 1) {
		const uint16 code = args[1].size() == 1 ? HellEngine::scancode((Common::KeyCode)args[1][0]) :
			(uint16)strtol(args[1].c_str(), nullptr, 16);
		m.key(code & 0x7f, true, (code & 0x100) != 0);
		m.advance(60000);
		m.key(code & 0x7f, false, (code & 0x100) != 0);
		m.advance(60000);
	} else if ((c == "down" || c == "up") && args.size() > 1) {
		const uint16 code = (uint16)strtol(args[1].c_str(), nullptr, 16);
		m.key(code & 0x7f, c == "down", (code & 0x100) != 0);
		m.advance(60000);
	} else if (c == "press" || c == "release") {
		m.mouseButton(args.size() > 1 ? atoi(args[1].c_str()) : 0, c == "press");
		m.advance(120000);
	} else if (c == "move" && args.size() > 2) {
		m.mouseMove(atoi(args[1].c_str()), atoi(args[2].c_str()));
		m.advance(50000);
	} else if (c == "at" && args.size() > 2) {
		m.mouseTo(atoi(args[1].c_str()), atoi(args[2].c_str()));
		m.advance(50000);
	} else if (c == "click") {
		const int button = args.size() > 1 ? atoi(args[1].c_str()) : 0;
		m.mouseButton(button, true);
		m.advance(120000);
		m.mouseButton(button, false);
		m.advance(120000);
	} else if (c == "snap" && args.size() > 1) {
		_engine->showMachine();
		screenshot(args[1]);
	} else if (c == "mouse") {
		log(m.describeMouse());
	} else if (c == "regs") {
		log(m.describe());
	} else if (c == "console") {
		log(m.console());
	} else if (c == "mem" && args.size() > 3) {
		const uint32 a = Cpu::linear(strtol(args[1].c_str(), nullptr, 16), strtol(args[2].c_str(), nullptr, 16));
		Common::String text = "mem " + args[1] + ":" + args[2];
		for (int i = 0; i < atoi(args[3].c_str()); i++)
			text += Common::String::format(" %02x", m.cpu().rd8(a + i));
		log(text);
	} else {
		return false;
	}
	return true;
}

bool TestScript::readLines(Common::Array<Common::String> &lines) const {
	Common::File file;
	if (!file.open(Common::FSNode(ConfMan.getPath("hell_test"))))
		return false;
	lines.clear();
	while (!file.eos()) {
		Common::String line = file.readLine();
		if (file.eos() && line.empty())
			break;
		lines.push_back(line);
	}
	return true;
}

void TestScript::idle(uint32 &last, uint32 &shown) {
	// Between commands the game runs in real time, as without a script.
	Common::Event event;
	while (g_system->getEventManager()->pollEvent(event))
		;
	const uint32 now = g_system->getMillis();
	uint32 passed = now - last;
	last = now;
	if (passed > 100)
		passed = 100;
	Machine *m = _engine->machine();
	if (m && !m->ended() && passed && !_hold)
		m->advance(passed * 1000);
	if (m && now - shown >= 16) {
		shown = now;
		_engine->showMachine();
	}
	if (g_system->getMillis() == now)
		g_system->delayMillis(2);
}

void TestScript::run(Cutscene &cutscene) {
	// hell_test_player: only what a player can do (keys, mouse, waiting) and reading are allowed.
	// hell_test_follow: the game keeps running at the end of the script and runs lines added to it later.
	const bool player = ConfMan.hasKey("hell_test_player") && ConfMan.getBool("hell_test_player");
	const bool follow = ConfMan.hasKey("hell_test_follow") && ConfMan.getBool("hell_test_follow");
	if (player)
		log("player mode: cutscene jumps and fast waits are off");
	if (!ConfMan.hasKey("hell_test") || !Common::FSNode(ConfMan.getPath("hell_test")).exists()) {
		log("FAILED cannot open the script");
		return;
	}
	Common::Array<Common::String> lines;
	if (!readLines(lines)) {
		log("FAILED cannot open the script");
		return;
	}
	uint done = 0;
	uint32 last = g_system->getMillis(), shown = 0, checked = last;
	bool ended = false;
	while (!_engine->shouldQuit()) {
		if (done >= lines.size()) {
			if (!follow || (_engine->machine() && _engine->machine()->ended()))
				break;
			idle(last, shown);
			if (g_system->getMillis() - checked >= 200) {
				checked = g_system->getMillis();
				// The script may be in the middle of a write; keep the lines read before.
				Common::Array<Common::String> newer;
				if (readLines(newer))
					lines = newer;
			}
			continue;
		}
		const Common::String line = lines[done++];
		Common::Array<Common::String> args;
		Common::StringTokenizer tokens(line, " \t\r");
		while (!tokens.empty())
			args.push_back(tokens.nextToken());
		if (args.empty() || args[0].empty() || args[0].hasPrefix("#"))
			continue;
		if (follow)
			log("> " + line);

		if (player && (args[0] == "play" || args[0] == "playall" || args[0] == "fast")) {
			log("refused in player mode: " + line);
		} else if (args[0] == "quit") {
			ended = true;
			break;
		} else if (args[0] == "fast" && args.size() > 1) {
			_engine->setFast(args[1] == "on");
		} else if (args[0] == "hold" && args.size() > 1) {
			_hold = args[1] == "on";
		} else if (args[0] == "framelog" && args.size() > 1) {
			_frameLog = args[1] == "on";
		} else if (args[0] == "shot" && args.size() > 2) {
			Shot shot;
			shot.flic = args[1];
			shot.frame = atoi(args[2].c_str());
			_shots.push_back(shot);
		} else if (args[0] == "start") {
			if (!_engine->startGame())
				log("FAILED start");
		} else if (args[0] == "trace" && args.size() > 1 && _engine->machine()) {
			_engine->machine()->setTrace(args[1] == "on");
		} else if (_engine->machine() && machineCommand(args)) {
			last = g_system->getMillis();
			continue;
		} else if (args[0] == "play" && args.size() > 1) {
			play(cutscene, args[1]);
		} else if (args[0] == "playall") {
			for (const Library::Entry &entry : cutscene.scripts().entries())
				play(cutscene, entry.name);
		} else {
			log("FAILED line '" + line + "'");
		}
		last = g_system->getMillis();
	}
	log(ended ? "quit" : "end of script");
}

} // End of namespace Hell
