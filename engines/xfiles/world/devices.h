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

#ifndef XFILES_WORLD_DEVICES_H
#define XFILES_WORLD_DEVICES_H

#include "xfiles/world/types.h"

namespace XFiles {

class World;

/**
 * Port of the types / free functions of Shiloh `world/devices.rs` (H165–H174; static decode, NOT traced): PDA / phone
 * inventory clicks, the phone's dialling, the PDA Enable, held objects, the inventory panel, the top-right menu object,
 * right click and key focus. The `World` and `Runner` methods of devices.rs are declared in world.h / run.h and
 * implemented in devices.cpp. File-local in devices.cpp: PDA_VALUE, VAR_DISABLE_PDA, VAR_LONE_GUNMEN,
 * PHONE_CARDS_ITEM, AREA, BAD_NUMBER, REFUSAL_BY_FIRST_DIGIT, INCOMPLETE, RING, LONE_GUNMEN, PHONE_KEYS, PHONE_SEND,
 * HELD_TOOLS, `right(s, n)`, `inside(rect, x, y)`.
 */

/** VCInventory objIds of the PDA and the phone */
const uint32 PDA = 0x442b;
const uint32 PHONE = 0x442f;
/** "Pref_cInventory (H=hide,V=visible)" (an app preference) */
const uint32 VAR_PREF_INVENTORY = 0x3d7;
/** the phone's display item */
const uint32 PHONE_DISPLAY = 0x9a59;
/** Owner ids of the engine objects without an HDB record (H169 kind 0x1a, H170 kind 0x11) */
const uint32 MENU_OWNER = 0xffffff1a;
const uint32 PANEL_OWNER = 0xffffff11;
/** H450: the held gun (kind 0x18, type 7) as a click target */
const uint32 GUN_OWNER = 0xffffff18;
/** H452: a playing video player (kind 0x1b) as a click target */
const uint32 VIDEO_OWNER = 0xffffff1b;
/** H2170: the held camera (kind 0x18, type 2) as a click target */
const uint32 CAMERA_OWNER = 0xffffff1c;
/** H404 / H407: the screens the menu opens (save, load, options, help) */
const Arr<uint32, 4> MENU_SCREENS = {0x14269, 0x142ca, 0xc24a, 0xc51c};
/** H169: kind 0x1a rect — top band */
const Arr<int16, 4> MENU_RECT = {501, 0, 640, 34};
/** H156 / H170: kind 0x11 rect — bottom band */
const Arr<int16, 4> PANEL_RECT = {0, 420, 640, 480};

/** Requests of the world to the runner (state the runner owns: selection, panel) — Rust enum with data. */
struct DevReq {
	enum Tag {
		/** the selection cleared: the selection's cursor object removed, nothing selected */
		kDevDeselect,
		/** DeselectInv(item) with a held object: deselect if item = 0 or the selection is `item` */
		kDevDeselectIf,
		/** the inventory panel (kind 0x11) gets state 0 */
		kDevPanelHide,
		/** H451: the tool comment (AssetRef, CharView) — its player 2000 ms from now */
		kDevToolComment,
		/** H821: the gun's shot played to its end, then the CharView refusal player of this AssetRef posted */
		kDevGunShotThenPlayer,
		/** H734: SelectInv(item) — held object dropped, panel shown, a click command on the inventory object posted */
		kDevSelectInv,
		/** H736: SelectInv again on the held object's item (SetFLightProps with value 8) */
		kDevReselectHeld,
		/** H890: every running timer paused (periodic: the delay becomes its period; one-shot: the time remaining) */
		kDevTimersPause
	} tag;
	/** DeselectIf(item), SelectInv(item) */
	uint32 item;
	/** ToolComment(asset, charView), GunShotThenPlayer(asset) */
	uint32 asset, charView;
	DevReq() : tag(kDevDeselect), item(0), asset(0), charView(0) {}
	bool operator==(const DevReq &o) const { return tag == o.tag && item == o.item && asset == o.asset && charView == o.charView; }
	static DevReq Deselect() { return DevReq(); }
	static DevReq DeselectIf(uint32 item_) { DevReq r; r.tag = kDevDeselectIf; r.item = item_; return r; }
	static DevReq PanelHide() { DevReq r; r.tag = kDevPanelHide; return r; }
	static DevReq ToolComment(uint32 asset_, uint32 cv_) { DevReq r; r.tag = kDevToolComment; r.asset = asset_; r.charView = cv_; return r; }
	static DevReq GunShotThenPlayer(uint32 asset_) { DevReq r; r.tag = kDevGunShotThenPlayer; r.asset = asset_; return r; }
	static DevReq SelectInv(uint32 item_) { DevReq r; r.tag = kDevSelectInv; r.item = item_; return r; }
	static DevReq ReselectHeld() { DevReq r; r.tag = kDevReselectHeld; return r; }
	static DevReq TimersPause() { DevReq r; r.tag = kDevTimersPause; return r; }
};

/** Native device state (globals of XFiles.exe). Rust `Devices::default()` = the default constructor. */
struct Devices {
	/** the phone number buffer (string variable 0xa3e "IFL_scPhoneNumber"; the core keeps strings natively) */
	Common::String number;
	/** a phone-book card is shown (the next digit starts a new number) */
	bool cardShown;
	// --- private in Rust ---
	Common::Array<uint32> cards;
	uint cardIndex;
	// --- public in Rust ---
	/** input (H165): a player shows a video (non-empty display rect) — the PDA is refused */
	bool videoVisible;
	/** H168 / H171: a held object (kind 0x18) exists, with its type */
	Opt<byte> held;
	/** H174: the focused InterfaceItem (SetIItemFocus) and the last key code */
	Opt<uint32> focus;
	Opt<uint32> key;
	/** inventory objects activated and not deactivated (activation order) */
	Common::Array<uint32> invActive;
	Common::Array<DevReq> requests;
	/** H890: the PDA click paused the timers; they resume after a scheduler pass that ends with no layout shown */
	bool pdaPaused;
	/** H1040: SetLBoxTint(r, g, b) sets the renderer's tint slot 0; ClearLBoxTint empties it (movies x colour / 255) */
	Opt<Arr<byte, 3> > lboxTint;
	/** H93 / H1042: SetFLightProps' three values (n = 2; c1 = 'O'; c2: 'B' 0, 'D' 2, else 1); all 0 until the first call
	 * or a Load (H1603: saved in the VCGameState record) */
	Arr<byte, 3> flight;
	/** H1603: `flight` was set (a SetFLightProps or a Load) — a save writes it then, else keeps the base save's bytes */
	bool flightKnown;
	/** H1772 / H1773: the held object draws its overlay (binoculars' mask: `binocKind` 0; camera viewfinder:
	 * iCurrViewSpecial != 1), decided at the selection */
	bool heldOverlay;
	Devices() : cardShown(false), cardIndex(0), videoVisible(false), pdaPaused(false), flightKnown(false), heldOverlay(false) {}
};

/** What a dialled number does (H166) — Rust enum with data. */
struct Dialled {
	enum Tag {
		/** more than 11 characters: the bad-number recording */
		kDialTooLong,
		/** 10 characters outside the local area: the long-distance recording */
		kDialLongDistance,
		/** the Lone Gunmen's number before they may be called: the bad-number recording */
		kDialBarred,
		/** a phone-book entry: its (trigger, action list) become the call, and the phone rings: Listed(trigger, list) */
		kDialListed,
		/** no entry: the refusal recording with this index: Unlisted(index) */
		kDialUnlisted
	} tag;
	uint32 trigger, list;
	uint index;
	Dialled() : tag(kDialTooLong), trigger(0), list(0), index(0) {}
	bool operator==(const Dialled &o) const { return tag == o.tag && trigger == o.trigger && list == o.list && index == o.index; }
	static Dialled TooLong() { return Dialled(); }
	static Dialled LongDistance() { Dialled d; d.tag = kDialLongDistance; return d; }
	static Dialled Barred() { Dialled d; d.tag = kDialBarred; return d; }
	static Dialled Listed(uint32 trigger_, uint32 list_) { Dialled d; d.tag = kDialListed; d.trigger = trigger_; d.list = list_; return d; }
	static Dialled Unlisted(uint index_) { Dialled d; d.tag = kDialUnlisted; d.index = index_; return d; }
};

/** What the in-game menu (H169) does next — its seven items (H404: rects (472, y)–(638, y + 36) from the top; FUN_004978a0). */
enum MenuChoice {
	/** "New": a new game (in a running game the save question first — the front-end's) */
	kMenuNew,
	kMenuLoad,
	kMenuSave,
	/** "Return": back to the game */
	kMenuResume,
	/** "Options": the preferences loaded, then layout 0xc24a shown */
	kMenuOptions,
	/** "Help": layout 0xc51c shown */
	kMenuHelp,
	/** "Quit": the front-end ends the program */
	kMenuQuit
};

/** The binoculars' kind (the original's view switch FUN_0051bc70, kept in the binocular object) for RegViewSpecial's value: 1 for 0x4cc / 0x4d4 / 0x14953, 2 for 1 ... */
byte binocKind(Opt<int32> special);
/** The numbers of the phone's table (the exe's table 0x656040 text AssetRefs, `Hdb::exe.phones`, then the Lone Gunmen's) as `PhoneSend` compares them — a data aid ... */
Common::Array<Common::String> phoneNumbers(const World &w);
/** Text of a text AssetRef (f40 & 7 = 4): blob `[n][n decimal digits = length][text]…`; None for other assets (the original gives "" for them). */
Opt<Common::String> assetText(const World &w, uint32 asset);
/** [`asset_text`] with `strings` as the string table laid over the HDB's own (None: the HDB's alone; H2390) */
Opt<Common::String> assetTextIn(const World &w, uint32 asset, const Common::HashMap<uint32, Common::String> *strings);
/** Classify a dialled `number`. `book` = the exe's phone book (number text AssetRef, trigger, action list), `text` = an AssetRef's text, `lone_gunmen_ok` = the ... */
Dialled dial(Slice<Tup3<uint32, uint32, uint32> > book, const Common::String &number, FnRef<Common::String(uint32)> text, bool loneGunmenOk);

} // End of namespace XFiles

#endif
