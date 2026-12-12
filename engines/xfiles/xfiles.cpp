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
 * Portions ported from Shiloh (https://github.com/Asterber/shiloh, commit e3dfde0),
 * Copyright (c) 2026 The Shiloh contributors, licensed MIT OR Apache-2.0.
 * See engines/xfiles/SHILOH-LICENSE-MIT.txt. Changed: translated from Rust to C++ for ScummVM.
 */

#include "xfiles/world/moviehot.h"
#include "audio/audiostream.h"
#include "common/config-manager.h"
#include "common/debug.h"
#include "common/events.h"
#include "common/file.h"
#include "common/keyboard.h"
#include "common/savefile.h"
#include "common/system.h"
#include "common/translation.h"
#include "engines/util.h"
#include "graphics/cursorman.h"
#include "graphics/pixelformat.h"
#include "gui/saveload.h"

#include "xfiles/detection.h"
#include "xfiles/front/altkeys.h"
#include "xfiles/front/avsync.h"
#include "xfiles/front/computer.h"
#include "xfiles/front/doc.h"
#include "xfiles/front/text.h"
#include "xfiles/front/front.h"
#include "xfiles/front/host.h"
#include "xfiles/front/intro.h"
#include "xfiles/front/script.h"
#include "xfiles/hdb.h"
#include "xfiles/save.h"
#include "xfiles/selftest.h"
#include "xfiles/vfs.h"
#include "xfiles/xfiles.h"

namespace XFiles {

/** ScummVM's mixer pulls the software mixer (Shiloh's SDL audio callback, bin/xf.rs `mixer::Out`). */
class MixStream : public Audio::AudioStream {
public:
	MixStream(uint32 rate) { _mix.rate = rate; _mix.volume = 1.0f; }
	int readBuffer(int16 *buffer, const int numSamples) override {
		Common::StackLock l(_lock);
		_mix.fill(buffer, (uint)numSamples);
		return numSamples;
	}
	bool isStereo() const override { return true; }
	int getRate() const override { return (int)_mix.rate; }
	bool endOfData() const override { return false; }
	void sync(const Common::Array<AudioCue> &cues, float volume) {
		Common::StackLock l(_lock);
		_mix.sync(cues);
		_mix.volume = volume;
	}

private:
	Common::Mutex _lock;
	Mix _mix;
};

XFilesEngine::XFilesEngine(OSystem *syst, const ADGameDescription *desc)
	: Engine(syst), _desc(desc), _sess(nullptr), _mix(nullptr), _pointer(kPointerArrow), _quit(false), _ctlPos(0), _ctlSeq(0), _ctlPlayer(false) {
}

XFilesEngine::~XFilesEngine() {
	delete _sess;
	_screen.free();
	textFacesFree();
	docFacesFree();
	computerCachesFree();
}

bool XFilesEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher || f == kSupportsLoadingDuringRuntime || f == kSupportsSavingDuringRuntime;
}

/** ScummVM key → the Windows virtual-key code the game receives (front/host.rs `vk`, H174). */
static Opt<uint32> vkOf(const Common::KeyState &k) {
	switch (k.keycode) {
	case Common::KEYCODE_RETURN:
	case Common::KEYCODE_KP_ENTER:
		return Opt<uint32>(0x0d);
	case Common::KEYCODE_BACKSPACE:
		return Opt<uint32>(0x08);
	case Common::KEYCODE_TAB:
		return Opt<uint32>(0x09);
	case Common::KEYCODE_SPACE:
		return Opt<uint32>(0x20);
	case Common::KEYCODE_DELETE:
		return Opt<uint32>(0x2e);
	case Common::KEYCODE_ESCAPE:
		return Opt<uint32>(0x1b);
	case Common::KEYCODE_UP:
		return Opt<uint32>(0x26);
	case Common::KEYCODE_DOWN:
		return Opt<uint32>(0x28);
	case Common::KEYCODE_MINUS:
	case Common::KEYCODE_KP_MINUS:
		return Opt<uint32>(0xbd);
	case Common::KEYCODE_PERIOD:
	case Common::KEYCODE_KP_PERIOD:
		return Opt<uint32>(0xbe);
	case Common::KEYCODE_COMMA:
		return Opt<uint32>(0xbc);
	default:
		break;
	}
	if (k.keycode >= Common::KEYCODE_a && k.keycode <= Common::KEYCODE_z)
		return Opt<uint32>(0x41 + (k.keycode - Common::KEYCODE_a));
	if (k.keycode >= Common::KEYCODE_0 && k.keycode <= Common::KEYCODE_9)
		return Opt<uint32>(0x30 + (k.keycode - Common::KEYCODE_0));
	if (k.keycode >= Common::KEYCODE_KP0 && k.keycode <= Common::KEYCODE_KP9)
		return Opt<uint32>(0x30 + (k.keycode - Common::KEYCODE_KP0));
	return Opt<uint32>();
}

static Opt<Tup2<int32, int32> > picturePoint(const Common::Point &p) {
	if (p.x < 0 || p.y < 0 || p.x >= 640 || p.y >= 480)
		return Opt<Tup2<int32, int32> >();
	return Opt<Tup2<int32, int32> >(Tup2<int32, int32>(p.x, p.y));
}

// A small arrow and hand for ScummVM's pointer where the game draws no cursor of its own (Shiloh uses the system ones).
static const char *const ARROW[] = {
	"X..........",
	"XX.........",
	"XOX........",
	"XOOX.......",
	"XOOOX......",
	"XOOOOX.....",
	"XOOOOOX....",
	"XOOOOOOX...",
	"XOOOOOOOX..",
	"XOOOOOOOOX.",
	"XOOOOOXXXXX",
	"XOOXOOX....",
	"XOX.XOOX...",
	"XX..XOOX...",
	"X....XOOX..",
	".....XOOX..",
	"......XX...",
};
static const char *const HAND[] = {
	"....XX.........",
	"...XOOX........",
	"...XOOX........",
	"...XOOX........",
	"...XOOXXX......",
	"...XOOXOOXXX...",
	"...XOOXOOXOOXX.",
	"XXXXOOXOOXOOXOX",
	"XOOXOOOOOOOOXOX",
	"XOOOOOOOOOOOOOX",
	".XOOOOOOOOOOOOX",
	"..XOOOOOOOOOOX.",
	"..XOOOOOOOOOOX.",
	"...XOOOOOOOOX..",
	"...XOOOOOOOOX..",
};

void XFilesEngine::setPointer(PointerShape p) {
	if (p == _pointer)
		return;
	_pointer = p;
	if (p == kPointerHidden) {
		CursorMan.showMouse(false);
		return;
	}
	const char *const *src = p == kPointerHand ? HAND : ARROW;
	uint h = p == kPointerHand ? ARRAYSIZE(HAND) : ARRAYSIZE(ARROW);
	uint w = strlen(src[0]);
	Graphics::PixelFormat fmt(4, 8, 8, 8, 8, 24, 16, 8, 0);
	Common::Array<uint32> px(w * h);
	for (uint y = 0; y < h; y++)
		for (uint x = 0; x < w; x++) {
			char c = src[y][x];
			px[y * w + x] = c == 'X' ? fmt.ARGBToColor(255, 0, 0, 0) : c == 'O' ? fmt.ARGBToColor(255, 255, 255, 255) : 0;
		}
	CursorMan.replaceCursor(px.data(), w, h, p == kPointerHand ? 5 : 0, 0, 0, &fmt);
	CursorMan.showMouse(true);
}

void XFilesEngine::reloadFrom(const Common::SharedPtr<Hdb> &g, bool load) {
	_keep.push_back(g);
	_sess->reload(*g, load);
}

/** bin/xf.rs `host_request`: the menu's New / Quit and the load screen's Load (H403 / H404). True = quit. */
bool XFilesEngine::hostRequestLoop() {
	Opt<HostReq> req = hostRequest(*_sess);
	if (!req)
		return false;
	if (req->tag == HostReq::kHostReqQuit)
		return true;
	if (req->tag == HostReq::kHostReqNew) {
		Common::String err;
		Common::SharedPtr<Hdb> g = Hdb::open(_data.appendComponent("XFiles.gam"), &err);
		if (g)
			reloadFrom(g, false);
		else
			warning("xfiles: %s", err.c_str());
		return false;
	}
	// a slot of the game's own save screen: a savefile (front.h Slots)
	Common::String name = req->path.toString('/');
	Common::InSaveFile *in = _saveFileMan->openForLoading(name);
	if (!in) {
		warning("xfiles: %s: cannot open", name.c_str());
		return false;
	}
	Bytes b;
	b.resize((uint)in->size());
	if (!b.empty())
		in->read(b.data(), b.size());
	delete in;
	reloadFrom(Hdb::fromBytes(b), true);
	return false;
}

void XFilesEngine::present() {
	Bytes fb = _sess->render();
	const Graphics::PixelFormat &f = _screen.format;
	for (int y = 0; y < 480; y++) {
		uint32 *row = (uint32 *)_screen.getBasePtr(0, y);
		const byte *src = fb.data() + y * 640 * 3;
		for (int x = 0; x < 640; x++, src += 3)
			row[x] = f.RGBToColor(src[0], src[1], src[2]);
	}
	_system->copyRectToScreen(_screen.getPixels(), _screen.pitch, 0, 0, 640, 480);
	_system->updateScreen();
}

void XFilesEngine::handleEvents() {
	Common::Event e;
	while (_system->getEventManager()->pollEvent(e)) {
		switch (e.type) {
		case Common::EVENT_QUIT:
		case Common::EVENT_RETURN_TO_LAUNCHER:
			_quit = true;
			break;
		case Common::EVENT_MOUSEMOVE:
			setPointer(hostMotion(*_sess, picturePoint(e.mouse)));
			break;
		case Common::EVENT_LBUTTONDOWN:
			hostButton(*_sess, kButtonLeft, picturePoint(e.mouse));
			break;
		case Common::EVENT_RBUTTONDOWN:
			hostButton(*_sess, kButtonRight, picturePoint(e.mouse));
			break;
		case Common::EVENT_LBUTTONUP:
			hostRelease(*_sess, kButtonLeft, picturePoint(e.mouse));
			break;
		case Common::EVENT_RBUTTONUP:
			hostRelease(*_sess, kButtonRight, picturePoint(e.mouse));
			break;
		case Common::EVENT_WHEELUP:
			hostWheel(*_sess, picturePoint(e.mouse), -1);
			break;
		case Common::EVENT_WHEELDOWN:
			hostWheel(*_sess, picturePoint(e.mouse), 1);
			break;
		case Common::EVENT_KEYDOWN: {
			const Common::KeyState &k = e.kbd;
			if (k.keycode == Common::KEYCODE_ESCAPE) {
				hostKey(*_sess, 0x1b);
				break;
			}
			// H2060: Alt + a letter / digit = the original's Alt hotkeys, never a key press to the game
			Opt<uint32> v = vkOf(k);
			if (k.flags & Common::KBD_ALT) {
				if (v && *v >= 0x30 && *v <= 0x5a && !e.kbdRepeat) {
					AltOut r = hostAlt(*_sess, *v, (k.flags & Common::KBD_SHIFT) != 0);
					if (r.tag == AltOut::kAltExit)
						_quit = true;
					else if (r.tag == AltOut::kAltSaveScreen)
						openSaveDialog();
				}
				break;
			}
			// F3 = closed captions on / off (H343: the original's 'C' key)
			if (k.keycode == Common::KEYCODE_F3) {
				_sess->r.setClosedCaptioning(!_sess->r.w.closedCaptioning());
				break;
			}
			if (v)
				keyDown(*v, k.keycode == Common::KEYCODE_SPACE || k.keycode == Common::KEYCODE_RETURN);
			break;
		}
		default:
			break;
		}
	}
}

void XFilesEngine::keyDown(uint32 vk, bool space) {
	if (space && _sess->r.playing()) {
		endPlaying(*_sess);
		return;
	}
	hostKey(*_sess, vk);
}

Common::Error XFilesEngine::run() {
	if (ConfMan.hasKey("xf_selftest")) {
		Common::String out;
		runSelfTest(ConfMan.get("xf_selftest"), out);
		Common::DumpFile f;
		if (f.open(ConfMan.getPath("xf_out"), true))
			f.write(out.c_str(), out.size());
		return Common::kNoError;
	}

	Graphics::PixelFormat fmt(4, 8, 8, 8, 0, 24, 16, 8, 0);
	initGraphics(640, 480, &fmt);
	_screen.create(640, 480, _system->getScreenFormat());

	_data = ConfMan.getPath("path");
	DataSet ds;
	Common::String err;
	if (!DataSet::open(_data, "", ds, err))
		return Common::Error(Common::kNoGameDataFoundError, err);
	vfsMount(ds);
	_hdb = Hdb::open(_data.appendComponent("XFiles.hdb"), &err);
	if (!_hdb)
		return Common::Error(Common::kNoGameDataFoundError, err);
	_gam = Hdb::open(_data.appendComponent("XFiles.gam"), &err);
	if (!_gam)
		return Common::Error(Common::kNoGameDataFoundError, err);

	// the window runs every hypothesis rule (front::rules_hyp, as Shiloh's window)
	_sess = new Session(*_hdb, *_gam, _data, rulesHyp());
	_sess->setSaves(Slots::open(_targetName + "-"));
	_sess->gameCursor = true; // H307
	// H550: live play draws RandGen values (the phone's ring, H202) like the original, seeded from the clock (as
	// Shiloh's window, xf.rs); unseeded, every RandGen is "unknown" and listed phone numbers never ring or connect
	{
		TimeDate td;
		_system->getTimeAndDate(td);
		_sess->r.w.liveRand = Opt<uint32>((uint32)((((td.tm_mon * 31 + td.tm_mday) * 24 + td.tm_hour) * 60 + td.tm_min) * 60 + td.tm_sec) * 1000u +
		                                  _system->getMillis());
	}

	_mix = new MixStream(_mixer->getOutputRate());
	_mixer->playStream(Audio::Mixer::kPlainSoundType, &_mixHandle, _mix, -1, Audio::Mixer::kMaxChannelVolume, 0,
	                   DisposeAfterUse::YES, true);
	// H1794: the picture waits for the sound's output latency
	_sess->avDelay = pictureDelayMs(sdlLatencyMs(_mixer->getOutputBufSize() ? _mixer->getOutputBufSize() : 1024,
	                                          _mixer->getOutputRate()));

	_ctlPath = ConfMan.hasKey("xf_ctl") ? ConfMan.get("xf_ctl") : Common::String();
	_ctlPlayer = ConfMan.hasKey("xf_ctl_player") && ConfMan.getBool("xf_ctl_player");
	int slot = ConfMan.hasKey("save_slot") ? ConfMan.getInt("save_slot") : -1;
	bool startNew = ConfMan.hasKey("xf_new_game") && ConfMan.getBool("xf_new_game");
	_sess->boot(startNew ? kStartNewGame : kStartIntro);
	if (slot >= 0)
		loadGameState(slot);

	_pointer = kPointerHidden;
	setPointer(kPointerArrow);
	WallClock clock;
	uint32 last = _system->getMillis();
	uint64 carry = 0;
	(void)carry;
	while (!_quit && !shouldQuit()) {
		handleEvents();
		if (!_ctlPath.empty())
			ctlPoll();
		uint32 now = _system->getMillis();
		uint64 dt = clock.step((uint64)(now - last) * 1000, 250);
		last = now;
		if (!isPaused() && (_ctlPath.empty() || _ctlPlayer || !ConfMan.getBool("xf_ctl_paused")))
			_sess->tick(dt);
		if (hostRequestLoop())
			break;
		for (uint i = 0; i < _sess->r.log.size(); i++)
			debug(1, "run: %s", _sess->r.log[i].c_str());
		for (uint i = 0; i < _sess->log.size(); i++)
			debug(1, "front: %s", _sess->log[i].c_str());
		_sess->r.log.clear();
		_sess->log.clear();
		_sess->r.trimHistory(100000);
		_mix->sync(isPaused() ? Common::Array<AudioCue>() : _sess->audioCues(), hostVolume(*_sess));
		if (_pointer != kPointerHidden && gameCursorShown(*_sess))
			setPointer(kPointerHidden);
		present();
		_system->delayMillis(10);
	}
	_mixer->stopHandle(_mixHandle);
	return Common::kNoError;
}

void XFilesEngine::pauseEngineIntern(bool pause) {
	Engine::pauseEngineIntern(pause);
}

bool XFilesEngine::canLoadGameStateCurrently(Common::U32String *msg) {
	return _sess != nullptr;
}

bool XFilesEngine::canSaveGameStateCurrently(Common::U32String *msg) {
	if (!_sess)
		return false;
	// as the original's Save screen: a running game, no intro, no "Try again?" box, no video playing
	if (_sess->introPlaying() || !_sess->r.gameRunning || _sess->r.rewindBox || _sess->r.videoPlaying()) {
		if (msg)
			*msg = Common::U32String("You can save when the scene is still.");
		return false;
	}
	return true;
}

Common::Error XFilesEngine::saveGameStream(Common::WriteStream *stream, bool isAutosave) {
	Bytes b;
	WriteReport rep;
	Common::String err;
	if (!_sess->saveBytes(b, rep, &err))
		return Common::Error(Common::kWritingFailed, err);
	stream->writeUint32BE(MKTAG('X', 'F', 'S', '1'));
	stream->writeUint32LE(b.size());
	stream->write(b.data(), b.size());
	return Common::kNoError;
}

Common::Error XFilesEngine::loadGameStream(Common::SeekableReadStream *stream) {
	if (stream->readUint32BE() != MKTAG('X', 'F', 'S', '1'))
		return Common::kReadingFailed;
	uint32 n = stream->readUint32LE();
	Bytes b;
	b.resize(n);
	if (n && stream->read(b.data(), n) != n)
		return Common::kReadingFailed;
	reloadFrom(Hdb::fromBytes(b), true);
	return Common::kNoError;
}

void XFilesEngine::openSaveDialog() {
	saveGameDialog();
}

void XFilesEngine::openLoadDialog() {
	loadGameDialog();
}

// ---- headless control (xf_ctl): commands appended to a text file, replies to <file>.out ----

void XFilesEngine::ctlPoll() {
	Common::FSNode n((Common::Path(_ctlPath, Common::Path::kNativeSeparator)));
	if (!n.exists())
		return;
	Common::File f;
	if (!f.open(n))
		return;
	if ((uint32)f.size() <= _ctlPos)
		return;
	f.seek(_ctlPos);
	Common::String rest;
	while (!f.eos()) {
		char c;
		if (f.read(&c, 1) != 1)
			break;
		rest += c;
	}
	// only whole lines
	int lastNl = -1;
	for (int i = (int)rest.size() - 1; i >= 0; i--)
		if (rest[i] == '\n') {
			lastNl = i;
			break;
		}
	if (lastNl < 0)
		return;
	_ctlPos += lastNl + 1;
	f.close();
	Common::String line;
	for (int i = 0; i <= lastNl; i++) {
		if (rest[i] == '\n') {
			line.trim();
			if (!line.empty()) {
				Common::String reply;
				ctlCommand(line, reply);
				// each command's reply goes to its own new file, <file>.<n>.out (n counts commands from 1), so a reader
				// never shares a file with the writer
				_ctlSeq++;
				Common::String out = "> " + line + "\n" + reply + "<<done>>\n";
				Common::DumpFile w;
				if (w.open(Common::Path(_ctlPath + Common::String::format(".%u.out", _ctlSeq), Common::Path::kNativeSeparator)))
					w.write(out.c_str(), out.size());
			}
			line.clear();
		} else
			line += rest[i];
	}
}

static Common::String hex(uint32 v) { return Common::String::format("%x", v); }

/** ctl only: a readable label for an owner — its VCName (class 0x2f, H-none: any id field naming one) or a nav target */
static Common::String ctlLabel(const Hdb &h, uint32 cls, uint32 id) {
	Opt<Record> r = h.read(cls, id);
	if (!r)
		return Common::String();
	for (uint i = 0; i < r->fields.size(); i++) {
		const Value &v = r->fields[i].value;
		if (!strcmp(r->fields[i].name, "destView") && v.tag == Value::kInt)
			return "-> view " + hex((uint32)v.i);
		if (v.tag != Value::kInt || !v.i)
			continue;
		Opt<Record> n = h.read(0x2f, (uint32)v.i);
		if (!n)
			continue;
		Opt<BlobRef> b = n->blob("name");
		if (!b)
			continue;
		Opt<Bytes> bytes = h.blobCopy(*b);
		if (!bytes)
			continue;
		Common::String t;
		for (uint k = 0; k < bytes->size(); k++) {
			byte c = (*bytes)[k];
			if (c >= 0x20 && c < 0x7f)
				t += (char)c;
		}
		return "\"" + t + "\"";
	}
	return Common::String();
}

bool XFilesEngine::ctlCommand(const Common::String &line, Common::String &reply) {
	Common::String cmd = line, arg;
	for (uint i = 0; i < line.size(); i++)
		if (line[i] == ' ') {
			cmd = Common::String(line.c_str(), i);
			arg = Common::String(line.c_str() + i + 1);
			break;
		}
	if (_ctlPlayer)
		return ctlPlayerCommand(cmd, arg, reply);
	if (cmd == "quick") {
		// as steps, but each input only waits for queued work / playing media, not one-shot timers (timed scenes)
		Common::Array<ScriptInput> in;
		Common::String err;
		if (!scriptParse(arg, in, &err)) {
			reply = "error: " + err + "\n";
			return false;
		}
		for (uint i = 0; i < in.size(); i++) {
			scriptApply(*_sess, in[i]);
			settle(*_sess, 100, 900000);
			if (hostRequestLoop()) {
				_quit = true;
				break;
			}
		}
		reply = "ok\n";
		return true;
	}
	if (cmd == "raw") {
		// as steps, but no settle at all: each input is applied and the clock does not move (pair with tick)
		Common::Array<ScriptInput> in;
		Common::String err;
		if (!scriptParse(arg, in, &err)) {
			reply = "error: " + err + "\n";
			return false;
		}
		for (uint i = 0; i < in.size(); i++) {
			scriptApply(*_sess, in[i]);
			if (hostRequestLoop()) {
				_quit = true;
				break;
			}
		}
		reply = "ok\n";
		return true;
	}
	if (cmd == "steps") {
		// Shiloh's step syntax (front/script.rs): p:X,Y  m:X,Y  r:X,Y  o:OWNER  h:X,Y,OWNER  k:VK  t:TEXT  a:C  A:C
		Common::Array<ScriptInput> in;
		Common::String err;
		if (!scriptParse(arg, in, &err)) {
			reply = "error: " + err + "\n";
			return false;
		}
		for (uint i = 0; i < in.size(); i++) {
			scriptApply(*_sess, in[i]);
			settleTimers(*_sess, 100, 900000);
			if (hostRequestLoop()) {
				_quit = true;
				break;
			}
		}
		reply = "ok\n";
		return true;
	}
	if (cmd == "settle") {
		settleTimers(*_sess, 100, arg.empty() ? 900000 : (uint64)atoi(arg.c_str()));
		hostRequestLoop();
		reply = "ok\n";
		return true;
	}
	if (cmd == "tick") {
		uint64 ms = (uint64)atoi(arg.c_str());
		for (uint64 t = 0; t < ms; t += 50)
			_sess->tick(MIN<uint64>(50, ms - t));
		hostRequestLoop();
		reply = "ok\n";
		return true;
	}
	if (cmd == "shot") {
		Bytes fb = _sess->render();
		Common::DumpFile f;
		if (!f.open(Common::Path(arg, Common::Path::kNativeSeparator), true)) {
			reply = "error: cannot write\n";
			return false;
		}
		writePpm(f, Slice<byte>(fb.data(), fb.size()));
		reply = "ok\n";
		return true;
	}
	if (cmd == "save") {
		int slot = atoi(arg.c_str());
		Common::Error e = saveGameState(slot, Common::String::format("ctl %d", slot), false);
		reply = e.getCode() == Common::kNoError ? "ok\n" : "error: " + e.getDesc() + "\n";
		return true;
	}
	if (cmd == "load") {
		Common::Error e = loadGameState(atoi(arg.c_str()));
		reply = e.getCode() == Common::kNoError ? "ok\n" : "error: " + e.getDesc() + "\n";
		return true;
	}
	if (cmd == "state") {
		World &w = _sess->r.w;
		reply += "view " + (w.view ? hex(*w.view) : Common::String("-")) + " viewpoint " +
		         (w.viewpoint ? hex(*w.viewpoint) : Common::String("-")) + Common::String::format(" now %u", (uint32)_sess->now) +
		         (_sess->r.menuOpen ? " menu" : "") + (_sess->introPlaying() ? " intro" : "") +
		         (_sess->r.playing() ? " playing " + hex(*_sess->r.playing()) : Common::String()) + "\n";
		Common::Array<Clickable> cl = _sess->r.clickables();
		for (uint i = 0; i < cl.size(); i++)
			reply += Common::String::format("click %x cls %x kind %x rect %d,%d,%d,%d center %d,%d ", cl[i].owner, cl[i].cls,
			                                cl[i].kind, cl[i].rect[0], cl[i].rect[1], cl[i].rect[2], cl[i].rect[3],
			                                (cl[i].rect[0] + cl[i].rect[2]) / 2, (cl[i].rect[1] + cl[i].rect[3]) / 2) +
			         ctlLabel(*_hdb, cl[i].cls, cl[i].owner) + "\n";
		Common::Array<Tup3<uint32, Arr<int16, 4>, Common::String> > dl = w.dboxLineTexts();
		for (uint i = 0; i < dl.size(); i++)
			reply += Common::String::format("line %x at %d,%d: ", dl[i].first, (dl[i].second[0] + dl[i].second[2]) / 2,
			                                (dl[i].second[1] + dl[i].second[3]) / 2) + dl[i].third + "\n";
		for (uint i = 0; i < w.layouts().size(); i++)
			reply += "layout " + hex(w.layouts()[i].first) + "\n";
		return true;
	}
	if (cmd == "var") {
		Opt<int32> v = _sess->r.w.vars.get((uint32)strtoul(arg.c_str(), nullptr, 16));
		reply = v ? Common::String::format("%d\n", *v) : Common::String("-\n");
		return true;
	}
	if (cmd == "quit") {
		_quit = true;
		reply = "ok\n";
		return true;
	}
	reply = "error: unknown command " + cmd + "\n";
	return false;
}

/**
 * xf_ctl_player: what a player can do and nothing else. Input goes the way the window's events go
 * (handleEvents); the game's clock only runs forward. No saves or loads here: the game's own Save screen.
 *   in  m:X,Y (move)  d:X,Y (left down)  u:X,Y (left up)  p:X,Y (move, left down, up)  r:X,Y (move, right down, up)
 *       k:VK (key down; 1b = Esc)
 *   wait MS   the clock runs MS milliseconds with no input
 *   settle [MS]  waits while the game is busy or a one-shot timer runs (at most MS, default 900000)
 *   state, var ID (read only), shot FILE, quit
 */
/** the center of a live movie hotspot (a shoot target on the screen, as a player sees it); want = its id, or any */
static bool hotTarget(Session &s, uint32 want, int &x, int &y) {
	Common::Array<Clickable> cl = s.r.clickables();
	for (uint i = 0; i < cl.size(); i++) {
		if ((cl[i].owner & 0xffff0000) != MOVIE_HOT_TAG)
			continue;
		if (want && (cl[i].owner & 0xffff) != want)
			continue;
		x = (cl[i].rect[0] + cl[i].rect[2]) / 2;
		y = (cl[i].rect[1] + cl[i].rect[3]) / 2;
		return true;
	}
	return false;
}

bool XFilesEngine::choiceShown() {
	if (!_sess->r.w.dboxLineTexts().empty())
		return true;
	Common::Array<Clickable> cl = _sess->r.clickables();
	for (uint i = 0; i < cl.size(); i++)
		if (cl[i].cls == 0x48)
			return true;
	return false;
}

bool XFilesEngine::ctlPlayerCommand(const Common::String &cmd, const Common::String &arg, Common::String &reply) {
	if (cmd == "in") {
		Common::String steps = arg;
		while (!steps.empty()) {
			Common::String x = steps;
			int semi = -1;
			for (uint i = 0; i < steps.size(); i++)
				if (steps[i] == ';') {
					semi = i;
					break;
				}
			if (semi >= 0) {
				x = Common::String(steps.c_str(), semi);
				steps = Common::String(steps.c_str() + semi + 1);
			} else
				steps.clear();
			x.trim();
			if (x.empty())
				continue;
			if (x.size() < 3 || x[1] != ':') {
				reply += "error: step " + x + "\n";
				return false;
			}
			const char k = x[0];
			const char *v = x.c_str() + 2;
			if (k == 'k') {
				uint32 vk = (uint32)strtoul(v, nullptr, 16);
				keyDown(vk, vk == 0x20 || vk == 0x0d);
			} else {
				int px = 0, py = 0;
				// X,Y or "hot" / "hot=ID": aim at a shoot target on the screen (read like `state`; no target, no input)
				if (strncmp(v, "own=", 4) == 0) {
					// "own=ID": aim at the middle of the clickable that owner ID shows (read like `state`)
					const uint32 want = (uint32)strtoul(v + 4, nullptr, 16);
					Common::Array<Clickable> cl = _sess->r.clickables();
					bool found = false;
					for (uint i = 0; i < cl.size() && !found; i++)
						if (cl[i].owner == want) {
							px = (cl[i].rect[0] + cl[i].rect[2]) / 2;
							py = (cl[i].rect[1] + cl[i].rect[3]) / 2;
							found = true;
						}
					if (!found) {
						reply += "no target " + x + "\n";
						continue;
					}
					reply += Common::String::format("aim %d,%d\n", px, py);
				} else if (strncmp(v, "hot", 3) == 0) {
					uint32 want = v[3] == '=' ? (uint32)strtoul(v + 4, nullptr, 16) : 0;
					if (!hotTarget(*_sess, want, px, py)) {
						reply += "no target " + x + "\n";
						continue;
					}
					reply += Common::String::format("aim %d,%d\n", px, py);
				} else if (sscanf(v, "%d,%d", &px, &py) != 2 || px < 0 || py < 0 || px >= 640 || py >= 480) {
					reply += "error: step " + x + "\n";
					return false;
				}
				Opt<Tup2<int32, int32> > at(Tup2<int32, int32>(px, py));
				setPointer(hostMotion(*_sess, at));
				if (k == 'd' || k == 'p')
					hostButton(*_sess, kButtonLeft, at);
				if (k == 'u' || k == 'p')
					hostRelease(*_sess, kButtonLeft, at);
				if (k == 'r') {
					hostButton(*_sess, kButtonRight, at);
					hostRelease(*_sess, kButtonRight, at);
				}
				if (k != 'm' && k != 'd' && k != 'u' && k != 'p' && k != 'r') {
					reply += "error: not player input: " + x + "\n";
					return false;
				}
			}
			_sess->tick(0);
			if (hostRequestLoop()) {
				_quit = true;
				break;
			}
		}
		reply += "ok\n";
		return true;
	}
	if (cmd == "wait") {
		uint64 ms = (uint64)atoi(arg.c_str());
		for (uint64 t = 0; t < ms && !_quit; t += 50) {
			_sess->tick(MIN<uint64>(50, ms - t));
			if (hostRequestLoop())
				_quit = true;
		}
		reply = "ok\n";
		return true;
	}
	if (cmd == "settle") {
		// as settleTimers, at most MS (default 60 s); "lines": also stop once the game offers a choice (dialogue lines,
		// emotion icons) and nothing is queued (a looping video or the choice's own timer keeps the game busy then)
		const uint64 maxMs = arg.empty() ? 60000 : (uint64)atoi(arg.c_str());
		const bool lines = arg.contains("lines");
		const uint64 t0 = _sess->now;
		_sess->tick(0);
		if (arg.contains("view=") || arg.contains("nav")) {
			// waits until the screen shows View ID ("view=ID") and/or offers a nav click ("nav"), or MS; the clock
			// runs as for a player watching the screen
			Opt<uint32> want;
			const char *eq = strstr(arg.c_str(), "view=");
			if (eq)
				want = Opt<uint32>((uint32)strtoul(eq + 5, nullptr, 16));
			const bool nav = arg.contains("nav");
			uint64 n = 0;
			for (; n < maxMs; n += 20) {
				bool ok = !want || (_sess->r.w.view && *_sess->r.w.view == *want);
				if (ok && nav) {
					ok = false;
					Common::Array<Clickable> cl = _sess->r.clickables();
					for (uint i = 0; i < cl.size() && !ok; i++)
						ok = cl[i].cls == 0x33;
				}
				if (ok)
					break;
				_sess->tick(20);
				if (hostRequestLoop()) {
					_quit = true;
					break;
				}
			}
			reply = Common::String::format("ok waited %u ms%s", (uint32)n, n < maxMs ? " seen" : "") + "\n";
			return true;
		}
		if (arg.contains("hot")) {
			// waits until a shoot target shows (or MS); the clock runs as for a player watching the screen
			int hx, hy;
			uint32 want = 0;
			const char *eq = strchr(arg.c_str(), '=');
			if (eq)
				want = (uint32)strtoul(eq + 1, nullptr, 16);
			// counted in ticks: the clock stands still while the menu is open
			for (uint64 n = 0; n < maxMs && !hotTarget(*_sess, want, hx, hy); n += 20) {
				_sess->tick(20);
				if (hostRequestLoop()) {
					_quit = true;
					break;
				}
			}
			reply = Common::String::format("ok waited %u ms%s", (uint32)(_sess->now - t0),
			                               hotTarget(*_sess, want, hx, hy) ? " target" : "") + "\n";
			return true;
		}
		if (arg.contains("video")) {
			// timed scenes: wait only while work is queued or a video that holds input plays (a player waits for
			// that too); one-shot timers and ambient sound loops keep running as they would for a player
			for (uint64 n = 0; n < maxMs; n += 50) {
				Opt<uint32> p = _sess->r.playing();
				if (_sess->r.pending() == 0 && (p.isNone() || !_sess->r.mediaHolds(*p)))
					break;
				_sess->tick(50);
				if (hostRequestLoop()) {
					_quit = true;
					break;
				}
			}
			Opt<uint32> p = _sess->r.playing();
			reply = Common::String::format("ok waited %u ms", (uint32)(_sess->now - t0)) +
			        (p ? " playing " + hex(*p) : Common::String()) + "\n";
			return true;
		}
		for (uint64 n = 0; (!_sess->idle() || (!_sess->r.gamePaused() && _sess->r.oneShotTimers() > 0)) && n < maxMs; n += 100) {
			if (lines && _sess->r.pending() == 0 && choiceShown())
				break;
			_sess->tick(100);
			if (hostRequestLoop()) {
				_quit = true;
				break;
			}
		}
		const bool busy = !_sess->idle() || (!_sess->r.gamePaused() && _sess->r.oneShotTimers() > 0);
		reply = Common::String::format("ok waited %u ms%s", (uint32)(_sess->now - t0), busy ? " busy" : "") +
		        (_sess->r.playing() ? " playing " + hex(*_sess->r.playing()) : Common::String()) + "\n";
		return true;
	}
	if (cmd == "state" || cmd == "var" || cmd == "shot" || cmd == "quit") {
		_ctlPlayer = false;
		bool r = ctlCommand(cmd + (arg.empty() ? Common::String() : " " + arg), reply);
		_ctlPlayer = true;
		return r;
	}
	reply = "error: not player input: " + cmd + "\n";
	return false;
}

} // End of namespace XFiles
