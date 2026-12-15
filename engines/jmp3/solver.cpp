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

// Test helper: plays the game. "solve" searches for a row of clicks and item
// drops that reaches a goal, on the scripts alone (no pictures or movies), and
// then makes those clicks on the screen. Nothing here runs outside test scripts.

#include "common/algorithm.h"
#include "common/debug.h"
#include "common/hashmap.h"
#include "common/textconsole.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

struct JMP3Engine::SolverState {
	int world, room, node;
	float yaw, pitch;
	bool flat, still;
	int8 flags[kFlagCount];
	Common::Array<int16> items, biochips;
	Common::Array<Location> locations;
	uint32 destList, itemList;
	int destRoom;
	// how it was reached
	int parent = -1, hotspot = -1, item = -1, choice = -1;
	Common::Point point;
	bool talked = false;
};

void JMP3Engine::solverSave(SolverState &s) const {
	s.world = _worldId;
	s.room = _roomId;
	s.node = _node;
	s.yaw = _yaw;
	s.pitch = _pitch;
	s.flat = _flat;
	s.still = _still;
	memcpy(s.flags, _flags, sizeof(_flags));
	s.items = _items;
	s.biochips = _biochips;
	s.locations = _locations;
	s.destList = _destList;
	s.itemList = _itemList;
	s.destRoom = _destRoom;
}

void JMP3Engine::solverRestore(const SolverState &s) {
	_worldId = s.world;
	_roomId = s.room;
	_node = s.node;
	_yaw = s.yaw;
	_pitch = s.pitch;
	_flat = s.flat;
	_still = s.still;
	memcpy(_flags, s.flags, sizeof(_flags));
	_items = s.items;
	_biochips = s.biochips;
	_locations = s.locations;
	_destList = s.destList;
	_itemList = s.itemList;
	_destRoom = s.destRoom;
	_nodeScriptValid = false;
	if (const Room *r = currentRoom())
		_roomCode = r->code;
}

// The flags that node scripts of this world test.
void JMP3Engine::solverFlags(Common::Array<int16> &out) const {
	bool used[kFlagCount] = {}, noise[kFlagCount] = {}, set[kFlagCount] = {};
	auto use = [&](int16 v) { used[ABS<int>(v) & 0x7ff] = true; };
	auto list = [&](uint32 p) {
		for (int guard = 0; guard < 4096; guard++) {
			const uint16 op = (uint16)_exe.s16(p);
			p += 2;
			if (!op)
				break;
			const int n = (op >> 8) & 0xf, cmd = op & 0xff;
			const int16 a = n > 0 ? _exe.s16(p) : 0, b = n > 1 ? _exe.s16(p + 2) : 0;
			switch (cmd) {
			case 0x2e: case 0x2f: case 0x32: case 0x33: use(a); use(b); break;
			case 0x2d: case 0x30: case 0x31: case 0x34: case 0x35: case 0x42: case 0x5c: case 0x16: case 0x17: use(a); break;
			case 0x12: case 0x13: case 0x14: case 0x15: case 0x1b: case 0x1c: case 0x1d: case 0x18:
				if (a > 0 && a < kFlagCount)
					set[a] = true;
				break;
			case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80: case 0x83: case 0x82: case 0x21:
				if (a > 0 && a < kFlagCount)
					noise[a] = true;
				break;
			default:
				break;
			}
			p += 2 * n;
		}
		return p;
	};
	const World *w = _exe.findWorld(_worldId);
	for (uint ri = 0; w && ri < w->rooms.size(); ri++) {
		uint32 p = _exe.u32(w->rooms[ri].va + 4);
		for (int block = 0; p && block < 2048 && _exe.s16(p); block++) {
			const int16 c = _exe.s16(p);
			p += 2;
			if (c >= -30 && c < 0)
				p += 2 * -c;
			while (_exe.s16(p)) {
				use(_exe.s16(p));
				p = list(p + 2);
			}
			p += 2;
			while (_exe.s16(p)) {
				const int16 cond = _exe.s16(p);
				p += 2;
				if (cond != -1) {
					use(cond);
					bool more;
					do {
						more = _exe.s16(p + 2) >= 1000;
						p += 8;
					} while (more);
					p += 2;
				}
				p = list(p);
			}
			p += 2;
		}
	}
	static const int16 kIgnore[] = {1, 12, 13, 14, 24, 0x16, 0x17, 0x31, 0x32, 0x33, 40, 43, 46, 47, 1416};
	for (int16 f : kIgnore)
		used[f] = false;
	for (int i = 1; i < kFlagCount; i++)
		if (used[i] && !(noise[i] && !set[i]))
			out.push_back(i);
	// The disguise decides which conversations and hotspots apply.
	if (!used[0x2d] || (noise[0x2d] && !set[0x2d]))
		out.push_back(0x2d);
}

/** "flag N V", "at CODE NODE", "room CODE", "item N", "noitem N", "chip N" */
bool JMP3Engine::solverGoal(const Common::StringArray &a, uint first) {
	for (uint i = first; i < a.size(); i++) {
		if (a[i] == "flag" && i + 2 < a.size()) {
			if (flag(atoi(a[i + 1].c_str())) != (int8)atoi(a[i + 2].c_str()))
				return false;
			i += 2;
		} else if (a[i] == "at" && i + 2 < a.size()) {
			if (_roomCode != a[i + 1] || _node != atoi(a[i + 2].c_str()))
				return false;
			i += 2;
		} else if (a[i] == "room" && i + 1 < a.size()) {
			if (_roomCode != a[++i])
				return false;
		} else if (a[i] == "item" && i + 1 < a.size()) {
			if (Common::find(_items.begin(), _items.end(), (int16)atoi(a[++i].c_str())) == _items.end())
				return false;
		} else if (a[i] == "noitem" && i + 1 < a.size()) {
			if (Common::find(_items.begin(), _items.end(), (int16)atoi(a[++i].c_str())) != _items.end())
				return false;
		} else if (a[i] == "chip" && i + 1 < a.size()) {
			if (!flag(0x61 + atoi(a[++i].c_str())))
				return false;
		} else if (a[i] == "world" && i + 1 < a.size()) {
			if (_worldId != atoi(a[++i].c_str()))
				return false;
		} else if (a[i] == "walkable") {
		} else {
			warning("solve: what is \"%s\"?", a[i].c_str());
			return false;
		}
	}
	return true;
}

/** A point of hotspot <i> where a click reaches it; inside <in> when given. */
bool JMP3Engine::solverPoint(int i, const Common::Rect *in, int item, Common::Point &at) {
	const Hotspot &h = nodeScript().hotspots[i];
	for (Common::Rect r : h.rects) {
		if (r.right < r.left || r.bottom < r.top)
			continue;
		if (in) {
			r.left = MAX(r.left, in->left);
			r.top = MAX(r.top, in->top);
			r.right = MIN(r.right, in->right);
			r.bottom = MIN(r.bottom, in->bottom);
			if (r.right < r.left || r.bottom < r.top)
				continue;
		}
		static const int kSteps[9] = {50, 25, 75, 10, 90, 35, 65, 2, 98};
		for (int yi = 0; yi < 9; yi++) {
			for (int xi = 0; xi < 9; xi++) {
				const Common::Point p(r.left + (r.right - r.left) * kSteps[xi] / 100, r.top + (r.bottom - r.top) * kSteps[yi] / 100);
				if (item >= 0 || hotspotAt(p.x, p.y, true) == i) {
					at = p;
					return true;
				}
			}
		}
	}
	return false;
}

/** Turn so that the panorama point is in view; its place on the screen. */
bool JMP3Engine::solverFace(Common::Point pt, Common::Point &screen) {
	if (_flat) {
		screen = pt;
		return true;
	}
	if (_still) {
		screen = Common::Point(kViewX + pt.x, kViewY + pt.y);
		return true;
	}
	const int px = pt.x % kPanoWidth;
	float yaw = px * 360.0f / kPanoWidth - 180.0f, pitch = pt.y * 180.0f / kPanoHeight - 90.0f;
	for (int i = 0; i < 10; i++) {
		int cx, cy;
		_view.setCamera(yaw, pitch, _tiltX, _tiltZ, 0, 0);
		_view.viewToPano(kViewWidth / 2, kViewHeight / 2, cx, cy);
		int dx = px - cx % kPanoWidth;
		if (dx > kPanoWidth / 2)
			dx -= kPanoWidth;
		if (dx < -kPanoWidth / 2)
			dx += kPanoWidth;
		if (!dx && pt.y == cy)
			break;
		yaw += dx / 5.0f;
		pitch = CLIP(pitch + (pt.y - cy) / 5.0f, -89.0f, 89.0f);
	}
	look(yaw, CLIP(pitch, -80.0f, 60.0f));
	updateCamera();
	int vx, vy;
	if (_view.panoToView(px, pt.y, vx, vy) && vx >= 0 && vx < kViewWidth && vy >= 0 && vy < kViewHeight) {
		screen = Common::Point(kViewX + vx, kViewY + vy);
		return true;
	}
	return false;
}

/** Run hotspot <i>'s actions as a click at <at> or a drop of <item>. False if nothing may happen. */
bool JMP3Engine::solverMove(int i, Common::Point at, int item) {
	const Hotspot h = nodeScript().hotspots[i];
	_solveBad = false;
	_clickPano = at;
	if (!_flat && !_still) {
		_yaw = fmodf(at.x * 360.0f / kPanoWidth + 180.0f, 360.0f);
		_pitch = CLIP(at.y * 180.0f / kPanoHeight - 90.0f, -80.0f, 60.0f);
	}
	if (item >= 0) {
		for (uint k = 0; k < _items.size(); k++) {
			if (_items[k] != item)
				continue;
			if (item == 4 || item == 0x1e) {
				selectItem(_items[0]);
			} else {
				_items.remove_at(k);
				selectItem(_items.empty() ? -1 : _items[0]);
				_items.push_back(item);
			}
			break;
		}
	}
	runActions(h.actions);
	_pendingNewGame = false;
	if (!_solveBad)
		solverSettle();
	return !_solveBad;
}

/** What the game does by itself at the new place: idle hotspots, with the timer run out. */
void JMP3Engine::solverSettle() {
	_mouse = Common::Point(-1, -1);
	_inWalk = _inIdle = false;
	for (int i = 0; i < 6 && !_solveBad; i++) {
		const int world = _worldId, room = _roomId, node = _node;
		int8 was[kFlagCount];
		flag(13) = 0;
		memcpy(was, _flags, sizeof(was));
		runIdleHotspots();
		flag(13) = 0;
		if (world == _worldId && room == _roomId && node == _node && !memcmp(was, _flags, sizeof(was)))
			break;
	}
}

bool JMP3Engine::solve(const Common::StringArray &a) {
	// solve [talk] [items] [max N] [in CODE] [avoid CODE] goal...
	bool talk = false, useItems = false;
	uint limit = 30000, first = 1;
	Common::String only, avoid;
	for (; first < a.size(); first++) {
		if (a[first] == "talk")
			talk = true;
		else if (a[first] == "items")
			useItems = true;
		else if (a[first] == "max" && first + 1 < a.size())
			limit = atoi(a[++first].c_str());
		else if (a[first] == "in" && first + 1 < a.size())
			only = a[++first];
		else if (a[first] == "avoid" && first + 1 < a.size())
			avoid = a[++first];
		else
			break;
	}
	if (solverGoal(a, first)) {
		debug("solve: already there");
		return true;
	}
	Common::Array<int16> watch;
	solverFlags(watch);
	const bool wasFast = _fastVideo;
	const int wasLevel = gDebugLevel;
	const Common::RandomSource wasRnd = _rnd;
	_fastVideo = true;
	Common::Array<SolverState *> states;
	Common::HashMap<uint32, bool> seen;
	auto key = [&]() {
		uint32 k = _worldId * 1000003 + _roomId * 10007 + _node;
		for (int16 f : watch) {
			if (_flags[f])
				k = k * 16777619 + f * 257 + (byte)_flags[f];
			else
				k = k * 3 + 1;
		}
		for (int16 it : _items)
			k += it * 7919; // order does not matter
		k = k * 31 + _itemList; // the items the current spot accepts
		return k ^ (k >> 15);
	};
	_solveBad = false;
	solverSettle();
	SolverState *start = new SolverState();
	solverSave(*start);
	states.push_back(start);
	seen[key()] = true;
	int goal = -1;
	_solving = true;
	_solveTalk = talk;
	gDebugLevel = -1;
	const Common::Array<int> wasChoices = _convChoices;
	for (uint si = 0; si < states.size() && goal < 0 && states.size() < limit && !shouldQuit(); si++) {
		solverRestore(*states[si]);
		const Common::Array<Hotspot> spots = nodeScript().hotspots;
		struct Move {
			int hotspot, item;
			Common::Point at;
		};
		Common::Array<Move> moves;
		for (uint i = 0; i < spots.size(); i++) {
			const Hotspot &h = spots[i];
			if (h.cond == -1 || !testFlag(h.cond) || h.rects.empty())
				continue;
			Common::Point at;
			if (h.type >= -299 && h.type <= -200) {
				if (!useItems)
					continue;
				for (int16 item : _items) {
					bool takes = -200 - h.type == item;
					if (-200 - h.type == 99) {
						const int n = _itemList ? (_exe.s16(_itemList) >> 8) & 0xf : 0;
						for (int k = 1; k <= n; k++)
							takes |= _exe.s16(_itemList + 2 * k) == item;
					}
					if (takes && solverPoint(i, nullptr, item, at))
						moves.push_back(Move{(int)i, item, at});
				}
				continue;
			}
			bool blocked;
			effectiveType(h.type, &blocked);
			if (blocked)
				continue;
			bool parts = false;
			uint32 p = h.actions;
			for (int guard = 0; guard < 1024 && _exe.s16(p); guard++) {
				const uint16 op = (uint16)_exe.s16(p);
				const int n = (op >> 8) & 0xf;
				if ((op & 0xff) == 0x3c && n == 4) {
					parts = true;
					const Common::Rect r(0, 0);
					Common::Rect in = r;
					in.left = _exe.s16(p + 2);
					in.top = _exe.s16(p + 4);
					in.right = _exe.s16(p + 6);
					in.bottom = _exe.s16(p + 8);
					if (solverPoint(i, &in, -1, at))
						moves.push_back(Move{(int)i, -1, at});
				}
				p += 2 + 2 * n;
			}
			if (!parts && solverPoint(i, nullptr, -1, at))
				moves.push_back(Move{(int)i, -1, at});
		}
		for (const Move &m : moves) {
			solverRestore(*states[si]);
			_solveTalked = false;
			_convChoices.clear();
			if (!solverMove(m.hotspot, m.at, m.item))
				continue;
			if (((!only.empty() && _roomCode != only) || _roomCode == avoid || Common::String::format("%s:%d", _roomCode.c_str(), _node) == avoid) && !solverGoal(a, first))
				continue;
			const uint32 k = key();
			if (seen.contains(k) && !solverGoal(a, first))
				continue;
			seen[k] = true;
			SolverState *s = new SolverState();
			solverSave(*s);
			s->parent = si;
			s->hotspot = m.hotspot;
			s->item = m.item;
			s->point = m.at;
			s->talked = _solveTalked;
			states.push_back(s);
			if (solverGoal(a, first)) {
				goal = states.size() - 1;
				break;
			}
		}
	}
	gDebugLevel = wasLevel;
	_solving = false;
	solverRestore(*states[0]);
	_convChoices = wasChoices;
	_rnd = wasRnd;
	debug("solve: %u states, %s", states.size(), goal < 0 ? "no way found" : "found");
	bool ok = goal >= 0;
	Common::Array<int> path;
	for (int i = goal; i > 0; i = states[i]->parent)
		path.insert_at(0, i);
	if (!ok) {
		// Where it got to, for the log.
		Common::HashMap<Common::String, int> places;
		for (SolverState *s : states) {
			const Room *r = _exe.findRoom(s->world, s->room);
			places[Common::String::format("%s %d", r ? r->code.c_str() : "?", s->node)]++;
		}
		Common::String list;
		for (auto &p : places)
			list += Common::String::format(" %s(%d)", p._key.c_str(), p._value);
		debug("solve: reached%s", list.c_str());
	}
	// Now for real.
	for (uint i = 0; i < path.size() && ok && !shouldQuit(); i++) {
		const SolverState &s = *states[path[i]];
		const Common::String from = Common::String::format("%s %d", _roomCode.c_str(), _node);
		Common::Point screen;
		bool hit = solverFace(s.point, screen);
		if (hit) {
			int px = screen.x, py = screen.y;
			if (_still) {
				px -= kViewX;
				py -= kViewY;
			} else if (!_flat) {
				viewToPano(screen.x - kViewX, screen.y - kViewY, px, py);
			}
			hit = s.item >= 0 ? dropTarget(screen, s.item) == s.hotspot : hotspotAt(px, py, true) == s.hotspot;
		}
		if (!hit)
			hit = hotspotScreenCentre(s.hotspot, screen);
		_mouse = screen;
		const bool done = hit && (s.item >= 0 ? useItem(screen, s.item) : clickView(screen));
		solverSettle();
		const Room *want = _exe.findRoom(s.world, s.room);
		debug("solve: %s spot %d%s at %d,%d -> %s %d", from.c_str(), s.hotspot, s.item >= 0 ? Common::String::format(" item %d", s.item).c_str() : "",
		      screen.x, screen.y, _roomCode.c_str(), _node);
		if (!done) {
			debug("FAILED: solve: the click missed (point %d,%d)", s.point.x, s.point.y);
			ok = false;
		} else if (_worldId != s.world || _roomId != s.room || _node != s.node) {
			debug("FAILED: solve: expected %s %d", want ? want->code.c_str() : "?", s.node);
			ok = false;
		}
		for (int16 f : watch)
			if (ok && flag(f) != s.flags[f])
				debug("solve: flag %d is %d, expected %d", f, flag(f), s.flags[f]);
		if (_dirty)
			redraw();
	}
	if (ok && !solverGoal(a, first)) {
		debug("FAILED: solve: goal not reached");
		ok = false;
	}
	for (SolverState *s : states)
		delete s;
	_fastVideo = wasFast;
	return ok;
}

/** List the flags that changed since the last call. */
void JMP3Engine::solverDiff() {
	Common::String s;
	if (_solverLast.size() != kFlagCount) {
		_solverLast.resize(kFlagCount);
		memset(&_solverLast[0], 0, kFlagCount);
	}
	for (int i = 1; i < kFlagCount; i++)
		if (_solverLast[i] != _flags[i])
			s += Common::String::format(" %d:%d>%d", i, _solverLast[i], _flags[i]);
	memcpy(&_solverLast[0], _flags, kFlagCount);
	debug("flags:%s", s.c_str());
}

} // End of namespace JMP3
