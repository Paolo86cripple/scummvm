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


#ifndef HELL_HELL_H
#define HELL_HELL_H

#include "common/keyboard.h"
#include "common/rect.h"
#include "engines/engine.h"
#include "graphics/surface.h"

struct ADGameDescription;

namespace Hell {

class Machine;
class Music;
class TestScript;

class HellEngine : public Engine {
public:
	HellEngine(OSystem *syst, const ADGameDescription *desc);
	~HellEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;

	Graphics::Surface *screen() { return &_screen; }
	Music *music();
	/** The test script, or null in normal play. */
	TestScript *test() { return _test; }

	/** The computer that runs the game, or null during cutscene tests. */
	Machine *machine() { return _machine; }
	/** Start the programs of the game. */
	bool startGame();
	/** Put the display of the machine on the screen. */
	void showMachine();
	/** The scancode of a key, or 0. Grey keys are marked with 0x100. */
	static uint16 scancode(Common::KeyCode key);

	void updateScreen(const Common::Rect &rect);

	/** BIOS timer ticks, 18.2 a second. */
	uint32 ticks() const;
	/** Wait until a number of ticks after start, or until a key. */
	void waitTicks(uint32 start, uint32 count);

	/** Handle input. Returns true when a key or button ends the present wait. */
	bool poll();
	bool aborted() const { return _abort || shouldQuit(); }
	void clearAbort() { _abort = false; }

	/** Fast mode for tests: waits take no time. */
	void setFast(bool fast) { _fast = fast; }
	bool isFast() const { return _fast; }

private:
	const ADGameDescription *_desc;
	Graphics::Surface _screen;
	void playGame();
	void handleInput();

	Machine *_machine;
	Music *_music;
	TestScript *_test;
	bool _abort, _paused, _fast;
	uint32 _fastTicks;
};

} // End of namespace Hell

#endif
