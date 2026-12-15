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
 * View effects: glare (op 0x0d), rocking (0x0e), lightning (0x0f), the drift
 * of flags 40-42 and the fades of the time jump.
 */

#include "common/system.h"

#include "jmp3/jmp3.h"

namespace JMP3 {

void JMP3Engine::clearEffects() {
	// FUN_00411e70
	_rockAmount = 0;
	_flashOn = false;
	_flashLevel = -1;
}

void JMP3Engine::updateEffects(int ticks) {
	if (_rockAmount)
		_dirty = true;
	if (flag(40)) {
		// FUN_00415220
		for (int i = 0; i < ticks; i++)
			if (((_ticks - i) & 1) == 0)
				look(_yaw + flag(42) * 0.1f, _pitch + flag(41) * 0.1f);
	}
	if (!_flashOn)
		return;
	// FUN_004124a0
	const int old = _flashLevel;
	if (_flashLeft <= 0 && _ticks >= _flashNext) {
		_flashLeft = _flashTicks = _rnd.getRandomNumberRng(MIN(_flash[4], _flash[5]), MAX(_flash[4], _flash[5]));
		_flashLevel = -1;
	}
	if (_flashLeft > 0) {
		if (_flashLevel < 0 || _flashTicks >= 3 || _rnd.getRandomNumber(10) > 4)
			_flashLevel = _rnd.getRandomNumberRng(MIN(_flash[2], _flash[3]), MAX(_flash[2], _flash[3]));
		_flashLeft -= ticks;
		if (_flashLeft <= 0)
			_flashNext = _ticks + _rnd.getRandomNumberRng(_flash[0] * 30, MAX(_flash[0], _flash[1]) * 30);
	} else {
		_flashLevel = -1;
	}
	if (_flashLevel != old)
		_dirty = true;
}

float JMP3Engine::glareGain() const {
	// FUN_00412170
	float best = 120, gain = 1;
	for (const Glare &g : _glares) {
		int x, y;
		if (!_view.panoToView(g.x, g.y, x, y))
			continue;
		const float d = sqrtf((float)((x - 320) * (x - 320) + (y - 140) * (y - 140)));
		if (d < best) {
			best = d;
			gain = g.size * 0.01f - (g.size * 0.01f - 1) * d / 120;
		}
	}
	return gain;
}

void JMP3Engine::viewEffects(const Common::Rect &r) {
	// FUN_00415f30: gain, then white, then black
	float gain = 1;
	int white = _white;
	if (!_flat && !_still) {
		gain = glareGain();
		if (_flashLevel >= 100)
			gain *= _flashLevel * 0.01f;
		else if (_flashLevel >= 0)
			white = MAX(white, _flashLevel);
	}
	if (gain == 1 && !white && !_fade)
		return;
	byte lut[256];
	for (int i = 0; i < 256; i++) {
		float v = MIN(255.0f, i * gain);
		v += (255 - v) * CLIP(white, 0, 100) / 100;
		lut[i] = (byte)(v * (100 - CLIP(_fade, 0, 100)) / 100);
	}
	for (int y = r.top; y < r.bottom; y++) {
		for (int x = r.left; x < r.right; x++) {
			uint8 cr, cg, cb;
			_format.colorToRGB(_screen.getPixel(x, y), cr, cg, cb);
			_screen.setPixel(x, y, _format.RGBToColor(lut[cr], lut[cg], lut[cb]));
		}
	}
}

} // End of namespace JMP3
