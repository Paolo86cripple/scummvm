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
#include "common/tokenizer.h"
#include "common/debug.h"
#include "common/debug-channels.h"
#include "common/events.h"
#include "common/file.h"
#include "common/hashmap.h"
#include "common/fs.h"
#include "common/savefile.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "engines/util.h"
#include "graphics/cursorman.h"
#include "graphics/font.h"
#include "graphics/fontman.h"
#include "image/png.h"
#include "video/smk_decoder.h"

#include "blackdahlia/blackdahlia.h"
#include "blackdahlia/console.h"
#include "blackdahlia/smacker.h"

namespace BlackDahlia {

enum {
	kSaveVersion = 1
};

BlackDahliaEngine::BlackDahliaEngine(OSystem *syst, const ADGameDescription *gameDesc)
	: Engine(syst), _gameDescription(gameDesc), _rnd("blackdahlia"), _console(nullptr),
	  _script(nullptr), _sceneDepth(0), _pendingPc(0), _nextNodeY(0), _nextNodeX(0), _haveNextNode(false),
	  _page(0), _brightness(100), _activeItem(-1), _phoneMode(0), _quit(false), _restoring(false), _hasStill(false), _panoAnim(nullptr), _camZ(400),
	  _clicked(false), _rightClicked(false), _keyPressed(false), _lastKey(0), _curCursor(-1), _cursorFrames(1), _cursorFrame(0), _cursorTime(0), _hoverElem(-1),
	  _font(nullptr), _smallFont(nullptr), _inInventory(false), _showHotspots(false), _invSelect(-1), _invCurrent(-1), _invClose(false), _invSkipScene(false), _compassRefX(0), _compassRefHeading(0),
	  _invScroll(0), _gameScript(nullptr), _music(nullptr), _lightFrame(0), _lightTime(0) {
}

// In player mode the ctl file is read whenever anything pumps events, so
// the scripted player also reaches ScummVM's own dialogs (save, load).
class CtlEventSource : public Common::EventSource {
public:
	CtlEventSource(BlackDahliaEngine *vm) : _vm(vm) {}
	bool pollEvent(Common::Event &event) override {
		_vm->pollCtl();
		return false;
	}
private:
	BlackDahliaEngine *_vm;
};

BlackDahliaEngine::~BlackDahliaEngine() {
	if (_ctlSource) {
		g_system->getEventManager()->getEventDispatcher()->unregisterSource(_ctlSource);
		delete _ctlSource;
	}
	clearCustomCursor();
	clearLightMap();
	stopMusic();
	delete _panoAnim;
	delete _script;
	_movieFrame.free();
}

bool BlackDahliaEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher || f == kSupportsLoadingDuringRuntime || f == kSupportsSavingDuringRuntime;
}

// ---------------------------------------------------------------------------
// Files. The game spreads its data over the installed folder (scripts,
// interface, inventory, music) and one folder per game part (P1A..P6B) that
// originally lived on six CDs. Everything is indexed by file name.

void BlackDahliaEngine::indexFiles(const Common::FSNode &dir, int depth) {
	Common::FSList list;
	if (!dir.getChildren(list, Common::FSNode::kListAll))
		return;
	for (auto &n : list) {
		if (n.isDirectory()) {
			if (depth > 0)
				indexFiles(n, depth - 1);
		} else {
			_files[n.getName()].push_back(n);
		}
	}
}

Common::SeekableReadStream *BlackDahliaEngine::openFile(const Common::String &name, bool warnMissing) {
	Common::String base = name;
	base.replace('/', '\\');
	size_t slash = base.findLastOf('\\');
	if (slash != Common::String::npos)
		base = base.substr(slash + 1);
	for (int i = (int)_mountedPl.size() - 1; i >= 0; i--) {
		if (Common::SeekableReadStream *m = _mountedPl[i]->open(base))
			return m;
	}
	if (_files.contains(base)) {
		Common::SeekableReadStream *s = _files[base][0].createReadStream();
		if (s)
			return s;
	}
	if (warnMissing)
		warning("File '%s' not found", name.c_str());
	return nullptr;
}

bool BlackDahliaEngine::fileExists(const Common::String &name) {
	Common::String base = name;
	base.replace('/', '\\');
	size_t slash = base.findLastOf('\\');
	if (slash != Common::String::npos)
		base = base.substr(slash + 1);
	for (uint i = 0; i < _mountedPl.size(); i++)
		if (_mountedPl[i]->has(base))
			return true;
	return _files.contains(base);
}

// PUZZLE.PL ("2BIL" library): u16 count, u32 directory offset, "2BIL",
// data...; directory = count x { u32 offset, char name[8], char ext[4],
// u32 timestamp }. Entry size = next offset (or directory) - offset.
bool PlArchive::load(const Common::FSNode &node) {
	_node = node;
	_entries.clear();
	Common::SeekableReadStream *s = node.createReadStream();
	if (!s)
		return false;
	uint16 count = s->readUint16LE();
	uint32 dirOfs = s->readUint32LE();
	uint32 magic = s->readUint32BE();
	if (magic != MKTAG('2', 'B', 'I', 'L') || dirOfs > s->size()) {
		delete s;
		return false;
	}
	s->seek(dirOfs);
	Common::Array<Common::Pair<Common::String, uint32> > list;
	for (uint i = 0; i < count && !s->eos(); i++) {
		uint32 ofs = s->readUint32LE();
		char nm[9], ext[5];
		s->read(nm, 8);
		s->read(ext, 4);
		nm[8] = 0;
		ext[4] = 0;
		s->readUint32LE();
		Common::String n(nm);
		if (ext[0])
			n += Common::String(".") + ext;
		list.push_back(Common::Pair<Common::String, uint32>(n, ofs));
	}
	for (uint i = 0; i < list.size(); i++) {
		uint32 end = dirOfs;
		for (uint j = 0; j < list.size(); j++)
			if (list[j].second > list[i].second && list[j].second < end)
				end = list[j].second;
		_entries[list[i].first] = Common::Pair<uint32, uint32>(list[i].second, end - list[i].second);
	}
	delete s;
	return true;
}

Common::SeekableReadStream *PlArchive::open(const Common::String &name) const {
	if (!_entries.contains(name))
		return nullptr;
	const Common::Pair<uint32, uint32> &e = _entries[name];
	Common::SeekableReadStream *s = _node.createReadStream();
	if (!s)
		return nullptr;
	s->seek(e.first);
	Common::SeekableReadStream *m = s->readStream(e.second);
	delete s;
	return m;
}

bool BlackDahliaEngine::mountPuzzleLibrary(const Common::String &path) {
	// "p0\\puzzle.pl": pick the PUZZLE.PL whose folder is P0
	Common::String p = path;
	p.replace('/', '\\');
	int slash = p.findLastOf('\\');
	Common::String file = slash >= 0 ? p.substr(slash + 1) : p;
	Common::String dir;
	if (slash > 0) {
		int s2 = p.substr(0, slash).findLastOf('\\');
		dir = p.substr(s2 + 1, slash - s2 - 1);
	}
	if (!_files.contains(file)) {
		warning("Puzzle library '%s' not found", path.c_str());
		return false;
	}
	for (auto &n : _files[file]) {
		// The folder name comes from the path: on Windows the parent node of
		// a file has an empty display name (its path ends in a backslash).
		if (!dir.empty() && !n.getPath().getParent().baseName().equalsIgnoreCase(dir))
			continue;
		PlArchive *a = new PlArchive();
		if (a->load(n)) {
			debugC(1, kDebugScript, "Puzzle library %s: %s", path.c_str(), n.getPath().toString(Common::Path::kNativeSeparator).c_str());
			_mountedPl.push_back(a);
			return true;
		}
		delete a;
	}
	warning("Puzzle library '%s' not found in folder %s", path.c_str(), dir.c_str());
	return false;
}

void BlackDahliaEngine::unmountPuzzleLibraries() {
	for (uint i = 0; i < _mountedPl.size(); i++)
		delete _mountedPl[i];
	_mountedPl.clear();
}

void BlackDahliaEngine::loadGameText() {
	_gameText.clear();
	Common::SeekableReadStream *s = openFile("gametext.tf");
	if (!s)
		return;
	uint32 n = s->readUint32LE();
	Common::Array<uint32> offs;
	for (uint32 i = 0; i < n && !s->eos(); i++)
		offs.push_back(s->readUint32LE());
	for (uint32 i = 0; i < offs.size(); i++) {
		s->seek(offs[i]);
		Common::String str;
		char c;
		while ((c = s->readByte()) != 0 && !s->eos())
			str += c;
		_gameText.push_back(str);
	}
	delete s;
}

Common::String BlackDahliaEngine::gameText(int idx) const {
	if (idx < 0 || idx >= (int)_gameText.size())
		return Common::String::format("item %d", idx - 199);
	return _gameText[idx];
}

// ---------------------------------------------------------------------------

// Testing aid for scripted playthroughs: with "bd_ctl=<file>" in the config,
// lines appended to that file are run as commands while the game waits for
// input. Answers go to the debug output, prefixed "ctl:".
//   click <hotspot>  point at the hotspot (turning the panorama to it) and click
//   state            the scene and its hotspots
//   pan <x> <y>      turn the panorama
//   flag <n> <v>     set a game flag
void BlackDahliaEngine::pollCtl() {
	if (_ctlBusy)
		return;
	_ctlBusy = true;
	pollCtlFile();
	_ctlBusy = false;
}

void BlackDahliaEngine::pollCtlFile() {
	if (_ctlClickAt.x >= 0 && _ctlIdle) {
		Common::Event ev;
		ev.mouse = _ctlClickAt;
		ev.type = Common::EVENT_LBUTTONDOWN;
		g_system->getEventManager()->pushEvent(ev);
		ev.type = Common::EVENT_LBUTTONUP;
		g_system->getEventManager()->pushEvent(ev);
		_ctlClickAt = Common::Point(-1, -1);
		return;
	}
	if (_ctlPath.empty() || g_system->getMillis() < _ctlNext)
		return;
	_ctlNext = g_system->getMillis() + 100;
	Common::FSNode node(_ctlPath);
	Common::SeekableReadStream *s = node.exists() ? node.createReadStream() : nullptr;
	if (!s)
		return;
	if (s->size() < _ctlOff)
		_ctlOff = 0;
	s->seek(_ctlOff);
	Common::String pending;
	while (!s->eos() && s->pos() < s->size()) {
		Common::String line = s->readLine();
		if (s->err())
			break;
		if (_ctlPlayer) {
			// player input is taken whenever it comes, as from a real mouse
			// and keyboard; one event per poll so the game sees each one
			_ctlOff = s->pos();
			line.trim();
			if (line.empty())
				continue;
			ctlPlayerCommand(line);
			if (!line.hasPrefix("state") && !line.hasPrefix("shot"))
				break;
			continue;
		}
		// stop at the first command that needs the scene to be waiting
		if (!_ctlIdle && !line.hasPrefix("state") && !line.empty())
			break;
		_ctlOff = s->pos();
		line.trim();
		if (!line.empty())
			ctlCommand(line);
		if (line.hasPrefix("click"))
			break;	// one click per poll, so the scene reacts to it first
	}
	delete s;
}

void BlackDahliaEngine::ctlState() {
	debug("ctl: state %s scene '%s' (%s) type %d%s", _scriptFile.c_str(), _scene.name.c_str(), _scene.file.c_str(),
	      _scene.type, _ctlPuzzle ? " puzzle" : _ctlText ? " text" : !_ctlIdle ? " busy" : _activeResume ? " timed" : " idle");
	Common::Array<int> items = heldItems();
	Common::String il;
	for (uint i = 0; i < items.size(); i++)
		il += Common::String::format("%s%d=%s", i ? "|" : "", items[i], gameText(199 + items[i]).c_str());
	debug("ctl: items %s", il.c_str());
	for (uint i = 0; i < _ctlMenu.size(); i++)
		debug("ctl:   %d 'menu%d:%s' on rect 0,0-0,0 cursor 0", i, i + 1, _ctlMenu[i].c_str());
	for (uint i = 0; i < _ctlMap.size(); i++)
		debug("ctl:   %d 'map:%s' %s rect %d,%d-%d,%d cursor 0", i, _ctlMap[i].name.c_str(), _ctlMap[i].live ? "on" : "off",
		      _ctlMap[i].rect.left, _ctlMap[i].rect.top, _ctlMap[i].rect.right, _ctlMap[i].rect.bottom);
	for (uint i = 0; i < _scene.elems.size(); i++) {
		const Element &el = _scene.elems[i];
		if (el.op == 9)
			debug("ctl:   %d '%s' %s rect %d,%d-%d,%d cursor %d", i, el.name.c_str(), el.enabled ? "on" : "off",
			      el.rect.left, el.rect.top, el.rect.right, el.rect.bottom, el.cursor);
	}
	if (groupPassesToPlace()) {
		for (uint i = 0; i < _placeScene.elems.size(); i++) {
			const Element &el = _placeScene.elems[i];
			if (el.op == 9)
				debug("ctl:   %d '%s' %s rect %d,%d-%d,%d cursor %d", 100 + i, el.name.c_str(), el.enabled ? "on" : "off",
				      el.rect.left, el.rect.top, el.rect.right, el.rect.bottom, el.cursor);
		}
	}
	for (uint i = 0; i < _ctlButtons.size(); i++)
		debug("ctl: button '%s' %s rect %d,%d-%d,%d", _ctlButtons[i].name.c_str(), _ctlButtons[i].live ? "on" : "off",
		      _ctlButtons[i].rect.left, _ctlButtons[i].rect.top, _ctlButtons[i].rect.right, _ctlButtons[i].rect.bottom);
	if (_inInventory) {
		Common::Array<int> inv = heldItems();
		for (uint i = 0; i < inv.size() && 24 + (int)i * 16 <= 370; i++)
			debug("ctl: button 'inv:%s%s' on rect 506,%d-630,%d", gameText(199 + inv[i]).c_str(), inv[i] == _invCurrent ? " (current)" : "",
			      24 + i * 16, 24 + (i + 1) * 16);
		debug("ctl: button 'inv-use' on rect 512,398-630,432");
		debug("ctl: button 'inv-exit' on rect 512,433-630,470");
	}
	if (_ctlPuzzle)
		for (uint i = 0; i < _ctlPuzzleInfo.size(); i++)
			debug("ctl: puzzle %s", _ctlPuzzleInfo[i].c_str());
	if (_ctlHit.x >= 0)
		debug("ctl: target %d,%d", _ctlHit.x, _ctlHit.y);	// the shooting target in view
	debug("ctl: pan %d %d mouse %d,%d buttons %d", (int)_view.panX, (int)_view.panY, _mouse.x, _mouse.y,
	      g_system->getEventManager()->getButtonState());
	debug("ctl: panw %d still %d overlay %d", _view.hasPano ? (int)_pano.surf.w : 0, _hasStill ? 1 : 0, g_system->isOverlayVisible() ? 1 : 0);
	// a point in the view with no hotspot under it, nearest the middle:
	// pressing there looks around
	if (!_ctlPuzzle) {
		Common::Point best(-1, -1);
		int bd = INT_MAX;
		for (int y = kViewY + 10; y < kViewY + kViewHeight - 10; y += 5)
			for (int x = kViewX + 10; x < kViewX + kViewWidth - 10; x += 5) {
				if (elementAt(Common::Point(x, y)) >= 0 || (groupPassesToPlace() && elementAtIn(_placeScene, Common::Point(x, y)) >= 0))
					continue;
				int d = (x - 320) * (x - 320) + (y - 240) * (y - 240);
				if (d < bd) {
					bd = d;
					best = Common::Point(x, y);
				}
			}
		debug("ctl: free %d,%d", best.x, best.y);
	}
	// where the pointer would hit each live hotspot now, without turning
	if (!_ctlPuzzle) {
		Common::HashMap<int, Common::Array<Common::Point> > pts;
		for (int y = 0; y < kScreenHeight; y += 4)
			for (int x = 0; x < kScreenWidth; x += 4) {
				int e = elementAt(Common::Point(x, y));
				if (e < 0 && groupPassesToPlace())
					e = elementAtIn(_placeScene, Common::Point(x, y)) >= 0 ? 100 + elementAtIn(_placeScene, Common::Point(x, y)) : -1;
				if (e >= 0)
					pts[e].push_back(Common::Point(x, y));
			}
		for (auto &it : pts) {
			const Common::Array<Common::Point> &a = it._value;
			int sx = 0, sy = 0;
			for (uint i = 0; i < a.size(); i++) {
				sx += a[i].x;
				sy += a[i].y;
			}
			Common::Point c(sx / a.size(), sy / a.size()), best = a[0];
			int bd = INT_MAX;
			for (uint i = 0; i < a.size(); i++) {
				int d = (a[i].x - c.x) * (a[i].x - c.x) + (a[i].y - c.y) * (a[i].y - c.y);
				if (d < bd) {
					bd = d;
					best = a[i];
				}
			}
			debug("ctl:   seen %d at %d,%d (%u points)", it._key, best.x, best.y, a.size());
		}
	}
	debug("ctl: end");
}

// bd_ctl_player=true: the scripted player may only do what a player can do:
// move the mouse, press and release its buttons and keys; and it may read
// the state and take a screenshot. Everything else is refused.
//   move <x> <y> | down | up | rdown | rup | keydown <keycode> [ascii] |
//   keyup <keycode> [ascii] | state | shot <file>
void BlackDahliaEngine::ctlPlayerCommand(const Common::String &line) {
	Common::StringTokenizer tok(line, " ");
	Common::String cmd = tok.nextToken();
	Common::Event ev;
	// the pointer as the event manager has it (the engine's copy is stale
	// while a ScummVM dialog runs)
	ev.mouse = g_system->getEventManager()->getMousePos();
	debug("ctl: > %s", line.c_str());
	if (cmd == "state") {
		ctlState();
	} else if (cmd == "shot") {
		Common::String f = tok.nextToken();
		Common::DumpFile out;
		bool ok = false;
		if (g_system->isOverlayVisible()) {
			Graphics::Surface ov;
			ov.create(g_system->getOverlayWidth(), g_system->getOverlayHeight(), g_system->getOverlayFormat());
			g_system->grabOverlay(ov);
			ok = out.open(Common::Path(f, '/')) && Image::writePNG(out, ov);
			ov.free();
		} else {
			Graphics::Surface *surf = g_system->lockScreen();
			ok = surf && out.open(Common::Path(f, '/')) && Image::writePNG(out, *surf);
			if (surf)
				g_system->unlockScreen();
		}
		debug("ctl: shot %s %s", f.c_str(), ok ? "ok" : "failed");
	} else if (cmd == "move") {
		ev.mouse.x = atoi(tok.nextToken().c_str());
		ev.mouse.y = atoi(tok.nextToken().c_str());
		g_system->warpMouse(ev.mouse.x, ev.mouse.y);
		ev.type = Common::EVENT_MOUSEMOVE;
		g_system->getEventManager()->pushEvent(ev);
	} else if (cmd == "down" || cmd == "up" || cmd == "rdown" || cmd == "rup") {
		ev.type = cmd == "down" ? Common::EVENT_LBUTTONDOWN : cmd == "up" ? Common::EVENT_LBUTTONUP :
		          cmd == "rdown" ? Common::EVENT_RBUTTONDOWN : Common::EVENT_RBUTTONUP;
		g_system->getEventManager()->pushEvent(ev);
	} else if (cmd == "keydown" || cmd == "keyup") {
		ev.type = cmd == "keydown" ? Common::EVENT_KEYDOWN : Common::EVENT_KEYUP;
		ev.kbd.keycode = (Common::KeyCode)atoi(tok.nextToken().c_str());
		Common::String a = tok.nextToken();
		ev.kbd.ascii = a.empty() ? 0 : atoi(a.c_str());
		Common::String fl = tok.nextToken();
		ev.kbd.flags = fl.empty() ? 0 : atoi(fl.c_str());	// Common::KBD_CTRL 1, KBD_ALT 2, KBD_SHIFT 4
		ev.kbdRepeat = false;
		g_system->getEventManager()->pushEvent(ev);
	} else {
		debug("ctl: refused '%s' (player mode)", line.c_str());
	}
}

void BlackDahliaEngine::ctlCommand(const Common::String &line) {
	Common::StringTokenizer tok(line, " ");
	Common::String cmd = tok.nextToken();
	if (cmd == "state") {
		ctlState();
	} else if (cmd == "pan") {
		_view.panX = atoi(tok.nextToken().c_str());
		_view.panY = atoi(tok.nextToken().c_str());
		renderFrame();
	} else if (cmd == "save") {
		int slot = atoi(tok.nextToken().c_str());
		if (!canSaveGameStateCurrently()) {
			debug("ctl: save %d refused (not at a node)", slot);
			return;
		}
		Common::Error e = saveGameState(slot, Common::String::format("wt %d", slot), false);
		debug("ctl: save %d %s", slot, e.getCode() == Common::kNoError ? "ok" : "failed");
	} else if (cmd == "getflag") {
		int a = atoi(tok.nextToken().c_str());
		int b = atoi(tok.nextToken().c_str());
		for (int n = a; n <= MAX(a, b); n++)
			debug("ctl: flag %d = %d", n, flag(n));
	} else if (cmd == "flag") {
		int n = atoi(tok.nextToken().c_str());
		_flags[n] = atoi(tok.nextToken().c_str());
	} else if (cmd == "click") {
		Common::String name = tok.nextToken();
		if (name == "hit") {
			// the shooting gallery: a point on the target in the current frame
			if (_ctlHit.x < 0) {
				debug("ctl: click hit: no target");
				return;
			}
			debug("ctl: click hit at %d,%d", _ctlHit.x, _ctlHit.y);
			g_system->warpMouse(_ctlHit.x, _ctlHit.y);
			_ctlClickAt = _ctlHit;
			return;
		}
		for (uint i = 0; i < _ctlMap.size(); i++) {
			if (!_ctlMap[i].live || !name.equalsIgnoreCase("map:" + _ctlMap[i].name))
				continue;
			Common::Point c((_ctlMap[i].rect.left + _ctlMap[i].rect.right) / 2, (_ctlMap[i].rect.top + _ctlMap[i].rect.bottom) / 2);
			debug("ctl: click %s at %d,%d", name.c_str(), c.x, c.y);
			// point first; the click follows on the next poll, once the map
			// has seen the pointer over the location
			g_system->warpMouse(c.x, c.y);
			Common::Event ev;
			ev.mouse = c;
			ev.type = Common::EVENT_MOUSEMOVE;
			g_system->getEventManager()->pushEvent(ev);
			_ctlClickAt = c;
			return;
		}
		int idx = -1;
		const Scene *sc = &_scene;
		for (uint i = 0; i < _scene.elems.size(); i++)
			if (_scene.elems[i].op == 9 && _scene.elems[i].enabled && _scene.elems[i].name.equalsIgnoreCase(name))
				idx = i;
		if (idx < 0 && groupPassesToPlace()) {
			// a group without hotspots: the place's take the pointer
			sc = &_placeScene;
			for (uint i = 0; i < _placeScene.elems.size(); i++)
				if (_placeScene.elems[i].op == 9 && _placeScene.elems[i].enabled && _placeScene.elems[i].name.equalsIgnoreCase(name))
					idx = i;
		}
		if (idx < 0) {
			debug("ctl: click %s: no such hotspot", name.c_str());
			return;
		}
		const Common::Rect &r = sc->elems[idx].rect;
		if (_view.hasPano && _pano.surf.w) {
			int W = _pano.surf.w;
			_view.panX = (((r.left + r.right) / 2) % W + W) % W;
			_view.panY = CLIP<int>((r.top + r.bottom) / 2 - kViewHeight / 2, 0, MAX(0, (int)_pano.surf.h - kViewHeight));
			renderFrame();
		}
		// the point nearest the middle of the hotspot that the pointer test
		// gives to it (another hotspot may lie on top of part of it)
		Common::Point mid((r.left + r.right) / 2, (r.top + r.bottom) / 2), best(-1, -1);
		int bestD = INT_MAX;
		for (int y = 0; y < kScreenHeight; y += 3) {
			for (int x = 0; x < kScreenWidth; x += 3) {
				if (sc == &_scene ? elementAt(Common::Point(x, y)) != idx :
				    (elementAt(Common::Point(x, y)) >= 0 || elementAtIn(_placeScene, Common::Point(x, y)) != idx))
					continue;
				Common::Point p;
				hitTest(Common::Point(x, y), p);
				int d = (p.x - mid.x) * (p.x - mid.x) + (p.y - mid.y) * (p.y - mid.y);
				if (_view.hasPano)
					d = (x - kViewX - kViewWidth / 2) * (x - kViewX - kViewWidth / 2) + (y - kViewY - kViewHeight / 2) * (y - kViewY - kViewHeight / 2);
				if (d < bestD) {
					bestD = d;
					best = Common::Point(x, y);
				}
			}
		}
		if (best.x < 0) {
			debug("ctl: click %s: covered by other hotspots", name.c_str());
			return;
		}
		debug("ctl: click %s at %d,%d", name.c_str(), best.x, best.y);
		g_system->warpMouse(best.x, best.y);
		Common::Event ev;
		ev.mouse = best;
		ev.type = Common::EVENT_MOUSEMOVE;
		g_system->getEventManager()->pushEvent(ev);
		ev.type = Common::EVENT_LBUTTONDOWN;
		g_system->getEventManager()->pushEvent(ev);
		ev.type = Common::EVENT_LBUTTONUP;
		g_system->getEventManager()->pushEvent(ev);
	} else {
		debug("ctl: unknown command '%s'", line.c_str());
	}
}

bool BlackDahliaEngine::pollEvents() {
	pollCtl();
	_clicked = _rightClicked = _keyPressed = false;
	_lastKey = 0;
	_lastKeyFlags = 0;
	_lastKeyCode = 0;
	bool any = false;
	Common::Event ev;
	while (g_system->getEventManager()->pollEvent(ev)) {
		switch (ev.type) {
		case Common::EVENT_MOUSEMOVE:
			_mouse = ev.mouse;
			break;
		case Common::EVENT_LBUTTONDOWN:
			_mouse = ev.mouse;
			_clicked = any = true;
			break;
		case Common::EVENT_RBUTTONDOWN:
			_mouse = ev.mouse;
			_rightClicked = any = true;
			break;
		case Common::EVENT_KEYDOWN:
			// a held Esc/Space/Enter (used to skip a movie) must not repeat
			// into whatever follows the movie, e.g. leave the puzzle it opens
			if (ev.kbdRepeat && (ev.kbd.keycode == Common::KEYCODE_ESCAPE || ev.kbd.keycode == Common::KEYCODE_SPACE ||
			                     ev.kbd.keycode == Common::KEYCODE_RETURN || ev.kbd.keycode == Common::KEYCODE_KP_ENTER))
				break;
			_keyPressed = any = true;
			_lastKeyFlags = ev.kbd.flags;
			_lastKeyCode = ev.kbd.keycode;
			if (ev.kbd.keycode == Common::KEYCODE_ESCAPE)
				_lastKey = 27;
			else if (ev.kbd.ascii)
				_lastKey = ev.kbd.ascii;
			else
				_lastKey = ev.kbd.keycode;
			if (ev.kbd.keycode == Common::KEYCODE_TAB) {
				_showHotspots = !_showHotspots;
				_keyPressed = any = false;
			}
			if (ev.kbd.keycode == Common::KEYCODE_d && (ev.kbd.flags & Common::KBD_CTRL) && !_ctlPlayer) {
				_console->attach();
				_keyPressed = any = false;
			}
			break;
		default:
			break;
		}
	}
	updateMusic();
	if (_restoring)
		any = true;
	return any;
}

Common::Array<int> BlackDahliaEngine::heldItems() const {
	Common::Array<int> items;
	for (int i = 0; i < 60; i++)
		if (hasItem(i))
			items.push_back(i);
	return items;
}

ExecResult BlackDahliaEngine::inventoryPanelClick() {
	Common::Array<int> items = heldItems();
	if (_mouse.x >= 500 && _mouse.y >= 20 && _mouse.y < 380) {
		int idx = (_mouse.y - 24) / 16;
		if (idx >= 0 && idx < (int)items.size() && items[idx] != _invCurrent) {
			_invSelect = items[idx];
			return kExecReturn;
		}
		return kExecDone;
	}
	if (Common::Rect(512, 398, 630, 432).contains(_mouse)) { // Use
		// bd_win 0x408bb4: Use applies the item to the current place at
		// once. If the item works here it is marked used (flag 160 + item),
		// the inventory closes and the scene's "use_inventory<c>" handler runs;
		// otherwise the inventory stays open.
		char suffix = 0;
		if (_invCurrent >= 0 && itemUsableHere(_invCurrent, suffix)) {
			debugC(1, kDebugScript, "Use item %d here: use_inventory%c", _invCurrent, suffix ? suffix : ' ');
			_flags[160 + _invCurrent] = 1;
			_invUseHandler = "use_inventory";
			if (suffix)
				_invUseHandler += suffix;
			_invClose = true;
			return kExecReturn;
		}
		debugC(1, kDebugScript, "Use item %d: not here (%s)", _invCurrent, _invGameScene.c_str());
		playWav("noinv.wav", Common::String(), false);
		return kExecDone;
	}
	if (Common::Rect(512, 433, 630, 470).contains(_mouse)) { // Exit
		_invClose = true;
		return kExecReturn;
	}
	return kExecDone;
}

ExecResult BlackDahliaEngine::inventory() {
	if (_inInventory)
		return kExecDone;
	Common::Array<int> items = heldItems();
	if (items.empty()) {
		playWav("noinv.wav", Common::String(), false);
		return kExecDone;
	}
	Common::SeekableReadStream *s = openFile("inventor.aex");
	if (!s)
		return kExecDone;
	AexScript *inv = new AexScript();
	inv->load(s, "inventor.aex");
	delete s;

	_gameScript = _script;
	_invGameScene = _scene.type == kSceneGroup && !_placeScene.name.empty() ? _placeScene.name : _scene.name;
	_invUseHandler.clear();
	_inInventory = true;
	_invClose = false;
	_invSelect = -1;
	if (!hasItem(_invCurrent) || _invCurrent < 0)
		_invCurrent = items[0];
	stopMusic();
	ExecResult r = kExecDone;
	ViewState saved;
	saved.hasCloseup = _view.hasCloseup;
	if (_view.hasCloseup)
		saved.closeup.copyFrom(_view.closeup);
	while (!shouldStop()) {
		_view.closeup.create(kScreenWidth, kScreenHeight, _format);
		_view.closeup.clear(_format.RGBToColor(0, 0, 0));
		_view.hasCloseup = true;
		_script = inv;
		_invSkipScene = false;
		runInventoryPuzzle(_invCurrent);
		if (_restoring) {
			r = kExecLoad;
			break;
		}
		if (_invSkipScene) {
			if (_invClose || _invSelect < 0)
				break;
			_invCurrent = _invSelect;
			_invSelect = -1;
			continue;
		}
		_view.closeup.clear(_format.RGBToColor(0, 0, 0));
		// bd_win 0x408a82: the Blueprint (item 37) opens the train map (0x41b95a)
		// in the inventory; its examination scene runs when the player leaves
		// it with Escape
		if (_invCurrent == 37) {
			r = mapScreen(7, true);
			if (r != kExecDone)
				break;
			if (_invClose)
				break;
			if (_invSelect >= 0) {
				_invCurrent = _invSelect;
				_invSelect = -1;
				continue;
			}
		}
		uint16 pc = inv->findScene(Common::String::format("inv%d", _invCurrent));
		if (pc) {
			r = runScene(pc, true);
			// bd_win 0x408be6: in the inventory, do_function 999 from the
			// bag of runes (item 4) opens the rune puzzle (0x4388b2)
			// instead of ending the game
			if (r == kExecRestart && _invCurrent == 4) {
				r = runePuzzle();
				if (r == kExecDone && !_invClose && _invSelect < 0)
					continue;
			}
		} else {
			// no examination scene for this item: just the list
			r = kExecDone;
			while (!shouldStop()) {
				setCursor(0);
				renderFrame();
				if (pollEvents()) {
					if (_restoring) {
						r = kExecLoad;
						break;
					}
					if (_clicked && inventoryPanelClick() == kExecReturn)
						break;
					if (_rightClicked) {
						_invClose = true;
						break;
					}
				}
				g_system->delayMillis(10);
			}
		}
		if (r != kExecDone)
			break;
		if (_invClose || _invSelect < 0)
			break;
		_invCurrent = _invSelect;
		_invSelect = -1;
	}
	_script = _gameScript;
	delete inv;
	_inInventory = false;
	_view.hasCloseup = saved.hasCloseup;
	if (saved.hasCloseup)
		_view.closeup.copyFrom(saved.closeup);
	if (!_musicName.empty())
		playMusic(_musicName);
	renderFrame();
	if (r == kExecDone && !_invUseHandler.empty()) {
		Common::String h = _invUseHandler;
		_invUseHandler.clear();
		r = runNamedHandler(h);
	}
	return r;
}

// bd_win 0x408e74: may the item be used here? Its use text (GAMETEXT
// 0x104 + item, 1-based) reads [~[!]cond~][c:]places, where places is one
// name or "/a/b/...", matched against the game scene's name, and c picks the
// scene's "use_inventory<c>" handler. Without a condition the item works
// until it has been used (flag 160 + item); "~n~" needs flag n set,
// "~name~" needs movie/sound name played, "!" inverts, "~~" always works.
// The case file (item 1) does not work while it is being examined (inv1a).
bool BlackDahliaEngine::itemUsableHere(int item, char &suffix) {
	suffix = 0;
	Common::String t = gameText(259 + item);
	uint p = 0;
	bool hasCond = false, negate = false;
	Common::String cond;
	if (p < t.size() && t[p] == '~') {
		hasCond = true;
		p++;
		if (p < t.size() && t[p] == '!') {
			negate = true;
			p++;
		}
		while (p < t.size() && t[p] != '~')
			cond += t[p++];
		p++;
	}
	if (p + 1 < t.size() && t[p + 1] == ':') {
		suffix = t[p];
		p += 2;
	}
	Common::StringArray places;
	if (p < t.size() && t[p] == '/') {
		Common::String cur;
		for (p++; p <= t.size(); p++) {
			if (p == t.size() || t[p] == '/') {
				places.push_back(cur);
				cur.clear();
			} else {
				cur += t[p];
			}
		}
	} else if (p < t.size()) {
		places.push_back(t.substr(p));
	}
	const int condFlag = atoi(cond.c_str());
	for (uint i = 0; i < places.size(); i++) {
		if (!_invGameScene.equalsIgnoreCase(places[i]))
			continue;
		if (item == 1 && _scene.name.equalsIgnoreCase("inv1a"))
			continue;
		bool ok;
		if (!hasCond)
			ok = flag(160 + item) == 0;
		else if (condFlag)
			ok = negate ? flag(condFlag) == 0 : flag(condFlag) != 0;
		else if (!cond.empty())
			ok = negate ? !hasPlayed(cond) : hasPlayed(cond);
		else
			ok = true;
		if (ok)
			return true;
	}
	return false;
}

ExecResult BlackDahliaEngine::toolbar() {
	if (!(_toolbarMask & 0xff))
		return kExecDone; // "toolbar" 0: no game menu at all
	PalImage tb;
	if (!loadImage("tb0.bbm", tb))
		return kExecDone;
	PalImage hl[8];
	for (int i = 0; i < 8; i++)
		loadImage(Common::String::format("tb%d.bbm", i + 1), hl[i]);
	int x = CLIP<int>(_mouse.x - tb.surf.w / 2, 0, kScreenWidth - tb.surf.w);
	int y = CLIP<int>(_mouse.y - tb.surf.h / 2, 0, kScreenHeight - tb.surf.h);
	setCursor(0);
	_statusText.clear();
	int choice = -1;
	while (!shouldStop()) {
		renderFrame();
		blitPal(_screen, tb, x, y);
		int idx = -1;
		Common::Rect r(x, y, x + tb.surf.w, y + tb.surf.h);
		if (r.contains(_mouse) && _mouse.y >= y + 18 && _mouse.y < y + 18 + 8 * 18) {
			idx = CLIP((_mouse.y - y - 18) / 18, 0, 7);
			// script var "toolbar": bit n enables entry n (0x418e9e)
			// (0x415814), and the world map needs a map for this place
			if (!(_toolbarMask & (1 << idx)) || (idx == 2 && _mapNum == 0))
				idx = -1;
			if (idx >= 0 && hl[idx].surf.getPixels())
				blitPal(_screen, hl[idx], x + (tb.surf.w - hl[idx].surf.w) / 2, y + 18 + idx * 18);
		}
		updateScreen();
		static const char *const tbNames[8] = { "options", "inventory", "worldmap", "notebook", "help", "restore", "save", "exit" };
		_ctlButtons.clear();
		for (int i = 0; i < 8; i++) {
			CtlButton b;
			b.name = Common::String("tb:") + tbNames[i];
			b.rect = Common::Rect(x, y + 18 + i * 18, x + tb.surf.w, y + 36 + i * 18);
			b.live = (_toolbarMask & (1 << i)) && !(i == 2 && _mapNum == 0);
			_ctlButtons.push_back(b);
		}
		_ctlIdle = true;
		bool tbEv = pollEvents();
		_ctlIdle = false;
		_ctlButtons.clear();
		if (tbEv) {
			if (_restoring)
				return kExecLoad;
			if (_clicked) {
				choice = idx;
				break;
			}
			if (_rightClicked || _keyPressed)
				break;
		}
		g_system->delayMillis(10);
	}
	renderFrame();
	return toolbarItem(choice);
}

ExecResult BlackDahliaEngine::toolbarItem(int choice) {
	switch (choice) {
	case 0: // options
		openMainMenuDialog();
		break;
	case 1:
		return inventory();
	case 2:
		return worldMap();
	case 3:
		notebook();
		break;
	case 4:
		showHelp();
		break;
	case 5:
		loadGameDialog();
		break;
	case 6:
		saveGameDialog();
		break;
	case 7: {
		Common::StringArray q;
		q.push_back("Quit the game");
		if (showMenu(q, "", true, "Keep playing.") == 0) {
			// bd_win 0x402139: unless the script said EXIT_SAVE 0, the game
			// is saved on the way out so "Continue" can pick it up
			if (_exitSave)
				saveGameState(getAutosaveSlot(), "Exit save", true);
			_quit = true;
		}
		break;
	}
	default:
		break;
	}
	if (_restoring)
		return kExecLoad;
	return kExecDone;
}

void BlackDahliaEngine::applyGameSettings() {
	_edgeScroll = ConfMan.hasKey("bd_edge_scroll") && ConfMan.getBool("bd_edge_scroll");
}

void BlackDahliaEngine::resetGame() {
	_flags.clear();
	_vars.clear();
	_played.clear();
	_soundFiles.clear();
	_activeItem = -1;
	_invCurrent = -1;
	_haveNextNode = false;
	_prevScript.clear();
	_brightness = 100;
	_mapNum = 0;
	_musicVolume = 100;
	_musicFadeDelay = _musicFadeTime = 0;
	_musicFadeActive = false;
	_musicNoRestore = false;
	_helpTopic = 0;
	_defaultCursor = 0;
	_exitSave = true;
	_toolbarMask = 0xff;
	stopMusic();
	stopAllSounds();
	freePanorama();
	_view.hasCloseup = false;
}

// ---------------------------------------------------------------------------

/**
 * Title menu (bd_win 0x402685). MAINMENU.SMK is a looping animated backdrop at
 * (20,15) with the six entries drawn in; MENU0..5.BBM are their highlighted
 * versions, drawn over each frame at the positions in the table at 0x496378
 * (row, column pairs relative to the 600x450 view).
 */
int BlackDahliaEngine::titleMenu() {
	_view.hasPano = false;
	_view.closeup.create(kScreenWidth, kScreenHeight, _format);
	_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	_view.hasCloseup = true;
	_statusText.clear();
	static const int pos[6][2] = { { 212, 398 }, { 249, 326 }, { 287, 354 },
	                               { 324, 442 }, { 362, 410 }, { 399, 511 } };
	PalImage hl[6];
	for (int i = 0; i < 6; i++)
		loadImage(Common::String::format("menu%d.bbm", i), hl[i]);
	Video::SmackerDecoder *dec = new Video::SmackerDecoder();
	if (Common::SeekableReadStream *s = openFile("mainmenu.smk", false)) {
		if (dec->loadStream(s))
			dec->start();
	}
	PalImage frame;
	byte pal[768];
	memset(pal, 0, sizeof(pal));
	uint32 nextFrame = 0;
	int result = 5;
	setCursor(0);
	while (!shouldStop()) {
		uint32 now = g_system->getMillis();
		if (dec->isVideoLoaded() && now >= nextFrame) {
			if (dec->endOfVideo())
				dec->rewind();
			if (const Graphics::Surface *f = dec->decodeNextFrame()) {
				if (const byte *p = dec->getPalette())
					memcpy(pal, p, 768);
				frame.surf.copyFrom(*f);
				memcpy(frame.pal, pal, 768);
				blitPal(_view.closeup, frame, 20, 15);
			}
			uint32 d = dec->getTimeToNextFrame();
			nextFrame = now + (d ? d : 66);
		}
		renderFrame();
		int hover = -1;
		for (int i = 0; i < 6; i++) {
			int x = pos[i][1] + 20, y = pos[i][0] + 15;
			Common::Rect r(x, y, x + hl[i].surf.w, y + hl[i].surf.h);
			if (hl[i].surf.w && r.contains(_mouse)) {
				hover = i;
				blitPal(_screen, hl[i], x, y);
			}
		}
		updateScreen();
		_ctlButtons.clear();
		for (int i = 0; i < 6; i++) {
			int x = pos[i][1] + 20, y = pos[i][0] + 15;
			CtlButton b;
			b.name = Common::String::format("title%d", i);
			b.rect = Common::Rect(x, y, x + hl[i].surf.w, y + hl[i].surf.h);
			b.live = hl[i].surf.w > 0;
			_ctlButtons.push_back(b);
		}
		_ctlIdle = true;
		bool ev = pollEvents();
		_ctlIdle = false;
		_ctlButtons.clear();
		if (ev) {
			if (_restoring) {
				result = 2;
				break;
			}
			if (_clicked && hover >= 0) {
				result = hover;
				break;
			}
			if (_keyPressed && _lastKey == 27)
				break;
		}
		g_system->delayMillis(10);
	}
	delete dec;
	return result;
}

static bool titleScreen(BlackDahliaEngine *vm) {
	while (!vm->shouldStop()) {
		switch (vm->titleMenu()) {
		case 0: // new game
			vm->_restoring = false;
			return true;
		case 1: // continue: the game saved on exit (0x40fb6e), kept in the autosave slot
			if (vm->getSaveFileManager()->exists(vm->getSaveStateName(vm->getAutosaveSlot())) &&
			    vm->loadGameState(vm->getAutosaveSlot()).getCode() == Common::kNoError && vm->_restoring)
				return true;
			// fall through
		case 2: { // restore
			if (!vm->_restoring)
				vm->loadGameDialog();
			if (vm->_restoring)
				return true;
			break;
		}
		case 3:
			vm->openMainMenuDialog();
			break;
		case 4:
			vm->playMovie("bdintro.tsh", Common::String(), -1, -1, false);
			break;
		default:
			return false;
		}
	}
	return false;
}

Common::Error BlackDahliaEngine::run() {
	Graphics::PixelFormat fmt(4, 8, 8, 8, 8, 24, 16, 8, 0);
	Common::List<Graphics::PixelFormat> formats = g_system->getSupportedFormats();
	initGraphics(kScreenWidth, kScreenHeight, formats);
	_format = g_system->getScreenFormat();
	if (_format.bytesPerPixel == 1)
		return Common::kUnsupportedColorMode;
	(void)fmt;
	_screen.create(kScreenWidth, kScreenHeight, _format);
	_console = new Console(this);
	setDebugger(_console);
	// Testing aid: "bd_puzzle=<num> [arg1] [arg2]" in the config runs a
	// hard-coded puzzle as soon as the first scene is interactive.
	// "bd_goto=<script> [scene]" jumps straight to a scene.
	if (ConfMan.hasKey("bd_ctl"))
		_ctlPath = Common::Path(ConfMan.get("bd_ctl"), '/');
	_ctlPlayer = ConfMan.hasKey("bd_ctl_player") && ConfMan.getBool("bd_ctl_player");
	if (_ctlPlayer) {
		debug("ctl: player mode: jumps, flags and puzzle shortcuts are off");
		_ctlSource = new CtlEventSource(this);
		g_system->getEventManager()->getEventDispatcher()->registerSource(_ctlSource, false);
	}
	if (ConfMan.hasKey("bd_goto") && !_ctlPlayer) {
		char script[64] = "", scene[64] = "";
		if (sscanf(ConfMan.get("bd_goto").c_str(), "%63s %63s", script, scene) >= 1) {
			_pendingScript = script;
			_pendingScene = scene;
			_restoring = true;
		}
		// "bd_pan=<x> <y>" points the first panorama there
		if (ConfMan.hasKey("bd_pan") && sscanf(ConfMan.get("bd_pan").c_str(), "%d %d", &_nextNodeX, &_nextNodeY) == 2)
			_haveNextNode = true;
		if (ConfMan.hasKey("bd_map"))
			_mapNum = ConfMan.getInt("bd_map");
		// "bd_flags=<n>,<n>..." sets game flags for the jump
		Common::StringTokenizer tok(ConfMan.get("bd_flags"), ", ");
		while (!tok.empty()) {
			Common::String f = tok.nextToken();
			if (!f.empty())
				_flags[atoi(f.c_str())] = 1;
		}
	}
	if (ConfMan.hasKey("bd_puzzle") && !_ctlPlayer) {
		int n = -1, a = 0, b = 0;
		if (sscanf(ConfMan.get("bd_puzzle").c_str(), "%d %d %d", &n, &a, &b) >= 1) {
			_pendingPuzzle = n;
			_pendingPuzzleArg1 = a;
			_pendingPuzzleArg2 = b;
		}
	}

	_font = FontMan.getFontByUsage(Graphics::FontManager::kBigGUIFont);
	_smallFont = FontMan.getFontByUsage(Graphics::FontManager::kGUIFont);
	if (!ConfMan.hasKey("subtitles"))
		ConfMan.setBool("subtitles", true);
	applyGameSettings();

	// The game folder may hold the installed folder and the disc copies a
	// few levels down (game\CD1\P1A\PUZZLE\P0\PUZZLE.PL), so look deep.
	indexFiles(Common::FSNode(ConfMan.getPath("path")), 8);
	{
		uint count = 0;
		for (auto &f : _files)
			count += f._value.size();
		debugC(1, kDebugScript, "Game folder %s: %u files indexed", ConfMan.getPath("path").toString(Common::Path::kNativeSeparator).c_str(), count);
		if (_files.contains("puzzle.pl"))
			for (auto &n : _files["puzzle.pl"])
				debugC(1, kDebugScript, "  puzzle library %s", n.getPath().toString(Common::Path::kNativeSeparator).c_str());
	}
	// The installed folder (next to bd_win.exe) holds the patched scripts;
	// prefer its copies over those left on the CD images.
	if (_files.contains("bd_win.exe")) {
		Common::String mainDir = _files["bd_win.exe"][0].getParent().getPath().toString();
		for (auto &f : _files) {
			Common::Array<Common::FSNode> &nodes = f._value;
			for (uint i = 1; i < nodes.size(); i++) {
				if (nodes[i].getPath().toString().hasPrefix(mainDir) && !nodes[0].getPath().toString().hasPrefix(mainDir)) {
					SWAP(nodes[0], nodes[i]);
					break;
				}
			}
		}
	}
	if (!fileExists("bd.aex"))
		return Common::Error(Common::kNoGameDataFoundError, "SCRIPT\\BD.AEX");
	loadGameText();
	// bd_win 0x403161: the game's text is SMALL.FNT; the notebook uses CASUAL.FNT
	if (_gameFont.load(openFile("small.fnt")))
		_font = _smallFont = &_gameFont;
	_noteFontPtr = _noteFont.load(openFile("casual.fnt")) ? (const Graphics::Font *)&_noteFont : _font;
	loadImage("inventor.pcx", _invBg);
	setCursor(0);
	CursorMan.showMouse(true);

	// Testing aid: "bd_moviecheck=1" lists the Smacker movies whose first
	// frame does not draw the whole picture (they build on an earlier frame).
	if (ConfMan.hasKey("bd_moviecheck")) {
		Graphics::Surface marker;
		byte pal[768];
		memset(pal, 0, sizeof(pal));
		for (auto &f : _files) {
			const Common::String &n = f._key;
			if (!n.hasSuffix(".smk") && !n.hasSuffix(".ssk"))
				continue;
			Common::SeekableReadStream *ms = openFile(n);
			if (!ms)
				continue;
			// probe the size, then decode frame 0 over a marker frame
			Video::SmackerDecoder probe;
			if (!probe.loadStream(ms))
				continue;
			marker.create(probe.getWidth(), probe.getHeight(), Graphics::PixelFormat::createFormatCLUT8());
			probe.close();
			memset(marker.getPixels(), 0xfe, marker.pitch * marker.h);
			SegmentSmackerDecoder dec(&marker, pal);
			if (dec.loadStream(openFile(n))) {
				dec.start();
				const Graphics::Surface *fr = dec.decodeNextFrame();
				int left = 0;
				if (fr && fr->w == marker.w && fr->h == marker.h)
					for (int y = 0; y < fr->h; y++)
						for (int x = 0; x < fr->w; x++)
							left += *(const byte *)fr->getBasePtr(x, y) == 0xfe && *(const byte *)marker.getBasePtr(x, y) == 0xfe;
				if (left > fr->w * fr->h / 100)
					debug("moviecheck: %s first frame leaves %d of %d pixels", n.c_str(), left, fr->w * fr->h);
			}
			marker.free();
		}
		return Common::kNoError;
	}

	// Testing aid: "bd_movie=<file>[,<file>...]" plays movies in turn and quits.
	if (ConfMan.hasKey("bd_movie") && !_ctlPlayer) {
		Common::StringTokenizer tok(ConfMan.get("bd_movie"), ",");
		while (!tok.empty())
			playMovie(tok.nextToken(), Common::String(), -1, -1, false);
		return Common::kNoError;
	}

	if (ConfMan.hasKey("save_slot")) {
		loadGameState(ConfMan.getInt("save_slot"));
	}

	while (!shouldStop()) {
		if (!_restoring) {
			if (!titleScreen(this))
				break;
			if (!_restoring) {
				resetGame();
				_pendingScript = "bd.aex";
				_pendingScene.clear();
			}
		}
		// game loop
		while (!shouldStop()) {
			uint16 pc = 0;
			if (!_pendingScript.empty()) {
				if (!loadScript(_pendingScript)) {
					warning("Cannot load script %s", _pendingScript.c_str());
					_pendingScript.clear();
					break;
				}
				pc = _script->findScene(_pendingScene);
				if (!pc)
					pc = _script->startPc();
				_pendingScript.clear();
				_pendingScene.clear();
			}
			if (!pc)
				break;
			_restoring = false;
			_sceneDepth = 0;
			freePanorama();
			ExecResult r = runScene(pc, false);
			if (r == kExecLoad && !_pendingScript.empty())
				continue;
			break; // restart, quit, or a dead end
		}
		stopMusic();
		stopAllSounds();
		_restoring = _restoring && !_pendingScript.empty();
	}
	return Common::kNoError;
}

// ---------------------------------------------------------------------------
// Saving: the game state is the script, the scene, the flags and variables,
// and the set of movies/sounds already played.

bool BlackDahliaEngine::canLoadGameStateCurrently(Common::U32String *msg) {
	return true;
}

bool BlackDahliaEngine::canSaveGameStateCurrently(Common::U32String *msg) {
	return _script && _sceneDepth == 1 && !_inInventory && _script->findScene(_scene.name) == _scene.pc;
}

static void writeString(Common::WriteStream *s, const Common::String &str) {
	s->writeUint16LE(str.size());
	s->write(str.c_str(), str.size());
}

static Common::String readString(Common::SeekableReadStream *s) {
	uint16 n = s->readUint16LE();
	Common::String str;
	for (uint16 i = 0; i < n; i++)
		str += (char)s->readByte();
	return str;
}

Common::Error BlackDahliaEngine::saveGameStream(Common::WriteStream *s, bool isAutosave) {
	s->writeUint32LE(kSaveVersion);
	writeString(s, _scriptFile);
	writeString(s, _scene.name);
	writeString(s, _prevScript);
	writeString(s, _musicName);
	s->writeSint32LE(_view.hasPano ? (int)_view.panY : -1);
	s->writeSint32LE(_view.hasPano ? (int)_view.panX : -1);
	s->writeUint32LE(_flags.size());
	for (auto &f : _flags) {
		s->writeSint32LE(f._key);
		s->writeSint32LE(f._value);
	}
	s->writeUint32LE(_vars.size());
	for (auto &v : _vars) {
		writeString(s, v._key);
		s->writeSint32LE(v._value);
	}
	s->writeUint32LE(_played.size());
	for (auto &p : _played)
		writeString(s, p._key);
	s->writeUint32LE(_soundFiles.size());
	for (auto &p : _soundFiles) {
		writeString(s, p._key);
		writeString(s, p._value);
	}
	// appended after version 1's data: older saves have ScummVM's own
	// metadata here, hence the tag
	s->writeUint32BE(MKTAG('B', 'D', 'M', 'P'));
	s->writeSint32LE(_mapNum);
	return Common::kNoError;
}

Common::Error BlackDahliaEngine::loadGameStream(Common::SeekableReadStream *s) {
	if (s->readUint32LE() != kSaveVersion)
		return Common::kReadingFailed;
	// scene lighting and cursor overrides are set up again by the scripts
	_compassScript.clear();
	_dwellPc = 0;
	_clickCountPc = 0;
	clearTray();
	clearLightMap();
	_lightTable.clear();
	_cursorOverride.clear();
	_curCursor = -1;
	Common::String script = readString(s);
	Common::String scene = readString(s);
	Common::String prev = readString(s);
	Common::String music = readString(s);
	int y = s->readSint32LE();
	int x = s->readSint32LE();
	resetGame();
	uint32 n = s->readUint32LE();
	for (uint32 i = 0; i < n; i++) {
		int k = s->readSint32LE();
		_flags[k] = s->readSint32LE();
	}
	n = s->readUint32LE();
	for (uint32 i = 0; i < n; i++) {
		Common::String k = readString(s);
		_vars[k] = s->readSint32LE();
		if (k.equalsIgnoreCase("help"))
			_helpTopic = _vars[k];
		else if (k.equalsIgnoreCase("cursor"))
			_defaultCursor = _vars[k];
		else if (k.equalsIgnoreCase("EXIT_SAVE"))
			_exitSave = _vars[k] != 0;
		else if (k.equalsIgnoreCase("toolbar"))
			_toolbarMask = _vars[k];
	}
	n = s->readUint32LE();
	for (uint32 i = 0; i < n; i++)
		_played[readString(s)] = true;
	n = s->readUint32LE();
	for (uint32 i = 0; i < n; i++) {
		Common::String k = readString(s);
		_soundFiles[k] = readString(s);
	}
	if (s->pos() + 8 <= s->size() && s->readUint32BE() == MKTAG('B', 'D', 'M', 'P'))
		_mapNum = s->readSint32LE();
	else
		_mapNum = mapForScript(script);
	_pendingScript = script;
	_pendingScene = scene;
	_prevScript = prev;
	if (x >= 0) {
		_nextNodeX = x;
		_nextNodeY = y;
		_haveNextNode = true;
	}
	if (!music.empty())
		playMusic(music);
	_musicName = music;
	_restoring = true;
	return Common::kNoError;
}

} // End of namespace BlackDahlia
