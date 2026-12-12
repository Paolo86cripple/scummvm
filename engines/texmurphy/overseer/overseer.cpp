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

#include "texmurphy/overseer/overseer.h"
#include "texmurphy/overseer/movie.h"
#include "texmurphy/overseer/test.h"

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/system.h"

#include "engines/advancedDetector.h"
#include "engines/util.h"

#include "graphics/cursorman.h"
#include "graphics/pixelformat.h"

namespace TexMurphy {

OverseerEngine::OverseerEngine(OSystem *syst, const ADGameDescription *desc) : Engine(syst), _windows(nullptr), _test(nullptr) {
}

OverseerEngine::~OverseerEngine() {
	delete _test;
	delete _windows;
}

bool OverseerEngine::hasFeature(EngineFeature f) const {
	return f == kSupportsReturnToLauncher;
}

Common::Error OverseerEngine::run() {
	_windows = new Host::Windows(_system, Common::FSNode(ConfMan.getPath("path")), _targetName);
	_windows->setListener(this);
	_test = new OverseerTest(*_windows);
	_windows->setMode(640, 480, 16);
	CursorMan.showMouse(false);
	addTexDll(*_windows);
	const uint32 module = _windows->loadModule("OVERSEER.EXE", 0x400000);
	if (!module)
		return Common::kNoGameDataFoundError;
	installOverseerHooks(*_windows);
	_windows->run(module);
	debug(1, "the program has ended");
	return Common::kNoError;
}

void OverseerEngine::onService() {
	if (shouldQuit())
		_windows->cpu().quit();
	serviceMovie(*_windows);
	_test->service();
}

void OverseerEngine::onIdle() {
	_test->idle();
}

void OverseerEngine::onFrame() {
}

} // End of namespace TexMurphy
