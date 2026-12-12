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

#include "xfiles/vfs.h"

namespace XFiles {

static const char *const ROOT_FILES[] = {
	"xfiles.hdb", "xfiles.gam", "xfiles.exe", "x7.pff", "x.pff", "navm.nmv", "nav1.nmv", "nav2.nmv",
	"nav3.nmv", "nav4.nmv", "nav5.nmv", "nav7.nmv"
};
static const char *const ROOT_DIRS[] = { "xv", "xn", "xs", "xg", "xt" };

static Common::Array<DataSet> g_mounts;

bool isJunkDir(const Common::String &name) {
	Common::String n = name;
	n.toLowercase();
	return n == "recycled" || n == "recycler" || n == "$recycle.bin";
}

static bool inList(const char *const *l, uint n, const Common::String &s) {
	for (uint i = 0; i < n; i++)
		if (s == l[i])
			return true;
	return false;
}

static bool isRootDir(const Common::String &n) { return inList(ROOT_DIRS, ARRAYSIZE(ROOT_DIRS), n); }

static Common::String lower(const Common::String &s) {
	Common::String r = s;
	r.toLowercase();
	return r;
}

/** Directory entries of a real folder: (lowercase name, node). */
static void listDir(const Common::FSNode &n, Common::FSList &out) {
	out.clear();
	if (n.isDirectory())
		n.getChildren(out, Common::FSNode::kListAll, true);
}

static bool isRootNames(const Common::FSList &es) {
	for (uint i = 0; i < es.size(); i++) {
		Common::String n = lower(es[i].getName());
		if (es[i].isDirectory() ? isRootDir(n) : inList(ROOT_FILES, ARRAYSIZE(ROOT_FILES), n))
			return true;
	}
	return false;
}

struct RootHit {
	Common::FSNode node;
	Common::String rel; // '/'-separated, relative to the source folder
};

static void walkRoots(const Common::FSNode &p, const Common::String &rel, int depth, Common::Array<RootHit> &out) {
	Common::FSList es;
	listDir(p, es);
	if (isRootNames(es)) {
		RootHit h;
		h.node = p;
		h.rel = rel;
		out.push_back(h);
		// an installed folder: not searched further — unless it is a disc's language folder with its own
		// install folders (the DVD's `Francais/` copied or mounted alone, H2370)
		bool inst = false;
		for (uint i = 0; i < es.size(); i++) {
			Common::String n = lower(es[i].getName());
			if (es[i].isDirectory() && (n == "mininst" || n == "medinst"))
				inst = true;
		}
		if (depth == 3 && !inst)
			return;
	}
	if (depth == 0)
		return;
	for (uint i = 0; i < es.size(); i++) {
		Common::String n = lower(es[i].getName());
		if (es[i].isDirectory() && !isRootDir(n) && !n.hasPrefix(".")) {
			Common::String r = rel.empty() ? es[i].getName() : rel + "/" + es[i].getName();
			walkRoots(es[i], r, depth - 1, out);
		}
	}
}

static Common::String lastComp(const Common::String &rel) {
	const char *s = strrchr(rel.c_str(), '/');
	return lower(s ? Common::String(s + 1) : rel);
}

static int prio(const Common::String &rel) {
	Common::String last = lastComp(rel);
	if (last == "mininst")
		return 0;
	if (last == "medinst")
		return 1;
	return 2;
}

static Common::String family(const Common::String &rel) {
	const char *s = strrchr(rel.c_str(), '/');
	if (prio(rel) < 2)
		return s ? Common::String(rel.c_str(), s) : Common::String();
	return rel;
}

static int depthOf(const Common::String &rel) {
	int n = 0;
	Common::StringArray parts;
	bool any = false;
	for (uint i = 0; i < rel.size(); i++) {
		if (rel[i] == '/') {
			if (any)
				n++;
			any = false;
		} else
			any = true;
	}
	if (any)
		n++;
	return n;
}

static bool familyNamed(const Common::String &f, const Common::String &lang) {
	Common::String last = lastComp(f);
	Common::String l = lower(lang);
	if (l == "fr" || l == "french" || l == "francais")
		return last == "francais" || last == "french" || last == "fran\xc3\xa7" "ais";
	if (l == "de" || l == "german")
		return last == "deutsch" || last == "german";
	return last == "english";
}

bool DataSet::open(const Common::Path &d, const Common::String &lang, DataSet &out, Common::String &err) {
	out = DataSet();
	out.root = d;
	Common::FSNode dn(d);
	if (!dn.exists() || !dn.isDirectory()) {
		err = d.toString(Common::Path::kNativeSeparator) + ": not a folder";
		return false;
	}
	Common::Array<RootHit> roots;
	walkRoots(dn, "", 3, roots);
	if (roots.empty()) {
		err = d.toString(Common::Path::kNativeSeparator) + ": no game files (XFiles.hdb) here or in its sub-folders";
		return false;
	}
	// an installed folder: its own root only (and no MININST / MEDINST game root in it, H2370)
	bool own = roots[0].rel.empty();
	for (uint i = 0; i < roots.size(); i++) {
		Common::String r = lower(roots[i].rel);
		if (r == "mininst" || r == "medinst")
			own = false;
	}
	if (own) {
		out.layers.push_back(d);
		return true;
	}
	// one_family: the disc's language folders
	Common::StringArray fams;
	for (uint i = 0; i < roots.size(); i++) {
		Common::String f = family(roots[i].rel);
		if (!contains(fams, f))
			fams.push_back(f);
	}
	stableSort(fams);
	Common::StringArray tops;
	for (uint i = 0; i < fams.size(); i++) {
		bool inner = false;
		for (uint j = 0; j < fams.size(); j++)
			if (fams[j] != fams[i] && (fams[j].empty() || fams[i].hasPrefix(fams[j] + "/")))
				inner = true;
		if (!inner)
			tops.push_back(fams[i]);
	}
	Common::String pick;
	if (tops.size() > 1) {
		int hit = -1;
		if (!lang.empty())
			for (uint i = 0; i < tops.size() && hit < 0; i++)
				if (familyNamed(tops[i], lang))
					hit = i;
		for (uint i = 0; i < tops.size() && hit < 0; i++)
			if (familyNamed(tops[i], "en"))
				hit = i;
		pick = tops[hit < 0 ? 0 : hit];
		for (uint i = 0; i < tops.size(); i++)
			if (tops[i] != pick)
				out.skipped.push_back(d.toString('/') + "/" + tops[i]);
	}
	struct Item {
		int prio, depth;
		Common::Path p;
	};
	Common::Array<Item> items;
	for (uint i = 0; i < roots.size(); i++) {
		if (tops.size() > 1) {
			Common::String f = family(roots[i].rel);
			if (!(f == pick || f.hasPrefix(pick + "/")))
				continue;
		}
		Item it;
		it.prio = prio(roots[i].rel);
		it.depth = depthOf(roots[i].rel);
		it.p = roots[i].node.getPath();
		items.push_back(it);
	}
	// sort key (prio, label, source index, depth): one source folder, so label and index are equal
	stableSort(items, [](const Item &a, const Item &b) { return a.prio != b.prio ? a.prio < b.prio : a.depth < b.depth; });
	for (uint i = 0; i < items.size(); i++)
		out.layers.push_back(items[i].p);
	return true;
}

void vfsMount(const DataSet &ds) {
	for (uint i = 0; i < g_mounts.size(); i++)
		if (g_mounts[i].root == ds.root) {
			g_mounts.remove_at(i);
			break;
		}
	g_mounts.push_back(ds);
	// the longest root first (a mount inside another)
	stableSort(g_mounts, [](const DataSet &a, const DataSet &b) {
		return a.root.toString('/').size() > b.root.toString('/').size();
	});
}

void vfsUnmountAll() {
	g_mounts.clear();
}

static Common::StringArray splitPath(const Common::Path &p) {
	Common::StringArray out;
	Common::String s = p.toString('/');
	Common::String cur;
	for (uint i = 0; i < s.size(); i++) {
		if (s[i] == '/') {
			if (!cur.empty() && cur != ".")
				out.push_back(cur);
			cur.clear();
		} else
			cur += s[i];
	}
	if (!cur.empty() && cur != ".")
		out.push_back(cur);
	return out;
}

const DataSet *vfsFind(const Common::Path &p, Common::StringArray &rel) {
	Common::StringArray pc = splitPath(p);
	for (uint m = 0; m < g_mounts.size(); m++) {
		Common::StringArray rc = splitPath(g_mounts[m].root);
		if (rc.size() > pc.size())
			continue;
		bool ok = true;
		for (uint i = 0; i < rc.size() && ok; i++)
			if (rc[i] != pc[i])
				ok = false;
		if (!ok)
			continue;
		rel.clear();
		for (uint i = rc.size(); i < pc.size(); i++) {
			if (pc[i] == "..")
				return nullptr;
			rel.push_back(pc[i]);
		}
		return &g_mounts[m];
	}
	return nullptr;
}

static bool dirLookup(const Common::Path &dir, const Common::StringArray &rel, Common::FSNode &hit) {
	Common::FSNode at(dir);
	for (uint i = 0; i < rel.size(); i++) {
		if (!at.isDirectory())
			return false;
		Common::FSNode direct = at.getChild(rel[i]);
		if (direct.exists()) {
			at = direct;
			continue;
		}
		Common::FSList es;
		listDir(at, es);
		Common::String want = lower(rel[i]);
		bool found = false;
		for (uint k = 0; k < es.size(); k++)
			if (lower(es[k].getName()) == want) {
				at = es[k];
				found = true;
				break;
			}
		if (!found)
			return false;
	}
	hit = at;
	return at.exists();
}

bool vfsResolve(const DataSet &ds, const Common::StringArray &rel, Common::Path &real, bool &isDir) {
	for (uint l = 0; l < ds.layers.size(); l++) {
		Common::FSNode h;
		if (dirLookup(ds.layers[l], rel, h)) {
			real = h.getPath();
			isDir = h.isDirectory();
			return true;
		}
	}
	return false;
}

bool vfsReadDir(const DataSet &ds, const Common::StringArray &rel, const Common::Path &virt, Common::Array<IoEntry> &out) {
	out.clear();
	Common::HashMap<Common::String, bool> names;
	bool any = false;
	bool top = rel.empty();
	for (uint l = 0; l < ds.layers.size(); l++) {
		Common::FSNode h;
		if (!dirLookup(ds.layers[l], rel, h) || !h.isDirectory())
			continue;
		any = true;
		Common::FSList es;
		listDir(h, es);
		for (uint k = 0; k < es.size(); k++) {
			Common::String name = es[k].getName();
			Common::String key = lower(name);
			bool isDir = es[k].isDirectory();
			// a disc's install folders are layers of their own, not sub-folders of the game folder
			if (top && isDir && (key == "mininst" || key == "medinst"))
				continue;
			if (names.contains(key))
				continue;
			names[key] = true;
			IoEntry e;
			e.name = name;
			e.path = virt.appendComponent(name);
			e.isDir = isDir;
			out.push_back(e);
		}
	}
	return any;
}

} // End of namespace XFiles
