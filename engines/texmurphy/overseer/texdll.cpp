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

#include "texmurphy/overseer/movie.h"

#include "common/debug.h"
#include "common/system.h"
#include "common/textconsole.h"

// TexDll.dll, with which the version of GOG plays the movies, is made here. It draws them
// in the primary surface, as the DVD decoders of 1998 did over it.

namespace TexMurphy {

using Host::Api;
using Host::Windows;

enum {
	kStateNone = 0,
	kStateStopped = 0x20d,
	kStatePlaying = 0x20e,
	kStatePaused = 0x211
};

class TexPlayer : public Host::Object {
public:
	TexPlayer() : movie(nullptr), state(kStateNone), volume(1000) {}
	~TexPlayer() override { delete movie; }

	Movie *movie;
	uint32 state;
	int volume;
};

static uint32 s_limit = 0;

static TexPlayer &player(Windows &w) {
	if (!w._player)
		w._player = new TexPlayer();
	return *(TexPlayer *)w._player;
}

/** Draw the picture in the screen. */
static void draw(Windows &w) {
	TexPlayer &p = player(w);
	const Host::Picture &s = w.primary();
	if (!p.movie || !s.pixels)
		return;
	const int mw = p.movie->width(), mh = p.movie->height();
	// As in TexDll.dll, which does not use the place that the program asks for: in the size
	// of the movie, or nine tenths of the screen if that is too narrow, at the top.
	const int dw = mw > s.w ? s.w * 9 / 10 : mw, dh = mh * dw / mw;
	Common::Rect r(dw, dh);
	r.translate((s.w - dw) / 2, 0);
	Common::Array<int> xs;
	for (int x = 0; x < r.width(); x++)
		xs.push_back(x * mw / r.width() * 3);
	byte *pixels = w.cpu().pointer(s.pixels, s.pitch * s.h);
	for (int y = MAX<int>(r.top, 0); y < MIN<int>(r.bottom, s.h); y++) {
		const byte *from = p.movie->pixels() + (y - r.top) * mh / r.height() * mw * 3;
		byte *to = pixels + y * s.pitch;
		for (int x = MAX<int>(r.left, 0); x < MIN<int>(r.right, s.w); x++) {
			const byte *c = from + xs[x - r.left];
			if (s.depth == 16)
				WRITE_LE_UINT16(to + x * 2, (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
			else if (s.depth == 32)
				WRITE_LE_UINT32(to + x * 4, c[0] << 16 | c[1] << 8 | c[2]);
		}
	}
	w.touch();
}

static void setVolume(TexPlayer &p) {
	// Hundredths of a decibel: log10(v / 1000) * 3333.33.
	if (p.movie)
		p.movie->setVolume((int)(255 * pow(CLIP(p.volume, 1, 1000) / 1000.0, 3333.33 / 2000)));
}

static uint32 init(Windows &w) {
	TexPlayer &p = player(w);
	const Common::String name = w.text(w.arg(0));
	delete p.movie;
	p.movie = nullptr;
	p.state = kStateNone;
	Common::SeekableReadStream *s = w.openStream(name);
	if (!s) {
		debug(1, "there is no movie %s", name.c_str());
		return 1;
	}
	p.movie = new Movie(s);
	if (!p.movie->isValid()) {
		debug(1, "%s is not a movie", name.c_str());
		delete p.movie;
		p.movie = nullptr;
		return 1;
	}
	debug(1, "movie %s, %dx%d", name.c_str(), p.movie->width(), p.movie->height());
	setVolume(p);
	return 0;
}

#define API(name, args) {name, args, [](Windows &w) -> uint32

static const Api kTexDll[] = {
	{"?Init@@YGJPAD@Z", 1, init},
	API("?Close@@YGJXZ", 0) {
		TexPlayer &p = player(w);
		delete p.movie;
		p.movie = nullptr;
		p.state = kStateNone;
		return 0;
	}},
	API("?GetSize@@YGJPAUtagRECT@@@Z", 1) {
		const uint32 r = w.arg(0);
		w.cpu().write32(r, 0);
		w.cpu().write32(r + 4, 0);
		w.cpu().write32(r + 8, 720);
		w.cpu().write32(r + 12, 480);
		return 0;
	}},
	API("?IsPlaying@@YGJPAJ@Z", 1) {
		TexPlayer &p = player(w);
		w.poll();
		if (p.state == kStatePlaying && p.movie && (p.movie->hasEnded() || (s_limit && p.movie->position(w.now()) > s_limit)))
			p.state = kStateStopped;
		w.cpu().write32(w.arg(0), p.state);
		return 0;
	}},
	API("?Pause@@YGJXZ", 0) {
		TexPlayer &p = player(w);
		if (p.movie)
			p.movie->pause(w.now());
		p.state = kStatePaused;
		return 0;
	}},
	API("?Run@@YGJXZ", 0) {
		TexPlayer &p = player(w);
		if (p.movie)
			p.movie->play(w.now());
		p.state = kStatePlaying;
		return 0;
	}},
	API("?Stop@@YGJXZ", 0) {
		TexPlayer &p = player(w);
		if (p.movie)
			p.movie->stop(w.now());
		p.state = kStateStopped;
		return 0;
	}},
	API("?Seek@@YGJKH@Z", 2) {
		TexPlayer &p = player(w);
		uint32 t = w.arg(0);
		if (w.arg(1) == 0)
			t = ((t & 0xff) * 60 + (t >> 8 & 0xff)) * 1000 + (t >> 16 & 0xff) * 1000 / 30;
		debug(1, "movie: seek %08x mode %d = %d ms", w.arg(0), w.arg(1), t);
		if (p.movie)
			p.movie->seek(w.now(), t);
		return 0;
	}},
	API("?SetDirectDraw@@YGJPAUIDirectDraw2@@@Z", 1) { (void)w; return 0; }},
	API("?SetDirectDrawPrimary@@YGJPAUIDirectDrawSurface@@@Z", 1) { (void)w; return 0; }},
	API("?SetVolume@@YGJJ@Z", 1) {
		TexPlayer &p = player(w);
		p.volume = w.arg(0);
		setVolume(p);
		return 0;
	}},
	API("?SetWindow@@YGJPAUHWND__@@PAUtagRECT@@@Z", 2) {
		TexPlayer &p = player(w);
		const uint32 r = w.arg(1);
		Host::CPU &c = w.cpu();
		if (r)
			debug(1, "movie in %d,%d - %d,%d", c.read32(r), c.read32(r + 4), c.read32(r + 8), c.read32(r + 12));
		p.state = kStateStopped;
		return 0;
	}},
	API("?TexRepaint@@YGJPAUHDC__@@@Z", 1) {
		draw(w);
		return 0;
	}}
};

void addTexDll(Windows &w) {
	w.addLibrary("TexDll.dll", kTexDll, API_COUNT(kTexDll));
}

void limitMovies(uint32 ms) {
	s_limit = ms;
}

void serviceMovie(Windows &w) {
	if (!w._player)
		return;
	TexPlayer &p = player(w);
	if (p.movie && p.state == kStatePlaying && p.movie->service(w.now()))
		draw(w);
}

} // End of namespace TexMurphy
