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

#include "texmurphy/host/dos.h"

#include "common/debug.h"
#include "common/system.h"
#include "common/textconsole.h"

// The functions of DOS.

namespace TexMurphy {
namespace Host {

enum {
	kFirstHandle = 5,
	kMostHandles = 64,
	// What all files have: ScummVM does not know when they were written.
	kFileTime = 0x6000,
	kFileDate = 0x20fe
};

void Dos::print(const Common::String &s) {
	_printed += s;
	for (;;) {
		const size_t n = _printed.findFirstOf('\n');
		if (n == Common::String::npos)
			break;
		debug("DOS: %s", _printed.substr(0, n).c_str());
		_printed = _printed.substr(n + 1);
	}
	if (_printed.size() > 200) {
		debug("DOS: %s", _printed.c_str());
		_printed.clear();
	}
}

void Dos::fail(Regs &r, uint16 code) {
	r.carry = true;
	r.ax(code);
}

int Dos::newHandle(Object *o) {
	for (uint i = kFirstHandle; i < _handles.size(); i++) {
		if (!_handles[i]) {
			_handles[i] = o;
			return i;
		}
	}
	_handles.push_back(o);
	return _handles.size() - 1;
}

File *Dos::file(const Regs &r) {
	const uint h = r.bx();
	return h >= kFirstHandle && h < _handles.size() ? (File *)_handles[h] : nullptr;
}

/** The short form of a name that DOS would show, or nothing. */
static bool shortName(const Common::String &name) {
	const size_t dot = name.findFirstOf('.');
	if (dot == Common::String::npos)
		return name.size() <= 8;
	return dot <= 8 && name.size() - dot - 1 <= 3 && name.findLastOf('.') == dot;
}

void Dos::findNext(Regs &r) {
	const uint n = _cpu.read32(_dta + 1);
	FileSearch *f = n < _searches.size() ? _searches[n] : nullptr;
	const byte attributes = _cpu.read8(_dta + 12);
	while (f && f->next < f->entries.size()) {
		const FileSearch::Entry &e = f->entries[f->next++];
		if ((e.isDirectory && !(attributes & 0x10)) || !shortName(e.name))
			continue;
		_cpu.write8(_dta + 21, e.isDirectory ? 0x10 : 0x20);
		_cpu.write16(_dta + 22, kFileTime);
		_cpu.write16(_dta + 24, kFileDate);
		_cpu.write32(_dta + 26, e.size);
		Common::String name = e.name;
		name.toUppercase();
		memset(_cpu.pointer(_dta + 30, 13), 0, 13);
		memcpy(_cpu.pointer(_dta + 30, 13), name.c_str(), name.size());
		r.carry = false;
		return;
	}
	if (f) {
		delete f;
		_searches[n] = nullptr;
	}
	fail(r, 18);
}

void Dos::dos(Regs &r) {
	const byte f = r.ah();
	r.carry = false;
	switch (f) {
	case 0x01:
	case 0x07:
	case 0x08: {
		const uint16 head = _cpu.read16(0x41a);
		if (head == _cpu.read16(0x41c)) {
			_retry = true;
			break;
		}
		const uint16 k = _cpu.read16(0x400 + head);
		if (!(k & 0xff)) {
			// The second half comes with the next call.
			_cpu.write16(0x400 + head, k >> 8);
			r.al(0);
			break;
		}
		const uint16 next = head + 2;
		_cpu.write16(0x41a, next == 0x3e ? 0x1e : next);
		r.al((byte)k);
		break;
	}
	case 0x02:
		print(Common::String((char)r.dl()));
		break;
	case 0x09:
		print(text(address(r, r.ds, r.d), '$'));
		break;
	case 0x0b:
		r.al(_cpu.read16(0x41a) == _cpu.read16(0x41c) ? 0 : 0xff);
		break;
	case 0x0e:
		if (r.dl() < 9)
			_drive = r.dl();
		r.al(9);
		break;
	case 0x19:
		r.al(_drive);
		break;
	case 0x1a:
		_dta = address(r, r.ds, r.d);
		break;
	case 0x25:
		debug(1, "vector %02x = %04x:%08x", r.al(), r.ds, r.d);
		if (r.real)
			unknown(0x21, r);
		_vectors[r.al()].selector = r.ds;
		_vectors[r.al()].offset = r.d;
		break;
	case 0x2a: {
		TimeDate t;
		_system->getTimeAndDate(t);
		r.cx(t.tm_year + 1900);
		r.dx(((t.tm_mon + 1) << 8) | t.tm_mday);
		r.al(t.tm_wday);
		break;
	}
	case 0x2c: {
		TimeDate t;
		_system->getTimeAndDate(t);
		r.cx((t.tm_hour << 8) | t.tm_min);
		r.dx((t.tm_sec << 8) | (_pc.now() / 10 % 100));
		break;
	}
	case 0x2b:
	case 0x2d:
		// The clock of the computer is not changed.
		r.al(0);
		break;
	case 0x2f:
		r.es = kFlat;
		r.b = _dta;
		break;
	case 0x30:
		r.a = 7;
		r.b = 0;
		r.c = 0;
		break;
	case 0x33:
		if (r.al() == 0)
			r.dl(0);
		break;
	case 0x35:
		if (r.real)
			unknown(0x21, r);
		r.es = _vectors[r.al()].selector;
		r.b = _vectors[r.al()].offset;
		break;
	case 0x36:
		r.ax(64);
		r.bx(0x7fff);
		r.cx(512);
		r.dx(0x7fff);
		break;
	case 0x39: {
		const Common::String name = text(address(r, r.ds, r.d));
		if (isDirectory(name) || fileExists(name))
			fail(r, 5); // access denied, as DOS answers for an existing name
		else
			makeDirectory(name);
		break;
	}
	case 0x3b: {
		const Common::String name = text(address(r, r.ds, r.d));
		if (!setDirectory(name))
			fail(r, 3);
		debug(2, "chdir %s%s", name.c_str(), r.carry ? ": not there" : "");
		break;
	}
	case 0x3c:
	case 0x5b: {
		const Common::String name = text(address(r, r.ds, r.d));
		if (f == 0x5b && fileExists(name)) {
			fail(r, 80);
			break;
		}
		debug(2, "create %s", name.c_str());
		File *o = openFile(name, true, true);
		o->flush();
		r.a = newHandle(o);
		break;
	}
	case 0x3d: {
		const Common::String name = text(address(r, r.ds, r.d));
		File *o = openFile(name, (r.al() & 3) != 0, false);
		debug(2, "open %s%s", name.c_str(), o ? "" : ": not there");
		if (!o) {
			fail(r, 2);
			break;
		}
		r.a = newHandle(o);
		break;
	}
	case 0x3e: {
		File *o = file(r);
		if (!o) {
			if (r.bx() >= kFirstHandle)
				fail(r, 6);
			break;
		}
		delete o;
		_handles[r.bx()] = nullptr;
		break;
	}
	case 0x3f: {
		File *o = file(r);
		if (!o) {
			fail(r, 6);
			break;
		}
		const uint32 n = r.real ? r.cx() : r.c;
		const uint32 a = address(r, r.ds, r.d);
		r.a = n ? o->read(_cpu.pointer(a, n), n) : 0;
		break;
	}
	case 0x40: {
		const uint32 n = r.real ? r.cx() : r.c;
		const uint32 a = address(r, r.ds, r.d);
		if (r.bx() < kFirstHandle) {
			print(Common::String((const char *)_cpu.pointer(a, MAX<uint32>(n, 1)), n));
			r.a = n;
			break;
		}
		File *o = file(r);
		if (!o || !o->writable) {
			fail(r, o ? 5 : 6);
			break;
		}
		if (!n) {
			// DOS sets the size of the file to the position, also beyond its end.
			o->data.resize(o->position);
			o->changed = true;
			r.a = 0;
		} else {
			r.a = o->write(_cpu.pointer(a, n), n);
		}
		break;
	}
	case 0x41: {
		const Common::String name = text(address(r, r.ds, r.d));
		debug(2, "delete %s", name.c_str());
		if (!fileExists(name))
			fail(r, 2);
		else if (!deleteFile(name))
			fail(r, 5); // an installed file, read only
		break;
	}
	case 0x42: {
		File *o = file(r);
		if (!o) {
			fail(r, 6);
			break;
		}
		const int32 d = (int32)((r.cx() << 16) | r.dx());
		if (r.al() > 2)
			unknown(0x21, r);
		o->position = (r.al() == 0 ? 0 : r.al() == 1 ? o->position : o->size()) + d;
		r.dx(o->position >> 16);
		r.ax((uint16)o->position);
		break;
	}
	case 0x43: {
		const Common::String name = text(address(r, r.ds, r.d));
		if (r.al() > 1)
			unknown(0x21, r);
		if (fileExists(name))
			r.cx(0x20);
		else if (isDirectory(name))
			r.cx(0x10);
		else
			fail(r, 2);
		break;
	}
	case 0x44:
		if (r.al() == 0)
			r.dx(r.bx() < kFirstHandle ? 0x80d3 : 0x0002);
		else if (r.al() == 8)
			r.ax(1);
		else if (r.al() == 9)
			r.dx(r.bl() >= 4 && r.bl() < 10 ? 0x1000 : 0);
		else
			unknown(0x21, r);
		break;
	case 0x47: {
		// Without the drive and the first backslash.
		const Common::String s = currentDirectory().substr(3);
		memcpy(_cpu.pointer(address(r, r.ds, r.si), s.size() + 1), s.c_str(), s.size() + 1);
		break;
	}
	case 0x48: {
		const uint32 n = r.bx() << 4;
		const uint32 a = _high.allocate(MAX<uint32>(n, 16));
		if (!a) {
			warning("DOS memory: no %x bytes, largest %x", n, _high.largest());
			fail(r, 8);
			break;
		}
		r.ax(descriptorFor(a, MAX<uint32>(n, 16) - 1));
		break;
	}
	case 0x49: {
		Descriptor *d = descriptor(r.es);
		if (!d || !_high.release(d->base)) {
			fail(r, 9);
			break;
		}
		r.es = kFlat;
		break;
	}
	case 0x4a:
		// The program asks for the memory that it has.
		break;
	case 0x4c:
		_exitCode = r.al();
		if (!_printed.empty())
			debug("DOS: %s", _printed.c_str());
		debug("The program ended with %d at %08x", _exitCode, _cpu.start());
		_cpu.quit();
		break;
	case 0x4e: {
		const Common::String name = text(address(r, r.ds, r.d));
		memset(_cpu.pointer(_dta, 43), 0, 43);
		if (r.cx() & 8) {
			// Only the disc has a name.
			const byte drive = name.size() > 1 && name[1] == ':' ? (name[0] & 0x5f) - 'A' : _drive;
			debug(2, "label of %s", name.c_str());
			if (drive < 3 || drive >= 9) {
				fail(r, 18);
				break;
			}
			_cpu.write8(_dta + 21, 8);
			memcpy(_cpu.pointer(_dta + 30, 13), "PANDORA", 8);
			break;
		}
		FileSearch *s = findFiles(name);
		debug(2, "find %s: %d", name.c_str(), s ? s->entries.size() : 0);
		if (!s) {
			fail(r, 18);
			break;
		}
		_searches.push_back(s);
		_cpu.write32(_dta + 1, _searches.size() - 1);
		_cpu.write8(_dta + 12, r.cl());
		findNext(r);
		break;
	}
	case 0x4f:
		findNext(r);
		break;
	case 0x57:
		if (!file(r))
			fail(r, 6);
		else if (r.al() == 0) {
			r.cx(kFileTime);
			r.dx(kFileDate);
		}
		break;
	case 0xff:
		// DOS/4G is there.
		if (r.ax() != 0xff00 || r.dx() != 0x78)
			unknown(0x21, r);
		r.a = 0x4734ffff;
		r.gs = 0;
		break;
	default:
		unknown(0x21, r);
	}
}

} // End of namespace Host
} // End of namespace TexMurphy
