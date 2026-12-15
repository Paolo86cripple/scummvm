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

/*
 * Conversations (op 0x60, FUN_0040d810 and the functions after it).
 *
 * Each room struct points at +0x10 to 28-byte records:
 *   {u16 id; char name[10]; u32 clips; u32 lines; u32 entries; u32 other}
 * The NPC's movie is data/<room>/<room><name>.mov; Gage's lines are segments
 * of <room><name>.aif (or a sound-table file, see Lines below).
 *
 * clips:   {id, startFrame, endFrame} until 0. A record may be followed by
 *          markers: {-1, start, end} more segments to play after it;
 *          {-2, frame, item} the NPC hands over an item; {-3, from, to} a
 *          click in that frame range cuts the clip short; {-4, frame, x}.
 * lines:   12 bytes {id, start, end, 0, u32 label} in 1/15 s units. A first
 *          record {-1, soundId} or {-2, 0, 0, 0, name} names the audio file;
 *          a record {-3, item} after a line makes it a "give item" line.
 * entries: {cond; header; codes...; clips...; actions; topics} until 0. The
 *          header's low byte is the first character code, header >> 12 the
 *          number of codes, (header >> 8) & 0xf the number of words from the
 *          header to the actions. A code of 99 matches any character. A cond
 *          of -1 means: run the actions that follow at once.
 * topics:  count, then per topic {id, items until cond 0}; an item is
 *          {cond, line, reply, next, actions}. next < 0 ends the talk; next
 *          > 0 is a sub-topic that opens under the item once it was asked.
 *          reply -1 restarts the conversation from the entries.
 */

#include "audio/audiostream.h"
#include "audio/decoders/aiff.h"
#include "common/config-manager.h"
#include "common/debug.h"
#include "common/events.h"
#include "common/file.h"
#include "common/fs.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "graphics/font.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

enum {
	kRefuseSame = 0x58e,
	kRefuseOther = 0x58d,
	kFlagClipCut = 15,
	kGraphMenuPanel = 0x67,
	kMenuX = 456, kMenuY = 80, kMenuRow = 13
};

static const Common::Rect kMenuPanel(448, 72, 448 + 183, 72 + 269);

uint32 JMP3Engine::findConversation(int id) const {
	const Room *room = currentRoom();
	if (!room)
		return 0;
	uint32 t = _exe.u32(room->va + 0x10);
	for (int i = 0; t && i < 64 && _exe.s16(t); i++, t += 28)
		if (_exe.s16(t) == id)
			return t;
	return 0;
}

Common::String JMP3Engine::convName(uint32 rec) const {
	Common::String s;
	for (int i = 0; i < 10; i++) {
		char c = (char)(_exe.s16(rec + 2 + (i & ~1)) >> ((i & 1) * 8));
		if (!c)
			break;
		s += c;
	}
	return s;
}

Common::String JMP3Engine::exeString(uint32 va) const {
	Common::String s;
	for (int i = 0; va && i < 256; i++) {
		char c = (char)(_exe.s16(va + (i & ~1)) >> ((i & 1) * 8));
		if (!c)
			break;
		s += c;
	}
	return s;
}

/** FUN_0040dd60: the markers of a clip while its movie plays. */
struct JMP3Engine::ClipMarkers : public JMP3Engine::MovieHook {
	JMP3Engine *vm;
	uint32 markers;
	int offset, item;
	bool cut;
	bool isValid() const override { return true; }
	bool operator()(int at) const override { return const_cast<ClipMarkers *>(this)->frame(at); }
	bool frame(int at) {
		bool end = false;
		at += offset;
		for (uint32 m = markers; vm->_exe.s16(m) < 0; m += 6) {
			const int a = vm->_exe.s16(m + 2), b = vm->_exe.s16(m + 4);
			switch (vm->_exe.s16(m)) {
			case -4:
				if (at >= a - 2 && at <= a + 2)
					vm->convFlash(at == a ? b : -1);
				break;
			case -3:
				if (at >= a && at <= b && vm->_clicked) {
					debug("conversation: clip cut at frame %d", at);
					end = cut = true;
				}
				break;
			case -2:
				if (item >= 0 && at >= a) {
					vm->selectItem(item);
					vm->drawBars();
					item = -1;
				}
				break;
			default:
				break;
			}
		}
		vm->_clicked = false;
		return end;
	}
};

void JMP3Engine::convFlash(int color) {
	// FUN_00413f20: the whole screen in a 12-bit colour, or the bars again.
	if (color >= 0) {
		_screen.fillRect(Common::Rect(_screen.w, _screen.h),
		                 _format.RGBToColor(((color >> 8) & 15) * 17, ((color >> 4) & 15) * 17, (color & 15) * 17));
		_barsLost = true;
	} else if (_barsLost) {
		_barsLost = false;
		redraw();
	}
}

bool JMP3Engine::playConvClip(uint32 rec, int16 clipId) {
	// FUN_0040dc00
	uint32 p = _exe.u32(rec + 12);
	for (; p && _exe.s16(p) && _exe.s16(p) != clipId; p += 6) {
	}
	flag(kFlagClipCut) = 0;
	if (!p || !clipId || _exe.s16(p) != clipId) {
		debugC(1, kDebugGeneral, "conversation: no clip %d", clipId);
		return false;
	}
	const Common::String movie = Common::String::format("%s%s.mov", _roomCode.c_str(), _convName.c_str());
	debug("conversation: clip %d", clipId);
	stopVoice();
	uint32 m = p + 6;
	while (_exe.s16(m) == -1)
		m += 6;
	ClipMarkers hook;
	hook.vm = this;
	hook.markers = m;
	hook.item = -1;
	hook.cut = false;
	bool hooked = false;
	const int16 kind = _exe.s16(m);
	if (kind == -2) {
		const int16 item = _exe.s16(m + 4);
		if (!flag(kFlagItemBase + item)) {
			addItem(item + 1000);
			hook.item = item;
			hooked = true;
		}
	} else if (m == p + 6) {
		hooked = kind == -3 || kind == -4;
	}
	// The frames of joined pieces count on from the start of the first one.
	const bool joined = m != p + 6;
	int before = 0;
	for (uint32 s = p; s < m && !hook.cut && !shouldQuit(); s += 6) {
		const int from = _exe.s16(s + 2), to = _exe.s16(s + 4);
		hook.offset = joined ? _exe.s16(p + 2) + before - from : 0;
		before += to - from + 1;
		_clicked = false;
		if (hooked && !_fastVideo)
			_movieHook = &hook;
		playMovie(movie, from, to);
		if (_movieSkipped)
			break;
	}
	if (hook.item >= 0)
		selectItem(hook.item);
	if (hook.cut)
		flag(kFlagClipCut) = 1;
	else
		flag(clipId) = 1;
	_barsLost = false;
	_dirty = true;
	return true;
}

void JMP3Engine::playConvClipOr(int16 a, int16 b) {
	// FUN_0040de40: a, or b once a has been seen; 0 means the op 0x62 default.
	if (!a)
		a = _convDefaultA;
	if (!b)
		b = _convDefaultB;
	playConvClip(_convRec, flag(a) ? b : a);
}

void JMP3Engine::sayLine(int16 lineId) {
	// FUN_0040df10 / FUN_0040df90
	uint32 lines = _exe.u32(_convRec + 16);
	int16 soundId = 0;
	Common::String name = _convName;
	if (_exe.s16(lines) == -1)
		soundId = _exe.s16(lines + 2);
	else if (_exe.s16(lines) == -2)
		name = exeString(_exe.u32(lines + 8));
	uint32 p = lines;
	for (; _exe.s16(p) && _exe.s16(p) != lineId; p += 12) {
	}
	if (!_exe.s16(p))
		return;
	debug("conversation: Gage says %d \"%s\"", lineId, exeString(_exe.u32(p + 8)).c_str());
	if (_exe.s16(p + 12) == -3)
		removeItem(_exe.s16(p + 14));
	int16 start = _exe.s16(p + 2), end = _exe.s16(p + 4);
	flag(lineId) = 1;
	if (!end || _fastVideo)
		return;

	Audio::SeekableAudioStream *s = nullptr;
	if (soundId) {
		s = openSound(soundId);
	} else {
		const Common::FSNode root(ConfMan.getPath("path"));
		Common::String file = _roomCode + name + ".aif";
		Common::File *f = new Common::File();
		Common::FSNode n = root.getChild("data").getChild(_roomCode).getChild(file);
		if ((n.exists() && f->open(n)) || f->open(Common::Path(file)))
			s = dynamic_cast<Audio::SeekableAudioStream *>(Audio::makeAIFFStream(f, DisposeAfterUse::YES));
		else
			delete f;
	}
	if (!s) {
		warning("conversation: no audio for line %d", lineId);
		return;
	}
	Audio::AudioStream *seg = new Audio::SubSeekableAudioStream(s, Audio::Timestamp(0, start, 15), Audio::Timestamp(0, end, 15));
	startStream(kChVoice, -1, seg, 1000, 0, 0);
	_skipVideo = false;
	while (!shouldQuit() && !_skipVideo && _mixer->isSoundHandleActive(_ch[kChVoice].handle)) {
		updateCursor();
		pumpFrame();
	}
	stopVoice();
}

uint32 JMP3Engine::findTopic(int16 topic) const {
	// FUN_0040e150: the topics follow the entry's actions.
	uint32 p = _convTopics;
	int16 count = _exe.s16(p);
	p += 2;
	for (int t = 0; t < count; t++) {
		if (_exe.s16(p) == topic)
			return p + 2;
		p += 2;
		while (_exe.s16(p)) {
			p = _exe.skipActions(p + 8);
		}
		p += 2;
	}
	return 0;
}

void JMP3Engine::buildMenu(int16 topic, int indent, Common::Array<MenuOption> &out) {
	// FUN_0040e010
	uint32 lines = _exe.u32(_convRec + 16);
	for (uint32 item = findTopic(topic); item && _exe.s16(item) && out.size() < 40; item = _exe.skipActions(item + 8)) {
		if (!testFlag(_exe.s16(item)))
			continue;
		int16 lineId = _exe.s16(item + 2);
		uint32 lp = lines;
		for (; _exe.s16(lp) && _exe.s16(lp) != lineId; lp += 12) {
		}
		if (!_exe.s16(lp))
			continue;
		if (_exe.s16(lp + 12) == -3 && !flag(kFlagItemBase + _exe.s16(lp + 14)))
			continue;
		MenuOption o;
		o.item = item;
		o.indent = indent;
		o.asked = flag(lineId) != 0;
		o.labelVa = _exe.u32(lp + 8);
		const byte first = o.labelVa ? (byte)_exe.s16(o.labelVa) : 0;
		if (first >= 1 && first <= 4)
			o.special = first;
		Common::String label = exeString(o.labelVa);
		for (uint i = 0; i < label.size(); i++)
			if ((byte)label[i] >= 32)
				o.label += label[i];
		if (o.label.empty() || o.special)
			o.label = Common::String::format("(line %d)", lineId);
		out.push_back(o);
		int16 next = _exe.s16(item + 6);
		if (o.asked && next > 0 && indent < 4)
			buildMenu(next, indent + 1, out);
	}
}

void JMP3Engine::layoutMenu() {
	// FUN_0040e010: an empty row follows each main question and its follow-ups.
	int row = 0;
	_menuItems = _menuDisguise = false;
	for (uint i = 0; i < _menu->size(); i++) {
		MenuOption &o = (*_menu)[i];
		if (i && !o.indent)
			row++;
		o.row = row++;
		_menuItems = _menuItems || o.special == 1;
		_menuDisguise = _menuDisguise || o.special == 2;
	}
}

int JMP3Engine::menuRowAt(Common::Point p) const {
	// FUN_004089f0; the option under the mouse
	if (!_menu || p.x <= kMenuPanel.left || p.x >= kMenuPanel.right || p.y <= kMenuPanel.top || p.y >= kMenuPanel.bottom || p.y < kMenuY + 4)
		return -1;
	const int row = (p.y - kMenuY - 4) / kMenuRow;
	for (uint i = 0; i < _menu->size(); i++)
		if ((*_menu)[i].row == row)
			return (*_menu)[i].special ? -1 : (int)i;
	return -1;
}

uint32 JMP3Engine::menuTarget() {
	// FUN_004130f0: while the menu is open, the biochip of somebody in the view
	// can be taken: {3, disguise, left, top, right, bottom} in the panorama.
	const Common::Rect view(kViewX, kViewY, kViewX + kViewWidth, kViewY + kViewHeight);
	if (!_menu || !view.contains(_mouse) || !_pano)
		return 0;
	for (const MenuOption &o : *_menu) {
		if (o.special != 3)
			continue;
		const int disguise = (_exe.s16(o.labelVa) >> 8) & 0xff;
		const Common::Point p = mouseNodePoint();
		const Common::Rect r(_exe.s16(o.labelVa + 2), _exe.s16(o.labelVa + 4), _exe.s16(o.labelVa + 6), _exe.s16(o.labelVa + 8));
		if (Common::find(_biochips.begin(), _biochips.end(), (int16)disguise) == _biochips.end() && r.contains(p))
			return o.labelVa;
	}
	return 0;
}

void JMP3Engine::drawMenu() {
	// FUN_00408a60
	if (const Graphics::Surface *panel = graphic(kGraphMenuPanel)) {
		Common::Rect from(431, 200, 614, 469);
		from.clip(Common::Rect(panel->w, panel->h));
		if (!from.isEmpty())
			_screen.copyRectToSurfaceWithKey(*panel, kMenuPanel.left, kMenuPanel.top, from, _format.RGBToColor(255, 255, 255));
	}
	const int hover = menuRowAt(_mouse);
	for (uint i = 0; i < _menu->size(); i++) {
		const MenuOption &o = (*_menu)[i];
		if (o.special)
			continue;
		outlinedText(o.label, kMenuX + 10 * o.indent, kMenuY + kMenuRow * o.row,
		             (int)i == hover ? _format.RGBToColor(255, 255, 255) : _format.RGBToColor(255, 136, 136), o.asked);
	}
}

/** Test scripts: the option that the next word of "say" names, or -1. */
int JMP3Engine::scriptChoice(const Common::Array<MenuOption> &menu) {
	while (!_convWords.empty()) {
		Common::String word = _convWords.remove_at(0);
		for (uint i = 0; i < word.size(); i++)
			if (word[i] == '_')
				word.setChar(' ', i);
		word.toLowercase();
		const bool item = word.hasPrefix("item"), suit = word.hasPrefix("suit"), take = word.hasPrefix("take");
		const int n = item || suit || take ? atoi(word.c_str() + 4) : 0;
		for (uint i = 0; i < menu.size(); i++) {
			const MenuOption &o = menu[i];
			if (item && o.special == 1 && Common::find(_items.begin(), _items.end(), (int16)n) != _items.end()) {
				for (uint32 p = o.labelVa + 1;; p++) {
					const int code = _exe.s16(p) & 0xff;
					if (code == 0 && p != o.labelVa + 1)
						break;
					if (code == n) {
						_usedItem = n;
						return i;
					}
				}
			} else if (suit && o.special == 2) {
				flag(kFlagDisguise) = (int8)n;
				return i;
			} else if (take && o.special == 3) {
				const int16 disguise = (_exe.s16(o.labelVa) >> 8) & 0xff;
				if (disguise == n) {
					_biochips.push_back(disguise);
					flag(disguise + 0x61) = 1;
					word.clear();
					break;
				}
			} else if (!o.special) {
				Common::String label = o.label;
				label.toLowercase();
				if (label.contains(word))
					return i;
			}
		}
		if (!word.empty()) {
			debug("FAILED: say: no option \"%s\"", word.c_str());
			_convWords.clear();
		}
	}
	return -1;
}

int JMP3Engine::chooseFromMenu(Common::Array<MenuOption> &menu) {
	// FUN_004130f0: wait for the player to pick a line.
	if (menu.empty())
		return -1;
	_menu = &menu;
	layoutMenu();
	for (uint i = 0; i < menu.size(); i++)
		debug("conversation: option %d%s \"%s\"%s%s", i + 1, Common::String::format("%*s", menu[i].indent * 2, "").c_str(),
		      menu[i].label.c_str(), menu[i].asked ? " (asked)" : "",
		      menu[i].special == 1 ? " [item]" : menu[i].special == 2 ? " [disguise]" : menu[i].special == 3 ? " [capture]" : "");
	if (_scriptMode && !_testPlayer) {
		if (!_menuShot.empty()) {
			redraw();
			saveShot(_menuShot);
			_menuShot.clear();
		}
		_menu = nullptr;
		int pick = (int)menu.size() - 1;
		while (pick > 0 && menu[pick].special)
			pick--;
		for (uint i = 0; _fastVideo && i < menu.size(); i++) {
			if (!menu[i].asked && menu[i].special < 1) {
				pick = i;
				break;
			}
		}
		if (!_convWords.empty() && !_solving) {
			const int want = scriptChoice(menu);
			if (want >= 0)
				pick = want;
		} else if (!_convChoices.empty()) {
			const int want = _convChoices.remove_at(0) - 1;
			if (want < 0 || want >= (int)menu.size())
				warning("conversation: no option %d", want + 1);
			else
				pick = want;
		}
		debug("conversation: choose %d", pick + 1);
		return pick;
	}

	const bool wasInWalk = _inWalk;
	_inWalk = true;
	int pick = -1;
	_usedItem = -1;
	_hasPendingUse = _menuPicked = false;
	waitButtonUp();
	_menuClick = false;
	_menuKey = 0;
	_dirty = true;
	while (pick < 0 && !shouldQuit()) {
		updateCursor();
		pumpFrame();
		if (_hasPendingUse) {
			_hasPendingUse = false;
			_usedItem = -1;
			useItem(_pendingUse, _pendingUseItem);
			for (uint i = 0; i < menu.size() && pick < 0 && _usedItem >= 0; i++) {
				if (menu[i].special != 1)
					continue;
				// The item codes end with a 0, but the first may be item 0.
				for (uint32 p = menu[i].labelVa + 1;; p++) {
					const int code = _exe.s16(p) & 0xff;
					if (code == 0 && p != menu[i].labelVa + 1)
						break;
					if (code == _usedItem) {
						pick = i;
						break;
					}
				}
			}
		}
		if (_menuPicked) {
			_menuPicked = false;
			for (uint i = 0; i < menu.size() && pick < 0; i++)
				if (menu[i].special == 2)
					pick = i;
		}
		if (_menuClick) {
			_menuClick = false;
			if (const uint32 label = menuTarget()) {
				const int16 disguise = (_exe.s16(label) >> 8) & 0xff;
				playFx(0x41e);
				_biochips.push_back(disguise);
				flag(disguise + 0x61) = 1;
				debug("inventory: biochip %d", disguise);
				flashDisguise(disguise);
			} else {
				pick = menuRowAt(_mouse);
			}
		}
		if (_menuKey) {
			// Not in the original: the number keys
			int n = 0;
			for (uint i = 0; i < menu.size() && pick < 0; i++)
				if (!menu[i].special && ++n == _menuKey)
					pick = i;
			_menuKey = 0;
		}
	}
	_menu = nullptr;
	_menuItems = _menuDisguise = false;
	_drawerOpen = _disguiseOpen = false;
	_itemPress = _itemDrag = false;
	_inWalk = wasInWalk;
	setCursor(0);
	redraw();
	return pick;
}

bool JMP3Engine::runMenu() {
	// FUN_0040de80: returns true when a reply of -1 asks for a restart.
	for (int guard = 0; guard < 100 && !shouldQuit(); guard++) {
		Common::Array<MenuOption> menu;
		debugC(2, kDebugGeneral, "conversation: topic %d at %08x", _convTopic, findTopic(_convTopic));
		buildMenu(_convTopic, 0, menu);
		const int pick = chooseFromMenu(menu);
		if (pick < 0)
			return false;
		uint32 item = menu[pick].item;
		_dirty = false;
		sayLine(_exe.s16(item + 2));
		int16 reply = _exe.s16(item + 4);
		if (reply > 0)
			playConvClip(_convRec, reply);
		runActions(item + 8);
		if (_exe.s16(item + 6) < 0)
			return reply == -1;
	}
	return false;
}

void JMP3Engine::runConversation(int id) {
	// FUN_0040d810
	if (_solving) {
		if (!_solveTalk) {
			_solveBad = true;
			return;
		}
		_solveTalked = true;
	}
	const bool wasInWalk = _inWalk;
	_inWalk = true;
	_leftDown = false;
	_convTopic = 1;
	redraw();
	for (int restart = 0; restart < 20 && !shouldQuit(); restart++) {
		_convRec = findConversation(id);
		if (!_convRec)
			break;
		_convName = convName(_convRec);
		_convEnd = false;
		bool again = false, matched = false;
		uint32 p = _exe.u32(_convRec + 20);
		const int who = flag(kFlagDisguise);
		while (p && _exe.s16(p) && !matched) {
			uint16 cond = (uint16)_exe.s16(p);
			p += 2;
			if (cond == 0xffff) {
				runActions(p);
				p = _exe.skipActions(p);
				if (_convEnd)
					break;
				continue;
			}
			uint16 h = (uint16)_exe.s16(p);
			int count = h >> 12, words = (h >> 8) & 0xf;
			bool hit = false;
			if (testFlag((int16)cond))
				for (int i = 0; i < count && !hit; i++) {
					int code = _exe.s16(p + 2 * i) & 0xff;
					hit = code == 99 || code == who;
				}
			if (!hit) {
				// FUN_0040db90: skip this entry's actions and topics.
				p = _exe.skipActions(p + 2 * words);
				int16 topics = _exe.s16(p);
				p += 2;
				for (int t = 0; t < topics; t++) {
					p += 2;
					while (_exe.s16(p))
						p = _exe.skipActions(p + 8);
					p += 2;
				}
				continue;
			}
			matched = true;
			debug("conversation %d (%s): entry for character %d", id, _convName.c_str(), who);
			uint32 clips = p + 2 * count;
			int16 a = _exe.s16(clips), b = _exe.s16(clips + 2);
			int16 c = count >= 2 ? _exe.s16(clips + 4) : 0;
			bool talk = true;
			if (c < 1) {
				playConvClipOr(a, b);
			} else if (!flag(a)) {
				playConvClipOr(a, b);
				flag(a) = (int8)(who + 1);
			} else if (flag(a) - who == 1) {
				playConvClip(_convRec, b);
			} else {
				// Met before as someone else.
				playConvClip(_convRec, c);
				talk = false;
			}
			if (talk) {
				p += 2 * words;
				runActions(p);
				p = _exe.skipActions(p);
				_convTopics = p;
				debugC(2, kDebugGeneral, "conversation: %d topics at %08x", _exe.s16(p), p);
				if (_exe.s16(p))
					again = runMenu();
			}
		}
		if (!matched) {
			debug("conversation %d: no entry for character %d", id, who);
			if (id % 100 == who) {
				playVoice(kRefuseSame);
			} else if (who) {
				// As somebody else, Gage shakes his head.
				smoothTurn(_pitch, _yaw - 15, 8);
				smoothTurn(_pitch, _yaw + 30, 16);
				smoothTurn(_pitch, _yaw - 30, 16);
				smoothTurn(_pitch, _yaw + 15, 8);
			} else {
				playVoice(kRefuseOther);
			}
		}
		if (!again)
			break;
		_convTopic = 1;
	}
	_inWalk = wasInWalk;
	_dirty = true;
}

} // End of namespace JMP3
