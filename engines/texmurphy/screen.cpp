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

#include "texmurphy/screen.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/texmurphy.h"

#include "common/endian.h"
#include "common/stream.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "graphics/paletteman.h"

namespace TexMurphy {

enum {
	kWidth = 640,
	kHeight = 480,
	kSpriteHeaderSize = 0x10,
	kFont = 0x8a5b4, ///< u8 characters, u8 bits per pixel, u8 height, then a pointer for each character from 0x20.
	kFontHeaderSize = 3,
	kSavedPalettes = 4,
	kInterfaceColors = 0x99f0c,
	kCaptionColor = 12,
	kCaptionColors = 5
};

Common::Array<byte> readAll(Common::SeekableReadStream &stream) {
	Common::Array<byte> data(stream.size());
	stream.seek(0);
	data.resize(stream.read(data.data(), data.size()));
	return data;
}

Screen::Screen(TexMurphyEngine *engine, const ExeData &exe) : _engine(engine), _exe(exe), _nextFadeStep(0) {
	memset(_palette, 0, sizeof(_palette));
	memset(_dac, 0, sizeof(_dac));
	_surface.create(kWidth, kHeight, Graphics::PixelFormat::createFormatCLUT8());
}

Screen::~Screen() {
	_surface.free();
}

bool Screen::load() {
	return _exe.u8(kFont) == 0xe0 && _exe.u8(kFont + 1) == 4 && _exe.u8(kFont + 2) == 13;
}

void Screen::sendPalette() {
	byte palette[256 * 3];
	for (uint i = 0; i < sizeof(palette); i++)
		palette[i] = _dac[i] << 2 | _dac[i] >> 4;
	g_system->getPaletteManager()->setPalette(palette, 0, 256);
}

void Screen::updatePalette(uint first, uint count) {
	memcpy(_dac + first * 3, _palette + first * 3, count * 3);
	sendPalette();
}

void Screen::setMoviePalette(const byte *palette, uint first) {
	for (uint i = first * 3; i < sizeof(_palette); i++)
		_palette[i] = palette[i] >> 2;
	if (!first)
		replacePink();
	updatePalette(first, 256 - first);
}

void Screen::replacePink() {
	for (uint i = kCaptionColor; i < kCaptionColor + kCaptionColors; i++) {
		const byte *color = _palette + i * 3;
		if (color[0] == 0x3f && (color[1] == 2 || !color[1]) && color[2] == 0x3f) {
			memcpy(_palette + kCaptionColor * 3, _exe.data(kInterfaceColors + kCaptionColor * 3, kCaptionColors * 3), kCaptionColors * 3);
			return;
		}
	}
}

bool Screen::isBlack() const {
	for (uint i = 0; i < sizeof(_dac); i++) {
		if (_dac[i])
			return false;
	}
	return true;
}

void Screen::fadeOut(uint first, uint count, int step) {
	while (!_engine->shouldQuit()) {
		bool changed = false;
		for (uint i = first * 3; i < (first + count) * 3; i++) {
			if (_dac[i]) {
				changed = true;
				_dac[i] = MAX(_dac[i] - step, 0);
			}
		}
		if (!changed)
			break;
		sendPalette();
		_engine->waitRetrace();
	}
}

void Screen::fadeIn(uint first, uint count, int step, const char *name) {
	if (_nextFadeStep)
		step = _nextFadeStep;
	_nextFadeStep = 0;
	memset(_dac + first * 3, 0, count * 3);
	for (int level = step; !_engine->shouldQuit(); level += step) {
		bool changed = false;
		for (uint i = first * 3; i < (first + count) * 3; i++) {
			if (_dac[i] != _palette[i]) {
				changed = true;
				_dac[i] = MIN<int>(_dac[i] + step, _palette[i]);
			}
		}
		if (!changed)
			break;
		sendPalette();
		present(Common::String::format("%s-%d", name, MIN(level, 63)));
		_engine->waitRetrace();
	}
}

void Screen::pushPalette() {
	if (_saved.size() == kSavedPalettes)
		_saved.pop_back();
	_saved.push_back(Common::Array<byte>(_palette, sizeof(_palette)));
}

void Screen::popPalette() {
	if (_saved.empty())
		return;
	memcpy(_palette, _saved.back().data(), sizeof(_palette));
	_saved.pop_back();
}

byte Screen::findColor(byte r, byte g, byte b, int skipFirst, int skipLast) const {
	uint best = 0xffff;
	byte found = 0;
	for (int i = 0; i < 256; i++) {
		if (i >= skipFirst && i <= skipLast)
			continue;
		// 0x2bd14: the largest difference, then a quarter of the others.
		uint d = ABS(_palette[i * 3] - r), d1 = ABS(_palette[i * 3 + 1] - g), d2 = ABS(_palette[i * 3 + 2] - b);
		d = d > d1 ? d + (d1 >> 2) : d1 + (d >> 2);
		d = d > d2 ? d + (d2 >> 2) : d2 + (d >> 2);
		if (d <= best) {
			best = d;
			found = i;
			if (!d)
				break;
		}
	}
	return found;
}

void Screen::clear(byte color) {
	_cleared = true;
	memset(_surface.getPixels(), color, kWidth * kHeight);
}

void Screen::fillRect(const Common::Rect &rect, byte color) {
	_surface.fillRect(rect, color);
}

void Screen::drawSprite(const byte *data, uint32 size, int x, int y, const Common::Rect *clip) {
	Common::Rect area(kWidth, kHeight);
	if (clip)
		area.clip(*clip);
	if (size < kSpriteHeaderSize)
		return;
	const byte *end = data + size;
	const int height = READ_LE_UINT16(data + 4);
	data += kSpriteHeaderSize;
	for (int row = 0; row < height && end - data >= 4; row++) {
		const int skip = READ_LE_UINT16(data), count = READ_LE_UINT16(data + 2);
		data += 4;
		if (end - data < count)
			return;
		for (int i = 0; i < count; i++) {
			const int px = x + skip + i, py = y + row;
			if (data[i] && area.contains(px, py))
				*(byte *)_surface.getBasePtr(px, py) = data[i];
		}
		data += count;
	}
}

uint32 Screen::glyphAddress(byte c) const {
	return c < 0x20 ? 0 : _exe.pointer(kFont + kFontHeaderSize + (c - 0x20) * 4);
}

uint Screen::charWidth(byte c) const {
	// 0x1e7df: the characters overlap by one pixel column ([0x8a1d1] is -1).
	return c < 0x20 ? 0 : _exe.u8(glyphAddress(c)) - 1;
}

uint Screen::textHeight() const {
	return _exe.u8(kFont + 2);
}

uint Screen::textWidth(const Common::String &text) const {
	uint width = 0;
	for (uint i = 0; i < text.size(); i++)
		width += charWidth(text[i]);
	return width;
}

void Screen::drawText(const Common::String &text, int x, int y, const byte *colors, int spacing, const Common::Rect *clip) {
	Common::Rect area(kWidth, kHeight);
	if (clip)
		area.clip(*clip);
	const int height = _exe.u8(kFont + 2);
	for (uint i = 0; i < text.size(); i++) {
		const byte c = text[i];
		const uint32 glyph = glyphAddress(c);
		if (!glyph)
			continue;
		const int width = _exe.u8(glyph);
		const int pitch = (width + 1) / 2;
		const byte *src = _exe.data(glyph + 1, pitch * height);
		for (int py = 0; py < height; py++, src += pitch) {
			for (int px = 0; px < width; px++) {
				const byte pixel = (px & 1) ? src[px / 2] & 15 : src[px / 2] >> 4;
				if (pixel < 5 && colors[pixel] && area.contains(x + px, y + py))
					*(byte *)_surface.getBasePtr(x + px, y + py) = colors[pixel];
			}
		}
		x += width - 1 + spacing;
	}
}

void Screen::present(const Common::String &name) {
	g_system->copyRectToScreen(_surface.getPixels(), _surface.pitch, 0, 0, kWidth, kHeight);
	_engine->frameShown(name);
}

} // End of namespace TexMurphy
