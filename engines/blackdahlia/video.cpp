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

#include "common/config-manager.h"
#include "common/debug.h"
#include "common/events.h"
#include "common/memstream.h"
#include "common/system.h"
#include "common/textconsole.h"
#include "audio/audiostream.h"
#include "audio/decoders/raw.h"
#include "audio/decoders/wave.h"
#include "graphics/cursorman.h"
#include "graphics/font.h"
#include "video/smk_decoder.h"

#include "blackdahlia/blackdahlia.h"
#include "blackdahlia/smacker.h"

namespace BlackDahlia {


Common::String BlackDahliaEngine::resolveMovieName(const Common::String &name) {
	if (fileExists(name))
		return name;
	Common::String base = name;
	int dot = base.findLastOf('.');
	if (dot >= 0)
		base = Common::String(base.c_str(), dot);
	static const char *const exts[] = { ".ssk", ".tsh", ".smk", nullptr };
	for (int i = 0; exts[i]; i++)
		if (fileExists(base + exts[i]))
			return base + exts[i];
	return Common::String();
}

// bd_win 0x4137e9 with the text style set up at 0x4081fa (type 1): the
// transcript goes into a three-line text box 400 pixels wide, centred just
// below the view, in palette colour 0xf8. It appears once the movie reaches
// frame 15 * the script's "subtitle" value (15 fps) and then scrolls up one
// line at a time, evenly, so the last lines are in view at the end.
void BlackDahliaEngine::drawSubtitles(const Common::String &text, uint32 elapsed, uint32 total) {
	if (text.empty() || !ConfMan.getBool("subtitles") || !_font)
		return;
	const int kSubWidth = 400, kSubLines = 3;
	if (text != _subText) {
		_subText = text;
		_subLines.clear();
		Common::String cur;
		for (uint i = 0; i <= text.size(); i++) {
			if (i == text.size() || text[i] == '\n') {
				if (cur.empty()) {
					_subLines.push_back(Common::String());
				} else {
					Common::Array<Common::String> wrapped;
					_font->wordWrapText(cur, kSubWidth, wrapped);
					for (uint k = 0; k < wrapped.size(); k++)
						_subLines.push_back(wrapped[k]);
				}
				cur.clear();
			} else {
				cur += text[i];
			}
		}
		while (!_subLines.empty() && _subLines.back().empty())
			_subLines.pop_back();
	}
	const int lh = _font->getFontHeight() + 2;
	const int top = kViewY + kViewHeight + 5;
	_screen.fillRect(Common::Rect(kViewX, top, kViewX + kViewWidth, MIN<int>(kScreenHeight, top + kSubLines * lh + 2)), _format.RGBToColor(0, 0, 0));
	const uint32 start = MAX(_subtitleDelay, 1) * 1000 / 15;
	if (elapsed < start || _subLines.empty())
		return;
	const int n = _subLines.size();
	int first = 0;
	if (n > kSubLines && total > start) {
		uint32 period = MAX<uint32>(1, (total - start) / (n - kSubLines + 1));
		first = MIN<int>((elapsed - start) / period, n - kSubLines);
	}
	const uint32 col = _format.RGBToColor(189, 173, 156);
	for (int i = 0; i < kSubLines && first + i < n; i++)
		_font->drawString(&_screen, _subLines[first + i], kScreenWidth / 2 - kSubWidth / 2, top + i * lh, kSubWidth, col);
}

// Smacker only hands out a palette once a frame sets one; keep the last
// one so palette-less frames still draw (grey ramp before the first).
static byte s_lastPal[256 * 3];
static bool s_havePal = false;

// Y-interlaced Smacker movies (header flags bit 1: the conversation and
// cut-scene SSK/TSH files) store every other line; bd_win draws the stored
// lines and leaves the others black, which gives those movies their heavy
// scanlines. ScummVM's decoder doubles the lines, so they are put back here:
// bd_scanlines (default on) blacks the odd lines as the original did;
// bd_scanlines_soft draws them at half brightness instead.
static bool s_interlaced = false;
static int s_scanMode = 0;	// 0 off, 1 black lines, 2 half-bright lines

static void movieScanlines() {
	s_scanMode = 0;
	if (!ConfMan.hasKey("bd_scanlines") || ConfMan.getBool("bd_scanlines"))
		s_scanMode = (ConfMan.hasKey("bd_scanlines_soft") && ConfMan.getBool("bd_scanlines_soft")) ? 2 : 1;
}

static void blitFrame(Graphics::ManagedSurface &dst, const Graphics::Surface *f, const byte *pal, int x, int y) {
	if (pal) {
		memcpy(s_lastPal, pal, sizeof(s_lastPal));
		s_havePal = true;
	} else if (!s_havePal) {
		for (int i = 0; i < 256; i++)
			s_lastPal[i * 3] = s_lastPal[i * 3 + 1] = s_lastPal[i * 3 + 2] = i;
		s_havePal = true;
	}
	pal = s_lastPal;
	uint32 map[256], dim[256];
	for (int i = 0; i < 256; i++) {
		map[i] = dst.format.RGBToColor(pal[i * 3], pal[i * 3 + 1], pal[i * 3 + 2]);
		dim[i] = s_scanMode == 2 ? dst.format.RGBToColor(pal[i * 3] / 2, pal[i * 3 + 1] / 2, pal[i * 3 + 2] / 2)
		                         : dst.format.RGBToColor(0, 0, 0);
	}
	for (int sy = 0; sy < f->h; sy++) {
		int dy = y + sy;
		if (dy < 0 || dy >= dst.h)
			continue;
		const uint32 *m = (s_interlaced && s_scanMode && (sy & 1)) ? dim : map;
		const byte *src = (const byte *)f->getBasePtr(0, sy);
		for (int sx = 0; sx < f->w; sx++) {
			int dx = x + sx;
			if (dx >= 0 && dx < dst.w)
				dst.setPixel(dx, dy, m[src[sx]]);
		}
	}
}

static void moviePos(bool inv, int w, int h, int &x, int &y) {
	if (x >= 0 && y >= 0)
		return;
	if (inv) {
		x = MAX(0, (500 - w) / 2);
		y = MAX(0, (452 - h) / 2);
		return;
	}
	x = (kScreenWidth - w) / 2;
	if (h <= kViewHeight)
		y = kViewY + (kViewHeight - h) / 2;
	else
		y = MAX(0, kViewY + kViewHeight / 2 - h / 2);
}

static bool skipRequested(BlackDahliaEngine *vm) {
	if (!vm->pollEvents())
		return false;
	if (vm->_restoring)
		return true;
	return vm->_clicked || vm->_rightClicked || (vm->_keyPressed && (vm->_lastKey == 27 || vm->_lastKey == ' ' || vm->_lastKey == 13));
}

// Decode a Smacker movie to its final frame into the closeup layer: the
// picture a movie leaves on screen when a group scene (no picture of its
// own) follows it, as in the e03 vault safes.
bool BlackDahliaEngine::showMovieEnd(const Common::String &name, int x, int y) {
	Common::SeekableReadStream *s = openFile(name);
	if (!s)
		return false;
	SegmentSmackerDecoder dec(nullptr, nullptr);
	if (!dec.loadStream(s))
		return false;
	dec.setVolume(0);
	const Graphics::Surface *f = nullptr;
	while (dec.getCurFrame() < (int)dec.getFrameCount() - 1 && !shouldStop()) {
		const Graphics::Surface *n = dec.decodeNextFrame();
		if (!n)
			break;
		f = n;
	}
	if (!f)
		return false;
	if (!_view.hasCloseup || _view.closeup.w != kScreenWidth)
		_view.closeup.create(kScreenWidth, kScreenHeight, _format);
	_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	blitFrame(_view.closeup, f, dec.getPalette(), x, y);
	dec.close();
	_view.hasCloseup = true;
	return true;
}

void BlackDahliaEngine::keepMovieFrame(const Graphics::Surface *f, const byte *pal) {
	_movieFrame.copyFrom(*f);
	// a frame without its own palette shows in the one on screen
	if (pal)
		memcpy(_moviePal, pal, 768);
	_haveMovieFrame = true;
}

// bd_win 0x416d1c: a .ssk/.tsh movie played with PLAY_CLEAR halves the music
// for its length and puts it back after (unless "music restore 0" came
// first); a "music fade" armed before it fades the music out while it plays
// (0x412167 / 0x41319c). Both settings last for one movie.
bool BlackDahliaEngine::playMovie(const Common::String &file, const Common::String &subtitles, int x, int y, bool keepLastFrame) {
	const bool clear = _playClear && (file.hasSuffixIgnoreCase(".ssk") || file.hasSuffixIgnoreCase(".tsh"));
	_playClear = false;
	const int saved = _musicVolume;
	if (clear)
		setMusicVolume(saved * 50 / 100);
	if (_musicFadeDelay || _musicFadeTime) {
		if (_music && _musicVolume > 0) {
			_musicFadeActive = true;
			_musicFadeNext = g_system->getMillis() + _musicFadeDelay * 1000;
			_musicFadeStep = _musicFadeTime * 1000 / _musicVolume;
		}
		_musicFadeDelay = _musicFadeTime = 0;
	}
	bool r = playMovieFrom(file, subtitles, x, y, keepLastFrame);
	_musicFadeActive = false;
	if (clear && !_musicNoRestore)
		setMusicVolume(saved);
	_musicNoRestore = false;
	return r;
}

void BlackDahliaEngine::setMusicVolume(int percent) {
	_musicVolume = CLIP(percent, 0, 100);
	if (_music)
		_music->setVolume(_musicVolume * Audio::Mixer::kMaxChannelVolume / 100);
}

void BlackDahliaEngine::pauseMusic(bool pause) {
	if (_music && pause != _musicPaused)
		_music->pauseVideo(pause);
	_musicPaused = pause;
}

bool BlackDahliaEngine::playMovieFrom(const Common::String &file, const Common::String &subtitles, int x, int y, bool keepLastFrame) {
	Common::String name = resolveMovieName(file);
	if (name.empty()) {
		warning("Movie '%s' not found", file.c_str());
		return false;
	}
	Common::SeekableReadStream *s = openFile(name);
	if (!s)
		return false;
	_statusText.clear();
	renderFrame();
	if (x < 0 && y < 0 && !_inInventory) {
		_screen.clear(_format.RGBToColor(0, 0, 0));
		updateScreen();
	}

	if (name.hasSuffixIgnoreCase(".tsh")) {
		bool r = playTsh(s, subtitles, x, y, keepLastFrame);
		_subtitleDelay = 1;
		return r;
	}

	// Each Smacker file starts from a black frame and palette, as the original
	// player opens it fresh. (Only the segments inside one TSH movie carry
	// the previous frame and palette across; carrying the palette here put
	// stray bright pixels in the dark areas of the walking movies.)
	SegmentSmackerDecoder dec(nullptr, nullptr);
	s->seek(0x14);
	const uint32 smkFlags = s->readUint32LE();
	s->seek(0);
	if (!dec.loadStream(s)) {
		warning("Cannot open movie '%s'", name.c_str());
		return false;
	}
	movieScanlines();
	s_interlaced = (smkFlags & 2) != 0;
	dec.setSoundType(Audio::Mixer::kSpeechSoundType);
	debugC(1, kDebugVideo, "Play movie %s (%dx%d)", name.c_str(), dec.getWidth(), dec.getHeight());
	moviePos(_inInventory, dec.getWidth(), dec.getHeight(), x, y);
	uint32 total = dec.getDuration().msecs();
	dec.start();
	bool skipped = false;
	while (!dec.endOfVideo() && !shouldStop()) {
		if (dec.needsUpdate()) {
			const Graphics::Surface *f = dec.decodeNextFrame();
			if (f) {
				blitFrame(_screen, f, dec.getPalette(), x, y);
				keepMovieFrame(f, dec.getPalette());
				if (keepLastFrame) {
					if (!_view.hasCloseup || _view.closeup.w != kScreenWidth) {
						_view.closeup.create(kScreenWidth, kScreenHeight, _format);
						_view.closeup.clear(_format.RGBToColor(0, 0, 0));
					}
					blitFrame(_view.closeup, f, dec.getPalette(), x, y);
				}
			}
			drawSubtitles(subtitles, dec.getTime(), total);
			updateScreen();
		}
		if (skipRequested(this)) {
			skipped = true;
			break;
		}
		updateMusic();
		g_system->delayMillis(5);
	}
	if (skipped && keepLastFrame && dec.getFrameCount() > 0) {
		// Show the final frame. Smacker frames only redraw what changes, so
		// decode every remaining frame (a seek decodes just the last ten,
		// which left black blocks when a movie was skipped early).
		dec.setVolume(0);
		const Graphics::Surface *f = nullptr;
		while (dec.getCurFrame() < (int)dec.getFrameCount() - 1 && !shouldStop()) {
			const Graphics::Surface *n = dec.decodeNextFrame();
			if (!n)
				break;
			f = n;
		}
		if (f) {
			keepMovieFrame(f, dec.getPalette());
			blitFrame(_view.closeup, f, dec.getPalette(), x, y);
		}
	}
	dec.close();
	s_interlaced = false;
	if (keepLastFrame) {
		_view.hasCloseup = true;
		if (_scene.type != kSceneNode)
			_view.hasPano = false;
		_lastMovie.clear();
	} else if (!_inInventory) {
		// what is left on screen after this movie, if no picture follows
		_lastMovie = name;
		_lastMovieX = x;
		_lastMovieY = y;
	}
	_subtitleDelay = 1;
	renderFrame();
	return true;
}

/**
 * IAVF 2.00 ("TSH") container: a sequence of chunks with 14-byte headers
 * (u16 type, u32 index, u32 size, u32 aux). Type 0x78 chunks are complete
 * Smacker files holding consecutive runs of video frames, type 0x66 chunks
 * are raw PCM audio, one chunk per frame (22050 Hz stereo 16-bit at 15 fps
 * = 5880 bytes). Video frames are 0x6c packets that belong to the preceding 0x78 Smacker headers.
 */
bool BlackDahliaEngine::playTsh(Common::SeekableReadStream *s, const Common::String &subtitles, int x, int y, bool keepLastFrame) {
	uint32 size = s->size();
	byte *data = (byte *)malloc(size);
	if (!data) {
		delete s;
		return false;
	}
	s->read(data, size);
	delete s;
	uint32 frames = READ_LE_UINT32(data + 0x10);
	uint16 rate = READ_LE_UINT16(data + 0x22);
	if (rate < 8000 || rate > 48000)
		rate = 22050;

	// Walk the chunk list. Chunk payload sizes depend on the type.
	Common::Array<uint32> segOffs, segSizes;      // 0x78: Smacker header + frame types + trees
	Common::Array<uint32> pktOffs, pktSizes;      // 0x6c: one Smacker frame packet
	Common::HashMap<uint32, uint32> audio;        // 0x66: audio index -> data offset
	Common::HashMap<uint32, uint32> audioLen;
	Common::HashMap<uint32, uint32> audioDur;
	uint32 maxAudio = 0;
	uint32 p = 0x91;
	while (p + 14 <= size) {
		uint16 type = READ_LE_UINT16(data + p);
		uint32 a = READ_LE_UINT32(data + p + 2);
		uint32 b = READ_LE_UINT32(data + p + 6);
		uint32 c = READ_LE_UINT32(data + p + 10);
		uint32 n;
		switch (type) {
		case 0x78:
			n = b;
			segOffs.push_back(p + 14);
			segSizes.push_back(b);
			break;
		case 0x66:
			// a = audio frame, b = its length in the stream, c = bytes stored
			// here (0 for a silent frame). A few chunks have b = 0: they take
			// no time at all, and padding them with a frame of silence put
			// the intro's sound a second behind the picture by the end.
			n = c;
			if (!audio.contains(a)) {
				audio[a] = c ? p + 14 : 0;
				audioLen[a] = c;
				audioDur[a] = b;
				maxAudio = MAX(maxAudio, a);
			}
			break;
		case 0x6c:
			n = a;
			pktOffs.push_back(p + 14);
			pktSizes.push_back(a);
			break;
		case 0x7d:
			n = (p + 18 <= size) ? 4 + READ_LE_UINT32(data + p + 14) + 20 : 0;
			break;
		case 0x67:
		case 0x68:
		case 0x75:
		case 0x77:
			n = 0;
			break;
		default:
			n = 0xffffffff; // 0x70: trailing index
			break;
		}
		if (n == 0xffffffff || p + 14 + n > size)
			break;
		p += 14 + n;
	}

	// Audio
	Audio::QueuingAudioStream *as = nullptr;
	if (!audio.empty()) {
		as = Audio::makeQueuingAudioStream(rate, true);
		for (uint32 i = 0; i <= maxAudio; i++) {
			uint32 stored = audio.contains(i) ? audioLen[i] : 0;
			uint32 len = (audio.contains(i) ? MAX(audioDur[i], stored) : 5880) & ~3;
			if (!len)
				continue;
			byte *buf = (byte *)malloc(len);
			memset(buf, 0, len);
			if (stored && audio[i])
				memcpy(buf, data + audio[i], MIN(stored, len));
			as->queueBuffer(buf, len, DisposeAfterUse::YES, Audio::FLAG_16BITS | Audio::FLAG_LITTLE_ENDIAN | Audio::FLAG_STEREO);
		}
		as->finish();
	}

	debugC(1, kDebugVideo, "TSH: %d frames, %d video segments, %d frame packets, %d audio chunks", frames, segOffs.size(), pktOffs.size(), audio.size());

	Audio::SoundHandle handle;
	if (as)
		_mixer->playStream(Audio::Mixer::kSpeechSoundType, &handle, as);
	uint32 startTime = g_system->getMillis();
	uint32 total = frames * 1000 / 15;
	auto now = [&]() -> uint32 {
		if (as && _mixer->isSoundHandleActive(handle))
			return _mixer->getSoundElapsedTime(handle);
		return g_system->getMillis() - startTime;
	};

	bool skipped = false;
	uint32 g = 0; // global frame counter
	auto playDecoder = [&](Video::SmackerDecoder &dec) {
		moviePos(_inInventory, dec.getWidth(), dec.getHeight(), x, y);
		dec.start();
		for (uint32 i = 0; i < dec.getFrameCount() && !skipped && !shouldStop(); i++, g++) {
			const Graphics::Surface *f = dec.decodeNextFrame();
			while (now() < g * 1000 / 15 && !shouldStop()) {
				if (skipRequested(this)) {
					skipped = true;
					break;
				}
				g_system->delayMillis(3);
			}
			if (f) {
				blitFrame(_screen, f, dec.getPalette(), x, y);
				if (keepLastFrame) {
					if (!_view.hasCloseup || _view.closeup.w != kScreenWidth) {
						_view.closeup.create(kScreenWidth, kScreenHeight, _format);
						_view.closeup.clear(_format.RGBToColor(0, 0, 0));
					}
					blitFrame(_view.closeup, f, dec.getPalette(), x, y);
				}
				keepMovieFrame(f, dec.getPalette());
			}
			drawSubtitles(subtitles, now(), total);
			updateScreen();
			if (skipRequested(this))
				skipped = true;
		}
		dec.close();
	};

	// Each 0x78 chunk is a Smacker header, the frame type table and the
	// Huffman trees, without the frame size table; the frames follow as
	// 0x6c packets. Rebuild a regular Smacker file for every segment.
	uint32 pk = 0;
	for (uint i = 0; i < segOffs.size() && !skipped && !shouldStop(); i++) {
		const byte *seg = data + segOffs[i];
		uint32 fr = READ_LE_UINT32(seg + 12);
		if (segSizes[i] < 0x68 + fr)
			break;
		uint32 n = MIN<uint32>(fr, pktOffs.size() - pk);
		if (!n)
			break;
		uint32 total2 = segSizes[i] + n * 4;
		for (uint32 j = 0; j < n; j++)
			total2 += (pktSizes[pk + j] + 3) & ~3;
		byte *smk = (byte *)malloc(total2);
		byte *w = smk;
		memcpy(w, seg, 0x68);
		WRITE_LE_UINT32(w + 12, n);
		w += 0x68;
		for (uint32 j = 0; j < n; j++, w += 4)
			WRITE_LE_UINT32(w, ((pktSizes[pk + j] + 3) & ~3) | (j == 0 ? 1 : 0));
		memcpy(w, seg + 0x68, n);
		w += n;
		uint32 treesLen = segSizes[i] - 0x68 - fr;
		memcpy(w, seg + 0x68 + fr, treesLen);
		w += treesLen;
		for (uint32 j = 0; j < n; j++) {
			uint32 len = pktSizes[pk + j];
			memcpy(w, data + pktOffs[pk + j], len);
			memset(w + len, 0, ((len + 3) & ~3) - len);
			w += (len + 3) & ~3;
		}
		pk += n;
		SegmentSmackerDecoder dec(_haveMovieFrame ? &_movieFrame : nullptr, _haveMovieFrame ? _moviePal : nullptr);
		movieScanlines();
		s_interlaced = (READ_LE_UINT32(seg + 0x14) & 2) != 0;
		if (dec.loadStream(new Common::MemoryReadStream(smk, w - smk, DisposeAfterUse::YES)))
			playDecoder(dec);
		s_interlaced = false;
	}

	// let the remaining audio finish
	while (!skipped && as && _mixer->isSoundHandleActive(handle) && !shouldStop()) {
		drawSubtitles(subtitles, now(), total);
		updateScreen();
		if (skipRequested(this))
			break;
		g_system->delayMillis(10);
	}
	_mixer->stopHandle(handle);
	free(data);
	if (keepLastFrame) {
		_view.hasCloseup = true;
		if (_scene.type != kSceneNode)
			_view.hasPano = false;
	}
	renderFrame();
	return true;
}

// ---------------------------------------------------------------------------

void BlackDahliaEngine::playMusic(const Common::String &file) {
	if (_music && _musicFile.equalsIgnoreCase(file))
		return;
	stopMusic();
	_musicPaused = false;
	Common::SeekableReadStream *s = openFile(file);
	if (!s)
		return;
	_music = new Video::SmackerDecoder();
	if (!_music->loadStream(s)) {
		delete _music;
		_music = nullptr;
		return;
	}
	_music->setSoundType(Audio::Mixer::kMusicSoundType);
	_music->start();
	_music->setVolume(_musicVolume * Audio::Mixer::kMaxChannelVolume / 100);
	_musicFile = file;
}

void BlackDahliaEngine::stopMusic() {
	delete _music;
	_music = nullptr;
	_musicFile.clear();
}

void BlackDahliaEngine::updateMusic() {
	if (!_music)
		return;
	if (_musicFadeActive && g_system->getMillis() >= _musicFadeNext) {
		// one step down every fade time / starting volume
		setMusicVolume(_musicVolume - 1);
		_musicFadeNext += MAX<uint32>(_musicFadeStep, 1);
		if (_musicVolume == 0)
			_musicFadeActive = false;
	}
	if (_musicPaused)
		return;
	if (_music->endOfVideo()) {
		_music->rewind();
		_music->start();
	}
	while (_music->needsUpdate())
		_music->decodeNextFrame();
}

void BlackDahliaEngine::playWav(const Common::String &file, const Common::String &subtitles, bool wait, bool loop, const Common::String &key) {
	debugC(1, kDebugVideo, "Play sound %s%s at %u", file.c_str(), wait ? " (wait)" : "", g_system->getMillis());
	Common::SeekableReadStream *s = openFile(file, false);
	if (!s) {
		warning("Sound '%s' not found", file.c_str());
		return;
	}
	Audio::RewindableAudioStream *rs = Audio::makeWAVStream(s, DisposeAfterUse::YES);
	if (!rs)
		return;
	Audio::AudioStream *as = loop ? (Audio::AudioStream *)Audio::makeLoopingAudioStream(rs, 0) : rs;
	if (!key.empty()) {
		stopSound(key);
		Audio::SoundHandle h;
		_mixer->playStream(Audio::Mixer::kSFXSoundType, &h, as);
		_soundHandles[key] = h;
		return;
	}
	if (!wait) {
		_mixer->playStream(Audio::Mixer::kSFXSoundType, &_voiceHandle, as);
		return;
	}
	_mixer->stopHandle(_voiceHandle);
	uint32 total = 0;
	if (Audio::SeekableAudioStream *sas = dynamic_cast<Audio::SeekableAudioStream *>(rs))
		total = sas->getLength().msecs();
	_mixer->playStream(Audio::Mixer::kSpeechSoundType, &_voiceHandle, as);
	while (_mixer->isSoundHandleActive(_voiceHandle) && !shouldStop()) {
		renderFrame();
		if (!subtitles.empty()) {
			drawSubtitles(subtitles, _mixer->getSoundElapsedTime(_voiceHandle), total);
			updateScreen();
		}
		if (skipRequested(this))
			break;
		updatePanoAnim();
		g_system->delayMillis(10);
	}
	_mixer->stopHandle(_voiceHandle);
	if (!subtitles.empty())
		_subtitleDelay = 1;
	renderFrame();
}

// bd_win 0x413f39: volume curves in sixteenths of the panorama width, as
// (position, volume) points; the table at 0x496570 has two, and do_function
// 111 can name others, which then read the data that follows it
static const uint16 kVolumeCurves[4][12] = {
	{ 1, 100, 3, 75, 5, 45, 12, 45, 14, 75, 16, 100 },
	{ 1, 100, 2, 1, 3, 1, 6, 1, 15, 1, 16, 100 },
	{ 254, 254, 0, 6, 2, 4, 3, 5, 1, 7, 7, 1 },
	{ 5, 3, 4, 2, 6, 0, 2, 3, 7, 6, 1, 0 }
};

void BlackDahliaEngine::buildVolumeTable(int set, int w, int h) {
	debugC(1, kDebugScript, "build volume table %d (%d x %d)", set, w, h);
	_volTableW = w;
	_volTableH = h;
	_volTable.resize(MAX(w, 1) + 1);
	memset(_volTable.data(), 100, _volTable.size());
	if (set < 0 || set > 3 || w <= 0)
		return;
	const uint16 *c = kVolumeCurves[set];
	const int unit = w / 16;
	for (int k = 0; k < 5; k++) {
		int x0 = c[k * 2] * unit, v0 = c[k * 2 + 1];
		int x1 = c[k * 2 + 2] * unit, v1 = c[k * 2 + 3];
		for (int i = x0; i < x1 && i < (int)_volTable.size(); i++)
			_volTable[i] = (byte)(v0 + (v1 - v0) * (i - x0) / (x1 - x0));
	}
}

void BlackDahliaEngine::setSoundVolume(const Common::String &key, int left, int right) {
	if (!_soundHandles.contains(key))
		return;
	// bd_win 0x44923c: the louder side sets the volume, the ratio the pan
	left = CLIP(left, 0, 100);
	right = CLIP(right, 0, 100);
	int hi = MAX(left, right), lo = MIN(left, right);
	int pan = 50;
	if (hi && lo && left != right)
		pan = left > right ? lo * 50 / hi : 100 - lo * 50 / hi;
	else if (hi && !lo)
		pan = left > right ? 0 : 100;
	Audio::SoundHandle h = _soundHandles[key];
	_mixer->setChannelVolume(h, hi * Audio::Mixer::kMaxChannelVolume / 100);
	_mixer->setChannelBalance(h, (int8)CLIP((pan - 50) * 127 / 50, -127, 127));
}

// bd_win 0x41405c: re-aim the positional sounds at the current view
void BlackDahliaEngine::updateSoundPositions() {
	const int yaw = (int)_view.panX, pitch = (int)_view.panY;
	for (auto &it : _soundPos) {
		const SoundPos &p = it._value;
		if (!p.positional || !_soundHandles.contains(it._key))
			continue;
		int left = 0, right = 0;
		if (!_volTable.empty() && _volTableW > 0) {
			left = right = 100;
			if (p.col > 0) {
				int idx = _volTableW - p.col + yaw;
				if (idx > _volTableW)
					idx -= _volTableW;
				idx = CLIP(idx, 0, _volTableW);
				left = _volTable[idx] * p.vol / 100;
				right = _volTable[_volTableW - idx] * p.vol / 100;
			}
			if (p.row > 0 && _volTableH > 0) {
				int d = ABS(p.row - pitch);
				left -= 2 * (left * d / _volTableH);
				right -= 2 * (right * d / _volTableH);
				left = MAX(left, 1);
				right = MAX(right, 1);
			}
		}
		setSoundVolume(it._key, left, right);
	}
}

void BlackDahliaEngine::stopSound(const Common::String &name) {
	_soundPos.erase(name);
	if (_soundHandles.contains(name)) {
		_mixer->stopHandle(_soundHandles[name]);
		_soundHandles.erase(name);
	}
}

void BlackDahliaEngine::stopAllSounds() {
	for (auto &h : _soundHandles)
		_mixer->stopHandle(h._value);
	_soundHandles.clear();
	_soundPos.clear();
	_mixer->stopHandle(_voiceHandle);
}

/**
 * do_function 9 (bd_win 0x41e92c): the shot at the fleeing man in the train
 * yard (C10B). The scene's own movie (c10s<n>a) plays while the player
 * fires; every click on the scene's "shoot" hotspot runs its script (gun
 * sound, one bullet gone, the sixth one ends the chase) and is a hit when the
 * half-resolution mask movie p9\c10s<n>am.smk, run in step with it, has
 * colour 32 under the crosshair. After a hit the movie runs out and the
 * scene's "win" handler takes over.
 */
ExecResult BlackDahliaEngine::shootingGallery(int n) {
	Common::String name = resolveMovieName(_scene.file);
	if (name.empty() || !mountPuzzleLibrary("p9\\puzzle.pl"))
		return kExecDone;
	Common::SeekableReadStream *ms = openFile(Common::String::format("c10s%dam.smk", n));
	Common::SeekableReadStream *s = openFile(name);
	Video::SmackerDecoder dec, mask;
	if (!s || !ms || !dec.loadStream(s) || !mask.loadStream(ms)) {
		unmountPuzzleLibraries();
		warning("Shooting: cannot open '%s' or its mask", name.c_str());
		return kExecDone;
	}
	int shoot = -1;
	for (uint i = 0; i < _scene.elems.size(); i++)
		if (_scene.elems[i].op == 9 && _scene.elems[i].name.equalsIgnoreCase("shoot"))
			shoot = i;
	int x = -1, y = -1;
	moviePos(false, dec.getWidth(), dec.getHeight(), x, y);
	dec.setSoundType(Audio::Mixer::kSFXSoundType);
	dec.start();
	mask.start();
	const Graphics::Surface *maskFrame = nullptr;
	if (!_view.hasCloseup || _view.closeup.w != kScreenWidth)
		_view.closeup.create(kScreenWidth, kScreenHeight, _format);
	_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	_view.hasCloseup = true;
	_view.hasPano = false;
	bool won = false;
	ExecResult r = kExecDone;
	while (!shouldStop()) {
		if (!dec.endOfVideo() && dec.needsUpdate()) {
			const Graphics::Surface *f = dec.decodeNextFrame();
			if (f)
				blitFrame(_view.closeup, f, dec.getPalette(), x, y);
			while (!mask.endOfVideo() && mask.getCurFrame() < dec.getCurFrame()) {
				const Graphics::Surface *m = mask.decodeNextFrame();
				if (!m)
					break;
				maskFrame = m;
			}
		}
		if (won && dec.endOfVideo())
			break;
		renderFrame();
		updateScreen();
		_ctlHit = Common::Point(-1, -1);
		if (!_ctlPath.empty() && maskFrame && !won) {
			// for the state report: the target pixel nearest the middle of
			// the target, as a player would aim
			int sx = 0, sy = 0, n = 0;
			for (int my = 0; my < maskFrame->h; my++)
				for (int mx = 0; mx < maskFrame->w; mx++)
					if (*(const byte *)maskFrame->getBasePtr(mx, my) == 32) {
						sx += mx;
						sy += my;
						n++;
					}
			if (n) {
				const int cx = sx / n, cy = sy / n;
				int best = -1;
				for (int my = 0; my < maskFrame->h; my++)
					for (int mx = 0; mx < maskFrame->w; mx++)
						if (*(const byte *)maskFrame->getBasePtr(mx, my) == 32) {
							const int d = (mx - cx) * (mx - cx) + (my - cy) * (my - cy);
							if (best < 0 || d < best) {
								best = d;
								_ctlHit = Common::Point(x + mx * 2 + 1, y + my * 2 + 1);
							}
						}
			}
		}
		_ctlIdle = true;
		pollEvents();
		_ctlIdle = false;
		_ctlHit = Common::Point(-1, -1);
		if (_restoring) {
			r = kExecLoad;
			break;
		}
		const int over = elementAt(_mouse);
		setCursor(over >= 0 && over == shoot ? _scene.elems[shoot].cursor : 0);
		if (!won && _clicked && over >= 0 && over == shoot) {
			bool hit = false;
			if (maskFrame) {
				const int mx = (_mouse.x - x) / 2, my = (_mouse.y - y) / 2;
				if (mx >= 0 && my >= 0 && mx < maskFrame->w && my < maskFrame->h)
					hit = *(const byte *)maskFrame->getBasePtr(mx, my) == 32;
			}
			debugC(1, kDebugScript, "Shooting: shot at (%d, %d), %s", _mouse.x, _mouse.y, hit ? "hit" : "missed");
			r = runElement(shoot);
			if (r != kExecDone)
				break;
			won = hit;
		}
		updateMusic();
		g_system->delayMillis(5);
	}
	dec.close();
	mask.close();
	unmountPuzzleLibraries();
	if (won && r == kExecDone)
		r = runNamedHandler("win");
	return r;
}

// bd_win 0x434ee0 (do_function 77): the final confrontation in L22. The
// cinematic p77\cin622b plays centred; from frame 4905 the crosshair appears
// and a click on one of three hotspots (laid out from the 600x300 view origin)
// runs shoot_nothing, shoot_winslow or shoot_dahlia. If the movie ends with
// no shot, times_up runs. The cinematic cannot be skipped.
ExecResult BlackDahliaEngine::finalShowdown() {
	Common::String name = resolveMovieName("puzzle\\p77\\cin622b.ssk");
	Common::SeekableReadStream *s = name.empty() ? nullptr : openFile(name);
	Video::SmackerDecoder dec;
	if (!s || !dec.loadStream(s)) {
		delete s;
		warning("Showdown: cannot open the cinematic");
		return runNamedHandler("times_up");
	}
	debugC(1, kDebugVideo, "Showdown movie %s: %d frames", name.c_str(), dec.getFrameCount());
	const int vx = (kScreenWidth - 600) / 2, vy = (kScreenHeight - 300) / 2;
	static const struct { int dy, dx, h, w; const char *handler; } kSpots[] = {
		{ 0x2d, 0x145, 0x92, 0x50, "shoot_winslow" },
		{ 0x28, 0x1a9, 0x92, 0x26, "shoot_dahlia" },
		{ 0, 0, 300, 300, "shoot_nothing" },
	};
	Common::Array<PalImage *> cursor;
	PalImage *cross = new PalImage();
	if (loadImage("puzzle\\p77\\croshair.bbm", *cross) || loadImage("croshair.bbm", *cross)) {
		cross->keyColor = *(const byte *)cross->surf.getBasePtr(0, 0);
		cursor.push_back(cross);
	} else {
		delete cross;
	}
	int x = (kScreenWidth - dec.getWidth()) / 2, y = (kScreenHeight - dec.getHeight()) / 2;
	dec.setSoundType(Audio::Mixer::kSFXSoundType);
	dec.start();
	if (!_view.hasCloseup || _view.closeup.w != kScreenWidth)
		_view.closeup.create(kScreenWidth, kScreenHeight, _format);
	_view.closeup.clear(_format.RGBToColor(0, 0, 0));
	_view.hasCloseup = true;
	_view.hasPano = false;
	bool armed = false;
	const char *shot = nullptr;
	ExecResult r = kExecDone;
	while (!shouldStop() && !dec.endOfVideo()) {
		if (dec.needsUpdate()) {
			const Graphics::Surface *f = dec.decodeNextFrame();
			if (f)
				blitFrame(_view.closeup, f, dec.getPalette(), x, y);
			if (!armed && dec.getCurFrame() >= 0x1329 - 1) {
				armed = true;
				if (!cursor.empty())
					setCustomCursor(cursor);
			}
		}
		renderFrame();
		CursorMan.showMouse(armed);
		updateScreen();
		pollEvents();
		if (_restoring) {
			r = kExecLoad;
			break;
		}
		if (armed && _clicked) {
			for (uint i = 0; i < ARRAYSIZE(kSpots) && !shot; i++) {
				const Common::Rect rc(vx + kSpots[i].dx, vy + kSpots[i].dy,
					vx + kSpots[i].dx + kSpots[i].w, vy + kSpots[i].dy + kSpots[i].h);
				if (rc.contains(_mouse))
					shot = kSpots[i].handler;
			}
			if (shot)
				break;
		}
		updateMusic();
		g_system->delayMillis(5);
	}
	debugC(1, kDebugVideo, "Showdown movie stopped at frame %d of %d (%dx%d)", dec.getCurFrame(), dec.getFrameCount(), dec.getWidth(), dec.getHeight());
	dec.close();
	for (uint i = 0; i < cursor.size(); i++)
		delete cursor[i];
	clearCustomCursor();
	setCursor(0);
	updateCursor(true);
	if (r != kExecDone || shouldStop())
		return r;
	debugC(1, kDebugScript, "Showdown: %s", shot ? shot : "times_up");
	return runNamedHandler(shot ? shot : "times_up");
}

// bd_win 0x42d718 (do_function 52, E16): the sliding tray in Bud's trunk.
// p52\e16dr.smk holds the tray in 10 positions and e16hs.smk the matching
// masks (key 255). Both sit at (96, 204) in the closeup; the mask is a
// hotspot above the scene's own, so a covered item cannot be clicked.
// Dragging moves the tray one position per 25 pixels (right = towards
// frame 0). It starts at the last frame, or at frame 0 when a closeup that
// sets flag 301 returns.
void BlackDahliaEngine::clearTray() {
	for (uint i = 0; i < _trayFrames.size(); i++) {
		_trayFrames[i].free();
		_trayMasks[i].free();
	}
	_trayFrames.clear();
	_trayMasks.clear();
	_trayPals.clear();
	_trayPc = 0;
}

void BlackDahliaEngine::startTray() {
	clearTray();
	if (!mountPuzzleLibrary("p52\\puzzle.pl"))
		return;
	Common::SeekableReadStream *ds = openFile("e16dr.smk");
	Common::SeekableReadStream *ms = openFile("e16hs.smk");
	Video::SmackerDecoder dr, hs;
	if (!ds || !ms || !dr.loadStream(ds) || !hs.loadStream(ms)) {
		unmountPuzzleLibraries();
		warning("Tray: cannot open e16dr.smk / e16hs.smk");
		return;
	}
	dr.start();
	hs.start();
	while (!dr.endOfVideo() && !hs.endOfVideo()) {
		const Graphics::Surface *f = dr.decodeNextFrame();
		const Graphics::Surface *m = hs.decodeNextFrame();
		if (!f || !m)
			break;
		_trayFrames.push_back(Graphics::Surface());
		_trayFrames.back().copyFrom(*f);
		_trayMasks.push_back(Graphics::Surface());
		_trayMasks.back().copyFrom(*m);
		_trayPals.push_back(Common::Array<byte>(dr.getPalette(), 768));
	}
	dr.close();
	hs.close();
	unmountPuzzleLibraries();
	if (_trayFrames.empty())
		return;
	_trayPc = _scene.pc;
	_trayPos = _trayFrames.size();
	drawTray();
}

void BlackDahliaEngine::drawTray() {
	if (!_trayPc || _trayPc != _scene.pc || _trayFrames.empty() || !_view.hasCloseup)
		return;
	const uint f = MIN<uint>(_trayPos, _trayFrames.size() - 1);
	blitFrame(_view.closeup, &_trayFrames[f], _trayPals[f].data(), kTrayX, kTrayY);
}

bool BlackDahliaEngine::trayAt(const Common::Point &p) const {
	if (!_trayPc || _trayPc != _scene.pc || _trayMasks.empty() || _inInventory)
		return false;
	const Graphics::Surface &m = _trayMasks[MIN<uint>(_trayPos, _trayMasks.size() - 1)];
	const int x = p.x - kTrayX, y = p.y - kTrayY;
	return x >= 0 && y >= 0 && x < m.w && y < m.h && *(const byte *)m.getBasePtr(x, y) != 255;
}

void BlackDahliaEngine::trayReturned() {
	// a nested closeup came back: the tray is reset from flag 301
	if (!_trayPc || _trayPc != _scene.pc)
		return;
	_trayPos = flag(301) ? 0 : _trayFrames.size();
	drawTray();
}

void BlackDahliaEngine::dragTray() {
	const int count = _trayFrames.size();
	const int startX = _mouse.x, base = count - _trayPos;
	while (!shouldStop() && (g_system->getEventManager()->getButtonState() & Common::EventManager::LBUTTON)) {
		const int pos = count - CLIP(base + (_mouse.x - startX) / 25, 0, count);
		if (pos != (int)_trayPos) {
			_trayPos = pos;
			drawTray();
		}
		renderFrame();
		updateScreen();
		pollEvents();
		updateMusic();
		g_system->delayMillis(10);
	}
}

} // End of namespace BlackDahlia
