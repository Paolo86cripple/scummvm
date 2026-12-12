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

#ifndef TEXMURPHY_HOST_DOS_H
#define TEXMURPHY_HOST_DOS_H

#include "common/array.h"
#include "common/hashmap.h"
#include "common/rect.h"
#include "common/str.h"

#include "texmurphy/host/cpu.h"
#include "texmurphy/host/files.h"
#include "texmurphy/host/pc.h"

class OSystem;

namespace Common {
struct Event;
}

namespace TexMurphy {
namespace Host {

class Dos;

typedef void (*DosFunction)(Dos &d);

/** Gets control while a program for DOS runs. */
class DosListener {
public:
	virtual ~DosListener() {}
	virtual void onService() = 0;
	/** The next picture of a movie will be drawn. */
	virtual void onMovieFrame() {}
};

/** A mode of the screen. */
struct VideoMode {
	uint16 number;
	uint16 w, h;
	bool linear; ///< All of it at A0000.
};

/**
 * A PC with DOS and the DOS extender DOS/4GW (DPMI), as far as a program of 1996 needs it: the
 * interrupts 10h, 11h, 12h, 15h, 16h, 1Ah, 21h, 2Fh, 31h, 33h and the hardware of pc.h.
 */
class Dos : public CallHandler, public Files {
public:
	/** The objects of the program are at their addresses in the file plus this. */
	static const uint32 kProgram = 0x400000;
	/** The selector of all memory. */
	static const uint16 kFlat = 0x170;

	Dos(OSystem *system, const Common::FSNode &folder, const Common::String &savePrefix, const char *root);
	~Dos() override;

	CPU &cpu() { return _cpu; }
	Pc &pc() { return _pc; }
	void setListener(DosListener *l) { _listener = l; }
	DosListener *listener() { return _listener; }
	/** Load a program in the format LE. */
	bool load(const Common::String &name);
	void run();

	/** Replace a function of the program; the address is that in the file. */
	void replace(uint32 address, const char *name, DosFunction function);
	/**
	 * Run the program's own functions too, and compare all memory and registers. For tests: interrupts
	 * are off meanwhile. Not all calls, because it takes long.
	 */
	void checkReplaced(bool check) { _check = check; }
	/** Call the function of the program that is replaced. */
	void callOriginal(uint32 address);
	/** The function whose replacement runs. */
	uint32 hookAddress() const { return _hookAddress; }
	uint32 hookReturn() const { return _hookReturn; }

	// The screen and input.
	const VideoMode *videoMode() const { return _mode; }
	/** What is visible, 8 bits for each pixel. */
	const byte *screen(int &pitch);
	void palette(byte *rgb) const;
	void present();
	void setRealInput(bool real) { _realInput = real; }
	void pushEvent(const Common::Event &event);
	void moveMouse(int dx, int dy);
	void setMouse(int x, int y);
	void setButton(int button, bool down);
	Common::Point mouse() const { return Common::Point(_mouseX, _mouseY); }
	/** What the program has printed. */
	const Common::String &printed() const { return _printed; }

	void hostCall(uint32 id) override;
	void pause() override;
	bool interrupt(byte n) override;
	void halt() override;
	bool readPort(uint16 port, int size, uint32 &v) override;
	bool writePort(uint16 port, int size, uint32 v) override;
	bool selector(uint16 selector, uint32 &base) override;
	bool segment(uint16 selector, uint32 &limit, uint32 &rights) override;

private:
	/** The registers of an interrupt, from protected or from real mode. */
	struct Regs {
		uint32 a, b, c, d, si, di, bp;
		uint16 ds, es, fs, gs;
		bool real, carry, zero, zeroChanged;

		byte al() const { return (byte)a; }
		byte ah() const { return (byte)(a >> 8); }
		byte bl() const { return (byte)b; }
		byte bh() const { return (byte)(b >> 8); }
		byte cl() const { return (byte)c; }
		byte ch() const { return (byte)(c >> 8); }
		byte dl() const { return (byte)d; }
		byte dh() const { return (byte)(d >> 8); }
		uint16 ax() const { return (uint16)a; }
		uint16 bx() const { return (uint16)b; }
		uint16 cx() const { return (uint16)c; }
		uint16 dx() const { return (uint16)d; }
		void ax(uint16 v) { a = (a & 0xffff0000) | v; }
		void bx(uint16 v) { b = (b & 0xffff0000) | v; }
		void cx(uint16 v) { c = (c & 0xffff0000) | v; }
		void dx(uint16 v) { d = (d & 0xffff0000) | v; }
		void al(byte v) { a = (a & 0xffffff00) | v; }
		void ah(byte v) { a = (a & 0xffff00ff) | (v << 8); }
		void bl(byte v) { b = (b & 0xffffff00) | v; }
		void bh(byte v) { b = (b & 0xffff00ff) | (v << 8); }
		void dl(byte v) { d = (d & 0xffffff00) | v; }
		void dh(byte v) { d = (d & 0xffff00ff) | (v << 8); }
	};
	struct Descriptor {
		uint32 base, limit;
		uint16 rights;
		bool used;
	};
	struct Vector {
		uint16 selector;
		uint32 offset;
	};
	/** A part of the memory that is given out in blocks. */
	class Heap {
	public:
		Heap(uint32 start, uint32 end) : _start(start), _end(end) {}
		uint32 allocate(uint32 size);
		bool release(uint32 address);
		bool resize(uint32 address, uint32 size);
		uint32 largest() const;
		uint32 sizeOf(uint32 address) const;

	private:
		struct Block {
			uint32 start, size;
		};
		uint32 _start, _end;
		Common::Array<Block> _blocks; ///< Those in use, in their order.
	};
	struct Hook {
		uint32 address;
		const char *name;
		DosFunction function;
		byte original[5];
		uint32 calls, checks, differences;
	};

	OSystem *_system;
	CPU _cpu;
	Pc _pc;
	DosListener *_listener;
	Common::Array<Hook> _hooks;
	Common::HashMap<uint32, uint> _hookAt;
	uint32 _hookAddress, _hookReturn;
	bool _check;
	void check(uint n);

	// Protected mode.
	Common::Array<Descriptor> _descriptors;
	Vector _vectors[256], _exceptions[32];
	uint32 _realVectors[256];
	Heap _low, _high;
	uint16 newDescriptors(int n);
	Descriptor *descriptor(uint16 selector);
	uint16 descriptorFor(uint32 base, uint32 limit, uint16 rights = 0x40f2);
	uint32 address(const Regs &r, uint16 segment, uint32 offset);
	Common::String text(uint32 address, char end = 0);
	Vector defaultVector(byte n) const;
	void interruptRegs(Regs &r);
	void applyRegs(const Regs &r);
	void service(byte n, Regs &r);
	/** The interrupt has to be called again later. */
	void retry();
	// When the program waits, the host can rest.
	bool _idle, _watchesBeam;
	uint32 _idleSince, _probeTime;
	uint64 _nextProbe;
	void rest();
	bool _retry;
	void unknown(byte n, const Regs &r);

	void dpmi(Regs &r);
	void simulate(Regs &r);

	// DOS.
	Common::Array<Object *> _handles;
	uint32 _dta;
	uint16 _psp, _pspSelector;
	byte _drive;
	byte _exitCode;
	Common::Array<FileSearch *> _searches;
	Common::String _printed;
	uint32 _dateOffset;
	void dos(Regs &r);
	int newHandle(Object *o);
	File *file(const Regs &r);
	void fail(Regs &r, uint16 code);
	void findNext(Regs &r);
	void print(const Common::String &s);

	// Graphics.
	const VideoMode *_mode;
	bool _linear; ///< The program uses the linear frame buffer.
	uint32 _bank, _pitch, _displayStart;
	bool _initialized;
	uint32 _lastPresent;
	Common::Array<byte> _shown;
	void video(Regs &r);
	void vesa(Regs &r);
	void setMode(const VideoMode *m, bool clear);
	void setBank(uint32 bank);

	// Keyboard.
	uint32 _lastPoll;
	bool _realInput;
	void pollEvents();
	void keyInterrupt();
	void addKey(uint16 key);
	void keyboard(Regs &r);

	// The mouse.
	int _mouseX, _mouseY, _minX, _maxX, _minY, _maxY, _mickeyX, _mickeyY, _buttons, _hidden;
	int _ratioX, _ratioY, _restX, _restY;
	struct Press {
		int count, x, y;
	} _presses[3], _releases[3];
	uint16 _handlerMask;
	Vector _handler;
	uint16 _handlerEvents;
	void mouseService(Regs &r);
	void resetMouse();

	void multiplex(Regs &r);
};

/** The scan code of a key, with 0xe000 for those of the second set. */
uint16 pcScanCode(int keycode);
/** The same for the keys of Windows, which the tests use. */
uint16 pcScanCodeOfWindows(int vk);

} // End of namespace Host
} // End of namespace TexMurphy

#endif
