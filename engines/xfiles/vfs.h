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

#ifndef XFILES_VFS_H
#define XFILES_VFS_H

#include "xfiles/io.h"

namespace XFiles {

/**
 * Folder-only port of Shiloh `vfs.rs`: the game roots found in the folder ScummVM was given (an installed game, or a
 * copy of a disc such as the English DVD with English/, English/MININST, English/MEDINST) merged into one virtual
 * game folder at that path. Disc images and installer archives (Shiloh port features) are not supported.
 */
struct DataSet {
	/** the virtual game folder: paths below it are read from the layers */
	Common::Path root;
	/** the real folders, first one wins a name */
	Common::Array<Common::Path> layers;
	/** game roots left out: another language's folder on the same disc (the EN DVD's `Francais/`) */
	Common::Array<Common::String> skipped;

	/** Open the folder `d`; lang = a GameLang code ("fr" picks the DVD's Francais/) or empty. */
	static bool open(const Common::Path &d, const Common::String &lang, DataSet &out, Common::String &err);
};

/** Mount a data set at its root: io.h reads below DataSet::root go to its layers. Replaces earlier mounts at that root. */
void vfsMount(const DataSet &ds);
void vfsUnmountAll();
/** The data set mounted at a root that `p` lies below and the components of `p` relative to it; nullptr if none. */
const DataSet *vfsFind(const Common::Path &p, Common::StringArray &rel);
/** The real path of `rel` in data set `ds` (first layer that has it; letter case ignored), dirs too. */
bool vfsResolve(const DataSet &ds, const Common::StringArray &rel, Common::Path &real, bool &isDir);
/** Union of directory `rel` in every layer (first layer wins a name, case ignored); paths virtual. */
bool vfsReadDir(const DataSet &ds, const Common::StringArray &rel, const Common::Path &virt, Common::Array<IoEntry> &out);

bool isJunkDir(const Common::String &name);

} // End of namespace XFiles

#endif
