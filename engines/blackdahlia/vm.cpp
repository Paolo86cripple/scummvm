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

/*
 * Interpreter for compiled AGES 2.50 scripts (.AEX).
 *
 * Opcode semantics were recovered from the handler table of bd_win.exe
 * (60 handlers, dispatched with message codes 0/3/4/5/6) and from the
 * structure of the 244 shipped scripts.
 */

#include "common/debug.h"
#include "common/events.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "graphics/cursorman.h"

#include "blackdahlia/blackdahlia.h"

namespace BlackDahlia {

bool BlackDahliaEngine::loadScript(const Common::String &file) {
	Common::String name = file;
	if (!name.hasSuffixIgnoreCase(".aex"))
		name += ".aex";
	Common::SeekableReadStream *s = openFile(name);
	if (!s)
		return false;
	AexScript *script = new AexScript();
	if (!script->load(s, name)) {
		delete s;
		delete script;
		return false;
	}
	delete s;
	_brightness = 100;
	if (_script && !_restoring) {
		Common::String prev = _script->name();
		if (prev.hasSuffixIgnoreCase(".aex"))
			prev = Common::String(prev.c_str(), prev.size() - 4);
		_prevScript = prev;
	}
	delete _script;
	_script = script;
	_scriptFile = name;
	_bgThread = false; // a script's threads end with it
	_hudUsed = false;
	// bd_win 0x403fd0: DISKGEOG.DEF picks the world map (num % 100) for this area
	if (int g = geogNumber(name))
		_mapNum = g % 100;
	debugC(1, kDebugScript, "Script %s loaded (previous: %s)", name.c_str(), _prevScript.c_str());
	return true;
}

void BlackDahliaEngine::markPlayed(const Common::String &name) {
	if (!name.empty())
		_played[name] = true;
}

bool BlackDahliaEngine::hasPlayed(const Common::String &name) const {
	return _played.contains(name) && _played[name];
}

void BlackDahliaEngine::parseScene(uint16 pc, Scene &scene) {
	Instr in;
	scene = Scene();
	scene.pc = pc;
	if (!_script->decode(pc, in) || in.op > 4) {
		warning("No scene at %04x in %s", pc, _script->name().c_str());
		return;
	}
	scene.type = in.op;
	scene.name = _script->argStr(in.args[0], 0);
	scene.file = _script->argStr(in.args[0], 1);
	if (scene.type == kSceneGroup)
		scene.file.clear(); // the "file" slot holds the compiler banner
	if (scene.type == kSceneCloseup && in.args.size() > 1)
		scene.text = _script->argStr(in.args[1]);
	scene.body = in.body;
	scene.end = in.end;

	uint32 p = in.body;
	while (p && p < scene.end) {
		Instr e;
		if (!_script->decode(p, e))
			break;
		if (e.op == 56 || e.op <= 5)
			break;
		Element el;
		el.op = e.op;
		el.pc = p;
		el.body = e.body;
		el.end = e.end;
		if (!e.args.empty() && e.args[0].kind == kArgStr)
			el.name = _script->argStr(e.args[0]);
		switch (e.op) {
		case 7:  // MENU name, text, id
			el.text = _script->argStr(e.args[1]);
			break;
		case 9: { // HOTSPOT name, b, b, row, col, height, width, cursor, key, text
			int16 row = (int16)e.args[3].a;
			int16 col = (int16)e.args[4].a;
			int16 h = (int16)e.args[5].a;
			int16 w = (int16)e.args[6].a;
			el.rect = Common::Rect(col, row, col + w, row + h);
			el.cursor = e.args[7].a;
			el.key = e.args[8].a;
			el.text = _script->argStr(e.args[9]);
			break;
		}
		case 10: // KEY code, b: runs when that key is pressed (every script
			// uses Escape 27 or the toolkit codes 276/277; never an item)
			el.key = e.args[0].a;
			break;
		default:
			break;
		}
		scene.elems.push_back(el);
		p = e.end ? e.end : e.next;
	}
	debugC(2, kDebugScript, "Scene '%s' type %d file '%s': %d elements", scene.name.c_str(), scene.type, scene.file.c_str(), scene.elems.size());
}

int BlackDahliaEngine::argValue(const Arg &arg) {
	switch (arg.kind) {
	case kArgValue:
		if (arg.tag == 1)
			return (int16)arg.a;
		if (arg.tag == 0)
			return evalExpr(arg.a) ? 1 : 0;
		return 0;
	case kArgWord:
		return (int16)arg.a;
	case kArgByte:
		return arg.a;
	default:
		return 0;
	}
}

Common::String BlackDahliaEngine::argString(const Arg &arg) {
	if (arg.kind == kArgValue) {
		if (arg.tag == 2)
			return _script->str(arg.a);
		return Common::String::format("%d", argValue(arg));
	}
	return _script->argStr(arg);
}

bool BlackDahliaEngine::evalCond(const Arg &arg) {
	if (arg.kind != kArgValue)
		return argValue(arg) != 0;
	switch (arg.tag) {
	case 0:
		return evalExpr(arg.a);
	case 1:
		return flag((int16)arg.a) != 0;
	case 2:
		return hasPlayed(_script->str(arg.a));
	default:
		return false;
	}
}

bool BlackDahliaEngine::evalExpr(uint16 pc) {
	Instr in;
	if (!_script->decode(pc, in))
		return false;
	switch (in.op) {
	case 51: { // binary: a (0 = AND, 1 = OR) b
		bool a = evalCond(in.args[0]);
		bool b = evalCond(in.args[2]);
		return in.args[1].a ? (a || b) : (a && b);
	}
	case 52: // NOT
		return !evalCond(in.args[0]);
	case 53: // menu has choices
		return menuHasChoices(in.args[0].a);
	case 54: { // previous script
		Common::String n = _script->argStr(in.args[0]);
		if (n.hasSuffixIgnoreCase(".aex"))
			n = Common::String(n.c_str(), n.size() - 4);
		return n.equalsIgnoreCase(_prevScript);
	}
	case 55: { // compare entered text
		Common::String t = _script->argStr(in.args[0]);
		Common::String e = _enteredText;
		t.trim();
		e.trim();
		return t.equalsIgnoreCase(e);
	}
	default:
		warning("evalExpr: unhandled op %d at %04x", in.op, pc);
		return false;
	}
}

// The choices of a menu element: its CHOICE lines whose condition holds.
// Choices may sit inside IF / ELSEIF / ELSE blocks (C03B "Show him Ernie's
// photo" only with the photo, flag 106), which are followed like the script
// runs them: a true IF enters its body, whose END jumps past the chain.
void BlackDahliaEngine::menuChoices(const Element &m, Common::StringArray *texts, Common::Array<uint16> *bodies) {
	uint32 p = m.body;
	int guard = 0;
	while (p && p < m.end && ++guard < 1000) {
		Instr in;
		if (!_script->decode(p, in))
			break;
		if (in.op == 56) {
			if (!in.args[0].a)
				break;
			p = in.args[0].a;
		} else if (in.op == 13 || in.op == 14) {
			p = evalCond(in.args[0]) ? in.body : in.end;
		} else if (in.op == 15) {
			p = in.body;
		} else if (in.op == 22) {
			if (evalCond(in.args[0])) {
				if (texts)
					texts->push_back(_script->argStr(in.args[1]));
				if (bodies)
					bodies->push_back(in.body);
			}
			p = in.end ? in.end : in.next;
		} else {
			p = in.end ? in.end : in.next;
		}
	}
}

bool BlackDahliaEngine::menuHasChoices(int idx) {
	if (idx < 0 || idx >= (int)_scene.elems.size())
		return false;
	const Element &m = _scene.elems[idx];
	if (m.op != 7)
		return false;
	Common::Array<uint16> bodies;
	menuChoices(m, nullptr, &bodies);
	return !bodies.empty();
}

ExecResult BlackDahliaEngine::runMenu(int idx) {
	if (idx < 0 || idx >= (int)_scene.elems.size() || _scene.elems[idx].op != 7)
		return kExecDone;
	while (!shouldStop()) {
		const Element m = _scene.elems[idx];
		Common::StringArray texts;
		Common::Array<uint16> bodies;
		menuChoices(m, &texts, &bodies);
		if (texts.empty())
			return kExecDone;
		int choice = showMenu(texts, m.text, true);
		if (choice < 0)
			return kExecDone;
		ExecResult r = exec(bodies[choice]);
		if (r != kExecDone)
			return r;
		renderFrame();
	}
	return kExecQuit;
}

ExecResult BlackDahliaEngine::runElement(int idx) {
	if (idx < 0 || idx >= (int)_scene.elems.size())
		return kExecDone;
	const Element &el = _scene.elems[idx];
	debugC(1, kDebugScript, "Run element %d '%s' (op %d)", idx, el.name.c_str(), el.op);
	if (el.op == 7)
		return runMenu(idx);
	if (!el.body)
		return kExecDone;
	int key = el.key;
	_elemStack.push_back(idx);
	ExecResult r = exec(el.body);
	_elemStack.pop_back();
	// op 59 ends the thread of the element it names, e.g. a conversation's
	// hotspot ("ike") from inside one of its sub-menus: the menus close and
	// the scene goes back to idle
	if (r == kExecKill && (idx == _killElem || _elemStack.empty()))
		r = kExecDone;
	if (r == kExecDone && _phoneMode && el.op == 9 && key >= '0' && key <= '9') {
		_phoneDigits.push_back(key - '0');
		if (_phoneDigits.size() == 6) {
			static const int answers[3][6] = { { 2, 6, 7, 2, 5, 9 }, { 4, 2, 5, 6, 3, 7 }, { 2, 6, 7, 4, 0, 4 } };
			static const int alt[6] = { 2, 6, 7, 4, 0, 1 };
			const int *ans = answers[_phoneMode == 4 ? 0 : (_phoneMode == 16 ? 1 : 2)];
			bool good = true, isAlt = true;
			for (int i = 0; i < 6; i++) {
				good = good && _phoneDigits[i] == ans[i];
				isAlt = isAlt && _phoneDigits[i] == alt[i];
			}
			_phoneDigits.clear();
			if (!good && isAlt)
				_flags[301] = 1;
			r = runNamedHandler(good ? "good_call" : "bad_call");
		}
	}
	return r;
}

// bd_win 0x41176e "Run Exclusive Script": load a script on its own, run its
// start scene's INIT to the end (op26 999 / the end of the handler), then go
// back to the script that was running. The world map does this with
// wmap<cd>.aex after every trip (0x415d31), which keeps the per-trip counters.
void BlackDahliaEngine::runExclusiveScript(const Common::String &file) {
	Common::SeekableReadStream *s = openFile(file);
	if (!s) {
		debugC(1, kDebugScript, "Run Exclusive Script (%s): not found", file.c_str());
		return;
	}
	AexScript *script = new AexScript();
	if (!script->load(s, file)) {
		delete s;
		delete script;
		return;
	}
	delete s;
	debugC(1, kDebugScript, "Run Exclusive Script (%s)", file.c_str());
	AexScript *savedScript = _script;
	Scene savedScene = _scene;
	_script = script;
	parseScene(_script->startPc(), _scene);
	runHandler(6); // INIT
	_scene = savedScene;
	_script = savedScript;
	delete script;
}

// Run a thread started by op42 until its next op48 (which sets _bgResume /
// _bgWake) or its end; an op47 or the end of the handler ends the thread.
ExecResult BlackDahliaEngine::runBgThread(uint16 pc) {
	_bgThread = false;
	_bgResume = 0;
	const bool outerActive = _inActive;
	_inActive = false;
	_inBg = true;
	ExecResult r = exec(pc);
	_inBg = false;
	_inActive = outerActive;
	if (_bgResume && r == kExecDone)
		_bgThread = true;
	else
		debugC(1, kDebugScript, "Thread '%s' ended", _bgName.c_str());
	if (r == kExecReturn)
		r = kExecDone;
	return r;
}

ExecResult BlackDahliaEngine::runHandler(byte op) {
	for (uint i = 0; i < _scene.elems.size(); i++)
		if (_scene.elems[i].op == op)
			return runElement(i);
	return kExecDone;
}

ExecResult BlackDahliaEngine::runNamedHandler(const Common::String &name) {
	for (uint i = 0; i < _scene.elems.size(); i++)
		if (_scene.elems[i].op == 11 && _scene.elems[i].name.equalsIgnoreCase(name))
			return runElement(i);
	// a group scene has no use handlers of its own: its place's serve
	// (GAMETEXT use texts name only places, e.g. String "T03N2" while the
	// suitcase timer "329" runs over it)
	if (_scene.type == kSceneGroup) {
		for (uint i = 0; i < _placeScene.elems.size(); i++) {
			const Element &el = _placeScene.elems[i];
			if (el.op == 11 && el.body && el.name.equalsIgnoreCase(name)) {
				debugC(1, kDebugScript, "Run '%s' of place '%s'", el.name.c_str(), _placeScene.name.c_str());
				return exec(el.body);
			}
		}
	}
	return kExecDone;
}

ExecResult BlackDahliaEngine::useItem(int item) {
	(void)item; // the original runs the scene's use_inventory handler for every item
	for (uint i = 0; i < _scene.elems.size(); i++)
		if (_scene.elems[i].op == 11 && _scene.elems[i].name.hasPrefixIgnoreCase("use_inventory"))
			return runElement(i);
	playWav("noinv.wav", Common::String(), false);
	return kExecDone;
}

ExecResult BlackDahliaEngine::exec(uint16 startPc) {
	uint16 pc = startPc;
	int guard = 0;
	while (!shouldStop()) {
		Instr in;
		if (!_script->decode(pc, in)) {
			warning("exec: cannot decode at %04x", pc);
			return kExecDone;
		}
		if (_restoring)
			return kExecLoad;
		if (++guard > 100000) {
			warning("exec: runaway script at %04x", pc);
			return kExecDone;
		}
		bool stop = false;
		uint16 next = in.next;
		ExecResult r = execInstr(in, next, stop);
		if (r != kExecDone)
			return r;
		if (stop)
			return kExecDone;
		pc = next;
	}
	return kExecQuit;
}

void BlackDahliaEngine::setVar(const Common::String &name, const Instr &in) {
	if (name.empty())
		return;
	if (Common::isDigit(name[0])) {
		int n = atoi(name.c_str());
		_flags[n] = argValue(in.args[1]);
		debugC(2, kDebugScript, "flag %d = %d", n, _flags[n]);
		return;
	}
	int v1 = (in.args[1].kind == kArgValue && in.args[1].tag == 2) ? 0 : argValue(in.args[1]);
	int v2 = argValue(in.args[2]);
	_vars[name] = v1;
	debugC(2, kDebugScript, "var %s = %d %d", name.c_str(), v1, v2);

	if (name.equalsIgnoreCase("music")) {
		// bd_win 0x419177: a number sets the volume (percent); a string is a
		// command or the music to play, at the second value's volume (or full)
		if (in.args[1].kind == kArgValue && in.args[1].tag == 2) {
			Common::String m = _script->str(in.args[1].a);
			if (m.equalsIgnoreCase("pause")) {
				pauseMusic(true);
			} else if (m.equalsIgnoreCase("resume")) {
				pauseMusic(false);
			} else if (m.equalsIgnoreCase("stop")) {
				_musicName.clear();
				stopMusic();
			} else if (m.equalsIgnoreCase("fade")) {
				// the next movie fades the music out: after v1 seconds, over v2
				_musicFadeDelay = argValue(in.args[2]);
				_musicFadeTime = in.args.size() > 3 ? argValue(in.args[3]) : 0;
			} else if (m.equalsIgnoreCase("restore")) {
				_musicNoRestore = argValue(in.args[2]) == 0;
			} else {
				_musicName = m;
				if (!_music || !_musicFile.equalsIgnoreCase(m)) {
					_musicPaused = false;
					playMusic(m);
				}
				const int vol = argValue(in.args[2]);
				setMusicVolume(vol ? vol : 100);
			}
		} else {
			setMusicVolume(v1);
		}
	} else if (name.equalsIgnoreCase("NEXTNODE")) {
		_nextNodeY = v1;
		_nextNodeX = v2;
		_haveNextNode = true;
		// the third value is the compass heading at that spot (0x4a30e0/e4)
		_compassRefX = v2;
		_compassRefHeading = in.args.size() > 3 ? argValue(in.args[3]) : 0;
	} else if (name.equalsIgnoreCase("CENTERING")) {
		centerView(v2, v1);
	} else if (name.equalsIgnoreCase("toolbar")) {
		_toolbarMask = v1;
	} else if (name.equalsIgnoreCase("EXIT_SAVE")) {
		_exitSave = v1 != 0;
	} else if (name.equalsIgnoreCase("SHOW")) {
		// 0x41947c: hide (0) or show the mouse pointer
		_cursorHidden = v1 == 0;
		CursorMan.showMouse(!_cursorHidden);
	} else if (name.equalsIgnoreCase("drag")) {
		_dragLook = v1 != 0;
	} else if (name.equalsIgnoreCase("help")) {
		_helpTopic = v1;
	} else if (name.equalsIgnoreCase("cursor")) {
		_defaultCursor = v1;
		setCursor(v1);
	} else if (name.equalsIgnoreCase("NOTEBOOK")) {
		// bd_win 0x416491: append game text n to the notebook file
		Common::String t = loadNotebook();
		t += "\n\n";
		Common::String e = gameText(v1);
		for (uint i = 0; i < e.size(); i++)
			if (e[i] != '\r')
				t += e[i];
		t += "\n";
		saveNotebook(t);
	} else if (name.equalsIgnoreCase("subtitle")) {
		_subtitleDelay = v1 * 15;
	} else if (name.equalsIgnoreCase("page")) {
		_page = v1;
	} else if (name.equalsIgnoreCase("bright")) {
		_brightness = CLIP(v1, 0, 200);
	}
}

// bd_win 0x40dc94 / 0x40de88 ("CENTERING" row, column): turn the panorama
// to the given spot along a straight line the short way round, speeding up
// by 2 pixels a step to 14, cruising at 16 and slowing down again, before
// the script carries on (usually into a walking movie that starts there).
// The original steps once per pass of its display loop; 30 passes a second
// is assumed here.
void BlackDahliaEngine::centerView(int col, int row) {
	if (!_view.hasPano || !_pano.surf.getPixels())
		return;
	const int W = _pano.surf.w;
	row = CLIP<int>(row, 0, MAX(0, _pano.surf.h - kViewHeight));
	const int cx = (int)_view.panX, cy = (int)_view.panY;
	int tx = col;
	if (tx - cx > W / 2)
		tx -= W;
	else if (tx - cx < -W / 2)
		tx += W;
	const int n = MAX(ABS(tx - cx), ABS(row - cy));
	debugC(1, kDebugScript, "centre view on %d,%d from %d,%d", col, row, cx, cy);
	if (n == 0)
		return;
	Common::Array<int> steps;
	int sum = 0, last = 2;
	for (int st = 2; sum + st < n / 2; st += 2) {
		sum += st;
		steps.push_back(st);
		last = st;
		if (st == 14)
			break;
	}
	while (sum + 16 <= n - 56) {
		steps.push_back(16);
		sum += 16;
	}
	for (int st = last; st > 1; st -= 2) {
		if (st < n - sum) {
			steps.push_back(st);
			sum += st;
		}
	}
	// the rest goes in where it keeps the slow-down in order
	const int rest = n - sum;
	if (rest > 0) {
		uint at = steps.size();
		while (at > steps.size() / 2 && at > 0 && rest > steps[at - 1])
			at--;
		steps.insert_at(at, rest);
	}
	uint32 next = g_system->getMillis();
	int pos = 0;
	for (uint i = 0; i < steps.size() && !shouldStop(); i++) {
		pos += steps[i];
		const double t = (double)pos / n;
		double x = cx + (tx - cx) * t;
		while (x < 0)
			x += W;
		while (x >= W)
			x -= W;
		_view.panX = x;
		_view.panY = cy + (row - cy) * t;
		updatePanoAnim();
		renderFrame();
		next += 33;
		while (g_system->getMillis() < next && !shouldStop()) {
			pollEvents();
			g_system->delayMillis(5);
		}
	}
	_view.panX = col % W;
	_view.panY = row;
}

bool BlackDahliaEngine::delay(uint32 ms, bool interruptible) {
	uint32 end = g_system->getMillis() + ms;
	while (g_system->getMillis() < end && !shouldStop()) {
		if (pollEvents() && interruptible)
			return false;
		updatePanoAnim();
		renderFrame();
		g_system->delayMillis(10);
	}
	return true;
}

ExecResult BlackDahliaEngine::execInstr(const Instr &in, uint16 &next, bool &stop) {
	debugC(3, kDebugScript, "%04x L%d op%d", in.pc, in.line, in.op);
	switch (in.op) {
	case 13: // IF cond
	case 14: // ELSEIF cond
		next = evalCond(in.args[0]) ? in.body : in.end;
		break;
	case 15: // ELSE
		next = in.body;
		break;
	case 16: // SET var = a, b, c
		setVar(_script->argStr(in.args[0]), in);
		break;
	case 17: // disable element
	case 18: { // enable element
		uint idx = in.args[0].a;
		if (idx < _scene.elems.size())
			_scene.elems[idx].enabled = (in.op == 18);
		break;
	}
	case 19: { // set element cursor
		uint idx = in.args[0].a;
		if (idx < _scene.elems.size())
			_scene.elems[idx].cursor = in.args[1].a;
		break;
	}
	case 21: // GOTO scene
		_pendingPc = in.args[0].a;
		return kExecGoto;
	case 22: // menu choice (only executed through runMenu)
		next = in.end;
		break;
	case 24: // open menu
		return runMenu(in.args[0].a);
	case 25: // text entry
		_enteredText = textEntry(_script->argStr(in.args[0]));
		break;
	case 26: // do_function
		return doFunction((int16)in.args[0].a, in.args[1], in.args[2]);
	case 27: // show image / play movie / play voice
	case 28: {
		Common::String name = _script->argStr(in.args[0], 0);
		Common::String file = _script->argStr(in.args[0], 1);
		Common::String text = _script->argStr(in.args[1]);
		int b1 = in.args[2].a, b2 = in.args[3].a, b3 = in.args[4].a;
		int row = (int16)in.args[5].a, col = (int16)in.args[6].a;
		Common::String lower = file;
		lower.toLowercase();
		if ((lower.hasSuffix(".pcx") || lower.hasSuffix(".bbm")) && (row < 0 || col < 0)) {
			// negative position: absolute screen coordinates outside the view
			drawHud(file, -col, -row);
			renderFrame();
		} else if (lower.hasSuffix(".pcx") || lower.hasSuffix(".bbm")) {
			if (_page == 99 && _view.hasPano)
				drawIntoPanorama(file, row, col);
			else
				showCloseup(file, col, row, b1 != 0 && !row && !col);
			renderFrame();
		} else if (lower.hasSuffix(".wav")) {
			playWav(file, text, true);
		} else {
			bool keep = b2 || b3;
			int x = -1, y = -1;
			if (row || col) {
				Common::Point o = sceneOrigin();
				x = o.x + col;
				y = o.y + row;
			}
			_playClear = b1 == 0;
			playMovie(file, text, x, y, keep);
			_playClear = false;
		}
		markPlayed(name);
		break;
	}
	case 30: { // execute playlist entry
		Instr e;
		if (_script->decode(in.args[0].a, e)) {
			if (e.op == 5) {
				Common::String name = _script->argStr(e.args[0], 0);
				Common::String file = _script->argStr(e.args[0], 1);
				Common::String text = _script->argStr(e.args[1]);
				if (file.hasSuffixIgnoreCase(".wav")) {
					// a voice-over entry (e03 VO403B/C): spoken with its subtitle
					playWav(file, text, true);
				} else {
					_playClear = e.args.size() > 2 && e.args[2].a == 0;
					playMovie(file, text, -1, -1, false);
					_playClear = false;
				}
				markPlayed(name);
				renderFrame();
			} else {
				uint16 n2 = e.next;
				bool s2 = false;
				ExecResult r = execInstr(e, n2, s2);
				if (r != kExecDone)
					return r;
			}
		}
		break;
	}
	case 31: { // random choice group: op31 blocks ... op32
		Common::Array<uint16> bodies;
		uint32 p = in.pc;
		Instr b;
		while (_script->decode(p, b) && b.op == 31) {
			bodies.push_back(b.body);
			p = b.end;
		}
		if (b.op == 32)
			p = b.next;
		next = p;
		if (!bodies.empty()) {
			ExecResult r = exec(bodies[_rnd.getRandomNumber(bodies.size() - 1)]);
			if (r != kExecDone)
				return r;
		}
		break;
	}
	case 32:
		break;
	case 34: // fade out (0) / in (1) over arg1 retraces
		fadeScreen(in.args[0].a != 0, (int16)in.args[1].a);
		break;
	case 35: { // load script + scene
		_pendingScript = _script->argStr(in.args[0]);
		_pendingScene = _script->argStr(in.args[1]);
		return kExecLoad;
	}
	case 36: // preload sound
		_soundFiles[_script->argStr(in.args[0], 0)] = _script->argStr(in.args[0], 1);
		break;
	case 37: { // play sound: name, volume (0 = 100), -, loop, row, column (bd_win 0x4141d0)
		Common::String name = _script->argStr(in.args[0]);
		Common::String file = _soundFiles.contains(name) ? _soundFiles[name] : name + ".wav";
		playWav(file, Common::String(), false, in.args[3].a != 0, name);
		SoundPos &p = _soundPos[name];
		p.vol = in.args[1].a ? (int)in.args[1].a : 100;
		p.row = (int16)in.args[4].a;
		p.col = (int16)in.args[5].a;
		if (p.row > 0 || p.col > 0)
			p.positional = true;
		if (p.positional)
			updateSoundPositions();
		else
			setSoundVolume(name, p.vol, p.vol);
		break;
	}
	case 38: // stop sound
	case 39:
		stopSound(_script->argStr(in.args[0]));
		break;
	case 40: { // set a playing sound's volume and position (bd_win 0x41429d)
		Common::String name = _script->argStr(in.args[0]);
		if (!_soundHandles.contains(name))
			break;
		SoundPos &p = _soundPos[name];
		p.vol = (byte)in.args[1].a;
		p.row = (int16)in.args[4].a;
		p.col = (int16)in.args[5].a;
		if (p.row > 0 || p.col > 0)
			p.positional = true;
		if (p.positional)
			updateSoundPositions();
		else
			setSoundVolume(name, p.vol, p.vol);
		break;
	}
	case 42: { // gosub scene
		if (in.args[1].a) {
			// bd_win 0x41ac7f with the thread flag: the scene's ACTIVE handler
			// runs as a thread of its own and this handler carries on (l20
			// "photo": the fire is lit, then the player is taken to N2)
			Scene grp;
			parseScene(in.args[0].a, grp);
			uint16 body = 0;
			for (uint i = 0; i < grp.elems.size() && !body; i++)
				if (grp.elems[i].op == 8)
					body = grp.elems[i].body;
			debugC(1, kDebugScript, "Start thread '%s' at %04x", grp.name.c_str(), body);
			if (body) {
				_bgName = grp.name;
				ExecResult r = runBgThread(body);
				if (r != kExecDone)
					return r;
			}
			break;
		}
		// bd_win runs the sub-scene as a thread and resumes this one where it
		// stopped (0x41ac7f): a scene shown by a movie (an opening drawer or
		// cabinet) shows its last frame again rather than playing the movie
		// once more.
		Common::String lower = _scene.file;
		lower.toLowercase();
		const bool movieScene = (_scene.type == kSceneCloseup || _scene.type == kSceneMovie) && !lower.empty() &&
		                        !lower.hasSuffix(".pcx") && !lower.hasSuffix(".bbm") && _view.hasCloseup && !_view.hasPano;
		const uint16 scenePc = _scene.pc;
		Graphics::ManagedSurface saved;
		if (movieScene)
			saved.copyFrom(_view.closeup);
		ExecResult r = runScene(in.args[0].a, true);
		if (r != kExecDone)
			return r;
		if (movieScene && _scene.pc == scenePc) {
			_view.closeup.copyFrom(saved);
			_view.hasCloseup = true;
			_view.hasPano = false;
			_hasStill = false;
			renderFrame();
		} else {
			displayScene();
		}
		break;
	}
	case 43: { // run element
		ExecResult r = runElement(in.args[0].a);
		if (r != kExecDone)
			return r;
		break;
	}
	case 45: { // fill rect (row, column, height, width) with colour 0; none: the whole screen
		int y = (int16)in.args[1].a, x = (int16)in.args[2].a;
		int h = (int16)in.args[3].a, w = (int16)in.args[4].a;
		if (h > 0 && w > 0)
			fillScreenRect(Common::Rect(x, y, x + w, y + h));
		else
			fillScreenRect(Common::Rect(0, 0, kScreenWidth, kScreenHeight));
		break;
	}
	case 46: // refresh
		renderFrame();
		break;
	case 47: // return from gosub scene
		return kExecReturn;
	case 48: { // delay in tenths of a second (n * 100 AIL ms ticks)
		uint32 ms = (int16)in.args[0].a * 100;
		if (_inBg) {
			_bgResume = next;
			_bgWake = g_system->getMillis() + ms;
			stop = true;
			return kExecDone;
		}
		if (_inActive) {
			_activeResume = next;
			_activeWake = g_system->getMillis() + ms;
			stop = true;
			return kExecDone;
		}
		// bd_win op48 (0x41a79e) outside ACTIVE: a plain wait that input
		// cannot cut short; the rest of the handler always runs
		delay(ms, false);
		break;
	}
	case 56: // END / jump
		if (in.args[0].a)
			next = in.args[0].a;
		else
			stop = true;
		break;
	case 5:  // playlist entries are data
	case 58:
		break;
	case 59: // bd_win 0x41ab04 "try to kill thread at %d"
	{
		// Only a thread that runs can be killed: Helen's use handlers (c09b)
		// kill "helen" when no talk with her is going on and carry on.
		const int target = in.args[0].a;
		bool running = false;
		for (uint i = 0; i < _elemStack.size(); i++)
			running = running || _elemStack[i] == target;
		debugC(1, kDebugScript, "Kill thread at element %d%s", target, running ? "" : " (not running)");
		if (running) {
			_killElem = target;
			return kExecKill;
		}
		break;
	}
	default:
		warning("Unhandled opcode %d at %04x (line %d) in %s", in.op, in.pc, in.line, _script->name().c_str());
		break;
	}
	return kExecDone;
}

ExecResult BlackDahliaEngine::doFunction(int num, const Arg &a1, const Arg &a2) {
	debugC(1, kDebugScript, "do_function %d", num);
	switch (num) {
	case 100:
		return worldMap();
	case 101: // refresh inventory
		break;
	case 102: // shade table for a dark scene
		clearLightMap();
		loadLightTable(argString(a1));
		break;
	case 103:
		clearLightMap();
		_lightTable.clear();
		break;
	case 104: // flashlight
		loadLightMap("flite", false);
		break;
	case 105: // torch
		loadLightMap("torch.smk", true);
		break;
	case 106:
		clearLightMap();
		break;
	case 107: { // a light map (.smk) or another shade table
		Common::String name = argString(a1);
		Common::String lower = name;
		lower.toLowercase();
		if (lower.hasSuffix(".smk")) {
			loadLightMap(name, true);
		} else {
			clearLightMap();
			loadLightTable(name);
		}
		break;
	}
	case 108: // "Emergency Save Game"
		if (canSaveGameStateCurrently())
			saveGameState(getAutosaveSlot(), "Emergency Save Game", true);
		break;
	case 109: { // replace the image of a cursor slot
		const int slot = argValue(a1);
		_cursorOverride[slot] = argString(a2);
		if (_curCursor == slot)
			_curCursor = -1;
		break;
	}
	case 110: {
		const int slot = argValue(a1);
		_cursorOverride.erase(slot);
		if (_curCursor == slot)
			_curCursor = -1;
		break;
	}
	case 111: // volume curve for positional sounds (bd_win 0x413f39)
		if (_view.hasPano && _pano.surf.getPixels())
			buildVolumeTable(argValue(a1), _pano.surf.w, _pano.surf.h);
		updateSoundPositions();
		break;
	case 4:
	case 16:
	case 90:
		// Telephone: the digit hotspots (keys '0'..'9') dial a 6-digit
		// number, checked against the answers built into bd_win.exe
		// (tables at 0x497474 / 0x49748c / 0x4974a4 / 0x4974bc).
		_phoneMode = num;
		_phoneDigits.clear();
		break;
	case 9:
		return shootingGallery(argValue(a1));
	case 77:
		return finalShowdown();
	case 43:
		// bd_win 0x42ade8 (E05, the wine cellar): resting the pointer on one
		// spot of the panorama (columns 1211..1319, rows 241..374) for half a
		// second runs the scene's "found_winch" handler. Lasts while the
		// scene does.
		_dwellPc = _scene.pc;
		_dwellArea = Common::Rect(1211, 241, 1320, 375);
		_dwellHandler = "found_winch";
		_dwellStart = 0;
		break;
	case 52:
		startTray();
		break;
	case 61:
		// bd_win 0x430d34 (L03, the file cabinets): counts clicks on the
		// scene's hotspots. Every 15th sets the flag in arg 1, which makes
		// the clerk lose patience in "wrong_file". The count is global and
		// is not saved, as in the original.
		_clickCountPc = _scene.pc;
		_clickCountFlag = argValue(a1);
		break;
	case 31:
		// bd_win 0x423cf4: show compass.bbm in the bottom right corner,
		// turned to the heading of the panorama, until the script changes
		if (loadImage("compass.bbm", _compassImg)) {
			_compassImg.keyColor = 255;
			_compassScript = _script ? _script->name() : Common::String();
		}
		break;
	case 999:
		return kExecRestart;
	default:
		if (num >= 0 && num < 100 && runPuzzle(num, argValue(a1), argValue(a2))) {
			debugC(1, kDebugScript, "Puzzle %d (%d, %d) ended", num, argValue(a1), argValue(a2));
			renderFrame();
			break;
		}
		warning("do_function %d (%d, %d) is not implemented (puzzle or special effect)", num, argValue(a1), argValue(a2));
		break;
	}
	return kExecDone;
}

int BlackDahliaEngine::toolbarHotkey() const {
	if (_lastKeyCode == Common::KEYCODE_F1 || _lastKey == Common::ASCII_F1)
		return 4;
	if (!(_lastKeyFlags & Common::KBD_ALT))
		return -1;
	static const Common::KeyCode keys[8] = {
		Common::KEYCODE_o, Common::KEYCODE_i, Common::KEYCODE_w, Common::KEYCODE_n,
		Common::KEYCODE_INVALID, Common::KEYCODE_r, Common::KEYCODE_s, Common::KEYCODE_x
	};
	for (int i = 0; i < 8; i++)
		if (keys[i] != Common::KEYCODE_INVALID && _lastKeyCode == keys[i])
			return i;
	return -1;
}

int BlackDahliaEngine::elementAt(const Common::Point &screen) {
	return elementAtIn(_scene, screen);
}

// A group scene with no hotspots of its own (t03 "329", the suitcase timer
// run over the baggage car) leaves the pointer to its place: the player can
// walk away while its ACTIVE timer runs (bd_win's scene event handler,
// 0x4112a5, only takes the events a scene has controls for).
bool BlackDahliaEngine::groupPassesToPlace() const {
	if (_scene.type != kSceneGroup || _inInventory || _placeScene.name.empty() || _placeScene.pc == _scene.pc)
		return false;
	for (uint i = 0; i < _scene.elems.size(); i++)
		if (_scene.elems[i].op == 9)
			return false;
	return true;
}

int BlackDahliaEngine::elementAtIn(const Scene &scene, const Common::Point &screen) {
	Common::Point p;
	if (!hitTest(screen, p))
		return -1;
	int w = _pano.surf.w;
	// bd_win makes each hotspot a UI control and pushes it on the front of
	// the control list (0x44e997), and the pointer test walks that list from
	// the front, so the last hotspot a scene declares is on top. Scenes rely
	// on it: a full-view "leave" area comes first and the items inside it
	// after.
	for (int i = (int)scene.elems.size() - 1; i >= 0; i--) {
		const Element &el = scene.elems[i];
		if (el.op != 9 || !el.enabled)
			continue;
		if (el.rect.contains(p))
			return i;
		if (_view.hasPano && w && (el.rect.contains(Common::Point(p.x + w, p.y)) || el.rect.contains(Common::Point(p.x - w, p.y))))
			return i;
	}
	return -1;
}

void BlackDahliaEngine::displayScene() {
	if (_scene.type != kSceneStill)
		_hasStill = false;
	if (_scene.type != kSceneGroup)
		_lastMovie.clear();
	switch (_scene.type) {
	case kSceneNode:
		_view.hasCloseup = false;
		if (!_view.hasPano || !_view.panoFile.equalsIgnoreCase(_scene.file))
			loadPanorama(_scene.file);
		if (_haveNextNode) {
			_view.panX = _nextNodeX;
			_view.panY = _nextNodeY;
			_haveNextNode = false;
		}
		break;
	case kSceneStill:
		_view.hasPano = false;
		_hasStill = loadImage(_scene.file, _still);
		if (_hasStill) {
			Common::Rect r = stillRegion();
			int cx = _still.surf.w / 2, top = 0;
			if (_haveNextNode) {
				cx = _nextNodeX;
				top = _nextNodeY;
				_haveNextNode = false;
			}
			_view.scroll.x = CLIP<int>(cx - r.width() / 2, 0, MAX(0, _still.surf.w - r.width()));
			_view.scroll.y = CLIP<int>(top, 0, MAX(0, _still.surf.h - r.height()));
			if (!_view.hasCloseup || _view.closeup.w != kScreenWidth)
				_view.closeup.create(kScreenWidth, kScreenHeight, _format);
			_view.closeup.clear(_format.RGBToColor(0, 0, 0));
			_view.hasCloseup = true;
		}
		break;
	case kSceneCloseup:
	case kSceneMovie: {
		Common::String lower = _scene.file;
		lower.toLowercase();
		_view.hasPano = false;
		if (lower.hasSuffix(".pcx") || lower.hasSuffix(".bbm")) {
			showCloseup(_scene.file, 0, 0, true);
		} else if (!lower.empty() && !activeDrivesMovie()) {
			playMovie(_scene.file, _scene.text, -1, -1, true);
		}
		break;
	}
	case kSceneGroup:
		// A group scene has no picture of its own: the screen keeps what was
		// last shown, which is the last frame of a movie that was kept (the
		// open drawer in C02A), or of the movie that just played (the open
		// safes in e03), not the panorama it was opened from.
		// The movie wins over an older closeup: in l02 the receiving clerk's
		// closeup is blanked (op45), RC5L2IC2 plays and the ledger it ends
		// on stays up for "unzoom_ship_log".
		if (!_lastMovie.empty())
			showMovieEnd(_lastMovie, _lastMovieX, _lastMovieY);
		if (_view.hasCloseup)
			_view.hasPano = false;
		break;
	default:
		break;
	}
	renderFrame();
}

ExecResult BlackDahliaEngine::checkDwell() {
	if (!_dwellPc || _dwellPc != _scene.pc)
		return kExecDone;
	Common::Point p;
	if (!_view.hasPano || !hitTest(_mouse, p) || !_dwellArea.contains(p)) {
		_dwellStart = 0;
		return kExecDone;
	}
	const uint32 now = g_system->getMillis();
	if (!_dwellStart) {
		_dwellStart = now;
		return kExecDone;
	}
	if (now - _dwellStart <= 500)
		return kExecDone;
	_dwellPc = 0;
	debugC(1, kDebugScript, "Dwell: %s", _dwellHandler.c_str());
	return runNamedHandler(_dwellHandler);
}

// A movie scene whose ACTIVE handler starts with do_function 9 plays its
// movie itself (with the shooting running alongside), as in the original
// where movie scenes play while their handlers run.
bool BlackDahliaEngine::activeDrivesMovie() {
	for (uint i = 0; i < _scene.elems.size(); i++) {
		if (_scene.elems[i].op != 8 || !_scene.elems[i].body)
			continue;
		Instr in;
		if (!_script->decode(_scene.elems[i].body, in))
			return false;
		return in.op == 26 && !in.args.empty() && argValue(in.args[0]) == 9;
	}
	return false;
}

ExecResult BlackDahliaEngine::runScene(uint16 pc, bool gosub) {
	// a paused ACTIVE handler belongs to its own scene level
	const uint16 outerResume = _activeResume;
	const uint32 outerWake = _activeWake;
	const bool outerInActive = _inActive;
	_activeResume = 0;
	_inActive = false;
	Scene saved, savedPlace;
	ViewState savedView;
	if (gosub) {
		saved = _scene;
		savedPlace = _placeScene;
		savedView.hasPano = _view.hasPano;
		savedView.panoFile = _view.panoFile;
		savedView.panX = _view.panX;
		savedView.panY = _view.panY;
		savedView.hasCloseup = _view.hasCloseup;
		if (_view.hasCloseup)
			savedView.closeup.copyFrom(_view.closeup);
	}
	_sceneDepth++;
	ExecResult result = kExecDone;

	auto restore = [&]() {
		_sceneDepth--;
		if (gosub) {
			_scene = saved;
			_placeScene = savedPlace;
			_view.panX = savedView.panX;
			_view.panY = savedView.panY;
			if (savedView.hasPano) {
				if (!_view.hasPano || !_view.panoFile.equalsIgnoreCase(savedView.panoFile))
					loadPanorama(savedView.panoFile);
				_view.panX = savedView.panX;
				_view.panY = savedView.panY;
				_view.hasPano = true;
			} else {
				_view.hasPano = false;
			}
			_view.hasCloseup = savedView.hasCloseup;
			if (savedView.hasCloseup)
				_view.closeup.copyFrom(savedView.closeup);
		}
	};

	while (!shouldStop()) {
		parseScene(pc, _scene);
		if (_scene.type != kSceneGroup && !_inInventory)
			_placeScene = _scene;
		// a closeup the player has seen counts as played: scripts test its
		// name like a movie's (t04d winslow_door needs "t02_room_assign",
		// c02a "inside_cabinet", t03 "baggage_chart2")
		if (_scene.type == kSceneCloseup)
			markPlayed(_scene.name);
		debugC(1, kDebugScript, "Enter scene '%s' (%s) at %04x depth %d", _scene.name.c_str(), _script->name().c_str(), pc, _sceneDepth);
		_dragLook = false; // each scene starts without "drag" (0x41103c)
		displayScene();
		_page = 0;
		_phoneMode = 0;
		_phoneDigits.clear();

		_activeResume = 0;
		const bool outerInit = _inInit, outerFilled = _initFilled;
		_inInit = true;
		_initFilled = false;
		ExecResult r = runHandler(6); // INIT
		const bool filled = _initFilled;
		_inInit = outerInit;
		_initFilled = outerFilled;
		// INIT often opens with a fade-out and a fill of the whole screen
		// (l17 L17_wall_map, l03 right_file): that clears what was on screen
		// before the scene, whose own picture then comes up.
		if (r == kExecDone && filled && (_scene.type == kSceneStill || (_scene.type == kSceneCloseup &&
		    (_scene.file.hasSuffixIgnoreCase(".pcx") || _scene.file.hasSuffixIgnoreCase(".bbm")))))
			displayScene();
		if (r == kExecDone) {
			_inActive = true;
			r = runHandler(8); // ACTIVE
			_inActive = false;
		}
		// bd_win 0x410feb: a scene with no hotspots, no key or inventory
		// handlers and no ACTIVE handler does not wait for the player; it
		// ends once INIT has run. A gosub to one (e11 reset_doors) returns.
		// An item's examination scene in the inventory is held by the
		// inventory panel itself, so it always waits there.
		if (r == kExecDone && gosub && !_inInventory) {
			bool waits = false;
			for (uint i = 0; i < _scene.elems.size() && !waits; i++) {
				const int op = _scene.elems[i].op;
				waits = op == 7 || op == 8 || op == 9 || op == 10 || op == 11;
			}
			if (!waits)
				r = kExecReturn;
		}

		// Interactive loop
interactive:
		if (_cursorHidden) {
			// a "SHOW 0" hides the pointer only until the player has control again
			_cursorHidden = false;
			CursorMan.showMouse(true);
		}
		while (r == kExecDone && !shouldStop()) {
			_ctlIdle = true; // also while an ACTIVE delay runs: the scene stays playable
			bool ev = pollEvents();
			_ctlIdle = false;
			if (_restoring) {
				r = kExecLoad;
				break;
			}
			if (_pendingPuzzle >= 0) {
				int n = _pendingPuzzle;
				_pendingPuzzle = -1;
				// 1000 + item: the puzzle of an inventory item
				if (n >= 2000) {
					// testing aid: open the inventory on item n - 2000
					_flags[100 + n - 2000] = 1;
					_invCurrent = n - 2000;
					r = inventory();
					if (r != kExecDone)
						break;
				} else if (n == 31) {
					// not a puzzle: the compass overlay (testing aid)
					Arg a1, a2;
					doFunction(n, a1, a2);
				} else if (n >= 1000 ? !runInventoryPuzzle(n - 1000) : !runPuzzle(n, _pendingPuzzleArg1, _pendingPuzzleArg2))
					warning("Puzzle %d is not implemented", n);
				else if (n < 1000)
					debugC(1, kDebugScript, "Puzzle %d done, flag[arg1 %d] = %d, flag[arg2 %d] = %d", n,
						_pendingPuzzleArg1, flag(_pendingPuzzleArg1),
						_pendingPuzzleArg2, flag(_pendingPuzzleArg2));
				renderFrame();
			}
			// bd_win 0x41a79e: a delay in the ACTIVE handler runs alongside the
			// scene, which stays interactive; the handler then carries on
			if (_bgThread && g_system->getMillis() >= _bgWake) {
				r = runBgThread(_bgResume);
				if (r != kExecDone)
					continue;
			}
			if (_activeResume && g_system->getMillis() >= _activeWake) {
				uint16 rpc = _activeResume;
				_activeResume = 0;
				_inActive = true;
				r = exec(rpc);
				_inActive = false;
				if (r != kExecDone)
					continue;
			}
			updatePanoAnim();
			if (_view.hasPano || _hasStill)
				spinPanorama(20);
			// a click the group above passed down: run it here
			if (_placeClick >= 0) {
				const int i = _placeClick;
				_placeClick = -1;
				if (_placeClickPc == _scene.pc && i < (int)_scene.elems.size()) {
					r = runElement(i);
					continue;
				}
			}
			_hoverElem = trayAt(_mouse) ? -1 : elementAt(_mouse);
			_placeHover = (_hoverElem < 0 && groupPassesToPlace()) ? elementAtIn(_placeScene, _mouse) : -1;
			int cursor = _defaultCursor;
			// cursor -1 (e05 wine_bottles): a hidden hotspot keeps the
			// default pointer, so nothing gives it away
			if (_hoverElem >= 0 && (int16)_scene.elems[_hoverElem].cursor >= 0)
				cursor = _scene.elems[_hoverElem].cursor;
			if (_placeHover >= 0 && (int16)_placeScene.elems[_placeHover].cursor >= 0)
				cursor = _placeScene.elems[_placeHover].cursor;
			if (_vjoy && _vjoyCursor >= 0)
				cursor = _vjoyCursor;
			setCursor(cursor);
			_statusText = (_hoverElem >= 0) ? _scene.elems[_hoverElem].text :
				(_placeHover >= 0 ? _placeScene.elems[_placeHover].text : Common::String());
			if (_activeItem >= 0)
				_statusText = Common::String::format("Use %s", gameText(199 + _activeItem).c_str());
			r = checkDwell();
			if (r != kExecDone)
				continue;
			renderFrame();

			if (ev && _clicked) {
				if (_inInventory && (_mouse.x >= 500 || _mouse.y >= 452)) {
					r = inventoryPanelClick();
				} else if (_activeItem >= 0) {
					int item = _activeItem;
					_activeItem = -1;
					r = useItem(item);
				} else if (trayAt(_mouse)) {
					dragTray();
				} else if (_placeHover >= 0) {
					debugC(1, kDebugScript, "Group '%s' passes the click on '%s' to its place '%s'",
						_scene.name.c_str(), _placeScene.elems[_placeHover].name.c_str(), _placeScene.name.c_str());
					_placeClick = _placeHover;
					_placeClickPc = _placeScene.pc;
					r = kExecReturn;
				} else if (_hoverElem < 0 && (_view.hasPano || _hasStill) &&
				           (_hasStill ? stillRegion().contains(_mouse) : Common::Rect(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight).contains(_mouse))) {
					startVjoy();
				} else if (_hoverElem >= 0) {
					if (_clickCountPc && _clickCountPc == _scene.pc && ++_clickCount > 14) {
						_flags[_clickCountFlag] = 1;
						_clickCount = 0;
						debugC(1, kDebugScript, "Click count: flag %d set", _clickCountFlag);
					}
					r = runElement(_hoverElem);
					if (r == kExecDone)
						trayReturned();
				}
				if (r == kExecDone)
					renderFrame();
			} else if (ev && _rightClicked) {
				if (_activeItem >= 0)
					_activeItem = -1;
				else if (_inInventory)
					r = kExecReturn;
				else
					r = toolbar();
			} else if (ev && _keyPressed && _lastKey == 'i' && !_inInventory && (_toolbarMask & 2)) {
				r = inventory();
			} else if (ev && _keyPressed && _lastKey) {
				bool used = false;
				for (uint i = 0; i < _scene.elems.size(); i++) {
					const Element &el = _scene.elems[i];
					if ((el.op == 9 || el.op == 10) && el.enabled && el.key && el.key == _lastKey && !(_lastKeyFlags & Common::KBD_ALT)) {
						r = runElement(i);
						used = true;
						break;
					}
				}
				// as in the original: Escape works like the right button
				// (game menu), F1 opens the help page for this place
				if (!used && _lastKey == 27) {
					if (_activeItem >= 0)
						_activeItem = -1;
					else if (_inInventory)
						r = kExecReturn;
					else
						r = toolbar();
				} else if (!used && toolbarHotkey() >= 0) {
					// bd.ini hotkeys 1..8 (0x4a0ece): Alt+O options, Alt+I
					// inventory, Alt+W world map, Alt+N notebook, F1 help,
					// Alt+R restore, Alt+S save, Alt+X exit; each only while
					// its toolbar entry is enabled
					int item = toolbarHotkey();
					if ((_toolbarMask & (1 << item)) && !(item == 2 && _mapNum == 0) && !_inInventory)
						r = toolbarItem(item);
				}
			}
			g_system->delayMillis(10);
		}

		if (r == kExecGoto) {
			runHandler(12); // EXIT
			pc = _pendingPc;
			continue;
		}
		if (r == kExecReturn) {
			if (!gosub) {
				// A return at top level (no gosub to leave): stay in the scene
				r = kExecDone;
				goto interactive;
			}
			runHandler(12);
			result = kExecDone;
			break;
		}
		if (r == kExecLoad || r == kExecRestart)
			runHandler(12);
		result = r;
		break;
	}
	if (shouldStop())
		result = kExecQuit;
	restore();
	_activeResume = outerResume;
	_activeWake = outerWake;
	_inActive = outerInActive;
	return result;
}

} // End of namespace BlackDahlia
