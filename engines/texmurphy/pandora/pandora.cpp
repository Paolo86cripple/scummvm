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

#include "texmurphy/pandora/pandora.h"
#include "texmurphy/host/dos_test.h"

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/system.h"

#include "engines/advancedDetector.h"
#include "engines/util.h"

#include "graphics/cursorman.h"

namespace TexMurphy {

enum {
	kCursor = 0xd0167
};

PandoraEngine::PandoraEngine(OSystem *syst, const ADGameDescription *desc) : Engine(syst), _dos(nullptr), _test(nullptr) {
}

PandoraEngine::~PandoraEngine() {
	delete _test;
	delete _dos;
}

bool PandoraEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher;
}

Common::Error PandoraEngine::run() {
	initGraphics(640, 480);
	CursorMan.showMouse(false);
	_dos = new Host::Dos(_system, Common::FSNode(ConfMan.getPath("path")), _targetName, "TEX4");
	_dos->setListener(this);
	_test = new DosTest(*_dos, kCursor);
	_system->lockMouse(true);
	if (!_dos->load("TEX4.EXE"))
		return Common::kNoGameDataFoundError;
	replacePandoraMovies(*_dos);
	_dos->run();
	_system->lockMouse(false);
	debug(1, "the program has ended");
	return Common::kNoError;
}

void PandoraEngine::onMovieFrame() {
	_test->movieFrame();
}

void PandoraEngine::onService() {
	if (shouldQuit())
		_dos->cpu().quit();
	_test->service();
}

} // End of namespace TexMurphy
