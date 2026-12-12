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

#ifndef TEXMURPHY_CONFIG_DIALOG_H
#define TEXMURPHY_CONFIG_DIALOG_H

#include "texmurphy/list_dialog.h"

namespace TexMurphy {

class UAKMGame;

/** The CONFIG screen (0x12794). The parts for the hardware of DOS show what the installed game has. */
class ConfigDialog : public Dialog {
public:
	ConfigDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe);
	/** Returns false for Cancel. */
	bool run() override;

private:
	void load();
	void drawAll();
	/** Draw the boxes to choose one of some values. */
	void drawChoice(uint value, uint count, uint32 handler);
	void drawChoices();
	void printCentered(const Common::String &text, int width);
	void drawDigitalVolume();
	void drawMidiVolume();
	void drawVideoSpeed();
	void step(int &value, int change, uint index, void (ConfigDialog::*redraw)());
	void testVideo();
	void stopSounds();
	void help();
	/** Run the handler of a spot. Returns true when the screen closes. */
	bool handle(uint index);

	UAKMGame &_game;
	Common::Array<byte> _top, _bottom;
	Common::String _drives, _hardware[4];
	uint32 _videoSpeed;
	bool _accepted, _reopen;
};

} // End of namespace TexMurphy

#endif
