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

// The node action interpreter of Legacy.exe (FUN_0040a630) and the flag
// store it works on. See docs/script-format.md in the project repository.

#include "audio/audiostream.h"

#include "common/debug.h"
#include "common/events.h"
#include "common/algorithm.h"
#include "common/hashmap.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "engines/dialogs.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

int8 &JMP3Engine::flag(int index) {
	static int8 dummy;
	if (index < 1 || index >= kFlagCount) {
		dummy = 0;
		return dummy;
	}
	return _flags[index];
}

bool JMP3Engine::testFlag(int16 v) const {
	// FUN_00409190
	int a = ABS<int>(v);
	int index = a & 0x7ff;
	int want = (a >> 11) - 1;
	int8 value = _flags[index];
	bool res = want < 0 ? value != 0 : value == want;
	return v < 0 ? !res : res;
}

void JMP3Engine::newGameFlags() {
	// FUN_00408ca0
	memset(_flags, 0, sizeof(_flags));
	_flags[1] = 1;
	_flags[kFlagSelectedItem] = -1;
}

const NodeScript &JMP3Engine::nodeScript() {
	if (!_nodeScriptValid) {
		const Room *room = currentRoom();
		if (!room || !_exe.readNodeScript(*room, _node, _nodeScript))
			debugC(1, kDebugNav, "no script for %s node %d", _roomCode.c_str(), _node);
		_nodeScriptValid = true;
	}
	return _nodeScript;
}

int JMP3Engine::hotspotAt(int px, int py, bool clickableOnly) {
	const NodeScript &ns = nodeScript();
	for (uint i = 0; i < ns.hotspots.size(); i++) {
		const Hotspot &h = ns.hotspots[i];
		if (h.cond == -1 || !testFlag(h.cond) || !h.contains(px, py))
			continue;
		if (clickableOnly && !(h.type < -299 || h.type > -200))
			continue;
		return i;
	}
	return -1;
}

bool JMP3Engine::clickView(Common::Point screen) {
	// FUN_00409660
	if (!_pano || (!_flat && !Common::Rect(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight).contains(screen)))
		return false;
	int px = screen.x, py = screen.y;
	if (_still) {
		px -= kViewX;
		py -= kViewY;
	} else if (!_flat)
		viewToPano(screen.x - kViewX, screen.y - kViewY, px, py);
	_clickPano = Common::Point(px, py);
	int i = hotspotAt(px, py, true);
	if (i < 0) {
		debugC(1, kDebugNav, "click %d,%d (pano %d,%d): nothing", screen.x, screen.y, px, py);
		return false;
	}
	Hotspot h = nodeScript().hotspots[i];
	bool blocked;
	int type = effectiveType(h.type, &blocked);
	debugC(1, kDebugNav, "click %d,%d (pano %d,%d): hotspot %d type %d%s", screen.x, screen.y, px, py, i, type, blocked ? " (blocked)" : "");
	if (blocked) {
		refuseWalk(h.type);
		return true;
	}
	runActions(h.actions);
	return true;
}

bool JMP3Engine::hotspotScreenCentre(int index, Common::Point &centre) {
	const NodeScript &ns = nodeScript();
	if (index < 0 || index >= (int)ns.hotspots.size())
		return false;
	long sx = 0, sy = 0, n = 0;
	for (int y = 2; y < kViewHeight; y += 4) {
		for (int x = 2; x < kViewWidth; x += 4) {
			int px = x, py = y;
			if (!_still)
				viewToPano(x, y, px, py);
			if (ns.hotspots[index].contains(px, py)) {
				sx += x;
				sy += y;
				n++;
			}
		}
	}
	if (!n)
		return false;
	// The centroid of an odd shape can miss it; take the hit pixel nearest to it.
	int cx = sx / n, cy = sy / n, best = INT_MAX;
	for (int y = 2; y < kViewHeight; y += 4) {
		for (int x = 2; x < kViewWidth; x += 4) {
			int px = x, py = y;
			if (!_still)
				viewToPano(x, y, px, py);
			int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
			if (d < best && ns.hotspots[index].contains(px, py)) {
				best = d;
				centre = Common::Point(kViewX + x, kViewY + y);
			}
		}
	}
	return true;
}

void JMP3Engine::listHotspots() {
	const NodeScript &ns = nodeScript();
	debug("hotspots %s node %d: %d, on-enter %d", _roomCode.c_str(), _node, ns.hotspots.size(), ns.onEnter.size());
	for (uint i = 0; i < ns.hotspots.size(); i++) {
		const Hotspot &h = ns.hotspots[i];
		Common::String rects;
		for (const Common::Rect &r : h.rects)
			rects += Common::String::format(" [%d,%d %d,%d]", r.left, r.top, r.right, r.bottom);
		Common::String ops;
		uint32 p = h.actions;
		for (int k = 0; k < 12; k++) {
			uint16 op = (uint16)_exe.s16(p);
			if (!op)
				break;
			int n = (op >> 8) & 0xf;
			ops += Common::String::format(" %02x(", op & 0xff);
			for (int j = 0; j < n; j++)
				ops += Common::String::format(j ? ",%d" : "%d", _exe.s16(p + 2 + 2 * j));
			ops += ")";
			p += 2 + 2 * n;
		}
		Common::Point c;
		Common::String vis = hotspotScreenCentre(i, c) ? Common::String::format("at %d,%d", c.x, c.y) : "off view";
		debug("  %d: cond %d %s type %d%s ->%s (%s)", i, h.cond, h.cond != -1 && testFlag(h.cond) ? "on" : "off",
		      h.type, rects.c_str(), ops.c_str(), vis.c_str());
	}
}

void JMP3Engine::runOnEnter() {
	// FUN_0040c500. An action may move us on (TD 110 to TD 101 after the
	// Gaealith); the original still runs the rest of this node's list, which
	// there turns the screen back on (8f).
	NodeScript ns = nodeScript();
	for (const NodeScript::Entry &e : ns.onEnter) {
		if (testFlag(e.cond))
			runActions(e.actions);
	}
}

const Walk *JMP3Engine::findWalk(int id, int *index) const {
	// FUN_0040c380: by id, in the current room's table.
	const Room *room = currentRoom();
	if (!room)
		return nullptr;
	for (uint i = 0; i < room->walks.size(); i++) {
		if (room->walks[i].id == id) {
			if (index)
				*index = i;
			return &room->walks[i];
		}
	}
	return nullptr;
}

bool JMP3Engine::playWalkId(int id, int pitch, int yaw) {
	// FUN_0040ca00
	const Walk *w = findWalk(id);
	if (!w) {
		warning("No walk %d in %s", id, _roomCode.c_str());
		return false;
	}
	Walk copy = *w;
	if (!playWalk(copy))
		return false;
	if (copy.toView && yaw >= 0)
		smoothTurn(pitch, yaw);
	return true;
}

bool JMP3Engine::playAnimId(int id, int restoreFrame, int restoreTime) {
	// FUN_0040cb80: plays in place; with flag 0x17 clear it is only heard. At
	// frame <restoreFrame> (op 0x5e) the ambience comes back up.
	const Walk *w = findWalk(id);
	if (!w) {
		warning("No animation %d in %s", id, _roomCode.c_str());
		return false;
	}
	const Walk copy = *w;
	struct Restore : public MovieHook {
		JMP3Engine *vm;
		int frame, time;
		bool done;
		bool isValid() const override { return true; }
		bool operator()(int at) const override {
			if (at >= frame && !done) {
				vm->updateAmbience(100, time);
				const_cast<Restore *>(this)->done = true;
			}
			return false;
		}
	} restore;
	restore.vm = this;
	restore.frame = restoreFrame;
	restore.time = restoreTime;
	restore.done = false;
	if (restoreFrame)
		_movieHook = &restore;
	if (flag(0x17))
		turnToWalk(copy);
	debug("anim %d %sanim.mov %d-%d", id, _roomCode.c_str(), copy.startFrame, copy.endFrame);
	const bool ok = playMovie(_roomCode + (copy.isAnim() ? "anim.mov" : "walk.mov"), copy.startFrame, copy.endFrame,
	                          false, Common::Point(-1, -1), &copy);
	if (flag(0x17) && copy.toView)
		look(copy.toYaw, copy.toPitch);
	if (restoreFrame && !restore.done)
		updateAmbience(100, 7);
	return ok;
}

bool JMP3Engine::playAnimSound(int turnId, int id) {
	// FUN_0040cc60: turn to the start of <turnId>, then hear <id>.
	if (turnId)
		if (const Walk *t = findWalk(turnId))
			turnToWalk(*t);
	flag(0x17) = 0;
	const bool ok = playAnimId(id);
	flag(0x17) = 1;
	return ok;
}

bool JMP3Engine::walkBlocked(const Walk &w) const {
	// FUN_004095b0: each conversation record's +24 list {cond, nodes.., 0,
	// characters.., 0} keeps Gage out of those nodes of the walk's destination
	// room unless disguised, and keeps out the listed characters (nobody meets
	// themselves).
	const Room *room = w.toRoom ? _exe.findRoom(_worldId, w.toRoom) : currentRoom();
	if (!room || _ignoreBlocking)
		return false;
	const int who = _flags[0x2d];
	uint32 t = _exe.u32(room->va + 0x10);
	for (int i = 0; t && i < 64 && _exe.s16(t); i++, t += 28) {
		uint32 p = _exe.u32(t + 24);
		if (!p || !testFlag(_exe.s16(p)))
			continue;
		bool here = false;
		for (p += 2; _exe.s16(p); p += 2)
			here |= _exe.s16(p) == w.toNode;
		if (!here)
			continue;
		if (!who)
			return true;
		for (p += 2; _exe.s16(p); p += 2)
			if (_exe.s16(p) == who)
				return true;
	}
	return false;
}

int JMP3Engine::effectiveType(int16 type, bool *blocked) const {
	// FUN_004094b0 table at 0x445868: a type below one of these thresholds names
	// walk (threshold - type); its cursor is the mapped type, or the no-entry
	// cursor 0x15 when someone stands in the way.
	static const int16 kTable[4][3] = {{-4000, 2, 1}, {-3000, 2, 0}, {-2000, 1, 1}, {-1000, 1, 0}};
	if (blocked)
		*blocked = false;
	for (int i = 0; i < 4; i++) {
		if (type >= kTable[i][0])
			continue;
		const Walk *w = findWalk(kTable[i][0] - type);
		if (w && walkBlocked(*w)) {
			if (blocked)
				*blocked = true;
			return 0x15;
		}
		return kTable[i][1];
	}
	return type;
}

void JMP3Engine::refuseWalk(int16 type) {
	// FUN_004094b0 with a click: the person in the way says something.
	const bool guarded = type < -4000 || (type < -2000 && type >= -3000);
	auto oneOf = [this](int a, int b) {
		int id = flag(a) ? b : a; // FUN_0040a330
		playVoice(id);
	};
	const int who = flag(0x2d);
	if (guarded) {
		if (!who)
			oneOf(0x587, 0x58c);
		else
			playVoice(0x58f);
	} else if (!who) {
		// 0x584 before Gage has captured anyone's look in this world, else 0x585.
		bool any = false;
		for (int i = 1; i < 0x15; i++)
			any |= flag(0x61 + i) != 0;
		playVoice(any ? 0x585 : 0x584);
	} else {
		oneOf(0x586, 0x58f);
	}
}

bool JMP3Engine::playWalkRun(int firstId, int lastId, int mode) {
	// FUN_0040c800: consecutive records from the one with id <firstId>. Mode 1
	// enters the first destination before the movie, mode 2 the last one.
	int index;
	if (!findWalk(firstId, &index)) {
		warning("No walk %d in %s", firstId, _roomCode.c_str());
		return false;
	}
	Common::Array<Walk> run;
	const Room *room = currentRoom();
	for (int i = index; i < (int)room->walks.size() && i <= index + (lastId - firstId); i++)
		run.push_back(room->walks[i]);
	turnToWalk(run[0]);
	const int last = (int)run.size() - 1;
	const Common::String movie = room->code;
	const int there = mode == 1 ? 0 : mode == 2 ? last : -1;
	redraw(); // the view the movie starts from
	if (there >= 0)
		gotoDest(run[there], there);
	_walkMovie = movie;
	const int end = playRun(run, 0, false, true, true);
	if (end != there)
		gotoDest(run[end], end);
	if (run[end].toView)
		look(run[end].toYaw, run[end].toPitch);
	_dirty = true;
	return true;
}

bool JMP3Engine::playWalkCircle(int firstId, int lastId, int start, bool walk) {
	// FUN_0040c950 (op 0x47, a walk) and FUN_0040ccc0 (op 0x5d): the records
	// are a circle, entered at record <start>.
	int index;
	if (!findWalk(firstId, &index)) {
		warning("No walk %d in %s", firstId, _roomCode.c_str());
		return false;
	}
	Common::Array<Walk> run;
	const Room *room = currentRoom();
	for (int i = index; i < (int)room->walks.size() && i <= index + (lastId - firstId); i++)
		run.push_back(room->walks[i]);
	if (start < 0 || start >= (int)run.size())
		return false;
	const bool view = walk || flag(0x17);
	if (view)
		turnToWalk(run[start]);
	redraw();
	_walkMovie = currentRoom() ? currentRoom()->code : _roomCode; // op 0x3d may have changed it
	const int end = playRun(run, start, true, walk, walk);
	if (!walk)
		flag(12) = (int8)end;
	if (view && run[end].toView)
		look(run[end].toYaw, run[end].toPitch);
	if (walk)
		gotoDest(run[end], end);
	_dirty = true;
	return true;
}

void JMP3Engine::gotoDest(const Walk &w, int index) {
	// FUN_0040c910: 0 = the destination room and list of ops 0x3e and 0x3f.
	const int room = w.toRoom ? w.toRoom : _destRoom;
	const int node = w.toNode ? w.toNode : (_destList ? _exe.s16(_destList + 2 * index) : 0);
	gotoLocation(0, room, node);
}

bool JMP3Engine::gotoLocation(int world, int room, int node) {
	// FUN_00408e70: 0 keeps the current value; node -1 = default destination.
	if (!world)
		world = _worldId;
	if (!room)
		room = _roomId;
	if (node == -1 && _destList)
		node = _exe.s16(_destList);
	const Room *r = _exe.findRoom(world, room);
	if (!r) {
		warning("No room %d in world %d", room, world);
		return false;
	}
	// FUN_00408e70
	_glares.clear();
	flag(40) = 0;
	flag(46) = 0;
	if (flag(0x22)) {
		int8 &n = flag(1416);
		if (n == 0)
			n = _rnd.getRandomNumberRng(4, 5);
		else if (n > 1)
			n--;
	}
	return enterNode(*r, node ? node : _node);
}

void JMP3Engine::runActions(uint32 va, int depth) {
	if (depth > 8) {
		warning("Action lists nested too deep");
		return;
	}
	for (int guard = 0; guard < 1024 && !shouldQuit(); guard++) {
		uint16 op = (uint16)_exe.s16(va);
		if (!op)
			return;
		int argc = (op >> 8) & 0xf;
		int16 a[16];
		for (int i = 0; i < argc; i++)
			a[i] = _exe.s16(va + 2 + 2 * i);
		uint32 next = va + 2 + 2 * argc;
		int cmd = op & 0xff;

		switch (cmd) {
		// Flags
		case 0x12:
			if (a[0] == 34 && !flag(34))
				clearThumbs(); // the time panel changes
			flag(a[0]) = 1;
			break;
		case 0x13: flag(a[0]) = 0; break;
		case 0x14: flag(a[0]) = (int8)a[1]; break;
		case 0x15: flag(a[0]) = flag(a[0]) == 0; break;
		case 0x16: flag(a[1]) = flag(a[0]); break;
		case 0x17: flag(a[1]) |= flag(a[0]); break;
		case 0x18: flag(a[1]) |= (int8)a[0]; break;
		case 0x19: flag(a[1]) &= flag(a[0]); break;
		case 0x1a: { int8 t = flag(a[0]); flag(a[0]) = flag(a[1]); flag(a[1]) = t; break; }
		case 0x1b: flag(a[0])++; break;
		case 0x1c: if (flag(a[0]) + 1 <= a[1]) flag(a[0])++; break;
		case 0x1d: flag(a[0])--; break;
		case 0x1e: for (int i = 0; i < a[1]; i++) flag(a[0] + i) = 0; break;
		case 0x1f: for (int i = 0; i < a[2]; i++) flag(a[1] + i) = flag(a[0] + i); break;
		case 0x20: look(a[1], a[0]); break;
		case 0x21: flag(a[0]) = (int8)_rnd.getRandomNumberRng(MIN(a[1], a[2]), MAX(a[1], a[2])); break;
		case 0x22: flag(a[0]) = flag(a[0]) + 1 == 10 ? 1 : flag(a[0]) + 1; break;
		case 0x23: flag(a[0]) = (int8)(_node / 100); break;
		case 0x24: flag(a[0]) = (int8)(_node % 100); break;
		case 0x25: flag(a[0] + _node / 100) = 1; break;

		// Conditions: a false test ends the list.
		case 0x2d: if (!testFlag(a[0])) return; break;
		case 0x2e: if (!testFlag(a[0]) || !testFlag(a[1])) return; break;
		case 0x2f: if (!testFlag(a[0]) && !testFlag(a[1])) return; break;
		case 0x30: if (flag(a[0]) != a[1]) return; break;
		case 0x31: if (flag(a[0]) == a[1]) return; break;
		case 0x32: if (flag(a[1]) != flag(a[0])) return; break;
		case 0x33: if (flag(a[1]) == flag(a[0])) return; break;
		case 0x34: if (flag(a[0]) < a[1]) return; break;
		case 0x35: if (flag(a[0]) > a[1]) return; break;
		case 0x36: if (flag(0x2d) != a[0]) return; break;
		case 0x37: if (flag(0x2d) != a[0] && flag(0x2d) != a[1]) return; break;
		case 0x38: if (!yawIn(a[0], a[1])) return; break;
		case 0x39: if (_pitch < a[0] || _pitch > a[1]) return; break;
		case 0x3a: if (_pitch < a[0] || _pitch > a[1] || !yawIn(a[2], a[3])) return; break;
		case 0x3c:
			if (_clickPano.x < a[0] || _clickPano.x > a[2] || _clickPano.y < a[1] || _clickPano.y > a[3])
				return;
			break;

		// Location and walks
		case 0x3d: _roomId = a[0]; break;
		case 0x3e: _destList = va + 2; break;
		case 0x3f: _destRoom = a[0]; _destList = va + 4; break;
		case 0x40: playWalkId(a[0], 0, -1); break;
		case 0x41: playWalkRun(a[0], a[0], 0); break;
		case 0x42: playWalkId(testFlag(a[0]) ? a[1] : a[2], 0, -1); break;
		case 0x43: playWalkId(a[0], a[1], a[2]); break;
		case 0x44:
		case 0x45:
		case 0x46: playWalkRun(a[0], a[1], cmd - 0x44); break;
		case 0x47: playWalkCircle(a[0], a[1], a[2], true); break;
		case 0x48: gotoLocation(0, 0, 0); break;
		case 0x49: _dirty = true; redraw(); break;
		case 0x4a: gotoLocation(0, 0, a[0]); break;
		case 0x4b: gotoLocation(0, a[0], a[1]); break;
		case 0x4c: gotoLocation(a[0], a[1], a[2]); break;

		// Views
		case 0x01: loadNodeImage(a[0]); break;
		case 0x51: warp(false); break; // FUN_00415ee0, after a scripted jump (AS 22, SA 15)
		case 0x03:
			// DAT_004e3244 = 2 (FUN_00411f40): a still picture the size of the view
			if (loadNodeImage(a[0]))
				_still = true;
			break;
		case 0x04:
			if (loadNodeImage(a[0]))
				_flat = true;
			break;
		case 0xa2:
			// FUN_0040f4e0: QT/Art<n>.mov in the biochip bowl; Art0 is Arthur
			// arriving, and it sets the Arthur flag (DAT_004e33d7).
			redraw();
			if (!_warpShot.empty()) // test hook, like the warp frames
				saveShot(Common::String::format("%s-art%d.png", _warpShot.c_str(), a[0]));
			playMovie(Common::String::format("Art%d.mov", a[0]), 0, -1, false, Common::Point(494, 360));
			if (a[0] == 0)
				flag(0x2f) = 1;
			_dirty = true;
			break;
		case 0x02:
			_tiltX = a[0];
			_tiltZ = a[1];
			_dirty = true;
			break;
		case 0x0d:
			if (_glares.size() < 5)
				_glares.push_back(Glare{a[0], a[1], a[2]});
			break;
		case 0x0e:
			_rockAmount = a[0];
			_rockDir = a[1];
			_rockPeriod = argc > 2 && a[2] ? a[2] * 15 / 100 : 86;
			_rockStart = _ticks >> 1;
			break;
		case 0x0f:
			if (argc < 6)
				break;
			for (int i = 0; i < 6; i++)
				_flash[i] = a[i];
			_flashOn = true;
			_flashLeft = 0;
			_flashNext = _ticks + _rnd.getRandomNumberRng(_flash[0] * 30, MAX(_flash[0], _flash[1]) * 30);
			break;
		case 0x10: flag(46) = 1; break;
		case 0x11: flag(46) = 0; break;
		case 0x0c: addDial(a[0], a[1], a[2], a[3], a[4], a[5]); break;
		case 0x05: addSprite(a[0], 1, true); break;
		case 0x06: addSprite(a[0], a[1], true); break;
		case 0x07: addSprite(a[0], a[1], true, true); break;
		case 0x08: addSprite(a[0], a[1], true, true, true); break;
		case 0x09: addSprite(a[0], 1, false); break;
		case 0x0a: addSprite(a[0], a[1], false); break;
		case 0x0b: addSprite(a[0], a[1], true); break;
		case 0x58: smoothTurn(a[0], a[1]); break;
		case 0x59:
		case 0x5a: playAnimId(a[0]); break;
		case 0x5b:
			// FUN_0040cb10: only a part of the view moves
			if (const Walk *w = findWalk(a[0])) {
				const Walk copy = *w;
				turnToWalk(copy);
				_movieClip = Common::Rect(a[1], a[2], a[3], a[4]);
				playMovie(_roomCode + "anim.mov", copy.startFrame, copy.endFrame, false, Common::Point(-1, -1), &copy);
				if (copy.toView)
					look(copy.toYaw, copy.toPitch);
			}
			break;
		case 0x5d: playWalkCircle(a[0], a[1], a[2], false); break;
		case 0x5e: playAnimId(a[0], a[1], a[2]); break;
		case 0x5f: playAnimSound(a[0], a[1]); break;
		case 0x5c: playAnimId(testFlag(a[0]) ? a[1] : a[2]); break;

		// Items (FUN_00409a60 / FUN_00409b20) and biochips (FUN_00409c80 / FUN_00409d00).
		case 0x26: addItem(a[0]); break;
		case 0x27: removeItem(a[0]); break;
		case 0x29: dragRope(va + 2); break;
		case 0x64: _itemList = va; break;
		case 0x28: replaceItem(a[0], a[1]); break;
		case 0x6d:
			// Take an item (FUN_00412c70); flag a[1] is set when it stays behind.
			// (what follows is for an item taken)
			flag(a[1]) = 0;
			if (!takeItem(a[0])) {
				flag(a[1]) = 1;
				return;
			}
			addItem(a[0] % 1000);
			break;

		// A walk, a movie with a voice and a place, put together by the
		// conversation scripts and played by 0x6b (FUN_0040e1f0).
		case 0x65: _chain[0] = a[0]; break;
		case 0x66:
			for (int i = 0; i < 3; i++)
				_chain[1 + i] = a[i];
			break;
		case 0x67:
			_chain[4] = a[0];
			_chain[5] = a[1];
			_chainCounted = false;
			break;
		case 0x68: _chain[4] = a[0]; break;
		case 0x69:
			_chain[5] = a[0];
			_chainCounted = false;
			break;
		case 0x6a:
			_chain[5] = a[0];
			_chainCount = a[1];
			_chainCounted = true;
			break;
		case 0x6b: playChain(); break;
		case 0x6c:
			// The wheels of ST 23: only the one that turns is seen moving.
			smoothTurn(8.1f, 263.25f);
			_movieClip = Common::Rect(a[0], a[1], a[2], a[3]);
			flag(kFlagMovieLine) = (int8)a[4];
			playMovie(_roomCode + "wheels.mov", 0, -1);
			break;
		// Script blocks run as subroutines (FUN_0040cd60).
		case 0x56: runBlock(0, 0, a[0], depth); break;
		case 0x57: runBlock(1, 1, a[0], depth); break;
		case 0x2a:
		case 0x2b:
			if (cmd == 0x2b)
				playFx(0x41d);
			if (Common::find(_biochips.begin(), _biochips.end(), (int16)a[0]) == _biochips.end() && _biochips.size() < 21) {
				_biochips.push_back(a[0]);
				flag(a[0] + 0x61) = 1;
				debug("inventory: biochip %d", a[0]);
			}
			if (cmd == 0x2b)
				flashDisguise(a[0]);
			break;
		case 0x2c:
			for (uint i = 0; i < _biochips.size(); i++)
				if (_biochips[i] == a[0])
					_biochips.remove_at(i--);
			flag(a[0] + 0x61) = 0;
			break;

		// Conversations
		case 0x60:
			// a: conversation, pitch, yaw, ambience volume (percent) while talking.
			// Flag 14 marks the conversation: item drops on the speaker test it.
			flag(14) = 1;
			updateAmbience(a[3], 15);
			smoothTurn(a[1], a[2]);
			redraw();
			runConversation(a[0]);
			flag(14) = 0;
			updateAmbience(100, 15);
			break;
		case 0x61: _convTopic = a[0]; break;
		case 0x62: _convDefaultA = a[0]; _convDefaultB = a[1]; break;
		case 0x63: _convEnd = true; break;

		// The game around the nodes (game.cpp)
		case 0x4f: timeJump(flag(a[0] + 0x1f)); break;
		case 0x52: storeLocation(a[0], a[1]); break;
		case 0x53: waitTicks(a[0]); break;
		case 0x54: waitButtonUp(); break;
		case 0x55: waitFlag(a[0]); break;
		case 0x96:
			if (_solving)
				_solveBad = true;
			else
				quitGame();
			break;
		case 0x9b: // FUN_00416290: the end; back to the main menu
			_pendingNewGame = true;
			if (_solving)
				_solveBad = true;
			return;
		case 0x9d: break; // redraws the bars
		case 0x99:
			if (_testSlot >= 0)
				testSaveLoad(false);
			else if (!_solving)
				loadGameDialog();
			break;
		case 0x9a:
			// FUN_00415200: the options dialog
			if (!_scriptMode && !_solving) {
				GUI::ConfigDialog dlg;
				runDialog(dlg);
				applyGameSettings();
				syncSoundSettings();
			}
			break;
		case 0x9c: _timeHint = true; _dirty = true; break; // FUN_00415d70: light the time strip
		case 0x9e: playCutscene(Common::String::format("%sNIS_%02d.mov", _roomCode.c_str(), a[0])); break;
		case 0xa0: playCutscene("RedOrb.mov", true); break;
		case 0xa1: playCutscene("Presto.mov", true); break;
		case 0xab: // the intro seen before / the disc check: always go on
		case 0xac:
		case 0xad:
		case 0x97: // input lock around a sequence
		case 0x98:
		case 0xae: // credits text
			break;

		// Sound
		// The dial of TX 10 (FUN_00402e30)
		case 0xa3: _dialXor = a[0] != 0; break;
		case 0xa4: break; // frees it
		case 0xa5:
		case 0xa6:
		case 0xa7:
		case 0xa8: turnDial(a[0], cmd - 0xa5); break;
		case 0xa9: flag(a[0]) = dialSolved() ? 1 : 0; break;

		case 0x82:
			if (!voiceBusy() && !flag(a[0]))
				arthurLine(a[0]);
			break;
		case 0x83:
			if (!flag(a[0]))
				arthurLine(a[0]);
			break;
		case 0x84: stopVoice(); break;
		case 0x6e: collectAmbience(a[0], a[1]); break;
		case 0x6f: collectAmbience(0, 0); applyAmbience(a[0]); break;
		case 0x70: updateAmbience(a[0], a[1]); break;
		case 0x71: applyAmbience(1); break;
		case 0x72: applyAmbience(a[0]); break;
		case 0x7c:
			flag(a[0]) = 1;
			if (a[4])
				playFx(a[0], a[1] * 10, a[2], a[3]);
			else
				playFxAndWait(a[0], a[1] * 10, a[2], a[3]);
			break;
		case 0x7d: flag(a[0]) = 1; playFxAndWait(a[0]); break;
		case 0x7e: flag(a[0]) = 1; playFx(a[0]); break;
		case 0x7f: flag(a[0]) = 1; playFx(a[0], a[1] * 10, a[2], a[3]); break;
		case 0x80: flag(a[0]) = 1; playFx(a[0]); break;

		// Arthur (arthur.cpp)
		case 0x3b: if (!panoInView(a[0], a[1]) || !panoInView(a[2], a[3])) return; break;
		case 0x85:
			if (!flag(a[0]))
				_comment = a[0];
			break;
		case 0x86:
			if (!flag(a[0]) && lookingAt(a[1], a[2], a[3]))
				_comment = a[0];
			break;
		case 0x87:
			if (!flag(a[0]))
				_hint = a[0];
			break;
		case 0x88:
			if (!flag(a[0]) && lookingAt(a[1], a[2], a[3]))
				_hint = a[0];
			break;
		case 0x89:
			if (const Room *room = currentRoom())
				runEntryBlocks(_exe.u32(room->va + 0x14), a[0]);
			break;
		case 0x8a:
		case 0x8c:
			_comment = _hint = 0;
			_dirty = true;
			break;
		case 0x8b:
			if (_arthurMode != 2 && !flag(a[0])) {
				flag(a[0]) = 1;
				flag(kFlagMovieLine) = 1;
				flag(kFlagMovieVoice) = 1;
			}
			break;
		case 0x50: warp(true); break;

		// The screen goes black for a sequence (FUN_00413d70) and comes back.
		case 0x8d:
			updateAmbience(0, a[0] / 2);
			blankScreen(true);
			break;
		case 0x8f:
			updateAmbience(100, a[0] / 2);
			blankScreen(false);
			break;
		case 0x90: blankScreen(true); break;
		case 0x91: blankScreen(false); break;
		case 0x8e:
		case 0x92:
			break;
		case 0x93: blankScreen(_blank); break;
		case 0x9f:
			updateAmbience(0, a[0]);
			blankScreen(true);
			playCutscene(Common::String::format("%sNIS_%02d.mov", _roomCode.c_str(), a[1]));
			blankScreen(false);
			break;

		case 0x73: collectAmbient(0, a[0], a[1], 0, 0); break;
		case 0x75: collectAmbient(0, a[0], a[1], a[2], 0x55); break;
		case 0x76: collectAmbient(0, a[0], a[1], a[2], a[3]); break;
		case 0x77: collectAmbient(2, a[0], a[1], 0, 0); break;
		case 0x78: collectAmbient(2, a[0], a[1], a[2], 0x55); break;
		case 0x79: collectAmbient(2, a[0], a[1], a[2], a[3]); break;
		case 0x7a: collectAmbient(2, a[0], a[1], -999, 0x55); break;
		case 0x7b: runAmbientScript(a[0]); break;
		case 0x81: playVoice(a[0]); break;

		default:
			if (!_unknownOps[cmd]) {
				_unknownOps[cmd] = true;
				debugC(1, kDebugGeneral, "op %02x (%d args) not implemented yet", cmd, argc);
			}
			break;
		}
		va = next;
	}
}

void JMP3Engine::playChain() {
	// FUN_0040e1f0. The sound of a movie here is a voice in the sound table. The
	// ride is three records in a row: setting off, the stretch that repeats
	// under the voice, and the arrival.
	int at = 0;
	const Walk *t = findWalk(_chain[0], &at);
	const Room *room = currentRoom();
	if (!t || at + 2 >= (int)room->walks.size()) {
		warning("No walk %d in %s", _chain[0], _roomCode.c_str());
		return;
	}
	const Walk turn = *t, middle = room->walks[at + 1], last = room->walks[at + 2];
	turnToWalk(turn);
	const bool on = _chain[3] != 0;
	if (!on)
		updateAmbience(65, 60);
	else {
		collectAmbience(_chain[1], _chain[2]);
		applyAmbience(last.endFrame - turn.startFrame + 1);
	}
	const bool held = _ambHeld;
	_ambHeld = true;
	debug("chain: walk %d sound %d -> %d:%d walk %d sound %d", _chain[0], _chain[4], _chain[1], _chain[2], _chain[3], _chain[5]);
	playRide(turn, middle, last, _chain[4]);
	if (_chain[4])
		flag(_chain[4]) = 1;
	_ambHeld = held;
	if (!on) {
		gotoLocation(0, last.toRoom, last.toNode);
		if (last.toView)
			look(last.toYaw, last.toPitch);
	} else {
		gotoLocation(0, _chain[1], _chain[2]);
		if (const Walk *n = findWalk(_chain[3])) {
			const Walk walk = *n;
			if (walk.toView)
				look(walk.toYaw, walk.toPitch);
			int16 sound = _chain[5];
			if (_chainCounted) {
				int8 &count = flag(_chain[5]);
				sound += count;
				if (++count == _chainCount)
					count = 0;
			} else if (sound) {
				flag(sound) = 1;
			}
			playMovieWithVoice(walk, sound, walk.digits);
		} else {
			warning("No walk %d in %s", _chain[3], _roomCode.c_str());
		}
	}
	updateAmbience(100, 30);
	_dirty = true;
}

void JMP3Engine::playRide(const Walk &out, const Walk &loop, const Walk &in, int16 sound) {
	// FUN_0040ee80: the middle repeats until what is left of the voice fits the arrival.
	const Common::String movie = _roomCode + (out.isAnim() ? "anim.mov" : "walk.mov");
	Walk whole = out;
	whole.endFrame = in.endFrame;
	if (!sound || _fastVideo) {
		playMovie(movie, out.startFrame, in.endFrame, false, Common::Point(-1, -1), &whole);
		return;
	}
	int rounds = 0;
	if (Audio::SeekableAudioStream *s = openSound(sound)) {
		const int frames = s->getLength().msecs() * 15 / 1000;
		rounds = (frames - (in.endFrame - in.startFrame + 1) - (out.endFrame - out.startFrame + 1)) / MAX(1, loop.endFrame - loop.startFrame + 1);
		delete s;
	}
	playVoice(sound);
	int from = out.startFrame;
	for (; rounds > 1 && !shouldQuit() && _mixer->isSoundHandleActive(_ch[kChVoice].handle); rounds--) {
		playMovie(movie, from, loop.endFrame, false, Common::Point(-1, -1), &whole);
		if (_movieSkipped) {
			stopVoice();
			return;
		}
		from = loop.startFrame;
	}
	playMovie(movie, from, in.endFrame, false, Common::Point(-1, -1), &whole);
	if (_movieSkipped)
		stopVoice();
}

void JMP3Engine::playMovieWithVoice(const Walk &w, int16 sound, int soundFrame) {
	// FUN_0040ee80: the movie, with a sound from the table beside it
	struct Starter : public MovieHook {
		JMP3Engine *vm;
		mutable int16 sound;
		int frame;
		bool isValid() const override { return true; }
		bool operator()(int at) const override {
			if (sound && at >= frame) {
				vm->playVoice(sound);
				sound = 0;
			}
			return false;
		}
	} hook;
	if (sound && !_fastVideo) {
		if (soundFrame > w.startFrame) {
			hook.vm = this;
			hook.sound = sound;
			hook.frame = soundFrame;
			_movieHook = &hook;
		} else {
			playVoice(sound);
		}
	}
	playMovie(_roomCode + (w.isAnim() ? "anim.mov" : "walk.mov"), w.startFrame, w.endFrame, false, Common::Point(-1, -1), &w);
	if (sound && _movieSkipped)
		stopVoice();
}

bool JMP3Engine::lookingAt(int pitch, int yaw, int range) const {
	// FUN_0040c110
	float dp = fabsf(_pitch - pitch), dy = fabsf(fmodf(_yaw - yaw, 360.0f));
	if (dy > 180)
		dy = 360 - dy;
	return dp < range / 2 && dy < range;
}

bool JMP3Engine::yawIn(int from, int to) const {
	// FUN_0040a630 case 0x38: a range with from > to wraps through 0.
	if (to < from)
		return _yaw >= from || _yaw <= to;
	return _yaw >= from && _yaw <= to;
}

// ---------------------------------------------------------------------------
// Test helper: visit every node reachable from here by clicking navigation
// hotspots (types 1 and 2), within the current world. Movies are opened but
// not shown. Flags are restored before each click.
// ---------------------------------------------------------------------------

bool JMP3Engine::explore(uint minNodes, bool shots) {
	struct Loc {
		int room, node;
	};
	const int world = _worldId;
	Common::Array<Loc> queue;
	Common::HashMap<int, bool> seen;
	queue.push_back(Loc{_roomId, _node});
	seen[_roomId * 1000 + _node] = true;
	int8 savedFlags[kFlagCount];
	memcpy(savedFlags, _flags, sizeof(_flags));
	int links = 0, failures = 0;
	_fastVideo = true;
	for (uint qi = 0; qi < queue.size() && !shouldQuit(); qi++) {
		Loc from = queue[qi];
		memcpy(_flags, savedFlags, sizeof(_flags));
		if (!gotoLocation(world, from.room, from.node)) {
			debug("explore: FAILED to enter room %d node %d", from.room, from.node);
			failures++;
			continue;
		}
		if (!_panoLoaded) {
			debug("explore: FAILED %s %d: no node image", _roomCode.c_str(), _node);
			failures++;
		}
		if (shots) {
			_dirty = true;
			redraw();
			saveShot(Common::String::format("explore-%s-%02d.png", _roomCode.c_str(), _node));
		}
		Common::Array<Hotspot> spots = nodeScript().hotspots;
		int8 nodeFlags[kFlagCount];
		memcpy(nodeFlags, _flags, sizeof(_flags));
		for (uint i = 0; i < spots.size(); i++) {
			const Hotspot &h = spots[i];
			int type = effectiveType(h.type);
			if ((type != 1 && type != 2) || h.rects.empty() || !testFlag(h.cond))
				continue;
			memcpy(_flags, nodeFlags, sizeof(_flags));
			if (_worldId != world || _roomId != from.room || _node != from.node)
				gotoLocation(world, from.room, from.node);
			// Face the middle of the hotspot's first rect, then click the view centre.
			const Common::Rect &r = h.rects[0];
			float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f;
			look(cx * 360.0f / kPanoWidth - 180.0f, -(90.0f - cy * 180.0f / kPanoHeight));
			Common::Point centre(kViewX + kViewWidth / 2, kViewY + kViewHeight / 2);
			int vx, vy;
			updateCamera();
			if (_view.panoToView((int)cx, (int)cy, vx, vy) && vx >= 0 && vx < kViewWidth && vy >= 0 && vy < kViewHeight)
				centre = Common::Point(kViewX + vx, kViewY + vy); // a tilted panorama
			Common::String what = Common::String::format("%s %d spot %d", _roomCode.c_str(), from.node, i);
			if (!clickView(centre)) {
				debug("explore: FAILED %s: click missed", what.c_str());
				failures++;
				continue;
			}
			links++;
			const Room *to = currentRoom();
			bool stayed = _roomId == from.room && _node == from.node;
			debug("explore: %s -> %s %d%s", what.c_str(), to ? to->code.c_str() : "?", _node, stayed ? " (same node)" : "");
			if (_worldId == world && !seen.contains(_roomId * 1000 + _node)) {
				seen[_roomId * 1000 + _node] = true;
				queue.push_back(Loc{_roomId, _node});
			}
		}
	}
	_fastVideo = false;
	memcpy(_flags, savedFlags, sizeof(_flags));
	debug("explore: %d nodes, %d links, %d failures", queue.size(), links, failures);
	if (queue.size() < minNodes)
		debug("explore: FAILED: reached %d nodes, expected at least %d", queue.size(), minNodes);
	return failures == 0 && queue.size() >= minNodes;
}

} // End of namespace JMP3
