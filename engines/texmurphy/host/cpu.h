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

#ifndef TEXMURPHY_HOST_CPU_H
#define TEXMURPHY_HOST_CPU_H

#include "common/array.h"
#include "common/endian.h"
#include "common/func.h"
#include "common/hashmap.h"
#include "common/scummsys.h"
#include "common/str.h"

namespace TexMurphy {
namespace Host {

/** What a program asks for: a system call or a replaced function. */
class CallHandler {
public:
	virtual ~CallHandler() {}
	virtual void hostCall(uint32 id) = 0;
	/** Called after some thousand instructions. */
	virtual void pause() = 0;
	/** Does a call that only looks at something, while the program is tried. False: it does more. */
	virtual bool look(uint32) { return false; }
	/** HLT: nothing is done until there is an interrupt. */
	virtual void halt() {}
	// The rest is only for programs with segments. False: not known.
	virtual bool interrupt(byte) { return false; }
	virtual bool readPort(uint16, int, uint32 &) { return false; }
	virtual bool writePort(uint16, int, uint32) { return false; }
	/** Where the segment starts. */
	virtual bool selector(uint16, uint32 &) { return false; }
	/** Its limit and its access rights as LSL and LAR give them. */
	virtual bool segment(uint16, uint32 &, uint32 &) { return false; }
};

/**
 * An interpreter for 32-bit programs of the Pentium, in one flat block of memory; with segments
 * if the program has them. What an interrupt, a port or a selector is, the handler knows.
 * Anything that it does not know stops the engine with the address.
 */
class CPU {
public:
	enum Register {
		kEAX, kECX, kEDX, kEBX, kESP, kEBP, kESI, kEDI
	};
	enum Segment {
		kES, kCS, kSS, kDS, kFS, kGS
	};
	static const uint32 kLowest = 0x10000;        ///< Without segments, everything below this is not there.
	static const byte kCallOpcode = 0xf1;         ///< Followed by the number of the call.
	static const uint32 kReturnCall = 0xffffffff;

	CPU(uint32 memorySize, CallHandler *handler, uint32 returnStub = 0x10000, bool segmented = false);
	~CPU();

	// Memory.
	uint32 memorySize() const { return _size; }
	byte *pointer(uint32 address, uint32 size = 1) {
		_probeFailed = true;
		check(address, size);
		return _mem + address;
	}
	byte read8(uint32 a) {
		check(a, 1);
		return _mem[a];
	}
	uint16 read16(uint32 a) {
		check(a, 2);
		return READ_LE_UINT16(_mem + a);
	}
	uint32 read32(uint32 a) {
		check(a, 4);
		return READ_LE_UINT32(_mem + a);
	}
	void write8(uint32 a, byte v) {
		check(a, 1);
		if (_probe)
			keep(a, 1);
		_mem[a] = v;
	}
	void write16(uint32 a, uint16 v) {
		check(a, 2);
		if (_probe)
			keep(a, 2);
		WRITE_LE_UINT16(_mem + a, v);
	}
	void write32(uint32 a, uint32 v) {
		check(a, 4);
		if (_probe)
			keep(a, 4);
		WRITE_LE_UINT32(_mem + a, v);
	}
	float readFloat(uint32 a) {
		check(a, 4);
		return READ_LE_FLOAT32(_mem + a);
	}
	void push(uint32 v) {
		_r[kESP] -= 4;
		write32(_r[kESP] + _base[kSS], v);
	}
	uint32 pop() {
		const uint32 v = read32(_r[kESP] + _base[kSS]);
		_r[kESP] += 4;
		return v;
	}

	/** Write the code that makes a call to the handler. */
	void writeCall(uint32 address, uint32 id);

	/** Run a function of the program; the arguments are on the stack already. */
	void callFunction(uint32 address);
	/** The same with arguments, and everything but EAX as before. */
	uint32 call(uint32 address, const uint32 *args, int count, uint32 ecx = 0);
	/** Run some instructions of a thread that is loaded. */
	void runSlice(int instructions);
	/** Let the current slice end. */
	void endSlice() { _sliceEnd = true; }
	/** How deep calls from the handler are nested. */
	int depth() const { return _depth; }
	/** Stop everything. */
	void quit() { _quit = true; }
	bool hasQuit() const { return _quit; }

	/** Everything that belongs to a thread. */
	struct State {
		uint32 r[8], eip, fs;
		bool cf, df;
		uint32 result, overflow, aux;
		byte parity;
		double st[8];
		int top;
		uint16 control, status;
	};
	State save() const;
	void restore(const State &s);

	uint32 _r[8];
	uint32 _eip; ///< Linear.
	uint32 _fs; ///< Where the segment FS starts, without segments.

	// With segments.
	uint16 selector(int segment) const { return _selector[segment]; }
	uint32 base(int segment) const { return _base[segment]; }
	void setSelector(int segment, uint16 selector);
	/** The base of a segment has changed. */
	void updateBases();
	bool interruptsOn() const { return _if; }
	void setInterrupts(bool on);
	/** Go to an interrupt handler, with what it needs to come back. */
	void enterInterrupt(uint16 selector, uint32 offset);
	/** The instructions so far. */
	uint64 count() const { return _count - _budget; }
	/** Where the current instruction starts. */
	uint32 start() const { return _start; }
	/** The registers and the last jumps. */
	Common::String describe() const;
	void pushAll();
	void popAll();
	/** Call pause() soon. */
	void pauseSoon(int instructions);
	/**
	 * Run up to that many instructions, to see if the program only waits: it comes back to the
	 * same place with the same registers and the same memory.
	 */
	bool isWaiting(int instructions);
	bool isProbing() const { return _probe; }
	/** What was done now can have an effect. */
	void failProbe() { _probeFailed = true; }
	/** For tests: how often each address is reached when the time of the program is over. */
	typedef Common::HashMap<uint32, uint32> Profile;
	Profile *_profile = nullptr;
	Common::String stopProfile();
	uint32 flags() const;
	void setFlags(uint32 f);
	bool _cf; ///< The carry flag.
	void setZero(bool z) { _result = z ? 0 : 1; }

	double &st(int i) { return _st[(_top + i) & 7]; }
	void fpush(double v) { _st[_top = (_top - 1) & 7] = v; }
	double fpop() {
		const double v = _st[_top];
		_top = (_top + 1) & 7;
		return v;
	}

	/** A result, with the precision that the program has set. */
	double round(double v) const { return (_control & 0x300) ? v : toSingle(v); }
	float toSingle(double v) const;

	uint64 instructions() const { return _count; }
	[[noreturn]] void fail(const char *what, uint32 value);

private:
	byte *_mem;
	uint32 _size, _lowest, _stub;
	const bool _segmented;
	uint16 _selector[6];
	uint32 _base[6], _otherFlags;
	bool _if;
	int _override;
	CallHandler *_handler;
	int _depth, _budget;
	bool _returned, _sliceEnd, _quit;
	uint64 _count;
	uint32 _trail[16]; ///< The last jumps.
	uint _trailAt;

	struct Kept {
		uint32 address, size, value;
	};
	bool _probe = false, _probeFailed = false, _probePaused = false;
	Common::Array<Kept> _kept; ///< What was in the memory before.
	uint32 valueAt(uint32 a, uint32 size) const {
		return size == 4 ? READ_LE_UINT32(_mem + a) : size == 2 ? READ_LE_UINT16(_mem + a) : _mem[a];
	}
	void putValue(uint32 a, uint32 size, uint32 v) {
		if (size == 4)
			WRITE_LE_UINT32(_mem + a, v);
		else if (size == 2)
			WRITE_LE_UINT16(_mem + a, v);
		else
			_mem[a] = (byte)v;
	}
	void keep(uint32 a, uint32 size) {
		const Kept k = {a, size, valueAt(a, size)};
		_kept.push_back(k);
	}
	bool memoryIsAsBefore();

	// Flags: from the last results, with 8 and 16 bits moved to the top.
	bool _df;
	uint32 _result, _overflow;
	uint32 _aux; ///< Bit 4 is the carry out of bit 3.
	byte _parity;

	double _st[8];
	int _top;
	uint16 _control, _status;

	// The operand of the current instruction.
	int _reg, _rm;
	bool _isReg;
	uint32 _ea, _offset, _segment, _start;

	void check(uint32 a, uint32 n) {
		if (n > _size - _lowest || a - _lowest > _size - _lowest - n)
			fail("memory access", a);
	}
	void run();
	void step();
	void stepExtended(bool o16);
	void stepFloat(byte op);
	void stepSegmented(byte op, bool o16, int rep);
	void loadFar(int segment, bool o16);
	void farJump(uint16 selector, uint32 offset, bool call);
	void string(byte op, bool o16, int rep);

	byte fetch8() { return read8(_eip++); }
	uint16 fetch16() {
		_eip += 2;
		return read16(_eip - 2);
	}
	uint32 fetch32() {
		_eip += 4;
		return read32(_eip - 4);
	}
	void modrm();
	void jump(uint32 to) {
		_trail[_trailAt++ & 15] = _start;
		_eip = to;
	}

	template<typename T> T getReg(int n) const;
	template<typename T> void setReg(int n, T v);
	template<typename T> T getMem(uint32 a);
	template<typename T> void setMem(uint32 a, T v);
	template<typename T> T getRM() { return _isReg ? getReg<T>(_rm) : getMem<T>(_ea); }
	template<typename T> void setRM(T v) {
		if (_isReg)
			setReg<T>(_rm, v);
		else
			setMem<T>(_ea, v);
	}
	template<typename T> void logic(T v);
	template<typename T> T add(T a, T b, bool carry);
	template<typename T> T sub(T a, T b, bool carry);
	template<typename T> T alu(int op, T a, T b);
	template<typename T> void aluRM(int op, T b);
	template<typename T> T shift(int op, T v, int n);
	template<typename T> void group3();
	template<typename T> void group5();
	template<typename T> void multiply(T a, T b);
	bool condition(int c) const;
	bool zero() const { return _result == 0; }
	bool sign() const { return (_result >> 31) != 0; }
	bool over() const { return (_overflow >> 31) != 0; }
	bool even() const;

	double roundInt(double v) const;
	double arith(int op, double a, double b);
	void compare(double a, double b);
	void floatRegister(byte op, int sub);
	void floatMemory(byte op);
	int64 toInt(double v, int64 low, int64 high);
};

} // End of namespace Host
} // End of namespace TexMurphy

#endif
