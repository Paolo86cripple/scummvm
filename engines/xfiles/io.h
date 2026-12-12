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

#ifndef XFILES_IO_H
#define XFILES_IO_H

#include "common/fs.h"
#include "common/path.h"
#include "xfiles/util.h"

namespace XFiles {

/**
 * Port of Shiloh `io.rs`: the single file-access backend of the core. Shiloh's PathBuf values become
 * Common::Path holding a full native path (the game directory joined with relative parts); access goes through
 * Common::FSNode so every ScummVM backend works. Writes (save slots) do not go through here: the engine uses
 * ScummVM's SaveFileManager instead.
 */
struct IoEntry {
	Common::String name;
	Common::Path path;
	bool isDir;
	IoEntry() : isDir(false) {}
};

/** The whole file. False on error (err set). */
bool ioRead(const Common::Path &p, Bytes &out, Common::String *err = nullptr);
/** The entries of a directory (any order). */
bool ioReadDir(const Common::Path &p, Common::Array<IoEntry> &out);
/** File size, or -1. */
int64 ioSize(const Common::Path &p);
bool ioIsFile(const Common::Path &p);
bool ioIsDir(const Common::Path &p);
/** Up to len bytes at off (short only at the end of the file). */
bool ioReadRange(const Common::Path &p, uint64 off, uint32 len, Bytes &out);
/** ScummVM's files are local: never ranged (Shiloh's web backend only). */
inline bool ioRanged() { return false; }

/** Path helpers mirroring std::path. */
Common::Path pathJoin(const Common::Path &dir, const Common::String &name);
Common::String pathFileName(const Common::Path &p);
Common::Path pathParent(const Common::Path &p);
/** Lower-case extension without the dot ("" if none). */
Common::String pathExtLower(const Common::Path &p);

} // End of namespace XFiles

#endif
