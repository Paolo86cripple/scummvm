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

#ifndef RIANA_PROPS_H
#define RIANA_PROPS_H

#include "common/array.h"
#include "common/ptr.h"
#include "common/rect.h"
#include "common/stream.h"
#include "common/str.h"

#include "riana/pict.h"

namespace Riana {

class Movie;
class Prop;
class RianaEngine;

/** Compare two codes byte by byte. A question mark matches any byte. */
bool codesMatch(uint32 a, uint32 b);
Common::String codeText(uint32 code);

/** Names a scene. */
struct SceneSpec {
	SceneSpec() : vref(0), parent(0), flag(1) {}
	uint32 vref, parent;
	Common::String name;
	uint32 flag;
};

struct Message {
	Message() : from(0), msg(0), toType(0), toId(0), arg(0), sender(nullptr), when(0),
		stop(false), clearBefore(false), clearAfter(false), direct(false), hasSpec(false) {}

	/** The id of the sender; in a trigger, the message that sets it off. */
	uint32 from;
	uint32 msg;
	/** 'ALL ', 'CLAS' or 'PROP'. */
	uint32 toType;
	uint32 toId;
	int32 arg;
	Prop *sender;
	/** Ticks to wait; during delivery, the present time. */
	int32 when;
	/** The first prop that handles the message stops it. */
	bool stop;
	bool clearBefore, clearAfter;
	/** Goes past triggers and handlers to the conditions, and resets them. */
	bool direct;
	bool hasSpec;
	SceneSpec spec;
};

struct Token {
	uint32 op;
	int32 t1, t2;
	uint32 from;
	uint32 unused;
	uint16 count;
};

/** A condition: an expression over messages, and the message it sends when true. */
struct Condition {
	uint32 elemSize;
	uint32 out;
	Common::Array<Token> tokens;
};

/** A list of scene names, or nothing. */
struct NameList {
	NameList() : present(false), elemSize(0) {}
	bool present;
	uint32 elemSize;
	Common::StringArray names;
	bool contains(const Common::String &name) const;
};

/** Reads the types of a scene file. */
class SceneReader {
public:
	explicit SceneReader(Common::SeekableReadStream &s) : _s(s), _failed(false) {}
	uint32 u32() { return _s.readUint32BE(); }
	int32 s32() { return _s.readSint32BE(); }
	bool flag() { return (_s.readUint32BE() & 0xff) != 0; }
	double real();
	Common::String str();
	Common::Rect rect();
	/** A point: first the vertical part. */
	Common::Point point();
	Common::Array<byte> bytes(uint32 size);
	uint32 tag();
	void tag(uint32 want);
	SceneSpec spec();
	Message message();
	bool atEnd() const { return _s.pos() >= _s.size(); }
	bool failed() const { return _failed || _s.err() || _s.eos(); }
	void fail(const Common::String &why);
	int64 pos() const { return _s.pos(); }

private:
	Common::SeekableReadStream &_s;
	bool _failed;
};

class SceneWriter {
public:
	explicit SceneWriter(Common::WriteStream &s) : _s(s) {}
	void u32(uint32 v) { _s.writeUint32BE(v); }
	void real(double v);
	void str(const Common::String &v);
	void rect(const Common::Rect &v);
	void point(const Common::Point &v);
	void bytes(const Common::Array<byte> &v);
	void tag(uint32 v);
	void spec(const SceneSpec &v);
	void message(const Message &v);

private:
	Common::WriteStream &_s;
};

class Prop {
public:
	Prop(RianaEngine *vm, uint32 cls);
	virtual ~Prop() {}

	static Prop *create(RianaEngine *vm, uint32 cls);
	virtual void load(SceneReader &r) { loadBase(r); }
	virtual void save(SceneWriter &w) const { saveBase(w); }

	virtual bool receive(Message &m);
	/** Whether a mouse message is for this prop. */
	virtual bool gate(const Message &m);
	virtual bool hit(const Common::Point &p);
	bool handle(Message &m);
	/** The handler of the class itself. Returns true when it knows the message. */
	virtual bool own(Message &m);

	virtual void move() {}
	virtual bool isSprite() const { return false; }
	virtual bool isFloating() const { return false; }
	virtual bool isDict() const { return false; }
	/** A prop is going away. */
	virtual void forget(const Prop *) {}

	void clearTemp();
	void markTemp();
	void setupForScene(const Common::String &lotName);
	Common::String describe() const;

	uint32 _cls, _id;
	Common::String _name;
	Common::Rect _rect;
	Common::String _uniqueLot;
	int32 _uniqueNum;
	bool _clickOff, _persist, _killed, _tempPersist;
	bool _active, _shown;
	Common::Array<Message> _triggers;

protected:
	void loadBase(SceneReader &r);
	void saveBase(SceneWriter &w) const;
	/** Post a message from this prop. */
	void post(uint32 msg, uint32 toType, uint32 toId, int32 delay = 0, bool stop = false);
	bool checkCondition(Condition &c, const Message &m);
	bool evaluate(Condition &c, int32 when);

	RianaEngine *_vm;
	uint32 _trigSize;
	bool _hasConditions, _hasDeadMessages;
	uint32 _condSize, _deadSize;
	Common::Array<Condition> _conditions;
	Common::Array<uint32> _deadMessages;
	NameList _activeIn, _shownIn;

public:
	const Common::Array<Condition> &conditions() const { return _conditions; }
};

class Sprite : public Prop {
public:
	Sprite(RianaEngine *vm, uint32 cls);
	void load(SceneReader &r) override { loadSprite(r); }
	void save(SceneWriter &w) const override { saveSprite(w); }
	bool own(Message &m) override;
	bool hit(const Common::Point &p) override;
	void move() override;
	bool isSprite() const override { return true; }
	bool isFloating() const override { return _float != 0; }

	virtual void show() { _visible = true; }
	virtual void hide() { _visible = false; }
	bool visible() const { return _visible; }
	/** Sprites of these classes are rectangles without transparent parts. */
	bool isRectangle() const;

	void moveX(double x) { _x = x - _home.left; }
	void moveY(double y) { _y = y - _home.top; }
	void moveCel(double cel);
	void limitCel(bool force);
	int shownCel() const { return _shownCel; }
	uint celCount() const { return _count; }
	const Picture *picture();
	void updateRect();

	double _x, _y;
	Common::Rect _home;

protected:
	void loadSprite(SceneReader &r);
	void saveSprite(SceneWriter &w) const;

	uint32 _celSize;
	Common::Array<Common::Array<byte> > _cels;
	Common::Array<Common::SharedPtr<Picture> > _pictures;
	bool _visible;
	Common::Rect _home2;
	double _d88, _cel, _vx, _vy, _da8, _vcel;
	uint32 _count, _minCel, _maxCel;
	double _dc4, _dcc, _dd4;
	bool _b[6];
	uint32 _ec, _f0, _f4, _float;
	int _shownCel;
};

/** Moves to a point at a speed. Also the walker, which says which way it goes. */
class Mover : public Sprite {
public:
	Mover(RianaEngine *vm, uint32 cls);
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool own(Message &m) override;
	void move() override;

private:
	uint32 _extra;
	Common::Point _dest;
	double _speed;
	uint32 _arrived;
	int32 _destIndex;
};

/** An object to pick up, or its cursor. */
class Inspect : public Sprite {
public:
	Inspect(RianaEngine *vm, uint32 cls);
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool receive(Message &m) override;
	bool gate(const Message &m) override;
	bool own(Message &m) override;
	void move() override;
	void show() override;
	void hide() override;

private:
	uint32 _fe;
	Common::Point _hot;
	uint32 _flag;
};

/** A thing that a cursor works on, or a key spot. */
class Screw : public Sprite {
public:
	Screw(RianaEngine *vm, uint32 cls);
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool gate(const Message &m) override;
	bool own(Message &m) override;

private:
	bool _next;
};

/** A tile of the sliding puzzle. */
class Tile : public Sprite {
public:
	Tile(RianaEngine *vm, uint32 cls) : Sprite(vm, cls) {}
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool own(Message &m) override;
	Common::Rect _place;
};

/** The sliding puzzle. */
class TileGrid : public Prop {
public:
	TileGrid(RianaEngine *vm, uint32 cls);
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool own(Message &m) override;
	void forget(const Prop *p) override;

private:
	void build();
	void click(Prop *tile);
	void check();
	void swap(int col, int row, int col2, int row2);
	Sprite *&at(int col, int row) { return _grid[col * _rows + row]; }

	uint32 _cols, _rows, _left;
	Common::Array<Sprite *> _tiles, _grid;
	int _cellW, _cellH, _holeCol, _holeRow;
	bool _cheat;
};

/** The flower that is crossed. */
class Flower : public Sprite {
public:
	Flower(RianaEngine *vm, uint32 cls);
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool own(Message &m) override;

private:
	int score() const;
	void pick(Prop *sender);

	int32 _yellow, _red, _blue, _stage, _kind;
	Message _pending;
	Common::String _homeScene;
	int _before;
};

class Background : public Prop {
public:
	Background(RianaEngine *vm, uint32 cls) : Prop(vm, cls) {}
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	void draw(Graphics::Surface &dst);

private:
	Common::Array<byte> _data;
};

class MovieProp : public Prop {
public:
	MovieProp(RianaEngine *vm, uint32 cls);
	~MovieProp() override;
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool receive(Message &m) override;
	bool own(Message &m) override;
	void idle();
	/** Ask for the movie when it has to be there from the start. */
	void postLoad();
	Movie *movie() { return _movie; }
	bool playing() const { return _playing; }
	const Common::String &file() const { return _file; }
	bool hasRect() const { return _rect.top || _rect.left || _rect.bottom || _rect.right; }

private:
	Common::String _file;
	uint32 _f26e;
	bool _now;
	Movie *_movie;
	bool _playing, _mayPlay, _started;
};

/** Stands for the scene itself. */
class LotProp : public Prop {
public:
	LotProp(RianaEngine *vm, uint32 cls) : Prop(vm, cls), _suspend(0), _nextId(0) {}
	void load(SceneReader &r) override;
	void save(SceneWriter &w) const override;
	bool own(Message &m) override;
	const Common::String &lot() const { return _lot; }

private:
	Common::String _lot;
	int32 _suspend;
	uint32 _nextId;
};

class EmoHandler : public Prop {
public:
	EmoHandler(RianaEngine *vm, uint32 cls) : Prop(vm, cls) {}
	bool own(Message &m) override;
};

/** Only holds names for the editor. */
class Dictionary : public Prop {
public:
	Dictionary(RianaEngine *vm, uint32 cls) : Prop(vm, cls) {}
	void load(SceneReader &r) override;
	bool isDict() const override { return true; }
};

} // End of namespace Riana

#endif
