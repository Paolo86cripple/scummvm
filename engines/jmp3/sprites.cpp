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
 * Panorama sprites: ops 0x05-0x0b (FUN_00411f60, max 20 per node).
 *
 * The sprite is an XXnodes.arc entry with key state * 1000 + node in the low
 * half of the id. id >> 16 is x and the low half of extra is y (top) in
 * panorama pixels; the high half of extra is the frame count of an animated
 * strip (frames side by side) and the low half of flags its rate, read here
 * as frames per second. Ops 0x05-0x08 and 0x0b load animated strips, 0x09 and 0x0a stills;
 * the second argument (0x05 and 0x09: always 1) is a flag test that shows or
 * hides the sprite.
 */

#include "common/debug.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

void JMP3Engine::clearSprites() {
	for (Sprite &s : _sprites) {
		s.strip->free();
		delete s.strip;
	}
	_sprites.clear();
	if (_panoClean) {
		_panoClean->free();
		delete _panoClean;
		_panoClean = nullptr;
	}
}

void JMP3Engine::addSprite(int16 key, int16 cond, bool animated, bool oneShot, bool reverse) {
	if (_solving || !_pano || _sprites.size() >= 20)
		return;
	NodeArchive::Entry e;
	Graphics::Surface *strip = _nodes.loadSprite(key, _format, e);
	if (!strip) {
		warning("No sprite %d in %snodes.arc", key, _roomCode.c_str());
		return;
	}
	if (!_panoClean) {
		_panoClean = new Graphics::Surface();
		_panoClean->copyFrom(*_pano);
	}
	Sprite s;
	s.strip = strip;
	s.x = e.id >> 16;
	s.y = e.extra & 0xffff;
	s.frames = animated ? MAX<int>(1, e.extra >> 16) : 1;
	s.rate = e.flags & 0xffff;
	s.w = strip->w / s.frames;
	s.cond = cond;
	s.oneShot = oneShot;
	s.reverse = reverse;
	_sprites.push_back(s);
	debugC(1, kDebugNav, "sprite %d at %d,%d: %d frames of %dx%d, rate %d, flag test %d",
	       key, s.x, s.y, s.frames, s.w, strip->h, s.rate, cond);
}

void JMP3Engine::updateSprites() {
	// FUN_00404180: draw the current frame, then step to the next. A one-shot
	// clears its flag when it wraps; a reversible one runs back while the flag
	// is negative; with rate 0 the flag picks the frame.
	if (_sprites.empty() || !_pano || !_panoClean)
		return;
	const uint32 now = (uint32)((uint64)g_system->getMillis() * 60 / 1000);
	bool redrawAll = false;
	for (Sprite &s : _sprites) {
		const bool on = testFlag(s.cond);
		const int8 value = flag(ABS<int>(s.cond) & 0x7ff);
		if (on != s.shown)
			redrawAll = true;
		if (!on)
			continue;
		if (s.dial && s.dialState != dialState(value)) {
			s.dialState = dialState(value);
			drawDial(s);
			redrawAll = true;
		}
		if (s.frames > 1 && s.rate == 0) {
			const int f = CLIP<int>(value - 1, 0, s.frames - 1);
			if (f != s.frame) {
				s.frame = f;
				redrawAll = true;
			}
		} else if (s.frames > 1 && now >= s.next) {
			if (s.drawn) {
				s.frame += s.reverse && value < 0 ? -1 : 1;
				if (s.frame >= s.frames)
					s.frame = 0;
				if (s.frame < 0)
					s.frame = s.frames - 1;
				if (s.oneShot && s.frame == 0)
					flag(ABS<int>(s.cond) & 0x7ff) = 0;
				redrawAll = true;
			}
			s.next = now + 60 / s.rate;
		}
	}
	if (!redrawAll)
		return;
	for (const Sprite &s : _sprites) {
		Common::Rect r(s.x, s.y, s.x + s.w, s.y + s.strip->h);
		r.clip(Common::Rect(_pano->w, _pano->h));
		if (s.shown && !r.isEmpty())
			_pano->copyRectToSurface(*_panoClean, r.left, r.top, r);
	}
	for (Sprite &s : _sprites) {
		s.shown = testFlag(s.cond);
		if (!s.shown)
			continue;
		Common::Rect r(s.x, s.y, s.x + s.w, s.y + s.strip->h);
		r.clip(Common::Rect(_pano->w, _pano->h));
		if (r.isEmpty())
			continue;
		_pano->copyRectToSurface(*s.strip, r.left, r.top,
		                         Common::Rect(s.frame * s.w, 0, s.frame * s.w + r.width(), r.height()));
		s.drawn = true;
	}
	_dirty = true;
}

enum {
	kFlagDial = 120,       // the three pieces, 1-12
	kFlagDialTurns = 137,
	kGraphDial = 0x13d,    // the goal, then three sets of twelve pieces
	kGraphDialFire = 0x162,
	kDialSize = 460,
	kDialStepTable = 0x445a98,
	kDialOrder1 = 0x44179f,
	kDialOrder3 = 0x4417af
};

int32 JMP3Engine::dialState(int8 value) {
	return ((value & 0xff) << 24) | (flag(kFlagDial) << 16) | (flag(kFlagDial + 1) << 8) | flag(kFlagDial + 2);
}

void JMP3Engine::addDial(int16 kind, int16 cond, int x, int y, int w, int h) {
	// FUN_00414f90
	if (_solving || !_pano || _sprites.size() >= 20)
		return;
	if (!_panoClean) {
		_panoClean = new Graphics::Surface();
		_panoClean->copyFrom(*_pano);
	}
	Sprite s;
	s.strip = new Graphics::Surface();
	s.strip->create(w, h, _format);
	s.x = x;
	s.y = y;
	s.w = w;
	s.cond = cond;
	s.dial = kind == 1;
	s.strip->copyRectToSurface(*_panoClean, 0, 0, Common::Rect(x, y, MIN<int>(x + w, _pano->w), MIN<int>(y + h, _pano->h)));
	_sprites.push_back(s);
}

void JMP3Engine::turnDial(int f, int dir) {
	if (!flag(f))
		f += 3; // the piece being held
	flag(f) = (int8)(byte)(_exe.s16(kDialStepTable - 4 + flag(f) * 4 + dir) & 0xff);
	if (flag(kFlagDialTurns) < 50)
		flag(kFlagDialTurns)++;
}

void JMP3Engine::composeDial(Common::Array<bool> &out) {
	// FUN_00402f50: the pieces that are in place, over each other.
	out.clear();
	out.resize(kDialSize * kDialSize);
	for (int i = 0; i < 3; i++) {
		int c = flag(kFlagDial + i);
		if (c < 1 || c > 12)
			continue;
		if (i == 0)
			c = (byte)(_exe.s16(kDialOrder1 + c) & 0xff);
		else if (i == 2)
			c = (byte)(_exe.s16(kDialOrder3 + c) & 0xff);
		const Graphics::Surface *s = graphic(kGraphDial + 12 * i + c);
		if (!s || s->w < kDialSize || s->h < kDialSize)
			continue;
		const uint32 black = _format.RGBToColor(0, 0, 0);
		for (int y = 0; y < kDialSize; y++) {
			for (int x = 0; x < kDialSize; x++) {
				const bool on = s->getPixel(x, y) == black;
				bool &o = out[y * kDialSize + x];
				o = _dialXor ? o != on : o || on;
			}
		}
	}
}

bool JMP3Engine::dialSolved() {
	// FUN_004031d0 leaves out the last bytes of a row.
	const Graphics::Surface *goal = graphic(kGraphDial);
	if (!goal || goal->w < kDialSize || goal->h < kDialSize)
		return false;
	Common::Array<bool> now;
	composeDial(now);
	const uint32 black = _format.RGBToColor(0, 0, 0);
	for (int y = 0; y < kDialSize; y++)
		for (int x = 0; x < 456; x++)
			if (now[y * kDialSize + x] != (goal->getPixel(x, y) == black))
				return false;
	return true;
}

void JMP3Engine::drawDial(Sprite &s) {
	// FUN_00402ff0: the pattern in fire, every fourth pixel of it.
	const Graphics::Surface *fire = graphic(kGraphDialFire);
	if (!fire)
		return;
	s.strip->copyRectToSurface(*_panoClean, 0, 0, Common::Rect(s.x, s.y, s.x + s.w, s.y + s.strip->h));
	Common::Array<bool> dial;
	composeDial(dial);
	for (int y = 0; y < MIN<int>(s.strip->h, 115); y++)
		for (int x = 0; x < MIN<int>(s.w, 115); x++)
			if (dial[y * 4 * kDialSize + x * 4])
				s.strip->setPixel(x, y, fire->getPixel(x, y));
}

} // End of namespace JMP3
