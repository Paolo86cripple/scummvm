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
 * The game around the nodes: new game, the per-world locations and the time
 * jump, the time panel in the top bar, the idle hotspots, the script waits,
 * the full-screen movies, and saving and loading.
 */

#include "common/debug.h"
#include "common/events.h"
#include "common/savefile.h"
#include "common/serializer.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "graphics/surface.h"
#include "common/translation.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

enum {
	kWorldTable = 0x44c4a0,   // 9 records of 36 bytes (FUN_0040c2c0)
	kFlagSkipped = 24,        // set when a movie is skipped
	kFlagVoice = 27,          // a voice sound is playing (op 0x55 waits on it)
	kFlagNoJump = 36,         // the time panel only reports the click
	kFlagPanelClicked = 37,
	kFlagWorldSlots = 0x1f,   // flags 31-33: the worlds of the time panel rows
	kFlagThirdEra = 0x23,     // all three rows of the time panel
	kFlagNoInterface = 0x2e,
	kGraphEra = 104,          // 384x24 strips at (128,40): world, +1 lit
	kGraphTimeBefore = 0x13b, // the panel until flag 34 is set, 379x121
	kGraphTimePanel = 0x6f,   // ... and after; three rows of 41
	kGraphTimeFrame = 0x70,   // 374x36, around a row
	kGraphTimeGone = 0x163,   // 84x38, a world that is no more
	kFlagMission = 34,
	kThumbWidth = 84,
	kThumbHeight = 38
};

static const Common::Rect kEraStrip(128, 40, 512, 64);
static const uint32 kSaveVersion = 2;

// ---------------------------------------------------------------------------
// New game and the per-world locations (FUN_00408ca0, FUN_00408fe0)
// ---------------------------------------------------------------------------

void JMP3Engine::resetLocations() {
	_locations.clear();
	for (int i = 0; i < 9; i++) {
		uint32 va = kWorldTable + 36 * i;
		Location l;
		l.world = _exe.s16(va);
		l.room = _exe.s16(va + 16);
		l.node = _exe.s16(va + 18);
		uint32 p = _exe.u32(va + 20), y = _exe.u32(va + 24);
		memcpy(&l.pitch, &p, 4);
		memcpy(&l.yaw, &y, 4);
		l.disguise = (int16)_exe.u32(va + 28);
		_locations.push_back(l);
	}
}

JMP3Engine::Location *JMP3Engine::locationOf(int world) {
	for (Location &l : _locations)
		if (l.world == world)
			return &l;
	return nullptr;
}

void JMP3Engine::storeLocation(int room, int node) {
	// op 0x52 and the first half of FUN_00408fe0
	Location *l = locationOf(_worldId);
	if (!l)
		return;
	l->room = room ? room : _roomId;
	l->node = node ? node : _node;
	l->pitch = _pitch;
	l->yaw = _yaw;
	l->disguise = flag(kFlagDisguise);
}

bool JMP3Engine::timeJump(int world) {
	// FUN_00414e90 / FUN_00408fe0
	if (_solving) {
		_solveBad = true;
		return false;
	}
	Location *to = locationOf(world);
	if (!to) {
		warning("No location for world %d", world);
		return false;
	}
	debug("time jump: world %d -> %d (room %d node %d)", _worldId, world, to->room, to->node);
	_timeOpen = _timeHint = false;
	// DAT_004ddcfe is the "flybys" preference, on by default (FUN_0041a3e0).
	// With it on, the warp out does not fade: the flyby follows.
	if (!_fastVideo)
		storeThumb();
	const bool flyby = !_fastVideo && _flybys;
	warp(true, !flyby);
	storeLocation(0, 0);
	flag(kFlagDisguise) = (int8)to->disguise;
	look(to->yaw, to->pitch);
	_dirty = true;
	if (!_fastVideo)
		_fade = 100;
	const bool ok = gotoLocation(world, to->room, to->node);
	if (ok && flyby && !_roomCode.empty()) {
		// FUN_00409090: "<world letter><I or D>_flyby.mov", I while flag 0x22
		// is set. Only Atlantis, El Dorado and Shangri-La have one.
		const Common::String name = Common::String::format("%c%c_flyby.mov", _roomCode[0], flag(0x22) ? 'I' : 'D');
		if (Common::File::exists(Common::Path(name))) {
			debug("flyby %s", name.c_str());
			playMovie(name, 0, -1);
		}
	}
	warp(false);
	updateAmbience();
	return ok;
}

void JMP3Engine::warp(bool out, bool fade) {
	if (_fastVideo || shouldQuit()) {
		_fade = 0;
		return;
	}
	if (out) {
		// FUN_00415cb0
		updateAmbience(0, 15);
		stopVoice(15);
		_comment = _hint = 0;
	}
	playFx(0x41f);
	const bool pano = !_flat && !_still && _pano;
	const float viewPitch = _pitch;
	// FUN_0040d260: to black; to white as well on the way in, or out of a place
	// whose flyby does not follow.
	// FUN_0040d150: out = 60 ticks to pitch 90, fov 179; in = 80 ticks back.
	// Ticks are about 30 Hz. The fade covers the last (out) or first (in) 30%.
	const uint32 ms = pano ? (out ? 2000 : 2667) : 333;
	const float p0 = out ? viewPitch : 90.0f, p1 = out ? 90.0f : viewPitch;
	const float f0 = out ? 90.0f : 179.0f, f1 = out ? 179.0f : 90.0f;
	debug("warp %s (%s)", out ? "out" : "in", pano ? "panorama" : "fade");
	const uint32 start = g_system->getMillis();
	int shots = 0;
	for (;;) {
		const float t = MIN(1.0f, (float)(g_system->getMillis() - start) / ms);
		if (pano) {
			const float e = t * t * (3 - 2 * t); // ease in and out
			_pitch = p0 + (p1 - p0) * e;
			_fov = f0 + (f1 - f0) * e;
			const float ft = out ? (t - 0.7f) / 0.3f : 1.0f - t / 0.3f;
			_fade = (int)(CLIP(ft, 0.0f, 1.0f) * 100);
			_white = !out || fade ? _fade : 0;
		} else {
			_fade = (int)((out ? t : 1.0f - t) * 100);
		}
		redraw();
		if (!_warpShot.empty() && t >= shots * 0.25f && shots <= 4)
			saveShot(Common::String::format("%s-%s%d.png", _warpShot.c_str(), out ? "out" : "in", shots++));
		Common::Event ev;
		while (g_system->getEventManager()->pollEvent(ev)) {
		}
		if (t >= 1.0f || shouldQuit())
			break;
		g_system->delayMillis(10);
	}
	// FUN_0040d150 puts the view back. FUN_0040d220 clears the fade when it
	// ends: the screen stays dark only until the next redraw. Time jumps set
	// the fade again themselves; the flat pictures' fade (FUN_00415af0) stays.
	_pitch = viewPitch;
	_fov = 90.0f;
	_view.setFov(_fov);
	_fade = out && !pano ? 100 : 0;
	_white = 0;
	_dirty = true;
}

void JMP3Engine::newGame() {
	newGameFlags();
	resetLocations();
	_items.clear();
	_biochips.clear();
	clearThumbs();
	_timeOpen = _timeHint = false;
	_gameStarted = false;
	stopAllSound();
	_ambHeld = _blank = false;
	_comment = _hint = _arthurLast = _arthurQueued = 0;
	// The logos play when flag 29 is set (TD node 99); the original sets it
	// from its preferences file.
	flag(29) = 1;
	look(0, 0);
	// XX node 1 sets up the game and goes to the logos in TD node 99.
	if (!gotoLocation(1, 1, 1))
		error("Could not start a new game");
}

// ---------------------------------------------------------------------------
// The game clock and the idle hotspots
// ---------------------------------------------------------------------------

void JMP3Engine::tick() {
	const uint32 now = g_system->getMillis();
	// FUN_00411e50: flag 13 counts down once every 31 ticks of about 30 Hz.
	if (now - _lastSecond >= 1033) {
		_lastSecond = now;
		if (flag(13) > 0)
			flag(13)--;
	}
	const uint32 ticks = (uint32)((uint64)now * 30 / 1000);
	if (ticks != _ticks) {
		const int n = MIN<int>(ticks - _ticks, 30);
		_ticks = ticks;
		updateChannels(n);
		updateRandomAmbience();
		updateFace(n);
		updateEffects(n);
	}
	flag(kFlagVoice) = voiceBusy() ? 1 : 0;
}

Common::Point JMP3Engine::mouseNodePoint() {
	if (_flat)
		return _mouse;
	const Common::Rect view(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
	if (!view.contains(_mouse) || !_pano)
		return Common::Point(-1, -1);
	if (_still)
		return Common::Point(_mouse.x - kViewX, _mouse.y - kViewY);
	int px, py;
	viewToPano(_mouse.x - kViewX, _mouse.y - kViewY, px, py);
	return Common::Point(px, py);
}

void JMP3Engine::runIdleHotspots() {
	// FUN_00409400 -> FUN_0040c6a0 with param_6 = 1: hotspots with condition -1
	// run on every cursor scan, with the mouse as the click point.
	if (_inWalk || _inIdle)
		return;
	const NodeScript &ns = nodeScript();
	Common::Array<uint32> lists;
	for (const Hotspot &h : ns.hotspots)
		if (h.cond == -1)
			lists.push_back(h.actions);
	if (lists.empty())
		return;
	const int world = _worldId, room = _roomId, node = _node;
	_inIdle = _inWalk = true;
	for (uint32 va : lists) {
		_clickPano = mouseNodePoint();
		runActions(va);
		if (_worldId != world || _roomId != room || _node != node || shouldQuit())
			break;
	}
	_inIdle = _inWalk = false;
}

// ---------------------------------------------------------------------------
// Waits (ops 0x53-0x55)
// ---------------------------------------------------------------------------

void JMP3Engine::pumpFrame() {
	processEvents();
	tick();
	updateSprites();
	if (_dirty)
		redraw();
	else
		g_system->updateScreen();
	g_system->delayMillis(10);
}

void JMP3Engine::waitTicks(int ticks) {
	if (_fastVideo)
		return;
	const uint32 end = g_system->getMillis() + MAX(0, ticks) * 1000 / 30;
	while (!shouldQuit() && g_system->getMillis() < end)
		pumpFrame();
}

void JMP3Engine::waitButtonUp() {
	while (!shouldQuit() && _buttonDown)
		pumpFrame();
}

void JMP3Engine::waitFlag(int16 f) {
	if (_fastVideo) {
		if ((ABS<int>(f) & 0x7ff) == 13)
			flag(13) = 0;
		return;
	}
	_skipVideo = false;
	while (!shouldQuit() && !_skipVideo) {
		tick();
		if (!testFlag(f))
			return;
		pumpFrame();
	}
	if (f == kFlagVoice)
		stopVoice(); // Esc ends the line
}

// ---------------------------------------------------------------------------
// Movies outside walks (ops 0x9e, 0xa0, 0xa1, 0xa2)
// ---------------------------------------------------------------------------

void JMP3Engine::playCutscene(const Common::String &name, bool centred) {
	// A movie start clears flag 24; skipping it sets the flag again, and the
	// scripts test it to skip the rest of a sequence.
	flag(kFlagSkipped) = 0;
	_screen.fillRect(Common::Rect(_screen.w, _screen.h), _format.RGBToColor(0, 0, 0));
	present();
	const bool held = _ambHeld;
	if (!held)
		updateAmbience(0, 0);
	const bool played = playMovie(name, 0, -1, centred);
	if (!held)
		updateAmbience(100, 30);
	if (!played)
		return;
	if (_movieSkipped)
		flag(kFlagSkipped) = 1;
	_dirty = true;
}

// ---------------------------------------------------------------------------
// The time panel in the top bar (FUN_00418700, FUN_0040e880, FUN_00418c50)
// ---------------------------------------------------------------------------

int JMP3Engine::eraGraphic() const {
	switch (_worldId) {
	case 2: case 3: return kGraphEra + 6;
	case 11: case 21: return kGraphEra;
	case 12: case 22: return kGraphEra + 2;
	case 13: case 23: return kGraphEra + 4;
	default: return -1;
	}
}

int JMP3Engine::timePanelHeight() const {
	return _flags[kFlagThirdEra] ? 122 : 41;
}

int JMP3Engine::timeRowAt(Common::Point p) const {
	if (p.y <= 64 || p.y >= 64 + timePanelHeight() || p.x <= 128 || p.x >= 508)
		return -1;
	return (p.y - 64) / 41;
}

void JMP3Engine::drawTimePanel() {
	int era = eraGraphic();
	if (era >= 0) {
		bool lit = _timeHint || _timeOpen || kEraStrip.contains(_mouse);
		if (const Graphics::Surface *s = graphic(era + (lit && era != kGraphEra + 6 ? 1 : 0)))
			_screen.copyRectToSurface(*s, kEraStrip.left, kEraStrip.top, Common::Rect(0, 0, MIN<int>(s->w, 384), MIN<int>(s->h, 24)));
	}
	if (!_timeOpen)
		return;
	// FUN_0040e900
	const uint32 white = _format.RGBToColor(255, 255, 255);
	auto keyed = [&](const Graphics::Surface *s, int x, int y, Common::Rect from) {
		if (!s)
			return;
		from.clip(Common::Rect(s->w, s->h));
		if (!from.isEmpty())
			_screen.copyRectToSurfaceWithKey(*s, x, y, from, white);
	};
	const bool three = _flags[kFlagThirdEra];
	const Graphics::Surface *panel = graphic(flag(kFlagMission) ? kGraphTimePanel : kGraphTimeBefore);
	keyed(panel, 130, 64, Common::Rect(0, 0, 379, three ? 121 : 41));
	if (!three)
		keyed(panel, 130, 103, Common::Rect(0, 119, 379, 121));
	const int rows = three ? 3 : 1;
	for (int i = 0; i < rows; i++) {
		if (flag(kFlagWorldSlots + i) == -1)
			keyed(graphic(kGraphTimeGone), 132, 66 + 40 * i, Common::Rect(kThumbWidth, kThumbHeight));
		else if (_thumbs[i].getPixels())
			_screen.copyRectToSurface(_thumbs[i], 132, 66 + 40 * i, Common::Rect(kThumbWidth, kThumbHeight));
	}
	int row = timeRowAt(_mouse);
	if (row < 0) {
		switch (_worldId) {
		case 11: case 21: row = 0; break;
		case 12: case 22: row = 1; break;
		case 13: case 23: row = 2; break;
		default: break;
		}
	}
	if (row >= 0 && row < rows)
		keyed(graphic(kGraphTimeFrame), 133, 67 + 40 * row, Common::Rect(374, 36));
}

void JMP3Engine::storeThumb() {
	// FUN_0040e820: the view as it is, for the row of this world
	const int slot = (_worldId - 1) % 10;
	if (_worldId == 2 || _worldId == 3 || slot < 0 || slot > 2 || !_pano || _flat || _blank)
		return;
	redraw();
	Graphics::Surface &t = _thumbs[slot];
	if (!t.getPixels())
		t.create(kThumbWidth, kThumbHeight, _format);
	for (int y = 0; y < kThumbHeight; y++)
		for (int x = 0; x < kThumbWidth; x++)
			t.setPixel(x, y, _screen.getPixel(kViewX + x * kViewWidth / kThumbWidth, kViewY + y * kViewHeight / kThumbHeight));
}

void JMP3Engine::clearThumbs() {
	for (Graphics::Surface &t : _thumbs)
		t.free();
}

bool JMP3Engine::timePanelPress(Common::Point p) {
	if (!_timeOpen) {
		if (!kEraStrip.contains(p))
			return false;
		if (flag(kFlagNoInterface))
			return true;
		storeThumb();
		_timeOpen = true;
		_dirty = true;
		return true;
	}
	// Any click closes the panel and tells the scripts (flag 37); a click on a
	// row jumps to that world unless flag 36 holds the jump back.
	_timeOpen = false;
	_dirty = true;
	flag(kFlagPanelClicked) = 1;
	int row = timeRowAt(p);
	if (row < 0)
		return true;
	int world = flag(kFlagWorldSlots + row);
	if (world != _worldId && !flag(kFlagNoJump) && world != -1)
		timeJump(world);
	return true;
}

void JMP3Engine::blankScreen(bool on) {
	// FUN_00413d70
	_blank = on;
	// Turning the screen back on draws it afresh (FUN_00413cf0), so a fade
	// left by a warp out of a still view ends here (TD 101 after the Gaealith).
	if (!on)
		_fade = 0;
	if (on) {
		_screen.fillRect(Common::Rect(_screen.w, _screen.h), _format.RGBToColor(0, 0, 0));
		present();
	}
	_dirty = true;
}

void JMP3Engine::openTimePanel(bool open) {
	if (open && !_timeOpen)
		storeThumb();
	_timeOpen = open;
	_dirty = true;
}

// ---------------------------------------------------------------------------
// Saving and loading
// ---------------------------------------------------------------------------

bool JMP3Engine::canSaveGameStateCurrently(Common::U32String *msg) {
	return !_flat && !_inWalk && _pano;
}

bool JMP3Engine::canLoadGameStateCurrently(Common::U32String *msg) {
	return !_inWalk || _flat;
}

bool JMP3Engine::syncGame(Common::Serializer &s) {
	// No list in a save comes near this; a larger count is a damaged file.
	const uint32 kMaxList = 4096;
	int16 world = _worldId, room = _roomId, node = _node;
	s.syncAsSint16LE(world);
	s.syncAsSint16LE(room);
	s.syncAsSint16LE(node);
	s.syncAsFloatLE(_yaw);
	s.syncAsFloatLE(_pitch);
	s.syncBytes((byte *)_flags, kFlagCount);
	uint32 n = _items.size();
	s.syncAsUint32LE(n);
	if (n > kMaxList)
		return false;
	_items.resize(n);
	for (int16 &i : _items)
		s.syncAsSint16LE(i);
	n = _biochips.size();
	s.syncAsUint32LE(n);
	if (n > kMaxList)
		return false;
	_biochips.resize(n);
	for (int16 &i : _biochips)
		s.syncAsSint16LE(i);
	n = _locations.size();
	s.syncAsUint32LE(n);
	if (n > kMaxList)
		return false;
	_locations.resize(n);
	for (Location &l : _locations) {
		s.syncAsSint16LE(l.world);
		s.syncAsSint16LE(l.room);
		s.syncAsSint16LE(l.node);
		s.syncAsFloatLE(l.pitch);
		s.syncAsFloatLE(l.yaw);
		s.syncAsSint16LE(l.disguise);
	}
	for (Graphics::Surface &t : _thumbs) {
		byte has = t.getPixels() != nullptr;
		s.syncAsByte(has);
		if (!has) {
			t.free();
			continue;
		}
		if (!t.getPixels())
			t.create(kThumbWidth, kThumbHeight, _format);
		for (int y = 0; y < kThumbHeight; y++) {
			for (int x = 0; x < kThumbWidth; x++) {
				uint8 c[3] = {};
				if (s.isSaving())
					_format.colorToRGB(t.getPixel(x, y), c[0], c[1], c[2]);
				s.syncBytes(c, 3);
				if (s.isLoading())
					t.setPixel(x, y, _format.RGBToColor(c[0], c[1], c[2]));
			}
		}
	}
	_loadWorld = world;
	_loadRoom = room;
	_loadNode = node;
	return true;
}

Common::Error JMP3Engine::saveGameStream(Common::WriteStream *stream, bool isAutosave) {
	stream->writeUint32BE(MKTAG('J', 'M', 'P', '3'));
	stream->writeUint32LE(kSaveVersion);
	Common::Serializer s(nullptr, stream);
	syncGame(s);
	return Common::kNoError;
}

Common::Error JMP3Engine::loadGameStream(Common::SeekableReadStream *stream) {
	if (stream->readUint32BE() != MKTAG('J', 'M', 'P', '3') || stream->readUint32LE() != kSaveVersion)
		return Common::Error(Common::kReadingFailed, "Not a Journeyman 3 save");
	float yaw = _yaw, pitch = _pitch;
	Common::Serializer s(stream, nullptr);
	if (!syncGame(s) || stream->err())
		return Common::kReadingFailed;
	yaw = _yaw;
	pitch = _pitch;
	stopAllSound();
	_timeOpen = _timeHint = _drawerOpen = _disguiseOpen = false;
	_ambHeld = _blank = false;
	_comment = _hint = _arthurLast = _arthurQueued = 0;
	_gameStarted = true;
	// The menu that asked for the load is still running its actions; go there
	// from the main loop.
	_pendingLoad = true;
	_loadYaw = yaw;
	_loadPitch = pitch;
	return Common::kNoError;
}

void JMP3Engine::finishLoad() {
	_pendingLoad = false;
	_worldId = _roomId = 0; // reopen the archive
	look(_loadYaw, _loadPitch);
	const Room *r = _exe.findRoom(_loadWorld, _loadRoom);
	if (!r) {
		warning("The save names room %d of world %d, which does not exist", _loadRoom, _loadWorld);
		return;
	}
	// enterNode runs the node's entry actions again, as the original does
	// after FUN_00415950 restores a game.
	enterNode(*r, _loadNode);
	debug("loaded: %s %d yaw %.1f pitch %.1f", _roomCode.c_str(), _node, _yaw, _pitch);
}

} // End of namespace JMP3
