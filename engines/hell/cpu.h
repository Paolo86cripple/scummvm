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

#ifndef HELL_CPU_H
#define HELL_CPU_H

#include "common/endian.h"
#include "common/str.h"

namespace Hell {

/** The hardware that the processor talks to. */
class CpuBus {
public:
	virtual ~CpuBus() {}
	virtual uint8 portIn(uint16 port) = 0;
	virtual void portOut(uint16 port, uint8 value) = 0;
	/** A service call (the two bytes F1 nn in the ROM area). Returns false to run the call again later. */
	virtual bool service(uint8 number) = 0;
};

enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { ES, CS, SS, DS, FS, GS };

/** An 80386 in real mode: integer instructions only. */
class Cpu {
public:
	enum { kPageBits = 12, kPageSize = 1 << kPageBits, kPageCount = 0x100000 >> kPageBits };

	explicit Cpu(CpuBus *bus);

	uint32 r[8];
	uint16 s[6];
	uint32 ip;
	uint8 *page[kPageCount];
	/** Instructions executed so far. */
	uint64 count;
	bool halted;
	/** Set by the bus to leave run() early. */
	bool stop;
	Common::String error;

	/** Execute until count reaches limit, or stop, halted or an error. */
	void run(uint64 limit);

	bool interruptsEnabled() const { return _if; }
	void setInterrupts(bool on) { _if = on; }
	void interrupt(uint8 number);

	uint16 get16(int reg) const { return (uint16)r[reg]; }
	void set16(int reg, uint16 v) { r[reg] = (r[reg] & 0xffff0000) | v; }
	uint8 low(int reg) const { return (uint8)r[reg]; }
	uint8 high(int reg) const { return (uint8)(r[reg] >> 8); }
	void setLow(int reg, uint8 v) { r[reg] = (r[reg] & ~0xffu) | v; }
	void setHigh(int reg, uint8 v) { r[reg] = (r[reg] & ~0xff00u) | (v << 8); }

	static uint32 linear(uint16 seg, uint32 off) { return (seg << 4) + off; }
	uint8 rd8(uint32 a) const {
		a &= 0xfffff;
		return page[a >> kPageBits][a & (kPageSize - 1)];
	}
	uint16 rd16(uint32 a) const {
		a &= 0xfffff;
		if ((a & (kPageSize - 1)) == kPageSize - 1)
			return rd8(a) | (rd8(a + 1) << 8);
		return READ_LE_UINT16(page[a >> kPageBits] + (a & (kPageSize - 1)));
	}
	uint32 rd32(uint32 a) const {
		a &= 0xfffff;
		if ((a & (kPageSize - 1)) > kPageSize - 4)
			return rd16(a) | (rd16(a + 2) << 16);
		return READ_LE_UINT32(page[a >> kPageBits] + (a & (kPageSize - 1)));
	}
	void wr8(uint32 a, uint8 v) {
		a &= 0xfffff;
		page[a >> kPageBits][a & (kPageSize - 1)] = v;
	}
	void wr16(uint32 a, uint16 v) {
		a &= 0xfffff;
		if ((a & (kPageSize - 1)) == kPageSize - 1) {
			wr8(a, (uint8)v);
			wr8(a + 1, v >> 8);
		} else {
			WRITE_LE_UINT16(page[a >> kPageBits] + (a & (kPageSize - 1)), v);
		}
	}
	void wr32(uint32 a, uint32 v) {
		a &= 0xfffff;
		if ((a & (kPageSize - 1)) > kPageSize - 4) {
			wr16(a, (uint16)v);
			wr16(a + 2, v >> 16);
		} else {
			WRITE_LE_UINT32(page[a >> kPageBits] + (a & (kPageSize - 1)), v);
		}
	}

	void push16(uint16 v) {
		set16(SP, get16(SP) - 2);
		wr16(linear(s[SS], get16(SP)), v);
	}
	uint16 pop16() {
		const uint16 v = rd16(linear(s[SS], get16(SP)));
		set16(SP, get16(SP) + 2);
		return v;
	}
	void push32(uint32 v) {
		set16(SP, get16(SP) - 4);
		wr32(linear(s[SS], get16(SP)), v);
	}
	uint32 pop32() {
		const uint32 v = rd32(linear(s[SS], get16(SP)));
		set16(SP, get16(SP) + 4);
		return v;
	}

	uint32 flags() const;
	void setFlags(uint32 f);

private:
	CpuBus *_bus;
	// Flags. ZF, SF and PF come from the last result, sign-extended to 32 bits.
	uint32 _zres, _sres, _pres;
	bool _cf, _of, _af, _if, _df, _tf;
	uint32 _high;

	// The instruction being executed
	bool _op32, _ad32;
	int _segOver;
	uint8 _modrm, _rm, _reg;
	bool _isReg;
	uint32 _ea, _eaOff;

	uint8 fetch8() {
		const uint8 v = rd8(linear(s[CS], ip & 0xffff));
		ip = (ip + 1) & 0xffff;
		return v;
	}
	uint16 fetch16() {
		const uint16 v = rd16(linear(s[CS], ip & 0xffff));
		ip = (ip + 2) & 0xffff;
		return v;
	}
	uint32 fetch32() {
		const uint32 v = rd32(linear(s[CS], ip & 0xffff));
		ip = (ip + 4) & 0xffff;
		return v;
	}
	uint32 fetchOp() { return _op32 ? fetch32() : fetch16(); }

	uint32 segBase(int def) const { return s[_segOver >= 0 ? _segOver : def] << 4; }
	void decode();

	uint32 getR(int size, int n) const;
	void setR(int size, int n, uint32 v);
	uint32 getM(int size) const;
	void setM(int size, uint32 v);
	uint32 memRead(int size, uint32 a) const { return size == 1 ? rd8(a) : size == 2 ? rd16(a) : rd32(a); }
	void memWrite(int size, uint32 a, uint32 v) {
		if (size == 1)
			wr8(a, (uint8)v);
		else if (size == 2)
			wr16(a, (uint16)v);
		else
			wr32(a, v);
	}
	void push(uint32 v) {
		if (_op32)
			push32(v);
		else
			push16((uint16)v);
	}
	uint32 pop() { return _op32 ? pop32() : pop16(); }

	static uint32 mask(int size) { return size == 4 ? 0xffffffff : size == 2 ? 0xffff : 0xff; }
	static int32 sext(int size, uint32 v) { return size == 4 ? (int32)v : size == 2 ? (int32)(int16)v : (int32)(int8)v; }
	void result(int size, uint32 v) { _zres = _sres = _pres = (uint32)sext(size, v); }
	uint32 alu(int op, int size, uint32 a, uint32 b);
	uint32 incDec(int size, uint32 a, bool dec);
	uint32 shift(int op, int size, uint32 a, uint32 n);
	uint32 shiftDouble(bool right, int size, uint32 a, uint32 b, uint32 n);
	bool cond(int n) const;
	void aluForm(int op, int form);
	void group3(int size);
	void stringOp(uint8 opcode, int rep);
	void twoByte();
	void bitOp(int op, uint32 bit, bool regBit);
	void fail(const char *what, uint8 opcode);
	void one();
};

} // End of namespace Hell

#endif
