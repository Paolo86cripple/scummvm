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

#include "base/plugins.h"
#include "common/savefile.h"
#include "common/system.h"
#include "common/translation.h"
#include "engines/advancedDetector.h"

#include "blackdahlia/blackdahlia.h"
#include "blackdahlia/detection.h"

namespace BlackDahlia {

// bd.ini [options] that are not ScummVM settings already (subtitles, volume
// and brightness are)
static const ADExtraGuiOptionsMap optionsList[] = {
	{
		GAMEOPTION_SCANLINES,
		{
			_s("Movie scanlines"),
			_s("Leave every other line of the conversation and cut-scene movies black, as the original did"),
			"bd_scanlines",
			true,
			0,
			0
		}
	},
	{
		GAMEOPTION_SOFT_SCANLINES,
		{
			_s("Softer scanlines"),
			_s("Draw the movie scanlines at half brightness instead of black"),
			"bd_scanlines_soft",
			false,
			0,
			0
		}
	},
	{
		GAMEOPTION_EDGE_SCROLL,
		{
			_s("Spin edges"),
			_s("Turn the view when the pointer rests near the edge of the screen (the original's \"spin edges\" option)"),
			"bd_edge_scroll",
			false,
			0,
			0
		}
	},
	AD_EXTRA_GUI_OPTIONS_TERMINATOR
};

} // End of namespace BlackDahlia

class BlackDahliaMetaEngine : public AdvancedMetaEngine<ADGameDescription> {
public:
	const char *getName() const override {
		return "blackdahlia";
	}

	const ADExtraGuiOptionsMap *getAdvancedExtraGuiOptions() const override {
		return BlackDahlia::optionsList;
	}

	bool hasFeature(MetaEngineFeature f) const override {
		return (f == kSupportsLoadingDuringStartup) || checkExtendedSaves(f);
	}

	Common::Error createInstance(OSystem *syst, Engine **engine, const ADGameDescription *desc) const override {
		*engine = new BlackDahlia::BlackDahliaEngine(syst, desc);
		return Common::kNoError;
	}

	int getMaximumSaveSlot() const override { return 99; }
};

#if PLUGIN_ENABLED_DYNAMIC(BLACKDAHLIA)
REGISTER_PLUGIN_DYNAMIC(BLACKDAHLIA, PLUGIN_TYPE_ENGINE, BlackDahliaMetaEngine);
#else
REGISTER_PLUGIN_STATIC(BLACKDAHLIA, PLUGIN_TYPE_ENGINE, BlackDahliaMetaEngine);
#endif
