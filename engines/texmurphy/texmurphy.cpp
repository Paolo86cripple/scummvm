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

#include "texmurphy/texmurphy.h"
#include "texmurphy/ap_archive.h"
#include "texmurphy/config_dialog.h"
#include "texmurphy/detection.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/interface.h"
#include "texmurphy/list_dialog.h"
#include "texmurphy/ptf_decoder.h"
#include "texmurphy/screen.h"
#include "texmurphy/test_script.h"

#include "audio/mixer.h"

#include "common/algorithm.h"
#include "common/config-manager.h"
#include "common/debug.h"
#include "common/events.h"
#include "common/file.h"
#include "common/fs.h"
#include "common/savefile.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "engines/advancedDetector.h"
#include "engines/util.h"

#include "graphics/cursorman.h"
#include "graphics/surface.h"

#include "gui/message.h"

namespace TexMurphy {

enum {
	kScreenWidth = 640,
	kScreenHeight = 480,
	kPlayerFileVersion = 2,
	kPlayerNameSize = 24,
	kPlayerFileSize = 8
};

static const double kRetraceTime = 1000.0 / 70.086;

TexMurphyEngine::TexMurphyEngine(OSystem *syst, const ADGameDescription *desc) : Engine(syst), _desc(desc),
		_test(nullptr), _movie(nullptr), _soundMovieFrame(0), _movieSurface(nullptr), _exe(nullptr), _screen(nullptr),
		_interface(nullptr), _game(nullptr), _menuOpen(false), _playing(false), _loaded(false), _panelOpen(false), _panelLoad(false),
		_nextPlayer(nullptr), _clicked(false), _rightClicked(false),
		_middleClicked(false), _leftDown(false), _rightDown(false), _frameCount(0), _nextFrameTime(0), _nextRetrace(0), _retraceTicks(0) {
}

TexMurphyEngine::~TexMurphyEngine() {
	delete _game;
	delete _interface;
	delete _screen;
	delete _exe;
	delete _test;
}

bool TexMurphyEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher || f == kSupportsLoadingDuringRuntime || f == kSupportsSavingDuringRuntime;
}

bool TexMurphyEngine::canLoadGameStateCurrently(Common::U32String *msg) {
	return _game && (_playing ? _game->canSave() : _menuOpen);
}

bool TexMurphyEngine::canSaveGameStateCurrently(Common::U32String *msg) {
	return _playing && _game->canSave();
}

Common::Error TexMurphyEngine::loadGameStream(Common::SeekableReadStream *stream) {
	_game->load(*stream);
	if (!_playing)
		_loaded = true;
	return Common::kNoError;
}

Common::Error TexMurphyEngine::saveGameStream(Common::WriteStream *stream, bool isAutosave) {
	if (!isAutosave)
		_game->nameSave();
	_game->save(*stream);
	return Common::kNoError;
}

void TexMurphyEngine::gamePanel() {
	_panelLoad = false;
	_panelOpen = true;
	clearInput();
	_game->dimChoices();
	_interface->openPanel(true, true);
	bool done = false, closed = false;
	while (!done && !shouldQuit()) {
		const ButtonId button = _interface->choosePanelButton();
		_lastEvent = Common::String::format("panel %s", Interface::buttonName(button));
		switch (button) {
		case kButtonClosePanel:
			done = true;
			break;
		case kButtonNewGame:
			_nextPlayer = askPlayer();
			if (_nextPlayer) {
				_game->stop();
				done = closed = true;
			} else {
				_interface->showCursor(kButtonNewGame);
			}
			break;
		case kButtonLoad:
			done = closed = _panelLoad = askLoad();
			if (!done)
				_interface->showCursor(kButtonLoad);
			break;
		case kButtonSave:
			// 0x2cd2e: the panel closes even if no game was saved.
			askSave();
			done = true;
			break;
		case kButtonConfig:
			// 0x2c82a
			done = askConfig() || _game->isLoading();
			if (!done)
				_interface->showCursor(kButtonConfig);
			break;
		case kButtonCredits:
		case kButtonIntro:
			_interface->closePanel();
			_panelOpen = false;
			_game->playList(button == kButtonCredits);
			done = closed = true;
			break;
		case kButtonExit:
			if (_interface->askExit())
				quitGame();
			break;
		case kButtonHelp:
			_game->showPanelHelp();
			break;
		default:
			break;
		}
	}
	if (!closed) {
		_interface->closePanel();
		_interface->showCursor(kPanelPlace);
	}
	_panelOpen = false;
	clearInput();
}

bool TexMurphyEngine::runDialog(Dialog &dialog, bool restore) {
	// The dialogs have their own colours.
	Graphics::Surface &surface = _screen->surface();
	const Common::Array<byte> pixels((const byte *)surface.getPixels(), kScreenWidth * kScreenHeight);
	_screen->pushPalette();
	const bool accepted = dialog.run();
	_screen->fadeOut();
	_screen->popPalette();
	if (!accepted || restore) {
		memcpy(surface.getPixels(), pixels.data(), pixels.size());
		_screen->fadeIn(0, 256, 8, "panel-fade");
		showMouse(true);
	}
	clearInput();
	return accepted;
}

bool TexMurphyEngine::askConfig() {
	_game->saveSettings();
	ConfigDialog dialog(this, *_screen, *_exe);
	return runDialog(dialog, true);
}

void TexMurphyEngine::syncSoundSettings() {
	Engine::syncSoundSettings();
	if (!_game)
		return;
	_mixer->setVolumeForSoundType(Audio::Mixer::kSFXSoundType, ConfMan.getInt("sfx_volume") * _game->digitalVolume() / 100);
	_game->updateMusicVolume();
}

Player *TexMurphyEngine::askPlayer() {
	PlayerDialog dialog(this, *_screen, *_exe);
	if (!runDialog(dialog))
		return nullptr;
	Player *player = dialog.player();
	_currentPlayer = player->name;
	return player;
}

bool TexMurphyEngine::askLoad() {
	LoadDialog dialog(this, *_screen, *_exe);
	if (!runDialog(dialog))
		return isLoadRequested();
	const SavedGame &game = dialog.game();
	if (game.slot < 0) {
		_game->loadOriginal(game.player, readOriginalGame(game.file));
		_loaded = !_playing;
		return true;
	}
	const Common::Error error = loadGameState(game.slot);
	if (error.getCode() != Common::kNoError)
		warning("Cannot load the game: %s", error.getDesc().c_str());
	return true;
}

void TexMurphyEngine::askSave() {
	SaveDialog dialog(this, *_screen, *_exe);
	runDialog(dialog, true);
}

void TexMurphyEngine::notWritten(const char *what) {
	warning("Not written yet: %s", what);
	GUI::MessageDialog dialog(Common::String::format("This part of the game is not written yet: %s.", what));
	dialog.runModal();
	clearInput();
}

bool TexMurphyEngine::isUAKM() const {
	return !strcmp(_desc->gameId, "uakm");
}

int TexMurphyEngine::movieFrame() const {
	if (!_movie)
		return -1;
	return MAX(_movie->getCurFrame(), _soundMovieFrame);
}

Common::String TexMurphyEngine::describeState() {
	return Common::String::format("game %s frame %u movie %s movieframe %d menu %s mouse %d,%d lastevent %s %s", _desc->gameId, _frameCount,
		_movie ? "playing" : "none", movieFrame(), _menuOpen ? "open" : "none",
		_mousePos.x, _mousePos.y, _lastEvent.empty() ? "none" : _lastEvent.c_str(),
		_playing ? _game->describe().c_str() : "");
}

Common::Error TexMurphyEngine::run() {
	initGraphics(kScreenWidth, kScreenHeight);

	_test = new TestScript(this);
	_test->load();
	_test->service();

	runUAKM();
	return Common::kNoError;
}

void TexMurphyEngine::runUAKM() {
	_exe = new ExeData();
	if (!_exe->load())
		error("Cannot read TEX197.EXE");
	_screen = new Screen(this, *_exe);
	if (!_screen->load())
		error("TEX197.EXE has no font");
	loadPlayers();

	// TEX197.EXE 0x3474f: file 6 (TITLE.AP), element 0, x 0, y 0x41, 6/60 s
	// for each frame, palette from colour 0.
	APArchive title;
	Common::SeekableReadStream *stream = title.open("TITLE.AP") ? title.createStream(0) : nullptr;
	PTFDecoder movie;
	if (stream && movie.loadStream(stream))
		playMovie(&movie, 0, 0x41, 0, 0, nullptr);
	else
		warning("Cannot open the title movie");

	_interface = new Interface(this, *_exe, *_screen);
	if (!_interface->load())
		error("Cannot load the main interface");
	_game = new UAKMGame(this, *_exe, *_screen, *_interface);
	if (!_game->load())
		error("Cannot load the game data");
	const int slot = ConfMan.getInt("save_slot");
	if (slot >= 0) {
		_menuOpen = true;
		if (loadGameState(slot).getCode() == Common::kNoError)
			runSaved();
	}
	while (!shouldQuit()) {
		Player *player = _nextPlayer;
		_nextPlayer = nullptr;
		if (player) {
			_playing = true;
			_game->newGame(player);
			_game->run();
			_playing = false;
		} else {
			runMenu();
		}
	}
	_game->saveSettings();
}

void TexMurphyEngine::runSaved() {
	_loaded = false;
	_menuOpen = false;
	_playing = true;
	_game->startSaved(nullptr);
	_game->run();
	_playing = false;
}

void TexMurphyEngine::runMenu() {
	// 0x3458b: the main interface opens with the auxiliary panel on it.
	_screen->fadeOut();
	_screen->clear();
	_interface->openMenu();
	_menuOpen = true;
	_test->onMenuOpen();
	clearInput();
	while (!shouldQuit()) {
		const ButtonId button = _interface->choosePanelButton();
		_lastEvent = Common::String::format("menu %s", Interface::buttonName(button));
		switch (button) {
		case kButtonNewGame:
			_nextPlayer = askPlayer();
			_interface->showCursor(kButtonNewGame);
			break;
		case kButtonExit:
			if (_interface->askExit())
				quitGame();
			break;
		case kButtonLoad:
			askLoad();
			_interface->showCursor(kButtonLoad);
			break;
		case kButtonConfig:
			askConfig();
			_interface->showCursor(kButtonConfig);
			break;
		case kButtonClosePanel:
			_interface->closePanel();
			_interface->sayStartGame();
			_interface->openPanel(false, true);
			break;
		case kButtonCredits:
		case kButtonIntro:
			_menuOpen = false;
			_playing = true;
			_game->playList(button == kButtonCredits);
			_playing = false;
			return;
		case kButtonHelp:
			_game->showPanelHelp();
			break;
		default:
			break;
		}
		if (_loaded) {
			runSaved();
			return;
		}
		if (_nextPlayer) {
			_menuOpen = false;
			return;
		}
	}
}

void TexMurphyEngine::waitTicks(uint ticks) {
	while (ticks-- && !shouldQuit()) {
		pollEvents();
		endFrame();
	}
}

void TexMurphyEngine::waitRetrace() {
	pollEvents();
	_system->updateScreen();
	_test->service();
	const uint32 now = _system->getMillis();
	if (_nextRetrace + 100 < now)
		_nextRetrace = now;
	_nextRetrace += kRetraceTime;
	if (_nextRetrace > now && !_test->isFast())
		_system->delayMillis((uint32)_nextRetrace - now);
	_nextFrameTime = _system->getMillis();

	_retraceTicks += kRetraceTime * 60 / 1000;
	if (_retraceTicks >= 1) {
		_retraceTicks -= 1;
		tick();
	}
}

void TexMurphyEngine::tick() {
	if (_playing && !_panelOpen)
		_game->tick();
}

void TexMurphyEngine::frameShown(const Common::String &name) {
	_system->updateScreen();
	_test->onFrame(name);
}

void TexMurphyEngine::drawLowRes(int x, int y) {
	// 0x11267: every second pixel of every second line
	const int left = x / 2, top = MAX(y / 2 - 20, 0);
	Graphics::Surface &surface = _screen->surface();
	for (int row = 0; row < kScreenHeight; row++) {
		const int line = row * 200 / kScreenHeight - top;
		if (line < 0 || line * 2 >= _movieSurface->h)
			continue;
		const byte *src = (const byte *)_movieSurface->getBasePtr(0, line * 2);
		byte *dst = (byte *)surface.getBasePtr(0, row);
		for (int column = left; column < kScreenWidth / 2 && (column - left) * 2 < _movieSurface->w; column++)
			dst[column * 2] = dst[column * 2 + 1] = src[(column - left) * 2];
	}
}

MovieResult TexMurphyEngine::playMovie(Video::VideoDecoder *movie, int x, int y, uint firstColor, uint soundTicks, UAKMGame *game) {
	_movie = movie;
	_soundMovieFrame = -1;
	MovieResult result = kMovieDone;
	// 0x2e243: the movies that fill the screen can play in the mode with 320x200 pixels. There are no captions in it.
	const bool lowRes = game && game->playsLowRes();
	UAKMGame *const captions = lowRes ? nullptr : game;
	if (lowRes)
		_screen->clear();
	clearInput();
	movie->start();
	while (!shouldQuit() && !movie->endOfVideo() && result == kMovieDone) {
		if (_test->skipsMovies())
			break;
		if (soundTicks) {
			const int frame = (int)((uint64)movie->getTime() * 60 / (1000 * soundTicks));
			if (frame != _soundMovieFrame) {
				_soundMovieFrame = frame;
				if (captions)
					captions->onMovieFrame(frame);
				_screen->present("speech");
			}
		} else if (movie->needsUpdate() || _test->isFast()) {
			_movieSurface = movie->decodeNextFrame();
			if (_movieSurface) {
				if (movie->hasDirtyPalette()) {
					_screen->setMoviePalette(movie->getPalette(), firstColor);
					if (game)
						game->onMoviePalette();
				}
				if (lowRes) {
					drawLowRes(x, y);
				} else {
					const int width = MIN<int>(_movieSurface->w, kScreenWidth - x);
					const int height = MIN<int>(_movieSurface->h, kScreenHeight - y);
					_screen->surface().copyRectToSurface(*_movieSurface, x, y, Common::Rect(width, height));
				}
				if (captions)
					captions->onMovieFrame(movie->getCurFrame());
				_screen->present("movie");
				_test->onMovieFrame(movie->getCurFrame());
			}
		}
		pollEvents();
		// The original's movie keys (0x2de36).
		while (hasKey()) {
			const Common::KeyCode key = takeKey();
			if (key == Common::KEYCODE_ESCAPE || key == Common::KEYCODE_RETURN)
				result = kMovieSkipped;
			else if (key == Common::KEYCODE_SPACE && result == kMovieDone)
				result = kMovieStopped;
			else if (key == Common::KEYCODE_p && _game && movie->getHeight() <= 350) {
				movie->pauseVideo(true);
				_game->showPause(!game);
				movie->pauseVideo(false);
			} else if (game && movie->getHeight() <= 350 && (key == Common::KEYCODE_x || key == Common::KEYCODE_F5)) {
				game->toggleMovieText();
			}
		}
		if (result == kMovieDone && (_clicked || _rightClicked || _middleClicked))
			result = kMovieStopped;
		if (result == kMovieDone) {
			if (game)
				game->animateButtons();
			endFrame();
		}
	}
	if (lowRes)
		_screen->clear();
	clearInput();
	movie->close();
	_movie = nullptr;
	_movieSurface = nullptr;
	_test->onMovieEnd();
	return result;
}

Common::KeyState TexMurphyEngine::takeKeyState() {
	if (_keys.empty())
		return Common::KeyState();
	return _keys.remove_at(0);
}

bool TexMurphyEngine::takeClick(Common::Point &pos) {
	const bool clicked = _clicked;
	_clicked = false;
	pos = _clickPos;
	return clicked;
}

bool TexMurphyEngine::takeRightClick() {
	const bool clicked = _rightClicked;
	_rightClicked = false;
	return clicked;
}

void TexMurphyEngine::clearInput() {
	_keys.clear();
	_clicked = false;
	_rightClicked = false;
	_middleClicked = false;
	_mouseMovement = Common::Point();
}

bool TexMurphyEngine::isKeyDown(Common::KeyCode key) const {
	for (uint i = 0; i < _keysDown.size(); i++) {
		if (_keysDown[i] == key)
			return true;
	}
	return false;
}

Common::Point TexMurphyEngine::mousePos() const {
	return _mousePos;
}

void TexMurphyEngine::showMouse(bool show) {
	CursorMan.showMouse(show);
}

void TexMurphyEngine::setMousePos(const Common::Point &pos) {
	_system->warpMouse(pos.x, pos.y);
	_mousePos = pos;
}

Common::Point TexMurphyEngine::takeMouseMovement() {
	const Common::Point movement = _mouseMovement;
	_mouseMovement = Common::Point();
	return movement;
}

void TexMurphyEngine::lockMouse(bool lock) {
	_system->lockMouse(lock);
	_mouseMovement = Common::Point();
}

void TexMurphyEngine::finishLoad() {
	if (_panelLoad)
		_interface->showCursor(kPanelPlace);
	_panelLoad = false;
}

bool TexMurphyEngine::takeMiddleClick() {
	const bool clicked = _middleClicked;
	_middleClicked = false;
	return clicked;
}

void TexMurphyEngine::loadPlayers() {
	Common::ScopedPtr<Common::InSaveFile> save(_saveFileMan->openForLoading(_targetName + ".players"));
	const byte version = save ? save->readByte() : 0;
	if (version && version <= kPlayerFileVersion) {
		const uint count = save->readByte();
		for (uint i = 0; i < count && !save->err(); i++) {
			Player player;
			player.name = save->readPascalString(false);
			player.finished = save->readByte();
			player.introSeen = save->readByte();
			player.file = version > 1 ? save->readPascalString(false) : newPlayerFile(player.name);
			_players.push_back(player);
		}
		if (!_players.empty())
			_currentPlayer = _players[0].name;
		return;
	}

	// The players of the original: u8, u8, 24 characters, finished, intro seen.
	Common::FSList files;
	const Common::FSNode directory = Common::FSNode(ConfMan.getPath("path")).getChild("PLAYERS");
	if (!directory.exists() || !directory.getChildren(files, Common::FSNode::kListFilesOnly))
		return;
	for (const Common::FSNode &node : files) {
		Common::File file;
		byte data[2 + kPlayerNameSize + 2];
		if (!node.getName().hasSuffixIgnoreCase(".plr") || !file.open(node) || file.read(data, sizeof(data)) != sizeof(data))
			continue;
		Player player;
		player.name = Common::String((const char *)data + 2, kPlayerNameSize);
		player.name.trim();
		player.finished = data[2 + kPlayerNameSize];
		player.introSeen = data[2 + kPlayerNameSize + 1];
		player.file = Common::String(node.getName().c_str(), MIN<uint>(node.getName().size() - 4, kPlayerFileSize));
		player.file.toUppercase();
		_players.push_back(player);
	}
	if (!_players.empty())
		_currentPlayer = _players[0].name;
}

void TexMurphyEngine::savePlayers() {
	Common::ScopedPtr<Common::OutSaveFile> save(_saveFileMan->openForSaving(_targetName + ".players"));
	if (!save) {
		warning("Cannot save the players");
		return;
	}
	save->writeByte(kPlayerFileVersion);
	save->writeByte(_players.size());
	for (uint i = 0; i < _players.size(); i++) {
		save->writeByte(_players[i].name.size());
		save->writeString(_players[i].name);
		save->writeByte(_players[i].finished);
		save->writeByte(_players[i].introSeen);
		save->writeByte(_players[i].file.size());
		save->writeString(_players[i].file);
	}
	save->finalize();
}

Player *TexMurphyEngine::findPlayer(const Common::String &name) {
	for (uint i = 0; i < _players.size(); i++) {
		if (_players[i].name == name)
			return &_players[i];
	}
	return nullptr;
}

Common::String TexMurphyEngine::newPlayerFile(const Common::String &name) const {
	// 0x21894: six characters and a number.
	Common::String file = name.substr(0, kPlayerFileSize - 2);
	for (uint i = 0; i < file.size(); i++) {
		if (file[i] == ' ')
			file.setChar('_', i);
	}
	while (file.size() < kPlayerFileSize - 2)
		file += '_';
	for (uint number = 0; number < 100; number++) {
		const Common::String numbered = file + Common::String::format("%02u", number);
		bool used = false;
		for (uint i = 0; i < _players.size(); i++)
			used |= _players[i].file == numbered;
		if (!used)
			return numbered;
	}
	return file + "99";
}

Player *TexMurphyEngine::addPlayer(const Common::String &name) {
	if (!findPlayer(name)) {
		Player player;
		player.name = name;
		player.file = newPlayerFile(name);
		_players.push_back(player);
		savePlayers();
		if (_game->player())
			_game->setPlayer(findPlayer(_currentPlayer));
	}
	return findPlayer(name);
}

void TexMurphyEngine::deletePlayer(const Common::String &name) {
	const Common::Array<SavedGame> games = savedGames(name);
	for (uint i = 0; i < games.size(); i++)
		deleteSavedGame(games[i]);
	for (uint i = 0; i < _players.size(); i++) {
		if (_players[i].name == name) {
			_players.remove_at(i);
			break;
		}
	}
	savePlayers();
	if (_currentPlayer == name)
		_currentPlayer.clear();
	if (_game->player())
		_game->setPlayer(findPlayer(_currentPlayer));
}

Common::Array<Common::String> TexMurphyEngine::playerNames() const {
	Common::Array<Common::String> names;
	for (uint i = 0; i < _players.size(); i++)
		names.push_back(_players[i].name);
	Common::sort(names.begin(), names.end());
	return names;
}

static Common::String fixedString(const byte *data, uint size) {
	Common::String text((const char *)data, size);
	text.trim();
	return text;
}

Common::Array<SavedGame> TexMurphyEngine::savedGames(const Common::String &player) const {
	Common::Array<SavedGame> games;
	Common::String prefix;
	for (uint i = 0; i < _players.size(); i++) {
		if (_players[i].name == player)
			prefix = _players[i].file;
	}
	const SaveStateList list = getMetaEngine()->listSaves(_targetName.c_str());
	for (uint i = 0; i < list.size(); i++) {
		SavedGame game;
		game.slot = list[i].getSaveSlot();
		Common::ScopedPtr<Common::InSaveFile> file(_saveFileMan->openForLoading(getSaveStateName(game.slot)));
		if (!file || !_game->readHeader(*file, game) || game.player != player)
			continue;
		if (game.file.empty())
			game.file = prefix + Common::String::format(".S%02d", game.slot);
		ExtendedSavegameHeader header;
		if (MetaEngine::readSavegameHeader(file.get(), &header)) {
			uint16 year;
			uint8 month, day, hour, minute;
			MetaEngine::decodeSavegameDate(&header, year, month, day);
			MetaEngine::decodeSavegameTime(&header, hour, minute);
			game.year = year;
			game.month = month;
			game.monthDay = day;
			game.hour = hour;
			game.minute = minute;
		}
		games.push_back(game);
	}
	// The saved games of the original, which comes with some.
	Common::FSList files;
	const Common::FSNode directory = Common::FSNode(ConfMan.getPath("path")).getChild("GAMES");
	if (!directory.exists() || !directory.getChildren(files, Common::FSNode::kListFilesOnly))
		return games;
	const Common::String deleted = ConfMan.get("deleted_games", _targetName);
	for (const Common::FSNode &node : files) {
		SavedGame game;
		game.file = node.getName();
		game.file.toUppercase();
		bool hidden = deleted.contains(game.file) || !game.file.hasPrefix(prefix + ".") || !game.hasNumber();
		for (uint i = 0; i < games.size(); i++)
			hidden |= games[i].file == game.file;
		const Common::Array<byte> data = hidden ? Common::Array<byte>() : readOriginalGame(game.file);
		if (data.empty())
			continue;
		game.player = player;
		game.location = fixedString(&data[0x1a], 30);
		game.day = CLIP<uint>(data[0x38], 1, 7);
		game.year = READ_LE_UINT16(&data[0x39]);
		game.month = data[0x3b];
		game.monthDay = data[0x3c];
		game.hour = data[0x3d];
		game.minute = data[0x3e];
		game.comment = fixedString(&data[0x40], 0x50);
		games.push_back(game);
	}
	return games;
}

Common::Array<byte> TexMurphyEngine::readOriginalGame(const Common::String &name) const {
	Common::File file;
	const Common::FSNode node = Common::FSNode(ConfMan.getPath("path")).getChild("GAMES").getChild(name);
	if (!node.exists() || !file.open(node))
		return Common::Array<byte>();
	Common::Array<byte> data = readAll(file);
	if (data.size() != kOriginalHeaderSize + GameState::kEnd - GameState::kBase)
		data.clear();
	return data;
}

void TexMurphyEngine::deleteSavedGame(const SavedGame &game) {
	if (game.slot >= 0)
		_saveFileMan->removeSavefile(getSaveStateName(game.slot));
	// The files of the original stay.
	if (!readOriginalGame(game.file).empty()) {
		ConfMan.set("deleted_games", ConfMan.get("deleted_games", _targetName) + " " + game.file, _targetName);
		ConfMan.flushToDisk();
	}
}

Common::String TexMurphyEngine::lastGameFile() const {
	Common::String last;
	const Common::Array<SavedGame> games = savedGames(_currentPlayer);
	for (uint i = 0; i < games.size(); i++) {
		if (games[i].hasNumber() && games[i].file > last)
			last = games[i].file;
	}
	if (last.empty()) {
		for (uint i = 0; i < _players.size(); i++) {
			if (_players[i].name == _currentPlayer)
				last = _players[i].file + ".000";
		}
	}
	return last;
}

SavedGame TexMurphyEngine::describeGame() const {
	SavedGame game;
	game.player = _currentPlayer;
	_game->describe(game);
	TimeDate now;
	_system->getTimeAndDate(now);
	game.year = now.tm_year + 1900;
	game.month = now.tm_mon + 1;
	game.monthDay = now.tm_mday;
	game.hour = now.tm_hour;
	game.minute = now.tm_min;
	return game;
}

bool TexMurphyEngine::saveGame(const Common::String &file, int slot) {
	if (slot < 0) {
		const SaveStateList list = getMetaEngine()->listSaves(_targetName.c_str());
		slot = getAutosaveSlot() + 1;
		for (bool used = true; used; slot += used) {
			used = false;
			for (uint i = 0; i < list.size(); i++)
				used |= list[i].getSaveSlot() == slot;
		}
	}
	const SavedGame game = describeGame();
	_game->setSaveName(file, _comment);
	const Common::Error error = saveGameState(slot, Common::String::format("%s - Day %u, %s%s%s", file.c_str(), game.day,
		game.location.c_str(), _comment.empty() ? "" : " - ", _comment.c_str()));
	if (error.getCode() != Common::kNoError)
		warning("Cannot save the game: %s", error.getDesc().c_str());
	return error.getCode() == Common::kNoError;
}

void TexMurphyEngine::pollEvents() {
	Common::Event event;
	while (_eventMan->pollEvent(event)) {
		switch (event.type) {
		case Common::EVENT_KEYDOWN:
			_lastEvent = Common::String::format("key %d", event.kbd.keycode);
			_keys.push_back(event.kbd);
			if (!isKeyDown(event.kbd.keycode))
				_keysDown.push_back(event.kbd.keycode);
			break;
		case Common::EVENT_KEYUP:
			for (uint i = 0; i < _keysDown.size(); i++) {
				if (_keysDown[i] == event.kbd.keycode) {
					_keysDown.remove_at(i);
					break;
				}
			}
			break;
		case Common::EVENT_MOUSEMOVE:
			_mouseMovement += event.relMouse;
			_mousePos = event.mouse;
			break;
		case Common::EVENT_MBUTTONDOWN:
			_middleClicked = true;
			break;
		case Common::EVENT_LBUTTONDOWN:
			_lastEvent = Common::String::format("click %d,%d", event.mouse.x, event.mouse.y);
			_clickPos = _mousePos = event.mouse;
			_clicked = true;
			_leftDown = true;
			break;
		case Common::EVENT_LBUTTONUP:
			_leftDown = false;
			break;
		case Common::EVENT_RBUTTONDOWN:
			_lastEvent = Common::String::format("rclick %d,%d", event.mouse.x, event.mouse.y);
			_mousePos = event.mouse;
			_rightClicked = true;
			_rightDown = true;
			break;
		case Common::EVENT_RBUTTONUP:
			_rightDown = false;
			break;
		default:
			break;
		}
	}
}

void TexMurphyEngine::testLog(const Common::String &text) {
	_test->log(text);
}

void TexMurphyEngine::endFrame() {
	if (!_test->isFast() || _frameCount % 16 == 0)
		_system->updateScreen();
	_test->service();
	_frameCount++;
	tick();
	// Speech plays at its own speed.
	if (_test->isFast() && !(_movie && _soundMovieFrame >= 0)) {
		_nextFrameTime = _system->getMillis();
		return;
	}

	// Game frames are 1/60 s.
	const uint32 now = _system->getMillis();
	if (_nextFrameTime + 100 < now)
		_nextFrameTime = now;
	_nextFrameTime += (_frameCount % 3) ? 17 : 16;
	if (_nextFrameTime > now)
		_system->delayMillis(_nextFrameTime - now);
}

} // End of namespace TexMurphy
