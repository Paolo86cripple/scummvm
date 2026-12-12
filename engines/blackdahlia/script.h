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

#ifndef BLACKDAHLIA_SCRIPT_H
#define BLACKDAHLIA_SCRIPT_H

#include "common/array.h"
#include "common/hashmap.h"
#include "common/hash-str.h"
#include "common/str.h"

namespace Common {
class SeekableReadStream;
}

namespace BlackDahlia {

/**
 * Operand of a compiled AGES instruction.
 *
 * The compiler stores, for each of the 60 opcodes, a signature string
 * (one byte per operand) in every .AEX file. The decoder reproduces the
 * operand fetch of the original interpreter (bd_win.exe 0x417b3c).
 */
enum ArgKind {
	kArgStrPair,   // types 1, 6: two string offsets (name, file)
	kArgStr,       // types 2, 5: one string offset
	kArgText,      // type 8: text offset (subtitle / menu text)
	kArgWord,      // types 3, 4, 7, 10, 14: 16-bit value
	kArgByte,      // types 9, 12: 8-bit value
	kArgValue,     // types 11, 15: tagged value (0 = expression offset, 1 = number/flag, 2 = string)
	kArgNone       // type 13
};

struct Arg {
	ArgKind kind;
	byte type;     // raw signature type (1..15)
	byte tag;      // for kArgValue
	uint16 a;
	uint16 b;
	Arg() : kind(kArgNone), type(0), tag(0), a(0), b(0) {}
};

struct Instr {
	byte op;
	uint16 line;
	uint32 pc;
	uint32 next;
	uint16 body;   // type 14 operand (start of block body), 0 if none
	uint16 end;    // type 10 operand (block end / jump target), 0 if none
	Common::Array<Arg> args;
	Instr() : op(0), line(0), pc(0), next(0), body(0), end(0) {}
};

enum {
	kNumOpcodes = 60
};

class AexScript {
public:
	AexScript();
	~AexScript();

	bool load(Common::SeekableReadStream *stream, const Common::String &name);
	bool decode(uint32 pc, Instr &instr) const;

	Common::String str(uint16 offset) const;
	const Common::String &name() const { return _name; }
	uint32 size() const { return _size; }
	uint16 startPc() const { return _startPc; }

	/** Top-level scene (op 0..4) by name; 0 when not found. */
	uint16 findScene(const Common::String &name) const;
	/** Name of the scene that starts at pc. */
	Common::String sceneName(uint16 pc) const;

	// Helpers on decoded operands
	Common::String argStr(const Arg &arg, int which = 0) const;

private:
	byte *_data;
	uint32 _size;
	Common::String _name;
	uint16 _startPc;
	Common::Array<byte> _sigs[kNumOpcodes];
	Common::HashMap<Common::String, uint16, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> _scenes;
	Common::HashMap<uint16, Common::String> _sceneNames;
};

} // End of namespace BlackDahlia

#endif
