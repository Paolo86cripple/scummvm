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

#ifndef TEXMURPHY_PANDORA_PANDORA_H
#define TEXMURPHY_PANDORA_PANDORA_H

#include "engines/engine.h"

#include "texmurphy/host/dos.h"

struct ADGameDescription;

namespace TexMurphy {

class DosTest;

/** Let the decoder of the movies run as native code. */
void replacePandoraMovies(Host::Dos &d);

/**
 * The Pandora Directive. The program of the game runs in the interpreter of host/. What is
 * written for it here are the functions that replace parts of it, by address.
 */
class PandoraEngine : public Engine, public Host::DosListener {
public:
	PandoraEngine(OSystem *syst, const ADGameDescription *desc);
	~PandoraEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;

	void onService() override;
	void onMovieFrame() override;

private:
	Host::Dos *_dos;
	DosTest *_test;
};

} // End of namespace TexMurphy

#endif
