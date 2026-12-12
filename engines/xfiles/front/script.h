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
 * Portions ported from Shiloh (https://github.com/Asterber/shiloh, commit e3dfde0),
 * Copyright (c) 2026 The Shiloh contributors, licensed MIT OR Apache-2.0.
 * See engines/xfiles/SHILOH-LICENSE-MIT.txt. Changed: translated from Rust to C++ for ScummVM.
 */

#ifndef XFILES_FRONT_SCRIPT_H
#define XFILES_FRONT_SCRIPT_H

#include "xfiles/world/types.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/script.rs`: scripted user input for headless frame dumps and UI tests: the step syntax of the
 * research planner's `--steps` (`p:X,Y` hover + click, `h:X,Y,OWNER` click at X,Y whose target OWNER (hex) is given by
 * hand, `m:X,Y` pointer move, `r:X,Y` right click, `o:OWNER` click by owner (hex), `k:VK` one key, `t:TEXT` one key per
 * character, `a:C` Alt+C / `A:C` Shift+Alt+C for a letter or digit C — H2060's Alt hotkeys). Display aid only — every
 * step goes through the same Session / Runner input calls the window uses.
 *
 * Renamed: enum `Input` -> ScriptInput, `parse` -> scriptParse, `apply` -> scriptApply. File-local in script.cpp:
 * `pt(s)` (-> Opt<Tup2<int32, int32>>), `num(s)` (hex with or without 0x -> Opt<uint32>).
 */

/** One scripted input. Rust `script::Input` (tagged struct; build with the factories). */
struct ScriptInput {
	enum Tag {
		kInputClick, ///< Click(x, y)
		kInputMove,  ///< Move(x, y)
		kInputRight, ///< Right(x, y)
		kInputOwner, ///< Owner(owner)
		kInputHand,  ///< Hand(x, y, owner)
		kInputKey,   ///< Key(vk)
		kInputType,  ///< Type(text)
		/** H2060: an Alt hotkey (virtual-key code, Shift held): Alt(vk, shift) */
		kInputAlt
	} tag;
	int32 x, y;
	uint32 owner;
	uint32 vk;
	Common::String text;
	bool shift;

	ScriptInput() : tag(kInputClick), x(0), y(0), owner(0), vk(0), shift(false) {}
	bool operator==(const ScriptInput &o) const {
		return tag == o.tag && x == o.x && y == o.y && owner == o.owner && vk == o.vk && text == o.text && shift == o.shift;
	}
	bool operator!=(const ScriptInput &o) const { return !(*this == o); }

	static ScriptInput make(Tag t) { ScriptInput i; i.tag = t; return i; }
	static ScriptInput Click(int32 x_, int32 y_) { ScriptInput i = make(kInputClick); i.x = x_; i.y = y_; return i; }
	static ScriptInput Move(int32 x_, int32 y_) { ScriptInput i = make(kInputMove); i.x = x_; i.y = y_; return i; }
	static ScriptInput Right(int32 x_, int32 y_) { ScriptInput i = make(kInputRight); i.x = x_; i.y = y_; return i; }
	static ScriptInput Owner(uint32 o) { ScriptInput i = make(kInputOwner); i.owner = o; return i; }
	static ScriptInput Hand(int32 x_, int32 y_, uint32 o) { ScriptInput i = make(kInputHand); i.x = x_; i.y = y_; i.owner = o; return i; }
	static ScriptInput Key(uint32 vk_) { ScriptInput i = make(kInputKey); i.vk = vk_; return i; }
	static ScriptInput Type(const Common::String &t) { ScriptInput i = make(kInputType); i.text = t; return i; }
	static ScriptInput Alt(uint32 vk_, bool shift_) { ScriptInput i = make(kInputAlt); i.vk = vk_; i.shift = shift_; return i; }
};

/** Rust `script::parse`: parse `"p:105,190;m:300,450;o:4700"`. False (err set) on a bad step. */
bool scriptParse(const Common::String &steps, Common::Array<ScriptInput> &out, Common::String *err = nullptr);

/** Rust `script::apply`: apply one input; the caller settles afterwards (`t:` settles after each key itself). */
void scriptApply(Session &s, const ScriptInput &i);

} // End of namespace XFiles

#endif
