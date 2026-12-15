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
 * Arthur, the AI in the biochip bowl, with his comments and hints
 * (FUN_0040a140 and around). A comment or hint is a sound id that the room's
 * Arthur script (room +0x14) offers while the player looks at something.
 */

#include "common/debug.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

enum {
	kGraphHint = 0x71,         // +1 lit
	kGraphComment = 0x73,      // +1 lit
	kGraphBowlChipLit = 0x23,  // +1 normal
	kGraphBowlArthurLit = 0x25,
	kGraphFace = 0x171,        // +1 lit; four 48x24 frames
	kSoundChime = 0x3f0,
	kFlagArthurBusy = 28,
	kFlagSilent = 43
};

static const Common::Rect kCommentButton(554, 364, 578, 388);
static const Common::Rect kHintButton(530, 364, 552, 386);
static const Common::Rect kArthurBowl(496, 388, 600, 460);

void JMP3Engine::updateArthur() {
	// FUN_0040a140
	const int16 oldComment = _comment, oldHint = _hint;
	_comment = _hint = 0;
	if (!flag(kFlagArthurBusy) || !voiceBusy()) {
		flag(kFlagArthurBusy) = 0;
		if (flag(kFlagArthur)) {
			if (const Room *room = currentRoom()) {
				const uint32 stream = _exe.u32(room->va + 0x14);
				runEntryBlocks(stream, -999);
				runEntryBlocks(stream, _node);
			}
		}
		// 0x445a88: no more hints in a world once its flag is set.
		for (uint32 p = 0x445a88; _exe.s16(p); p += 4)
			if (_exe.s16(p) == _worldId && flag(_exe.s16(p + 2)))
				_hint = 0;
		if (_arthurQueued)
			_comment = _arthurQueued;
		if (_arthurMode == 0 && _chime && !oldComment && _comment > 0)
			playFx(kSoundChime, 1000, 0, 0, true);
		if (_arthurMode == 1 && _arthurOnce && !flag(kFlagSilent) && !voiceBusy() && _comment) {
			_arthurOnce = false;
			playVoice(_comment);
			_arthurLast = _comment;
		}
	}
	if (_comment != oldComment || _hint != oldHint) {
		if (_comment != oldComment)
			debugC(1, kDebugGeneral, "arthur: comment %d", _comment);
		if (_hint != oldHint)
			debugC(1, kDebugGeneral, "arthur: hint %d", _hint);
		_dirty = true;
	}
}

void JMP3Engine::arthurLine(int16 id) {
	// FUN_0040a350
	if (_arthurMode == 2)
		_arthurQueued = id;
	else
		playVoice(id);
}

bool JMP3Engine::arthurPress(Common::Point p) {
	// FUN_0040a2a0, FUN_0040a270, FUN_0040a2e0
	if (_comment && kCommentButton.contains(p)) {
		updateArthur();
		const int16 id = _comment;
		playVoice(id);
		if (_arthurQueued == id)
			_arthurQueued = 0;
		_arthurLast = id;
		return true;
	}
	if (_hint && kHintButton.contains(p)) {
		updateArthur();
		playVoice(_hint);
		_arthurLast = _hint;
		return true;
	}
	if (kArthurBowl.contains(p)) {
		playVoice(_arthurLast);
		return true;
	}
	return false;
}


void JMP3Engine::updateFace(int ticks) {
	// FUN_00417550: the mouth opens while a voice plays, and the eyes blink.
	const int talk0 = _faceTalk, blink0 = _faceBlink;
	const bool busy = voiceBusy();
	if (busy != _faceBusy)
		_dirty = true; // the bowl is lit while he talks
	_faceBusy = busy;
	while (ticks-- > 0) {
		const uint32 now = ++_faceTick;
		uint32 timer = _faceTimer;
		if (timer && now >= timer) {
			timer = 0;
			if (_faceTalkStep) {
				_faceTalk += _faceTalkStep;
				if (_faceTalk == 1)
					timer = now + 3;
				else
					_faceTalkStep = 0;
			} else if (!_faceBlinkStep) {
				_faceBlink = _faceBlinkStep = 1;
				timer = now + 2;
			} else {
				_faceBlink += _faceBlinkStep;
				if (_faceBlink == 0) {
					_faceBlinkStep = 0;
				} else {
					if (_faceBlink == 2)
						_faceBlinkStep = -1;
					timer = now + 2;
				}
			}
		}
		if (!busy) {
			if (_faceTalk == 2 && !_faceBlinkStep) {
				_faceTalk = 1;
				_faceTalkStep = -1;
				timer = now + 3;
			}
		} else {
			if (_faceTalk == 0) {
				_faceTalk = _faceTalkStep = 1;
				timer = now + 3;
			}
			if (_faceTalk == 2 && !timer) {
				const bool fast = _ch[kChVoice].id == 0x6f4 || (_worldId == 0x17 && _roomId == 2 && _node == 0xc);
				timer = now + (fast ? _rnd.getRandomNumberRng(10, 30) : _rnd.getRandomNumberRng(90, 240));
			}
		}
		_faceTimer = timer;
	}
	if (_faceTalk != talk0 || _faceBlink != blink0)
		_dirty = true;
}

void JMP3Engine::drawArthur() {
	// FUN_00417d80 (bowl and face), FUN_00418fd0 (buttons)
	auto put = [this](int entry, int x, int y) {
		if (const Graphics::Surface *s = graphic(entry))
			_screen.copyRectToSurface(*s, x, y, Common::Rect(0, 0, MIN<int>(s->w, kScreenWidth - x), MIN<int>(s->h, kScreenHeight - y)));
	};
	const bool over = !_inWalk && kArthurBowl.contains(_mouse);
	const bool lit = over || _faceBusy;
	put((flag(kFlagArthur) ? kGraphBowlArthurLit : kGraphBowlChipLit) + (lit ? 0 : 1), kArthurBowl.left, kArthurBowl.top);
	if (flag(kFlagArthur) && (_faceBlink || _faceTalk)) {
		const int frame = _faceBlink ? _faceBlink + 1 : _faceTalk - 1;
		if (const Graphics::Surface *s = graphic(kGraphFace + (lit ? 1 : 0)))
			_screen.copyRectToSurface(*s, 512, 412, Common::Rect(0, 24 * frame, 48, 24 * frame + 24));
	}
	if (_comment)
		put(kGraphComment + (kCommentButton.contains(_mouse) ? 1 : 0), kCommentButton.left, kCommentButton.top);
	if (_hint)
		put(kGraphHint + (kHintButton.contains(_mouse) ? 1 : 0), kHintButton.left, kHintButton.top);
}

bool JMP3Engine::panoInView(int px, int py) {
	// FUN_00411d60
	if (_flat || _still || !_pano)
		return false;
	int x, y;
	updateCamera();
	return _view.panoToView(px, py, x, y) && x > 0 && x < kViewWidth && y + 4 > 0 && y + 4 < kViewHeight;
}

} // End of namespace JMP3
