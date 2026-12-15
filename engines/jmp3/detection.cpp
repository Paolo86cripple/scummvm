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

#include "jmp3/detection.h"

static const PlainGameDescriptor jmp3Games[] = {
	{"jmp3", "The Journeyman Project 3: Legacy of Time"},
	{nullptr, nullptr}
};

static const DebugChannelDef debugFlagList[] = {
	{JMP3::kDebugGeneral, "general", "General"},
	{JMP3::kDebugNav, "nav", "Navigation"},
	{JMP3::kDebugVideo, "video", "Video playback"},
	DEBUG_CHANNEL_END
};

namespace JMP3 {

static const ADGameDescription gameDescriptions[] = {
	// Windows, GOG release (Legacy.exe, English)
	{
		"jmp3",
		nullptr,
		AD_ENTRY2s("Legacy.exe", "d9437cec76ea8e03ed5ed84dca222739", 443904,
		           "graph.arc", "1854306154aa9deb26b31f98368ca66c", 14238310),
		Common::EN_ANY,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO6(GUIO_NOMIDI, GAMEOPTION_FLYBYS, GAMEOPTION_CHIME, GAMEOPTION_TURBO_LOCK,
		      GAMEOPTION_ARTHUR_AUTO, GAMEOPTION_ARTHUR_SILENT)
	},
	AD_TABLE_END_MARKER
};

} // End of namespace JMP3

class JMP3MetaEngineDetection : public AdvancedMetaEngineDetection<ADGameDescription> {
public:
	JMP3MetaEngineDetection() : AdvancedMetaEngineDetection(JMP3::gameDescriptions, jmp3Games) {
	}

	const char *getName() const override {
		return "jmp3";
	}

	const char *getEngineName() const override {
		return "The Journeyman Project 3: Legacy of Time";
	}

	const char *getOriginalCopyright() const override {
		return "The Journeyman Project 3: Legacy of Time (C) 1998 Presto Studios";
	}

	const DebugChannelDef *getDebugChannels() const override {
		return debugFlagList;
	}
};

REGISTER_PLUGIN_STATIC(JMP3_DETECTION, PLUGIN_TYPE_ENGINE_DETECTION, JMP3MetaEngineDetection);
