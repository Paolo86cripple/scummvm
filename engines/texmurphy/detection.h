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

#ifndef TEXMURPHY_DETECTION_H
#define TEXMURPHY_DETECTION_H

#include "engines/advancedDetector.h"

namespace TexMurphy {

enum TexMurphyDebugChannels {
	kDebugGeneral = 1,
	kDebugResources,
	kDebugVideo,
	kDebugScript
};

extern const PlainGameDescriptor texMurphyGames[];
extern const ADGameDescription gameDescriptions[];

} // End of namespace TexMurphy

class TexMurphyMetaEngineDetection : public AdvancedMetaEngineDetection<ADGameDescription> {
	static const DebugChannelDef debugFlagList[];

public:
	TexMurphyMetaEngineDetection();

	const char *getName() const override {
		return "texmurphy";
	}

	const char *getEngineName() const override {
		return "Tex Murphy (FMV games)";
	}

	const char *getOriginalCopyright() const override {
		return "(C) Access Software";
	}

	const DebugChannelDef *getDebugChannels() const override {
		return debugFlagList;
	}
};

#endif
