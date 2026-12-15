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
#include "common/file.h"
#include "common/fs.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "engines/util.h"
#include "graphics/cursorman.h"
#include "image/bmp.h"
#include "image/png.h"
#include "video/qt_decoder.h"

#include "jmp3/console.h"
#include "jmp3/jmp3.h"

namespace JMP3 {

// graph.arc entries used so far (BMPs, 24-bit)
enum {
	kGraphTopBar = 30,     // 640x64, above the view
	kGraphBottomBar = 31   // 640x136, below the view
};

// Hold the left button to look: the view turns towards the cursor at a rate set by
// how far the cursor is from the view centre, for as long as the button is held.
static const float kLookMaxDegPerSec = 240.0f; // at the view edge
static const int kLookDeadZone = 12;           // pixels around the centre that do not turn
static const int kFlagSkipped = 24;            // set when a movie is skipped
static const float kKeyPanSpeed = 3.0f;

static Common::StringArray splitString(const Common::String &s, char sep) {
	Common::StringArray out;
	Common::String cur;
	for (uint i = 0; i <= s.size(); i++) {
		if (i == s.size() || s[i] == sep || (sep == ' ' && s[i] == '\t')) {
			if (!cur.empty() || sep != ' ')
				out.push_back(cur);
			cur.clear();
		} else {
			cur += s[i];
		}
	}
	return out;
}

static void freeSurface(Graphics::Surface *&s) {
	if (s) {
		s->free();
		delete s;
		s = nullptr;
	}
}

JMP3Engine::JMP3Engine(OSystem *syst, const ADGameDescription *desc) : Engine(syst), _gameDescription(desc), _rnd("jmp3") {
	newGameFlags();
}

JMP3Engine::~JMP3Engine() {
	freeSurface(_pano);
	freeGraphics();
	clearSprites();
	freeSurface(_topBar);
	freeSurface(_bottomBar);
	for (Graphics::Surface *&s : _cursors)
		freeSurface(s);
	_analysisFrame.free();
	for (Graphics::Surface &s : _thumbs)
		s.free();
	freeFonts();
	_screen.free();
}

bool JMP3Engine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher || f == kSupportsLoadingDuringRuntime || f == kSupportsSavingDuringRuntime;
}

Common::Error JMP3Engine::run() {
	const Common::FSNode gameDataDir(ConfMan.getPath("path"));
	SearchMan.addSubDirectoryMatching(gameDataDir, "data", 0, 2, true);
	SearchMan.addSubDirectoryMatching(gameDataDir, "J3data");

	// Use the backend's best true-colour format; asking for one it lacks opens
	// a modal warning, which hangs headless runs.
	Graphics::PixelFormat wanted(2, 5, 6, 5, 0, 11, 5, 0, 0);
	for (const Graphics::PixelFormat &f : g_system->getSupportedFormats()) {
		if (f.bytesPerPixel >= 2) {
			wanted = f;
			break;
		}
	}
	initGraphics(kScreenWidth, kScreenHeight, &wanted);
	_format = g_system->getScreenFormat();
	if (_format.bytesPerPixel == 1)
		return Common::kUnsupportedColorMode;
	_screen.create(kScreenWidth, kScreenHeight, _format);
	debug("jmp3: screen format %s", _format.toString().c_str());

	setDebugger(new Console(this));

	if (!_exe.load("Legacy.exe"))
		error("Could not read the game tables from Legacy.exe");
	debug("jmp3: %d worlds read from Legacy.exe", _exe.worlds().size());
	if (!loadInterface())
		warning("Could not load the interface art from graph.arc");

	// Start: a new game (the logos and the main menu), a save picked in the
	// launcher, or jmp3_start = "CODE:node:yaw:pitch" for tests.
	debug("jmp3: interface loaded");
	syncOptions();
	resetLocations();
	if (ConfMan.hasKey("jmp3_script")) {
		_testPlayer = ConfMan.hasKey("jmp3_test_player") && ConfMan.getBool("jmp3_test_player");
		_testFollow = ConfMan.hasKey("jmp3_test_follow") && ConfMan.getBool("jmp3_test_follow");
		_scriptMode = loadScript(ConfMan.get("jmp3_script"));
	}
	if (ConfMan.hasKey("jmp3_start")) {
		Common::String start = ConfMan.get("jmp3_start");
		Common::StringArray parts = splitString(start, ':');
		if (parts.size() < 2 || !gotoNode(parts[0], atoi(parts[1].c_str()), parts.size() > 2 ? atof(parts[2].c_str()) : 0,
		                                  parts.size() > 3 ? atof(parts[3].c_str()) : 0))
			error("Could not go to start node %s", start.c_str());
		_gameStarted = true;
	} else if (ConfMan.hasKey("save_slot") && loadGameState(ConfMan.getInt("save_slot")).getCode() == Common::kNoError) {
		finishLoad();
	} else {
		_pendingNewGame = true; // from the main loop, after a test script's first command
	}

	while (!shouldQuit()) {
		processEvents();
		if (_scriptMode && !_testPlayer)
			runScriptStep();
		else
			updatePan();
		if (_pendingNewGame) {
			_pendingNewGame = false;
			newGame();
		}
		if (_pendingLoad)
			finishLoad();
		tick();
		updateArthur();
		runIdleHotspots();
		if (_talkRequest) {
			int id = _talkRequest;
			_talkRequest = 0;
			runConversation(id);
		}
		updateCursor();
		updateSprites();
		if (_dirty)
			redraw();
		else
			g_system->updateScreen(); // the mouse cursor only moves on a screen update
		g_system->delayMillis(10);
	}
	return Common::kNoError;
}

bool JMP3Engine::loadInterface() {
	_topBar = loadGraphBMP(kGraphTopBar);
	_bottomBar = loadGraphBMP(kGraphBottomBar);
	// graph.arc 0-27: 32x32 cursors on white. FUN_00409900 picks them by hotspot type.
	for (int i = 0; i < kCursorCount; i++)
		_cursors[i] = loadGraphBMP(i);
	return _topBar && _bottomBar;
}

void JMP3Engine::setCursor(int index) {
	if (index < 0 || index >= kCursorCount || !_cursors[index])
		index = 0;
	if (index == _cursor || !_cursors[index])
		return;
	// 0x453c88 and 0x453cc0: the point of each cursor
	static const byte kHotX[kCursorCount] = {15, 15, 16, 15, 15, 15, 9, 15, 12, 5, 5, 9, 15, 12, 5, 5, 9, 15, 12, 5, 5, 15, 15, 15, 15, 15, 22, 8};
	static const byte kHotY[kCursorCount] = {15, 11, 12, 15, 15, 15, 4, 15, 19, 7, 7, 4, 15, 19, 7, 7, 4, 15, 19, 7, 7, 11, 15, 15, 15, 22, 15, 15};
	_cursor = index;
	const Graphics::Surface *s = _cursors[index];
	CursorMan.replaceCursor(*s, kHotX[index], kHotY[index], _format.RGBToColor(255, 255, 255));
	CursorMan.showMouse(true);
}

int JMP3Engine::handCursor(int type) const {
	// FUN_00409900, the table at 0x4458a0: whose hand it is
	static const byte kHands[21] = {0, 1, 1, 2, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 2, 1, 2, 1};
	const int who = _flags[kFlagDisguise];
	return type < 6 || type > 10 || who < 0 || who >= ARRAYSIZE(kHands) ? type : type + 5 * kHands[who];
}

static bool altHeld() {
	return (g_system->getEventManager()->getModifierState() & Common::KBD_ALT) != 0;
}

void JMP3Engine::updateCursor() {
	// FUN_00409400: the first clickable hotspot under the mouse. With Alt held
	// the hotspots are out of the way and a press always looks around.
	if (_itemDrag || _analysing >= 0 || _mapOpen || _takePair)
		return;
	if (_drawerOpen && (!_inWalk || _menu)) {
		bool corner;
		setCursor(handCursor(drawerSlotAt(_mouse, &corner) >= 0 && corner ? 9 : 7));
		return;
	}
	if (_disguiseOpen && (!_inWalk || _menu)) {
		setCursor(4);
		return;
	}
	if (_menu) {
		setCursor(menuTarget() ? 4 : handCursor(6));
		return;
	}
	const Common::Rect view(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
	int cursor = 0;
	if ((view.contains(_mouse) || _flat) && !_inWalk && !_timeOpen && (_flat || !altHeld())) {
		Common::Point p = mouseNodePoint();
		int i = hotspotAt(p.x, p.y, true);
		if (i >= 0) {
			int type = effectiveType(nodeScript().hotspots[i].type);
			if (type > 0 && type < kCursorCount)
				cursor = handCursor(type);
		}
	} else if (_timeOpen) {
		cursor = handCursor(6);
	}
	setCursor(cursor);
}

Graphics::Surface *JMP3Engine::loadGraphBMP(int index) {
	Common::File f;
	if (!f.open("graph.arc"))
		return nullptr;
	uint32 count = f.readUint32LE();
	if ((uint32)index >= count)
		return nullptr;
	f.seek(4 + index * 4);
	uint32 start = f.readUint32LE();
	uint32 end = (uint32)index + 1 < count ? f.readUint32LE() : (uint32)f.size();
	f.seek(start);
	Common::SeekableReadStream *s = f.readStream(end - start);
	if (!s)
		return nullptr;
	s->seek(28);
	if (s->readUint16LE() == 1) {
		// The dial pieces are 1-bit; BitmapDecoder has no such mode.
		s->seek(18);
		const int w = s->readUint32LE(), h = s->readUint32LE(), pitch = (w + 31) / 32 * 4;
		s->seek(54);
		uint32 colors[2];
		for (uint32 &c : colors) {
			const uint32 v = s->readUint32LE();
			c = _format.RGBToColor((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff);
		}
		Graphics::Surface *out = new Graphics::Surface();
		out->create(w, h, _format);
		Common::Array<byte> row(pitch);
		for (int y = h - 1; y >= 0; y--) {
			s->read(row.data(), pitch);
			for (int x = 0; x < w; x++)
				out->setPixel(x, y, colors[(row[x >> 3] >> (7 - (x & 7))) & 1]);
		}
		delete s;
		return out;
	}
	s->seek(0);
	Image::BitmapDecoder bmp;
	bool ok = bmp.loadStream(*s);
	delete s;
	if (!ok || !bmp.getSurface())
		return nullptr;
	return bmp.getSurface()->convertTo(_format, bmp.getPalette().data(), bmp.getPalette().size());
}

bool JMP3Engine::gotoNode(const Common::String &roomCode, int node, float yaw, float pitch) {
	const Room *room = _exe.findRoom(roomCode);
	if (!room)
		return false;
	look(yaw, pitch);
	return enterNode(*room, node);
}

bool JMP3Engine::enterNode(const Room &room, int node) {
	if (!_solving && (room.code != _nodesCode || !_nodes.isOpen())) {
		// Not by _roomId, which op 0x3d changes ahead of a walk. XX (world 1)
		// has scripts but no pictures.
		_nodesCode = room.code;
		Common::Path arcName(room.code + "nodes.arc");
		if (!_nodes.open(arcName))
			debugC(1, kDebugNav, "No %s", arcName.toString().c_str());
	}
	_worldId = room.worldId;
	_roomId = room.id;
	_roomCode = room.code;
	_node = node;
	_nodeScriptValid = false;
	// FUN_00408e70
	flag(0x16) = 100;
	flag(0x17) = 1;
	flag(0x31) = (int8)_worldId;
	flag(0x33) = (int8)_roomId;
	flag(0x32) = (int8)(_node < 0x80 ? _node : 0);
	_arthurOnce = _arthurMode == 1;
	debug("node %s %d yaw %.1f pitch %.1f", _roomCode.c_str(), _node, _yaw, _pitch);
	_panoLoaded = false;
	runOnEnter();
	if (_solving)
		return true;
	if (!_ambHeld)
		updateAmbience();
	if (!_panoLoaded && _node == node && _worldId == room.worldId && _roomId == room.id && _nodes.isOpen() &&
	    !loadNodeImage(node))
		return false;
	_dirty = true;
	return true;
}

bool JMP3Engine::loadNodeImage(int id) {
	if (_solving) {
		_panoLoaded = true;
		_flat = _still = false;
		return true;
	}
	NodeArchive::Entry entry = {};
	Graphics::Surface *pano = _nodes.isOpen() ? _nodes.loadPanorama(id, _format, entry) : nullptr;
	if (!pano) {
		warning("No panorama %d in %snodes.arc", id, _roomCode.c_str());
		return false;
	}
	clearSprites();
	clearEffects();
	_tiltX = (int16)(entry.id >> 16);
	_tiltZ = (int16)(entry.extra & 0xffff);
	freeSurface(_pano);
	_pano = pano;
	_panoLoaded = true;
	_flat = _still = false; // ops 0x04 and 0x03 set them again
	if (_pano->w > kScreenWidth)
		_gameStarted = true;
	_dirty = true;
	return true;
}

void JMP3Engine::look(float yaw, float pitch) {
	yaw = fmodf(yaw, 360.0f);
	if (yaw < 0)
		yaw += 360.0f;
	_yaw = yaw;
	_pitch = CLIP<float>(pitch, PanoramaView::kMinPitch, PanoramaView::kMaxPitch);
	_dirty = true;
}

static float angleDiff(float a, float b) {
	float d = fmodf(a - b, 360.0f);
	if (d < -180)
		d += 360;
	if (d > 180)
		d -= 360;
	return fabsf(d);
}

bool JMP3Engine::walkForward() {
	const Room *room = currentRoom();
	if (!room)
		return false;
	const Walk *best = nullptr;
	float bestDiff = 46.0f;
	for (const Walk &w : room->walks) {
		if (w.isAnim() || w.fromNode != _node)
			continue;
		float d = angleDiff(w.fromYaw, _yaw);
		if (d < bestDiff) {
			bestDiff = d;
			best = &w;
		}
	}
	if (!best)
		return false;
	Walk w = *best; // playWalk changes the room state
	return playWalk(w);
}

/**
 * Some movies carry spare voice tracks that are switched off (STwheels, SAanim,
 * EFanim); QuickTimeDecoder would play them all. FUN_0040fd80 turns the n-th on.
 */
class MovieDecoder : public Video::QuickTimeDecoder {
public:
	void useLine(int n) {
		int spare = 0, audio = 0;
		const Common::Array<bool> &on = _enabled;
		for (uint i = 0; i < getTrackCountForLines(); i++) {
			VideoDecoder::Track *t = getTrack(i);
			if (!t || t->getTrackType() != VideoDecoder::Track::kTrackTypeAudio)
				continue;
			if (audio < (int)on.size() && !on[audio]) {
				spare++;
				if (spare != n)
					((AudioTrack *)t)->setMute(true);
			}
			audio++;
		}
	}
	void silence() {
		for (uint i = 0; i < getTrackCountForLines(); i++) {
			VideoDecoder::Track *t = getTrack(i);
			if (t && t->getTrackType() == VideoDecoder::Track::kTrackTypeAudio)
				((AudioTrack *)t)->setMute(true);
		}
	}
	bool loadMovie(const Common::String &name) {
		readEnabled(name);
		return loadFile(Common::Path(name));
	}
	int spareTracks() const {
		int n = 0;
		for (bool b : _enabled)
			n += !b;
		return n;
	}

private:
	uint getTrackCountForLines() {
		uint n = 0;
		while (getTrack(n))
			n++;
		return n;
	}
	/** The tkhd flags of the sound tracks, in file order. */
	void readEnabled(const Common::String &name);
	Common::Array<bool> _enabled;
};

void MovieDecoder::readEnabled(const Common::String &name) {
	_enabled.clear();
	Common::File f;
	if (!f.open(Common::Path(name)))
		return;
	// Walk moov / trak / {tkhd, mdia / hdlr}.
	struct Walker {
		Common::File &f;
		Common::Array<bool> &out;
		bool enabled, sound;
		Walker(Common::File &file, Common::Array<bool> &list) : f(file), out(list), enabled(true), sound(false) {}
		void atoms(int64 end, int depth) {
			while (f.pos() + 8 <= end && !f.err()) {
				const int64 at = f.pos();
				int64 size = f.readUint32BE();
				const uint32 tag = f.readUint32BE();
				if (size == 0)
					size = end - at;
				if (size < 8 || depth > 4)
					return;
				if (tag == MKTAG('m', 'o', 'o', 'v') || tag == MKTAG('m', 'd', 'i', 'a')) {
					atoms(at + size, depth + 1);
				} else if (tag == MKTAG('t', 'r', 'a', 'k')) {
					enabled = true;
					sound = false;
					atoms(at + size, depth + 1);
					if (sound)
						out.push_back(enabled);
				} else if (tag == MKTAG('t', 'k', 'h', 'd')) {
					enabled = (f.readUint32BE() & 1) != 0;
				} else if (tag == MKTAG('h', 'd', 'l', 'r') && depth == 4) {
					f.readUint32BE();
					f.readUint32BE();
					sound |= f.readUint32BE() == MKTAG('s', 'o', 'u', 'n');
				}
				f.seek(at + size);
			}
		}
	} walker(f, _enabled);
	walker.atoms(f.size(), 1);
}

bool JMP3Engine::playMovie(const Common::String &movieName, int startFrame, int endFrame, bool centred, Common::Point at, const Walk *pan) {
	if (_solving) {
		_movieHook = nullptr;
		_movieClip = Common::Rect();
		flag(kFlagMovieLine) = flag(kFlagSkipped) = flag(kFlagMovieVoice) = 0;
		_movieSkipped = false;
		return true;
	}
	MovieDecoder video;
	MovieHook *hook = _movieHook;
	_movieHook = nullptr;
	const int line = flag(kFlagMovieLine);
	flag(kFlagMovieLine) = 0;
	flag(kFlagSkipped) = 0;
	if (!video.loadMovie(movieName)) {
		flag(kFlagMovieVoice) = 0;
		warning("Could not open %s", movieName.c_str());
		return false;
	}
	if (_fastVideo) {
		bool ok = (int)video.getFrameCount() > endFrame;
		_movieSkipped = false;
		if (!ok)
			warning("%s has %d frames; asked for %d-%d", movieName.c_str(), video.getFrameCount(), startFrame, endFrame);
		flag(kFlagMovieVoice) = 0;
		video.close();
		return ok;
	}
	video.setOutputPixelFormat(_format);
	video.useLine(line);
	if (line && line <= video.spareTracks())
		_movieVoice = flag(kFlagMovieVoice) != 0;
	const bool heard = !flag(0x17) && at.x < 0 && !centred && pan; // FUN_0040fd00: no picture
	video.setVolume((byte)CLIP<int>(flag(0x16) * 255 / 100, 0, 255));
	float panFrom = 0, panTo = 0;
	const bool panning = pan && flag(0x17) && pan->fromView && pan->toView && pan->endFrame > pan->startFrame;
	if (panning)
		panArc(*pan, panFrom, panTo);
	const bool wasInWalk = _inWalk;
	_inWalk = true;
	const Common::Rect clip = _movieClip;
	_movieClip = Common::Rect();
	if (startFrame > 0)
		video.seekToFrame(startFrame);
	if (endFrame >= 0)
		video.setEndFrame(endFrame + 1);
	video.start();
	_skipVideo = false;
	int shown = 0;
	while (!shouldQuit() && !_skipVideo && !video.endOfVideo()) {
		if (video.needsUpdate()) {
			const Graphics::Surface *frame = video.decodeNextFrame();
			const int at15 = video.getCurFrame();
			if (panning) {
				_yaw = panFrom + (panTo - panFrom) * CLIP((float)(at15 - pan->startFrame) / (pan->endFrame - pan->startFrame), 0.0f, 1.0f);
				updateAmbientPan();
			}
			if (hook && (*hook)(at15))
				break;
			if (frame && !heard) {
				Graphics::Surface *conv = nullptr;
				if (frame->format != _format)
					frame = conv = frame->convertTo(_format);
				if (at.x >= 0) {
					int wd = MIN<int>(frame->w, kScreenWidth - at.x), h = MIN<int>(frame->h, kScreenHeight - at.y);
					_screen.copyRectToSurface(*frame, at.x, at.y, Common::Rect(0, 0, wd, h));
				} else if (centred) {
					int wd = MIN<int>(frame->w, kScreenWidth), h = MIN<int>(frame->h, kScreenHeight);
					_screen.copyRectToSurface(*frame, (kScreenWidth - wd) / 2, (kScreenHeight - h) / 2, Common::Rect(0, 0, wd, h));
				} else {
					Common::Rect part(MIN<int>(frame->w, kViewWidth), MIN<int>(frame->h, kViewHeight));
					if (!clip.isEmpty())
						part.clip(clip);
					if (!part.isEmpty())
						_screen.copyRectToSurface(*frame, kViewX + part.left, kViewY + part.top, part);
				}
				present();
				freeSurface(conv);
				shown++;
			}
		}
		processEvents();
		tick();
		g_system->delayMillis(5);
	}
	_movieSkipped = _skipVideo && !video.endOfVideo();
	if (_movieSkipped)
		flag(kFlagSkipped) = 1;
	flag(kFlagMovieVoice) = 0;
	_movieVoice = false;
	_inWalk = wasInWalk;
	if (panning)
		look(_yaw, _pitch);
	debugC(1, kDebugVideo, "%s %d-%d: %d frames shown%s", movieName.c_str(), startFrame, endFrame, shown,
	       _movieSkipped ? " (skipped)" : "");
	video.close();
	_dirty = true;
	return true;
}

void JMP3Engine::panArc(const Walk &w, float &from, float &to) const {
	// FUN_0040fea0: from the record's first view to its last, the short way.
	from = w.fromYaw - 360.0f;
	to = w.toYaw;
	while (fabsf(to - from) > 180.0f)
		from += 360.0f;
}

void JMP3Engine::syncOptions() {
	_flybys = ConfMan.getBool("flybys");
	_chime = ConfMan.getBool("chime");
	_turboLock = ConfMan.getBool("turbo_lock");
	_arthurMode = ConfMan.getBool("arthur_silent") ? 2 : ConfMan.getBool("arthur_auto") ? 1 : 0;
}

void JMP3Engine::applyGameSettings() {
	Engine::applyGameSettings();
	syncOptions();
}

bool JMP3Engine::turbo() const {
	// FUN_004151a0
	const byte held = Common::KBD_CTRL | (_turboLock ? Common::KBD_CAPS : 0);
	return (g_system->getEventManager()->getModifierState() & held) != 0;
}

bool JMP3Engine::playWalk(const Walk &w) {
	// FUN_0040ca00: the walk first enters the node it leads to (its sounds fade
	// in over the movie), unless it leaves the view to that node.
	debug("walk %d %s%s.mov %d-%d -> room %d node %d", w.id, _roomCode.c_str(), w.isAnim() ? "anim" : "walk",
	      w.startFrame, w.endFrame, w.toRoom, w.toNode);
	turnToWalk(w);
	redraw();
	_walkMovie = currentRoom() ? currentRoom()->code : _roomCode; // op 0x3d may have changed it
	if (w.toView)
		gotoDest(w, 0);
	Common::Array<Walk> run;
	run.push_back(w);
	playRun(run, 0, false, true, true);
	if (w.toView)
		look(w.toYaw, w.toPitch);
	else
		gotoDest(w, 0);
	_dirty = true;
	return true;
}

int JMP3Engine::playRun(const Common::Array<Walk> &run, int first, bool loop, bool ambience, bool walk) {
	if (_solving) {
		flag(kFlagSkipped) = 0;
		return first;
	}
	const Common::String movieName = _walkMovie + (run[0].isAnim() ? "anim.mov" : "walk.mov");
	MovieDecoder video;
	flag(kFlagSkipped) = 0;
	if (!video.loadMovie(movieName)) {
		warning("Could not open %s", movieName.c_str());
		return first;
	}
	const int last = (int)run.size() - 1;
	if (_fastVideo) {
		if ((int)video.getFrameCount() <= run[last].endFrame)
			warning("%s has %d frames; asked for %d", movieName.c_str(), video.getFrameCount(), run[last].endFrame);
		return first;
	}
	video.setOutputPixelFormat(_format);
	video.useLine(0);
	video.setVolume((byte)CLIP<int>(flag(0x16) * 255 / 100, 0, 255));
	if (run[first].startFrame > 0)
		video.seekToFrame(run[first].startFrame);
	auto enterSegment = [&](int i) {
		if (!ambience)
			return;
		// FUN_004100e0: the destination's ambience, over the length of the record.
		const Walk &w = run[i];
		const int node = w.toNode ? w.toNode : (_destList ? _exe.s16(_destList + 2 * i) : 0);
		collectAmbience(w.toRoom ? w.toRoom : _destRoom, node);
		int frames = w.endFrame - w.startFrame + 1;
		applyAmbience(turbo() ? frames / 2 : frames);
	};
	const bool wasInWalk = _inWalk;
	_inWalk = true;
	_skipVideo = false;
	int seg = first, shown = 0;
	bool fast = false;
	enterSegment(seg);
	video.start();
	const uint32 begun = g_system->getMillis();
	while (!shouldQuit() && !_skipVideo) {
		if (video.endOfVideo() || video.getCurFrame() >= run[seg].endFrame) {
			// The end of a record.
			const int next = seg < last ? seg + 1 : loop ? 0 : -1;
			if (next < 0 || walkBlocked(run[next]) ||
			    !(g_system->getEventManager()->getButtonState() & Common::EventManager::LBUTTON))
				break;
			if (next != seg + 1)
				video.seekToFrame(run[next].startFrame);
			seg = next;
			enterSegment(seg);
		}
		const bool wantFast = walk && turbo();
		if (wantFast != fast) {
			fast = wantFast;
			video.setRate(fast ? 2 : 1);
		}
		if (video.needsUpdate()) {
			const Graphics::Surface *frame = video.decodeNextFrame();
			if (flag(0x17) && run[seg].fromView && run[seg].toView && run[seg].endFrame > run[seg].startFrame) {
				float from, to;
				panArc(run[seg], from, to);
				_yaw = from + (to - from) * CLIP((float)(video.getCurFrame() - run[seg].startFrame) / (run[seg].endFrame - run[seg].startFrame), 0.0f, 1.0f);
				updateAmbientPan();
			}
			if (frame && flag(0x17)) {
				Graphics::Surface *conv = nullptr;
				if (frame->format != _format)
					frame = conv = frame->convertTo(_format);
				_screen.copyRectToSurface(*frame, kViewX, kViewY, Common::Rect(0, 0, MIN<int>(frame->w, kViewWidth), MIN<int>(frame->h, kViewHeight)));
				present();
				freeSurface(conv);
			}
			shown++;
		}
		processEvents();
		tick();
		g_system->delayMillis(5);
	}
	if (_skipVideo)
		flag(kFlagSkipped) = 1;
	_inWalk = wasInWalk;
	look(_yaw, _pitch);
	debugC(1, kDebugVideo, "%s run of %d from %d: stopped in %d, %d frames shown in %u ms", movieName.c_str(), run.size(), first, seg, shown,
	       g_system->getMillis() - begun);
	return seg;
}

void JMP3Engine::turnToWalk(const Walk &w) {
	if (w.fromView)
		smoothTurn(w.fromPitch, w.fromYaw); // FUN_0040d6a0
}

void JMP3Engine::smoothTurn(float pitch, float yaw, float forTicks) {
	// FUN_0040d130 -> FUN_0040d220
	if (_fastVideo || _flat || _still || !_pano) {
		if (!flag(40))
			look(yaw, pitch);
		return;
	}
	float from = _yaw - 360.0f;
	while (fabsf(yaw - from) > 180.0f)
		from += 360.0f;
	const float fromPitch = _pitch, dp = pitch - _pitch, dy = yaw - from;
	float ticks = sqrtf(dp * dp + dy * dy) / 3;
	if (ticks >= 1)
		ticks += 10;
	if (forTicks > 0)
		ticks = forTicks;
	if (turbo())
		ticks *= 0.5f;
	const bool ease = ticks >= 15;
	const bool wasInWalk = _inWalk;
	_inWalk = true;
	_skipVideo = false;
	flag(43) = 1;
	const uint32 start = g_system->getMillis();
	while (ticks > 0 && !shouldQuit() && !_skipVideo) {
		const float at = (g_system->getMillis() - start) * 30 / 1000.0f;
		if (at >= ticks)
			break;
		float t = at / ticks;
		if (ease)
			t = t < 0.5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
		if (!flag(40))
			look(from + dy * t, fromPitch + dp * t);
		pumpFrame();
	}
	flag(43) = 0;
	if (!flag(40))
		look(yaw, pitch);
	_inWalk = wasInWalk;
	redraw();
}

void JMP3Engine::updateCamera() {
	float rockX = 0, rockZ = 0;
	if (_rockAmount && _rockPeriod > 0) {
		// FUN_00412080, op 0x0e
		const float w = sinf(((_ticks >> 1) - _rockStart) % _rockPeriod * 6.2831853f / _rockPeriod) * _rockAmount * 0.01f;
		const float phi = (_rockDir - _yaw) * 0.017453292519943295f;
		rockX = sinf(phi) * w;
		rockZ = cosf(phi) * w;
	}
	_view.setCamera(_yaw, _pitch, _tiltX, _tiltZ, rockX, rockZ);
}

void JMP3Engine::viewToPano(int x, int y, int &px, int &py) {
	updateCamera();
	_view.viewToPano(x, y, px, py);
}

void JMP3Engine::redraw() {
	if (_solving)
		return;
	updateAmbientPan();
	if (_blank)
		return;
	if (_flat) {
		// op 0x04: a 640x480 picture with screen-coordinate hotspots (the menus)
		if (_pano)
			_screen.copyRectToSurface(*_pano, 0, 0, Common::Rect(0, 0, MIN<int>(_pano->w, kScreenWidth), MIN<int>(_pano->h, kScreenHeight)));
		viewEffects(Common::Rect(kScreenWidth, kScreenHeight));
		present();
		_dirty = false;
		return;
	}
	if (_topBar)
		_screen.copyRectToSurface(*_topBar, 0, 0, Common::Rect(0, 0, _topBar->w, MIN<int>(_topBar->h, kViewY)));
	if (_bottomBar)
		_screen.copyRectToSurface(*_bottomBar, 0, kViewY + kViewHeight, Common::Rect(0, 0, _bottomBar->w, _bottomBar->h));
	if (_pano && _still)
		_screen.copyRectToSurface(*_pano, kViewX, kViewY, Common::Rect(0, 0, MIN<int>(_pano->w, kViewWidth), MIN<int>(_pano->h, kViewHeight)));
	else if (_pano) {
		updateCamera();
		_view.setFov(_fov);
		_view.render(*_pano, _screen, kViewX, kViewY);
	}
	viewEffects(Common::Rect(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight));
	if (_ropeLine && _pano) {
		// FUN_00413f90 draws it into the panorama
		int x0, y0, x1, y1;
		_view.panoToView(_ropeFrom.x, _ropeFrom.y, x0, y0);
		_view.panoToView(_ropeTo.x, _ropeTo.y, x1, y1);
		const Common::Rect view(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
		Graphics::Surface part = _screen.getSubArea(view);
		for (int d = -1; d <= 1; d++)
			part.drawLine(x0, y0 + d, x1, y1 + d, _format.RGBToColor(96, 72, 40));
	}
	drawBars();
	present();
	_dirty = false;
}

void JMP3Engine::present() {
	if (_solving)
		return;
	g_system->copyRectToScreen(_screen.getPixels(), _screen.pitch, 0, 0, _screen.w, _screen.h);
	g_system->updateScreen();
}

bool JMP3Engine::inputArea(Common::Point p) const {
	if (_flat)
		return Common::Rect(kScreenWidth, kScreenHeight).contains(p);
	return Common::Rect(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight).contains(p);
}

void JMP3Engine::processEvents() {
	// In player mode the test script runs from here, so that it also runs
	// inside movies, conversations and the inventory, like a player's input.
	if (_scriptMode && _testPlayer && !_inScriptStep) {
		_inScriptStep = true;
		runScriptStep();
		_inScriptStep = false;
	}
	barTick(); // an item held in the bowl starts a drag after a while
	Common::Event ev;
	bool walk = false;
	int next = 0;
	char menu = 0;
	while (g_system->getEventManager()->pollEvent(ev)) {
		switch (ev.type) {
		case Common::EVENT_MOUSEMOVE:
			_mouse = ev.mouse;
			barMove(ev.mouse);
			break;
		case Common::EVENT_LBUTTONDOWN:
			_mouse = ev.mouse;
			_clicked = true;
			_buttonDown = true;
			if ((!_inWalk || _menu) && !_flat && barPress(ev.mouse))
				break;
			if (_menu)
				_menuClick = true;
			if (inputArea(ev.mouse) && !_inWalk) {
				// Hotspots act when the button goes down (FUN_00409660); a press
				// beside them turns the view for as long as it is held.
				const Common::Point p = mouseNodePoint();
				if (_flat || (!altHeld() && hotspotAt(p.x, p.y, true) >= 0)) {
					_pendingClick = ev.mouse;
					_hasPendingClick = true;
				} else {
					_leftDown = true;
					_lastLookTime = g_system->getMillis();
				}
			}
			break;
		case Common::EVENT_LBUTTONUP:
			_mouse = ev.mouse;
			_buttonDown = false;
			barRelease(ev.mouse);
			_leftDown = false;
			break;
		case Common::EVENT_KEYDOWN:
			switch (ev.kbd.keycode) {
			case Common::KEYCODE_LEFT: _keyPanX = -1; break;
			case Common::KEYCODE_RIGHT: _keyPanX = 1; break;
			case Common::KEYCODE_PAGEUP: _keyPanY = -1; break;
			case Common::KEYCODE_PAGEDOWN: _keyPanY = 1; break;
			case Common::KEYCODE_UP: walk = true; break;
			case Common::KEYCODE_ESCAPE:
				_skipVideo = true;
				if (_menu)
					stopVoice();
				break;
			case Common::KEYCODE_1: case Common::KEYCODE_2: case Common::KEYCODE_3:
			case Common::KEYCODE_4: case Common::KEYCODE_5: case Common::KEYCODE_6:
			case Common::KEYCODE_7: case Common::KEYCODE_8: case Common::KEYCODE_9:
				_menuKey = ev.kbd.keycode - Common::KEYCODE_0;
				break;
			case Common::KEYCODE_SPACE:
				if (_menu)
					stopVoice();
				else if (!_inWalk)
					next = (ev.kbd.flags & Common::KBD_SHIFT) ? -1 : 1;
				break;
			case Common::KEYCODE_o:
			case Common::KEYCODE_s:
				// The shortcuts of the original's File menu
				if ((ev.kbd.flags & Common::KBD_CTRL) && !ev.kbdRepeat && !_inWalk && _gameStarted)
					menu = ev.kbd.keycode == Common::KEYCODE_o ? 'o' : 's';
				break;
			default: break;
			}
			break;
		case Common::EVENT_KEYUP:
			switch (ev.kbd.keycode) {
			case Common::KEYCODE_LEFT:
			case Common::KEYCODE_RIGHT: _keyPanX = 0; break;
			case Common::KEYCODE_PAGEUP:
			case Common::KEYCODE_PAGEDOWN: _keyPanY = 0; break;
			default: break;
			}
			break;
		default:
			break;
		}
	}
	if (_pendingAnalysis >= 0 && (!_inWalk || _menu)) {
		const int16 item = _pendingAnalysis;
		_pendingAnalysis = -1;
		analyseItem(item);
	}
	if (menu && !_inWalk) {
		if (_testSlot >= 0)
			testSaveLoad(menu == 's');
		else if (menu == 'o')
			loadGameDialog();
		else
			saveGameDialog();
	}
	if (next && !_inWalk)
		nextHotspot(next < 0);
	// Walks start from the main loop only, never from inside a walk.
	if ((walk || _hasPendingClick || _hasPendingUse) && !_inWalk) {
		_inWalk = true;
		if (_hasPendingUse)
			useItem(_pendingUse, _pendingUseItem);
		else if (_hasPendingClick)
			clickView(_pendingClick);
		else
			walkForward();
		_hasPendingClick = _hasPendingUse = false;
		_inWalk = false;
		if (!_buttonDown)
			_leftDown = false;
	}
}

void JMP3Engine::nextHotspot(bool back) {
	// FUN_0040cdd0 and FUN_0040cf30 (Space): face the nearest way on, person or
	// thing to use, or the next one when facing one already.
	if (_flat || _still || !_pano)
		return;
	struct View {
		float yaw, pitch;
	};
	Common::Array<View> views;
	const NodeScript &ns = nodeScript();
	for (const Hotspot &h : ns.hotspots) {
		if (h.cond == -1 || !testFlag(h.cond) || h.rects.empty() || views.size() >= 50)
			continue;
		const int type = effectiveType(h.type);
		if (!((type > 0 && type < 7) || type == 9))
			continue;
		const Common::Rect &r = h.rects[0];
		const int px = (r.left + r.right) / 2 % kPanoWidth, py = (r.top + r.bottom) / 2;
		// FUN_00415220: the view with that point in its middle
		View v = {px * 360.0f / kPanoWidth - 180.0f, py * 180.0f / kPanoHeight - 90.0f};
		for (int i = 0; i < 10; i++) {
			int cx, cy;
			_view.setCamera(v.yaw, v.pitch, _tiltX, _tiltZ, 0, 0);
			_view.viewToPano(kViewWidth / 2, kViewHeight / 2, cx, cy);
			int dx = px - cx % kPanoWidth;
			if (dx > kPanoWidth / 2)
				dx -= kPanoWidth;
			if (dx < -kPanoWidth / 2)
				dx += kPanoWidth;
			if (!dx && py == cy)
				break;
			v.yaw += dx / 5.0f;
			v.pitch = CLIP(v.pitch + (py - cy) / 5.0f, -89.0f, 89.0f);
		}
		v.yaw = fmodf(v.yaw + 720.0f, 360.0f);
		v.pitch = CLIP(v.pitch, -80.0f, 60.0f);
		uint at = 0;
		while (at < views.size() && (views[at].yaw < v.yaw || (views[at].yaw == v.yaw && views[at].pitch < v.pitch)))
			at++;
		views.insert_at(at, v);
	}
	updateCamera();
	if (views.empty())
		return;
	int best = 0;
	int bestYaw = 360, bestPitch = 99;
	for (uint i = 0; i < views.size(); i++) {
		const int dy = (int)angleDiff(views[i].yaw, _yaw), dp = (int)fabsf(views[i].pitch - _pitch);
		if (dy < bestYaw || (dy == bestYaw && dy == 0 && dp < bestPitch)) {
			best = i;
			bestYaw = dy;
			bestPitch = dp;
		}
	}
	if (!bestYaw && !bestPitch)
		best = (best + (back ? (int)views.size() - 1 : 1)) % views.size();
	debug("next hotspot: %d of %d, yaw %.1f pitch %.1f", best + 1, views.size(), views[best].yaw, views[best].pitch);
	smoothTurn(views[best].pitch, views[best].yaw);
}

void JMP3Engine::dragRope(uint32 args) {
	// Op 0x29, FUN_004147f0: a line from a point of the panorama to the cursor
	// for as long as the button is held; the item is used where it is let go.
	const Common::Point from(_exe.s16(args), _exe.s16(args + 2));
	const int16 item = _exe.s16(args + 4);
	const float lo = _exe.s16(args + 6), hi = _exe.s16(args + 8);
	debug("rope from %d,%d, item %d", from.x, from.y, item);
	if (_fastVideo) {
		// a test: let go over the first place that takes it
		const Common::Array<Hotspot> spots = nodeScript().hotspots;
		for (const Hotspot &h : spots) {
			if (h.cond != -1 && testFlag(h.cond) && -200 - h.type == item) {
				runActions(h.actions);
				return;
			}
		}
		return;
	}
	setCursor(handCursor(8));
	_ropeLine = true;
	_ropeFrom = from;
	const bool wasInWalk = _inWalk;
	_inWalk = true;
	Common::Point at = _mouse;
	uint32 last = g_system->getMillis();
	while (_buttonDown && !shouldQuit()) {
		processEvents();
		tick();
		const uint32 now = g_system->getMillis();
		const float steps = (now - last) * 15 / 1000.0f;
		last = now;
		float dp = 0, dy = 0;
		if (_mouse.y > 0x158)
			dp = (_mouse.y - 0x158) * 0.05f;
		if (_mouse.y < 0x40)
			dp = (_mouse.y - 0x40) * 0.05f;
		if (_mouse.x > 0x260)
			dy = (_mouse.x - 0x260) * 0.05f;
		if (_mouse.x < 0x20)
			dy = (_mouse.x - 0x20) * 0.05f;
		if (dp || dy)
			look(_yaw + CLIP(dy, -3.0f, 3.0f) * steps, CLIP(_pitch + CLIP(dp, -3.0f, 3.0f) * steps, lo, hi));
		at = _mouse;
		int px, py;
		viewToPano(at.x - kViewX, at.y - kViewY, px, py);
		if (Common::Point(px, py) != _ropeTo)
			_dirty = true;
		_ropeTo = Common::Point(px, py);
		updateSprites();
		if (_dirty)
			redraw();
		else
			g_system->updateScreen();
		g_system->delayMillis(10);
	}
	_ropeLine = false;
	_dirty = true;
	const int i = dropTarget(at, item);
	debug("rope: let go at %d,%d: hotspot %d", at.x, at.y, i);
	if (i >= 0) {
		const uint32 actions = nodeScript().hotspots[i].actions;
		runActions(actions);
	}
	_inWalk = wasInWalk;
}

void JMP3Engine::updatePan() {
	float dYaw = _keyPanX * kKeyPanSpeed, dPitch = _keyPanY * kKeyPanSpeed;
	uint32 now = g_system->getMillis();
	if (_flat || _still) {
		_lastLookTime = now;
		return;
	}
	if (_leftDown && !_inWalk) {
		float dt = MIN<uint32>(now - _lastLookTime, 100) / 1000.0f;
		int dx = _mouse.x - (kViewX + kViewWidth / 2), dy = _mouse.y - (kViewY + kViewHeight / 2);
		auto rate = [](int d, int half) {
			int a = ABS(d) - kLookDeadZone;
			if (a <= 0)
				return 0.0f;
			float r = MIN<float>(1.0f, (float)a / (half - kLookDeadZone));
			return (d < 0 ? -1.0f : 1.0f) * r * r * kLookMaxDegPerSec; // slow near the centre, fast at the edge
		};
		dYaw += rate(dx, kViewWidth / 2) * dt;
		dPitch += rate(dy, kViewHeight / 2) * dt;
	}
	_lastLookTime = now;
	if (dYaw != 0 || dPitch != 0)
		look(_yaw + dYaw, _pitch + dPitch);
}

bool JMP3Engine::saveShot(const Common::String &path) {
	Common::DumpFile out;
	Common::FSNode node(Common::Path::fromConfig(path));
	// Relative names go next to the test script (the run folder).
	if (!path.contains(':') && !path.hasPrefix("/") && !path.hasPrefix("\\") && _shotDir.isDirectory())
		node = _shotDir.getChild(path);
	if (!out.open(node)) {
		warning("Could not write %s", path.c_str());
		return false;
	}
	bool ok = Image::writePNG(out, _screen);
	debug("shot %s %s", path.c_str(), ok ? "ok" : "failed");
	return ok;
}

// ---------------------------------------------------------------------------
// Test script: ScummVM config key jmp3_script names a text file with one
// command per line, run by the headless test runner. # starts a comment.
//   goto <room> <node> [yaw] [pitch]   look <yaw> [pitch]   forward
//   walk <id>   shot <png path>   wait <ms>   where   quit
//   hotspots   click <x> <y>   clickspot <index>   flag <n> [value]
// ---------------------------------------------------------------------------

bool JMP3Engine::loadScript(const Common::String &path) {
	Common::FSNode node(Common::Path::fromConfig(path));
	if (!node.exists()) {
		warning("Could not open test script %s", path.c_str());
		return false;
	}
	_scriptPath = path;
	_shotDir = node.getParent();
	readScriptLines(!_testFollow);
	debug("script %s: %d commands%s%s", path.c_str(), _script.size(), _testPlayer ? ", player mode" : "",
	      _testFollow ? ", follow" : "");
	return true;
}

void JMP3Engine::readScriptLines(bool all) {
	// Reads the lines added since the last read; without "all" only whole
	// lines, as the file may be half written.
	Common::File f;
	if (!f.open(Common::FSNode(Common::Path::fromConfig(_scriptPath))))
		return;
	const int64 size = f.size();
	if (size <= (int64)_scriptBytes)
		return;
	f.seek(_scriptBytes);
	const uint32 n = (uint32)(size - _scriptBytes);
	Common::Array<char> buf(n);
	f.read(buf.data(), n);
	uint32 end = n;
	if (!all)
		while (end > 0 && buf[end - 1] != '\n')
			end--;
	_scriptBytes += end;
	Common::String line;
	for (uint32 i = 0; i <= end; i++) {
		if (i == end || buf[i] == '\n') {
			line.trim();
			if (!line.empty() && line[0] != '#')
				_script.push_back(line);
			line.clear();
		} else {
			line += buf[i];
		}
	}
}

bool JMP3Engine::testEvent(const Common::StringArray &a) {
	// ev move|down|up <x> <y>: the mouse (left button); ev key|hold|release <name> [ctrl] [shift]:
	// a key press, or a key held down until released
	Common::EventManager *em = g_system->getEventManager();
	Common::Event ev;
	if ((a[1] == "move" || a[1] == "down" || a[1] == "up") && a.size() >= 4) {
		ev.type = a[1] == "move" ? Common::EVENT_MOUSEMOVE : a[1] == "down" ? Common::EVENT_LBUTTONDOWN : Common::EVENT_LBUTTONUP;
		ev.mouse = Common::Point(atoi(a[2].c_str()), atoi(a[3].c_str()));
		g_system->warpMouse(ev.mouse.x, ev.mouse.y);
		em->pushEvent(ev);
		return true;
	}
	if ((a[1] != "key" && a[1] != "hold" && a[1] != "release") || a.size() < 3)
		return false;
	const Common::String &k = a[2];
	Common::KeyCode code = Common::KEYCODE_INVALID;
	uint16 ascii = 0;
	if (k == "esc") code = Common::KEYCODE_ESCAPE, ascii = 27;
	else if (k == "space") code = Common::KEYCODE_SPACE, ascii = ' ';
	else if (k == "enter") code = Common::KEYCODE_RETURN, ascii = 13;
	else if (k == "up") code = Common::KEYCODE_UP;
	else if (k == "down") code = Common::KEYCODE_DOWN;
	else if (k == "left") code = Common::KEYCODE_LEFT;
	else if (k == "right") code = Common::KEYCODE_RIGHT;
	else if (k == "pgup") code = Common::KEYCODE_PAGEUP;
	else if (k == "pgdn") code = Common::KEYCODE_PAGEDOWN;
	else if (k.size() == 1 && Common::isDigit(k[0])) code = (Common::KeyCode)(Common::KEYCODE_0 + k[0] - '0'), ascii = k[0];
	else if (k.size() == 1 && Common::isLower(k[0])) code = (Common::KeyCode)(Common::KEYCODE_a + k[0] - 'a'), ascii = k[0];
	if (code == Common::KEYCODE_INVALID)
		return false;
	byte flags = 0;
	for (uint i = 3; i < a.size(); i++)
		flags |= a[i] == "ctrl" ? Common::KBD_CTRL : a[i] == "shift" ? Common::KBD_SHIFT : 0;
	ev.kbd = Common::KeyState(code, ascii, flags);
	if (a[1] != "release") {
		ev.type = Common::EVENT_KEYDOWN;
		em->pushEvent(ev);
	}
	if (a[1] != "hold") {
		ev.type = Common::EVENT_KEYUP;
		em->pushEvent(ev);
	}
	return true;
}

bool JMP3Engine::testSaveLoad(bool save) {
	// Stands in for ScummVM's save and load dialogs, which a headless run
	// cannot use: the slot comes from the test script's "slot N".
	if (save) {
		const bool ok = saveGameState(_testSlot, Common::String::format("slot %d", _testSlot)).getCode() == Common::kNoError;
		debug("saved slot %d: %s", _testSlot, ok ? "ok" : "failed");
		return ok;
	}
	const bool ok = loadGameState(_testSlot).getCode() == Common::kNoError;
	debug("loaded slot %d: %s", _testSlot, ok ? "ok" : "failed");
	return ok;
}

void JMP3Engine::runScriptStep() {
	if (!_testPlayer)
		updateSprites();
	if (g_system->getMillis() < _scriptWaitUntil)
		return;
	if (_dirty && !_testPlayer)
		redraw();
	if (_scriptPos >= _script.size() && _testFollow)
		readScriptLines(false);
	if (_scriptPos >= _script.size()) {
		if (!_testFollow) {
			debug("script done");
			quitGame();
		}
		return;
	}
	Common::String line = _script[_scriptPos++];
	Common::StringArray a = splitString(line, ' ');
	if (a.empty())
		return;
	debug("> %s", line.c_str());
	const Common::String &cmd = a[0];
	bool ok = true;
	// Player mode: input, waits, screenshots and reads only.
	static const char *const kPlayerCommands[] = {"ev", "slot", "wait", "shot", "menushot", "warpshot", "where",
	                                              "items", "hotspots", "walks", "diff", "flag", "quit", nullptr};
	if (_testPlayer) {
		bool allowed = !(cmd == "flag" && a.size() >= 3);
		bool listed = false;
		for (int i = 0; kPlayerCommands[i]; i++)
			listed = listed || cmd == kPlayerCommands[i];
		if (!allowed || !listed) {
			debug("REFUSED in player mode: %s", line.c_str());
			return;
		}
	}
	if (cmd == "ev" && a.size() >= 2) {
		ok = testEvent(a);
	} else if (cmd == "slot" && a.size() >= 2) {
		_testSlot = atoi(a[1].c_str());
	} else if (cmd == "goto" && a.size() >= 3) {
		ok = gotoNode(a[1], atoi(a[2].c_str()), a.size() > 3 ? atof(a[3].c_str()) : _yaw, a.size() > 4 ? atof(a[4].c_str()) : 0);
	} else if (cmd == "look" && a.size() >= 2) {
		look(atof(a[1].c_str()), a.size() > 2 ? atof(a[2].c_str()) : _pitch);
	} else if (cmd == "forward") {
		ok = walkForward();
	} else if (cmd == "walk" && a.size() >= 2) {
		ok = false;
		const Room *room = currentRoom();
		int id = atoi(a[1].c_str());
		if (room) {
			for (const Walk &w : room->walks) {
				if (w.id == id && w.fromNode == _node) {
					Walk copy = w;
					ok = playWalk(copy);
					break;
				}
			}
		}
	} else if (cmd == "shot" && a.size() >= 2) {
		if (_dirty && !(_testPlayer && _inWalk)) // not over a movie frame
			redraw();
		ok = saveShot(a[1]);
	} else if (cmd == "wait" && a.size() >= 2) {
		_scriptWaitUntil = g_system->getMillis() + atoi(a[1].c_str());
	} else if (cmd == "bench") {
		// bench [frames]: time a full panorama redraw while turning
		int n = a.size() > 1 ? atoi(a[1].c_str()) : 60;
		uint32 t0 = g_system->getMillis();
		for (int i = 0; i < n; i++) {
			look(_yaw + 3.0f, _pitch);
			redraw();
		}
		debug("bench: %d frames in %u ms", n, g_system->getMillis() - t0);
	} else if (cmd == "explore") {
		// explore [minNodes] [shots]
		_ignoreBlocking = true;
		ok = explore(a.size() > 1 ? atoi(a[1].c_str()) : 0, a.size() > 2 && a[2] == "shots");
		_ignoreBlocking = false;
	} else if (cmd == "solve") {
		ok = solve(a);
	} else if (cmd == "diff") {
		solverDiff();
	} else if (cmd == "hotspots") {
		listHotspots();
	} else if (cmd == "walks") {
		if (const Room *r = currentRoom())
			for (const Walk &w : r->walks)
				debug("walk %d: %d:%d (%.1f,%.1f) -> %d:%d (%.1f,%.1f) frames %d-%d", w.id, w.fromRoom, w.fromNode,
				      w.fromYaw, w.fromPitch, w.toRoom, w.toNode, w.toYaw, w.toPitch, w.startFrame, w.endFrame);
	} else if (cmd == "mouse" && a.size() >= 3) {
		// mouse <x> <y>: move the cursor (hover effects)
		_mouse = Common::Point(atoi(a[1].c_str()), atoi(a[2].c_str()));
		barMove(_mouse);
		_dirty = true;
	} else if (cmd == "press" && a.size() >= 3) {
		// press <x> <y>: a click on the bottom bar or a popup (screen coordinates)
		Common::Point p(atoi(a[1].c_str()), atoi(a[2].c_str()));
		ok = barPress(p);
		barRelease(p);
	} else if (cmd == "click" && a.size() >= 3) {
		ok = clickView(Common::Point(atoi(a[1].c_str()), atoi(a[2].c_str())));
	} else if (cmd == "clickspot" && a.size() >= 2) {
		Common::Point p;
		const int i = atoi(a[1].c_str());
		Common::Point at;
		if (i >= 0 && i < (int)nodeScript().hotspots.size() && solverPoint(i, nullptr, -1, at))
			ok = solverFace(at, p) && clickView(p);
		else
			ok = hotspotScreenCentre(i, p) && clickView(p);
	} else if (cmd == "flag" && a.size() >= 2) {
		if (a.size() >= 3)
			flag(atoi(a[1].c_str())) = (int8)atoi(a[2].c_str());
		_dirty = true;
		debug("flag %d = %d", atoi(a[1].c_str()), flag(atoi(a[1].c_str())));
	} else if (cmd == "choose") {
		// choose n...: menu picks (1-based) for the next conversation
		Common::Array<int> picks;
		for (uint i = 1; i < a.size(); i++)
			picks.push_back(atoi(a[i].c_str()));
		queueChoices(picks);
	} else if (cmd == "say") {
		// say word...: the menu lines to pick next (part of the line, _ for a
		// space), itemN to hand over an item, suitN to change, takeN to capture
		_convWords = a;
		_convWords.remove_at(0);
	} else if (cmd == "wear" && a.size() >= 2) {
		const Common::Array<int16> slots = disguiseSlots();
		ok = false;
		for (uint i = 0; i < slots.size() && !ok; i++)
			ok = slots[i] == atoi(a[1].c_str()) && pickDisguise(i);
	} else if (cmd == "menushot" && a.size() >= 2) {
		_menuShot = a[1]; // saved when the next conversation menu opens
	} else if (cmd == "talk" && a.size() >= 2) {
		runConversation(atoi(a[1].c_str()));
	} else if (cmd == "fast" && a.size() >= 2) {
		_fastVideo = a[1] == "on";
	} else if (cmd == "give" && a.size() >= 2) {
		addItem(atoi(a[1].c_str()));
	} else if (cmd == "select" && a.size() >= 2) {
		selectItem(atoi(a[1].c_str()));
	} else if (cmd == "button" && a.size() >= 2) {
		_buttonDown = a[1] == "down";
	} else if (cmd == "next") {
		nextHotspot(a.size() > 1 && a[1] == "back");
	} else if (cmd == "analyse" && a.size() >= 2) {
		analyseItem(atoi(a[1].c_str()));
	} else if (cmd == "tunnelmap") {
		tunnelMap();
	} else if (cmd == "timepanel") {
		openTimePanel(a.size() < 2 || a[1] != "off");
	} else if (cmd == "block" && a.size() >= 2) {
		runBlock(0, 0, atoi(a[1].c_str()));
	} else if (cmd == "suit" && a.size() >= 2) {
		// suit on|off opens or closes the disguise picker; suit <slot> picks one
		if (a[1] == "on" || a[1] == "off")
			openDisguises(a[1] == "on");
		else
			ok = pickDisguise(atoi(a[1].c_str()));
	} else if (cmd == "drawer" && a.size() >= 2) {
		openDrawer(a[1] == "on");
	} else if (cmd == "usespot" && a.size() >= 3) {
		// usespot <hotspot> <item>: drop the item on that hotspot's screen centre
		Common::Point p;
		ok = hotspotScreenCentre(atoi(a[1].c_str()), p) && useItem(p, atoi(a[2].c_str()));
	} else if (cmd == "items") {
		Common::String s;
		for (int16 i : _items)
			s += Common::String::format(" %d", i);
		debug("items:%s; selected %d", s.c_str(), selectedItem());
	} else if (cmd == "newgame") {
		newGame();
	} else if (cmd == "save" && a.size() >= 2) {
		ok = saveGameState(atoi(a[1].c_str()), "test").getCode() == Common::kNoError;
	} else if (cmd == "load" && a.size() >= 2) {
		ok = loadGameState(atoi(a[1].c_str())).getCode() == Common::kNoError;
		if (ok)
			finishLoad();
	} else if (cmd == "warpshot" && a.size() >= 2) {
		_warpShot = a[1];
	} else if (cmd == "jump" && a.size() >= 2) {
		ok = timeJump(atoi(a[1].c_str()));
	} else if (cmd == "where") {
		debug("where %s %d yaw %.1f pitch %.1f", _roomCode.c_str(), _node, _yaw, _pitch);
	} else if (cmd == "quit") {
		_scriptPos = _script.size();
		if (_testFollow)
			quitGame();
	} else {
		ok = false;
	}
	if (!ok)
		debug("FAILED: %s", line.c_str());
}

} // End of namespace JMP3
