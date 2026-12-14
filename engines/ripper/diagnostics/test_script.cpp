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

#include "ripper/combat.h"
#include "ripper/puzzles/kd_shooting_gallery.h"
#include "ripper/puzzles/kj_blob_shooter.h"
#include "ripper/diagnostics/test_script.h"

#include "common/config-manager.h"
#include "common/events.h"
#include "common/file.h"
#include "common/fs.h"
#include "common/system.h"
#include "common/tokenizer.h"

#include "graphics/paletteman.h"
#include "graphics/surface.h"

#include "image/png.h"

#include "ripper/diagnostics/test_hooks.h"
#include "ripper/dialogue.h"
#include "ripper/inventory.h"
#include "ripper/milestones.h"
#include "ripper/ripper.h"
#include "ripper/script/script.h"
#include "ripper/ui/toolbar.h"

namespace Ripper {

bool TestHooks::active = false;
bool TestHooks::autosolve = false;
int TestHooks::saveSlot = -1;
bool TestHooks::textPending = false;
Common::String TestHooks::expectedText;
uint TestHooks::engineScene = 0;
bool TestHooks::inCallback = false;
bool TestHooks::mapOpen = false;
Common::Array<Common::String> TestHooks::mapNames;
bool TestHooks::inventoryOpen = false;
Common::String TestHooks::inventoryLabel;

TestScript::TestScript(RipperEngine *engine) : _engine(engine), _line(0), _waitUntil(0),
		_idleDeadline(0), _roamUntil(0), _roamNext(0), _roamStuckSince(0), _roamStep(0), _waitingIdle(false), _active(false), _servicing(false) {
}

void TestScript::report(const Common::String &text) const {
	g_system->logMessage(LogMessageType::kInfo, ("TEST " + text + "\n").c_str());
}

bool TestScript::load() {
	if (!ConfMan.hasKey("ripper_test"))
		return false;

	Common::File file;
	if (!file.open(Common::FSNode(ConfMan.getPath("ripper_test")))) {
		report("FAILED cannot open script");
		return false;
	}

	readLines(file);
	_playerOnly = ConfMan.getBool("ripper_test_player");
	_follow = ConfMan.getBool("ripper_test_follow");
	_active = true;
	TestHooks::active = true;
	return true;
}

void TestScript::readLines(Common::File &file) {
	// Lines already read stay; a file that grew adds its new lines.
	uint count = 0;
	while (!file.eos()) {
		Common::String line = file.readLine();
		line.trim();
		if (line.empty() || line[0] == '#')
			continue;
		if (count++ >= _lines.size())
			_lines.push_back(line);
	}
}

void TestScript::pushMouse(int type, int x, int y) const {
	Common::Event event;
	event.type = (Common::EventType)type;
	event.mouse = Common::Point(x, y);
	g_system->getEventManager()->pushEvent(event);
}

void TestScript::saveShot(const Common::String &path) const {
	byte palette[256 * 3];
	g_system->getPaletteManager()->grabPalette(palette, 0, 256);
	Graphics::Surface *screen = g_system->lockScreen();
	Common::DumpFile out;
	bool ok = screen != nullptr && out.open(Common::Path(path, Common::Path::kNativeSeparator));
	if (ok)
		ok = Image::writePNG(out, *screen, palette);
	if (screen)
		g_system->unlockScreen();
	report((ok ? "ok shot " : "FAILED shot ") + path);
}

void TestScript::roam(uint32 now) {
	if (now < _roamNext)
		return;

	// Plays the game like a tester: the least-used hotspot when the scene waits for input,
	// otherwise the keys and clicks that skip movies, answer dialogue and leave puzzles.
	ScriptManager *scripts = _engine->getScripts();
	if (scripts->isAwaitingInteraction() && !(scripts->hasActivePrompt() && (++_roamStep & 3))) {
		Common::String place = scripts->testDescribe();
		const Common::String key = place.substr(0, place.findFirstOf(':'));
		Common::Point best;
		Common::String bestKey;
		uint bestCount = 0;
		for (uint i = 0; i < 64; ++i) {
			Common::Point point;
			if (!scripts->testSpotCenter(i, point))
				continue;
			const Common::String spotKey = Common::String::format("%s %u", key.c_str(), i);
			const uint count = _roamVisits.contains(spotKey) ? _roamVisits[spotKey] : 0;
			if (bestKey.empty() || count < bestCount) {
				best = point;
				bestKey = spotKey;
				bestCount = count;
			}
		}
		if (!bestKey.empty()) {
			if (!bestCount)
				report(Common::String::format("roam %s at %d,%d", bestKey.c_str(), best.x, best.y));
			_roamVisits[bestKey] = bestCount + 1;
			pushMouse(Common::EVENT_MOUSEMOVE, best.x, best.y);
			pushMouse(Common::EVENT_LBUTTONDOWN, best.x, best.y);
			pushMouse(Common::EVENT_LBUTTONUP, best.x, best.y);
			_roamStuckSince = now;
			_roamNext = now + 400;
			return;
		}
	}

	if (!_roamStuckSince)
		_roamStuckSince = now;
	static const int keys[] = { Common::KEYCODE_ESCAPE, Common::KEYCODE_RETURN, Common::KEYCODE_ESCAPE, Common::KEYCODE_1 };
	static const int promptKeys[] = { Common::KEYCODE_DOWN, Common::KEYCODE_RETURN, Common::KEYCODE_RETURN };
	const bool prompt = scripts->hasActivePrompt();
	const int code = prompt ? promptKeys[(_roamStep & 3) % 3] : keys[_roamStep++ % ARRAYSIZE(keys)];
	Common::Event event;
	event.type = Common::EVENT_KEYDOWN;
	event.kbd = Common::KeyState((Common::KeyCode)code, code);
	g_system->getEventManager()->pushEvent(event);
	event.type = Common::EVENT_KEYUP;
	g_system->getEventManager()->pushEvent(event);
	_roamNext = now + 350;
	if (now - _roamStuckSince > 30000) {
		report("STUCK " + scripts->testDescribe());
		_roamStuckSince = now;
	}
}

void TestScript::pushKey(int code, int ascii, int flags) const {
	Common::Event event;
	event.type = Common::EVENT_KEYDOWN;
	event.kbd = Common::KeyState((Common::KeyCode)code, ascii, flags);
	g_system->getEventManager()->pushEvent(event);
	event.type = Common::EVENT_KEYUP;
	g_system->getEventManager()->pushEvent(event);
}

void TestScript::pushClick(int x, int y) const {
	pushMouse(Common::EVENT_MOUSEMOVE, x, y);
	pushMouse(Common::EVENT_LBUTTONDOWN, x, y);
	pushMouse(Common::EVENT_LBUTTONUP, x, y);
}

uint TestScript::flagCount() const {
	uint count = 0;
	for (uint i = 0; i < 500; ++i)
		count += _engine->getMilestones()->isSet(i) ? 1 : 0;
	return count;
}

// Menus and engine-driven scenes that take input outside the scene script. Returns true when it acted.
bool TestScript::playMenus(uint32 now) {
	if (TestHooks::mapOpen) {
		// A hotspot opened the map: something is left to do here.
		if (!_playMapSeen && _playForced == 0 && !_playLastKey.empty()) {
			pushKey(Common::KEYCODE_ESCAPE, 27);
			_playNext = now + 1000;
			return true;
		}
		if (!_playMapSeen) {
			_playMapSeen = true;
			_playMenuSteps = 0;
			uint best = 0xffffffff;
			for (uint i = 0; i < TestHooks::mapNames.size(); ++i) {
				const Common::String key = "map " + TestHooks::mapNames[i];
				const uint count = _playVisits.contains(key) ? _playVisits[key] : 0;
				if (count < best) {
					best = count;
					_playMenuSteps = i;
					_playTravelTarget = key;
				}
			}
		}
		if (_playMenuSteps) {
			--_playMenuSteps;
			pushKey(Common::KEYCODE_DOWN, 0);
		} else {
			_playVisits[_playTravelTarget] = (_playVisits.contains(_playTravelTarget) ? _playVisits[_playTravelTarget] : 0) + 1;
			++_playTravels;
			_playBarren = 0;
			_playForced = 0;
			_playLastKey.clear();
			_playPlace.clear();
			// Back to a place seen before in this pass: start the next pass.
			if (_playVisits[_playTravelTarget] > _playEpoch) {
				_playEpoch = _playVisits[_playTravelTarget];
				report(Common::String::format("pass %u", _playEpoch));
			}
			report(Common::String::format("travel '%s' of %u", _playTravelTarget.c_str(), TestHooks::mapNames.size()));
			pushKey(Common::KEYCODE_RETURN, 13);
			_playNext = now + 1500;
		}
		return true;
	}
	_playMapSeen = false;

	if (TestHooks::inventoryOpen) {
		const int index = _engine->getInventory()->testUsableIndex(TestHooks::inventoryLabel);
		const uint selected = _engine->getInventory()->testSelectedIndex();
		if (index < 0 || ++_playMenuSteps > 40) {
			_playMenuSteps = 0;
			pushKey(Common::KEYCODE_ESCAPE, 27);
		} else if (selected != (uint)index) {
			pushKey(selected < (uint)index ? Common::KEYCODE_DOWN : Common::KEYCODE_UP, 0);
		} else {
			report(Common::String::format("inventory use %d at '%s'", index, TestHooks::inventoryLabel.c_str()));
			pushKey(Common::KEYCODE_RETURN, 13);
			_playMenuSteps = 35;
			_playNext = now + 1500;
		}
		return true;
	}

	if (TestHooks::textPending) {
		if (_playTyped < TestHooks::expectedText.size()) {
			const char c = TestHooks::expectedText[_playTyped++];
			pushKey(c, c);
		} else {
			report("typed '" + TestHooks::expectedText + "'");
			pushKey(Common::KEYCODE_RETURN, 13);
			_playTyped = 0;
			_playNext = now + 1000;
		}
		return true;
	}
	_playTyped = 0;

	const uint scene = TestHooks::engineScene;
	if (scene != _playScene) {
		_playScene = scene;
		_playModalSince = now;
		_playStep = 0;
		if (scene)
			report(Common::String::format("engine scene %u in %s", scene, _engine->getScripts()->testDescribe().c_str()));
	}
	const uint step = _playStep++;
	Common::Point point;
	switch (scene) {
	case 14:
	case 24:
		if (scene == 24 && now - _playModalSince > 45000) {
			pushKey(Common::KEYCODE_ESCAPE, 27);
		} else if (scene == 24 && step % 8 == 6) {
			pushClick(575, 250);
			_playNext = now + 5000;
		} else if (_engine->getToolbar()->testActionPoint(2, point)) {
			pushClick(point.x, point.y);
			_playNext = now + 1000;
		} else {
			pushMouse(Common::EVENT_MOUSEMOVE, 300, 10);
		}
		return true;
	case 28:
		pushKey(step < 8 ? Common::KEYCODE_UP : Common::KEYCODE_ESCAPE, step < 8 ? 0 : 27);
		_playNext = now + 3000;
		return true;
	case 40:
	case 62: {
		const uint32 limit = scene == 40 ? 150000 : 240000;
		if (now - _playModalSince > limit) {
			pushKey(Common::KEYCODE_ESCAPE, 27);
			return true;
		}
		static const char code[] = "HC2021R";
		const uint phase = step % 12;
		if (phase == 0)
			scene == 40 ? pushClick(356, 125) : pushClick(384, 195);
		else if (phase == 1)
			pushKey(Common::KEYCODE_RETURN, 13);
		else if (phase == 2) {
			// The book code prompt may hold the end of the previous round.
			for (uint i = 0; scene == 40 && i < 7; ++i)
				pushKey(Common::KEYCODE_BACKSPACE, 8);
			if (scene == 40)
				pushClick(440, 260);
		}
		else if (phase < 10 && scene == 40)
			pushKey(code[phase - 3] >= 'A' ? code[phase - 3] + 32 : code[phase - 3], code[phase - 3]);
		else if (scene == 62 && phase == 11)
			pushKey(Common::KEYCODE_ESCAPE, 27);
		_playNext = now + 600;
		return true;
	}
	default:
		break;
	}
	return false;
}

// Least-used option of the waiting scene: hotspots, dialogue choices, cyberspace keys and the briefing icon.
void TestScript::playChoose(uint32 now) {
	ScriptManager *scripts = _engine->getScripts();
	const Common::String label = scripts->testFrameLabel();
	Common::String place = scripts->getActiveScript().getMemberName() + "/" + label;
	place.toLowercase();
	// Dialogue menus open from an idle callback some frames after the hotspots.
	if (place != _playPlace) {
		_playPlace = place;
		_playNext = now + 500;
		return;
	}
	enum Kind { kSpot, kChoice, kCommand, kBriefing, kItem };
	struct Option {
		Kind kind;
		Common::String key;
		uint index;
		Common::Point point;
	};
	Common::Array<Option> options;
	const auto offer = [&](Kind kind, const Common::String &key, uint index, const Common::Point &point) {
		Option option;
		option.kind = kind;
		option.key = key;
		option.index = index;
		option.point = point;
		options.push_back(option);
	};
	// What the last action led to.
	if (!_playLastKey.empty()) {
		// An action can lead to different places, e.g. an elevator door. The newest comes first.
		Common::Array<Common::String> &targets = _playEdges[_playLastKey];
		for (uint i = 0; i < targets.size(); ++i)
			if (targets[i] == place)
				targets.remove_at(i--);
		targets.insert_at(0, place);
		_playLastKey.clear();
	}

	Common::Point point;
	if (scripts->testBriefingPoint(point))
		offer(kBriefing, Common::String::format("%s briefing", place.c_str()), 0, point);
	if (!scripts->isCyberActive() && !_playVisits.contains(place + " item") &&
			_engine->getInventory()->testUsableIndex(label) >= 0)
		offer(kItem, place + " item", 0, point);
	DialogueChooser *dialogue = scripts->getDialogue();
	if (dialogue->isPending())
		for (uint i = 0; i < dialogue->testChoiceCount(); ++i)
			offer(kChoice, place + " say " + dialogue->testChoiceText(i), i, point);
	for (uint i = 0; i < 64; ++i)
		// The map is opened by travel, when nothing else is left here.
		if (scripts->testSpotCenter(i, point) && !scripts->testSpotLabel(i).hasSuffixIgnoreCase("map"))
			offer(kSpot, Common::String::format("%s spot %u", place.c_str(), i), i, point);
	Common::Array<uint16> commands;
	scripts->testKeyCommands(commands);
	for (uint i = 0; i < commands.size(); ++i)
		offer(kCommand, Common::String::format("%s key %x", place.c_str(), commands[i]), commands[i], point);

	Common::Array<Common::String> &known = _playOptions[place];
	for (uint i = 0; i < options.size(); ++i) {
		bool found = false;
		for (uint k = 0; k < known.size(); ++k)
			found = found || known[k] == options[i].key;
		if (!found)
			known.push_back(options[i].key);
	}

	const bool cyber = scripts->isCyberActive();
	if (options.empty()) {
		if (!_playIdleSince)
			_playIdleSince = now;
		if (now - _playIdleSince > 6000) {
			report("no options at " + place);
			_playIdleSince = 0;
			if (cyber)
				pushKey(Common::KEYCODE_ESCAPE, 27);
			else
				pushKey(Common::KEYCODE_w, 0, Common::KBD_ALT);
		}
		return;
	}
	_playIdleSince = 0;

	const auto fresh = [&](const Common::String &key) {
		return !_playEpochs.contains(key) || _playEpochs[key] < _playEpoch;
	};
	int best = -1;
	for (uint i = 0; i < options.size(); ++i) {
		// A pending briefing or line of dialogue comes before walking on.
		if (options[i].kind == kBriefing || fresh(options[i].key)) {
			best = i;
			break;
		}
	}
	if (best >= 0) {
		_playBarren = 0;
	} else if (_playForced == 0) {
		// Walk the shortest known way to a place with something not yet tried in this pass.
		Common::HashMap<Common::String, int> firstStep;
		Common::Array<Common::String> queue;
		firstStep[place] = -1;
		queue.push_back(place);
		for (uint head = 0; head < queue.size() && best < 0; ++head) {
			const Common::String at = queue[head];
			const Common::Array<Common::String> keys = _playOptions[at];
			for (uint k = 0; k < keys.size() && best < 0; ++k) {
				int step = firstStep[at];
				if (head == 0) {
					for (uint i = 0; i < options.size(); ++i)
						if (options[i].key == keys[k])
							step = i;
					if (step < 0)
						continue;
				} else if (fresh(keys[k])) {
					best = step;
					break;
				}
				if (!_playEdges.contains(keys[k]))
					continue;
				const Common::Array<Common::String> targets = _playEdges[keys[k]];
				for (uint t = 0; t < targets.size(); ++t) {
					if (!firstStep.contains(targets[t])) {
						firstStep[targets[t]] = step;
						queue.push_back(targets[t]);
					}
				}
			}
		}
		// The known way may not work any more.
		if (best >= 0 && ++_playBarren > 60)
			best = -1;
	}

	// A click that led nowhere known may have been lost: use it again before leaving.
	for (uint i = 0; best < 0 && _playForced == 0 && i < options.size(); ++i) {
		const Common::String &key = options[i].key;
		if (options[i].kind == kSpot && (!_playEdges.contains(key) || _playEdges[key][0] == place) &&
				(!_playVisits.contains(key) || _playVisits[key] < 4))
			best = i;
	}
	if (best < 0 && _playForced == 0) {
		_playBarren = 0;
		_playForced = 12;
		if (cyber) {
			report("leave cyber at " + place);
			_playForced = 0;
			pushKey(Common::KEYCODE_ESCAPE, 27);
		} else {
			pushKey(Common::KEYCODE_w, 0, Common::KBD_ALT);
		}
		_playNext = now + (cyber ? 8000 : 1500);
		return;
	}
	if (best < 0) {
		// Leaving was not possible here: go on with the least used option.
		--_playForced;
		uint bestUsed = 0xffffffff;
		for (uint i = 0; i < options.size(); ++i) {
			const uint used = _playVisits.contains(options[i].key) ? _playVisits[options[i].key] : 0;
			if (used < bestUsed) {
				bestUsed = used;
				best = i;
			}
		}
	}

	const Kind bestKind = options[best].kind;
	const Common::String bestKey = options[best].key;
	const uint bestIndex = options[best].index;
	const Common::Point bestPoint = options[best].point;
	const uint bestCount = _playVisits.contains(bestKey) ? _playVisits[bestKey] : 0;
	if (bestKind == kChoice) {
		const uint selected = dialogue->testSelectedIndex();
		if (selected != bestIndex) {
			pushKey(selected < bestIndex ? Common::KEYCODE_DOWN : Common::KEYCODE_UP, 0);
			if (++_playMenuSteps > 30) {
				_playMenuSteps = 0;
				report("UNREACHABLE " + bestKey);
				_playVisits[bestKey] = bestCount + 1;
				_playEpochs[bestKey] = _playEpoch;
			}
			_playNext = now + 120;
			return;
		}
	}
	_playMenuSteps = 0;
	_playPlace.clear();
	if (!bestCount)
		report("go " + bestKey);
	_playVisits[bestKey] = bestCount + 1;
	_playEpochs[bestKey] = _playEpoch;
	_playLastKey = bestKey;
	switch (bestKind) {
	case kSpot:
	case kBriefing:
		pushClick(bestPoint.x, bestPoint.y);
		break;
	case kChoice:
		pushKey(Common::KEYCODE_RETURN, 13);
		break;
	case kItem:
		pushKey(Common::KEYCODE_i, 0, Common::KBD_ALT);
		break;
	case kCommand:
		if (bestIndex == 0x4b00)
			pushKey(Common::KEYCODE_LEFT, 0);
		else if (bestIndex == 0x4d00)
			pushKey(Common::KEYCODE_RIGHT, 0);
		else if (bestIndex == 0x4800)
			pushKey(Common::KEYCODE_UP, 0);
		else if (bestIndex == 0x5000)
			pushKey(Common::KEYCODE_DOWN, 0);
		else
			pushKey(bestIndex, bestIndex);
		break;
	}
	_playNext = now + 350;
}

void TestScript::play(uint32 now) {
	ScriptManager *scripts = _engine->getScripts();
	if (_engine->getMilestones()->chapter() != _playChapter && scripts->isAwaitingInteraction() &&
			_engine->canSaveGameStateCurrently()) {
		_playChapter = _engine->getMilestones()->chapter();
		const Common::Error error = _engine->saveGameState(10 + _playChapter, "chapter");
		report(Common::String::format("chapter %u saved: %s", _playChapter, error.getDesc().c_str()));
	}
	if (now >= _playStatus) {
		if (scripts->isAwaitingInteraction() && _engine->canSaveGameStateCurrently())
			_engine->saveGameState(20 + (now / 600000) % 60, "run");
		_playStatus = now + 60000;
		report(Common::String::format("status chapter=%u flags=%u played=%u travels=%u passes=%u %s",
			_engine->getMilestones()->chapter(), flagCount(), _engine->getScripts()->testPlayedCount(),
			_playTravels, _playPasses, _engine->getScripts()->testDescribe().c_str()));
		if (!_playShots.empty())
			saveShot(Common::String::format("%s%u.png", _playShots.c_str(), now / 60000));
	}
	if (now < _playNext)
		return;
	_playNext = now + 150;
	if (playMenus(now))
		return;
	if (scripts->isAwaitingInteraction() && !TestHooks::inCallback && !TestHooks::engineScene) {
		_playModalSince = now;
		playChoose(now);
		return;
	}
	static const int keys[] = { 27, 27, 27, 13 };
	const int code = keys[_playStep % ARRAYSIZE(keys)];
	pushKey(code, code);
	_playNext = now + 250;
	if (now - _playModalSince > 60000) {
		_playModalSince = now;
		report("STUCK " + scripts->testDescribe());
	}
}

bool TestScript::execute(const Common::Array<Common::String> &args) {
	const Common::String &cmd = args[0];
	const int a = args.size() > 1 ? atoi(args[1].c_str()) : 0;
	const int b = args.size() > 2 ? atoi(args[2].c_str()) : 0;
	ScriptManager *scripts = _engine->getScripts();

	// Player-only runs: input, waits, screenshots and reading state; no flags, jumps, automatic players or engine saves.
	if (_playerOnly && ((cmd == "flag" && args.size() > 2) || cmd == "scene" || cmd == "action" || cmd == "autosolve" ||
			cmd == "play" || cmd == "roam" || cmd == "save" || cmd == "load")) {
		report("REFUSED " + cmd);
		return true;
	}
	if (cmd == "wait") {
		_waitUntil = g_system->getMillis() + a;
	} else if (cmd == "waitidle") {
		_waitingIdle = !_skipWait;
		_skipWait = false;
		if (!_waitingIdle)
			_marked.clear();
		_idleDeadline = g_system->getMillis() + (a ? a : 120000);
	} else if (cmd == "move") {
		pushMouse(Common::EVENT_MOUSEMOVE, a, b);
	} else if (cmd == "click" || cmd == "rclick") {
		const bool left = cmd == "click";
		pushMouse(Common::EVENT_MOUSEMOVE, a, b);
		pushMouse(left ? Common::EVENT_LBUTTONDOWN : Common::EVENT_RBUTTONDOWN, a, b);
		pushMouse(left ? Common::EVENT_LBUTTONUP : Common::EVENT_RBUTTONUP, a, b);
	} else if (cmd == "press" || cmd == "release") {
		pushMouse(Common::EVENT_MOUSEMOVE, a, b);
		pushMouse(cmd == "press" ? Common::EVENT_LBUTTONDOWN : Common::EVENT_LBUTTONUP, a, b);
	} else if (cmd == "rpress" || cmd == "rrelease") {
		pushMouse(Common::EVENT_MOUSEMOVE, a, b);
		pushMouse(cmd == "rpress" ? Common::EVENT_RBUTTONDOWN : Common::EVENT_RBUTTONUP, a, b);
	} else if (cmd == "clickspot") {
		Common::Point point;
		if (!scripts->testSpotCenter((uint)a, point))
			return false;
		pushMouse(Common::EVENT_MOUSEMOVE, point.x, point.y);
		pushMouse(Common::EVENT_LBUTTONDOWN, point.x, point.y);
		pushMouse(Common::EVENT_LBUTTONUP, point.x, point.y);
	} else if (cmd == "clickname") {
		// clickname LABEL: click the centre of the first hotspot with that label (as `where` lists them).
		if (args.size() < 2)
			return false;
		Common::Point point;
		bool found = false;
		for (uint i = 0; i < 64 && !found; ++i)
			found = scripts->testSpotCenter(i, point) && scripts->testSpotLabel(i).equalsIgnoreCase(args[1]);
		if (!found) {
			_skipWait = true; // the following waitidle has nothing to wait for
			return false;
		}
		pushMouse(Common::EVENT_MOUSEMOVE, point.x, point.y);
		pushMouse(Common::EVENT_LBUTTONDOWN, point.x, point.y);
		pushMouse(Common::EVENT_LBUTTONUP, point.x, point.y);
	} else if (cmd == "key") {
		// key CODE [ASCII]: ScummVM keycode number, and ASCII value when it differs.
		Common::Event event;
		event.type = Common::EVENT_KEYDOWN;
		event.kbd = Common::KeyState((Common::KeyCode)a, args.size() > 2 ? b : a);
		g_system->getEventManager()->pushEvent(event);
		event.type = Common::EVENT_KEYUP;
		g_system->getEventManager()->pushEvent(event);
	} else if (cmd == "shot") {
		saveShot(args.size() > 1 ? args[1] : Common::String("shot.png"));
	} else if (cmd == "where") {
		report("where " + scripts->testDescribe());
	} else if (cmd == "flag") {
		if (args.size() > 2)
			_engine->getMilestones()->set(a, b != 0, "test-script");
		report(Common::String::format("flag %d=%d", a, _engine->getMilestones()->isSet(a) ? 1 : 0));
	} else if (cmd == "scene") {
		scripts->testQueueScene(args.size() > 1 ? args[1] : Common::String(),
			args.size() > 2 ? args[2] : Common::String());
	} else if (cmd == "action") {
		scripts->_testAction = a;
		scripts->_testActionArgument = b;
	} else if (cmd == "size") {
		Common::File file;
		const bool found = args.size() > 1 && file.open(Common::Path(args[1]));
		report(Common::String::format("%s size %s %d", found ? "ok" : "FAILED",
			args.size() > 1 ? args[1].c_str() : "", found ? (int)file.size() : -1));
	} else if (cmd == "roam") {
		_roamUntil = g_system->getMillis() + a;
		_roamNext = 0;
		_roamStuckSince = 0;
	} else if (cmd == "play") {
		// play MS [SHOT-PREFIX]: automatic player, puzzles solved by "autosolve 1".
		_playUntil = g_system->getMillis() + a;
		_playShots = args.size() > 2 ? args[2] : Common::String();
		_playModalSince = g_system->getMillis();
	} else if (cmd == "aim") {
		// aim MS: during a combat encounter, hold fire on the target the player sees and
		// hold the shield when an attack is coming. Reads state; input is mouse only.
		_aimUntil = g_system->getMillis() + (a ? a : 60000);
	} else if (cmd == "mark") {
		// mark, then an action, then waitidle: wait until the place differs from the marked one.
		_marked = scripts->testDescribe();
	} else if (cmd == "slot") {
		TestHooks::saveSlot = a;
	} else if (cmd == "autosolve") {
		TestHooks::autosolve = a != 0;
	} else if (cmd == "save" || cmd == "load") {
		const bool save = cmd == "save";
		const Common::Error error = save ? _engine->saveGameState(a, "test") : _engine->loadGameState(a);
		report(Common::String::format("%s %s %d: %s",
			error.getCode() == Common::kNoError ? "ok" : "FAILED",
			cmd.c_str(), a, error.getDesc().c_str()));
	} else if (cmd == "quit") {
		Common::Event event;
		event.type = Common::EVENT_QUIT;
		g_system->getEventManager()->pushEvent(event);
		_active = false;
	} else {
		return false;
	}

	return true;
}

void TestScript::setButtons(bool left, bool right) {
	const Common::Point at = g_system->getEventManager()->getMousePos();
	if (left != _aimLeft)
		pushMouse(left ? Common::EVENT_LBUTTONDOWN : Common::EVENT_LBUTTONUP, at.x, at.y);
	if (right != _aimRight)
		pushMouse(right ? Common::EVENT_RBUTTONDOWN : Common::EVENT_RBUTTONUP, at.x, at.y);
	_aimLeft = left;
	_aimRight = right;
}

void TestScript::aim() {
	if (KjBlobShooter *shooter = KjBlobShooter::s_active) {
		_aimEngaged = true;
		Common::Point target;
		bool singleShot = false;
		const bool seen = shooter->testTarget(target, singleShot);
		if (seen)
			pushMouse(Common::EVENT_MOUSEMOVE, target.x, target.y);
		// Single shots need a release between presses.
		setButtons(seen && !(singleShot && _aimLeft), false);
		return;
	}
	if (KdShootingGallery *gallery = KdShootingGallery::s_active) {
		// Hold fire on a reward target while one is on screen.
		_aimEngaged = true;
		Common::Point target;
		const bool seen = gallery->testTarget(target);
		if (seen)
			pushMouse(Common::EVENT_MOUSEMOVE, target.x, target.y);
		setButtons(seen, false);
		return;
	}
	CombatEncounter *combat = CombatEncounter::s_active;
	if (!combat) {
		setButtons(false, false);
		if (_aimEngaged) {
			// The encounter is over.
			_aimEngaged = false;
			_aimUntil = 0;
		}
		return;
	}
	_aimEngaged = true;
	Common::Point target;
	bool attackSoon = false;
	const bool seen = combat->testTarget(target, attackSoon);
	if (seen)
		pushMouse(Common::EVENT_MOUSEMOVE, target.x, target.y);
	setButtons(seen, attackSoon);
}

void TestScript::service() {
	if (!_active || _servicing)
		return;

	const uint32 now = g_system->getMillis();
	if (_waitingIdle) {
		if (_engine->getScripts()->isAwaitingInteraction() &&
				(_marked.empty() || _engine->getScripts()->testDescribe() != _marked)) {
			_waitingIdle = false;
			_marked.clear();
		} else if (now >= _idleDeadline) {
			report("FAILED waitidle timeout " + _engine->getScripts()->testDescribe());
			_waitingIdle = false;
			_marked.clear();
		} else {
			return;
		}
	}

	if (_roamUntil) {
		if (now < _roamUntil) {
			_servicing = true;
			roam(now);
			_servicing = false;
			return;
		}
		_roamUntil = 0;
	}

	if (_aimUntil) {
		if (now < _aimUntil) {
			aim();
			return;
		}
		_aimUntil = 0;
		setButtons(false, false);
	}

	if (_playUntil) {
		if (now < _playUntil) {
			_servicing = true;
			play(now);
			_servicing = false;
			return;
		}
		_playUntil = 0;
	}

	if (now < _waitUntil)
		return;

	if (_line >= _lines.size() && _follow) {
		// Follow mode: wait for lines appended to the script file.
		_waitUntil = now + 300;
		Common::File file;
		if (file.open(Common::FSNode(ConfMan.getPath("ripper_test"))))
			readLines(file);
		if (_line >= _lines.size())
			return;
	}
	if (_line >= _lines.size()) {
		_active = false;
		report("end of script");
		return;
	}

	const Common::String line = _lines[_line++];
	Common::Array<Common::String> args;
	Common::StringTokenizer tokens(line, " \t");
	while (!tokens.empty())
		args.push_back(tokens.nextToken());

	_servicing = true;
	if (!execute(args))
		report("FAILED line '" + line + "'");
	_servicing = false;

	// One command per 50 ms so that each input reaches a frame.
	const uint32 earliest = g_system->getMillis() + 50;
	if (_waitUntil < earliest)
		_waitUntil = earliest;
}

} // End of namespace Ripper
