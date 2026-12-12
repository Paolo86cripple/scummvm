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

#ifndef TEXMURPHY_OVERSEER_OVERSEER_H
#define TEXMURPHY_OVERSEER_OVERSEER_H

#include "common/random.h"

#include "engines/engine.h"

#include "texmurphy/host/windows.h"

struct ADGameDescription;

namespace TexMurphy {

class OverseerTest;

/**
 * Tex Murphy: Overseer. The program of the game runs in the interpreter of host/. What is
 * written for it here are the functions that replace parts of it, by address (hooks.cpp).
 */
class OverseerEngine : public Engine, public Host::Listener {
public:
	OverseerEngine(OSystem *syst, const ADGameDescription *desc);
	~OverseerEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;

	void onService() override;
	void onIdle() override;
	void onFrame() override;

private:
	Host::Windows *_windows;
	OverseerTest *_test;
};

/** Replace functions of the program. */
void installOverseerHooks(Host::Windows &w);
void installNative(Host::Windows &w);

} // End of namespace TexMurphy

#endif
