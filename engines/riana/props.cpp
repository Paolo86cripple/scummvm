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
#include "common/util.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "riana/detection.h"
#include "riana/movie.h"
#include "riana/props.h"
#include "riana/riana.h"

namespace Riana {

static const uint32 kAny = MKTAG('?', '?', '?', '?');
static const uint32 kAll = MKTAG('A', 'L', 'L', ' ');
static const uint32 kClass = MKTAG('C', 'L', 'A', 'S');
static const uint32 kProp = MKTAG('P', 'R', 'O', 'P');

bool codesMatch(uint32 a, uint32 b) {
	if (a == b)
		return true;
	for (int shift = 24; shift >= 0; shift -= 8) {
		const byte x = a >> shift, y = b >> shift;
		if (x != y && x != '?' && y != '?')
			return false;
	}
	return true;
}

Common::String codeText(uint32 code) {
	Common::String s;
	for (int shift = 24; shift >= 0; shift -= 8) {
		const byte c = code >> shift;
		s += (c >= 32 && c < 127) ? (char)c : '~';
	}
	return s;
}

bool NameList::contains(const Common::String &name) const {
	for (const Common::String &n : names)
		if (n.equalsIgnoreCase(name))
			return true;
	return false;
}

//
// Reading and writing
//

double SceneReader::real() {
	return _s.readDoubleBE();
}

Common::Array<byte> SceneReader::bytes(uint32 size) {
	Common::Array<byte> data;
	if (size > 0x1000000 || (int64)size > _s.size() - _s.pos()) {
		fail(Common::String::format("%u bytes at %d", size, (int)_s.pos()));
		return data;
	}
	data.resize(size);
	if (size)
		_s.read(&data[0], size);
	return data;
}

Common::String SceneReader::str() {
	const Common::Array<byte> data = bytes(u32());
	return data.empty() ? Common::String() : Common::String((const char *)&data[0], data.size());
}

Common::Rect SceneReader::rect() {
	Common::Rect r;
	r.top = _s.readSint16BE();
	r.left = _s.readSint16BE();
	r.bottom = _s.readSint16BE();
	r.right = _s.readSint16BE();
	return r;
}

Common::Point SceneReader::point() {
	Common::Point p;
	p.y = _s.readSint16BE();
	p.x = _s.readSint16BE();
	return p;
}

uint32 SceneReader::tag() {
	const uint32 t = u32(), version = u32();
	if (version != 0x10000)
		fail(Common::String::format("version %x of %s at %d", version, codeText(t).c_str(), (int)_s.pos()));
	return t;
}

void SceneReader::tag(uint32 want) {
	const uint32 t = tag();
	if (t != want)
		fail(Common::String::format("%s instead of %s at %d", codeText(t).c_str(), codeText(want).c_str(), (int)_s.pos()));
}

SceneSpec SceneReader::spec() {
	SceneSpec s;
	tag(MKTAG('S', 'P', 'E', 'C'));
	s.vref = u32();
	s.parent = u32();
	s.name = str();
	s.flag = u32();
	return s;
}

Message SceneReader::message() {
	Message m;
	tag();
	m.from = u32();
	m.msg = u32();
	m.toType = u32();
	m.toId = u32();
	m.when = s32();
	m.stop = flag();
	m.clearBefore = flag();
	m.clearAfter = flag();
	m.direct = flag();
	m.hasSpec = flag();
	m.arg = s32();
	return m;
}

void SceneReader::fail(const Common::String &why) {
	if (!_failed)
		warning("Scene: %s", why.c_str());
	_failed = true;
}

void SceneWriter::real(double v) {
	_s.writeDoubleBE(v);
}

void SceneWriter::str(const Common::String &v) {
	u32(v.size());
	_s.write(v.c_str(), v.size());
}

void SceneWriter::rect(const Common::Rect &v) {
	_s.writeSint16BE(v.top);
	_s.writeSint16BE(v.left);
	_s.writeSint16BE(v.bottom);
	_s.writeSint16BE(v.right);
}

void SceneWriter::point(const Common::Point &v) {
	_s.writeSint16BE(v.y);
	_s.writeSint16BE(v.x);
}

void SceneWriter::bytes(const Common::Array<byte> &v) {
	if (!v.empty())
		_s.write(&v[0], v.size());
}

void SceneWriter::tag(uint32 v) {
	u32(v);
	u32(0x10000);
}

void SceneWriter::spec(const SceneSpec &v) {
	tag(MKTAG('S', 'P', 'E', 'C'));
	u32(v.vref);
	u32(v.parent);
	str(v.name);
	u32(v.flag);
}

void SceneWriter::message(const Message &v) {
	tag(MKTAG('M', 'E', 'S', 'S'));
	u32(v.from);
	u32(v.msg);
	u32(v.toType);
	u32(v.toId);
	u32(v.when);
	u32(v.stop);
	u32(v.clearBefore);
	u32(v.clearAfter);
	u32(v.direct);
	u32(v.hasSpec);
	u32(v.arg);
}

//
// Prop
//

Prop::Prop(RianaEngine *vm, uint32 cls) : _vm(vm), _cls(cls), _id(0), _uniqueNum(0), _clickOff(false), _persist(false),
	_killed(false), _tempPersist(false), _active(true), _shown(true), _trigSize(0), _hasConditions(false),
	_hasDeadMessages(false), _condSize(0), _deadSize(0) {
}

Prop *Prop::create(RianaEngine *vm, uint32 cls) {
	switch (cls) {
	case MKTAG('P', 'R', 'O', 'P'):
		return new Prop(vm, cls);
	case MKTAG('E', 'M', 'O', 'H'):
		return new EmoHandler(vm, cls);
	case MKTAG('S', 'P', 'R', 'T'):
	case MKTAG('S', 'P', 'R', 'R'):
		return new Sprite(vm, cls);
	case MKTAG('V', 'S', 'P', 'R'):
	case MKTAG('R', 'R', 'S', 'P'):
		return new Mover(vm, cls);
	case MKTAG('I', 'N', 'S', 'P'):
	case MKTAG('C', 'U', 'R', 'S'):
		return new Inspect(vm, cls);
	case MKTAG('S', 'C', 'R', 'W'):
	case MKTAG('K', 'Y', 'S', 'P'):
		return new Screw(vm, cls);
	case MKTAG('C', 'H', 'I', 'K'):
		return new Tile(vm, cls);
	case MKTAG('C', 'H', 'G', 'D'):
		return new TileGrid(vm, cls);
	case MKTAG('F', 'L', 'W', 'R'):
		return new Flower(vm, cls);
	case MKTAG('B', 'K', 'G', 'N'):
		return new Background(vm, cls);
	case MKTAG('Q', 'M', 'O', 'V'):
	case MKTAG('S', 'O', 'U', 'N'):
		return new MovieProp(vm, cls);
	case MKTAG('L', 'O', 'T', 'P'):
		return new LotProp(vm, cls);
	case MKTAG('D', 'I', 'C', 'T'):
		return new Dictionary(vm, cls);
	default:
		return nullptr;
	}
}

static void loadNames(SceneReader &r, NameList &list) {
	list.present = r.u32() != 0;
	if (!list.present)
		return;
	r.tag(MKTAG('S', 'N', 'L', 'S'));
	list.elemSize = r.u32();
	const uint32 n = r.u32();
	for (uint32 i = 0; i < n && !r.failed(); i++) {
		const Common::Array<byte> e = r.bytes(list.elemSize);
		if (!e.empty())
			list.names.push_back(Common::String((const char *)&e[0] + 1, MIN<uint>(e[0], e.size() - 1)));
	}
}

static void saveNames(SceneWriter &w, const NameList &list) {
	w.u32(list.present);
	if (!list.present)
		return;
	w.tag(MKTAG('S', 'N', 'L', 'S'));
	w.u32(list.elemSize);
	w.u32(list.names.size());
	for (const Common::String &n : list.names) {
		Common::Array<byte> e(list.elemSize);
		if (!e.empty()) {
			e[0] = MIN<uint>(n.size(), e.size() - 1);
			memcpy(&e[0] + 1, n.c_str(), e[0]);
		}
		w.bytes(e);
	}
}

void Prop::loadBase(SceneReader &r) {
	r.tag(MKTAG('T', 'R', 'G', 'L'));
	_trigSize = r.u32();
	uint32 n = r.u32();
	for (uint32 i = 0; i < n && !r.failed(); i++) {
		Message m = r.message();
		if (m.hasSpec)
			m.spec = r.spec();
		_triggers.push_back(m);
	}
	r.tag(MKTAG('I', 'D', 'U', 'q'));
	_uniqueLot = r.str();
	_uniqueNum = r.s32();
	_hasConditions = r.u32() != 0;
	if (_hasConditions) {
		r.tag(MKTAG('C', 'O', 'N', 'L'));
		_condSize = r.u32();
		n = r.u32();
		for (uint32 i = 0; i < n && !r.failed(); i++) {
			Condition c;
			r.tag(MKTAG('T', 'O', 'K', 'L'));
			c.out = r.u32();
			c.elemSize = r.u32();
			const uint32 count = r.u32();
			for (uint32 k = 0; k < count && !r.failed(); k++) {
				Token t;
				r.tag(MKTAG('T', 'O', 'K', 'N'));
				t.op = r.u32();
				t.t1 = r.s32();
				t.t2 = r.s32();
				t.from = r.u32();
				t.unused = r.u32();
				t.count = r.u32();
				c.tokens.push_back(t);
			}
			_conditions.push_back(c);
		}
	}
	_hasDeadMessages = r.u32() != 0;
	if (_hasDeadMessages) {
		r.tag(MKTAG('D', 'M', 'S', 'G'));
		_deadSize = r.u32();
		n = r.u32();
		for (uint32 i = 0; i < n && !r.failed(); i++)
			_deadMessages.push_back(r.u32());
	}
	loadNames(r, _activeIn);
	loadNames(r, _shownIn);
	_name = r.str();
	_rect = r.rect();
	_id = r.u32();
	_clickOff = r.flag();
	_persist = r.flag();
	_killed = r.flag();
	_tempPersist = r.flag();
}

void Prop::saveBase(SceneWriter &w) const {
	w.tag(MKTAG('T', 'R', 'G', 'L'));
	w.u32(_trigSize);
	w.u32(_triggers.size());
	for (const Message &m : _triggers) {
		w.message(m);
		if (m.hasSpec)
			w.spec(m.spec);
	}
	w.tag(MKTAG('I', 'D', 'U', 'q'));
	w.str(_uniqueLot);
	w.u32(_uniqueNum);
	w.u32(_hasConditions);
	if (_hasConditions) {
		w.tag(MKTAG('C', 'O', 'N', 'L'));
		w.u32(_condSize);
		w.u32(_conditions.size());
		for (const Condition &c : _conditions) {
			w.tag(MKTAG('T', 'O', 'K', 'L'));
			w.u32(c.out);
			w.u32(c.elemSize);
			w.u32(c.tokens.size());
			for (const Token &t : c.tokens) {
				w.tag(MKTAG('T', 'O', 'K', 'N'));
				w.u32(t.op);
				w.u32(t.t1);
				w.u32(t.t2);
				w.u32(t.from);
				w.u32(t.unused);
				w.u32(t.count);
			}
		}
	}
	w.u32(_hasDeadMessages);
	if (_hasDeadMessages) {
		w.tag(MKTAG('D', 'M', 'S', 'G'));
		w.u32(_deadSize);
		w.u32(_deadMessages.size());
		for (uint32 m : _deadMessages)
			w.u32(m);
	}
	saveNames(w, _activeIn);
	saveNames(w, _shownIn);
	w.str(_name);
	w.rect(_rect);
	w.u32(_id);
	w.u32(_clickOff);
	w.u32(_persist);
	w.u32(_killed);
	w.u32(_tempPersist);
}

Common::String Prop::describe() const {
	return Common::String::format("%s:%s(%s#%d)", codeText(_cls).c_str(), codeText(_id).c_str(), _uniqueLot.c_str(), _uniqueNum);
}

void Prop::post(uint32 msg, uint32 toType, uint32 toId, int32 delay, bool stop) {
	Message m;
	m.from = _id;
	m.msg = msg;
	m.toType = toType;
	m.toId = toId;
	m.when = delay;
	m.stop = stop;
	m.sender = this;
	_vm->post(m);
}

void Prop::clearTemp() {
	if (_tempPersist)
		_tempPersist = _persist = false;
}

void Prop::markTemp() {
	if (!_persist)
		_tempPersist = _persist = true;
}

void Prop::setupForScene(const Common::String &lotName) {
	_active = _shown = true;
	if (_tempPersist) {
		_active = false;
		return;
	}
	if (_activeIn.present)
		_active = _activeIn.contains(lotName);
	if (_shownIn.present)
		_shown = _shownIn.contains(lotName);
}

bool Prop::receive(Message &m) {
	if (_killed || !_active)
		return false;
	if (m.toType == kClass) {
		if (!codesMatch(m.toId, _cls))
			return false;
	} else if (m.toType == kProp) {
		if (!codesMatch(m.toId, _id))
			return false;
	} else if (m.toType != kAll) {
		return false;
	}
	if ((m.msg == MKTAG('M', 'S', 'D', 'N') || m.msg == MKTAG('M', 'M', 'U', 'P')) && (!_shown || !gate(m)))
		return false;
	return handle(m);
}

bool Prop::gate(const Message &m) {
	return !_clickOff && (m.toType != kAll || m.direct || hit(Common::Point(m.arg >> 16, (int16)m.arg)));
}

bool Prop::hit(const Common::Point &p) {
	return _rect.contains(p);
}

bool Prop::handle(Message &m) {
	bool handled = false;
	if (!m.direct) {
		for (uint i = 0; i < _triggers.size(); i++) {
			if (!codesMatch(_triggers[i].from, m.msg))
				continue;
			handled = true;
			Message out = _triggers[i];
			out.sender = this;
			_vm->post(out);
		}
	}
	for (int i = (int)_conditions.size() - 1; i >= 0; i--)
		if (checkCondition(_conditions[i], m))
			handled = true;
	if (!m.direct && own(m))
		handled = true;
	return handled && m.stop;
}

bool Prop::checkCondition(Condition &c, const Message &m) {
	if (c.tokens.empty() || (c.tokens[0].op == MKTAG('@', 'l', 'i', 'm') && c.tokens[0].count == 0))
		return false;
	bool matched = false;
	for (Token &t : c.tokens) {
		if (!codesMatch(m.msg, t.op) || (!m.direct && !codesMatch(m.from, t.from)))
			continue;
		matched = true;
		if (m.direct) {
			t.t1 = t.t2 = 0;
		} else {
			t.t2 = t.t1;
			t.t1 = m.when;
		}
	}
	if (!matched || !evaluate(c, m.when))
		return false;
	post(c.out, kProp, _id, 0, true);
	return true;
}

bool Prop::evaluate(Condition &c, int32 when) {
	Common::Array<int32> stack;
	Token *limit = nullptr, *hold = nullptr;
	for (Token &t : c.tokens) {
		switch (t.op) {
		case MKTAG('@', 'l', 'i', 'm'):
			limit = &t;
			continue;
		case MKTAG('@', 'h', 'l', 'd'):
			hold = &t;
			continue;
		case MKTAG('@', 'a', 'n', 'd'):
		case MKTAG('@', 'o', 'r', '_'): {
			if (stack.size() < 2)
				return false;
			const bool a = stack.back() != 0;
			stack.pop_back();
			const bool b = stack.back() != 0;
			stack.pop_back();
			if (t.op == MKTAG('@', 'a', 'n', 'd') ? a && b : a || b) {
				if (t.t1 == 0)
					t.t1 = when;
			} else {
				t.t1 = 0;
			}
			break;
		}
		case MKTAG('@', 'n', 'o', 't'):
			if (stack.empty())
				return false;
			t.t1 = stack.back() ? 0 : when;
			stack.pop_back();
			break;
		default:
			break;
		}
		stack.push_back(t.t1);
	}
	if (stack.empty())
		return false;
	bool result = stack.back() != 0;
	if (result) {
		for (Token &t : c.tokens)
			t.t1 = 0;
		if (hold && hold->count) {
			hold->count--;
			result = false;
		}
	}
	if (result && limit) {
		if (limit->count)
			limit->count--;
		else
			result = false;
	}
	return result;
}

bool Prop::own(Message &m) {
	switch (m.msg) {
	case MKTAG('C', 'L', 'O', 'F'):
		_clickOff = true;
		return true;
	case MKTAG('C', 'L', 'O', 'N'):
		_clickOff = false;
		return true;
	case MKTAG('P', 'E', 'R', 'S'):
		_persist = true;
		return true;
	case MKTAG('N', 'P', 'E', 'R'):
		_persist = false;
		return true;
	case MKTAG('K', 'I', 'L', 'L'):
		_persist = false;
		_killed = true;
		return true;
	case MKTAG('I', 'P', 'E', 'R'):
		return _persist && !_tempPersist;
	case MKTAG('P', 'I', 'N', 'G'):
		if (m.sender)
			post(_id, kProp, m.sender->_id, 0, true);
		return true;
	default:
		return false;
	}
}

//
// Sprite
//

Sprite::Sprite(RianaEngine *vm, uint32 cls) : Prop(vm, cls), _x(0), _y(0), _celSize(0), _visible(false), _d88(0), _cel(0),
	_vx(0), _vy(0), _da8(0), _vcel(0), _count(0), _minCel(0), _maxCel(0), _dc4(0), _dcc(0), _dd4(0), _ec(0), _f0(0),
	_f4(0), _float(0), _shownCel(0) {
	for (int i = 0; i < 6; i++)
		_b[i] = false;
}

bool Sprite::isRectangle() const {
	return _cls == MKTAG('S', 'P', 'R', 'R') || _cls == MKTAG('C', 'H', 'I', 'K');
}

void Sprite::loadSprite(SceneReader &r) {
	r.tag(MKTAG('C', 'L', 'S', 'T'));
	_celSize = r.u32();
	const uint32 n = r.u32();
	for (uint32 i = 0; i < n && !r.failed(); i++) {
		r.u32();
		_cels.push_back(r.bytes(r.u32()));
	}
	_pictures.resize(_cels.size());
	_visible = r.flag();
	_home = r.rect();
	_home2 = r.rect();
	_x = r.real();
	_y = r.real();
	_d88 = r.real();
	_cel = r.real();
	_vx = r.real();
	_vy = r.real();
	_da8 = r.real();
	_vcel = r.real();
	_count = r.u32();
	_minCel = r.u32();
	_maxCel = r.u32();
	_dc4 = r.real();
	_dcc = r.real();
	_dd4 = r.real();
	for (int i = 0; i < 6; i++)
		_b[i] = r.flag();
	_ec = r.u32();
	_f0 = r.u32();
	_f4 = r.u32();
	_float = r.u32();
	loadBase(r);
	_shownCel = (int)_cel;
	updateRect();
}

void Sprite::saveSprite(SceneWriter &w) const {
	w.tag(MKTAG('C', 'L', 'S', 'T'));
	w.u32(_celSize);
	w.u32(_cels.size());
	for (const Common::Array<byte> &c : _cels) {
		w.u32(0);
		w.u32(c.size());
		w.bytes(c);
	}
	w.u32(_visible);
	w.rect(_home);
	w.rect(_home2);
	w.real(_x);
	w.real(_y);
	w.real(_d88);
	w.real(_cel);
	w.real(_vx);
	w.real(_vy);
	w.real(_da8);
	w.real(_vcel);
	w.u32(_count);
	w.u32(_minCel);
	w.u32(_maxCel);
	w.real(_dc4);
	w.real(_dcc);
	w.real(_dd4);
	for (int i = 0; i < 6; i++)
		w.u32(_b[i]);
	w.u32(_ec);
	w.u32(_f0);
	w.u32(_f4);
	w.u32(_float);
	saveBase(w);
}

const Picture *Sprite::picture() {
	if (_shownCel < 0 || _shownCel >= (int)_cels.size())
		return nullptr;
	Common::SharedPtr<Picture> &p = _pictures[_shownCel];
	if (!p) {
		p = Common::SharedPtr<Picture>(new Picture());
		if (!decodePicture(_cels[_shownCel], _vm->format(), !isRectangle(), *p))
			warning("Picture %d of %s", _shownCel, describe().c_str());
	}
	return p->surface.getPixels() ? p.get() : nullptr;
}

void Sprite::updateRect() {
	_rect = _home;
	_rect.translate((int)_x, (int)_y);
}

bool Sprite::hit(const Common::Point &p) {
	if (!_rect.contains(p))
		return false;
	if (isRectangle())
		return true;
	const Picture *pic = picture();
	return pic && pic->solid(p.x - _rect.left, p.y - _rect.top);
}

void Sprite::moveCel(double cel) {
	_cel = cel;
	limitCel(false);
}

void Sprite::limitCel(bool force) {
	const double d = (int)_cel;
	const double lo = _minCel, hi = _maxCel;
	if (_b[5] || force) {
		if (d > hi) {
			_cel = hi;
			_vcel = 0;
		}
		if (d < lo) {
			_cel = lo;
			_vcel = 0;
		}
	} else if (_b[3]) {
		if (d > hi)
			_cel = lo;
		else if (d < lo)
			_cel = hi + 0.9999;
	} else if (_b[4]) {
		if (d > hi) {
			_cel = hi;
			_vcel = -_vcel;
		}
		if (d < lo) {
			_cel = lo;
			_vcel = -_vcel;
		}
	}
	_shownCel = (int)_cel;
}

void Sprite::move() {
	_x += _vx;
	_y += _vy;
	_cel += _vcel;
	if (_vcel != 0)
		limitCel(false);
	updateRect();
}

bool Sprite::own(Message &m) {
	const double arg = m.arg;
	switch (m.msg) {
	case MKTAG('K', 'I', 'L', 'L'):
		hide();
		return Prop::own(m);
	case MKTAG('I', 'N', 'C', 'C'):
		moveCel(_cel + 1);
		return true;
	case MKTAG('D', 'E', 'C', 'C'):
		moveCel(_cel - 1);
		return true;
	case MKTAG('T', 'O', 'G', 'C'):
		if (_maxCel != _minCel && m.arg) {
			_vcel = (double)(_maxCel - _minCel) / arg;
			limitCel(false);
		}
		return true;
	case MKTAG('S', 'H', 'O', 'W'):
		if (!visible())
			show();
		return true;
	case MKTAG('H', 'I', 'D', 'E'):
		if (visible())
			hide();
		return true;
	case MKTAG('W', 'R', 'P', 'C'):
		_b[3] = true;
		_b[4] = _b[5] = false;
		return true;
	case MKTAG('B', 'O', 'U', 'C'):
		_b[4] = true;
		_b[3] = _b[5] = false;
		return true;
	case MKTAG('C', 'L', 'P', 'C'):
		_b[5] = true;
		_b[3] = _b[4] = false;
		return true;
	case MKTAG('V', 'E', 'L', 'X'):
		_vx = arg / 1000;
		return true;
	case MKTAG('V', 'E', 'L', 'Y'):
		_vy = arg / 1000;
		return true;
	case MKTAG('V', 'E', 'L', 'C'):
		_vcel = arg / 1000;
		return true;
	case MKTAG('I', 'N', 'C', 'X'):
		_vx += arg / 1000;
		return true;
	case MKTAG('I', 'N', 'C', 'Y'):
		_vy += arg / 1000;
		return true;
	case MKTAG('M', 'O', 'V', 'X'):
		moveX(arg);
		return true;
	case MKTAG('M', 'O', 'V', 'Y'):
		moveY(arg);
		return true;
	case MKTAG('M', 'O', 'V', 'C'):
		moveCel(arg);
		return true;
	case MKTAG('O', 'F', 'F', 'X'):
		_x += arg;
		return true;
	case MKTAG('O', 'F', 'F', 'Y'):
		_y += arg;
		return true;
	case MKTAG('F', 'L', 'O', 'T'):
		_float = 1;
		return true;
	case MKTAG('M', 'N', 'C', 'R'):
		_minCel = m.arg;
		limitCel(true);
		return true;
	case MKTAG('M', 'X', 'C', 'R'):
		_maxCel = m.arg;
		if (_maxCel >= _count)
			_maxCel = _count - 1;
		limitCel(true);
		return true;
	case MKTAG('C', 'N', 'X', 'Y'):
		if (m.sender && m.sender->isSprite()) {
			const Sprite *s = (const Sprite *)m.sender;
			moveX(s->_home.left + s->_x + s->_home.width() / 2 - _home.width() / 2);
			moveY(s->_home.top + s->_y + s->_home.height() / 2 - _home.height() / 2);
		}
		return true;
	case MKTAG('C', 'N', 'O', 'M'): {
		const Common::Point p = _vm->mouse();
		moveX(p.x - _home.width() / 2);
		moveY(p.y - _home.height() / 2);
		return true;
	}
	default:
		return Prop::own(m);
	}
}

//
// Mover
//

Mover::Mover(RianaEngine *vm, uint32 cls) : Sprite(vm, cls), _extra(0), _speed(0), _arrived(0), _destIndex(0) {
}

void Mover::load(SceneReader &r) {
	_dest = r.point();
	_speed = r.real();
	_arrived = r.u32();
	_destIndex = r.s32();
	loadSprite(r);
}

void Mover::save(SceneWriter &w) const {
	w.point(_dest);
	w.real(_speed);
	w.u32(_arrived);
	w.u32(_destIndex);
	saveSprite(w);
}

bool Mover::own(Message &m) {
	switch (m.msg) {
	case MKTAG('D', 'E', 'S', 'T'):
		_arrived = 0;
		_dest = Common::Point((int16)m.arg, m.arg >> 16);
		if (_cls == MKTAG('R', 'R', 'S', 'P')) {
			const int dx = _dest.x - _rect.left, dy = _dest.y - _rect.top;
			if (dx || dy)
				post(dx > 0 ? MKTAG('g', 'o', 'R', 'T') : MKTAG('g', 'o', 'L', 'T'), kProp, _id);
		}
		return true;
	case MKTAG('S', 'E', 'T', 'V'):
		_speed = m.arg;
		return true;
	case MKTAG('S', 'E', 'T', 'A'):
		_destIndex = m.arg;
		return true;
	default:
		return Sprite::own(m);
	}
}

void Mover::move() {
	if (!_arrived && _speed > 0.0001) {
		const double dx = _dest.x - _rect.left, dy = _dest.y - _rect.top;
		if (ABS(dx) < _speed && ABS(dy) < _speed) {
			_arrived = 1;
			post(MKTAG('A', 'R', 'V', '0') + _destIndex, kProp, _id);
			_destIndex++;
			_vx = _vy = 0;
		} else {
			const double angle = atan2(dy, dx);
			_vx = cos(angle) * _speed;
			_vy = sin(angle) * _speed;
		}
	}
	Sprite::move();
}

//
// Inspect
//

Inspect::Inspect(RianaEngine *vm, uint32 cls) : Sprite(vm, cls), _fe(0), _flag(0) {
}

void Inspect::load(SceneReader &r) {
	if (_cls == MKTAG('C', 'U', 'R', 'S')) {
		_fe = r.u32();
		_hot = r.point();
	}
	_flag = r.u32();
	loadSprite(r);
	// The file has the hot spot in the coordinates of the screen.
	_hot -= Common::Point(_rect.left, _rect.top);
}

void Inspect::save(SceneWriter &w) const {
	if (_cls == MKTAG('C', 'U', 'R', 'S')) {
		w.u32(_fe);
		w.point(_hot + Common::Point(_rect.left, _rect.top));
	}
	w.u32(_flag);
	saveSprite(w);
}

bool Inspect::receive(Message &m) {
	if (_cls == MKTAG('C', 'U', 'R', 'S') && m.toType == kProp && codesMatch(m.toId, MKTAG('C', 'C', 'U', 'R')) &&
			_vm->cursorProp() == this && m.msg != MKTAG('M', 'S', 'D', 'N') && m.msg != MKTAG('M', 'M', 'U', 'P'))
		return handle(m);
	return Sprite::receive(m);
}

bool Inspect::gate(const Message &m) {
	return visible() && Sprite::gate(m);
}

bool Inspect::own(Message &m) {
	switch (m.msg) {
	case MKTAG('P', 'U', 'R', 'O'):
		_flag = 1;
		return true;
	case MKTAG('P', 'U', 'R', 'C'):
		_flag = 0;
		return true;
	default:
		return Sprite::own(m);
	}
}

void Inspect::move() {
	if (_cls != MKTAG('C', 'U', 'R', 'S')) {
		Sprite::move();
		return;
	}
	const Common::Point p = _vm->mouse();
	moveX(p.x - _hot.x);
	moveY(p.y - _hot.y);
	_cel += _vcel;
	if (_vcel != 0)
		limitCel(false);
	_float = 1;
	updateRect();
}

void Inspect::show() {
	Sprite::show();
	if (_cls == MKTAG('C', 'U', 'R', 'S'))
		_vm->setCursorProp(this);
}

void Inspect::hide() {
	if (_cls == MKTAG('C', 'U', 'R', 'S')) {
		if (_vm->cursorProp() != this)
			return;
		_vm->setCursorProp(nullptr);
	}
	Sprite::hide();
}

//
// Screw
//

Screw::Screw(RianaEngine *vm, uint32 cls) : Sprite(vm, cls), _next(false) {
}

void Screw::load(SceneReader &r) {
	_next = r.flag();
	loadSprite(r);
}

void Screw::save(SceneWriter &w) const {
	w.u32(_next);
	saveSprite(w);
}

bool Screw::gate(const Message &m) {
	if (_cls == MKTAG('S', 'C', 'R', 'W') && (!_vm->cursorProp() || m.msg != MKTAG('M', 'S', 'D', 'N') || !_next))
		return false;
	return Sprite::gate(m);
}

bool Screw::own(Message &m) {
	switch (m.msg) {
	case MKTAG('M', 'S', 'D', 'N'):
		if (_cls != MKTAG('K', 'Y', 'S', 'P'))
			break;
		if (_next)
			post(MKTAG('S', 'R', 'E', 'D'), kProp, _id, 0, true);
		else
			post(MKTAG('S', 'O', 'F', 'F'), kClass, MKTAG('K', 'Y', 'S', 'P'));
		return true;
	case MKTAG('N', 'E', 'X', 'T'):
		_next = true;
		return true;
	case MKTAG('N', 'E', 'X', 'O'):
		_next = false;
		return true;
	default:
		break;
	}
	return Sprite::own(m);
}

//
// Tile and TileGrid
//

void Tile::load(SceneReader &r) {
	_place = r.rect();
	loadSprite(r);
}

void Tile::save(SceneWriter &w) const {
	w.rect(_place);
	saveSprite(w);
}

bool Tile::own(Message &m) {
	if (m.msg == MKTAG('I', 'N', 'I', 'T')) {
		if (!_place.top && !_place.left && !_place.bottom && !_place.right) {
			if (celCount())
				moveCel(_vm->rnd(celCount()));
			_place = _rect;
		}
		post(MKTAG('r', 'g', 'c', 'g'), kClass, MKTAG('C', 'H', 'G', 'D'), 0, true);
	}
	return Sprite::own(m);
}

TileGrid::TileGrid(RianaEngine *vm, uint32 cls) : Prop(vm, cls), _cols(0), _rows(0), _left(0), _cellW(0), _cellH(0),
	_holeCol(-1), _holeRow(0), _cheat(false) {
}

void TileGrid::load(SceneReader &r) {
	_cols = r.u32();
	_rows = r.u32();
	_left = r.u32();
	loadBase(r);
}

void TileGrid::save(SceneWriter &w) const {
	w.u32(_cols);
	w.u32(_rows);
	w.u32(_cols * _rows);
	saveBase(w);
}

bool TileGrid::own(Message &m) {
	switch (m.msg) {
	case MKTAG('r', 'g', 'c', 'g'):
		if (m.sender && m.sender->_cls == MKTAG('C', 'H', 'I', 'K') && _left) {
			_tiles.push_back((Sprite *)m.sender);
			if (--_left == 0)
				build();
		}
		return true;
	case MKTAG('T', 'C', 'L', 'K'):
		click(m.sender);
		return true;
	case MKTAG('C', 'H', 'E', 'A'):
		_cheat = true;
		return true;
	default:
		return Prop::own(m);
	}
}

void TileGrid::forget(const Prop *p) {
	for (Sprite *s : _tiles) {
		if (s == p) {
			_tiles.clear();
			_grid.clear();
			break;
		}
	}
}

void TileGrid::build() {
	if (_tiles.size() < _cols * _rows) {
		warning("Puzzle: %u tiles", _tiles.size());
		return;
	}
	_grid.resize(_cols * _rows);
	_cellW = _tiles[0]->_rect.width();
	_cellH = _tiles[0]->_rect.height();
	uint next = 0;
	for (uint row = 0; row < _rows; row++) {
		for (uint col = 0; col < _cols; col++) {
			Sprite *tile = _tiles[next++];
			at(col, row) = tile;
			tile->moveX(_rect.left + (int)col * _cellW);
			tile->moveY(_rect.top + (int)row * _cellH);
			tile->updateRect();
			if (!tile->visible()) {
				_holeCol = col;
				_holeRow = row;
			}
		}
	}
	if (_holeCol < 0)
		warning("Puzzle: no hole");
}

void TileGrid::click(Prop *tile) {
	int col = -1, row = -1;
	for (uint i = 0; i < _grid.size(); i++) {
		if (_grid[i] == tile) {
			col = i / _rows;
			row = i % _rows;
		}
	}
	if (col >= 0) {
		const Prop *cursor = _vm->cursorProp();
		if (!cursor) {
			if (_cheat) {
				if (col)
					swap(col, row, col - 1, row);
			} else if (ABS(col - _holeCol) + ABS(row - _holeRow) == 1) {
				swap(col, row, _holeCol, _holeRow);
			}
		} else if (cursor->_id == MKTAG('D', 'C', 'U', 'R')) {
			if (col == _holeCol && row == _holeRow)
				check();
		} else if (cursor->_id == MKTAG('C', 'C', 'U', 'R') && col) {
			swap(col, row, col - 1, row);
		}
	}
	_cheat = false;
}

void TileGrid::check() {
	if (_grid.empty())
		return;
	const int cel = _grid[0]->shownCel();
	at(_holeCol, _holeRow)->moveCel(cel);
	bool solved = true;
	for (Sprite *s : _grid)
		if (s->shownCel() != cel || ((Tile *)s)->_place != s->_rect)
			solved = false;
	post(solved ? MKTAG('G', 'S', 'O', 'L') : MKTAG('G', 'M', 'I', 'S'), kAll, kAny);
}

void TileGrid::swap(int col, int row, int col2, int row2) {
	Sprite *a = at(col, row), *b = at(col2, row2);
	post(MKTAG('V', 'M', 'O', 'V'), kProp, a->_id);
	const Common::Rect ra = a->_rect, rb = b->_rect;
	b->moveX(ra.left);
	b->moveY(ra.top);
	a->moveX(rb.left);
	a->moveY(rb.top);
	a->updateRect();
	b->updateRect();
	at(col, row) = b;
	at(col2, row2) = a;
	if (col == _holeCol && row == _holeRow) {
		_holeCol = col2;
		_holeRow = row2;
	} else if (col2 == _holeCol && row2 == _holeRow) {
		_holeCol = col;
		_holeRow = row;
	}
}

//
// Flower
//

Flower::Flower(RianaEngine *vm, uint32 cls) : Sprite(vm, cls), _yellow(0), _red(0), _blue(0), _stage(0), _kind(0),
	_before(0) {
}

void Flower::load(SceneReader &r) {
	_yellow = r.s32();
	_red = r.s32();
	_blue = r.s32();
	_stage = r.s32();
	_kind = r.s32();
	_pending = r.message();
	_homeScene = r.str();
	loadSprite(r);
}

void Flower::save(SceneWriter &w) const {
	w.u32(_yellow);
	w.u32(_red);
	w.u32(_blue);
	w.u32(_stage);
	w.u32(_kind);
	w.message(_pending);
	w.str(_homeScene);
	saveSprite(w);
}

int Flower::score() const {
	const int y = _yellow ? 1 : 0, r = _red ? 1 : 0, b = _blue ? 1 : 0;
	switch (_stage) {
	case 0:
		return y + r - b;
	case 1:
		return y - r + b;
	case 2:
		return r - y + b;
	default:
		return 0;
	}
}

void Flower::pick(Prop *sender) {
	static const byte cels[8] = { 0, 2, 1, 4, 3, 5, 6, 0 };
	_pending = Message();
	_pending.from = _id;
	_pending.msg = MKTAG('M', 'O', 'V', 'C');
	_pending.toType = kProp;
	_pending.toId = _id;
	_pending.stop = true;
	_pending.sender = this;
	_pending.when = 60;
	const int mix = (_yellow ? 1 : 0) | (_red ? 2 : 0) | (_blue ? 4 : 0);
	_pending.arg = cels[mix];
	if (!sender)
		return;
	const bool wrong = mix == 7 || score() < _before;
	post(wrong ? MKTAG('W', 'P', 'I', 'K') : MKTAG('R', 'P', 'I', 'K'), kProp, sender->_id);
}

bool Flower::own(Message &m) {
	_before = score();
	switch (m.msg) {
	case MKTAG('P', 'I', 'K', 'Y'):
		_yellow = !_yellow;
		pick(m.sender);
		return true;
	case MKTAG('P', 'I', 'K', 'R'):
		_red = !_red;
		pick(m.sender);
		return true;
	case MKTAG('P', 'I', 'K', 'B'):
		_blue = !_blue;
		pick(m.sender);
		return true;
	case MKTAG('b', 'F', 'L', 'W'):
		return true;
	case MKTAG('I', 'N', 'I', 'T'):
		break;
	default:
		return Sprite::own(m);
	}

	const uint32 other = MKTAG('b', 'F', 'L', 'W');
	bool first = false;
	if (_kind) {
		if (_homeScene.empty())
			_homeScene = _vm->lotName();
		_pending = Message();
		_pending.from = _id;
		_pending.msg = MKTAG('M', 'O', 'V', 'C');
		_pending.toType = kProp;
		_pending.toId = _id;
		_pending.stop = true;
		_pending.when = 60;
		_pending.arg = 3;
		_kind = 0;
	}
	if (!_homeScene.equalsIgnoreCase(_vm->lotName())) {
		post(MKTAG('H', 'I', 'D', 'E'), kProp, other);
		post(MKTAG('H', 'I', 'D', 'E'), kProp, _id);
		return Sprite::own(m);
	}
	show();
	if (_pending.from) {
		_pending.sender = this;
		_vm->post(_pending);
		_pending = Message();
		post(MKTAG('P', 'F', 'S', 'D'), kAll, kAny, 60);
	}
	if (score() == 2) {
		_stage++;
		if (_stage == 1) {
			post(MKTAG('S', 'H', 'O', 'W'), kProp, other, 120);
			post(MKTAG('B', 'F', 'S', 'D'), kAll, kAny, 120);
			first = true;
		} else if (_stage == 2) {
			post(MKTAG('I', 'N', 'C', 'C'), kProp, other, 120);
			post(MKTAG('B', 'F', 'S', 'D'), kAll, kAny, 120);
		} else if (_stage == 3) {
			post(MKTAG('F', 'L', 'S', 'V'), kProp, _id, 120);
		}
	}
	if (!first && _stage) {
		// The large flower, if it is here.
		for (Prop *p : _vm->props())
			if (p->_id == other && p->isSprite())
				((Sprite *)p)->show();
	}
	return Sprite::own(m);
}

//
// Background
//

void Background::load(SceneReader &r) {
	_data = r.bytes(r.u32());
	loadBase(r);
}

void Background::save(SceneWriter &w) const {
	w.u32(_data.size());
	w.bytes(_data);
	saveBase(w);
}

void Background::draw(Graphics::Surface &dst) {
	Picture pic;
	if (!decodePicture(_data, _vm->format(), false, pic)) {
		warning("Background of %s", describe().c_str());
		return;
	}
	_vm->blit(dst, pic, _rect);
}

//
// MovieProp
//

MovieProp::MovieProp(RianaEngine *vm, uint32 cls) : Prop(vm, cls), _f26e(0), _now(false), _movie(nullptr), _playing(false),
	_mayPlay(true), _started(false) {
}

MovieProp::~MovieProp() {
	delete _movie;
}

void MovieProp::load(SceneReader &r) {
	_file = r.str();
	_f26e = r.u32();
	_now = r.u32() != 0;
	loadBase(r);
	postLoad();
}

void MovieProp::postLoad() {
	if (_now)
		post(MKTAG('L', 'O', 'A', 'D'), kProp, _id);
}

void MovieProp::save(SceneWriter &w) const {
	w.str(_file);
	w.u32(_f26e);
	w.u32(_now);
	saveBase(w);
}

bool MovieProp::receive(Message &m) {
	if (m.msg == MKTAG('M', 'M', 'N', 'D') && !_started)
		return false;
	return Prop::receive(m);
}

void MovieProp::idle() {
	if (!_playing || !_movie)
		return;
	if (_movie->done()) {
		post(MKTAG('S', 'T', 'M', 'V'), kProp, _id);
	} else {
		_movie->update();
	}
}

bool MovieProp::own(Message &m) {
	switch (m.msg) {
	case MKTAG('L', 'O', 'A', 'D'):
		if (_movie)
			return true;
		_movie = _vm->openMovie(_file);
		if (_movie && !hasRect() && _movie->hasVideo())
			_rect = Common::Rect(_movie->width(), _movie->height());
		return true;
	case MKTAG('R', 'W', 'N', 'D'):
		if (_movie)
			_movie->rewind();
		return true;
	case MKTAG('P', 'R', 'L', 'L'):
		return true;
	case MKTAG('S', 'T', 'M', 'V'):
		if (!_movie || (_persist && !_movie->done()))
			return true;
		_movie->stop();
		if (hasRect()) {
			_vm->captureMovie(this);
			_playing = false;
			post(MKTAG('C', 'L', 'O', 'N'), kClass, MKTAG('I', 'N', 'S', 'P'), 20);
		}
		_playing = false;
		post(MKTAG('M', 'M', 'N', 'D'), kProp, _id);
		post(MKTAG('M', 'E', 'N', 'D'), kAll, kAny);
		return true;
	case MKTAG('P', 'L', 'A', 'Y'):
		if (!_movie || !_mayPlay)
			return true;
		if (hasRect()) {
			post(MKTAG('C', 'L', 'O', 'F'), kClass, MKTAG('I', 'N', 'S', 'P'));
			post(MKTAG('H', 'I', 'D', 'E'), kProp, MKTAG('C', 'C', 'U', 'R'));
		}
		post(MKTAG('M', 'B', 'E', 'G'), kAll, kAny);
		debugC(1, kDebugVideo, "Play %s", _file.c_str());
		_movie->start();
		_playing = true;
		_started = true;
		return true;
	case MKTAG('N', 'O', 'P', 'L'):
		_mayPlay = false;
		return true;
	case MKTAG('D', 'O', 'P', 'L'):
		_mayPlay = true;
		return true;
	case MKTAG('M', 'M', 'N', 'D'):
		_started = false;
		return true;
	case MKTAG('D', 'U', 'M', 'P'):
		if (_movie)
			_movie->stop();
		_playing = false;
		return true;
	default:
		return Prop::own(m);
	}
}

//
// LotProp
//

void LotProp::load(SceneReader &r) {
	_lot = r.str();
	_suspend = r.s32();
	_nextId = r.u32();
	loadBase(r);
	_vm->setSuspend(_suspend);
}

void LotProp::save(SceneWriter &w) const {
	w.str(_lot);
	w.u32(_suspend);
	w.u32(_nextId);
	saveBase(w);
}

bool LotProp::own(Message &m) {
	switch (m.msg) {
	case MKTAG('Q', 'U', 'I', 'T'):
		_vm->quitGame();
		return true;
	case MKTAG('s', 'w', 's', 'n'):
		_vm->setSwitching();
		// fall through
	case MKTAG('c', 'h', 's', 'n'):
		m.msg = MKTAG('e', 'x', 'i', 't');
		m.toType = kAll;
		m.toId = kAny;
		m.when = 0;
		_vm->post(m);
		return true;
	case MKTAG('e', 'x', 'i', 't'):
		m.msg = MKTAG('e', 'x', '2', '2');
		m.toType = kAll;
		m.toId = kAny;
		m.when = 0;
		_vm->post(m);
		m.msg = MKTAG('S', 'T', 'M', 'V');
		m.toType = kClass;
		m.toId = MKTAG('Q', 'M', 'O', 'V');
		m.when = 0;
		_vm->post(m);
		return true;
	case MKTAG('e', 'x', '2', '2'):
		if (m.hasSpec)
			_vm->goTo(m.spec);
		return true;
	case MKTAG('p', 'r', 's', 'n'):
	case MKTAG('p', 'r', 's', '2'):
		m.spec = m.msg == MKTAG('p', 'r', 's', 'n') ? _vm->previousScene() : _vm->beforePreviousScene();
		m.hasSpec = true;
		m.msg = MKTAG('c', 'h', 's', 'n');
		m.toType = kAll;
		m.when = 0;
		_vm->post(m);
		return true;
	case MKTAG('G', 'E', 'T', 'F'):
		_vm->gameLoadDialog();
		return true;
	case MKTAG('S', 'A', 'V', 'F'):
		_vm->gameSaveDialog();
		return true;
	case MKTAG('B', 'E', 'E', 'P'):
		return true;
	case MKTAG('S', 'O', 'P', 'D'):
		_vm->suspendDrawing(-1);
		return true;
	case MKTAG('S', 'A', 'R', 'D'):
		_vm->suspendDrawing(1);
		return true;
	case MKTAG('P', 'N', 'G', 'D'):
		if (m.sender) {
			const uint32 disk = MKTAG('D', 'S', 'K', _vm->answerDisc(*m.sender));
			post(disk, kProp, m.sender->_id, 0, true);
		}
		return true;
	case MKTAG('e', 'm', 'o', '1'):
		_vm->_emo[0] = m.arg;
		return true;
	case MKTAG('e', 'm', 'o', '2'):
		_vm->_emo[1] = m.arg;
		return true;
	default:
		return Prop::own(m);
	}
}

bool EmoHandler::own(Message &m) {
	if (m.msg != MKTAG('E', 'M', 'O', '?'))
		return Prop::own(m);
	for (int i = 0; i < 2; i++) {
		if (_vm->_emo[i] == 1 || _vm->_emo[i] == 2)
			post(MKTAG('E', 'M', '1' + i, '0' + _vm->_emo[i]), kAll, kAny);
	}
	return true;
}

void Dictionary::load(SceneReader &r) {
	const uint32 size = r.u32(), n = r.u32();
	r.bytes(size * n);
	loadBase(r);
}

} // End of namespace Riana
