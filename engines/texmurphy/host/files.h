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

#ifndef TEXMURPHY_HOST_FILES_H
#define TEXMURPHY_HOST_FILES_H

#include "common/array.h"
#include "common/fs.h"
#include "common/str.h"

namespace Common {
class SeekableReadStream;
}

namespace TexMurphy {
namespace Host {

/** Anything that a program has a handle of. */
class Object {
public:
	virtual ~Object() {}
};

/** An open file. What is written goes to the save files of ScummVM. */
class File : public Object {
public:
	File() : stream(nullptr), position(0), writable(false), changed(false) {}
	~File() override;

	uint32 size() const;
	uint32 read(byte *dst, uint32 n);
	uint32 write(const byte *src, uint32 n);
	void flush();

	Common::String name;
	Common::SeekableReadStream *stream; ///< For a file that can not be changed.
	Common::Array<byte> data;           ///< For the others.
	uint32 position;
	bool writable, changed;
};

/** The names that match a pattern. */
class FileSearch : public Object {
public:
	struct Entry {
		Common::String name;
		uint32 size;
		bool isDirectory;
	};
	Common::Array<Entry> entries;
	uint next;
};

/** The drive of a program: the folder of the game, and above it what the program has written. */
class Files {
public:
	Files(const Common::FSNode &folder, const Common::String &savePrefix, const char *root);
	~Files();

	bool setDirectory(const Common::String &name);
	Common::String currentDirectory() const { return "C:" + _current; }
	Common::String cleanName(const Common::String &name) const;
	File *openFile(const Common::String &name, bool write, bool create);
	bool fileExists(const Common::String &name, uint32 *size = nullptr);
	bool isDirectory(const Common::String &name);
	void makeDirectory(const Common::String &name) { _made.push_back(cleanName(name)); }
	/** False for an installed file, which cannot be deleted. */
	bool deleteFile(const Common::String &name);
	FileSearch *findFiles(const Common::String &pattern);
	Common::String readIni(const Common::String &file, const Common::String &section, const Common::String &key, const Common::String &def);
	void writeIni(const Common::String &file, const Common::String &section, const Common::String &key, const Common::String &value);
	Common::SeekableReadStream *openStream(const Common::String &name);

protected:
	Common::FSNode _folder;
	Common::FSDirectory *_directory;
	Common::String _prefix, _root, _current;
	Common::Array<Common::String> _made;

	Common::String saveName(const Common::String &name) const;
};

} // End of namespace Host
} // End of namespace TexMurphy

#endif
