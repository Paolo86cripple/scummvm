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
#include "common/events.h"
#include "common/memstream.h"
#include "common/savefile.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/tokenizer.h"
#include "common/textconsole.h"

#include "engines/util.h"

#include "graphics/pixelformat.h"
#include "graphics/surface.h"

namespace TexMurphy {
namespace Host {

static const uint32 kMemorySize = 0x10000000;
static const uint32 kStubs = 0x20000;
static const uint32 kStubsEnd = 0x40000;
static const uint32 kThreadBlock = 0x40000;
static const uint32 kModules = 0x400000;
static const uint32 kHeapStart = 0x1000000;
static const uint32 kStackSize = 0x100000;
static const uint32 kFirstHandle = 0x1000;
static const uint32 kThreadExit = 0xfffffffe;

Windows::Windows(OSystem *system, const Common::FSNode &folder, const Common::String &savePrefix) : Files(folder, savePrefix, "TEX"), _system(system), _cpu(kMemorySize, this),
		_listener(nullptr), _nextStub(kStubs), _nextModule(kModules), _heapTop(kHeapStart), _thread(nullptr),
		_nextTimer(1), _nextThread(2), _lastClick(0), _lastPresent(0), _lastService(0), _timeBase(0), _timeReal(0), _timeSpeed(1), _clickButton(0), _retry(false), _blocked(false), _inService(false), _dirty(false), _realInput(true), _drawing(false) {
	_module = _windowClass = _windowProc = _window = _cursor = 0;
	_cursorCount = 0;
	_screenW = 640;
	_screenH = 480;
	_screenDepth = 16;
	memset(&_mouse, 0, sizeof(_mouse));
	memset(_keys, 0, sizeof(_keys));
	memset(_pressed, 0, sizeof(_pressed));
	memset(&_primary, 0, sizeof(_primary));
	_lastError = 0;
	_player = nullptr;
	_primarySurface = 0;
	_cpu._fs = kThreadBlock;
	_cpu.write32(kThreadBlock, 0xffffffff);
	_commandLine = allocate(64);
	_cpu.writeCall(kStubsEnd - 16, kThreadExit);
	addKernel(*this);
	addUser(*this);
	addDraw(*this);
	addMedia(*this);
	addCrt(*this);
}

Windows::~Windows() {
	for (uint i = 0; i < _objects.size(); i++)
		delete _objects[i];
	delete _player;
}

// Calls.

int Windows::addCall(const char *library, const char *name, int args, Function function) {
	Call c = {library, name, args, function};
	_calls.push_back(c);
	_stubs.push_back(0);
	return _calls.size() - 1;
}

uint32 Windows::stub(int call) {
	if (!_stubs[call]) {
		if (_nextStub >= kStubsEnd - 16)
			error("Too many calls");
		_stubs[call] = _nextStub;
		_cpu.writeCall(_nextStub, call);
		_nextStub += 8;
	}
	return _stubs[call];
}

void Windows::addLibrary(const char *name, const Api *api, int count) {
	Library *l = nullptr;
	for (uint i = 0; i < _libraries.size(); i++)
		if (_libraries[i].name.equalsIgnoreCase(name))
			l = &_libraries[i];
	if (!l) {
		_libraries.push_back(Library());
		l = &_libraries.back();
		l->name = name;
	}
	for (int i = 0; i < count; i++)
		l->calls[api[i].name] = addCall(name, api[i].name, api[i].args, api[i].function);
}

uint32 Windows::import(const Common::String &library, const Common::String &name) {
	for (uint i = 0; i < _modules.size(); i++)
		if (_modules[i].name.equalsIgnoreCase(library))
			return exportAddress(_modules[i].base, name);
	for (uint i = 0; i < _libraries.size(); i++) {
		Library &l = _libraries[i];
		if (!l.name.equalsIgnoreCase(library))
			continue;
		if (l.calls.contains(name))
			return stub(l.calls[name]);
	}
	// It stops only if the program calls it.
	char *n = new char[library.size() + name.size() + 2];
	Common::strcpy_s(n, library.size() + name.size() + 2, (library + ":" + name).c_str());
	return stub(addCall("", n, 0, nullptr));
}

void Windows::replace(uint32 address, const char *name, int args, Function function) {
	_cpu.writeCall(address, addCall("program", name, args, function));
}

uint32 Windows::newInterface(const Api *api, int count, uint32 extra) {
	const uint32 key = (uint32)(size_t)api;
	if (!_tables.contains(key)) {
		const uint32 t = allocate(count * 4);
		for (int i = 0; i < count; i++)
			_cpu.write32(t + i * 4, stub(addCall("", api[i].name, api[i].args, api[i].function)));
		_tables[key] = t;
	}
	const uint32 o = allocate(16);
	_cpu.write32(o, _tables[key]);
	_cpu.write32(o + 4, extra);
	_cpu.write32(o + 8, 1);
	return o;
}

void Windows::hostCall(uint32 id) {
	if (id == (uint32)kThreadExit) {
		_thread->finished = true;
		_cpu.endSlice();
		return;
	}
	if (id >= _calls.size())
		error("Bad call %x", id);
	const Call c = _calls[id];
	if (!c.function)
		_cpu.fail(Common::String::format("%s is not written", c.name).c_str(), _cpu.read32(_cpu._r[CPU::kESP]));
	debug(9, "%08x %s(%x, %x, %x, %x)", _cpu.read32(_cpu._r[CPU::kESP]), c.name, arg(0), arg(1), arg(2), arg(3));
	_retry = false;
	const uint32 result = c.function(*this);
	if (_cpu.hasQuit())
		return;
	if (_retry) {
		_retry = false;
		_cpu._eip -= 5;
		_cpu.endSlice();
		return;
	}
	_cpu._r[CPU::kEAX] = result;
	_cpu._eip = _cpu.pop();
	if (c.args > 0)
		_cpu._r[CPU::kESP] += c.args * 4;
}

void Windows::unknown(const char *what) {
	_cpu.fail(what, _cpu.read32(_cpu._r[CPU::kESP]));
}

Common::String Windows::text(uint32 address) {
	Common::String s;
	if (address)
		for (char c; (c = (char)_cpu.read8(address)) != 0; address++)
			s += c;
	return s;
}

void Windows::setText(uint32 address, const Common::String &s, uint32 size) {
	if (!size)
		return;
	const uint32 n = MIN<uint32>(s.size(), size - 1);
	memcpy(_cpu.pointer(address, n + 1), s.c_str(), n);
	_cpu.write8(address + n, 0);
}

uint32 Windows::call(uint32 address, uint32 a, uint32 b, uint32 c, uint32 d, int count) {
	const uint32 args[4] = {a, b, c, d};
	return _cpu.call(address, args, count);
}

// Memory. Each block has its size in front.

static uint32 blockSize(uint32 size) {
	size = MAX<uint32>(size, 16);
	uint32 step = 16;
	while (size > step * 32)
		step *= 2;
	return (size + step - 1) / step * step;
}

uint32 Windows::allocate(uint32 size) {
	const uint32 n = blockSize(size);
	uint32 a = 0;
	if (_free.contains(n))
		a = _free[n];
	if (a) {
		_free[n] = _cpu.read32(a);
	} else {
		a = _heapTop + 16;
		if (size > kMemorySize || _heapTop + n + 16 > kMemorySize - 0x10000)
			error("The program needs more memory");
		_heapTop += n + 16;
		_cpu.write32(a - 16, n);
	}
	_cpu.write32(a - 12, size);
	_cpu.write32(a - 8, 0x4b434f42);
	memset(_cpu.pointer(a, n), 0, n);
	return a;
}

void Windows::release(uint32 address) {
	if (!address)
		return;
	if (_cpu.read32(address - 8) != 0x4b434f42)
		_cpu.fail("bad block", address);
	const uint32 n = _cpu.read32(address - 16);
	_cpu.write32(address - 8, 0);
	_cpu.write32(address, _free.contains(n) ? _free[n] : 0);
	_free[n] = address;
}

uint32 Windows::allocatedSize(uint32 address) {
	return _cpu.read32(address - 12);
}

uint32 Windows::addObject(Object *o) {
	_objects.push_back(o);
	return kFirstHandle + _objects.size() * 4;
}

Object *Windows::object(uint32 handle) {
	const uint32 i = (handle - kFirstHandle) / 4 - 1;
	return handle > kFirstHandle && i < _objects.size() ? _objects[i] : nullptr;
}

void Windows::closeObject(uint32 handle) {
	Object *o = object(handle);
	// A thread goes on without its handle.
	if (!o || dynamic_cast<Thread *>(o))
		return;
	_objects[(handle - kFirstHandle) / 4 - 1] = nullptr;
	delete o;
}

// Programs.

uint32 Windows::loadModule(const Common::String &name, uint32 wanted) {
	if (findModule(name))
		return findModule(name);
	Common::SeekableReadStream *s = openStream(name);
	if (!s)
		return 0;
	Common::Array<byte> d;
	d.resize(s->size());
	s->read(d.data(), d.size());
	delete s;
	const uint32 pe = READ_LE_UINT32(&d[0x3c]);
	if (READ_LE_UINT32(&d[pe]) != 0x4550)
		error("%s is not a program", name.c_str());
	const byte *opt = &d[pe + 24];
	const uint32 image = READ_LE_UINT32(opt + 28), size = READ_LE_UINT32(opt + 56), headers = READ_LE_UINT32(opt + 60);
	const uint32 base = wanted ? wanted : _nextModule;
	_nextModule = (base + size + 0xffff) & ~0xffff;
	if (_nextModule > kHeapStart - 0x200000)
		error("No space for %s", name.c_str());
	memset(_cpu.pointer(base, size), 0, size);
	memcpy(_cpu.pointer(base, headers), d.data(), headers);
	const byte *sec = opt + READ_LE_UINT16(&d[pe + 20]);
	for (int i = 0; i < READ_LE_UINT16(&d[pe + 6]); i++, sec += 40) {
		const uint32 n = READ_LE_UINT32(sec + 16), from = READ_LE_UINT32(sec + 20);
		const uint32 v = READ_LE_UINT32(sec + 8);
		const uint32 bytes = v ? MIN(n, (v + 0xfff) & ~0xfff) : n;
		// The sections without data of the linkers of 1995 have a size but no place in the file.
		if (bytes && from && from + bytes <= d.size())
			memcpy(_cpu.pointer(base + READ_LE_UINT32(sec + 12), bytes), &d[from], bytes);
	}
	const uint32 reloc = READ_LE_UINT32(opt + 96 + 5 * 8), relocSize = READ_LE_UINT32(opt + 96 + 5 * 8 + 4);
	if (base != image) {
		if (!reloc)
			error("%s can not be moved", name.c_str());
		for (uint32 p = base + reloc; p < base + reloc + relocSize;) {
			const uint32 page = _cpu.read32(p), n = _cpu.read32(p + 4);
			if (n < 8)
				break;
			for (uint32 i = 8; i < n; i += 2) {
				const uint16 r = _cpu.read16(p + i);
				const uint32 a = base + page + (r & 0xfff);
				if ((r >> 12) == 3)
					_cpu.write32(a, _cpu.read32(a) + base - image);
				else if (r >> 12)
					error("%s: relocation type %d", name.c_str(), r >> 12);
			}
			p += n;
		}
	}
	Module m;
	m.name = name;
	m.base = base;
	m.size = size;
	_modules.push_back(m);
	fixImports(base);
	debug(1, "%s at %08x", name.c_str(), base);
	return base;
}

static uint32 directory(CPU &cpu, uint32 base, int n) {
	return cpu.read32(base + cpu.read32(base + 0x3c) + 24 + 96 + n * 8);
}

uint32 Windows::loadLibrary(const Common::String &text) {
	const Common::String name = cleanName(text);
	const bool known = findModule(name) != 0;
	const uint32 m = loadModule(name);
	debug(1, "LoadLibrary %s: %08x", name.c_str(), m);
	if (m && !known && m < 0xf0000000 && entryPoint(m) != m) {
		const uint32 args[3] = {m, 1, 0};
		_cpu.call(entryPoint(m), args, 3);
	}
	return m;
}

void Windows::fixImports(uint32 base) {
	const uint32 dir = directory(_cpu, base, 1);
	if (!dir)
		return;
	for (uint32 p = base + dir; _cpu.read32(p + 12); p += 20) {
		const Common::String library = text(base + _cpu.read32(p + 12));
		uint32 names = _cpu.read32(p);
		const uint32 table = base + _cpu.read32(p + 16);
		names = names ? base + names : table;
		for (int i = 0; _cpu.read32(names + i * 4); i++) {
			const uint32 n = _cpu.read32(names + i * 4);
			const Common::String name = n & 0x80000000 ? Common::String::format("#%u", n & 0xffff) : text(base + n + 2);
			_cpu.write32(table + i * 4, import(library, name));
		}
	}
}

uint32 Windows::entryPoint(uint32 module) {
	return module + _cpu.read32(module + _cpu.read32(module + 0x3c) + 24 + 16);
}

uint32 Windows::exportAddress(uint32 module, const Common::String &name) {
	if (module >= 0xf0000000) {
		const uint i = (module - 0xf0000000) / 0x10000;
		if (i < _libraries.size() && _libraries[i].calls.contains(name))
			return stub(_libraries[i].calls[name]);
		return 0;
	}
	const uint32 dir = directory(_cpu, module, 0);
	if (!dir)
		return 0;
	const uint32 e = module + dir, n = _cpu.read32(e + 24);
	for (uint32 i = 0; i < n; i++) {
		if (text(module + _cpu.read32(module + _cpu.read32(e + 32) + i * 4)) == name) {
			const uint16 k = _cpu.read16(module + _cpu.read32(e + 36) + i * 2);
			return module + _cpu.read32(module + _cpu.read32(e + 28) + k * 4);
		}
	}
	return 0;
}

void Windows::run(uint32 module) {
	_module = module;
	_cpu._r[CPU::kESP] = allocate(kStackSize * 2) + kStackSize * 2 - 64;
	_cpu.callFunction(entryPoint(module));
}

uint32 Windows::findResource(uint32 module, uint32 type, uint32 name) {
	const uint32 dir = directory(_cpu, module, 2);
	if (!dir)
		return 0;
	const uint32 root = module + dir;
	uint32 at = root;
	const uint32 keys[2] = {type, name};
	for (int level = 0; level < 3; level++) {
		const int named = _cpu.read16(at + 12), n = named + _cpu.read16(at + 14);
		uint32 found = 0;
		bool ok = false;
		for (int i = 0; i < n && !ok; i++) {
			const uint32 id = _cpu.read32(at + 16 + i * 8);
			found = _cpu.read32(at + 20 + i * 8);
			if (level == 2) {
				ok = true;
			} else if (keys[level] < 0x10000) {
				ok = id == keys[level];
			} else if (id & 0x80000000) {
				const uint32 s = root + (id & 0x7fffffff);
				Common::String t;
				for (int k = 0; k < _cpu.read16(s); k++)
					t += (char)_cpu.read8(s + 2 + k * 2);
				ok = t.equalsIgnoreCase(text(keys[level]));
			}
		}
		if (!ok)
			return 0;
		at = root + (found & 0x7fffffff);
	}
	return at;
}

Common::String Windows::resourceString(uint32 module, uint32 id) {
	const uint32 e = findResource(module, 6, id / 16 + 1);
	Common::String s;
	if (!e)
		return s;
	uint32 p = resourceData(module, e);
	for (uint32 i = 0; i < (id & 15); i++)
		p += 2 + _cpu.read16(p) * 2;
	const int n = _cpu.read16(p);
	for (int i = 0; i < n; i++)
		s += (char)_cpu.read8(p + 2 + i * 2);
	return s;
}

// Time.

uint32 Windows::now() {
	return _timeBase + (_system->getMillis() - _timeReal) * _timeSpeed;
}

void Windows::stopTime(uint32 since) {
	_timeReal += _system->getMillis() - since;
}

void Windows::setSpeed(uint32 speed) {
	const uint32 t = now();
	_timeReal = _system->getMillis();
	_timeBase = t;
	_timeSpeed = speed;
}

void Windows::pause() {
	if (_thread) {
		_cpu.endSlice();
		return;
	}
	service();
	rest();
}

bool Windows::look(uint32 id) {
	static const char *const kOnlyLook[] = { "GetTickCount", "timeGetTime", "GetCursorPos", "GetKeyState", "GetFocus", "GetActiveWindow" };
	if (id >= _calls.size())
		return false;
	const Common::String name = _calls[id].name;
	bool only = false;
	for (uint i = 0; i < ARRAYSIZE(kOnlyLook); i++)
		only = only || name == kOnlyLook[i];
	if (name == "PeekMessageA")
		only = !_flipped && !hasMessage(arg(1), arg(2), arg(3));
	else if (name == "GetAsyncKeyState")
		only = !_pressed[arg(0) & 0xff];
	if (!only)
		return false;
	_looking = true;
	hostCall(id);
	_looking = false;
	return true;
}

/** When the program is in a loop that waits for something, the host sleeps after each round. */
void Windows::rest() {
	if (_inService || _timeSpeed != 1 || _cpu.hasQuit() || _cpu.count() < _nextProbe)
		return;
	if (_cpu.isWaiting(20000)) {
		_probeTime = 10000;
		_system->delayMillis(1);
		_cpu.pauseSoon(0);
	} else {
		_probeTime = MIN<uint32>(_probeTime * 2, 400000);
	}
	_nextProbe = _probeTime == 10000 ? 0 : _cpu.count() + _probeTime;
}

void Windows::service() {
	if (_thread)
		return;
	if (_inService) {
		runThreads();
		return;
	}
	_inService = true;
	_lastService = now();
	pollEvents();
	runTimers();
	serviceWaves(*this);
	runThreads();
	if (_listener)
		_listener->onService();
	// With Flip it is shown when the cursor is there too, see waitForRefresh().
	if (_dirty && now() - _lastPresent >= (now() - _lastFlip < 100 ? 60u : 12u))
		present();
	_inService = false;
}

void Windows::idle() {
	if (_looking)
		return;
	poll();
	if (_listener && !_thread)
		_listener->onIdle();
}

void Windows::poll() {
	if (!_looking && now() != _lastService)
		service();
}

bool Windows::block() {
	if (_thread) {
		_retry = _blocked = true;
		return false;
	}
	if (_inService)
		runThreads();
	else
		service();
	_system->delayMillis(1);
	return true;
}

uint32 Windows::waitEnd(uint32 time) {
	if (!_thread)
		return now() + time;
	if (!_thread->waiting) {
		_thread->waiting = true;
		_thread->end = now() + time;
	}
	return _thread->end;
}

void Windows::endWait() {
	if (_thread)
		_thread->waiting = false;
}

void Windows::waitForRefresh() {
	if (_thread)
		return;
	_flipped = false;
	if (_timeSpeed != 1)
		return;
	if (_dirty && !_inService)
		present();
	// 60 pictures in a second, which is counted in thirds of a millisecond.
	for (;;) {
		const uint32 t = _system->getMillis() * 3;
		if ((int32)(t - _nextRefresh) >= 0) {
			_nextRefresh = (int32)(t - _nextRefresh) < 50 ? _nextRefresh + 50 : t + 50;
			return;
		}
		if (_cpu.hasQuit() || !block())
			return;
	}
}

void Windows::sleep(uint32 time) {
	const uint32 end = waitEnd(time);
	if (_thread)
		_thread->wake = end;
	else
		service();
	while (time && (int32)(now() - end) < 0 && !_cpu.hasQuit())
		if (!block())
			return;
	endWait();
}

Thread *Windows::thread(uint32 handle) {
	if (handle == 0xfffffffe)
		return _thread;
	return dynamic_cast<Thread *>(object(handle));
}

void Windows::exitThread() {
	if (!_thread)
		unknown("the main thread ends");
	_thread->finished = true;
	_cpu.endSlice();
}

uint32 Windows::tls(uint32 i) {
	Common::Array<uint32> &t = _thread ? _thread->tls : _tls;
	return i < t.size() ? t[i] : 0;
}

void Windows::setTls(uint32 i, uint32 v) {
	Common::Array<uint32> &t = _thread ? _thread->tls : _tls;
	while (t.size() <= i)
		t.push_back(0);
	t[i] = v;
}

uint32 Windows::findModule(const Common::String &name) {
	for (uint i = 0; i < _modules.size(); i++)
		if (_modules[i].name.equalsIgnoreCase(name))
			return _modules[i].base;
	for (uint i = 0; i < _libraries.size(); i++)
		if (_libraries[i].name.equalsIgnoreCase(name) || _libraries[i].name.equalsIgnoreCase(name + ".dll"))
			return 0xf0000000 + i * 0x10000;
	return 0;
}

Common::String Windows::moduleName(uint32 module) {
	if (!module)
		module = _module;
	for (uint i = 0; i < _modules.size(); i++)
		if (_modules[i].base == module)
			return _modules[i].name;
	return "UNKNOWN";
}

uint32 Windows::addSystemTimer(uint32 period, uint32 proc, uint32 user, bool repeat) {
	Timer t = {0, _nextTimer++, MAX<uint32>(period, 1), now() + period, proc, user, true, repeat};
	_timers.push_back(t);
	return t.id;
}

void Windows::killSystemTimer(uint32 id) {
	for (Common::List<Timer>::iterator i = _timers.begin(); i != _timers.end(); ++i) {
		if (i->system && i->id == id) {
			_timers.erase(i);
			return;
		}
	}
}

void Windows::setTimer(uint32 window, uint32 id, uint32 period, uint32 proc) {
	killTimer(window, id);
	Timer t = {window, id, MAX<uint32>(period, 10), now() + MAX<uint32>(period, 10), proc, 0, false, true};
	_timers.push_back(t);
}

bool Windows::killTimer(uint32 window, uint32 id) {
	for (Common::List<Timer>::iterator i = _timers.begin(); i != _timers.end(); ++i) {
		if (!i->system && i->window == window && i->id == id) {
			_timers.erase(i);
			return true;
		}
	}
	return false;
}

void Windows::runTimers() {
	Common::Array<Timer> due;
	const uint32 t = now();
	for (Common::List<Timer>::iterator i = _timers.begin(); i != _timers.end();) {
		if ((int32)(t - i->next) < 0) {
			++i;
			continue;
		}
		due.push_back(*i);
		i->next += i->period;
		// It does not catch up for long.
		if ((int32)(t - i->next) > 500)
			i->next = t + i->period;
		if (i->repeat)
			++i;
		else
			i = _timers.erase(i);
	}
	for (uint i = 0; i < due.size() && !_cpu.hasQuit(); i++) {
		if (due[i].system) {
			const uint32 args[5] = {due[i].id, 0, due[i].user, 0, 0};
			_cpu.call(due[i].proc, args, 5);
			continue;
		}
		bool pending = false;
		for (Common::List<Message>::iterator m = _messages.begin(); m != _messages.end(); ++m)
			pending = pending || (m->message == 0x113 && m->window == due[i].window && m->wParam == due[i].id);
		if (!pending)
			postMessage(due[i].window, 0x113, due[i].id, due[i].proc);
	}
}

uint32 Windows::newThread(uint32 start, uint32 param, uint32 stack, bool suspended) {
	Thread *t = new Thread();
	t->id = _nextThread++;
	t->wake = now();
	t->suspended = suspended ? 1 : 0;
	t->priority = 0;
	t->section = 0;
	t->finished = t->waiting = false;
	t->end = 0;
	t->state = _cpu.save();
	uint32 esp = allocate(MAX<uint32>(stack, 0x20000)) + MAX<uint32>(stack, 0x20000) - 64;
	_cpu.write32(esp -= 4, param);
	_cpu.write32(esp -= 4, kStubsEnd - 16);
	t->state.r[CPU::kESP] = esp;
	t->state.eip = start;
	t->state.fs = allocate(256);
	_cpu.write32(t->state.fs, 0xffffffff);
	_threads.push_back(t);
	return addObject(t);
}

void Windows::runThread(Thread *t) {
	if (t->finished || t->suspended || (int32)(now() - t->wake) < 0)
		return;
	const CPU::State s = _cpu.save();
	_cpu.restore(t->state);
	_thread = t;
	for (uint n = t->priority > 0 ? 200 : 10; n && !_cpu.hasQuit(); n--) {
		_blocked = false;
		_cpu.runSlice(100000);
		if (_blocked || t->finished || t->suspended)
			break;
	}
	_thread = nullptr;
	t->state = _cpu.save();
	_cpu.restore(s);
}

void Windows::setSection(uint32 section) {
	if (_thread)
		_thread->section = section;
}

void Windows::sectionFree(uint32 section) {
	if (_thread)
		return;
	for (uint i = 0; i < _threads.size() && !_cpu.hasQuit(); i++)
		if (_threads[i]->section == section)
			runThread(_threads[i]);
}

void Windows::runThreads() {
	// A thread of a high priority runs until it waits. No other thread sees what it has half done.
	for (int high = 1; high >= 0; high--)
		for (uint i = 0; i < _threads.size() && !_cpu.hasQuit(); i++)
			if ((_threads[i]->priority > 0) == (high != 0))
				runThread(_threads[i]);
}

// Input.

void Windows::postMessage(uint32 window, uint32 message, uint32 wParam, uint32 lParam) {
	Message m = {window, message, wParam, lParam, now(), _mouse.x, _mouse.y};
	_messages.push_back(m);
}

void Windows::postMessageFirst(uint32 window, uint32 message, uint32 wParam, uint32 lParam) {
	Message m = {window, message, wParam, lParam, now(), _mouse.x, _mouse.y};
	_messages.push_front(m);
}

uint32 Windows::sendMessage(uint32 window, uint32 message, uint32 wParam, uint32 lParam) {
	if (!_windowProc)
		return 0;
	return call(_windowProc, window, message, wParam, lParam);
}

bool Windows::hasMessage(uint32 window, uint32 first, uint32 last) const {
	for (Common::List<Message>::const_iterator i = _messages.begin(); i != _messages.end(); ++i)
		if ((!window || i->window == window) && ((!first && !last) || (i->message >= first && i->message <= last)))
			return true;
	return false;
}

bool Windows::takeMessage(uint32 address, uint32 window, uint32 first, uint32 last, bool remove) {
	for (Common::List<Message>::iterator i = _messages.begin(); i != _messages.end(); ++i) {
		if (window && i->window != window)
			continue;
		if ((first || last) && (i->message < first || i->message > last))
			continue;
		_cpu.write32(address, i->window);
		_cpu.write32(address + 4, i->message);
		_cpu.write32(address + 8, i->wParam);
		_cpu.write32(address + 12, i->lParam);
		_cpu.write32(address + 16, i->time);
		_cpu.write32(address + 20, (uint32)(int32)i->x);
		_cpu.write32(address + 24, (uint32)(int32)i->y);
		if (remove)
			_messages.erase(i);
		return true;
	}
	return false;
}

static byte virtualKey(const Common::KeyState &k) {
	const int c = k.keycode;
	if (c >= Common::KEYCODE_a && c <= Common::KEYCODE_z)
		return c - Common::KEYCODE_a + 'A';
	if (c >= Common::KEYCODE_0 && c <= Common::KEYCODE_9)
		return c - Common::KEYCODE_0 + '0';
	if (c >= Common::KEYCODE_F1 && c <= Common::KEYCODE_F12)
		return c - Common::KEYCODE_F1 + 0x70;
	if (c >= Common::KEYCODE_KP0 && c <= Common::KEYCODE_KP9)
		return c - Common::KEYCODE_KP0 + 0x60;
	switch (c) {
	case Common::KEYCODE_BACKSPACE:
		return 8;
	case Common::KEYCODE_TAB:
		return 9;
	case Common::KEYCODE_RETURN:
	case Common::KEYCODE_KP_ENTER:
		return 13;
	case Common::KEYCODE_LSHIFT:
	case Common::KEYCODE_RSHIFT:
		return 16;
	case Common::KEYCODE_LCTRL:
	case Common::KEYCODE_RCTRL:
		return 17;
	case Common::KEYCODE_LALT:
	case Common::KEYCODE_RALT:
		return 18;
	case Common::KEYCODE_PAUSE:
		return 19;
	case Common::KEYCODE_ESCAPE:
		return 27;
	case Common::KEYCODE_SPACE:
		return 32;
	case Common::KEYCODE_PAGEUP:
		return 33;
	case Common::KEYCODE_PAGEDOWN:
		return 34;
	case Common::KEYCODE_END:
		return 35;
	case Common::KEYCODE_HOME:
		return 36;
	case Common::KEYCODE_LEFT:
		return 37;
	case Common::KEYCODE_UP:
		return 38;
	case Common::KEYCODE_RIGHT:
		return 39;
	case Common::KEYCODE_DOWN:
		return 40;
	case Common::KEYCODE_INSERT:
		return 45;
	case Common::KEYCODE_DELETE:
		return 46;
	case Common::KEYCODE_KP_MULTIPLY:
		return 106;
	case Common::KEYCODE_KP_PLUS:
		return 107;
	case Common::KEYCODE_KP_MINUS:
		return 109;
	case Common::KEYCODE_KP_PERIOD:
		return 110;
	case Common::KEYCODE_KP_DIVIDE:
		return 111;
	case Common::KEYCODE_SEMICOLON:
		return 186;
	case Common::KEYCODE_EQUALS:
		return 187;
	case Common::KEYCODE_COMMA:
		return 188;
	case Common::KEYCODE_MINUS:
		return 189;
	case Common::KEYCODE_PERIOD:
		return 190;
	case Common::KEYCODE_SLASH:
		return 191;
	case Common::KEYCODE_BACKQUOTE:
		return 192;
	case Common::KEYCODE_LEFTBRACKET:
		return 219;
	case Common::KEYCODE_BACKSLASH:
		return 220;
	case Common::KEYCODE_RIGHTBRACKET:
		return 221;
	case Common::KEYCODE_QUOTE:
		return 222;
	default:
		return 0;
	}
}

/** The scan codes of the keys of a PC, as in bits 16-23 of the messages. */
byte scanCode(byte key) {
	static const char row1[] = "QWERTYUIOP", row2[] = "ASDFGHJKL", row3[] = "ZXCVBNM";
	for (int i = 0; row1[i]; i++)
		if (row1[i] == key)
			return 0x10 + i;
	for (int i = 0; row2[i]; i++)
		if (row2[i] == key)
			return 0x1e + i;
	for (int i = 0; row3[i]; i++)
		if (row3[i] == key)
			return 0x2c + i;
	if (key >= '1' && key <= '9')
		return key - '1' + 2;
	if (key >= 0x70 && key <= 0x79)
		return key - 0x70 + 0x3b;
	switch (key) {
	case '0':
		return 0x0b;
	case 8:
		return 0x0e;
	case 9:
		return 0x0f;
	case 13:
		return 0x1c;
	case 16:
		return 0x2a;
	case 17:
		return 0x1d;
	case 18:
		return 0x38;
	case 27:
		return 1;
	case 32:
		return 0x39;
	case 33:
		return 0x49;
	case 34:
		return 0x51;
	case 35:
		return 0x4f;
	case 36:
		return 0x47;
	case 37:
		return 0x4b;
	case 38:
		return 0x48;
	case 39:
		return 0x4d;
	case 40:
		return 0x50;
	case 45:
		return 0x52;
	case 46:
		return 0x53;
	default:
		return 0;
	}
}

void Windows::pushEvent(const Common::Event &e) {
	const bool alt = _keys[18];
	switch (e.type) {
	case Common::EVENT_KEYDOWN:
	case Common::EVENT_KEYUP: {
		const byte k = virtualKey(e.kbd);
		if (!k)
			break;
		const bool down = e.type == Common::EVENT_KEYDOWN, was = _keys[k];
		const bool extended = (k >= 33 && k <= 40) || k == 45 || k == 46;
		const uint32 l = 1 | (scanCode(k) << 16) | (extended ? 0x1000000 : 0) | (alt ? 0x20000000 : 0) | (was ? 0x40000000 : 0) | (down ? 0 : 0x80000000);
		_keys[k] = down;
		_pressed[k] = _pressed[k] || down;
		const bool system = k == 18 || (alt && !_keys[17]);
		postMessage(_window, (system ? 0x104 : 0x100) + (down ? 0 : 1), k, l);
		break;
	}
	case Common::EVENT_MOUSEMOVE:
	case Common::EVENT_LBUTTONDOWN:
	case Common::EVENT_LBUTTONUP:
	case Common::EVENT_RBUTTONDOWN:
	case Common::EVENT_RBUTTONUP:
	case Common::EVENT_MBUTTONDOWN:
	case Common::EVENT_MBUTTONUP: {
		_mouse.x = e.mouse.x;
		_mouse.y = e.mouse.y;
		uint32 m = 0x200;
		int button = 0;
		bool down = false;
		if (e.type == Common::EVENT_LBUTTONDOWN || e.type == Common::EVENT_LBUTTONUP) {
			button = 1;
			down = e.type == Common::EVENT_LBUTTONDOWN;
			_mouse.left = down;
			m = 0x201;
		} else if (e.type == Common::EVENT_RBUTTONDOWN || e.type == Common::EVENT_RBUTTONUP) {
			button = 2;
			down = e.type == Common::EVENT_RBUTTONDOWN;
			_mouse.right = down;
			m = 0x204;
		} else if (e.type != Common::EVENT_MOUSEMOVE) {
			button = 3;
			down = e.type == Common::EVENT_MBUTTONDOWN;
			_mouse.middle = down;
			m = 0x207;
		}
		if (button) {
			if (!down) {
				m++;
			} else if (_clickButton == button && now() - _lastClick < 500) {
				m += 2;
				_clickButton = 0;
			} else {
				_clickButton = button;
				_lastClick = now();
			}
			const int k = button == 1 ? 1 : button == 2 ? 2 : 4;
			_keys[k] = down;
			_pressed[k] = _pressed[k] || down;
		} else {
			// One message for all movements.
			for (Common::List<Message>::iterator i = _messages.begin(); i != _messages.end();) {
				if (i->message == 0x200)
					i = _messages.erase(i);
				else
					++i;
			}
		}
		const uint32 w = (_mouse.left ? 1 : 0) | (_mouse.right ? 2 : 0) | (_keys[16] ? 4 : 0) | (_keys[17] ? 8 : 0) | (_mouse.middle ? 16 : 0);
		postMessage(_window, m, w, ((uint32)(uint16)e.mouse.y << 16) | (uint16)e.mouse.x);
		break;
	}
	case Common::EVENT_QUIT:
	case Common::EVENT_RETURN_TO_LAUNCHER:
		_cpu.quit();
		break;
	default:
		break;
	}
}

void Windows::pollEvents() {
	Common::Event e;
	while (_system->getEventManager()->pollEvent(e))
		if (_realInput || e.type == Common::EVENT_QUIT || e.type == Common::EVENT_RETURN_TO_LAUNCHER)
			pushEvent(e);
}

// The screen.

void Windows::setMode(int w, int h, int depth) {
	_screenW = w;
	_screenH = h;
	_screenDepth = depth;
	const Graphics::PixelFormat format = depth == 16 ? Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0) : Graphics::PixelFormat(4, 8, 8, 8, 0, 16, 8, 0, 0);
	initGraphics(w, h, &format);
	if (_system->getScreenFormat() != format)
		error("The screen has no %d-bit mode", depth);
}

void Windows::present() {
	_dirty = false;
	_lastPresent = now();
	if (_primary.pixels && _primary.depth == _screenDepth)
		_system->copyRectToScreen(_cpu.pointer(_primary.pixels, _primary.pitch * _primary.h), _primary.pitch, 0, 0,
				MIN(_primary.w, _screenW), MIN(_primary.h, _screenH));
	_system->updateScreen();
	if (_listener)
		_listener->onFrame();
}

} // End of namespace Host
} // End of namespace TexMurphy
