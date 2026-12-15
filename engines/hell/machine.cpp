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

#include "audio/audiostream.h"
#include "audio/decoders/raw.h"
#include "audio/fmopl.h"
#include "common/archive.h"
#include "common/debug.h"
#include "common/system.h"
#include "graphics/surface.h"

#include "hell/detection.h"
#include "hell/machine.h"

namespace Hell {

enum {
	kServiceWindow = 0xf0, // the VESA window function
	kServiceMouseReturn = 0xf1
};

Machine::Machine(const Common::FSNode &gameDir) : _cpu(this), _ended(false), _trace(false), _irr(0), _imr(0),
		_isr(0), _readIsr(false), _pitStart(0), _nextTimer(0), _port61(0), _scancode(0), _extended(false), _nextScan(0),
		_shiftFlags(0), _mouseMask(0), _mouseSeg(0), _mouseOff(0), _mouseButtons(0), _mouseEvents(0), _mouseX(320), _mouseY(100),
		_mickeyX(0), _mickeyY(0), _mouseMinX(0), _mouseMaxX(639), _mouseMinY(0), _mouseMaxY(199), _callMickeyX(0),
		_callMickeyY(0), _inMouseCall(false), _mouseGo(false), _mouseGoX(0), _mouseGoY(0), _nextMouse(0), _mode(3), _bank(0), _displayStart(0), _pitch(640), _dacIndex(0),
		_dacRead(0), _dacPart(0), _gameDir(gameDir), _psp(0), _dtaSeg(0), _dtaOff(0x80), _exitCode(0), _firstMcb(0),
		_onCd(false), _dmaFlip(false), _dspCommand(0), _dspReset(0), _dspTest(0), _mixerIndex(0), _dspNeed(0), _dspHave(0),
		_dspRate(11025), _dspBlock(0), _dspAuto(false), _dspActive(false), _dspPaused(false), _dspSpeaker(false),
		_dspLength(0), _dspStart(0), _dspEnd(0), _dspStream(nullptr), _dspStreamRate(0), _opl(nullptr), _oplTime(0), _oplReg(0),
		_oplControl(0) {
	_ram = new byte[kRamSize]();
	_video = new byte[kVideoSize]();
	_ems = new byte[kEmsPage * kEmsPages]();
	for (int i = 0; i < Cpu::kPageCount; i++)
		_cpu.page[i] = _ram + i * Cpu::kPageSize;
	for (int i = 0; i < 3; i++) {
		_pitReload[i] = 65536;
		_pitLatch[i] = 0;
		_pitLatched[i] = _pitHigh[i] = _pitReadHigh[i] = false;
		_pitMode[i] = 3;
		_presses[i] = _releases[i] = 0;
	}
	memset(_palette, 0, sizeof(_palette));
	memset(_vga, 0, sizeof(_vga));
	memset(_vgaIndex, 0, sizeof(_vgaIndex));
	memset(_dma, 0, sizeof(_dma));
	memset(_mixer, 0xff, sizeof(_mixer));
	memset(_oplTimer, 0, sizeof(_oplTimer));
	memset(_oplTimerStart, 0, sizeof(_oplTimerStart));
	memset(_dspArgs, 0, sizeof(_dspArgs));
	memset(&_mouseSaved, 0, sizeof(_mouseSaved));
	_emsUsed.resize(kEmsPages);
	for (int i = 0; i < 4; i++)
		_emsMap[i] = 0xffff;
	_emsHandles.resize(1);
	_emsHandles[0].used = true;
	memset(_emsHandles[0].name, 0, 8);
	_emsHandles[0].hasSaved = false;

	// The ROM: a service call and a return for each interrupt
	for (int i = 0; i < 256; i++) {
		byte *p = _ram + 0xf0000 + i * 16;
		p[0] = 0xf1;
		p[1] = i;
		int n = 2;
		if (i == 8) {
			p[n++] = 0xcd;
			p[n++] = 0x1c;
		}
		if (i >= 8 && i < 16) {
			const byte eoi[] = { 0x50, 0xb0, 0x20, 0xe6, 0x20, 0x58 };
			memcpy(p + n, eoi, sizeof(eoi));
			n += sizeof(eoi);
		}
		p[n] = 0xcf;
		WRITE_LE_UINT16(_ram + i * 4, i * 16);
		WRITE_LE_UINT16(_ram + i * 4 + 2, kRom);
	}
	byte *p = _ram + 0xf6700;
	p[0] = 0xf1;
	p[1] = 0x67;
	p[2] = 0xcf;
	memcpy(p + 10, "EMMXXXX0", 8);
	WRITE_LE_UINT16(_ram + 0x67 * 4, 0);
	WRITE_LE_UINT16(_ram + 0x67 * 4 + 2, 0xf670);
	p = _ram + 0xf8000;
	p[0] = 0xf1;
	p[1] = kServiceWindow;
	p[2] = 0xcb;
	p[16] = 0xf1;
	p[17] = kServiceMouseReturn;
	p[18] = 0xcf;

	// BIOS data area
	byte *bda = _ram + 0x400;
	WRITE_LE_UINT16(bda + 0x10, 0x0021);
	WRITE_LE_UINT16(bda + 0x13, 640);
	WRITE_LE_UINT16(bda + 0x1a, 0x1e);
	WRITE_LE_UINT16(bda + 0x1c, 0x1e);
	WRITE_LE_UINT16(bda + 0x80, 0x1e);
	WRITE_LE_UINT16(bda + 0x82, 0x3e);
	bda[0x49] = 3;
	WRITE_LE_UINT16(bda + 0x4a, 80);
	WRITE_LE_UINT16(bda + 0x63, 0x3d4);
	bda[0x84] = 24;
	WRITE_LE_UINT32(bda + 0x6c, 0x80000);

	// Memory for programs: one free block up to 640 KB
	_firstMcb = 0x60;
	byte *mcb = _ram + _firstMcb * 16;
	mcb[0] = 'Z';
	WRITE_LE_UINT16(mcb + 1, 0);
	WRITE_LE_UINT16(mcb + 3, 0x9fff - _firstMcb);

	_root.reset(new Common::FSDirectory(gameDir));
	_cd.reset(new Common::FSDirectory(gameDir.getChild("cd")));
	for (int i = 0; i < 5; i++) {
		DosFile *file = new DosFile();
		file->device = true;
		file->name = i == 3 ? "AUX" : i == 4 ? "PRN" : "CON";
		_handles.push_back(file);
		_handleOwner.push_back(0);
	}

	g_system->getTimeAndDate(_startDate);
	_nextTimer = timerPeriod();
	_opl = OPL::Config::create(OPL::Config::kOpl2);
	if (_opl && _opl->init()) {
		_opl->start(new Common::Functor0Mem<void, Machine>(this, &Machine::onOplTimer), 700);
	} else {
		delete _opl;
		_opl = nullptr;
	}
}

Machine::~Machine() {
	if (_opl)
		_opl->stop();
	delete _opl;
	g_system->getMixer()->stopHandle(_dspHandle);
	for (DosFile *file : _handles)
		if (file && --file->refs == 0) {
			flushFile(*file);
			delete file;
		}
	delete[] _ram;
	delete[] _video;
	delete[] _ems;
}

Common::String Machine::describe() const {
	return Common::String::format("cs:ip %04x:%04x ss:sp %04x:%04x ds %04x ax %04x bx %04x cx %04x dx %04x si %04x di %04x bp %04x mode %x psp %04x if %d irr %02x isr %02x imr %02x %s",
		_cpu.s[CS], _cpu.ip, _cpu.s[SS], _cpu.get16(SP), _cpu.s[DS], _cpu.get16(AX), _cpu.get16(BX), _cpu.get16(CX), _cpu.get16(DX),
		_cpu.get16(SI), _cpu.get16(DI), _cpu.get16(BP), _mode, _psp, _cpu.interruptsEnabled(), _irr, _isr, _imr, _cpu.error.c_str());
}

void Machine::writeConsole(const Common::String &text) {
	_console += text;
	if (_trace)
		debugN("%s", text.c_str());
}

// Time

uint32 Machine::timerPeriod() const {
	return (uint32)MAX<uint64>((uint64)_pitReload[0] * kMips * 1000000 / 1193182, 200);
}

uint16 Machine::pitCount(int channel) const {
	const uint64 clocks = (_cpu.count - (channel == 0 ? _pitStart : 0)) * 1193182 / ((uint64)kMips * 1000000);
	uint32 c = (uint32)(clocks % _pitReload[channel]);
	if (_pitMode[channel] == 3)
		c = (c * 2) % _pitReload[channel];
	return (uint16)(_pitReload[channel] - c);
}

void Machine::events() {
	const uint64 now = _cpu.count;
	if (now >= _nextTimer) {
		raise(0);
		_pitStart = _nextTimer;
		_nextTimer += timerPeriod();
		if (_nextTimer < now)
			_nextTimer = now + timerPeriod();
	}
	if (_dspActive && !_dspPaused && now >= _dspEnd) {
		_dspActive = false;
		raise(kDspIrq);
		if (_dspAuto)
			dspBlock(_dspBlock + 1, false);
	}
	if (!_scancodes.empty() && now >= _nextScan && !(_irr & 2) && !(_isr & 2)) {
		_scancode = _scancodes.pop();
		_nextScan = now + ticksFor(3000);
		raise(1);
	}
}

bool Machine::dispatchInterrupt() {
	if (!_cpu.interruptsEnabled())
		return false;
	const uint8 ready = _irr & ~_imr;
	for (int i = 0; i < 8; i++) {
		if (_isr & (1 << i))
			break;
		if (ready & (1 << i)) {
			_irr &= ~(1 << i);
			_isr |= 1 << i;
			_cpu.interrupt(8 + i);
			return true;
		}
	}
	return !(_isr) && mouseCall();
}

void Machine::advance(uint32 microseconds) {
	const uint64 end = _cpu.count + ticksFor(microseconds);
	while (_cpu.count < end && !_ended) {
		events();
		dispatchInterrupt();
		uint64 limit = MIN(end, _nextTimer);
		if (_dspActive && !_dspPaused)
			limit = MIN(limit, _dspEnd);
		if (!_scancodes.empty() && _nextScan > _cpu.count)
			limit = MIN(limit, _nextScan);
		if (_cpu.halted) {
			_cpu.count = MAX(_cpu.count, limit);
			continue;
		}
		const bool pending = (_irr & ~_imr) != 0 || !_scancodes.empty() || _mouseEvents;
		limit = MIN(limit, _cpu.count + (pending ? 100 : 5000));
		limit = MAX(limit, _cpu.count + 1);
		_cpu.run(limit);
		if (!_cpu.error.empty()) {
			warning("Hell: %s: %s", _cpu.error.c_str(), describe().c_str());
			_ended = true;
		} else if (_cpu.stop && _cpu.interruptsEnabled()) {
			// A service waits for an event: let the time pass.
			_cpu.count = MAX(_cpu.count, MIN(limit, _cpu.count + 500));
		}
	}
}

// Ports

void Machine::slowPort(uint16 port) {
	// An access to a card or chip on the old bus takes about a microsecond. Programs use it to wait.
	if ((port >= 0x40 && port < 0x44) || (port >= kDsp && port < kDsp + 16) || port == 0x388 || port == 0x389)
		_cpu.count += kMips;
}

uint8 Machine::portIn(uint16 port) {
	slowPort(port);
	if (port < 0x10) {
		if (port < 8) {
			DmaChannel &c = _dma[port >> 1];
			uint32 done = 0;
			if ((port >> 1) == kDspDma && _dspActive) {
				const uint64 t = MIN(_cpu.count, _dspEnd) - _dspStart;
				done = (uint32)(t * _dspRate / ((uint64)kMips * 1000000));
			}
			const uint32 v = (port & 1) ? c.count - done : c.address + done;
			_dmaFlip = !_dmaFlip;
			return (uint8)(_dmaFlip ? v : v >> 8);
		}
		return 0;
	}
	switch (port) {
	case 0x20:
		return _readIsr ? _isr : _irr;
	case 0x21:
		return _imr;
	case 0x40:
	case 0x41:
	case 0x42: {
		const int n = port - 0x40;
		const uint16 v = _pitLatched[n] ? _pitLatch[n] : pitCount(n);
		_pitReadHigh[n] = !_pitReadHigh[n];
		if (_pitReadHigh[n])
			return (uint8)v;
		_pitLatched[n] = false;
		return v >> 8;
	}
	case 0x60:
		return _scancode;
	case 0x61:
		// Bit 4 is the refresh toggle, some code waits on it.
		return (_port61 & 0x0f) | ((_cpu.count / (15 * kMips)) & 1 ? 0x10 : 0) | ((_cpu.count / (500 * kMips)) & 1 ? 0x20 : 0);
	case 0x64:
		return _scancodes.empty() ? 0x14 : 0x15;
	case 0xa1:
		return 0xff;
	case 0x388:
	case 0x220 + 8:
	case 0x220:
		return oplStatus();
	case kDsp + 5:
		return _mixer[_mixerIndex];
	case kDsp + 6:
		return 0xff;
	case kDsp + 0xa:
		return _dspOut.empty() ? 0xff : _dspOut.pop();
	case kDsp + 0xc:
		return 0x7f;
	case kDsp + 0xe:
		return _dspOut.empty() ? 0x7f : 0xff;
	case 0x3c0:
		return _vgaIndex[5];
	case 0x3c4:
		return _vgaIndex[0];
	case 0x3c5:
		return _vga[0][_vgaIndex[0] & 63];
	case 0x3ce:
		return _vgaIndex[1];
	case 0x3cf:
		return _vga[1][_vgaIndex[1] & 63];
	case 0x3d4:
		return _vgaIndex[2];
	case 0x3d5:
		return _vga[2][_vgaIndex[2] & 63];
	case 0x3c7:
		return 3;
	case 0x3c8:
		return _dacIndex;
	case 0x3c9: {
		const uint8 v = _palette[_dacRead * 3 + _dacPart] >> 2;
		if (++_dacPart == 3) {
			_dacPart = 0;
			_dacRead++;
		}
		return v;
	}
	case 0x3cc:
		return 0xe3;
	case 0x3da: {
		// 60 pictures a second; the retrace takes 1 ms
		const uint32 t = (uint32)(microseconds() % 16683);
		const bool vertical = t < 1000;
		return (vertical ? 8 : 0) | (vertical || (t % 32) < 6 ? 1 : 0);
	}
	case 0x201:
		return 0xf0;
	default:
		return 0xff;
	}
}

void Machine::portOut(uint16 port, uint8 value) {
	slowPort(port);
	if (port < 0x10) {
		if (port < 8) {
			DmaChannel &c = _dma[port >> 1];
			uint32 &v = (port & 1) ? c.baseCount : c.baseAddress;
			_dmaFlip = !_dmaFlip;
			v = _dmaFlip ? (v & 0xff00) | value : (v & 0xff) | (value << 8);
			if (port & 1)
				c.count = v;
			else
				c.address = v;
		} else if (port == 0xa) {
			_dma[value & 3].masked = (value & 4) != 0;
		} else if (port == 0xb) {
			_dma[value & 3].mode = value;
		} else if (port == 0xc || port == 0xd) {
			_dmaFlip = false;
		}
		return;
	}
	switch (port) {
	case 0x20:
		if ((value & 0x18) == 8) {
			if (value & 2)
				_readIsr = value & 1;
		} else if (value & 0x20) {
			if (value & 0x40) {
				_isr &= ~(1 << (value & 7));
			} else {
				for (int i = 0; i < 8; i++)
					if (_isr & (1 << i)) {
						_isr &= ~(1 << i);
						break;
					}
			}
		}
		break;
	case 0x21:
		_imr = value;
		break;
	case 0x40:
	case 0x41:
	case 0x42: {
		const int n = port - 0x40;
		if (!_pitHigh[n]) {
			_pitLatch[n] = value;
			_pitHigh[n] = true;
		} else {
			_pitHigh[n] = false;
			const uint32 v = (_pitLatch[n] & 0xff) | (value << 8);
			_pitReload[n] = v ? v : 65536;
			if (n == 0) {
				_pitStart = _cpu.count;
				_nextTimer = _cpu.count + timerPeriod();
				_cpu.stop = true;
				if (_trace)
					debug("Hell: timer %u", _pitReload[0]);
			}
		}
		break;
	}
	case 0x43: {
		const int n = value >> 6;
		if (n == 3)
			break;
		if ((value & 0x30) == 0) {
			_pitLatch[n] = pitCount(n);
			_pitLatched[n] = true;
			_pitReadHigh[n] = false;
		} else {
			_pitMode[n] = (value >> 1) & 3;
			_pitHigh[n] = false;
			_pitReadHigh[n] = false;
		}
		break;
	}
	case 0x61:
		_port61 = value;
		break;
	case 0x81:
		_dma[2].page = value;
		break;
	case 0x82:
		_dma[3].page = value;
		break;
	case 0x83:
		_dma[1].page = value;
		break;
	case 0x87:
		_dma[0].page = value;
		break;
	case 0x388:
	case kDsp:
	case kDsp + 8:
		_oplReg = value;
		break;
	case 0x389:
	case kDsp + 1:
	case kDsp + 9:
		oplWrite(value);
		break;
	case kDsp + 4:
		_mixerIndex = value;
		break;
	case kDsp + 5:
		_mixer[_mixerIndex] = value;
		break;
	case kDsp + 6:
		if (_dspReset == 1 && value == 0) {
			_dspOut.clear();
			_dspOut.push(0xaa);
			_dspActive = _dspAuto = _dspPaused = false;
			_dspNeed = _dspHave = 0;
		}
		_dspReset = value;
		break;
	case kDsp + 0xc:
		dspWrite(value);
		break;
	case 0x3c0:
		_vgaIndex[5] = value;
		break;
	case 0x3c4:
		_vgaIndex[0] = value;
		break;
	case 0x3c5:
		_vga[0][_vgaIndex[0] & 63] = value;
		break;
	case 0x3ce:
		_vgaIndex[1] = value;
		break;
	case 0x3cf:
		_vga[1][_vgaIndex[1] & 63] = value;
		break;
	case 0x3d4:
		_vgaIndex[2] = value;
		break;
	case 0x3d5:
		_vga[2][_vgaIndex[2] & 63] = value;
		break;
	case 0x3c7:
		_dacRead = value;
		_dacPart = 0;
		break;
	case 0x3c8:
		_dacIndex = value;
		_dacPart = 0;
		break;
	case 0x3c9: {
		const uint8 v = value & 63;
		_palette[_dacIndex * 3 + _dacPart] = (v << 2) | (v >> 4);
		if (++_dacPart == 3) {
			_dacPart = 0;
			_dacIndex++;
		}
		break;
	}
	default:
		break;
	}
}

bool Machine::service(uint8 number) {
	switch (number) {
	case 0x08:
		WRITE_LE_UINT32(_ram + 0x46c, READ_LE_UINT32(_ram + 0x46c) + 1);
		return true;
	case 0x09:
		int9();
		return true;
	case 0x10:
		int10();
		return true;
	case 0x11:
		_cpu.set16(AX, READ_LE_UINT16(_ram + 0x410));
		return true;
	case 0x12:
		_cpu.set16(AX, 640);
		return true;
	case 0x15:
		_cpu.setHigh(AX, 0x86);
		setCarry(true);
		return true;
	case 0x16:
		return int16Service();
	case 0x1a:
		if (_cpu.high(AX) == 0) {
			const uint32 t = READ_LE_UINT32(_ram + 0x46c);
			_cpu.set16(CX, t >> 16);
			_cpu.set16(DX, (uint16)t);
			_cpu.setLow(AX, 0);
		} else {
			setCarry(true);
		}
		return true;
	case 0x20:
		dosExit(0, false, 0);
		return true;
	case 0x21:
		return int21();
	case 0x2f:
		return int2f();
	case 0x33:
		int33();
		return true;
	case 0x67:
		int67();
		return true;
	case kServiceWindow: {
		// A far call: the return address is on the stack, not an interrupt frame.
		if ((_cpu.get16(BX) & 0x100) == 0 && (_cpu.get16(BX) & 0xff) == 0)
			setBank(_cpu.get16(DX));
		else if (_cpu.get16(BX) & 0x100)
			_cpu.set16(DX, _bank);
		_cpu.set16(AX, 0x004f);
		return true;
	}
	case kServiceMouseReturn:
		memcpy(_cpu.r, _mouseSaved.r, sizeof(_cpu.r));
		memcpy(_cpu.s, _mouseSaved.s, sizeof(_cpu.s));
		_cpu.s[CS] = 0xf800;
		_cpu.ip = 18;
		_inMouseCall = false;
		return true;
	default:
		if (_trace && number < 0x80 && number != 0x1c && number != 0x28)
			debug("Hell: unhandled interrupt %02x ax %04x", number, _cpu.get16(AX));
		return true;
	}
}

void Machine::setCarry(bool on) {
	const uint32 a = Cpu::linear(_cpu.s[SS], (uint16)(_cpu.get16(SP) + 4));
	const uint16 f = _cpu.rd16(a);
	_cpu.wr16(a, on ? f | 1 : f & ~1);
}

void Machine::setZero(bool on) {
	const uint32 a = Cpu::linear(_cpu.s[SS], (uint16)(_cpu.get16(SP) + 4));
	const uint16 f = _cpu.rd16(a);
	_cpu.wr16(a, on ? f | 0x40 : f & ~0x40);
}

// Keyboard

void Machine::key(uint8 scancode, bool down, bool extended) {
	if (extended)
		_scancodes.push(0xe0);
	_scancodes.push(down ? scancode : scancode | 0x80);
}

bool Machine::bufferKey(uint16 k) {
	byte *bda = _ram + 0x400;
	const uint16 tail = READ_LE_UINT16(bda + 0x1c);
	const uint16 next = tail + 2 >= 0x3e ? 0x1e : tail + 2;
	if (next == READ_LE_UINT16(bda + 0x1a))
		return false;
	WRITE_LE_UINT16(bda + tail, k);
	WRITE_LE_UINT16(bda + 0x1c, next);
	return true;
}

void Machine::int9() {
	static const char *const normal = "\0\0331234567890-=\010\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
	static const char *const shifted = "\0\033!@#$%^&*()_+\010\0QWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
	const uint8 code = _scancode;
	if (code == 0xe0) {
		_extended = true;
		return;
	}
	const bool up = (code & 0x80) != 0;
	const uint8 k = code & 0x7f;
	const bool extended = _extended;
	_extended = false;
	uint8 bit = 0;
	if (k == 0x36)
		bit = 1;
	else if (k == 0x2a)
		bit = 2;
	else if (k == 0x1d)
		bit = 4;
	else if (k == 0x38)
		bit = 8;
	if (bit) {
		if (up)
			_shiftFlags &= ~bit;
		else
			_shiftFlags |= bit;
		_ram[0x417] = _shiftFlags;
		return;
	}
	if (up)
		return;
	uint16 result = 0;
	if (k < 0x3a) {
		char c = (_shiftFlags & 3) ? shifted[k] : normal[k];
		if ((_shiftFlags & 4) && c >= 'a' && c <= 'z')
			c -= 'a' - 1;
		if (_shiftFlags & 8)
			c = 0;
		result = (k << 8) | (byte)c;
		if (!c && !(_shiftFlags & 8))
			return;
	} else if (k >= 0x3b && k <= 0x44) {
		const uint8 add = (_shiftFlags & 8) ? 0x2d : (_shiftFlags & 4) ? 0x23 : (_shiftFlags & 3) ? 0x19 : 0;
		result = (k + add) << 8;
	} else if (k >= 0x47 && k <= 0x53) {
		result = k << 8;
		if (extended)
			result |= 0; // the old functions report 0 for the grey keys as well
	} else {
		return;
	}
	bufferKey(result);
}

bool Machine::int16Service() {
	byte *bda = _ram + 0x400;
	const uint16 head = READ_LE_UINT16(bda + 0x1a);
	const bool empty = head == READ_LE_UINT16(bda + 0x1c);
	switch (_cpu.high(AX)) {
	case 0x00:
	case 0x10:
		if (empty) {
			_cpu.setInterrupts(true);
			return false;
		}
		_cpu.set16(AX, READ_LE_UINT16(bda + head));
		WRITE_LE_UINT16(bda + 0x1a, head + 2 >= 0x3e ? 0x1e : head + 2);
		break;
	case 0x01:
	case 0x11:
		setZero(empty);
		if (!empty)
			_cpu.set16(AX, READ_LE_UINT16(bda + head));
		break;
	case 0x02:
	case 0x12:
		_cpu.setLow(AX, _shiftFlags);
		break;
	case 0x05:
		_cpu.setLow(AX, bufferKey(_cpu.get16(CX)) ? 0 : 1);
		break;
	default:
		break;
	}
	return true;
}

// Mouse

void Machine::mouseMove(int dx, int dy) {
	if (!dx && !dy)
		return;
	_mickeyX += dx;
	_mickeyY += dy;
	_callMickeyX += dx;
	_callMickeyY += dy;
	_mouseX = CLIP(_mouseX + dx, _mouseMinX, _mouseMaxX);
	_mouseY = CLIP(_mouseY + dy, _mouseMinY, _mouseMaxY);
	_mouseEvents |= 1;
}

void Machine::mouseButton(int button, bool down) {
	if (button > 2)
		return;
	if (down) {
		_mouseButtons |= 1 << button;
		_presses[button]++;
	} else {
		_mouseButtons &= ~(1 << button);
		_releases[button]++;
	}
	_mouseEvents |= 2 << (button * 2 + (down ? 0 : 1));
}

// The programs keep their own cursor position and add the movement of the mouse to it, one pixel for
// each count. Their mouse handlers come from one library; this finds the position through the code:
//   handler+8: mov ax, DGROUP    handler+0x24: call far MOVE
//   MOVE+0x2c: mov ax, [y]       MOVE+0x33: mov dx, [x]
bool Machine::cursorAddress(uint32 &x, uint32 &y) const {
	const uint32 h = Cpu::linear(_mouseSeg, _mouseOff);
	if (_cpu.rd8(h + 8) != 0xb8 || _cpu.rd8(h + 0x24) != 0x9a)
		return false;
	const uint32 m = Cpu::linear(_cpu.rd16(h + 0x27), _cpu.rd16(h + 0x25));
	if (_cpu.rd8(m + 0x2c) != 0xa1 || _cpu.rd16(m + 0x33) != 0x168b)
		return false;
	const uint16 data = _cpu.rd16(h + 9);
	y = Cpu::linear(data, _cpu.rd16(m + 0x2d));
	x = Cpu::linear(data, _cpu.rd16(m + 0x35));
	return true;
}

void Machine::mouseTo(int x, int y) {
	_mouseGo = true;
	_mouseGoX = x;
	_mouseGoY = y;
	_mouseEvents |= 1;
}

bool Machine::mouseCall() {
	if (!_mouseEvents || _inMouseCall || _cpu.count < _nextMouse)
		return false;
	const uint16 events = _mouseEvents & _mouseMask;
	_mouseEvents = 0;
	if (!events || !(_mouseSeg | _mouseOff))
		return false;
	_nextMouse = _cpu.count + ticksFor(5000);
	_cpu.push16((uint16)_cpu.flags());
	_cpu.push16(_cpu.s[CS]);
	_cpu.push16((uint16)_cpu.ip);
	memcpy(_mouseSaved.r, _cpu.r, sizeof(_cpu.r));
	memcpy(_mouseSaved.s, _cpu.s, sizeof(_cpu.s));
	_inMouseCall = true;
	_cpu.halted = false;
	_cpu.setInterrupts(false);
	_cpu.set16(AX, events);
	_cpu.set16(BX, _mouseButtons);
	_cpu.set16(CX, _mouseX);
	_cpu.set16(DX, _mouseY);
	_cpu.set16(SI, _callMickeyX);
	_cpu.set16(DI, _callMickeyY);
	uint32 ax, ay;
	if (_mouseGo && cursorAddress(ax, ay)) {
		_cpu.set16(SI, (uint16)(_mouseGoX - (int16)_cpu.rd16(ax)));
		_cpu.set16(DI, (uint16)(_mouseGoY - (int16)_cpu.rd16(ay)));
	}
	_mouseGo = false;
	_callMickeyX = _callMickeyY = 0;
	_cpu.push16(0xf800);
	_cpu.push16(16);
	_cpu.s[CS] = _mouseSeg;
	_cpu.ip = _mouseOff;
	return true;
}

void Machine::int33() {
	switch (_cpu.get16(AX)) {
	case 0x00:
	case 0x21:
		_mouseMask = 0;
		_mouseMinX = _mouseMinY = 0;
		_mouseMaxX = 639;
		_mouseMaxY = _mode >= 0x100 ? 479 : 199;
		_mouseX = (_mouseMaxX + 1) / 2;
		_mouseY = (_mouseMaxY + 1) / 2;
		_mickeyX = _mickeyY = _callMickeyX = _callMickeyY = 0;
		_cpu.set16(AX, 0xffff);
		_cpu.set16(BX, 3);
		break;
	case 0x03:
		_cpu.set16(BX, _mouseButtons);
		_cpu.set16(CX, _mouseX);
		_cpu.set16(DX, _mouseY);
		break;
	case 0x04:
		_mouseX = CLIP<int>((int16)_cpu.get16(CX), _mouseMinX, _mouseMaxX);
		_mouseY = CLIP<int>((int16)_cpu.get16(DX), _mouseMinY, _mouseMaxY);
		break;
	case 0x05:
	case 0x06: {
		uint16 *counts = _cpu.get16(AX) == 5 ? _presses : _releases;
		const uint16 b = MIN<uint16>(_cpu.get16(BX), 2);
		_cpu.set16(AX, _mouseButtons);
		_cpu.set16(BX, counts[b]);
		counts[b] = 0;
		_cpu.set16(CX, _mouseX);
		_cpu.set16(DX, _mouseY);
		break;
	}
	case 0x07:
		_mouseMinX = MIN((int16)_cpu.get16(CX), (int16)_cpu.get16(DX));
		_mouseMaxX = MAX((int16)_cpu.get16(CX), (int16)_cpu.get16(DX));
		_mouseX = CLIP(_mouseX, _mouseMinX, _mouseMaxX);
		break;
	case 0x08:
		_mouseMinY = MIN((int16)_cpu.get16(CX), (int16)_cpu.get16(DX));
		_mouseMaxY = MAX((int16)_cpu.get16(CX), (int16)_cpu.get16(DX));
		_mouseY = CLIP(_mouseY, _mouseMinY, _mouseMaxY);
		break;
	case 0x0b:
		_cpu.set16(CX, (uint16)_mickeyX);
		_cpu.set16(DX, (uint16)_mickeyY);
		_mickeyX = _mickeyY = 0;
		break;
	case 0x0c:
	case 0x14: {
		const uint16 mask = _mouseMask, seg = _mouseSeg, off = _mouseOff;
		_mouseMask = _cpu.get16(CX);
		_mouseSeg = _cpu.s[ES];
		_mouseOff = _cpu.get16(DX);
		if (_cpu.get16(AX) == 0x14) {
			_cpu.set16(CX, mask);
			_cpu.s[ES] = seg;
			_cpu.set16(DX, off);
		}
		if (_trace)
			debug("Hell: mouse handler %04x:%04x mask %x", _mouseSeg, _mouseOff, _mouseMask);
		break;
	}
	case 0x15:
		_cpu.set16(BX, 64);
		break;
	case 0x1b:
		_cpu.set16(BX, 50);
		_cpu.set16(CX, 50);
		_cpu.set16(DX, 50);
		break;
	case 0x24:
		_cpu.set16(BX, 0x0700);
		_cpu.set16(CX, 0x0400);
		break;
	default:
		break;
	}
}

// Display

void Machine::setBank(uint16 bank) {
	_bank = bank;
	const uint32 base = ((uint32)bank << 16) & (kVideoSize - 1);
	for (int i = 0; i < 16; i++)
		_cpu.page[0xa0 + i] = _video + base + i * Cpu::kPageSize;
}

void Machine::setMode(uint16 mode) {
	if (_trace)
		debug("Hell: video mode %x", mode);
	if (!(mode & 0x8000))
		memset(_video, 0, kVideoSize);
	_mode = mode & 0x1ff;
	_displayStart = 0;
	_pitch = _mode == 0x13 ? 320 : 640;
	if (_mode == 0x103)
		_pitch = 800;
	_ram[0x449] = _mode < 0x100 ? _mode : 0x62;
	WRITE_LE_UINT16(_ram + 0x44a, 80);
	setBank(0);
	static const byte ega[16 * 3] = {
		0, 0, 0, 0, 0, 170, 0, 170, 0, 0, 170, 170, 170, 0, 0, 170, 0, 170, 170, 85, 0, 170, 170, 170,
		85, 85, 85, 85, 85, 255, 85, 255, 85, 85, 255, 255, 255, 85, 85, 255, 85, 255, 255, 255, 85, 255, 255, 255
	};
	memcpy(_palette, ega, sizeof(ega));
}

bool Machine::draw(Graphics::Surface &surface) {
	if (_mode < 0x13 || (_mode > 0x13 && _mode < 0x100)) {
		surface.fillRect(Common::Rect(surface.w, surface.h), 0);
		return false;
	}
	if (_mode == 0x13) {
		surface.fillRect(Common::Rect(surface.w, surface.h), 0);
		for (int y = 0; y < 400; y++) {
			byte *dst = (byte *)surface.getBasePtr(0, 40 + y);
			const byte *src = _video + (y / 2) * 320;
			for (int x = 0; x < 640; x++)
				dst[x] = src[x / 2];
		}
		return true;
	}
	const int height = _mode == 0x100 ? 400 : 480;
	for (int y = 0; y < surface.h; y++) {
		byte *dst = (byte *)surface.getBasePtr(0, y);
		const uint32 line = y + _displayStart;
		if (y < height && (line + 1) * _pitch <= kVideoSize)
			memcpy(dst, _video + line * _pitch, surface.w);
		else
			memset(dst, 0, surface.w);
	}
	return true;
}

void Machine::int10() {
	const uint8 ah = _cpu.high(AX), al = _cpu.low(AX);
	switch (ah) {
	case 0x00:
		setMode(al & 0x7f);
		_cpu.setLow(AX, 0x30);
		break;
	case 0x02:
		WRITE_LE_UINT16(_ram + 0x450, _cpu.get16(DX));
		break;
	case 0x03:
		_cpu.set16(CX, 0x0607);
		_cpu.set16(DX, READ_LE_UINT16(_ram + 0x450));
		break;
	case 0x08:
		_cpu.set16(AX, 0x0720);
		break;
	case 0x0e:
		writeConsole(Common::String((char)al));
		break;
	case 0x0f:
		_cpu.set16(AX, 0x5000 | (_mode < 0x100 ? _mode : 0x62));
		_cpu.setHigh(BX, 0);
		break;
	case 0x10:
		switch (al) {
		case 0x10: {
			byte *p = _palette + (_cpu.get16(BX) & 0xff) * 3;
			p[0] = (_cpu.high(DX) & 63) * 255 / 63;
			p[1] = (_cpu.high(CX) & 63) * 255 / 63;
			p[2] = (_cpu.low(CX) & 63) * 255 / 63;
			break;
		}
		case 0x12:
		case 0x17: {
			uint32 a = Cpu::linear(_cpu.s[ES], _cpu.get16(DX));
			const uint16 first = _cpu.get16(BX), n = _cpu.get16(CX);
			for (int i = first * 3; i < MIN<int>((first + n) * 3, 768); i++, a++) {
				if (al == 0x12) {
					const uint8 v = _cpu.rd8(a) & 63;
					_palette[i] = (v << 2) | (v >> 4);
				} else {
					_cpu.wr8(a, _palette[i] >> 2);
				}
			}
			break;
		}
		case 0x15: {
			const byte *p = _palette + (_cpu.get16(BX) & 0xff) * 3;
			_cpu.setHigh(DX, p[0] >> 2);
			_cpu.setHigh(CX, p[1] >> 2);
			_cpu.setLow(CX, p[2] >> 2);
			break;
		}
		default:
			break;
		}
		break;
	case 0x11:
		if (al == 0x30) {
			_cpu.s[ES] = 0xf900;
			_cpu.set16(BP, 0);
			_cpu.set16(CX, 16);
			_cpu.setLow(DX, 24);
		}
		break;
	case 0x12:
		if (_cpu.low(BX) == 0x10)
			_cpu.set16(BX, 0x0003);
		else
			_cpu.setLow(AX, 0x12);
		break;
	case 0x1a:
		if (al == 0) {
			_cpu.setLow(AX, 0x1a);
			_cpu.set16(BX, 8);
		}
		break;
	case 0x4f:
		vesa();
		break;
	default:
		break;
	}
}

void Machine::vesa() {
	uint32 a = Cpu::linear(_cpu.s[ES], _cpu.get16(DI));
	switch (_cpu.low(AX)) {
	case 0x00: {
		for (int i = 0; i < 256; i++)
			_cpu.wr8(a + i, 0);
		_cpu.wr32(a, 0x41534556); // VESA
		_cpu.wr16(a + 4, 0x0102);
		_cpu.wr32(a + 6, 0xf9000000 + 0x100);
		_cpu.wr32(a + 14, 0xf9000000 + 0x120);
		_cpu.wr16(a + 18, kVideoSize >> 16);
		memcpy(_ram + 0xf9100, "ScummVM", 8);
		const uint16 modes[] = { 0x100, 0x101, 0x103, 0xffff };
		for (int i = 0; i < ARRAYSIZE(modes); i++)
			WRITE_LE_UINT16(_ram + 0xf9120 + i * 2, modes[i]);
		break;
	}
	case 0x01: {
		const uint16 mode = _cpu.get16(CX);
		if (mode != 0x100 && mode != 0x101 && mode != 0x103) {
			_cpu.set16(AX, 0x014f);
			return;
		}
		const uint16 w = mode == 0x103 ? 800 : 640, h = mode == 0x100 ? 400 : mode == 0x101 ? 480 : 600;
		for (int i = 0; i < 256; i++)
			_cpu.wr8(a + i, 0);
		_cpu.wr16(a, 0x1f);
		_cpu.wr8(a + 2, 7); // window A: exists, readable, writable
		_cpu.wr16(a + 4, 64);
		_cpu.wr16(a + 6, 64);
		_cpu.wr16(a + 8, 0xa000);
		_cpu.wr32(a + 12, 0xf8000000);
		_cpu.wr16(a + 16, w);
		_cpu.wr16(a + 18, w);
		_cpu.wr16(a + 20, h);
		_cpu.wr8(a + 22, 8);
		_cpu.wr8(a + 23, 16);
		_cpu.wr8(a + 24, 1);
		_cpu.wr8(a + 25, 8);
		_cpu.wr8(a + 26, 1);
		_cpu.wr8(a + 27, 4);
		_cpu.wr8(a + 29, 1);
		_cpu.wr8(a + 30, 1);
		break;
	}
	case 0x02: {
		const uint16 mode = _cpu.get16(BX);
		const uint16 number = mode & 0x1ff;
		if (number >= 0x100 && number != 0x100 && number != 0x101 && number != 0x103) {
			_cpu.set16(AX, 0x014f);
			return;
		}
		setMode(mode);
		break;
	}
	case 0x03:
		_cpu.set16(BX, _mode);
		break;
	case 0x05:
		if (_cpu.high(BX) == 0) {
			if (_cpu.low(BX) == 0)
				setBank(_cpu.get16(DX));
		} else {
			_cpu.set16(DX, _bank);
		}
		break;
	case 0x06:
		if (_cpu.low(BX) == 0)
			_pitch = _cpu.get16(CX);
		_cpu.set16(BX, _pitch);
		_cpu.set16(CX, _pitch);
		_cpu.set16(DX, kVideoSize / _pitch);
		break;
	case 0x07:
		if ((_cpu.low(BX) & 0x7f) == 0)
			_displayStart = _cpu.get16(DX);
		else
			_cpu.set16(DX, _displayStart);
		break;
	default:
		_cpu.set16(AX, 0x014f);
		return;
	}
	_cpu.set16(AX, 0x004f);
}

// Expanded memory

void Machine::emsMap(int physical, uint16 page) {
	_emsMap[physical] = page;
	byte *base = page == 0xffff ? _ram + ((kEmsFrame + physical * 0x400) << 4) : _ems + page * kEmsPage;
	for (int i = 0; i < 4; i++)
		_cpu.page[(kEmsFrame >> 8) + physical * 4 + i] = base + i * Cpu::kPageSize;
}

uint16 Machine::emsFree() const {
	uint16 n = 0;
	for (bool used : _emsUsed)
		if (!used)
			n++;
	return n;
}

bool Machine::emsAlloc(EmsHandle &handle, uint16 count) {
	while (handle.pages.size() > count) {
		_emsUsed[handle.pages.back()] = false;
		handle.pages.pop_back();
	}
	if (count - handle.pages.size() > emsFree())
		return false;
	for (uint i = 0; handle.pages.size() < count; i++)
		if (!_emsUsed[i]) {
			_emsUsed[i] = true;
			handle.pages.push_back(i);
		}
	return true;
}

void Machine::int67() {
	const uint16 handle = _cpu.get16(DX);
	const bool valid = handle < _emsHandles.size() && _emsHandles[handle].used;
	uint8 result = 0;
	switch (_cpu.high(AX)) {
	case 0x40:
		break;
	case 0x41:
		_cpu.set16(BX, kEmsFrame);
		break;
	case 0x42:
		_cpu.set16(BX, emsFree());
		_cpu.set16(DX, kEmsPages);
		break;
	case 0x43:
	case 0x5a: {
		uint h = 1;
		while (h < _emsHandles.size() && _emsHandles[h].used)
			h++;
		if (h == _emsHandles.size())
			_emsHandles.resize(h + 1);
		EmsHandle &e = _emsHandles[h];
		e.pages.clear();
		e.used = false;
		e.hasSaved = false;
		memset(e.name, 0, 8);
		if (!emsAlloc(e, _cpu.get16(BX))) {
			result = 0x88;
			break;
		}
		e.used = true;
		_cpu.set16(DX, h);
		break;
	}
	case 0x44: {
		const uint8 physical = _cpu.low(AX);
		const uint16 page = _cpu.get16(BX);
		if (physical > 3)
			result = 0x8b;
		else if (page == 0xffff)
			emsMap(physical, 0xffff);
		else if (!valid)
			result = 0x83;
		else if (page >= _emsHandles[handle].pages.size())
			result = 0x8a;
		else
			emsMap(physical, _emsHandles[handle].pages[page]);
		break;
	}
	case 0x45:
		if (!valid) {
			result = 0x83;
		} else {
			emsAlloc(_emsHandles[handle], 0);
			if (handle)
				_emsHandles[handle].used = false;
		}
		break;
	case 0x46:
		_cpu.setLow(AX, 0x40);
		break;
	case 0x47:
		if (!valid) {
			result = 0x83;
		} else if (_emsHandles[handle].hasSaved) {
			result = 0x8d;
		} else {
			memcpy(_emsHandles[handle].saved, _emsMap, sizeof(_emsMap));
			_emsHandles[handle].hasSaved = true;
		}
		break;
	case 0x48:
		if (!valid) {
			result = 0x83;
		} else if (!_emsHandles[handle].hasSaved) {
			result = 0x8e;
		} else {
			for (int i = 0; i < 4; i++)
				emsMap(i, _emsHandles[handle].saved[i]);
			_emsHandles[handle].hasSaved = false;
		}
		break;
	case 0x4b: {
		uint16 n = 0;
		for (const EmsHandle &e : _emsHandles)
			n += e.used;
		_cpu.set16(BX, n);
		break;
	}
	case 0x4c:
		if (valid)
			_cpu.set16(BX, _emsHandles[handle].pages.size());
		else
			result = 0x83;
		break;
	case 0x4d: {
		uint32 a = Cpu::linear(_cpu.s[ES], _cpu.get16(DI));
		uint16 n = 0;
		for (uint i = 0; i < _emsHandles.size(); i++)
			if (_emsHandles[i].used) {
				_cpu.wr16(a, i);
				_cpu.wr16(a + 2, _emsHandles[i].pages.size());
				a += 4;
				n++;
			}
		_cpu.set16(BX, n);
		break;
	}
	case 0x4e: {
		const uint8 al = _cpu.low(AX);
		const uint32 dst = Cpu::linear(_cpu.s[ES], _cpu.get16(DI)), src = Cpu::linear(_cpu.s[DS], _cpu.get16(SI));
		if (al == 0 || al == 2)
			for (int i = 0; i < 4; i++)
				_cpu.wr16(dst + i * 2, _emsMap[i]);
		if (al == 1 || al == 2) {
			uint16 map[4];
			for (int i = 0; i < 4; i++)
				map[i] = _cpu.rd16(src + i * 2);
			for (int i = 0; i < 4; i++)
				emsMap(i, map[i]);
		}
		if (al == 3)
			_cpu.setLow(AX, 8);
		break;
	}
	case 0x50: {
		const uint32 a = Cpu::linear(_cpu.s[DS], _cpu.get16(SI));
		if (!valid) {
			result = 0x83;
			break;
		}
		for (uint16 i = 0; i < _cpu.get16(CX) && !result; i++) {
			const uint16 page = _cpu.rd16(a + i * 4);
			uint16 physical = _cpu.rd16(a + i * 4 + 2);
			if (_cpu.low(AX) == 1)
				physical = (physical - kEmsFrame) / 0x400;
			if (physical > 3)
				result = 0x8b;
			else if (page == 0xffff)
				emsMap(physical, 0xffff);
			else if (page >= _emsHandles[handle].pages.size())
				result = 0x8a;
			else
				emsMap(physical, _emsHandles[handle].pages[page]);
		}
		break;
	}
	case 0x51:
		if (!valid)
			result = 0x83;
		else if (!emsAlloc(_emsHandles[handle], _cpu.get16(BX)))
			result = 0x88;
		if (valid)
			_cpu.set16(BX, _emsHandles[handle].pages.size());
		break;
	case 0x53:
		if (!valid) {
			result = 0x83;
		} else {
			const uint32 get = Cpu::linear(_cpu.s[ES], _cpu.get16(DI)), set = Cpu::linear(_cpu.s[DS], _cpu.get16(SI));
			for (int i = 0; i < 8; i++) {
				if (_cpu.low(AX) == 0)
					_cpu.wr8(get + i, _emsHandles[handle].name[i]);
				else
					_emsHandles[handle].name[i] = _cpu.rd8(set + i);
			}
		}
		break;
	case 0x54: {
		const uint8 al = _cpu.low(AX);
		if (al == 0) {
			uint32 a = Cpu::linear(_cpu.s[ES], _cpu.get16(DI));
			uint8 n = 0;
			for (uint i = 0; i < _emsHandles.size(); i++)
				if (_emsHandles[i].used) {
					_cpu.wr16(a, i);
					for (int j = 0; j < 8; j++)
						_cpu.wr8(a + 2 + j, _emsHandles[i].name[j]);
					a += 10;
					n++;
				}
			_cpu.setLow(AX, n);
		} else if (al == 1) {
			const uint32 a = Cpu::linear(_cpu.s[DS], _cpu.get16(SI));
			result = 0xa0;
			for (uint i = 0; i < _emsHandles.size() && result; i++) {
				bool same = _emsHandles[i].used;
				for (int j = 0; j < 8 && same; j++)
					same = _emsHandles[i].name[j] == (char)_cpu.rd8(a + j);
				if (same) {
					_cpu.set16(DX, i);
					result = 0;
				}
			}
		} else {
			_cpu.set16(BX, 255);
		}
		break;
	}
	case 0x57: {
		const uint32 a = Cpu::linear(_cpu.s[DS], _cpu.get16(SI));
		const uint32 length = _cpu.rd32(a);
		byte *side[2];
		Common::Array<byte> bytes[2];
		for (int k = 0; k < 2 && !result; k++) {
			const uint32 d = a + 4 + k * 7;
			const uint8 type = _cpu.rd8(d);
			const uint16 h = _cpu.rd16(d + 1), off = _cpu.rd16(d + 3), seg = _cpu.rd16(d + 5);
			side[k] = nullptr;
			if (type && (h >= _emsHandles.size() || !_emsHandles[h].used))
				result = 0x83;
			else if (type && length && seg + (off + length - 1) / kEmsPage >= _emsHandles[h].pages.size())
				result = 0x8a;
		}
		if (result)
			break;
		const bool exchange = _cpu.low(AX) == 1;
		for (int k = 0; k < 2; k++) {
			const uint32 d = a + 4 + k * 7;
			const uint8 type = _cpu.rd8(d);
			const uint16 h = _cpu.rd16(d + 1), off = _cpu.rd16(d + 3), seg = _cpu.rd16(d + 5);
			if (k == 1 && !exchange)
				break;
			bytes[k].resize(length);
			for (uint32 i = 0; i < length; i++)
				bytes[k][i] = type ? _ems[_emsHandles[h].pages[seg + (off + i) / kEmsPage] * kEmsPage + (off + i) % kEmsPage] :
					_cpu.rd8(Cpu::linear(seg, off) + i);
		}
		for (int k = 0; k < 2; k++) {
			const uint32 d = a + 4 + k * 7;
			const uint8 type = _cpu.rd8(d);
			const uint16 h = _cpu.rd16(d + 1), off = _cpu.rd16(d + 3), seg = _cpu.rd16(d + 5);
			if (k == 0 && !exchange)
				continue;
			const Common::Array<byte> &from = bytes[1 - k];
			for (uint32 i = 0; i < length; i++) {
				if (type)
					_ems[_emsHandles[h].pages[seg + (off + i) / kEmsPage] * kEmsPage + (off + i) % kEmsPage] = from[i];
				else
					_cpu.wr8(Cpu::linear(seg, off) + i, from[i]);
			}
		}
		break;
	}
	case 0x58: {
		if (_cpu.low(AX) == 0) {
			const uint32 a = Cpu::linear(_cpu.s[ES], _cpu.get16(DI));
			for (int i = 0; i < 4; i++) {
				_cpu.wr16(a + i * 4, kEmsFrame + i * 0x400);
				_cpu.wr16(a + i * 4 + 2, i);
			}
		}
		_cpu.set16(CX, 4);
		break;
	}
	default:
		if (_trace)
			debug("Hell: expanded memory function %04x", _cpu.get16(AX));
		result = 0x84;
		break;
	}
	_cpu.setHigh(AX, result);
	if (result && _trace)
		debug("Hell: expanded memory error %02x", result);
}

// Sound

void Machine::pauseAudio(bool paused) {
	g_system->getMixer()->pauseAll(paused);
}

uint8 Machine::oplStatus() const {
	uint8 v = 0;
	for (int i = 0; i < 2; i++) {
		const uint64 period = (uint64)(256 - _oplTimer[i]) * (i ? 320 : 80) * kMips;
		if ((_oplControl & (1 << i)) && !(_oplControl & (0x40 >> i)) && _cpu.count - _oplTimerStart[i] >= period)
			v |= 0x80 | (0x40 >> i);
	}
	return v;
}

void Machine::oplWrite(uint8 value) {
	if (_oplReg == 2 || _oplReg == 3) {
		_oplTimer[_oplReg - 2] = value;
		return;
	}
	if (_oplReg == 4) {
		if (value & 0x80) {
			_oplControl = 0;
		} else {
			for (int i = 0; i < 2; i++)
				if ((value & (1 << i)) && !(_oplControl & (1 << i)))
					_oplTimerStart[i] = _cpu.count;
			_oplControl = value;
		}
		return;
	}
	Common::StackLock lock(_oplMutex);
	OplWrite w;
	w.time = microseconds();
	w.reg = _oplReg;
	w.value = value;
	_oplWrites.push(w);
}

void Machine::onOplTimer() {
	Common::StackLock lock(_oplMutex);
	// Music follows machine time, about 60 ms late, so that the writes keep their spacing.
	const uint64 now = microseconds();
	_oplTime += 1000000 / 700;
	if (_oplTime > now || _oplTime + 200000 < now)
		_oplTime = now > 60000 ? now - 60000 : 0;
	while (!_oplWrites.empty() && _oplWrites.front().time <= _oplTime) {
		const OplWrite w = _oplWrites.pop();
		_opl->writeReg(w.reg, w.value);
	}
}

void Machine::dspBlock(uint32 length, bool silence) {
	DmaChannel &c = _dma[kDspDma];
	_dspLength = length;
	_dspStart = MAX(_dspEnd + (uint64)kMips * 2000, _cpu.count) > _cpu.count && _dspAuto ? MAX(_dspEnd, _cpu.count - kMips * 2000) : _cpu.count;
	_dspEnd = _dspStart + (uint64)length * kMips * 1000000 / _dspRate;
	_dspActive = true;

	byte *buffer = (byte *)malloc(length);
	for (uint32 i = 0; i < length; i++) {
		if (silence) {
			buffer[i] = 0x80;
			continue;
		}
		buffer[i] = _cpu.rd8(((uint32)c.page << 16) + c.address);
		c.address = (c.address + 1) & 0xffff;
		if (c.count-- == 0) {
			if (c.mode & 0x10) {
				c.address = c.baseAddress;
				c.count = c.baseCount;
			} else {
				c.count = 0xffff;
			}
		}
	}
	Audio::Mixer *mixer = g_system->getMixer();
	if (!_dspStream || _dspStreamRate != _dspRate || !mixer->isSoundHandleActive(_dspHandle)) {
		mixer->stopHandle(_dspHandle);
		_dspStream = Audio::makeQueuingAudioStream(_dspRate, false);
		_dspStreamRate = _dspRate;
		mixer->playStream(Audio::Mixer::kSFXSoundType, &_dspHandle, _dspStream);
	}
	if (_dspStream->numQueuedStreams() == 0) {
		if (_trace)
			debug("Hell: sound starts");
		// Start a little late, so that the next block comes before this one ends.
		const uint32 lead = _dspRate / 20;
		byte *quiet = (byte *)malloc(lead);
		memset(quiet, 0x80, lead);
		_dspStream->queueBuffer(quiet, lead, DisposeAfterUse::YES, Audio::FLAG_UNSIGNED);
	}
	if (_dspStream->numQueuedStreams() < 64)
		_dspStream->queueBuffer(buffer, length, DisposeAfterUse::YES, Audio::FLAG_UNSIGNED);
	else
		free(buffer);
	_cpu.stop = true;
}

void Machine::dspWrite(uint8 value) {
	if (_dspNeed == 0) {
		_dspCommand = value;
		_dspHave = 0;
		switch (value) {
		case 0x10:
		case 0x40:
		case 0x38:
		case 0xe0:
		case 0xe2:
		case 0xe4:
			_dspNeed = 1;
			break;
		case 0x14:
		case 0x15:
		case 0x16:
		case 0x17:
		case 0x41:
		case 0x42:
		case 0x48:
		case 0x74:
		case 0x75:
		case 0x76:
		case 0x77:
		case 0x80:
			_dspNeed = 2;
			break;
		default:
			_dspNeed = value >= 0xb0 && value < 0xd0 ? 3 : 0;
			dspRun();
			return;
		}
		return;
	}
	_dspArgs[_dspHave++] = value;
	if (_dspHave == _dspNeed) {
		_dspNeed = 0;
		dspRun();
	}
}

void Machine::dspRun() {
	if (_trace)
		debug("Hell: sound command %02x %02x %02x", _dspCommand, _dspArgs[0], _dspArgs[1]);
	if (_dspNeed)
		return;
	const uint16 word = _dspArgs[0] | (_dspArgs[1] << 8);
	switch (_dspCommand) {
	case 0x14:
	case 0x91:
		_dspAuto = false;
		dspBlock((_dspCommand == 0x91 ? _dspBlock : word) + 1, false);
		break;
	case 0x1c:
	case 0x90:
		_dspAuto = true;
		_dspEnd = _cpu.count;
		dspBlock(_dspBlock + 1, false);
		break;
	case 0x40:
		_dspRate = 1000000 / (256 - _dspArgs[0]);
		break;
	case 0x41:
		_dspRate = (_dspArgs[0] << 8) | _dspArgs[1];
		break;
	case 0x48:
		_dspBlock = word;
		break;
	case 0x80:
		_dspAuto = false;
		dspBlock(word + 1, true);
		break;
	case 0xd0:
		_dspPaused = true;
		break;
	case 0xd4:
		_dspPaused = false;
		_dspEnd = MAX(_dspEnd, _cpu.count + 1);
		break;
	case 0xd1:
	case 0xd3:
		_dspSpeaker = _dspCommand == 0xd1;
		break;
	case 0xd8:
		_dspOut.push(_dspSpeaker ? 0xff : 0);
		break;
	case 0xda:
		_dspAuto = false;
		break;
	case 0xe0:
		_dspOut.push(~_dspArgs[0]);
		break;
	case 0xe1:
		_dspOut.clear();
		_dspOut.push(2);
		_dspOut.push(1);
		break;
	case 0xe4:
		_dspTest = _dspArgs[0];
		break;
	case 0xe8:
		_dspOut.push(_dspTest);
		break;
	case 0xf2:
		raise(kDspIrq);
		_cpu.stop = true;
		break;
	default:
		if (_trace)
			debug("Hell: sound command %02x", _dspCommand);
		break;
	}
}


Common::String Machine::describeMouse() const {
	Common::String s = Common::String::format("mouse %d,%d range x %d-%d y %d-%d", _mouseX, _mouseY, _mouseMinX, _mouseMaxX, _mouseMinY, _mouseMaxY);
	uint32 ax, ay;
	if (cursorAddress(ax, ay))
		s += Common::String::format(" cursor %d,%d", (int16)_cpu.rd16(ax), (int16)_cpu.rd16(ay));
	return s;
}

} // End of namespace Hell
