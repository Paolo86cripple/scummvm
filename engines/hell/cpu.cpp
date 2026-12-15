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

#include "common/util.h"

#include "hell/cpu.h"

namespace Hell {

Cpu::Cpu(CpuBus *bus) : ip(0), count(0), halted(false), stop(false), _bus(bus), _zres(1), _sres(0), _pres(0), _cf(false),
		_of(false), _af(false), _if(true), _df(false), _tf(false), _high(0), _op32(false), _ad32(false), _segOver(-1),
		_modrm(0), _rm(0), _reg(0), _isReg(false), _ea(0), _eaOff(0) {
	memset(r, 0, sizeof(r));
	memset(s, 0, sizeof(s));
	memset(page, 0, sizeof(page));
}

static bool parityEven(uint8 v) {
	v ^= v >> 4;
	v ^= v >> 2;
	v ^= v >> 1;
	return !(v & 1);
}

uint32 Cpu::flags() const {
	return (_cf ? 1 : 0) | 2 | (parityEven((uint8)_pres) ? 4 : 0) | (_af ? 0x10 : 0) | (_zres == 0 ? 0x40 : 0) |
		((int32)_sres < 0 ? 0x80 : 0) | (_tf ? 0x100 : 0) | (_if ? 0x200 : 0) | (_df ? 0x400 : 0) | (_of ? 0x800 : 0) | _high;
}

void Cpu::setFlags(uint32 f) {
	_cf = (f & 1) != 0;
	_pres = (f & 4) ? 0 : 1;
	_af = (f & 0x10) != 0;
	_zres = (f & 0x40) ? 0 : 1;
	_sres = (f & 0x80) ? 0x80000000 : 0;
	_tf = (f & 0x100) != 0;
	_if = (f & 0x200) != 0;
	_df = (f & 0x400) != 0;
	_of = (f & 0x800) != 0;
	_high = f & 0x7000;
}

void Cpu::interrupt(uint8 number) {
	push16((uint16)flags());
	push16(s[CS]);
	push16((uint16)ip);
	_if = _tf = false;
	ip = rd16(number * 4);
	s[CS] = rd16(number * 4 + 2);
	halted = false;
}

void Cpu::fail(const char *what, uint8 opcode) {
	error = Common::String::format("%s %02x at %04x:%04x", what, opcode, s[CS], ip & 0xffff);
	stop = true;
}

void Cpu::decode() {
	_modrm = fetch8();
	_reg = (_modrm >> 3) & 7;
	_rm = _modrm & 7;
	const int mod = _modrm >> 6;
	_isReg = mod == 3;
	if (_isReg)
		return;
	uint32 off;
	int seg = DS;
	if (!_ad32) {
		switch (_rm) {
		case 0:
			off = r[BX] + r[SI];
			break;
		case 1:
			off = r[BX] + r[DI];
			break;
		case 2:
			off = r[BP] + r[SI];
			seg = SS;
			break;
		case 3:
			off = r[BP] + r[DI];
			seg = SS;
			break;
		case 4:
			off = r[SI];
			break;
		case 5:
			off = r[DI];
			break;
		case 6:
			if (mod == 0) {
				off = fetch16();
			} else {
				off = r[BP];
				seg = SS;
			}
			break;
		default:
			off = r[BX];
			break;
		}
		if (mod == 1)
			off += (int8)fetch8();
		else if (mod == 2)
			off += fetch16();
		off &= 0xffff;
	} else {
		if (_rm == 4) {
			const uint8 sib = fetch8();
			const int base = sib & 7, index = (sib >> 3) & 7;
			if (base == 5 && mod == 0) {
				off = fetch32();
			} else {
				off = r[base];
				if (base == SP || base == BP)
					seg = SS;
			}
			if (index != 4)
				off += r[index] << (sib >> 6);
		} else if (_rm == 5 && mod == 0) {
			off = fetch32();
		} else {
			off = r[_rm];
			if (_rm == BP)
				seg = SS;
		}
		if (mod == 1)
			off += (int8)fetch8();
		else if (mod == 2)
			off += fetch32();
	}
	_eaOff = off;
	_ea = segBase(seg) + off;
}

uint32 Cpu::getR(int size, int n) const {
	if (size == 1)
		return n < 4 ? (uint8)r[n] : (uint8)(r[n - 4] >> 8);
	return size == 2 ? (uint16)r[n] : r[n];
}

void Cpu::setR(int size, int n, uint32 v) {
	if (size == 4)
		r[n] = v;
	else if (size == 2)
		r[n] = (r[n] & 0xffff0000) | (v & 0xffff);
	else if (n < 4)
		r[n] = (r[n] & ~0xffu) | (v & 0xff);
	else
		r[n - 4] = (r[n - 4] & ~0xff00u) | ((v & 0xff) << 8);
}

uint32 Cpu::getM(int size) const {
	return _isReg ? getR(size, _rm) : memRead(size, _ea);
}

void Cpu::setM(int size, uint32 v) {
	if (_isReg)
		setR(size, _rm, v);
	else
		memWrite(size, _ea, v);
}

uint32 Cpu::alu(int op, int size, uint32 a, uint32 b) {
	const uint32 m = mask(size), sign = (m >> 1) + 1;
	uint32 v;
	switch (op) {
	case 0:
	case 2: {
		const uint64 sum = (uint64)a + b + (op == 2 && _cf ? 1 : 0);
		v = (uint32)sum & m;
		_cf = sum > m;
		_of = (~(a ^ b) & (a ^ v) & sign) != 0;
		_af = ((a ^ b ^ v) & 0x10) != 0;
		break;
	}
	case 3:
	case 5:
	case 7: {
		const uint32 c = op == 3 && _cf ? 1 : 0;
		v = (a - b - c) & m;
		_cf = (uint64)a < (uint64)b + c;
		_of = ((a ^ b) & (a ^ v) & sign) != 0;
		_af = ((a ^ b ^ v) & 0x10) != 0;
		break;
	}
	case 1:
		v = a | b;
		_cf = _of = _af = false;
		break;
	case 4:
		v = a & b;
		_cf = _of = _af = false;
		break;
	default:
		v = a ^ b;
		_cf = _of = _af = false;
		break;
	}
	result(size, v);
	return v;
}

uint32 Cpu::incDec(int size, uint32 a, bool dec) {
	const bool c = _cf;
	const uint32 v = alu(dec ? 5 : 0, size, a, 1);
	_cf = c;
	return v;
}

uint32 Cpu::shift(int op, int size, uint32 a, uint32 n) {
	const int bits = size * 8;
	const uint32 m = mask(size), sign = (m >> 1) + 1;
	n &= 31;
	if (!n)
		return a;
	uint32 v = a;
	switch (op) {
	case 0: { // rol
		const uint32 k = n % bits;
		if (k)
			v = ((a << k) | (a >> (bits - k))) & m;
		_cf = v & 1;
		_of = ((v & sign) != 0) != _cf;
		return v;
	}
	case 1: { // ror
		const uint32 k = n % bits;
		if (k)
			v = ((a >> k) | (a << (bits - k))) & m;
		_cf = (v & sign) != 0;
		_of = ((v ^ (v << 1)) & sign) != 0;
		return v;
	}
	case 2: // rcl
		for (n = size == 4 ? n : n % (bits + 1); n; n--) {
			const bool c = (v & sign) != 0;
			v = ((v << 1) | (_cf ? 1 : 0)) & m;
			_cf = c;
		}
		_of = ((v & sign) != 0) != _cf;
		return v;
	case 3: // rcr
		for (n = size == 4 ? n : n % (bits + 1); n; n--) {
			const bool c = (v & 1) != 0;
			v = (v >> 1) | (_cf ? sign : 0);
			_cf = c;
		}
		_of = ((v ^ (v << 1)) & sign) != 0;
		return v;
	case 4:
	case 6: // shl
		_cf = n <= (uint32)bits && ((a >> (bits - n)) & 1);
		v = (a << n) & m;
		_of = ((v & sign) != 0) != _cf;
		break;
	case 5: // shr
		_cf = ((a >> (n - 1)) & 1) != 0;
		v = a >> n;
		_of = (a & sign) != 0;
		break;
	default: { // sar
		const int32 sv = sext(size, a);
		_cf = ((sv >> (n - 1)) & 1) != 0;
		v = (uint32)(sv >> n) & m;
		_of = false;
		break;
	}
	}
	result(size, v);
	return v;
}

uint32 Cpu::shiftDouble(bool right, int size, uint32 a, uint32 b, uint32 n) {
	n &= 31;
	if (!n)
		return a;
	const int bits = size * 8;
	const uint32 m = mask(size), sign = (m >> 1) + 1;
	uint32 v;
	if (right) {
		const uint64 w = ((uint64)b << bits) | a;
		_cf = ((w >> (n - 1)) & 1) != 0;
		v = (uint32)(w >> n) & m;
	} else {
		const uint64 w = ((uint64)a << bits) | b;
		_cf = ((w >> (2 * bits - n)) & 1) != 0;
		v = (uint32)((w << n) >> bits) & m;
	}
	_of = ((a ^ v) & sign) != 0;
	result(size, v);
	return v;
}

bool Cpu::cond(int n) const {
	bool v;
	switch (n >> 1) {
	case 0:
		v = _of;
		break;
	case 1:
		v = _cf;
		break;
	case 2:
		v = _zres == 0;
		break;
	case 3:
		v = _cf || _zres == 0;
		break;
	case 4:
		v = (int32)_sres < 0;
		break;
	case 5:
		v = parityEven((uint8)_pres);
		break;
	case 6:
		v = ((int32)_sres < 0) != _of;
		break;
	default:
		v = _zres == 0 || ((int32)_sres < 0) != _of;
		break;
	}
	return v != ((n & 1) != 0);
}

void Cpu::aluForm(int op, int form) {
	const int size = (form & 1) ? (_op32 ? 4 : 2) : 1;
	uint32 v;
	switch (form) {
	case 0:
	case 1:
		decode();
		v = alu(op, size, getM(size), getR(size, _reg));
		if (op != 7)
			setM(size, v);
		break;
	case 2:
	case 3:
		decode();
		v = alu(op, size, getR(size, _reg), getM(size));
		if (op != 7)
			setR(size, _reg, v);
		break;
	default:
		v = alu(op, size, getR(size, AX), size == 1 ? fetch8() : fetchOp());
		if (op != 7)
			setR(size, AX, v);
		break;
	}
}

void Cpu::group3(int size) {
	decode();
	const uint32 m = mask(size);
	switch (_reg) {
	case 0:
	case 1: {
		const uint32 imm = size == 1 ? fetch8() : fetchOp();
		alu(4, size, getM(size), imm);
		break;
	}
	case 2:
		setM(size, ~getM(size) & m);
		break;
	case 3:
		setM(size, alu(5, size, 0, getM(size)));
		break;
	case 4: { // mul
		const uint64 v = (uint64)getR(size, AX) * getM(size);
		if (size == 1) {
			set16(AX, (uint16)v);
		} else {
			setR(size, AX, (uint32)v & m);
			setR(size, DX, (uint32)(v >> (size * 8)) & m);
		}
		_cf = _of = (v >> (size * 8)) != 0;
		break;
	}
	case 5: { // imul
		const int64 v = (int64)sext(size, getR(size, AX)) * sext(size, getM(size));
		if (size == 1) {
			set16(AX, (uint16)v);
		} else {
			setR(size, AX, (uint32)v & m);
			setR(size, DX, (uint32)((uint64)v >> (size * 8)) & m);
		}
		_cf = _of = v != sext(size, (uint32)v & m);
		break;
	}
	case 6: { // div
		const uint32 d = getM(size);
		const uint64 n = size == 1 ? get16(AX) : ((uint64)getR(size, DX) << (size * 8)) | getR(size, AX);
		if (!d || n / d > m) {
			interrupt(0);
			break;
		}
		if (size == 1) {
			set16(AX, (uint16)((n / d) | ((n % d) << 8)));
		} else {
			setR(size, AX, (uint32)(n / d));
			setR(size, DX, (uint32)(n % d));
		}
		break;
	}
	default: { // idiv
		const int64 d = sext(size, getM(size));
		int64 n;
		if (size == 1)
			n = (int16)get16(AX);
		else if (size == 2)
			n = (int32)((getR(2, DX) << 16) | getR(2, AX));
		else
			n = (int64)(((uint64)r[DX] << 32) | r[AX]);
		if (!d || (d == -1 && (uint64)n == ((uint64)1 << 63)) || n / d != sext(size, (uint32)(n / d) & m)) {
			interrupt(0);
			break;
		}
		const uint32 q = (uint32)(n / d) & m, rem = (uint32)(n % d) & m;
		if (size == 1) {
			set16(AX, (uint16)(q | (rem << 8)));
		} else {
			setR(size, AX, q);
			setR(size, DX, rem);
		}
		break;
	}
	}
}

void Cpu::stringOp(uint8 opcode, int rep) {
	const int size = (opcode & 1) ? (_op32 ? 4 : 2) : 1;
	const int step = _df ? -size : size;
	const uint32 am = _ad32 ? 0xffffffff : 0xffff;
	const uint32 src = segBase(DS), dst = s[ES] << 4;
	const bool compare = (opcode & 0xfe) == 0xa6 || (opcode & 0xfe) == 0xae;
	uint32 n = rep ? r[CX] & am : 1;
	uint32 si = r[SI] & am, di = r[DI] & am;
	bool usesSi = false, usesDi = false;

	while (n) {
		switch (opcode & 0xfe) {
		case 0xa4:
			memWrite(size, dst + di, memRead(size, src + si));
			usesSi = usesDi = true;
			break;
		case 0xa6:
			alu(7, size, memRead(size, src + si), memRead(size, dst + di));
			usesSi = usesDi = true;
			break;
		case 0xaa:
			memWrite(size, dst + di, getR(size, AX));
			usesDi = true;
			break;
		case 0xac:
			setR(size, AX, memRead(size, src + si));
			usesSi = true;
			break;
		case 0xae:
			alu(7, size, getR(size, AX), memRead(size, dst + di));
			usesDi = true;
			break;
		case 0x6c: {
			uint32 v = 0;
			for (int i = 0; i < size; i++)
				v |= _bus->portIn(get16(DX) + i) << (8 * i);
			memWrite(size, dst + di, v);
			usesDi = true;
			break;
		}
		default: { // 6e
			const uint32 v = memRead(size, src + si);
			for (int i = 0; i < size; i++)
				_bus->portOut(get16(DX) + i, (uint8)(v >> (8 * i)));
			usesSi = true;
			break;
		}
		}
		if (usesSi)
			si = (si + step) & am;
		if (usesDi)
			di = (di + step) & am;
		n--;
		if (!rep)
			break;
		if (n & 1)
			count++;
		if (compare && (_zres == 0) != (rep == 1))
			break;
	}
	const uint32 keep = ~am;
	if (usesSi)
		r[SI] = (r[SI] & keep) | si;
	if (usesDi)
		r[DI] = (r[DI] & keep) | di;
	if (rep)
		r[CX] = (r[CX] & keep) | n;
}

void Cpu::bitOp(int op, uint32 bit, bool regBit) {
	const int size = _op32 ? 4 : 2;
	if (!_isReg && regBit)
		_ea += (sext(size, bit) >> (size == 4 ? 5 : 4)) * size;
	const uint32 m = 1u << (bit & (size * 8 - 1));
	uint32 v = getM(size);
	_cf = (v & m) != 0;
	if (op == 0)
		return;
	if (op == 1)
		v |= m;
	else if (op == 2)
		v &= ~m;
	else
		v ^= m;
	setM(size, v);
}

void Cpu::twoByte() {
	const uint8 op = fetch8();
	const int size = _op32 ? 4 : 2;
	if ((op & 0xf0) == 0x80) {
		const int32 d = _op32 ? (int32)fetch32() : (int16)fetch16();
		if (cond(op & 15))
			ip = (ip + d) & 0xffff;
		return;
	}
	if ((op & 0xf0) == 0x90) {
		decode();
		setM(1, cond(op & 15) ? 1 : 0);
		return;
	}
	switch (op) {
	case 0x00: // does not exist in real mode
		decode();
		interrupt(6);
		break;
	case 0x01:
		decode();
		if (_reg == 4)
			setM(2, 0); // smsw: real mode
		else
			fail("opcode 0f 01", _modrm);
		break;
	case 0x02:
		decode();
		break;
	case 0x06:
		break;
	case 0x20:
		decode();
		r[_rm] = 0;
		break;
	case 0x22:
		decode();
		break;
	case 0xa0:
		push(s[FS]);
		break;
	case 0xa1:
		s[FS] = (uint16)pop();
		break;
	case 0xa8:
		push(s[GS]);
		break;
	case 0xa9:
		s[GS] = (uint16)pop();
		break;
	case 0xa3:
		decode();
		bitOp(0, getR(size, _reg), true);
		break;
	case 0xab:
		decode();
		bitOp(1, getR(size, _reg), true);
		break;
	case 0xb3:
		decode();
		bitOp(2, getR(size, _reg), true);
		break;
	case 0xbb:
		decode();
		bitOp(3, getR(size, _reg), true);
		break;
	case 0xba: {
		decode();
		const uint8 bit = fetch8();
		bitOp(_reg & 3, bit, false);
		break;
	}
	case 0xa4:
	case 0xac: {
		decode();
		const uint8 n = fetch8();
		setM(size, shiftDouble(op == 0xac, size, getM(size), getR(size, _reg), n));
		break;
	}
	case 0xa5:
	case 0xad:
		decode();
		setM(size, shiftDouble(op == 0xad, size, getM(size), getR(size, _reg), low(CX)));
		break;
	case 0xaf: {
		decode();
		const int64 v = (int64)sext(size, getR(size, _reg)) * sext(size, getM(size));
		setR(size, _reg, (uint32)v & mask(size));
		_cf = _of = v != sext(size, (uint32)v & mask(size));
		break;
	}
	case 0xb2:
	case 0xb4:
	case 0xb5: {
		decode();
		const uint32 off = memRead(size, _ea);
		s[op == 0xb2 ? SS : op == 0xb4 ? FS : GS] = rd16(_ea + size);
		setR(size, _reg, off);
		break;
	}
	case 0xb6:
		decode();
		setR(size, _reg, getM(1));
		break;
	case 0xb7:
		decode();
		setR(size, _reg, getM(2));
		break;
	case 0xbe:
		decode();
		setR(size, _reg, (uint32)sext(1, getM(1)) & mask(size));
		break;
	case 0xbf:
		decode();
		setR(size, _reg, (uint32)sext(2, getM(2)) & mask(size));
		break;
	case 0xbc:
	case 0xbd: {
		decode();
		const uint32 v = getM(size);
		_zres = v ? 1 : 0;
		if (v) {
			int bit = op == 0xbc ? 0 : size * 8 - 1;
			while (!((v >> bit) & 1))
				bit += op == 0xbc ? 1 : -1;
			setR(size, _reg, bit);
		}
		break;
	}
	default:
		ip = (ip - 2) & 0xffff;
		fail("opcode 0f", op);
		break;
	}
}

void Cpu::run(uint64 limit) {
	stop = false;
	while (count < limit && !stop && !halted)
		one();
}

void Cpu::one() {
	const uint32 start = ip;
	int rep = 0;
	_op32 = _ad32 = false;
	_segOver = -1;
	count++;

	uint8 op = 0;
	for (bool prefix = true; prefix;) {
		op = fetch8();
		switch (op) {
		case 0x26:
			_segOver = ES;
			break;
		case 0x2e:
			_segOver = CS;
			break;
		case 0x36:
			_segOver = SS;
			break;
		case 0x3e:
			_segOver = DS;
			break;
		case 0x64:
			_segOver = FS;
			break;
		case 0x65:
			_segOver = GS;
			break;
		case 0x66:
			_op32 = true;
			break;
		case 0x67:
			_ad32 = true;
			break;
		case 0xf0:
			break;
		case 0xf2:
			rep = 2;
			break;
		case 0xf3:
			rep = 1;
			break;
		default:
			prefix = false;
			break;
		}
	}
	const int size = _op32 ? 4 : 2;

	if (op < 0x40 && (op & 7) < 6) {
		aluForm(op >> 3, op & 7);
		return;
	}
	switch (op) {
	case 0x06:
		push(s[ES]);
		break;
	case 0x07:
		s[ES] = (uint16)pop();
		break;
	case 0x0e:
		push(s[CS]);
		break;
	case 0x0f:
		twoByte();
		break;
	case 0x16:
		push(s[SS]);
		break;
	case 0x17:
		s[SS] = (uint16)pop();
		one(); // no interrupt before the next instruction
		break;
	case 0x1e:
		push(s[DS]);
		break;
	case 0x1f:
		s[DS] = (uint16)pop();
		break;
	case 0x27:
	case 0x2f: { // daa, das
		const uint8 al = low(AX);
		const bool c = _cf, sub = op == 0x2f;
		uint8 v = al;
		_cf = false;
		if ((al & 15) > 9 || _af) {
			v += sub ? -6 : 6;
			_cf = c || (sub ? al < 6 : al > 0xf9);
			_af = true;
		} else {
			_af = false;
		}
		if (al > 0x99 || c) {
			v += sub ? -0x60 : 0x60;
			_cf = true;
		}
		setLow(AX, v);
		result(1, v);
		break;
	}
	case 0x37:
	case 0x3f: // aaa, aas
		if ((low(AX) & 15) > 9 || _af) {
			if (op == 0x37) {
				set16(AX, get16(AX) + 0x106);
			} else {
				set16(AX, get16(AX) - 6);
				setHigh(AX, high(AX) - 1);
			}
			_af = _cf = true;
		} else {
			_af = _cf = false;
		}
		setLow(AX, low(AX) & 15);
		break;
	case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47:
		setR(size, op & 7, incDec(size, getR(size, op & 7), false));
		break;
	case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d: case 0x4e: case 0x4f:
		setR(size, op & 7, incDec(size, getR(size, op & 7), true));
		break;
	case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
		push(getR(size, op & 7));
		break;
	case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
		setR(size, op & 7, pop());
		break;
	case 0x60: {
		const uint32 sp = r[SP];
		for (int i = 0; i < 8; i++)
			push(i == SP ? sp : r[i]);
		break;
	}
	case 0x61:
		for (int i = 7; i >= 0; i--) {
			const uint32 v = pop();
			if (i != SP)
				setR(size, i, v);
		}
		break;
	case 0x62: { // bound
		decode();
		const int32 v = sext(size, getR(size, _reg));
		if (v < sext(size, memRead(size, _ea)) || v > sext(size, memRead(size, _ea + size)))
			interrupt(5);
		break;
	}
	case 0x68:
		push(fetchOp());
		break;
	case 0x69:
	case 0x6b: {
		decode();
		const int32 b = op == 0x6b ? (int8)fetch8() : sext(size, fetchOp());
		const int64 v = (int64)sext(size, getM(size)) * b;
		setR(size, _reg, (uint32)v & mask(size));
		_cf = _of = v != sext(size, (uint32)v & mask(size));
		break;
	}
	case 0x6a:
		push((uint32)(int32)(int8)fetch8());
		break;
	case 0x6c: case 0x6d: case 0x6e: case 0x6f:
	case 0xa4: case 0xa5: case 0xa6: case 0xa7:
	case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
		stringOp(op, rep);
		break;
	case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
	case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: {
		const int8 d = (int8)fetch8();
		if (cond(op & 15))
			ip = (ip + d) & 0xffff;
		break;
	}
	case 0x80:
	case 0x82: {
		decode();
		const uint8 imm = fetch8();
		const uint8 which = _reg;
		const uint32 v = alu(which, 1, getM(1), imm);
		if (which != 7)
			setM(1, v);
		break;
	}
	case 0x81:
	case 0x83: {
		decode();
		const uint32 imm = op == 0x81 ? fetchOp() : (uint32)(int32)(int8)fetch8() & mask(size);
		const uint32 v = alu(_reg, size, getM(size), imm);
		if (_reg != 7)
			setM(size, v);
		break;
	}
	case 0x84:
		decode();
		alu(4, 1, getM(1), getR(1, _reg));
		break;
	case 0x85:
		decode();
		alu(4, size, getM(size), getR(size, _reg));
		break;
	case 0x86:
	case 0x87: {
		const int z = op == 0x86 ? 1 : size;
		decode();
		const uint32 a = getM(z);
		setM(z, getR(z, _reg));
		setR(z, _reg, a);
		break;
	}
	case 0x88:
		decode();
		setM(1, getR(1, _reg));
		break;
	case 0x89:
		decode();
		setM(size, getR(size, _reg));
		break;
	case 0x8a:
		decode();
		setR(1, _reg, getM(1));
		break;
	case 0x8b:
		decode();
		setR(size, _reg, getM(size));
		break;
	case 0x8c:
		decode();
		setM(_isReg ? size : 2, s[_reg < 6 ? _reg : 0]);
		break;
	case 0x8d:
		decode();
		setR(size, _reg, _eaOff & mask(size));
		break;
	case 0x8e:
		decode();
		if (_reg < 6 && _reg != CS)
			s[_reg] = (uint16)getM(2);
		if (_reg == SS)
			one(); // no interrupt before the next instruction
		break;
	case 0x8f: {
		const uint32 v = pop();
		decode();
		setM(size, v);
		break;
	}
	case 0x90:
		break;
	case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: {
		const uint32 a = getR(size, AX);
		setR(size, AX, getR(size, op & 7));
		setR(size, op & 7, a);
		break;
	}
	case 0x98:
		if (_op32)
			r[AX] = (uint32)(int32)(int16)r[AX];
		else
			set16(AX, (uint16)(int16)(int8)low(AX));
		break;
	case 0x99:
		if (_op32)
			r[DX] = (int32)r[AX] < 0 ? 0xffffffff : 0;
		else
			set16(DX, (int16)get16(AX) < 0 ? 0xffff : 0);
		break;
	case 0x9a: {
		const uint32 off = fetchOp();
		const uint16 seg = fetch16();
		push(s[CS]);
		push(ip);
		s[CS] = seg;
		ip = off & 0xffff;
		break;
	}
	case 0x9b:
		break;
	case 0x9c:
		push(flags());
		break;
	case 0x9d:
		setFlags(pop());
		break;
	case 0x9e:
		setFlags((flags() & 0xffffff00) | high(AX));
		break;
	case 0x9f:
		setHigh(AX, (uint8)flags());
		break;
	case 0xa0: case 0xa1: case 0xa2: case 0xa3: {
		const int z = (op & 1) ? size : 1;
		const uint32 a = segBase(DS) + (_ad32 ? fetch32() : fetch16());
		if (op < 0xa2)
			setR(z, AX, memRead(z, a));
		else
			memWrite(z, a, getR(z, AX));
		break;
	}
	case 0xa8:
		alu(4, 1, low(AX), fetch8());
		break;
	case 0xa9:
		alu(4, size, getR(size, AX), fetchOp());
		break;
	case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7:
		setR(1, op & 7, fetch8());
		break;
	case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf:
		setR(size, op & 7, fetchOp());
		break;
	case 0xc0:
	case 0xc1: {
		const int z = op == 0xc0 ? 1 : size;
		decode();
		const uint8 n = fetch8();
		setM(z, shift(_reg, z, getM(z), n));
		break;
	}
	case 0xc2: {
		const uint16 n = fetch16();
		ip = pop() & 0xffff;
		set16(SP, get16(SP) + n);
		break;
	}
	case 0xc3:
		ip = pop() & 0xffff;
		break;
	case 0xc4:
	case 0xc5: {
		decode();
		const uint32 off = memRead(size, _ea);
		s[op == 0xc4 ? ES : DS] = rd16(_ea + size);
		setR(size, _reg, off);
		break;
	}
	case 0xc6: {
		decode();
		const uint8 imm = fetch8();
		setM(1, imm);
		break;
	}
	case 0xc7: {
		decode();
		const uint32 imm = fetchOp();
		setM(size, imm);
		break;
	}
	case 0xc8: { // enter
		const uint16 n = fetch16();
		const uint8 level = fetch8() & 31;
		push(getR(size, BP));
		const uint16 frame = get16(SP);
		if (level) {
			for (int i = 1; i < level; i++) {
				set16(BP, get16(BP) - size);
				push(memRead(size, linear(s[SS], get16(BP))));
			}
			push(frame);
		}
		set16(BP, frame);
		set16(SP, get16(SP) - n);
		break;
	}
	case 0xc9:
		set16(SP, get16(BP));
		setR(size, BP, pop());
		break;
	case 0xca:
	case 0xcb: {
		const uint16 n = op == 0xca ? fetch16() : 0;
		ip = pop() & 0xffff;
		s[CS] = (uint16)pop();
		set16(SP, get16(SP) + n);
		break;
	}
	case 0xcc:
		interrupt(3);
		break;
	case 0xcd: {
		const uint8 n = fetch8();
		interrupt(n);
		break;
	}
	case 0xce:
		if (_of)
			interrupt(4);
		break;
	case 0xcf:
		ip = pop() & 0xffff;
		s[CS] = (uint16)pop();
		setFlags(pop());
		break;
	case 0xd0: case 0xd1: case 0xd2: case 0xd3: {
		const int z = (op & 1) ? size : 1;
		decode();
		setM(z, shift(_reg, z, getM(z), (op & 2) ? low(CX) : 1));
		break;
	}
	case 0xd4: {
		const uint8 b = fetch8();
		if (!b) {
			interrupt(0);
			break;
		}
		const uint8 al = low(AX);
		setHigh(AX, al / b);
		setLow(AX, al % b);
		result(1, low(AX));
		break;
	}
	case 0xd5: {
		const uint8 b = fetch8();
		const uint8 v = (uint8)(low(AX) + high(AX) * b);
		set16(AX, v);
		result(1, v);
		break;
	}
	case 0xd6:
		setLow(AX, _cf ? 0xff : 0);
		break;
	case 0xd7:
		setLow(AX, rd8(segBase(DS) + (_ad32 ? r[BX] + low(AX) : (uint16)(get16(BX) + low(AX)))));
		break;
	case 0xd8: case 0xd9: case 0xda: case 0xdb: case 0xdc: case 0xdd: case 0xde: case 0xdf:
		decode(); // no coprocessor: the instruction has no effect
		break;
	case 0xe0: case 0xe1: case 0xe2: case 0xe3: {
		const int8 d = (int8)fetch8();
		uint32 n = _ad32 ? r[CX] : get16(CX);
		bool jump;
		if (op == 0xe3) {
			jump = n == 0;
		} else {
			n = (n - 1) & (_ad32 ? 0xffffffff : 0xffff);
			if (_ad32)
				r[CX] = n;
			else
				set16(CX, (uint16)n);
			jump = n != 0;
			if (op == 0xe0)
				jump = jump && _zres != 0;
			else if (op == 0xe1)
				jump = jump && _zres == 0;
		}
		if (jump)
			ip = (ip + d) & 0xffff;
		break;
	}
	case 0xe4: case 0xe5: case 0xec: case 0xed: {
		const uint16 port = op < 0xe8 ? fetch8() : get16(DX);
		const int z = (op & 1) ? size : 1;
		uint32 v = 0;
		for (int i = 0; i < z; i++)
			v |= _bus->portIn(port + i) << (8 * i);
		setR(z, AX, v);
		break;
	}
	case 0xe6: case 0xe7: case 0xee: case 0xef: {
		const uint16 port = op < 0xe8 ? fetch8() : get16(DX);
		const int z = (op & 1) ? size : 1;
		const uint32 v = getR(z, AX);
		for (int i = 0; i < z; i++)
			_bus->portOut(port + i, (uint8)(v >> (8 * i)));
		break;
	}
	case 0xe8: {
		const uint32 d = fetchOp();
		push(ip);
		ip = (ip + d) & 0xffff;
		break;
	}
	case 0xe9: {
		const uint32 d = fetchOp();
		ip = (ip + d) & 0xffff;
		break;
	}
	case 0xea: {
		const uint32 off = fetchOp();
		s[CS] = fetch16();
		ip = off & 0xffff;
		break;
	}
	case 0xeb: {
		const int8 d = (int8)fetch8();
		ip = (ip + d) & 0xffff;
		break;
	}
	case 0xf1: {
		const uint8 n = fetch8();
		if (!_bus->service(n)) {
			ip = start;
			stop = true;
		}
		break;
	}
	case 0xf4:
		halted = true;
		break;
	case 0xf5:
		_cf = !_cf;
		break;
	case 0xf6:
		group3(1);
		break;
	case 0xf7:
		group3(size);
		break;
	case 0xf8:
		_cf = false;
		break;
	case 0xf9:
		_cf = true;
		break;
	case 0xfa:
		_if = false;
		break;
	case 0xfb:
		_if = true;
		break;
	case 0xfc:
		_df = false;
		break;
	case 0xfd:
		_df = true;
		break;
	case 0xfe:
		decode();
		setM(1, incDec(1, getM(1), _reg == 1));
		break;
	case 0xff:
		decode();
		switch (_reg) {
		case 0:
		case 1:
			setM(size, incDec(size, getM(size), _reg == 1));
			break;
		case 2: {
			const uint32 t = getM(size);
			push(ip);
			ip = t & 0xffff;
			break;
		}
		case 3: {
			const uint32 off = memRead(size, _ea);
			const uint16 seg = rd16(_ea + size);
			push(s[CS]);
			push(ip);
			s[CS] = seg;
			ip = off & 0xffff;
			break;
		}
		case 4:
			ip = getM(size) & 0xffff;
			break;
		case 5: {
			const uint32 off = memRead(size, _ea);
			s[CS] = rd16(_ea + size);
			ip = off & 0xffff;
			break;
		}
		case 6:
			push(getM(size));
			break;
		default:
			fail("opcode ff", _modrm);
			break;
		}
		break;
	default:
		ip = start;
		fail("opcode", op);
		break;
	}
}

} // End of namespace Hell
