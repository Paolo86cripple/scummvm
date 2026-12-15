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
 * Items, the inventory drawer and the three bowls of the bottom bar.
 *
 * Legacy.exe keeps the carried items in a list at 0x4e324c (max 45) mirrored by
 * flags 0x34 + item; flag 0x2c is the item shown in the left bowl (-1: none).
 * Bottom bar (screen coordinates, from the BltFast calls in FUN_00417f20,
 * FUN_00417ef0 and FUN_00417d80):
 *   left bowl   (32,364)  136x95  graph 0xa2 + item, 0x21 empty
 *   centre bowl (248,364) 175x107 graph 0x27 + disguise (flag 0x2d)
 *   right bowl  (496,388) 103x71  graph 0x23, or 0x25 when flag 0x2f is set
 * Items in the drawer use the 64x48 icons at graph 0x75 + item, and 96x96
 * pictures at graph 0xfc + item while they hang on the cursor. White is
 * transparent in all the pop-up art.
 * A press on the left bowl that is let go at once opens the drawer; held for
 * 400 ms, or moved, it drags the item (FUN_00418440). An item dropped in the
 * view (FUN_004108c0 / FUN_00409770) runs the actions of the first hotspot
 * there with type -200 - item, or with type -299 if op 0x64 listed the item.
 */

#include "common/debug.h"
#include "common/algorithm.h"
#include "common/textconsole.h"
#include "common/system.h"
#include "graphics/cursorman.h"
#include "graphics/font.h"
#include "graphics/fontman.h"
#include "graphics/fonts/ttf.h"
#include "video/qt_decoder.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

enum {
	kGraphItemIcon = 0x75,
	kGraphItemBowl = 0xa2,
	kGraphItemBowlLit = 0xcf,
	kGraphEmptyBowl = 0x22,
	kGraphEmptyBowlLit = 0x21,
	kGraphDisguise = 0x27,
	kGraphDisguiseLit = 0x3c,
	kGraphDrawer = 28,
	kFlagNoDisguise = 0x2e,
	kFlagCapturedBase = 0x61,
	kGraphDisguiseIcon = 0x51,
	kGraphDisguisePanel = 0x66,
	kSoundDisguise = 0x41e,
	kGraphHighlight = 0x1d,       // 64x48, with a "?" corner
	kGraphHighlightPlain = 0x173, // 64x48, for the disguise picker
	kGraphDragImage = 0xfc,       // 96x96
	kGraphDragPair = 0x170,       // items 11 and 12 taken together
	kGraphAnalysis = 0x16d,
	kGraphTunnelMap = 0x13c,
	kGraphMapBoulder = 0x16e,
	kGraphMapArrow = 0x16f,
	kItemTunnelMap = 44,
	kDrawerCols = 7,
	kDrawerMax = 21,
	kDrawerX = 98,
	kDrawerBottom = 344,
	kDrawerWidth = 463,
	kHoldMillis = 400,
	kLitGraphics = 0x10000        // brightened copies in _graphics
};

static const Common::Rect kItemBowl(32, 364, 32 + 136, 364 + 95);
static const Common::Rect kDisguiseBowl(248, 364, 248 + 175, 364 + 107);
static const uint32 kItemNames = 0x44e5a0;     // 45 pointers (FUN_00409890)
static const uint32 kAnalysisItems = 0x44e760; // {u16 segment, u16 era, name, text} (FUN_00409320)
static const uint32 kAnalysisEras = 0x44e718;  // {u16 era, u16, date, place}
static const int kAnalysisX = 98, kAnalysisY = 192;

static Common::Rect viewRect() {
	return Common::Rect(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
}

Graphics::Surface *JMP3Engine::graphic(int entry) {
	if (_graphics.contains(entry))
		return _graphics[entry];
	Graphics::Surface *s = loadGraphBMP(entry);
	_graphics[entry] = s;
	return s;
}

void JMP3Engine::freeGraphics() {
	for (auto &g : _graphics) {
		if (g._value) {
			g._value->free();
			delete g._value;
		}
	}
	_graphics.clear();
}

static void blit(Graphics::Surface &dst, const Graphics::Surface *src, const Common::Rect &r) {
	if (src)
		dst.copyRectToSurface(*src, r.left, r.top, Common::Rect(0, 0, MIN<int>(src->w, r.width()), MIN<int>(src->h, r.height())));
}

/** Copy with white transparent, clipped to the source. */
static void blitKeyed(Graphics::Surface &dst, const Graphics::Surface *src, int x, int y, Common::Rect from = Common::Rect()) {
	if (!src)
		return;
	if (from.isEmpty())
		from = Common::Rect(src->w, src->h);
	from.clip(Common::Rect(src->w, src->h));
	if (!from.isEmpty())
		dst.copyRectToSurfaceWithKey(*src, x, y, from, dst.format.RGBToColor(255, 255, 255));
}

/**
 * The original writes everything in Arial at 11 pixels (DAT_004ddd28, and its
 * italic twin DAT_004dde44). Liberation Sans has the same metrics.
 */
const Graphics::Font *JMP3Engine::uiFont(bool italic) {
	Graphics::Font *&f = _uiFonts[italic];
	if (!f && !_uiFontTried[italic]) {
		_uiFontTried[italic] = true;
#ifdef USE_FREETYPE2
		f = Graphics::loadTTFFontFromArchive(italic ? "LiberationSans-Italic.ttf" : "LiberationSans-Regular.ttf", 11,
		                                     Graphics::kTTFSizeModeCharacter, 0, 0, Graphics::kTTFRenderModeMonochrome);
#endif
		debug("jmp3: %s font %s", italic ? "italic" : "interface", f ? "loaded" : "missing (fonts.dat)");
	}
	return f ? f : FontMan.getFontByUsage(Graphics::FontManager::kGUIFont);
}

void JMP3Engine::freeFonts() {
	for (Graphics::Font *&f : _uiFonts) {
		delete f;
		f = nullptr;
	}
}

/** Text with the black outline of FUN_00402510 and FUN_00408a60. */
void JMP3Engine::outlinedText(const Common::String &text, int x, int y, uint32 color, bool italic) {
	const Graphics::Font *font = uiFont(italic);
	const uint32 black = _format.RGBToColor(0, 0, 0);
	for (int dx = -2; dx <= 2; dx++)
		for (int dy = -1; dy <= 1; dy++)
			if (dx || dy)
				font->drawString(&_screen, text, x + dx, y + dy, kScreenWidth, black);
	font->drawString(&_screen, text, x, y, kScreenWidth, color);
}

/** FUN_004115d0, FUN_00419b20: a name under the pop-up, centred as if each letter were 6 pixels wide. */
void JMP3Engine::popupName(const Common::String &text) {
	uiFont()->drawString(&_screen, text, 330 - (int)text.size() * 6 / 2, kDrawerBottom, kScreenWidth, _format.RGBToColor(255, 255, 255));
}

int16 JMP3Engine::selectedItem() const {
	int8 sel = _flags[kFlagSelectedItem];
	if (sel < 0 || Common::find(_items.begin(), _items.end(), (int16)sel) == _items.end())
		return -1;
	return sel;
}

void JMP3Engine::selectItem(int16 item) {
	flag(kFlagSelectedItem) = (int8)item;
	_dirty = true;
}

void JMP3Engine::drawBars() {
	drawTimePanel();
	// FUN_00417f20, FUN_00417ef0: lit while the mouse is over them.
	const int16 item = _itemDrag ? -1 : selectedItem();
	const bool live = !_inWalk || _menu;
	const bool itemLit = kItemBowl.contains(_mouse) && live;
	const bool bowlLit = _disguiseOpen || (kDisguiseBowl.contains(_mouse) && live);
	const int look = CLIP<int>(flag(kFlagDisguise), 0, 20);
	if (item < 0)
		blit(_screen, graphic(itemLit ? kGraphEmptyBowlLit : kGraphEmptyBowl), kItemBowl);
	else
		blit(_screen, graphic((itemLit ? kGraphItemBowlLit : kGraphItemBowl) + item), kItemBowl);
	blit(_screen, graphic((bowlLit ? kGraphDisguiseLit : kGraphDisguise) + look), kDisguiseBowl);
	drawArthur();
	if (_drawerOpen)
		drawDrawer();
	if (_disguiseOpen)
		drawDisguises();
	if (_menu)
		drawMenu();
	if (_mapOpen)
		drawTunnelMap();
	if (_analysing >= 0)
		drawAnalysis();
}

/*
 * The disguise picker (FUN_004182d0, FUN_00419c20, FUN_00410b30): a click on
 * the centre bowl opens it unless flag 0x2e is set. Slot 0 is Gage himself;
 * the others are the looks captured in this world (flags 0x61 + disguise, in
 * the per-world ranges at 0x45cdf8 / 0x45ce00). Up to five slots show one
 * row of graph 0x66 at y 293; more show both rows from y 243, slots 5-9 on top.
 */
static const int16 kCapturedFirst[4] = { 98, 106, 112, 117 };
static const int16 kCapturedLast[4] = { 105, 111, 116, 117 };
static const int kPickerX = 170, kPickerBottom = 344;
static const uint32 kDisguiseNames = 0x44e668; // 21 pointers (FUN_004098d0)

Common::Array<int16> JMP3Engine::disguiseSlots() const {
	Common::Array<int16> slots;
	slots.push_back(0);
	int w = (_worldId - 1) % 10;
	if (_worldId == 2 || _worldId == 3)
		w = 3;
	if (w < 0 || w > 3)
		return slots;
	for (int f = kCapturedFirst[w]; f <= kCapturedLast[w] && slots.size() < 10; f++)
		if (_flags[f] == 1)
			slots.push_back(f - kFlagCapturedBase);
	return slots;
}

Common::Point JMP3Engine::disguiseSlotPos(int slot) const {
	return Common::Point((slot % 5) * 66 + 172, ((9 - slot) / 5) * 50 + 246);
}

int JMP3Engine::disguiseSlotAt(Common::Point p) const {
	const uint n = disguiseSlots().size();
	const int top = n < 6 ? 293 : 243;
	if (p.y <= top || p.y >= kPickerBottom || p.x <= kPickerX || p.x >= kPickerX + 5 * 66)
		return -1;
	int i = ((p.y - top - 1) / 50) * 5 + (p.x - kPickerX) / 66;
	if (n > 5)
		i = (i + 5) % 10; // DAT_0045ceb0: the top row holds slots 5-9
	return i < (int)n ? i : -1;
}

void JMP3Engine::drawDisguises() {
	const Common::Array<int16> slots = disguiseSlots();
	const Graphics::Surface *panel = graphic(kGraphDisguisePanel);
	if (panel) {
		const int h = slots.size() < 6 ? 51 : MIN<int>(101, panel->h);
		blitKeyed(_screen, panel, kPickerX, kPickerBottom - h, Common::Rect(0, 0, MIN<int>(panel->w, 331), h));
	}
	for (uint i = 0; i < slots.size(); i++) {
		const Common::Point at = disguiseSlotPos(i);
		blitKeyed(_screen, graphic(kGraphDisguiseIcon + slots[i]), at.x, at.y);
	}
	// The frame is around the hovered look, else the one Gage wears.
	const int hover = disguiseSlotAt(_mouse);
	int framed = hover;
	for (uint i = 0; framed < 0 && i < slots.size(); i++)
		if (slots[i] == flag(kFlagDisguise))
			framed = i;
	if (framed >= 0)
		blitKeyed(_screen, graphic(kGraphHighlightPlain), disguiseSlotPos(framed).x, disguiseSlotPos(framed).y - 1);
	if (hover >= 0 && slots[hover] < 21)
		popupName(_exe.cstr(_exe.u32(kDisguiseNames + 4 * slots[hover])));
}

/*
 * FUN_00419ec0 runs FUN_00419f30 twice: the bowl fades to the lit picture of
 * the suit (graph 0x3c + disguise), then out of it to the new look. Here:
 * old -> old lit -> new lit -> new, a cross-fade of about a quarter second each.
 */
void JMP3Engine::morphDisguise(int16 from, int16 to) {
	if (_fastVideo)
		return;
	const Graphics::Surface *steps[4] = {
		graphic(kGraphDisguise + from), graphic(kGraphDisguiseLit + from),
		graphic(kGraphDisguiseLit + to), graphic(kGraphDisguise + to)
	};
	for (int st = 0; st < 3 && !shouldQuit(); st++)
		fadeBowl(steps[st], steps[st + 1]);
}

/*
 * FUN_00413070, after a capture (op 0x2b, sound 0x41d): input off, then
 * FUN_00419f30 three times, each a fade of the bowl. The bowl shows the new
 * look for a moment: the suit -> the captured look, lit -> the suit, lit ->
 * the suit.
 */
void JMP3Engine::flashDisguise(int16 captured) {
	if (_fastVideo)
		return;
	const int16 d = flag(kFlagDisguise);
	const Graphics::Surface *plain = graphic(kGraphDisguise + d), *lit = graphic(kGraphDisguiseLit + d);
	const Graphics::Surface *got = graphic(kGraphDisguiseLit + captured);
	debug("disguise: capture flash (look %d -> %d, %s)", d, captured, plain && lit && got ? "ok" : "no graphics");
	redraw();
	auto shot = [&](int n) {
		if (!_warpShot.empty()) // test hook, like the warp frames
			saveShot(Common::String::format("%s-flash%d.png", _warpShot.c_str(), n));
	};
	fadeBowl(plain, got);
	shot(1);
	g_system->delayMillis(300);
	fadeBowl(got, lit);
	shot(2);
	fadeBowl(lit, plain);
	shot(3);
	_dirty = true;
}

void JMP3Engine::fadeBowl(const Graphics::Surface *a, const Graphics::Surface *b) {
	if (!a || !b || a->format.bytesPerPixel != _format.bytesPerPixel || b->format.bytesPerPixel != _format.bytesPerPixel)
		return;
	const int w = MIN<int>(kDisguiseBowl.width(), MIN<int>(a->w, b->w));
	const int h = MIN<int>(kDisguiseBowl.height(), MIN<int>(a->h, b->h));
	const uint32 start = g_system->getMillis();
	for (;;) {
		int t = MIN<int>(256, (int)(g_system->getMillis() - start) * 256 / 250);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				uint8 r1, g1, b1, r2, g2, b2;
				a->format.colorToRGB(a->getPixel(x, y), r1, g1, b1);
				b->format.colorToRGB(b->getPixel(x, y), r2, g2, b2);
				_screen.setPixel(kDisguiseBowl.left + x, kDisguiseBowl.top + y,
				                 _format.RGBToColor(r1 + ((r2 - r1) * t >> 8), g1 + ((g2 - g1) * t >> 8), b1 + ((b2 - b1) * t >> 8)));
			}
		}
		present();
		if (t >= 256 || shouldQuit())
			break;
		g_system->delayMillis(15);
	}
}

bool JMP3Engine::pickDisguise(int slot) {
	// FUN_00419980 / FUN_00419ec0
	const Common::Array<int16> slots = disguiseSlots();
	if (slot < 0 || slot >= (int)slots.size())
		return false;
	if (flag(kFlagDisguise) != slots[slot]) {
		playFx(kSoundDisguise);
		_disguiseOpen = false;
		redraw();
		morphDisguise(flag(kFlagDisguise), slots[slot]);
		flag(kFlagDisguise) = (int8)slots[slot];
		debug("disguise: %d", slots[slot]);
	}
	_disguiseOpen = false;
	_dirty = true;
	return true;
}

int JMP3Engine::drawerTop() const {
	// FUN_004117e0
	return _items.size() < 8 ? 0x125 : _items.size() < 15 ? 0xf3 : 0xc1;
}

/** Slots fill the bottom row first: swap rows between cell (from the top) and slot. */
static int drawerSwap(int i, uint n) {
	if (n < 8)
		return i;
	if (n < 15)
		return i < 7 ? i + 7 : i - 7;
	return i < 7 ? i + 14 : i >= 14 ? i - 14 : i;
}

int JMP3Engine::drawerSlotAt(Common::Point p, bool *corner) const {
	// FUN_00410b30 and FUN_00418170 (the "?" in the corner of the frame)
	const int top = drawerTop();
	if (corner)
		*corner = false;
	if (p.y <= top || p.y >= kDrawerBottom || p.x <= kDrawerX || p.x >= kDrawerX + kDrawerCols * 66)
		return -1;
	const int row = (p.y - top - 1) / 50, col = (p.x - kDrawerX) / 66;
	const int slot = drawerSwap(row * kDrawerCols + col, _items.size());
	if (slot < 0 || slot >= (int)_items.size() || slot >= kDrawerMax)
		return -1;
	if (corner)
		*corner = p.x > col * 66 + 144 && p.y < top + row * 50 + 13;
	return slot;
}

void JMP3Engine::drawDrawer() {
	// FUN_004117e0, FUN_00410260, FUN_004115d0
	const int top = drawerTop();
	blitKeyed(_screen, graphic(kGraphDrawer), kDrawerX, top, Common::Rect(0, 0, kDrawerWidth, kDrawerBottom - top));
	if (_items.empty()) {
		popupName("Inventory");
		return;
	}
	for (int i = 0; i < (int)_items.size() && i < kDrawerMax; i++)
		blitKeyed(_screen, graphic(kGraphItemIcon + _items[i]), (i % 7) * 66 + kDrawerX, ((20 - i) / 7) * 50 + 195);
	int slot = drawerSlotAt(_mouse);
	for (uint i = 0; slot < 0 && i < _items.size() && i < kDrawerMax; i++)
		if (_items[i] == selectedItem())
			slot = i;
	if (slot < 0)
		return;
	const int cell = drawerSwap(slot, _items.size());
	blitKeyed(_screen, graphic(kGraphHighlight), (cell % 7) * 66 + 2 + kDrawerX, top + 2 + (cell / 7) * 50);
	popupName(_exe.cstr(_exe.u32(kItemNames + 4 * _items[slot])));
}

void JMP3Engine::setItemCursor(int16 item, bool lit) {
	const int entry = _takePair ? (int)kGraphDragPair : kGraphDragImage + item;
	const Graphics::Surface *pic = graphic(entry);
	if (!pic)
		return;
	if (lit) {
		// FUN_00410330: the same picture 1.75 times as bright
		if (!_graphics.contains(kLitGraphics + entry)) {
			Graphics::Surface *l = new Graphics::Surface();
			l->copyFrom(*pic);
			const uint32 white = _format.RGBToColor(255, 255, 255);
			for (int y = 0; y < l->h; y++) {
				for (int x = 0; x < l->w; x++) {
					const uint32 c = pic->getPixel(x, y);
					if (c == white)
						continue;
					uint8 r, g, b;
					_format.colorToRGB(c, r, g, b);
					// 240: brightened pixels must not become the key
					l->setPixel(x, y, _format.RGBToColor(MIN(240, r * 7 / 4), MIN(240, g * 7 / 4), MIN(240, b * 7 / 4)));
				}
			}
			_graphics[kLitGraphics + entry] = l;
		}
		pic = _graphics[kLitGraphics + entry];
	}
	CursorMan.replaceCursor(*pic, pic->w / 2, pic->h / 2, _format.RGBToColor(255, 255, 255));
	CursorMan.showMouse(true);
	_cursor = -1; // setCursor() puts a normal cursor back
}

bool JMP3Engine::barPress(Common::Point p) {
	if (_timeOpen)
		return timePanelPress(p);
	if (_disguiseOpen) {
		// Any click closes the picker; a click on a slot also picks it.
		if (!pickDisguise(disguiseSlotAt(p)))
			openDisguises(false);
		_menuPicked = true;
		return true;
	}
	if (_drawerOpen) {
		// FUN_00418440
		bool corner;
		const int slot = drawerSlotAt(p, &corner);
		if (slot >= 0 && corner) {
			_pendingAnalysis = _items[slot];
			return true;
		}
		if (slot >= 0) {
			_itemPress = true;
			_drawerPress = slot;
			_pressPos = p;
			_pressTime = g_system->getMillis();
			return true;
		}
		openDrawer(false);
		if (!kDisguiseBowl.contains(p))
			return true;
	}
	if (kDisguiseBowl.contains(p) && (!_menu || _menuDisguise)) {
		if (flag(kFlagNoDisguise))
			playVoice(flag(kFlagArthur) ? 0x58a : 0x589); // FUN_0040a310
		else
			openDisguises(true);
		return true;
	}
	if (!_menu && timePanelPress(p))
		return true;
	if (arthurPress(p))
		return true;
	if (kItemBowl.contains(p) && (!_menu || _menuItems)) {
		_itemPress = true;
		_drawerPress = -1;
		_pressPos = p;
		_pressTime = g_system->getMillis();
		return true;
	}
	return false;
}

void JMP3Engine::startDrag() {
	// FUN_00411230 (selects the pressed item of the drawer), FUN_00410330
	if (_drawerPress >= 0 && _drawerPress < (int)_items.size())
		selectItem(_items[_drawerPress]);
	_drawerPress = -1;
	openDrawer(false);
	if (selectedItem() < 0) {
		_itemPress = false;
		return;
	}
	_itemDrag = true;
	_dragLit = false;
	setItemCursor(selectedItem(), false);
}

void JMP3Engine::barTick() {
	if (_itemPress && !_itemDrag && g_system->getMillis() - _pressTime >= kHoldMillis)
		startDrag();
}

void JMP3Engine::barMove(Common::Point p) {
	const bool onBar = p.y >= kViewY + kViewHeight || p.y < kViewY;
	if (onBar || _mouseOnBar)
		_dirty = true; // the bowls light up under the mouse
	_mouseOnBar = onBar;
	if (_disguiseOpen || _drawerOpen || _menu || _timeOpen)
		_dirty = true; // the name under the cursor
	if (_itemPress && !_itemDrag && (ABS(p.x - _pressPos.x) > 4 || ABS(p.y - _pressPos.y) > 4))
		startDrag();
	if (_itemDrag) {
		const bool lit = kItemBowl.contains(p) || dropTarget(p, selectedItem()) >= 0;
		if (lit != _dragLit)
			setItemCursor(selectedItem(), lit);
		_dragLit = lit;
	}
}

void JMP3Engine::barRelease(Common::Point p) {
	if (!_itemPress)
		return;
	if (_itemDrag) {
		if (viewRect().contains(p)) {
			_pendingUse = p;
			_pendingUseItem = selectedItem();
			_hasPendingUse = true;
		}
		setCursor(0);
	} else if (_drawerPress >= 0) {
		if (_drawerPress < (int)_items.size()) {
			selectItem(_items[_drawerPress]);
			debug("inventory: selected item %d", _items[_drawerPress]);
		}
		openDrawer(false);
	} else {
		openDrawer(true);
	}
	_itemPress = _itemDrag = false;
	_drawerPress = -1;
	_dirty = true;
}

int JMP3Engine::dropTarget(Common::Point screen, int16 item) {
	// FUN_00409770
	if (item < 0 || !_pano || !viewRect().contains(screen))
		return -1;
	int px = screen.x - kViewX, py = screen.y - kViewY;
	if (!_still)
		viewToPano(px, py, px, py);
	const NodeScript &ns = nodeScript();
	for (uint i = 0; i < ns.hotspots.size(); i++) {
		const Hotspot &h = ns.hotspots[i];
		if (h.cond == -1 || !testFlag(h.cond) || !h.contains(px, py) || h.type <= -300 || h.type >= -199)
			continue;
		if (-200 - h.type == 99) {
			// Op 0x64: the argument words {count << 8 | op, items...}
			const int n = _itemList ? (_exe.s16(_itemList) >> 8) & 0xf : 0;
			for (int k = 1; k <= n; k++)
				if (_exe.s16(_itemList + 2 * k) == item)
					return i;
		} else if (-200 - h.type == item) {
			return i;
		}
	}
	return -1;
}

bool JMP3Engine::useItem(Common::Point screen, int16 item) {
	// FUN_004108c0
	if (item == kItemTunnelMap && viewRect().contains(screen)) {
		tunnelMap();
		return true;
	}
	const int i = dropTarget(screen, item);
	if (i < 0) {
		debug("use item %d at %d,%d: nothing", item, screen.x, screen.y);
		return false;
	}
	debug("use item %d on hotspot %d", item, i);
	// The item leaves the bowl for the first other one, and its place in the
	// drawer: it goes to the end if the actions leave it with Gage.
	for (uint k = 0; k < _items.size(); k++) {
		if (_items[k] != item)
			continue;
		if (item == 4 || item == 0x1e) {
			selectItem(_items[0]);
		} else {
			_items.remove_at(k);
			selectItem(_items.empty() ? -1 : _items[0]);
			_items.push_back(item);
		}
		break;
	}
	const uint32 actions = nodeScript().hotspots[i].actions; // the list may change the node script
	runActions(actions);
	_usedItem = item;
	_dirty = true;
	return true;
}

void JMP3Engine::addItem(int16 item) {
	// FUN_00409a60: 1000 + item adds it without putting it in the left bowl.
	bool quiet = item > 999;
	if (quiet)
		item -= 1000;
	if (Common::find(_items.begin(), _items.end(), item) != _items.end())
		return;
	if (_items.size() < 45)
		_items.push_back(item);
	flag(kFlagItemBase + item) = 1;
	if (!quiet)
		selectItem(item);
	_dirty = true;
	debug("inventory: item %d", item);
}

void JMP3Engine::removeItem(int16 item) {
	// FUN_00409b20: the last item in the list goes into the left bowl.
	for (uint i = 0; i < _items.size(); i++)
		if (_items[i] == item)
			_items.remove_at(i--);
	flag(kFlagItemBase + item) = 0;
	if (flag(kFlagSelectedItem) == item)
		selectItem(_items.empty() ? -1 : _items.back());
	_dirty = true;
	debug("inventory: item %d removed", item);
}

void JMP3Engine::replaceItem(int16 from, int16 to) {
	// FUN_00409be0 (op 0x28)
	for (int16 &i : _items)
		if (i == from)
			i = to;
	flag(kFlagItemBase + from) = 0;
	flag(kFlagItemBase + to) = 1;
	selectItem(to);
	debug("inventory: item %d becomes %d", from, to);
}

bool JMP3Engine::takeItem(int16 item) {
	// FUN_00412c70: the item hangs on the cursor until the player lets go of
	// the button; the take succeeds over the left bowl. 1000 + item can also
	// be dropped on something in the view, which uses it there.
	const bool direct = item > 999;
	if (direct)
		item -= 1000;
	if ((_scriptMode && !_testPlayer) || _fastVideo)
		return true;
	if (direct)
		flag(kFlagItemBase + item) = 1;
	_takePair = item == 11 || item == 12;
	bool lit = false, target = false, below = false;
	int dips = 0;
	const bool wasInWalk = _inWalk;
	_inWalk = true;
	setItemCursor(item, false);
	_dirty = true;
	uint32 last = g_system->getMillis();
	while (_buttonDown && !shouldQuit()) {
		processEvents();
		tick();
		const uint32 now = g_system->getMillis();
		const float steps = (now - last) * 30 / 1000.0f;
		last = now;
		if (!_flat && !_still) {
			float dp = 0, dy = 0;
			if (_mouse.y < 84 || _mouse.y > 324)
				dp = (_mouse.y - 204) * 0.00390625f * steps;
			// The way down to the bowl does not tilt the view; coming back does.
			if (_mouse.y > 324) {
				dips += !below;
				below = true;
				if (dips < 2)
					dp = 0;
			} else {
				below = false;
			}
			if (_mouse.x < 20 || _mouse.x > 600)
				dy = (_mouse.x - 320) * 0.001953125f * steps;
			if (dp || dy)
				look(_yaw + dy, CLIP(_pitch + dp, -80.0f, 60.0f));
		}
		target = direct && dropTarget(_mouse, item) >= 0;
		const bool nowLit = target || kItemBowl.contains(_mouse);
		if (nowLit != lit)
			setItemCursor(item, nowLit);
		lit = nowLit;
		updateSprites();
		if (_dirty)
			redraw();
		else
			g_system->updateScreen();
		g_system->delayMillis(10);
	}
	_takePair = false;
	_inWalk = wasInWalk;
	setCursor(0);
	_dirty = true;
	if (direct) {
		flag(kFlagItemBase + item) = 0;
		if (target) {
			addItem(item + 1000);
			useItem(_mouse, item);
		}
	}
	const bool ok = kItemBowl.contains(_mouse);
	debug("take item %d: %s", item, ok ? "taken" : target ? "used" : "left");
	return ok;
}

// ---------------------------------------------------------------------------
// Object analysis (FUN_00402640): the "?" corner of an item in the drawer
// ---------------------------------------------------------------------------

void JMP3Engine::analyseItem(int16 item) {
	Video::QuickTimeDecoder video;
	const bool moving = video.loadFile("inspect.mov");
	const int first = _exe.s16(kAnalysisItems + 12 * item) * 30;
	if (moving) {
		video.setOutputPixelFormat(_format);
		video.start();
		if (first)
			video.seekToFrame(first);
	}
	debug("object analysis: item %d, \"%s\"", item, _exe.cstr(_exe.u32(kAnalysisItems + 12 * item + 4)).c_str());
	const bool drawer = _drawerOpen, wasInWalk = _inWalk;
	_drawerOpen = false;
	_analysing = item;
	_inWalk = true;
	_clicked = _skipVideo = false;
	setCursor(handCursor(10));
	_dirty = true;
	int frames = 0;
	while (!_clicked && !_skipVideo && !shouldQuit() && !(_scriptMode && !_testPlayer && frames >= 10)) {
		if (moving && (video.endOfVideo() || video.getCurFrame() >= first + 29))
			video.seekToFrame(first);
		if (moving && video.needsUpdate()) {
			const Graphics::Surface *f = video.decodeNextFrame();
			if (f) {
				_analysisFrame.free();
				_analysisFrame.copyFrom(*f);
				if (f->format != _format)
					_analysisFrame.convertToInPlace(_format);
				_dirty = true;
			}
			frames++;
		} else if (!moving) {
			frames++;
		}
		pumpFrame();
	}
	if (_scriptMode && !_menuShot.empty()) {
		redraw();
		saveShot(_menuShot);
		_menuShot.clear();
	}
	_analysing = -1;
	_analysisFrame.free();
	_inWalk = wasInWalk;
	openDrawer(drawer);
}

void JMP3Engine::drawAnalysis() {
	const uint32 rec = kAnalysisItems + 12 * _analysing;
	blitKeyed(_screen, graphic(kGraphAnalysis), kAnalysisX, kAnalysisY);
	if (_analysisFrame.getPixels())
		_screen.copyRectToSurface(_analysisFrame, kAnalysisX + 3, kAnalysisY + 2, Common::Rect(_analysisFrame.w, _analysisFrame.h));
	uint32 era = kAnalysisEras;
	for (int i = 0; i < 6 && _exe.s16(era) != _exe.s16(rec + 2); i++)
		era += 12;
	const uint32 color = _format.RGBToColor(255, 157, 157);
	outlinedText(_exe.cstr(_exe.u32(rec + 4)), kAnalysisX + 243, kAnalysisY + 23, color);
	outlinedText(_exe.cstr(_exe.u32(era + 4)), kAnalysisX + 243, kAnalysisY + 37, color);
	outlinedText(_exe.cstr(_exe.u32(era + 8)), kAnalysisX + 243, kAnalysisY + 51, color);
	Common::Array<Common::String> lines;
	uiFont()->wordWrapText(_exe.cstr(_exe.u32(rec + 8)), 297, lines);
	for (uint i = 0; i < lines.size(); i++)
		outlinedText(lines[i], kAnalysisX + 161, kAnalysisY + 80 + i * 14, color);
}

// ---------------------------------------------------------------------------
// The tunnel map (FUN_00410540): item 44 dropped in the view
// ---------------------------------------------------------------------------

void JMP3Engine::tunnelMap() {
	if (flag(307) && _worldId == 0x17)
		runActions(0x4540a0);
	updateAmbience(40, 15);
	const bool wasInWalk = _inWalk;
	_inWalk = _mapOpen = true;
	_clicked = _skipVideo = false;
	_dirty = true;
	debug("tunnel map");
	const Common::Rect view = viewRect();
	if (_scriptMode && !_menuShot.empty()) {
		redraw();
		saveShot(_menuShot);
		_menuShot.clear();
		_clicked = true;
		_mouse = Common::Point(10, 100);
	}
	bool done = false;
	while (!done && !shouldQuit()) {
		const bool side = view.contains(_mouse) && (_mouse.x < 0xd5 || _mouse.x > 0x1ab);
		setCursor(handCursor(side ? 10 : 7));
		if (_skipVideo)
			break;
		if (_clicked && view.contains(_mouse)) {
			if (side) {
				done = true;
			} else {
				const int y0 = _mouse.y, scroll = _mapScroll;
				while (_buttonDown && !shouldQuit()) {
					const int to = CLIP<int>(scroll + y0 - _mouse.y, 0, 0x118);
					if (to != _mapScroll) {
						_mapScroll = to;
						_dirty = true;
					}
					pumpFrame();
				}
			}
		}
		_clicked = false;
		pumpFrame();
	}
	_mapOpen = false;
	_inWalk = wasInWalk;
	updateAmbience(100, 15);
	_dirty = true;
}

void JMP3Engine::drawTunnelMap() {
	const Graphics::Surface *map = graphic(kGraphTunnelMap);
	if (!map)
		return;
	Graphics::Surface pic;
	pic.copyFrom(*map);
	for (int i = 0; i < 8; i++) {
		if (!flag(316 + i))
			continue;
		const uint32 va = 0x4540a8 + 4 * (flag(308 + i) + i * 2);
		blitKeyed(pic, graphic(kGraphMapBoulder), _exe.s16(va) - 8, _exe.s16(va + 2) - 9);
	}
	if (_worldId == 0x17 && flag(307)) {
		// FUN_00409e40: where Gage is
		for (uint32 va = 0x4458b8; _exe.s16(va); va += 8) {
			if (_exe.s16(va) == _roomId && (_exe.s16(va + 2) == -1 || _exe.s16(va + 2) == _node)) {
				blitKeyed(pic, graphic(kGraphMapArrow), _exe.s16(va + 4), _exe.s16(va + 6));
				break;
			}
		}
	}
	const int h = MIN<int>(kViewHeight, pic.h - _mapScroll);
	_screen.copyRectToSurface(pic, kViewX, kViewY, Common::Rect(0, _mapScroll, MIN<int>(pic.w, kViewWidth), _mapScroll + h));
	pic.free();
}

void JMP3Engine::runBlock(int world, int room, int id, int depth) {
	// FUN_0040cd60: run the on-enter list of block <id> as a subroutine.
	const Room *r = world ? _exe.findRoom(world, room) : currentRoom();
	NodeScript ns;
	if (!r || !_exe.readNodeScript(*r, id, ns)) {
		warning("No script block %d", id);
		return;
	}
	for (const NodeScript::Entry &e : ns.onEnter)
		if (testFlag(e.cond))
			runActions(e.actions, depth + 1);
}

} // End of namespace JMP3
