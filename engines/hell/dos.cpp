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

#include "common/debug.h"
#include "common/savefile.h"
#include "common/system.h"

#include "hell/machine.h"

namespace Hell {

Common::String Machine::readString(uint16 seg, uint16 off) const {
	Common::String text;
	for (int i = 0; i < 128; i++) {
		const char c = (char)_cpu.rd8(Cpu::linear(seg, (uint16)(off + i)));
		if (!c)
			break;
		text += c;
	}
	return text;
}

// Files. Drive D: is the CD (the folder "cd"); all other drives are the game folder.
// What the programs write goes to the save folder.

Common::String Machine::fileName(const Common::String &path, bool &cd) const {
	Common::String p = path;
	p.toUppercase();
	for (uint i = 0; i < p.size(); i++)
		if (p[i] == '\\')
			p.setChar('/', i);
	cd = _onCd;
	if (p.size() > 1 && p[1] == ':') {
		cd = p[0] == 'D';
		p = p.substr(2);
	}
	if (!p.hasPrefix("/"))
		p = _cwd[cd ? 1 : 0] + "/" + p;
	Common::Array<Common::String> parts;
	Common::String part;
	for (uint i = 0; i <= p.size(); i++) {
		if (i == p.size() || p[i] == '/') {
			if (part == "..") {
				if (!parts.empty())
					parts.pop_back();
			} else if (!part.empty() && part != ".") {
				parts.push_back(part);
			}
			part.clear();
		} else if (p[i] != ' ') {
			part += p[i];
		}
	}
	if (!cd && !parts.empty() && parts[0] == "HELL")
		parts.remove_at(0);
	Common::String name;
	for (const Common::String &s : parts)
		name += (name.empty() ? "" : "/") + s;
	return name;
}

Common::String Machine::saveName(const Common::String &name) {
	Common::String s = "hell-" + name;
	for (uint i = 0; i < s.size(); i++)
		if (s[i] == '/')
			s.setChar('_', i);
	return s;
}

bool Machine::isGameFile(const Common::String &name, bool cd) const {
	return !name.empty() && (cd ? _cd : _root)->hasFile(Common::Path(name, '/'));
}

Common::SeekableReadStream *Machine::openFile(const Common::String &path) {
	bool cd;
	const Common::String name = fileName(path, cd);
	if (!cd) {
		if (_deleted.contains(name))
			return nullptr;
		Common::SeekableReadStream *in = g_system->getSavefileManager()->openForLoading(saveName(name));
		if (in)
			return in;
	}
	return isGameFile(name, cd) ? (cd ? _cd : _root)->createReadStreamForMember(Common::Path(name, '/')) : nullptr;
}

int Machine::newHandle(DosFile *file) {
	for (uint i = 5; i < _handles.size(); i++)
		if (!_handles[i]) {
			_handles[i] = file;
			_handleOwner[i] = _psp;
			return i;
		}
	_handles.push_back(file);
	_handleOwner.push_back(_psp);
	return _handles.size() - 1;
}

int Machine::dosOpen(const Common::String &path, bool create, uint8 mode) {
	bool cd;
	const Common::String name = fileName(path, cd);
	Common::String device = name;
	const size_t dot = device.findFirstOf('.');
	if (dot != Common::String::npos)
		device = device.substr(0, dot);
	if (device == "EMMXXXX0" || device == "NUL" || device == "CON") {
		DosFile *file = new DosFile();
		file->name = device;
		file->device = true;
		file->emm = device == "EMMXXXX0";
		return newHandle(file);
	}
	if (create) {
		if (cd)
			return -5;
		DosFile *file = new DosFile();
		file->name = name;
		file->inMemory = file->writable = file->dirty = true;
		_deleted.erase(name);
		if (_trace)
			debug("Hell: create %s", path.c_str());
		return newHandle(file);
	}
	Common::SeekableReadStream *in = openFile(path);
	if (_trace)
		debug("Hell: %s %s", in ? "open" : "NOT FOUND", path.c_str());
	if (!in)
		return -2;
	DosFile *file = new DosFile();
	file->name = name;
	if ((mode & 3) && !cd && in->size() < 4 * 1024 * 1024) {
		file->inMemory = file->writable = true;
		file->data.resize(in->size());
		if (!file->data.empty())
			in->read(&file->data[0], file->data.size());
		delete in;
	} else {
		file->in.reset(in);
	}
	return newHandle(file);
}

void Machine::flushFile(DosFile &file) {
	if (!file.dirty)
		return;
	file.dirty = false;
	Common::OutSaveFile *out = g_system->getSavefileManager()->openForSaving(saveName(file.name), false);
	if (!out) {
		warning("Hell: cannot write %s", file.name.c_str());
		return;
	}
	if (!file.data.empty())
		out->write(&file.data[0], file.data.size());
	out->finalize();
	delete out;
}

void Machine::dosClose(int handle) {
	DosFile *file = _handles[handle];
	_handles[handle] = nullptr;
	if (--file->refs == 0) {
		flushFile(*file);
		delete file;
	}
}

uint32 Machine::fileSize(DosFile &file) const {
	return file.device ? 0 : file.inMemory ? file.data.size() : (uint32)file.in->size();
}

uint16 Machine::dosRead(DosFile &file, uint32 address, uint16 count) {
	const uint32 size = fileSize(file);
	const uint32 n = file.pos >= size ? 0 : MIN<uint32>(count, size - file.pos);
	if (!file.inMemory && n)
		file.in->seek(file.pos);
	for (uint32 done = 0; done < n;) {
		const uint32 a = (address + done) & 0xfffff;
		const uint32 chunk = MIN<uint32>(n - done, Cpu::kPageSize - (a & (Cpu::kPageSize - 1)));
		byte *dst = _cpu.page[a >> Cpu::kPageBits] + (a & (Cpu::kPageSize - 1));
		if (file.inMemory)
			memcpy(dst, &file.data[file.pos + done], chunk);
		else
			file.in->read(dst, chunk);
		done += chunk;
	}
	file.pos += n;
	return (uint16)n;
}

uint16 Machine::dosWrite(DosFile &file, uint32 address, uint16 count) {
	if (file.device) {
		if (file.name == "CON")
			for (uint16 i = 0; i < count; i++)
				writeConsole(Common::String((char)_cpu.rd8(address + i)));
		return count;
	}
	file.dirty = true;
	if (count == 0) {
		file.data.resize(file.pos);
		return 0;
	}
	if (file.data.size() < file.pos + count) {
		const uint32 old = file.data.size();
		file.data.resize(file.pos + count);
		for (uint32 i = old; i < file.pos; i++)
			file.data[i] = 0;
	}
	for (uint16 i = 0; i < count; i++)
		file.data[file.pos + i] = _cpu.rd8(address + i);
	file.pos += count;
	return count;
}

void Machine::find(bool first) {
	const uint32 dta = Cpu::linear(_dtaSeg, _dtaOff);
	uint16 index = 0;
	if (first) {
		_found.clear();
		const Common::String path = readString(_cpu.s[DS], _cpu.get16(DX));
		bool cd;
		const Common::String pattern = fileName(path, cd);
		if (_trace)
			debug("Hell: find %s attributes %x", path.c_str(), _cpu.get16(CX));
		if (_cpu.get16(CX) == 8) {
			Found f;
			f.name = "HELL";
			f.size = 0xffffffff;
			_found.push_back(f);
		} else {
			Common::ArchiveMemberList list;
			(cd ? _cd : _root)->listMembers(list);
			Common::HashMap<Common::String, bool, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> seen;
			if (!cd) {
				for (Common::String name : g_system->getSavefileManager()->listSavefiles("hell-*")) {
					name = name.substr(5);
					if (!name.matchString(pattern, true) || seen.contains(name))
						continue;
					Common::ScopedPtr<Common::SeekableReadStream> in(g_system->getSavefileManager()->openForLoading(saveName(name)));
					Found f;
					f.name = name;
					f.name.toUppercase();
					f.size = in ? in->size() : 0;
					seen[name] = true;
					_found.push_back(f);
				}
			}
			for (const Common::ArchiveMemberPtr &member : list) {
				Found f;
				f.name = member->getPathInArchive().toString('/');
				f.name.toUppercase();
				if (!f.name.matchString(pattern, true) || seen.contains(f.name) || (!cd && _deleted.contains(f.name)))
					continue;
				Common::ScopedPtr<Common::SeekableReadStream> in(member->createReadStream());
				f.size = in ? in->size() : 0;
				const size_t slash = f.name.findLastOf('/');
				if (slash != Common::String::npos)
					f.name = f.name.substr(slash + 1);
				_found.push_back(f);
			}
		}
		for (int i = 0; i < 21; i++)
			_cpu.wr8(dta + i, 0);
	} else {
		index = _cpu.rd16(dta + 13);
	}
	if (index >= _found.size()) {
		dosError(first ? 2 : 18);
		return;
	}
	const Found &f = _found[index];
	const bool label = f.size == 0xffffffff;
	_cpu.wr16(dta + 13, index + 1);
	_cpu.wr8(dta + 0x15, label ? 8 : 0x20);
	_cpu.wr16(dta + 0x16, 0);
	_cpu.wr16(dta + 0x18, 0x1d4f);
	_cpu.wr32(dta + 0x1a, label ? 0 : f.size);
	for (uint i = 0; i < 13; i++)
		_cpu.wr8(dta + 0x1e + i, i < f.name.size() && i < 12 ? f.name[i] : 0);
	_cpu.set16(AX, 0);
	setCarry(false);
}

// Memory blocks

void Machine::memJoin() {
	for (uint16 seg = _firstMcb;;) {
		byte *m = _ram + seg * 16;
		const uint16 size = READ_LE_UINT16(m + 3);
		if (m[0] == 'Z')
			return;
		byte *next = _ram + (seg + 1 + size) * 16;
		if (READ_LE_UINT16(m + 1) == 0 && READ_LE_UINT16(next + 1) == 0) {
			m[0] = next[0];
			WRITE_LE_UINT16(m + 3, size + 1 + READ_LE_UINT16(next + 3));
		} else {
			seg += size + 1;
		}
	}
}

uint16 Machine::memAlloc(uint16 paras, uint16 &largest) {
	memJoin();
	largest = 0;
	for (uint16 seg = _firstMcb;;) {
		byte *m = _ram + seg * 16;
		const uint16 size = READ_LE_UINT16(m + 3);
		if (READ_LE_UINT16(m + 1) == 0) {
			largest = MAX(largest, size);
			if (size >= paras) {
				if (size > paras) {
					byte *rest = m + (paras + 1) * 16;
					rest[0] = m[0];
					WRITE_LE_UINT16(rest + 1, 0);
					WRITE_LE_UINT16(rest + 3, size - paras - 1);
					m[0] = 'M';
				}
				WRITE_LE_UINT16(m + 1, _psp ? _psp : 8);
				WRITE_LE_UINT16(m + 3, paras);
				return seg + 1;
			}
		}
		if (m[0] == 'Z')
			return 0;
		seg += size + 1;
	}
}

bool Machine::memFree(uint16 seg) {
	byte *m = _ram + (seg - 1) * 16;
	if (m[0] != 'M' && m[0] != 'Z')
		return false;
	WRITE_LE_UINT16(m + 1, 0);
	return true;
}

bool Machine::memResize(uint16 seg, uint16 paras, uint16 &largest) {
	byte *m = _ram + (seg - 1) * 16;
	if (m[0] != 'M' && m[0] != 'Z')
		return false;
	memJoin();
	uint16 size = READ_LE_UINT16(m + 3);
	if (paras > size && m[0] == 'M') {
		byte *next = m + (size + 1) * 16;
		if (READ_LE_UINT16(next + 1) == 0) {
			m[0] = next[0];
			size += 1 + READ_LE_UINT16(next + 3);
			WRITE_LE_UINT16(m + 3, size);
		}
	}
	largest = size;
	if (paras > size)
		return false;
	if (paras < size) {
		byte *rest = m + (paras + 1) * 16;
		rest[0] = m[0];
		WRITE_LE_UINT16(rest + 1, 0);
		WRITE_LE_UINT16(rest + 3, size - paras - 1);
		m[0] = 'M';
		WRITE_LE_UINT16(m + 3, paras);
		memJoin();
	}
	return true;
}

// Programs

uint16 Machine::dosCreateEnv(uint16 owner, uint16 parentEnv, const Common::String &program) {
	Common::Array<byte> env;
	if (parentEnv) {
		const uint32 a = Cpu::linear(parentEnv, 0);
		for (uint32 i = 0; i < 32768; i++) {
			env.push_back(_cpu.rd8(a + i));
			if (i && !env[i] && !env[i - 1])
				break;
		}
	} else {
		const char text[] = "COMSPEC=C:\\COMMAND.COM\0PATH=C:\\\0BLASTER=A220 I7 D1 T3\0";
		for (uint i = 0; i < sizeof(text); i++)
			env.push_back(text[i]);
	}
	env.push_back(1);
	env.push_back(0);
	bool cd;
	Common::String full = fileName(program, cd);
	full = (cd ? "D:\\" : "C:\\HELL\\") + full;
	for (uint i = 0; i < full.size(); i++)
		env.push_back(full[i] == '/' ? '\\' : full[i]);
	env.push_back(0);
	uint16 largest;
	const uint16 seg = memAlloc((env.size() + 15) / 16, largest);
	if (seg)
		memcpy(_ram + seg * 16, &env[0], env.size());
	return seg;
}

uint16 Machine::dosExec(const Common::String &path, uint16 envSeg, const Common::String &tail) {
	Common::ScopedPtr<Common::SeekableReadStream> in(openFile(path));
	if (_trace)
		debug("Hell: run %s '%s'%s", path.c_str(), tail.c_str(), in ? "" : " NOT FOUND");
	if (!in)
		return 2;
	Common::Array<byte> image;
	image.resize(in->size());
	in->read(&image[0], image.size());

	const uint16 env = dosCreateEnv(0, envSeg, path);
	if (!env)
		return 8;
	const bool mz = image.size() > 0x1c && image[0] == 'M' && image[1] == 'Z';
	uint16 want = 0xffff, header = 0;
	uint32 size = image.size();
	if (mz) {
		header = READ_LE_UINT16(&image[8]) * 16;
		size = READ_LE_UINT16(&image[4]) * 512;
		if (READ_LE_UINT16(&image[2]))
			size -= 512 - READ_LE_UINT16(&image[2]);
		size = MIN<uint32>(size, image.size()) - header;
		const uint32 paras = (size + 15) / 16 + 16;
		want = (uint16)MIN<uint32>(paras + READ_LE_UINT16(&image[0xc]), 0xffff);
	}
	uint16 largest;
	uint16 psp = memAlloc(want, largest);
	if (!psp) {
		const uint32 least = mz ? (size + 15) / 16 + 16 + READ_LE_UINT16(&image[0xa]) : (size + 256 + 256) / 16;
		if (largest < least) {
			memFree(env);
			return 8;
		}
		want = largest;
		psp = memAlloc(largest, largest);
	}

	Process parent;
	parent.psp = _psp;
	memcpy(parent.r, _cpu.r, sizeof(parent.r));
	memcpy(parent.s, _cpu.s, sizeof(parent.s));
	parent.ss = _cpu.s[SS];
	parent.sp = _cpu.get16(SP);
	parent.dtaSeg = _dtaSeg;
	parent.dtaOff = _dtaOff;
	_processes.push_back(parent);

	WRITE_LE_UINT16(_ram + (psp - 1) * 16 + 1, psp);
	WRITE_LE_UINT16(_ram + (env - 1) * 16 + 1, psp);
	byte *p = _ram + psp * 16;
	memset(p, 0, 256);
	p[0] = 0xcd;
	p[1] = 0x20;
	WRITE_LE_UINT16(p + 2, psp + want);
	// The terminate address is the place in the parent that called, SETUP.EXE finds its parent with it.
	if (_processes.size() > 1) {
		_ram[0x88] = _cpu.rd8(Cpu::linear(parent.ss, parent.sp));
		_ram[0x89] = _cpu.rd8(Cpu::linear(parent.ss, parent.sp + 1));
		_ram[0x8a] = _cpu.rd8(Cpu::linear(parent.ss, parent.sp + 2));
		_ram[0x8b] = _cpu.rd8(Cpu::linear(parent.ss, parent.sp + 3));
	}
	for (int i = 0; i < 12; i++)
		p[0xa + i] = _ram[0x22 * 4 + i];
	WRITE_LE_UINT16(p + 0x16, _psp ? _psp : psp);
	memset(p + 0x18, 0xff, 20);
	for (int i = 0; i < 5; i++)
		p[0x18 + i] = i;
	WRITE_LE_UINT16(p + 0x2c, env);
	WRITE_LE_UINT16(p + 0x32, 20);
	WRITE_LE_UINT16(p + 0x34, 0x18);
	WRITE_LE_UINT16(p + 0x36, psp);
	WRITE_LE_UINT32(p + 0x38, 0xffffffff);
	WRITE_LE_UINT16(p + 0x40, 5);
	p[0x50] = 0xcd;
	p[0x51] = 0x21;
	p[0x52] = 0xcb;
	p[0x80] = tail.size();
	memcpy(p + 0x81, tail.c_str(), tail.size());
	p[0x81 + tail.size()] = '\r';

	_psp = psp;
	_dtaSeg = psp;
	_dtaOff = 0x80;
	for (int i = 0; i < 8; i++)
		_cpu.r[i] = 0;
	const uint16 load = psp + 16;
	memcpy(_ram + load * 16, &image[header], size);
	if (mz) {
		const uint16 relocs = READ_LE_UINT16(&image[6]), table = READ_LE_UINT16(&image[0x18]);
		for (uint16 i = 0; i < relocs; i++) {
			const byte *e = &image[table + i * 4];
			const uint32 a = Cpu::linear(load + READ_LE_UINT16(e + 2), READ_LE_UINT16(e));
			_cpu.wr16(a, _cpu.rd16(a) + load);
		}
		_cpu.s[SS] = load + READ_LE_UINT16(&image[0xe]);
		_cpu.set16(SP, READ_LE_UINT16(&image[0x10]));
		_cpu.s[CS] = load + READ_LE_UINT16(&image[0x16]);
		_cpu.ip = READ_LE_UINT16(&image[0x14]);
	} else {
		_cpu.s[SS] = _cpu.s[CS] = psp;
		_cpu.ip = 0x100;
		_cpu.set16(SP, (uint16)(MIN<uint32>(want * 16u, 0x10000) - 2));
		_cpu.wr16(Cpu::linear(psp, _cpu.get16(SP)), 0);
	}
	_cpu.s[DS] = _cpu.s[ES] = psp;
	_cpu.s[FS] = _cpu.s[GS] = 0;
	_cpu.setInterrupts(true);
	if (_trace)
		debug("Hell: loaded at %04x, %u paragraphs", psp, want);
	return 0;
}

void Machine::dosExit(uint8 code, bool resident, uint16 keep) {
	if (_trace)
		debug("Hell: program %04x ends with %u%s", _psp, code, resident ? " and stays" : "");
	_exitCode = code | (resident ? 0x300 : 0);
	if (resident) {
		uint16 largest;
		memResize(_psp, keep, largest);
	} else {
		for (uint i = 5; i < _handles.size(); i++)
			if (_handles[i] && _handleOwner[i] == _psp)
				dosClose(i);
		for (uint16 seg = _firstMcb;;) {
			byte *m = _ram + seg * 16;
			if (READ_LE_UINT16(m + 1) == _psp)
				WRITE_LE_UINT16(m + 1, 0);
			if (m[0] == 'Z')
				break;
			seg += READ_LE_UINT16(m + 3) + 1;
		}
		memJoin();
	}
	const Process parent = _processes.back();
	_processes.pop_back();
	for (int i = 0; i < 12; i++)
		_ram[0x22 * 4 + i] = _ram[_psp * 16 + 0xa + i];
	_psp = parent.psp;
	if (_processes.empty()) {
		_ended = true;
		_cpu.stop = true;
		return;
	}
	memcpy(_cpu.r, parent.r, sizeof(parent.r));
	memcpy(_cpu.s, parent.s, sizeof(parent.s));
	_cpu.s[CS] = kRom;
	_cpu.ip = 0x21 * 16 + 2;
	_dtaSeg = parent.dtaSeg;
	_dtaOff = parent.dtaOff;
	_cpu.set16(AX, 0);
	setCarry(false);
}

bool Machine::start(const Common::String &program, const Common::String &args) {
	_cwd[0] = "/HELL";
	return dosExec(program, 0, args) == 0;
}

void Machine::dateTime(TimeDate &td) const {
	td = _startDate;
	uint32 s = td.tm_hour * 3600 + td.tm_min * 60 + td.tm_sec + (uint32)(microseconds() / 1000000);
	s %= 86400;
	td.tm_hour = s / 3600;
	td.tm_min = s / 60 % 60;
	td.tm_sec = s % 60;
}

void Machine::dosError(uint16 code) {
	_cpu.set16(AX, code);
	setCarry(true);
}

void Machine::dosIoctl() {
	const uint16 h = _cpu.get16(BX);
	const uint8 al = _cpu.low(AX);
	DosFile *file = h < _handles.size() ? _handles[h] : nullptr;
	if ((al < 4 || al == 6 || al == 7) && !file) {
		dosError(6);
		return;
	}
	switch (al) {
	case 0:
		_cpu.set16(DX, file->emm ? 0x80c0 : file->device ? 0x80d3 : 0x0002);
		_cpu.set16(AX, _cpu.get16(DX));
		break;
	case 1:
		break;
	case 6:
	case 7:
		_cpu.setLow(AX, 0xff);
		break;
	case 8:
		_cpu.set16(AX, 1);
		break;
	case 9:
		_cpu.set16(DX, _cpu.low(BX) == 4 ? 0x1000 : 0);
		break;
	case 0x0e:
		_cpu.setLow(AX, 0);
		break;
	default:
		dosError(1);
		break;
	}
}

bool Machine::int2f() {
	// Nothing is installed: no network, no XMS, no MSCDEX.
	return true;
}

bool Machine::int21() {
	const uint8 ah = _cpu.high(AX), al = _cpu.low(AX);
	const uint16 bx = _cpu.get16(BX), cx = _cpu.get16(CX), dx = _cpu.get16(DX);
	const uint32 dsdx = Cpu::linear(_cpu.s[DS], dx);
	const bool needHandle = ah == 0x3e || ah == 0x3f || ah == 0x40 || ah == 0x42 || ah == 0x45 || ah == 0x46 || ah == 0x57 || ah == 0x68;
	DosFile *file = nullptr;
	if (ah >= 0x2f)
		setCarry(false);
	if (needHandle) {
		file = bx < _handles.size() ? _handles[bx] : nullptr;
		if (!file) {
			dosError(6);
			return true;
		}
	}
	if (_trace && (ah == 0x48 || ah == 0x49 || ah == 0x4a))
		debug("Hell: memory %04x bx %04x es %04x", _cpu.get16(AX), bx, _cpu.s[ES]);
	byte *bda = _ram + 0x400;
	const uint16 keyHead = READ_LE_UINT16(bda + 0x1a);
	const bool keyWaiting = keyHead != READ_LE_UINT16(bda + 0x1c);

	switch (ah) {
	case 0x00:
		dosExit(0, false, 0);
		break;
	case 0x01:
	case 0x07:
	case 0x08: {
		if (!keyWaiting) {
			_cpu.setInterrupts(true);
			return false;
		}
		const uint16 k = READ_LE_UINT16(bda + keyHead);
		if ((k & 0xff) == 0 && (k >> 8) != 0) {
			WRITE_LE_UINT16(bda + keyHead, k >> 8); // the scan code comes with the next call
			_cpu.setLow(AX, 0);
		} else {
			WRITE_LE_UINT16(bda + 0x1a, keyHead + 2 >= 0x3e ? 0x1e : keyHead + 2);
			_cpu.setLow(AX, (uint8)k);
		}
		break;
	}
	case 0x02:
		writeConsole(Common::String((char)dx));
		break;
	case 0x06:
		if ((dx & 0xff) != 0xff) {
			writeConsole(Common::String((char)dx));
		} else {
			setZero(!keyWaiting);
			_cpu.setLow(AX, 0);
			if (keyWaiting) {
				_cpu.setLow(AX, (uint8)READ_LE_UINT16(bda + keyHead));
				WRITE_LE_UINT16(bda + 0x1a, keyHead + 2 >= 0x3e ? 0x1e : keyHead + 2);
			}
		}
		break;
	case 0x09: {
		Common::String text;
		for (int i = 0; i < 2000 && _cpu.rd8(dsdx + i) != '$'; i++)
			text += (char)_cpu.rd8(dsdx + i);
		writeConsole(text);
		break;
	}
	case 0x0b:
		_cpu.setLow(AX, keyWaiting ? 0xff : 0);
		break;
	case 0x0c:
		WRITE_LE_UINT16(bda + 0x1a, READ_LE_UINT16(bda + 0x1c));
		break;
	case 0x0d:
		break;
	case 0x0e:
		_onCd = (dx & 0xff) == 3;
		_cpu.setLow(AX, 5);
		break;
	case 0x19:
		_cpu.setLow(AX, _onCd ? 3 : 2);
		break;
	case 0x1a:
		_dtaSeg = _cpu.s[DS];
		_dtaOff = dx;
		break;
	case 0x25:
		WRITE_LE_UINT16(_ram + al * 4, dx);
		WRITE_LE_UINT16(_ram + al * 4 + 2, _cpu.s[DS]);
		break;
	case 0x29:
		_cpu.setLow(AX, 0);
		break;
	case 0x2a: {
		TimeDate td;
		dateTime(td);
		_cpu.set16(CX, td.tm_year + 1900);
		_cpu.set16(DX, ((td.tm_mon + 1) << 8) | td.tm_mday);
		_cpu.setLow(AX, td.tm_wday);
		break;
	}
	case 0x2c: {
		TimeDate td;
		dateTime(td);
		_cpu.set16(CX, (td.tm_hour << 8) | td.tm_min);
		_cpu.set16(DX, (td.tm_sec << 8) | (uint8)(microseconds() / 10000 % 100));
		break;
	}
	case 0x2b:
	case 0x2d:
		_cpu.setLow(AX, 0);
		break;
	case 0x2e:
		break;
	case 0x2f:
		_cpu.s[ES] = _dtaSeg;
		_cpu.set16(BX, _dtaOff);
		break;
	case 0x30:
		_cpu.set16(AX, 0x0005);
		_cpu.set16(BX, 0);
		_cpu.set16(CX, 0);
		break;
	case 0x31:
		dosExit(al, true, dx);
		break;
	case 0x33:
		if (al == 0)
			_cpu.setLow(DX, 0);
		else if (al == 5)
			_cpu.setLow(DX, 3);
		else if (al == 6)
			_cpu.set16(BX, 5);
		break;
	case 0x34:
		_cpu.s[ES] = 0xf900;
		_cpu.set16(BX, 0x200);
		break;
	case 0x35:
		_cpu.set16(BX, READ_LE_UINT16(_ram + al * 4));
		_cpu.s[ES] = READ_LE_UINT16(_ram + al * 4 + 2);
		break;
	case 0x36:
		_cpu.set16(AX, 32);
		_cpu.set16(BX, 20000);
		_cpu.set16(CX, 512);
		_cpu.set16(DX, 30000);
		break;
	case 0x37:
		_cpu.setLow(DX, '/');
		_cpu.setLow(AX, 0);
		break;
	case 0x38:
		for (int i = 0; i < 34; i++)
			_cpu.wr8(dsdx + i, 0);
		_cpu.set16(BX, 1);
		break;
	case 0x39:
	case 0x3a:
		break;
	case 0x3b: {
		bool cd;
		const Common::String name = fileName(readString(_cpu.s[DS], dx), cd);
		_cwd[cd ? 1 : 0] = name.empty() ? (cd ? "" : "/HELL") : "/" + name;
		break;
	}
	case 0x3c:
	case 0x3d:
	case 0x5b:
	case 0x6c: {
		int h;
		if (ah == 0x6c) {
			const Common::String path = readString(_cpu.s[DS], _cpu.get16(SI));
			h = (dx & 2) ? dosOpen(path, true, 2) : dosOpen(path, false, bx & 3);
			if (h < 0 && (dx & 0x10))
				h = dosOpen(path, true, 2);
			_cpu.set16(CX, 1);
		} else {
			h = dosOpen(readString(_cpu.s[DS], dx), ah != 0x3d, al);
		}
		if (h < 0)
			dosError(-h);
		else
			_cpu.set16(AX, h);
		break;
	}
	case 0x3e:
		if (bx >= 5)
			dosClose(bx);
		break;
	case 0x3f:
		if (file->device) {
			_cpu.set16(AX, 0);
		} else {
			_cpu.set16(AX, dosRead(*file, dsdx, cx));
		}
		break;
	case 0x40:
		if (!file->device && !file->writable)
			dosError(5);
		else
			_cpu.set16(AX, dosWrite(*file, dsdx, cx));
		break;
	case 0x41: {
		bool cd;
		const Common::String name = fileName(readString(_cpu.s[DS], dx), cd);
		Common::ScopedPtr<Common::SeekableReadStream> in(openFile(readString(_cpu.s[DS], dx)));
		if (cd || !in) {
			dosError(cd ? 5 : 2);
			break;
		}
		in.reset();
		g_system->getSavefileManager()->removeSavefile(saveName(name));
		if (isGameFile(name, false))
			_deleted[name] = true;
		break;
	}
	case 0x42: {
		const uint32 off = ((uint32)cx << 16) | dx;
		const uint32 base = al == 0 ? 0 : al == 1 ? file->pos : fileSize(*file);
		file->pos = base + off;
		_cpu.set16(AX, (uint16)file->pos);
		_cpu.set16(DX, file->pos >> 16);
		break;
	}
	case 0x43: {
		const Common::String path = readString(_cpu.s[DS], dx);
		Common::ScopedPtr<Common::SeekableReadStream> in(openFile(path));
		bool cd;
		const Common::String name = fileName(path, cd);
		if (in) {
			if (al == 0)
				_cpu.set16(CX, 0x20);
		} else if (name.empty()) {
			_cpu.set16(CX, 0x10);
		} else {
			dosError(2);
		}
		break;
	}
	case 0x44:
		dosIoctl();
		break;
	case 0x45:
		file->refs++;
		_cpu.set16(AX, newHandle(file));
		break;
	case 0x46:
		if (cx < _handles.size() && cx != bx) {
			file->refs++;
			if (_handles[cx])
				dosClose(cx);
			_handles[cx] = file;
		}
		break;
	case 0x47: {
		const bool cd = (dx & 0xff) == 0 ? _onCd : (dx & 0xff) == 4;
		const Common::String &cwd = _cwd[cd ? 1 : 0];
		const uint32 a = Cpu::linear(_cpu.s[DS], _cpu.get16(SI));
		for (uint i = 1; i <= cwd.size(); i++)
			_cpu.wr8(a + i - 1, i == cwd.size() ? 0 : cwd[i] == '/' ? '\\' : cwd[i]);
		if (cwd.empty())
			_cpu.wr8(a, 0);
		break;
	}
	case 0x48: {
		uint16 largest;
		const uint16 seg = memAlloc(bx, largest);
		if (seg) {
			_cpu.set16(AX, seg);
		} else {
			_cpu.set16(BX, largest);
			dosError(8);
		}
		break;
	}
	case 0x49:
		if (!memFree(_cpu.s[ES]))
			dosError(9);
		break;
	case 0x4a: {
		uint16 largest = 0;
		if (!memResize(_cpu.s[ES], bx, largest)) {
			_cpu.set16(BX, largest);
			dosError(8);
		}
		break;
	}
	case 0x4b: {
		const uint32 block = Cpu::linear(_cpu.s[ES], bx);
		const Common::String path = readString(_cpu.s[DS], dx);
		if (al == 3) {
			Common::ScopedPtr<Common::SeekableReadStream> in(openFile(path));
			if (!in) {
				dosError(2);
				break;
			}
			const uint16 seg = _cpu.rd16(block), factor = _cpu.rd16(block + 2);
			Common::Array<byte> image;
			image.resize(in->size());
			in->read(&image[0], image.size());
			uint32 header = 0, size = image.size();
			const bool mz = size > 0x1c && image[0] == 'M' && image[1] == 'Z';
			if (mz) {
				header = READ_LE_UINT16(&image[8]) * 16;
				size = READ_LE_UINT16(&image[4]) * 512;
				if (READ_LE_UINT16(&image[2]))
					size -= 512 - READ_LE_UINT16(&image[2]);
				size = MIN<uint32>(size, image.size());
			}
			for (uint32 i = header; i < size; i++)
				_cpu.wr8(Cpu::linear(seg, 0) + i - header, image[i]);
			if (mz)
				for (uint16 i = 0; i < READ_LE_UINT16(&image[6]); i++) {
					const byte *e = &image[READ_LE_UINT16(&image[0x18]) + i * 4];
					const uint32 a = Cpu::linear(seg + READ_LE_UINT16(e + 2), READ_LE_UINT16(e));
					_cpu.wr16(a, _cpu.rd16(a) + factor);
				}
			if (_trace)
				debug("Hell: overlay %s at %04x", path.c_str(), seg);
			break;
		}
		if (al != 0) {
			dosError(1);
			break;
		}
		const uint32 t = Cpu::linear(_cpu.rd16(block + 4), _cpu.rd16(block + 2));
		Common::String tail;
		for (int i = 0; i < MIN<int>(_cpu.rd8(t), 126); i++)
			tail += (char)_cpu.rd8(t + 1 + i);
		uint16 env = _cpu.rd16(block);
		if (!env)
			env = _cpu.rd16(Cpu::linear(_psp, 0x2c));
		const uint16 error = dosExec(path, env, tail);
		if (error)
			dosError(error);
		break;
	}
	case 0x4c:
		dosExit(al, false, 0);
		break;
	case 0x4d:
		_cpu.set16(AX, _exitCode);
		_exitCode = 0;
		break;
	case 0x4e:
		find(true);
		break;
	case 0x4f:
		find(false);
		break;
	case 0x50:
		_psp = bx;
		break;
	case 0x51:
	case 0x62:
		_cpu.set16(BX, _psp);
		break;
	case 0x52:
		WRITE_LE_UINT16(_ram + 0xf9300 - 2, _firstMcb);
		_cpu.s[ES] = 0xf930;
		_cpu.set16(BX, 0);
		break;
	case 0x56: {
		Common::ScopedPtr<Common::SeekableReadStream> in(openFile(readString(_cpu.s[DS], dx)));
		bool cd, toCd;
		const Common::String from = fileName(readString(_cpu.s[DS], dx), cd);
		const Common::String to = fileName(readString(_cpu.s[ES], _cpu.get16(DI)), toCd);
		if (!in || cd || toCd) {
			dosError(2);
			break;
		}
		DosFile copy;
		copy.name = to;
		copy.dirty = true;
		copy.data.resize(in->size());
		if (!copy.data.empty())
			in->read(&copy.data[0], copy.data.size());
		in.reset();
		flushFile(copy);
		_deleted.erase(to);
		g_system->getSavefileManager()->removeSavefile(saveName(from));
		if (isGameFile(from, false))
			_deleted[from] = true;
		break;
	}
	case 0x57:
		if (al == 0) {
			_cpu.set16(CX, 0);
			_cpu.set16(DX, 0x1d4f);
		}
		break;
	case 0x58:
		if (al == 0 || al == 2)
			_cpu.set16(AX, 0);
		else if (al == 3)
			dosError(1);
		break;
	case 0x59:
		_cpu.set16(AX, 2);
		_cpu.set16(BX, 0x0803);
		_cpu.setHigh(CX, 1);
		break;
	case 0x66:
		_cpu.set16(BX, 437);
		_cpu.set16(DX, 437);
		break;
	case 0x67:
		break;
	case 0x68:
		flushFile(*file);
		break;
	default:
		if (_trace)
			debug("Hell: DOS function %04x", _cpu.get16(AX));
		dosError(1);
		break;
	}
	return true;
}

} // End of namespace Hell
