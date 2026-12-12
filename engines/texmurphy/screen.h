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

#ifndef TEXMURPHY_SCREEN_H
#define TEXMURPHY_SCREEN_H

#include "common/array.h"
#include "common/rect.h"
#include "common/str.h"

#include "graphics/surface.h"

namespace Common {
class SeekableReadStream;
}

namespace TexMurphy {

class ExeData;
class TexMurphyEngine;

Common::Array<byte> readAll(Common::SeekableReadStream &stream);

/**
 * The 640x480 screen: the pixels, the palette of the current picture (0xbc81b),
 * the palette the DAC has (0xbcb3b), fades and text.
 */
class Screen {
public:
	Screen(TexMurphyEngine *engine, const ExeData &exe);
	~Screen();

	bool load();

	Graphics::Surface &surface() { return _surface; }
	/** The palette of the current picture, 6 bits for each component. */
	byte *palette() { return _palette; }

	/** Put the palette of the current picture in the DAC (0x2c007). */
	void updatePalette(uint first = 0, uint count = 256);
	/** Take over 8-bit colours that a movie set. */
	void setMoviePalette(const byte *palette, uint first);
	/** 0x156dd: a movie can ask for the colours of the interface with pink. */
	void replacePink();
	/** 0x2bc86 and 0x2bbe0: a step changes every component by up to this value and takes one retrace. */
	void fadeOut(uint first = 0, uint count = 256, int step = 8);
	void fadeIn(uint first = 0, uint count = 256, int step = 8, const char *name = "fade");
	bool isBlack() const;
	/** Step for the next fade in, in place of the given one. */
	void setNextFadeStep(int step) { _nextFadeStep = step; }
	/** 0x2bfac and 0x2bf83. */
	void pushPalette();
	void popPalette();
	/** 0x2bd75: the colour nearest to a 6-bit colour. Colours from skipFirst to skipLast are left out. */
	byte findColor(byte r, byte g, byte b, int skipFirst = 1, int skipLast = 0) const;

	void clear(byte color = 0);
	bool takeCleared() { const bool cleared = _cleared; _cleared = false; return cleared; }
	void fillRect(const Common::Rect &rect, byte color = 0);
	void drawSprite(const byte *data, uint32 size, int x, int y, const Common::Rect *clip = nullptr);
	/** Text with the main font. Colour 0 is not drawn. */
	void drawText(const Common::String &text, int x, int y, const byte *colors, int spacing = 0, const Common::Rect *clip = nullptr);
	uint textWidth(const Common::String &text) const;
	uint textHeight() const;
	uint charWidth(byte c) const;

	/** Copy the pixels to the display. The name identifies the picture in the test log. */
	void present(const Common::String &name);

private:
	uint32 glyphAddress(byte c) const;
	void sendPalette();

	TexMurphyEngine *_engine;
	const ExeData &_exe;
	Graphics::Surface _surface;
	bool _cleared = false; ///< clear() since the last takeCleared()
	byte _palette[256 * 3], _dac[256 * 3];
	Common::Array<Common::Array<byte> > _saved;
	int _nextFadeStep;
};

} // End of namespace TexMurphy

#endif
