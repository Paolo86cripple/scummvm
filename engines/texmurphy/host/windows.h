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

#ifndef TEXMURPHY_HOST_WINDOWS_H
#define TEXMURPHY_HOST_WINDOWS_H

#include "common/array.h"
#include "common/fs.h"
#include "common/hashmap.h"
#include "common/hash-str.h"
#include "common/list.h"
#include "common/str.h"

#include "texmurphy/host/cpu.h"
#include "texmurphy/host/files.h"

class OSystem;

namespace Common {
struct Event;
}

namespace TexMurphy {
namespace Host {

class Windows;

typedef uint32 (*Function)(Windows &w);

/** A system call. */
struct Api {
	const char *name;
	int args; ///< How many; -1 if the caller removes them.
	Function function;
};

class Event : public Object {
public:
	bool manual, set;
};

class Semaphore : public Object {
public:
	uint32 count, most;
};

class Thread : public Object {
public:
	CPU::State state;
	uint32 id, wake;
	int suspended, priority;
	uint32 section; ///< The critical section that it waits for.
	bool finished, waiting;
	uint32 end;
	Common::Array<uint32> tls;
};

struct Message {
	uint32 window, message, wParam, lParam, time;
	int16 x, y;
};

struct MouseState {
	int16 x, y;
	bool left, right, middle;
};

/** A picture in the memory of the program. */
struct Picture {
	uint32 pixels, pitch;
	int w, h, depth;
};

/** Gets what the program does that has to be seen. */
class Listener {
public:
	virtual ~Listener() {}
	virtual void onService() = 0;
	/** The program looks for messages. */
	virtual void onIdle() = 0;
	virtual void onFrame() = 0;
};

/** The part of Windows that a program of 1998 needs. */
class Windows : public CallHandler, public Files {
public:
	Windows(OSystem *system, const Common::FSNode &folder, const Common::String &savePrefix);
	~Windows() override;

	CPU &cpu() { return _cpu; }
	void setListener(Listener *l) { _listener = l; }

	/** Add functions of a library. */
	void addLibrary(const char *name, const Api *api, int count);
	/** Load an EXE or a DLL at a new address; 0 if there is none. */
	uint32 loadModule(const Common::String &name, uint32 base = 0);
	/** Run the main program. */
	void run(uint32 module);
	/** The same for a DLL, and start it. */
	uint32 loadLibrary(const Common::String &name);
	uint32 entryPoint(uint32 module);
	uint32 exportAddress(uint32 module, const Common::String &name);
	/** Make a function for a table of the program. */
	uint32 makeFunction(const char *name, int args, Function function) { return stub(addCall("program", name, args, function)); }
	/** Replace a function of the program. */
	void replace(uint32 address, const char *name, int args, Function function);
	/** Make an object with functions. */
	uint32 newInterface(const Api *api, int count, uint32 extra = 0);

	// For the functions.
	uint32 arg(int n) { return _cpu.read32(_cpu._r[CPU::kESP] + 4 + n * 4); }
	Common::String text(uint32 address);
	void setText(uint32 address, const Common::String &s, uint32 size);
	uint32 call(uint32 address, uint32 a = 0, uint32 b = 0, uint32 c = 0, uint32 d = 0, int count = 4);
	uint32 allocate(uint32 size);
	void release(uint32 address);
	uint32 allocatedSize(uint32 address);
	uint32 addObject(Object *o);
	Object *object(uint32 handle);
	void closeObject(uint32 handle);
	uint32 now();
	/** For tests: how fast the time passes, from now on. */
	void setSpeed(uint32 speed);
	/** For tests: nothing happened since then, in real time. */
	void stopTime(uint32 since);
	/** Let time pass, with input, timers, threads and the screen. */
	void service();
	/** The same if it did not happen in this millisecond. */
	void poll();
	/**
	 * Let others run until something has changed. If this returns false, then the function
	 * has to end at once; it will be called again.
	 */
	bool block();
	/** When a wait is over that began with the first call of this before endWait(). */
	uint32 waitEnd(uint32 time);
	void endWait();
	void sleep(uint32 time);
	uint32 currentThread() const { return _thread ? _thread->id : 1; }
	Thread *thread(uint32 handle);
	void exitThread();
	/** The thread waits for a critical section, or no longer. */
	void setSection(uint32 section);
	/** A critical section is free. */
	void sectionFree(uint32 section);
	uint32 tls(uint32 i);
	void setTls(uint32 i, uint32 v);
	uint32 findModule(const Common::String &name);
	Common::String moduleName(uint32 module);
	void exitProgram() { _cpu.quit(); }
	void unknown(const char *what);

	// Resources.
	uint32 findResource(uint32 module, uint32 type, uint32 name);
	uint32 resourceData(uint32 module, uint32 entry) { return module + _cpu.read32(entry); }
	uint32 resourceSize(uint32 entry) { return _cpu.read32(entry + 4); }
	Common::String resourceString(uint32 module, uint32 id);

	// Windows and input.
	void postMessage(uint32 window, uint32 message, uint32 wParam, uint32 lParam);
	void postMessageFirst(uint32 window, uint32 message, uint32 wParam, uint32 lParam);
	uint32 sendMessage(uint32 window, uint32 message, uint32 wParam, uint32 lParam);
	bool takeMessage(uint32 address, uint32 window, uint32 first, uint32 last, bool remove);
	void setRealInput(bool real) { _realInput = real; }
	void idle();
	void pushEvent(const Common::Event &event);
	void setTimer(uint32 window, uint32 id, uint32 period, uint32 proc);
	bool killTimer(uint32 window, uint32 id);
	uint32 addSystemTimer(uint32 period, uint32 proc, uint32 user, bool repeat);
	void killSystemTimer(uint32 id);
	uint32 newThread(uint32 start, uint32 param, uint32 stack, bool suspended);

	// The screen.
	void setMode(int w, int h, int depth);
	void setPrimary(const Picture &p) { _primary = p; }
	const Picture &primary() const { return _primary; }
	void touch() { _dirty = true; }
	/** Wait until the screen can show another picture. */
	void waitForRefresh();
	uint32 _flips = 0; ///< For tests.
	bool hasMessage(uint32 window, uint32 first, uint32 last) const;
	uint32 _lastFlip = 0;
	bool _flipped = false; ///< There is a new picture, which a screen would show for some time.
	void present();

	OSystem *_system;
	uint32 _module;
	uint32 _primarySurface;
	uint32 _windowClass, _windowProc, _window, _cursor;
	int _cursorCount, _screenW, _screenH, _screenDepth;
	MouseState _mouse;
	bool _drawing; // a frame of the scene is being drawn
	bool _keys[256], _pressed[256];
	uint32 _commandLine, _lastError;
	Common::Array<uint32> _tls;
	Common::Array<uint32> _waves;
	Object *_player; ///< The movie, if one is open.

	void hostCall(uint32 id) override;
	bool look(uint32 id) override;
	void pause() override;

private:
	struct Call {
		const char *library, *name;
		int args;
		Function function;
	};
	struct Library {
		Common::String name;
		Common::HashMap<Common::String, int, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> calls;
	};
	struct Module {
		Common::String name;
		uint32 base, size;
	};
	struct Timer {
		uint32 window, id, period, next, proc, user;
		bool system, repeat;
	};

	CPU _cpu;
	Listener *_listener;
	Common::Array<Call> _calls;
	Common::Array<uint32> _stubs;
	Common::Array<Library> _libraries;
	Common::Array<Module> _modules;
	Common::HashMap<uint32, uint32> _tables;
	uint32 _nextStub, _nextModule, _heapTop;
	Common::HashMap<uint32, uint32> _free; ///< Free blocks, by size.
	Common::Array<Object *> _objects;
	Common::List<Message> _messages;
	Common::List<Timer> _timers;
	Common::Array<Thread *> _threads;
	Thread *_thread;
	uint32 _nextRefresh = 0;
	// When the program waits, the host can rest.
	bool _looking = false;
	uint32 _probeTime = 10000;
	uint64 _nextProbe = 0;
	void rest();
	uint32 _nextTimer, _nextThread, _lastClick, _lastPresent, _lastService, _timeBase, _timeReal, _timeSpeed;
	int _clickButton;
	bool _retry, _blocked, _inService, _dirty, _realInput;
	Picture _primary;

	int addCall(const char *library, const char *name, int args, Function function);
	uint32 stub(int call);
	uint32 import(const Common::String &library, const Common::String &name);
	void fixImports(uint32 base);
	void runTimers();
	void runThread(Thread *t);
	void runThreads();
	void pollEvents();
};

#define API_COUNT(a) ((int)(sizeof(a) / sizeof(a[0])))

// The libraries.
/** The scan codes of the keys of a PC, as in bits 16-23 of the messages. */
byte scanCode(byte key);

void addKernel(Windows &w);
void addUser(Windows &w);
void addDraw(Windows &w);
void addMedia(Windows &w);
void addCrt(Windows &w);
/** The formats of wsprintf and sprintf. */
uint32 formatText(Windows &w, uint32 to, uint32 format, uint32 args);
void serviceWaves(Windows &w);

} // End of namespace Host
} // End of namespace TexMurphy

#endif
