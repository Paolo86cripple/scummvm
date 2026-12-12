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

#include "common/events.h"
#include "graphics/cursorman.h"
#include "common/system.h"
#include "video/smk_decoder.h"

#include "blackdahlia/console.h"
#include "blackdahlia/puzzles.h"

namespace BlackDahlia {

Puzzle::Puzzle(BlackDahliaEngine *vm, const char *library) : _vm(vm), _ok(true), _held(false) {
	if (library)
		_ok = _vm->mountPuzzleLibrary(library);
	_vm->_statusText.clear();
	_vm->setCursor(0);
}

Puzzle::~Puzzle() {
	_vm->_ctlPuzzleInfo.clear();
	_vm->unmountPuzzleLibraries();
}

bool Puzzle::load(const Common::String &name, PalImage &img) {
	if (_vm->loadImage(name, img))
		return true;
	warning("Puzzle image '%s' not found", name.c_str());
	_ok = false;
	return false;
}

bool Puzzle::loadKeyed(const Common::String &name, PalImage &img) {
	if (!load(name, img))
		return false;
	if (img.surf.w > 0 && img.surf.h > 0)
		img.keyColor = *(const byte *)img.surf.getBasePtr(0, 0);
	return true;
}

bool Puzzle::loadFrames(const Common::String &name, FrameSet &set) {
	set.clear();
	Common::SeekableReadStream *s = _vm->openFile(name);
	if (!s) {
		_ok = false;
		return false;
	}
	Video::SmackerDecoder smk;
	if (!smk.loadStream(s)) {
		_ok = false;
		return false;
	}
	smk.start();
	while (!smk.endOfVideo()) {
		const Graphics::Surface *f = smk.decodeNextFrame();
		if (!f)
			break;
		PalImage *img = new PalImage();
		img->surf.copyFrom(*f);
		if (smk.getPalette())
			memcpy(img->pal, smk.getPalette(), 768);
		set.frames.push_back(img);
	}
	return set.size() > 0;
}

bool Puzzle::playClip(const Common::String &name, int x, int y) {
	Common::SeekableReadStream *s = _vm->openFile(name);
	if (!s)
		return true;
	Video::SmackerDecoder smk;
	if (!smk.loadStream(s))
		return true;
	smk.start();
	PuzzleInput in;
	while (!smk.endOfVideo()) {
		if (smk.needsUpdate()) {
			const Graphics::Surface *f = smk.decodeNextFrame();
			if (f) {
				PalImage img;
				img.surf.copyFrom(*f);
				if (smk.getPalette())
					memcpy(img.pal, smk.getPalette(), 768);
				drawScreen(img, x, y);
				show();
			}
		}
		if (!input(in))
			return false;
	}
	return true;
}

void Puzzle::sound(const Common::String &wav) {
	_vm->playWav(wav, Common::String(), false);
}

void Puzzle::backdrop(const PalImage &img) {
	clearView();
	drawScreen(img, (kScreenWidth - img.surf.w) / 2, (kScreenHeight - img.surf.h) / 2);
}

bool Puzzle::input(PuzzleInput &in) {
	in.down = in.up = in.rdown = false;
	in.key = 0;
	_vm->_ctlPuzzle = true;
	_vm->pollCtl();
	_vm->_ctlPuzzle = false;
	Common::Event ev;
	while (g_system->getEventManager()->pollEvent(ev)) {
		switch (ev.type) {
		case Common::EVENT_MOUSEMOVE:
			_vm->_mouse = ev.mouse;
			break;
		case Common::EVENT_LBUTTONDOWN:
			_vm->_mouse = ev.mouse;
			in.down = true;
			_held = true;
			break;
		case Common::EVENT_LBUTTONUP:
			_vm->_mouse = ev.mouse;
			in.up = true;
			_held = false;
			break;
		case Common::EVENT_RBUTTONDOWN:
			in.rdown = true;
			break;
		case Common::EVENT_KEYDOWN:
			if (ev.kbd.keycode == Common::KEYCODE_d && (ev.kbd.flags & Common::KBD_CTRL) && !_vm->_ctlPlayer)
				_vm->_console->attach();
			else if (ev.kbd.keycode == Common::KEYCODE_ESCAPE) {
				// a held Esc (from skipping the movie before the puzzle) does not leave it
				if (!ev.kbdRepeat)
					_keys.push(27);
			}
			else if (ev.kbd.ascii)
				_keys.push(ev.kbd.ascii);
			else
				_keys.push(ev.kbd.keycode);
			break;
		default:
			break;
		}
	}
	// one key per frame, so fast typing (cheat codes) is not lost
	if (!_keys.empty())
		in.key = _keys.pop();
	if (in.rdown || in.key == 27)
		debugC(1, kDebugScript, "Puzzle input: %s", in.rdown ? "right click" : "Escape");
	in.held = _held;
	in.mouse = _vm->_mouse;
	_vm->updateMusic();
	_vm->updateCursor(false);
	g_system->updateScreen();	// keeps the pointer and its animation moving
	in.quit = _vm->shouldStop() || _vm->_restoring;
	if (in.quit)
		debugC(1, kDebugScript, "Puzzle input: %s", _vm->_restoring ? "restoring a save" : "quitting");
	g_system->delayMillis(10);
	return !in.quit;
}

void Puzzle::clearView() {
	_vm->_screen.clear(_vm->_format.RGBToColor(0, 0, 0));
}

void Puzzle::draw(const PalImage &img, int x, int y) {
	_vm->blitPal(_vm->_screen, img, kViewX + x, kViewY + y);
}

void Puzzle::drawScreen(const PalImage &img, int x, int y) {
	_vm->blitPal(_vm->_screen, img, x, y);
}

void Puzzle::blend(const PalImage &img, int x, int y, int alpha) {
	Graphics::ManagedSurface &dst = _vm->_screen;
	for (int sy = 0; sy < img.surf.h; sy++) {
		const int dy = y + sy;
		if (dy < 0 || dy >= dst.h)
			continue;
		const byte *src = (const byte *)img.surf.getBasePtr(0, sy);
		for (int sx = 0; sx < img.surf.w; sx++) {
			const int dx = x + sx;
			if (dx < 0 || dx >= dst.w || (int)src[sx] == img.keyColor)
				continue;
			uint8 r, g, b;
			dst.format.colorToRGB(dst.getPixel(dx, dy), r, g, b);
			const byte *c = img.pal + src[sx] * 3;
			dst.setPixel(dx, dy, dst.format.RGBToColor((c[0] * alpha + r * (255 - alpha)) / 255,
				(c[1] * alpha + g * (255 - alpha)) / 255, (c[2] * alpha + b * (255 - alpha)) / 255));
		}
	}
}

void Puzzle::show() {
	_vm->updateScreen();
}

bool Puzzle::opaqueAt(const PalImage &img, const Common::Point &pos, const Common::Point &p) {
	int x = p.x - pos.x, y = p.y - pos.y;
	if (x < 0 || y < 0 || x >= img.surf.w || y >= img.surf.h)
		return false;
	byte c = *(const byte *)img.surf.getBasePtr(x, y);
	return (int)c != img.keyColor;
}

Common::Point Puzzle::opaquePoint(const PalImage &img, const Common::Point &pos) {
	int sx = 0, sy = 0, n = 0;
	for (int y = 0; y < img.surf.h; y++)
		for (int x = 0; x < img.surf.w; x++)
			if ((int)*(const byte *)img.surf.getBasePtr(x, y) != img.keyColor) {
				sx += x;
				sy += y;
				n++;
			}
	if (!n)
		return Common::Point(-1, -1);
	const int cx = sx / n, cy = sy / n;
	int best = -1;
	Common::Point p(-1, -1);
	for (int y = 0; y < img.surf.h; y++)
		for (int x = 0; x < img.surf.w; x++)
			if ((int)*(const byte *)img.surf.getBasePtr(x, y) != img.keyColor) {
				const int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
				if (best < 0 || d < best) {
					best = d;
					p = Common::Point(pos.x + x, pos.y + y);
				}
			}
	return p;
}

bool Puzzle::closeup(const PalImage &img) {
	clearView();
	drawScreen(img, (kScreenWidth - img.surf.w) / 2, (kScreenHeight - img.surf.h) / 2);
	show();
	PuzzleInput in;
	while (input(in)) {
		if (in.down || in.rdown || in.key)
			return true;
	}
	return false;
}

void Puzzle::wait(uint32 ms) {
	uint32 end = g_system->getMillis() + ms;
	PuzzleInput in;
	while (g_system->getMillis() < end && input(in)) {
	}
}

// ---------------------------------------------------------------------------
// Puzzle 0 (C02A, gun drawer): Pete's desk drawer. His to-do list lies on top
// of the revolver; drag it up the drawer to uncover the gun, click the list
// (without dragging) to read it, click the gun to take it (sets the flag given
// by the script, i.e. the revolver inventory item). Clicking the drawer
// elsewhere, Esc or right click leaves.
// bd_win.exe 0x41bcfc: three controls, tested in this order: the list (opaque
// pixels only), the gun (rectangle), the drawer (whole view, leaves). The list
// moves only with the vertical mouse motion, from y 84 up to y 36, and follows
// the line from (174, 84) to (129, 36). Art p0\puzzle.pl: C02Z11B.PCX
// (drawer), C02Z11C.BBM (list), C02Z11A.PCX (list close-up).

class DrawerPuzzle : public Puzzle {
public:
	DrawerPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p0\\puzzle.pl") {}
	void run(int itemFlag);
};

void DrawerPuzzle::run(int itemFlag) {
	PalImage bg, list, listBig;
	if (!_ok || !load("c02z11b.pcx", bg) || !load("c02z11c.bbm", list) || !load("c02z11a.pcx", listBig)) {
		warning("Drawer puzzle: art missing, leaving");
		return;
	}
	debugC(1, kDebugScript, "Drawer puzzle started (gun flag %d = %d)", itemFlag, _vm->flag(itemFlag));
	const Common::Rect gun(246, 174, 246 + 164, 174 + 66);
	const int restY = 84, topY = 36, restX = 174, topX = 129;
	// x of the list for each y, a Bresenham line as the original builds it
	int lineX[restY - topY + 1];
	for (int y = topY, x = topX, err = (restY - topY) / 2; y <= restY; y++) {
		lineX[y - topY] = x;
		err -= restX - topX;
		if (err < 0) {
			x++;
			err += restY - topY;
		}
	}
	Common::Point pos(restX, restY);
	bool taken = _vm->flag(itemFlag) != 0;
	bool dragging = false;
	int grabY = 0;
	Common::Point pressAt;
	PuzzleInput in;
	while (input(in)) {
		Common::Point m = toView(in.mouse);
		if (in.key == 27 || in.rdown)
			break;
		if (in.down) {
			pressAt = m;
			if (opaqueAt(list, pos, m)) {
				dragging = true;
				grabY = pos.y - m.y;
			} else if (!taken && gun.contains(m)) {
				debugC(1, kDebugScript, "Drawer puzzle: gun taken");
				_vm->_flags[itemFlag] = 1;
				break;
			} else if (Common::Rect(bg.surf.w, bg.surf.h).contains(m)) {
				debugC(1, kDebugScript, "Drawer puzzle: left by clicking the drawer");
				break;
			}
		}
		if (dragging && in.held) {
			pos.y = CLIP<int>(m.y + grabY, topY, restY);
			pos.x = lineX[pos.y - topY];
		}
		if (dragging && in.up) {
			dragging = false;
			if (ABS(m.x - pressAt.x) <= 1 && ABS(m.y - pressAt.y) <= 1) {
				if (!closeup(listBig))
					break;
			}
		}
		clearView();
		draw(bg, 0, 0);
		draw(list, pos.x, pos.y);
		_vm->_screen.fillRect(Common::Rect(0, kViewY + kViewHeight, kScreenWidth, kScreenHeight), _vm->_format.RGBToColor(0, 0, 0));
		_vm->_screen.fillRect(Common::Rect(0, 0, kScreenWidth, kViewY), _vm->_format.RGBToColor(0, 0, 0));
		bool overGun = !taken && gun.contains(m) && !opaqueAt(list, pos, m);
		_vm->setCursor(overGun || opaqueAt(list, pos, m) ? 9 : 0);
		show();
	}
}


// ---------------------------------------------------------------------------
// Puzzle 7 (C08B, the satchel): nine papers lie in two piles inside an open
// satchel. Clicking a paper lifts it to the top of its pile and lets it be
// dragged; the mob photograph (P7_B8) at the bottom of the right pile, once
// uncovered and clicked, is shown full screen and sets the script flag.
// Clicking above or below the satchel (or Esc) leaves.
// bd_win.exe 0x41c858; art p7\puzzle.pl; start positions table 0x4974d0.

class SatchelPuzzle : public Puzzle {
public:
	SatchelPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p7\\puzzle.pl") {}
	void run(int flagNum);
};

void SatchelPuzzle::run(int flagNum) {
	PalImage bg, photo;
	PalImage objs[9];
	if (!_ok || !load("satchel.pcx", bg) || !load("mob_pic.pcx", photo))
		return;
	// object i uses P7_B(8-i); 0..3 start in the right pile, 4..8 in the left
	Common::Point pos[9];
	int order[9]; // drawing order, bottom first
	for (int i = 0; i < 9; i++) {
		if (!loadKeyed(Common::String::format("p7_b%d.pcx", 8 - i), objs[i]))
			return;
		pos[i] = Common::Point(i < 4 ? 290 : 30, 75);
		order[i] = i;
	}
	bool found = _vm->flag(flagNum) != 0;
	int drag = -1;
	Common::Point grab;
	PuzzleInput in;
	while (input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		int top = -1;
		for (int k = 8; k >= 0; k--) {
			int i = order[k];
			if (i == 0 && found)
				continue;
			if (Puzzle::opaqueAt(objs[i], pos[i], m)) {
				top = i;
				break;
			}
		}
		if (in.down) {
			if (top < 0) {
				if (m.y < 63 || m.y >= 350)
					break;
			} else if (top == 0) {
				_vm->_flags[flagNum] = 1;
				found = true;
				if (!closeup(photo))
					break;
			} else {
				int k = 0;
				while (order[k] != top)
					k++;
				for (; k < 8; k++)
					order[k] = order[k + 1];
				order[8] = top;
				drag = top;
				grab = Common::Point(m.x - pos[top].x, m.y - pos[top].y);
			}
		}
		if (drag >= 0) {
			if (in.held) {
				pos[drag].x = CLIP<int>(m.x - grab.x, 40 - objs[drag].surf.w / 2, 620 - objs[drag].surf.w / 2);
				pos[drag].y = CLIP<int>(m.y - grab.y, 63 - objs[drag].surf.h / 2, 392 - objs[drag].surf.h / 2);
			} else {
				drag = -1;
			}
		}
		clearView();
		drawScreen(bg, 0, 0);
		for (int k = 0; k < 9; k++) {
			int i = order[k];
			if (i == 0 && found)
				continue;
			drawScreen(objs[i], pos[i].x, pos[i].y);
		}
		_vm->setCursor(top >= 0 ? 9 : 0);
		show();
	}
}


// ---------------------------------------------------------------------------
// Puzzle 8 (C09B, museum light table): 61 lead-glass pieces of the
// Brotherhood window lie scrambled on a light table. Pressing a piece and
// moving drags it along the mouse path until it bumps another piece or the
// table edge; a click without moving picks the piece up, and the next click
// drops it where it does not overlap another piece. Pixels 253/254 of a piece
// are its translucent shadow (background at 50% / 75%) and never collide.
// Typing LEADHEAD assembles the window. Piece positions persist (saved with
// the game). Clicking outside the table or Esc leaves.
// arg != 0: the red light. Thirty P8_RED pieces carry fragments of the four
// knights' names; they are drawn over P8_REDBG at the current positions of the
// matching glass pieces, so the names only read once the window is correct.
// bd_win.exe 0x41d451 / 0x41e23d; art p8\puzzle.pl, solution p8\p8.INI [START].

static const int16 kGlassStart[61][2] = { // (y, x), table 0x497508
	{25, 278}, {45, 241}, {61, 267}, {39, 292}, {64, 330}, {83, 199}, {120, 249}, {121, 276},
	{114, 322}, {99, 334}, {141, 228}, {143, 261}, {159, 297}, {139, 316}, {139, 333}, {188, 282},
	{82, 127}, {136, 117}, {40, 452}, {164, 214}, {153, 105}, {225, 53}, {395, 327}, {137, 53},
	{197, 545}, {358, 283}, {227, 409}, {29, 159}, {202, 245}, {30, 375}, {371, 139}, {317, 469},
	{389, 94}, {350, 445}, {279, 54}, {183, 449}, {313, 421}, {36, 108}, {174, 53}, {328, 53},
	{137, 532}, {360, 520}, {420, 139}, {387, 204}, {47, 58}, {263, 527}, {412, 503}, {107, 412},
	{27, 431}, {45, 523}, {94, 471}, {172, 499}, {220, 496}, {282, 504}, {245, 444}, {163, 537},
	{376, 386}, {24, 208}, {410, 53}, {398, 460}, {104, 83}
};
static const int kGlassRed[30] = {
	1, 2, 5, 6, 7, 8, 9, 19, 21, 22, 23, 24, 25, 27, 28, 35, 36, 37, 38, 39, 41, 42, 49, 50, 52, 53, 54, 56, 57, 60
};

class GlassPuzzle : public Puzzle {
public:
	enum { kPieces = 61, kTop = 24, kLeft = 53, kBottom = 450, kRight = 590 };
	GlassPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p8\\puzzle.pl") {}
	void run(bool redLight);

private:
	PalImage _bg, _piece[kPieces];
	Common::Point _pos[kPieces];

	void loadPositions();
	void savePositions();
	void solve();
	static bool solid(const PalImage &img, int x, int y) {
		byte c = *(const byte *)img.surf.getBasePtr(x, y);
		return (int)c != img.keyColor && c != 253 && c != 254;
	}
	bool hits(int a, const Common::Point &pa, int b) const;
	int collides(int a, const Common::Point &pa) const;
	bool inside(int a, const Common::Point &pa) const {
		return pa.x >= kLeft && pa.y >= kTop && pa.x + _piece[a].surf.w - 1 <= kRight &&
		       pa.y + _piece[a].surf.h - 1 <= kBottom;
	}
	void drawPiece(int i, const Common::Point &p);
	void render(int lifted, const Common::Point &liftedPos);
	void redLight();
};

void GlassPuzzle::loadPositions() {
	for (int i = 0; i < kPieces; i++) {
		Common::String k = Common::String::format("@p8.%d", i);
		if (_vm->_vars.contains(k)) {
			int v = _vm->_vars[k];
			_pos[i] = Common::Point(v % 1000, v / 1000);
		} else {
			_pos[i] = Common::Point(kGlassStart[i][1], kGlassStart[i][0]);
		}
	}
}

void GlassPuzzle::savePositions() {
	for (int i = 0; i < kPieces; i++)
		_vm->_vars[Common::String::format("@p8.%d", i)] = _pos[i].y * 1000 + _pos[i].x;
}

void GlassPuzzle::solve() {
	Common::SeekableReadStream *s = _vm->openFile("p8\\p8.ini");
	if (!s)
		return;
	while (!s->eos() && !s->err()) {
		Common::String line = s->readLine();
		int n, y, x;
		if (sscanf(line.c_str(), "piece %d = {%d, %d}", &n, &y, &x) == 3 && n >= 0 && n < kPieces)
			_pos[n] = Common::Point(x, y);
	}
	delete s;
}

bool GlassPuzzle::hits(int a, const Common::Point &pa, int b) const {
	const PalImage &A = _piece[a], &B = _piece[b];
	const Common::Point &pb = _pos[b];
	int x0 = MAX<int>(pa.x, pb.x), y0 = MAX<int>(pa.y, pb.y);
	int x1 = MIN<int>(pa.x + A.surf.w, pb.x + B.surf.w), y1 = MIN<int>(pa.y + A.surf.h, pb.y + B.surf.h);
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			if (solid(A, x - pa.x, y - pa.y) && solid(B, x - pb.x, y - pb.y))
				return true;
	return false;
}

int GlassPuzzle::collides(int a, const Common::Point &pa) const {
	for (int b = 0; b < kPieces; b++)
		if (b != a && hits(a, pa, b))
			return b;
	return -1;
}

void GlassPuzzle::drawPiece(int i, const Common::Point &p) {
	const PalImage &img = _piece[i];
	Graphics::ManagedSurface &dst = _vm->_screen;
	for (int y = 0; y < img.surf.h; y++) {
		int dy = p.y + y;
		if (dy < 0 || dy >= dst.h)
			continue;
		const byte *src = (const byte *)img.surf.getBasePtr(0, y);
		for (int x = 0; x < img.surf.w; x++) {
			int dx = p.x + x;
			byte c = src[x];
			if (dx < 0 || dx >= dst.w || (int)c == img.keyColor)
				continue;
			const byte *rgb;
			int num = 1, den = 1;
			if (c == 253 || c == 254) {
				// shadow: the light table seen through, darkened (P8.TBL lookup)
				rgb = _bg.pal + 3 * *(const byte *)_bg.surf.getBasePtr(CLIP<int>(dx, 0, _bg.surf.w - 1), CLIP<int>(dy, 0, _bg.surf.h - 1));
				num = c == 253 ? 2 : 3;
				den = 4;
			} else {
				rgb = img.pal + 3 * c;
			}
			dst.setPixel(dx, dy, _vm->_format.RGBToColor(rgb[0] * num / den, rgb[1] * num / den, rgb[2] * num / den));
		}
	}
}

void GlassPuzzle::render(int lifted, const Common::Point &liftedPos) {
	clearView();
	drawScreen(_bg, 0, 0);
	for (int i = 0; i < kPieces; i++)
		if (i != lifted)
			drawPiece(i, _pos[i]);
	if (lifted >= 0)
		drawPiece(lifted, liftedPos);
	show();
}

void GlassPuzzle::redLight() {
	PalImage bg, red[30];
	if (!load("p8_redbg.pcx", bg))
		return;
	for (int k = 0; k < 30; k++)
		if (!load(Common::String::format("p8_red%d.bbm", kGlassRed[k]), red[k]))
			return;
	clearView();
	drawScreen(bg, (kScreenWidth - bg.surf.w) / 2, (kScreenHeight - bg.surf.h) / 2);
	for (int k = 0; k < 30; k++)
		drawScreen(red[k], _pos[kGlassRed[k]].x, _pos[kGlassRed[k]].y);
	_vm->setCursor(0);
	show();
	PuzzleInput in;
	while (input(in)) {
		if (in.down || in.rdown || in.key == 27)
			break;
	}
}

void GlassPuzzle::run(bool red) {
	loadPositions();
	if (red) {
		redLight();
		return;
	}
	if (!_ok || !load("p8_bg.pcx", _bg))
		return;
	for (int i = 0; i < kPieces; i++)
		if (!load(Common::String::format("p8_b%d.bbm", i), _piece[i]))
			return;
	const Common::Rect table(kLeft, kTop, kRight + 1, kBottom + 1);
	int lifted = -1;          // piece under the mouse
	bool carrying = false;    // picked up by a click (moves freely)
	bool moved = false;
	Common::Point grab, pressAt, cur;
	Common::String typed;
	PuzzleInput in;
	while (input(in)) {
		const Common::Point m = in.mouse;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed == "leadhead" && lifted < 0) {
				solve();
				typed.clear();
			}
		}
		if (lifted < 0) {
			if (in.key == 27 || in.rdown)
				break;
			int top = -1;
			for (int i = kPieces - 1; i >= 0 && top < 0; i--) {
				int x = m.x - _pos[i].x, y = m.y - _pos[i].y;
				if (x >= 0 && y >= 0 && x < _piece[i].surf.w && y < _piece[i].surf.h && solid(_piece[i], x, y))
					top = i;
			}
			if (in.down) {
				if (top >= 0) {
					lifted = top;
					cur = _pos[top];
					grab = Common::Point(m.x - cur.x, m.y - cur.y);
					pressAt = m;
					moved = carrying = false;
				} else if (!table.contains(m)) {
					break;
				}
			}
			_vm->setCursor(top >= 0 ? 9 : 0);
		} else if (!carrying) {
			// dragging with the button held: follow the mouse path pixel by
			// pixel, stopping against other pieces and the table edge
			if (ABS(m.x - pressAt.x) > 2 || ABS(m.y - pressAt.y) > 2)
				moved = true;
			Common::Point target(m.x - grab.x, m.y - grab.y);
			bool bumped = false;
			while (cur != target) {
				Common::Point next = cur;
				int dx = target.x - cur.x, dy = target.y - cur.y;
				if (ABS(dx) >= ABS(dy))
					next.x += dx > 0 ? 1 : -1;
				else
					next.y += dy > 0 ? 1 : -1;
				if (!inside(lifted, next))
					break;
				if (collides(lifted, next) >= 0) {
					bumped = true;
					break;
				}
				cur = next;
			}
			if (bumped && cur != _pos[lifted])
				sound("p8_gl1.wav");
			_pos[lifted] = cur;
			if (in.up || in.key == 27 || !in.held) {
				if (moved || in.key == 27)
					lifted = -1;
				else
					carrying = true;
			}
		} else {
			cur.x = CLIP<int>(m.x - grab.x, kLeft, kRight + 1 - _piece[lifted].surf.w);
			cur.y = CLIP<int>(m.y - grab.y, kTop, kBottom + 1 - _piece[lifted].surf.h);
			if (in.down || in.key == 27) {
				if (collides(lifted, cur) >= 0) {
					sound("p8_gl2.wav");
					if (in.key == 27)
						lifted = -1; // stays where it was picked up
				} else {
					sound("p8_gl3.wav");
					_pos[lifted] = cur;
					lifted = -1;
				}
			}
		}
		savePositions();
		render(lifted, carrying ? cur : (lifted >= 0 ? _pos[lifted] : cur));
		_vm->_ctlPuzzleInfo.clear();
		for (int i = 0; i < kPieces; i++)
			_vm->_ctlPuzzleInfo.push_back(Common::String::format("glass %d at %d,%d size %d,%d%s", i, _pos[i].x, _pos[i].y,
				_piece[i].surf.w, _piece[i].surf.h, i == lifted ? (carrying ? " carried" : " dragged") : ""));
	}
	savePositions();
}

// ---------------------------------------------------------------------------
// Puzzle 11 (C15B, a wall safe): a 60-number combination dial and a handle.
// Typing MASTERLOCK opens it too. Clicking above or below the safe plate (or
// Esc) leaves. Art p11\puzzle.pl.

class SafePuzzle : public Puzzle {
public:
	SafePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p11\\puzzle.pl") {}
	void run(int flagNum);
};

// Winslow's wall safe. Follows bd_win.exe 0x41ead0: the dial has 60 positions;
// a click on the left half (405,170 100x155) turns it one number up, a click
// on the right half (506,170 100x155) one number down. The combination
// (19, 6, 33; table 0x497768) is read as on a real safe: turn down to the first
// number, then up, passing the first number exactly once, to the second, then
// down to the third without passing the second, and pull the handle. Turning
// the wrong way in the middle resets the entry.
void SafePuzzle::run(int flagNum) {
	PalImage bg, handle;
	FrameSet dial;
	if (!_ok || !load("p11_bg.pcx", bg) || !load("handle.bbm", handle) || !loadFrames("p11_dial.smk", dial))
		return;
	static const int kCombo[3] = { 19, 6, 33 };
	const int n = dial.size(); // 60
	// backdrop centred at (20, 15); dial at (451, 153) and handle at (0, 189) on it
	const Common::Point dialPos(471, 168), handlePos(20, 204);
	const Common::Rect turnUp(405, 170, 505, 325), turnDown(506, 170, 606, 325);
	int value = 0;          // dial number shown (frame index)
	int last = 99;          // number the dial stopped at before the current turn
	int entered[2] = { 99, 99 };
	int phase = 0, passes = 0;
	Common::String typed;
	bool open = false;
	PuzzleInput in;
	while (!open && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 10)
				typed.deleteChar(0);
			if (typed.hasSuffix("masterlock"))
				open = true;
		}
		bool overHandle = opaqueAt(handle, handlePos, m);
		if (in.down) {
			int ctl = turnUp.contains(m) ? 0 : turnDown.contains(m) ? 1 : overHandle ? 2 : -1;
			if (ctl < 0) {
				if (m.y < 128 || m.y >= 352)
					break;
			} else {
				if (ctl == 0)
					value = (value + 1) % n;
				else if (ctl == 1)
					value = (value + n - 1) % n;
				sound(ctl == 2 ? "handle.wav" : "lock.wav");
				if (phase == 0) {
					if (ctl == 1) {
						last = value;
					} else if (ctl == 0) {
						entered[0] = last;
						phase = 1;
					}
				} else if (phase == 1) {
					if (ctl == 1) {
						if (passes == 1) {
							entered[1] = last;
							phase = 2;
						} else {
							entered[0] = entered[1] = last = 99;
							phase = 0;
						}
						passes = 0;
					} else if (ctl == 0) {
						if (value == entered[0])
							passes++;
						last = value;
					}
				} else {
					if (ctl == 1) {
						if (value == entered[1])
							passes++;
						last = value;
					} else if (ctl == 0) {
						entered[0] = entered[1] = last = 99;
						phase = 0;
						passes = 0;
					} else if (passes == 0 && entered[0] == kCombo[0] && entered[1] == kCombo[1] && value == kCombo[2]) {
						open = true;
					}
				}
			}
		}
		_vm->_ctlPuzzleInfo.clear();
		_vm->_ctlPuzzleInfo.push_back(Common::String::format("safe value %d phase %d passes %d", value, phase, passes));
		backdrop(bg);
		drawScreen(dial[value], dialPos.x, dialPos.y);
		drawScreen(handle, handlePos.x, handlePos.y);
		_vm->setCursor(overHandle || turnUp.contains(m) || turnDown.contains(m) ? 9 : 0);
		show();
	}
	if (open) {
		_vm->_flags[flagNum] = 1;
		wait(600);
	}
}

// ---------------------------------------------------------------------------
// Inventory puzzle: Louie's lockbox (item 18), a wooden house with moving
// parts: lamp (three variants), chimney, window, gate, base, door (four
// variants), front corner, rune and a water wheel. Each part is dragged along
// its own direction and only parts unlocked by the current state of the others
// are active; turning the wheel past four notches either way retracts the
// base or pops the window. Lifting the rune under the door wins (sets the
// flag; LOGHOUSE does the same). Table data and state machine follow
// bd_win.exe 0x41f30c (tables 0x497780 / 0x49795c, art puzzle\p14\puzzle.pl).

class LockboxPuzzle : public Puzzle {
public:
	LockboxPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "puzzle\\p14\\puzzle.pl") {}
	void run(int flagNum);

private:
	enum { kActs = 17, kRegions = 18, kFrames = 65 };
	struct Act { int y, x, first, n, done, dy, dx; };
	struct Region { int y, x, mask, en; };
	Act _act[kActs];
	Region _reg[kRegions];
	PalImage _frame[kFrames], _mask[17], _bg;
	Graphics::ManagedSurface _canvas;

	void paint(int a, int f) {
		_vm->blitPal(_canvas, _frame[_act[a].first + f], _act[a].x, _act[a].y);
	}
	void refresh() {
		clearView();
		_vm->_screen.blitFrom(_canvas, Common::Point(0, 0));
		show();
	}
	/** Paint frames from..to of an action, one every two ticks. */
	bool animate(int a, int from, int to) {
		int step = from <= to ? 1 : -1;
		for (int f = from;; f += step) {
			paint(a, f);
			refresh();
			wait(33);
			if (_vm->shouldStop() || _vm->_restoring)
				return false;
			if (f == to)
				break;
		}
		return true;
	}
	int regionAt(const Common::Point &m) const {
		for (int r = 0; r < kRegions; r++)
			if (_reg[r].en && opaqueAt(_mask[_reg[r].mask], Common::Point(_reg[r].x, _reg[r].y), m))
				return r;
		return -1;
	}
};

void LockboxPuzzle::run(int flagNum) {
	static const int kActTable[kActs][7] = {
		{161, 112, 0, 3, 0, 0, 20}, {161, 112, 3, 4, 0, -80, 0}, {246, 68, 7, 4, 0, 0, 20},
		{246, 68, 11, 5, 0, -65, -77}, {232, 198, 16, 3, 0, 14, 30}, {326, 178, 19, 3, 0, 7, -28},
		{309, 289, 22, 3, 0, 5, -21}, {202, 234, 25, 6, 0, 23, -114}, {214, 233, 31, 3, 0, 4, -15},
		{326, 289, 34, 3, 0, -20, 0}, {202, 234, 37, 6, 0, 23, -114}, {161, 112, 43, 4, 0, -80, 0},
		{6, 144, 47, 4, 0, 17, 0}, {161, 112, 51, 4, 0, -80, 0}, {202, 234, 55, 4, 0, 35, -40},
		{202, 234, 59, 4, 0, 35, -40}, {38, 392, 63, 2, 0, 20, 0}
	};
	static const int kRegTable[kRegions][4] = {
		{243, 113, 0, 0}, {160, 112, 1, 0}, {312, 144, 2, 0}, {243, 68, 3, 0}, {327, 213, 4, 0},
		{332, 178, 5, 0}, {345, 290, 6, 0}, {310, 315, 7, 0}, {314, 295, 8, 0}, {160, 112, 1, 1},
		{202, 305, 9, 1}, {214, 248, 10, 0}, {217, 233, 11, 0}, {241, 211, 12, 1}, {257, 209, 13, 0},
		{6, 144, 14, 0}, {21, 144, 15, 0}, {41, 395, 16, 1}
	};
	for (int a = 0; a < kActs; a++) {
		const int *t = kActTable[a];
		Act act = { t[0], t[1], t[2], t[3], t[4], t[5], t[6] };
		_act[a] = act;
	}
	for (int r = 0; r < kRegions; r++) {
		const int *t = kRegTable[r];
		Region reg = { t[0], t[1], t[2], t[3] };
		_reg[r] = reg;
	}
	if (!_ok || !load("bg.pcx", _bg))
		return;
	for (int i = 0; i < kFrames; i++)
		if (!load(Common::String::format("a%02d.bbm", i), _frame[i]))
			return;
	for (int i = 0; i < 17; i++)
		if (!load(Common::String::format("t%d.bbm", i), _mask[i]))
			return;
	_canvas.create(kScreenWidth, kScreenHeight, _vm->_format);
	_canvas.clear(_vm->_format.RGBToColor(0, 0, 0));
	_vm->blitPal(_canvas, _bg, 0, 0);
	Act *A = _act;
	Region *R = _reg;
	int wheel = 0, wheelFrame = 0;
	bool wheelLatched = false, won = false;
	Common::String typed;
	PuzzleInput in;
	while (!won && input(in)) {
		Common::Point m = in.mouse;
		_vm->_ctlPuzzleInfo.clear();
		for (int k = 0; k < kRegions; k++)
			if (R[k].en) {
				// a part that can be dragged now, the way it moves, and a point on it
				Common::Point p = opaquePoint(_mask[R[k].mask], Common::Point(R[k].x, R[k].y));
				_vm->_ctlPuzzleInfo.push_back(Common::String::format("lockbox region %d at %d,%d", k, p.x, p.y));
			}
		{
			Common::String d = "lockbox done";
			for (int k = 0; k < kActs; k++)
				d += Common::String::format(" %d", A[k].done);
			_vm->_ctlPuzzleInfo.push_back(d + Common::String::format(" wheel %d", wheel));
		}
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed == "loghouse") {
				won = true;
				break;
			}
		}
		int r = regionAt(m);
		_vm->setCursor(r >= 0 ? 9 : 0);
		if (!in.down || r < 0) {
			refresh();
			continue;
		}
		// region -> action, reversed or not
		int e = 0;
		bool rev = false;
		auto doorAct = [&]() { return A[5].done ? (A[4].done ? 14 : 7) : (A[4].done ? 15 : 10); };
		switch (r) {
		case 0: case 1:
			e = !A[2].done ? 1 : (!A[3].done ? 11 : 13);
			rev = r == 1;
			break;
		case 2: e = 3; break;
		case 3: e = 3; rev = true; break;
		case 4: e = 5; break;
		case 5: e = 5; rev = true; break;
		case 6: e = 9; break;
		case 7: e = 6; break;
		case 8: e = 6; rev = true; break;
		case 9: e = 0; break;
		case 10: e = doorAct(); break;
		case 11: {
			// pressing the open door: dragging it down closes it, otherwise the
			// front corner slides
			int y0 = m.y;
			while (in.held && m.y == y0 && input(in))
				m = in.mouse;
			if (y0 <= m.y && !A[6].done) {
				rev = true;
				e = doorAct();
			} else {
				e = 8;
			}
			break;
		}
		case 12: e = 8; rev = true; break;
		case 13: e = 4; break;
		case 14: e = 4; rev = true; break;
		case 15: e = 12; break;
		case 16: e = 12; rev = true; break;
		default: e = 16; break;
		}
		const Act &act = A[e];
		bool moved = false;
		if (e == 0) {
			// the window: pops out only once the wheel has been wound
			if (!animate(0, 0, act.n - 1))
				return;
			if (!A[4].done) {
				sound("p14windo.wav");
				if (!animate(0, act.n - 1, 0))
					return;
			} else {
				sound("p14latch.wav");
				moved = true;
			}
		} else {
			int dx = rev ? -act.dx : act.dx, dy = rev ? -act.dy : act.dy;
			int sx = dx > 0 ? 1 : (dx < 0 ? -1 : 0), sy = dy > 0 ? 1 : (dy < 0 ? -1 : 0);
			int step = MAX(1, (ABS(dx) + ABS(dy)) / act.n);
			Common::Point start = m;
			int shown = rev ? act.n - 1 : 0;
			while (in.held && input(in)) {
				m = in.mouse;
				// distance travelled along the part's direction (either axis
				// order is accepted)
				int ddx = m.x - start.x, ddy = m.y - start.y;
				int dist = MAX(sx * ddx + sy * ddy, sy * ddx + sx * ddy);
				int k = dist / step;
				if (e == 16) {
					if (k == 0)
						continue;
					int before = wheel;
					wheel = CLIP(wheel + k, -7, 7);
					start = m;
					if (wheel == before)
						continue;
					wheelFrame = (wheelFrame + (k < 0 ? act.n - 1 : 1)) % act.n;
					if ((wheel == 4 || wheel == -4) && !wheelLatched)
						sound("p14reset.wav");
					if (wheel == 4 || wheel == -4)
						wheelLatched = true;
					moved = true;
					sound("p14wheel.wav");
					paint(16, wheelFrame);
					refresh();
					continue;
				}
				k = CLIP(k, 0, act.n - 1);
				if (!rev && (e == 1 || e == 11 || e == 13) && !A[12].done && k > 1)
					k = 1;  // the lamp is held by the gate
				if (!rev && e == 9 && !A[8].done && k > 1)
					k = 1;  // the rune is held by the front corner
				int f = rev ? act.n - 1 - k : k;
				if (f != shown) {
					paint(e, f);
					if (f == 0 || f == act.n - 1)
						sound(e == 7 || e == 10 || e == 14 || e == 15 ? "p14door.wav" : "p14end.wav");
					shown = f;
				}
				refresh();
			}
			if (e != 16) {
				// settle at the nearer end; blocked door variants always fall back
				if (shown > act.n - 1 - shown && e != 14 && e != 15) {
					if (shown < act.n - 1 && !animate(e, shown + 1, act.n - 1))
						return;
					moved = !rev;
				} else {
					if (shown > 0 && !animate(e, shown - 1, 0))
						return;
					moved = rev;
				}
			}
		}
		if (!moved) {
			refresh();
			continue;
		}
		A[e].done ^= 1;
		switch (r) {
		case 0:
			R[0].en = 0; R[1].en = 1;
			if (A[12].done) {
				if (A[3].done && !A[5].done)
					R[3].en = 1;
				else if (!A[3].done && A[2].done)
					R[2].en = 1;
			}
			A[1].done = A[11].done = A[13].done = 1;
			break;
		case 1:
			R[0].en = 1; R[1].en = R[2].en = R[3].en = 0;
			A[1].done = A[11].done = A[13].done = 0;
			break;
		case 2: R[2].en = 0; R[3].en = R[4].en = 1; A[3].done = 1; break;
		case 3: R[2].en = 1; R[3].en = R[4].en = 0; A[3].done = 0; break;
		case 4: A[5].done = 1; R[3].en = R[4].en = 0; R[5].en = R[6].en = R[7].en = 1; break;
		case 5:
			if (R[1].en)
				R[3].en = 1;
			A[5].done = 0; R[4].en = 1; R[5].en = R[6].en = R[7].en = 0;
			break;
		case 6: won = true; break;
		case 7: R[5].en = R[6].en = R[7].en = 0; R[8].en = 1; R[10].en = 0; A[6].done = 1; break;
		case 8:
			R[5].en = R[7].en = 1; R[8].en = 0;
			if (!A[7].done)
				R[10].en = 1;
			R[6].en = 1; A[6].done = 0;
			break;
		case 9: R[0].en = 1; R[9].en = R[14].en = 0; R[15].en = 1; A[0].done = 1; break;
		case 10: R[10].en = 0; R[11].en = 1; R[13].en = 0; A[7].done = A[10].done = 1; break;
		case 11:
			if (e == 8) {
				R[12].en = 1; A[8].done = 1;
			} else {
				R[10].en = 1;
				if (!A[4].done)
					R[13].en = 1;
				A[7].done = A[10].done = 0;
			}
			R[11].en = 0;
			break;
		case 12: R[11].en = 1; R[12].en = 0; A[8].done = 0; break;
		case 13: R[13].en = 0; R[14].en = 1; A[4].done = 1; break;
		case 14: R[13].en = 1; R[14].en = 0; A[4].done = 0; break;
		case 15: R[15].en = 0; R[16].en = 1; A[12].done = 1; break;
		case 16: R[15].en = 1; R[16].en = 0; A[12].done = 0; break;
		default:
			// the wheel: wound back past -4 retracts the base (lamp turned and
			// gate up), wound past +4 resets the window (both down)
			if (wheelLatched) {
				if (!A[0].done || wheel < 5) {
					if (!A[2].done && wheel < -4) {
						wheelLatched = false;
						if (A[12].done && A[1].done) {
							A[2].done = 1;
							R[2].en = 1;
							if (!animate(2, 0, A[2].n - 1))
								return;
							sound("p14latch.wav");
						}
					}
				} else {
					wheelLatched = false;
					if (!A[12].done && !A[1].done) {
						A[0].done = 0;
						R[0].en = 0;
						R[9].en = R[14].en = 1;
						if (!animate(0, A[0].n - 1, 0))
							return;
						sound("p14latch.wav");
					}
				}
			}
			if (wheel > 4 || wheel < -4)
				wheelLatched = false;
			break;
		}
		refresh();
	}
	if (won) {
		_vm->_flags[flagNum] = 1;
		sound("p14end.wav");
		wait(800);
	}
}

// ---------------------------------------------------------------------------
// Inventory puzzle: the revolver (item 0). Dragging the grip down slides it
// off frame by frame (one frame per 10 pixels); let go early and it springs
// back. Fully open, the key inside is shown by the inventory scene, which
// gives it (flag 126). bd_win.exe 0x41c260; art puzzle\pinv0\puzzle.pl.

class GunKeyPuzzle : public Puzzle {
public:
	GunKeyPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "puzzle\\pinv0\\puzzle.pl") {}
	void run();
};

void GunKeyPuzzle::run() {
	PalImage bg, mask, grip[6];
	if (!_ok || !load("inv0.pcx", bg) || !loadKeyed("inv0mask.pcx", mask))
		return;
	for (int i = 0; i < 6; i++)
		if (!load(Common::String::format("inv0hnd%d.pcx", i), grip[i]))
			return;
	const Common::Point at(48, 140), maskAt(48, 141);
	const int last = 5;
	int frame = 0;
	auto draw = [&]() {
		clearView();
		drawScreen(bg, 0, 0);
		drawScreen(grip[frame], at.x, at.y);
		show();
	};
	PuzzleInput in;
	while (input(in)) {
		if (in.key == 27 || in.rdown)
			return;
		bool over = opaqueAt(mask, maskAt, in.mouse);
		_vm->setCursor(over ? 9 : 0);
		if (in.down && over) {
			int y0 = in.mouse.y;
			while (in.held && input(in)) {
				int f = CLIP((in.mouse.y - y0) / 10, 0, last);
				if (f == last && frame != last)
					sound("gun1.wav");
				if (f == 0 && frame != 0)
					sound("gun2.wav");
				frame = f;
				draw();
			}
			if (frame >= last) {
				wait(400);
				return;
			}
			for (; frame > 0; frame--) {
				draw();
				wait(33);
			}
			sound("gun2.wav");
		}
		draw();
	}
}

// ---------------------------------------------------------------------------
// Inventory puzzle: the cane (item 35, bd_win 0x430dc4, puzzle\p67). Four
// rune rings on the shaft (p67_c0..3.smk, 24 frames each) turn while the
// mouse is held more than 10 pixels left or right of where the drag began,
// one rune every 51 ms; the head (p67_c4) turns all six parts together.
// The cane opens (flag 248) when rings 0..2 sit at 4, 7, 22 relative to
// ring 3 (table 0x4996d0); only drags on the rings check it. The ring
// positions are kept between visits (0x4996b8). It runs inside the
// inventory: the panel stays usable, and leaving it unsolved shows no scene.

class CanePuzzle : public Puzzle {
public:
	CanePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "puzzle\\p67\\puzzle.pl") {}
	void run(int flagNum);
};

void CanePuzzle::run(int flagNum) {
	static const int kPos[6][2] = { { 296, 234 }, { 274, 214 }, { 250, 190 }, { 230, 170 }, { 25, 0 }, { 318, 250 } };	// (y, x)
	static const int kTarget[4] = { 4, 7, 22, 1 };
	FrameSet ring[6];
	if (!_ok)
		return;
	for (int i = 0; i < 6; i++) {
		if (!loadFrames(Common::String::format("p67_c%d.smk", i), ring[i]))
			return;
		const int key = *(const byte *)ring[i][0].surf.getBasePtr(0, 0);
		for (uint f = 0; f < ring[i].size(); f++)
			ring[i].frames[f]->keyColor = key;
	}
	int pos[6];
	for (int i = 0; i < 6; i++) {
		const Common::String k = Common::String::format("@p67.%d", i);
		pos[i] = _vm->_vars.contains(k) ? _vm->_vars[k] : 1;
	}
	auto render = [&]() {
		_vm->renderFrame();
		for (int i = 5; i >= 0; i--)
			drawScreen(ring[i][pos[i] - 1], kPos[i][1], kPos[i][0]);
		show();
	};
	auto solved = [&]() {
		for (int i = 0; i < 3; i++) {
			int v = pos[i] - (pos[3] - kTarget[3]);
			if (v < 0)
				v += 24;
			if (v != kTarget[i])
				return false;
		}
		return true;
	};
	auto turn = [&](int i, int dx) {
		pos[i] += dx < 0 ? 1 : -1;
		if (pos[i] > 24)
			pos[i] = 1;
		else if (pos[i] < 1)
			pos[i] = 24;
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		if (in.key == 27 || in.rdown) {
			_vm->_invClose = true;
			break;
		}
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 9)
				typed.deleteChar(0);
			if (typed.hasSuffix("candycane")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int i = 0; i < 5 && hit < 0; i++)
			if (opaqueAt(ring[i][pos[i] - 1], Common::Point(kPos[i][1], kPos[i][0]), in.mouse))
				hit = i;
		_vm->setCursor(hit >= 0 ? 9 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (in.mouse.x >= 500 && _vm->inventoryPanelClick() == kExecReturn)
				break;
			continue;
		}
		const int startX = in.mouse.x;
		uint32 next = g_system->getMillis();
		while (in.held && input(in)) {
			const int dx = in.mouse.x - startX;
			if ((dx < -10 || dx > 10) && g_system->getMillis() >= next) {
				next = g_system->getMillis() + 51;
				if (hit < 4) {
					turn(hit, dx);
				} else {
					for (int i = 5; i >= 0; i--)
						turn(i, dx);
				}
				sound("p67click.wav");
				render();
			}
			if (hit < 4 && solved()) {
				won = true;
				break;
			}
		}
		debugC(1, kDebugScript, "Cane: %d %d %d %d %d %d", pos[0], pos[1], pos[2], pos[3], pos[4], pos[5]);
	}
	for (int i = 0; i < 6; i++)
		_vm->_vars[Common::String::format("@p67.%d", i)] = pos[i];
	if (won) {
		debugC(1, kDebugScript, "Cane opened: flag %d set", flagNum);
		_vm->_flags[flagNum] = 1;
	} else {
		_vm->_invSkipScene = true;
	}
}

// ---------------------------------------------------------------------------
// Inventory puzzle: the torn telegram (item 48, bd_win 0x43168c, do_function
// 68, puzzle\p68). 22 scraps (p68_p0..21) lie on an 800x600 table seen
// through the 500x450 inventory view, which scrolls 5 pixels a frame while
// the pointer is in a 10-pixel strip at its edge. A scrap is lifted with a
// click, follows the pointer and goes on top when dropped; then every pair of
// consecutive scraps (except 10/11, the two halves of the form) must lie at
// the offsets of table 0x499820, within 10 pixels. As in the original, the
// telegram stays on the table when done; leaving it sets the flag (249).
// Positions and stacking order are kept between visits (0x499718/0x4997c8).

class TelegramPuzzle : public Puzzle {
public:
	TelegramPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "puzzle\\p68\\puzzle.pl") {}
	void run(int flagNum);
};

void TelegramPuzzle::run(int flagNum) {
	static const int kStart[22][2] = { // (y, x) on the table
		{ 141, 172 }, { 142, 562 }, { 15, 407 }, { 306, 22 }, { 31, 277 }, { 436, 288 }, { 6, 527 }, { 2, 28 },
		{ 333, 669 }, { 454, 35 }, { 279, 551 }, { 224, 671 }, { 286, 405 }, { 423, 168 }, { 233, 269 },
		{ 114, 405 }, { 446, 585 }, { 396, 430 }, { 277, 145 }, { 13, 169 }, { 178, 25 }, { 32, 644 } };
	static const int kSolution[22][2] = { // (dy, dx) from scrap i to scrap i - 1
		{ 0, 0 }, { -114, 0 }, { -104, 0 }, { 26, -73 }, { 192, -8 }, { 0, -92 }, { -54, -9 }, { -91, 1 },
		{ -83, -116 }, { 101, 5 }, { 127, 0 }, { 0, 0 }, { -76, 0 }, { -81, 0 }, { 42, -91 }, { 115, -2 },
		{ 0, -106 }, { -88, -1 }, { -93, 0 }, { -10, -105 }, { 118, 17 }, { 73, -16 } };
	const int viewW = 500, viewH = 450;
	PalImage scrap[22];
	if (!_ok)
		return;
	for (int i = 0; i < 22; i++) {
		if (!load(Common::String::format("p68_p%d.bbm", i), scrap[i]))
			return;
		scrap[i].keyColor = 255;
	}
	Common::Point pos[22];
	Common::Array<int> order;	// bottom to top
	for (int i = 0; i < 22; i++) {
		const Common::String k = Common::String::format("@p68.p%d", i);
		pos[i] = _vm->_vars.contains(k) ? Common::Point(_vm->_vars[k] % 1000, _vm->_vars[k] / 1000) : Common::Point(kStart[i][1], kStart[i][0]);
		const Common::String o = Common::String::format("@p68.o%d", i);
		order.push_back(_vm->_vars.contains(o) ? _vm->_vars[o] : i);
	}
	int scrollX = 0, scrollY = 0;
	int held = -1;
	Common::Point grab;
	auto render = [&]() {
		_vm->renderFrame();
		_vm->_screen.fillRect(Common::Rect(0, 0, viewW, viewH), _vm->_format.RGBToColor(0, 0, 0));
		Graphics::ManagedSurface &scr = _vm->_screen;
		Graphics::ManagedSurface view(viewW, viewH, scr.format);
		view.clear(scr.format.RGBToColor(0, 0, 0));
		for (uint j = 0; j < order.size(); j++)
			if (order[j] != held)
				_vm->blitPal(view, scrap[order[j]], pos[order[j]].x - scrollX, pos[order[j]].y - scrollY);
		if (held >= 0)
			_vm->blitPal(view, scrap[held], pos[held].x - scrollX, pos[held].y - scrollY);
		scr.blitFrom(view, Common::Point(0, 0));
		show();
	};
	auto solved = [&]() {
		for (int i = 0; i < 21; i++) {
			if (i == 10)
				continue;
			const int dy = pos[i].y - pos[i + 1].y, dx = pos[i].x - pos[i + 1].x;
			if (ABS(dy - kSolution[i + 1][0]) > 10 || ABS(dx - kSolution[i + 1][1]) > 10)
				return false;
		}
		return true;
	};
	// for the control file's state report: the view's scroll, and for each
	// scrap its table position and a table point where it lies on top
	Common::StringArray scrapInfo;
	auto report = [&](bool full) {
		if (_vm->_ctlPath.empty())
			return;	// scans every scrap: only with a control file
		if (full) {
			scrapInfo.clear();
			for (uint j = 0; j < order.size(); j++) {
				const int s = order[j];
				const PalImage &img = scrap[s];
				auto onTop = [&](int x, int y) {
					if ((int)*(const byte *)img.surf.getBasePtr(x, y) == img.keyColor)
						return false;
					const Common::Point p(pos[s].x + x, pos[s].y + y);
					if (p.x < 0 || p.y < 0 || p.x >= 800 || p.y >= 600)
						return false;
					for (uint k = j + 1; k < order.size(); k++)
						if (opaqueAt(scrap[order[k]], pos[order[k]], p))
							return false;
					return true;
				};
				long sx = 0, sy = 0, n = 0;
				for (int y = 0; y < img.surf.h; y++)
					for (int x = 0; x < img.surf.w; x++)
						if (onTop(x, y))
							sx += x, sy += y, n++;
				int bx = -1, by = -1;
				if (n) {
					sx /= n;
					sy /= n;
					long bd = 1L << 30;
					for (int y = 0; y < img.surf.h; y++)
						for (int x = 0; x < img.surf.w; x++)
							if ((x - sx) * (x - sx) + (y - sy) * (y - sy) < bd && onTop(x, y))
								bd = (x - sx) * (x - sx) + (y - sy) * (y - sy), bx = x, by = y;
				}
				scrapInfo.push_back(Common::String::format("telegram scrap %d at %d,%d grab %d,%d n %ld", s,
					pos[s].x, pos[s].y, pos[s].x + bx, pos[s].y + by, n));
			}
		}
		_vm->_ctlPuzzleInfo.clear();
		_vm->_ctlPuzzleInfo.push_back(Common::String::format("telegram scroll %d,%d held %d solved %d", scrollX, scrollY, held, solved() ? 1 : 0));
		for (uint i = 0; i < scrapInfo.size(); i++)
			_vm->_ctlPuzzleInfo.push_back(scrapInfo[i]);
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	report(true);
	while (input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;      // back to the bag in the inventory
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed.hasSuffix("teleport")) {
				won = true;
				break;
			}
		}
		bool dirty = false, dropped = false;
		// scrolling strips along the edges of the view
		if (m.x >= 0 && m.x < viewW && m.y >= 0 && m.y < viewH) {
			const int ox = scrollX, oy = scrollY;
			if (m.y < 10)
				scrollY = MAX(scrollY - 5, 0);
			else if (m.y >= viewH - 10)
				scrollY = MIN(scrollY + 5, 600 - viewH);
			if (m.x < 10)
				scrollX = MAX(scrollX - 5, 0);
			else if (m.x >= viewW - 10)
				scrollX = MIN(scrollX + 5, 800 - viewW);
			dirty = ox != scrollX || oy != scrollY;
		}
		if (held >= 0) {
			const Common::Point np(m.x + scrollX - grab.x, m.y + scrollY - grab.y);
			if (np != pos[held]) {
				pos[held] = np;
				dirty = true;
			}
			if (!in.held) {
				// dropped: the scrap goes on top of the pile
				for (uint j = 0; j < order.size(); j++)
					if (order[j] == held) {
						order.remove_at(j);
						break;
					}
				order.push_back(held);
				held = -1;
				won = solved();
				debugC(1, kDebugScript, "Telegram: %s", won ? "assembled" : "not yet");
				dirty = dropped = true;
			}
		} else {
			int hit = -1;
			if (m.x < viewW && m.y < viewH)
				for (int j = (int)order.size() - 1; j >= 0 && hit < 0; j--)
					if (opaqueAt(scrap[order[j]], Common::Point(pos[order[j]].x - scrollX, pos[order[j]].y - scrollY), m))
						hit = order[j];
			_vm->setCursor(hit >= 0 ? 9 : 0);
			if (in.down) {
				if (hit >= 0) {
					held = hit;
					grab = Common::Point(m.x + scrollX - pos[hit].x, m.y + scrollY - pos[hit].y);
					dirty = true;
				} else if (m.x >= viewW && _vm->inventoryPanelClick() == kExecReturn) {
					break;
				}
			}
		}
		if (dirty) {
			render();
			report(dropped || held >= 0);	// a carried scrap moves too
		}
	}
	for (int i = 0; i < 22; i++) {
		_vm->_vars[Common::String::format("@p68.p%d", i)] = pos[i].y * 1000 + pos[i].x;
		_vm->_vars[Common::String::format("@p68.o%d", i)] = order[i];
	}
	if (won) {
		debugC(1, kDebugScript, "Telegram: flag %d set", flagNum);
		_vm->_flags[flagNum] = 1;
	}
	_vm->_invSkipScene = true;
}


// ---------------------------------------------------------------------------
// Puzzle 15 (C16, Louie's dresser): a key in a moon-phase lock. The key is
// either out or pushed in, turned left, centred or right (six frames). The
// left/right halves of the lock turn it, the key's handle pushes or pulls it.
// The drawer opens when the last nine positions are: out, in, in-left,
// out-left, out, out-right, in-right, in, out (push, left, pull, right, right,
// push, left, pull) -- or on TURNKEY. Clicking the top of the screen leaves.
// bd_win.exe 0x4205bc; tables 0x497a7c (sequence) / 0x497aa0 (moves).

class DresserPuzzle : public Puzzle {
public:
	DresserPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p15\\puzzle.pl") {}
	void run(int flagNum);
};

void DresserPuzzle::run(int flagNum) {
	static const int kSequence[9] = { 1, 4, 3, 0, 1, 2, 5, 4, 1 };
	static const int kMove[3][6] = {
		{ 99, 0, 1, 99, 3, 4 },  // turn left
		{ 1, 2, 99, 4, 5, 99 },  // turn right
		{ 3, 4, 5, 0, 1, 2 }     // push in / pull out
	};
	PalImage bg, pos[6];
	if (!_ok || !load("p15_bg.pcx", bg))
		return;
	for (int i = 0; i < 6; i++)
		if (!load(Common::String::format("p15_pos%d.bbm", i), pos[i]))
			return;
	const Common::Rect area[3] = {
		Common::Rect(140, 255, 280, 352), Common::Rect(280, 255, 420, 352), Common::Rect(186, 280, 266, 465)
	};
	int state = 1;
	int hist[9] = { 1, 0, 0, 0, 0, 0, 0, 0, 0 };
	int head = 1;
	bool open = false;
	Common::String typed;
	PuzzleInput in;
	while (!open && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 7)
				typed.deleteChar(0);
			if (typed == "turnkey")
				open = true;
		}
		int act = -1;
		for (int a = 0; a < 3 && act < 0; a++)
			if (area[a].contains(m))
				act = a;
		if (in.down) {
			if (act >= 0 && kMove[act][state] != 99) {
				int next = kMove[act][state];
				if (act < 2)
					sound("lock1.wav");
				else
					sound(next > 2 ? "lock3.wav" : "lock2.wav");
				state = next;
				hist[head] = state;
				open = true;
				for (int k = 8, h = head; k >= 0; k--, h = (h + 8) % 9)
					if (hist[h] != kSequence[k])
						open = false;
				head = (head + 1) % 9;
			} else if (act < 0 && m.y < 200) {
				break;
			}
		}
		backdrop(bg);
		drawScreen(pos[state], 80, 254);
		_vm->setCursor(act >= 0 ? 9 : 0);
		show();
	}
	if (open) {
		wait(1000);
		_vm->_flags[flagNum] = 1;
	}
}

// ---------------------------------------------------------------------------
// Puzzle 21 (C23C, the Brotherhood's round table): eleven hatched panels
// around the table, seen from four sides (the bottom corners turn the table).
// Clicking a panel shows it close up; clicking the close-up opens or closes
// it, the strip below goes back. Opening all eleven in the order of the runes
// ("Each Gift To Him Is Now Devoted") wins; closing any panel spoils the try
// until all are closed again. The centre piece has its own close-up; the top
// strip leaves. ARTHUR solves it. bd_win.exe 0x420a80; tables 0x497ae8
// (order) / 0x497b40 (panel positions per view, y/x).

class RoundTablePuzzle : public Puzzle {
public:
	RoundTablePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p21\\puzzle.pl") {}
	void run(int flagNum);
};

void RoundTablePuzzle::run(int flagNum) {
	static const int kOrder[11] = { 4, 6, 9, 10, 7, 2, 3, 5, 0, 1, 8 };
	static const int16 kPos[4][12][2] = {
		{{179, 355}, {197, 324}, {203, 240}, {196, 103}, {175, 61}, {149, 77}, {120, 130}, {101, 198}, {96, 269}, {100, 318}, {121, 347}, {157, 268}},
		{{116, 313}, {130, 340}, {155, 355}, {187, 354}, {203, 322}, {211, 242}, {204, 110}, {187, 59}, {159, 75}, {133, 125}, {113, 198}, {166, 263}},
		{{126, 136}, {109, 202}, {104, 271}, {107, 319}, {127, 347}, {153, 364}, {185, 362}, {203, 325}, {210, 242}, {202, 104}, {182, 60}, {162, 269}},
		{{203, 102}, {190, 64}, {160, 78}, {132, 132}, {114, 203}, {111, 267}, {115, 315}, {133, 344}, {156, 359}, {189, 354}, {205, 323}, {166, 264}}
	};
	const int ox = 15, oy = 20;
	PalImage views[4], centre, panel[4][12];
	if (!_ok || !load("p21_cntr.pcx", centre))
		return;
	for (int v = 0; v < 4; v++) {
		if (!load(Common::String::format("p21_v%d.pcx", v), views[v]))
			return;
		for (int k = 0; k < 12; k++)
			if (!load(Common::String::format("p21_v%d%d.bbm", v, k), panel[v][k]))
				return;
	}
	bool open[11] = {};
	int order[11];
	int count = 0;
	bool valid = true, won = false;
	int view = 3;
	Common::String typed;
	PuzzleInput in;
	auto closeupFrame = [&](int k) {
		// the close-up starts on the clip that changes the panel's state
		FrameSet f;
		if (loadFrames(Common::String::format(open[k] ? "p21_c%d.smk" : "p21_o%d.smk", k), f)) {
			clearView();
			drawScreen(f[0], ox, oy);
			show();
		}
	};
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 6)
				typed.deleteChar(0);
			if (typed == "arthur") {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int k = 11; k >= 0 && hit < 0; k--)
			if (opaqueAt(panel[view][k], Common::Point(kPos[view][k][1] + ox, kPos[view][k][0] + oy), m))
				hit = k;
		_vm->setCursor(hit >= 0 ? 9 : 0);
		if (in.down) {
			if (m.y >= 384 && m.y < 470 && hit < 0) {
				view = m.x < 315 ? (view + 1) % 4 : (view + 3) % 4;
			} else if (m.y >= 20 && m.y < 104 && hit < 0) {
				break;
			} else if (hit == 11) {
				if (!closeup(centre))
					return;
			} else if (hit >= 0) {
				closeupFrame(hit);
				while (input(in)) {
					if (in.key == 27 || in.rdown)
						break;
					if (!in.down)
						continue;
					if (in.mouse.y >= 397)
						break;
					if (open[hit]) {
						sound("p21_clse.wav");
						if (!playClip(Common::String::format("p21_c%d.smk", hit), ox, oy))
							return;
						open[hit] = false;
						valid = false;
					} else {
						_vm->_flags[360] = 1;
						sound("p21_open.wav");
						if (!playClip(Common::String::format("p21_o%d.smk", hit), ox, oy))
							return;
						open[hit] = true;
						if (valid && count < 11)
							order[count++] = hit;
					}
				}
				if (valid && count == 11) {
					won = true;
					for (int i = 0; i < 11; i++)
						if (order[i] != kOrder[i])
							won = false;
				}
				bool anyOpen = false;
				for (int i = 0; i < 11; i++)
					anyOpen = anyOpen || open[i];
				if (!anyOpen) {
					valid = true;
					count = 0;
				}
			}
		}
		clearView();
		drawScreen(views[view], ox, oy);
		for (int k = 0; k < 11; k++)
			if (open[k])
				drawScreen(panel[view][k], kPos[view][k][1] + ox, kPos[view][k][0] + oy);
		show();
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 22: the seal in the museum (bd_win 0x42187c). Five rings on a brass
// tube. The far ring turns the four stacks of stones; the other rings push
// the stack under them in or out. Solved when the four front stones read
// 10, 11, 12, 13 in any rotation.

class SealPuzzle : public Puzzle {
public:
	SealPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p22\\puzzle.pl") {}
	void run(int flagNum);
};

void SealPuzzle::run(int flagNum) {
	static const int16 kHot[5][2] = { {85, 130}, {107, 142}, {131, 159}, {155, 173}, {182, 188} };	// (y, x)
	static const int16 kRingX[5] = { 126, 143, 154, 169, 187 };
	static const int16 kRingY[5] = { 80, 105, 123, 144, 171 };
	static const int16 kPosY[4] = { 300, 299, 334, 344 };
	static const int16 kPosX[4] = { 277, 327, 317, 276 };
	static const int kDrawOrder[4] = { 2, 3, 1, 0 };
	static const int kTarget[4] = { 10, 11, 12, 13 };
	const int ox = 20, oy = 14;
	PalImage bg, open, slot, tmpl, hot[5], ring[5][4], stone[2][4][4];
	if (!_ok || !load("p22_bg.pcx", bg) || !load("p22_open.bbm", open) || !load("p22_slot.bbm", slot) ||
		!load("p22_tmpl.bbm", tmpl))
		return;
	// TMPL marks what can be seen of the stones: the slot and the mouth of the tube
	const int maskX = 189, maskY = 213;
	const byte seen = *(const byte *)tmpl.surf.getBasePtr(100, 30);
	auto drawStone = [&](const PalImage &img, int bx, int by) {
		uint32 map[256];
		for (int i = 0; i < 256; i++)
			map[i] = _vm->_screen.format.RGBToColor(img.pal[i * 3], img.pal[i * 3 + 1], img.pal[i * 3 + 2]);
		for (int sy = 0; sy < img.surf.h; sy++) {
			const int my = by + sy - maskY;
			if (my < 0 || my >= tmpl.surf.h)
				continue;
			const byte *src = (const byte *)img.surf.getBasePtr(0, sy);
			const byte *msk = (const byte *)tmpl.surf.getBasePtr(0, my);
			for (int sx = 0; sx < img.surf.w; sx++) {
				const int mx = bx + sx - maskX;
				if (mx < 0 || mx >= tmpl.surf.w || msk[mx] != seen || (int)src[sx] == img.keyColor)
					continue;
				_vm->_screen.setPixel(bx + sx + ox, by + sy + oy, map[src[sx]]);
			}
		}
	};
	for (int k = 0; k < 5; k++) {
		if (!load(Common::String::format("p22_hs%d.bbm", k), hot[k]))
			return;
		for (int f = 0; f < 4; f++)
			if (!load(Common::String::format("p22_r%d%d.bbm", k + 1, f + 1), ring[k][f]))
				return;
	}
	for (int set = 0; set < 2; set++)
		for (int q = 0; q < 4; q++)
			for (int p = 0; p < 4; p++)
				if (!load(Common::String::format("p22_b%d%d%d.bbm", set + 1, q + 1, p + 1), stone[set][q][p]))
					return;

	int st[4][16];
	for (int s = 0; s < 4; s++)
		for (int d = 0; d < 16; d++)
			st[s][d] = -1;
	st[0][0] = 0; st[0][1] = 10; st[0][2] = 11;
	st[1][0] = 1; st[1][1] = 12;
	st[2][0] = 2;
	st[3][0] = 3; st[3][1] = 13;
	int map[4] = { 0, 1, 2, 3 };	// stack shown at each position

	auto render = [&](int dragRing, int frame) {
		clearView();
		drawScreen(bg, ox, oy);
		drawScreen(open, 271 + ox, 299 + oy);
		drawScreen(slot, 248 + ox, 215 + oy);
		if (dragRing >= 0)
			drawScreen(ring[dragRing][frame], kRingX[dragRing] + ox, kRingY[dragRing] + oy);
		for (int d = 4; d >= 0; d--)
			for (int i = 0; i < 4; i++) {
				const int p = kDrawOrder[i];
				const int id = st[map[p]][d];
				if (id < 0)
					continue;
				drawStone(stone[id / 10][id % 10][p], kPosX[p] - 13 * d, kPosY[p] - 16 * d);
			}
		show();
	};
	auto solved = [&]() {
		for (int r = 0; r < 4; r++) {
			bool ok = true;
			for (int i = 0; i < 4; i++)
				if (st[(i + r) % 4][0] != kTarget[i])
					ok = false;
			if (ok)
				return true;
		}
		return false;
	};

	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render(-1, 0);
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed.hasSuffix("ringding")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int k = 0; k < 5 && hit < 0; k++)
			if (opaqueAt(hot[k], Common::Point(kHot[k][1] + ox, kHot[k][0] + oy), m))
				hit = k;
		_vm->setCursor(hit >= 0 ? 9 : ((m.y >= oy && m.y < oy + 60) || (m.y >= oy + 389 && m.y < oy + 449)) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			// the strips above and below the tube leave the close-up
			if ((m.y >= oy && m.y < oy + 60) || (m.y >= oy + 389 && m.y < oy + 449))
				break;
			continue;
		}
		// drag the ring sideways: the first move picks the direction
		const int x0 = m.x;
		int dir = 0, frame = 0;
		bool stop = false;
		while (_held && !stop) {
			if (!input(in)) {
				stop = true;
				break;
			}
			const int dx = in.mouse.x - x0;
			if (dir == 0) {
				if (dx == 0)
					continue;
				dir = dx > 0 ? 1 : -1;
				frame = dir > 0 ? 0 : 3;
			}
			int f;
			if (dir > 0)
				f = CLIP(dx / 20, 0, 3);
			else
				f = dx >= 0 ? 3 : (dx > -40 ? 2 : (dx > -60 ? 1 : 0));
			if (f != frame) {
				frame = f;
				sound("p22_dial.wav");
			}
			render(hit, frame);
		}
		if (stop)
			return;
		if (dir == 0)
			continue;
		if (frame == 0 || frame == 2)
			sound("p22_dial.wav");
		if (dir > 0 && frame >= 2) {
			if (hit == 0) {
				for (int i = 0; i < 4; i++)
					map[i] = (map[i] + 3) % 4;
				const int first = st[0][0];
				for (int s = 0; s < 3; s++)
					st[s][0] = st[s + 1][0];
				st[3][0] = first;
				sound("p22_rot.wav");
			} else {
				int *t = st[map[hit - 1]];
				if (t[0] >= 0) {
					for (int d = 15; d > 0; d--)
						t[d] = t[d - 1];
					t[0] = -1;
					sound("p22_slid.wav");
				}
			}
		} else if (dir < 0 && frame <= 1) {
			if (hit == 0) {
				for (int i = 0; i < 4; i++)
					map[i] = (map[i] + 1) % 4;
				const int last = st[3][0];
				for (int s = 3; s > 0; s--)
					st[s][0] = st[s - 1][0];
				st[0][0] = last;
				sound("p22_rot.wav");
			} else {
				int *t = st[map[hit - 1]];
				if (t[0] < 0 && t[1] >= 0) {
					for (int d = 0; d < 15; d++)
						t[d] = t[d + 1];
					t[15] = -1;
					sound("p22_slid.wav");
				}
			}
		}
		render(-1, 0);
		won = solved();
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 27: the door of the dream (bd_win 0x422d10). Sixteen stone discs in
// the two door posts; lift a disc, then drop it on an empty socket or swap it
// with another. The arrangement survives leaving the door, as in the original
// where it lives in a static table.

class DoorDiscPuzzle : public Puzzle {
public:
	DoorDiscPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p27\\puzzle.pl") {}
	void run(int flagNum);
};

void DoorDiscPuzzle::run(int flagNum) {
	static const int kStart[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 4, 7, 0, 8, 1, 9, 2, 6 };
	static const int kTarget[16] = { 1, 2, 7, 3, 2, 6, 9, 0, 0, 5, 6, 4, 7, 8, 1, 4 };
	static const int16 kPos[16][2] = {	// (y, x)
		{30, 144}, {83, 138}, {135, 140}, {187, 138}, {240, 139}, {292, 139}, {344, 141}, {395, 137},
		{32, 432}, {85, 433}, {136, 432}, {188, 433}, {239, 432}, {293, 435}, {344, 432}, {398, 429}
	};
	const int ox = 15, oy = 20;
	const int kEmpty = 99;
	PalImage bg, hole[16], disc[10];
	if (!_ok || !load("p27_bg.pcx", bg))
		return;
	for (int i = 0; i < 16; i++)
		if (!load(Common::String::format("p27_h%d.bbm", i), hole[i]))
			return;
	for (int i = 0; i < 10; i++)
		if (!load(Common::String::format("p27_s%d.bbm", i), disc[i]))
			return;
	int state[16];
	for (int i = 0; i < 16; i++) {
		const Common::String k = Common::String::format("@p27.%d", i);
		state[i] = _vm->_vars.contains(k) ? _vm->_vars[k] : kStart[i];
	}
	int held = kEmpty;
	auto save = [&]() {
		for (int i = 0; i < 16; i++)
			_vm->_vars[Common::String::format("@p27.%d", i)] = state[i];
	};
	auto holdCursor = [&](int piece) {
		Common::Array<PalImage *> frames;
		for (int f = 0; f < 30; f++) {
			PalImage *img = new PalImage();
			if (!loadKeyed(Common::String::format("p27_m%d%02d.pcx", piece, f), *img)) {
				delete img;
				break;
			}
			frames.push_back(img);
		}
		if (!frames.empty())
			_vm->setCustomCursor(frames);
	};
	auto render = [&](int fadeSlot, int fadePiece, int alpha) {
		clearView();
		drawScreen(bg, ox, oy);
		for (int i = 0; i < 16; i++) {
			const int x = kPos[i][1] + ox + 1, y = kPos[i][0] + oy + 1;
			drawScreen(hole[i], x, y);
			if (i == fadeSlot) {
				if (fadePiece != kEmpty)
					blend(disc[fadePiece], x, y, alpha);
			} else if (state[i] != kEmpty) {
				drawScreen(disc[state[i]], x, y);
			}
		}
		show();
	};
	// a disc sinks into (out = true) or rises from its socket over half a second
	auto fade = [&](int slot, int piece, bool out) {
		for (int a = 255 - 0x33; a >= 0; a -= 0x33) {
			render(slot, piece, out ? a : 255 - a);
			wait(100);
		}
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render(-1, kEmpty, 0);
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 6)
				typed.deleteChar(0);
			if (typed.hasSuffix("cancan")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int i = 0; i < 16 && hit < 0; i++) {
			const int x = kPos[i][1] + ox, y = kPos[i][0] + oy;
			if (m.x >= x && m.x < x + 41 && m.y >= y && m.y < y + 41)
				hit = i;
		}
		if (held == kEmpty)
			_vm->setCursor(hit >= 0 ? 9 : ((m.x >= ox && m.x < ox + 104) || (m.x >= ox + 500 && m.x < ox + 600)) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			// the outer pillars leave the door
			if ((m.x >= ox && m.x < ox + 104) || (m.x >= ox + 500 && m.x < ox + 600))
				break;
			continue;
		}
		sound("p27pull.wav");
		if (held == kEmpty) {
			if (state[hit] == kEmpty)
				continue;
			held = state[hit];
			state[hit] = kEmpty;
			holdCursor(held);
			fade(hit, held, true);
		} else if (state[hit] == kEmpty) {
			state[hit] = held;
			fade(hit, held, false);
			held = kEmpty;
			_vm->setCursor(9);
		} else {
			const int lifted = state[hit];
			fade(hit, lifted, true);
			state[hit] = held;
			held = lifted;
			holdCursor(held);
			fade(hit, state[hit], false);
		}
		render(-1, kEmpty, 0);
		if (held == kEmpty) {
			won = true;
			for (int i = 0; i < 16; i++)
				if (state[i] != kTarget[i])
					won = false;
		}
	}
	// a disc still in hand goes back to the empty socket
	if (held != kEmpty)
		for (int i = 0; i < 16; i++)
			if (state[i] == kEmpty) {
				state[i] = held;
				break;
			}
	if (won)
		for (int i = 0; i < 16; i++)
			state[i] = kTarget[i];
	save();
	_vm->setCursor(0);
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 29: the window shades (bd_win 0x423720). arg1 picks one of nine
// windows; the shade follows a downward drag and rolls back up when let go,
// except on the last window, where pulling it all the way down is the goal.

class ShadePuzzle : public Puzzle {
public:
	ShadePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p29\\puzzle.pl") {}
	void run(int window, int flagNum);
};

void ShadePuzzle::run(int window, int flagNum) {
	static const int16 kHot[9][2] = { {57, 108}, {35, 134}, {73, 126}, {109, 86}, {57, 108}, {35, 134}, {73, 126}, {109, 86}, {109, 86} };
	static const int16 kAnim[9][2] = { {34, 106}, {19, 133}, {0, 118}, {0, 80}, {34, 106}, {19, 133}, {0, 118}, {0, 80}, {0, 80} };
	static const int16 kLeft[9] = { 104, 130, 116, 83, 104, 130, 116, 83, 83 };	// width of the left exit strip
	static const int16 kRight[9] = { 486, 493, 555, 447, 486, 493, 555, 447, 447 };	// start of the right one
	const int ox = 15, oy = 20;
	const int w = window - 1;
	if (w < 0 || w > 8)
		return;
	PalImage bg, hot;
	FrameSet shade;
	if (!_ok || !load(Common::String::format("p29_bg%d.pcx", w), bg) ||
		!load(Common::String::format("p29_b%d.bbm", w), hot) ||
		!loadFrames(Common::String::format("p29_l%d.smk", w), shade) || shade.size() == 0)
		return;
	const int ax = kAnim[w][1] + ox, ay = kAnim[w][0] + oy;
	const int last = shade.size();
	int frame = 1;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		if (frame >= 1)
			drawScreen(shade[frame - 1], ax, ay);
		show();
	};
	bool won = false;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		const bool over = opaqueAt(hot, Common::Point(kHot[w][1] + ox, kHot[w][0] + oy), m);
		_vm->setCursor(over ? 9 : ((m.x >= ox && m.x < ox + kLeft[w]) || (m.x >= ox + kRight[w] && m.x < ox + 600)) ? 11 : 0);
		if (!in.down)
			continue;
		if (!over) {
			if (m.x >= ox && m.x < ox + kLeft[w])
				break;
			if (m.x >= ox + kRight[w] && m.x < ox + 600)
				break;
			continue;
		}
		int y0 = m.y;
		while (_held) {
			if (!input(in))
				return;
			if (in.mouse.y - y0 >= 11 && frame < last) {
				frame++;
				y0 += 10;
				sound("p29_flap.wav");
				render();
			} else if (in.mouse.y - y0 < -10 && frame > 1) {
				frame--;
				y0 -= 10;
				sound("p29_flap.wav");
				render();
			}
		}
		if (window == 9 && frame == last) {
			won = true;
			break;
		}
		// let go: the shade rolls back up
		while (frame > 0) {
			wait(50);
			sound("p29_flap.wav");
			render();
			frame--;
		}
		frame = 1;
		render();
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 32: the steam pipes (bd_win 0x42495c). Four valve wheels each move
// some of four gauges (p32.ini); every gauge must read what the fifth one
// shows. Wheels turn by circling the mouse around their hub.

class PipesPuzzle : public Puzzle {
public:
	PipesPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p32\\puzzle.pl") {}
	void run(int flagNum);
};

void PipesPuzzle::run(int flagNum) {
	static const int16 kGauge[4][2] = { {170, 46}, {112, 280}, {38, 480}, {112, 520} };	// (y, x)
	static const int16 kWheel[4][2] = { {306, 10}, {253, 198}, {360, 336}, {298, 503} };
	const int ox = 15, oy = 20;
	float value[4] = { 0, 0, 0, 0 }, coef[4][4] = {};
	int answer = 16;
	{
		Common::SeekableReadStream *s = _vm->openFile("p32\\p32.ini");
		if (!s)
			return;
		Common::String section;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			if (line.empty() || line[0] == ';')
				continue;
			if (line[0] == '[') {
				section = line;
				continue;
			}
			int n, w;
			float v;
			if (section == "[ANSWER]")
				sscanf(line.c_str(), "num = %d", &answer);
			else if (section == "[GAUGE]" && sscanf(line.c_str(), "start %d = %f", &n, &v) == 2 && n >= 0 && n < 4)
				value[n] = v;
			else if (sscanf(section.c_str(), "[WHEEL %d]", &w) == 1 && w >= 0 && w < 4 &&
					 sscanf(line.c_str(), "gauge %d = %f", &n, &v) == 2 && n >= 0 && n < 4)
				coef[w][n] = v;
		}
		delete s;
	}
	PalImage bg, ans, wheel[4][4];
	FrameSet gauge[4];
	if (!_ok || !load("p32_bg.pcx", bg) || !load("p32_ans.bbm", ans))
		return;
	for (int w = 0; w < 4; w++) {
		for (int f = 0; f < 4; f++)
			if (!load(Common::String::format("p32_w%d%d.bbm", w, f), wheel[w][f]))
				return;
		if (!loadFrames(Common::String::format("p32_%d.smk", w), gauge[w]) || gauge[w].size() == 0)
			return;
	}
	int wframe[4] = { 0, 0, 0, 0 }, turns[4];
	for (int i = 0; i < 4; i++)
		turns[i] = (int)(value[i] + 0.5f);
	auto needle = [&](int g) {
		return CLIP<int>((int)(value[g] / 20.0f + 0.5f) + 1, 1, gauge[g].size());
	};
	auto render = [&]() {
		_vm->_ctlPuzzleInfo.clear();
		for (int i = 0; i < 4; i++) {
			const Common::Point c(kWheel[i][1] + ox + wheel[i][0].surf.w / 2, kWheel[i][0] + oy + wheel[i][0].surf.h / 2);
			const Common::Point p = opaquePoint(wheel[i][wframe[i]], Common::Point(kWheel[i][1] + ox, kWheel[i][0] + oy));
			_vm->_ctlPuzzleInfo.push_back(Common::String::format("pipes wheel %d hub %d,%d grip %d,%d gauge %d needle %d of %d",
				i, c.x, c.y, p.x, p.y, (int)value[i], needle(i), answer));
		}
		clearView();
		drawScreen(bg, ox, oy);
		drawScreen(ans, 246 + ox, 355 + oy);
		for (int g = 0; g < 4; g++)
			drawScreen(gauge[g][needle(g) - 1], kGauge[g][1] + ox, kGauge[g][0] + oy);
		for (int w = 0; w < 4; w++)
			drawScreen(wheel[w][wframe[w]], kWheel[w][1] + ox, kWheel[w][0] + oy);
		show();
	};
	auto solved = [&]() {
		for (int g = 0; g < 4; g++)
			if (needle(g) != answer)
				return false;
		return true;
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed.hasSuffix("pressure")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int w = 0; w < 4 && hit < 0; w++)
			if (opaqueAt(wheel[w][wframe[w]], Common::Point(kWheel[w][1] + ox, kWheel[w][0] + oy), m))
				hit = w;
		_vm->setCursor(hit >= 0 ? 9 : (m.y >= oy && m.y < oy + 100) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (m.y >= oy && m.y < oy + 100)
				break;
			continue;
		}
		const int w = hit;
		const float cx = kWheel[w][1] + ox + wheel[w][0].surf.w / 2.0f;
		const float cy = kWheel[w][0] + oy + wheel[w][0].surf.h / 2.0f;
		auto angleAt = [&](const Common::Point &p) {
			int a = (int)(atan2(p.y - cy, p.x - cx) * 180.0 / M_PI + 0.5);
			return a < 0 ? a + 360 : a;
		};
		int last = angleAt(m);
		int dir = 0;
		while (_held) {
			if (!input(in))
				return;
			const int a = angleAt(in.mouse);
			int d = a - last;
			if (d > 180)
				d -= 360;
			else if (d < -180)
				d += 360;
			int step = 0;
			if (d >= 9 && turns[w] > 0)
				step = -1;
			else if (d <= -9 && turns[w] <= 400)
				step = 1;
			if (!step)
				continue;
			if (step != dir) {
				sound("p32wheel.wav");
				dir = step;
			}
			wframe[w] = (wframe[w] + 4 + step) % 4;
			for (int g = 0; g < 4; g++) {
				if (coef[w][g] != 0.0f) {
					if (step > 0 && value[g] <= 400.0f)
						value[g] += coef[w][g];
					else if (step < 0 && value[g] != 0.0f)
						value[g] -= coef[w][g];
				}
				if (value[g] <= 0.0f)
					value[g] = 1.0f;
				if (value[g] > 400.0f)
					value[g] = 400.0f;
			}
			turns[w] += step;
			last = a;
			render();
		}
		if (solved()) {
			sound("p32steam.wav");
			wait(1500);
			won = true;
		}
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 34: the antechamber levers (bd_win 0x425748). Each of eight levers
// throws some of six bars open or shut (p34.ini, 99 = not linked); the way
// on is clear when every bar is open.

class LeverBarsPuzzle : public Puzzle {
public:
	LeverBarsPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p34\\puzzle.pl") {}
	void run(int flagNum);
};

void LeverBarsPuzzle::run(int flagNum) {
	static const int16 kHot[8][4] = {	// (y, x, h, w)
		{261, 219, 37, 40}, {222, 219, 37, 40}, {138, 255, 60, 29}, {138, 286, 60, 29},
		{222, 309, 38, 46}, {261, 309, 38, 46}, {323, 287, 80, 25}, {323, 260, 80, 25}
	};
	static const int16 kLever[8][2] = { {260, 218}, {219, 218}, {138, 253}, {138, 285}, {221, 311}, {260, 311}, {323, 286}, {323, 255} };
	static const int16 kBar[6][2] = { {257, 180}, {203, 180}, {66, 240}, {66, 294}, {193, 375}, {242, 375} };
	const int ox = 20, oy = 15;
	int link[8][6];
	for (int l = 0; l < 8; l++)
		for (int b = 0; b < 6; b++)
			link[l][b] = 99;
	{
		Common::SeekableReadStream *s = _vm->openFile("p34\\p34.ini");
		if (!s)
			return;
		int lever = -1;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			int n, b, v;
			if (sscanf(line.c_str(), "[LEVER %d]", &n) == 1)
				lever = n;
			else if (lever >= 0 && lever < 8 && sscanf(line.c_str(), "bar %d = %d", &b, &v) == 2 && b >= 0 && b < 6)
				link[lever][b] = v;
		}
		delete s;
	}
	PalImage bg;
	FrameSet lever[8], bar[6];
	if (!_ok || !load("p34_bg.pcx", bg))
		return;
	for (int i = 0; i < 8; i++)
		if (!loadFrames(Common::String::format("p34_l%d.smk", i), lever[i]) || lever[i].size() == 0)
			return;
	for (int i = 0; i < 6; i++)
		if (!loadFrames(Common::String::format("p34_b%d.smk", i), bar[i]) || bar[i].size() == 0)
			return;
	// levers and bars start down and shut each time, as in the original
	int lstate[8] = {}, lframe[8], bstate[6] = {}, bframe[6];
	for (int i = 0; i < 8; i++)
		lframe[i] = 1;
	for (int i = 0; i < 6; i++)
		bframe[i] = 1;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		for (int i = 0; i < 8; i++)
			drawScreen(lever[i][lframe[i] - 1], kLever[i][1] + ox, kLever[i][0] + oy);
		for (int i = 0; i < 6; i++)
			drawScreen(bar[i][bframe[i] - 1], kBar[i][1] + ox, kBar[i][0] + oy);
		show();
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 7)
				typed.deleteChar(0);
			if (typed.hasSuffix("barbell")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int i = 0; i < 8 && hit < 0; i++) {
			const int x = kHot[i][1] + ox, y = kHot[i][0] + oy;
			if (m.x >= x && m.x < x + kHot[i][3] && m.y >= y && m.y < y + kHot[i][2])
				hit = i;
		}
		_vm->setCursor(hit >= 0 ? 9 : (m.y >= oy && m.y < oy + 100) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (m.y >= oy && m.y < oy + 100)
				break;
			continue;
		}
		const int l = hit, nl = lever[l].size(), nb = bar[0].size();
		sound("p34lever.wav");
		for (int i = 0; i < nl; i++) {
			lframe[l] = CLIP<int>(lframe[l] + (lstate[l] ? -1 : 1), 1, nl);
			render();
			wait(50);
		}
		bool moves = false;
		for (int b = 0; b < 6; b++)
			if (link[l][b] != 99 && link[l][b] != bstate[b])
				moves = true;
		if (moves) {
			sound("p34steam.wav");
			for (int i = 0; i < nb; i++) {
				for (int b = 0; b < 6; b++)
					if (link[l][b] != 99 && link[l][b] != bstate[b])
						bframe[b] = CLIP<int>(bframe[b] + (bstate[b] ? -1 : 1), 1, bar[b].size());
				render();
				wait(30);
			}
			for (int b = 0; b < 6; b++)
				if (link[l][b] != 99)
					bstate[b] = link[l][b];
		}
		lstate[l] = !lstate[l];
		won = true;
		for (int b = 0; b < 6; b++)
			if (!bstate[b])
				won = false;
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 35: the raven door (bd_win 0x426048). Six inlaid panels must be
// pressed in one order of eight.

class RavenDoorPuzzle : public Puzzle {
public:
	RavenDoorPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p35\\puzzle.pl") {}
	void run(int flagNum);
};

void RavenDoorPuzzle::run(int flagNum) {
	static const int16 kPos[6][2] = { {3, 174}, {2, 253}, {6, 341}, {110, 197}, {157, 239}, {111, 338} };	// (y, x)
	static const int kOrder[8] = { 4, 1, 3, 2, 0, 5, 3, 5 };
	const int ox = 20, oy = 14;
	PalImage bg, panel[6];
	if (!_ok || !load("p35_bg.pcx", bg))
		return;
	for (int i = 0; i < 6; i++)
		if (!load(Common::String::format("p35_b%d.bbm", i), panel[i]))
			return;
	auto render = [&](int pressed) {
		clearView();
		drawScreen(bg, ox, oy);
		if (pressed >= 0)
			drawScreen(panel[pressed], kPos[pressed][1] + ox, kPos[pressed][0] + oy);
		show();
	};
	int count = 0;
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render(-1);
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed.hasSuffix("triangle")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int i = 0; i < 6 && hit < 0; i++)
			if (opaqueAt(panel[i], Common::Point(kPos[i][1] + ox, kPos[i][0] + oy), m))
				hit = i;
		_vm->setCursor(hit >= 0 ? 9 : ((m.x >= ox && m.x < ox + 166) || (m.x >= ox + 440 && m.x < ox + 600)) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if ((m.x >= ox && m.x < ox + 166) || (m.x >= ox + 440 && m.x < ox + 600))
				break;
			continue;
		}
		// the panel stays pushed in while the button is held
		render(hit);
		while (_held)
			if (!input(in))
				return;
		render(-1);
		count = (hit == kOrder[count]) ? count + 1 : 0;
		if (count == 8) {
			sound("p35_door.wav");
			wait(1500);
			won = true;
		}
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 36: the candlestick key (bd_win 0x426430). Five sections of the stem
// slide in or out; each move shifts the five pins of the bit (p36.ini) until
// they match the lock.

class CandlestickPuzzle : public Puzzle {
public:
	CandlestickPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p36\\puzzle.pl") {}
	void run(int flagNum);
};

void CandlestickPuzzle::run(int flagNum) {
	static const int16 kHot[10][2] = {	// (y, x): five push areas, then five pull areas
		{27, 162}, {61, 184}, {73, 193}, {151, 248}, {236, 309},
		{34, 152}, {71, 177}, {89, 189}, {167, 244}, {255, 302}
	};
	static const int16 kPart[5][2] = { {24, 143}, {60, 170}, {71, 173}, {150, 230}, {238, 295} };
	static const int16 kPin[5][2] = { {320, 320}, {312, 383}, {298, 409}, {350, 380}, {377, 312} };
	static const int kTarget[5] = { 0, 2, 0, 2, 2 };
	const int ox = 20, oy = 14;
	int effect[5][5] = {};
	{
		Common::SeekableReadStream *s = _vm->openFile("p36\\p36.ini");
		if (!s)
			return;
		int part = -1;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			int n, v;
			if (sscanf(line.c_str(), "[PART %d]", &n) == 1)
				part = n;
			else if (part >= 0 && part < 5 && sscanf(line.c_str(), "pin %d = %d", &n, &v) == 2 && n >= 0 && n < 5)
				effect[part][n] = v;
		}
		delete s;
	}
	PalImage bg, open, hot[10], pin[5][3];
	FrameSet part[5];
	if (!_ok || !load("p36_bg.pcx", bg) || !load("p36_bgo.pcx", open))
		return;
	for (int i = 0; i < 10; i++)
		if (!load(Common::String::format("p36_t%d.bbm", i), hot[i]))
			return;
	for (int i = 0; i < 5; i++) {
		for (int v = 0; v < 3; v++)
			if (!load(Common::String::format("p36_b%d%d.bbm", i, v), pin[i][v]))
				return;
		if (!loadFrames(Common::String::format("p36_s%d.smk", i), part[i]) || part[i].size() == 0)
			return;
	}
	int pins[5] = {}, frame[5] = { 1, 1, 1, 1, 1 };
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		for (int i = 0; i < 5; i++)
			drawScreen(part[i][frame[i] - 1], kPart[i][1] + ox, kPart[i][0] + oy);
		for (int i = 0; i < 5; i++)
			drawScreen(pin[i][pins[i]], kPin[i][1] + ox, kPin[i][0] + oy);
		show();
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 6)
				typed.deleteChar(0);
			if (typed.hasSuffix("nimble")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int i = 0; i < 10 && hit < 0; i++)
			if (opaqueAt(hot[i], Common::Point(kHot[i][1] + ox, kHot[i][0] + oy), m))
				hit = i;
		_vm->setCursor(hit >= 0 ? 9 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			bool onKey = m.x >= ox + 130 && m.x < ox + 480 && m.y >= oy && m.y < oy + 440;
			if (!onKey)
				break;
			continue;
		}
		const int p = hit % 5, dir = hit < 5 ? 1 : -1;
		const int n = part[p].size();
		sound("p36_clic.wav");
		for (int i = 0; i < n; i++) {
			frame[p] = dir > 0 ? i + 1 : n - i;
			render();
			wait(100);
		}
		for (int j = 0; j < 5; j++)
			pins[j] = CLIP(pins[j] + dir * effect[p][j], 0, 2);
		sound("p36_turn.wav");
		render();
		won = true;
		for (int j = 0; j < 5; j++)
			if (pins[j] != kTarget[j])
				won = false;
	}
	if (won) {
		clearView();
		drawScreen(open, ox, oy);
		show();
		wait(1500);
		_vm->_flags[flagNum] = 1;
	}
}

// ---------------------------------------------------------------------------
// Puzzle 38: the orrery booby trap (bd_win 0x426d54). Seven planets ride rings
// round the sun; dragging one drags others by the gears of p38.ini. When every
// planet sits in its home sector the sun can be pressed.

class OrreryPuzzle : public Puzzle {
public:
	OrreryPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p38\\puzzle.pl") {}
	void run(int flagNum);
};

void OrreryPuzzle::run(int flagNum) {
	const int ox = 20, oy = 15, cx = 296, cy = 218;
	int base[7] = {}, angle[7] = {}, radius[7] = {}, gear[7][7] = {};
	{
		Common::SeekableReadStream *s = _vm->openFile("p38\\p38.ini");
		if (!s)
			return;
		Common::String section;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			if (line.empty() || line[0] == ';')
				continue;
			if (line[0] == '[') {
				section = line;
				continue;
			}
			int n, v, pl;
			if (sscanf(line.c_str(), "angle%d = %d", &n, &v) == 2 && n >= 0 && n < 7) {
				if (section == "[base]")
					base[n] = v;
				else if (section == "[start]")
					angle[n] = v % 360;
			} else if (sscanf(line.c_str(), "r%d = %d", &n, &v) == 2 && n >= 0 && n < 7) {
				radius[n] = v;
			} else if (sscanf(section.c_str(), "[planet%d]", &pl) == 1 && pl >= 0 && pl < 7 &&
					   sscanf(line.c_str(), "ring%d = %d", &n, &v) == 2 && n >= 0 && n < 7) {
				gear[pl][n] = v;
			}
		}
		delete s;
	}
	PalImage bg, sun, planet[7][8];
	if (!_ok || !load("p38_bg.pcx", bg) || !load("p38_sun.bbm", sun))
		return;
	for (int p = 0; p < 7; p++)
		for (int f = 0; f < 8; f++)
			if (!load(Common::String::format("p38_m%d%d.bbm", p, f), planet[p][f]))
				return;
	auto sector = [&](int p) {
		int d = angle[p] - base[p];
		if (d < 0)
			d += 360;
		return (d / 45) % 8;
	};
	auto where = [&](int p) {
		const PalImage &img = planet[p][sector(p)];
		const double a = angle[p] * M_PI / 180.0;
		return Common::Point((int)floor(radius[p] * cos(a) + 0.5) + cx + ox - img.surf.w / 2,
							 cy + oy - (int)floor(radius[p] * sin(a) + 0.5) - img.surf.h / 2);
	};
	auto mouseAngle = [&](const Common::Point &m) {
		int a = (int)floor(atan2((double)(cy - (m.y - oy)), (double)(m.x - ox - cx)) * 180.0 / M_PI + 0.5);
		return a < 0 ? a + 360 : a;
	};
	auto render = [&](bool lit) {
		clearView();
		drawScreen(bg, ox, oy);
		if (lit)
			drawScreen(sun, 251 + ox, 174 + oy);
		for (int p = 0; p < 7; p++) {
			const Common::Point at = where(p);
			drawScreen(planet[p][sector(p)], at.x, at.y);
		}
		show();
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render(false);
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 7)
				typed.deleteChar(0);
			if (typed.hasSuffix("sunspot")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int p = 0; p < 7 && hit < 0; p++)
			if (opaqueAt(planet[p][sector(p)], where(p), m))
				hit = p;
		const bool onSun = hit < 0 && opaqueAt(sun, Common::Point(251 + ox, 174 + oy), m);
		_vm->setCursor(hit >= 0 || onSun ? 9 : ((m.x >= ox && m.x < ox + 90) || (m.x >= ox + 510 && m.x < ox + 600)) ? 11 : 0);
		if (!in.down)
			continue;
		if (onSun) {
			bool home = true;
			for (int p = 0; p < 7; p++)
				if (sector(p) != 0)
					home = false;
			if (!home) {
				sound("p38groan.wav");
				continue;
			}
			sound("p38lock.wav");
			render(true);
			wait(1500);
			won = true;
			break;
		}
		if (hit < 0) {
			if ((m.x >= ox && m.x < ox + 90) || (m.x >= ox + 510 && m.x < ox + 600))
				break;
			continue;
		}
		const int k = hit;
		bool started = false;
		while (_held) {
			if (!input(in))
				return;
			const int delta = mouseAngle(in.mouse) - angle[k];
			if (delta == 0)
				continue;
			if (!started) {
				sound("p38_turn.wav");
				started = true;
			}
			bool click = false;
			for (int j = 0; j < 7; j++) {
				if (!gear[k][j])
					continue;
				const int before = sector(j);
				angle[j] = ((angle[j] + gear[k][j] * delta) % 360 + 360) % 360;
				if (sector(j) != before)
					click = true;
			}
			if (click)
				sound("p38centr.wav");
			render(false);
		}
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 39: the knob maze lock (bd_win 0x427a1c). A knob slides along the
// grooves of a door; the last four stations it visited throw the eight bars
// open or shut (p39_ini.ini). The door opens when every bar is open.

class KnobMazePuzzle : public Puzzle {
public:
	KnobMazePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p39\\puzzle.pl") {}
	void run(int flagNum);
};

void KnobMazePuzzle::run(int flagNum) {
	static const int16 kBar[8][2] = { {16, 223}, {16, 311}, {159, 456}, {244, 456}, {377, 312}, {377, 226}, {243, 78}, {160, 78} };	// (y, x)
	static const int kOverCell[16] = { 1, 11, 21, 31, 41, 51, 61, 71, 80, 90, 108, 110, 100, 81, 118, 99 };
	static const int kOver[16][4] = {	// up, down, left, right
		{0, 80, 2, 0}, {0, 100, 12, 10}, {0, 22, 0, 20}, {30, 32, 0, 81}, {40, 0, 0, 42}, {118, 0, 50, 52},
		{62, 0, 60, 0}, {72, 70, 99, 0}, {1, 79, 0, 0}, {108, 110, 89, 91}, {107, 90, 0, 0}, {90, 111, 0, 0},
		{11, 101, 0, 0}, {0, 0, 31, 82}, {117, 51, 0, 0}, {0, 0, 98, 71}
	};
	const int ox = 15, oy = 20, kx = 126, ky = 76;
	int openPt[8][4] = {}, closePt[8][4] = {};
	{
		Common::SeekableReadStream *s = _vm->openFile("p39\\p39_ini.ini");
		if (!s)
			return;
		int bar = -1;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			int n, v;
			if (sscanf(line.c_str(), "[BAR %d]", &n) == 1)
				bar = n;
			else if (bar >= 0 && bar < 8 && sscanf(line.c_str(), "open pt%d = %d", &n, &v) == 2 && n >= 0 && n < 4)
				openPt[bar][n] = v;
			else if (bar >= 0 && bar < 8 && sscanf(line.c_str(), "close pt%d = %d", &n, &v) == 2 && n >= 0 && n < 4)
				closePt[bar][n] = v;
		}
		delete s;
	}
	// the groove network: 120 cells, numbered along the grooves
	int link[121][4] = {};
	for (int i = 1; i <= 20; i++) { link[i][2] = i + 1; link[i][3] = i - 1; }
	for (int i = 81; i < 100; i++) { link[i][2] = i - 1; link[i][3] = i + 1; }
	for (int i = 41; i < 61; i++) { link[i][2] = i - 1; link[i][3] = i + 1; }
	for (int i = 21; i < 41; i++) { link[i][0] = i - 1; link[i][1] = i + 1; }
	for (int i = 100; i < 119; i++) { link[i][0] = i - 1; link[i][1] = i + 1; }
	for (int i = 61; i < 81; i++) { link[i][0] = i + 1; link[i][1] = i - 1; }
	for (int i = 0; i < 16; i++)
		for (int d = 0; d < 4; d++)
			link[kOverCell[i]][d] = kOver[i][d];

	PalImage bg, bar[8][11];
	FrameSet knob, hot;
	if (!_ok || !load("p39_bg.pcx", bg) || !loadFrames("p39_smk.smk", knob) || !loadFrames("p39_hs.smk", hot) ||
		knob.size() < 118 || hot.size() < 118)
		return;
	for (int b = 0; b < 8; b++)
		for (int f = 0; f < 11; f++)
			if (!load(Common::String::format("p39_k%d%d.bbm", b, f), bar[b][f]))
				return;
	for (uint i = 0; i < knob.size(); i++)
		knob.frames[i]->keyColor = *(const byte *)knob[i].surf.getBasePtr(0, 0);
	int cell = 90, hist[4] = { 0, 0, 0, 90 };
	int closed[8], bframe[8];
	for (int b = 0; b < 8; b++) {
		closed[b] = 1;
		bframe[b] = 0;
	}
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		for (int b = 0; b < 8; b++)
			drawScreen(bar[b][bframe[b]], kBar[b][1] + ox, kBar[b][0] + oy);
		drawScreen(knob[cell - 1], kx + ox, ky + oy);
		show();
	};
	auto onKnob = [&](const Common::Point &m) {
		const PalImage &h = hot[cell - 1];
		const int x = m.x - kx - ox, y = m.y - ky - oy;
		if (x < 0 || y < 0 || x >= h.surf.w || y >= h.surf.h)
			return false;
		return *(const byte *)h.surf.getBasePtr(x, y) != *(const byte *)h.surf.getBasePtr(0, 0);
	};
	auto matches = [&](const int *pt) {
		for (int k = 0; k < 4; k++)
			if (pt[k] != 0 && pt[k] != hist[k])
				return false;
		return true;
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 7)
				typed.deleteChar(0);
			if (typed.hasSuffix("ladybug")) {
				won = true;
				break;
			}
		}
		const bool over = onKnob(m);
		_vm->setCursor(over ? 9 : ((m.x >= ox && m.x < ox + 114) || (m.x >= ox + 460 && m.x < ox + 600)) ? 11 : 0);
		if (!in.down)
			continue;
		if (!over) {
			if ((m.x >= ox && m.x < ox + 114) || (m.x >= ox + 460 && m.x < ox + 600))
				break;
			continue;
		}
		int sx = m.x, sy = m.y;
		while (_held && !won) {
			if (!input(in))
				return;
			const int dx = sx - in.mouse.x, dy = sy - in.mouse.y;
			int next = 0;
			if (dx < -10 && link[cell][3]) {
				next = link[cell][3];
				sx += 10;
			} else if (dx > 10 && link[cell][2]) {
				next = link[cell][2];
				sx -= 10;
			} else if (dy < -10 && link[cell][1]) {
				next = link[cell][1];
				sy += 10;
			} else if (dy > 10 && link[cell][0]) {
				next = link[cell][0];
				sy -= 10;
			}
			if (!next)
				continue;
			cell = next;
			render();
			if (cell != 1 && cell != 11 && cell != 21 && cell != 31 && cell != 41 && cell != 51 &&
				cell != 61 && cell != 71 && cell != 90 && cell != 109)
				continue;
			// a station: the knob clicks into place and the bars may move
			sound("p39_levr.wav");
			if (cell != hist[3]) {
				for (int k = 0; k < 3; k++)
					hist[k] = hist[k + 1];
				hist[3] = cell;
			}
			int act[8] = {};
			bool any = false;
			for (int b = 0; b < 8; b++) {
				if (closed[b] && matches(openPt[b]))
					act[b] = 1;
				else if (!closed[b] && matches(closePt[b]))
					act[b] = 2;
				any = any || act[b];
			}
			if (any) {
				sound("p39pistn.wav");
				for (int f = 0; f < 11; f++) {
					for (int b = 0; b < 8; b++)
						if (act[b])
							bframe[b] = act[b] == 1 ? f : 10 - f;
					render();
					wait(40);
				}
				for (int b = 0; b < 8; b++)
					if (act[b])
						closed[b] = act[b] == 2;
			}
			won = true;
			for (int b = 0; b < 8; b++)
				if (closed[b])
					won = false;
		}
	}
	if (won) {
		sound("p39_end.wav");
		wait(1000);
		_vm->_flags[flagNum] = 1;
	}
}

// ---------------------------------------------------------------------------
// Puzzle 40: the eight keyholes (bd_win 0x42885c). Eight keys hang in a rack;
// each keyhole takes any key but only some keys turn in it (p40.ini). Every
// keyhole must end up holding its own key, turned.

class KeyholesPuzzle : public Puzzle {
public:
	KeyholesPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p40\\puzzle.pl") {}
	void run(int flagNum);
};

void KeyholesPuzzle::run(int flagNum) {
	// rack position of key k on hook s: (y, x)
	static const int16 kRack[8][8][2] = {
		{{118, 126}, {118, 163}, {118, 203}, {118, 243}, {118, 280}, {118, 320}, {118, 368}, {118, 412}},
		{{114, 125}, {114, 160}, {114, 202}, {114, 242}, {114, 280}, {114, 320}, {114, 367}, {114, 410}},
		{{113, 123}, {113, 159}, {113, 201}, {113, 240}, {113, 277}, {113, 317}, {113, 365}, {113, 409}},
		{{116, 127}, {116, 163}, {116, 203}, {116, 244}, {116, 280}, {116, 320}, {116, 368}, {116, 413}},
		{{114, 124}, {114, 160}, {114, 200}, {114, 240}, {114, 278}, {114, 318}, {114, 364}, {114, 410}},
		{{111, 123}, {111, 157}, {111, 198}, {111, 239}, {111, 276}, {111, 317}, {111, 362}, {111, 407}},
		{{114, 120}, {114, 156}, {114, 197}, {114, 239}, {114, 276}, {114, 316}, {114, 361}, {114, 407}},
		{{113, 121}, {113, 157}, {113, 199}, {113, 239}, {113, 276}, {113, 316}, {113, 363}, {113, 407}}
	};
	static const int16 kHook[8] = { 136, 173, 214, 253, 291, 330, 377, 421 };	// x of each hook, y 126
	static const int16 kHole[8][2] = { {195, 188}, {198, 253}, {202, 318}, {254, 189}, {259, 253}, {263, 316}, {315, 219}, {318, 286} };	// (y, x), 52x53
	PalImage bg, rack[8], held[8], in[8], turned[8];
	int answer[8] = {}, fits[8][8] = {};
	{
		Common::SeekableReadStream *s = _vm->openFile("p40\\p40.ini");
		if (!s)
			return;
		Common::String section;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			if (line.empty() || line[0] == ';')
				continue;
			if (line[0] == '[') {
				section = line;
				continue;
			}
			int n, v, l;
			if (section == "[ANSWER]" && sscanf(line.c_str(), "keyhole %d = %d", &n, &v) == 2 && n >= 0 && n < 8)
				answer[n] = v;
			else if (sscanf(section.c_str(), "[lock %d]", &l) == 1 && l >= 0 && l < 8 &&
					 sscanf(line.c_str(), "which %d = %d", &n, &v) == 2 && v >= 0 && v < 8)
				fits[l][v] = 1;
		}
		delete s;
	}
	// where key k sits in keyhole j, turned and not: (y, x)
	static const int16 turnPos[8][8][2] = {
		{{217, 191}, {217, 192}, {217, 187}, {217, 193}, {217, 186}, {217, 185}, {217, 188}, {217, 185}},
		{{220, 254}, {219, 256}, {219, 252}, {219, 258}, {219, 250}, {219, 249}, {220, 251}, {219, 248}},
		{{222, 319}, {222, 322}, {222, 318}, {221, 323}, {222, 317}, {222, 314}, {222, 316}, {221, 314}},
		{{275, 192}, {275, 193}, {275, 189}, {276, 195}, {275, 188}, {275, 186}, {274, 188}, {275, 185}},
		{{280, 255}, {280, 255}, {280, 252}, {281, 257}, {280, 250}, {280, 249}, {281, 251}, {280, 248}},
		{{284, 320}, {284, 322}, {283, 318}, {283, 323}, {283, 316}, {283, 314}, {284, 315}, {283, 313}},
		{{330, 223}, {331, 224}, {331, 220}, {331, 226}, {331, 219}, {331, 217}, {330, 220}, {332, 216}},
		{{336, 289}, {337, 291}, {336, 287}, {336, 292}, {336, 285}, {337, 283}, {335, 286}, {336, 282}}
	};
	static const int16 inPos[8][8][2] = {
		{{212, 195}, {212, 198}, {210, 195}, {213, 200}, {212, 198}, {211, 195}, {210, 197}, {211, 192}},
		{{214, 260}, {214, 262}, {213, 260}, {216, 264}, {214, 262}, {214, 259}, {212, 261}, {214, 255}},
		{{217, 325}, {216, 328}, {216, 323}, {218, 330}, {216, 328}, {216, 325}, {214, 327}, {217, 320}},
		{{270, 196}, {270, 200}, {270, 195}, {271, 202}, {270, 200}, {270, 196}, {268, 198}, {271, 192}},
		{{275, 259}, {274, 262}, {274, 258}, {276, 264}, {274, 262}, {274, 259}, {273, 260}, {275, 253}},
		{{278, 325}, {278, 327}, {277, 324}, {279, 330}, {277, 328}, {277, 325}, {276, 326}, {281, 319}},
		{{326, 228}, {325, 230}, {324, 226}, {327, 233}, {325, 231}, {325, 227}, {323, 229}, {326, 223}},
		{{331, 294}, {330, 297}, {330, 293}, {333, 298}, {330, 297}, {330, 294}, {329, 296}, {332, 289}}
	};
	if (!_ok || !load("p40_bg.pcx", bg))
		return;
	for (int k = 0; k < 8; k++)
		if (!load(Common::String::format("p40_k%d.bbm", k), rack[k]) || !load(Common::String::format("p40_f%d.bbm", k), held[k]) ||
			!load(Common::String::format("p40_u%d.bbm", k), in[k]) || !load(Common::String::format("p40_r%d.bbm", k), turned[k]))
			return;
	const int ox = 15, oy = 20, kEmpty = 99;
	int hook[8], hole[8], isTurned[8] = {};
	for (int i = 0; i < 8; i++) {
		hook[i] = i;
		hole[i] = kEmpty;
	}
	int carry = kEmpty, carryFrom = -1;
	Common::Point mouse;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		for (int s = 0; s < 8; s++)
			if (hook[s] != kEmpty)
				drawScreen(rack[hook[s]], kRack[hook[s]][s][1] + ox, kRack[hook[s]][s][0] + oy);
		for (int j = 0; j < 8; j++) {
			const int k = hole[j];
			if (k == kEmpty)
				continue;
			if (isTurned[j])
				drawScreen(turned[k], turnPos[j][k][1] + ox, turnPos[j][k][0] + oy);
			else
				drawScreen(in[k], inPos[j][k][1] + ox, inPos[j][k][0] + oy);
		}
		if (carry != kEmpty)
			drawScreen(held[carry], mouse.x - held[carry].surf.w / 2, mouse.y - held[carry].surf.h / 2);
		show();
	};
	auto hookAt = [&](const Common::Point &m) {
		for (int s = 0; s < 8; s++) {
			const int x = kHook[s] - 26 + ox, y = 126 - 26 + oy;
			if (m.x >= x && m.x < x + 52 && m.y >= y && m.y < y + 90)
				return s;
		}
		return -1;
	};
	auto holeAt = [&](const Common::Point &m) {
		for (int j = 0; j < 8; j++) {
			const int x = kHole[j][1] + ox, y = kHole[j][0] + oy;
			if (m.x >= x && m.x < x + 52 && m.y >= y && m.y < y + 53)
				return j;
		}
		return -1;
	};
	bool won = false;
	Common::String typed;
	PuzzleInput inp;
	render();
	while (!won && input(inp)) {
		const Common::Point m = inp.mouse;
		if (carry != kEmpty && m != mouse) {
			mouse = m;
			render();
		}
		mouse = m;
		if (inp.key == 27 || inp.rdown) {
			if (carry == kEmpty)
				break;
			// put the key back where it came from
			if (carryFrom < 8)
				hook[carryFrom] = carry;
			else
				hole[carryFrom - 8] = carry;
			carry = kEmpty;
			render();
			continue;
		}
		if (inp.key > 0 && inp.key < 128 && Common::isAlpha(inp.key)) {
			typed += (char)tolower(inp.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed.hasSuffix("keypunch")) {
				won = true;
				break;
			}
		}
		const int hk = hookAt(m), hl = holeAt(m);
		if (carry != kEmpty) {
			_vm->setCursor(0);
			if (!inp.down)
				continue;
			if (hk >= 0 && hook[hk] == kEmpty) {
				hook[hk] = carry;
				carry = kEmpty;
				sound("p40key.wav");
			} else if (hl >= 0 && hole[hl] == kEmpty) {
				hole[hl] = carry;
				isTurned[hl] = 0;
				carry = kEmpty;
				sound("p40insrt.wav");
			}
			render();
			continue;
		}
		const bool overKey = (hk >= 0 && hook[hk] != kEmpty) || (hl >= 0 && hole[hl] != kEmpty);
		_vm->setCursor(overKey ? 9 : ((m.x >= ox && m.x < ox + 114) || (m.x >= ox + 460 && m.x < ox + 600)) ? 11 : 0);
		if (!inp.down)
			continue;
		if (!overKey) {
			if ((m.x >= ox && m.x < ox + 114) || (m.x >= ox + 460 && m.x < ox + 600))
				break;
			continue;
		}
		if (hk >= 0) {
			carry = hook[hk];
			carryFrom = hk;
			hook[hk] = kEmpty;
			sound("p40key.wav");
			render();
			continue;
		}
		// a key in a keyhole: a click turns it, a drag pulls it out
		const Common::Point start = m;
		bool dragged = false;
		while (_held) {
			if (!input(inp))
				return;
			if (ABS(inp.mouse.x - start.x) > 5 || ABS(inp.mouse.y - start.y) > 5) {
				dragged = true;
				break;
			}
		}
		if (dragged && !isTurned[hl]) {
			carry = hole[hl];
			carryFrom = 8 + hl;
			hole[hl] = kEmpty;
			mouse = inp.mouse;
			sound("p40key.wav");
		} else if (!dragged) {
			if (isTurned[hl]) {
				isTurned[hl] = 0;
				sound("p40turn.wav");
			} else if (fits[hl][hole[hl]]) {
				isTurned[hl] = 1;
				sound("p40turn.wav");
			} else {
				sound("p40key.wav");
			}
		}
		render();
		won = true;
		for (int j = 0; j < 8; j++)
			if (!isTurned[j] || hole[j] != answer[j])
				won = false;
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 41: the half gear in the treasure room (bd_win 0x4297f8). Seven
// levers each add their up or down value (p41.ini); when they total the
// answer, every press of the button turns the gear one notch further, and
// the eighth notch opens it. A wrong total only jerks the arm.

class HalfGearPuzzle : public Puzzle {
public:
	HalfGearPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p41\\puzzle.pl") {}
	void run(int flagNum);
};

void HalfGearPuzzle::run(int flagNum) {
	static const int16 kUp[7][2] = { {20, 104}, {20, 157}, {20, 205}, {20, 252}, {20, 301}, {20, 350}, {20, 399} };	// (y, x)
	static const int16 kDown[7][2] = { {90, 90}, {90, 145}, {90, 196}, {90, 248}, {90, 300}, {90, 352}, {90, 404} };
	static const int kStage[8] = { 25, 52, 76, 102, 126, 152, 177, 205 };
	const int ox = 15, oy = 20;
	int answer = 0, value[7][2] = {};
	{
		Common::SeekableReadStream *s = _vm->openFile("p41\\p41.ini");
		if (!s)
			return;
		Common::String section;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			if (line.empty() || line[0] == ';')
				continue;
			if (line[0] == '[') {
				section = line;
				continue;
			}
			int b, v;
			if (section == "[ANSWER]")
				sscanf(line.c_str(), "num = %d", &answer);
			else if (sscanf(section.c_str(), "[BAR %d]", &b) == 1 && b >= 0 && b < 7) {
				if (sscanf(line.c_str(), "up = %d", &v) == 1)
					value[b][0] = v;
				else if (sscanf(line.c_str(), "down = %d", &v) == 1)
					value[b][1] = v;
			}
		}
		delete s;
	}
	PalImage bg, area, button, up[7], down[7];
	FrameSet gear, arm;
	if (!_ok || !load("p41_bg.pcx", bg) || !load("p41_area.bbm", area) || !load("p41_but.bbm", button) ||
		!loadFrames("p41_gear.smk", gear) || !loadFrames("p41_arm.smk", arm) || gear.size() == 0 || arm.size() == 0)
		return;
	for (int i = 0; i < 7; i++)
		if (!load(Common::String::format("p41_lu%d.bbm", i), up[i]) || !load(Common::String::format("p41_ld%d.bbm", i), down[i]))
			return;
	int state[7] = {}, gframe = 1, aframe = 1, stage = 0;
	bool pressed = false;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		drawScreen(area, 90 + ox, 20 + oy);
		for (int i = 0; i < 7; i++) {
			if (state[i])
				drawScreen(down[i], kDown[i][1] + ox, kDown[i][0] + oy);
			else
				drawScreen(up[i], kUp[i][1] + ox, kUp[i][0] + oy);
		}
		drawScreen(gear[MIN<int>(gframe, gear.size()) - 1], 48 + ox, 155 + oy);
		drawScreen(arm[MIN<int>(aframe, arm.size()) - 1], 301 + ox, 192 + oy);
		if (pressed)
			drawScreen(button, 446 + ox, 232 + oy);
		show();
	};
	auto leverAt = [&](const Common::Point &m) {
		for (int i = 0; i < 7; i++) {
			if (state[i] ? opaqueAt(down[i], Common::Point(kDown[i][1] + ox, kDown[i][0] + oy), m)
						 : opaqueAt(up[i], Common::Point(kUp[i][1] + ox, kUp[i][0] + oy), m))
				return i;
		}
		return -1;
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 7)
				typed.deleteChar(0);
			if (typed.hasSuffix("gearoil")) {
				won = true;
				break;
			}
		}
		const int lever = leverAt(m);
		const bool onButton = m.x >= 446 + ox && m.x < 446 + ox + 33 && m.y >= 232 + oy && m.y < 232 + oy + 30;
		_vm->setCursor(lever >= 0 || onButton ? 9 : ((m.x >= ox && m.x < ox + 85) || (m.x >= ox + 520 && m.x < ox + 605)) ? 11 : 0);
		if (!in.down)
			continue;
		if (lever >= 0) {
			state[lever] = !state[lever];
			sound(state[lever] ? "p41_down.wav" : "p41_up.wav");
			render();
			continue;
		}
		if (!onButton) {
			if ((m.x >= ox && m.x < ox + 85) || (m.x >= ox + 520 && m.x < ox + 605))
				break;
			continue;
		}
		sound("p41_butn.wav");
		pressed = true;
		render();
		while (_held)
			if (!input(in))
				return;
		pressed = false;
		int sum = 0;
		for (int i = 0; i < 7; i++)
			sum += value[i][state[i]];
		if (sum == answer && stage < 8) {
			sound("p41_gear.wav");
			for (; gframe <= kStage[stage]; gframe++) {
				render();
				wait(100);
			}
			gframe = kStage[stage];
			stage++;
			if (stage == 8)
				won = true;
		} else {
			// the arm jerks further the further off the total is
			const int reach = sum < 0 ? 2 : sum <= 5 ? 4 : sum <= 9 ? 6 : 9;
			sound("p41_levr.wav");
			for (aframe = 1; aframe <= reach; aframe++) {
				render();
				wait(100);
			}
			for (aframe = reach; aframe > 0; aframe--) {
				render();
				wait(100);
			}
			aframe = 1;
		}
		render();
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// Puzzle 42: the winch switches (bd_win 0x42a468). Two levers, each with an
// on and an off button; their positions live in flags arg, arg+1, and with
// both thrown the rope winds in once (arg+2).

class WinchPuzzle : public Puzzle {
public:
	WinchPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p42\\puzzle.pl") {}
	void run(int flagBase);
};

void WinchPuzzle::run(int flagBase) {
	static const int16 kButton[4][2] = { {293, 171}, {310, 265}, {334, 174}, {352, 265} };	// (y, x)
	const int ox = 15, oy = 20;
	int a = _vm->flag(flagBase) ? 1 : 0, b = _vm->flag(flagBase + 1) ? 1 : 0, rope = _vm->flag(flagBase + 2) ? 1 : 0;
	PalImage bg, lever[4], knob[4], button[4];
	if (!_ok || !load(rope ? "p42_bg2.pcx" : "p42_bg.pcx", bg))
		return;
	for (int i = 0; i < 4; i++)
		if (!load(Common::String::format("p42_l%d.bbm", i), lever[i]) || !load(Common::String::format("p42_o%d.bbm", i), knob[i]) ||
			!load(Common::String::format("p42_pr%d.bbm", i), button[i]))
			return;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		drawScreen(lever[a ? 2 : 0], 145 + ox, 148 + oy);
		drawScreen(knob[a ? 2 : 0], 159 + ox, 267 + oy);
		drawScreen(lever[b ? 3 : 1], 332 + ox, 181 + oy);
		drawScreen(knob[b ? 3 : 1], 255 + ox, 290 + oy);
		show();
	};
	PuzzleInput in;
	render();
	while (input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		int hit = -1;
		for (int i = 0; i < 4 && hit < 0; i++)
			if (opaqueAt(button[i], Common::Point(kButton[i][1] + ox, kButton[i][0] + oy), m))
				hit = i;
		_vm->setCursor(hit >= 0 ? 9 : (m.y >= oy && m.y < oy + 75) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (m.y >= oy && m.y < oy + 75)
				break;
			continue;
		}
		if (hit == 0 && a != 1) {
			sound("p42left.wav");
			a = 1;
		} else if (hit == 2 && a != 0) {
			sound("p42left.wav");
			a = 0;
		} else if (hit == 1 && b != 0) {
			sound("p42right.wav");
			b = 0;
		} else if (hit == 3 && b != 1) {
			sound("p42right.wav");
			b = 1;
		} else {
			continue;
		}
		render();
		if (a && b && !rope) {
			// both levers thrown: the winch hauls the rope in
			if (!_vm->playMovie("p42rope.tsh", Common::String(), ox, oy, true))
				return;
			rope = 1;
			load("p42_bg2.pcx", bg);
			render();
		}
	}
	_vm->_flags[flagBase] = a;
	_vm->_flags[flagBase + 1] = b;
	_vm->_flags[flagBase + 2] = rope;
}

// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// do_function 44: the temple dials (bd_win 0x42ae70). Four walls each carry
// four rotating bands; dragging a band sideways turns it one of 48 steps per
// 20 pixels. The positions persist, and the door opens once all sixteen bands
// of the four walls show the target symbols.

class TempleDialsPuzzle : public Puzzle {
public:
	TempleDialsPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p44\\puzzle.pl") {}
	void run(int wall, int flagNum);
};

void TempleDialsPuzzle::run(int wall, int flagNum) {
	static const int kStart[16] = { 1, 20, 30, 40, 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4 };
	static const int kTarget[16] = { 33, 36, 45, 24, 48, 12, 6, 36, 39, 21, 48, 18, 21, 6, 12, 9 };
	static const int16 kPos[4][4][2] = {	// (y, x)
		{ {54, 118}, {142, 118}, {225, 118}, {290, 118} },
		{ {51, 95}, {142, 95}, {228, 95}, {292, 95} },
		{ {48, 126}, {143, 126}, {234, 126}, {302, 126} },
		{ {51, 108}, {152, 108}, {236, 108}, {305, 108} }
	};
	const int ox = 15, oy = 20;
	if (wall < 0 || wall > 3)
		return;
	PalImage bg, mask[4];
	FrameSet band[4];
	if (!_ok || !load(Common::String::format("p44_bg%d.pcx", wall), bg))
		return;
	for (int i = 0; i < 4; i++) {
		if (!load(Common::String::format("p44_t%d%d.bbm", wall, i), mask[i]))
			return;
		if (!loadFrames(Common::String::format("p44_s%d%d.smk", wall, i), band[i]) || band[i].size() == 0)
			return;
		for (uint f = 0; f < band[i].size(); f++)
			band[i].frames[f]->keyColor = 255;	// the bands' gaps show the wall behind
	}
	int pos[16];
	for (int i = 0; i < 16; i++) {
		const Common::String k = Common::String::format("@p44.%d", i);
		pos[i] = _vm->_vars.contains(k) ? _vm->_vars[k] : kStart[i];
	}
	int *cur = pos + wall * 4;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		for (int i = 0; i < 4; i++)
			drawScreen(band[i][CLIP<int>(cur[i], 1, band[i].size()) - 1], kPos[wall][i][1] + ox, kPos[wall][i][0] + oy);
		show();
	};
	_vm->_flags[flagNum] = 0;
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 6)
				typed.deleteChar(0);
			if (typed.hasSuffix("temple")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		for (int i = 0; i < 4 && hit < 0; i++)
			if (opaqueAt(mask[i], Common::Point(kPos[wall][i][1] + ox, kPos[wall][i][0] + oy), m))
				hit = i;
		const bool exitZone = m.y >= oy && m.y < oy + 450 &&
			((m.x >= ox && m.x < ox + 100) || (m.x >= ox + 499 && m.x < ox + 599));
		_vm->setCursor(hit >= 0 ? 9 : exitZone ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (exitZone)
				break;
			continue;
		}
		// turn the band while the button is held
		int anchor = m.x, last = m.x;
		bool turning = false;
		while (in.held && input(in)) {
			if (in.mouse.x != last) {
				if (!turning)
					sound("p44turn.wav");
				turning = true;
				last = in.mouse.x;
			}
			const int d = in.mouse.x - anchor;
			if (d < -20 || d > 20) {
				anchor = in.mouse.x;
				if (d < 1)
					cur[hit] = cur[hit] - 1 < 1 ? 48 : cur[hit] - 1;
				else
					cur[hit] = cur[hit] + 1 > 48 ? 1 : cur[hit] + 1;
				render();
				wait(50);
			} else {
				wait(10);
			}
		}
		for (int i = 0; i < 16; i++)
			_vm->_vars[Common::String::format("@p44.%d", i)] = pos[i];
		debugC(1, kDebugScript, "Temple wall %d: %d %d %d %d", wall, cur[0], cur[1], cur[2], cur[3]);
		won = true;
		for (int i = 0; i < 16; i++)
			if (pos[i] != kTarget[i])
				won = false;
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// do_function 46: the slider lock (bd_win 0x42b658). Blocks of 1x1, 2x1 and
// 1x2 squares slide on a 10x6 grid; dragging a block pushes it one square at a
// time towards the pointer. The lock opens once all four corner squares are
// clear. Layout from p46\p46_ini.ini: 1 square, 2 horizontal, 3 vertical,
// 4 inactive, 5 empty; unlisted squares belong to the block before them.

class SliderLockPuzzle : public Puzzle {
public:
	SliderLockPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p46\\puzzle.pl") {}
	void run(int flagNum);
};

void SliderLockPuzzle::run(int flagNum) {
	static const int kCorner[4] = { 0, 9, 50, 59 };
	static const int16 kCover[4][2] = { {46, 21}, {47, 514}, {315, 21}, {315, 512} };	// (y, x)
	const int ox = 15, oy = 20, kCell = 53, kGridX = 36, kGridY = 53;
	const int kEmpty = 5;
	int cell[60];
	struct Block { int type, sq; };
	Common::Array<Block> blocks;
	{
		Common::SeekableReadStream *s = _vm->openFile("p46\\p46_ini.ini");
		if (!s)
			return;
		for (int i = 0; i < 60; i++)
			cell[i] = 0;
		bool inPos = false;
		while (!s->eos() && !s->err()) {
			Common::String line = s->readLine();
			line.trim();
			if (line.hasPrefix("["))
				inPos = line.hasPrefix("[POSITION]");
			int n, v;
			if (inPos && sscanf(line.c_str(), "square %d = %d", &n, &v) == 2 && n >= 0 && n < 60) {
				cell[n] = v;
				if (v >= 1 && v <= 3) {
					Block b = { v, n };
					blocks.push_back(b);
				}
			}
		}
		delete s;
	}
	PalImage bg, cover[4];
	Common::Array<PalImage> img;
	img.resize(blocks.size());
	if (!_ok || blocks.empty() || !load("p46_bg.pcx", bg))
		return;
	for (uint i = 0; i < blocks.size(); i++)
		if (!load(Common::String::format("p46_b%d.bbm", i), img[i]))
			return;
	for (int i = 0; i < 4; i++)
		if (!load(Common::String::format("p46_c%d.bbm", i), cover[i]))
			return;
	auto cellPos = [&](int sq) {
		return Common::Point(ox + kGridX + (sq % 10) * kCell, oy + kGridY + (sq / 10) * kCell);
	};
	// squares a block of this type covers when its top-left square is sq
	auto footprint = [](int type, int sq, int out[2]) {
		out[0] = sq;
		out[1] = type == 2 ? sq + 1 : type == 3 ? sq + 10 : -1;
	};
	int moving = -1;
	Common::Point slide;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		for (uint i = 0; i < blocks.size(); i++) {
			Common::Point p = cellPos(blocks[i].sq);
			if ((int)i == moving)
				p += slide;
			drawScreen(img[i], p.x, p.y);
		}
		for (int i = 0; i < 4; i++)
			drawScreen(cover[i], kCover[i][1] + ox, kCover[i][0] + oy);
		show();
	};
	auto cornersClear = [&]() {
		for (int i = 0; i < 4; i++)
			if (cell[kCorner[i]] != kEmpty)
				return false;
		return true;
	};
	auto blockAt = [&](const Common::Point &m) {
		for (uint i = 0; i < blocks.size(); i++) {
			const Common::Point p = cellPos(blocks[i].sq);
			const int w = blocks[i].type == 2 ? 2 * kCell : kCell, h = blocks[i].type == 3 ? 2 * kCell : kCell;
			if (m.x >= p.x && m.x < p.x + w && m.y >= p.y && m.y < p.y + h)
				return (int)i;
		}
		return -1;
	};
	// try to move block b one square (dr rows, dc columns)
	auto tryMove = [&](int b, int dr, int dc) {
		Block &bl = blocks[b];
		int from[2], to[2];
		footprint(bl.type, bl.sq, from);
		const int r = bl.sq / 10 + dr, c = bl.sq % 10 + dc;
		const int lastR = bl.type == 3 ? 4 : 5, lastC = bl.type == 2 ? 8 : 9;
		if (r < 0 || r > lastR || c < 0 || c > lastC)
			return false;
		footprint(bl.type, r * 10 + c, to);
		for (int k = 0; k < 2; k++) {
			if (to[k] < 0 || to[k] == from[0] || to[k] == from[1])
				continue;
			if (cell[to[k]] != kEmpty)
				return false;
		}
		bool cornerWas[4];
		for (int i = 0; i < 4; i++)
			cornerWas[i] = cell[kCorner[i]] == kEmpty;
		for (int k = 0; k < 2; k++)
			if (from[k] >= 0)
				cell[from[k]] = kEmpty;
		cell[to[0]] = bl.type;
		if (to[1] >= 0)
			cell[to[1]] = 0;
		bool opened = false, closed = false;
		for (int i = 0; i < 4; i++) {
			const bool now = cell[kCorner[i]] == kEmpty;
			opened |= now && !cornerWas[i];
			closed |= !now && cornerWas[i];
		}
		if (opened)
			sound("p46unlok.wav");
		sound("p46_move.wav");
		// slide 53 pixels, speeding up as in the original
		moving = b;
		int delay = 60;
		for (int d = 5; d < kCell; d += 5) {
			slide = Common::Point(dc * (d - kCell), dr * (d - kCell));
			bl.sq = r * 10 + c;
			render();
			wait(delay);
			delay = MAX(delay - 5, 10);
		}
		slide = Common::Point();
		moving = -1;
		bl.sq = r * 10 + c;
		render();
		if (closed)
			sound("p46lock.wav");
		return true;
	};
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 9)
				typed.deleteChar(0);
			if (typed.hasSuffix("blockhead")) {
				won = true;
				break;
			}
		}
		const int hit = blockAt(m);
		const bool exitZone = (m.y >= oy && m.y < oy + 48) || (m.y >= oy + 382 && m.y < oy + 450);
		_vm->setCursor(hit >= 0 ? 9 : exitZone ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (exitZone)
				break;
			continue;
		}
		// the pointer is pulled to the block's centre; moving it more than
		// 5 pixels away pushes the block that way (vertical first)
		auto centre = [&]() {
			Common::Point p = cellPos(blocks[hit].sq);
			return Common::Point(p.x + 26, p.y + 26);
		};
		Common::Point c = centre();
		g_system->warpMouse(c.x, c.y);
		_vm->_mouse = c;
		while (in.held && input(in) && !won) {
			const int dy = in.mouse.y - c.y, dx = in.mouse.x - c.x;
			int dr = 0, dcol = 0;
			if (dy < -5)
				dr = -1;
			else if (dy > 5)
				dr = 1;
			else if (dx < -5)
				dcol = -1;
			else if (dx > 5)
				dcol = 1;
			if ((dr || dcol) && tryMove(hit, dr, dcol)) {
				won = cornersClear();
				if (!won) {
					c = centre();
					g_system->warpMouse(c.x, c.y);
					_vm->_mouse = c;
				}
			}
			wait(10);
		}
		debugC(1, kDebugScript, "Slider lock: block %d at %d, corners %d %d %d %d", hit, blocks[hit].sq,
			cell[0], cell[9], cell[50], cell[59]);
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// do_function 47: the rock tablet (bd_win 0x42cc7c, mode 1). Twelve stone
// fragments lie in a basin under rippling light (p471_op.smk is a light map
// indexing the 32-level shade table p471.ltb). Fragments are dragged freely
// but cannot pass through each other. The tablet is complete when each
// column (fragments k, k + 4, k + 8) is assembled to within 10 pixels and the
// columns run left to right.

//
// Mode 0 is the stone in the inventory (item 34, puzzle\p47): the same
// fragments (p470_*) on the black 500x450 inventory view, moved the same way
// but with no light, no shadow and no solution; where they lie is kept
// (0x498fa0). Mode 1 always starts from the scattered layout.

class RockTabletPuzzle : public Puzzle {
public:
	RockTabletPuzzle(BlackDahliaEngine *vm, int mode) : Puzzle(vm, mode ? "p47\\puzzle.pl" : "puzzle\\p47\\puzzle.pl"), _mode(mode) {}
	void run(int flagNum);
private:
	int _mode;
};

void RockTabletPuzzle::run(int flagNum) {
	static const int16 kStart[12][2] = {	// (y, x) screen
		{188, 385}, {305, 117}, {94, 200}, {225, 256}, {352, 332}, {110, 468},
		{81, 36}, {189, 153}, {358, 209}, {217, 42}, {54, 318}, {285, 426}
	};
	static const int16 kTarget[12][2] = {
		{160, 149}, {159, 223}, {161, 297}, {160, 372}, {234, 150}, {233, 225},
		{234, 298}, {234, 373}, {306, 148}, {307, 223}, {307, 298}, {307, 372}
	};
	static const int16 kInventory[12][2] = {	// (y, x) in the inventory view
		{123, 406}, {307, 106}, {39, 149}, {158, 204}, {362, 393}, {26, 386},
		{41, 16}, {181, 79}, {318, 230}, {267, 17}, {116, 309}, {256, 369}
	};
	const bool inv = _mode == 0;
	const int bx = inv ? 0 : 20, by = inv ? 0 : 14;
	const int top = inv ? 0 : 30;
	PalImage bg, lit, piece[12];
	FrameSet light;
	if (!_ok)
		return;
	for (int i = 0; i < 12; i++)
		if (!load(Common::String::format("p47%d_%d.bbm", inv ? 0 : 1, i), piece[i]))
			return;
	if (inv) {
		bg.surf.create(500, 450, Graphics::PixelFormat::createFormatCLUT8());
		bg.surf.fillRect(Common::Rect(0, 0, 500, 450), 0);
		memcpy(bg.pal, piece[0].pal, sizeof(bg.pal));
	} else if (!load("p471.pcx", bg) || !loadFrames("p471_op.smk", light) || light.size() == 0) {
		return;
	}
	byte ltb[32 * 256];
	if (!inv) {
		Common::SeekableReadStream *s = _vm->openFile("p471.ltb");
		if (!s || s->read(ltb, sizeof(ltb)) != sizeof(ltb)) {
			delete s;
			return;
		}
		delete s;
	}
	lit.surf.create(bg.surf.w, bg.surf.h, Graphics::PixelFormat::createFormatCLUT8());
	memcpy(lit.pal, bg.pal, sizeof(lit.pal));
	// relight the basin: each light-map pixel covers 2x2 backdrop pixels and
	// selects a row of the shade table; colour 255 leaves the backdrop alone
	auto relight = [&](const PalImage &map) {
		for (int y = 0; y < bg.surf.h; y++) {
			const byte *src = (const byte *)bg.surf.getBasePtr(0, y);
			byte *dst = (byte *)lit.surf.getBasePtr(0, y);
			const int my = y / 2;
			for (int x = 0; x < bg.surf.w; x++) {
				const int mx = x / 2;
				int level = 31;
				if (my < map.surf.h && mx < map.surf.w)
					level = *(const byte *)map.surf.getBasePtr(mx, my);
				dst[x] = level == 255 ? src[x] : ltb[(level & 31) * 256 + src[x]];
			}
		}
	};
	Common::Point pos[12];
	for (int i = 0; i < 12; i++) {
		const Common::String k = Common::String::format("@p470.%d", i);
		if (!inv)
			pos[i] = Common::Point(kStart[i][1], kStart[i][0]);
		else if (_vm->_vars.contains(k))
			pos[i] = Common::Point(_vm->_vars[k] % 1000, _vm->_vars[k] / 1000);
		else
			pos[i] = Common::Point(kInventory[i][1], kInventory[i][0]);
	}
	int held = -1;
	uint frame = 0;
	uint32 nextFrame = 0;
	auto render = [&]() {
		if (inv)
			_vm->renderFrame();
		else
			clearView();
		drawScreen(inv ? bg : lit, bx, by);
		for (int i = 0; i < 12; i++)
			if (i != held)
				drawScreen(piece[i], pos[i].x, pos[i].y);
		if (held >= 0 && inv) {
			drawScreen(piece[held], pos[held].x, pos[held].y);
		} else if (held >= 0) {
			// the lifted fragment casts a shadow on the basin
			const PalImage &p = piece[held];
			for (int y = 0; y < p.surf.h; y++) {
				const int sy = pos[held].y + 6 + y - by;
				if (sy < 0 || sy >= lit.surf.h)
					continue;
				const byte *src = (const byte *)p.surf.getBasePtr(0, y);
				for (int x = 0; x < p.surf.w; x++) {
					const int sx = pos[held].x + 6 + x - bx;
					if (sx < 0 || sx >= lit.surf.w || (int)src[x] == p.keyColor)
						continue;
					uint8 r, g, b;
					const byte c = ltb[*(const byte *)lit.surf.getBasePtr(sx, sy)];
					r = lit.pal[c * 3]; g = lit.pal[c * 3 + 1]; b = lit.pal[c * 3 + 2];
					_vm->_screen.setPixel(sx + bx, sy + by, _vm->_screen.format.RGBToColor(r, g, b));
				}
			}
			drawScreen(p, pos[held].x, pos[held].y);
		}
		show();
	};
	auto collides = [&](int a, const Common::Point &pa) {
		const PalImage &ia = piece[a];
		for (int b = 0; b < 12; b++) {
			if (b == a)
				continue;
			const PalImage &ib = piece[b];
			const int x0 = MAX<int>(pa.x, pos[b].x), x1 = MIN<int>(pa.x + ia.surf.w, pos[b].x + ib.surf.w);
			const int y0 = MAX<int>(pa.y, pos[b].y), y1 = MIN<int>(pa.y + ia.surf.h, pos[b].y + ib.surf.h);
			for (int y = y0; y < y1; y++)
				for (int x = x0; x < x1; x++)
					if (*(const byte *)ia.surf.getBasePtr(x - pa.x, y - pa.y) != ia.keyColor &&
						*(const byte *)ib.surf.getBasePtr(x - pos[b].x, y - pos[b].y) != ib.keyColor)
						return true;
		}
		return false;
	};
	auto solved = [&]() {
		for (int k = 0; k < 4; k++) {
			const int dx = pos[k].x - kTarget[k][1], dy = pos[k].y - kTarget[k][0];
			for (int j = k + 4; j < 12; j += 4) {
				if (ABS(pos[j].x - dx - kTarget[j][1]) > 10 || ABS(pos[j].y - dy - kTarget[j][0]) > 10)
					return false;
			}
		}
		return pos[0].x < pos[1].x && pos[1].x < pos[2].x && pos[2].x < pos[3].x;
	};
	if (!inv)
		relight(light[0]);
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	Common::Point grab;
	bool bumped = false;
	render();
	while (!won && input(in)) {
		const uint32 now = g_system->getMillis();
		if (!inv && now >= nextFrame) {
			frame = (frame + 1) % light.size();
			relight(light[frame]);
			nextFrame = now + 71;
			render();
		}
		const Common::Point m = in.mouse;
		if (held < 0) {
			if (in.key == 27 || in.rdown) {
				if (inv)
					_vm->_invClose = true;
				break;
			}
			if (!inv && in.key > 0 && in.key < 128 && Common::isAlnum(in.key)) {
				typed += (char)tolower(in.key);
				if (typed.size() > 6)
					typed.deleteChar(0);
				if (typed.hasSuffix("rock33")) {
					won = true;
					break;
				}
			}
			int hit = -1;
			for (int i = 11; i >= 0 && hit < 0; i--)
				if (opaqueAt(piece[i], pos[i], m))
					hit = i;
			_vm->setCursor(hit >= 0 ? 9 : (!inv && m.y < 70) ? 11 : 0);
			if (!in.down)
				continue;
			if (hit < 0) {
				if (inv ? (m.x >= 500 && _vm->inventoryPanelClick() == kExecReturn) : m.y < 70)
					break;
				continue;
			}
			held = hit;
			grab = m - pos[hit];
			bumped = false;
			render();
			continue;
		}
		if (!in.held) {
			debugC(1, kDebugScript, "Rock tablet: piece %d at (%d, %d)", held, pos[held].x, pos[held].y);
			held = -1;
			render();
			if (!inv)
				won = solved();
			continue;
		}
		// follow the pointer, stopping at the first contact with another fragment
		const PalImage &p = piece[held];
		Common::Point want = m - grab;
		want.x = CLIP<int>(want.x, bx, bx + bg.surf.w - p.surf.w);
		want.y = CLIP<int>(want.y, by + top, by + bg.surf.h - p.surf.h);
		if (want == pos[held])
			continue;
		const Common::Point from = pos[held];
		const int steps = MAX(ABS(want.x - from.x), ABS(want.y - from.y));
		bool hitRock = false;
		for (int k = 1; k <= steps; k++) {
			const Common::Point c(from.x + (want.x - from.x) * k / steps, from.y + (want.y - from.y) * k / steps);
			if (collides(held, c)) {
				hitRock = true;
				break;
			}
			pos[held] = c;
		}
		if (hitRock && !bumped)
			sound("p47_rock.wav");
		bumped = hitRock;
		if (hitRock) {
			const Common::Point c = pos[held] + grab;
			g_system->warpMouse(c.x, c.y);
			_vm->_mouse = c;
		}
		render();
	}
	if (inv) {
		for (int i = 0; i < 12; i++)
			_vm->_vars[Common::String::format("@p470.%d", i)] = pos[i].y * 1000 + pos[i].x;
		_vm->_invSkipScene = true;
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// do_function 70: the tracing (bd_win 0x4323dc). A drawing on translucent
// paper (p70\p70ovl2.pcx, white = clear) follows the pointer over the scene
// so it can be lined up with the landscape behind it. The original blends it
// through the remap table p70ovl.rtp; here the ink multiplies the scene.

class TracingPuzzle : public Puzzle {
public:
	TracingPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, nullptr) {}
	void run();
};

void TracingPuzzle::run() {
	PalImage ink;
	if (!load("p70\\p70ovl2.pcx", ink))
		return;
	ink.keyColor = 255;
	Graphics::ManagedSurface scene(kScreenWidth, kScreenHeight, _vm->_screen.format);
	scene.blitFrom(_vm->_screen);
	Graphics::ManagedSurface &dst = _vm->_screen;
	Common::Point last(-1000, -1000);
	PuzzleInput in;
	_vm->setCursor(0);
	while (input(in)) {
		if (in.key == 27 || in.rdown || (in.down && in.mouse.y < 15 + 100))
			break;
		if (in.mouse == last)
			continue;
		last = in.mouse;
		dst.blitFrom(scene);
		const int x0 = in.mouse.x - ink.surf.w / 2, y0 = in.mouse.y - ink.surf.h / 2;
		for (int y = 0; y < ink.surf.h; y++) {
			const int dy = y0 + y;
			if (dy < 15 || dy >= 15 + 450)
				continue;
			const byte *src = (const byte *)ink.surf.getBasePtr(0, y);
			for (int x = 0; x < ink.surf.w; x++) {
				const int dx = x0 + x;
				if (dx < 20 || dx >= 20 + 600 || src[x] == 255)
					continue;
				uint8 r, g, b;
				dst.format.colorToRGB(dst.getPixel(dx, dy), r, g, b);
				const byte *c = ink.pal + src[x] * 3;
				dst.setPixel(dx, dy, dst.format.RGBToColor(r * c[0] / 255, g * c[1] / 255, b * c[2] / 255));
			}
		}
		show();
	}
	dst.blitFrom(scene);
}

// ---------------------------------------------------------------------------
// do_function 78: the golf-tee board (bd_win 0x435460). Ten holes in a
// triangle; tees can be lifted and put in any empty hole or laid on the
// table beside the board, and taken back from there. The original keeps no
// score and sets no flag.

class TeeBoardPuzzle : public Puzzle {
public:
	TeeBoardPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p78\\puzzle.pl") {}
	void run();
};

void TeeBoardPuzzle::run() {
	static const int16 kTee[10][2] = {	// (y, x) of each tee sprite
		{69, 217}, {124, 165}, {120, 263}, {194, 94}, {184, 213},
		{174, 320}, {280, 13}, {275, 149}, {262, 279}, {247, 388}
	};
	static const int16 kHole[10][2] = {	// (y, x) of each empty hole
		{144, 233}, {193, 192}, {189, 273}, {257, 138}, {248, 233},
		{240, 321}, {333, 86}, {326, 187}, {316, 287}, {304, 375}
	};
	static const int kStart[10] = { 1, 1, 1, 1, 1, 0, 1, 1, 1, 1 };
	const int ox = 20, oy = 14, pileX = 350, pileY = 80;
	PalImage bg, tee[10], hole[10], held;
	Common::Array<PalImage> pile;
	if (!_ok || !load("p78_bg.pcx", bg) || !load("p78_m.bbm", held))
		return;
	for (int i = 0; i < 10; i++)
		if (!load(Common::String::format("p78_p%d.bbm", i), tee[i]) || !load(Common::String::format("p78_hs%d.bbm", i), hole[i]))
			return;
	pile.resize(11);
	for (int i = 0; i <= 10; i++)
		if (!load(Common::String::format("p78_s%d.bbm", i), pile[i]))
			return;
	int in[10];
	for (int i = 0; i < 10; i++)
		in[i] = kStart[i];
	int onTable = 1;
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		drawScreen(pile[CLIP(onTable, 0, 10)], pileX + ox, pileY + oy);
		for (int i = 0; i < 10; i++)
			if (in[i])
				drawScreen(tee[i], kTee[i][1] + ox, kTee[i][0] + oy);
		show();
	};
	auto teeAt = [&](const Common::Point &m) {
		for (int i = 9; i >= 0; i--)
			if (in[i] && opaqueAt(tee[i], Common::Point(kTee[i][1] + ox, kTee[i][0] + oy), m))
				return i;
		return -1;
	};
	auto holeAt = [&](const Common::Point &m) {
		for (int i = 0; i < 10; i++)
			if (!in[i] && opaqueAt(hole[i], Common::Point(kHole[i][1] + ox, kHole[i][0] + oy), m))
				return i;
		return -1;
	};
	auto onPile = [&](const Common::Point &m) {
		return opaqueAt(pile[10], Common::Point(pileX + ox, pileY + oy), m);
	};
	auto exitZone = [&](const Common::Point &m) {
		return (m.y >= oy && m.y < oy + 60) || (m.y >= oy + 392 && m.y < oy + 452);
	};
	bool holding = false;
	PuzzleInput inp;
	render();
	while (input(inp)) {
		const Common::Point m = inp.mouse;
		if (inp.key == 27 || (inp.rdown && !holding))
			break;
		if (!holding) {
			const int t = teeAt(m);
			const bool hot = t >= 0 || (onTable > 0 && onPile(m));
			_vm->setCursor(hot ? 9 : exitZone(m) ? 11 : 0);
			if (!inp.down)
				continue;
			if (t >= 0) {
				in[t] = 0;
			} else if (onTable > 0 && onPile(m)) {
				onTable--;
			} else {
				if (exitZone(m))
					break;
				continue;
			}
			holding = true;
			Common::Array<PalImage *> frames;
			PalImage *img = new PalImage();
			_vm->loadImage("p78_m.bbm", *img);
			frames.push_back(img);
			_vm->setCustomCursor(frames);
			render();
			continue;
		}
		if (!inp.down && !inp.rdown)
			continue;
		const int h = holeAt(m);
		if (h >= 0) {
			in[h] = 1;
			sound("c33in.wav");
		} else if (onPile(m) || inp.rdown) {
			onTable = MIN(onTable + 1, 10);
			sound("c33drop.wav");
		} else {
			continue;
		}
		holding = false;
		_vm->setCursor(0);
		render();
	}
	if (holding)
		onTable++;
}

// ---------------------------------------------------------------------------
// do_function 76: the cuckoo clock (bd_win 0x4341f0). Both hands are turned
// by dragging round the dial (24 positions each). Running the minute hand
// past twelve while the hour hand points at an odd position opens the cuckoo
// door; the lock opens when a hand is let go at hour 11 / minute 23 while
// the door is still open. The note beside the clock can be read.

class CuckooClockPuzzle : public Puzzle {
public:
	CuckooClockPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p76\\puzzle.pl") {}
	void run(int flagNum);
};

void CuckooClockPuzzle::run(int flagNum) {
	// all positions are screen coordinates, as in the original
	const int bgX = 15, bgY = 20, handX = 271, handY = 84, doorX = 275, doorY = 240;
	const int cx = 338, cy = 157;
	const Common::Rect noteHot(189, 262, 189 + 92, 262 + 125);
	PalImage bg, note;
	FrameSet hand[2], door;
	if (!_ok || !load("p76_bg.pcx", bg) || !load("p76_note.pcx", note))
		return;
	if (!loadFrames("p76_min.smk", hand[0]) || !loadFrames("p76_hour.smk", hand[1]) || !loadFrames("p76_door.smk", door))
		return;
	for (int h = 0; h < 2; h++)
		for (uint f = 0; f < hand[h].size(); f++)
			hand[h].frames[f]->keyColor = 255;
	for (uint f = 0; f < door.size(); f++)
		door.frames[f]->keyColor = 255;
	int pos[2] = { 1, 19 };	// minute, hour
	int doorFrame = 0;
	bool doorOpen = false;
	uint32 doorTime = 0;
	auto render = [&]() {
		clearView();
		drawScreen(bg, bgX, bgY);
		drawScreen(door[doorFrame], doorX, doorY);
		drawScreen(hand[1][pos[1] - 1], handX, handY);
		drawScreen(hand[0][pos[0] - 1], handX, handY);
		show();
	};
	auto angleAt = [&](const Common::Point &m) {
		int a = (int)round(atan2((double)(cy - m.y), (double)(m.x - cx)) * 180.0 / M_PI);
		return a < 0 ? a + 360 : a;
	};
	bool won = false;
	Common::String typed;
	int held = -1, lastAngle = 0;
	PuzzleInput in;
	render();
	while (!won && input(in)) {
		const Common::Point m = in.mouse;
		// the cuckoo door runs its animation on its own clock
		if (doorOpen && g_system->getMillis() - doorTime >= 50) {
			doorTime = g_system->getMillis();
			if (++doorFrame >= (int)door.size()) {
				doorFrame = 0;
				doorOpen = false;
				sound("p76close.wav");
			}
			render();
		}
		if (held >= 0) {
			if (!in.held) {
				held = -1;
				debugC(1, kDebugScript, "Cuckoo clock: minute %d hour %d door %d", pos[0], pos[1], doorOpen);
				if (pos[0] == 23 && pos[1] == 11 && doorOpen)
					won = true;
				continue;
			}
			const int a = angleAt(m);
			int d = a - lastAngle;
			if (d > 180)
				d -= 360;
			else if (d < -180)
				d += 360;
			int step = 0;
			if (d < -8)
				step = 1;	// clockwise
			else if (d > 8)
				step = -1;
			if (!step)
				continue;
			lastAngle = a;
			const int before = pos[0];
			pos[held] += step;
			if (pos[held] > 24)
				pos[held] = 1;
			else if (pos[held] < 1)
				pos[held] = 24;
			sound("p76tick.wav");
			if (!doorOpen && held == 0 && before == 24 && pos[0] == 1 && (pos[1] % 2) != 0) {
				doorOpen = true;
				doorFrame = 0;
				doorTime = g_system->getMillis();
				sound("p76open.wav");
			}
			render();
			continue;
		}
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 5)
				typed.deleteChar(0);
			if (typed.hasSuffix("bongo")) {
				won = true;
				break;
			}
		}
		int hit = -1;
		if (opaqueAt(hand[0][pos[0] - 1], Common::Point(handX, handY), m))
			hit = 0;
		else if (opaqueAt(hand[1][pos[1] - 1], Common::Point(handX, handY), m))
			hit = 1;
		const bool exitZone = m.y >= bgY && m.y < bgY + 450 && ((m.x >= 15 && m.x < 15 + 114) || (m.x >= 475 && m.x < 475 + 140));
		_vm->setCursor(hit >= 0 || noteHot.contains(m) ? 9 : exitZone ? 11 : 0);
		if (!in.down)
			continue;
		if (hit >= 0) {
			held = hit;
			lastAngle = angleAt(m);
		} else if (noteHot.contains(m)) {
			_vm->setCursor(0);
			if (!closeup(note))
				return;
			render();
		} else if (exitZone) {
			break;
		}
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// ---------------------------------------------------------------------------
// do_function 73 (bd_win 0x4326c4): the Saturn telescope. Mode 1
// (FUN_004326e1) is the mount: two thumb wheels set a latitude (-20..20) and
// a longitude (-45..45) shown on flip counters; each wheel half (90x45 hot
// spots) turns it one notch either way. The setting is kept between visits
// (globals 0x4a31b0 / 0x4a31ac in the original). Mode 2 (FUN_0043367b) is the
// eyepiece: the valley (p73_land.pcx) seen through a round spot of light,
// dragged with the mouse or moved with the arrow keys; a reticle shows the
// current bearing (black arrows) and the one dialled on the mount (pale
// arrows). Letting go on 5 / 27 is the solution (sets the script's flag);
// three other bearings show short movies of what is out there.

static const char *const kP73Lat = "@p73.lat";
static const char *const kP73Lon = "@p73.lon";

class TelescopeMountPuzzle : public Puzzle {
public:
	TelescopeMountPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p73\\puzzle.pl") {}
	void run();
};

void TelescopeMountPuzzle::run() {
	// hot spots and counter digits are (y, x) relative to the view at (15, 20)
	static const int kButtons[4][2] = { { 111, 15 }, { 111, 95 }, { 111, 474 }, { 111, 555 } };
	static const int kDigits[4][2] = { { 37, 105 }, { 37, 191 }, { 45, 416 }, { 48, 486 } };
	const int ox = 15, oy = 20;
	PalImage bg;
	FrameSet wheel[2];
	PalImage tens[2][10], ones[2][10], sign[2][2];
	if (!_ok || !load("p73_bg.pcx", bg) || !loadFrames("p73_w0.smk", wheel[0]) || !loadFrames("p73_w1.smk", wheel[1]))
		return;
	for (int s = 0; s < 2; s++) {
		const char side = s ? 'r' : 'l';
		for (int d = 0; d < (s ? 5 : 3); d++)
			if (!load(Common::String::format("p73_%c0%d.bbm", side, d), tens[s][d]))
				return;
		for (int d = 0; d < 10; d++)
			if (!load(Common::String::format("p73_%c1%d.bbm", side, d), ones[s][d]))
				return;
		for (int d = 0; d < 2; d++)
			if (!load(Common::String::format("p73_s%d%d.bbm", s, d), sign[s][d]))
				return;
	}
	const int limit[2] = { 20, 45 };
	int value[2] = { _vm->_vars.contains(kP73Lat) ? _vm->_vars[kP73Lat] : 0, _vm->_vars.contains(kP73Lon) ? _vm->_vars[kP73Lon] : 0 };
	int frame[2] = { 1, 1 };
	auto render = [&]() {
		clearView();
		drawScreen(bg, ox, oy);
		drawScreen(wheel[0][frame[0] - 1], ox + 0x18, oy + 0x6a);
		drawScreen(wheel[1][frame[1] - 1], ox + 0x1e0, oy + 0x6d);
		for (int s = 0; s < 2; s++) {
			const int mag = ABS(value[s]);
			drawScreen(tens[s][mag / 10], ox + kDigits[s * 2][1], oy + kDigits[s * 2][0]);
			drawScreen(ones[s][mag % 10], ox + kDigits[s * 2 + 1][1], oy + kDigits[s * 2 + 1][0]);
		}
		drawScreen(sign[0][value[0] >= 0], ox + 0x2f, oy + 0x25);
		drawScreen(sign[1][value[1] >= 0], ox + 0x163, oy + 0x26);
		show();
	};
	const Common::Rect exitRect(ox, oy + 260, ox + 600, oy + 260 + 190);
	PuzzleInput in;
	render();
	while (input(in)) {
		if (in.key == 27 || in.rdown)
			break;
		int hit = -1;
		for (int i = 0; i < 4; i++)
			if (Common::Rect(ox + kButtons[i][1], oy + kButtons[i][0], ox + kButtons[i][1] + 45, oy + kButtons[i][0] + 90).contains(in.mouse))
				hit = i;
		_vm->setCursor(hit >= 0 ? 4 : exitRect.contains(in.mouse) ? 11 : 0);
		if (!in.down)
			continue;
		if (hit < 0) {
			if (exitRect.contains(in.mouse))
				break;
			continue;
		}
		const int s = hit / 2, dir = (hit & 1) ? 1 : -1;
		if (value[s] == dir * limit[s])
			continue;	// the wheel is at its stop
		value[s] += dir;
		frame[s] += dir;
		if (frame[s] < 1)
			frame[s] = 54;
		else if (frame[s] > 54)
			frame[s] = 1;
		sound("p73flip.wav");
		render();
	}
	_vm->_vars[kP73Lat] = value[0];
	_vm->_vars[kP73Lon] = value[1];
}

class TelescopeViewPuzzle : public Puzzle {
public:
	TelescopeViewPuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p73\\puzzle.pl") {}
	void run(int flagNum);
};

void TelescopeViewPuzzle::run(int flagNum) {
	// bearings (latitude, longitude): the answer, then three sights
	static const int kSights[4][2] = { { 5, 27 }, { -8, -45 }, { -10, -25 }, { 2, 5 } };
	const int vx = 145, vy = 65;	// the eyepiece buffer on screen
	PalImage land, spot, g[4], a[8];
	if (!_ok || !load("p73_land.pcx", land) || !load("p73_spot.pcx", spot))
		return;
	for (int i = 0; i < 4; i++)
		if (!load(Common::String::format("p73_g%d.bbm", i), g[i]))
			return;
	for (int i = 0; i < 8; i++)
		if (!load(Common::String::format("p73_a%d.bbm", i), a[i]))
			return;
	for (int i = 0; i < 4; i++)
		g[i].keyColor = 255;
	for (int i = 0; i < 8; i++)
		a[i].keyColor = 255;
	Common::Array<byte> ltb;
	{
		Common::SeekableReadStream *s = _vm->openFile("p73_land.ltb");
		if (!s)
			return;
		ltb.resize(32 * 256);
		const bool ok = s->read(&ltb[0], ltb.size()) == ltb.size();
		delete s;
		if (!ok)
			return;
	}
	const int targetLat = _vm->_vars.contains(kP73Lat) ? _vm->_vars[kP73Lat] : 0;
	const int targetLon = _vm->_vars.contains(kP73Lon) ? _vm->_vars[kP73Lon] : 0;
	const int spotW = spot.surf.w * 2, spotH = spot.surf.h * 2;
	PalImage view;
	view.surf.create(spotW, spotH, Graphics::PixelFormat::createFormatCLUT8());
	memcpy(view.pal, land.pal, sizeof(view.pal));
	int sy = 0x139, sx = 0x19b;	// land scroll: latitude 0, longitude 0
	int lat = 0, lon = 0;
	auto render = [&]() {
		sy = CLIP(sy, 0, 0x266);
		sx = CLIP(sx, 0, 0x32d);
		lat = 20 - sy / 15;
		lon = sx / 9 - 45;
		// the land under the spot light (pixel-doubled map, key 255 = full light)
		for (int y = 0; y < spotH; y++) {
			byte *dst = (byte *)view.surf.getBasePtr(0, y);
			const byte *map = (const byte *)spot.surf.getBasePtr(0, y / 2);
			const int ly = sy + y;
			for (int x = 0; x < spotW; x++) {
				const int lx = sx + x;
				const byte c = (ly < land.surf.h && lx < land.surf.w) ? *(const byte *)land.surf.getBasePtr(lx, ly) : 0;
				const byte level = map[x / 2];
				dst[x] = level == 255 ? c : ltb[(level & 31) * 256 + c];
			}
		}
		clearView();
		drawScreen(view, vx, vy);
		// reticle: pale glow first, then the black scales and arrows
		drawScreen(g[2], vx + 0x3d, vy + 0x4f);
		{
			PalImage part;
			part.surf.copyFrom(g[3].surf.getSubArea(Common::Rect(0x25, 0, g[3].surf.w, g[3].surf.h)));
			memcpy(part.pal, g[3].pal, sizeof(part.pal));
			part.keyColor = 255;
			drawScreen(part, vx + 0x62, vy + 0xd1);
		}
		drawScreen(g[0], vx + 0x3e, vy + 0x50);
		drawScreen(g[1], vx + 0x3e, vy + 0xd2);
		const int curY = (sy / 15) * 3 + 0x53, curX = (sx / 9) * 2 + 0x65;
		const int tgtY = (20 - targetLat) * 3 + 0x53, tgtX = (targetLon + 45) * 2 + 0x65;
		drawScreen(a[4], vx + 0x59, vy + curY - 1);
		drawScreen(a[5], vx + curX - 1, vy + 0xcd);
		drawScreen(a[6], vx + 0x47, vy + tgtY - 1);
		drawScreen(a[7], vx + tgtX - 1, vy + 0xe1);
		drawScreen(a[0], vx + 0x5a, vy + curY);
		drawScreen(a[1], vx + curX, vy + 0xce);
		drawScreen(a[2], vx + 0x48, vy + tgtY);
		drawScreen(a[3], vx + tgtX, vy + 0xe2);
		show();
	};
	const Common::Rect exitTop(0, 0, 640, 60), exitBottom(0, 439, 640, 479);
	bool dragging = false, won = false;
	Common::Point last;
	PuzzleInput in;
	render();
	while (input(in)) {
		const Common::Point m = in.mouse;
		if (in.key == 27 || in.rdown)
			break;
		bool moved = false;
		if (in.key == Common::KEYCODE_UP || in.key == Common::KEYCODE_DOWN || in.key == Common::KEYCODE_LEFT || in.key == Common::KEYCODE_RIGHT) {
			int nlat = lat, nlon = lon;
			if (in.key == Common::KEYCODE_UP)
				nlat++;
			else if (in.key == Common::KEYCODE_DOWN)
				nlat--;
			else if (in.key == Common::KEYCODE_LEFT)
				nlon--;
			else
				nlon++;
			sy = (20 - nlat) * 15;
			sx = (nlon + 45) * 9;
			moved = true;
		}
		if (!dragging) {
			const bool exitZone = exitTop.contains(m) || exitBottom.contains(m);
			_vm->setCursor(exitZone ? 11 : 0);
			if (in.down) {
				if (exitZone)
					break;
				dragging = true;
				last = m;
			}
		} else if (in.held) {
			if (m != last) {
				sy += m.y - last.y;
				sx += m.x - last.x;
				last = m;
				moved = true;
			}
		} else {
			// let go: is something in sight?
			dragging = false;
			debugC(1, kDebugScript, "Telescope: %d / %d (dialled %d / %d)", lat, lon, targetLat, targetLon);
			int sight = -1;
			for (int i = 0; i < 4; i++)
				if (lat == kSights[i][0] && lon == kSights[i][1])
					sight = i;
			if (sight == 0) {
				won = true;
				break;
			}
			if (sight > 0) {
				const char *movie = sight == 1 ? (_vm->_rnd.getRandomNumber(1) ? "puzzle\\p73\\te2617a.tsh" : "puzzle\\p73\\te2617a2.tsh")
					: sight == 2 ? ((_vm->_rnd.getRandomNumber(3) == 0) ? "puzzle\\p73\\te3617a.tsh" : "puzzle\\p73\\te3617ee.tsh")
					: "puzzle\\p73\\te1617a.tsh";
				_vm->setCursor(0);
				if (!_vm->playMovie(movie, Common::String(), -1, -1, false) && (_vm->shouldStop() || _vm->_restoring))
					return;
				moved = true;
			}
		}
		if (moved)
			render();
	}
	if (won)
		_vm->_flags[flagNum] = 1;
}

// MCG images (bd_win 0x467bbc / 0x467ab0): header with the value count at
// byte 1, the mode at 4 and a 16-entry nibble delta table at 5; height and
// width at 0x16 / 0x18; data size at 0x1a, or (when 0) a "GCMS" block with
// a 32-bit size at 0x24. Nibble 15 = literal byte, 14 = run (mode 2 / 6),
// others add a delta modulo the value count; a value table follows the data.
bool decodeMcg(Common::SeekableReadStream *s, int &w, int &h, Common::Array<byte> &out) {
	if (!s)
		return false;
	Common::Array<byte> d(s->size());
	s->read(d.data(), d.size());
	delete s;
	if (d.size() < 0x1e)
		return false;
	h = READ_LE_UINT16(&d[0x16]);
	w = READ_LE_UINT16(&d[0x18]);
	uint n = READ_LE_UINT16(&d[0x1a]), start = 0x1c;
	if (!n) {
		if (d.size() < 0x28)
			return false;
		n = READ_LE_UINT32(&d[0x24]);
		start = 0x28;
	}
	const uint mod = d[1] + 1;
	const bool rle = d[4] == 2 || d[4] == 6;
	if (w <= 0 || h <= 0 || start + n + mod > d.size())
		return false;
	const byte *data = &d[start], *table = &d[start + n];
	auto at = [&](uint p) -> uint { return p < n ? data[p] : 0; };
	auto readByte = [&](uint p, int sh) -> uint { return ((at(p) | (at(p + 1) << 8)) >> sh) & 0xff; };
	const uint total = w * h;
	out.resize(total);
	uint o = 0, p = 1, cur = data[0];
	int sh = 0;
	out[o++] = table[cur % mod];
	while (o < total) {
		const uint nib = (at(p) >> sh) & 15;
		sh ^= 4;
		if (!sh)
			p++;
		if (nib == 15) {
			cur = readByte(p, sh);
			p++;
			out[o++] = table[cur % mod];
		} else if (nib == 14 && rle) {
			uint c = readByte(p, sh);
			p++;
			if (c == 255) {
				c = (readByte(p, sh) << 8) | readByte(p + 1, sh);
				p += 2;
			}
			c = (c + 2) & 0xffff;
			for (uint i = 0; i < c && o < total; i++)
				out[o++] = table[cur % mod];
		} else {
			cur += d[5 + nib];
			if (cur >= mod)
				cur -= mod;
			out[o++] = table[cur % mod];
		}
	}
	return true;
}

// ---------------------------------------------------------------------------
// do_function 59: Winslow's crate (bd_win 0x42dad4, T03 "winslow_crate").
// The crate is held shut by a pin (part 0), a latch (1), a handle (2) and a
// plate (3) that can be lifted off and put back on spots (7..19), plus three
// toggles: the buckle (4), the hasp (5) and the strap (6). The crate opens
// when the hasp and strap are both undone, the plate is on spot 18 and the
// handle on spot 11. All state is the original's: aiStack_31c holds, for
// parts 0..6, the spot or toggle value, and for spots 7..19 the part on it
// (-1 = empty). Images are stamped onto a persistent canvas exactly as the
// original stamps them onto its view surface. A dragged part changes its
// picture with the face of the crate under the pointer (p59_tem2.mcg).
// The original resets the crate on every visit; cheat word "boxtop".

class CratePuzzle : public Puzzle {
public:
	CratePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p59\\puzzle.pl") {}
	void run(int flagNum);

private:
	static const int kOx = 20, kOy = 15;
	PalImage _img[66], _hs[21], _ex[5], _part[4][3];
	Graphics::ManagedSurface _canvas;
	Common::Array<byte> _faces;	// 640x480 face index from p59_tem2.mcg
	int _s[20];
	bool _en[25];
	int _hx[20], _hy[20];
	const PalImage *_mask[20];

	bool loadFaces();
	int faceAt(const Common::Point &p) const;
	void stamp(int n);
	void setSpot(int k, int y, int x, const PalImage &m) { _hy[k] = y; _hx[k] = x; _mask[k] = &m; }
	int hitTest(const Common::Point &p) const;
	bool lidView();
	void report(bool holding, int part);
};

void CratePuzzle::report(bool holding, int part) {
	// for the control file's state report: each live spot and a screen point
	// where hitTest() picks it, plus the parts' state
	if (_vm->_ctlPath.empty())
		return;	// a full hit-test scan: only with a control file
	_vm->_ctlPuzzleInfo.clear();
	Common::String st = Common::String::format("crate holding %d part %d state", holding ? 1 : 0, part);
	for (int k = 0; k < 20; k++)
		st += Common::String::format(" %d", _s[k]);
	_vm->_ctlPuzzleInfo.push_back(st);
	for (int k = 0; k < 20; k++) {
		if (!_en[k] || !_mask[k])
			continue;
		const PalImage &m = *_mask[k];
		long sx = 0, sy = 0, n = 0;
		for (int y = 0; y < m.surf.h; y++)
			for (int x = 0; x < m.surf.w; x++)
				if (hitTest(Common::Point(_hx[k] + x, _hy[k] + y)) == k)
					sx += x, sy += y, n++;
		if (!n)
			continue;
		sx /= n;
		sy /= n;
		int bx = -1, by = -1;
		long bd = 1L << 30;
		for (int y = 0; y < m.surf.h; y++)
			for (int x = 0; x < m.surf.w; x++)
				if ((x - sx) * (x - sx) + (y - sy) * (y - sy) < bd && hitTest(Common::Point(_hx[k] + x, _hy[k] + y)) == k)
					bd = (x - sx) * (x - sx) + (y - sy) * (y - sy), bx = x, by = y;
		_vm->_ctlPuzzleInfo.push_back(Common::String::format("crate spot %d at %d,%d n %ld", k, _hx[k] + bx, _hy[k] + by, n));
	}
}

bool CratePuzzle::loadFaces() {
	int w = 0, h = 0;
	if (!decodeMcg(_vm->openFile("p59_tem2.mcg"), w, h, _faces))
		return false;
	return w == kScreenWidth && h == kScreenHeight;
}

int CratePuzzle::faceAt(const Common::Point &p) const {
	if (p.x < 0 || p.y < 0 || p.x >= kScreenWidth || p.y >= kScreenHeight || _faces.empty())
		return 0;
	return MIN<int>(_faces[p.y * kScreenWidth + p.x], 2);
}

void CratePuzzle::stamp(int n) {
	static const int16 kImgPos[66][2] = {	// (y, x), table at 0x499408
		{ 106, 455 }, { 54, 452 }, { 54, 452 }, { 88, 536 }, { 53, 407 }, { 54, 440 },
		{ 310, 474 }, { 106, 479 }, { 202, 440 }, { 209, 487 }, { 86, 532 }, { 90, 535 },
		{ 239, 469 }, { 256, 474 }, { 194, 443 }, { 211, 466 }, { 216, 486 }, { 109, 470 },
		{ 216, 550 }, { 218, 552 }, { 294, 472 }, { 209, 513 }, { 196, 60 }, { 191, 58 },
		{ 161, 15 }, { 163, 18 }, { 193, 440 }, { 106, 455 }, { 52, 451 }, { 44, 447 },
		{ 89, 536 }, { 56, 440 }, { 54, 405 }, { 310, 474 }, { 297, 474 }, { 297, 473 },
		{ 107, 492 }, { 50, 450 }, { 215, 551 }, { 241, 470 }, { 259, 473 }, { 196, 444 },
		{ 204, 443 }, { 204, 441 }, { 225, 466 }, { 222, 556 }, { 219, 552 }, { 326, 498 },
		{ 200, 488 }, { 196, 60 }, { 244, 470 }, { 167, 18 }, { 189, 21 }, { 104, 491 },
		{ 17, 352 }, { 16, 348 }, { 107, 490 }, { 16, 352 }, { 112, 479 }, { 241, 83 },
		{ 241, 83 }, { 211, 466 }, { 216, 551 }, { 218, 552 }, { 196, 65 }, { 203, 443 }
	};
	if (n < 0 || n >= 66)
		return;
	_vm->blitPal(_canvas, _img[n], kImgPos[n][1] + kOx, kImgPos[n][0] + kOy);
}

int CratePuzzle::hitTest(const Common::Point &p) const {
	// rectangles 20..24 (ids 0x3fc..0x400): (y, x, h, w) from the view origin
	static const int16 kRects[5][4] = {
		{ 0, 0, 75, 270 }, { 400, 0, 80, 600 }, { 0, 0, 450, 100 }, { 0, 100, 450, 400 }, { 0, 500, 450, 100 }
	};
	// the original checks the most recently registered hotspot first
	for (int k = 24; k >= 0; k--) {
		if (!_en[k])
			continue;
		if (k >= 20) {
			const int16 *r = kRects[k - 20];
			if (Common::Rect(kOx + r[1], kOy + r[0], kOx + r[1] + r[3], kOy + r[0] + r[2]).contains(p))
				return k;
		} else if (_mask[k] && opaqueAt(*_mask[k], Common::Point(_hx[k], _hy[k]), p)) {
			return k;
		}
	}
	return -1;
}

bool CratePuzzle::lidView() {
	// hotspot 19: look inside (p59_bot); the middle toggles to p59_box,
	// either side goes back to the crate
	PalImage box, bot;
	if (!load("p59_box.pcx", box) || !load("p59_bot.pcx", bot))
		return true;
	bool inside = true;
	PuzzleInput in;
	for (;;) {
		clearView();
		drawScreen(inside ? bot : box, kOx, kOy);
		show();
		int k = -1;
		do {
			if (!input(in))
				return false;
			const Common::Point m = in.mouse;
			k = m.y >= kOy && m.y < kOy + 450 ? (m.x >= kOx && m.x < kOx + 100 ? 22 :
				m.x >= kOx + 100 && m.x < kOx + 500 ? 23 : m.x >= kOx + 500 && m.x < kOx + 600 ? 24 : -1) : -1;
			_vm->setCursor(k == 23 ? 9 : k >= 0 ? 11 : 0);
		} while (!in.down || k < 0);
		if (k != 23)
			return true;
		inside = !inside;
	}
}

void CratePuzzle::run(int flagNum) {
	static const int16 kPartPos[7][2] = {	// (y, x), 0x4990e0
		{ 55, 444 }, { 334, 496 }, { 193, 26 }, { 172, 56 }, { 313, 476 }, { 53, 407 }, { 112, 474 }
	};
	static const int16 kSpotPos[13][2] = {	// spots 7..19, 0x4993a0
		{ 102, 450 }, { 77, 538 }, { 56, 440 }, { 298, 477 }, { 240, 467 }, { 212, 552 }, { 321, 495 },
		{ 211, 509 }, { 188, 56 }, { 236, 81 }, { 172, 56 }, { 195, 443 }, { 84, 147 }
	};
	static const int kStart[20] = { 9, 10, 15, 17, 1, 0, 1, -1, -1, 0, 1, -1, -1, -1, -1, 2, 2, 3, -1, -1 };
	static const int kEnable[20] = { 1, 1 };
	static const int kSpots[7][5] = {	// spots each part may go to, 0x4991c0
		{ 7, 9, 11, 13, 15 }, { 8, 10, 12, 14, 16 }, { 7, 11, 15, 99, 99 }, { 17, 18, 99, 99, 99 },
		{ 1, 99, 99, 99, 99 }, { 0, 99, 99, 99, 99 }, { 1, 99, 99, 99, 99 }
	};
	static const int16 kPutPos[4][5][2] = {	// where the part's hotspot goes, 0x49924c
		{ { 102, 450 }, { 52, 437 }, { 240, 467 }, { 322, 495 }, { 193, 56 } },
		{ { 81, 537 }, { 334, 496 }, { 215, 551 }, { 210, 511 }, { 235, 86 } },
		{ { 51, 456 }, { 237, 496 }, { 193, 10 }, { 0, 0 }, { 0, 0 } },
		{ { 168, 41 }, { 209, 446 }, { 0, 0 }, { 0, 0 }, { 0, 0 } }
	};
	static const int kDragOff[4][3][2] = {	// (y, x) pointer offset per face, 0x499618
		{ { 1, 34 }, { 36, 4 }, { 2, 2 } }, { { 6, 50 }, { 47, 6 }, { 4, 4 } },
		{ { 2, 62 }, { 88, 6 }, { 32, 4 } }, { { 52, 22 }, { 19, 82 }, { 40, 80 } }
	};
	static const int kDragClip[4][4] = {	// pointer limits (x0, y0, y1, x1), 0x499678
		{ 34, 40, 429, 572 }, { 47, 57, 421, 568 }, { 87, 80, 411, 478 }, { 35, 40, 420, 530 }
	};
	static const char *const kPartNames[4] = { "sn", "ln", "ha", "p" };

	if (!_ok)
		return;
	PalImage bg;
	if (!load("p59_bg.pcx", bg))
		return;
	for (int i = 0; i < 66; i++)
		if (!load(Common::String::format("p59_i%d.bbm", i), _img[i]))
			return;
	for (int i = 0; i < 21; i++)
		if (!load(Common::String::format("p59_hs%d.bbm", i < 20 ? i : 64), _hs[i]))
			return;
	for (int i = 0; i < 5; i++)
		if (!load(Common::String::format("p59_ex%d.bbm", i), _ex[i]))
			return;
	for (int p = 0; p < 4; p++)
		for (int v = 0; v < 3; v++)
			if (!load(Common::String::format("p59_%s%d.bbm", kPartNames[p], v), _part[p][v]))
				return;
	if (!loadFaces()) {
		warning("Crate: cannot decode p59_tem2.mcg");
		return;
	}
	_canvas.create(kScreenWidth, kScreenHeight, _vm->_format);
	_canvas.clear(_vm->_format.RGBToColor(0, 0, 0));
	_vm->blitPal(_canvas, bg, kOx, kOy);

	for (int k = 0; k < 20; k++) {
		_s[k] = kStart[k];
		_en[k] = kEnable[k] != 0;
		if (k < 7)
			setSpot(k, kPartPos[k][0] + kOy, kPartPos[k][1] + kOx, _hs[k]);
		else
			setSpot(k, kSpotPos[k - 7][0] + kOy, kSpotPos[k - 7][1] + kOx, _hs[k]);
	}
	setSpot(2, kOy + 0xc1, kOx + 0xe, _ex[4]);
	_en[20] = _en[21] = true;
	_en[22] = _en[23] = _en[24] = false;

	_vm->_flags[flagNum] = 0;
	int *const s = _s;
	bool idle = true;		// iStack_e8: nothing in hand
	bool holding = false;	// iStack_b8
	int part = 0;			// uStack_c0
	int face = 0;			// iStack_ac / iStack_a8
	int ebp = 0;			// image to stamp (unaff_EBP keeps its last value)
	bool won = false;
	Common::String typed;
	PuzzleInput in;
	auto partImage = [&]() -> const PalImage & { return _part[part][face]; };
	auto render = [&]() {
		_vm->_screen.blitFrom(_canvas);
		if (holding) {
			const Common::Point m = _vm->_mouse;
			drawScreen(partImage(), m.x - kDragOff[part][face][1], m.y - kDragOff[part][face][0]);
		}
		show();
	};
	auto enableAfter = [&]() {	// LAB_0042f635 and the end of every pass
		if ((s[5] == 1 || s[6] == 1) && s[3] == 0x12)
			_en[3] = false;
		else if (s[3] == 0x12 && s[11] == -1 && s[12] == -1)
			_en[3] = true;
	};

	render();
	report(holding, part);
	while (input(in)) {
		if (in.key == 27 || in.rdown)
			break;
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 6)
				typed.deleteChar(0);
			if (typed.hasSuffix("boxtop")) {
				won = true;
				break;
			}
		}
		const int over = hitTest(in.mouse);
		if (holding) {
			CursorMan.showMouse(false);
			const int *c = kDragClip[part];
			const Common::Point m = in.mouse;
			const Common::Point cl(CLIP<int>(m.x, c[0], c[3] + kOx), CLIP<int>(m.y, c[1], c[2] + kOy));
			if (cl != m) {
				g_system->warpMouse(cl.x, cl.y);
				_vm->_mouse = cl;
			}
			face = faceAt(_vm->_mouse);
		} else {
			CursorMan.showMouse(true);
			_vm->setCursor(over < 0 ? 0 : (over >= 20 && over != 23) ? 11 : 9);
		}
		bool picked = false, placing = false;
		int spot = 0;
		if (in.down)
			debugC(1, kDebugScript, "Crate: click (%d, %d) on %d", in.mouse.x, in.mouse.y, over);
		if (in.down && over >= 0) {
			if (over == 20 || over == 21)
				break;
			const int n = over;
			if ((!idle || n > 6) && n != 0x13) {
				if (holding && n > 6) {
					holding = false;
					spot = n;
					sound("p59pin.wav");
					placing = true;
				}
			} else {
				idle = false;
				picked = true;
				part = n;
				if (n == 4)
					sound("p59slide.wav");
				else if (n == 5 || n == 6)
					sound("p59metal.wav");
			}
		}

		if (placing) {
			// bd_win 0x42ffd0: put the part down
			switch (spot) {
			case 7:
				if (part == 0) {
					ebp = 0x1b;
					s[0] = 7;
					s[7] = 0;
				} else if (part == 2) {
					if (s[5] == 0)
						ebp = 0x1c;
					else if (s[5] == 1)
						ebp = 0x1d;
					s[7] = 2;
					s[2] = 7;
				}
				break;
			case 8:
				ebp = s[5] == 1 ? 0x1e : 10;
				s[8] = 1;
				s[1] = 8;
				break;
			case 9:
				if (part == 0) {
					if (s[5] == 0)
						ebp = 0x1f;
					else if (s[5] == 1)
						ebp = 0x20;
					s[9] = 0;
					_en[5] = false;
					_en[6] = false;
					s[0] = 9;
				}
				break;
			case 10:
				if (part == 1) {
					if (s[4] == 1 && s[6] == 1)
						ebp = 0x21;
					else if (s[4] == 1 && s[6] == 0)
						ebp = 0x22;
					s[10] = 1;
					s[1] = 10;
					if (s[6] == 0)
						_en[5] = false;
					_en[6] = false;
				}
				break;
			case 11:
				if (part == 0) {
					if (s[3] == 0x11) {
						s[11] = part;
						ebp = 0x32;
						s[0] = 11;
					} else if (s[3] == 0x12) {
						ebp = 0x28;
						s[11] = part;
						s[0] = 11;
					}
					if (s[3] == 0x12)
						_en[3] = false;
					if (s[9] == -1 && s[7] != 2)
						_en[5] = true;
				} else if (part == 2) {
					if (s[4] == 1 && s[3] == 0x11 && s[6] == 0)
						ebp = 0x3d;
					else if ((s[3] == 0x12 && s[6] == 0 && s[4] == 1) || (s[18] == 3 && s[6] == 1 && s[4] == 0))
						ebp = 0x2c;
					else if ((s[1] == 0xe && s[6] == 0 && s[3] == 0x11 && s[4] == 1) || (s[4] == 0 && s[3] == 0x11 && s[6] == 0))
						ebp = 0x3d;
					else if (s[4] == 0 && s[3] == 0x12 && s[6] == 0)
						ebp = 0x2c;
					else if (s[5] == 1 && s[6] == 1)
						ebp = 0x3d;
					if (s[6] == 1)
						_en[6] = false;
					if (s[3] == 0x12)
						_en[3] = false;
					if (s[4] == 0)
						_en[4] = false;
					if (s[5] == 1)
						_en[5] = false;
					_en[12] = false;
					s[11] = 2;
					s[12] = 2;
					s[2] = 11;
				}
				break;
			case 12:
				if (part == 1) {
					if (s[5] == 1 && s[6] == 1)
						ebp = 0x26;
					else if (s[18] == -1)
						ebp = 0x2e;
					else if (s[3] == 0x12)
						ebp = 0x2d;
					s[12] = 1;
					s[1] = 12;
					if (s[3] == 0x12)
						_en[3] = false;
				}
				break;
			case 13:
				ebp = 0x2f;
				s[0] = 13;
				s[13] = 0;
				_en[4] = false;
				break;
			case 14:
				_en[4] = true;
				ebp = 0x30;
				s[14] = 1;
				s[1] = 14;
				break;
			case 15:
				if (part == 0) {
					if (s[3] == 0x11) {
						s[15] = part;
						ebp = 0x31;
						s[0] = 15;
					} else if (s[3] == 0x12) {
						ebp = 0x40;
						s[15] = part;
						s[0] = 15;
					}
					if (s[3] == 0x11)
						_en[3] = false;
				} else if (part == 2) {
					if (s[3] == 0x11)
						ebp = 0x33;
					else if (s[3] == 0x12)
						ebp = 0x34;
					s[15] = 2;
					_en[16] = false;
					s[2] = 15;
					if (s[3] == 0x11)
						_en[3] = false;
				}
				break;
			case 16:
				if (part == 1) {
					if (s[3] == 0x11)
						ebp = 0x3b;
					else if (s[3] == 0x12)
						ebp = 0x36;
					s[16] = 1;
					s[1] = 16;
					if (s[3] == 0x11)
						_en[3] = false;
				}
				break;
			case 17:
				if (part == 3) {
					ebp = 0x18;
					s[3] = 0x11;
					s[17] = part;
				}
				break;
			case 18:
				if (part == 3 && s[4] == 0) {
					s[3] = 0x12;
					ebp = 0x2a;
					_en[3] = true;
					s[18] = part;
				}
				break;
			default:
				break;
			}
			stamp(ebp);
			CursorMan.showMouse(true);
			int j = 0;
			while (j < 4 && kSpots[part][j] != spot)
				j++;
			if (part < 4)
				setSpot(part, kPutPos[part][j][0] + kOy, kPutPos[part][j][1] + kOx, _hs[part]);
			if (part == 2) {
				if (spot == 7)
					setSpot(2, kOy + 0x36, kOx + 0x1c7, _ex[3]);
				else if (spot == 11)
					setSpot(2, kOy + 0xeb, kOx + 0x1df, _hs[2]);
				else if (spot == 15)
					setSpot(2, kOy + 0xc1, kOx + 0xe, _ex[4]);
			}
			if (part == 3) {
				if (s[3] == 0x11)
					setSpot(3, kOy + 0xa8, kOx + 0x29, _hs[3]);
				else if (s[3] == 0x12)
					setSpot(3, kOy + 0xd1, kOx + 0x1be, _hs[17]);
			}
			holding = false;
			idle = true;
			for (int k = 7; k < 19; k++)
				_en[k] = false;
			_en[19] = s[5] == 1;
		} else if (picked && part != 4 && part != 5 && part != 6 && part != 0x13) {
			// bd_win 0x42ec5d: lift a part off its spot
			int carry = -2;	// value used by the shared tails below
			switch (s[part]) {
			case 7:
				if (part == 0) {
					ebp = 0;
					s[7] = -1;
				} else if (part == 2) {
					if (s[5] == 0 && s[6] == 1) {
						s[7] = s[8] = -1;
						ebp = 1;
					} else if (s[5] == 1) {
						ebp = 2;
						s[7] = s[8] = -1;
					} else if (s[5] == 0 && s[6] == 0) {
						ebp = 0x25;
						s[7] = s[8] = -1;
					}
					if (s[5] == 0 && s[9] == -1)
						_en[5] = true;
				}
				break;
			case 8:
				ebp = s[5] == 1 ? 3 : 0xb;
				s[8] = -1;
				break;
			case 9:
				if (part == 0) {
					if (s[5] == 0)
						ebp = 4;
					else if (s[5] == 1)
						ebp = 5;
					s[9] = -1;
					if (s[2] == 0xf) {
						_en[5] = true;
						if (s[1] != 10)
							_en[6] = true;
					}
				}
				break;
			case 10:
				if (part == 1) {
					if (s[4] == 1 && s[6] != 1) {
						ebp = 0x23;
						s[10] = -1;
					} else if (s[4] == 1 && s[6] == 1) {
						ebp = 6;
						s[10] = -1;
					}
					if (s[2] == 0xf && s[0] != 9)
						_en[6] = true;
				}
				break;
			case 11:
				if (part == 0) {
					if (s[18] != -1) {
						ebp = 0xd;
						s[11] = -1;
					} else {
						ebp = 0xc;
						s[11] = s[18];
					}
					if (s[12] == -1 && s[11] == -1 && s[5] == 0 && s[6] == 0 && s[3] == 0x12)
						_en[3] = true;
				} else if (part == 2) {
					if (s[17] == 3 && s[6] == 0 && s[4] == 1) {
						ebp = 0xf;
					} else if (s[18] == 3 && s[6] == 0) {
						ebp = 0x2a;
					} else if (s[18] == 3 && s[6] == 1 && s[5] == 0) {
						ebp = 8;
					} else if (s[4] == 0 && s[17] == 3 && s[6] == 0) {
						ebp = 9;
						stamp(15);
					} else if (s[5] == 1 && s[6] == 1 && s[3] == 0x12) {
						ebp = 0x41;
					}
					if (s[6] == 1)
						_en[6] = true;
					else if (s[6] == 0 && s[3] == 0x12 && s[2] != 0xb)
						_en[3] = true;
					else if (s[3] == 0x11 && s[4] == 0 && s[6] == 0)
						_en[4] = true;
					s[11] = s[12] = -1;
				}
				break;
			case 12:
				if (part == 1) {
					if (s[3] == 0x11 && s[6] == 0) {
						ebp = 0x12;
						s[12] = -1;
					} else if (s[3] == 0x12 && s[6] == 0) {
						ebp = 0x13;
						s[12] = -1;
					} else if (s[3] == 0x11 && s[6] == 1 && s[5] == 0) {
						ebp = 0x3f;
						s[12] = -1;
					} else if (s[3] == 0x11 && s[6] == 1 && s[5] == 1) {
						ebp = 0x3e;
						s[12] = -1;
					} else if (s[3] == 0x12 && s[6] == 1) {
						ebp = 0x13;
						s[12] = -1;
					}
					if (s[11] == -1 && s[6] == 0 && s[3] == 0x12)
						_en[3] = true;
				}
				break;
			case 13:
				ebp = 0x14;
				s[13] = -1;
				_en[4] = true;
				break;
			case 14:
				s[14] = -1;
				ebp = 0x15;
				_en[4] = false;
				break;
			case 15:
				if (part == 0) {
					carry = s[16];
					if (s[17] == -1) {
						ebp = 0x17;
						s[15] = s[17];
					} else {
						ebp = 0x16;
						s[15] = -1;
					}
					if (carry == -1 && s[3] == 0x11)
						_en[3] = true;
				} else if (part == 2) {
					if (s[17] == 3) {
						ebp = 0x18;
						s[15] = s[16] = -1;
					} else if (s[17] == -1) {
						ebp = 0x19;
						s[15] = s[16] = -1;
					}
					if (s[3] == 0x11)
						_en[3] = true;
				}
				break;
			case 16:
				ebp = s[17] == -1 ? 0x19 : 0x3c;
				s[16] = -1;
				if (s[15] == -1 && s[3] == 0x11)
					_en[3] = true;
				break;
			case 17:
				if (part == 3) {
					ebp = 0x19;
					s[17] = -1;
				}
				break;
			case 18:
				if (part == 3) {
					ebp = 0x2b;
					s[18] = -1;
				}
				break;
			default:
				break;
			}
			(void)carry;
			stamp(ebp);
			debugC(1, kDebugScript, "Crate: lift part %d", part);
			for (int j = 0; j < 5; j++) {
				const int sp = kSpots[part][j];
				if (sp < 20 && s[sp] == -1)
					_en[sp] = true;
			}
			_en[13] = part == 0 && s[4] == 0 && s[6] == 0;
			_en[14] = part == 1 && s[4] == 1 && s[6] == 0 && s[2] != 0xb && s[3] == 0x11;
			if (part == 2) {
				_en[11] = s[11] == -1 && s[12] == -1 && s[3] == 0x12;
				_en[7] = s[7] == -1 && s[8] == -1;
				_en[15] = s[15] == -1 && s[16] == -1;
			}
			if (s[5] == 0 && s[6] == 0 && part == 0)
				_en[9] = false;
			_en[18] = part == 3 && s[11] == -1 && s[12] == -1 && s[6] == 0;
			_en[17] = part == 3 && s[15] == -1 && s[16] == -1;
			face = faceAt(_vm->_mouse);
			idle = false;
			holding = true;
			CursorMan.showMouse(false);
		} else if (picked) {
			if (part == 4) {
				// the buckle
				if (s[4] == 1) {
					s[4] = 0;
					setSpot(4, kOy + 0xd1, kOx + 0x1eb, _hs[4]);
					stamp(20);
					stamp(9);
					_en[13] = true;
					_en[1] = false;
				} else {
					s[4] = 1;
					setSpot(4, kOy + 0x12a, kOx + 0x1dd, _hs[4]);
					stamp(48);
					stamp(35);
					_en[13] = false;
					_en[1] = true;
				}
			} else if (part == 5) {
				// the hasp
				if (s[5] != 0) {
					s[5] = 0;
					setSpot(5, kOy + 0x31, kOx + 0x193, _hs[5]);
					stamp(58);
					if (s[4] == 1)
						stamp(6);
					if (s[4] == 0 && s[3] == 0x11)
						stamp(16);
					if (s[4] == 1 && s[1] == 10)
						stamp(33);
					if (s[3] == 0x12)
						stamp(8);
					if (s[3] == 0x11 && s[1] == 0xc) {
						ebp = 0x2e;
						stamp(46);
					}
					if (s[3] == 0x12 && s[0] == 0xb) {
						ebp = 0x28;
						stamp(40);
					}
					stamp(55);
					if (s[10] == -1)
						_en[6] = true;
				} else {
					s[5] = 1;
					setSpot(5, kOy + 0x6a, kOx + 0x1ec, _ex[0]);
					stamp(54);
					stamp(s[7] == 0 ? 0x1b : 0);
					ebp = s[8] == 1 ? 0x1e : 3;
					stamp(ebp);
					if (s[4] == 0 && s[3] == 0x12) {
						stamp(42);
						if (s[11] == 0)
							stamp(40);
					}
					if (s[4] == 1)
						stamp(53);
					else if (s[4] == 0)
						stamp(36);
					if (s[3] == 0x12 && s[1] == 0xc) {
						ebp = 0x2e;
						stamp(46);
					}
					if (s[3] == 0x12 && s[0] == 0xb) {
						ebp = 0x28;
						stamp(40);
					}
					_en[6] = false;
				}
			} else if (part == 6) {
				// the strap
				if (s[6] != 1) {
					s[6] = 1;
					setSpot(6, kOy + 0x6b, kOx + 0x1dc, _hs[6]);
					stamp(55);
					stamp(58);
					if (s[4] == 1)
						stamp(6);
					else if (s[4] == 0 && s[3] == 0x11)
						stamp(16);
					if (s[4] == 0 && s[3] == 0x12) {
						stamp(8);
						if (s[11] == 0)
							stamp(40);
					}
					if (s[18] == -1 && s[1] == 0xc) {
						ebp = 0x2e;
						stamp(46);
					}
					if (s[0] == 0xd)
						_en[0] = false;
				} else {
					s[6] = 0;
					setSpot(6, kOy + 0xd, kOx + 0x15e, _ex[1]);
					if (s[4] == 1)
						stamp(7);
					else if (s[4] == 0)
						stamp(17);
					if (s[4] == 0 && s[3] == 0x12) {
						stamp(42);
						if (s[11] == 0)
							stamp(40);
					}
					if (s[4] == 1 && s[1] == 0xe)
						stamp(48);
					if (s[18] == -1 && s[1] == 0xc) {
						ebp = 0x2e;
						stamp(46);
					}
					if (s[13] == 0)
						stamp(47);
					stamp(57);
					if (s[0] == 0xd)
						_en[0] = true;
				}
			} else if (part == 0x13) {
				// look inside; hotspot 2 comes back enabled, as in the original
				_en[2] = true;
				bool saved[25];
				for (int k = 0; k < 25; k++)
					saved[k] = _en[k];
				render();
				if (!lidView())
					break;
				for (int k = 0; k < 25; k++)
					_en[k] = saved[k];
			}
			enableAfter();
			idle = true;
			holding = false;
		}

		// end of every pass
		if (holding && s[5] == 1)
			_en[19] = false;
		else if (!holding && s[5] == 1)
			_en[19] = true;
		_en[6] = s[5] == 0 && s[10] == -1 && s[9] == -1 && s[15] == 2;
		_en[5] = s[9] == -1 && s[15] == 2 && s[6] == 1;
		_en[4] = s[1] == 0xe && s[2] != 0xb && s[3] == 0x11 && s[6] == 0 && s[13] == -1;
		render();
		report(holding, part);
		if (s[5] == 0 && s[6] == 0 && s[3] == 0x12 && s[11] == 2) {
			won = true;
			break;
		}
	}
	CursorMan.showMouse(true);
	debugC(1, kDebugScript, "Crate: %s, state %d %d %d %d %d %d %d", won ? "opened" : "left",
		s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
	if (won)
		_vm->_flags[flagNum] = 1;
}

bool BlackDahliaEngine::runPuzzle(int num, int arg1, int arg2) {
	switch (num) {
	case 73: {
		if (arg1 == 1) {
			TelescopeMountPuzzle p(this);
			p.run();
		} else {
			TelescopeViewPuzzle p(this);
			p.run(arg2);
		}
		return true;
	}
	case 76: {
		CuckooClockPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 78: {
		TeeBoardPuzzle p(this);
		p.run();
		return true;
	}
	case 70: {
		TracingPuzzle p(this);
		p.run();
		return true;
	}
	case 47: {
		RockTabletPuzzle p(this, arg1);
		p.run(arg2);
		return true;
	}
	case 46: {
		SliderLockPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 59: {
		CratePuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 44: {
		TempleDialsPuzzle p(this);
		p.run(arg1, arg2);
		return true;
	}
	case 0: {
		DrawerPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 7: {
		SatchelPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 8: {
		GlassPuzzle p(this);
		p.run(arg1 != 0);
		return true;
	}
	case 21: {
		RoundTablePuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 42: {
		WinchPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 41: {
		HalfGearPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 40: {
		KeyholesPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 39: {
		KnobMazePuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 38: {
		OrreryPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 36: {
		CandlestickPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 35: {
		RavenDoorPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 34: {
		LeverBarsPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 32: {
		PipesPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 29: {
		ShadePuzzle p(this);
		p.run(arg1, arg2);
		return true;
	}
	case 27: {
		DoorDiscPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 22: {
		SealPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 15: {
		DresserPuzzle p(this);
		p.run(arg1);
		return true;
	}
	case 11: {
		SafePuzzle p(this);
		p.run(arg1);
		return true;
	}
	default:
		return false;
	}
}

// ---------------------------------------------------------------------------
// Inventory: the folding Invitation (item 27, bd_win 0x43dd29 / 0x43d779).
// The sheet is a 3D model (puzzle\p26\folding.gs: 32 right-triangle panels
// on a 4x4 grid, one side printed with org_puz1, the other with org_puz2)
// that can be turned with the mouse or arrow keys and folded along any panel
// edge. A click near an edge folds the smaller part of the sheet over that
// line toward the viewer (0x43c56f, animated in 10 degree steps); clicking a
// crease that is already folded opens it again if nothing folded later lies
// on it (0x43d335). U undoes the last fold (0x43d1a5), Home restores the flat
// sheet (0x43d619). The original sets no flags; the folded state is kept
// until the game ends, as the original keeps it in globals.

class OrigamiViewer : public Puzzle {
public:
	OrigamiViewer(BlackDahliaEngine *vm) : Puzzle(vm, "puzzle\\p26\\folding.pl"), _st(vm->_origami), _black(0) {}
	void run();

private:
	enum { kPanels = 32, kViewW = 500, kViewH = 450 };
	struct Panel {
		double rest[3];
		double v[3][3];
		double uv[2][3][2];   // [side][vertex] texture coords, side 0 = +Y
	};
	OrigamiState &_st;
	Panel _p[kPanels];
	Graphics::Surface _tex[2];
	PalImage _view;
	byte _black;
	double _cam[9];
	double _dist;

	bool loadModel();
	void restPose();
	void buildCamera();
	void world(int i, int k, double out[3]) const;
	void project(const double w[3], double &sx, double &sy, double &z) const;
	int viewSide() const;
	void drawPanel(int i);
	void render(uint32 moving = 0, int liftSide = 0, bool flipped = false);
	int panelAt(int x, int y);
	bool edgeAt(const Common::Point &m, double axis[3], double point[3]);
	uint32 classify(const double axis[3], const double point[3], int &count);
	int tryFold(const double axis[3], const double point[3], bool doIt);
	bool tryUnfold(const double axis[3], const double point[3], bool doIt);
	void turnOver(uint32 mask, const double axis[3], const double point[3], int liftSide);
	void undoLast();
	uint32 touching(uint32 mask);
};

static void rot3Mul(const double a[9], const double b[9], double out[9]) {
	// column-major 3x3, as the original's matrices (column k = image of axis k)
	double r[9];
	for (int c = 0; c < 3; c++)
		for (int row = 0; row < 3; row++)
			r[c * 3 + row] = a[row] * b[c * 3] + a[3 + row] * b[c * 3 + 1] + a[6 + row] * b[c * 3 + 2];
	memcpy(out, r, sizeof(r));
}

static void rot3Apply(const double m[9], const double v[3], double out[3]) {
	double r[3];
	for (int row = 0; row < 3; row++)
		r[row] = m[row] * v[0] + m[3 + row] * v[1] + m[6 + row] * v[2];
	memcpy(out, r, sizeof(r));
}

static void axisAngle(const double a[3], double ang, double m[9]) {
	const double c = cos(ang), s = sin(ang), t = 1 - c;
	const double x = a[0], y = a[1], z = a[2];
	// column-major Rodrigues rotation
	m[0] = t * x * x + c;     m[3] = t * x * y - s * z; m[6] = t * x * z + s * y;
	m[1] = t * x * y + s * z; m[4] = t * y * y + c;     m[7] = t * y * z - s * x;
	m[2] = t * x * z - s * y; m[5] = t * y * z + s * x; m[8] = t * z * z + c;
}

bool OrigamiViewer::loadModel() {
	Common::SeekableReadStream *s = _vm->openFile("folding.gs");
	if (!s)
		return false;
	Common::Array<byte> d(s->size());
	s->read(d.data(), d.size());
	delete s;
	// "PHSG" panel count, then fixed 0x180-byte "TRAP" panels: id, position,
	// bounds, vertex count (6: the triangle at y = 0 and y = 1), vertices...
	if (d.size() < 0x10 + kPanels * 0x180 || READ_BE_UINT32(&d[0]) != MKTAG('P', 'H', 'S', 'G') || READ_LE_UINT32(&d[4]) != kPanels)
		return false;
	double raw[kPanels][3][2];
	double minX = 1e9, maxX = -1e9, minZ = 1e9, maxZ = -1e9, cx = 0, cz = 0;
	for (int i = 0; i < kPanels; i++) {
		const byte *t = &d[0x10 + i * 0x180];
		if (READ_BE_UINT32(t) != MKTAG('T', 'R', 'A', 'P') || (int32)READ_LE_UINT32(t + 4 + 10 * 4) != 6)
			return false;
		const int px = (int32)READ_LE_UINT32(t + 8), pz = (int32)READ_LE_UINT32(t + 16);
		cx += px;
		cz += pz;
		for (int k = 0; k < 3; k++) {
			const int x = (int32)READ_LE_UINT32(t + 4 + (12 + k * 3) * 4);
			const int z = (int32)READ_LE_UINT32(t + 4 + (14 + k * 3) * 4);
			_p[i].v[k][0] = x;
			_p[i].v[k][1] = 0;
			_p[i].v[k][2] = z;
			raw[i][k][0] = px + x;
			raw[i][k][1] = pz + z;
			minX = MIN(minX, raw[i][k][0]);
			maxX = MAX(maxX, raw[i][k][0]);
			minZ = MIN(minZ, raw[i][k][1]);
			maxZ = MAX(maxZ, raw[i][k][1]);
		}
		_p[i].rest[0] = px;
		_p[i].rest[1] = 0;
		_p[i].rest[2] = pz;
	}
	cx /= kPanels;
	cz /= kPanels;
	// The planar texture mappings of the model: one side shows org_puz1
	// across the whole sheet, the other org_puz2 mirrored (seen from behind).
	const double w = maxX - minX, h = maxZ - minZ;
	double radius = 0;
	for (int i = 0; i < kPanels; i++) {
		for (int k = 0; k < 3; k++) {
			const double v = (maxZ - raw[i][k][1]) * 511.8 / h;
			_p[i].uv[0][k][0] = (raw[i][k][0] - minX) * 511.8 / w;
			_p[i].uv[1][k][0] = (maxX - raw[i][k][0]) * 511.8 / w;
			_p[i].uv[0][k][1] = _p[i].uv[1][k][1] = v;
			radius = MAX(radius, sqrt(raw[i][k][0] * raw[i][k][0] + raw[i][k][1] * raw[i][k][1] + 1700.0 * 1700.0));
		}
		_p[i].rest[0] -= cx;
		_p[i].rest[2] -= cz;
	}
	_dist = radius * 11 / 10;   // camera at 1.1 x the model radius (0x438e36)
	return true;
}

void OrigamiViewer::restPose() {
	for (int i = 0; i < kPanels; i++) {
		memcpy(_st.pos[i], _p[i].rest, sizeof(_p[i].rest));
		static const double ident[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
		memcpy(_st.rot[i], ident, sizeof(ident));
		_st.layer[i] = 0;
	}
	_st.folds = 0;
}

void OrigamiViewer::buildCamera() {
	// identity, then the tilt about the sheet's X axis and the turn about its
	// Z axis, applied to the columns as 0x46d0c4 / 0x46d058 do
	static const double ident[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	memcpy(_cam, ident, sizeof(ident));
	const double k = M_PI * 2 / 1440;
	if (_st.tilt) {
		const double c = cos(_st.tilt * k), s = sin(_st.tilt * k);
		for (int r = 0; r < 3; r++) {
			const double c1 = _cam[3 + r], c2 = _cam[6 + r];
			_cam[3 + r] = c * c1 - s * c2;
			_cam[6 + r] = c * c2 + s * c1;
		}
	}
	if (_st.turn) {
		const double c = cos(_st.turn * k), s = sin(_st.turn * k);
		for (int r = 0; r < 3; r++) {
			const double c0 = _cam[r], c1 = _cam[3 + r];
			_cam[r] = c * c0 - s * c1;
			_cam[3 + r] = c * c1 + s * c0;
		}
	}
}

void OrigamiViewer::world(int i, int k, double out[3]) const {
	rot3Apply(_st.rot[i], _p[i].v[k], out);
	for (int a = 0; a < 3; a++)
		out[a] += _st.pos[i][a];
}

void OrigamiViewer::project(const double w[3], double &sx, double &sy, double &z) const {
	double c[3];
	rot3Apply(_cam, w, c);
	z = MAX(c[2] + _dist, 1.0);
	// viewport 500x450 centred on (249, 224), scales 480 / 512 (0x4699f0)
	sx = 249 + 480 * c[0] / z;
	sy = 224 - 512 * c[1] / z;
}

int OrigamiViewer::viewSide() const {
	// +1 when the camera looks at the sheet's +Y (org_puz1) side
	return _cam[3 + 2] < 0 ? 1 : -1;
}

void OrigamiViewer::drawPanel(int i) {
	double sx[3], sy[3], iz[3], n[3];
	for (int k = 0; k < 3; k++) {
		double w[3], z;
		world(i, k, w);
		project(w, sx[k], sy[k], z);
		iz[k] = 1.0 / z;
	}
	static const double up[3] = { 0, 1, 0 };
	rot3Apply(_st.rot[i], up, n);
	double cn[3];
	rot3Apply(_cam, n, cn);
	const int side = cn[2] < 0 ? 0 : 1;
	const Graphics::Surface &tex = _tex[side];
	const double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
	if (fabs(area) < 0.5)
		return;
	const int x0 = MAX(0, (int)floor(MIN(sx[0], MIN(sx[1], sx[2]))));
	const int x1 = MIN(kViewW - 1, (int)ceil(MAX(sx[0], MAX(sx[1], sx[2]))));
	const int y0 = MAX(0, (int)floor(MIN(sy[0], MIN(sy[1], sy[2]))));
	const int y1 = MIN(kViewH - 1, (int)ceil(MAX(sy[0], MAX(sy[1], sy[2]))));
	double uz[3], vz[3];
	for (int k = 0; k < 3; k++) {
		uz[k] = _p[i].uv[side][k][0] * iz[k];
		vz[k] = _p[i].uv[side][k][1] * iz[k];
	}
	for (int y = y0; y <= y1; y++) {
		byte *dst = (byte *)_view.surf.getBasePtr(0, y);
		const double py = y + 0.5;
		for (int x = x0; x <= x1; x++) {
			const double px = x + 0.5;
			const double b0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
			const double b1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
			const double b2 = 1 - b0 - b1;
			if (b0 < -1e-6 || b1 < -1e-6 || b2 < -1e-6)
				continue;
			const double z = b0 * iz[0] + b1 * iz[1] + b2 * iz[2];
			const int u = CLIP((int)((b0 * uz[0] + b1 * uz[1] + b2 * uz[2]) / z), 0, tex.w - 1);
			const int v = CLIP((int)((b0 * vz[0] + b1 * vz[1] + b2 * vz[2]) / z), 0, tex.h - 1);
			dst[x] = *(const byte *)tex.getBasePtr(u, v);
		}
	}
}

void OrigamiViewer::render(uint32 moving, int liftSide, bool flipped) {
	buildCamera();
	_view.surf.fillRect(Common::Rect(kViewW, kViewH), _black);
	const int sv = viewSide();
	// The panels all lie in one plane, so the stacking order of the paper
	// decides what covers what: higher layers are nearer the +Y side.
	Common::Array<int> still, flap;
	for (int i = 0; i < kPanels; i++)
		(moving >> i & 1 ? flap : still).push_back(i);
	auto below = [&](int a, int b) { return _st.layer[a] * sv < _st.layer[b] * sv; };
	Common::sort(still.begin(), still.end(), below);
	Common::sort(flap.begin(), flap.end(), below);
	// a flap being turned stands off the sheet on liftSide; past the upright
	// point its own stack is seen from the other side
	if (flipped)
		for (uint n = 0; n < flap.size() / 2; n++)
			SWAP(flap[n], flap[flap.size() - 1 - n]);
	if (liftSide != sv)
		for (uint n = 0; n < flap.size(); n++)
			drawPanel(flap[n]);
	for (uint n = 0; n < still.size(); n++)
		drawPanel(still[n]);
	if (liftSide == sv)
		for (uint n = 0; n < flap.size(); n++)
			drawPanel(flap[n]);
	_vm->renderFrame();
	drawScreen(_view, 0, 0);
	show();
}

int OrigamiViewer::panelAt(int x, int y) {
	buildCamera();
	const int sv = viewSide();
	int best = -1, bestLayer = 0;
	for (int i = 0; i < kPanels; i++) {
		double sx[3], sy[3];
		for (int k = 0; k < 3; k++) {
			double w[3], z;
			world(i, k, w);
			project(w, sx[k], sy[k], z);
		}
		const double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
		if (fabs(area) < 0.5)
			continue;
		const double b0 = ((sx[1] - x) * (sy[2] - y) - (sx[2] - x) * (sy[1] - y)) / area;
		const double b1 = ((sx[2] - x) * (sy[0] - y) - (sx[0] - x) * (sy[2] - y)) / area;
		if (b0 < 0 || b1 < 0 || b0 + b1 > 1)
			continue;
		if (best < 0 || _st.layer[i] * sv > bestLayer) {
			best = i;
			bestLayer = _st.layer[i] * sv;
		}
	}
	return best;
}

bool OrigamiViewer::edgeAt(const Common::Point &m, double axis[3], double point[3]) {
	// 0x439e69: the edge of the panel under the cursor nearest to it on
	// screen, if closer than 37 pixels
	const int i = panelAt(m.x, m.y);
	if (i < 0)
		return false;
	double best = 37;
	bool found = false;
	for (int k = 0; k < 3; k++) {
		double a[3], b[3], ax, ay, bx, by, z;
		world(i, k, a);
		world(i, (k + 1) % 3, b);
		project(a, ax, ay, z);
		project(b, bx, by, z);
		const double dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
		double t = len2 > 0 ? ((m.x - ax) * dx + (m.y - ay) * dy) / len2 : 0;
		t = CLIP(t, 0.0, 1.0);
		const double ex = ax + t * dx - m.x, ey = ay + t * dy - m.y, d = sqrt(ex * ex + ey * ey);
		if (d < best) {
			best = d;
			found = true;
			double len = 0;
			for (int c = 0; c < 3; c++) {
				axis[c] = b[c] - a[c];
				len += axis[c] * axis[c];
			}
			len = sqrt(len);
			for (int c = 0; c < 3; c++) {
				axis[c] /= len;
				point[c] = a[c];
			}
		}
	}
	return found;
}

uint32 OrigamiViewer::classify(const double axis[3], const double point[3], int &count) {
	// the side of the fold line each panel lies on, by a vote of its vertices
	const double n[3] = { -axis[2], 0, axis[0] };
	uint32 mask = 0;
	count = 0;
	for (int i = 0; i < kPanels; i++) {
		int vote = 0;
		for (int k = 0; k < 3; k++) {
			double w[3];
			world(i, k, w);
			const double d = n[0] * (w[0] - point[0]) + n[2] * (w[2] - point[2]);
			if (d < -100)
				vote++;
			else if (d > 100)
				vote--;
		}
		if (vote > 0) {
			mask |= 1u << i;
			count++;
		}
	}
	return mask;
}

uint32 OrigamiViewer::touching(uint32 mask) {
	// panels left in place that a turned-over panel now lies exactly on
	uint32 touch = 0;
	for (int a = 0; a < kPanels; a++) {
		if (mask >> a & 1)
			continue;
		for (int b = 0; b < kPanels; b++) {
			if (!(mask >> b & 1))
				continue;
			int match = 0;
			for (int k = 0; k < 3; k++) {
				double wb[3];
				world(b, k, wb);
				for (int j = 0; j < 3; j++) {
					double wa[3];
					world(a, j, wa);
					if (fabs(wa[0] - wb[0]) < 10 && fabs(wa[2] - wb[2]) < 10) {
						match++;
						break;
					}
				}
			}
			if (match == 3)
				touch |= 1u << a;
		}
	}
	return touch;
}

void OrigamiViewer::turnOver(uint32 mask, const double axis[3], const double point[3], int liftSide) {
	double pos0[kPanels][3], rot0[kPanels][9];
	memcpy(pos0, _st.pos, sizeof(pos0));
	memcpy(rot0, _st.rot, sizeof(rot0));
	// turn the flap so that half way through it stands on the liftSide
	double c[3] = { 0, 0, 0 };
	int n = 0;
	for (int i = 0; i < kPanels; i++)
		if (mask >> i & 1) {
			for (int a = 0; a < 3; a++)
				c[a] += pos0[i][a];
			n++;
		}
	for (int a = 0; a < 3; a++)
		c[a] = c[a] / n - point[a];
	double r[9], t[3];
	axisAngle(axis, M_PI / 2, r);
	rot3Apply(r, c, t);
	const double dir = (t[1] >= 0) == (liftSide > 0) ? 1 : -1;
	for (int step = 1; step <= 18; step++) {
		axisAngle(axis, dir * step * M_PI / 18, r);
		for (int i = 0; i < kPanels; i++) {
			if (!(mask >> i & 1))
				continue;
			double d[3] = { pos0[i][0] - point[0], pos0[i][1] - point[1], pos0[i][2] - point[2] };
			rot3Apply(r, d, t);
			for (int a = 0; a < 3; a++)
				_st.pos[i][a] = point[a] + t[a];
			rot3Mul(r, rot0[i], _st.rot[i]);
		}
		if (step < 18) {
			render(mask, liftSide, step > 9);
			g_system->delayMillis(25);
		}
	}
	// the sheet is flat again: snap away the rounding (as 0x43c56f does)
	for (int i = 0; i < kPanels; i++) {
		if (!(mask >> i & 1))
			continue;
		for (int a = 0; a < 9; a++)
			_st.rot[i][a] = _st.rot[i][a] < -0.5 ? -1 : _st.rot[i][a] > 0.5 ? 1 : 0;
		_st.pos[i][0] = round(_st.pos[i][0]);
		_st.pos[i][1] = 0;
		_st.pos[i][2] = round(_st.pos[i][2]);
	}
}

int OrigamiViewer::tryFold(const double axis[3], const double point[3], bool doIt) {
	if (_st.folds >= 16)
		return 2;
	int count;
	uint32 mask = classify(axis, point, count);
	if (count > 16) {
		mask = ~mask;
		count = kPanels - count;
	}
	if (!count)
		return 1;
	if (!doIt)
		return 0;
	OrigamiFold &f = _st.fold[_st.folds];
	memcpy(f.axis, axis, sizeof(f.axis));
	memcpy(f.point, point, sizeof(f.point));
	f.mask = mask;
	f.side = viewSide();      // the flap comes toward the viewer
	memcpy(f.prevLayer, _st.layer, sizeof(f.prevLayer));
	int lo = 0, hi = 0, flo = INT_MAX, fhi = INT_MIN;
	for (int i = 0; i < kPanels; i++) {
		lo = MIN(lo, _st.layer[i]);
		hi = MAX(hi, _st.layer[i]);
		if (mask >> i & 1) {
			flo = MIN(flo, _st.layer[i]);
			fhi = MAX(fhi, _st.layer[i]);
		}
	}
	turnOver(mask, axis, point, f.side);
	// turned over, the flap's own stack is reversed and lands on top
	for (int i = 0; i < kPanels; i++)
		if (mask >> i & 1)
			_st.layer[i] = f.side > 0 ? hi + 1 + (fhi - _st.layer[i]) : lo - 1 - (_st.layer[i] - flo);
	f.touch = touching(mask);
	_st.folds++;
	return 0;
}

bool OrigamiViewer::tryUnfold(const double axis[3], const double point[3], bool doIt) {
	// 0x43d335: the newest fold whose crease is the clicked edge, provided
	// no later fold covers or moved any of its panels
	for (int i = _st.folds - 1; i >= 0; i--) {
		const OrigamiFold &f = _st.fold[i];
		double d[3], len = 0, dot = 0;
		for (int a = 0; a < 3; a++) {
			d[a] = f.point[a] - point[a];
			len += d[a] * d[a];
		}
		len = sqrt(len);
		if (len >= 11) {
			for (int a = 0; a < 3; a++)
				dot += d[a] / len * f.axis[a];
			if (fabs(dot) <= 15999.0 / 16384)
				continue;
		}
		const double par = axis[0] * f.axis[0] + axis[1] * f.axis[1] + axis[2] * f.axis[2];
		if (fabs(par) <= 15999.0 / 16384)
			continue;
		for (int j = i + 1; j < _st.folds; j++)
			if ((_st.fold[j].mask | _st.fold[j].touch) & f.mask)
				return false;
		if (doIt) {
			// bring it to the top of the stack and undo it
			OrigamiFold tmp = f;
			for (int j = i; j < _st.folds - 1; j++)
				_st.fold[j] = _st.fold[j + 1];
			_st.fold[_st.folds - 1] = tmp;
			undoLast();
		}
		return true;
	}
	return false;
}

void OrigamiViewer::undoLast() {
	if (!_st.folds)
		return;
	const OrigamiFold f = _st.fold[_st.folds - 1];
	turnOver(f.mask, f.axis, f.point, f.side);
	for (int i = 0; i < kPanels; i++)
		if (f.mask >> i & 1)
			_st.layer[i] = f.prevLayer[i];
	if (!--_st.folds)
		restPose();     // flat again: drop any drift
}

void OrigamiViewer::run() {
	if (!_ok)
		return;
	if (!loadModel()) {
		warning("Invitation: cannot load folding.gs");
		return;
	}
	byte pal[768];
	Common::SeekableReadStream *ps = _vm->openFile("gamepal.rtp");
	if (!ps || ps->read(pal, 768) != 768) {
		delete ps;
		warning("Invitation: cannot read gamepal.rtp");
		return;
	}
	delete ps;
	int bestDark = 1 << 30;
	for (int i = 0; i < 256; i++) {
		for (int c = 0; c < 3; c++)
			pal[i * 3 + c] = pal[i * 3 + c] << 2 | pal[i * 3 + c] >> 4;   // 6-bit VGA palette
		const int lum = pal[i * 3] + pal[i * 3 + 1] + pal[i * 3 + 2];
		if (lum < bestDark) {
			bestDark = lum;
			_black = i;
		}
	}
	for (int i = 0; i < 2; i++) {
		int w = 0, h = 0;
		Common::Array<byte> px;
		if (!decodeMcg(_vm->openFile(Common::String::format("org_puz%d.mcg", i + 1)), w, h, px)) {
			warning("Invitation: cannot decode org_puz%d.mcg", i + 1);
			return;
		}
		_tex[i].create(w, h, Graphics::PixelFormat::createFormatCLUT8());
		memcpy(_tex[i].getPixels(), px.data(), w * h);
	}
	_view.surf.create(kViewW, kViewH, Graphics::PixelFormat::createFormatCLUT8());
	memcpy(_view.pal, pal, 768);
	if (!_st.valid) {
		restPose();
		_st.tilt = 360;
		_st.turn = 0;
		_st.valid = true;
	}

	PuzzleInput in;
	bool dragging = false, dragged = false;
	Common::Point dragStart, last;
	render();
	while (input(in)) {
		if (in.key == 27 || in.rdown) {
			_vm->_invClose = true;
			break;
		}
		bool redraw = false;
		auto wrap = [](int &a) {
			if (a < -720)
				a += 1440;
			if (a > 720)
				a -= 1440;
		};
		switch (in.key) {
		case Common::KEYCODE_UP:
			_st.tilt += 16;
			redraw = true;
			break;
		case Common::KEYCODE_DOWN:
			_st.tilt -= 16;
			redraw = true;
			break;
		case Common::KEYCODE_LEFT:
			_st.turn -= 16;
			redraw = true;
			break;
		case Common::KEYCODE_RIGHT:
			_st.turn += 16;
			redraw = true;
			break;
		case Common::KEYCODE_HOME:
			restPose();
			_st.tilt = 360;
			_st.turn = 0;
			redraw = true;
			break;
		case 'u':
		case 'U':
			undoLast();
			redraw = true;
			break;
		default:
			break;
		}
		const Common::Point m(CLIP<int>(_vm->_mouse.x, 0, kViewW - 1), CLIP<int>(_vm->_mouse.y, 0, kViewH - 1));
		const bool onView = _vm->_mouse.x < kViewW && _vm->_mouse.y < kViewH;
		if (in.down) {
			if (!onView) {
				if (_vm->_mouse.x >= kViewW && _vm->inventoryPanelClick() == kExecReturn)
					break;
				continue;
			}
			dragging = true;
			dragged = false;
			dragStart = last = m;
		}
		if (dragging && m != last) {
			// dragging turns the sheet (4 units, a quarter degree, per pixel)
			_st.turn += (m.x - last.x) * 4;
			_st.tilt += (m.y - last.y) * 4;
			last = m;
			if (ABS(m.x - dragStart.x) >= 4 || ABS(m.y - dragStart.y) >= 4)
				dragged = true;
			redraw = true;
		}
		if (in.up && dragging) {
			dragging = false;
			double axis[3], point[3];
			if (!dragged && edgeAt(m, axis, point) && tryFold(axis, point, true) == 1)
				tryUnfold(axis, point, true);
			redraw = true;
		}
		wrap(_st.tilt);
		wrap(_st.turn);
		if (redraw)
			render();
		if (!dragging) {
			double axis[3], point[3];
			bool act = false;
			if (onView && edgeAt(m, axis, point)) {
				int count;
				classify(axis, point, count);
				act = (count && count != kPanels && _st.folds < 16) || tryUnfold(axis, point, false);
			}
			_vm->setCursor(act ? 9 : 0);
		}
	}
	_tex[0].free();
	_tex[1].free();
	_vm->_invSkipScene = true;
}

// The bag of runes (inventory item 4, bd_win 0x4388b2, class at 0x437c69): an
// octagonal gem (gem.gs, 25 panels) and 24 loose pieces (top01..08,
// mid01..08, bot01..08.gs) to set onto it, plus the cap (top.gs). Each piece
// only fits a panel of its own row (slot / 8 == piece / 8); the gem is solved
// when the eight columns read in order all round (checked on leaving, 0x437d55,
// into the flag the inventory passes, 220). Picking up a piece lifts it
// towards the viewer; moving it over a free panel of its row snaps it on
// (gem1.wav), letting go elsewhere drops it (gem2.wav). Dragging the gem
// turns it (4 units a pixel); the arrow keys turn it too, Home levels it.
// Cheat words "gemstone" (solve) and "reset" (back to runes.dat).

class RunePuzzle : public Puzzle {
public:
	RunePuzzle(BlackDahliaEngine *vm) : Puzzle(vm, "p2\\runes.pl"), _st(vm->_runes) {}
	void run(int flagNum);

private:
	enum { kViewW = 500, kViewH = 450, kPieces = 25, kGemPanels = 25 };
	struct Face {
		int n;
		int idx[12];
		int tex;              // -1: no texture (the gem)
		double uv[12][2];
	};
	struct Part {
		Common::Array<double> v;    // x, y, z triples
		Common::Array<Face> f;
		int bbox[6];
	};
	RuneState &_st;
	Part _gem[kGemPanels];          // by the original's object index (24 - file order)
	int _gemSlot[kGemPanels];
	double _centroid[kGemPanels][3];
	Part _piece[kPieces];
	double _home[kPieces][3];
	double _rot[kPieces][9];         // loose pieces: their own turn (reset on detach)
	byte _used[25];
	Common::Array<Graphics::Surface *> _tex;
	Common::HashMap<Common::String, int, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _texIndex;
	PalImage _bg, _view;
	byte _shade[16][256];
	byte _gray;
	Common::Array<float> _zbuf;
	Common::Array<int16> _ids;
	Common::Array<uint16> _stamp;
	uint16 _curStamp = 0;

	bool loadGs(const Common::String &name, Common::Array<Part> &parts, Common::StringArray &firstTex);
	int texture(const Common::String &name);
	void resetFromFile();
	void gemMatrix(double m[9]) const;
	void pieceMatrix(int k, const double gm[9], double m[9], double pos[3]) const;
	void rasterize(bool color, int exclude);
	void drawPart(const Part &p, const double m[9], const double pos[3], int id, bool color);
	void render();
	int pick(const Common::Point &m, int exclude);
	bool solved() const;
	void cheat();
	void report(int held);
};

static void rotCols(double m[9], int a, int b, int units) {
	// the 3D library's turns: column a' = c*a + s*b, column b' = c*b - s*a
	if (!units)
		return;
	const double ang = units * M_PI * 2 / 1440, c = cos(ang), s = sin(ang);
	for (int r = 0; r < 3; r++) {
		const double ca = m[a * 3 + r], cb = m[b * 3 + r];
		m[a * 3 + r] = c * ca + s * cb;
		m[b * 3 + r] = c * cb - s * ca;
	}
}

// 0x46d0c4: turns columns 1 and 2 (about X); 0x46d130: columns 0 and 2 (about Y)
static void turnX(double m[9], int units) { rotCols(m, 1, 2, -units); }
static void turnY(double m[9], int units) { rotCols(m, 0, 2, units); }

int RunePuzzle::texture(const Common::String &name) {
	if (_texIndex.contains(name))
		return _texIndex[name];
	int w = 0, h = 0;
	Common::Array<byte> px;
	int idx = -1;
	if (decodeMcg(_vm->openFile(name + ".mcg"), w, h, px) && w > 0 && h > 0) {
		Graphics::Surface *t = new Graphics::Surface();
		t->create(w, h, Graphics::PixelFormat::createFormatCLUT8());
		memcpy(t->getPixels(), px.data(), w * h);
		idx = _tex.size();
		_tex.push_back(t);
	} else {
		warning("Runes: cannot decode %s.mcg", name.c_str());
	}
	_texIndex[name] = idx;
	return idx;
}

bool RunePuzzle::loadGs(const Common::String &name, Common::Array<Part> &parts, Common::StringArray &firstTex) {
	Common::SeekableReadStream *s = _vm->openFile(name);
	if (!s)
		return false;
	Common::Array<byte> d(s->size());
	s->read(d.data(), d.size());
	delete s;
	uint q = 0;
	auto I = [&]() -> int32 {
		if (q + 4 > d.size())
			return 0;
		int32 v = (int32)READ_LE_UINT32(&d[q]);
		q += 4;
		return v;
	};
	auto F = [&]() -> float {
		if (q + 4 > d.size())
			return 0;
		uint32 u = READ_LE_UINT32(&d[q]);
		q += 4;
		float f;
		memcpy(&f, &u, 4);
		return f;
	};
	if (d.size() < 16 || READ_BE_UINT32(&d[0]) != MKTAG('P', 'H', 'S', 'G'))
		return false;
	const int count = (int32)READ_LE_UINT32(&d[4]);
	q = 0x10;
	for (int k = 0; k < count; k++) {
		if (q + 4 > d.size() || READ_BE_UINT32(&d[q]) != MKTAG('T', 'R', 'A', 'P'))
			return false;
		q += 4;
		Part p;
		I();
		I(); I(); I();                  // position: zeroed by the puzzle
		for (int i = 0; i < 6; i++)
			p.bbox[i] = I();
		const int nv = I();
		I();
		for (int i = 0; i < nv * 3; i++)
			p.v.push_back(I());
		struct RawFace { Common::Array<int> idx; int mat; };
		Common::Array<RawFace> raw;
		const int nf = I();
		I();
		for (int i = 0; i < nf; i++) {
			RawFace rf;
			I(); I();
			for (;;) {
				int x = I();
				if (x <= 0 || q >= d.size())
					break;
				rf.idx.push_back(x - 1);
			}
			I();
			rf.mat = I();
			I(); I();
			raw.push_back(rf);
		}
		const int nn = I();
		I();
		q += nn * 12;
		const int nm = I();
		I();
		Common::Array<int> matTex, matMap;
		for (int i = 0; i < nm; i++) {
			I();
			matTex.push_back(I() - 1);
			matMap.push_back(I());
			I();
		}
		const int nt = I();
		I();
		Common::StringArray names;
		for (int i = 0; i < nt; i++) {
			char n[9];
			memcpy(n, q + 8 <= d.size() ? &d[q] : (const byte *)"", 8);
			n[8] = 0;
			names.push_back(n);
			q += 8;
		}
		const int nmp = I();
		I();
		Common::Array<float> maps;
		for (int i = 0; i < nmp * 8; i++)
			maps.push_back(F());
		I();    // end marker
		for (uint i = 0; i < raw.size(); i++) {
			const RawFace &rf = raw[i];
			if (rf.idx.size() < 3 || rf.idx.size() > 12)
				continue;
			Face f;
			f.n = rf.idx.size();
			f.tex = -1;
			bool ok = true;
			for (int j = 0; j < f.n; j++) {
				f.idx[j] = rf.idx[j];
				if (f.idx[j] >= nv)
					ok = false;
			}
			if (!ok)
				continue;
			// the library keeps its material and mapping lists in reverse
			// file order, and the faces index them there
			const int m = nm - 1 - rf.mat;
			int map = -1;
			if (m >= 0 && m < nm) {
				if (matTex[m] >= 0 && matTex[m] < (int)names.size())
					f.tex = texture(names[matTex[m]]);
				map = nmp - 1 - matMap[m];
			}
			// planar mapping: uv = (u0, v0) + (U, V) . (vertex - first vertex)
			const double *v0 = &p.v[f.idx[0] * 3];
			for (int j = 0; j < f.n; j++) {
				const double *v = &p.v[f.idx[j] * 3];
				const double dx = v[0] - v0[0], dy = v[1] - v0[1], dz = v[2] - v0[2];
				if (map >= 0 && map < nmp) {
					const float *mp = &maps[map * 8];
					f.uv[j][0] = mp[0] + mp[2] * dx + mp[3] * dy + mp[4] * dz;
					f.uv[j][1] = mp[1] + mp[5] * dx + mp[6] * dy + mp[7] * dz;
				} else {
					f.uv[j][0] = f.uv[j][1] = 0;
				}
			}
			p.f.push_back(f);
		}
		parts.push_back(p);
		const int m0 = raw.empty() ? -1 : nm - 1 - raw[0].mat;
		if (m0 >= 0 && m0 < nm && matTex[m0] >= 0 && matTex[m0] < (int)names.size())
			firstTex.push_back(names[matTex[m0]]);
		else
			firstTex.push_back(Common::String());
	}
	return true;
}

void RunePuzzle::resetFromFile() {
	// 0x436480 / 0x43640c: every piece loose at its place in runes.dat, the
	// cap on the gem's top (panel 0, slot 24)
	for (int k = 0; k < kPieces; k++) {
		_st.panel[k] = -1;
		_st.slot[k] = 0;
		for (int a = 0; a < 3; a++)
			_st.pos[k][a] = 0;
	}
	_st.panel[24] = 0;
	_st.slot[24] = 24;
	_st.tilt = _st.spin = 0;
	if (Common::SeekableReadStream *s = _vm->openFile("runes.dat")) {
		_st.tilt = s->readSint32LE();
		_st.spin = s->readSint32LE();
		for (int k = 0; k < kPieces; k++)
			for (int a = 0; a < 3; a++)
				_st.pos[k][a] = s->readSint32LE();
		delete s;
	} else {
		warning("Runes: cannot read runes.dat");
	}
	_st.valid = true;
}

void RunePuzzle::gemMatrix(double m[9]) const {
	static const double ident[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	memcpy(m, ident, sizeof(ident));
	turnX(m, _st.tilt);
	turnY(m, _st.spin);
}

// The gem sits at (0, 0, 20000), drawn at 400%; the camera at (0, 0, -154200).
static const double kGemPos[3] = { 0, 0, 20000 };
static const double kCamZ = -154200;
static const double kScale = 4.0;

void RunePuzzle::pieceMatrix(int k, const double gm[9], double m[9], double pos[3]) const {
	if (_st.panel[k] < 0) {
		memcpy(m, _rot[k], sizeof(double) * 9);
		for (int a = 0; a < 3; a++)
			pos[a] = _st.pos[k][a];
		return;
	}
	// 0x437a04: on the gem, turned by its column, at the panel's centre
	memcpy(m, gm, sizeof(double) * 9);
	turnY(m, ((32 - _st.slot[k]) % 8) * 1440 / 8);
	const double *c = _centroid[_st.panel[k]];
	double r[3];
	for (int row = 0; row < 3; row++)
		r[row] = gm[row] * c[0] + gm[3 + row] * c[1] + gm[6 + row] * c[2];
	pos[0] = kGemPos[0] + (int)r[0] * 400 / 100;
	pos[1] = kGemPos[1] + (int)r[1] * 400 / 100;
	pos[2] = kGemPos[2] - 3000 + (int)r[2] * 400 / 100;
}

void RunePuzzle::drawPart(const Part &p, const double m[9], const double pos[3], int id, bool color) {
	const int nv = p.v.size() / 3;
	Common::Array<double> sx(nv), sy(nv), iz(nv), cz(nv), cx(nv), cy(nv);
	for (int i = 0; i < nv; i++) {
		const double *v = &p.v[i * 3];
		double w[3];
		for (int r = 0; r < 3; r++)
			w[r] = pos[r] + kScale * (m[r] * v[0] + m[3 + r] * v[1] + m[6 + r] * v[2]);
		const double z = MAX(w[2] - kCamZ, 1.0);
		cx[i] = w[0];
		cy[i] = w[1];
		cz[i] = z;
		iz[i] = 1.0 / z;
		// viewport 500x450 centred on (249, 224), scales 480 / 512 (0x4699f0)
		sx[i] = 249 + 480 * w[0] / z;
		sy[i] = 224 - 512 * w[1] / z;
	}
	for (uint fi = 0; fi < p.f.size(); fi++) {
		const Face &f = p.f[fi];
		const Graphics::Surface *tex = f.tex >= 0 ? _tex[f.tex] : nullptr;
		int level = 15;
		if (color) {
			// flat shading by the face's turn towards a light over the viewer's shoulder
			const int a = f.idx[0], b = f.idx[1], c = f.idx[2];
			const double ux = cx[b] - cx[a], uy = cy[b] - cy[a], uz = cz[b] - cz[a];
			const double vx = cx[c] - cx[a], vy = cy[c] - cy[a], vz = cz[c] - cz[a];
			double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
			const double len = sqrt(nx * nx + ny * ny + nz * nz);
			if (len > 0) {
				nx /= len; ny /= len; nz /= len;
				if (nz > 0) { nx = -nx; ny = -ny; nz = -nz; }   // face the viewer
				const double lx = -0.35, ly = 0.55, lz = -0.76;
				const double d = MAX(0.0, nx * lx + ny * ly + nz * lz);
				level = CLIP((int)(6 + d * 10), 0, 15);
			}
		}
		for (int t = 1; t + 1 < f.n; t++) {
			const int k[3] = { 0, t, t + 1 };
			double X[3], Y[3], Z[3], U[3], V[3];
			for (int j = 0; j < 3; j++) {
				const int vi = f.idx[k[j]];
				X[j] = sx[vi];
				Y[j] = sy[vi];
				Z[j] = iz[vi];
				U[j] = f.uv[k[j]][0] * iz[vi];
				V[j] = f.uv[k[j]][1] * iz[vi];
			}
			const double area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
			if (fabs(area) < 1e-6)
				continue;
			const int x0 = MAX(0, (int)floor(MIN(X[0], MIN(X[1], X[2]))));
			const int x1 = MIN(kViewW - 1, (int)ceil(MAX(X[0], MAX(X[1], X[2]))));
			const int y0 = MAX(0, (int)floor(MIN(Y[0], MIN(Y[1], Y[2]))));
			const int y1 = MIN(kViewH - 1, (int)ceil(MAX(Y[0], MAX(Y[1], Y[2]))));
			for (int y = y0; y <= y1; y++) {
				const double py = y + 0.5;
				byte *dst = color ? (byte *)_view.surf.getBasePtr(0, y) : nullptr;
				for (int x = x0; x <= x1; x++) {
					const double px = x + 0.5;
					const double b0 = ((X[1] - px) * (Y[2] - py) - (X[2] - px) * (Y[1] - py)) / area;
					const double b1 = ((X[2] - px) * (Y[0] - py) - (X[0] - px) * (Y[2] - py)) / area;
					const double b2 = 1 - b0 - b1;
					if (b0 < -1e-9 || b1 < -1e-9 || b2 < -1e-9)
						continue;
					const double z = b0 * Z[0] + b1 * Z[1] + b2 * Z[2];
					const int o = y * kViewW + x;
					// depth only within the object; objects cover each other
					// in drawing order
					if (_stamp[o] == _curStamp && z <= _zbuf[o])
						continue;
					_stamp[o] = _curStamp;
					_zbuf[o] = z;
					_ids[o] = id;
					if (!color)
						continue;
					byte c = _gray;
					if (tex) {
						int u = (int)floor((b0 * U[0] + b1 * U[1] + b2 * U[2]) / z);
						int v = (int)floor((b0 * V[0] + b1 * V[1] + b2 * V[2]) / z);
						u %= tex->w;
						v %= tex->h;
						if (u < 0)
							u += tex->w;
						if (v < 0)
							v += tex->h;
						c = *(const byte *)tex->getBasePtr(u, v);
					}
					dst[x] = _shade[level][c];
				}
			}
		}
	}
}

void RunePuzzle::rasterize(bool color, int exclude) {
	for (uint i = 0; i < _zbuf.size(); i++) {
		_zbuf[i] = 0;
		_ids[i] = -1;
		_stamp[i] = 0;
	}
	_curStamp = 0;
	if (color)
		_view.surf.copyFrom(_bg.surf);
	double gm[9];
	gemMatrix(gm);
	// The objects are drawn back to front by their positions, which is why
	// a placed piece stands 3000 nearer than its panel (0x437a04)
	struct Obj { double z; int k; double m[9], pos[3]; };
	Common::Array<Obj> objs;
	Obj g;
	g.z = kGemPos[2];
	g.k = -1;
	memcpy(g.m, gm, sizeof(gm));
	memcpy(g.pos, kGemPos, sizeof(kGemPos));
	objs.push_back(g);
	for (int k = 0; k < kPieces; k++) {
		if (k == exclude)
			continue;
		Obj o;
		o.k = k;
		pieceMatrix(k, gm, o.m, o.pos);
		o.z = o.pos[2];
		objs.push_back(o);
	}
	Common::sort(objs.begin(), objs.end(), [](const Obj &a, const Obj &b) { return a.z > b.z; });
	for (uint i = 0; i < objs.size(); i++) {
		_curStamp++;
		if (objs[i].k < 0) {
			for (int p = 0; p < kGemPanels; p++)
				drawPart(_gem[p], objs[i].m, objs[i].pos, 100 + p, color);
		} else {
			drawPart(_piece[objs[i].k], objs[i].m, objs[i].pos, objs[i].k, color);
		}
	}
}

void RunePuzzle::render() {
	rasterize(true, -1);
	_vm->renderFrame();
	drawScreen(_view, 0, 0);
	show();
}

int RunePuzzle::pick(const Common::Point &m, int exclude) {
	rasterize(false, exclude);
	if (m.x < 0 || m.y < 0 || m.x >= kViewW || m.y >= kViewH)
		return -1;
	return _ids[m.y * kViewW + m.x];
}

void RunePuzzle::report(int held) {
	// for the control file's state report: where each piece and each gem
	// panel shows on screen, as pick() sees it while a piece is carried
	if (_vm->_ctlPath.empty())
		return;	// renders the scene again: only with a control file
	rasterize(false, held);
	int n[125], sx[125], sy[125], bx[125], by[125], bd[125];
	memset(n, 0, sizeof(n));
	memset(sx, 0, sizeof(sx));
	memset(sy, 0, sizeof(sy));
	for (int y = 0; y < kViewH; y++)
		for (int x = 0; x < kViewW; x++) {
			const int id = _ids[y * kViewW + x];
			if (id >= 0 && id < 125) {
				n[id]++;
				sx[id] += x;
				sy[id] += y;
			}
		}
	for (int id = 0; id < 125; id++) {
		bd[id] = 1 << 30;
		bx[id] = by[id] = -1;
		if (n[id])
			sx[id] /= n[id], sy[id] /= n[id];
	}
	for (int y = 0; y < kViewH; y++)
		for (int x = 0; x < kViewW; x++) {
			const int id = _ids[y * kViewW + x];
			if (id >= 0 && id < 125) {
				const int d = (x - sx[id]) * (x - sx[id]) + (y - sy[id]) * (y - sy[id]);
				if (d < bd[id])
					bd[id] = d, bx[id] = x, by[id] = y;
			}
		}
	_vm->_ctlPuzzleInfo.clear();
	_vm->_ctlPuzzleInfo.push_back(Common::String::format("rune spin %d tilt %d held %d solved %d", _st.spin, _st.tilt, held, solved() ? 1 : 0));
	for (int k = 0; k < kPieces; k++)
		_vm->_ctlPuzzleInfo.push_back(Common::String::format("rune piece %d slot %d panel %d at %d,%d n %d", k,
			_st.panel[k] >= 0 ? _st.slot[k] : -1, _st.panel[k], bx[k], by[k], n[k]));
	for (int p = 0; p < kGemPanels; p++)
		_vm->_ctlPuzzleInfo.push_back(Common::String::format("rune panel %d slot %d used %d at %d,%d n %d", p,
			_gemSlot[p], _gemSlot[p] < 25 ? _used[_gemSlot[p]] : 0, bx[100 + p], by[100 + p], n[100 + p]));
}

bool RunePuzzle::solved() const {
	// 0x437d55
	for (int s = 0; s < 24; s++)
		if (!_used[s])
			return false;
	const int s0 = _st.slot[0];
	for (int i = 0; i < 8; i++) {
		const int want = i == 0 ? 0 : 8 - i;
		for (int row = 0; row < 3; row++)
			if ((_st.slot[row * 8 + i] + 8 - s0) % 8 != want)
				return false;
	}
	return true;
}

void RunePuzzle::cheat() {
	// 0x437e34
	static const double ident[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	for (int s = 0; s < 24; s++)
		_used[s] = 1;
	for (int i = 0; i < 8; i++) {
		const int s = i == 0 ? 0 : 8 - i;
		for (int row = 0; row < 3; row++) {
			const int k = row * 8 + i;
			if (_st.panel[k] < 0)
				for (int a = 0; a < 3; a++)
					_home[k][a] = _st.pos[k][a];
			_st.slot[k] = s + row * 8;
			_st.panel[k] = s + row * 8 + 1;
			memcpy(_rot[k], ident, sizeof(ident));
		}
	}
}

void RunePuzzle::run(int flagNum) {
	if (!_ok)
		return;
	if (!load("bg.pcx", _bg)) {
		warning("Runes: cannot load bg.pcx");
		return;
	}
	byte pal[768], ramp[16][256];
	memcpy(pal, _bg.pal, 768);
	memset(ramp, 0, sizeof(ramp));
	bool haveRamp = false;
	if (Common::SeekableReadStream *ps = _vm->openFile("bg.rtp")) {
		// the palette (6-bit), then 16 x 256 colour ramps; colours 4..9 are
		// placeholders (pure green) that only appear through the ramps
		if (ps->read(pal, 768) == 768) {
			for (int i = 0; i < 768; i++)
				pal[i] = pal[i] << 2 | pal[i] >> 4;
			haveRamp = ps->read(ramp, sizeof(ramp)) == sizeof(ramp);
		} else {
			memcpy(pal, _bg.pal, 768);
		}
		delete ps;
	}
	// the backdrop's green edge is see-through
	for (int y = 0; y < _bg.surf.h; y++) {
		byte *row = (byte *)_bg.surf.getBasePtr(0, y);
		for (int x = 0; x < _bg.surf.w; x++)
			if (row[x] >= 4 && row[x] <= 9)
				row[x] = 230;   // black in this palette
	}
	// shade tables: each colour scaled, matched back into the palette
	int bestGray = 1 << 30;
	_gray = 0;
	for (int i = 0; i < 256; i++) {
		const int d = ABS(pal[i * 3] - 128) + ABS(pal[i * 3 + 1] - 128) + ABS(pal[i * 3 + 2] - 128);
		if (d < bestGray) {
			bestGray = d;
			_gray = i;
		}
	}
	for (int l = 0; l < 16; l++) {
		for (int i = 0; i < 256; i++) {
			const int r = pal[i * 3] * (l + 1) / 16, g = pal[i * 3 + 1] * (l + 1) / 16, b = pal[i * 3 + 2] * (l + 1) / 16;
			int best = 0, bd = 1 << 30;
			for (int j = 0; j < 256; j++) {
				const int d = (pal[j * 3] - r) * (pal[j * 3] - r) + (pal[j * 3 + 1] - g) * (pal[j * 3 + 1] - g) + (pal[j * 3 + 2] - b) * (pal[j * 3 + 2] - b);
				if (d < bd) {
					bd = d;
					best = j;
				}
			}
			_shade[l][i] = l == 15 ? i : best;
			if (haveRamp && i >= 4 && i <= 9)
				_shade[l][i] = ramp[l * 11 / 15][i];
		}
	}
	Common::Array<Part> gem;
	Common::StringArray gemTex, unused;
	if (!loadGs("gem.gs", gem, gemTex) || gem.size() != kGemPanels) {
		warning("Runes: cannot load gem.gs");
		return;
	}
	for (int f = 0; f < kGemPanels; f++) {
		// the original's object list holds the panels in reverse file order
		const int p = kGemPanels - 1 - f;
		_gem[p] = gem[f];
		for (uint i = 0; i < _gem[p].f.size(); i++)
			_gem[p].f[i].tex = -1;    // 0x436797 takes the gem's textures off
		// 0x436593: the slot of a panel from its texture: T<n>, M<n>, B<n>
		const Common::String &n = gemTex[f];
		int slot = 24;
		if (n.size() >= 2 && Common::isDigit(n.lastChar())) {
			const int d = n.lastChar() - '1';
			const char c = tolower(n[0]);
			slot = c == 't' ? d : c == 'm' ? 8 + d : c == 'b' ? 16 + d : 24;
		}
		_gemSlot[p] = slot;
		// the centre of the panel; the bottom ones (17..24) halfway up their
		// height and three quarters out
		const Part &pp = _gem[p];
		const int nv = pp.v.size() / 3;
		int sum[3] = { 0, 0, 0 };
		for (int i = 0; i < nv; i++)
			for (int a = 0; a < 3; a++)
				sum[a] += (int)pp.v[i * 3 + a];
		int c[3] = { sum[0] / nv, sum[1] / nv, sum[2] / nv };
		if (p > 16) {
			c[1] = (pp.bbox[2] + pp.bbox[3]) >> 1;
			c[0] = c[0] * 3 / 4;
			c[2] = c[2] * 3 / 4;
		}
		for (int a = 0; a < 3; a++)
			_centroid[p][a] = c[a];
	}
	for (int k = 0; k < kPieces; k++) {
		static const char *const rows[3] = { "top", "mid", "bot" };
		const Common::String name = k < 24 ? Common::String::format("%s%02d.gs", rows[k / 8], k % 8 + 1) : Common::String("top.gs");
		Common::Array<Part> parts;
		if (!loadGs(name, parts, unused) || parts.empty()) {
			warning("Runes: cannot load %s", name.c_str());
			return;
		}
		_piece[k] = parts[0];
		// The files hold each piece where it sits on the solved gem, turned
		// 45 degrees further round per piece of a row; the puzzle turns a
		// placed piece by its slot (0x437a04), so it works on the piece as
		// seen at slot 0. Turn each one back to there.
		if (k < 24 && k % 8) {
			const double a = (k % 8) * M_PI / 4, c = cos(a), sn = sin(a);
			for (uint i = 0; i + 2 < _piece[k].v.size(); i += 3) {
				const double x = _piece[k].v[i], z = _piece[k].v[i + 2];
				_piece[k].v[i] = c * x - sn * z;
				_piece[k].v[i + 2] = sn * x + c * z;
			}
		}
	}
	if (!_st.valid)
		resetFromFile();
	static const double ident[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
	memset(_used, 0, sizeof(_used));
	for (int k = 0; k < kPieces; k++) {
		memcpy(_rot[k], ident, sizeof(ident));
		for (int a = 0; a < 3; a++)
			_home[k][a] = _st.pos[k][a];
		if (_st.panel[k] >= 0 && _st.slot[k] < 25)
			_used[_st.slot[k]] = 1;
	}
	_view.surf.create(kViewW, kViewH, Graphics::PixelFormat::createFormatCLUT8());
	memcpy(_view.pal, pal, 768);
	memcpy(_bg.pal, pal, 768);
	_zbuf.resize(kViewW * kViewH);
	_ids.resize(kViewW * kViewH);
	_stamp.resize(kViewW * kViewH);

	PuzzleInput in;
	int held = -1;
	bool dragMode = false, dragged = false;
	Common::Point last, start;
	Common::String typed;
	render();
	report(held);
	while (input(in)) {
		bool redraw = false;
		if (in.key == 27 || in.rdown)
			break;      // back to the bag in the inventory
		if (in.key > 0 && in.key < 128 && Common::isAlpha(in.key)) {
			typed += (char)tolower(in.key);
			if (typed.size() > 8)
				typed.deleteChar(0);
			if (typed.hasSuffix("gemstone")) {
				cheat();
				held = -1;
				redraw = true;
			} else if (typed.hasSuffix("reset")) {
				resetFromFile();
				for (int k = 0; k < kPieces; k++) {
					memcpy(_rot[k], ident, sizeof(ident));
					for (int a = 0; a < 3; a++)
						_home[k][a] = _st.pos[k][a];
				}
				memset(_used, 0, sizeof(_used));
				_used[24] = 1;
				held = -1;
				redraw = true;
			}
		}
		switch (in.key) {
		case Common::KEYCODE_UP:
			if (_st.tilt < 184) {
				_st.tilt += 8;
				redraw = true;
			}
			break;
		case Common::KEYCODE_DOWN:
			if (_st.tilt > -184) {
				_st.tilt -= 8;
				redraw = true;
			}
			break;
		case Common::KEYCODE_LEFT:
			_st.spin -= 20;
			redraw = true;
			break;
		case Common::KEYCODE_RIGHT:
			_st.spin += 20;
			redraw = true;
			break;
		case Common::KEYCODE_HOME:
			_st.tilt = _st.spin = 0;
			redraw = true;
			break;
		default:
			break;
		}
		const Common::Point m(CLIP<int>(_vm->_mouse.x, 0, kViewW - 1), CLIP<int>(_vm->_mouse.y, 0, kViewH - 1));
		const bool onView = _vm->_mouse.x < kViewW && _vm->_mouse.y < kViewH;
		if (in.down && !onView) {
			if (_vm->_mouse.x >= kViewW && _vm->inventoryPanelClick() == kExecReturn)
				break;
			continue;
		}
		if (in.down && held < 0 && !dragMode) {
			dragMode = true;
			dragged = false;
			last = start = m;
		}
		if ((held >= 0 || dragMode) && m != last) {
			if (!dragMode) {
				// carrying a piece (0x437ec2): over a free panel of its row
				// it snaps on, anywhere else it comes off again
				const int hit = pick(m, held);
				bool detach = false;
				redraw = true;
				if (hit < 100) {
					detach = _st.panel[held] >= 0;
				} else if (hit - 100 != _st.panel[held]) {
					const int s = _gemSlot[hit - 100];
					if (s < 24 && !_used[s] && s / 8 == held / 8) {
						if (_st.panel[held] < 0)
							for (int a = 0; a < 3; a++)
								_home[held][a] = _st.pos[held][a];
						else
							_used[_st.slot[held]] = 0;
						sound("gem1.wav");
						_st.panel[held] = hit - 100;
						_st.slot[held] = s;
						_used[s] = 1;
					} else {
						detach = _st.panel[held] >= 0;
					}
				}
				if (detach) {
					_used[_st.slot[held]] = 0;
					_st.panel[held] = -1;
					for (int a = 0; a < 3; a++)
						_st.pos[held][a] = _home[held][a];
					memcpy(_rot[held], ident, sizeof(ident));
				}
				_st.pos[held][0] += (m.x - last.x) * 300;
				_st.pos[held][1] -= (m.y - last.y) * 300;
				if (_st.panel[held] < 0)
					last = m;
			} else {
				_st.spin += (m.x - last.x) * 4;
				_st.tilt = CLIP(_st.tilt + (m.y - last.y) * 4, -184, 184);
				last = m;
				if (ABS(m.x - start.x) > 3 || ABS(m.y - start.y) > 3)
					dragged = true;
				redraw = true;
			}
		}
		if (in.up) {
			if (!dragged) {
				last = m;
				if (held < 0) {
					const int hit = pick(m, -1);
					if (hit >= 0 && hit < 24) {
						held = hit;
						_st.pos[held][2] -= 4000;
						redraw = true;
					}
				} else {
					memcpy(_rot[held], ident, sizeof(ident));
					if (_st.panel[held] < 0) {
						_st.pos[held][2] += 4000;
						sound("gem2.wav");
					} else {
						_home[held][2] += 4000;
					}
					held = -1;
					redraw = true;
				}
			}
			dragMode = false;
			dragged = false;
		}
		if (_st.spin < -720)
			_st.spin += 1440;
		if (_st.spin > 720)
			_st.spin -= 1440;
		if (redraw) {
			render();
			report(held);
		}
		if (held < 0 && !dragMode) {
			const int hit = onView ? pick(m, -1) : -1;
			_vm->setCursor(hit >= 0 && hit < 24 ? 9 : 0);
		}
	}
	// 0x4370f0: a placed piece keeps where it came from
	for (int k = 0; k < kPieces; k++)
		if (_st.panel[k] >= 0)
			for (int a = 0; a < 3; a++)
				_st.pos[k][a] = _home[k][a];
	_vm->_flags[flagNum] = solved() ? 1 : 0;
	for (uint i = 0; i < _tex.size(); i++) {
		_tex[i]->free();
		delete _tex[i];
	}
	_tex.clear();
}

ExecResult BlackDahliaEngine::runePuzzle() {
	RunePuzzle p(this);
	p.run(220);
	return kExecDone;
}

bool BlackDahliaEngine::runInventoryPuzzle(int item) {
	switch (item) {
	case 27: {
		OrigamiViewer p(this);
		p.run();
		return true;
	}
	case 0:
		if (flag(126))
			return false;
		{
			GunKeyPuzzle p(this);
			p.run();
		}
		return true;
	case 34: {
		RockTabletPuzzle p(this, 0);
		p.run(0);
		return true;
	}
	case 48:
		if (flag(0xf9))
			return false;
		{
			TelegramPuzzle p(this);
			p.run(0xf9);
		}
		return true;
	case 35:
		if (flag(0xf8))
			return false;
		{
			CanePuzzle p(this);
			p.run(0xf8);
		}
		return true;
	case 18:
		if (flag(0xdf))
			return false;
		{
			LockboxPuzzle p(this);
			p.run(0xdf);
		}
		return true;
	default:
		return false;
	}
}

} // End of namespace BlackDahlia
