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

#include "texmurphy/host/windows.h"

#include "common/debug.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"

// KERNEL32 and ADVAPI32.

namespace TexMurphy {
namespace Host {

#define API(name, args) {#name, args, [](Windows &w) -> uint32
#define NOTHING(name, args, result) {#name, args, [](Windows &) -> uint32 { return result; }}

static const uint32 kInvalid = 0xffffffff;
static const uint32 kErrorNotFound = 2;
static const uint32 kErrorNoMoreFiles = 18;
static const uint32 kStdHandles = 0x10;
static const uint32 kThreadHandle = 0xfffffffe;

static File *file(Windows &w, uint32 handle) {
	return dynamic_cast<File *>(w.object(handle));
}

static uint32 fail(Windows &w, uint32 code, uint32 result) {
	w._lastError = code;
	return result;
}

static uint32 readFile(Windows &w, uint32 handle, uint32 to, uint32 n) {
	File *f = file(w, handle);
	if (!f)
		return fail(w, 6, kInvalid);
	if (!n)
		return 0;
	return f->read(w.cpu().pointer(to, n), n);
}

static uint32 writeFile(Windows &w, uint32 handle, uint32 from, uint32 n) {
	if (handle >= kStdHandles && handle < kStdHandles + 3) {
		Common::String s;
		for (uint32 i = 0; i < n; i++)
			s += (char)w.cpu().read8(from + i);
		debug("program: %s", s.c_str());
		return n;
	}
	File *f = file(w, handle);
	if (!f)
		return fail(w, 6, kInvalid);
	return f->write(n ? w.cpu().pointer(from, n) : nullptr, n);
}

static uint32 seekFile(Windows &w, uint32 handle, int32 offset, uint32 from) {
	File *f = file(w, handle);
	if (!f)
		return fail(w, 6, kInvalid);
	const int32 base = from == 0 ? 0 : from == 1 ? (int32)f->position : (int32)f->size();
	if (base + offset < 0)
		return fail(w, 131, kInvalid);
	return f->position = base + offset;
}

static uint32 createFile(Windows &w, const Common::String &name, bool write, int how) {
	const bool there = w.fileExists(name);
	debug(2, "open %s%s%s", name.c_str(), write ? " for writing" : "", there ? "" : ", missing");
	if (how == 1 && there)
		return fail(w, 80, kInvalid);
	if ((how == 3 || how == 5) && !there)
		return fail(w, kErrorNotFound, kInvalid);
	const bool create = how == 1 || how == 2 || how == 5 || (how == 4 && !there);
	File *f = w.openFile(name, write, create);
	if (!f)
		return fail(w, kErrorNotFound, kInvalid);
	w._lastError = how == 2 || how == 4 ? (there ? 183 : 0) : 0;
	return w.addObject(f);
}

static void writeTime(Windows &w, uint32 to) {
	TimeDate t;
	w._system->getTimeAndDate(t);
	const uint16 v[8] = {(uint16)(t.tm_year + 1900), (uint16)(t.tm_mon + 1), (uint16)t.tm_wday, (uint16)t.tm_mday, (uint16)t.tm_hour,
			(uint16)t.tm_min, (uint16)t.tm_sec, (uint16)(w.now() % 1000)};
	for (int i = 0; i < 8; i++)
		w.cpu().write16(to + i * 2, v[i]);
}

/** A FILETIME (100 ns since 1601) as year, month, day of week, day, hour, minute, second, ms. */
static void splitFileTime(uint64 t, uint16 v[8]) {
	const uint64 ms = t / 10000;
	int64 days = (int64)(ms / 86400000);
	const uint32 rest = (uint32)(ms % 86400000);
	v[2] = (uint16)((days + 1) % 7); // 1601-01-01 was a Monday
	// Days since 1601-01-01 to a civil date (H. Hinnant's algorithm, from 0000-03-01).
	days += 584694;
	const int64 era = days / 146097, doe = days - era * 146097;
	const int64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	const int64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
	const int64 d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
	v[0] = (uint16)(yoe + era * 400 + (m <= 2 ? 1 : 0));
	v[1] = (uint16)m;
	v[3] = (uint16)d;
	v[4] = (uint16)(rest / 3600000);
	v[5] = (uint16)(rest / 60000 % 60);
	v[6] = (uint16)(rest / 1000 % 60);
	v[7] = (uint16)(rest % 1000);
}

static uint64 readFileTime(Windows &w, uint32 from) {
	return w.cpu().read32(from) | (uint64)w.cpu().read32(from + 4) << 32;
}

static void writeFound(Windows &w, uint32 to, const FileSearch::Entry &e) {
	memset(w.cpu().pointer(to, 320), 0, 320);
	w.cpu().write32(to, e.isDirectory ? 0x10 : 0x20);
	w.cpu().write32(to + 32, e.size);
	w.setText(to + 44, e.name, 260);
}

static bool enter(Windows &w, uint32 cs) {
	const uint32 me = w.currentThread();
	CPU &c = w.cpu();
	while (c.read32(cs + 12) && c.read32(cs + 12) != me) {
		w.setSection(cs);
		if (!w.block())
			return false;
	}
	w.setSection(0);
	c.write32(cs + 12, me);
	c.write32(cs + 8, c.read32(cs + 8) + 1);
	return true;
}

static uint32 waitMany(Windows &w, uint32 count, uint32 handles, bool all, uint32 timeout, uint32 single = 0) {
	// The list may go away while another thread runs. The objects of handles that are closed
	// during the wait stay as they are, so nothing comes from them any more.
	Common::Array<uint32> list;
	for (uint32 i = 0; i < count; i++)
		list.push_back(single ? single : w.cpu().read32(handles + i * 4));
	auto handle = [&](uint32 i) { return w.object(list[i]); };
	const uint32 end = w.waitEnd(timeout);
	for (bool start = true;; start = false) {
		uint n = 0;
		uint32 first = 0;
		for (uint32 i = 0; i < count; i++) {
			Object *o = handle(i);
			Event *e = dynamic_cast<Event *>(o);
			Thread *t = dynamic_cast<Thread *>(o);
			Semaphore *s = dynamic_cast<Semaphore *>(o);
			if (start && !o)
				return fail(w, 6, kInvalid);
			if (start && !e && !t && !s)
				w.unknown("wait for an unknown object");
			if ((e && e->set) || (t && t->finished) || (s && s->count)) {
				if (!n++)
					first = i;
			}
		}
		if (all ? n == count : n > 0) {
			for (uint32 i = all ? 0 : first; i < (all ? count : first + 1); i++) {
				Event *e = dynamic_cast<Event *>(handle(i));
				if (e && !e->manual)
					e->set = false;
				if (Semaphore *s = dynamic_cast<Semaphore *>(handle(i)))
					s->count--;
			}
			w.endWait();
			return all ? 0 : first;
		}
		if (timeout != kInvalid && (int32)(w.now() - end) >= 0) {
			w.endWait();
			return 0x102;
		}
		if (!w.block() || w.cpu().hasQuit())
			return 0;
	}
}

static uint32 compare(uint32 flags, const Common::String &a, const Common::String &b) {
	const int r = flags & 1 ? a.compareToIgnoreCase(b) : a.compareTo(b);
	return r < 0 ? 1 : r > 0 ? 3 : 2;
}

static Common::String counted(Windows &w, uint32 address, int32 n) {
	if (n < 0)
		return w.text(address);
	Common::String s;
	for (int32 i = 0; i < n; i++)
		s += (char)w.cpu().read8(address + i);
	return s;
}

static uint32 stringTypes(Windows &w, uint32 from, int32 n, uint32 to, bool wide) {
	if (n < 0)
		for (n = 0; wide ? w.cpu().read16(from + n++ * 2) : w.cpu().read8(from + n++);)
			;
	for (int32 i = 0; i < n; i++) {
		const uint c = wide ? w.cpu().read16(from + i * 2) : w.cpu().read8(from + i);
		uint16 t = 0;
		if (c >= 'A' && c <= 'Z')
			t = 0x101;
		else if (c >= 'a' && c <= 'z')
			t = 0x102;
		else if (c >= '0' && c <= '9')
			t = 4;
		else if (c == ' ')
			t = 0x48;
		else if (c >= 9 && c <= 13)
			t = c == 9 ? 0x68 : 0x28;
		else if (c < 32 || c == 127)
			t = 0x20;
		else if (c < 127)
			t = 0x10;
		else
			t = 0x100;
		if ((c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'))
			t |= 0x80;
		w.cpu().write16(to + i * 2, t);
	}
	return 1;
}

static uint32 heapResize(Windows &w, uint32 old, uint32 n) {
	if (!old)
		return w.allocate(n);
	const uint32 size = w.allocatedSize(old);
	const uint32 p = w.allocate(n);
	memcpy(w.cpu().pointer(p, MIN(size, n)), w.cpu().pointer(old, MIN(size, n)), MIN(size, n));
	w.release(old);
	return p;
}

static const Api kKernel[] = {
	// Files.
	API(CreateFileA, 7) { return createFile(w, w.text(w.arg(0)), (w.arg(1) & 0x40000000) != 0, w.arg(4)); }},
	API(SetFilePointer, 4) { return seekFile(w, w.arg(0), w.arg(1), w.arg(3)); }},
	API(ReadFile, 5) {
		const uint32 n = readFile(w, w.arg(0), w.arg(1), w.arg(2));
		if (w.arg(3))
			w.cpu().write32(w.arg(3), n == kInvalid ? 0 : n);
		return n != kInvalid;
	}},
	API(WriteFile, 5) {
		const uint32 n = writeFile(w, w.arg(0), w.arg(1), w.arg(2));
		if (w.arg(3))
			w.cpu().write32(w.arg(3), n == kInvalid ? 0 : n);
		return n != kInvalid;
	}},
	API(GetFileSize, 2) {
		File *f = file(w, w.arg(0));
		if (f && w.arg(1))
			w.cpu().write32(w.arg(1), 0);
		return f ? f->size() : fail(w, 6, kInvalid);
	}},
	API(FlushFileBuffers, 1) {
		if (File *f = file(w, w.arg(0)))
			f->flush();
		return 1;
	}},
	API(SetEndOfFile, 1) {
		File *f = file(w, w.arg(0));
		if (!f || !f->writable)
			return 0;
		f->data.resize(f->position);
		f->changed = true;
		return 1;
	}},
	API(CloseHandle, 1) {
		w.closeObject(w.arg(0));
		return 1;
	}},
	API(GetFileType, 1) { return file(w, w.arg(0)) ? 1 : w.arg(0) >= kStdHandles && w.arg(0) < kStdHandles + 3 ? 2 : 0; }},
	API(_lopen, 2) { return createFile(w, w.text(w.arg(0)), (w.arg(1) & 3) != 0, 3); }},
	API(_lcreat, 2) { return createFile(w, w.text(w.arg(0)), true, 2); }},
	API(_lread, 3) { return readFile(w, w.arg(0), w.arg(1), w.arg(2)); }},
	API(_hread, 3) { return readFile(w, w.arg(0), w.arg(1), w.arg(2)); }},
	API(_lwrite, 3) { return writeFile(w, w.arg(0), w.arg(1), w.arg(2)); }},
	API(_llseek, 3) { return seekFile(w, w.arg(0), w.arg(1), w.arg(2)); }},
	API(_lclose, 1) {
		w.closeObject(w.arg(0));
		return 0;
	}},
	API(OpenFile, 3) {
		const Common::String name = w.text(w.arg(0));
		const uint32 style = w.arg(2);
		if (w.arg(1)) {
			w.cpu().write8(w.arg(1), 136);
			w.setText(w.arg(1) + 8, "C:\\TEX\\" + name, 128);
		}
		if (style & 0x200)
			return w.deleteFile(name) ? 1 : fail(w, w.fileExists(name) ? 5 : kErrorNotFound, kInvalid);
		if (style & 0x4000)
			return w.fileExists(name) ? 1 : fail(w, kErrorNotFound, kInvalid);
		return createFile(w, name, (style & 3) != 0 || (style & 0x1000), style & 0x1000 ? 2 : 3);
	}},
	API(DeleteFileA, 1) {
		const bool there = w.fileExists(w.text(w.arg(0)));
		if (!there)
			return fail(w, kErrorNotFound, 0);
		return w.deleteFile(w.text(w.arg(0))) ? 1 : fail(w, 5, 0); // access denied
	}},
	API(CopyFileA, 3) {
		Common::SeekableReadStream *s = w.openStream(w.text(w.arg(0)));
		if (!s)
			return fail(w, kErrorNotFound, 0);
		File *f = w.openFile(w.text(w.arg(1)), true, true);
		Common::Array<byte> d;
		d.resize(s->size());
		if (!d.empty())
			s->read(d.data(), d.size());
		f->write(d.data(), d.size());
		delete f;
		delete s;
		return 1;
	}},
	API(GetFileAttributesA, 1) {
		const Common::String n = w.text(w.arg(0));
		if (w.fileExists(n))
			return 0x20;
		return w.isDirectory(n) ? 0x10 : fail(w, kErrorNotFound, kInvalid);
	}},
	NOTHING(SetFileAttributesA, 2, 1),
	API(CreateDirectoryA, 2) {
		const Common::String n = w.text(w.arg(0));
		debug(2, "make directory %s", n.c_str());
		if (w.isDirectory(n) || w.fileExists(n))
			return fail(w, 183, 0);
		w.makeDirectory(n);
		return 1;
	}},
	API(FindFirstFileA, 2) {
		FileSearch *s = w.findFiles(w.text(w.arg(0)));
		debug(2, "find %s: %d", w.text(w.arg(0)).c_str(), s ? s->entries.size() : 0);
		if (!s)
			return fail(w, kErrorNotFound, kInvalid);
		writeFound(w, w.arg(1), s->entries[0]);
		s->next = 1;
		return w.addObject(s);
	}},
	API(FindNextFileA, 2) {
		FileSearch *s = dynamic_cast<FileSearch *>(w.object(w.arg(0)));
		if (!s || s->next >= s->entries.size())
			return fail(w, kErrorNoMoreFiles, 0);
		writeFound(w, w.arg(1), s->entries[s->next++]);
		return 1;
	}},
	API(FindClose, 1) {
		w.closeObject(w.arg(0));
		return 1;
	}},
	API(GetFullPathNameA, 4) {
		Common::String n = w.cleanName(w.text(w.arg(0)));
		while (n.contains('/'))
			n.setChar('\\', n.findFirstOf('/'));
		n = "C:\\TEX" + (n.empty() ? Common::String() : "\\" + n);
		w.setText(w.arg(2), n, w.arg(1));
		if (w.arg(3))
			w.cpu().write32(w.arg(3), w.arg(2) + n.findLastOf('\\') + 1);
		return n.size();
	}},
	API(GetCurrentDirectoryA, 2) {
		const Common::String n = w.currentDirectory();
		w.setText(w.arg(1), n, w.arg(0));
		return n.size();
	}},
	API(SetCurrentDirectoryA, 1) {
		debug(2, "directory %s", w.text(w.arg(0)).c_str());
		return w.setDirectory(w.text(w.arg(0))) ? 1 : fail(w, kErrorNotFound, 0);
	}},
	API(GetWindowsDirectoryA, 2) {
		w.setText(w.arg(0), "C:\\WINDOWS", w.arg(1));
		return 10;
	}},
	API(GetLogicalDriveStringsA, 2) {
		if (w.arg(0) >= 5) {
			w.setText(w.arg(1), "C:\\", w.arg(0));
			w.cpu().write8(w.arg(1) + 4, 0);
		}
		return 4;
	}},
	API(GetDriveTypeA, 1) {
		const Common::String s = w.text(w.arg(0));
		return s.hasPrefixIgnoreCase("C:") || s.hasPrefix(".") ? 3 : 1;
	}},
	API(GetVolumeInformationA, 8) {
		if (w.arg(1))
			w.setText(w.arg(1), "TEX", w.arg(2));
		if (w.arg(3))
			w.cpu().write32(w.arg(3), 0x19980101);
		if (w.arg(4))
			w.cpu().write32(w.arg(4), 255);
		if (w.arg(5))
			w.cpu().write32(w.arg(5), 0);
		if (w.arg(6))
			w.setText(w.arg(6), "FAT", w.arg(7));
		return 1;
	}},
	API(FileTimeToLocalFileTime, 2) {
		// Local time is taken as UTC.
		const uint64 t = readFileTime(w, w.arg(0));
		w.cpu().write32(w.arg(1), (uint32)t);
		w.cpu().write32(w.arg(1) + 4, (uint32)(t >> 32));
		return 1;
	}},
	API(FileTimeToSystemTime, 2) {
		const uint64 t = readFileTime(w, w.arg(0));
		if (t >> 63)
			return fail(w, 87, 0);
		uint16 v[8];
		splitFileTime(t, v);
		for (int i = 0; i < 8; i++)
			w.cpu().write16(w.arg(1) + i * 2, v[i]);
		return 1;
	}},
	API(FileTimeToDosDateTime, 3) {
		uint16 v[8];
		splitFileTime(readFileTime(w, w.arg(0)), v);
		if (v[0] < 1980 || v[0] > 2107)
			return fail(w, 87, 0);
		w.cpu().write16(w.arg(1), (uint16)((v[0] - 1980) << 9 | v[1] << 5 | v[3]));
		w.cpu().write16(w.arg(2), (uint16)(v[4] << 11 | v[5] << 5 | v[6] / 2));
		return 1;
	}},
	API(GetPrivateProfileStringA, 6) {
		const Common::String file = w.text(w.arg(5));
		if (!w.arg(0) || !w.arg(1))
			w.unknown("the list of an INI file");
		const Common::String v = w.readIni(file, w.text(w.arg(0)), w.text(w.arg(1)), w.text(w.arg(2)));
		w.setText(w.arg(3), v, w.arg(4));
		return MIN<uint32>(v.size(), w.arg(4) - 1);
	}},
	API(GetPrivateProfileIntA, 4) {
		const Common::String v = w.readIni(w.text(w.arg(3)), w.text(w.arg(0)), w.text(w.arg(1)), "");
		return v.empty() ? w.arg(2) : (uint32)atoi(v.c_str());
	}},
	API(WritePrivateProfileStringA, 4) {
		if (!w.arg(0))
			return 1;
		if (!w.arg(1) || !w.arg(2))
			w.unknown("a line of an INI file is deleted");
		w.writeIni(w.text(w.arg(3)), w.text(w.arg(0)), w.text(w.arg(1)), w.text(w.arg(2)));
		return 1;
	}},

	// Memory.
	API(VirtualAlloc, 4) {
		if (w.arg(0))
			return w.arg(0);
		return (w.allocate(w.arg(1) + 0x10000) + 0xffff) & ~0xffff;
	}},
	NOTHING(VirtualFree, 3, 1),
	NOTHING(HeapCreate, 3, 0x9000),
	NOTHING(HeapDestroy, 1, 1),
	API(HeapAlloc, 3) { return w.allocate(w.arg(2)); }},
	API(HeapFree, 3) {
		w.release(w.arg(2));
		return 1;
	}},
	API(HeapReAlloc, 4) { return heapResize(w, w.arg(2), w.arg(3)); }},
	API(HeapSize, 3) { return w.allocatedSize(w.arg(2)); }},
	API(GlobalAlloc, 2) { return w.allocate(w.arg(1)); }},
	API(GlobalLock, 1) { return w.arg(0); }},
	API(GlobalHandle, 1) { return w.arg(0); }},
	NOTHING(GlobalUnlock, 1, 1),
	API(GlobalFree, 1) {
		w.release(w.arg(0));
		return 0;
	}},
	API(GlobalReAlloc, 3) { return heapResize(w, w.arg(0), w.arg(1)); }},
	API(LocalReAlloc, 3) { return heapResize(w, w.arg(0), w.arg(1)); }},
	API(LocalLock, 1) { return w.arg(0); }},
	NOTHING(LocalUnlock, 1, 1),
	NOTHING(GetProcessHeap, 0, 0x9000),
	API(LocalAlloc, 2) { return w.allocate(w.arg(1)); }},
	API(LocalFree, 1) {
		w.release(w.arg(0));
		return 0;
	}},
	API(GlobalMemoryStatus, 1) {
		const uint32 v[8] = {32, 10, 0x8000000, 0x6000000, 0x10000000, 0xe000000, 0x7fff0000, 0x70000000};
		for (int i = 0; i < 8; i++)
			w.cpu().write32(w.arg(0) + i * 4, v[i]);
		return 0;
	}},
	API(IsBadReadPtr, 2) { return w.arg(0) < CPU::kLowest || w.arg(0) >= w.cpu().memorySize() - w.arg(1); }},
	API(IsBadWritePtr, 2) { return w.arg(0) < CPU::kLowest || w.arg(0) >= w.cpu().memorySize() - w.arg(1); }},
	API(IsBadCodePtr, 1) { return w.arg(0) < CPU::kLowest || w.arg(0) >= w.cpu().memorySize(); }},

	// Programs.
	API(GetModuleFileNameA, 3) {
		w.setText(w.arg(1), "C:\\TEX\\" + w.moduleName(w.arg(0)), w.arg(2));
		return 7 + w.moduleName(w.arg(0)).size();
	}},
	API(GetModuleHandleA, 1) { return w.arg(0) ? w.findModule(w.text(w.arg(0))) : w._module; }},
	API(LoadLibraryA, 1) {
		const uint32 m = w.loadLibrary(w.text(w.arg(0)));
		return m ? m : fail(w, 126, 0);
	}},
	API(LoadLibraryExA, 3) {
		const uint32 m = w.loadLibrary(w.text(w.arg(0)));
		return m ? m : fail(w, 126, 0);
	}},
	NOTHING(FreeLibrary, 1, 1),
	API(GetProcAddress, 2) {
		const uint32 a = w.exportAddress(w.arg(0), w.text(w.arg(1)));
		if (!a)
			debug(1, "no function %s", w.text(w.arg(1)).c_str());
		return a;
	}},
	API(FindResourceA, 3) { return w.findResource(w.arg(0) ? w.arg(0) : w._module, w.arg(2), w.arg(1)); }},
	API(FindResourceExA, 4) { return w.findResource(w.arg(0) ? w.arg(0) : w._module, w.arg(1), w.arg(2)); }},
	API(LoadResource, 2) { return w.resourceData(w.arg(0) ? w.arg(0) : w._module, w.arg(1)); }},
	API(SizeofResource, 2) { return w.resourceSize(w.arg(1)); }},
	API(LockResource, 1) { return w.arg(0); }},
	API(GetCommandLineA, 0) { return w._commandLine; }},
	API(GetStartupInfoA, 1) {
		memset(w.cpu().pointer(w.arg(0), 68), 0, 68);
		w.cpu().write32(w.arg(0), 68);
		return 0;
	}},
	API(GetEnvironmentStrings, 0) { return w.allocate(16); }},
	NOTHING(GetEnvironmentStringsW, 0, 0),
	NOTHING(FreeEnvironmentStringsA, 1, 1),
	NOTHING(FreeEnvironmentStringsW, 1, 1),
	NOTHING(SetEnvironmentVariableA, 2, 1),
	API(ExitProcess, 1) {
		w.exitProgram();
		return 0;
	}},
	API(TerminateProcess, 2) {
		w.exitProgram();
		return 0;
	}},
	API(FatalAppExitA, 2) {
		w.unknown(w.text(w.arg(1)).c_str());
		return 0;
	}},
	API(OutputDebugStringA, 1) {
		debug("program: %s", w.text(w.arg(0)).c_str());
		return 0;
	}},
	API(GetLastError, 0) { return w._lastError; }},
	NOTHING(SetErrorMode, 1, 0),
	NOTHING(GetVersion, 0, 0xc0000a04), // Windows 98 is 4.10.
	API(GetVersionExA, 1) {
		const uint32 v[4] = {4, 10, 0x040a07ce, 1}; // Windows 98
		for (int i = 0; i < 4; i++)
			w.cpu().write32(w.arg(0) + 4 + i * 4, v[i]);
		w.setText(w.arg(0) + 20, "", 128);
		return 1;
	}},
	API(MulDiv, 3) {
		const int64 a = (int64)(int32)w.arg(0) * (int32)w.arg(1);
		const int32 d = (int32)w.arg(2);
		if (!d)
			return kInvalid;
		return (uint32)(int32)((a + ((a < 0) == (d < 0) ? d / 2 : -(d / 2))) / d);
	}},
	API(lstrcmpiA, 2) { return w.text(w.arg(0)).compareToIgnoreCase(w.text(w.arg(1))); }},
	API(GetSystemDirectoryA, 2) {
		w.setText(w.arg(0), "C:\\WINDOWS\\SYSTEM", w.arg(1));
		return 17;
	}},
	NOTHING(SetUnhandledExceptionFilter, 1, 0),
	NOTHING(GetCurrentProcess, 0, 0xffffffff),
	// There is no other program.
	API(CreateProcessA, 10) { return fail(w, kErrorNotFound, 0); }},
	NOTHING(SetPriorityClass, 2, 1),
	NOTHING(SetHandleCount, 1, 255),
	API(GetStdHandle, 1) { return kStdHandles + (0xfffffff6 - w.arg(0)); }},
	NOTHING(SetStdHandle, 2, 1),

	// Text.
	NOTHING(GetACP, 0, 1252),
	NOTHING(GetOEMCP, 0, 437),
	API(GetCPInfo, 2) {
		memset(w.cpu().pointer(w.arg(1), 18), 0, 18);
		w.cpu().write32(w.arg(1), 1);
		w.cpu().write8(w.arg(1) + 4, '?');
		return 1;
	}},
	API(lstrlenA, 1) { return w.text(w.arg(0)).size(); }},
	API(lstrcpyA, 2) {
		const Common::String s = w.text(w.arg(1));
		w.setText(w.arg(0), s, s.size() + 1);
		return w.arg(0);
	}},
	API(lstrcatA, 2) {
		const Common::String s = w.text(w.arg(1));
		w.setText(w.arg(0) + w.text(w.arg(0)).size(), s, s.size() + 1);
		return w.arg(0);
	}},
	API(CompareStringA, 6) { return compare(w.arg(1), counted(w, w.arg(2), w.arg(3)), counted(w, w.arg(4), w.arg(5))); }},
	API(GetStringTypeA, 5) { return stringTypes(w, w.arg(2), w.arg(3), w.arg(4), false); }},
	API(GetStringTypeW, 4) { return stringTypes(w, w.arg(1), w.arg(2), w.arg(3), true); }},
	API(MultiByteToWideChar, 6) {
		const Common::String s = counted(w, w.arg(2), w.arg(3));
		const uint32 n = s.size() + ((int32)w.arg(3) < 0 ? 1 : 0);
		if (!w.arg(5))
			return n;
		for (uint32 i = 0; i < MIN(n, w.arg(5)); i++)
			w.cpu().write16(w.arg(4) + i * 2, i < s.size() ? (byte)s[i] : 0);
		return MIN(n, w.arg(5));
	}},
	API(WideCharToMultiByte, 8) {
		uint32 n = w.arg(3);
		if ((int32)n < 0)
			for (n = 0; w.cpu().read16(w.arg(2) + n++ * 2);)
				;
		if (!w.arg(5))
			return n;
		for (uint32 i = 0; i < MIN(n, w.arg(5)); i++) {
			const uint16 c = w.cpu().read16(w.arg(2) + i * 2);
			w.cpu().write8(w.arg(4) + i, c < 256 ? c : '?');
		}
		return MIN(n, w.arg(5));
	}},
	API(LCMapStringA, 6) {
		const Common::String s = counted(w, w.arg(2), w.arg(3));
		const uint32 n = s.size() + ((int32)w.arg(3) < 0 ? 1 : 0);
		if (!w.arg(5))
			return n;
		for (uint32 i = 0; i < MIN(n, w.arg(5)); i++) {
			char c = i < s.size() ? s[i] : 0;
			if (w.arg(1) & 0x100)
				c = tolower((byte)c);
			else if (w.arg(1) & 0x200)
				c = toupper((byte)c);
			w.cpu().write8(w.arg(4) + i, c);
		}
		return n;
	}},
	API(LCMapStringW, 6) {
		uint32 n = w.arg(3);
		if ((int32)n < 0)
			for (n = 0; w.cpu().read16(w.arg(2) + n++ * 2);)
				;
		if (!w.arg(5))
			return n;
		for (uint32 i = 0; i < MIN(n, w.arg(5)); i++) {
			uint16 c = w.cpu().read16(w.arg(2) + i * 2);
			if ((w.arg(1) & 0x100) && c >= 'A' && c <= 'Z')
				c += 32;
			else if ((w.arg(1) & 0x200) && c >= 'a' && c <= 'z')
				c -= 32;
			w.cpu().write16(w.arg(4) + i * 2, c);
		}
		return n;
	}},

	// Time.
	API(QueryPerformanceFrequency, 1) {
		w.cpu().write32(w.arg(0), 1000);
		w.cpu().write32(w.arg(0) + 4, 0);
		return 1;
	}},
	API(QueryPerformanceCounter, 1) {
		w.cpu().write32(w.arg(0), w.now());
		w.cpu().write32(w.arg(0) + 4, 0);
		return 1;
	}},
	API(GetTickCount, 0) { return w.now(); }},
	API(GetLocalTime, 1) {
		writeTime(w, w.arg(0));
		return 0;
	}},
	API(GetSystemTime, 1) {
		writeTime(w, w.arg(0));
		return 0;
	}},
	NOTHING(GetTimeZoneInformation, 1, 0),
	API(Sleep, 1) {
		w.sleep(w.arg(0));
		return 0;
	}},

	// Threads.
	API(CreateThread, 6) {
		const uint32 h = w.newThread(w.arg(2), w.arg(3), w.arg(1), (w.arg(4) & 4) != 0);
		if (w.arg(5))
			w.cpu().write32(w.arg(5), dynamic_cast<Thread *>(w.object(h))->id);
		return h;
	}},
	API(ExitThread, 1) {
		w.exitThread();
		return 0;
	}},
	API(SuspendThread, 1) {
		Thread *t = w.thread(w.arg(0));
		return t ? t->suspended++ : 0;
	}},
	API(ResumeThread, 1) {
		Thread *t = w.thread(w.arg(0));
		if (!t)
			return 0;
		return t->suspended ? t->suspended-- : 0;
	}},
	API(SetThreadPriority, 2) {
		if (Thread *t = w.thread(w.arg(0)))
			t->priority = (int32)w.arg(1);
		return 1;
	}},
	NOTHING(GetCurrentThread, 0, kThreadHandle),
	API(GetCurrentThreadId, 0) { return w.currentThread(); }},
	API(TlsAlloc, 0) {
		w._tls.push_back(0);
		return w._tls.size() - 1;
	}},
	NOTHING(TlsFree, 1, 1),
	API(TlsGetValue, 1) { return w.tls(w.arg(0)); }},
	API(TlsSetValue, 2) {
		w.setTls(w.arg(0), w.arg(1));
		return 1;
	}},
	API(InitializeCriticalSection, 1) {
		memset(w.cpu().pointer(w.arg(0), 24), 0, 24);
		return 0;
	}},
	NOTHING(DeleteCriticalSection, 1, 0),
	API(EnterCriticalSection, 1) {
		enter(w, w.arg(0));
		return 0;
	}},
	API(LeaveCriticalSection, 1) {
		CPU &c = w.cpu();
		const uint32 cs = w.arg(0), n = c.read32(cs + 8) - 1;
		c.write32(cs + 8, n);
		if (!n) {
			c.write32(cs + 12, 0);
			w.sectionFree(cs);
		}
		return 0;
	}},
	API(CreateEventA, 4) {
		Event *e = new Event();
		e->manual = w.arg(1) != 0;
		e->set = w.arg(2) != 0;
		return w.addObject(e);
	}},
	API(SetEvent, 1) {
		if (Event *e = dynamic_cast<Event *>(w.object(w.arg(0))))
			e->set = true;
		return 1;
	}},
	API(ResetEvent, 1) {
		if (Event *e = dynamic_cast<Event *>(w.object(w.arg(0))))
			e->set = false;
		return 1;
	}},
	API(CreateSemaphoreA, 4) {
		Semaphore *s = new Semaphore();
		s->count = w.arg(1);
		s->most = w.arg(2);
		return w.addObject(s);
	}},
	API(ReleaseSemaphore, 3) {
		Semaphore *s = dynamic_cast<Semaphore *>(w.object(w.arg(0)));
		if (!s || s->count + w.arg(1) > s->most)
			return fail(w, 298, 0);
		if (w.arg(2))
			w.cpu().write32(w.arg(2), s->count);
		s->count += w.arg(1);
		return 1;
	}},
	API(InterlockedIncrement, 1) {
		const uint32 v = w.cpu().read32(w.arg(0)) + 1;
		w.cpu().write32(w.arg(0), v);
		return v;
	}},
	API(InterlockedDecrement, 1) {
		const uint32 v = w.cpu().read32(w.arg(0)) - 1;
		w.cpu().write32(w.arg(0), v);
		return v;
	}},
	API(InterlockedExchange, 2) {
		const uint32 v = w.cpu().read32(w.arg(0));
		w.cpu().write32(w.arg(0), w.arg(1));
		return v;
	}},
	API(WaitForSingleObject, 2) { return waitMany(w, 1, 0, false, w.arg(1), w.arg(0)); }},
	API(WaitForMultipleObjects, 4) { return waitMany(w, w.arg(0), w.arg(1), w.arg(2) != 0, w.arg(3)); }}
};

// The registry has only what the programs write in it, for as long as they run.
static const uint32 kKey = 0x9100;

static Common::HashMap<Common::String, Common::Array<byte>, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> &values() {
	static Common::HashMap<Common::String, Common::Array<byte>, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> v;
	if (v.empty()) {
		// What RSX.DLL writes when it is registered, with a Pentium of 1998, but waveOut.
		static const struct {
			const char *name;
			byte value;
		} kNumbers[] = {
			{"Tray Enabled", 0}, {"Buffersize", 120}, {"NumWaveBuffers", 3}, {"Device Format", 11}, {"True 3D", 1},
			{"Clip", 1}, {"ForceSoftware3D", 1}, {"NOMMX", 0}, {"Cache Time", 3}
		};
		for (int i = 0; i < ARRAYSIZE(kNumbers); i++) {
			const byte number[5] = {4, kNumbers[i].value, 0, 0, 0};
			v[kNumbers[i].name] = Common::Array<byte>(number, sizeof(number));
		}
		const byte wave[6] = {1, 'w', 'a', 'v', 'e', 0};
		v["Device Type"] = Common::Array<byte>(wave, sizeof(wave));
	}
	return v;
}

static const Api kRegistry[] = {
	NOTHING(RegOpenKeyExA, 5, kErrorNotFound),
	API(RegCreateKeyExA, 9) {
		const Common::String key = w.text(w.arg(1));
		if (!key.equalsIgnoreCase("SOFTWARE\\Intel\\Realistic Sound Experience\\2.0"))
			return 5;
		w.cpu().write32(w.arg(7), kKey);
		if (w.arg(8))
			w.cpu().write32(w.arg(8), 2);
		return 0;
	}},
	NOTHING(RegEnumKeyExA, 8, 259),
	API(RegQueryValueExA, 6) {
		const Common::String name = w.text(w.arg(1));
		if (w.arg(0) == kKey && !values().contains(name))
			debug(2, "registry: %s is not there", name.c_str());
		if (w.arg(0) != kKey || !values().contains(name))
			return kErrorNotFound;
		const Common::Array<byte> &v = values()[name];
		const uint32 size = w.arg(5), to = w.arg(4), room = size ? w.cpu().read32(size) : 0, n = v.size() - 1;
		debug(2, "registry: %s, %d bytes", name.c_str(), n);
		if (w.arg(3))
			w.cpu().write32(w.arg(3), v[0]);
		if (size)
			w.cpu().write32(size, n);
		if (!to)
			return 0;
		if (n > room)
			return 234;
		if (n)
			memcpy(w.cpu().pointer(to, n), &v[1], n);
		return 0;
	}},
	API(RegSetValueExA, 6) {
		if (w.arg(0) != kKey)
			return 5;
		const uint32 n = w.arg(5);
		Common::Array<byte> v;
		v.push_back(w.arg(3));
		for (uint32 i = 0; i < n; i++)
			v.push_back(w.cpu().read8(w.arg(4) + i));
		values()[w.text(w.arg(1))] = v;
		return 0;
	}},
	NOTHING(RegCloseKey, 1, 0)
};

void addKernel(Windows &w) {
	w.addLibrary("KERNEL32.dll", kKernel, API_COUNT(kKernel));
	w.addLibrary("ADVAPI32.dll", kRegistry, API_COUNT(kRegistry));
}

} // End of namespace Host
} // End of namespace TexMurphy
