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
#include "common/system.h"
#include "common/translation.h"
#include "engines/advancedDetector.h"

#include "jmp3/jmp3.h"
#include "jmp3/detection.h"

static const ADExtraGuiOptionsMap optionsList[] = {
	{
		GAMEOPTION_FLYBYS,
		{
			_s("Play flybys"),
			_s("Show the flyby movie after a time jump"),
			"flybys",
			true,
			0,
			0
		}
	},
	{
		GAMEOPTION_CHIME,
		{
			_s("Comment chime"),
			_s("Play a chime when Arthur has a new comment"),
			"chime",
			true,
			0,
			0
		}
	},
	{
		GAMEOPTION_TURBO_LOCK,
		{
			_s("Caps Lock turbo"),
			_s("Walk fast while Caps Lock is on, as with Ctrl"),
			"turbo_lock",
			false,
			0,
			0
		}
	},
	{
		GAMEOPTION_ARTHUR_AUTO,
		{
			_s("Arthur comments by himself"),
			_s("Arthur speaks his comment when one comes up, without being asked"),
			"arthur_auto",
			false,
			0,
			0
		}
	},
	{
		GAMEOPTION_ARTHUR_SILENT,
		{
			_s("Arthur stays silent"),
			_s("Arthur keeps his remarks until asked"),
			"arthur_silent",
			false,
			0,
			0
		}
	},
	AD_EXTRA_GUI_OPTIONS_TERMINATOR
};

class JMP3MetaEngine : public AdvancedMetaEngine<ADGameDescription> {
public:
	const char *getName() const override {
		return "jmp3";
	}

	const ADExtraGuiOptionsMap *getAdvancedExtraGuiOptions() const override {
		return optionsList;
	}

	bool hasFeature(MetaEngineFeature f) const override {
		return checkExtendedSaves(f) || f == kSupportsLoadingDuringStartup;
	}

	Common::Error createInstance(OSystem *syst, Engine **engine, const ADGameDescription *desc) const override {
		*engine = new JMP3::JMP3Engine(syst, desc);
		return Common::kNoError;
	}
};

#if PLUGIN_ENABLED_DYNAMIC(JMP3)
REGISTER_PLUGIN_DYNAMIC(JMP3, PLUGIN_TYPE_ENGINE, JMP3MetaEngine);
#else
REGISTER_PLUGIN_STATIC(JMP3, PLUGIN_TYPE_ENGINE, JMP3MetaEngine);
#endif
