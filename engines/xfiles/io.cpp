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

#include "common/file.h"
#include "xfiles/io.h"
#include "xfiles/vfs.h"

namespace XFiles {

/** The real node for `p`: through a mounted data set (vfs.h) when `p` lies below one, else `p` itself. */
static Common::FSNode node(const Common::Path &p) {
	Common::StringArray rel;
	const DataSet *ds = vfsFind(p, rel);
	if (ds) {
		Common::Path real;
		bool isDir;
		if (vfsResolve(*ds, rel, real, isDir))
			return Common::FSNode(real);
		return Common::FSNode(ds->layers.empty() ? p : ds->layers[0].appendComponent("\x01missing"));
	}
	return Common::FSNode(p);
}

bool ioRead(const Common::Path &p, Bytes &out, Common::String *err) {
	Common::FSNode n = node(p);
	Common::File f;
	if (!n.exists() || n.isDirectory() || !f.open(n)) {
		if (err)
			*err = Common::String::format("%s: cannot open", p.toString(Common::Path::kNativeSeparator).c_str());
		return false;
	}
	int64 sz = f.size();
	out.resize((uint)sz);
	if (sz > 0 && f.read(out.data(), (uint32)sz) != (uint32)sz) {
		if (err)
			*err = Common::String::format("%s: read error", p.toString(Common::Path::kNativeSeparator).c_str());
		return false;
	}
	return true;
}

bool ioReadDir(const Common::Path &p, Common::Array<IoEntry> &out) {
	out.clear();
	{
		Common::StringArray rel;
		const DataSet *ds = vfsFind(p, rel);
		if (ds)
			return vfsReadDir(*ds, rel, p, out);
	}
	Common::FSNode n = node(p);
	if (!n.exists() || !n.isDirectory())
		return false;
	Common::FSList l;
	if (!n.getChildren(l, Common::FSNode::kListAll, true))
		return false;
	for (uint i = 0; i < l.size(); i++) {
		IoEntry e;
		e.name = l[i].getName();
		e.path = l[i].getPath();
		e.isDir = l[i].isDirectory();
		out.push_back(e);
	}
	return true;
}

int64 ioSize(const Common::Path &p) {
	Common::FSNode n = node(p);
	if (!n.exists() || n.isDirectory())
		return -1;
	Common::File f;
	if (!f.open(n))
		return -1;
	return f.size();
}

bool ioIsFile(const Common::Path &p) {
	Common::FSNode n = node(p);
	return n.exists() && !n.isDirectory();
}

bool ioIsDir(const Common::Path &p) {
	Common::FSNode n = node(p);
	return n.exists() && n.isDirectory();
}

bool ioReadRange(const Common::Path &p, uint64 off, uint32 len, Bytes &out) {
	out.clear();
	Common::FSNode n = node(p);
	Common::File f;
	if (!n.exists() || n.isDirectory() || !f.open(n))
		return false;
	if ((int64)off >= f.size())
		return true;
	f.seek((int64)off);
	out.resize(len);
	uint32 got = f.read(out.data(), len);
	out.resize(got);
	return true;
}

Common::Path pathJoin(const Common::Path &dir, const Common::String &name) {
	return dir.appendComponent(name);
}

Common::String pathFileName(const Common::Path &p) {
	return p.baseName();
}

Common::Path pathParent(const Common::Path &p) {
	return p.getParent();
}

Common::String pathExtLower(const Common::Path &p) {
	Common::String b = p.baseName();
	int dot = -1;
	for (int i = (int)b.size() - 1; i >= 0; i--)
		if (b[i] == '.') {
			dot = i;
			break;
		}
	if (dot <= 0)
		return Common::String();
	Common::String e(b.c_str() + dot + 1);
	e.toLowercase();
	return e;
}

} // End of namespace XFiles
