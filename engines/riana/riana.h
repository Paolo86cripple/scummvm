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

#ifndef RIANA_RIANA_H
#define RIANA_RIANA_H

#include "common/array.h"
#include "common/fs.h"
#include "common/ptr.h"
#include "common/random.h"
#include "common/rect.h"
#include "engines/engine.h"
#include "graphics/surface.h"

#include "riana/props.h"

struct ADGameDescription;

namespace Riana {

class TestScript;

class RianaEngine : public Engine {
public:
	RianaEngine(OSystem *syst, const ADGameDescription *desc);
	~RianaEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;
	void pauseEngineIntern(bool pause) override;
	bool canLoadGameStateCurrently(Common::U32String *msg = nullptr) override;
	bool canSaveGameStateCurrently(Common::U32String *msg = nullptr) override;
	Common::Error saveGameStream(Common::WriteStream *stream, bool isAutosave = false) override;
	Common::Error loadGameStream(Common::SeekableReadStream *stream) override;

	// Time. In fast mode, for tests, each frame takes one tick of a clock of its own.
	uint32 ticks() const;
	uint32 millis() const;
	bool isFast() const { return _fast; }
	void setFast(bool fast);

	// Files. Names are in the form of the game: folders with colons.
	Common::SeekableReadStream *openFile(const Common::String &name, bool scene = false);
	Movie *openMovie(const Common::String &name);
	/** The letter of the disc in the drive, for a prop that asks. */
	char answerDisc(const Prop &asker);

	// Messages
	void post(const Message &m);
	void click(bool down);
	void skip();

	// Scenes
	void goTo(const SceneSpec &spec) { _target = spec; _hasTarget = true; }
	void setSwitching() { _switching = true; }
	const SceneSpec &previousScene() const { return _previous; }
	const SceneSpec &beforePreviousScene() const { return _beforePrevious; }
	const Common::String &sceneName() const { return _scene.name; }
	/** The name of the lot, for lists of scene names. */
	Common::String lotName() const;
	const Common::Array<Prop *> &props() const { return _props; }
	const Common::Array<Message> &queue() const { return _queue; }

	// Screen
	const Graphics::PixelFormat &format() const { return _format; }
	void blit(Graphics::Surface &dst, const Picture &pic, const Common::Rect &rect);
	/** Make the picture of a movie that stops part of the background. */
	void captureMovie(MovieProp *prop);
	void suspendDrawing(int step) { _suspend += step; }
	void setSuspend(int value) { _suspend = value; }
	const Graphics::Surface &compose(bool floating = true);

	// Mouse
	Common::Point mouse() const { return _mouse; }
	void setMouse(const Common::Point &p) { _mouse = p; }
	Prop *cursorProp() const { return _cursor; }
	void setCursorProp(Prop *p);

	// Saved games, from the game itself
	void gameLoadDialog();
	void gameSaveDialog();
	void gameSave();

	uint getRandom(uint n) { return _random.getRandomNumber(n - 1); }
	uint rnd(uint n) { return n ? getRandom(n) : 0; }
	void setTrace(bool on) { _trace = on; }
	int disc() const { return _disc; }
	/** True while a movie plays on the screen. */
	bool movieRuns() const;
	bool busy() const;

	/** Values of the two emotions that were picked. */
	int32 _emo[2];
	/** For tests: the slot that the dialogs of the game use, or -1. */
	int _testSlot;

private:
	struct SavedGame {
		Common::Array<Prop *> props;
		SceneSpec target, previous, beforePrevious;
		bool menu, switching;
		int disc;
		int32 emo[2];
	};

	bool frame();
	void handleEvents();
	void dispatch();
	bool dispatchPass();
	void broadcast(Message m);
	bool readScene(Common::SeekableReadStream &s, Common::Array<Prop *> &props);
	bool changeScene(const SceneSpec &spec, bool loading);
	void applyLoad();
	void destroy(Prop *p);
	void drawMovie(MovieProp *prop);
	void show();
	LotProp *lot() const;

	const ADGameDescription *_desc;
	Common::RandomSource _random;
	TestScript *_test;

	Common::SharedPtr<Common::FSDirectory> _data[3], _local[3][2];
	int _disc;

	Graphics::PixelFormat _format;
	Graphics::Surface _screen, _background;
	int _suspend;

	Common::Array<Prop *> _props, _globals;
	Common::Array<Message> _queue;
	int _clears;
	uint32 _lastPass;

	SceneSpec _scene, _previous, _beforePrevious, _target;
	bool _hasTarget, _switching;

	Common::Point _mouse;
	Prop *_cursor;
	uint32 _lastSkip;

	bool _fast, _trace;
	uint32 _fastTicks, _clockBase;

	bool _gameSave, _saveWanted;
	SavedGame *_pendingLoad;
};

} // End of namespace Riana

#endif
