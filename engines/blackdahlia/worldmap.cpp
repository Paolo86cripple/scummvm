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

#include "common/system.h"
#include "video/smk_decoder.h"

#include "blackdahlia/blackdahlia.h"

namespace BlackDahlia {

/*
 * World maps (bd_win 0x41ae0c). The current map number comes from
 * DISKGEOG.DEF (num % 100) of the last script that has an entry there.
 * Maps 1-6, 8 and 9 are photo maps (0x41b09f); map 7 is the train blueprint
 * (0x41b95a), which the Blueprint inventory item (37) also opens.
 *
 * The table is the one at 0x496718 in bd_win.exe: per map a background, an
 * animation, a light table, then the location buttons (hover image whose
 * basename is the script to go to, row, column, the flag that opens it) and
 * the overlays drawn on the map once their flag is set. Coordinates are
 * relative to the 600x450 view at (20,15).
 */

namespace {

struct MapSpot {
	const char *name;
	int row, col, flag;
};

struct MapDef {
	const char *bg, *smk, *ltb;
	int mode;            // 0: the animation is a light-level map through the LTB; 2: drawn in place
	int smkRow, smkCol;
	int numButtons, numOverlays;
	MapSpot buttons[9];
	MapSpot overlays[4];
};

const MapDef kMaps[9] = {
	{ "wmap1a.pcx", "wmap1.smk", "wmap1.ltb", 0, 0, 0, 5, 3,
	  { { "c01a", 204, 180, 20 }, { "c02a", 216, 356, 21 }, { "c03a", 195, 0, 22 }, { "c05a", 92, 380, 23 }, { "c06a", 66, 178, 24 } },
	  { { "c03a1", 193, 0, 22 }, { "c05a1", 91, 378, 23 }, { "c06a1", 65, 178, 24 } } },
	{ "wmap1b.pcx", "wmap1.smk", "wmap1.ltb", 0, 0, 0, 6, 2,
	  { { "c02b", 218, 356, 25 }, { "c03b", 195, 0, 26 }, { "c06b", 66, 179, 27 }, { "c07b", 93, 381, 28 }, { "c08b", 52, 0, 29 }, { "c09b", 210, 181, 30 } },
	  { { "c07b1", 91, 378, 28 }, { "c08b1", 51, 0, 29 } } },
	{ "wmap2a.pcx", "wmap2.smk", "wmap2.ltb", 0, 0, 0, 6, 3,
	  { { "c12a", 89, 11, 31 }, { "c13a", 169, 271, 32 }, { "c15a", 253, 175, 33 }, { "c16a", 214, 5, 34 }, { "c17a", 107, 149, 35 }, { "c26a", 225, 415, 38 } },
	  { { "c15a1", 253, 175, 33 }, { "c17a1", 108, 148, 35 }, { "c26a1", 226, 416, 38 } } },
	{ "wmap2b.pcx", "wmap2.smk", "wmap2.ltb", 0, 0, 0, 7, 4,
	  { { "c12b", 89, 11, 39 }, { "c15b", 253, 175, 40 }, { "c16b", 214, 5, 41 }, { "c21b", 107, 149, 42 }, { "c22b", 50, 319, 43 }, { "c24b", 225, 415, 44 }, { "c26b", 168, 271, 45 } },
	  { { "c15b1", 253, 175, 40 }, { "c21b1", 108, 148, 42 }, { "c22b1", 49, 318, 43 }, { "c24b1", 225, 416, 44 } } },
	{ "wmap3a.pcx", "wmap3.smk", "", 2, 0, 460, 7, 4,
	  { { "c29a", 101, 0, 49 }, { "c30a", 107, 221, 50 }, { "c31a", 12, 299, 51 }, { "c32a", 233, 20, 52 }, { "c33a", 28, 108, 53 }, { "c34a", 242, 394, 54 }, { "c40", 226, 139, 55 } },
	  { { "c31a1", 12, 299, 51 }, { "c33a1", 28, 108, 53 }, { "c34a1", 242, 394, 54 }, { "c40a1", 226, 139, 55 } } },
	{ "wmap3b.pcx", "wmap3.smk", "", 2, 0, 460, 4, 0,
	  { { "c30b", 107, 221, 56 }, { "c32b", 233, 20, 57 }, { "c34b", 242, 394, 58 }, { "c40", 226, 139, 59 } },
	  {} },
	{ "wmap5a.pcx", "", "", 0, 0, 0, 9, 0,
	  { { "t01", 86, 45, 77 }, { "t02", 274, 376, 78 }, { "t03", 273, 192, 79 }, { "t04a", 88, 190, 80 }, { "t04b", 86, 338, 81 }, { "t04c", 177, 45, 82 }, { "t04d", 178, 190, 83 }, { "t04e", 176, 338, 84 }, { "t04f", 274, 40, 85 } },
	  {} },
	{ "wmap5b.pcx", "wmap5b.smk", "", 2, 235, 0, 7, 4,
	  { { "l01", 230, 230, 60 }, { "l02", 249, 9, 61 }, { "l03", 0, 258, 62 }, { "l04", 19, 418, 63 }, { "l05", 174, 383, 64 }, { "l06", 63, 33, 65 }, { "l07", 152, 209, 66 } },
	  { { "l03A", 0, 258, 62 }, { "l04A", 19, 418, 63 }, { "l05A", 174, 383, 64 }, { "l07A", 152, 209, 66 } } },
	{ "wmap6a.pcx", "wmap6a.smk", "", 2, 152, 0, 7, 4,
	  { { "l08", 223, 189, 67 }, { "l09", 55, 84, 68 }, { "l14", 145, 419, 72 }, { "l15", 199, 310, 73 }, { "l16", 44, 264, 74 }, { "l17", 235, 9, 75 }, { "l18", 17, 414, 76 } },
	  { { "l15A", 199, 310, 73 }, { "l16A", 44, 264, 74 }, { "l17A", 235, 9, 75 }, { "l18A", 17, 414, 76 } } },
};

// 8-bit working image in the map's palette
struct Canvas {
	int w, h;
	Common::Array<byte> px;
	void create(int cw, int ch) { w = cw; h = ch; px.resize(cw * ch); }
	byte *row(int y) { return &px[y * w]; }
};

void drawKeyed(Canvas &dst, const PalImage &img, int x, int y) {
	for (int sy = 0; sy < img.surf.h; sy++) {
		int dy = y + sy;
		if (dy < 0 || dy >= dst.h)
			continue;
		const byte *src = (const byte *)img.surf.getBasePtr(0, sy);
		byte *d = dst.row(dy);
		for (int sx = 0; sx < img.surf.w; sx++) {
			int dx = x + sx;
			if (dx < 0 || dx >= dst.w || (int)src[sx] == img.keyColor)
				continue;
			d[dx] = src[sx];
		}
	}
}

} // End of anonymous namespace

int BlackDahliaEngine::geogNumber(const Common::String &script) {
	if (!_geogLoaded) {
		_geogLoaded = true;
		if (Common::SeekableReadStream *s = openFile("diskgeog.def")) {
			while (!s->eos()) {
				Common::String line = s->readLine();
				line.trim();
				if (line.empty() || line[0] == '#')
					continue;
				int num = atoi(line.c_str());
				int sp = line.findFirstOf(" \t");
				if (sp < 0)
					continue;
				Common::String name = line.substr(sp);
				name.trim();
				if (!_geog.contains(name))
					_geog[name] = num;
			}
			delete s;
		}
	}
	Common::String n = script;
	if (n.hasSuffixIgnoreCase(".aex"))
		n = Common::String(n.c_str(), n.size() - 4);
	return _geog.contains(n) ? _geog[n] : 0;
}

// saves from before the map number was stored: the map that has a button for
// the saved location
int BlackDahliaEngine::mapForScript(const Common::String &script) {
	Common::String n = script;
	if (n.hasSuffixIgnoreCase(".aex"))
		n = Common::String(n.c_str(), n.size() - 4);
	for (int m = 0; m < 9; m++)
		for (int i = 0; i < kMaps[m].numButtons; i++)
			if (n.equalsIgnoreCase(kMaps[m].buttons[i].name))
				return m + 1;
	return 0;
}

ExecResult BlackDahliaEngine::worldMap() {
	// flags 0x100 / 0x101: the map leads out of the dream (c30a / c30b)
	if (flag(0x100) || flag(0x101)) {
		_pendingScript = flag(0x100) ? "c30a.aex" : "c30b.aex";
		_pendingScene = "exit_dreams";
		return kExecLoad;
	}
	if (_mapNum >= 1 && _mapNum <= 9)
		return mapScreen(_mapNum, false);
	return kExecDone;
}

ExecResult BlackDahliaEngine::mapScreen(int num, bool inInventory) {
	const MapDef &m = kMaps[num - 1];
	const bool blueprint = num == 7;
	// photo maps fill the view at (20,15); the blueprint (500 wide) is centred
	// at (70,15), or drawn at the top left of the inventory's still area
	int ox = 20, oy = 15;
	if (blueprint)
		ox = inInventory ? 0 : 70, oy = inInventory ? 0 : 15;

	PalImage bgImg;
	if (!loadImage(m.bg, bgImg))
		return kExecDone;
	Canvas bg;
	bg.create(bgImg.surf.w, bgImg.surf.h);
	for (int y = 0; y < bg.h; y++)
		memcpy(bg.row(y), bgImg.surf.getBasePtr(0, y), bg.w);

	Common::Array<PalImage *> btn, ovl;
	for (int i = 0; i < m.numButtons; i++) {
		btn.push_back(new PalImage());
		loadImage(Common::String::format("%s.bbm", m.buttons[i].name), *btn[i]);
	}
	// overlays of opened locations are drawn onto the map once
	for (int i = 0; i < m.numOverlays; i++) {
		ovl.push_back(new PalImage());
		loadImage(Common::String::format("%s.bbm", m.overlays[i].name), *ovl[i]);
		if (flag(m.overlays[i].flag))
			drawKeyed(bg, *ovl[i], m.overlays[i].col, m.overlays[i].row);
	}
	Canvas clean = bg;

	// the blueprint's buttons are always live; a photo is live once its flag is set
	Common::Array<bool> live;
	for (int i = 0; i < m.numButtons; i++)
		live.push_back(blueprint || flag(m.buttons[i].flag));

	Common::Array<byte> ltb;
	if (m.mode == 0 && *m.ltb) {
		if (Common::SeekableReadStream *s = openFile(m.ltb)) {
			ltb.resize(8192);
			s->read(ltb.data(), 8192);
			delete s;
		}
	}
	Video::SmackerDecoder *anim = nullptr;
	if (*m.smk) {
		if (Common::SeekableReadStream *s = openFile(m.smk)) {
			anim = new Video::SmackerDecoder();
			if (anim->loadStream(s)) {
				anim->setVolume(0);
				anim->start();
			} else {
				delete anim;
				anim = nullptr;
			}
		}
	}

	ViewState saved;
	saved.hasPano = _view.hasPano;
	saved.hasCloseup = _view.hasCloseup;
	if (_view.hasCloseup)
		saved.closeup.copyFrom(_view.closeup);
	_view.hasPano = false;
	if (!inInventory) {
		_view.closeup.create(kScreenWidth, kScreenHeight, _format);
		_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	}
	_view.hasCloseup = true;
	_statusText.clear();
	setCursor(0);

	uint32 map[256];
	for (int i = 0; i < 256; i++)
		map[i] = _format.RGBToColor(bgImg.pal[i * 3], bgImg.pal[i * 3 + 1], bgImg.pal[i * 3 + 2]);

	Graphics::Surface frame;
	uint32 nextFrame = 0;
	int hover = -1;
	int choice = -1;
	ExecResult result = kExecDone;
	Canvas out;
	bool first = true;
	while (!shouldStop()) {
		uint32 now = g_system->getMillis();
		if (anim && now >= nextFrame) {
			if (anim->endOfVideo())
				anim->rewind();
			if (const Graphics::Surface *f = anim->decodeNextFrame())
				frame.copyFrom(*f);
			uint32 d = anim->getTimeToNextFrame();
			nextFrame = now + (d ? d : 70);
		}
		// hovering a live location shows its lit photo, with the overlays of
		// the other locations kept on top (0x40a354)
		int h = -1;
		for (int i = 0; i < m.numButtons; i++) {
			int x = ox + m.buttons[i].col, y = oy + m.buttons[i].row;
			if (live[i] && btn[i]->surf.w &&
			    Common::Rect(x, y, x + btn[i]->surf.w, y + btn[i]->surf.h).contains(_mouse))
				h = i;
		}
		if (h != hover) {
			bg = clean;
			if (h >= 0) {
				drawKeyed(bg, *btn[h], m.buttons[h].col, m.buttons[h].row);
				for (int i = 0; i < m.numOverlays; i++)
					if (flag(m.overlays[i].flag) && m.overlays[i].flag != m.buttons[h].flag)
						drawKeyed(bg, *ovl[i], m.overlays[i].col, m.overlays[i].row);
			}
			hover = h;
		}
		// compose: mode 2 draws the animation into the map, mode 0 uses its
		// pixels (at half resolution) as light levels through the LTB (0x4071e0)
		out = bg;
		if (frame.getPixels() && m.mode == 2) {
			for (int y = 0; y < frame.h; y++) {
				int dy = m.smkRow + y;
				if (dy < 0 || dy >= out.h)
					continue;
				const byte *src = (const byte *)frame.getBasePtr(0, y);
				for (int x = 0; x < frame.w; x++) {
					int dx = m.smkCol + x;
					if (dx >= 0 && dx < out.w)
						out.row(dy)[dx] = src[x];
				}
			}
		} else if (m.mode == 0 && ltb.size() == 8192) {
			for (int y = 0; y < out.h; y++) {
				byte *o = out.row(y);
				const byte *b = bg.row(y);
				int fy = y / 2;
				const byte *src = frame.getPixels() && fy < frame.h ? (const byte *)frame.getBasePtr(0, fy) : nullptr;
				for (int x = 0; x < out.w; x++) {
					// outside the animation: level 31; its key colour (31) leaves the map as is
					if (!src || x / 2 >= frame.w)
						o[x] = ltb[0x1f00 + b[x]];
					else if (src[x / 2] != 0x1f)
						o[x] = ltb[(src[x / 2] & 0x1f) * 256 + b[x]];
				}
			}
		}
		for (int y = 0; y < out.h; y++) {
			int dy = oy + y;
			if (dy < 0 || dy >= kScreenHeight)
				continue;
			const byte *o = out.row(y);
			for (int x = 0; x < out.w; x++) {
				int dx = ox + x;
				if (dx >= 0 && dx < kScreenWidth && (!inInventory || dx < 500))
					_view.closeup.setPixel(dx, dy, map[o[x]]);
			}
		}
		if (first && !inInventory)
			fadeScreen(true, 9);   // 0x44a360(0, 0x100, 9)
		else
			renderFrame();
		first = false;
		_ctlMap.clear();
		for (int i = 0; i < m.numButtons; i++) {
			int x = ox + m.buttons[i].col, y = oy + m.buttons[i].row;
			CtlButton b;
			b.name = m.buttons[i].name;
			b.rect = Common::Rect(x, y, x + btn[i]->surf.w, y + btn[i]->surf.h);
			b.live = live[i] && btn[i]->surf.w;
			_ctlMap.push_back(b);
		}
		_ctlIdle = true;
		bool mapEv = pollEvents();
		_ctlIdle = false;
		_ctlMap.clear();
		if (mapEv) {
			if (_restoring) {
				result = kExecLoad;
				break;
			}
			if (_clicked && hover >= 0) {
				choice = hover;
				break;
			}
			if (_clicked && inInventory && inventoryPanelClick() == kExecReturn)
				break;
			if (_rightClicked) {
				if (inInventory)
					_invClose = true;
				break;
			}
			if (_keyPressed && _lastKey == 27)
				break;
		}
		g_system->delayMillis(10);
	}
	if (!inInventory && !_restoring)
		fadeScreen(false, 9);      // 0x44a3c0(0, 0x100, 9)
	delete anim;
	frame.free();
	for (uint i = 0; i < btn.size(); i++)
		delete btn[i];
	for (uint i = 0; i < ovl.size(); i++)
		delete ovl[i];

	if (choice >= 0) {
		Common::String target = m.buttons[choice].name;
		Common::String cur = _scriptFile;
		if (cur.hasSuffixIgnoreCase(".aex"))
			cur = Common::String(cur.c_str(), cur.size() - 4);
		if (!target.equalsIgnoreCase(cur)) {
			debugC(1, kDebugScript, "World Map Jump (%s)", target.c_str());
			// bd_win 0x415d27: after a trip (-3) run wmap<cd>.aex, cd being
			// DISKGEOG num / 100 of the area being left (0x4a0560)
			if (int g = geogNumber(_scriptFile))
				if (g / 100 > 0)
					runExclusiveScript(Common::String::format("wmap%d.aex", g / 100));
			_pendingScript = target + ".aex";
			_pendingScene.clear();
			return kExecLoad;
		}
		// the current location: from the inventory this closes it (-8)
		if (inInventory)
			_invClose = true;
	}
	if (inInventory) {
		// the blueprint stays on screen under the item's (empty) scene
		for (int y = 0; y < clean.h && y < kScreenHeight; y++)
			for (int x = 0; x < clean.w && x < 500; x++)
				_view.closeup.setPixel(x, y, map[clean.row(y)[x]]);
		return result;
	}
	_view.hasPano = saved.hasPano;
	_view.hasCloseup = saved.hasCloseup;
	if (saved.hasCloseup)
		_view.closeup.copyFrom(saved.closeup);
	renderFrame();
	return result;
}

} // End of namespace BlackDahlia
