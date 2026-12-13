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
#include "common/system.h"
#include "common/tokenizer.h"
#include "image/png.h"

#include "riana/movie.h"
#include "riana/riana.h"
#include "riana/test_script.h"

namespace Riana {

TestScript::TestScript(RianaEngine *vm) : _vm(vm), _line(0), _started(0), _waiting(false), _release(false) {
	_playerOnly = ConfMan.getBool("riana_test_player");
	if (ConfMan.hasKey("riana_test_out"))
		_outDir = ConfMan.get("riana_test_out") + "/";
	_log.open(Common::Path(_outDir + "state.log", Common::Path::kNativeSeparator));
}

void TestScript::log(const Common::String &text) {
	if (_log.isOpen()) {
		_log.writeString(text + "\n");
		_log.flush();
	}
}

void TestScript::fail(const Common::String &text) {
	log(Common::String::format("FAILED line %u: %s (in %s)", _line + 1, text.c_str(), _vm->sceneName().c_str()));
}

bool TestScript::load() {
	Common::File file;
	if (!file.open(Common::FSNode(ConfMan.getPath("riana_test")))) {
		log("FAILED cannot open the script");
		return false;
	}
	while (!file.eos())
		_lines.push_back(file.readLine());
	return true;
}

void TestScript::screenshot(const Common::String &name) {
	Common::DumpFile out;
	bool ok = out.open(Common::Path(_outDir + name + ".png", Common::Path::kNativeSeparator));
	if (ok)
		ok = Image::writePNG(out, _vm->compose());
	log((ok ? "screenshot " : "FAILED screenshot ") + name);
}

static Common::String describeMessage(const Message &m) {
	Common::String s = Common::String::format("%s %s:%s", codeText(m.msg).c_str(), codeText(m.toType).c_str(), codeText(m.toId).c_str());
	if (m.when)
		s += Common::String::format(" +%d", m.when);
	if (m.hasSpec)
		s += " " + m.spec.name;
	return s;
}

void TestScript::state() {
	log(Common::String::format("state: scene %s, disc %d, emotions %d %d, cursor %s", _vm->sceneName().c_str(), _vm->disc() + 1,
		_vm->_emo[0], _vm->_emo[1], _vm->cursorProp() ? codeText(_vm->cursorProp()->_id).c_str() : "none"));
	for (const Prop *p : _vm->props()) {
		Common::String s = "  " + p->describe();
		s += Common::String::format(" (%d,%d)-(%d,%d)", p->_rect.left, p->_rect.top, p->_rect.right, p->_rect.bottom);
		if (p->isSprite())
			s += Common::String::format("%s cel %d", ((const Sprite *)p)->visible() ? " vis" : "", ((const Sprite *)p)->shownCel());
		if (p->_persist)
			s += p->_tempPersist ? " temp" : " pers";
		if (p->_clickOff)
			s += " clickoff";
		if (p->_killed)
			s += " killed";
		if (!p->_active)
			s += " inactive";
		if (p->_cls == MKTAG('Q', 'M', 'O', 'V')) {
			s += " " + ((const MovieProp *)p)->file();
			if (((const MovieProp *)p)->playing())
				s += " playing";
		}
		for (const Message &m : p->_triggers)
			if (m.from == MKTAG('M', 'S', 'D', 'N'))
				s += " click";
		for (const Condition &c : p->conditions()) {
			s += " [";
			for (const Token &t : c.tokens)
				s += codeText(t.op) + (t.t1 ? "! " : " ");
			s += "]";
		}
		log(s);
	}
	for (const Message &m : _vm->queue())
		log("  queued " + describeMessage(m));
}

bool TestScript::clickProp(Prop *p) {
	// The solid point nearest the middle.
	const Common::Rect r = p->_rect;
	Common::Point best;
	int bestDistance = -1;
	for (int y = MAX<int>(r.top, 0); y < MIN<int>(r.bottom, 480); y++) {
		for (int x = MAX<int>(r.left, 0); x < MIN<int>(r.right, 640); x++) {
			const int dx = x - (r.left + r.right) / 2, dy = y - (r.top + r.bottom) / 2, d = dx * dx + dy * dy;
			if ((bestDistance < 0 || d < bestDistance) && p->hit(Common::Point(x, y))) {
				best = Common::Point(x, y);
				bestDistance = d;
			}
		}
	}
	if (bestDistance < 0)
		return false;
	_vm->setMouse(best);
	_vm->click(true);
	_release = true;
	return true;
}

bool TestScript::step() {
	if (_release) {
		_release = false;
		_vm->click(false);
		return true;
	}
	while (_line < _lines.size()) {
		Common::StringArray args;
		Common::StringTokenizer tokens(_lines[_line], " \t\r");
		while (!tokens.empty())
			args.push_back(tokens.nextToken());
		if (!args.empty() && !args[0].empty() && !args[0].hasPrefix("#")) {
			if (!_waiting)
				_started = _vm->ticks();
			_waiting = !command(args, _lines[_line]);
			if (_waiting)
				return true;
		}
		_line++;
		if (_release)
			return true;
	}
	log(Common::String::format("end of script in %s at %u", _vm->sceneName().c_str(), _vm->ticks()));
	return false;
}

bool TestScript::command(const Common::StringArray &args, const Common::String &line) {
	const Common::String &c = args[0];
	const Common::String a = args.size() > 1 ? args[1] : "";
	const int n = atoi(a.c_str());
	const uint32 waited = _vm->ticks() - _started;
	if (_playerOnly && (c == "fast" || c == "goto" || c == "post" || c == "save" || c == "load")) {
		log("REFUSED line " + Common::String::format("%u", _line + 1) + ": " + line);
		return true;
	}
	if (c == "fast") {
		_vm->setFast(a == "on");
		_started = _vm->ticks();
	} else if (c == "trace") {
		_vm->setTrace(a == "on");
	} else if (c == "wait") {
		return waited >= (uint32)n;
	} else if (c == "settle") {
		if (waited < 3 || _vm->busy()) {
			if (waited < (uint32)(n ? n : 36000))
				return false;
			fail("not settled");
			state();
		}
	} else if (c == "scene") {
		if (!_vm->sceneName().equalsIgnoreCase(a) || waited < 2) {
			if (waited < (uint32)(args.size() > 2 ? atoi(args[2].c_str()) : 18000))
				return false;
			fail("no scene " + a);
			state();
			_line = _lines.size();
		}
	} else if (c == "expect") {
		if (!_vm->sceneName().equalsIgnoreCase(a))
			fail("expected " + a);
	} else if (c == "click" && args.size() > 2) {
		_vm->setMouse(Common::Point(n, atoi(args[2].c_str())));
		_vm->click(true);
		_release = true;
	} else if (c == "move" && args.size() > 2) {
		_vm->setMouse(Common::Point(n, atoi(args[2].c_str())));
	} else if (c == "clickid" || c == "clicknum") {
		const Common::String lot = args.size() > 2 ? args[2] : _vm->lotName();
		for (Prop *p : _vm->props()) {
			if (c == "clickid" ? codeText(p->_id) != a : (p->_uniqueNum != n || !p->_uniqueLot.equalsIgnoreCase(lot)))
				continue;
			if (clickProp(p))
				return true;
		}
		fail("nothing to click: " + a);
	} else if (c == "space") {
		_vm->skip();
	} else if (c == "goto") {
		SceneSpec s;
		s.name = a;
		_vm->goTo(s);
	} else if (c == "post" && args.size() > 2 && a.size() == 4 && args[2].size() == 4) {
		Message m;
		m.from = MKTAG('l', 'o', 't', 'p');
		m.msg = READ_BE_UINT32(a.c_str());
		m.toType = args[2] == "????" ? MKTAG('A', 'L', 'L', ' ') : MKTAG('P', 'R', 'O', 'P');
		m.toId = READ_BE_UINT32(args[2].c_str());
		m.arg = args.size() > 3 ? atoi(args[3].c_str()) : 0;
		_vm->post(m);
	} else if (c == "shot") {
		screenshot(a);
	} else if (c == "state") {
		state();
	} else if (c == "slot") {
		_vm->_testSlot = n;
	} else if (c == "save") {
		if (!_vm->canSaveGameStateCurrently() || _vm->saveGameState(n, "test").getCode() != Common::kNoError)
			fail("save");
	} else if (c == "load") {
		if (_vm->loadGameState(n).getCode() != Common::kNoError)
			fail("load");
	} else if (c == "echo") {
		log(line);
	} else {
		fail("unknown: " + line);
	}
	return true;
}

} // End of namespace Riana
