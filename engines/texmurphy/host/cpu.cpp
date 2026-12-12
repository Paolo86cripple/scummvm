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

#include "texmurphy/host/cpu.h"

#include "common/debug.h"
#include "common/str.h"
#include "common/textconsole.h"
#include "common/util.h"

#include <math.h>

namespace TexMurphy {
namespace Host {

enum {
	kPauseAfter = 20000
};

CPU::CPU(uint32 memorySize, CallHandler *handler, uint32 returnStub, bool segmented) : _size(memorySize), _lowest(segmented ? 0 : kLowest),
		_stub(returnStub), _segmented(segmented), _otherFlags(0), _if(true), _override(-1), _handler(handler), _depth(0), _budget(kPauseAfter),
		_returned(false), _sliceEnd(false), _quit(false), _count(kPauseAfter), _trailAt(0) {
	_mem = (byte *)calloc(memorySize, 1);
	if (!_mem)
		error("Out of memory");
	memset(_trail, 0, sizeof(_trail));
	memset(_selector, 0, sizeof(_selector));
	memset(_base, 0, sizeof(_base));
	_offset = 0;
	State s;
	memset(&s, 0, sizeof(s));
	s.control = 0x27f;
	restore(s);
	_segment = _start = _ea = 0;
	_reg = _rm = 0;
	_isReg = false;
	writeCall(_stub, kReturnCall);
}

CPU::~CPU() {
	free(_mem);
}

void CPU::writeCall(uint32 address, uint32 id) {
	write8(address, kCallOpcode);
	write32(address + 1, id);
}

CPU::State CPU::save() const {
	State s;
	memcpy(s.r, _r, sizeof(_r));
	memcpy(s.st, _st, sizeof(_st));
	s.eip = _eip;
	s.fs = _fs;
	s.cf = _cf;
	s.df = _df;
	s.result = _result;
	s.overflow = _overflow;
	s.aux = _aux;
	s.parity = _parity;
	s.top = _top;
	s.control = _control;
	s.status = _status;
	return s;
}

void CPU::restore(const State &s) {
	memcpy(_r, s.r, sizeof(_r));
	memcpy(_st, s.st, sizeof(_st));
	_eip = s.eip;
	_fs = s.fs;
	_cf = s.cf;
	_df = s.df;
	_result = s.result;
	_overflow = s.overflow;
	_aux = s.aux;
	_parity = s.parity;
	_top = s.top;
	_control = s.control;
	_status = s.status;
}

Common::String CPU::describe() const {
	Common::String text = Common::String::format("at %08x\nEAX %08x ECX %08x EDX %08x EBX %08x ESP %08x EBP %08x ESI %08x EDI %08x\njumps",
			_start, _r[0], _r[1], _r[2], _r[3], _r[4], _r[5], _r[6], _r[7]);
	for (int i = 0; i < 16; i++)
		text += Common::String::format(" %08x", _trail[(_trailAt + i) & 15]);
	text += "\nstack";
	for (uint i = 0; i < 64; i++)
		if (_r[kESP] >= _lowest && _r[kESP] + i * 4 + 4 <= _size)
			text += Common::String::format(" %08x", READ_LE_UINT32(_mem + _r[kESP] + i * 4));
	if (_segmented)
		text += Common::String::format("\nES %04x CS %04x (base %08x) SS %04x DS %04x FS %04x GS %04x", _selector[0], _selector[1], _base[1], _selector[2], _selector[3], _selector[4], _selector[5]);
	return text;
}

void CPU::fail(const char *what, uint32 value) {
	warning("%s", describe().c_str());
	error("Program stopped at %08x: %s %08x", _start, what, value);
}

void CPU::pushAll() {
	const uint32 esp = _r[kESP];
	for (int i = 0; i < 8; i++)
		push(i == 4 ? esp : _r[i]);
}

void CPU::popAll() {
	for (int i = 7; i >= 0; i--) {
		const uint32 v = pop();
		if (i != 4)
			_r[i] = v;
	}
}

void CPU::run() {
	_depth++;
	while (!_returned && !_quit && !_sliceEnd)
		step();
	_depth--;
}

void CPU::callFunction(uint32 address) {
	const uint32 eip = _eip;
	const bool slice = _sliceEnd;
	_sliceEnd = false;
	push(_stub - _base[kCS]);
	_eip = address;
	// A slice can not end inside of this.
	do {
		_returned = false;
		_sliceEnd = false;
		run();
	} while (!_returned && !_quit);
	_returned = false;
	_sliceEnd = slice;
	_eip = eip;
}

uint32 CPU::call(uint32 address, const uint32 *args, int count, uint32 ecx) {
	const State s = save();
	for (int i = count - 1; i >= 0; i--)
		push(args[i]);
	if (ecx)
		_r[kECX] = ecx;
	callFunction(address);
	const uint32 result = _r[kEAX];
	restore(s);
	return result;
}

void CPU::runSlice(int instructions) {
	// count() is _count - _budget, so _count moves with _budget to keep it going on.
	const int budget = _budget;
	_count += instructions - budget;
	_budget = instructions;
	_sliceEnd = false;
	const bool returned = _returned;
	_returned = false;
	run();
	_returned = returned;
	_sliceEnd = false;
	_count -= _budget - budget;
	_budget = budget;
}

// Registers and memory.

template<> inline uint32 CPU::getReg<uint32>(int n) const { return _r[n]; }
template<> inline uint16 CPU::getReg<uint16>(int n) const { return (uint16)_r[n]; }
template<> inline byte CPU::getReg<byte>(int n) const { return n < 4 ? (byte)_r[n] : (byte)(_r[n - 4] >> 8); }
template<> inline void CPU::setReg<uint32>(int n, uint32 v) { _r[n] = v; }
template<> inline void CPU::setReg<uint16>(int n, uint16 v) { _r[n] = (_r[n] & 0xffff0000) | v; }
template<> inline void CPU::setReg<byte>(int n, byte v) {
	if (n < 4)
		_r[n] = (_r[n] & 0xffffff00) | v;
	else
		_r[n - 4] = (_r[n - 4] & 0xffff00ff) | (v << 8);
}
template<> inline uint32 CPU::getMem<uint32>(uint32 a) { return read32(a); }
template<> inline uint16 CPU::getMem<uint16>(uint32 a) { return read16(a); }
template<> inline byte CPU::getMem<byte>(uint32 a) { return read8(a); }
template<> inline void CPU::setMem<uint32>(uint32 a, uint32 v) { write32(a, v); }
template<> inline void CPU::setMem<uint16>(uint32 a, uint16 v) { write16(a, v); }
template<> inline void CPU::setMem<byte>(uint32 a, byte v) { write8(a, v); }

void CPU::modrm() {
	const byte m = fetch8();
	_reg = (m >> 3) & 7;
	_rm = m & 7;
	const int mod = m >> 6;
	_isReg = mod == 3;
	if (_isReg)
		return;
	uint32 a;
	bool stack = false;
	if (_rm == 4) {
		const byte s = fetch8();
		const int index = (s >> 3) & 7, base = s & 7;
		stack = base == 4 || (base == 5 && mod);
		a = base == 5 && mod == 0 ? fetch32() : _r[base];
		if (index != 4)
			a += _r[index] << (s >> 6);
	} else if (_rm == 5 && mod == 0) {
		a = fetch32();
	} else {
		a = _r[_rm];
		stack = _rm == 5;
	}
	if (mod == 1)
		a += (int8)fetch8();
	else if (mod == 2)
		a += fetch32();
	_offset = a;
	_ea = a + (_segmented && stack && _override < 0 ? _base[kSS] : _segment);
}

// Flags.

bool CPU::even() const {
	byte p = _parity;
	p ^= p >> 4;
	p ^= p >> 2;
	p ^= p >> 1;
	return !(p & 1);
}

uint32 CPU::flags() const {
	return (_cf ? 1 : 0) | 2 | (even() ? 4 : 0) | (_aux & 0x10) | (zero() ? 0x40 : 0) | (sign() ? 0x80 : 0) | (_if ? 0x200 : 0) | _otherFlags | (_df ? 0x400 : 0) | (over() ? 0x800 : 0);
}

void CPU::setFlags(uint32 f) {
	_cf = f & 1;
	_df = (f & 0x400) != 0;
	_overflow = f & 0x800 ? 0x80000000 : 0;
	// Zero and sign at the same time can not come from a result.
	if ((f & 0xc0) == 0xc0)
		fail("flags", f);
	_result = f & 0x40 ? 0 : f & 0x80 ? 0x80000000 : 1;
	_parity = f & 4 ? 0 : 1;
	_aux = f;
	if (_segmented) {
		_otherFlags = f & 0x247000;
		setInterrupts((f & 0x200) != 0);
	}
}

void CPU::setInterrupts(bool on) {
	if (on && !_if)
		pauseSoon(1);
	_if = on;
}

void CPU::pauseSoon(int instructions) {
	if (_budget > instructions) {
		_count -= _budget - instructions;
		_budget = instructions;
	}
}

void CPU::setSelector(int segment, uint16 selector) {
	uint32 base = 0;
	if (selector > 3 && !_handler->selector(selector, base))
		fail("selector", selector);
	_selector[segment] = selector;
	_base[segment] = base;
}

void CPU::updateBases() {
	for (int i = 0; i < 6; i++)
		if (_selector[i] > 3)
			_handler->selector(_selector[i], _base[i]);
}

void CPU::enterInterrupt(uint16 selector, uint32 offset) {
	push(flags());
	push(_selector[kCS]);
	push(_eip - _base[kCS]);
	_if = false;
	setSelector(kCS, selector);
	_eip = offset + _base[kCS];
}

void CPU::farJump(uint16 selector, uint32 offset, bool call) {
	if (call) {
		push(_selector[kCS]);
		push(_eip - _base[kCS]);
	}
	setSelector(kCS, selector);
	jump(offset + _base[kCS]);
}

/** LES and the like. */
void CPU::loadFar(int segment, bool o16) {
	modrm();
	if (_isReg)
		fail("far pointer", segment);
	const uint16 selector = read16(_ea + (o16 ? 2 : 4));
	if (o16)
		setReg<uint16>(_reg, read16(_ea));
	else
		_r[_reg] = read32(_ea);
	setSelector(segment, selector);
}

/** The instructions of a program that has segments, or uses the hardware. */
void CPU::stepSegmented(byte op, bool o16, int rep) {
	switch (op) {
	case 0x06:
	case 0x0e:
	case 0x16:
	case 0x1e:
		if (o16) {
			_r[kESP] -= 2;
			write16(_r[kESP] + _base[kSS], _selector[op >> 3]);
		} else {
			push(_selector[op >> 3]);
		}
		break;
	case 0x07:
	case 0x17:
	case 0x1f:
		if (o16) {
			const uint16 v = read16(_r[kESP] + _base[kSS]);
			_r[kESP] += 2;
			setSelector(op >> 3, v);
		} else {
			setSelector(op >> 3, (uint16)pop());
		}
		break;
	case 0x8c:
		modrm();
		if (_reg > 5)
			fail("segment", _reg);
		// All of a register, two bytes in memory.
		if (_isReg && !o16)
			_r[_rm] = _selector[_reg];
		else
			setRM<uint16>(_selector[_reg]);
		break;
	case 0x8e:
		modrm();
		if (_reg == kCS || _reg > 5)
			fail("segment", _reg);
		setSelector(_reg, getRM<uint16>());
		break;
	case 0x6c:
	case 0x6d:
	case 0x6e:
	case 0x6f: {
		const int size = op & 1 ? (o16 ? 2 : 4) : 1;
		for (uint32 n = rep ? _r[kECX] : 1; n; n--) {
			uint32 v = 0;
			if (op < 0x6e) {
				if (!_handler->readPort((uint16)_r[kEDX], size, v))
					fail("port", (uint16)_r[kEDX]);
				for (int i = 0; i < size; i++)
					write8(_r[kEDI] + _base[kES] + i, (byte)(v >> (i * 8)));
				_r[kEDI] += _df ? -size : size;
			} else {
				for (int i = 0; i < size; i++)
					v |= read8(_r[kESI] + _segment + i) << (i * 8);
				if (!_handler->writePort((uint16)_r[kEDX], size, v))
					fail("port", (uint16)_r[kEDX]);
				_r[kESI] += _df ? -size : size;
			}
		}
		if (rep)
			_r[kECX] = 0;
		break;
	}
	case 0x9a:
	case 0xea: {
		if (o16)
			fail("far call", op);
		const uint32 offset = fetch32();
		farJump(fetch16(), offset, op == 0x9a);
		break;
	}
	case 0xc4:
	case 0xc5:
		loadFar(op == 0xc4 ? kES : kDS, o16);
		break;
	case 0xca:
	case 0xcb: {
		const uint16 n = op == 0xca ? fetch16() : 0;
		const uint32 offset = pop();
		const uint16 selector = (uint16)pop();
		_r[kESP] += n;
		farJump(selector, offset, false);
		break;
	}
	case 0xcd: {
		const byte n = fetch8();
		if (!_handler->interrupt(n))
			fail("interrupt", n);
		break;
	}
	case 0xcf: {
		if (o16)
			fail("return from an interrupt of 16 bits", 0);
		const uint32 offset = pop();
		const uint16 selector = (uint16)pop();
		const uint32 f = pop();
		setSelector(kCS, selector);
		jump(offset + _base[kCS]);
		setFlags(f);
		break;
	}
	case 0xe4:
	case 0xe5:
	case 0xec:
	case 0xed: {
		const uint16 port = op < 0xec ? fetch8() : (uint16)_r[kEDX];
		uint32 v = 0;
		if (!_handler->readPort(port, op & 1 ? (o16 ? 2 : 4) : 1, v))
			fail("port", port);
		if (!(op & 1))
			setReg<byte>(0, (byte)v);
		else if (o16)
			setReg<uint16>(0, (uint16)v);
		else
			_r[0] = v;
		break;
	}
	case 0xe6:
	case 0xe7:
	case 0xee:
	case 0xef: {
		const uint16 port = op < 0xee ? fetch8() : (uint16)_r[kEDX];
		if (!_handler->writePort(port, op & 1 ? (o16 ? 2 : 4) : 1, op & 1 ? (o16 ? (uint16)_r[0] : _r[0]) : (byte)_r[0]))
			fail("port", port);
		break;
	}
	case 0xf4: // HLT
		_probeFailed = true;
		_handler->halt();
		pauseSoon(0);
		break;
	case 0xfa:
		_if = false;
		break;
	case 0xfb:
		setInterrupts(true);
		break;
	default:
		fail("opcode", op);
	}
}

bool CPU::condition(int c) const {
	bool r;
	switch (c >> 1) {
	case 0:
		r = over();
		break;
	case 1:
		r = _cf;
		break;
	case 2:
		r = zero();
		break;
	case 3:
		r = _cf || zero();
		break;
	case 4:
		r = sign();
		break;
	case 5:
		r = even();
		break;
	case 6:
		r = sign() != over();
		break;
	default:
		r = zero() || sign() != over();
		break;
	}
	return r != (c & 1);
}

template<typename T>
inline void CPU::logic(T v) {
	_cf = false;
	_overflow = 0;
	_aux = 0;
	_parity = (byte)v;
	_result = (uint32)v << (32 - sizeof(T) * 8);
}

template<typename T>
inline T CPU::add(T a, T b, bool carry) {
	const int s = 32 - sizeof(T) * 8;
	const uint64 sum = (uint64)a + b + (carry ? 1 : 0);
	const T r = (T)sum;
	_cf = (sum >> (sizeof(T) * 8)) != 0;
	_overflow = (uint32)(T)((a ^ r) & (b ^ r)) << s;
	_aux = (uint32)(a ^ b ^ r);
	_parity = (byte)r;
	_result = (uint32)r << s;
	return r;
}

template<typename T>
inline T CPU::sub(T a, T b, bool carry) {
	const int s = 32 - sizeof(T) * 8;
	const T r = (T)(a - b - (carry ? 1 : 0));
	_cf = (uint64)a < (uint64)b + (carry ? 1 : 0);
	_overflow = (uint32)(T)((a ^ b) & (a ^ r)) << s;
	_aux = (uint32)(a ^ b ^ r);
	_parity = (byte)r;
	_result = (uint32)r << s;
	return r;
}

/** Returns the result; for a comparison the first operand. */
template<typename T>
inline T CPU::alu(int op, T a, T b) {
	switch (op) {
	case 0:
		return add<T>(a, b, false);
	case 1:
		a |= b;
		break;
	case 2:
		return add<T>(a, b, _cf);
	case 3:
		return sub<T>(a, b, _cf);
	case 4:
		a &= b;
		break;
	case 5:
		return sub<T>(a, b, false);
	case 6:
		a ^= b;
		break;
	default:
		sub<T>(a, b, false);
		return a;
	}
	logic<T>(a);
	return a;
}

template<typename T>
inline void CPU::aluRM(int op, T b) {
	const T r = alu<T>(op, getRM<T>(), b);
	if (op != 7)
		setRM<T>(r);
}

template<typename T>
T CPU::shift(int op, T v, int n) {
	const int bits = sizeof(T) * 8, s = 32 - bits;
	n &= 31;
	if (!n)
		return v;
	switch (op) {
	case 0: { // ROL
		const int k = n % bits;
		T r = k ? (T)((v << k) | (v >> (bits - k))) : v;
		_cf = r & 1;
		_overflow = ((uint32)(r >> (bits - 1)) ^ (_cf ? 1 : 0)) << 31;
		return r;
	}
	case 1: { // ROR
		const int k = n % bits;
		T r = k ? (T)((v >> k) | (v << (bits - k))) : v;
		_cf = (r >> (bits - 1)) & 1;
		_overflow = (uint32)((r >> (bits - 1)) ^ (r >> (bits - 2))) << 31;
		return r;
	}
	case 2: // RCL
		for (int k = n % (bits + 1); k; k--) {
			const bool c = (v >> (bits - 1)) & 1;
			v = (T)((v << 1) | (_cf ? 1 : 0));
			_cf = c;
		}
		_overflow = ((uint32)(v >> (bits - 1)) ^ (_cf ? 1 : 0)) << 31;
		return v;
	case 3: // RCR
		for (int k = n % (bits + 1); k; k--) {
			const bool c = v & 1;
			v = (T)((v >> 1) | ((T)(_cf ? 1 : 0) << (bits - 1)));
			_cf = c;
		}
		_overflow = (uint32)((v >> (bits - 1)) ^ (v >> (bits - 2))) << 31;
		return v;
	case 4:
	case 6: { // SHL
		const uint64 x = (uint64)v << n;
		const T r = (T)x;
		_cf = (x >> bits) & 1;
		_overflow = ((uint32)(r >> (bits - 1)) ^ (_cf ? 1 : 0)) << 31;
		_parity = (byte)r;
		_result = (uint32)r << s;
		return r;
	}
	case 5: { // SHR
		const T r = n >= bits ? 0 : (T)(v >> n);
		_cf = n > bits ? false : ((uint64)v >> (n - 1)) & 1;
		_overflow = (uint32)(v >> (bits - 1)) << 31;
		_parity = (byte)r;
		_result = (uint32)r << s;
		return r;
	}
	default: { // SAR
		const int32 x = (int32)((uint32)v << s) >> s;
		const T r = (T)(x >> n);
		_cf = (x >> (n - 1)) & 1;
		_overflow = 0;
		_parity = (byte)r;
		_result = (uint32)r << s;
		return r;
	}
	}
}

template<typename T>
void CPU::multiply(T a, T b) {
	const int bits = sizeof(T) * 8, s = 32 - bits;
	const int64 x = (int64)((int32)((uint32)a << s) >> s) * ((int32)((uint32)b << s) >> s);
	const T r = (T)x;
	setReg<T>(_reg, r);
	_cf = x != (int64)((int32)((uint32)r << s) >> s);
	_overflow = _cf ? 0x80000000 : 0;
}

template<typename T>
void CPU::group3() {
	const int bits = sizeof(T) * 8, s = 32 - bits;
	switch (_reg) {
	case 0:
	case 1: {
		const T v = getRM<T>();
		logic<T>(v & (sizeof(T) == 1 ? (T)fetch8() : sizeof(T) == 2 ? (T)fetch16() : (T)fetch32()));
		break;
	}
	case 2:
		setRM<T>((T)~getRM<T>());
		break;
	case 3:
		setRM<T>(sub<T>(0, getRM<T>(), false));
		break;
	case 4: {
		const uint64 x = (uint64)getReg<T>(0) * getRM<T>();
		_cf = (x >> bits) != 0;
		_overflow = _cf ? 0x80000000 : 0;
		if (sizeof(T) == 1) {
			setReg<uint16>(0, (uint16)x);
		} else {
			setReg<T>(0, (T)x);
			setReg<T>(2, (T)(x >> bits));
		}
		break;
	}
	case 5: {
		const int64 x = (int64)((int32)((uint32)getReg<T>(0) << s) >> s) * ((int32)((uint32)getRM<T>() << s) >> s);
		_cf = x != (int64)((int32)((uint32)(T)x << s) >> s);
		_overflow = _cf ? 0x80000000 : 0;
		if (sizeof(T) == 1) {
			setReg<uint16>(0, (uint16)x);
		} else {
			setReg<T>(0, (T)x);
			setReg<T>(2, (T)((uint64)x >> bits));
		}
		break;
	}
	case 6: {
		const uint64 d = getRM<T>();
		if (!d)
			fail("division by zero", 0);
		uint64 a = sizeof(T) == 1 ? getReg<uint16>(0) : ((uint64)getReg<T>(2) << bits) | getReg<T>(0);
		const uint64 q = a / d, r = a % d;
		if (q >> bits)
			fail("division overflow", (uint32)a);
		setReg<T>(0, (T)q);
		setReg<T>(sizeof(T) == 1 ? 4 : 2, (T)r);
		break;
	}
	default: {
		const int64 d = (int32)((uint32)getRM<T>() << s) >> s;
		if (!d)
			fail("division by zero", 0);
		int64 a;
		if (sizeof(T) == 1)
			a = (int16)getReg<uint16>(0);
		else if (sizeof(T) == 2)
			a = (int32)(((uint32)getReg<uint16>(2) << 16) | getReg<uint16>(0));
		else
			a = (int64)(((uint64)_r[2] << 32) | _r[0]);
		if (d == -1 && a == INT64_MIN)
			fail("division overflow", (uint32)a);
		const int64 q = a / d, r = a % d;
		if (q != (int64)((int32)((uint32)(T)q << s) >> s))
			fail("division overflow", (uint32)a);
		setReg<T>(0, (T)q);
		setReg<T>(sizeof(T) == 1 ? 4 : 2, (T)r);
		break;
	}
	}
}

template<typename T>
void CPU::group5() {
	const bool carry = _cf;
	switch (_reg) {
	case 0:
		setRM<T>(add<T>(getRM<T>(), 1, false));
		_cf = carry;
		break;
	case 1:
		setRM<T>(sub<T>(getRM<T>(), 1, false));
		_cf = carry;
		break;
	case 2: {
		if (sizeof(T) != 4)
			fail("call", _reg);
		const uint32 to = getRM<uint32>();
		push(_eip - _base[kCS]);
		jump(to + _base[kCS]);
		break;
	}
	case 3:
	case 5:
		if (!_segmented || sizeof(T) != 4 || _isReg)
			fail("far call", _reg);
		farJump(read16(_ea + 4), read32(_ea), _reg == 3);
		break;
	case 4:
		if (sizeof(T) != 4)
			fail("jump", _reg);
		jump(getRM<uint32>() + _base[kCS]);
		break;
	case 6:
		if (sizeof(T) == 1)
			fail("group 5", _reg);
		if (sizeof(T) == 2) {
			const uint16 v = getRM<uint16>();
			_r[kESP] -= 2;
			write16(_r[kESP] + _base[kSS], v);
		} else {
			push(getRM<uint32>());
		}
		break;
	default:
		fail("group 5", _reg);
	}
}

void CPU::string(byte op, bool o16, int rep) {
	const int size = op & 1 ? (o16 ? 2 : 4) : 1;
	const int32 d = _df ? -size : size;
	uint32 n = rep ? _r[kECX] : 1;
	if (!n)
		return;
	uint32 &si = _r[kESI], &di = _r[kEDI];
	const uint32 to = _base[kES];
	switch (op & 0xfe) {
	case 0xa4: // MOVS
		if (!_df && n < _size / 4) {
			const uint32 bytes = n * size, s = si + _segment, t = di + to;
			check(s, bytes);
			check(t, bytes);
			if (t <= s || t >= s + bytes) {
				_probeFailed = true;
				memmove(_mem + t, _mem + s, bytes);
				si += bytes;
				di += bytes;
				n = 0;
				break;
			}
		}
		for (; n; n--) {
			if (size == 4)
				write32(di + to, read32(si + _segment));
			else if (size == 2)
				write16(di + to, read16(si + _segment));
			else
				write8(di + to, read8(si + _segment));
			si += d;
			di += d;
		}
		break;
	case 0xaa: // STOS
		for (; n; n--) {
			if (size == 4)
				write32(di + to, _r[kEAX]);
			else if (size == 2)
				write16(di + to, (uint16)_r[kEAX]);
			else
				write8(di + to, (byte)_r[kEAX]);
			di += d;
		}
		break;
	case 0xac: // LODS
		for (; n; n--) {
			if (size == 4)
				_r[kEAX] = read32(si + _segment);
			else if (size == 2)
				setReg<uint16>(0, read16(si + _segment));
			else
				setReg<byte>(0, read8(si + _segment));
			si += d;
		}
		break;
	case 0xa6: // CMPS
	case 0xae: // SCAS
		for (; n;) {
			if ((op & 0xfe) == 0xa6) {
				if (size == 4)
					sub<uint32>(read32(si + _segment), read32(di + to), false);
				else if (size == 2)
					sub<uint16>(read16(si + _segment), read16(di + to), false);
				else
					sub<byte>(read8(si + _segment), read8(di + to), false);
				si += d;
			} else {
				if (size == 4)
					sub<uint32>(_r[kEAX], read32(di + to), false);
				else if (size == 2)
					sub<uint16>((uint16)_r[kEAX], read16(di + to), false);
				else
					sub<byte>((byte)_r[kEAX], read8(di + to), false);
			}
			di += d;
			n--;
			if (rep && zero() != (rep == 0xf3))
				break;
		}
		break;
	default:
		fail("string", op);
	}
	if (rep)
		_r[kECX] = n;
}

Common::String CPU::stopProfile() {
	Common::String text;
	for (int n = 0; _profile && n < 2000; n++) {
		uint32 most = 0, at = 0;
		for (const auto &p : *_profile) {
			if (p._value > most) {
				most = p._value;
				at = p._key;
			}
		}
		if (!most)
			break;
		text += Common::String::format(" %08x:%u", at, most);
		(*_profile)[at] = 0;
	}
	delete _profile;
	_profile = nullptr;
	return text;
}

bool CPU::memoryIsAsBefore() {
	Common::Array<uint32> now;
	now.reserve(_kept.size());
	for (const Kept &k : _kept)
		now.push_back(valueAt(k.address, k.size));
	for (int i = (int)_kept.size() - 1; i >= 0; i--)
		putValue(_kept[i].address, _kept[i].size, _kept[i].value);
	bool same = true;
	for (uint i = 0; i < _kept.size(); i++)
		same = same && now[i] == valueAt(_kept[i].address, _kept[i].size);
	for (uint i = 0; i < _kept.size(); i++)
		putValue(_kept[i].address, _kept[i].size, now[i]);
	return same;
}

bool CPU::isWaiting(int instructions) {
	if (_probe || _quit || _returned)
		return false;
	uint32 r[8];
	uint16 s[6];
	memcpy(r, _r, sizeof(r));
	memcpy(s, _selector, sizeof(s));
	double st[8];
	memcpy(st, _st, sizeof(st));
	const uint32 eip = _eip, f = flags(), fs = _fs;
	const int top = _top;
	bool same = false;
	_kept.clear();
	_probe = true;
	_probeFailed = _probePaused = false;
	for (; instructions > 0 && !same; instructions--) {
		if (_mem[_eip] == kCallOpcode) {
			// Most calls leave the program.
			const uint32 id = read32(_eip + 1);
			_eip += 5;
			if (id == (uint32)kReturnCall || !_handler->look(id)) {
				_eip -= 5;
				break;
			}
		} else {
			step();
		}
		if (_probeFailed || _quit || _sliceEnd)
			break;
		same = _eip == eip && !memcmp(r, _r, sizeof(r)) && f == flags() && !memcmp(s, _selector, sizeof(s)) && fs == _fs && top == _top && !memcmp(st, _st, sizeof(st)) && memoryIsAsBefore();
	}
	_probe = false;
	if (_profile)
		debug("probe at %08x: %s after %u, at %08x", eip, same ? "waits" : _probeFailed ? "failed" : "no", _kept.size(), _start);
	if (_probePaused)
		pauseSoon(0);
	return same;
}

void CPU::step() {
	if (--_budget < 0) {
		_budget = kPauseAfter;
		_count += kPauseAfter;
		if (_profile)
			(*_profile)[_eip]++;
		if (_probe)
			_probePaused = true;
		else if (_depth == 1 || !_sliceEnd)
			_handler->pause();
		if (_quit || _sliceEnd)
			return;
	}
	_start = _eip;
	_segment = 0;
	_override = -1;
	bool o16 = false, a16 = false;
	int rep = 0;
	byte op = fetch8();
	for (;;) {
		if (op == 0x66)
			o16 = true;
		else if (op == 0xf2 || op == 0xf3)
			rep = op;
		else if (op == 0x64)
			_segment = _fs;
		else if (op == 0x2e || op == 0x3e || op == 0x26 || op == 0x36)
			_override = (op >> 3) & 3;
		else if (op == 0x67)
			a16 = true;
		else if (op != 0xf0 && (op != 0x65 || !_segmented))
			break;
		if (op == 0x64 || op == 0x65)
			_override = op - 0x60;
		op = fetch8();
	}
	if (_segmented)
		_segment = _base[_override < 0 ? kDS : _override];
	if (a16 && (op < 0xa0 || op > 0xa3) && op != 0xe3)
		fail("16 bit address", op);

	if (op < 0x40 && (op & 7) < 6) {
		const int f = op >> 3;
		switch (op & 7) {
		case 0:
			modrm();
			aluRM<byte>(f, getReg<byte>(_reg));
			break;
		case 1:
			modrm();
			if (o16)
				aluRM<uint16>(f, getReg<uint16>(_reg));
			else
				aluRM<uint32>(f, _r[_reg]);
			break;
		case 2: {
			modrm();
			const byte r = alu<byte>(f, getReg<byte>(_reg), getRM<byte>());
			setReg<byte>(_reg, r);
			break;
		}
		case 3:
			modrm();
			if (o16)
				setReg<uint16>(_reg, alu<uint16>(f, getReg<uint16>(_reg), getRM<uint16>()));
			else
				_r[_reg] = alu<uint32>(f, _r[_reg], getRM<uint32>());
			break;
		case 4:
			setReg<byte>(0, alu<byte>(f, getReg<byte>(0), fetch8()));
			break;
		default:
			if (o16)
				setReg<uint16>(0, alu<uint16>(f, getReg<uint16>(0), fetch16()));
			else
				_r[0] = alu<uint32>(f, _r[0], fetch32());
			break;
		}
		return;
	}

	switch (op) {
	case 0x0f:
		stepExtended(o16);
		break;
	case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
	case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f: {
		const bool carry = _cf;
		const int n = op & 7;
		if (o16)
			setReg<uint16>(n, op & 8 ? sub<uint16>(getReg<uint16>(n), 1, false) : add<uint16>(getReg<uint16>(n), 1, false));
		else
			_r[n] = op & 8 ? sub<uint32>(_r[n], 1, false) : add<uint32>(_r[n], 1, false);
		_cf = carry;
		break;
	}
	case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
		if (o16) {
			const uint16 v = getReg<uint16>(op & 7);
			_r[kESP] -= 2;
			write16(_r[kESP] + _base[kSS], v);
		} else {
			push(_r[op & 7]);
		}
		break;
	case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
		if (o16) {
			const uint16 v = read16(_r[kESP] + _base[kSS]);
			_r[kESP] += 2;
			setReg<uint16>(op & 7, v);
		} else {
			const uint32 v = pop();
			_r[op & 7] = v;
		}
		break;
	case 0x60:
		if (o16)
			fail("pusha", op);
		pushAll();
		break;
	case 0x61:
		if (o16)
			fail("popa", op);
		popAll();
		break;
	case 0x68:
		if (o16) {
			_r[kESP] -= 2;
			write16(_r[kESP] + _base[kSS], fetch16());
			break;
		}
		push(fetch32());
		break;
	case 0x6a:
		if (o16) {
			_r[kESP] -= 2;
			write16(_r[kESP] + _base[kSS], (int16)(int8)fetch8());
			break;
		}
		push((int32)(int8)fetch8());
		break;
	case 0x69:
		modrm();
		if (o16) {
			const uint16 v = getRM<uint16>();
			multiply<uint16>(v, fetch16());
		} else {
			const uint32 v = getRM<uint32>();
			multiply<uint32>(v, fetch32());
		}
		break;
	case 0x6b:
		modrm();
		if (o16) {
			const uint16 v = getRM<uint16>();
			multiply<uint16>(v, (int16)(int8)fetch8());
		} else {
			const uint32 v = getRM<uint32>();
			multiply<uint32>(v, (int32)(int8)fetch8());
		}
		break;
	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
	case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: {
		const int8 d = (int8)fetch8();
		if (condition(op & 15))
			_eip += d;
		break;
	}
	case 0x80:
	case 0x82:
		modrm();
		aluRM<byte>(_reg, fetch8());
		break;
	case 0x81:
		modrm();
		if (o16)
			aluRM<uint16>(_reg, fetch16());
		else
			aluRM<uint32>(_reg, fetch32());
		break;
	case 0x83:
		modrm();
		if (o16)
			aluRM<uint16>(_reg, (int16)(int8)fetch8());
		else
			aluRM<uint32>(_reg, (int32)(int8)fetch8());
		break;
	case 0x84:
		modrm();
		logic<byte>(getRM<byte>() & getReg<byte>(_reg));
		break;
	case 0x85:
		modrm();
		if (o16)
			logic<uint16>(getRM<uint16>() & getReg<uint16>(_reg));
		else
			logic<uint32>(getRM<uint32>() & _r[_reg]);
		break;
	case 0x86: {
		modrm();
		const byte v = getRM<byte>();
		setRM<byte>(getReg<byte>(_reg));
		setReg<byte>(_reg, v);
		break;
	}
	case 0x87:
		modrm();
		if (o16) {
			const uint16 v = getRM<uint16>();
			setRM<uint16>(getReg<uint16>(_reg));
			setReg<uint16>(_reg, v);
		} else {
			const uint32 v = getRM<uint32>();
			setRM<uint32>(_r[_reg]);
			_r[_reg] = v;
		}
		break;
	case 0x88:
		modrm();
		setRM<byte>(getReg<byte>(_reg));
		break;
	case 0x89:
		modrm();
		if (o16)
			setRM<uint16>(getReg<uint16>(_reg));
		else
			setRM<uint32>(_r[_reg]);
		break;
	case 0x8a:
		modrm();
		setReg<byte>(_reg, getRM<byte>());
		break;
	case 0x8b:
		modrm();
		if (o16)
			setReg<uint16>(_reg, getRM<uint16>());
		else
			_r[_reg] = getRM<uint32>();
		break;
	// The segments are all the same.
	case 0x06:
	case 0x0e:
	case 0x16:
	case 0x1e:
		if (_segmented) {
			stepSegmented(op, o16, rep);
			break;
		}
		push(op == 0x0e ? 0x1b : 0x23);
		break;
	case 0x07:
	case 0x17:
	case 0x1f:
		if (_segmented) {
			stepSegmented(op, o16, rep);
			break;
		}
		if ((pop() & 0xffff) != 0x23)
			fail("segment", op);
		break;
	case 0x8c:
		if (_segmented) {
			stepSegmented(op, o16, rep);
			break;
		}
		modrm();
		setRM<uint16>(_reg == 1 ? 0x1b : _reg == 4 ? 0x3b : _reg == 5 ? 0 : 0x23);
		break;
	case 0x8e:
		if (_segmented) {
			stepSegmented(op, o16, rep);
			break;
		}
		modrm();
		if (getRM<uint16>() != 0x23 || _reg == 1 || _reg > 3)
			fail("segment", _reg);
		break;
	case 0x8d:
		modrm();
		if (_isReg)
			fail("lea", op);
		if (o16)
			setReg<uint16>(_reg, (uint16)_offset);
		else
			_r[_reg] = _offset;
		break;
	case 0x8f: {
		if (o16) {
			const uint16 w = read16(_r[kESP] + _base[kSS]);
			_r[kESP] += 2;
			modrm();
			setRM<uint16>(w);
			break;
		}
		const uint32 v = pop();
		modrm();
		setRM<uint32>(v);
		break;
	}
	case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
		if (o16) {
			const uint16 v = getReg<uint16>(op & 7);
			setReg<uint16>(op & 7, getReg<uint16>(0));
			setReg<uint16>(0, v);
		} else {
			const uint32 v = _r[op & 7];
			_r[op & 7] = _r[0];
			_r[0] = v;
		}
		break;
	case 0x98:
		if (o16)
			setReg<uint16>(0, (int16)(int8)_r[0]);
		else
			_r[0] = (int32)(int16)_r[0];
		break;
	case 0x99:
		if (o16)
			setReg<uint16>(2, _r[0] & 0x8000 ? 0xffff : 0);
		else
			_r[2] = _r[0] & 0x80000000 ? 0xffffffff : 0;
		break;
	case 0x9b: // WAIT
		break;
	case 0x9c:
		if (o16) {
			_r[kESP] -= 2;
			write16(_r[kESP] + _base[kSS], (uint16)flags());
			break;
		}
		push(flags());
		break;
	case 0x9d:
		if (o16) {
			setFlags((flags() & 0xffff0000) | read16(_r[kESP] + _base[kSS]));
			_r[kESP] += 2;
			break;
		}
		setFlags(pop());
		break;
	case 0x9e: // SAHF
		setFlags((flags() & ~0xff) | ((_r[0] >> 8) & 0xd5));
		break;
	case 0x9f:
		setReg<byte>(4, (byte)flags());
		break;
	case 0xa0:
		setReg<byte>(0, read8((a16 ? fetch16() : fetch32()) + _segment));
		break;
	case 0xa1:
		if (o16)
			setReg<uint16>(0, read16((a16 ? fetch16() : fetch32()) + _segment));
		else
			_r[0] = read32((a16 ? fetch16() : fetch32()) + _segment);
		break;
	case 0xa2:
		write8((a16 ? fetch16() : fetch32()) + _segment, (byte)_r[0]);
		break;
	case 0xa3:
		if (o16)
			write16((a16 ? fetch16() : fetch32()) + _segment, (uint16)_r[0]);
		else
			write32((a16 ? fetch16() : fetch32()) + _segment, _r[0]);
		break;
	case 0xa8:
		logic<byte>((byte)_r[0] & fetch8());
		break;
	case 0xa9:
		if (o16)
			logic<uint16>((uint16)_r[0] & fetch16());
		else
			logic<uint32>(_r[0] & fetch32());
		break;
	case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
		string(op, o16, rep);
		break;
	case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7:
		setReg<byte>(op & 7, fetch8());
		break;
	case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf:
		if (o16)
			setReg<uint16>(op & 7, fetch16());
		else
			_r[op & 7] = fetch32();
		break;
	case 0xc0:
	case 0xd0:
	case 0xd2: {
		modrm();
		const int n = op == 0xc0 ? fetch8() : op == 0xd0 ? 1 : (byte)_r[kECX];
		setRM<byte>(shift<byte>(_reg, getRM<byte>(), n));
		break;
	}
	case 0xc1:
	case 0xd1:
	case 0xd3: {
		modrm();
		const int n = op == 0xc1 ? fetch8() : op == 0xd1 ? 1 : (byte)_r[kECX];
		if (o16)
			setRM<uint16>(shift<uint16>(_reg, getRM<uint16>(), n));
		else
			setRM<uint32>(shift<uint32>(_reg, getRM<uint32>(), n));
		break;
	}
	case 0xc2: {
		const uint16 n = fetch16();
		const uint32 to = pop();
		_r[kESP] += n;
		jump(to + _base[kCS]);
		break;
	}
	case 0xc3:
		jump(pop() + _base[kCS]);
		break;
	case 0xc6:
		modrm();
		setRM<byte>(fetch8());
		break;
	case 0xc7:
		modrm();
		if (o16)
			setRM<uint16>(fetch16());
		else
			setRM<uint32>(fetch32());
		break;
	case 0xc8: {
		const uint16 n = fetch16();
		if (fetch8() & 31)
			fail("levels of enter", op);
		push(_r[kEBP]);
		_r[kEBP] = _r[kESP];
		_r[kESP] -= n;
		break;
	}
	case 0xc9:
		_r[kESP] = _r[kEBP];
		_r[kEBP] = pop();
		break;
	case 0xcc:
		fail("breakpoint", op);
	case 0x27: // DAA
	case 0x2f: { // DAS
		const byte al = (byte)_r[0];
		const bool carry = _cf, sub = op == 0x2f;
		const bool low = (al & 15) > 9 || (_aux & 0x10), high = al > 0x99 || carry;
		const byte n = (low ? 6 : 0) + (high ? 0x60 : 0);
		const byte r = sub ? al - n : al + n;
		logic<byte>(r);
		_cf = high || (sub && low && al < 6);
		_aux = low ? 0x10 : 0;
		setReg<byte>(0, r);
		break;
	}
	case 0x37: // AAA
	case 0x3f: { // AAS
		const bool adjust = ((byte)_r[0] & 15) > 9 || (_aux & 0x10);
		uint16 ax = (uint16)_r[0];
		if (adjust)
			ax += op == 0x37 ? 0x106 : -0x106;
		ax &= 0xff0f;
		logic<byte>((byte)ax);
		_cf = adjust;
		_aux = adjust ? 0x10 : 0;
		setReg<uint16>(0, ax);
		break;
	}
	case 0xd4: { // AAM
		const byte n = fetch8(), al = (byte)_r[0];
		if (!n)
			fail("division by zero", op);
		logic<byte>(al % n);
		setReg<uint16>(0, (al / n) << 8 | al % n);
		break;
	}
	case 0xd5: { // AAD
		const byte n = fetch8(), r = (byte)(_r[0] + ((_r[0] >> 8) & 0xff) * n);
		logic<byte>(r);
		setReg<uint16>(0, r);
		break;
	}
	case 0xd7:
		setReg<byte>(0, read8(_r[kEBX] + (byte)_r[0] + _segment));
		break;
	case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf:
		stepFloat(op);
		break;
	case 0xe0:
	case 0xe1:
	case 0xe2: {
		const int8 d = (int8)fetch8();
		_r[kECX]--;
		if (_r[kECX] && (op == 0xe2 || zero() == (op == 0xe1)))
			_eip += d;
		break;
	}
	case 0xe3: {
		const int8 d = (int8)fetch8();
		if (!(a16 ? _r[kECX] & 0xffff : _r[kECX]))
			_eip += d;
		break;
	}
	case 0xe8: {
		const uint32 d = fetch32();
		push(_eip - _base[kCS]);
		jump(_eip + d);
		break;
	}
	case 0xe9: {
		const uint32 d = fetch32();
		_eip += d;
		break;
	}
	case 0xeb: {
		const int8 d = (int8)fetch8();
		_eip += d;
		break;
	}
	case kCallOpcode: {
		_probeFailed = true;
		const uint32 id = fetch32();
		if (id == (uint32)kReturnCall)
			_returned = true;
		else
			_handler->hostCall(id);
		break;
	}
	case 0xf5:
		_cf = !_cf;
		break;
	case 0xf6:
		modrm();
		group3<byte>();
		break;
	case 0xf7:
		modrm();
		if (o16)
			group3<uint16>();
		else
			group3<uint32>();
		break;
	case 0xf8:
		_cf = false;
		break;
	case 0xf9:
		_cf = true;
		break;
	case 0xfa: // CLI
	case 0xfb: // STI
		if (_segmented)
			stepSegmented(op, o16, rep);
		break;
	case 0xfc:
		_df = false;
		break;
	case 0xfd:
		_df = true;
		break;
	case 0xfe:
		modrm();
		group5<byte>();
		break;
	case 0xff:
		modrm();
		if (o16)
			group5<uint16>();
		else
			group5<uint32>();
		break;
	default:
		if (!_segmented)
			fail("opcode", op);
		stepSegmented(op, o16, rep);
	}
}

void CPU::stepExtended(bool o16) {
	const byte op = fetch8();
	if (op >= 0x80 && op < 0x90) {
		const uint32 d = fetch32();
		if (condition(op & 15))
			_eip += d;
		return;
	}
	if (op >= 0x90 && op < 0xa0) {
		modrm();
		setRM<byte>(condition(op & 15) ? 1 : 0);
		return;
	}
	if (op >= 0xc8 && op < 0xd0) {
		_r[op & 7] = SWAP_BYTES_32(_r[op & 7]);
		return;
	}
	if (_segmented) {
		if (op == 0x02 || op == 0x03) {
			modrm();
			uint32 limit = 0, rights = 0;
			const bool good = _handler->segment(getRM<uint16>(), limit, rights);
			setFlags((flags() & ~0x40) | (good ? 0x40 : 0));
			const uint32 v = op == 2 ? rights : limit;
			if (good && o16)
				setReg<uint16>(_reg, (uint16)v);
			else if (good)
				_r[_reg] = v;
			return;
		}
		switch (op) {
		case 0xa0:
		case 0xa8:
			push(_selector[op == 0xa0 ? kFS : kGS]);
			return;
		case 0xa1:
		case 0xa9:
			setSelector(op == 0xa1 ? kFS : kGS, (uint16)pop());
			return;
		case 0xb2:
		case 0xb4:
		case 0xb5:
			loadFar(op == 0xb2 ? kSS : op == 0xb4 ? kFS : kGS, o16);
			return;
		default:
			break;
		}
	}
	switch (op) {
	case 0x31: // RDTSC
		_r[kEAX] = (uint32)count();
		_r[kEDX] = (uint32)(count() >> 32);
		break;
	case 0xa2: // CPUID: a Pentium without MMX
		if (_r[kEAX] == 0) {
			_r[kEAX] = 1;
			_r[kEBX] = 0x756e6547;
			_r[kEDX] = 0x49656e69;
			_r[kECX] = 0x6c65746e;
		} else {
			_r[kEAX] = 0x52c;
			_r[kEBX] = _r[kECX] = 0;
			_r[kEDX] = 0x11;
		}
		break;
	case 0xa3:
	case 0xab:
	case 0xb3:
	case 0xbb:
	case 0xba: {
		modrm();
		int how;
		uint32 n;
		if (op == 0xba) {
			how = _reg & 3;
			n = fetch8() & (o16 ? 15 : 31);
			if (_reg < 4)
				fail("bit test", _reg);
		} else {
			how = (op >> 3) & 3;
			n = o16 ? (uint32)(int16)_r[_reg] : _r[_reg];
			if (!_isReg)
				_ea += o16 ? ((int32)n >> 4) * 2 : ((int32)n >> 5) * 4;
			n &= o16 ? 15 : 31;
		}
		if (o16) {
			const uint16 v = getRM<uint16>();
			_cf = (v >> n) & 1;
			if (how)
				setRM<uint16>(how == 1 ? v | (1 << n) : how == 2 ? v & ~(1 << n) : v ^ (1 << n));
			break;
		}
		const uint32 v = getRM<uint32>();
		_cf = (v >> n) & 1;
		if (how == 1)
			setRM<uint32>(v | (1u << n));
		else if (how == 2)
			setRM<uint32>(v & ~(1u << n));
		else if (how == 3)
			setRM<uint32>(v ^ (1u << n));
		break;
	}
	case 0xa4:
	case 0xa5:
	case 0xac:
	case 0xad: {
		modrm();
		const int n = (op & 1 ? (byte)_r[kECX] : fetch8()) & 31;
		if (o16) {
			if (n > 15)
				fail("double shift", op);
			if (n) {
				const uint16 v = getRM<uint16>(), w = (uint16)_r[_reg];
				const uint16 r = op & 8 ? (v >> n) | (w << (16 - n)) : (v << n) | (w >> (16 - n));
				_cf = op & 8 ? (v >> (n - 1)) & 1 : (v >> (16 - n)) & 1;
				_overflow = (uint32)(uint16)(r ^ v) << 16;
				_parity = (byte)r;
				_result = (int16)r;
				setRM<uint16>(r);
			}
			break;
		}
		if (n) {
			const uint32 v = getRM<uint32>(), w = _r[_reg];
			uint32 r;
			if (op & 8) {
				r = (v >> n) | (w << (32 - n));
				_cf = (v >> (n - 1)) & 1;
			} else {
				r = (v << n) | (w >> (32 - n));
				_cf = (v >> (32 - n)) & 1;
			}
			_overflow = r ^ v;
			_parity = (byte)r;
			_result = r;
			setRM<uint32>(r);
		}
		break;
	}
	case 0xaf:
		modrm();
		if (o16)
			multiply<uint16>(getReg<uint16>(_reg), getRM<uint16>());
		else
			multiply<uint32>(_r[_reg], getRM<uint32>());
		break;
	case 0xb0: {
		modrm();
		const byte v = getRM<byte>();
		sub<byte>(getReg<byte>(0), v, false);
		if (zero())
			setRM<byte>(getReg<byte>(_reg));
		else
			setReg<byte>(0, v);
		break;
	}
	case 0xb1: {
		if (o16)
			fail("cmpxchg", op);
		modrm();
		const uint32 v = getRM<uint32>();
		sub<uint32>(_r[0], v, false);
		if (zero())
			setRM<uint32>(_r[_reg]);
		else
			_r[0] = v;
		break;
	}
	case 0xc1: {
		if (o16)
			fail("xadd", op);
		modrm();
		const uint32 v = getRM<uint32>(), r = add<uint32>(v, _r[_reg], false);
		_r[_reg] = v;
		setRM<uint32>(r);
		break;
	}
	case 0xb6:
	case 0xbe: {
		modrm();
		const byte v = getRM<byte>();
		const uint32 x = op == 0xb6 ? v : (uint32)(int32)(int8)v;
		if (o16)
			setReg<uint16>(_reg, (uint16)x);
		else
			_r[_reg] = x;
		break;
	}
	case 0xb7:
		modrm();
		_r[_reg] = getRM<uint16>();
		break;
	case 0xbf:
		modrm();
		_r[_reg] = (int32)(int16)getRM<uint16>();
		break;
	case 0xbc:
	case 0xbd: {
		if (o16)
			fail("bit scan", op);
		modrm();
		const uint32 v = getRM<uint32>();
		_result = v;
		if (v) {
			int n = op == 0xbc ? 0 : 31;
			while (!((v >> n) & 1))
				n += op == 0xbc ? 1 : -1;
			_r[_reg] = n;
		}
		break;
	}
	default:
		fail("opcode 0f", op);
	}
}

// The floating-point unit. The programs use 53 bits, or 24 bits in their own code.

float CPU::toSingle(double v) const {
	float f = (float)v;
	if ((_control & 0xc00) == 0xc00 && fabs((double)f) > fabs(v)) {
		uint32 b;
		memcpy(&b, &f, 4);
		b--;
		memcpy(&f, &b, 4);
	}
	return f;
}

double CPU::roundInt(double v) const {
	switch ((_control >> 10) & 3) {
	case 0: {
		const double f = floor(v), d = v - f;
		if (d < 0.5)
			return f;
		if (d > 0.5)
			return f + 1;
		return fmod(f, 2.0) == 0 ? f : f + 1;
	}
	case 1:
		return floor(v);
	case 2:
		return ceil(v);
	default:
		return v < 0 ? ceil(v) : floor(v);
	}
}

int64 CPU::toInt(double v, int64 low, int64 high) {
	const double r = roundInt(v);
	if (!(r >= (double)low && r <= (double)high) || r >= 9223372036854775807.0)
		return low; // The value for an invalid operation.
	return (int64)r;
}

double CPU::arith(int op, double a, double b) {
	switch (op) {
	case 0:
		return round(a + b);
	case 1:
		return round(a * b);
	case 4:
		return round(a - b);
	case 5:
		return round(b - a);
	case 6:
		return round(a / b);
	case 7:
		return round(b / a);
	default:
		fail("float operation", op);
	}
}

void CPU::compare(double a, double b) {
	_status &= ~0x4700;
	if (a != a || b != b)
		_status |= 0x4500;
	else if (a < b)
		_status |= 0x100;
	else if (a == b)
		_status |= 0x4000;
}

void CPU::stepFloat(byte op) {
	modrm();
	if (_isReg)
		floatRegister(op, _reg);
	else
		floatMemory(op);
}

static double readExtended(const byte *p) {
	const uint64 m = READ_LE_UINT64(p);
	const uint16 e = READ_LE_UINT16(p + 8);
	if (!m)
		return e & 0x8000 ? -0.0 : 0.0;
	double v;
	if ((e & 0x7fff) == 0x7fff)
		v = (m << 1) ? NAN : INFINITY;
	else
		v = ldexp((double)m, (e & 0x7fff) - 16383 - 63);
	return e & 0x8000 ? -v : v;
}

static void writeExtended(byte *p, double v) {
	uint64 b, m = 0;
	memcpy(&b, &v, 8);
	uint16 e = 0;
	const int be = (b >> 52) & 0x7ff;
	const uint64 frac = b & 0xfffffffffffffULL;
	if (be == 0x7ff) {
		e = 0x7fff;
		m = 0x8000000000000000ULL | (frac << 11);
	} else if (be || frac) {
		int x;
		const double f = frexp(fabs(v), &x);
		m = (uint64)ldexp(f, 64);
		e = x - 1 + 16383;
	}
	if (b >> 63)
		e |= 0x8000;
	WRITE_LE_UINT64(p, m);
	WRITE_LE_UINT16(p + 8, e);
}

static double getDouble(const byte *p) {
	const uint64 b = READ_LE_UINT64(p);
	double v;
	memcpy(&v, &b, 8);
	return v;
}

static void putDouble(byte *p, double v) {
	uint64 b;
	memcpy(&b, &v, 8);
	WRITE_LE_UINT64(p, b);
}

void CPU::floatMemory(byte op) {
	switch (op) {
	case 0xd8:
	case 0xda:
	case 0xdc:
	case 0xde: {
		double v;
		if (op == 0xd8)
			v = readFloat(_ea);
		else if (op == 0xda)
			v = (int32)read32(_ea);
		else if (op == 0xdc)
			v = getDouble(pointer(_ea, 8));
		else
			v = (int16)read16(_ea);
		if (_reg == 2 || _reg == 3) {
			compare(st(0), v);
			if (_reg == 3)
				fpop();
		} else {
			st(0) = arith(_reg, st(0), v);
		}
		break;
	}
	case 0xd9:
		switch (_reg) {
		case 0:
			fpush(readFloat(_ea));
			break;
		case 2:
		case 3: {
			const float f = toSingle(st(0));
			uint32 b;
			memcpy(&b, &f, 4);
			write32(_ea, b);
			if (_reg == 3)
				fpop();
			break;
		}
		case 4: {
			_control = read16(_ea);
			const uint16 s = read16(_ea + 4);
			_top = (s >> 11) & 7;
			_status = s & ~0x3800;
			break;
		}
		case 5:
			_control = read16(_ea);
			break;
		case 6:
			write32(_ea, 0xffff0000 | _control);
			write32(_ea + 4, 0xffff0000 | _status | (_top << 11));
			write32(_ea + 8, 0xffffffff);
			write32(_ea + 12, 0);
			write32(_ea + 16, 0);
			write32(_ea + 20, 0);
			write32(_ea + 24, 0);
			break;
		case 7:
			write16(_ea, _control);
			break;
		default:
			fail("float d9", _reg);
		}
		break;
	case 0xdb:
		switch (_reg) {
		case 0:
			fpush((int32)read32(_ea));
			break;
		case 2:
		case 3:
			write32(_ea, (uint32)toInt(st(0), INT32_MIN, INT32_MAX));
			if (_reg == 3)
				fpop();
			break;
		case 5:
			fpush(readExtended(pointer(_ea, 10)));
			break;
		case 7:
			writeExtended(pointer(_ea, 10), fpop());
			break;
		default:
			fail("float db", _reg);
		}
		break;
	case 0xdd:
		switch (_reg) {
		case 0:
			fpush(getDouble(pointer(_ea, 8)));
			break;
		case 2:
		case 3:
			putDouble(pointer(_ea, 8), st(0));
			if (_reg == 3)
				fpop();
			break;
		case 7:
			write16(_ea, _status | (_top << 11));
			break;
		default:
			fail("float dd", _reg);
		}
		break;
	default:
		switch (_reg) {
		case 0:
			fpush((int16)read16(_ea));
			break;
		case 2:
		case 3:
			write16(_ea, (uint16)toInt(st(0), -32768, 32767));
			if (_reg == 3)
				fpop();
			break;
		case 5:
			fpush((double)(int64)READ_LE_UINT64(pointer(_ea, 8)));
			break;
		case 7:
			WRITE_LE_UINT64(pointer(_ea, 8), (uint64)toInt(st(0), INT64_MIN, INT64_MAX));
			fpop();
			break;
		default:
			fail("float df", _reg);
		}
		break;
	}
}

void CPU::floatRegister(byte op, int sub) {
	const int i = _rm;
	switch (op) {
	case 0xd8:
		if (sub == 2 || sub == 3) {
			compare(st(0), st(i));
			if (sub == 3)
				fpop();
		} else {
			st(0) = arith(sub, st(0), st(i));
		}
		return;
	case 0xdc:
		if (sub == 2 || sub == 3)
			break;
		st(i) = arith(sub, st(0), st(i));
		return;
	case 0xde:
		if (sub == 3 && i == 1) { // FCOMPP
			compare(st(0), st(1));
			fpop();
			fpop();
			return;
		}
		if (sub == 2 || sub == 3)
			break;
		st(i) = arith(sub, st(0), st(i));
		fpop();
		return;
	case 0xda:
		if (sub == 5 && i == 1) { // FUCOMPP
			compare(st(0), st(1));
			fpop();
			fpop();
			return;
		}
		break;
	case 0xdb:
		if (sub == 4 && i == 2) { // FCLEX
			_status &= 0x7f00;
			return;
		}
		if (sub == 4 && i == 3) { // FINIT
			_control = 0x37f;
			_status = 0;
			_top = 0;
			return;
		}
		break;
	case 0xdd:
		switch (sub) {
		case 0: // FFREE
			return;
		case 2:
			st(i) = st(0);
			return;
		case 3:
			st(i) = st(0);
			fpop();
			return;
		case 4:
		case 5:
			compare(st(0), st(i));
			if (sub == 5)
				fpop();
			return;
		default:
			break;
		}
		break;
	case 0xdf:
		if (sub == 4 && i == 0) {
			setReg<uint16>(0, _status | (_top << 11));
			return;
		}
		break;
	default:
		switch (sub) {
		case 0:
			fpush(st(i));
			return;
		case 1: {
			const double v = st(0);
			st(0) = st(i);
			st(i) = v;
			return;
		}
		case 2:
			if (i == 0) // FNOP
				return;
			break;
		case 4:
			if (i == 0) {
				st(0) = -st(0);
				return;
			}
			if (i == 1) {
				st(0) = fabs(st(0));
				return;
			}
			if (i == 4) {
				compare(st(0), 0);
				return;
			}
			if (i == 5) { // FXAM
				const double v = st(0);
				_status &= ~0x4700;
				if (signbit(v))
					_status |= 0x200;
				if (v != v)
					_status |= 0x100;
				else if (isinf(v))
					_status |= 0x500;
				else if (v == 0)
					_status |= 0x4000;
				else
					_status |= 0x400;
				return;
			}
			break;
		case 5: {
			static const double constants[7] = {
				1.0, 3.3219280948873623, 1.4426950408889634, 3.1415926535897932, 0.30102999566398120, 0.69314718055994531, 0.0
			};
			if (i < 7) {
				fpush(constants[i]);
				return;
			}
			break;
		}
		case 6:
			switch (i) {
			case 0:
				st(0) = round(pow(2.0, st(0)) - 1.0);
				return;
			case 1:
				st(1) = round(st(1) * log2(st(0)));
				fpop();
				return;
			case 2:
				st(0) = round(tan(st(0)));
				fpush(1.0);
				_status &= ~0x400;
				return;
			case 3:
				st(1) = round(atan2(st(1), st(0)));
				fpop();
				return;
			case 4: {
				const double v = st(0);
				int e;
				const double f = frexp(v, &e);
				st(0) = e - 1;
				fpush(f * 2);
				return;
			}
			case 6:
				_top = (_top - 1) & 7;
				return;
			case 7:
				_top = (_top + 1) & 7;
				return;
			default: { // FPREM1
				const double a = st(0), b = st(1), r = remainder(a, b);
				const uint32 q = (uint32)(int64)fmod(fabs((a - r) / b), 8.0);
				st(0) = r;
				_status &= ~0x4700;
				_status |= (q & 4 ? 0x100 : 0) | (q & 2 ? 0x4000 : 0) | (q & 1 ? 0x200 : 0);
				return;
			}
			}
		default:
			switch (i) {
			case 0: { // FPREM
				const double a = st(0), b = st(1), r = fmod(a, b);
				const uint32 q = (uint32)(int64)fmod(fabs((a - r) / b), 8.0);
				st(0) = r;
				_status &= ~0x4700;
				_status |= (q & 4 ? 0x100 : 0) | (q & 2 ? 0x4000 : 0) | (q & 1 ? 0x200 : 0);
				return;
			}
			case 1:
				st(1) = round(st(1) * log2(st(0) + 1.0));
				fpop();
				return;
			case 2:
				st(0) = round(sqrt(st(0)));
				return;
			case 3: {
				const double v = st(0);
				st(0) = round(sin(v));
				fpush(round(cos(v)));
				_status &= ~0x400;
				return;
			}
			case 4:
				st(0) = roundInt(st(0));
				return;
			case 5: {
				const double n = st(1) < 0 ? ceil(st(1)) : floor(st(1));
				st(0) = round(ldexp(st(0), (int)CLIP<double>(n, -5000, 5000)));
				return;
			}
			case 6:
				st(0) = round(sin(st(0)));
				_status &= ~0x400;
				return;
			default:
				st(0) = round(cos(st(0)));
				_status &= ~0x400;
				return;
			}
		}
		break;
	}
	fail("float", (op << 8) | 0xc0 | (sub << 3) | i);
}

} // End of namespace Host
} // End of namespace TexMurphy
