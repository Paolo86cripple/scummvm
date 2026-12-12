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

#ifndef TEXMURPHY_TEXMURPHY_H
#define TEXMURPHY_TEXMURPHY_H

#include "common/array.h"
#include "common/keyboard.h"
#include "common/rect.h"
#include "common/str.h"

#include "engines/engine.h"

#include "texmurphy/game.h"

struct ADGameDescription;

namespace Audio {
class Mixer;
}

namespace Graphics {
struct Surface;
}

namespace Video {
class VideoDecoder;
}

namespace TexMurphy {

class ExeData;
class Interface;
class Dialog;
class Screen;
class TestScript;

enum MovieResult {
	kMovieDone,
	kMovieStopped, ///< By Space or the mouse.
	kMovieSkipped  ///< By Esc or Enter.
};

class TexMurphyEngine : public Engine {
public:
	TexMurphyEngine(OSystem *syst, const ADGameDescription *desc);
	~TexMurphyEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;
	void syncSoundSettings() override;
	bool canLoadGameStateCurrently(Common::U32String *msg = nullptr) override;
	bool canSaveGameStateCurrently(Common::U32String *msg = nullptr) override;
	Common::Error loadGameStream(Common::SeekableReadStream *stream) override;
	Common::Error saveGameStream(Common::WriteStream *stream, bool isAutosave = false) override;

	bool isUAKM() const;
	Audio::Mixer *mixer() { return _mixer; }

	// For the test script.
	bool isMoviePlaying() const { return _movie != nullptr; }
	void testLog(const Common::String &text);
	int movieFrame() const;
	const Graphics::Surface *movieSurface() const { return _movieSurface; }
	Common::String describeState();
	UAKMGame *game() { return _game; }
	const Interface &interface() const { return *_interface; }

	/** Update the screen; the name identifies the picture in the test log. */
	void frameShown(const Common::String &name);
	/** Wait in 1/60 s while events and the test script run. */
	void waitTicks(uint ticks);
	/** Wait for the next vertical retrace of the original's 640x480 mode (70.086 Hz). */
	void waitRetrace();

	/**
	 * Play a movie.
	 * @param firstColor   palette entries below this one stay as they are
	 * @param soundTicks   when not 0: the frame for the captions is the time divided by this
	 * @param game         shows the captions
	 */
	MovieResult playMovie(Video::VideoDecoder *movie, int x, int y, uint firstColor, uint soundTicks, UAKMGame *game);

	// Input since the last call of clearInput() or of one of the functions that take it.
	bool hasKey() const { return !_keys.empty(); }
	bool hasInput() const { return _clicked || _rightClicked || hasKey(); }
	Common::KeyState takeKeyState();
	Common::KeyCode takeKey() { return takeKeyState().keycode; }
	bool takeClick(Common::Point &pos);
	bool takeRightClick();
	void clearInput();
	bool isKeyDown(Common::KeyCode key) const;
	Common::Point mousePos() const;
	bool isLeftDown() const { return _leftDown; }
	bool isRightDown() const { return _rightDown; }
	void showMouse(bool show);
	void setMousePos(const Common::Point &pos);
	/** The movement of the mouse since the last call. While it is locked it has no position. */
	Common::Point takeMouseMovement();
	void lockMouse(bool lock);
	bool takeMiddleClick();

	void savePlayers();
	Common::Array<Common::String> playerNames() const;
	/** The player of the running game, or the last one. */
	const Common::String &currentPlayer() const { return _currentPlayer; }
	void setCurrentPlayer(const Common::String &name) { _currentPlayer = name; }
	/** Find a player, or make a new one. */
	Player *addPlayer(const Common::String &name);
	/** Delete a player and all the saved games. */
	void deletePlayer(const Common::String &name);
	Common::Array<SavedGame> savedGames(const Common::String &player) const;
	void deleteSavedGame(const SavedGame &game);
	/** A saved game of the original, empty if there is none. */
	Common::Array<byte> readOriginalGame(const Common::String &name) const;
	/** The game from the LOAD screen has started. */
	void finishLoad();
	/** Save in a slot, or in a free one. */
	bool saveGame(const Common::String &file, int slot);
	/** What a save would be now. */
	SavedGame describeGame() const;
	/** The file with the highest number of the current player (0x21495). */
	Common::String lastGameFile() const;
	const Common::String &comment() const { return _comment; }
	void setComment(const Common::String &comment) { _comment = comment; }
	bool isPlaying() const { return _playing; }
	bool isLoadRequested() const { return _loaded || (_game && _game->isLoading()); }
	bool isPanelOpen() const { return _panelOpen; }
	/** Run the auxiliary panel of a game (0x2c214). */
	void gamePanel();
	/** Tell the player about a part of the game that is not written yet. */
	void notWritten(const char *what);

private:
	/** Show the frame of the movie as it is in the mode with 320x200 pixels. */
	void drawLowRes(int x, int y);
	void loadPlayers();
	Player *findPlayer(const Common::String &name);
	Common::String newPlayerFile(const Common::String &name) const;
	void pollEvents();
	void endFrame();
	void tick();

	/** Boot sequence of Under a Killing Moon. */
	void runUAKM();
	void runMenu();
	/** Show a screen for a new game, to load or to save. Returns false for Cancel. */
	bool runDialog(Dialog &dialog, bool restore = false);
	Player *askPlayer();
	bool askLoad();
	void askSave();
	/** Show the settings. Returns false for Cancel. */
	bool askConfig();
	void runSaved();

	const ADGameDescription *_desc;
	TestScript *_test;
	Video::VideoDecoder *_movie;
	int _soundMovieFrame;
	const Graphics::Surface *_movieSurface;
	Common::String _lastEvent;
	ExeData *_exe;
	Screen *_screen;
	Interface *_interface;
	UAKMGame *_game;
	Common::Array<Player> _players;
	Common::String _currentPlayer, _comment; ///< 0x9b399 and 0x9ae40.
	bool _menuOpen, _playing, _loaded, _panelOpen, _panelLoad;
	Player *_nextPlayer; ///< Starts a new game as soon as the running one stops.
	Common::Point _clickPos;
	Common::Point _mousePos; ///< Not the one of the backend, which is late after setMousePos().
	Common::Point _mouseMovement;
	bool _clicked, _rightClicked, _middleClicked, _leftDown, _rightDown;
	Common::Array<Common::KeyState> _keys;
	Common::Array<Common::KeyCode> _keysDown;
	uint32 _frameCount, _nextFrameTime;
	double _nextRetrace, _retraceTicks;
};

} // End of namespace TexMurphy

#endif
