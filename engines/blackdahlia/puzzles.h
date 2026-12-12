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

#ifndef BLACKDAHLIA_PUZZLES_H
#define BLACKDAHLIA_PUZZLES_H

#include "common/queue.h"
#include "blackdahlia/blackdahlia.h"

namespace BlackDahlia {

/** Input state for one frame of a puzzle loop. */
struct PuzzleInput {
	Common::Point mouse;
	bool down;      // left button pressed this frame
	bool up;        // left button released this frame
	bool held;      // left button is held
	bool rdown;     // right button pressed this frame
	int key;        // ascii / 27 for Esc, 0 if none
	bool quit;      // engine wants to stop or a game is being restored
	PuzzleInput() : down(false), up(false), held(false), rdown(false), key(0), quit(false) {}
};

/**
 * Shared scaffolding for the hard-coded puzzles of bd_win.exe (do_function
 * codes below 100). Each puzzle mounts its PUZZLE.PL library, draws into the
 * 600x300 view (or full screen for close-ups) and returns when finished;
 * results are reported through the script flag passed as its argument.
 */
/** All frames of a Smacker file (puzzle dials, levers...). */
struct FrameSet {
	Common::Array<PalImage *> frames;
	~FrameSet() { clear(); }
	void clear() {
		for (uint i = 0; i < frames.size(); i++)
			delete frames[i];
		frames.clear();
	}
	uint size() const { return frames.size(); }
	const PalImage &operator[](uint i) const { return *frames[i]; }
};

class Puzzle {
public:
	Puzzle(BlackDahliaEngine *vm, const char *library);
	virtual ~Puzzle();
	bool ok() const { return _ok; }

protected:
	BlackDahliaEngine *_vm;
	bool _ok;
	bool _held;
	Common::Queue<int> _keys;

	bool load(const Common::String &name, PalImage &img);
	/** Load a PCX sprite whose top-left pixel colour is transparent. */
	bool loadKeyed(const Common::String &name, PalImage &img);
	/** Decode every frame of a Smacker file. */
	bool loadFrames(const Common::String &name, FrameSet &set);
	void sound(const Common::String &wav);
	/** Play a Smacker clip at screen (x, y); false if the game must stop. */
	bool playClip(const Common::String &name, int x, int y);
	/** Draw a 600x450 puzzle backdrop centred on the cleared screen. */
	void backdrop(const PalImage &img);
	/** Poll input; returns false when the puzzle must end (quit/restore). */
	bool input(PuzzleInput &in);
	/** Clear the screen to black and draw an image at view coordinates. */
	void clearView();
	void draw(const PalImage &img, int x, int y);          // view-relative
	void drawScreen(const PalImage &img, int x, int y);    // screen-relative
	void show();
	/** Draw img over the screen at (x, y) with opacity alpha (0..255). */
	void blend(const PalImage &img, int x, int y, int alpha);
	Common::Point toView(const Common::Point &screen) const {
		return Common::Point(screen.x - kViewX, screen.y - kViewY);
	}
	/** True if pixel (x, y) of img placed at pos is opaque. */
	static bool opaqueAt(const PalImage &img, const Common::Point &pos, const Common::Point &p);
	/** The opaque pixel of img placed at pos nearest its middle (for the state report). */
	static Common::Point opaquePoint(const PalImage &img, const Common::Point &pos);
	/** Full-screen close-up until a click or key; false if the game must stop. */
	bool closeup(const PalImage &img);
	void wait(uint32 ms);
};

} // End of namespace BlackDahlia

#endif
