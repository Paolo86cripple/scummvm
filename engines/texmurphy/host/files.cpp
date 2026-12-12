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

#include "texmurphy/host/files.h"

#include "common/memstream.h"
#include "common/savefile.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "common/tokenizer.h"

namespace TexMurphy {
namespace Host {

Files::Files(const Common::FSNode &folder, const Common::String &savePrefix, const char *root) : _folder(folder), _prefix(savePrefix), _root(root) {
	_directory = new Common::FSDirectory(folder, 4);
	_current = "\\" + _root;
}

Files::~Files() {
	delete _directory;
}

Common::String Files::cleanName(const Common::String &name) const {
	Common::String s = name;
	while (s.contains('/'))
		s.setChar('\\', s.findFirstOf('/'));
	if (s.size() > 2 && s[1] == ':')
		s = s.substr(2);
	Common::Array<Common::String> parts;
	// The program is in this folder of drive C.
	if (s.empty() || s[0] != '\\')
		s = _current + "\\" + s;
	Common::String part;
	for (uint i = 0; i <= s.size(); i++) {
		if (i < s.size() && s[i] != '\\') {
			part += s[i];
			continue;
		}
		if (part == "..") {
			if (!parts.empty())
				parts.pop_back();
		} else if (!part.empty() && part != ".") {
			parts.push_back(part);
		}
		part.clear();
	}
	uint first = 0;
	if (!parts.empty() && parts[0].equalsIgnoreCase(_root))
		first = 1;
	Common::String r;
	for (uint i = first; i < parts.size(); i++)
		r += (i > first ? "/" : "") + parts[i];
	return r;
}

bool Files::setDirectory(const Common::String &name) {
	if (!isDirectory(name))
		return false;
	Common::String n = cleanName(name);
	while (n.contains('/'))
		n.setChar('\\', n.findFirstOf('/'));
	_current = n.empty() ? "\\" + _root : "\\" + _root + "\\" + n;
	return true;
}

Common::String Files::saveName(const Common::String &name) const {
	Common::String s = cleanName(name);
	s.toLowercase();
	while (s.contains('/'))
		s.setChar('-', s.findFirstOf('/'));
	return _prefix + "-" + s;
}

File::~File() {
	flush();
	delete stream;
}

uint32 File::size() const {
	return stream ? (uint32)stream->size() : data.size();
}

uint32 File::read(byte *dst, uint32 n) {
	if (position >= size())
		return 0;
	n = MIN(n, size() - position);
	if (stream) {
		stream->seek(position);
		n = stream->read(dst, n);
	} else {
		memcpy(dst, &data[position], n);
	}
	position += n;
	return n;
}

uint32 File::write(const byte *src, uint32 n) {
	if (!writable)
		return 0;
	const uint32 old = data.size();
	if (position + n > old) {
		data.resize(position + n);
		if (position > old)
			memset(&data[old], 0, position - old);
	}
	if (n)
		memcpy(&data[position], src, n);
	position += n;
	changed = true;
	return n;
}

void File::flush() {
	if (!changed)
		return;
	changed = false;
	Common::OutSaveFile *f = g_system->getSavefileManager()->openForSaving(name, false);
	if (!f) {
		warning("Can not write %s", name.c_str());
		return;
	}
	if (!data.empty())
		f->write(data.data(), data.size());
	f->finalize();
	delete f;
}

Common::SeekableReadStream *Files::openStream(const Common::String &name) {
	const Common::String save = saveName(name);
	Common::SeekableReadStream *s = nullptr;
	if (!g_system->getSavefileManager()->listSavefiles(save).empty()) {
		s = g_system->getSavefileManager()->openForLoading(save);
		// ScummVM does not open an empty file.
		if (!s)
			s = new Common::MemoryReadStream(nullptr, 0);
	}
	if (!s)
		s = _directory->createReadStreamForMember(Common::Path(cleanName(name)));
	return s;
}

File *Files::openFile(const Common::String &name, bool write, bool create) {
	File *f = new File();
	f->name = saveName(name);
	f->writable = write;
	if (!create) {
		Common::SeekableReadStream *s = openStream(name);
		if (!s) {
			delete f;
			return nullptr;
		}
		if (!write) {
			f->stream = s;
			return f;
		}
		f->data.resize(s->size());
		if (!f->data.empty())
			s->read(f->data.data(), f->data.size());
		delete s;
	} else {
		f->changed = true;
	}
	return f;
}

bool Files::fileExists(const Common::String &name, uint32 *size) {
	Common::SeekableReadStream *s = openStream(name);
	if (!s)
		return false;
	if (size)
		*size = s->size();
	delete s;
	return true;
}

bool Files::isDirectory(const Common::String &name) {
	const Common::String n = cleanName(name);
	if (n.empty())
		return true;
	const Common::FSNode node = _folder.getChild(Common::Path(n).toString('/'));
	if (node.exists() && node.isDirectory())
		return true;
	for (uint i = 0; i < _made.size(); i++)
		if (_made[i].equalsIgnoreCase(n))
			return true;
	// A folder that the program made in an earlier game.
	return !g_system->getSavefileManager()->listSavefiles(saveName(name) + "-*").empty();
}

bool Files::deleteFile(const Common::String &name) {
	// Only what the program wrote can go; the installed files are read only, as on a CD.
	return g_system->getSavefileManager()->removeSavefile(saveName(name));
}

FileSearch *Files::findFiles(const Common::String &pattern) {
	Common::String clean = cleanName(pattern), folder;
	const size_t slash = clean.findLastOf('/');
	Common::String mask = clean;
	if (slash != Common::String::npos) {
		folder = clean.substr(0, slash);
		mask = clean.substr(slash + 1);
	}
	if (mask == "*.*")
		mask = "*";
	// The names below do not start at the current folder.
	const Common::String full = "\\" + _root + (folder.empty() ? "\\" : "\\" + folder + "\\");
	FileSearch *f = new FileSearch();
	f->next = 0;
	Common::FSNode node = _folder;
	Common::StringTokenizer parts(folder, "/");
	while (!parts.empty() && node.isDirectory())
		node = node.getChild(parts.nextToken());
	Common::FSList list;
	if (node.isDirectory())
		node.getChildren(list, Common::FSNode::kListAll);
	for (uint i = 0; i < list.size(); i++) {
		if (!list[i].getName().matchString(mask, true))
			continue;
		FileSearch::Entry e;
		e.name = list[i].getName();
		e.isDirectory = list[i].isDirectory();
		e.size = 0;
		if (!e.isDirectory)
			fileExists(full + e.name, &e.size);
		f->entries.push_back(e);
	}
	Common::String start = saveName(full + "x");
	start.deleteLastChar();
	const Common::StringArray saves = g_system->getSavefileManager()->listSavefiles(start + "*");
	for (uint i = 0; i < saves.size(); i++) {
		Common::String n = saves[i].substr(start.size());
		// Names in folders below have more parts; the game has none with this character.
		if (n.contains('-') || !n.matchString(mask, true))
			continue;
		bool known = false;
		for (uint k = 0; k < f->entries.size(); k++)
			known = known || f->entries[k].name.equalsIgnoreCase(n);
		if (known)
			continue;
		FileSearch::Entry e;
		e.name = n;
		e.isDirectory = false;
		e.size = 0;
		fileExists(full + n, &e.size);
		f->entries.push_back(e);
	}
	if (f->entries.empty()) {
		delete f;
		return nullptr;
	}
	return f;
}

static Common::String trimmed(const Common::String &s) {
	Common::String t = s;
	t.trim();
	return t;
}

Common::String Files::readIni(const Common::String &file, const Common::String &section, const Common::String &key, const Common::String &def) {
	Common::SeekableReadStream *s = openStream(file);
	if (!s)
		return def;
	Common::String result = def;
	bool in = false;
	while (!s->eos() && !s->err()) {
		const Common::String line = trimmed(s->readLine());
		if (line.hasPrefix("[")) {
			in = line.equalsIgnoreCase("[" + section + "]");
			continue;
		}
		const size_t eq = line.findFirstOf('=');
		if (in && eq != Common::String::npos && trimmed(line.substr(0, eq)).equalsIgnoreCase(key)) {
			result = trimmed(line.substr(eq + 1));
			if (result.size() >= 2 && result[0] == '"' && result.lastChar() == '"')
				result = result.substr(1, result.size() - 2);
			break;
		}
	}
	delete s;
	return result;
}

void Files::writeIni(const Common::String &file, const Common::String &section, const Common::String &key, const Common::String &value) {
	Common::Array<Common::String> lines;
	Common::SeekableReadStream *s = openStream(file);
	while (s && !s->eos() && !s->err()) {
		const Common::String line = trimmed(s->readLine());
		if (!line.empty())
			lines.push_back(line);
	}
	delete s;
	int at = -1, end = -1;
	for (uint i = 0; i < lines.size(); i++) {
		if (lines[i].hasPrefix("[")) {
			if (lines[i].equalsIgnoreCase("[" + section + "]"))
				end = i + 1;
			else if (end >= 0)
				break;
			continue;
		}
		if (end < 0)
			continue;
		end = i + 1;
		const size_t eq = lines[i].findFirstOf('=');
		if (eq != Common::String::npos && trimmed(lines[i].substr(0, eq)).equalsIgnoreCase(key))
			at = i;
	}
	if (at >= 0) {
		lines[at] = key + "=" + value;
	} else {
		if (end < 0) {
			lines.push_back("[" + section + "]");
			end = lines.size();
		}
		lines.insert_at(end, key + "=" + value);
	}
	File f;
	f.name = saveName(file);
	f.writable = true;
	for (uint i = 0; i < lines.size(); i++) {
		const Common::String line = lines[i] + "\r\n";
		f.write((const byte *)line.c_str(), line.size());
	}
}

} // End of namespace Host
} // End of namespace TexMurphy
