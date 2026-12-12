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
#include "engines/advancedDetector.h"

#include "blackdahlia/detection.h"

static const PlainGameDescriptor blackDahliaGames[] = {
	{"blackdahlia", "Black Dahlia"},
	{nullptr, nullptr}
};

static const DebugChannelDef debugFlagList[] = {
	{BlackDahlia::kDebugScript, "script", "AGES script execution"},
	{BlackDahlia::kDebugGraphics, "graphics", "Graphics"},
	{BlackDahlia::kDebugVideo, "video", "Video playback"},
	DEBUG_CHANNEL_END
};

namespace BlackDahlia {

static const char *const directoryGlobs[] = {
	"script",
	"BlackDahlia",
	"BDAHLIA",
	"HDD",
	nullptr
};

static const ADGameDescription gameDescriptions[] = {
	// Windows CD release, patched (bd_win.exe 1.10 as installed)
	{
		"blackdahlia",
		nullptr,
		AD_ENTRY2s("bd_win.exe", "d6aa4c683fc7198b27019a2d76a82356", 671744,
		           "bd.aex", "a07a078789287687dcab38065838d6c7", 1139),
		Common::EN_ANY,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO4(GUIO_NOMIDI, GAMEOPTION_SCANLINES, GAMEOPTION_SOFT_SCANLINES, GAMEOPTION_EDGE_SCROLL)
	},
	// Windows CD release, unpatched (BD_WIN._XE on CD 1)
	{
		"blackdahlia",
		nullptr,
		AD_ENTRY2s("bd_win.exe", "997083b71315c8ed0574ae625cb2ce6d", AD_NO_SIZE,
		           "bd.aex", "a07a078789287687dcab38065838d6c7", 1139),
		Common::EN_ANY,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO4(GUIO_NOMIDI, GAMEOPTION_SCANLINES, GAMEOPTION_SOFT_SCANLINES, GAMEOPTION_EDGE_SCROLL)
	},
	AD_TABLE_END_MARKER
};

} // End of namespace BlackDahlia

class BlackDahliaMetaEngineDetection : public AdvancedMetaEngineDetection<ADGameDescription> {
public:
	BlackDahliaMetaEngineDetection() : AdvancedMetaEngineDetection(BlackDahlia::gameDescriptions, blackDahliaGames) {
		_maxScanDepth = 4;
		_directoryGlobs = BlackDahlia::directoryGlobs;
	}

	const char *getName() const override {
		return "blackdahlia";
	}

	const char *getEngineName() const override {
		return "Black Dahlia (AGES)";
	}

	const char *getOriginalCopyright() const override {
		return "Black Dahlia (C) 1998 Take-Two Interactive";
	}

	const DebugChannelDef *getDebugChannels() const override {
		return debugFlagList;
	}
};

REGISTER_PLUGIN_STATIC(BLACKDAHLIA_DETECTION, PLUGIN_TYPE_ENGINE_DETECTION, BlackDahliaMetaEngineDetection);
