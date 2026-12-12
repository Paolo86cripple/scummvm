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
#include "common/events.h"
#include "common/file.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "engines/util.h"

#include "graphics/paletteman.h"

namespace TexMurphy {
namespace Host {

enum {
	kMemorySize = 0x4000000,
	kFrameBuffer = 0x3800000,
	kFrameBufferSize = 0x400000,
	kHeapStart = 0x600000,
	kLowStart = 0x20000,
	kLowEnd = 0x9f000,
	kEnvironment = 0x1000,
	kPsp = 0x1100,
	kRom = 0xf0000,
	kStubs = 0xf1000, ///< 32 bytes for each interrupt.
	kModeList = 0xf8000,
	kOemText = 0xf8100,
	kWindow = 0xa0000,
	kWindowSize = 0x10000,
	kCodeSelector = 0x168,
	kDataSelector = Dos::kFlat,
	kPspSelector = 0x178,
	kEnvironmentSelector = 0x180,
	kVideoBiosSize = 0x10000,

	// The calls of the code in the ROM; those below are interrupts.
	kEndOfMouse = 0x101,
	kTickCall = 0x108,
	kTickEnd = 0x109,
	kFirstHook = 0x200,

	kStackSize = 0x10000
};

static const VideoMode kModes[] = {
	{0x13, 320, 200, true},
	{0x100, 640, 400, false},
	{0x101, 640, 480, false},
	{0x103, 800, 600, false},
	{0x105, 1024, 768, false},
	{0, 0, 0, false}
};

Dos::Dos(OSystem *system, const Common::FSNode &folder, const Common::String &savePrefix, const char *root) : Files(folder, savePrefix, root), _system(system),
		_cpu(kMemorySize, this, kRom, true), _pc(_cpu), _listener(nullptr), _check(false), _hookAddress(0), _hookReturn(0), _low(kLowStart, kLowEnd), _high(kHeapStart, kFrameBuffer), _retry(false), _idle(false), _watchesBeam(false), _idleSince(0), _probeTime(10000), _nextProbe(0),
		_dta(kPsp + 0x80), _psp(kPsp >> 4), _pspSelector(kPspSelector), _drive(2), _exitCode(0), _dateOffset(0), _mode(nullptr), _linear(false), _bank(0), _pitch(0),
		_displayStart(0), _initialized(false), _lastPresent(0), _lastPoll(0), _realInput(true) {
	_handles.resize(5);
	for (uint i = 0; i < _handles.size(); i++)
		_handles[i] = nullptr;
	_descriptors.resize(0x2000);
	for (uint i = 0; i < _descriptors.size(); i++)
		_descriptors[i].used = false;
	static const struct {
		uint16 selector;
		uint32 base, limit;
		uint16 rights;
	} first[] = {
		{kCodeSelector, 0, 0xffffffff, 0xc0fa},
		{kDataSelector, 0, 0xffffffff, 0xc0f2},
		{kPspSelector, kPsp, 0xff, 0x40f2},
		{kEnvironmentSelector, kEnvironment, 0xff, 0x40f2}
	};
	for (int i = 0; i < ARRAYSIZE(first); i++) {
		Descriptor &d = _descriptors[first[i].selector >> 3];
		d.used = true;
		d.base = first[i].base;
		d.limit = first[i].limit;
		d.rights = first[i].rights;
	}
	// The code of the interrupts.
	for (int i = 0; i < 256; i++) {
		_vectors[i] = defaultVector(i);
		_realVectors[i] = 0xf1000000 | (i * 32);
		_cpu.write32(i * 4, _realVectors[i]);
		const uint32 a = kStubs + i * 32;
		_cpu.writeCall(a, i);
		_cpu.write8(a + 5, 0xcf);
	}
	// The timer calls another interrupt for the program.
	const uint32 t = kStubs + 8 * 32;
	_cpu.writeCall(t, kTickCall);
	_cpu.write16(t + 5, 0x1ccd);
	_cpu.writeCall(t + 7, kTickEnd);
	_cpu.write8(t + 12, 0xcf);
	_cpu.writeCall(kRom + 16, kEndOfMouse);
	memset(_exceptions, 0, sizeof(_exceptions));

	// The data of the BIOS.
	_cpu.write16(0x410, 0x4463);
	_cpu.write16(0x413, 639);
	_cpu.write16(0x41a, 0x1e);
	_cpu.write16(0x41c, 0x1e);
	_cpu.write8(0x449, 3);
	_cpu.write16(0x44a, 80);
	_cpu.write16(0x44c, 0x1000);
	_cpu.write16(0x463, 0x3d4);
	_cpu.write16(0x480, 0x1e);
	_cpu.write16(0x482, 0x3e);
	_cpu.write8(0x484, 24);
	_cpu.write16(0x485, 16);
	_cpu.write8(0x496, 0x10);
	TimeDate now;
	_system->getTimeAndDate(now);
	_cpu.write32(0x46c, (uint32)((now.tm_hour * 3600 + now.tm_min * 60 + now.tm_sec) * 1193182.0 / 65536));
	_cpu.write8(0xffffe, 0xfc);
	int n = 0;
	for (int i = 0; kModes[i].number; i++)
		if (kModes[i].number >= 0x100)
			_cpu.write16(kModeList + n++ * 2, kModes[i].number);
	_cpu.write16(kModeList + n * 2, 0xffff);
	Common::strcpy_s((char *)_cpu.pointer(kOemText, 32), 32, "S3 Incorporated. Trio64");
	memset(&_handler, 0, sizeof(_handler));
	_hidden = 1;
	resetMouse();
}

Dos::~Dos() {
	for (uint i = 0; i < _handles.size(); i++)
		delete _handles[i];
	for (uint i = 0; i < _searches.size(); i++)
		delete _searches[i];
}

Dos::Vector Dos::defaultVector(byte n) const {
	Vector v = {kCodeSelector, kStubs + n * 32u};
	return v;
}

// The memory.

uint32 Dos::Heap::allocate(uint32 size) {
	uint32 at = _start;
	for (uint i = 0; i <= _blocks.size(); i++) {
		const uint32 end = i < _blocks.size() ? _blocks[i].start : _end;
		if (end - at >= size) {
			Block b = {at, size};
			_blocks.insert_at(i, b);
			return at;
		}
		if (i < _blocks.size())
			at = _blocks[i].start + _blocks[i].size;
	}
	return 0;
}

bool Dos::Heap::release(uint32 address) {
	for (uint i = 0; i < _blocks.size(); i++) {
		if (_blocks[i].start == address) {
			_blocks.remove_at(i);
			return true;
		}
	}
	return false;
}

bool Dos::Heap::resize(uint32 address, uint32 size) {
	for (uint i = 0; i < _blocks.size(); i++) {
		if (_blocks[i].start == address) {
			const uint32 end = i + 1 < _blocks.size() ? _blocks[i + 1].start : _end;
			if (end - address < size)
				return false;
			_blocks[i].size = size;
			return true;
		}
	}
	return false;
}

uint32 Dos::Heap::sizeOf(uint32 address) const {
	for (uint i = 0; i < _blocks.size(); i++)
		if (_blocks[i].start == address)
			return _blocks[i].size;
	return 0;
}

uint32 Dos::Heap::largest() const {
	uint32 at = _start, best = 0;
	for (uint i = 0; i <= _blocks.size(); i++) {
		const uint32 end = i < _blocks.size() ? _blocks[i].start : _end;
		best = MAX(best, end - at);
		if (i < _blocks.size())
			at = _blocks[i].start + _blocks[i].size;
	}
	return best;
}

bool Dos::selector(uint16 selector, uint32 &base) {
	const Descriptor *d = descriptor(selector);
	if (!d)
		return false;
	base = d->base;
	return true;
}

bool Dos::segment(uint16 selector, uint32 &limit, uint32 &rights) {
	const Descriptor *d = descriptor(selector);
	if (!d)
		return false;
	limit = d->limit;
	rights = d->rights << 8;
	return true;
}

Dos::Descriptor *Dos::descriptor(uint16 selector) {
	Descriptor &d = _descriptors[selector >> 3];
	return d.used ? &d : nullptr;
}

uint16 Dos::newDescriptors(int n) {
	for (uint i = 0x31; i + n <= _descriptors.size(); i++) {
		int k = 0;
		while (k < n && !_descriptors[i + k].used)
			k++;
		if (k < n)
			continue;
		for (k = 0; k < n; k++) {
			Descriptor &d = _descriptors[i + k];
			d.used = true;
			d.base = d.limit = 0;
			d.rights = 0x40f2;
		}
		return i << 3;
	}
	error("No more descriptors");
}

uint16 Dos::descriptorFor(uint32 base, uint32 limit, uint16 rights) {
	const uint16 s = newDescriptors(1);
	Descriptor *d = descriptor(s);
	d->base = base;
	d->limit = limit;
	d->rights = rights;
	return s;
}

uint32 Dos::address(const Regs &r, uint16 segment, uint32 offset) {
	if (r.real)
		return (segment << 4) + (offset & 0xffff);
	const Descriptor *d = descriptor(segment);
	if (!d)
		error("Selector %04x", segment);
	return d->base + offset;
}

Common::String Dos::text(uint32 address, char end) {
	Common::String s;
	while (s.size() < 4096) {
		const char c = (char)_cpu.read8(address++);
		if (c == end)
			break;
		s += c;
	}
	return s;
}

// The program.

bool Dos::load(const Common::String &name) {
	Common::SeekableReadStream *s = openStream(name);
	if (!s)
		return false;
	Common::Array<byte> f;
	f.resize(s->size());
	s->read(f.data(), f.size());
	delete s;
	// After the extender comes the program, with its own header for DOS.
	uint32 le = 0, base = 0;
	for (uint32 i = 0; i + 64 < f.size() && !le; i++) {
		if (f[i] != 'M' || f[i + 1] != 'Z')
			continue;
		const uint32 at = READ_LE_UINT32(&f[i + 0x3c]);
		if (at < f.size() - i - 0xb0 && !memcmp(&f[i + at], "LE\0\0", 4)) {
			le = i + at;
			base = i;
		}
	}
	if (!le)
		return false;
	const byte *h = &f[le];
	const uint32 pages = READ_LE_UINT32(h + 0x14), pageSize = READ_LE_UINT32(h + 0x28), lastPage = READ_LE_UINT32(h + 0x2c);
	const byte *objects = h + READ_LE_UINT32(h + 0x40), *fixupPages = h + READ_LE_UINT32(h + 0x68), *fixups = h + READ_LE_UINT32(h + 0x6c);
	const uint32 count = READ_LE_UINT32(h + 0x44), data = base + READ_LE_UINT32(h + 0x80);
	Common::Array<uint32> bases, selectors;
	uint32 top = 0;
	for (uint32 i = 0; i < count; i++) {
		const byte *o = objects + i * 24;
		const uint32 size = READ_LE_UINT32(o), flags = READ_LE_UINT32(o + 8), first = READ_LE_UINT32(o + 12), n = READ_LE_UINT32(o + 16);
		const uint32 at = READ_LE_UINT32(o + 4) + kProgram;
		bases.push_back(at);
		top = MAX(top, at + size);
		if (!(flags & 0x2000))
			selectors.push_back(descriptorFor(at, size - 1, flags & 4 ? 0x00fa : 0x00f2));
		else
			selectors.push_back(flags & 4 ? (uint32)kCodeSelector : (uint32)kDataSelector);
		debug(1, "object %d: %x bytes at %x flags %x", i + 1, size, at, flags);
		for (uint32 k = 0; k < n; k++) {
			const uint32 page = first - 1 + k, length = page == pages - 1 ? lastPage : pageSize;
			memcpy(_cpu.pointer(at + k * pageSize, length), &f[data + page * pageSize], length);
		}
	}
	if (top > kHeapStart)
		error("The program is too large");
	for (uint32 i = 0; i < count; i++) {
		const byte *o = objects + i * 24;
		const uint32 first = READ_LE_UINT32(o + 12), n = READ_LE_UINT32(o + 16);
		for (uint32 k = 0; k < n; k++) {
			const byte *p = fixups + READ_LE_UINT32(fixupPages + (first - 1 + k) * 4);
			const byte *end = fixups + READ_LE_UINT32(fixupPages + (first + k) * 4);
			const uint32 page = bases[i] + k * pageSize;
			while (p < end) {
				const byte type = *p++, flags = *p++;
				uint32 sources = 1;
				const byte *list = p;
				if (type & 0x20) {
					sources = *p++;
				} else {
					p += 2;
				}
				if (flags & 3)
					error("LE fixup %02x %02x", type, flags);
				uint32 object = *p++;
				if (flags & 0x40)
					object |= *p++ << 8;
				uint32 target = 0;
				if ((type & 15) != 2) {
					target = flags & 0x10 ? READ_LE_UINT32(p) : READ_LE_UINT16(p);
					p += flags & 0x10 ? 4 : 2;
				}
				if (type & 0x20) {
					list = p;
					p += sources * 2;
				}
				const uint32 linear = bases[object - 1] + target;
				// A flat object has its linear address as the offset.
				const uint32 offset = selectors[object - 1] == kCodeSelector || selectors[object - 1] == kDataSelector ? linear : target;
				for (uint32 q = 0; q < sources; q++) {
					const uint32 at = page + (int16)READ_LE_UINT16(list + q * 2);
					switch (type & 15) {
					case 2:
						_cpu.write16(at, (uint16)selectors[object - 1]);
						break;
					case 3:
						_cpu.write16(at, (uint16)offset);
						_cpu.write16(at + 2, (uint16)selectors[object - 1]);
						break;
					case 5:
						_cpu.write16(at, (uint16)offset);
						break;
					case 6:
						_cpu.write32(at, offset);
						_cpu.write16(at + 4, (uint16)selectors[object - 1]);
						break;
					case 7:
						_cpu.write32(at, offset);
						break;
					case 8:
						_cpu.write32(at, offset - (at + 4));
						break;
					default:
						error("LE fixup %02x", type);
					}
				}
			}
		}
	}

	// The environment and the start of the program.
	Common::String path = "C:\\" + _root + "\\" + name;
	path.toUppercase();
	byte *e = _cpu.pointer(kEnvironment, 256);
	const Common::String blaster = "BLASTER=A220 I5 D1 H5 P330 T6";
	memcpy(e, blaster.c_str(), blaster.size() + 1);
	e += blaster.size() + 1;
	*e++ = 0;
	WRITE_LE_UINT16(e, 1);
	memcpy(e + 2, path.c_str(), path.size() + 1);
	_cpu.write16(kPsp, 0x20cd);
	_cpu.write16(kPsp + 2, 0xa000);
	_cpu.write16(kPsp + 0x2c, kEnvironmentSelector);
	_cpu.write32(kPsp + 0x5c, kFrameBuffer);
	_cpu.write8(kPsp + 0x81, 13);

	_cpu.setSelector(CPU::kES, kPspSelector);
	_cpu.setSelector(CPU::kCS, kCodeSelector);
	for (int i = CPU::kSS; i <= CPU::kDS; i++)
		_cpu.setSelector(i, kDataSelector);
	_cpu._r[CPU::kESP] = bases[READ_LE_UINT32(h + 0x20) - 1] + READ_LE_UINT32(h + 0x24);
	_cpu._eip = bases[READ_LE_UINT32(h + 0x18) - 1] + READ_LE_UINT32(h + 0x1c);
	return true;
}

void Dos::run() {
	_cpu.callFunction(_cpu._eip);
}

void Dos::replace(uint32 address, const char *name, DosFunction function) {
	Hook h;
	h.address = address + kProgram;
	h.name = name;
	h.function = function;
	h.calls = h.checks = h.differences = 0;
	memcpy(h.original, _cpu.pointer(h.address, 5), 5);
	_cpu.writeCall(h.address, kFirstHook + _hooks.size());
	_hookAt[address] = _hooks.size();
	_hooks.push_back(h);
}

void Dos::callOriginal(uint32 address) {
	const uint n = _hookAt[address];
	const Hook h = _hooks[n];
	memcpy(_cpu.pointer(h.address, 5), h.original, 5);
	_cpu.callFunction(h.address);
	_cpu.writeCall(h.address, kFirstHook + n);
}

void Dos::check(uint n) {
	const bool on = _cpu.interruptsOn();
	_cpu.setInterrupts(false);
	byte *memory = _cpu.pointer(0, kMemorySize);
	int pitch;
	screen(pitch);
	Common::Array<byte> before(memory, kMemorySize);
	const uint32 bank = _bank;
	uint32 r[8], result[8];
	memcpy(r, _cpu._r, sizeof(r));
	_hooks[n].function(*this);
	screen(pitch);
	Common::Array<byte> after(memory, kMemorySize);
	const uint32 bankAfter = _bank;
	memcpy(result, _cpu._r, sizeof(r));
	memcpy(memory, before.data(), kMemorySize);
	_bank = bank;
	memcpy(_cpu._r, r, sizeof(r));
	callOriginal(_hooks[n].address - kProgram);
	screen(pitch);
	_cpu.setInterrupts(on);
	Hook &h = _hooks[n];
	h.checks++;
	Common::String what;
	if (bankAfter != _bank)
		what += Common::String::format(" bank %u %u", bankAfter, _bank);
	for (int i = 0; i < 8; i++) {
		if (result[i] != _cpu._r[i])
			what += Common::String::format(" r%d %08x %08x", i, result[i], _cpu._r[i]);
	}
	// Below the stack pointer is what the functions have pushed.
	const uint32 stack = r[CPU::kESP] + _cpu.base(CPU::kSS);
	int count = 0;
	for (uint32 a = 0; a < kMemorySize; a += 0x1000) {
		if (!memcmp(memory + a, &after[a], 0x1000))
			continue;
		for (uint32 i = a; i < a + 0x1000; i++) {
			if (memory[i] != after[i] && i - (stack - 0x1000) >= 0x1000 && count++ < 8)
				what += Common::String::format(" %x: %02x %02x", i, after[i], memory[i]);
		}
	}
	if (!what.empty()) {
		h.differences++;
		if (h.differences <= 10)
			debug("check %s %u: %d bytes,%s", h.name, h.checks, count, what.c_str());
	}
	if (h.checks % 100 == 1)
		debug("check %s: %u, %u differ", h.name, h.checks, h.differences);
}

void Dos::hostCall(uint32 id) {
	if (id >= kFirstHook) {
		if (id - kFirstHook >= _hooks.size())
			error("Bad call %x, %s", id, _cpu.describe().c_str());
		// The function sees the arguments on top of the stack.
		const uint32 back = _cpu.pop() + _cpu.base(CPU::kCS);
		Hook &h = _hooks[id - kFirstHook];
		h.calls++;
		_hookReturn = back;
		_hookAddress = h.address - kProgram;
		if (_check && (h.calls < 50 || h.calls % 61 == 0))
			check(id - kFirstHook);
		else
			_hooks[id - kFirstHook].function(*this);
		_cpu._eip = back;
		return;
	}
	switch (id) {
	case kTickCall:
		_cpu.write32(0x46c, _cpu.read32(0x46c) + 1);
		return;
	case kTickEnd:
		_pc.endOfInterrupt(0);
		return;
	case kEndOfMouse:
		_cpu.popAll();
		_cpu._eip = _cpu.pop();
		_cpu.setSelector(CPU::kCS, (uint16)_cpu.pop());
		_cpu.setFlags(_cpu.pop());
		return;
	case 9:
		keyInterrupt();
		_pc.endOfInterrupt(1);
		return;
	default:
		break;
	}
	if (id >= 256)
		error("Bad call %x, %s", id, _cpu.describe().c_str());
	if ((id >= 0x0a && id < 0x10) || (id >= 0x70 && id < 0x78)) {
		_pc.endOfInterrupt(id < 0x10 ? id - 8 : id - 0x68);
		return;
	}
	// The results in the flags are for the program, behind the return address.
	const uint32 f = _cpu._r[CPU::kESP] + _cpu.base(CPU::kSS) + 8;
	_cpu.setFlags((_cpu.flags() & ~0x41) | (_cpu.read32(f) & 0x41) | (_cpu.flags() & 0x200));
	Regs r;
	r.real = false;
	interruptRegs(r);
	service((byte)id, r);
	if (_retry) {
		retry();
		return;
	}
	applyRegs(r);
	_cpu.write32(f, (_cpu.read32(f) & ~0x41) | (_cpu.flags() & 0x41));
}

void Dos::interruptRegs(Regs &r) {
	r.a = _cpu._r[CPU::kEAX];
	r.b = _cpu._r[CPU::kEBX];
	r.c = _cpu._r[CPU::kECX];
	r.d = _cpu._r[CPU::kEDX];
	r.si = _cpu._r[CPU::kESI];
	r.di = _cpu._r[CPU::kEDI];
	r.bp = _cpu._r[CPU::kEBP];
	r.ds = _cpu.selector(CPU::kDS);
	r.es = _cpu.selector(CPU::kES);
	r.fs = _cpu.selector(CPU::kFS);
	r.gs = _cpu.selector(CPU::kGS);
	r.carry = _cpu._cf;
	r.zero = r.zeroChanged = false;
}

void Dos::applyRegs(const Regs &r) {
	_cpu._r[CPU::kEAX] = r.a;
	_cpu._r[CPU::kEBX] = r.b;
	_cpu._r[CPU::kECX] = r.c;
	_cpu._r[CPU::kEDX] = r.d;
	_cpu._r[CPU::kESI] = r.si;
	_cpu._r[CPU::kEDI] = r.di;
	_cpu._r[CPU::kEBP] = r.bp;
	if (r.ds != _cpu.selector(CPU::kDS))
		_cpu.setSelector(CPU::kDS, r.ds);
	if (r.es != _cpu.selector(CPU::kES))
		_cpu.setSelector(CPU::kES, r.es);
	if (r.fs != _cpu.selector(CPU::kFS))
		_cpu.setSelector(CPU::kFS, r.fs);
	if (r.gs != _cpu.selector(CPU::kGS))
		_cpu.setSelector(CPU::kGS, r.gs);
	_cpu._cf = r.carry;
	if (r.zeroChanged)
		_cpu.setZero(r.zero);
}

bool Dos::interrupt(byte n) {
	const Vector &v = _vectors[n];
	const Vector d = defaultVector(n);
	if (v.selector != d.selector || v.offset != d.offset || n == 8 || n == 9) {
		_cpu.enterInterrupt(v.selector, v.offset);
		return true;
	}
	Regs r;
	r.real = false;
	interruptRegs(r);
	service(n, r);
	if (_retry) {
		retry();
		return true;
	}
	applyRegs(r);
	return true;
}

void Dos::retry() {
	_retry = false;
	_cpu._eip = _cpu.start();
	_cpu.setInterrupts(true);
	_cpu.pauseSoon(0);
	if (_realInput)
		_system->delayMillis(1);
}

void Dos::unknown(byte n, const Regs &r) {
	error("Interrupt %02x is not known: EAX %08x EBX %08x ECX %08x EDX %08x ESI %08x EDI %08x DS %04x ES %04x%s at %08x", n, r.a, r.b, r.c, r.d, r.si, r.di, r.ds, r.es,
		r.real ? " (real mode)" : "", _cpu.start());
}

void Dos::service(byte n, Regs &r) {
	// What only looks.
	if (!((n == 0x16 && ((r.ah() & 0xf) == 1 || (r.ah() & 0xf) == 2)) || (n == 0x33 && r.ax() == 3) || (n == 0x21 && r.ah() == 0x0b) || n == 0x1a || n == 0x1c))
		_cpu.failProbe();
	if (n != 0x21 || (r.ah() != 0x3f && r.ah() != 0x42))
		debug(n == 0x16 || n == 0x33 || n == 0x1c ? 6 : 4, "int %02x%s a %08x b %08x c %08x d %08x si %08x di %08x ds %04x es %04x at %08x", n, r.real ? "r" : "", r.a, r.b, r.c, r.d, r.si, r.di, r.ds, r.es, _cpu.start());
	switch (n) {
	case 0x10:
		video(r);
		break;
	case 0x11:
		r.ax(_cpu.read16(0x410));
		break;
	case 0x12:
		r.ax(_cpu.read16(0x413));
		break;
	case 0x15:
		// There is nothing that this could do.
		if (r.ah() != 0x4f && r.ah() != 0xc0 && r.ah() != 0x88)
			unknown(n, r);
		r.ah(0x86);
		r.carry = true;
		break;
	case 0x16:
		keyboard(r);
		break;
	case 0x1a:
		if (r.ah() == 0) {
			const uint32 t = _cpu.read32(0x46c);
			r.ax(0);
			r.cx(t >> 16);
			r.dx((uint16)t);
		} else {
			unknown(n, r);
		}
		break;
	case 0x1b:
	case 0x1c:
	case 0x23:
		break;
	case 0x21:
		dos(r);
		break;
	case 0x2f:
		multiplex(r);
		break;
	case 0x31:
		dpmi(r);
		break;
	case 0x33:
		mouseService(r);
		break;
	case 0x4b:
		// No service for DMA.
		r.carry = true;
		break;
	default:
		unknown(n, r);
	}
}

// DPMI.

void Dos::dpmi(Regs &r) {
	r.carry = false;
	Descriptor *d = nullptr;
	const uint16 f = r.ax();
	if ((f >= 6 && f <= 0xc) || f == 1) {
		d = descriptor(r.bx());
		if (!d) {
			r.carry = true;
			r.ax(0x8022);
			return;
		}
	}
	switch (f) {
	case 0:
		r.ax(newDescriptors(r.cx()));
		break;
	case 1:
		d->used = false;
		break;
	case 2: {
		const uint32 base = r.bx() << 4;
		uint i;
		for (i = 0x31; i < _descriptors.size(); i++)
			if (_descriptors[i].used && _descriptors[i].base == base && _descriptors[i].limit == 0xffff && _descriptors[i].rights == 0x00f3)
				break;
		r.ax(i < _descriptors.size() ? i << 3 : descriptorFor(base, 0xffff, 0x00f3));
		break;
	}
	case 3:
		r.ax(8);
		break;
	case 6:
		r.cx(d->base >> 16);
		r.dx((uint16)d->base);
		break;
	case 7:
		d->base = (r.cx() << 16) | r.dx();
		_cpu.updateBases();
		break;
	case 8:
		d->limit = (r.cx() << 16) | r.dx();
		break;
	case 9:
		d->rights = r.cx();
		break;
	case 0xa: {
		const uint16 s = descriptorFor(d->base, d->limit, 0x40f2);
		r.ax(s);
		break;
	}
	case 0x100: {
		const uint32 a = _low.allocate(r.bx() << 4);
		if (!a) {
			r.carry = true;
			r.ax(8);
			r.bx(_low.largest() >> 4);
			break;
		}
		r.ax(a >> 4);
		r.dx(descriptorFor(a, (r.bx() << 4) - 1));
		break;
	}
	case 0x101: {
		Descriptor *q = descriptor(r.dx());
		if (!q || !_low.release(q->base)) {
			r.carry = true;
			r.ax(9);
			break;
		}
		q->used = false;
		break;
	}
	case 0x200:
		r.cx(_realVectors[r.bl()] >> 16);
		r.dx((uint16)_realVectors[r.bl()]);
		break;
	case 0x201:
		_realVectors[r.bl()] = (r.cx() << 16) | r.dx();
		_cpu.write32(r.bl() * 4, _realVectors[r.bl()]);
		break;
	case 0x202:
		r.cx(_exceptions[r.bl() & 31].selector);
		r.d = _exceptions[r.bl() & 31].offset;
		break;
	case 0x203:
		_exceptions[r.bl() & 31].selector = r.cx();
		_exceptions[r.bl() & 31].offset = r.d;
		break;
	case 0x204:
		r.cx(_vectors[r.bl()].selector);
		r.d = _vectors[r.bl()].offset;
		break;
	case 0x205:
		debug(1, "vector %02x = %04x:%08x", r.bl(), r.cx(), r.d);
		_vectors[r.bl()].selector = r.cx();
		_vectors[r.bl()].offset = r.d;
		break;
	case 0x300:
		simulate(r);
		break;
	case 0x400:
		r.ax(0x005a);
		r.bx(5);
		r.cx(4);
		r.dx(0x0870);
		break;
	case 0x500: {
		const uint32 a = address(r, r.es, r.di), n = _high.largest();
		for (int i = 0; i < 12; i++)
			_cpu.write32(a + i * 4, 0xffffffff);
		_cpu.write32(a, n);
		_cpu.write32(a + 4, n >> 12);
		_cpu.write32(a + 8, n >> 12);
		_cpu.write32(a + 12, n >> 12);
		_cpu.write32(a + 16, n >> 12);
		_cpu.write32(a + 20, n >> 12);
		_cpu.write32(a + 24, (kFrameBuffer - kHeapStart) >> 12);
		break;
	}
	case 0x501: {
		const uint32 n = (((r.bx() << 16) | r.cx()) + 0xfff) & ~0xfff;
		const uint32 a = n ? _high.allocate(n) : 0;
		debug(3, "DPMI memory: %x bytes at %x", n, a);
		if (!a) {
			warning("DPMI memory: no %x bytes, largest %x", n, _high.largest());
			r.carry = true;
			r.ax(0x8012);
			break;
		}
		r.bx(a >> 16);
		r.cx((uint16)a);
		r.si = (r.si & 0xffff0000) | (a >> 16);
		r.di = (r.di & 0xffff0000) | (a & 0xffff);
		break;
	}
	case 0x502:
		if (!_high.release((r.si << 16) | (r.di & 0xffff))) {
			r.carry = true;
			r.ax(0x8023);
		}
		break;
	case 0x600:
	case 0x601:
	case 0x602:
	case 0x603:
		break;
	case 0x604:
		r.bx(0);
		r.cx(0x1000);
		break;
	case 0x800: {
		const uint32 a = (r.bx() << 16) | r.cx();
		if (a >= 0x100000 && (a < kFrameBuffer || a >= kFrameBuffer + kFrameBufferSize))
			unknown(0x31, r);
		break;
	}
	case 0x801:
		break;
	case 0x900:
		r.al(_cpu.interruptsOn());
		_cpu.setInterrupts(false);
		break;
	case 0x901:
		r.al(_cpu.interruptsOn());
		_cpu.setInterrupts(true);
		break;
	case 0x902:
		r.al(_cpu.interruptsOn());
		break;
	default:
		unknown(0x31, r);
	}
}

/** An interrupt of real mode, with the registers in memory. */
void Dos::simulate(Regs &r) {
	const uint32 a = address(r, r.es, r.di);
	Regs q;
	q.real = true;
	q.di = _cpu.read32(a);
	q.si = _cpu.read32(a + 4);
	q.bp = _cpu.read32(a + 8);
	q.b = _cpu.read32(a + 16);
	q.d = _cpu.read32(a + 20);
	q.c = _cpu.read32(a + 24);
	q.a = _cpu.read32(a + 28);
	const uint16 flags = _cpu.read16(a + 32);
	q.es = _cpu.read16(a + 34);
	q.ds = _cpu.read16(a + 36);
	q.fs = _cpu.read16(a + 38);
	q.gs = _cpu.read16(a + 40);
	q.carry = flags & 1;
	q.zero = q.zeroChanged = false;
	service(r.bl(), q);
	if (_retry)
		return;
	_cpu.write32(a, q.di);
	_cpu.write32(a + 4, q.si);
	_cpu.write32(a + 8, q.bp);
	_cpu.write32(a + 16, q.b);
	_cpu.write32(a + 20, q.d);
	_cpu.write32(a + 24, q.c);
	_cpu.write32(a + 28, q.a);
	uint16 f = (flags & ~1) | (q.carry ? 1 : 0);
	if (q.zeroChanged)
		f = (f & ~0x40) | (q.zero ? 0x40 : 0);
	_cpu.write16(a + 32, f);
	_cpu.write16(a + 34, q.es);
	_cpu.write16(a + 36, q.ds);
	_cpu.write16(a + 38, q.fs);
	_cpu.write16(a + 40, q.gs);
	r.carry = false;
}

void Dos::multiplex(Regs &r) {
	switch (r.ax()) {
	case 0x1600: // Windows
		r.al(0);
		break;
	case 0x4680:
		break;
	case 0x1500: // MSCDEX
		r.bx(6);
		r.cx(3);
		break;
	case 0x150b:
		r.ax(r.cx() >= 3 && r.cx() < 9 ? 0xffff : 0);
		r.bx(0xadad);
		break;
	case 0x150c:
		r.bx(0x0217);
		break;
	case 0x150d: {
		const uint32 a = address(r, r.es, r.b);
		for (int i = 0; i < 6; i++)
			_cpu.write8(a + i, 3 + i);
		break;
	}
	default:
		unknown(0x2f, r);
	}
}

// Graphics.

void Dos::setMode(const VideoMode *m, bool clear) {
	_mode = m;
	_linear = false;
	_bank = 0;
	_displayStart = 0;
	_pitch = m ? m->w : 0;
	if (clear)
		memset(_cpu.pointer(kFrameBuffer, kFrameBufferSize), 0, kFrameBufferSize);
	memset(_cpu.pointer(kWindow, kWindowSize), 0, kWindowSize);
	if (m && !clear)
		memcpy(_cpu.pointer(kWindow, kWindowSize), _cpu.pointer(kFrameBuffer, kWindowSize), kWindowSize);
	_pc._sequencer[4] = 0x0e;
	_pc._sequencer[2] = 0x0f;
	if (m) {
		debug(1, "mode %x: %dx%d", m->number, m->w, m->h);
		initGraphics(m->w, m->h);
		_initialized = true;
		_shown.clear();
		_pc._paletteChanged = true;
	}
}

void Dos::setBank(uint32 bank) {
	if (!_mode || _mode->linear || bank == _bank)
		return;
	byte *window = _cpu.pointer(kWindow, kWindowSize), *memory = _cpu.pointer(kFrameBuffer, kFrameBufferSize);
	memcpy(memory + _bank * kWindowSize, window, kWindowSize);
	memcpy(window, memory + bank * kWindowSize, kWindowSize);
	_bank = bank;
}

void Dos::video(Regs &r) {
	switch (r.ah()) {
	case 0: {
		const byte m = r.al() & 0x7f;
		_cpu.write8(0x449, m);
		if (m == 0x13) {
			setMode(&kModes[0], !(r.al() & 0x80));
		} else if (m == 3 || m == 2) {
			setMode(nullptr, true);
		} else {
			unknown(0x10, r);
		}
		break;
	}
	case 1:
	case 2:
	case 5:
	case 6:
	case 7:
		// The text is not shown.
		break;
	case 3:
		r.cx(0x0607);
		r.dx(0);
		break;
	case 8:
		r.ax(0x0720);
		break;
	case 9:
	case 0xe:
		print(Common::String((char)r.al()));
		break;
	case 0xf:
		r.al(_cpu.read8(0x449));
		r.ah(80);
		r.bh(0);
		break;
	case 0x10:
		switch (r.al()) {
		case 0x10: {
			byte *p = _pc._palette + r.bl() * 3;
			p[0] = r.dh() & 63;
			p[1] = r.ch() & 63;
			p[2] = r.cl() & 63;
			_pc._paletteChanged = true;
			break;
		}
		case 0x12:
			for (uint i = 0; i < r.cx() * 3u; i++)
				_pc._palette[(r.bx() * 3 + i) % 768] = _cpu.read8(address(r, r.es, r.d) + i) & 63;
			_pc._paletteChanged = true;
			break;
		case 0x17:
			for (uint i = 0; i < r.cx() * 3u; i++)
				_cpu.write8(address(r, r.es, r.d) + i, _pc._palette[(r.bx() * 3 + i) % 768]);
			break;
		default:
			unknown(0x10, r);
		}
		break;
	case 0x12:
		if (r.bl() == 0x10)
			r.bx(0x0003);
		else
			unknown(0x10, r);
		break;
	case 0x1a:
		r.al(0x1a);
		r.bx(8);
		break;
	case 0x4f:
		vesa(r);
		break;
	default:
		unknown(0x10, r);
	}
}

void Dos::vesa(Regs &r) {
	uint16 result = 0x4f;
	switch (r.al()) {
	case 0: {
		const uint32 a = address(r, r.es, r.di);
		const bool two = _cpu.read32(a) == MKTAG('2', 'E', 'B', 'V');
		memset(_cpu.pointer(a, two ? 512 : 256), 0, two ? 512 : 256);
		memcpy(_cpu.pointer(a, 4), "VESA", 4);
		_cpu.write16(a + 4, 0x200);
		_cpu.write32(a + 6, (uint32)kOemText >> 4 << 16);
		_cpu.write32(a + 10, 0);
		_cpu.write32(a + 14, (uint32)kModeList >> 4 << 16);
		_cpu.write16(a + 18, kFrameBufferSize >> 16);
		break;
	}
	case 1: {
		const VideoMode *m = kModes;
		while (m->number && (m->number != (r.cx() & 0x1ff) || m->linear))
			m++;
		if (!m->number) {
			result = 0x14f;
			break;
		}
		const uint32 a = address(r, r.es, r.di);
		memset(_cpu.pointer(a, 256), 0, 256);
		_cpu.write16(a, 0x9b);
		_cpu.write8(a + 2, 7);
		_cpu.write16(a + 4, 64);
		_cpu.write16(a + 6, 64);
		_cpu.write16(a + 8, 0xa000);
		_cpu.write16(a + 10, 0xa000);
		_cpu.write16(a + 16, m->w);
		_cpu.write16(a + 18, m->w);
		_cpu.write16(a + 20, m->h);
		_cpu.write8(a + 22, 8);
		_cpu.write8(a + 23, 16);
		_cpu.write8(a + 24, 1);
		_cpu.write8(a + 25, 8);
		_cpu.write8(a + 26, 1);
		_cpu.write8(a + 27, 4);
		_cpu.write8(a + 29, (byte)(kFrameBufferSize / (m->w * m->h) - 1));
		_cpu.write8(a + 30, 1);
		_cpu.write32(a + 40, kFrameBuffer);
		break;
	}
	case 2: {
		const uint16 n = r.bx() & 0x1ff;
		if (n == 3 || n == 0x13) {
			_cpu.write8(0x449, (byte)n);
			setMode(n == 3 ? nullptr : &kModes[0], !(r.b & 0x8000));
			break;
		}
		const VideoMode *m = kModes;
		while (m->number && (m->number != n || m->linear))
			m++;
		if (!m->number) {
			result = 0x14f;
			break;
		}
		setMode(m, !(r.b & 0x8000));
		_linear = (r.b & 0x4000) != 0;
		break;
	}
	case 3:
		r.bx(_mode ? _mode->number : 3);
		break;
	case 5:
		if (r.bl()) {
			result = 0x14f;
			break;
		}
		if (r.bh())
			r.dx(_bank);
		else if ((r.dx() + 1) * kWindowSize <= kFrameBufferSize)
			setBank(r.dx());
		else // Pandora does this after a choice of the story: it clears 640 lines.
			result = 0x14f;
		break;
	case 6:
		if (!_mode) {
			result = 0x14f;
			break;
		}
		if (r.bl() == 0)
			_pitch = MAX<uint16>(1, r.cx());
		else if (r.bl() != 1)
			unknown(0x10, r);
		r.bx(_pitch);
		r.cx(_pitch);
		r.dx(kFrameBufferSize / _pitch);
		break;
	case 7:
		if ((r.bl() & 0x7f) == 0) {
			_displayStart = r.dx() * _pitch + r.cx();
		} else if (r.bl() == 1) {
			r.bh(0);
			r.cx(_displayStart % _pitch);
			r.dx(_displayStart / _pitch);
		} else {
			unknown(0x10, r);
		}
		break;
	case 8:
		r.bh(6);
		break;
	default:
		result = 0x100 | 0x4f;
		debug(1, "VESA function %02x is not there", r.al());
	}
	r.ax(result);
}

const byte *Dos::screen(int &pitch) {
	if (!_mode)
		return nullptr;
	pitch = _pitch;
	if (_mode->linear) {
		if (!(_pc._sequencer[4] & 8))
			error("A mode of the screen with planes");
		return _cpu.pointer(kWindow, 64000);
	}
	if (!_linear)
		memcpy(_cpu.pointer(kFrameBuffer + _bank * kWindowSize, kWindowSize), _cpu.pointer(kWindow, kWindowSize), kWindowSize);
	return _cpu.pointer(kFrameBuffer + _displayStart, _pitch * _mode->h);
}

void Dos::palette(byte *rgb) const {
	for (int i = 0; i < 768; i++)
		rgb[i] = (_pc._palette[i] << 2) | (_pc._palette[i] >> 4);
}

void Dos::present() {
	_lastPresent = _system->getMillis();
	int pitch = 0;
	const byte *s = screen(pitch);
	if (!s)
		return;
	if (_pc._paletteChanged) {
		byte rgb[768];
		palette(rgb);
		_system->getPaletteManager()->setPalette(rgb, 0, 256);
		_pc._paletteChanged = false;
	}
	_system->copyRectToScreen(s, pitch, 0, 0, _mode->w, _mode->h);
	_system->updateScreen();
}

// Time passes.

bool Dos::readPort(uint16 port, int size, uint32 &v) {
	if (_cpu.isProbing()) {
		if (port == 0x3da)
			_watchesBeam = true;
		else if (port != 0x21 && port != 0xa1)
			_cpu.failProbe();
	}
	return _pc.read(port, size, v);
}

bool Dos::writePort(uint16 port, int size, uint32 v) {
	_cpu.failProbe();
	return _pc.write(port, size, v);
}

void Dos::halt() {
	if (_pc.usesRealTime()) {
		_idle = true;
		_watchesBeam = false;
		_idleSince = _system->getMillis();
	}
}

void Dos::rest() {
	// Interrupts and input wake the program up; from time to time it is looked at again.
	if (_idle && _system->getMillis() - _idleSince > 50) {
		_idle = false;
		_nextProbe = 0;
	}
	if (!_idle && _cpu.count() >= _nextProbe && _pc.usesRealTime()) {
		_watchesBeam = false;
		if (_cpu.isWaiting(40000)) {
			_idle = true;
			_idleSince = _system->getMillis();
			_probeTime = 10000;
		} else {
			_probeTime = MIN<uint32>(_probeTime * 2, 400000);
		}
		_nextProbe = _cpu.count() + _probeTime;
	}
	if (!_idle)
		return;
	if (!_watchesBeam || _pc.beamTime() > 2500)
		_system->delayMillis(1);
	else
		_idle = false;
	_cpu.pauseSoon(0);
}

void Dos::pause() {
	if (_system->getMillis() != _lastPoll) {
		_lastPoll = _system->getMillis();
		pollEvents();
		if (_listener)
			_listener->onService();
		if (_system->getMillis() - _lastPresent >= 14)
			present();
	}
	_pc.service();
	if (!_cpu.interruptsOn() || _cpu.hasQuit())
		return;
	const int irq = _pc.interrupt();
	if (irq >= 0) {
		_idle = false;
		const Vector &v = _vectors[irq < 8 ? irq + 8 : irq + 0x68];
		_cpu.enterInterrupt(v.selector, v.offset);
		return;
	}
	if (_handlerEvents)
		_idle = false;
	if (_handlerEvents & _handlerMask) {
		// The handler of the mouse is called as if it were an interrupt.
		const uint16 e = _handlerEvents & _handlerMask;
		_handlerEvents = 0;
		_cpu.push(_cpu.flags());
		_cpu.push(_cpu.selector(CPU::kCS));
		_cpu.push(_cpu._eip);
		_cpu.pushAll();
		_cpu._r[CPU::kEAX] = e;
		_cpu._r[CPU::kEBX] = _buttons;
		_cpu._r[CPU::kECX] = _mouseX;
		_cpu._r[CPU::kEDX] = _mouseY;
		_cpu._r[CPU::kESI] = _mickeyX;
		_cpu._r[CPU::kEDI] = _mickeyY;
		_cpu.push(kCodeSelector);
		_cpu.push(kRom + 16);
		_cpu.setSelector(CPU::kCS, _handler.selector);
		_cpu._eip = _handler.offset + _cpu.base(CPU::kCS);
	} else {
		rest();
	}
	_handlerEvents = 0;
}

void Dos::pollEvents() {
	Common::Event event;
	while (_system->getEventManager()->pollEvent(event))
		if (_realInput)
			pushEvent(event);
}

void Dos::pushEvent(const Common::Event &event) {
	switch (event.type) {
	case Common::EVENT_KEYDOWN:
	case Common::EVENT_KEYUP: {
		const uint16 scan = pcScanCode(event.kbd.keycode);
		if (scan)
			_pc.pushKey(scan, event.type == Common::EVENT_KEYDOWN);
		break;
	}
	case Common::EVENT_MOUSEMOVE:
		moveMouse(event.relMouse.x, event.relMouse.y);
		break;
	case Common::EVENT_LBUTTONDOWN:
	case Common::EVENT_LBUTTONUP:
		setButton(0, event.type == Common::EVENT_LBUTTONDOWN);
		break;
	case Common::EVENT_RBUTTONDOWN:
	case Common::EVENT_RBUTTONUP:
		setButton(1, event.type == Common::EVENT_RBUTTONDOWN);
		break;
	case Common::EVENT_MBUTTONDOWN:
	case Common::EVENT_MBUTTONUP:
		setButton(2, event.type == Common::EVENT_MBUTTONDOWN);
		break;
	default:
		break;
	}
}

// Keyboard.

static const struct {
	byte scan;
	char normal, shifted;
} kCharacters[] = {
	{0x02, '1', '!'}, {0x03, '2', '@'}, {0x04, '3', '#'}, {0x05, '4', '$'}, {0x06, '5', '%'}, {0x07, '6', '^'}, {0x08, '7', '&'},
	{0x09, '8', '*'}, {0x0a, '9', '('}, {0x0b, '0', ')'}, {0x0c, '-', '_'}, {0x0d, '=', '+'}, {0x0e, 8, 8}, {0x0f, 9, 0},
	{0x1a, '[', '{'}, {0x1b, ']', '}'}, {0x1c, 13, 13}, {0x27, ';', ':'}, {0x28, '\'', '"'}, {0x29, '`', '~'}, {0x2b, '\\', '|'},
	{0x33, ',', '<'}, {0x34, '.', '>'}, {0x35, '/', '?'}, {0x37, '*', '*'}, {0x39, ' ', ' '}, {0x4a, '-', '-'}, {0x4e, '+', '+'}, {0x01, 27, 27}
};

static char letter(byte scan) {
	if (scan >= 0x10 && scan < 0x1a)
		return "qwertyuiop"[scan - 0x10];
	if (scan >= 0x1e && scan < 0x27)
		return "asdfghjkl"[scan - 0x1e];
	if (scan >= 0x2c && scan < 0x33)
		return "zxcvbnm"[scan - 0x2c];
	return 0;
}

void Dos::addKey(uint16 key) {
	const uint16 head = _cpu.read16(0x41a), tail = _cpu.read16(0x41c);
	uint16 next = tail + 2;
	if (next == 0x3e)
		next = 0x1e;
	if (next == head)
		return;
	_cpu.write16(0x400 + tail, key);
	_cpu.write16(0x41c, next);
}

/** What the BIOS does with a key. */
void Dos::keyInterrupt() {
	uint32 v;
	_pc.read(0x60, 1, v);
	const byte code = (byte)v, scan = code & 0x7f;
	const bool down = !(code & 0x80);
	byte flags = _cpu.read8(0x417);
	const bool second = (_cpu.read8(0x496) & 2) != 0;
	_cpu.write8(0x496, _cpu.read8(0x496) & ~2);
	if (code == 0xe0) {
		_cpu.write8(0x496, _cpu.read8(0x496) | 2);
		return;
	}
	byte bit = 0;
	if (scan == 0x2a && !second)
		bit = 2;
	else if (scan == 0x36)
		bit = 1;
	else if (scan == 0x1d)
		bit = 4;
	else if (scan == 0x38)
		bit = 8;
	if (bit) {
		_cpu.write8(0x417, down ? flags | bit : flags & ~bit);
		return;
	}
	if (!down)
		return;
	if (scan == 0x3a || scan == 0x45 || scan == 0x46) {
		_cpu.write8(0x417, flags ^ (scan == 0x3a ? 0x40 : scan == 0x45 ? 0x20 : 0x10));
		return;
	}
	const bool shift = (flags & 3) != 0, control = (flags & 4) != 0, alt = (flags & 8) != 0;
	char c = letter(scan);
	if (c) {
		if (shift != ((flags & 0x40) != 0))
			c -= 32;
		if (control)
			c &= 31;
	} else {
		for (int i = 0; i < ARRAYSIZE(kCharacters); i++)
			if (kCharacters[i].scan == scan)
				c = shift ? kCharacters[i].shifted : kCharacters[i].normal;
	}
	uint16 key = scan << 8;
	if (scan >= 0x3b && scan <= 0x44) {
		if (shift)
			key += 0x1900;
		else if (control)
			key += 0x2300;
		else if (alt)
			key += 0x2d00;
	} else if (scan >= 0x47 && scan <= 0x53 && scan != 0x4a && scan != 0x4e) {
		if ((flags & 0x20) && !second)
			key |= (byte)"789-456+1230."[scan - 0x47];
	} else if (!alt) {
		key |= (byte)c;
	}
	addKey(key);
}

void Dos::keyboard(Regs &r) {
	const uint16 head = _cpu.read16(0x41a);
	const bool empty = head == _cpu.read16(0x41c);
	switch (r.ah()) {
	case 0:
	case 0x10: {
		if (empty) {
			_retry = true;
			break;
		}
		r.ax(_cpu.read16(0x400 + head));
		const uint16 next = head + 2;
		_cpu.write16(0x41a, next == 0x3e ? 0x1e : next);
		break;
	}
	case 1:
	case 0x11:
		r.zero = empty;
		r.zeroChanged = true;
		if (!empty)
			r.ax(_cpu.read16(0x400 + head));
		break;
	case 2:
	case 0x12:
		r.al(_cpu.read8(0x417));
		break;
	case 3:
		break;
	case 5:
		addKey(r.cx());
		r.al(0);
		break;
	default:
		unknown(0x16, r);
	}
}

// The mouse.

void Dos::resetMouse() {
	_minX = _minY = 0;
	_maxX = 639;
	_maxY = 199;
	_mouseX = 320;
	_mouseY = 100;
	_mickeyX = _mickeyY = _buttons = 0;
	_ratioX = 8;
	_ratioY = 16;
	_restX = _restY = 0;
	memset(_presses, 0, sizeof(_presses));
	memset(_releases, 0, sizeof(_releases));
	_handlerMask = _handlerEvents = 0;
}

void Dos::moveMouse(int dx, int dy) {
	if (!dx && !dy)
		return;
	_mickeyX += dx;
	_mickeyY += dy;
	_restX += dx * 8;
	_restY += dy * 8;
	const int x = _restX / _ratioX, y = _restY / _ratioY;
	_restX -= x * _ratioX;
	_restY -= y * _ratioY;
	setMouse(_mouseX + x, _mouseY + y);
	_handlerEvents |= 1;
	_cpu.pauseSoon(0);
}

void Dos::setMouse(int x, int y) {
	_mouseX = CLIP(x, _minX, _maxX);
	_mouseY = CLIP(y, _minY, _maxY);
}

void Dos::setButton(int b, bool down) {
	if (((_buttons >> b) & 1) == (down ? 1 : 0))
		return;
	_buttons ^= 1 << b;
	Press &p = down ? _presses[b] : _releases[b];
	p.count++;
	p.x = _mouseX;
	p.y = _mouseY;
	_handlerEvents |= 1 << (b * 2 + (down ? 1 : 2));
	_cpu.pauseSoon(0);
}

void Dos::mouseService(Regs &r) {
	switch (r.ax()) {
	case 0:
	case 0x21:
		resetMouse();
		_hidden = 1;
		r.ax(0xffff);
		r.bx(3);
		break;
	case 1:
	case 2:
		// The cursor of the driver is not shown in the modes of the game.
		_hidden += r.ax() == 1 ? -1 : 1;
		break;
	case 3:
		r.bx(_buttons);
		r.cx(_mouseX);
		r.dx(_mouseY);
		break;
	case 4:
		setMouse((int16)r.cx(), (int16)r.dx());
		break;
	case 5:
	case 6: {
		if (r.bx() > 2)
			unknown(0x33, r);
		Press &p = r.ax() == 5 ? _presses[r.bx()] : _releases[r.bx()];
		r.ax(_buttons);
		r.bx(p.count);
		r.cx(p.x);
		r.dx(p.y);
		p.count = 0;
		break;
	}
	case 7:
		_minX = MIN<int16>(r.cx(), r.dx());
		_maxX = MAX<int16>(r.cx(), r.dx());
		setMouse(_mouseX, _mouseY);
		break;
	case 8:
		_minY = MIN<int16>(r.cx(), r.dx());
		_maxY = MAX<int16>(r.cx(), r.dx());
		setMouse(_mouseX, _mouseY);
		break;
	case 0xb:
		r.cx(_mickeyX);
		r.dx(_mickeyY);
		_mickeyX = _mickeyY = 0;
		break;
	case 0xc:
		_handlerMask = r.cx();
		_handler.selector = r.es;
		_handler.offset = r.d;
		break;
	case 0xf:
		_ratioX = MAX<int>(1, r.cx());
		_ratioY = MAX<int>(1, r.dx());
		break;
	case 0x13:
		break;
	case 0x15:
		r.bx(64);
		break;
	case 0x16:
	case 0x17:
		// The state is not changed by anything else.
		break;
	case 0x1a:
		break;
	case 0x1b:
		r.bx(50);
		r.cx(50);
		r.dx(50);
		break;
	case 0x1d:
		break;
	case 0x24:
		r.bx(0x0805);
		r.cx(0x0400);
		break;
	case 0x5301: // Another controller, which is not there.
	case 0x53c1:
	case 0x5330:
		break;
	default:
		unknown(0x33, r);
	}
}

uint16 pcScanCode(int k) {
	if (k >= Common::KEYCODE_a && k <= Common::KEYCODE_z) {
		for (int i = 0x10; i < 0x33; i++)
			if (letter(i) == k)
				return i;
	}
	if (k >= Common::KEYCODE_F1 && k <= Common::KEYCODE_F10)
		return 0x3b + k - Common::KEYCODE_F1;
	if (k < 128 && k > 0)
		for (int i = 0; i < ARRAYSIZE(kCharacters); i++)
			if (kCharacters[i].normal == k && kCharacters[i].scan < 0x3a && kCharacters[i].scan != 0x37)
				return kCharacters[i].scan;
	switch (k) {
	case Common::KEYCODE_F11:
		return 0x57;
	case Common::KEYCODE_F12:
		return 0x58;
	case Common::KEYCODE_UP:
		return 0xe048;
	case Common::KEYCODE_DOWN:
		return 0xe050;
	case Common::KEYCODE_LEFT:
		return 0xe04b;
	case Common::KEYCODE_RIGHT:
		return 0xe04d;
	case Common::KEYCODE_HOME:
		return 0xe047;
	case Common::KEYCODE_END:
		return 0xe04f;
	case Common::KEYCODE_PAGEUP:
		return 0xe049;
	case Common::KEYCODE_PAGEDOWN:
		return 0xe051;
	case Common::KEYCODE_INSERT:
		return 0xe052;
	case Common::KEYCODE_DELETE:
		return 0xe053;
	case Common::KEYCODE_LSHIFT:
		return 0x2a;
	case Common::KEYCODE_RSHIFT:
		return 0x36;
	case Common::KEYCODE_LCTRL:
		return 0x1d;
	case Common::KEYCODE_RCTRL:
		return 0xe01d;
	case Common::KEYCODE_LALT:
		return 0x38;
	case Common::KEYCODE_RALT:
		return 0xe038;
	case Common::KEYCODE_CAPSLOCK:
		return 0x3a;
	case Common::KEYCODE_NUMLOCK:
		return 0x45;
	case Common::KEYCODE_SCROLLOCK:
		return 0x46;
	case Common::KEYCODE_KP0:
		return 0x52;
	case Common::KEYCODE_KP1:
	case Common::KEYCODE_KP2:
	case Common::KEYCODE_KP3:
		return 0x4f + k - Common::KEYCODE_KP1;
	case Common::KEYCODE_KP4:
	case Common::KEYCODE_KP5:
	case Common::KEYCODE_KP6:
		return 0x4b + k - Common::KEYCODE_KP4;
	case Common::KEYCODE_KP7:
	case Common::KEYCODE_KP8:
	case Common::KEYCODE_KP9:
		return 0x47 + k - Common::KEYCODE_KP7;
	case Common::KEYCODE_KP_PERIOD:
		return 0x53;
	case Common::KEYCODE_KP_DIVIDE:
		return 0xe035;
	case Common::KEYCODE_KP_MULTIPLY:
		return 0x37;
	case Common::KEYCODE_KP_MINUS:
		return 0x4a;
	case Common::KEYCODE_KP_PLUS:
		return 0x4e;
	case Common::KEYCODE_KP_ENTER:
		return 0xe01c;
	default:
		return 0;
	}
}

uint16 pcScanCodeOfWindows(int vk) {
	static const struct {
		byte vk;
		uint16 scan;
	} keys[] = {
		{8, 0x0e}, {9, 0x0f}, {13, 0x1c}, {16, 0x2a}, {17, 0x1d}, {18, 0x38}, {27, 0x01}, {32, 0x39}, {33, 0xe049}, {34, 0xe051}, {35, 0xe04f},
		{36, 0xe047}, {37, 0xe04b}, {38, 0xe048}, {39, 0xe04d}, {40, 0xe050}, {45, 0xe052}, {46, 0xe053}, {106, 0x37}, {107, 0x4e}, {109, 0x4a},
		{186, 0x27}, {187, 0x0d}, {188, 0x33}, {189, 0x0c}, {190, 0x34}, {191, 0x35}, {192, 0x29}, {219, 0x1a}, {220, 0x2b}, {221, 0x1b}, {222, 0x28}
	};
	for (int i = 0; i < ARRAYSIZE(keys); i++)
		if (keys[i].vk == vk)
			return keys[i].scan;
	if (vk >= 'A' && vk <= 'Z')
		return pcScanCode(vk + 32);
	if (vk >= '0' && vk <= '9')
		return pcScanCode(vk);
	if (vk >= 0x70 && vk <= 0x79)
		return 0x3b + vk - 0x70;
	return 0;
}

} // End of namespace Host
} // End of namespace TexMurphy
