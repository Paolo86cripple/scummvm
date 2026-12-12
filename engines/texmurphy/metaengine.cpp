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

#include "engines/advancedDetector.h"

#include "texmurphy/detection.h"
#include "texmurphy/overseer/overseer.h"
#include "texmurphy/pandora/pandora.h"
#include "texmurphy/texmurphy.h"

class TexMurphyMetaEngine : public AdvancedMetaEngine<ADGameDescription> {
public:
	const char *getName() const override {
		return "texmurphy";
	}

	bool hasFeature(MetaEngineFeature f) const override {
		return checkExtendedSaves(f) || f == kSupportsLoadingDuringStartup;
	}

	Common::Error createInstance(OSystem *syst, Engine **engine, const ADGameDescription *desc) const override {
		if (!strcmp(desc->gameId, "overseer"))
			*engine = new TexMurphy::OverseerEngine(syst, desc);
		else if (!strcmp(desc->gameId, "pandora"))
			*engine = new TexMurphy::PandoraEngine(syst, desc);
		else
			*engine = new TexMurphy::TexMurphyEngine(syst, desc);
		return Common::kNoError;
	}
};

#if PLUGIN_ENABLED_DYNAMIC(TEXMURPHY)
REGISTER_PLUGIN_DYNAMIC(TEXMURPHY, PLUGIN_TYPE_ENGINE, TexMurphyMetaEngine);
#else
REGISTER_PLUGIN_STATIC(TEXMURPHY, PLUGIN_TYPE_ENGINE, TexMurphyMetaEngine);
#endif
