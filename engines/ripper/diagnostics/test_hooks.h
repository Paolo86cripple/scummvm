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

#ifndef RIPPER_DIAGNOSTICS_TEST_HOOKS_H
#define RIPPER_DIAGNOSTICS_TEST_HOOKS_H

#include "common/array.h"
#include "common/str.h"

namespace Ripper {

// State that engine loops publish for the test script driver. All of it is inert without "ripper_test".
struct TestHooks {
	static bool active;
	static bool autosolve;
	/** Slot for the game's own Save and Restore buttons in scripted runs (no dialog), or -1. */
	static int saveSlot;
	static bool textPending;
	static Common::String expectedText;
	static uint engineScene;
	static bool mapOpen;
	static bool inCallback;
	static Common::Array<Common::String> mapNames;
	static bool inventoryOpen;
	static Common::String inventoryLabel;
};

} // End of namespace Ripper

#endif // RIPPER_DIAGNOSTICS_TEST_HOOKS_H
