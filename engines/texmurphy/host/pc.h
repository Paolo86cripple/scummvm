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

#ifndef TEXMURPHY_HOST_PC_H
#define TEXMURPHY_HOST_PC_H

#include "audio/mididrv.h"
#include "audio/mixer.h"

#include "common/array.h"
#include "common/list.h"
#include "common/scummsys.h"
#include "common/str.h"

namespace Audio {
class QueuingAudioStream;
}

namespace TexMurphy {
namespace Host {

class CPU;

/**
 * The hardware of a PC of 1996: interrupt controllers, timer, keyboard, palette of the graphics
 * card, DMA, a Sound Blaster 16 and a General MIDI interface. Only what the program of a game
 * touches; everything else stops the engine.
 */
class Pc {
public:
	/** The interrupts: masked, asked for, in work. */
	Common::String describe() const { return Common::String::format("%02x %02x %02x", _mask[0], _request[0], _inService[0]); }
	explicit Pc(CPU &cpu);
	~Pc();

	// Time in microseconds. It can be made to follow the instructions, for tests.
	uint64 micros();
	uint32 now() { return (uint32)(micros() / 1000); }
	void setSpeed(uint32 speed);
	/** How many instructions a microsecond has; 0 for the time of the real world. */
	void setInstructions(uint32 perMicrosecond) { _instructions = perMicrosecond; }
	void stopTime(uint32 since);

	bool read(uint16 port, int size, uint32 &v);
	bool write(uint16 port, int size, uint32 v);
	void service();
	/** How long, in microseconds, the state of the beam stays as it is. */
	uint32 beamTime();
	bool usesRealTime() const { return !_instructions; }
	/** The interrupt that has to be served now, or -1. */
	int interrupt();
	void endOfInterrupt(int irq);

	/** A byte from the keyboard. */
	void pushScanCode(byte code);
	/** A whole key, with the prefix if it needs one. */
	void pushKey(uint16 scan, bool down);

	byte _palette[768]; ///< As the program wrote it, 6 bits each.
	byte _sequencer[8], _graphics[16], _crtc[256];
	bool _paletteChanged;
	uint32 _midiBytes, _blocks; ///< For tests: what went to the sound hardware.

private:
	CPU &_cpu;
	uint64 _timeBase, _lastMicros;
	uint32 _timeReal, _timeSpeed, _instructions, _lastMillis;
	uint64 _lastCount;

	// Interrupt controllers.
	byte _mask[2], _request[2], _inService[2], _icw[2];
	bool _readInService[2];
	void raise(int irq);
	void eoi(int controller, int irq);

	// Timer.
	struct Channel {
		uint32 reload, latch;
		byte access, mode;
		bool writeHigh, readHigh, latched;
		byte low;
		uint64 start; ///< In ticks.
	};
	Channel _timer[3];
	uint64 _nextTick;
	byte _speaker;
	uint64 ticks() { return micros() * 1193182 / 1000000; }
	uint32 counter(int c);

	// Keyboard.
	Common::List<byte> _scanCodes;
	byte _scanCode;
	bool _scanReady;
	uint64 _nextScan;
	byte _keyboardCommand, _controllerByte;

	// Graphics.
	byte _dacWrite, _dacRead, _dacMask, _sequencerIndex, _graphicsIndex, _crtcIndex, _attributeIndex, _misc;
	byte _attribute[32];
	int _dacComponent;
	bool _attributeData;

	// DMA.
	struct Dma {
		uint16 base, count, baseCount;
		uint32 position;
		byte page, mode;
		bool masked;
	};
	Dma _dma[8];
	bool _flipFlop[2];
	bool dma(uint16 port, bool write, byte &v);

	// Sound Blaster.
	byte _mixerIndex, _mixer[256], _dspReset, _dspTest;
	Common::List<byte> _dspOut;
	Common::Array<byte> _dspIn;
	struct Transfer {
		bool active, paused, autoInit, bits16, stereo, isSigned, input, stopAfter;
		uint32 length; ///< Samples in a block.
		uint32 left;
		uint64 start, done; ///< When it began, and the samples since then.
		uint32 rate;
		int channel;
	} _transfer;
	uint32 _dspRate, _blockSize;
	bool _speakerOn;
	byte _irqStatus;
	Audio::QueuingAudioStream *_stream;
	Audio::SoundHandle _handle;
	Common::Array<byte> _piece; ///< For the stream, not yet queued.
	byte _pieceFlags;
	void queuePiece();
	uint32 _streamRate;
	bool _streamStereo;
	bool sound(uint16 port, bool write, byte &v);
	void dspCommand(byte c, const byte *a);
	void startTransfer(bool bits16, bool autoInit, uint32 samples, bool stereo, bool isSigned, bool input);
	void advanceSound();
	void restartClock();
	void stopStream();

	// MIDI.
	MidiDriver *_midi;
	byte _midiStatus;
	Common::Array<byte> _midiData;
	bool _sysEx;
	Common::List<byte> _midiOut;
	void midiByte(byte b);

	byte _cmosIndex;
	byte cmos(byte index);
};

} // End of namespace Host
} // End of namespace TexMurphy

#endif
