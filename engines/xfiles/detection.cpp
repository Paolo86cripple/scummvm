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
 * Portions ported from Shiloh (https://github.com/Asterber/shiloh, commit e3dfde0),
 * Copyright (c) 2026 The Shiloh contributors, licensed MIT OR Apache-2.0.
 * See engines/xfiles/SHILOH-LICENSE-MIT.txt. Changed: translated from Rust to C++ for ScummVM.
 */

#include "base/plugins.h"
#include "engines/advancedDetector.h"

#include "xfiles/detection.h"

static const PlainGameDescriptor xfilesGames[] = {
	{"xfiles", "The X-Files Game"},
	{nullptr, nullptr}
};

static const DebugChannelDef debugFlagList[] = {
	{XFiles::kDebugWorld, "world", "Game rules: events, actions, transitions"},
	{XFiles::kDebugMedia, "media", "Movies, pictures and sound"},
	{XFiles::kDebugFront, "front", "Session, menus and drawing"},
	{XFiles::kDebugCtl, "ctl", "Headless control file (xf_ctl)"},
	DEBUG_CHANNEL_END
};

namespace XFiles {

static const char *const directoryGlobs[] = {
	"English",
	"Francais",
	"MININST",
	nullptr
};

static const ADGameDescription gameDescriptions[] = {
	// English DVD Edition (program 2.05)
	{
		"xfiles",
		"DVD",
		AD_ENTRY2s("XFiles.hdb", "de4e775a71d05ba0b5c5c7b0d71d6b3a", 6074064,
		           "XFiles.gam", "9fc99da2d65bee17e6bd9cf1f7b3fd59", 155544),
		Common::EN_ANY,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO1(GUIO_NOMIDI)
	},
	AD_TABLE_END_MARKER
};

} // End of namespace XFiles

class XFilesMetaEngineDetection : public AdvancedMetaEngineDetection<ADGameDescription> {
public:
	XFilesMetaEngineDetection() : AdvancedMetaEngineDetection(XFiles::gameDescriptions, xfilesGames) {
		_maxScanDepth = 3;
		_directoryGlobs = XFiles::directoryGlobs;
	}

	const char *getName() const override {
		return "xfiles";
	}

	const char *getEngineName() const override {
		return "The X-Files Game (VirtualCinema)";
	}

	const char *getOriginalCopyright() const override {
		return "The X-Files Game (C) 1998 Fox Interactive / HyperBole Studios";
	}

	const DebugChannelDef *getDebugChannels() const override {
		return debugFlagList;
	}
};

REGISTER_PLUGIN_STATIC(XFILES_DETECTION, PLUGIN_TYPE_ENGINE_DETECTION, XFilesMetaEngineDetection);
