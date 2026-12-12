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

#include "common/debug.h"
#include "common/endian.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "blackdahlia/detection.h"
#include "blackdahlia/script.h"

namespace BlackDahlia {

AexScript::AexScript() : _data(nullptr), _size(0), _startPc(0) {
}

AexScript::~AexScript() {
	free(_data);
}

bool AexScript::load(Common::SeekableReadStream *stream, const Common::String &name) {
	free(_data);
	_data = nullptr;
	_scenes.clear();
	_sceneNames.clear();
	_name = name;
	_size = stream->size();
	if (_size < 0x80)
		return false;
	_data = (byte *)malloc(_size + 16);
	memset(_data + _size, 0, 16);
	stream->read(_data, _size);

	uint16 version = READ_LE_UINT16(_data);
	if (version / 10 != 25)
		warning("AEX '%s': compiled version %d.%02d, expected 2.5x", name.c_str(), version / 100, version % 100);

	uint32 sigBase = READ_LE_UINT32(_data + 0x46);
	byte sigStride = _data[0x4a];
	_startPc = READ_LE_UINT16(_data + 0x71);
	for (int i = 0; i < kNumOpcodes; i++) {
		_sigs[i].clear();
		uint32 p = sigBase + i * sigStride;
		for (int j = 0; j < sigStride && p + j < _size && _data[p + j]; j++)
			_sigs[i].push_back(_data[p + j]);
	}

	// Index the top-level scenes
	uint32 pc = _startPc;
	Instr in;
	while (pc < _size && decode(pc, in)) {
		if (in.op <= 4 && !in.args.empty() && in.args[0].kind == kArgStrPair) {
			Common::String n = str(in.args[0].a);
			if (!_scenes.contains(n))
				_scenes[n] = (uint16)pc;
			_sceneNames[(uint16)pc] = n;
		}
		pc = (in.end > pc) ? in.end : in.next;
	}
	debugC(1, kDebugScript, "Loaded script '%s': %d scenes, start %04x", name.c_str(), _scenes.size(), _startPc);
	return true;
}

bool AexScript::decode(uint32 pc, Instr &in) const {
	if (pc + 3 > _size)
		return false;
	in.pc = pc;
	in.op = _data[pc];
	in.line = READ_LE_UINT16(_data + pc + 1);
	in.args.clear();
	in.body = in.end = 0;
	if (in.op >= kNumOpcodes)
		return false;
	uint32 p = pc + 3;
	for (uint i = 0; i < _sigs[in.op].size(); i++) {
		Arg a;
		a.type = _sigs[in.op][i];
		switch (a.type) {
		case 1:
		case 6:
			a.kind = kArgStrPair;
			a.a = READ_LE_UINT16(_data + p);
			a.b = READ_LE_UINT16(_data + p + 2);
			p += 4;
			break;
		case 2:
		case 5:
			a.kind = kArgStr;
			a.a = READ_LE_UINT16(_data + p);
			p += 2;
			break;
		case 8:
			a.kind = kArgText;
			a.a = READ_LE_UINT16(_data + p);
			p += 2;
			break;
		case 3:
		case 4:
		case 7:
		case 10:
		case 14:
			a.kind = kArgWord;
			a.a = READ_LE_UINT16(_data + p);
			p += 2;
			if (a.type == 10)
				in.end = a.a;
			else if (a.type == 14)
				in.body = a.a;
			break;
		case 9:
		case 12:
			a.kind = kArgByte;
			a.a = _data[p];
			p += 1;
			break;
		case 11:
		case 15:
			a.kind = kArgValue;
			a.tag = _data[p];
			a.a = READ_LE_UINT16(_data + p + 1);
			p += 3;
			break;
		case 13:
			a.kind = kArgNone;
			break;
		default:
			warning("AEX '%s': bad operand type %d at %04x", _name.c_str(), a.type, pc);
			return false;
		}
		in.args.push_back(a);
	}
	in.next = p;
	return p <= _size;
}

Common::String AexScript::str(uint16 offset) const {
	if (offset == 0 || offset >= _size)
		return Common::String();
	return Common::String((const char *)_data + offset);
}

Common::String AexScript::argStr(const Arg &arg, int which) const {
	return str(which ? arg.b : arg.a);
}

uint16 AexScript::findScene(const Common::String &name) const {
	if (name.empty())
		return _startPc;
	if (_scenes.contains(name))
		return _scenes[name];
	return 0;
}

Common::String AexScript::sceneName(uint16 pc) const {
	if (_sceneNames.contains(pc))
		return _sceneNames[pc];
	return Common::String();
}

} // End of namespace BlackDahlia
