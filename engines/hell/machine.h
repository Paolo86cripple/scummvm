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

#ifndef HELL_MACHINE_H
#define HELL_MACHINE_H

#include "audio/mixer.h"
#include "common/array.h"
#include "common/fs.h"
#include "common/archive.h"
#include "common/hash-str.h"
#include "common/mutex.h"
#include "common/ptr.h"
#include "common/queue.h"
#include "common/stream.h"
#include "common/system.h"

#include "hell/cpu.h"

namespace Audio {
class QueuingAudioStream;
}

namespace OPL {
class OPL;
}

namespace Graphics {
struct Surface;
}

namespace Hell {

/**
 * The computer that the programs of the game run on: processor, memory, timer,
 * VESA display, mouse, keyboard, Sound Blaster and the DOS services they use.
 */
class Machine : public CpuBus {
public:
	Machine(const Common::FSNode &gameDir);
	~Machine() override;

	/** Start a program. Returns false if the file is not there. */
	bool start(const Common::String &program, const Common::String &args);

	/** Run for a length of machine time. */
	void advance(uint32 microseconds);
	bool ended() const { return _ended; }
	uint64 microseconds() const { return _cpu.count / kMips; }

	/** Draw the display. Returns false when the screen is a text screen. */
	bool draw(Graphics::Surface &surface);
	const byte *palette() const { return _palette; }

	void key(uint8 scancode, bool down, bool extended);
	void mouseMove(int dx, int dy);
	/** Bring the cursor of the program to a place on the 640x480 screen. */
	void mouseTo(int x, int y);
	void mouseButton(int button, bool down);
	void pauseAudio(bool paused);

	/** Log every file that is opened, every mode change and so on. */
	void setTrace(bool trace) { _trace = trace; }
	Cpu &cpu() { return _cpu; }
	byte *memory() { return _ram; }
	/** Text that the programs wrote to the DOS console. */
	const Common::String &console() const { return _console; }
	Common::String describe() const;
	Common::String describeMouse() const; // test aid: driver position, range, the program's cursor

	uint8 portIn(uint16 port) override;
	void portOut(uint16 port, uint8 value) override;
	bool service(uint8 number) override;

private:
	enum {
		kMips = 25,
		kRamSize = 0x100000,
		kVideoSize = 0x100000,
		kEmsPage = 0x4000,
		kEmsPages = 1024, // 16 MB
		kEmsFrame = 0xe000,
		kRom = 0xf000
	};

	// Time
	uint64 ticksFor(uint32 us) const { return (uint64)us * kMips; }
	void events();
	void slowPort(uint16 port);
	bool dispatchInterrupt();
	void raise(int irq) { _irr |= 1 << irq; }

	Cpu _cpu;
	byte *_ram, *_video, *_ems;
	bool _ended, _trace;
	Common::String _console;

	// Interrupt controller and timer
	uint8 _irr, _imr, _isr;
	bool _readIsr;
	uint32 _pitReload[3];
	uint16 _pitLatch[3];
	bool _pitLatched[3], _pitHigh[3], _pitReadHigh[3];
	uint8 _pitMode[3];
	uint64 _pitStart, _nextTimer;
	uint32 timerPeriod() const;
	uint16 pitCount(int channel) const;
	uint8 _port61;

	// Keyboard
	Common::Queue<uint8> _scancodes;
	uint8 _scancode;
	bool _extended;
	uint64 _nextScan;
	uint8 _shiftFlags;
	void int9();
	bool bufferKey(uint16 key);
	bool int16Service();

	// Mouse
	uint16 _mouseMask, _mouseSeg, _mouseOff, _mouseButtons, _mouseEvents;
	int _mouseX, _mouseY, _mickeyX, _mickeyY, _mouseMinX, _mouseMaxX, _mouseMinY, _mouseMaxY;
	int16 _callMickeyX, _callMickeyY;
	uint16 _presses[3], _releases[3];
	bool _inMouseCall, _mouseGo;
	int _mouseGoX, _mouseGoY;
	bool cursorAddress(uint32 &x, uint32 &y) const;
	uint64 _nextMouse;
	struct Saved {
		uint32 r[8];
		uint16 s[6];
	} _mouseSaved;
	void int33();
	bool mouseCall();

	// Display
	uint16 _mode;
	uint16 _bank, _displayStart, _pitch;
	byte _palette[256 * 3];
	uint8 _dacIndex, _dacRead, _dacPart;
	uint8 _vga[6][64], _vgaIndex[6];
	void setMode(uint16 mode);
	void setBank(uint16 bank);
	void int10();
	void vesa();

	// Expanded memory
	struct EmsHandle {
		bool used;
		char name[8];
		Common::Array<uint16> pages;
		uint16 saved[4];
		bool hasSaved;
	};
	Common::Array<EmsHandle> _emsHandles;
	Common::Array<bool> _emsUsed;
	uint16 _emsMap[4];
	void int67();
	void emsMap(int physical, uint16 page);
	uint16 emsFree() const;
	bool emsAlloc(EmsHandle &handle, uint16 count);

	// DOS
	struct DosFile {
		Common::String name;
		Common::ScopedPtr<Common::SeekableReadStream> in;
		Common::Array<byte> data;
		bool inMemory, dirty, device, emm, writable;
		uint32 pos;
		int refs;
		DosFile() : inMemory(false), dirty(false), device(false), emm(false), writable(false), pos(0), refs(1) {}
	};
	struct Process {
		uint16 psp, ss, sp;
		uint32 r[8];
		uint16 s[6];
		uint16 dtaSeg, dtaOff;
	};
	Common::FSNode _gameDir;
	Common::ScopedPtr<Common::Archive> _root, _cd;
	Common::String _cwd[2]; // C: and D:
	bool _onCd;
	TimeDate _startDate;
	Common::HashMap<Common::String, bool, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _deleted;
	Common::Array<DosFile *> _handles;
	Common::Array<uint16> _handleOwner;
	Common::Array<Process> _processes;
	uint16 _psp, _dtaSeg, _dtaOff, _exitCode, _firstMcb;
	struct Found {
		Common::String name;
		uint32 size;
	};
	Common::Array<Found> _found;

	bool int21();
	bool int2f();
	Common::String readString(uint16 seg, uint16 off) const;
	Common::String fileName(const Common::String &path, bool &cd) const;
	Common::SeekableReadStream *openFile(const Common::String &path);
	bool isGameFile(const Common::String &name, bool cd) const;
	static Common::String saveName(const Common::String &name);
	void dateTime(TimeDate &td) const;
	uint16 dosCreateEnv(uint16 owner, uint16 parentEnv, const Common::String &program);
	void dosIoctl();
	int newHandle(DosFile *file);
	int dosOpen(const Common::String &path, bool create, uint8 mode);
	void dosClose(int handle);
	void flushFile(DosFile &file);
	uint32 fileSize(DosFile &file) const;
	uint16 dosRead(DosFile &file, uint32 address, uint16 count);
	uint16 dosWrite(DosFile &file, uint32 address, uint16 count);
	void find(bool first);
	/** Returns a DOS error code, or 0. */
	uint16 dosExec(const Common::String &path, uint16 envSeg, const Common::String &tail);
	void dosExit(uint8 code, bool resident, uint16 keep);
	uint16 memAlloc(uint16 paras, uint16 &largest);
	bool memFree(uint16 seg);
	bool memResize(uint16 seg, uint16 paras, uint16 &largest);
	void memJoin();
	void setCarry(bool on);
	void setZero(bool on);
	void dosError(uint16 code);
	void writeConsole(const Common::String &text);

	// Sound
	struct DmaChannel {
		uint32 address, count, baseAddress, baseCount;
		uint8 mode, page;
		bool masked;
	} _dma[4];
	bool _dmaFlip;
	enum { kDsp = 0x220, kDspIrq = 7, kDspDma = 1, kMixRate = 22050 };
	Common::Queue<uint8> _dspOut;
	uint8 _dspCommand, _dspArgs[3], _dspReset, _dspTest, _mixerIndex, _mixer[256];
	int _dspNeed, _dspHave;
	uint32 _dspRate;
	uint16 _dspBlock;
	bool _dspAuto, _dspActive, _dspPaused, _dspSpeaker;
	uint32 _dspLength;
	uint64 _dspStart, _dspEnd;
	Audio::QueuingAudioStream *_dspStream;
	uint32 _dspStreamRate;
	Audio::SoundHandle _dspHandle;
	void dspWrite(uint8 value);
	void dspRun();
	void dspBlock(uint32 length, bool silence);

	struct OplWrite {
		uint64 time;
		uint8 reg, value;
	};
	OPL::OPL *_opl;
	Common::Mutex _oplMutex;
	Common::Queue<OplWrite> _oplWrites;
	uint64 _oplTime;
	uint8 _oplReg, _oplTimer[2], _oplControl;
	uint64 _oplTimerStart[2];
	void onOplTimer();
	uint8 oplStatus() const;
	void oplWrite(uint8 value);
};

} // End of namespace Hell

#endif
