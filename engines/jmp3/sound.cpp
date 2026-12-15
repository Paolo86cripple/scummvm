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

#include "audio/audiostream.h"
#include "audio/decoders/aiff.h"
#include "common/config-manager.h"
#include "common/debug.h"
#include "common/file.h"
#include "common/fs.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

Audio::SeekableAudioStream *JMP3Engine::openSound(int16 id) {
	Common::String name = _exe.soundName(id);
	if (name.empty()) {
		debugC(1, kDebugGeneral, "sound %d: not in the sound table", id);
		return nullptr;
	}
	// Names such as G_S01 exist in several zones, so look in this zone's folder first.
	const Common::FSNode root(ConfMan.getPath("path"));
	Common::String file = name + ".aif";
	Common::FSNode candidates[] = {
		root.getChild("data").getChild(Common::String(_roomCode.empty() ? 'A' : _roomCode[0]) + "_sounds").getChild(file),
		root.getChild("J3data").getChild(file),
	};
	Common::File *f = new Common::File();
	bool ok = false;
	for (const Common::FSNode &n : candidates)
		if (n.exists() && f->open(n)) {
			ok = true;
			break;
		}
	if (!ok)
		ok = f->open(Common::Path(file));
	if (!ok) {
		delete f;
		warning("Sound %d (%s) not found", id, name.c_str());
		return nullptr;
	}
	Audio::RewindableAudioStream *s = Audio::makeAIFFStream(f, DisposeAfterUse::YES);
	Audio::SeekableAudioStream *seek = dynamic_cast<Audio::SeekableAudioStream *>(s);
	if (!seek) {
		delete s;
		warning("Sound %d (%s) is not a seekable AIFF", id, name.c_str());
	}
	return seek;
}

/*
 * Legacy.exe mixes seven channels (0xf4 bytes each at 0x4e2b10): 0-3 are the
 * looping ambience, in the pairs 0/2 and 1/3 so that a new sound can fade in
 * while the old one fades out; 4 is the intermittent ambience; 5 is the voice
 * (FUN_004168c0); 6 is everything else (FUN_004169a0). Levels run 0-1000.
 */

void JMP3Engine::startChannel(int ch, int16 id, float vol, float dir, float depth, bool loop, int start, int end) {
	// FUN_00416c90; start and end are in 1/15 s, 0 = the whole sound.
	stopChannel(ch);
	Audio::SeekableAudioStream *s = openSound(id);
	if (!s)
		return;
	debugC(1, kDebugGeneral, "sound: channel %d plays %d (%s) volume %d direction %d depth %d", ch, id,
	       _exe.soundName(id).c_str(), (int)vol, (int)dir, (int)depth);
	Audio::AudioStream *out = s;
	if (end > start)
		out = new Audio::SubSeekableAudioStream(s, Audio::Timestamp(0, start, 15), Audio::Timestamp(0, end, 15));
	else if (loop)
		out = Audio::makeLoopingAudioStream(s, 0);
	startStream(ch, id, out, vol, dir, depth);
}

void JMP3Engine::startStream(int ch, int16 id, Audio::AudioStream *out, float vol, float dir, float depth) {
	stopChannel(ch);
	Channel &c = _ch[ch];
	c.id = id;
	c.vol = vol;
	c.dir = dir;
	c.depth = depth;
	Audio::Mixer::SoundType type = ch == kChVoice ? Audio::Mixer::kSpeechSoundType
	                             : ch == kChFx ? Audio::Mixer::kSFXSoundType : Audio::Mixer::kMusicSoundType;
	_mixer->playStream(type, &c.handle, out, -1, 0);
	applyChannel(ch);
}

void JMP3Engine::stopChannel(int ch, int ticks) {
	// FUN_00416ff0 / FUN_004170f0
	Channel &c = _ch[ch];
	if (ticks > 0 && c.id) {
		fadeChannel(ch, 0, -1, 0, ticks);
		return;
	}
	_mixer->stopHandle(c.handle);
	c = Channel();
}

void JMP3Engine::fadeChannel(int ch, float vol, float dir, float depth, int ticks) {
	// FUN_00417020; dir < 0 keeps the direction. The direction turns the short way.
	Channel &c = _ch[ch];
	if (!c.id)
		return;
	c.volFrom = c.vol;
	c.volTo = vol;
	c.depthFrom = c.depthTo = c.depth;
	c.dirFrom = c.dirTo = c.dir;
	if (dir >= 0) {
		c.depthTo = depth;
		c.dirFrom = c.dir - 360;
		while (fabsf(dir - c.dirFrom) > 180)
			c.dirFrom += 360;
		c.dirTo = dir;
	}
	c.step = 0;
	c.steps = MAX(ticks, 0);
	c.fading = true;
	c.ending = vol == 0;
	if (!c.steps)
		updateChannels(0);
}

void JMP3Engine::updateChannels(int ticks) {
	// FUN_00417490, plus FUN_00416b00 freeing the channels that ran out.
	for (int i = 0; i < kChannels; i++) {
		Channel &c = _ch[i];
		if (!c.id)
			continue;
		if (!_mixer->isSoundHandleActive(c.handle)) {
			c = Channel();
			continue;
		}
		if (!c.fading)
			continue;
		c.step = MIN(c.step + ticks, c.steps);
		const float t = c.steps ? (float)c.step / c.steps : 1.0f;
		c.vol = c.volFrom + (c.volTo - c.volFrom) * t;
		c.depth = c.depthFrom + (c.depthTo - c.depthFrom) * t;
		c.dir = c.dirFrom + (c.dirTo - c.dirFrom) * t;
		if (c.step >= c.steps) {
			c.fading = false;
			if (c.ending) {
				_mixer->stopHandle(c.handle);
				c = Channel();
				continue;
			}
		}
		applyChannel(i);
	}
}

void JMP3Engine::applyChannel(int ch) {
	// FUN_00417840: left and right levels from the direction of the sound, by
	// the table at 0x456e28; depth 0 plays it flat.
	static const int kTable[5][3] = {{-180, 50, 50}, {-90, 100, 0}, {0, 100, 100}, {90, 0, 100}, {180, 50, 50}};
	Channel &c = _ch[ch];
	if (!c.id)
		return;
	float left = 100, right = 100;
	if (c.depth > 0) {
		float d = fmodf(c.dir - _yaw, 360.0f);
		if (d > 180.0f)
			d -= 360.0f;
		if (d < -180.0f)
			d += 360.0f;
		for (int i = 0; i < 4; i++) {
			if (d < kTable[i][0] || d > kTable[i + 1][0])
				continue;
			const float t = (d - kTable[i][0]) / (kTable[i + 1][0] - kTable[i][0]);
			left = kTable[i][1] + t * (kTable[i + 1][1] - kTable[i][1]);
			right = kTable[i][2] + t * (kTable[i + 1][2] - kTable[i][2]);
			break;
		}
		const float flat = (100 - MIN(c.depth, 100.0f)) / 100;
		left += (100 - left) * flat;
		right += (100 - right) * flat;
	}
	const float top = MAX(left, right);
	const int vol = (int)(c.vol / 1000 * top / 100 * Audio::Mixer::kMaxChannelVolume);
	int balance = 0;
	if (top > 0 && left != right)
		balance = left > right ? -(int)(127 * (1 - right / left)) : (int)(127 * (1 - left / right));
	_mixer->setChannelVolume(c.handle, (byte)CLIP<int>(vol, 0, Audio::Mixer::kMaxChannelVolume));
	_mixer->setChannelBalance(c.handle, (int8)balance);
}

bool JMP3Engine::voiceBusy() const {
	// FUN_00416990
	return _mixer->isSoundHandleActive(_ch[kChVoice].handle) || _movieVoice;
}

void JMP3Engine::playVoice(int16 id) {
	// FUN_0040a380: marks the line as heard; a line that is already playing goes on.
	if (id <= 0)
		return;
	flag(id) = 1;
	if (_ch[kChVoice].id == id && _mixer->isSoundHandleActive(_ch[kChVoice].handle))
		return;
	debug("voice: %d (%s)", id, _exe.soundName(id).c_str());
	if (_fastVideo)
		return;
	startChannel(kChVoice, id, 1000, 0, 0);
}

void JMP3Engine::stopVoice(int ticks) {
	stopChannel(kChVoice, ticks);
}

void JMP3Engine::playFx(int16 id, int vol, int dir, int depth, bool onlyIfIdle) {
	// FUN_004169a0
	if (_fastVideo || (onlyIfIdle && _mixer->isSoundHandleActive(_ch[kChFx].handle)))
		return;
	startChannel(kChFx, id, vol, dir, depth);
}

void JMP3Engine::playFxAndWait(int16 id, int vol, int dir, int depth) {
	// FUN_00416a10 with the last argument 0: Esc ends the wait.
	playFx(id, vol, dir, depth);
	_skipVideo = false;
	while (!shouldQuit() && !_skipVideo && _mixer->isSoundHandleActive(_ch[kChFx].handle))
		pumpFrame();
	stopChannel(kChFx);
}

void JMP3Engine::collectAmbient(int slot, int16 id, int16 volume, int16 p3, int16 p4) {
	// FUN_0040bfb0 (slots 0 and 1) and FUN_0040c090 (slot 2). A negative volume
	// starts the sound at full volume instead of fading it in.
	if (!_ambCollecting || slot > 2)
		return;
	if (slot < 2) {
		if (_ambCount >= 2) {
			warning("Too many ambient sounds in node %d", _node);
			return;
		}
		slot = _ambCount++;
	}
	Ambient &a = _ambNext[slot];
	a.id = id;
	a.instant = volume < 0;
	a.volume = volume == 0 ? 1 : ABS<int>(volume);
	a.p3 = p3;
	a.p4 = p4;
}

void JMP3Engine::runEntryBlocks(uint32 stream, int key) {
	if (!stream)
		return;
	Common::Array<NodeScript::Entry> entries;
	_exe.readEntryScript(stream, key, entries);
	for (const NodeScript::Entry &e : entries)
		if (testFlag(e.cond))
			runActions(e.actions);
}

void JMP3Engine::runAmbientScript(int key) {
	// FUN_0040a030: room +8 holds the node's ambience script.
	const Room *room = _ambRoom ? _exe.findRoom(_worldId, _ambRoom) : currentRoom();
	if (room)
		runEntryBlocks(_exe.u32(room->va + 8), key);
}

void JMP3Engine::collectAmbience(int room, int node) {
	// FUN_00409dc0: the node's block, or else the room's -999 block.
	if (_solving)
		return;
	for (Ambient &a : _ambNext)
		a = Ambient();
	_ambCount = 0;
	_ambCollecting = true;
	_ambRoom = room;
	const int saved = _node;
	if (node)
		_node = node;
	runAmbientScript(_node);
	if (_ambCount == 0)
		runAmbientScript(-999);
	_node = saved;
	_ambRoom = 0;
	_ambCollecting = false;
}

void JMP3Engine::applyAmbience(int time) {
	// FUN_004166b0; <time> in 1/15 s.
	if (_fastVideo)
		return;
	updateChannels(0);
	const int ticks = MAX(0, time * 2 - 1);
	_randAmb = _ambNext[2];
	if (!_randAmb.id)
		stopChannel(4, ticks);
	_randAmbNext = 0;
	for (int i = 0; i < 2; i++) {
		const Ambient &a = _ambNext[i];
		int ch = _ambCh[i];
		if (!a.id) {
			stopChannel(ch, ticks);
			ch ^= 2;
		} else if (_ch[ch].id == a.id) {
			fadeChannel(ch, a.volume * 10, a.p3, a.p4, ticks);
		} else {
			if (_ch[ch].id) {
				stopChannel(ch, ticks);
				ch ^= 2;
			}
			if (!a.volume) {
				ch ^= 2;
			} else if (a.instant) {
				startChannel(ch, a.id, a.volume * 10, a.p3, a.p4, true);
			} else {
				startChannel(ch, a.id, 0, a.p3, a.p4, true);
				fadeChannel(ch, a.volume * 10, a.p3, a.p4, ticks);
			}
		}
		_ambCh[i] = ch;
	}
}

void JMP3Engine::updateAmbience(int percent, int time) {
	// FUN_00409d60
	if (_solving)
		return;
	collectAmbience(0, 0);
	for (Ambient &a : _ambNext)
		a.volume = a.volume * percent / 100;
	_ambHeld = percent < 100;
	applyAmbience(time);
}

void JMP3Engine::updateRandomAmbience() {
	// FUN_00416b40: the intermittent ambience; delays and segments per sound
	// come from the table at 0x44e448 {id, min, max, lengths.., 0}, in 1/15 s.
	if (!_randAmb.id || _fastVideo)
		return;
	uint32 p = 0x44e448;
	while (_exe.s16(p) && _exe.s16(p) != _randAmb.id) {
		p += 6;
		while (_exe.s16(p))
			p += 2;
		p += 2;
	}
	if (!_exe.s16(p))
		return;
	const bool playing = _mixer->isSoundHandleActive(_ch[4].handle);
	if (playing || !_randAmbNext)
		_randAmbNext = _ticks + 2 * _rnd.getRandomNumberRng(MIN(_exe.s16(p + 2), _exe.s16(p + 4)), MAX(_exe.s16(p + 2), _exe.s16(p + 4)));
	if (_randAmbNext > _ticks)
		return;
	stopChannel(4);
	_randAmbNext = 0;
	int count = 0;
	while (_exe.s16(p + 6 + 2 * count))
		count++;
	int seg = 0;
	if (count > 1) {
		do {
			seg = _rnd.getRandomNumber(count - 1);
		} while (seg == _randAmbSeg);
	}
	_randAmbSeg = seg;
	int start = 0;
	for (int i = 0; i < seg; i++)
		start += _exe.s16(p + 6 + 2 * i);
	flag(_randAmb.id) = 1;
	const int dir = _randAmb.p3 == -999 ? (int)_rnd.getRandomNumber(359) : _randAmb.p3;
	startChannel(4, _randAmb.id, _randAmb.volume * 10, dir, _randAmb.p4, false, start, start + _exe.s16(p + 6 + 2 * seg));
}

void JMP3Engine::updateAmbientPan() {
	for (int i = 0; i < kChannels; i++)
		applyChannel(i);
}

void JMP3Engine::stopAllSound() {
	for (int i = 0; i < kChannels; i++)
		stopChannel(i);
	_randAmb = Ambient();
}

} // End of namespace JMP3
