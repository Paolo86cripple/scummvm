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

#include "common/debug.h"
#include "common/events.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "graphics/cursorman.h"
#include "graphics/font.h"
#include "graphics/fontman.h"
#include "graphics/palette.h"
#include "image/iff.h"
#include "image/pcx.h"
#include "video/smk_decoder.h"

#include "blackdahlia/blackdahlia.h"

namespace BlackDahlia {

static void copyPalette(byte *dst, const Graphics::Palette &pal) {
	memset(dst, 0, 768);
	if (!pal.empty())
		memcpy(dst, pal.data(), MIN<uint>(pal.size(), 256) * 3);
}

// Decode a PBM ("BBM") file: chunky 8-bit pixels, ByteRun1 or raw rows.
// IFFDecoder trips over files whose BODY data ends short of its chunk size
// (e.g. P8_B10), so PBM is decoded here. Returns false for anything else.
static bool decodePbm(Common::SeekableReadStream *s, PalImage &img) {
	s->seek(0);
	if (s->readUint32BE() != MKTAG('F', 'O', 'R', 'M'))
		return false;
	s->readUint32BE();
	if (s->readUint32BE() != MKTAG('P', 'B', 'M', ' '))
		return false;
	int w = 0, h = 0, comp = 0, masking = 0, key = 0;
	bool haveHeader = false;
	while (s->pos() + 8 <= s->size()) {
		uint32 id = s->readUint32BE();
		uint32 len = s->readUint32BE();
		int64 next = s->pos() + len + (len & 1);
		if (id == MKTAG('B', 'M', 'H', 'D')) {
			w = s->readUint16BE();
			h = s->readUint16BE();
			s->skip(4);
			s->readByte();          // planes
			masking = s->readByte();
			comp = s->readByte();
			s->readByte();
			key = s->readUint16BE();
			haveHeader = true;
		} else if (id == MKTAG('C', 'M', 'A', 'P')) {
			uint n = MIN<uint>(len, 768);
			s->read(img.pal, n);
		} else if (id == MKTAG('B', 'O', 'D', 'Y') && haveHeader && w > 0 && h > 0) {
			img.surf.create(w, h, Graphics::PixelFormat::createFormatCLUT8());
			const int rowLen = w + (w & 1);
			byte *row = (byte *)malloc(rowLen);
			int64 end = MIN<int64>(s->pos() + len, s->size());
			for (int y = 0; y < h; y++) {
				memset(row, 0, rowLen);
				if (comp == 1) {
					int x = 0;
					while (x < rowLen && s->pos() < end) {
						int8 n = (int8)s->readByte();
						if (n >= 0) {
							for (int i = 0; i <= n; i++) {
								byte b = s->readByte();
								if (x < rowLen)
									row[x++] = b;
							}
						} else if (n != -128) {
							byte b = s->readByte();
							for (int i = 0; i < 1 - n; i++)
								if (x < rowLen)
									row[x++] = b;
						}
					}
				} else if (s->pos() < end) {
					s->read(row, rowLen);
				}
				memcpy(img.surf.getBasePtr(0, y), row, w);
			}
			free(row);
		}
		if (next > s->size())
			break;
		s->seek(next);
	}
	if (!img.surf.getPixels())
		return false;
	if (masking == 2)
		img.keyColor = key;
	return true;
}

bool BlackDahliaEngine::loadImage(const Common::String &name, PalImage &img) {
	img.free();
	img.keyColor = -1;
	img.grab = Common::Point(0, 0);
	Common::SeekableReadStream *s = openFile(name);
	if (!s)
		return false;
	Common::String lower = name;
	lower.toLowercase();
	bool ok = false;
	if (lower.hasSuffix(".pcx")) {
		Image::PCXDecoder dec;
		if (dec.loadStream(*s) && dec.getSurface()) {
			const Graphics::Surface *src = dec.getSurface();
			if (src->format.bytesPerPixel == 1) {
				img.surf.copyFrom(*src);
				copyPalette(img.pal, dec.getPalette());
				ok = true;
			}
		}
	} else {
		// IFF PBM ("BBM"): masking type 2 = transparent colour key
		if (decodePbm(s, img)) {
			ok = true;
		} else {
			s->seek(0);
			Image::IFFDecoder dec;
			if (dec.loadStream(*s) && dec.getSurface()) {
				img.surf.copyFrom(*dec.getSurface());
				copyPalette(img.pal, dec.getPalette());
				if (dec.getHeader()->masking == 2)
					img.keyColor = dec.getHeader()->transparentColor;
				ok = true;
			}
		}
		// GRAB chunk: hotspot
		s->seek(12);
		while (s->pos() + 8 <= s->size()) {
			uint32 id = s->readUint32BE();
			uint32 sz = s->readUint32BE();
			if (id == MKTAG('G', 'R', 'A', 'B') && sz >= 4) {
				img.grab.x = s->readUint16BE();
				img.grab.y = s->readUint16BE();
				break;
			}
			s->skip(sz + (sz & 1));
		}
	}
	delete s;
	if (!ok)
		warning("Cannot decode image '%s'", name.c_str());
	return ok;
}

void BlackDahliaEngine::blitPal(Graphics::ManagedSurface &dst, const PalImage &img, int x, int y) {
	uint32 map[256];
	for (int i = 0; i < 256; i++)
		map[i] = dst.format.RGBToColor(img.pal[i * 3], img.pal[i * 3 + 1], img.pal[i * 3 + 2]);
	for (int sy = 0; sy < img.surf.h; sy++) {
		int dy = y + sy;
		if (dy < 0 || dy >= dst.h)
			continue;
		const byte *src = (const byte *)img.surf.getBasePtr(0, sy);
		for (int sx = 0; sx < img.surf.w; sx++) {
			int dx = x + sx;
			if (dx < 0 || dx >= dst.w)
				continue;
			byte c = src[sx];
			if ((int)c == img.keyColor)
				continue;
			dst.setPixel(dx, dy, map[c]);
		}
	}
}

Common::Rect BlackDahliaEngine::stillRegion() const {
	if (_inInventory)
		return Common::Rect(0, 0, 500, 452);
	return Common::Rect(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
}

Common::Point BlackDahliaEngine::sceneOrigin() const {
	if (_hasStill) {
		Common::Rect r = stillRegion();
		return Common::Point(r.left - _view.scroll.x, r.top - _view.scroll.y);
	}
	if (_inInventory)
		return Common::Point(0, 0);
	return Common::Point(kViewX, kViewY);
}

bool FntFont::load(Common::SeekableReadStream *s) {
	if (!s)
		return false;
	Common::Array<byte> d(s->size());
	s->read(d.data(), d.size());
	delete s;
	if (d.size() < 12 || READ_BE_UINT32(&d[0]) != MKTAG('N', 'F', '2', 'T'))
		return false;
	_first = d[4];
	const uint n = d[5];
	_transparent = d[6];
	_height = d[7];
	_ascent = d[8];
	_spacing = d[9];
	_spaceWidth = d[11];
	const uint table = 12, image = table + n * 8;
	if (image > d.size())
		return false;
	_glyphs.resize(n);
	_maxWidth = _spaceWidth;
	for (uint i = 0; i < n; i++) {
		const byte *e = &d[table + i * 8];
		_glyphs[i].off = READ_LE_UINT32(e);
		_glyphs[i].w = e[4];
		_glyphs[i].h = e[5];
		_glyphs[i].x = e[6];
		_glyphs[i].y = e[7];
		_maxWidth = MAX<int>(_maxWidth, e[6] + e[4] + _spacing);
	}
	int w, h;
	Common::Array<byte> px;
	// decodeMcg reads (and frees) a copy of the strip
	byte *copy = (byte *)malloc(d.size() - image);
	memcpy(copy, &d[image], d.size() - image);
	if (!decodeMcg(new Common::MemoryReadStream(copy, d.size() - image, DisposeAfterUse::YES), w, h, px))
		return false;
	_pixels = px;
	return true;
}

const FntFont::Glyph *FntFont::glyph(uint32 chr) const {
	// the fonts carry the DOS code page 437 accents after 0x7f
	static const char *const kLatin1 = "\xc7\xfc\xe9\xe2\xe4\xe0\xe5\xe7\xea\xeb\xe8\xef\xee\xec\xc4\xc5\xc9\xe6\xc6\xf4\xf6\xf2\xfb\xf9\xff\xd6\xdc";
	if (chr >= 0xa0) {
		const char *p = strchr(kLatin1, (char)chr);
		if (p)
			chr = 0x80 + (p - kLatin1);
	}
	int i = (int)chr - _first;
	if (i < 0 || i >= (int)_glyphs.size() || !_glyphs[i].w)
		return nullptr;
	return &_glyphs[i];
}

int FntFont::getCharWidth(uint32 chr) const {
	const Glyph *g = glyph(chr);
	if (!g)
		return _spaceWidth;
	return g->x + g->w + _spacing;
}

void FntFont::drawChar(Graphics::Surface *dst, uint32 chr, int x, int y, uint32 color) const {
	const Glyph *g = glyph(chr);
	if (!g)
		return;
	for (int gy = 0; gy < g->h; gy++) {
		int dy = y + g->y + gy;
		if (dy < 0 || dy >= dst->h)
			continue;
		for (int gx = 0; gx < g->w; gx++) {
			uint32 p = g->off + gy * g->w + gx;
			if (p >= _pixels.size() || _pixels[p] == _transparent)
				continue;
			int dx = x + g->x + gx;
			if (dx < 0 || dx >= dst->w)
				continue;
			if (dst->format.bytesPerPixel == 4)
				*(uint32 *)dst->getBasePtr(dx, dy) = color;
			else if (dst->format.bytesPerPixel == 2)
				*(uint16 *)dst->getBasePtr(dx, dy) = color;
			else
				*(byte *)dst->getBasePtr(dx, dy) = color;
		}
	}
}

void BlackDahliaEngine::drawHud(const Common::String &file, int x, int y) {
	PalImage img;
	if (!loadImage(file, img))
		return;
	if (!_hudUsed) {
		_hud.create(kScreenWidth, kScreenHeight, _format);
		_hudMask.resize(kScreenWidth * kScreenHeight);
		memset(_hudMask.data(), 0, _hudMask.size());
	}
	_hudUsed = true;
	blitPal(_hud, img, x, y);
	for (int sy = 0; sy < img.surf.h; sy++)
		for (int sx = 0; sx < img.surf.w; sx++) {
			int dx = x + sx, dy = y + sy;
			if (dx >= 0 && dy >= 0 && dx < kScreenWidth && dy < kScreenHeight &&
			    (int)*(const byte *)img.surf.getBasePtr(sx, sy) != img.keyColor)
				_hudMask[dy * kScreenWidth + dx] = 1;
		}
}

// op45 (bd_win 0x41a64f): fill a screen rectangle with colour 0
void BlackDahliaEngine::fillScreenRect(const Common::Rect &rect) {
	Common::Rect r = rect;
	r.clip(Common::Rect(0, 0, kScreenWidth, kScreenHeight));
	if (r.isEmpty())
		return;
	uint32 black = _format.RGBToColor(0, 0, 0);
	if (_inInit && r == Common::Rect(0, 0, kScreenWidth, kScreenHeight))
		_initFilled = true;
	if (_hudUsed) {
		if (r == Common::Rect(0, 0, kScreenWidth, kScreenHeight))
			_hudUsed = false;
		else
			for (int y = r.top; y < r.bottom; y++)
				memset(&_hudMask[y * kScreenWidth + r.left], 0, r.width());
	}
	// a still stays erased until it is drawn again; a panorama is redrawn
	// every frame, so there the fill only blanks the screen until the next one
	if (!_view.hasPano && _view.hasCloseup && _view.closeup.w == kScreenWidth && !_hasStill)
		_view.closeup.fillRect(r, black);
	_screen.fillRect(r, black);
	updateScreen();
}

void BlackDahliaEngine::showCloseup(const Common::String &file, int x, int y, bool clear) {
	PalImage img;
	if (!loadImage(file, img))
		return;
	if (!_view.hasCloseup || _view.closeup.w != kScreenWidth) {
		_view.closeup.create(kScreenWidth, kScreenHeight, _format);
		_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	}
	if (clear)
		_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	int px, py;
	if (x == 0 && y == 0) {
		// centred on the view (the inventory uses the area left of its panel)
		if (_inInventory) {
			px = (500 - img.surf.w) / 2;
			py = (452 - img.surf.h) / 2;
			if (px < 0)
				px = 0;
			if (py < 0)
				py = 0;
		} else {
			px = (kScreenWidth - img.surf.w) / 2;
			py = kViewY + kViewHeight / 2 - img.surf.h / 2;
			if (py < 0)
				py = 0;
		}
	} else {
		Common::Point o = sceneOrigin();
		px = o.x + x;
		py = o.y + y;
	}
	blitPal(_view.closeup, img, px, py);
	_view.hasCloseup = true;
	_view.hasPano = _view.hasPano && _scene.type == kSceneNode;
}

// ---------------------------------------------------------------------------
// Panoramas: cylindrical 360 degree images (typically 2560x512), viewed
// through a 600x300 window. The original's "cam_z" (focal length in panorama
// pixels) depends on the panorama width: 0xc00 -> 0x1f2, 0xa00 -> 400,
// 0x980 -> 0x17c, 0x800 -> 0x14c.

static int camZForWidth(int w) {
	if (w >= 0xc00)
		return 0x1f2;
	if (w >= 0xa00)
		return 400;
	if (w >= 0x980)
		return 0x17c;
	if (w >= 0x800)
		return 0x14c;
	return MAX(100, w * 400 / 2560);
}

void BlackDahliaEngine::freePanorama() {
	delete _panoAnim;
	_panoAnim = nullptr;
	_pano.free();
	_view.hasPano = false;
	_view.panoFile.clear();
}

bool BlackDahliaEngine::loadPanorama(const Common::String &file) {
	freePanorama();
	Common::String lower = file;
	lower.toLowercase();
	if (lower.hasSuffix(".smk") || lower.hasSuffix(".ssk")) {
		Common::SeekableReadStream *s = openFile(file);
		if (!s)
			return false;
		_panoAnim = new Video::SmackerDecoder();
		if (!_panoAnim->loadStream(s)) {
			delete _panoAnim;
			_panoAnim = nullptr;
			return false;
		}
		_panoAnim->start();
		const Graphics::Surface *f = _panoAnim->decodeNextFrame();
		if (!f)
			return false;
		_pano.surf.copyFrom(*f);
		if (_panoAnim->getPalette())
			memcpy(_pano.pal, _panoAnim->getPalette(), 768);
	} else {
		if (!loadImage(file, _pano))
			return false;
	}
	_view.hasPano = true;
	_view.panoFile = file;
	// bd_win 0x4183e5: a panorama of a new size gets the default curve
	if (_pano.surf.w != _volTableW || _pano.surf.h != _volTableH)
		buildVolumeTable(1, _pano.surf.w, _pano.surf.h);
	_camZ = camZForWidth(_pano.surf.w);
	_view.panX = _pano.surf.w / 2;
	_view.panY = MAX(0, (_pano.surf.h - kViewHeight) / 2);
	debugC(1, kDebugGraphics, "Panorama %s: %dx%d camZ %d%s", file.c_str(), _pano.surf.w, _pano.surf.h, _camZ, _panoAnim ? " (animated)" : "");
	return true;
}

void BlackDahliaEngine::updatePanoAnim() {
	if (!_panoAnim || !_view.hasPano)
		return;
	if (_panoAnim->endOfVideo())
		_panoAnim->rewind();
	if (_panoAnim->needsUpdate()) {
		const Graphics::Surface *f = _panoAnim->decodeNextFrame();
		if (f && f->w == _pano.surf.w && f->h == _pano.surf.h)
			_pano.surf.copyRectToSurface(*f, 0, 0, Common::Rect(f->w, f->h));
		if (_panoAnim->hasDirtyPalette())
			memcpy(_pano.pal, _panoAnim->getPalette(), 768);
	}
}

void BlackDahliaEngine::drawIntoPanorama(const Common::String &file, int row, int col) {
	PalImage img;
	if (!loadImage(file, img) || !_pano.surf.getPixels())
		return;
	for (int y = 0; y < img.surf.h; y++) {
		int dy = row + y;
		if (dy < 0 || dy >= _pano.surf.h)
			continue;
		const byte *src = (const byte *)img.surf.getBasePtr(0, y);
		byte *dst = (byte *)_pano.surf.getBasePtr(0, dy);
		for (int x = 0; x < img.surf.w; x++) {
			if ((int)src[x] == img.keyColor)
				continue;
			int dx = (col + x) % _pano.surf.w;
			if (dx < 0)
				dx += _pano.surf.w;
			dst[dx] = src[x];
		}
	}
}

// bd_win 0x40b830: looking around is a "virtual joystick". Holding the left
// button down in the view (away from a hotspot) and moving away from the
// point where it was pressed turns the view at (offset * "vjoy res" / 100)
// pixels a frame, res 20 for panoramas and 5 ("slide vjoy res") for the
// scrolling stills; the cursor shows the direction (mouse15..22). With the
// script's "drag" setting the view follows the mouse instead (grab and
// drag). Edge scrolling is an optional extra (bd_edge_scroll).
void BlackDahliaEngine::startVjoy() {
	_vjoy = true;
	_vjoyStart = _vjoyLast = _mouse;
	_vjoyTime = g_system->getMillis();
}

void BlackDahliaEngine::spinPanorama(uint32 dt) {
	_vjoyCursor = -1;
	if (_vjoy && !(g_system->getEventManager()->getButtonState() & 1))
		_vjoy = false;
	const uint32 nowMs = g_system->getMillis();
	const double frames = _vjoy ? MIN<uint32>(nowMs - _vjoyTime, 200) / 33.0 : 0.0; // 30 frames a second assumed
	_vjoyTime = nowMs;
	double mx = 0, my = 0;
	if (_vjoy) {
		if (_dragLook) {
			mx = -(_mouse.x - _vjoyLast.x);
			my = -(_mouse.y - _vjoyLast.y);
		} else {
			const int res = _hasStill ? 5 : 20;
			mx = (_mouse.x - _vjoyStart.x) * res / 100.0 * frames;
			my = (_mouse.y - _vjoyStart.y) * res / 100.0 * frames;
		}
		_vjoyLast = _mouse;
	}
	if (_hasStill) {
		Common::Rect r = stillRegion();
		if (!_vjoy && _edgeScroll && r.contains(_mouse)) {
			const int edge = 40;
			if (_mouse.x < r.left + edge)
				mx = -(double)dt / 2;
			else if (_mouse.x >= r.right - edge)
				mx = (double)dt / 2;
			if (_mouse.y < r.top + edge)
				my = -(double)dt / 2;
			else if (_mouse.y >= r.bottom - edge)
				my = (double)dt / 2;
		}
		const Common::Point old = _view.scroll;
		_stillFrac.x += mx;
		_stillFrac.y += my;
		const int ix = (int)_stillFrac.x, iy = (int)_stillFrac.y;
		_stillFrac.x -= ix;
		_stillFrac.y -= iy;
		_view.scroll.x = CLIP<int>(_view.scroll.x + ix, 0, MAX(0, _still.surf.w - r.width()));
		_view.scroll.y = CLIP<int>(_view.scroll.y + iy, 0, MAX(0, _still.surf.h - r.height()));
		if (_vjoy)
			_vjoyCursor = vjoyCursor(_view.scroll.x != old.x, _view.scroll.y != old.y, mx, my);
		return;
	}
	if (!_view.hasPano || !_pano.surf.w)
		return;
	Common::Rect view(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
	if (!_vjoy && _edgeScroll && view.contains(_mouse)) {
		// bd.ini "spin edges": strips of spin edge width (50) at the sides and
		// spin edge height (45) at the top and bottom turn the view by spin
		// hres (25) / spin vres (15) pixels a frame (0x40988a defaults)
		const int edgeW = 50, edgeH = 45;
		const double hres = 25.0 / 33, vres = 15.0 / 33;
		if (_mouse.x < kViewX + edgeW)
			mx = -hres * dt;
		else if (_mouse.x >= kViewX + kViewWidth - edgeW)
			mx = hres * dt;
		if (_mouse.y < kViewY + edgeH)
			my = -vres * dt;
		else if (_mouse.y >= kViewY + kViewHeight - edgeH)
			my = vres * dt;
	}
	const double oldY = _view.panY;
	_view.panX += mx;
	_view.panY += my;
	while (_view.panX < 0)
		_view.panX += _pano.surf.w;
	while (_view.panX >= _pano.surf.w)
		_view.panX -= _pano.surf.w;
	double maxY = MAX(0, _pano.surf.h - kViewHeight);
	_view.panY = CLIP<double>(_view.panY, 0, maxY);
	if (_vjoy)
		_vjoyCursor = vjoyCursor(mx != 0, _view.panY != oldY, mx, my);
}

// 0x40bb9f: the direction cursor for a turn (15/16 left/right, 17/18
// up/down, 19..22 diagonals)
int BlackDahliaEngine::vjoyCursor(bool movedX, bool movedY, double mx, double my) const {
	if (movedX) {
		if (mx > 0)
			return movedY ? (my > 0 ? 22 : 21) : 16;
		return movedY ? (my > 0 ? 20 : 19) : 15;
	}
	if (movedY)
		return my > 0 ? 18 : 17;
	return -1;
}

void BlackDahliaEngine::renderView() {
	if (!_view.hasPano || !_pano.surf.getPixels())
		return;
	const int W = _pano.surf.w, H = _pano.surf.h;
	const double R = W / (2.0 * M_PI);
	if (!_soundPos.empty())
		updateSoundPositions();
	const double f = _camZ;
	uint32 map[256];
	for (int i = 0; i < 256; i++)
		map[i] = _format.RGBToColor(MIN(255, _pano.pal[i * 3] * _brightness / 100), MIN(255, _pano.pal[i * 3 + 1] * _brightness / 100),
		                            MIN(255, _pano.pal[i * 3 + 2] * _brightness / 100));
	const double cy = _view.panY + kViewHeight / 2.0;
	// light map centred on the pointer, each map pixel covering 2x2 screen
	// pixels; map colours pick a shade-table row, the key colour leaves the
	// scene untouched and everything outside the map gets row 31
	const PalImage *light = nullptr;
	int lx = 0, ly = 0;
	if (_lightTable.size() == 32 * 256 && !_lightFrames.empty()) {
		const uint32 now = g_system->getMillis();
		if (now - _lightTime >= 100) {
			_lightTime = now;
			_lightFrame = (_lightFrame + 1) % _lightFrames.size();
		}
		light = _lightFrames[_lightFrame % _lightFrames.size()];
		ly = CLIP<int>(_mouse.y - kViewY - light->surf.h, 0, MAX(0, kViewHeight - 2 * light->surf.h));
		lx = CLIP<int>(_mouse.x - kViewX - light->surf.w, 0, MAX(0, kViewWidth - 2 * light->surf.w));
	}
	for (int sx = 0; sx < kViewWidth; sx++) {
		double dx = sx - kViewWidth / 2.0 + 0.5;
		double theta = atan(dx / f);
		int srcX = (int)floor(_view.panX + theta * R);
		srcX %= W;
		if (srcX < 0)
			srcX += W;
		double scale = R / sqrt(dx * dx + f * f);
		for (int sy = 0; sy < kViewHeight; sy++) {
			int srcY = (int)(cy + (sy - kViewHeight / 2.0 + 0.5) * scale);
			srcY = CLIP(srcY, 0, H - 1);
			byte c = *(const byte *)_pano.surf.getBasePtr(srcX, srcY);
			if (light) {
				const int mx = (sx - lx) / 2, my = (sy - ly) / 2;
				int level = 31;
				if (sx >= lx && sy >= ly && mx < light->surf.w && my < light->surf.h) {
					level = *(const byte *)light->surf.getBasePtr(mx, my);
					if (level == light->keyColor)
						level = -1;
				}
				if (level >= 0)
					c = _lightTable[(level & 31) * 256 + c];
			}
			_screen.setPixel(kViewX + sx, kViewY + sy, map[c]);
		}
	}
	drawCompass();
}

void BlackDahliaEngine::drawCompass() {
	if (_compassScript.empty() || !_script || !_compassScript.equalsIgnoreCase(_script->name()) ||
		!_compassImg.surf.getPixels() || !_pano.surf.w)
		return;
	// heading: the panorama turned from the NEXTNODE spot, plus the heading
	// given there; the dial turns the other way so north stays north
	int heading = (int)floor((_view.panX - _compassRefX) * 360.0 / _pano.surf.w) + _compassRefHeading;
	heading %= 360;
	if (heading < 0)
		heading += 360;
	const double a = heading * M_PI / 180.0, ca = cos(a), sa = sin(a);
	const PalImage &img = _compassImg;
	const double icx = img.surf.w / 2.0, icy = img.surf.h / 2.0;
	const int cx = kScreenWidth - 46, cy = kScreenHeight - 46;
	const int r = (int)ceil(sqrt(icx * icx + icy * icy));
	for (int y = -r; y <= r; y++) {
		const int py = cy + y;
		if (py < 0 || py >= kScreenHeight)
			continue;
		for (int x = -r; x <= r; x++) {
			const int px = cx + x;
			if (px < 0 || px >= kScreenWidth)
				continue;
			const double u = x + 0.5, v = -(y + 0.5);
			const int sx = (int)floor(icx + u * ca + v * sa);
			const int sy = (int)floor(icy - (-u * sa + v * ca));
			if (sx < 0 || sy < 0 || sx >= img.surf.w || sy >= img.surf.h)
				continue;
			const byte c = *(const byte *)img.surf.getBasePtr(sx, sy);
			if ((int)c == img.keyColor)
				continue;
			_screen.setPixel(px, py, _format.RGBToColor(img.pal[c * 3], img.pal[c * 3 + 1], img.pal[c * 3 + 2]));
		}
	}
}

bool BlackDahliaEngine::hitTest(const Common::Point &p, Common::Point &out) {
	if (_view.hasPano && _pano.surf.w) {
		Common::Rect view(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
		if (!view.contains(p))
			return false;
		const int W = _pano.surf.w;
		const double R = W / (2.0 * M_PI);
		const double f = _camZ;
		double dx = p.x - kViewX - kViewWidth / 2.0 + 0.5;
		double dy = p.y - kViewY - kViewHeight / 2.0 + 0.5;
		double theta = atan(dx / f);
		int px = (int)floor(_view.panX + theta * R) % W;
		if (px < 0)
			px += W;
		double scale = R / sqrt(dx * dx + f * f);
		int py = (int)(_view.panY + kViewHeight / 2.0 + dy * scale);
		out = Common::Point(px, py);
		return true;
	}
	Common::Point o = sceneOrigin();
	out = Common::Point(p.x - o.x, p.y - o.y);
	return true;
}

void BlackDahliaEngine::panoToScreen(int px, int py, int &sx, int &sy) {
	sx = px;
	sy = py;
}

// ---------------------------------------------------------------------------

void BlackDahliaEngine::drawTextBox(const Common::String &text, const Common::Rect &area, bool box, bool outline) {
	if (text.empty() || !_font)
		return;
	Common::Array<Common::String> lines;
	_font->wordWrapText(text, area.width() - 8, lines);
	int lh = _font->getFontHeight() + 2;
	int maxLines = MAX(1, (area.height() - 4) / lh);
	if ((int)lines.size() > maxLines)
		lines.resize(maxLines);
	int total = lines.size() * lh;
	int y = area.top + (area.height() - total) / 2;
	if (box) {
		Common::Rect r(area.left, y - 3, area.right, y + total + 3);
		r.clip(Common::Rect(kScreenWidth, kScreenHeight));
		_screen.fillRect(r, _format.RGBToColor(16, 12, 8));
		_screen.frameRect(r, _format.RGBToColor(120, 100, 70));
	}
	// Subtitle/status style: palette entry 0xf8 of the interface palette.
	uint32 col = _format.RGBToColor(189, 173, 156);
	// The hover text sits above the view; a full-screen still (a case file,
	// a letter) runs under it, so it gets a dark outline to stay readable
	// on a light page. On the black border it looks the same as before.
	if (outline) {
		const uint32 dark = _format.RGBToColor(0, 0, 0);
		for (uint i = 0; i < lines.size(); i++)
			for (int dy = -1; dy <= 1; dy++)
				for (int dx = -1; dx <= 1; dx++)
					if (dx || dy)
						_font->drawString(&_screen, lines[i], area.left + 4 + dx, y + i * lh + dy, area.width() - 8, dark, Graphics::kTextAlignCenter);
	}
	for (uint i = 0; i < lines.size(); i++)
		_font->drawString(&_screen, lines[i], area.left + 4, y + i * lh, area.width() - 8, col, Graphics::kTextAlignCenter);
}

void BlackDahliaEngine::renderFrame() {
	_screen.clear(_format.RGBToColor(0, 0, 0));
	if (_hasStill && _view.hasCloseup) {
		Common::Rect r = stillRegion();
		Graphics::ManagedSurface tmp(r.width(), r.height(), _format);
		tmp.clear(_format.RGBToColor(0, 0, 0));
		blitPal(tmp, _still, -_view.scroll.x + MAX(0, (r.width() - _still.surf.w) / 2), -_view.scroll.y + MAX(0, (r.height() - _still.surf.h) / 2));
		_view.closeup.blitFrom(tmp, Common::Point(r.left, r.top));
	}
	if (_inInventory && _invBg.surf.getPixels()) {
		blitPal(_screen, _invBg, 0, 0);
		if (_view.hasCloseup)
			_screen.blitFrom(_view.closeup, Common::Rect(0, 0, 500, 452), Common::Point(0, 0));
		// item list
		Common::Array<int> items = heldItems();
		uint32 col = _format.RGBToColor(20, 16, 10);
		uint32 sel = _format.RGBToColor(140, 20, 20);
		for (uint i = 0; i < items.size(); i++) {
			int y = 24 + i * 16;
			if (y > 370)
				break;
			_font->drawString(&_screen, gameText(199 + items[i]), 506, y, 128, items[i] == _invCurrent ? sel : col);
		}
	} else if (_view.hasPano) {
		renderView();
	} else if (_view.hasCloseup) {
		_screen.blitFrom(_view.closeup);
	}
	if (_showHotspots) {
		// outline the active hotspots (Tab)
		uint32 col = _format.RGBToColor(255, 200, 0);
		Common::Array<int> prevRow(kScreenWidth / 2 + 1, -1);
		for (int y = 0; y < kScreenHeight; y += 2) {
			int left = -1;
			for (int x = 0; x < kScreenWidth; x += 2) {
				int e = elementAt(Common::Point(x, y));
				if ((e != left || e != prevRow[x / 2]) && (e >= 0 || left >= 0 || prevRow[x / 2] >= 0))
					_screen.fillRect(Common::Rect(x, y, x + 2, y + 2), col);
				left = e;
				prevRow[x / 2] = e;
			}
		}
	}
	if (_hudUsed && !_inInventory) {
		for (int y = 0; y < kScreenHeight; y++)
			for (int x = 0; x < kScreenWidth; x++)
				if (_hudMask[y * kScreenWidth + x])
					_screen.setPixel(x, y, _hud.getPixel(x, y));
	}
	if (!_statusText.empty())
		drawTextBox(_statusText, Common::Rect(kViewX, 2, kViewX + kViewWidth, kViewY - 2), false, true);
	updateCursor(false);
	updateScreen();
}

void BlackDahliaEngine::updateScreen() {
	g_system->copyRectToScreen(_screen.getPixels(), _screen.pitch, 0, 0, kScreenWidth, kScreenHeight);
	g_system->updateScreen();
}

void BlackDahliaEngine::clearCustomCursor() {
	for (uint i = 0; i < _customCursor.size(); i++)
		delete _customCursor[i];
	_customCursor.clear();
}

void BlackDahliaEngine::setCustomCursor(Common::Array<PalImage *> &frames) {
	clearCustomCursor();
	_customCursor = frames;
	frames.clear();
	_curCursor = -2;
	_cursorFrames = _customCursor.size();
	_cursorFrame = 0;
	_cursorTime = 0;
	updateCursor(true);
}

bool BlackDahliaEngine::loadLightTable(const Common::String &name) {
	_lightTable.clear();
	Common::SeekableReadStream *s = openFile(name);
	if (!s)
		return false;
	_lightTable.resize(32 * 256);
	const bool ok = s->read(&_lightTable[0], 32 * 256) == 32 * 256;
	delete s;
	if (!ok)
		_lightTable.clear();
	return ok;
}

void BlackDahliaEngine::clearLightMap() {
	for (uint i = 0; i < _lightFrames.size(); i++)
		delete _lightFrames[i];
	_lightFrames.clear();
	_lightFrame = 0;
}

bool BlackDahliaEngine::loadLightMap(const Common::String &name, bool smacker) {
	clearLightMap();
	if (_lightTable.empty())
		return false;
	if (!smacker) {
		// numbered frames: flite0.bbm, flite1.bbm...
		for (int i = 0; i < 100; i++) {
			const Common::String file = Common::String::format("%s%d.bbm", name.c_str(), i);
			if (!_files.contains(file))
				break;
			PalImage *img = new PalImage();
			if (!loadImage(file, *img)) {
				delete img;
				break;
			}
			_lightFrames.push_back(img);
		}
	} else {
		Common::SeekableReadStream *s = openFile(name);
		Video::SmackerDecoder smk;
		if (s && smk.loadStream(s)) {
			smk.start();
			while (!smk.endOfVideo()) {
				const Graphics::Surface *f = smk.decodeNextFrame();
				if (!f)
					break;
				PalImage *img = new PalImage();
				img->surf.copyFrom(*f);
				img->keyColor = 255;
				_lightFrames.push_back(img);
			}
		}
	}
	_lightTime = g_system->getMillis();
	return !_lightFrames.empty();
}

void BlackDahliaEngine::setCursor(int num) {
	if (num == _curCursor)
		return;
	clearCustomCursor();
	const Common::String file = _cursorOverride.contains(num) ? _cursorOverride[num] : Common::String::format("mouse%d.bbm", num);
	if (!loadImage(file, _cursorImg)) {
		if (num != 0)
			setCursor(0);
		return;
	}
	_curCursor = num;
	// Animated cursors are horizontal strips of 15 frames.
	_cursorFrames = (_cursorImg.surf.w >= _cursorImg.surf.h * 3) ? 15 : 1;
	_cursorFrame = 0;
	_cursorTime = 0;
	updateCursor(true);
}

void BlackDahliaEngine::updateCursor(bool force) {
	if (_curCursor == -2 && !_customCursor.empty()) {
		uint32 t = g_system->getMillis();
		if (!force) {
			if (_cursorFrames <= 1 || t - _cursorTime < 70)
				return;
			_cursorFrame = (_cursorFrame + 1) % _cursorFrames;
		}
		_cursorTime = t;
		const PalImage &f = *_customCursor[_cursorFrame];
		Graphics::ManagedSurface cur(f.surf.w, f.surf.h, _format);
		uint32 key = _format.RGBToColor(255, 0, 255);
		cur.clear(key);
		blitPal(cur, f, 0, 0);
		CursorMan.replaceCursor(cur.rawSurface(), f.surf.w / 2, f.surf.h / 2, key);
		CursorMan.showMouse(!_cursorHidden);
		return;
	}
	if (_curCursor < 0 || !_cursorImg.surf.getPixels())
		return;
	uint32 now = g_system->getMillis();
	if (!force) {
		if (_cursorFrames <= 1 || now - _cursorTime < 70)
			return;
		_cursorFrame = (_cursorFrame + 1) % _cursorFrames;
	}
	_cursorTime = now;
	int fw = _cursorImg.surf.w / _cursorFrames;
	int h = _cursorImg.surf.h;
	Graphics::ManagedSurface cur(fw, h, _format);
	uint32 key = _format.RGBToColor(255, 0, 255);
	cur.clear(key);
	PalImage tmp;
	tmp.surf.copyFrom(_cursorImg.surf.getSubArea(Common::Rect(_cursorFrame * fw, 0, (_cursorFrame + 1) * fw, h)));
	memcpy(tmp.pal, _cursorImg.pal, 768);
	tmp.keyColor = _cursorImg.keyColor;
	blitPal(cur, tmp, 0, 0);
	int hx, hy;
	if (_curCursor == 0) {
		hx = hy = 0;
	} else if (_cursorFrames == 1 && _cursorImg.grab.x < fw && _cursorImg.grab.y < h) {
		hx = _cursorImg.grab.x;
		hy = _cursorImg.grab.y;
	} else {
		hx = fw / 2;
		hy = h / 2;
	}
	CursorMan.replaceCursor(cur.rawSurface(), hx, hy, key);
	CursorMan.showMouse(!_cursorHidden);
}

// op34 (bd_win 0x41a132 -> 0x44a3c0 / 0x44a360): palette fade over 'steps'
// vertical retraces; 0 cuts at once. A fade-out leaves the screen black until
// the next scene, image or refresh sets the palette again.
void BlackDahliaEngine::fadeScreen(bool in, int steps) {
	Graphics::ManagedSurface src;
	if (in)
		renderFrame();
	src.copyFrom(_screen);
	const int n = MAX(steps, 0);
	for (int step = 1; step <= n && !shouldStop(); step++) {
		uint32 t0 = g_system->getMillis();
		int level = in ? step * 256 / (n + 1) : (n + 1 - step) * 256 / (n + 1);
		for (int y = 0; y < _screen.h; y++) {
			for (int x = 0; x < _screen.w; x++) {
				uint8 r, g, b;
				_format.colorToRGB(src.getPixel(x, y), r, g, b);
				_screen.setPixel(x, y, _format.RGBToColor(r * level >> 8, g * level >> 8, b * level >> 8));
			}
		}
		updateScreen();
		pollEvents();
		uint32 dt = g_system->getMillis() - t0;
		if (dt < 1000 / 70)
			g_system->delayMillis(1000 / 70 - dt);
	}
	if (in) {
		_screen.copyFrom(src);
	} else {
		_screen.clear(_format.RGBToColor(0, 0, 0));
	}
	updateScreen();
}

// ---------------------------------------------------------------------------
// Simple UI (dialogue menus, text entry, messages). The original draws these
// with its own fonts; here the ScummVM GUI font is used in the same places.

int BlackDahliaEngine::showMenu(const Common::StringArray &choices, const Common::String &title, bool allowCancel, const Common::String &cancelText) {
	Common::StringArray items = choices;
	if (allowCancel)
		items.push_back(cancelText);
	int lh = _font->getFontHeight() + 6;
	int top = kViewY + kViewHeight + 4;
	if (top + (int)items.size() * lh > kScreenHeight - 2)
		top = MAX(2, kScreenHeight - 2 - (int)items.size() * lh);
	Common::Rect area(kViewX, top - 4, kViewX + kViewWidth, top + items.size() * lh + 2);
	setCursor(0);
	_statusText.clear();
	while (!shouldStop()) {
		renderFrame();
		_screen.fillRect(area, _format.RGBToColor(16, 12, 8));
		_screen.frameRect(area, _format.RGBToColor(120, 100, 70));
		int hover = -1;
		for (uint i = 0; i < items.size(); i++) {
			Common::Rect r(area.left + 4, top + i * lh, area.right - 4, top + (i + 1) * lh);
			bool h = r.contains(_mouse);
			if (h)
				hover = i;
			_font->drawString(&_screen, items[i], r.left + 6, r.top + 3, r.width() - 12,
				h ? _format.RGBToColor(255, 255, 255) : _format.RGBToColor(189, 173, 156));
		}
		updateScreen();
		_ctlMenu = choices;
		_ctlButtons.clear();
		for (uint i = 0; i < items.size(); i++) {
			CtlButton b;
			b.name = Common::String::format("menu%u:%s", i, items[i].c_str());
			b.rect = Common::Rect(area.left + 4, top + i * lh, area.right - 4, top + (i + 1) * lh);
			b.live = true;
			_ctlButtons.push_back(b);
		}
		_ctlIdle = true;
		bool menuEv = pollEvents();
		_ctlIdle = false;
		_ctlMenu.clear();
		_ctlButtons.clear();
		if (menuEv) {
			if (_clicked && hover >= 0)
				return (allowCancel && hover == (int)choices.size()) ? -1 : hover;
			if (_rightClicked && allowCancel)
				return -1;
			if (_keyPressed && _lastKey >= '1' && _lastKey < '1' + (int)choices.size())
				return _lastKey - '1';
		}
		g_system->delayMillis(10);
	}
	return -1;
}

Common::String BlackDahliaEngine::textEntry(const Common::String &prompt) {
	Common::String text;
	Common::Rect area(kViewX + 100, kViewY + kViewHeight / 2 - 30, kViewX + kViewWidth - 100, kViewY + kViewHeight / 2 + 30);
	while (!shouldStop()) {
		renderFrame();
		_screen.fillRect(area, _format.RGBToColor(16, 12, 8));
		_screen.frameRect(area, _format.RGBToColor(120, 100, 70));
		_font->drawString(&_screen, prompt, area.left, area.top + 6, area.width(), _format.RGBToColor(210, 200, 175), Graphics::kTextAlignCenter);
		_font->drawString(&_screen, text + "_", area.left, area.top + 32, area.width(), _format.RGBToColor(255, 230, 140), Graphics::kTextAlignCenter);
		updateScreen();
		Common::Event ev;
		_ctlText = true;
		pollCtl();
		_ctlText = false;
		while (g_system->getEventManager()->pollEvent(ev)) {
			if (ev.type == Common::EVENT_MOUSEMOVE)
				_mouse = ev.mouse;
			else if (ev.type == Common::EVENT_KEYDOWN) {
				if (ev.kbd.keycode == Common::KEYCODE_RETURN || ev.kbd.keycode == Common::KEYCODE_KP_ENTER)
					return text;
				if (ev.kbd.keycode == Common::KEYCODE_ESCAPE)
					return Common::String();
				if (ev.kbd.keycode == Common::KEYCODE_BACKSPACE) {
					if (!text.empty())
						text.deleteLastChar();
				} else if (ev.kbd.ascii >= 32 && ev.kbd.ascii < 127 && text.size() < 40) {
					text += (char)ev.kbd.ascii;
				}
			}
		}
		g_system->delayMillis(10);
	}
	return text;
}

// ---------------------------------------------------------------------------
// Dialog windows in the original interface style (bd_win 0x403161 loads
// INTERFAC\DBMENU0..16.BBM for its window toolkit, 0x44aa30 opens a text
// window with it): a 16-pixel tiled frame with a darker title bar (tiles
// 0-2), body (3-5) and bottom row (6-8), scroll arrows (9/10, pressed 11/12)
// over a dotted track (14) and a close box (15, pressed 16). The width and
// the number of text lines come from the caller, as in the original
// (help: 400 wide, 10 lines; messages: 300 wide, 5 lines).

bool BlackDahliaEngine::loadDbTiles() {
	if (_dbTilesLoaded)
		return _dbTilesOk;
	_dbTilesLoaded = true;
	_dbTilesOk = true;
	for (int i = 0; i < 17; i++)
		if (!loadImage(Common::String::format("dbmenu%d.bbm", i), _dbTile[i]))
			_dbTilesOk = false;
	return _dbTilesOk;
}

void BlackDahliaEngine::drawDbWindow(const Common::Rect &r) {
	if (!loadDbTiles()) {
		_screen.fillRect(r, _format.RGBToColor(140, 132, 107));
		_screen.frameRect(r, _format.RGBToColor(49, 41, 24));
		return;
	}
	const int T = 16;
	Graphics::ManagedSurface win(r.width(), r.height(), _format);
	for (int row = 0; row < 3; row++) {
		int y0, y1;
		if (row == 0) {
			y0 = 0;
			y1 = T;
		} else if (row == 1) {
			y0 = T;
			y1 = r.height() - T;
		} else {
			y0 = r.height() - T;
			y1 = r.height();
		}
		for (int y = y0; y < y1; y += T) {
			int ty = (row == 1) ? MIN(y, y1 - T) : y0;
			for (int x = 0; x < r.width(); x += T) {
				int col = (x == 0) ? 0 : (x + T >= r.width() ? 2 : 1);
				int tx = (col == 2) ? r.width() - T : x;
				blitPal(win, _dbTile[row * 3 + col], tx, ty);
			}
			if (row != 1)
				break;
		}
	}
	_screen.blitFrom(win, Common::Point(r.left, r.top));
}

void BlackDahliaEngine::showTextWindow(const Common::String &title, const Common::String &body, int width, int maxLines) {
	Common::String text;
	for (uint i = 0; i < body.size(); i++)
		if (body[i] != '\r')
			text += body[i];
	Common::Array<Common::String> lines;
	{
		Common::String para;
		for (uint i = 0; i <= text.size(); i++) {
			if (i == text.size() || text[i] == '\n') {
				if (para.empty()) {
					lines.push_back(Common::String());
				} else {
					Common::Array<Common::String> w;
					_font->wordWrapText(para, width, w);
					for (uint k = 0; k < w.size(); k++)
						lines.push_back(w[k]);
				}
				para.clear();
			} else {
				para += text[i];
			}
		}
		while (!lines.empty() && lines.back().empty())
			lines.pop_back();
	}
	const int lh = _font->getFontHeight() + 2;
	const int visible = MAX(1, MIN<int>(maxLines, lines.size()));
	const bool scroll = (int)lines.size() > visible;
	const int arrowW = 13;
	const int w = width + 16 + (scroll ? arrowW + 4 : 0);
	const int h = 16 + 6 + visible * lh + 8;
	const Common::Rect r((kScreenWidth - w) / 2, (kScreenHeight - h) / 2, (kScreenWidth + w) / 2, (kScreenHeight - h) / 2 + h);
	const Common::Rect closeR(r.right - 15, r.top + 3, r.right - 4, r.top + 14);
	const Common::Rect upR(r.right - 6 - arrowW, r.top + 19, r.right - 6, r.top + 19 + arrowW);
	const Common::Rect downR(r.right - 6 - arrowW, r.bottom - 8 - arrowW, r.right - 6, r.bottom - 8);
	const uint32 titleCol = _format.RGBToColor(189, 173, 156);
	const uint32 ink = _format.RGBToColor(0, 0, 0);
	int first = 0;
	const int maxFirst = MAX<int>(0, lines.size() - visible);
	setCursor(0);
	_statusText.clear();
	while (!shouldStop()) {
		renderFrame();
		drawDbWindow(r);
		if (!title.empty())
			_font->drawString(&_screen, title, r.left + 6, r.top + 4, r.width() - 26, titleCol);
		const bool overClose = closeR.contains(_mouse) && g_system->getEventManager()->getButtonState() & 1;
		if (_dbTilesOk)
			blitPal(_screen, _dbTile[overClose ? 16 : 15], closeR.left, closeR.top);
		if (scroll && _dbTilesOk) {
			for (int y = upR.bottom; y < downR.top; y += _dbTile[14].surf.h)
				blitPal(_screen, _dbTile[14], upR.left, MIN<int>(y, downR.top - _dbTile[14].surf.h));
			blitPal(_screen, _dbTile[first > 0 ? 9 : 11], upR.left, upR.top);
			blitPal(_screen, _dbTile[first < maxFirst ? 10 : 12], downR.left, downR.top);
		}
		for (int i = 0; i < visible && first + i < (int)lines.size(); i++)
			_font->drawString(&_screen, lines[first + i], r.left + 8, r.top + 16 + 6 + i * lh, width, ink);
		updateScreen();
		Common::Event ev;
		bool done = false;
		pollCtl();
		while (g_system->getEventManager()->pollEvent(ev)) {
			switch (ev.type) {
			case Common::EVENT_MOUSEMOVE:
				_mouse = ev.mouse;
				updateCursor(false);
				break;
			case Common::EVENT_WHEELUP:
				first = MAX(0, first - 1);
				break;
			case Common::EVENT_WHEELDOWN:
				first = MIN(maxFirst, first + 1);
				break;
			case Common::EVENT_LBUTTONDOWN:
				_mouse = ev.mouse;
				if (scroll && upR.contains(_mouse))
					first = MAX(0, first - 1);
				else if (scroll && downR.contains(_mouse))
					first = MIN(maxFirst, first + 1);
				else if (closeR.contains(_mouse) || !r.contains(_mouse))
					done = true;
				else if (!scroll || first >= maxFirst)
					done = true;
				else
					first = MIN(maxFirst, first + visible);
				break;
			case Common::EVENT_RBUTTONDOWN:
				done = true;
				break;
			case Common::EVENT_KEYDOWN:
				if (ev.kbd.keycode == Common::KEYCODE_UP)
					first = MAX(0, first - 1);
				else if (ev.kbd.keycode == Common::KEYCODE_DOWN)
					first = MIN(maxFirst, first + 1);
				else if (ev.kbd.keycode == Common::KEYCODE_PAGEUP)
					first = MAX(0, first - visible);
				else if (ev.kbd.keycode == Common::KEYCODE_PAGEDOWN)
					first = MIN(maxFirst, first + visible);
				else
					done = true;
				break;
			default:
				break;
			}
		}
		if (done)
			break;
		g_system->delayMillis(10);
	}
	renderFrame();
}

void BlackDahliaEngine::showMessage(const Common::String &text) {
	showTextWindow(Common::String(), text, 300, 5);
}

void BlackDahliaEngine::showHelp() {
	// bd_win 0x40222b: the help window for the topic the script set with
	// "help" (0x49656c, 400 = the general interface page): game text n is
	// the page, n - 1 its title
	const int n = _helpTopic > 0 ? _helpTopic : 400;
	showTextWindow(gameText(n - 1), gameText(n), 400, 10);
}

} // End of namespace BlackDahlia
