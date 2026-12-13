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
#include "common/debug.h"
#include "common/debug-channels.h"
#include "common/events.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "engines/util.h"
#include "graphics/cursorman.h"
#include "graphics/wincursor.h"

#include "riana/detection.h"
#include "riana/movie.h"
#include "riana/riana.h"
#include "riana/test_script.h"

namespace Riana {

static const uint32 kAny = MKTAG('?', '?', '?', '?');
static const uint32 kAll = MKTAG('A', 'L', 'L', ' ');
static const uint32 kClass = MKTAG('C', 'L', 'A', 'S');
static const uint32 kProp = MKTAG('P', 'R', 'O', 'P');
static const uint32 kLotId = MKTAG('l', 'o', 't', 'p');
static const uint32 kSaveMagic = MKTAG('R', 'I', 'A', 'N');
static const uint32 kSaveVersion = 1;

RianaEngine::RianaEngine(OSystem *syst, const ADGameDescription *desc) : Engine(syst), _desc(desc), _random("riana"),
	_test(nullptr), _disc(0), _suspend(0), _clears(0), _lastPass(0), _hasTarget(false), _switching(false),
	_cursor(nullptr), _lastSkip(0), _fast(false), _trace(false), _fastTicks(0), _clockBase(0), _gameSave(false), _saveWanted(false),
	_pendingLoad(nullptr) {
	_emo[0] = _emo[1] = 0;
	_testSlot = -1;
}

RianaEngine::~RianaEngine() {
	delete _test;
	for (Prop *p : _props)
		delete p;
	for (Prop *p : _globals)
		delete p;
	if (_pendingLoad) {
		for (Prop *p : _pendingLoad->props)
			delete p;
		delete _pendingLoad;
	}
	_screen.free();
	_background.free();
}

bool RianaEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher || f == kSupportsLoadingDuringRuntime || f == kSupportsSavingDuringRuntime;
}

void RianaEngine::pauseEngineIntern(bool pause) {
	Engine::pauseEngineIntern(pause);
	for (Prop *p : _props)
		if (p->_cls == MKTAG('Q', 'M', 'O', 'V') && ((MovieProp *)p)->movie())
			((MovieProp *)p)->movie()->pause(pause);
}

//
// Time
//

uint32 RianaEngine::ticks() const {
	if (_fast)
		return _fastTicks;
	return _clockBase + (uint32)((uint64)getTotalPlayTime() * 60 / 1000);
}

uint32 RianaEngine::millis() const {
	if (_fast)
		return (uint32)((uint64)_fastTicks * 1000 / 60);
	return (uint32)((uint64)_clockBase * 1000 / 60) + getTotalPlayTime();
}

void RianaEngine::setFast(bool fast) {
	if (fast == _fast)
		return;
	const uint32 now = ticks();
	_fast = fast;
	if (fast)
		_fastTicks = now;
	else
		_clockBase = now - (uint32)((uint64)getTotalPlayTime() * 60 / 1000);
}

//
// Files
//

Common::SeekableReadStream *RianaEngine::openFile(const Common::String &name, bool scene) {
	Common::String path = name;
	if (path.hasPrefix(":"))
		path.deleteChar(0);
	if (scene)
		path += ".scn";
	const Common::Path full(path, ':');
	const Common::Path base(full.baseName());
	for (int i = 0; i < 3; i++) {
		const int disc = i == 0 ? _disc : (i <= _disc ? i - 1 : i);
		Common::SeekableReadStream *s = nullptr;
		if (_data[disc])
			s = _data[disc]->createReadStreamForMember(full);
		for (int k = 0; k < 2 && !s && !scene; k++)
			if (_local[disc][k])
				s = _local[disc][k]->createReadStreamForMember(base);
		if (!s)
			continue;
		if (scene && disc != _disc) {
			debugC(1, kDebugGeneral, "Disc %d", disc + 1);
			_disc = disc;
		}
		return s;
	}
	return nullptr;
}

Movie *RianaEngine::openMovie(const Common::String &name) {
	Movie *movie = new Movie(this);
	if (movie->open(name))
		return movie;
	warning("Cannot open the movie %s", name.c_str());
	delete movie;
	return nullptr;
}

char RianaEngine::answerDisc(const Prop &asker) {
	bool wanted[3] = { false, false, false };
	bool any = false;
	for (const Message &t : asker._triggers) {
		for (int i = 0; i < 3; i++) {
			if (t.from == MKTAG('D', 'S', 'K', 'A' + i))
				wanted[i] = any = true;
		}
	}
	if (!any) {
		for (const Condition &c : asker.conditions()) {
			for (const Token &t : c.tokens) {
				for (int i = 0; i < 3; i++) {
					if (t.op == MKTAG('D', 'S', 'K', 'A' + i))
						wanted[i] = any = true;
				}
			}
		}
	}
	if (any && !wanted[_disc]) {
		for (int i = 0; i < 3; i++) {
			if (wanted[i]) {
				_disc = i;
				break;
			}
		}
		debugC(1, kDebugGeneral, "Disc %d", _disc + 1);
	}
	return 'A' + _disc;
}

//
// Messages
//

void RianaEngine::post(const Message &m) {
	_queue.push_back(m);
	if (m.clearBefore || m.clearAfter)
		_clears++;
}

void RianaEngine::click(bool down) {
	LotProp *l = lot();
	if (!l || l->_clickOff)
		return;
	Message m;
	m.sender = l;
	m.toType = kAll;
	m.toId = kAny;
	m.arg = (int32)(((uint32)(uint16)_mouse.x << 16) | (uint16)_mouse.y);
	if (down) {
		if (_cursor)
			m.sender = _cursor;
		m.from = m.sender->_id;
		m.msg = MKTAG('M', 'S', 'D', 'N');
		m.stop = true;
		post(m);
	} else {
		m.from = l->_id;
		m.msg = MKTAG('M', 'S', 'U', 'P');
		post(m);
		m.msg = MKTAG('M', 'M', 'U', 'P');
		m.stop = true;
		post(m);
	}
}

void RianaEngine::skip() {
	LotProp *l = lot();
	if (!l || ticks() - _lastSkip < 60)
		return;
	_lastSkip = ticks();
	Message m;
	m.from = l->_id;
	m.sender = l;
	m.toType = kClass;
	m.toId = MKTAG('Q', 'M', 'O', 'V');
	m.msg = MKTAG('S', 'T', 'M', 'V');
	post(m);
	m.msg = MKTAG('M', 'M', 'N', 'D');
	post(m);
	m.msg = MKTAG('M', 'E', 'N', 'D');
	post(m);
	m.toType = kAll;
	m.toId = kAny;
	m.msg = MKTAG('C', 'H', 'E', 'A');
	post(m);
}

void RianaEngine::broadcast(Message m) {
	if (_trace) {
		Common::String text = Common::String::format("%u %s <%s> %s %s", ticks(), codeText(m.msg).c_str(),
			codeText(m.from).c_str(), codeText(m.toType).c_str(), codeText(m.toId).c_str());
		if (m.arg)
			text += Common::String::format(" arg %d", m.arg);
		if (m.hasSpec)
			text += " scene " + m.spec.name;
		if (_test)
			_test->log(text);
	}
	for (int i = (int)_props.size() - 1; i >= 0; i--)
		if (_props[i]->receive(m))
			break;
}

bool RianaEngine::dispatchPass() {
	const uint32 now = ticks();
	if (_lastPass == 0)
		_lastPass = now;
	const int32 elapsed = now - _lastPass;
	_lastPass = now;

	while (_clears > 0) {
		_clears--;
		for (uint i = 0; i < _queue.size(); i++) {
			const Message m = _queue[i];
			if (m.clearBefore) {
				for (int k = i; k >= 0; k--)
					if (k == (int)i || codesMatch(_queue[k].msg, m.msg))
						_queue.remove_at(k);
				break;
			}
			if (m.clearAfter) {
				for (int k = (int)_queue.size() - 1; k >= (int)i; k--)
					if (k == (int)i || codesMatch(_queue[k].msg, m.msg))
						_queue.remove_at(k);
				break;
			}
		}
	}

	bool sent = false;
	uint n = _queue.size();
	for (uint i = 0; i < n && i < _queue.size();) {
		_queue[i].when -= elapsed;
		if (_queue[i].when > 0) {
			i++;
			continue;
		}
		Message m = _queue[i];
		_queue.remove_at(i);
		n--;
		m.when = now;
		broadcast(m);
		sent = true;
	}
	return sent;
}

void RianaEngine::dispatch() {
	// The first request for another scene wins: the movies that it stops can
	// ask for one too. The original does at least one pass in a frame, and
	// few more on the computers of its time.
	for (int i = 0; i < 100; i++)
		if (!dispatchPass() || _hasTarget)
			break;
}

bool RianaEngine::movieRuns() const {
	for (Prop *p : _props) {
		if (p->_cls == MKTAG('Q', 'M', 'O', 'V')) {
			const MovieProp *q = (const MovieProp *)p;
			if (q->playing() && q->hasRect())
				return true;
		}
	}
	return false;
}

bool RianaEngine::busy() const {
	return movieRuns() || _hasTarget || !_queue.empty();
}

//
// Scenes
//

LotProp *RianaEngine::lot() const {
	// The lots of earlier scenes can be there too, when they are kept for the way back.
	LotProp *last = nullptr;
	for (Prop *p : _props) {
		if (p->_id == kLotId && p->_cls == MKTAG('L', 'O', 'T', 'P')) {
			last = (LotProp *)p;
			if (last->lot().equalsIgnoreCase(_scene.name))
				break;
		}
	}
	return last;
}

Common::String RianaEngine::lotName() const {
	const LotProp *l = lot();
	return l && !l->lot().empty() ? l->lot() : _scene.name;
}

void RianaEngine::destroy(Prop *p) {
	for (Message &m : _queue)
		if (m.sender == p)
			m.sender = nullptr;
	if (_cursor == p)
		setCursorProp(nullptr);
	for (Prop *q : _props)
		q->forget(p);
	for (Prop *q : _globals)
		q->forget(p);
	delete p;
}

bool RianaEngine::readScene(Common::SeekableReadStream &s, Common::Array<Prop *> &props) {
	SceneReader r(s);
	while (!r.atEnd() && !r.failed()) {
		const uint32 cls = r.tag();
		if (cls == MKTAG('I', 'D', 'W', 'n')) {
			r.spec();
			r.spec();
			r.u32();
			continue;
		}
		Prop *p = Prop::create(this, cls);
		if (!p) {
			r.fail("unknown class " + codeText(cls));
			break;
		}
		p->load(r);
		if (r.failed() || p->isDict())
			delete p;
		else
			props.push_back(p);
	}
	return !r.failed();
}

bool RianaEngine::changeScene(const SceneSpec &spec, bool loading) {
	Common::ScopedPtr<Common::SeekableReadStream> file(openFile(spec.name, true));
	if (!file) {
		warning("No scene %s", spec.name.c_str());
		return false;
	}
	debugC(1, kDebugGeneral, "Scene %s (disc %d)", spec.name.c_str(), _disc + 1);
	if (_test)
		_test->log(Common::String::format("%u scene %s", ticks(), spec.name.c_str()));
	compose(false);

	// Unload
	if (!loading) {
		if (!_switching) {
			if (!spec.name.equalsIgnoreCase(_beforePrevious.name))
				for (Prop *p : _props)
					p->clearTemp();
		} else if (!_previous.name.equalsIgnoreCase(_beforePrevious.name)) {
			for (Prop *p : _props)
				p->markTemp();
		}
		Common::Array<Prop *> old = _props;
		_props.clear();
		for (int i = (int)old.size() - 1; i >= 0; i--) {
			if (old[i]->_persist) {
				_globals.push_back(old[i]);
				old[i] = nullptr;
			}
		}
		for (Prop *p : old)
			if (p)
				destroy(p);
	}

	// Load. Messages that the new props post must not reach the old ones, and cannot: these are gone.
	_scene = spec;
	_hasTarget = false;
	Common::Array<Prop *> props;
	if (!readScene(*file, props))
		warning("Scene %s is damaged", spec.name.c_str());
	_props = props;
	for (int i = (int)_props.size() - 1; i >= 0; i--) {
		for (uint g = 0; g < _globals.size(); g++) {
			Prop *q = _globals[g];
			if (q->_uniqueNum != _props[i]->_uniqueNum || !q->_uniqueLot.equalsIgnoreCase(_props[i]->_uniqueLot))
				continue;
			Prop *old = _props[i];
			_globals.remove_at(g);
			_props[i] = q;
			destroy(old);
			q->clearTemp();
			break;
		}
	}
	while (!_globals.empty()) {
		_props.insert_at(0, _globals[0]);
		_globals.remove_at(0);
	}
	uint n = _props.size();
	for (uint i = 0; i < n;) {
		if (_props[i]->isFloating()) {
			Prop *p = _props[i];
			_props.remove_at(i);
			_props.push_back(p);
			n--;
		} else {
			i++;
		}
	}

	bool drawn = false;
	for (Prop *p : _props) {
		if (p->_cls == MKTAG('B', 'K', 'G', 'N')) {
			if (!drawn && !loading)
				_background.copyFrom(_screen);
			((Background *)p)->draw(_background);
			drawn = true;
		}
	}
	if (!drawn)
		_background.copyFrom(_screen);

	const Common::String name = lotName();
	for (Prop *p : _props)
		p->setupForScene(name);

	_beforePrevious = _previous;
	if (!_switching)
		_previous = spec;
	else
		_switching = false;

	Message m;
	m.from = kLotId;
	m.msg = MKTAG('I', 'N', 'I', 'T');
	m.toType = kAll;
	m.toId = kAny;
	m.sender = lot();
	post(m);
	return true;
}

//
// Screen
//

void RianaEngine::blit(Graphics::Surface &dst, const Picture &pic, const Common::Rect &rect) {
	const Graphics::Surface &src = pic.surface;
	Common::Rect area(rect.left, rect.top, rect.left + src.w, rect.top + src.h);
	area.clip(Common::Rect(dst.w, dst.h));
	if (area.isEmpty())
		return;
	const uint bytes = _format.bytesPerPixel;
	for (int y = area.top; y < area.bottom; y++) {
		const int sy = y - rect.top, sx = area.left - rect.left;
		if (pic.mask.empty()) {
			memcpy(dst.getBasePtr(area.left, y), src.getBasePtr(sx, sy), area.width() * bytes);
			continue;
		}
		const byte *mask = &pic.mask[sy * src.w + sx];
		for (int x = 0; x < area.width(); x++)
			if (mask[x])
				memcpy(dst.getBasePtr(area.left + x, y), src.getBasePtr(sx + x, sy), bytes);
	}
}

void RianaEngine::drawMovie(MovieProp *prop) {
	const Graphics::Surface *frame = prop->movie() ? prop->movie()->frame() : nullptr;
	const Common::Rect &r = prop->_rect;
	if (!frame || r.width() <= 0 || r.height() <= 0)
		return;
	const uint bytes = _format.bytesPerPixel;
	Common::Rect area = r;
	area.clip(Common::Rect(_screen.w, _screen.h));
	const bool same = frame->w == r.width() && frame->h == r.height();
	for (int y = area.top; y < area.bottom; y++) {
		const int sy = same ? y - r.top : (y - r.top) * frame->h / r.height();
		if (same) {
			memcpy(_screen.getBasePtr(area.left, y), frame->getBasePtr(area.left - r.left, sy), area.width() * bytes);
			continue;
		}
		for (int x = area.left; x < area.right; x++)
			memcpy(_screen.getBasePtr(x, y), frame->getBasePtr((x - r.left) * frame->w / r.width(), sy), bytes);
	}
}

void RianaEngine::captureMovie(MovieProp *prop) {
	if (!prop->movie() || !prop->movie()->frame() || _suspend < 0)
		return;
	Graphics::Surface keep;
	keep.copyFrom(_screen);
	_screen.copyFrom(_background);
	for (Prop *p : _props) {
		if (!p->isSprite() || p->isFloating() || !p->_active || !p->_shown)
			continue;
		Sprite *s = (Sprite *)p;
		const Picture *pic = s->visible() ? s->picture() : nullptr;
		if (pic)
			blit(_screen, *pic, s->_rect);
	}
	drawMovie(prop);
	Common::Rect r = prop->_rect;
	r.clip(Common::Rect(_screen.w, _screen.h));
	if (!r.isEmpty())
		_background.copyRectToSurface(_screen, r.left, r.top, r);
	_screen.copyFrom(keep);
	keep.free();
}

const Graphics::Surface &RianaEngine::compose(bool floating) {
	if (_suspend < 0)
		return _screen;
	_screen.copyFrom(_background);
	for (int pass = 0; pass < (floating ? 2 : 1); pass++) {
		// Movies are over the sprites, and the sprites that float over the movies.
		for (Prop *p : _props) {
			if (!p->isSprite() || p->isFloating() != (pass == 1) || !p->_active || !p->_shown)
				continue;
			Sprite *s = (Sprite *)p;
			const Picture *pic = s->visible() ? s->picture() : nullptr;
			if (pic)
				blit(_screen, *pic, s->_rect);
		}
		if (pass == 0) {
			for (Prop *p : _props)
				if (p->_cls == MKTAG('Q', 'M', 'O', 'V') && ((MovieProp *)p)->playing() && ((MovieProp *)p)->hasRect())
					drawMovie((MovieProp *)p);
		}
	}
	return _screen;
}

void RianaEngine::show() {
	if (_suspend >= 0) {
		compose();
		_system->copyRectToScreen(_screen.getPixels(), _screen.pitch, 0, 0, _screen.w, _screen.h);
	}
	_system->updateScreen();
}

void RianaEngine::setCursorProp(Prop *p) {
	_cursor = p;
	CursorMan.showMouse(p == nullptr);
}

//
// Saved games
//

bool RianaEngine::canLoadGameStateCurrently(Common::U32String *msg) {
	return true;
}

bool RianaEngine::canSaveGameStateCurrently(Common::U32String *msg) {
	if (_gameSave)
		return true;
	if (_switching || _suspend < 0 || _scene.name.hasPrefixIgnoreCase(":0Scene") || _scene.name == "Scene0")
		return false;
	// A saved game starts the scene again, as after the save screen of the game, but must not lose a change of scene.
	for (const Message &m : _queue)
		if (m.hasSpec)
			return false;
	for (const Prop *p : _props) {
		// Small movies in a loop are part of some scenes.
		if (p->_cls == MKTAG('Q', 'M', 'O', 'V') && ((const MovieProp *)p)->playing() && p->_rect.width() >= 600 && p->_rect.height() >= 300)
			return false;
	}
	return !_hasTarget;
}

Common::Error RianaEngine::saveGameStream(Common::WriteStream *stream, bool isAutosave) {
	SceneWriter w(*stream);
	w.u32(kSaveMagic);
	w.u32(kSaveVersion);
	const bool menu = !_gameSave;
	w.u32(menu);
	w.u32(_disc);
	w.u32(_switching);
	w.spec(menu ? _scene : _beforePrevious);
	w.spec(_previous);
	w.spec(_beforePrevious);
	w.u32(_emo[0]);
	w.u32(_emo[1]);
	uint32 n = 0;
	for (Prop *p : _props)
		if (menu || p->_persist)
			n++;
	w.u32(n);
	for (Prop *p : _props) {
		if (!menu && !p->_persist)
			continue;
		const bool temp = p->_tempPersist, persist = p->_persist;
		p->markTemp();
		w.tag(p->_cls);
		p->save(w);
		p->_tempPersist = temp;
		p->_persist = persist;
	}
	return stream->err() ? Common::kWritingFailed : Common::kNoError;
}

Common::Error RianaEngine::loadGameStream(Common::SeekableReadStream *stream) {
	// Scene files are read to their end; take the part of the saved game.
	SceneReader r(*stream);
	if (r.u32() != kSaveMagic || r.u32() != kSaveVersion)
		return Common::kReadingFailed;
	SavedGame *g = new SavedGame();
	g->menu = r.u32() != 0;
	g->disc = r.u32();
	g->switching = r.u32() != 0;
	g->target = r.spec();
	g->previous = r.spec();
	g->beforePrevious = r.spec();
	g->emo[0] = r.s32();
	g->emo[1] = r.s32();
	const int suspend = _suspend;
	const uint32 n = r.u32();
	for (uint32 i = 0; i < n && !r.failed(); i++) {
		const uint32 cls = r.tag();
		Prop *p = Prop::create(this, cls);
		if (!p) {
			r.fail("unknown class " + codeText(cls));
			break;
		}
		p->load(r);
		g->props.push_back(p);
	}
	_suspend = suspend;
	if (r.failed() || g->disc < 0 || g->disc > 2) {
		for (Prop *p : g->props)
			delete p;
		delete g;
		return Common::kReadingFailed;
	}
	if (_pendingLoad) {
		for (Prop *p : _pendingLoad->props)
			delete p;
		delete _pendingLoad;
	}
	_pendingLoad = g;
	return Common::kNoError;
}

void RianaEngine::applyLoad() {
	Common::ScopedPtr<SavedGame> g(_pendingLoad);
	_pendingLoad = nullptr;

	_queue.clear();
	_clears = 0;
	_hasTarget = false;
	Common::Array<Prop *> old = _props;
	old.push_back(_globals);
	_props.clear();
	_globals.clear();
	for (Prop *p : old)
		destroy(p);
	setCursorProp(nullptr);

	// The play time is that of the saved game now.
	_lastPass = ticks();
	_lastSkip = 0;
	_suspend = 0;
	_disc = g->disc;
	_emo[0] = g->emo[0];
	_emo[1] = g->emo[1];
	_switching = false;
	_previous = g->previous;
	_beforePrevious = g->beforePrevious;
	// In reverse, as a scene change puts each in front.
	for (int i = (int)g->props.size() - 1; i >= 0; i--) {
		_globals.push_back(g->props[i]);
		if (g->props[i]->_cls == MKTAG('Q', 'M', 'O', 'V'))
			((MovieProp *)g->props[i])->postLoad();
	}
	changeScene(g->target, true);
	if (g->menu) {
		_previous = g->previous;
		_beforePrevious = g->beforePrevious;
	}
	// A cursor that was in use.
	for (Prop *p : _props)
		if (p->_cls == MKTAG('C', 'U', 'R', 'S') && ((Sprite *)p)->visible())
			_cursor = p;
	setCursorProp(_cursor);
}

void RianaEngine::gameLoadDialog() {
	const bool ok = _testSlot >= 0 ? loadGameState(_testSlot).getCode() == Common::kNoError : loadGameDialog();
	if (ok)
		return;
	Message m;
	m.from = MKTAG('L', 'O', 'T', ' ');
	m.msg = MKTAG('L', 'D', 'C', 'N');
	m.toType = kAll;
	m.toId = kAny;
	m.sender = lot();
	post(m);
}

void RianaEngine::gameSaveDialog() {
	// Save at the end of the frame: messages that are already on their way
	// (a persistent prop that sends itself its state again) belong in it.
	_saveWanted = true;
}

void RianaEngine::gameSave() {
	_gameSave = true;
	const bool ok = _testSlot >= 0 ? saveGameState(_testSlot, "test").getCode() == Common::kNoError : saveGameDialog();
	_gameSave = false;
	Message m;
	m.from = MKTAG('L', 'O', 'T', ' ');
	m.msg = ok ? MKTAG('S', 'V', 'O', 'K') : MKTAG('S', 'V', 'C', 'N');
	m.toType = kAll;
	m.toId = kAny;
	m.sender = lot();
	post(m);
}

//
// Main loop
//

void RianaEngine::handleEvents() {
	Common::Event event;
	while (_eventMan->pollEvent(event)) {
		if (_test)
			continue;
		switch (event.type) {
		case Common::EVENT_MOUSEMOVE:
			_mouse = event.mouse;
			break;
		case Common::EVENT_LBUTTONDOWN:
		case Common::EVENT_LBUTTONUP:
			_mouse = event.mouse;
			click(event.type == Common::EVENT_LBUTTONDOWN);
			break;
		case Common::EVENT_KEYDOWN:
			if (event.kbd.keycode == Common::KEYCODE_SPACE)
				skip();
			break;
		default:
			break;
		}
	}
}

bool RianaEngine::frame() {
	const uint32 start = ticks();
	if (_fast)
		_fastTicks++;
	handleEvents();
	for (uint i = 0; i < _props.size(); i++)
		if (_props[i]->_cls == MKTAG('Q', 'M', 'O', 'V'))
			((MovieProp *)_props[i])->idle();
	dispatch();
	if (_saveWanted) {
		_saveWanted = false;
		gameSave();
	}
	for (Prop *p : _props)
		if (p->_active && p->_shown)
			p->move();
	if (!_fast)
		show();
	if (_pendingLoad) {
		applyLoad();
	} else if (_hasTarget) {
		const SceneSpec spec = _target;
		_hasTarget = false;
		if (!changeScene(spec, false))
			_switching = false;
	}
	if (!_fast) {
		while (ticks() == start && !shouldQuit())
			_system->delayMillis(2);
	}
	return !shouldQuit();
}

Common::Error RianaEngine::run() {
	initGraphics(640, 480, nullptr);
	_format = _system->getScreenFormat();
	if (_format.bytesPerPixel == 1)
		return Common::kUnsupportedColorMode;
	_screen.create(640, 480, _format);
	_background.create(640, 480, _format);

	const Common::FSNode root(ConfMan.getPath("path"));
	for (int i = 0; i < 3; i++) {
		const Common::FSNode disc = root.getChild(Common::String::format("disk%d", i + 1));
		if (!disc.isDirectory())
			continue;
		const Common::FSNode data = disc.getChild("GAFTEST"), local = disc.getChild("LOCAL"), xlocal = disc.getChild("XLOCAL");
		if (data.isDirectory())
			_data[i] = Common::SharedPtr<Common::FSDirectory>(new Common::FSDirectory(data, 6));
		if (local.isDirectory())
			_local[i][0] = Common::SharedPtr<Common::FSDirectory>(new Common::FSDirectory(local, 1));
		if (xlocal.isDirectory())
			_local[i][1] = Common::SharedPtr<Common::FSDirectory>(new Common::FSDirectory(xlocal, 1));
	}
	if (!_data[0])
		return Common::Error(Common::kNoGameDataFoundError, "The folder disk1 with the files of the first disc is missing");

	Graphics::Cursor *cursor = Graphics::makeDefaultWinCursor();
	CursorMan.replaceCursor(cursor);
	delete cursor;
	CursorMan.showMouse(true);

	if (ConfMan.hasKey("riana_test")) {
		_test = new TestScript(this);
		if (!_test->load())
			return Common::kNoGameDataFoundError;
	}

	SceneSpec first;
	first.name = "Scene0";
	if (!changeScene(first, false))
		return Common::kNoGameDataFoundError;
	const int slot = ConfMan.hasKey("save_slot") ? ConfMan.getInt("save_slot") : -1;
	if (slot >= 0)
		loadGameState(slot);

	while (frame()) {
		if (_test && !_test->step())
			break;
	}
	return Common::kNoError;
}

} // End of namespace Riana
