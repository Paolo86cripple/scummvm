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

#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "texmurphy/test_script.h"
#include "texmurphy/ap_archive.h"
#include "texmurphy/h2o_decoder.h"
#include "texmurphy/interface.h"
#include "texmurphy/lzw.h"
#include "texmurphy/texmurphy.h"

#include "common/archive.h"
#include "common/config-manager.h"
#include "common/events.h"
#include "common/fs.h"
#include "common/md5.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/tokenizer.h"

#include "graphics/paletteman.h"
#include "graphics/surface.h"

#include "image/png.h"

namespace TexMurphy {

TestScript::TestScript(TexMurphyEngine *engine) : _engine(engine), _line(0), _wait(kWaitNone), _waitArg(0),
		_active(false), _frameLog(false), _remote(false), _fast(0), _timing(false), _timingTick(0),
		_control(false), _player(false), _controlLines(0), _replyLine(-1), _lastPoll(0) {
}

void TestScript::log(const Common::String &text) {
	if (_control && _replyLine >= 0)
		_reply += text + "\n";
	if (_remote) {
		puts(text.c_str());
		fflush(stdout);
		return;
	}
	if (!_log.isOpen())
		return;
	_log.writeString(text + "\n");
	_log.flush();
}

bool TestScript::load() {
	if (ConfMan.hasKey("tex_ctl")) {
		_control = true;
		_controlPath = ConfMan.get("tex_ctl");
		_player = ConfMan.getBool("tex_ctl_player");
		if (ConfMan.hasKey("tex_test_out"))
			_outDir = ConfMan.get("tex_test_out") + "/";
		_log.open(Common::Path(_outDir + "state.log", Common::Path::kNativeSeparator));
		_active = true;
		log(_player ? "control file, player only" : "control file");
		return true;
	}
	if (!ConfMan.hasKey("tex_test"))
		return false;

	if (ConfMan.hasKey("tex_test_out"))
		_outDir = ConfMan.get("tex_test_out") + "/";
	_log.open(Common::Path(_outDir + "state.log", Common::Path::kNativeSeparator));

	_active = true;
	Common::File file;
	if (!file.open(Common::FSNode(ConfMan.getPath("tex_test")))) {
		log("FAILED cannot open the script");
		return true;
	}
	while (!file.eos()) {
		Common::String line = file.readLine();
		line.trim();
		if (!line.empty() && line[0] != '#')
			_lines.push_back(line);
	}
	return true;
}

void TestScript::pushMouse(int type, int x, int y) const {
	Common::Event event;
	event.type = (Common::EventType)type;
	event.mouse = Common::Point(x, y);
	g_system->getEventManager()->pushEvent(event);
}

void TestScript::screenshot(const Common::String &name) {
	byte palette[256 * 3];
	g_system->getPaletteManager()->grabPalette(palette, 0, 256);
	Graphics::Surface *screen = g_system->lockScreen();
	const Common::String path = _outDir + name + (name.hasSuffixIgnoreCase(".png") ? "" : ".png");
	Common::DumpFile out;
	bool ok = screen && out.open(Common::Path(path, Common::Path::kNativeSeparator));
	if (ok)
		ok = Image::writePNG(out, *screen, palette);
	if (screen)
		g_system->unlockScreen();
	log((ok ? "screenshot " : "FAILED screenshot ") + name);
}

void TestScript::logBlock(const Common::String &name, Common::SeekableReadStream *stream) {
	if (!stream) {
		log("FAILED block " + name);
		return;
	}
	log(Common::String::format("block %s %d %s", name.c_str(), (int)stream->size(), Common::computeStreamMD5AsString(*stream).c_str()));
	delete stream;
}

void TestScript::checkArchive(const Common::String &name, const APArchive &archive, int depth) {
	for (uint i = 0; i < archive.size(); i++) {
		const Common::String element = Common::String::format("%s/%u", name.c_str(), i);
		Common::SeekableReadStream *raw = archive.createRawStream(i);
		byte header[kPackedHeaderSize];
		const bool isPacked = isPackedBlock(header, raw->read(header, sizeof(header)));
		delete raw;
		if (isPacked) {
			logBlock(element, archive.createStream(i));
		} else if (depth < 4 && archive.elementSize(i) > 6) {
			APArchive *nested = archive.openNested(i);
			if (nested && nested->size()) {
				log(Common::String::format("nested %s %u", element.c_str(), nested->size()));
				checkArchive(element, *nested, depth + 1);
			}
			delete nested;
		}
	}
}

void TestScript::checkMovies(const Common::String &file, int element) {
	Common::ArchiveMemberList members;
	SearchMan.listMatchingMembers(members, "*.AP");
	uint count = 0, bad = 0, frames = 0;
	for (const Common::ArchiveMemberPtr &member : members) {
		const Common::String name = member->getName();
		APArchive archive;
		if (!file.empty() && !name.equalsIgnoreCase(file))
			continue;
		Common::SeekableReadStream *stream = member->createReadStream();
		if (!stream || !archive.open(stream, DisposeAfterUse::YES))
			continue;
		for (uint i = 0; i < archive.size(); i++) {
			if (!file.empty() && (int)i != element)
				continue;
			Common::SeekableReadStream *data = archive.createRawStream(i);
			const bool movie = data && data->readUint32BE() == MKTAG('H', '2', 'O', 1);
			if (!movie) {
				delete data;
				continue;
			}
			data->seek(0);
			count++;
			H2ODecoder decoder;
			bool good = decoder.loadStream(data);
			byte palette[256 * 3] = { 0 };
			for (int frame = 0; good && frame < (int)decoder.getFrameCount(); frame++) {
				const Graphics::Surface *surface = decoder.decodeNextFrame();
				frames++;
				if (decoder.hasDirtyPalette())
					memcpy(palette, decoder.getPalette(), sizeof(palette));
				good = decoder.isGood();
				if (!file.empty() && surface) {
					Common::MemoryReadStream pixels((const byte *)surface->getPixels(), surface->pitch * surface->h);
					Common::MemoryReadStream colors(palette, sizeof(palette));
					log(Common::String::format("frame %d %dx%d %s %s", frame, surface->w, surface->h,
						Common::computeStreamMD5AsString(pixels).c_str(), Common::computeStreamMD5AsString(colors).c_str()));
				}
			}
			if (!good) {
				bad++;
				log(Common::String::format("FAILED %s %u", name.c_str(), i));
			}
		}
	}
	log(Common::String::format("h2ocheck: %u movies, %u frames, %u bad", count, frames, bad));
}

void TestScript::checkArchives() {
	Common::ArchiveMemberList members;
	SearchMan.listMatchingMembers(members, "*.AP");
	for (const Common::ArchiveMemberPtr &member : members) {
		const Common::String name = member->getName();
		APArchive archive;
		Common::SeekableReadStream *stream = member->createReadStream();
		if (stream && archive.open(stream, DisposeAfterUse::YES))
			checkArchive(name, archive, 0);
		else
			log("FAILED archive " + name);
	}

	members.clear();
	SearchMan.listMatchingMembers(members, "*.LZ");
	for (const Common::ArchiveMemberPtr &member : members) {
		Common::SeekableReadStream *stream = member->createReadStream();
		logBlock(member->getName(), stream ? unpackBlock(*stream) : nullptr);
		delete stream;
	}
}

bool TestScript::isPlayerCommand(const Common::String &cmd) const {
	static const char *const allowed[] = {
		"wait", "waitmovie", "waitmovieend", "waitshown", "move", "click", "rclick", "key", "keydown", "keyup", "button",
		"mousedelta", "screenshot", "state", "see", "labels", "map", "quit"
	};
	for (uint i = 0; i < ARRAYSIZE(allowed); i++) {
		if (cmd == allowed[i])
			return true;
	}
	return false;
}

bool TestScript::execute(const Common::Array<Common::String> &args) {
	const Common::String &cmd = args[0];
	const int a = args.size() > 1 ? atoi(args[1].c_str()) : 0;
	const int b = args.size() > 2 ? atoi(args[2].c_str()) : 0;

	if (_player && !isPlayerCommand(cmd)) {
		log("REFUSED " + cmd + ": not the input of a player");
		return true;
	}
	if (cmd == "see") {
		log("state " + _engine->describeState());
		if (_engine->game() && _engine->isPlaying())
			log(_engine->game()->playerView());
		return true;
	}
	if (cmd == "map") {
		log(_engine->game() && _engine->isPlaying() ? _engine->game()->roomMap() : "map none");
		return true;
	}
	if (cmd == "labels") {
		log(_engine->game() && _engine->isPlaying() ? _engine->game()->scanLabels(args.size() > 1 ? a : 4) : "labels none");
		return true;
	}

	if (cmd == "wait") {
		_wait = kWaitFrames;
		_waitArg = a;
	} else if (cmd == "waitmovie") {
		if (_engine->movieFrame() > a)
			log(Common::String::format("FAILED movie frame %d is past (now %d)", a, _engine->movieFrame()));
		else if (_engine->movieFrame() < a) {
			_wait = kWaitMovieFrame;
			_waitArg = a;
		}
	} else if (cmd == "waitmovieend") {
		if (_engine->isMoviePlaying())
			_wait = kWaitMovieEnd;
	} else if (cmd == "waitshown" && args.size() > 1) {
		// Picture names are in frameShown() calls; "menu" is the open menu.
		_wait = kWaitShown;
		_waitName = args[1];
	} else if (cmd == "move") {
		pushMouse(Common::EVENT_MOUSEMOVE, a, b);
	} else if (cmd == "click" || cmd == "rclick") {
		const bool left = cmd == "click";
		pushMouse(Common::EVENT_MOUSEMOVE, a, b);
		pushMouse(left ? Common::EVENT_LBUTTONDOWN : Common::EVENT_RBUTTONDOWN, a, b);
		pushMouse(left ? Common::EVENT_LBUTTONUP : Common::EVENT_RBUTTONUP, a, b);
		_wait = kWaitFrames;
		_waitArg = 3;
	} else if (cmd == "key") {
		Common::Event event;
		event.type = Common::EVENT_KEYDOWN;
		event.kbd = Common::KeyState((Common::KeyCode)a, args.size() > 2 ? b : a);
		g_system->getEventManager()->pushEvent(event);
		event.type = Common::EVENT_KEYUP;
		g_system->getEventManager()->pushEvent(event);
		_wait = kWaitFrames;
		_waitArg = 3;
	} else if (cmd == "keydown" || cmd == "keyup") {
		Common::Event event;
		event.type = cmd == "keydown" ? Common::EVENT_KEYDOWN : Common::EVENT_KEYUP;
		event.kbd = Common::KeyState((Common::KeyCode)a, a);
		g_system->getEventManager()->pushEvent(event);
	} else if (cmd == "button") {
		// 1: left, 2: right, negative: up
		static const Common::EventType types[] = {
			Common::EVENT_RBUTTONUP, Common::EVENT_LBUTTONUP, Common::EVENT_INVALID, Common::EVENT_LBUTTONDOWN, Common::EVENT_RBUTTONDOWN
		};
		if (a < -2 || a > 2 || !a)
			return false;
		const Common::Point pos = g_system->getEventManager()->getMousePos();
		pushMouse(types[a + 2], pos.x, pos.y);
	} else if (cmd == "view" && args.size() == 6 && _engine->game() && _engine->game()->currentRoom()) {
		int32 view[5];
		for (uint i = 0; i < ARRAYSIZE(view); i++)
			view[i] = atoi(args[i + 1].c_str());
		_engine->game()->currentRoom()->world().setView(view[0], view[1], view[2], view[3], view[4]);
	} else if (cmd == "goto" && args.size() > 2 && _engine->game()) {
		// "goto room" or "goto character", its number, and the position in a room.
		_engine->game()->requestScene(args[1] == "character", atoi(args[2].c_str()), args.size() > 3 ? atoi(args[3].c_str()) : 0);
	} else if (cmd == "special" && args.size() > 1 && _engine->game()) {
		_engine->game()->requestSpecial(a, b, args.size() > 3 ? atoi(args[3].c_str()) : 0);
	} else if (cmd == "save" || cmd == "load") {
		// A saved game in a slot; the result goes to state.log.
		const Common::Error error = cmd == "save" ? (_engine->canSaveGameStateCurrently() ? _engine->saveGameState(a, "test") : Common::Error(Common::kUnknownError, "not now"))
				: (_engine->canLoadGameStateCurrently() ? _engine->loadGameState(a) : Common::Error(Common::kUnknownError, "not now"));
		log(Common::String::format("%s %d: %s", cmd.c_str(), a, error.getDesc().c_str()));
	} else if (cmd == "outputshot") {
		// What the backend shows, in its folder for screenshots.
		g_system->saveScreenshot();
	} else if (cmd == "give" && _engine->game()) {
		_engine->game()->giveItem(a);
	} else if (cmd == "poke" && args.size() > 2 && _engine->game()) {
		_engine->game()->state().u8(strtol(args[1].c_str(), nullptr, 16)) = strtol(args[2].c_str(), nullptr, 16);
	} else if (cmd == "statebin" && args.size() > 1 && _engine->game()) {
		// The state block, as the original saves it.
		const byte *data = _engine->game()->state().data();
		Common::DumpFile out;
		const bool ok = out.open(Common::Path(_outDir + args[1] + ".bin", Common::Path::kNativeSeparator));
		if (ok)
			out.write(data, GameState::kEnd - GameState::kBase);
		log((ok ? "statebin " : "FAILED statebin ") + args[1]);
	} else if (cmd == "sample" && _engine->game()) {
		// The timers of the rooms, some flags and the place of the player, with the time.
		GameState &st = _engine->game()->state();
		Common::String text = Common::String::format("sample %s %u", args.size() > 1 ? args[1].c_str() : "", g_system->getMillis());
		for (int i = 9; i < 15; i++)
			text += Common::String::format(" %u/%u", st.u16(GameState::kTimers + i * 2), st.u8(GameState::kTimerActive + i));
		static const byte flags[] = { 91, 111, 121, 166, 238, 241, 252 };
		for (uint i = 0; i < ARRAYSIZE(flags); i++)
			text += Common::String::format(" f%d=%d", flags[i], st.u8(0xb789e + flags[i]));
		if (_engine->game()->currentRoom()) {
			const RoomPosition p = _engine->game()->currentRoom()->position();
			text += Common::String::format(" at %d %d %d", p.x, p.y, p.height);
		}
		log(text);
	} else if (cmd == "mousedelta") {
		Common::Event event;
		event.type = Common::EVENT_MOUSEMOVE;
		event.mouse = g_system->getEventManager()->getMousePos();
		event.relMouse = Common::Point(a, b);
		g_system->getEventManager()->pushEvent(event);
	} else if (cmd == "screenshot" && args.size() > 1) {
		screenshot(args[1]);
	} else if (cmd == "state") {
		log("state " + _engine->describeState());
	} else if (cmd == "framelog" && args.size() > 1) {
		_frameLog = args[1] == "on";
	} else if (cmd == "apcheck") {
		checkArchives();
	} else if (cmd == "h2ocheck") {
		// All H2O movies, or the frames of one of them.
		checkMovies(args.size() > 2 ? args[1] : "", b);
	} else if (cmd == "timing" && args.size() > 1) {
		_timing = args[1] != "end";
		_timingName = args[1];
		_timingTick = 0;
		_timingState.clear();
	} else if (cmd == "fast") {
		_fast = a;
	} else if (cmd == "puzzle" && _engine->game()) {
		_engine->game()->setTestPuzzle(a);
	} else if (cmd == "remote") {
		_remote = true;
	} else if ((cmd == "act" || cmd == "choose" || cmd == "examine" || cmd == "combine" || cmd == "travel" || cmd == "stand" || cmd == "jump" || cmd == "restore" ||
			cmd == "status" || cmd == "closepanel") && _engine->game()) {
		_engine->game()->requestTest(args);
		_wait = kWaitRequest;
		_waitArg = skipsMovies() ? 3000 : 2000000000;
	} else if (cmd == "quit") {
		_line = _lines.size();
		if (_control) {
			endReply();
			_active = false;
			_engine->quitGame();
		}
	} else {
		return false;
	}
	return true;
}

bool TestScript::pollControl() {
	// The lines added to the control file; only whole lines.
	const uint32 now = g_system->getMillis();
	if (now - _lastPoll < 20)
		return false;
	_lastPoll = now;
	Common::File file;
	if (!file.open(Common::FSNode(Common::Path(_controlPath, Common::Path::kNativeSeparator))))
		return false;
	Common::String data;
	char buffer[4096];
	uint32 got;
	while ((got = file.read(buffer, sizeof(buffer))) > 0)
		data += Common::String(buffer, got);
	file.close();
	uint number = 0;
	bool added = false;
	for (uint start = 0; start < data.size();) {
		const char *end = strchr(data.c_str() + start, '\n');
		if (!end)
			break;
		const uint next = end - data.c_str() + 1;
		number++;
		if (number > _controlLines) {
			Common::String line(data.c_str() + start, end);
			line.trim();
			_lines.push_back(line);
			_lineNumbers.resize(_lines.size());
			_lineNumbers[_lines.size() - 1] = number;
			_controlLines = number;
			added = true;
		}
		start = next;
	}
	return added;
}

void TestScript::endReply() {
	if (!_control || _replyLine < 0)
		return;
	Common::DumpFile out;
	const Common::String path = Common::String::format("%s.%d.out", _controlPath.c_str(), _replyLine);
	if (out.open(Common::Path(path, Common::Path::kNativeSeparator))) {
		out.writeString(_reply + "done\n");
		out.flush();
	}
	_reply.clear();
	_replyLine = -1;
}

void TestScript::run() {
	while (_active && _wait == kWaitNone) {
		if (_control) {
			endReply();
			if (_line >= _lines.size() && !pollControl())
				return;
			if (_line >= _lines.size())
				return;
			const uint index = _line++;
			_replyLine = index < _lineNumbers.size() ? (int)_lineNumbers[index] : 0;
			const Common::String line = _lines[index];
			Common::Array<Common::String> args;
			Common::StringTokenizer tokens(line, " \t");
			while (!tokens.empty())
				args.push_back(tokens.nextToken());
			if (!args.empty() && args[0][0] != '#' && !execute(args))
				log("FAILED line '" + line + "'");
			continue;
		}
		if (_line >= _lines.size() && _remote) {
			char buffer[8192];
			puts("ready");
			fflush(stdout);
			if (fgets(buffer, sizeof(buffer), stdin)) {
				Common::String text(buffer);
				text.trim();
				_lines.push_back(text);
			}
		}
		if (_line >= _lines.size()) {
			_active = false;
			log("end of script");
			_engine->quitGame();
			return;
		}

		const Common::String line = _lines[_line++];
		Common::Array<Common::String> args;
		Common::StringTokenizer tokens(line, " \t");
		while (!tokens.empty())
			args.push_back(tokens.nextToken());
		if (!args.empty() && !execute(args))
			log("FAILED line '" + line + "'");
	}
}

void TestScript::logTiming() {
	// In units of 1/60 s; the buttons are in the order of their ids.
	const Interface &interface = _engine->interface();
	Common::String text = Common::String::format("cursor %u.%u buttons", interface.cursor(), interface.cursorStep());
	for (uint id = kButtonPanel; id <= kButtonHelp; id++)
		text += Common::String::format(" %u", interface.buttonFrame(id));
	text += " icons";
	for (uint i = 0; i < Interface::kIconCount; i++)
		text += Common::String::format(" %u", interface.iconFrame(i));
	if (text != _timingState)
		log(Common::String::format("timing %s %u ", _timingName.c_str(), _timingTick) + text);
	_timingState = text;
	_timingTick++;
}

void TestScript::service() {
	if (!_active)
		return;
	if (_timing)
		logTiming();
	if (_wait == kWaitFrames && _waitArg-- <= 0)
		_wait = kWaitNone;
	if (_wait == kWaitRequest) {
		if (!_engine->game() || !_engine->game()->hasTestRequest()) {
			_wait = kWaitNone;
		} else if (!_engine->isPlaying() || !_waitArg--) {
			log(_engine->isPlaying() ? "FAILED the game does not wait for the player" : "FAILED no game");
			_engine->game()->requestTest(Common::Array<Common::String>());
			_wait = kWaitNone;
		}
	}
	run();
}

void TestScript::onMovieFrame(int frame) {
	if (!_active)
		return;

	if (_frameLog) {
		const Graphics::Surface *movie = _engine->movieSurface();
		byte palette[256 * 3];
		g_system->getPaletteManager()->grabPalette(palette, 0, 256);
		Common::Array<byte> pixels(movie->w * movie->h);
		for (int y = 0; y < movie->h; y++)
			memcpy(&pixels[y * movie->w], movie->getBasePtr(0, y), movie->w);
		Common::MemoryReadStream pixelStream(pixels.data(), pixels.size());
		Common::MemoryReadStream paletteStream(palette, sizeof(palette));
		log(Common::String::format("frame %d pixels %s palette %s", frame,
			Common::computeStreamMD5AsString(pixelStream).c_str(),
			Common::computeStreamMD5AsString(paletteStream).c_str()));
	}

	if (_wait == kWaitMovieFrame && frame >= _waitArg) {
		_wait = kWaitNone;
		run();
	}
}

void TestScript::onFrame(const Common::String &name) {
	if (!_active)
		return;
	if (_timing && name == "travel-wipe")
		log(Common::String::format("timing %s %u %s", _timingName.c_str(), _timingTick, name.c_str()));

	if (_frameLog) {
		byte palette[256 * 3];
		g_system->getPaletteManager()->grabPalette(palette, 0, 256);
		Graphics::Surface *screen = g_system->lockScreen();
		if (!screen)
			return;
		Common::Array<byte> pixels(screen->w * screen->h);
		for (int y = 0; y < screen->h; y++)
			memcpy(&pixels[y * screen->w], screen->getBasePtr(0, y), screen->w);
		g_system->unlockScreen();
		Common::MemoryReadStream pixelStream(pixels.data(), pixels.size());
		Common::MemoryReadStream paletteStream(palette, sizeof(palette));
		log(Common::String::format("shown %s pixels %s palette %s", name.c_str(),
			Common::computeStreamMD5AsString(pixelStream).c_str(),
			Common::computeStreamMD5AsString(paletteStream).c_str()));
	}

	if (_wait == kWaitShown && name == _waitName) {
		_wait = kWaitNone;
		run();
	}
}

void TestScript::onMenuOpen() {
	onFrame("menu");
}

void TestScript::onMovieEnd() {
	if (!_active)
		return;
	if (_wait == kWaitMovieFrame)
		log(Common::String::format("FAILED movie ended before frame %d", _waitArg));
	if (_wait == kWaitMovieFrame || _wait == kWaitMovieEnd)
		_wait = kWaitNone;
}

} // End of namespace TexMurphy
