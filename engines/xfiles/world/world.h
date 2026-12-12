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

#ifndef XFILES_WORLD_WORLD_H
#define XFILES_WORLD_WORLD_H

#include "common/ptr.h"
#include "xfiles/hdb.h"
#include "xfiles/world/action.h"
#include "xfiles/world/ai.h"
#include "xfiles/world/computer.h"
#include "xfiles/world/dbox.h"
#include "xfiles/world/devices.h"
#include "xfiles/world/h76.h"
#include "xfiles/world/h89.h"
#include "xfiles/world/icons.h"
#include "xfiles/world/langlayout.h"
#include "xfiles/world/moviehot.h"
#include "xfiles/world/pda.h"
#include "xfiles/world/procs.h"
#include "xfiles/world/shootout.h"
#include "xfiles/world/types.h"
#include "xfiles/world/vars.h"

namespace XFiles {

struct SaveState; // xfiles/save.h (Shiloh save.rs)

/**
 * Port of Shiloh `world/mod.rs`. Headless engine core ("world"): trigger registration, events, the message queue, the
 * action interpreter and view transitions — only rules backed by traces of the original (RE_NOTES §1, C-numbers).
 * Rules that are hypotheses are marked `HYPOTHESIS`, sit behind `Rules` switches, and are named after their RE_NOTES
 * H-number. The world does not invent inputs: user clicks, media ends, and every event whose cause is not a confirmed
 * rule are fed from outside. Everything the world decides is appended to `World::out`.
 */

/** Event codes (the original's event-name table, H44; firing sites C19). Rust `world::event`. */
namespace Event {
const byte MOUSE_CLICK = 0;
const byte DOUBLE_CLICK = 1;
const byte MOUSE_MOVE = 2;
const byte KEY_PRESS = 3;
const byte ROLL_INTO = 4;
const byte ROLL_OUT_OF = 5;
const byte DROP = 6;
const byte TIMER = 7;
const byte ACTIVATION = 8;
const byte DEACTIVATION = 9;
} // End of namespace Event

/** Class ids (RE_NOTES §5.1). Rust `world::class`. */
namespace Cls {
const uint32 TITLE = 0x27;
const uint32 NODE = 0x28;
const uint32 LOCATION = 0x29;
const uint32 VIEWPOINT = 0x2a;
const uint32 VIEW = 0x2b;
const uint32 CHAR_VIEW = 0x2d;
const uint32 CHAR_VIEW_LIST = 0x2e;
const uint32 CONVERSATION = 0x31;
const uint32 CONVERSATION_LIST = 0x32;
const uint32 NAV = 0x33;
const uint32 NAV_LIST = 0x34;
const uint32 ASSET_REF = 0x35;
const uint32 ASSET_REF_LIST = 0x36;
const uint32 EXPLORABLE = 0x37;
const uint32 EXPLORABLE_LIST = 0x38;
const uint32 HOTSPOT = 0x39;
const uint32 CURSOR = 0x3d;
const uint32 ACTION_LIST = 0x42;
const uint32 ENABLED = 0x46;
const uint32 ACTION_ICON = 0x47;
const uint32 GAME_STATE = 0x57;
const uint32 EMOTION_ICON = 0x48;
const uint32 EVIDENCE_ICON = 0x49;
const uint32 INVENTORY = 0x4b;
const uint32 IFACE_LAYOUT = 0x4e;
const uint32 INTERFACE_ITEM = 0x4f;
const uint32 TRIGGER = 0x51;
const uint32 TRIGGER_LIST = 0x52;
} // End of namespace Cls

/** A queued action message (the action + the trigger that posted it). */
struct Msg {
	uint32 action, trigger;
	Msg() : action(0), trigger(0) {}
	Msg(uint32 a, uint32 t) : action(a), trigger(t) {}
	bool operator==(const Msg &o) const { return action == o.action && trigger == o.trigger; }
	bool operator!=(const Msg &o) const { return !(*this == o); }
};

/** Rust `enum PostSrc` (tagged struct; build with the static functions named like the variants). */
struct PostSrc {
	enum Tag {
		/** trigger of `owner` matched the fired event (C19): Event { owner, event } */
		kPostEvent,
		/** type-6 procedure DoActionList run by `action` (C25): Proc { action } */
		kPostProc,
		/** HYPOTHESIS H67: a Load re-posts the save's running timers (VCGameState l154) as type-2 action messages the
		 * engine builds itself (no VCAction record: action id 0, no trigger; FUN_004a1250); not an `act_post` */
		kPostRestore,
		/** HYPOTHESIS H70: a message the engine builds outside the trigger path (no VCAction record: action id 0), e.g.
		 * the main menu's "Load" (type 5 show 0x142ca) */
		kPostEngine
	} tag;
	uint32 owner;
	byte event;
	uint32 action;
	PostSrc() : tag(kPostEngine), owner(0), event(0), action(0) {}
	bool operator==(const PostSrc &o) const { return tag == o.tag && owner == o.owner && event == o.event && action == o.action; }
	bool operator!=(const PostSrc &o) const { return !(*this == o); }
	static PostSrc Event(uint32 owner_, byte event_) { PostSrc s; s.tag = kPostEvent; s.owner = owner_; s.event = event_; return s; }
	static PostSrc Proc(uint32 action_) { PostSrc s; s.tag = kPostProc; s.action = action_; return s; }
	static PostSrc Restore() { PostSrc s; s.tag = kPostRestore; return s; }
	static PostSrc Engine() { return PostSrc(); }
};

/** Rust `enum TransSrc` (every variant but Nav carries `action`). */
struct TransSrc {
	enum Tag {
		/** nav click (C1–C3, C6): Nav { vcnav } */
		kTransNav,
		/** type-4 Set View action (C18) */
		kTransSetView,
		/** type-6 SetStartView (C25) */
		kTransStartView,
		/** HYPOTHESIS H125 (C40): type-6 SwapDisc — travel to another Node / Location / ViewPoint / View */
		kTransSwapDisc,
		/** HYPOTHESIS H183: type-6 CharTeleport — to another View of the current Node where the clicked character is */
		kTransCharTeleport
	} tag;
	uint32 vcnav;
	uint32 action;
	TransSrc() : tag(kTransNav), vcnav(0), action(0) {}
	bool operator==(const TransSrc &o) const { return tag == o.tag && vcnav == o.vcnav && action == o.action; }
	bool operator!=(const TransSrc &o) const { return !(*this == o); }
	static TransSrc Nav(uint32 vcnav_) { TransSrc s; s.tag = kTransNav; s.vcnav = vcnav_; return s; }
	static TransSrc SetView(uint32 action_) { TransSrc s; s.tag = kTransSetView; s.action = action_; return s; }
	static TransSrc StartView(uint32 action_) { TransSrc s; s.tag = kTransStartView; s.action = action_; return s; }
	static TransSrc SwapDisc(uint32 action_) { TransSrc s; s.tag = kTransSwapDisc; s.action = action_; return s; }
	static TransSrc CharTeleport(uint32 action_) { TransSrc s; s.tag = kTransCharTeleport; s.action = action_; return s; }
};

/** Rust `enum HotspotSrc`. */
struct HotspotSrc {
	enum Tag {
		/** type-3 Enable of a VCNav of the current View (C16): Enable { action } */
		kHotspotEnable,
		/** built when the new View is activated, enabled VCNavs only (C15, C23): ViewEntry { view } */
		kHotspotViewEntry
	} tag;
	uint32 action;
	uint32 view;
	HotspotSrc() : tag(kHotspotEnable), action(0), view(0) {}
	bool operator==(const HotspotSrc &o) const { return tag == o.tag && action == o.action && view == o.view; }
	bool operator!=(const HotspotSrc &o) const { return !(*this == o); }
	static HotspotSrc Enable(uint32 action_) { HotspotSrc s; s.tag = kHotspotEnable; s.action = action_; return s; }
	static HotspotSrc ViewEntry(uint32 view_) { HotspotSrc s; s.tag = kHotspotViewEntry; s.view = view_; return s; }
};

/**
 * Rust `enum RegCause` (tagged struct). Field per Rust field name: `action`, `view`, `layout`, `of`, `charView`, `list`,
 * `conv`, `load`; Explorable's `action: Option<u32>` is `optAction`.
 */
struct RegCause {
	enum Tag {
		kRegTransitionView,
		/** HYPOTHESIS H50: ViewPoint of a View = the VCViewPoint whose list contains it */
		kRegViewPoint,
		kRegNavHotspot,
		/** HYPOTHESIS H48: type-1 plays the first enabled AssetRef of the list { action } */
		kRegPlayAsset,
		kRegStartNode,
		kRegStartLocation,
		/** HYPOTHESIS H125 (C40): SwapDisc builds the new Node and Location runtime objects { action } */
		kRegTravelNode,
		kRegTravelLocation,
		/** HYPOTHESIS H53: background AssetRef of the current View { view } */
		kRegBackground,
		/** HYPOTHESIS H58: type-5 show creates the VCIFaceLayout's runtime object (TL 0) { action } */
		kRegIfaceLayout,
		/** HYPOTHESIS H58: an enabled VCInterfaceItem of a layout being activated (TL f48) { layout } */
		kRegIfaceItem,
		/** HYPOTHESIS H58/H60: AssetRef of an activated InterfaceItem (f44) or EmotionIcon (f30, f2c, f3c) — first enabled
		 * element of the list (the same chooser as type 1 / H48) { of } */
		kRegObjectAsset,
		/** HYPOTHESIS H101: a type-3 Enable of a VCInventory builds its runtime object (TL f40) { action } */
		kRegInventoryEnable,
		/** HYPOTHESIS H60: PreloadEmIcon(icon) creates the VCEmotionIcon's runtime object (TL f40) { action } */
		kRegEmotionIcon,
		/** HYPOTHESIS H203–H206: a type-3 Enable builds an icon object (classes 0x47–0x4a, common icon base; TL f40) { action } */
		kRegIconEnable,
		/** HYPOTHESIS H700 (static; FUN_00435d90): the dialogue box's state 1 builds every enabled IdeaIcon of its
		 * CharView's f4c IdeaMapList { charView } */
		kRegBoxIdea,
		/** HYPOTHESIS H55: VCExplorable of the current View's f38 list (TL f44): `optAction` = None at the View's
		 * activation (every enabled member), Some = a type-3 Enable turned it on */
		kRegExplorable,
		/** HYPOTHESIS H66: SetStartView creates the start's icon objects (VCInventory 0x4b, VCEmotionIcon 0x48,
		 * VCActionIcon 0x47, load only VCEvidenceIcon 0x49; FUN_00477940); `load` = from the save's lists { action, load } */
		kRegStartIcon,
		/** HYPOTHESIS H67: a Load re-creates the media players of the save's VCGameState l64 list (posted by the
		 * start-icon builder; the AssetRef registers when it is dispatched). HYPOTHESIS H69: application start (plays
		 * 0xf3d6, builds the cursors; FUN_0041b060) */
		kRegStartup,
		/** HYPOTHESIS H71: game start FUN_0048cd70 (new game and Load) */
		kRegGameStart,
		/** { action } */
		kRegRestoredPlayer,
		/** HYPOTHESIS H74: an enabled VCCharView of the activated View's f30 VCCharViewList (TL f54), built by the View's
		 * activation before the nav-hotspots (FUN_0046d320) { view } */
		kRegCharView,
		/** HYPOTHESIS H74: the CharView's activation builds its media wrapper (owner = the same VCCharView, literal TL 0)
		 * unless the restore window is open (FUN_00436f80) { charView } */
		kRegCharViewPlayer,
		/** HYPOTHESIS H74: the wrapper's command plays the first enabled AssetRef of the CharView's f50 list (the type-1
		 * chooser) through a media player (FUN_00480fe0) { charView } */
		kRegCharViewAsset,
		/** HYPOTHESIS H126: DisplayDBox(CharView) / a Load whose VCGameState names an open box builds the CharView's
		 * VCConversationList (f48) runtime object (TL 0) { charView } */
		kRegDialogBox,
		/** HYPOTHESIS H126: the dialogue box's command builds every enabled VCConversation (class 0x31) of the list
		 * (TL f3c) { list } */
		kRegConversation,
		/** HYPOTHESIS H135: a click on a Conversation line plays the first enabled AssetRef of its f30, then of its f34
		 * (a play sequence of media players, FUN_00486f50) { conv } */
		kRegConversationPlay,
		/** HYPOTHESIS H188: an object a type-6 procedure built (EnableKitIcon: an EvidenceIcon) { action } */
		kRegProc
	} tag;
	uint32 action;
	uint32 view;
	uint32 layout;
	uint32 of;
	uint32 charView;
	uint32 list;
	uint32 conv;
	bool load;
	Opt<uint32> optAction;

	RegCause() : tag(kRegTransitionView), action(0), view(0), layout(0), of(0), charView(0), list(0), conv(0), load(false) {}
	bool operator==(const RegCause &o) const {
		return tag == o.tag && action == o.action && view == o.view && layout == o.layout && of == o.of &&
		       charView == o.charView && list == o.list && conv == o.conv && load == o.load && optAction == o.optAction;
	}
	bool operator!=(const RegCause &o) const { return !(*this == o); }

	static RegCause make(Tag t) { RegCause c; c.tag = t; return c; }
	static RegCause withAction(Tag t, uint32 a) { RegCause c; c.tag = t; c.action = a; return c; }
	static RegCause withCharView(Tag t, uint32 cv) { RegCause c; c.tag = t; c.charView = cv; return c; }
	static RegCause TransitionView() { return make(kRegTransitionView); }
	static RegCause ViewPoint() { return make(kRegViewPoint); }
	static RegCause NavHotspot() { return make(kRegNavHotspot); }
	static RegCause PlayAsset(uint32 action_) { return withAction(kRegPlayAsset, action_); }
	static RegCause StartNode() { return make(kRegStartNode); }
	static RegCause StartLocation() { return make(kRegStartLocation); }
	static RegCause TravelNode(uint32 action_) { return withAction(kRegTravelNode, action_); }
	static RegCause TravelLocation(uint32 action_) { return withAction(kRegTravelLocation, action_); }
	static RegCause Background(uint32 view_) { RegCause c; c.tag = kRegBackground; c.view = view_; return c; }
	static RegCause IfaceLayout(uint32 action_) { return withAction(kRegIfaceLayout, action_); }
	static RegCause IfaceItem(uint32 layout_) { RegCause c; c.tag = kRegIfaceItem; c.layout = layout_; return c; }
	static RegCause ObjectAsset(uint32 of_) { RegCause c; c.tag = kRegObjectAsset; c.of = of_; return c; }
	static RegCause InventoryEnable(uint32 action_) { return withAction(kRegInventoryEnable, action_); }
	static RegCause EmotionIcon(uint32 action_) { return withAction(kRegEmotionIcon, action_); }
	static RegCause IconEnable(uint32 action_) { return withAction(kRegIconEnable, action_); }
	static RegCause BoxIdea(uint32 charView_) { return withCharView(kRegBoxIdea, charView_); }
	static RegCause Explorable(Opt<uint32> action_) { RegCause c; c.tag = kRegExplorable; c.optAction = action_; return c; }
	static RegCause StartIcon(uint32 action_, bool load_) { RegCause c = withAction(kRegStartIcon, action_); c.load = load_; return c; }
	static RegCause Startup() { return make(kRegStartup); }
	static RegCause GameStart() { return make(kRegGameStart); }
	static RegCause RestoredPlayer(uint32 action_) { return withAction(kRegRestoredPlayer, action_); }
	static RegCause CharView(uint32 view_) { RegCause c; c.tag = kRegCharView; c.view = view_; return c; }
	static RegCause CharViewPlayer(uint32 charView_) { return withCharView(kRegCharViewPlayer, charView_); }
	static RegCause CharViewAsset(uint32 charView_) { return withCharView(kRegCharViewAsset, charView_); }
	static RegCause DialogBox(uint32 charView_) { return withCharView(kRegDialogBox, charView_); }
	static RegCause Conversation(uint32 list_) { RegCause c; c.tag = kRegConversation; c.list = list_; return c; }
	static RegCause ConversationPlay(uint32 conv_) { RegCause c; c.tag = kRegConversationPlay; c.conv = conv_; return c; }
	static RegCause Proc(uint32 action_) { return withAction(kRegProc, action_); }
};

/** Rust `h89::QItem` (defined here, after Msg): a queue entry of the world's queue — a message or an engine command. */
struct QItem {
	enum Tag {
		kQMsg, ///< Msg(msg)
		kQCmd  ///< Cmd(cmd)
	} tag;
	XFiles::Msg msg;
	WCmd cmd;
	QItem() : tag(kQMsg) {}
	bool operator==(const QItem &o) const { return tag == o.tag && msg == o.msg && cmd == o.cmd; }
	static QItem Msg(const XFiles::Msg &m) { QItem q; q.tag = kQMsg; q.msg = m; return q; }
	static QItem Cmd(const WCmd &c) { QItem q; q.tag = kQCmd; q.cmd = c; return q; }
};

/**
 * Everything the world decides, in order — Rust `enum Out` as a tagged struct. Fields by Rust field name; where Rust
 * reuses a name with another type the C++ field is renamed: Post.src -> `postSrc`, Transition.src -> `transSrc`,
 * Hotspot.src -> `hotspotSrc`, IconState.state (bool) -> `iconState`, DboxState.state (u8) -> `dboxState`,
 * Command(WCmd) -> `cmd`. Build with the static functions named like the variants: `Out::Fire(owner, ev)`.
 */
struct Out {
	enum Tag {
		/** predicted trigger registration (owner, TL by C20; None = TL rule unknown for the owner class): Reg { owner, tl, cause } */
		kOutReg,
		/** Post { msg, postSrc } */
		kOutPost,
		/** condition of a dispatched action (C21/C22); None = not evaluable (operand kind 1/4): Cond { action, value } */
		kOutCond,
		/** Exec { action, typ } */
		kOutExec,
		/** SetVar { action, result } */
		kOutSetVar,
		/** Transition { view, kind, transSrc } */
		kOutTransition,
		/** Hotspot { vcnav, hotspotSrc } */
		kOutHotspot,
		/** HotspotRemoved { vcnav } */
		kOutHotspotRemoved,
		/** H65: the restore window opens (SetStartView with a saved start; type-0x14 command value 1): Restore { on } */
		kOutRestore,
		/** predicted lifecycle event (C23): Fire { owner, event } */
		kOutFire,
		/** action type the interpreter does not implement (no confirmed rule): UnknownType { action, typ } */
		kOutUnknownType,
		/** HYPOTHESIS H59: type-2 timer action. `start` = Some((ms, periodic)) starts timer `id` (an existing timer with
		 * the same id is killed first), None = the timer `id` is stopped (and pending expirations dropped): Timer { id, start } */
		kOutTimer,
		/** HYPOTHESIS H67: a Load posted the media player of a saved AssetRef; its AssetRef is registered and activated
		 * when the player's command runs (`World::runPlayer`): PlayerPost { asset } */
		kOutPlayerPost,
		/** HYPOTHESIS H100 (mode 3): a type-1/7 stop of `asset`'s player. `known` = the world knows the player exists (a
		 * looping one); the runner also stops a non-looping player in its media FIFO (FUN_0048b8a0): PlayerStop { asset, known } */
		kOutPlayerStop,
		/** HYPOTHESIS H1060: the SwapDisc travel removes every media player (FUN_00493090) — the runner deactivates the
		 * players of its media FIFO */
		kOutTravelStopPlayers,
		/** HYPOTHESIS H68: a click on an EmotionIcon posted the state-0 command of `icon`; it runs `World::iconOff`: IconOff { icon } */
		kOutIconOff,
		/** HYPOTHESIS H203–H206: an icon's state command (queued with the new state): the state handler places it in its
		 * bar on 1 and takes it out on 0 (H150); the world sends only changes: IconState { icon, iconState } */
		kOutIconState,
		/** HYPOTHESIS H74: the CharView media wrapper of `charView` was posted; its command runs `World::charViewPlayer` */
		kOutCharViewPlayer,
		/** HYPOTHESIS H89: an engine command posted at the C24 insert point (closed-loop runner only); it runs
		 * `World::runCmd`: Command(cmd) */
		kOutCommand,
		/** HYPOTHESIS H601: a mouse command at (x, y) queued by the engine (FUN_004cf7e0) — hit-tested when it runs */
		kOutMouseCommand,
		/** HYPOTHESIS H126: the dialogue box (VCConversationList runtime object) was posted; its command runs
		 * `World::dboxRun`: DboxPost { list } */
		kOutDboxPost,
		/** HYPOTHESIS H651: the end of a played line (`conv`) as a queue command behind the last asset's Deactivation
		 * posts; it runs `World::dboxSeqEnd`: DboxSeqEndPost { conv } */
		kOutDboxSeqEndPost,
		/** HYPOTHESIS H922: the box command's closing state-1 command (FUN_004767a0) is a queue command; it runs
		 * `World::dboxShowCmd`: DboxShowPost { list } */
		kOutDboxShowPost,
		/** H160 (replay check): the dialogue box (VCConversationList `list`) gets a state command (FUN_00435d90): 1 =
		 * shown (lines in the talk list), 0 = hidden: DboxState { list, dboxState } */
		kOutDboxState,
		/** HYPOTHESIS H182: EndGame — the game-end object (FUN_00429d60, run by the main loop); `rewind` = the "Try
		 * again" box was offered instead (auto rewind on, the variable was != 0): GameEnd { action, rewind } */
		kOutGameEnd,
		/** HYPOTHESIS H1700: SaveGameState (FUN_004d9450) — the runner takes the rewind snapshot: SaveGameState { action } */
		kOutSaveGameState,
		/** HYPOTHESIS H1703: a shot at movie hotspot `hotspot` froze the game: Freeze { hotspot } */
		kOutFreeze,
		/** HYPOTHESIS H191: ReturnMainMenu / ReturnFromHelp posted a menu object (FUN_0048f670): MainMenu { action } */
		kOutMainMenu,
		/** HYPOTHESIS H403: SaveLoadComit(1) in save mode writes the game as slot `slot` named `name` (FUN_005173a0) —
		 * the front-end writes the file (`save.h`): SaveGame { slot, name } */
		kOutSaveGame,
		/** HYPOTHESIS H403 / H95: SaveLoadComit(1) in load mode loads slot `slot` (FUN_005177e0): LoadGame { slot } */
		kOutLoadGame,
		/** HYPOTHESIS H733: the main loop is busy for `ms` (FadeToBlack's 2000 ms wait FUN_005521c0): no queued command
		 * runs until the game clock has moved on by `ms`: Stall { action, ms } */
		kOutStall,
		/** known action type, but this case has no confirmed rule (e.g. a type-6 procedure): Unimplemented { action, what } */
		kOutUnimplemented
	} tag;

	uint32 owner;          ///< Reg, Fire
	Opt<uint32> tl;        ///< Reg
	RegCause cause;        ///< Reg
	XFiles::Msg msg;       ///< Post
	PostSrc postSrc;       ///< Post
	uint32 action;         ///< Cond, Exec, SetVar, UnknownType, GameEnd, SaveGameState, MainMenu, Stall, Unimplemented
	Opt<bool> value;       ///< Cond
	byte typ;              ///< Exec, UnknownType
	SetResult result;      ///< SetVar
	uint32 view;           ///< Transition
	uint32 kind;           ///< Transition
	TransSrc transSrc;     ///< Transition
	uint32 vcnav;          ///< Hotspot, HotspotRemoved
	HotspotSrc hotspotSrc; ///< Hotspot
	bool on;               ///< Restore
	byte event;            ///< Fire
	byte id;               ///< Timer
	Opt<Tup2<uint32, bool> > start; ///< Timer: (ms, periodic)
	uint32 asset;          ///< PlayerPost, PlayerStop
	bool known;            ///< PlayerStop
	uint32 icon;           ///< IconOff, IconState
	bool iconState;        ///< IconState
	uint32 charView;       ///< CharViewPlayer
	WCmd cmd;              ///< Command
	int32 x, y;            ///< MouseCommand
	uint32 list;           ///< DboxPost, DboxShowPost, DboxState
	uint32 conv;           ///< DboxSeqEndPost
	byte dboxState;        ///< DboxState
	bool rewind;           ///< GameEnd
	uint32 hotspot;        ///< Freeze
	uint slot;             ///< SaveGame, LoadGame
	Common::String name;   ///< SaveGame
	uint32 ms;             ///< Stall
	Common::String what;   ///< Unimplemented

	Out() : tag(kOutTravelStopPlayers), owner(0), action(0), typ(0), view(0), kind(0), vcnav(0), on(false), event(0), id(0),
	        asset(0), known(false), icon(0), iconState(false), charView(0), x(0), y(0), list(0), conv(0), dboxState(0),
	        rewind(false), hotspot(0), slot(0), ms(0) {}
	bool operator==(const Out &o) const {
		return tag == o.tag && owner == o.owner && tl == o.tl && cause == o.cause && msg == o.msg && postSrc == o.postSrc &&
		       action == o.action && value == o.value && typ == o.typ && result == o.result && view == o.view &&
		       kind == o.kind && transSrc == o.transSrc && vcnav == o.vcnav && hotspotSrc == o.hotspotSrc && on == o.on &&
		       event == o.event && id == o.id && start == o.start && asset == o.asset && known == o.known &&
		       icon == o.icon && iconState == o.iconState && charView == o.charView && cmd == o.cmd && x == o.x &&
		       y == o.y && list == o.list && conv == o.conv && dboxState == o.dboxState && rewind == o.rewind &&
		       hotspot == o.hotspot && slot == o.slot && name == o.name && ms == o.ms && what == o.what;
	}
	bool operator!=(const Out &o) const { return !(*this == o); }

	static Out make(Tag t) { Out o; o.tag = t; return o; }
	static Out Reg(uint32 owner_, Opt<uint32> tl_, const RegCause &cause_) {
		Out o = make(kOutReg); o.owner = owner_; o.tl = tl_; o.cause = cause_; return o;
	}
	static Out Post(const XFiles::Msg &msg_, const PostSrc &src_) { Out o = make(kOutPost); o.msg = msg_; o.postSrc = src_; return o; }
	static Out Cond(uint32 action_, Opt<bool> value_) { Out o = make(kOutCond); o.action = action_; o.value = value_; return o; }
	static Out Exec(uint32 action_, byte typ_) { Out o = make(kOutExec); o.action = action_; o.typ = typ_; return o; }
	static Out SetVar(uint32 action_, const SetResult &result_) { Out o = make(kOutSetVar); o.action = action_; o.result = result_; return o; }
	static Out Transition(uint32 view_, uint32 kind_, const TransSrc &src_) {
		Out o = make(kOutTransition); o.view = view_; o.kind = kind_; o.transSrc = src_; return o;
	}
	static Out Hotspot(uint32 vcnav_, const HotspotSrc &src_) { Out o = make(kOutHotspot); o.vcnav = vcnav_; o.hotspotSrc = src_; return o; }
	static Out HotspotRemoved(uint32 vcnav_) { Out o = make(kOutHotspotRemoved); o.vcnav = vcnav_; return o; }
	static Out Restore(bool on_) { Out o = make(kOutRestore); o.on = on_; return o; }
	static Out Fire(uint32 owner_, byte event_) { Out o = make(kOutFire); o.owner = owner_; o.event = event_; return o; }
	static Out UnknownType(uint32 action_, byte typ_) { Out o = make(kOutUnknownType); o.action = action_; o.typ = typ_; return o; }
	static Out Timer(byte id_, Opt<Tup2<uint32, bool> > start_) { Out o = make(kOutTimer); o.id = id_; o.start = start_; return o; }
	static Out PlayerPost(uint32 asset_) { Out o = make(kOutPlayerPost); o.asset = asset_; return o; }
	static Out PlayerStop(uint32 asset_, bool known_) { Out o = make(kOutPlayerStop); o.asset = asset_; o.known = known_; return o; }
	static Out TravelStopPlayers() { return make(kOutTravelStopPlayers); }
	static Out IconOff(uint32 icon_) { Out o = make(kOutIconOff); o.icon = icon_; return o; }
	static Out IconState(uint32 icon_, bool state_) { Out o = make(kOutIconState); o.icon = icon_; o.iconState = state_; return o; }
	static Out CharViewPlayer(uint32 charView_) { Out o = make(kOutCharViewPlayer); o.charView = charView_; return o; }
	static Out Command(const WCmd &cmd_) { Out o = make(kOutCommand); o.cmd = cmd_; return o; }
	static Out MouseCommand(int32 x_, int32 y_) { Out o = make(kOutMouseCommand); o.x = x_; o.y = y_; return o; }
	static Out DboxPost(uint32 list_) { Out o = make(kOutDboxPost); o.list = list_; return o; }
	static Out DboxSeqEndPost(uint32 conv_) { Out o = make(kOutDboxSeqEndPost); o.conv = conv_; return o; }
	static Out DboxShowPost(uint32 list_) { Out o = make(kOutDboxShowPost); o.list = list_; return o; }
	static Out DboxState(uint32 list_, byte state_) { Out o = make(kOutDboxState); o.list = list_; o.dboxState = state_; return o; }
	static Out GameEnd(uint32 action_, bool rewind_) { Out o = make(kOutGameEnd); o.action = action_; o.rewind = rewind_; return o; }
	static Out SaveGameState(uint32 action_) { Out o = make(kOutSaveGameState); o.action = action_; return o; }
	static Out Freeze(uint32 hotspot_) { Out o = make(kOutFreeze); o.hotspot = hotspot_; return o; }
	static Out MainMenu(uint32 action_) { Out o = make(kOutMainMenu); o.action = action_; return o; }
	static Out SaveGame(uint slot_, const Common::String &name_) { Out o = make(kOutSaveGame); o.slot = slot_; o.name = name_; return o; }
	static Out LoadGame(uint slot_) { Out o = make(kOutLoadGame); o.slot = slot_; return o; }
	static Out Stall(uint32 action_, uint32 ms_) { Out o = make(kOutStall); o.action = action_; o.ms = ms_; return o; }
	static Out Unimplemented(uint32 action_, const Common::String &what_) {
		Out o = make(kOutUnimplemented); o.action = action_; o.what = what_; return o;
	}
};

/** The 24 variables of RegPreferences (action 0x7e68's arguments, H81), in argument order. */
const Arr<uint32, 24> PREF_VARS = {
	0x3d4, 0x369, 0x3e0, 0xa0d, 0x3d6, 0x3e1, 0x3e3, 0x3e2, 0x3dc, 0x3d9, 0x3da, 0x3db, 0x3df, 0x3d5, 0x3de, 0x3dd, 0x3d7,
	0x3d0, 0x3d2, 0x3d3, 0x3d1, 0xa0c, 0x1072, 0x13b6,
};

/**
 * C86 (fo-108): the original's registry Preferences where they differ from XFiles.gam — the host Preferences a cold
 * start of the port begins with: Pref_bArtificialIntuition 1, Pref_cAutoSetDepth 'H', Pref_bSubliminalMessages 1,
 * Pref_cFlashlightBeam 'W', Pref_bSkipClips 1, Pref_cAutoSetResolution 'Y'.
 */
const Arr<Tup2<uint32, int32>, 6> C86_HOST_PREFS = {
	Tup2<uint32, int32>(0x369, 1), Tup2<uint32, int32>(0x3d5, 'H'), Tup2<uint32, int32>(0x3d9, 1),
	Tup2<uint32, int32>(0x3de, 'W'), Tup2<uint32, int32>(0x3e3, 1), Tup2<uint32, int32>(0xa0c, 'Y'),
};

/**
 * Player option "long timers" (C191 / H1203; port choice): what a timer armed with a delay above 65535 ms does (the
 * Gordon's Hauling bomb, Timer 7, 120 s after the log manifest).
 * - Wine (Rust default): as the original under the CrossOver / Wine bottle — `timeSetEvent` refuses the delay, the timer
 *   never fires (traced, C159–C161).
 * - Nt: as the original would on Windows NT (wPeriodMax 1000000) — the timer runs (static reading, C191).
 */
enum LongTimers {
	kLongTimersWine,
	kLongTimersNt
};

/** Rust `LongTimers::parse`: `wine` / `bottle` / `9x` -> Wine, `nt` -> Nt (case-insensitive) */
Opt<LongTimers> longTimersParse(const Common::String &s);
/** Rust `LongTimers::name` */
const char *longTimersName(LongTimers t);

/** Switches for rules that are hypotheses (off = confirmed rules only). The default constructor = Rust `Default` (all off). */
struct Rules {
	/** H48: type-1 "play AssetRefList" starts the first AssetRef of the list that is enabled (C15 table) */
	bool h48PlayFirstEnabled;
	/** H53: the View background = first enabled AssetRef of View.f2c, chosen at view entry and re-chosen after every Enable of an AssetRef ... */
	bool h53Background;
	/** H58: type 5 shows (blob byte 0) / hides (1) a VCIFaceLayout: show registers the layout (TL 0) and, when it is activated, its enabled InterfaceItems (TL f48) ... */
	bool h58IfaceLayout;
	/** H59: type 2 = timer `[u32 ms][u8 id][u8 mode | 0x80 periodic]` (mode 0 start, 1 stop) ... */
	bool h59Timer;
	/** H60: PreloadEmIcon(icon) registers the VCEmotionIcon (TL f40) unless it exists ... */
	bool h60PreloadEmIcon;
	/** H55: VCExplorables of the current View (View.f38 VCExplorableList): at the View's activation every enabled member is registered (after the nav-hotspots ... */
	bool h55Explorable;
	/** H61: a type-3 Disable of an active VCEmotionIcon (created by PreloadEmIcon, H60) deactivates it, then its assets */
	bool h61IconDisable;
	/** H65 (C30, C31): a game started from a save (its gam has a VCGameState 0x57) runs the new game's start ... */
	bool h65Load;
	/** H66: SetStartView (FUN_00477940) creates, after the View: every VCInventory (new game: each enabled one, objId order; Load: the save's VCGameState la0 list) ... */
	bool h66StartIcons;
	/** H67: type 7 plays an AssetRefList like type 1 (H48: first enabled; the persistent player, e.g. 0x16767 → 0x76bf FO.amv); a Load restores ... */
	bool h67SavedMediaTimers;
	/** H68: Mouse Click on an EmotionIcon (the icon's click handler, FUN_0049bfe0): after its triggers' actions are posted ... */
	bool h68IconClickOff;
	/** H69: application start, before the menu — 0xf3d6 (NavBeep.amv) played, the 12 cursors of the cursor table and a null-owner cursor built (TL 0, H57) ... */
	bool h69Startup;
	/** H70: the main menu's "Load" button posts an engine-built type-5 message (show 0x142ca ... */
	bool h70MenuLayout;
	/** H71: game start (FUN_0048cd70, new game and Load): the EvidenceIcon 0xdb79 object (built once, then activated: assets as H60), the VCGameState (save's objId ... */
	bool h71GameStart;
	/** H72: (a) SaveLoadInit gives each built save-slot item (load screen 0x1438a..c, save screen 0x1427c..e) a new text asset (owner 0, TL 0, activated) ... */
	bool h72SaveScreen;
	/** H73: operand kind 1 = trigger-local variables (Integer[8], Boolean[12], Character[4] of the runtime trigger) ... */
	bool h73TriggerLocals;
	/** H75: the nav click handler (FUN_0046ae70) builds and posts the transition only if the current View differs from the VCNav's destView ... */
	bool h75NavSameView;
	/** H77 (fo-022): hit-test stacking — every active InterfaceItem is above every View-level clickable (nav-hotspot, Explorable) ... */
	bool h77IitemHitOrder;
	/** H74: VCCharViews (class 0x2d, TL f54): the View's activation builds every enabled member of View.f30 (VCCharViewList) before its nav-hotspots ... */
	bool h74CharView;
	/** H80: the Reg* procedures bind VCVariables to native globals; only RegCurrInvVar(a, b) (a set to b, type 1) and RegViewState(a) (a set to 0 ... */
	bool h80RegVars;
	/** H81: RegPreferences(24 variables) takes the preferences' "write variables to preferences" path (no variable change) */
	bool h81RegPreferences;
	/** H82: DeselectInv(item) has no effect while no inventory item is held (the core has no selection) */
	bool h82DeselectInv;
	/** H83: FadeBack(var) has no trigger-level effect: one type-21 command per runtime object of the app's kind lists 4, 0xc, 0xe, 0xf, 0x12, 0x1f, 0x22, 0x10, 0x1b ... */
	bool h83FadeBack;
	/** H91: InitSmShootout(a, b, c) binds three VCVariables and sets each to 0 (a type-2 variable write) */
	bool h91InitSmShootout;
	/** H92: SetLanguage, SendEmail, EmailFlushMess, StartVideoText, RollHdCredits have no trigger-level effect (native string / e-mail list / text overlay / credits ... */
	bool h92NativeDisplayProcs;
	/** H93: SetFLightProps(n, c1, c2) stores three flashlight globals ... */
	bool h93FlightProps;
	/** H94: SetAIList / ClearAIList / SetAIGlow change the EvidenceIcon object's native state only (no registration ... */
	bool h94AiList;
	/** H95: SetIItemFocus (keyboard focus), SaveSlotSelect in load mode (slot marker position) and SaveLoadComit(1) in load mode (starts the Load ... */
	bool h95SaveScreenProcs;
	/** H96: PDAInitAddr collects the enabled AssetRefs of InterfaceItem 0xb0fb's f44 list (the address cards) and shows the current one (index kept across calls ... */
	bool h96PdaInitAddr;
	/** H97: PDAFlipAddr(m), only with ≥ 2 addresses: 0 next / 1 (and others) previous card shown as H96 ... */
	bool h97PdaFlipAddr;
	/** H76: a View step's follow-up lifecycle fires wait for the actions queued before them (entry ... */
	bool h76EntryHotspotOrder;
	/** H89: the View steps' follow-up fires are commands of the depth-first queue (insert after the running message, restart at the head = C24) ... */
	bool h89QueueModel;
	/** H90: operand kind 4 = key into the event-context map the firing event copies into the trigger; read by the operand evaluator (FUN_005d54f0; no trigger → 0) ... */
	bool h90EventCtx;
	/** H100: type 1 / 7 blob `[u32 AssetRefList][u8 mode]` (FUN_0047a4e0): mode 1 play, 2 play a looping player (marked looping ... */
	bool h100PlayerMode;
	/** H87: a type-3 Enable/Disable of a VCCharView (only on a change of its C15 flag): Enable builds it like the View activation does (TL f54 ... */
	bool h87CharViewEnable;
	/** H88: leaving a View (FUN_00438770) removes the app's runtime objects of kinds 5 (nav-hotspots), 6 (CharViews), 0x14 (Explorables) ... */
	bool h88ExitRemoveOrder;
	/** H58 order (Q14 a): a layout's built items sit in a sorted container (FUN_004390e0; key = InterfaceItem f4c & 0xff) ... */
	bool h58ItemOrder;
	/** H101: a type-3 Enable of a VCInventory (only on a change of its C15 flag; FUN_0049bbc0): the runtime object is built (TL f40) and posted + activated (at once ... */
	bool h101InventoryEnable;
	/** H102: LoginInit (on the argument's byte; FUN_00468f00 for 'C'): 'C' → if VCVariable 0x1352 exists ... */
	bool h102LoginInit;
	/** H103 (replay only): a View entered by a transition of kind 1..4 runs the transition effect (FUN_00464330) in its state command ... */
	bool h103TimerPauseResume;
	/** H124: a Deactivation runs as its own queue command (cmd 1, which fires event 9; FUN_00425150) ... */
	bool h124DeactOwnDispatch;
	/** H123: one runtime asset object per AssetRef (looked up before one is built; FUN_00446580) ... */
	bool h123SharedAssetObject;
	/** H125: SwapDisc(Node, Location, ViewPoint, View, var) = travel (C40): the new Node, Location ... */
	bool h125SwapDisc;
	/** H126: the dialogue box — DisplayDBox(CharView) (and a Load whose VCGameState names a CharView's open box) builds the CharView's f48 VCConversationList object ... */
	bool h126DialogBox;
	/** H121 (static; the InterfaceItem hit test FUN_00439330, post-hoc fo-030): the shown layouts are walked from the most recently shown ... */
	bool h121IitemKeyOrder;
	/** H122 (static FUN_00446790, post-hoc fo-029 / fo-030): a type-3 Disable (C15 flag change) of an InterfaceItem whose item object is built ... */
	bool h122IitemDisable;
	/** H135 (static FUN_0046d0d0, `dbox.rs`): a Mouse Click on a line of the shown dialogue box hides the box and plays the first enabled AssetRef of the ... */
	bool h135ConversationClick;
	/** H136 (static; the box's hit test FUN_004819b0, `dbox.rs`): the shown box's lines and close box are clickables (above nav-hotspots / Explorables ... */
	bool h136DboxHit;
	/** H137 (static FUN_004bdb70): a click in the close box removes the box and its Conversations */
	bool h137DboxClose;
	/** H138 (static FUN_00476340): type-3 Enable of a member of the open box's list builds its Conversation; Disable of a built one removes it; H139 ... */
	bool h138ConversationEnable;
	/** H130 (static; the hit test FUN_00519e40, post-hoc fo-022..fo-030): the hit test is a fixed chain of categories, the first with a hit wins ... */
	bool h130HitChain;
	/** H140: the in-game save screen — the Esc menu's "Save" (FUN_00515b50) sets save mode and the "return to the menu" flag (1 unless its mode argument is 0 / 3 / 4) ... */
	bool h140SaveScreenOpen;
	/** H141: game start (FUN_0048cd70, new game and Load) removes every object of the app kinds 0x1e (layouts) ... */
	bool h141GameStartLayouts;
	/** H142: save-mode slot procedures — SaveSlotSelect(slot) (FUN_005168a0, save mode): every save-slot item (0x1427c, 0x1427d ... */
	bool h142SaveSlotText;
	/** H143: SaveLoadComit (FUN_00516ae0): arg 0 (cancel) and arg ≠ 0 in save mode when the save is written post engine- built type-5 hides — (0x14269 save mode / ... */
	bool h143SaveComit;
	/** H145 (replay): a media end (the non-looping player removed, FUN_0048b8a0 ... */
	bool h145MediaEndInput;
	/** H146: StopAllTimers (FUN_0049fde0) posts, for every timer of the timer list, an engine-built type-2 message (mode 1 = stop, action 0) ... */
	bool h146StopAllTimers;
	/** H147: RandGen(var, n) (FUN_004ffb30): the variable is set to a random value in [0, n] ... */
	bool h147RandGen;
	/** H148: SetIsNode3Done / SetIsNode6Done (FUN_004ad480 for Node 3) write the variable bound by RegNode3Vars' 4th / RegNode6Vars' 2nd argument (value ... */
	bool h148NodeDone;
	/** H149: DispEvIcons(n) (FUN_004efb20) only sends state commands to the EvidenceIcon objects by their own flag and stores n ≠ 0 — no state command ... */
	bool h149DispEvIcons;
	/** H150 (static; the icon bars' placement FUN_004373e0, `icons.rs`) ... */
	bool h150IconBars;
	/** H152 (static FUN_0049c180): an inventory click selects the item (cursor object of its f38) and fires Mouse Click; a click on the selected item does nothing */
	bool h152InvClick;
	/** H153 (static FUN_0049b410): OnInvClick(var) sets RegCurrInvVar's variable to the argument's value */
	bool h153OnInvClick;
	/** H155 (static FUN_00436080): CharViews are View-band clickables (f2c region, above Explorables); a click fires Mouse Click (TL f54) then ... */
	bool h155CharViewClick;
	/** HYPOTHESIS H1408 (replay harness): a traced Mouse Click (event 0) on a CharView also runs [`World::char_view_clicked`] in the trace-driven replay (the runner's ... */
	bool h1408ReplayCharViewClick;
	/** HYPOTHESIS H1409: a clicked line's f34 asset in the f30 asset's movie file gets no player of its own — the f30 player runs on to its end (11 / 11 traced ... */
	bool h1409ConvTailMerge;
	/** C231 (the original's saves: 5372 VCConversationHistory entries over 160 `data/bot/ *.x`, every one a Conversation with HDB f40 = 0xff ... */
	bool c231ConvHistoryFlag;
	/** H160: the end of a played dialogue line shows the box again (FUN_0048b920; after the sequence's last player, media cell (10,4) not raised) ... */
	bool h160DboxReshow;
	/** H165 (static FUN_00467fb0, `devices.rs`): OnIntInvClick — PDA refused (var 0x149d set to 1) while a video is on screen ... */
	bool h165OnIntInvClick;
	/** H166 (static; the phone procedures, FUN_004c7f00 and its neighbours): the phone's number buffer, display, phone-book cards, key mapping ... */
	bool h166Phone;
	/** H167 (static FUN_004a1c70): Enable of the PDA 0x442b rebuilds the inventory, PDA first */
	bool h167PdaEnable;
	/** H168 (static FUN_0050a570): DeselectInv with a held object clears the selection */
	bool h168DeselectHeld;
	/** H169 (static FUN_004525f0): the top-right engine object (501,0)–(640,34) opens the in-game menu (runner) */
	bool h169GameMenu;
	/** H170 (static FUN_00437050): prefs 'H' — inventory rects only while the panel is shown (runner) */
	bool h170InvPanel;
	/** H171 (static; the five tool click procedures, FUN_004e1b30 …) ... */
	bool h171HeldTools;
	/** H172 (static FUN_004969b0): right click = Double Click on the hit object (runner) */
	bool h172RightClick;
	/** H174 (static, partial): SetIItemFocus + key press → event 3 on the focused item (runner) */
	bool h174KeyFocus;
	/** H176: SetIItemText(item, asset, …) (FUN_0047de90): a text AssetRef (kind 4) is shown in the item as H96's asset swap (old asset Deact ... */
	bool h176ItemText;
	/** H177: PageTurnSound (FUN_004b3930) posts action list 0x16934 with trigger 0x1692f */
	bool h177PageTurnSound;
	/** H178: EnablePDANote(asset) adds the AssetRef to the game state's VCPDANotes list (FUN_004e6660; no trigger-level effect); the notepad procedures are logged */
	bool h178PdaNotes;
	/** H179: RelocateIFace(l, t, r, b, ctx 1) / RelocateIFacID(l, t, r, b, item) move a built InterfaceItem's hit rect (FUN_004be110) ... */
	bool h179RelocateIface;
	/** H180: display / debug / native-state procedures with no trigger-level effect (text panel, overlays, tints, empty workers, debug registrations) */
	bool h180NativeNoops;
	/** H181: StopEnvSounds stops the audio-only players (the players with an empty display rect, FUN_004cc9c0), StopPlayAssets the video ones — as H100 mode 3 */
	bool h181StopPlayers;
	/** H182: EndGame(var) (FUN_004cc870): game end (or the auto-rewind box, var set to 0); GetPlayFBIShot / GetPlayBones / GetPlayCancer ... */
	bool h182EndGame;
	/** H183: CharTeleport (FUN_004c56a0): only inside the current Node and if the clicked character has an enabled CharView in the target View — Location (if it ... */
	bool h183CharTeleport;
	/** H184: IsIItemHeld(item, var) (FUN_004b3850): var = whether the mouse button is held on the item — 1 while a front holds the left button down on that item ... */
	bool h184IitemHeld;
	/** H185: SetShanksVar(var) (FUN_004c4710): the 16 rules over the RegShanksNode2/3/6 bindings, type 2; Node 2 tail delivers e-mail 0x15978 and sets 0x13bc */
	bool h185ShanksVar;
	/** H186: e-mail lists (inbox / read / pending of the game state): SendEmail → pending, EmailFlushMess → inbox ... */
	bool h186Email;
	/** H187: NukeAllIcons (FUN_0049f3c0, per object kind): active objects deactivated and removed (held object, EmotionIcons, inventory, layouts modelled) */
	bool h187NukeIcons;
	/** H188: EnableKitIcon(icon) (FUN_004effd0): EvidenceIcon flag set to 1, object built (TL f40), posted → Activation */
	bool h188KitIcon;
	/** H189: preference procedures — volume bars (engine enables + var = level·11, type 1), toggles (type 2), char cycles (type 0), PrefDefaults presets, AudioInit */
	bool h189Prefs;
	/** H190: search terminals — INGClear / INGInit / MediaInit / *KeyPressed (Enter posts; typed text logged) */
	bool h190Terminals;
	/** H191: login screens — LoginClick / LoginKeyPress buffers and focus, PswdConnect / PwbkOK checks against the text assets ... */
	bool h191Login;
	/** H192: shootouts — SmolGoonShot1 / SmGoonShoots variables (random → unknown), timer stop; DrawGunRauch → engine type-4 Set View (FUN_004b3bc0) */
	bool h192Shootout;
	/** H193: SetIsNode2/4/5Done, SetIsLink2/3Done (as H148), IsoChamberStat, RandGenRange */
	bool h193NodeLinkDone;
	/** H194: PlayAssetAt(asset, x, y) (FUN_00491de0): a non-looping player for the asset unless one exists (as type 1) */
	bool h194PlayAssetAt;
	/** H195: PhotoInit's four engine enables, TakePhoto's count (the album is not modelled) */
	bool h195Photos;
	/** H196: PDA address-book procedures (logged: row tables not modelled) */
	bool h196AddrBook;
	/** H197: JournalInit / JournalFlip (pages of item 0xc10e in 0xb522 / 0xb523, two variables), BibleInit / BibleFlip (pages of 0x13c0b in 0x13be4 / 0x13be5 ... */
	bool h197JournalBible;
	/** H198: SelectInv(item) (FUN_0050a390) — logged when the item is in the inventory (synthetic click not modelled) */
	bool h198SelectInv;
	/** H199: type-3 Disable of a VCInventory (FUN_00436c20): the object is dropped if held (selection cleared), deactivated if active and removed ... */
	bool h199InventoryDisable;
	/** H200 (fo-037 J1 / k11 trace, post-hoc): OnIntInvClick's selection clear (synchronous) runs before the panel's queued state-0 command (dispatched later) — so ... */
	bool h200DeselectBeforePanelHide;
	/** H201 (fo-037 trace, post-hoc): PhoneButton's re-Disable of the key picture (an engine type-3 message built by a 100 ms native timer) is posted at the back of ... */
	bool h201PhoneKeyPostBack;
	/** H203 (static FUN_004c0490): ActionIcon type-3 Enable builds the object (REG TL f40, Activation with the H60 assets) and its activation gives state 1 (bar 1) ... */
	bool h203ActionIconType3;
	/** H204 (static FUN_004923b0; post-hoc fo-005..fo-026): EmotionIcon Enable gives an existing state-0 object state 1 (no event) or builds a new one ... */
	bool h204EmotionIconType3;
	/** H205 (static FUN_004a1940): EvidenceIcon Enable builds the object (no state); Disable of a state-1 one re-places the others (state 0 for all, removal ... */
	bool h205EvidenceIconType3;
	/** H206 (static FUN_004a1420): IdeaIcon Enable builds the object only while the dialogue box is shown and its CharView has the icon in an IdeaMap (state 1 ... */
	bool h206IdeaIconType3;
	/** H207 (static; the ActionIcon / EmotionIcon deactivation handlers, FUN_004c0610): an icon's Deactivation clears its VCEnabled flag ... */
	bool h207IconDeactClearsFlag;
	/** H260 (static; the string-resource reader FUN_00447650): the FBI login. (a) a kind-0 AssetRef's text is a string resource of XfilesT.dll (0xe231 = string 937 ... */
	bool h260LoginText;
	/** H261 (H208's cause; static H59 + fo-054): (a) the Timer command fires event 7 only on subscribers whose object is alive (activated ... */
	bool h261TimerPeriodicAlive;
	/** H262 (static; the box's row layout FUN_0041c4d0 + fo-055 screenshots + the saves' VCConversationHistory) ... */
	bool h262DboxRows;
	/** H263 (H210; post-hoc fo-056 / fo-057): a CharView wrapper's player (H74) is a media player like the others — it raises the media cells ... */
	bool h263CharViewPlayerEnd;
	/** H280 (runner, post-hoc from the media players' state switches in every trace fo-008..fo-059): a sound player (.amv / .mus — not a video kind ... */
	bool h280SoundNoHold;
	/** H320 (front-end; post-hoc over every trace with the player-state group, fo-008..fo-062): a View background (H53 ... */
	bool h320BackgroundSilent;
	/** H520 (player report "the Comity TV has no sound" + the bot's screen-change marks ... */
	bool h520WholeMovieBackgroundSound;
	/** H343 (static decode, NOT traced): switching closed captioning while playing (the key handler's 'C' case, FUN_0046c390) re-places the ActionIcon ... */
	bool h343CcRelayout;
	/** H360 (static; the CharView click FUN_00436080; post-hoc fo-065 k13: CharView 0x58cb with the badge held → refusal player 0x4e1f) ... */
	bool h360CharViewHeldClick;
	/** H361 (static FUN_00468330; post-hoc fo-060 k11 161.645, fo-065 k14 128.577 held drop) ... */
	bool h361PanelRollInDrop;
	/** H362 (static: the deactivation handler of every kind-0x18 held-object class, FUN_00437c20; end saves after the Esc drop hold 0x15a = 0 ... */
	bool h362DropResetsInvVar;
	/** H363 (post-hoc fo-065 128.577–128.578: cursor 0x7c8c removed → Deact, then its picture 0xbb1c removed → Deact ... */
	bool h363CursorAssetDeact;
	/** H403 (static; the save-screen procedures, FUN_00516280 SaveKeyPress among them): the save / load screens' native data — slot names (`World::save_names` ... */
	bool h403SaveScreenData;
	/** H470 (static, `save::build`): a game started from XFiles.gam is saved by building the save's classes from XFiles.gam itself (no save of the original needed) ... */
	bool h470SaveBuilder;
	/** H450 (static; the hit chain's band category: the held object of type 7 after CharViews / Explorables / nav-hotspots) ... */
	bool h450GunViewClick;
	/** H451 (static FUN_004e2160, called by OnBinocClick / OnCameraClick / OnFLightClick / OnNVisionClick when the value changes; post-hoc fo-073 k1 ... */
	bool h451ToolComment;
	/** H452 (static FUN_0045a0a0, H130 category 7: active players whose display rect holds the point come before the View band; a player's click handler is a no-op ... */
	bool h452VideoPlayerHit;
	/** H820 (static; the CharView's hover handler FUN_00443010; post-hoc fo-081 61.62 REG 0x4e15 on the clerk, fo-091 104.993 REG 0x4e25 on Skinner) ... */
	bool h820CharViewHoverRefusal;
	/** H821 (static: the application start FUN_0041b060 names AssetRef 0x87b7 as the gunshot; trace fo-091 101.148 REG 0x87b7 at the gun's activation ... */
	bool h821GunShotSound;
	/** H823 (H182 static FUN_004cc870: two game-state flags cleared, then the game-end object; C71 / fo-091: post 0xc0f2 EndGame → the main menu ... */
	bool h823GameEndMainMenu;
	/** H570 (static FUN_00468f00; post-hoc fo-069 k22, fo-070 k23): LoginInit 'C' fills the name and focuses the password field also when the preference ... */
	bool h570LoginArtIntuit;
	/** H573 (static; the text-asset builder FUN_004be1e0): SetIItemText / the record texts show kind-0 string resources (the ING field labels: name, agency ... */
	bool h573StringText;
	/** H574 (static FUN_0047de90): SetIItemText's style (colour 'b' / 'w', 'H' = Arial bold else Courier New, size, wrap 'y' ... */
	bool h574ItemTextStyle;
	/** H575 (static; the ING procedures, FUN_00486470 the typed text among them, and the exe's ING record tables): the ING terminal — typed text ... */
	bool h575Ing;
	/** H576 (static FUN_004be560; ScrollTextInit): text panels (ING field notes, the e-mail reader) */
	bool h576TextPanels;
	/** H577 (static FUN_0048c680): the inbox rows' header lines and read markers, the read mail's text */
	bool h577MailRows;
	/** H578 (static FUN_004867e0; fo-069 k22 caret pixels): caret items follow the typed text */
	bool h578Carets;
	/** H500 (display; static: the hit chain tests the layouts' items before the box's category; post-hoc fo-054 429.42 / fo-067 65.47 ... */
	bool h500LayoutsOverDbox;
	/** H501 (static FUN_0041c740, the first branch H163 described): after a played line ... */
	bool h501DboxRemovedWhenEmpty;
	/** H502 (static; the box's state handler FUN_0043ead0: talk / history panels registered under keys 0 / 1, the history one selected when no talk line is left ... */
	bool h502DboxHistoryTab;
	/** H503 (static; the line click FUN_0046d0d0): a click on a history line replays it — the history entry's count + 1, box state 0 ... */
	bool h503HistoryReplay;
	/** H1810–H1813 (static; the panels' scroll handler FUN_00481ec0): the box panels scroll — the up / down arrows a line, the bar above / below the thumb a page ... */
	bool h1810DboxScroll;
	/** H601 (post-hoc fo-067 k10 / fo-068 k18 + static: the media wrapper's removal handler FUN_0047e830, H86): the CharView a CharTeleport targets gets ... */
	bool h601TeleportClick;
	/** H860 (static; the type-4 handler FUN_0046a950; post-hoc `traces/fo-110.jsonl` 71.876–71.877, k7 action 0x14b20 → View 0x869: three objects removed ... */
	bool h860SetViewLocation;
	/** H621 / H622 (static FUN_00508e40, save fields f54 / f58; screenshots of fo-056..fo-080): SetAIList / ClearAIList / SetAIGlow keep the AI icon's list, trigger ... */
	bool h621AiIcon;
	/** H623 (static FUN_005091d0, the game's help XT/80249.xtx; NOT traced, and the hit chain tests bar 6 only for a 400-high View picture) ... */
	bool h623AiClick;
	/** H1923 (C292: `traces/fo-220.jsonl` 57.754, the ActionIcon 0x5ffe's movie started at the pointer's arrival; static FUN_004631b0) ... */
	bool h1923IconMovieOnHover;
	/** H624 (static; the note-pad procedures, FUN_004e6220 …, and the exe's note-pad tables; NOT traced): the PDA note pad's day, day count ... */
	bool h624NotePad;
	/** H620 (display; screenshots fo-057 k13, fo-076 k05, fo-077 k29 of the original, post-hoc) ... */
	bool h620DimUnderLayout;
	/** H650 (static; the condition evaluator FUN_005d5ef0; the original's 47 saves hold scGameLanguage 0xf9d = 'english') ... */
	bool h650StringCompare;
	/** H651 (post-hoc `traces/fo-066.jsonl` 242.893–242.944, k16: the answer's last asset 0x74aa Deactivation posts 0x74ae / 0x74af / 0x74b1 / 0x74b0 (Enable ... */
	bool h651DboxReshowQueued;
	/** H700 (static; NOT traced — no trace has an IdeaIcon): the dialogue box's state handler FUN_00435d90 builds, on state 1 ... */
	bool h700DboxIdeaIcons;
	/** H701 (PROVISIONAL port model — the original's drag / drop is NOT decoded, RE_NOTES H701): a click on an IdeaIcon picks it up (after its Mouse Click) ... */
	bool h701IdeaDrop;
	/** C107 (traced, `traces/fo-124.jsonl` 63.96–64.37; C104–C106, C110; replaces H701's click-click model, REFUTED as the required gesture) ... */
	bool c107IdeaClick;
	/** H922 (post-hoc `traces/fo-127.jsonl` 40.262–40.268, the Load's box of Wong 0x5bec: REG of the five Conversations, the box's state command posted (40.263) ... */
	bool h922DboxShowQueued;
	/** C61 (confirmed, `traces/fo-076.jsonl`: the stereo clicked twice 8 s apart → one REG 0xcc6b; H321's static decode of the play action, FUN_0047a4e0 ... */
	bool c61OnePlayer;
	/** H702 (port save fix; no original save has an EvidenceIcon to compare with): a save writes the built EvidenceIcons (ldc [id, state 1] ... */
	bool h702EvidenceSave;
	/** H790 (static; the media-index procedures, FUN_004f0ae0 MediaSearch among them, and the exe's article table; NOT traced) ... */
	bool h790MediaIndex;
	/** H791 (static; the text scroller FUN_00550c40; NOT traced): ScrollTextList fills the (one) main text scroller with an asset's text in an item's rect ... */
	bool h791TextScroll;
	/** H792 (static: the PFF animation reader FUN_0040b6c0, XG/69328.pff header; display): a caret item's picture is the 2-entry PFF animation (black bar 500 ms ... */
	bool h792CaretBlink;
	/** H793 (static; the photo-album procedures, FUN_004e2870 …, and the exe's album table; NOT traced): the photo album (TakePhoto adds a VCPhoto of a picture ... */
	bool h793PhotoAlbum;
	/** H794 (static FUN_004d8c60 and the exe's dot-item table; NOT traced): SBaseInit / SBaseKeyPress — a dot item per typed character, the caret 0xfbbc */
	bool h794Sbase;
	/** H795 (static: the plate search FUN_004fa880 and RegUberVars): the first NSA plate search adds 2 to iUberParanoia (0x35b, type 1) and writes 0x1269 as type 2 */
	bool h795UberParanoia;
	/** H796 (static FUN_0042a120; NOT traced): ForwardObject 'I' / 'M' fills the compose screen's subject (0x9df5) and enclosure (0x9df4 ... */
	bool h796Forward;
	/** H797 (static; the address-picker procedures, FUN_00475170 …, and the exe's address / reply tables; NOT traced): the computer's address picker (To / Cc rows ... */
	bool h797AddrLists;
	/** H799 (display; fo-069 k22 / k23 + the decode that a shown object keeps its place in the draw order) ... */
	bool h799LayoutsOverBars;
	/** H730 (`shootout.rs`): the Smolnikoff shootout's native state — DoSmolShootout's target / View, SmolGoonShot1's flags ... */
	bool h730SmolShootout;
	/** H732: a Load shows the save's VCIFaceLayout (the VCGameState's as-View layout, H67 (a)) as a SetIFLAsView layout */
	bool h732LoadLayout;
	/** H733: FadeToBlack stalls the main loop for 2000 ms (`Out::Stall`; fo-082 post-hoc) */
	bool h733FadeStall;
	/** H734: SelectInv(item) clicks the inventory item (drop held, panel shown, H152 click command) */
	bool h734SelectInv;
	/** H736: SetFLightProps with the flashlight held re-selects it (SelectInv on the held item, as H734) */
	bool h736FlightReselect;
	/** H890 (static; the timer pause / resume FUN_0048e640; traced `traces/fo-119.attempt1/fo-119.jsonl` (C98) and `traces/fo-118.jsonl` 91.55–173.85 (C101)) ... */
	bool h890TimerPause;
	/** H892 (static FUN_00550f80; R35 `traces/fo-114.jsonl.shots/k16.png`) ... */
	bool h892PageUpTop;
	/** H894 (display; R37 `traces/fo-116.jsonl.burst/k15-0.png`, post-hoc, mechanism not decoded): only the first shown dimming layout darkens what lies under it ... */
	bool h894DimOnce;
	/** H895 (static: the game start FUN_0048cd70; `traces/fo-112.jsonl` 83.382) ... */
	bool h895GameEndNoStart;
	/** H896 (replay only; `traces/fo-115.jsonl` 168.24–176.83): the traced key events (key_in) give the KeyPress procedures their key code */
	bool h896ReplayKeys;
	/** H1060 (static FUN_00493090 — every player of the app's player list removed when the SwapDisc object runs ... */
	bool h1060TravelStopsPlayed;
	/** H1123 (H160 static: the re-show (FUN_0041c740) returns while media cell (10,4) is raised; `traces/fo-136.jsonl` 216.02..240.404) ... */
	bool h1123DboxReshowAfterMedia;
	/** H1122 (static FUN_0046f210, `traces/fo-133.jsonl` 127.93..127.934) ... */
	bool h1122BgSkipOnQueuedSetView;
	/** H1040 (static FUN_00517ea0, confirmed post-hoc C-BX1 fo-132 k05): SetLBoxTint(r, g, b) sets the renderer's View tint, ClearLBoxTint clears it (core ... */
	bool h1040LboxTint;
	/** H1181 (C151 / C152, `traces/fo-161.jsonl` 108.32 / 121.31, `traces/fo-162.jsonl`) ... */
	bool h1181SharedIconAsset;
	/** H1220 (`traces/fo-168.jsonl` 183.799, C157): a type-3 Disable that leaves no member of the current View's background list (f2c) enabled deactivates the current ... */
	bool h1220BgNoneDeact;
	/** H1203 (static FUN_00428d50 + CrossOver winmm `timeSetEvent`, C159 / C160) ... */
	bool h1203TimerMaxDelay;
	/** H1281 (static FUN_00419e10): a playing video's `.HOT` hotspots (front input `Runner::movie_hotspots`) are click targets between t0 and t1 of its movie time ... */
	bool h1281MovieHotspots;
	/** H1282 (static: the movie-hotspot click handler): a goon target (221–223) acts only while the gun (held type 7) is held. Off: any click shoots */
	bool h1282MovieHotGun;
	/** H1322 (C166 / C168 / C170 / C171, fo-178 / fo-184 / fo-185): a hit of a goon (221–223) or barricade (211) target removes the View at the button-down (the ... */
	bool h1322MovieHotViewRemoval;
	/** H1520 (static: the gun-hit handler FUN_004b4a20; traced cases C210 / C211 / C214) ... */
	bool h1520MovieHotAllCases;
	/** H1420 (static: the binocular view switch FUN_0051bc70, run by OnBinocClick and by the binoculars' Deactivation; C230, `traces/fo-198.jsonl` 123.43 / 154.899) ... */
	bool h1420BinocViewSwap;
	/** H1500 (H1462, `traces/fo-206.jsonl` 65.991–69.721; static FUN_00446790) ... */
	bool h1500IitemDisableNeedsActive;
	/** H1581 (static save: every periodic timer of the original's 25 saves holds its period, 2000 / 45000 / 1000 / 20000 ms — the pause's stored delay, H890) ... */
	bool h1581SaveTimerPeriod;
	/** H1582 (`traces/fo-110.jsonl` 127.449 EnableKitIcon 0xcaa1 → REG 0xca9b; fo-110-end.x l118 = [0xca9b]) ... */
	bool h1582KitIconListed;
	/** H1585 (fo-196-end.x / fo-090-end.x l64, see `World::player_saved`): a save lists every type-1 / 7 player still playing, not only the looping ones. Off ... */
	bool h1585SavePlayedPlayers;
	/** H1586 (fo-060-end.x: the VCGameState's as-View layout = 0x14968, the layout fo-060 set as View; H732 shows it at the Load) ... */
	bool h1586SaveViewLayout;
	/** H1600 (static: the save FUN_004d9450 writes the player's looping flag as the l64 flag — 0 for a mode-1 player, 1 for a mode-2 one; saves ... */
	bool h1600SavePlayerFlag;
	/** H1601 (`traces/fo-138.jsonl`: the restored 0x6f5e / 0x6f62 of fo-137-end.x start — player state 1 40.292 / 40.382 — and 0x6f62 ... */
	bool h1601RestoredPlayerPlays;
	/** H1602 (static: the VCPDANotes (0x58) and VCConversationHistory (0x56) lists' add is an ordered insert by objId; saves ... */
	bool h1602SortedLists;
	/** H1603 (static: the save FUN_004d9450 writes the three flashlight globals into the VCGameState; the Load sets them back) ... */
	bool h1603FlightSaved;
	/** H1700 (C244 / C245 / C246–C250 / C253 / C254 / C255, H1633; static FUN_004cc870): EndGame with the box (var ≠ 0 ... */
	bool h1700RewindBox;
	/** H1703 (static: the gun-hit handler's freeze cases, FUN_004b4a20 — the timers paused and every object of the app lists but kinds 0x15 / 0x19 / 0x1b / 0x25 ... */
	bool h1703SuicideFreeze;
	/** H1900 (static: the hit chain and the players' click / cursor handlers, FUN_0045a0a0; C60, C220, C132): while a video plays ... */
	bool h1900VideoClickHitChain;
	/** H1901 (port choice from a player report "no nav-hotspot during movies"; the movie's display rect is not decoded) ... */
	bool h1901VideoBandFullWidth;
	/** HYPOTHESIS H2170 (static: the hit chain's category 3 + the camera's click handler FUN_004f26a0; no trace has a View click with the camera held) ... */
	bool h2170HeldCameraClick;
	/** H1863 (static FUN_004f9fc0 + C251's shot): SuicideNote shows one of Suicide1..3.txt (0xf594 / 0xf596 / 0xf598, random 0..2, the live generator ... */
	bool h1863SuicideNoteText;
	/** C86 (fo-108, `traces/fo-108.jsonl`; H493 / H1990): New Game takes the host's Preferences (the original ... */
	bool c86NewGameHostPrefs;
	/** C296 (H151 / H2010; `traces/fo-111.jsonl` 689.199–689.447, `traces/fo-220.jsonl` 57.818–57.847, `traces/fo-243.jsonl` 57.886–57.914) ... */
	bool c296ActionIconClickOff;
	/** HYPOTHESIS H2060–H2064 (static FUN_0046c390, the WM_SYSKEYDOWN handler, H1868; NOT traced) ... */
	bool h2060AltKeys;
	/** C299 / H2083 (traced, `traces/fo-250.jsonl`, HB3): the AI icon (EvidenceIcon 0xdb79) exists only while Pref_bArtificialIntuition (the port ... */
	bool h2083AiIconPref;
	/** C76 / H2120 (shots `traces/fo-097.jsonl.burst/k01-0.png`, `traces/fo-097.jsonl.shots/k07.png`; colours static ... */
	bool h2120HistoryRowColour;
	/** H2100 (`traces/fo-250.jsonl` / `traces/fo-252.jsonl`, H2084; the variable's value after the Load not separated) ... */
	bool h2100LoadHostPrefs;
	/** HYPOTHESIS H2340 (static: the menu's open and item handlers + R29 `traces/fo-086.jsonl`): the screens the menu opens (Save 0x14269, Load 0x142ca ... */
	bool h2340MenuScreenPauses;
	/** C301 (`traces/fo-253.jsonl`, H2191; display only): with the gun held (inventory value 9) the null cursor is the gunsight 0x84 over the View band where the held ... */
	bool c301GunsightCursor;
	/** C302 (`traces/fo-253.jsonl`, H332's Explorable half; display only) ... */
	bool c302ItemCursorReaction;
	/** H2350 (static decode of the target's cursor pick; fo-264 / fo-265 / fo-220 hold, display only) ... */
	bool h2350MovieHotCursor;
	/** C312 (`traces/fo-268.jsonl` .. `traces/fo-271.jsonl`, H2390; display only): with no item selected ... */
	bool c312CharViewCursor;
	/** C306 (`traces/fo-259.jsonl` / fo-260 / fo-261, H2251): the held camera's shot (H2170) is a photo of the video under the viewfinder — the playing video ... */
	bool c306ShotPhoto;
	/** HYPOTHESIS H2280 (static: the save-screen procedures, FUN_005168a0 SaveSlotSelect among them; not traced) ... */
	bool h2280SaveSlotBar;
	/** C311 (`traces/fo-266.jsonl`, `traces/fo-267.jsonl`): the in-game menu's Return applies the Preferences (its Return branch runs the routine the Load / New Game ... */
	bool c311MenuReturnPrefs;

	Rules() {
		h48PlayFirstEnabled = false;
		h53Background = false;
		h58IfaceLayout = false;
		h59Timer = false;
		h60PreloadEmIcon = false;
		h55Explorable = false;
		h61IconDisable = false;
		h65Load = false;
		h66StartIcons = false;
		h67SavedMediaTimers = false;
		h68IconClickOff = false;
		h69Startup = false;
		h70MenuLayout = false;
		h71GameStart = false;
		h72SaveScreen = false;
		h73TriggerLocals = false;
		h75NavSameView = false;
		h77IitemHitOrder = false;
		h74CharView = false;
		h80RegVars = false;
		h81RegPreferences = false;
		h82DeselectInv = false;
		h83FadeBack = false;
		h91InitSmShootout = false;
		h92NativeDisplayProcs = false;
		h93FlightProps = false;
		h94AiList = false;
		h95SaveScreenProcs = false;
		h96PdaInitAddr = false;
		h97PdaFlipAddr = false;
		h76EntryHotspotOrder = false;
		h89QueueModel = false;
		h90EventCtx = false;
		h100PlayerMode = false;
		h87CharViewEnable = false;
		h88ExitRemoveOrder = false;
		h58ItemOrder = false;
		h101InventoryEnable = false;
		h102LoginInit = false;
		h103TimerPauseResume = false;
		h124DeactOwnDispatch = false;
		h123SharedAssetObject = false;
		h125SwapDisc = false;
		h126DialogBox = false;
		h121IitemKeyOrder = false;
		h122IitemDisable = false;
		h135ConversationClick = false;
		h136DboxHit = false;
		h137DboxClose = false;
		h138ConversationEnable = false;
		h130HitChain = false;
		h140SaveScreenOpen = false;
		h141GameStartLayouts = false;
		h142SaveSlotText = false;
		h143SaveComit = false;
		h145MediaEndInput = false;
		h146StopAllTimers = false;
		h147RandGen = false;
		h148NodeDone = false;
		h149DispEvIcons = false;
		h150IconBars = false;
		h152InvClick = false;
		h153OnInvClick = false;
		h155CharViewClick = false;
		h1408ReplayCharViewClick = false;
		h1409ConvTailMerge = false;
		c231ConvHistoryFlag = false;
		h160DboxReshow = false;
		h165OnIntInvClick = false;
		h166Phone = false;
		h167PdaEnable = false;
		h168DeselectHeld = false;
		h169GameMenu = false;
		h170InvPanel = false;
		h171HeldTools = false;
		h172RightClick = false;
		h174KeyFocus = false;
		h176ItemText = false;
		h177PageTurnSound = false;
		h178PdaNotes = false;
		h179RelocateIface = false;
		h180NativeNoops = false;
		h181StopPlayers = false;
		h182EndGame = false;
		h183CharTeleport = false;
		h184IitemHeld = false;
		h185ShanksVar = false;
		h186Email = false;
		h187NukeIcons = false;
		h188KitIcon = false;
		h189Prefs = false;
		h190Terminals = false;
		h191Login = false;
		h192Shootout = false;
		h193NodeLinkDone = false;
		h194PlayAssetAt = false;
		h195Photos = false;
		h196AddrBook = false;
		h197JournalBible = false;
		h198SelectInv = false;
		h199InventoryDisable = false;
		h200DeselectBeforePanelHide = false;
		h201PhoneKeyPostBack = false;
		h203ActionIconType3 = false;
		h204EmotionIconType3 = false;
		h205EvidenceIconType3 = false;
		h206IdeaIconType3 = false;
		h207IconDeactClearsFlag = false;
		h260LoginText = false;
		h261TimerPeriodicAlive = false;
		h262DboxRows = false;
		h263CharViewPlayerEnd = false;
		h280SoundNoHold = false;
		h320BackgroundSilent = false;
		h520WholeMovieBackgroundSound = false;
		h343CcRelayout = false;
		h360CharViewHeldClick = false;
		h361PanelRollInDrop = false;
		h362DropResetsInvVar = false;
		h363CursorAssetDeact = false;
		h403SaveScreenData = false;
		h470SaveBuilder = false;
		h450GunViewClick = false;
		h451ToolComment = false;
		h452VideoPlayerHit = false;
		h820CharViewHoverRefusal = false;
		h821GunShotSound = false;
		h823GameEndMainMenu = false;
		h570LoginArtIntuit = false;
		h573StringText = false;
		h574ItemTextStyle = false;
		h575Ing = false;
		h576TextPanels = false;
		h577MailRows = false;
		h578Carets = false;
		h500LayoutsOverDbox = false;
		h501DboxRemovedWhenEmpty = false;
		h502DboxHistoryTab = false;
		h503HistoryReplay = false;
		h1810DboxScroll = false;
		h601TeleportClick = false;
		h860SetViewLocation = false;
		h621AiIcon = false;
		h623AiClick = false;
		h1923IconMovieOnHover = false;
		h624NotePad = false;
		h620DimUnderLayout = false;
		h650StringCompare = false;
		h651DboxReshowQueued = false;
		h700DboxIdeaIcons = false;
		h701IdeaDrop = false;
		c107IdeaClick = false;
		h922DboxShowQueued = false;
		c61OnePlayer = false;
		h702EvidenceSave = false;
		h790MediaIndex = false;
		h791TextScroll = false;
		h792CaretBlink = false;
		h793PhotoAlbum = false;
		h794Sbase = false;
		h795UberParanoia = false;
		h796Forward = false;
		h797AddrLists = false;
		h799LayoutsOverBars = false;
		h730SmolShootout = false;
		h732LoadLayout = false;
		h733FadeStall = false;
		h734SelectInv = false;
		h736FlightReselect = false;
		h890TimerPause = false;
		h892PageUpTop = false;
		h894DimOnce = false;
		h895GameEndNoStart = false;
		h896ReplayKeys = false;
		h1060TravelStopsPlayed = false;
		h1123DboxReshowAfterMedia = false;
		h1122BgSkipOnQueuedSetView = false;
		h1040LboxTint = false;
		h1181SharedIconAsset = false;
		h1220BgNoneDeact = false;
		h1203TimerMaxDelay = false;
		h1281MovieHotspots = false;
		h1282MovieHotGun = false;
		h1322MovieHotViewRemoval = false;
		h1520MovieHotAllCases = false;
		h1420BinocViewSwap = false;
		h1500IitemDisableNeedsActive = false;
		h1581SaveTimerPeriod = false;
		h1582KitIconListed = false;
		h1585SavePlayedPlayers = false;
		h1586SaveViewLayout = false;
		h1600SavePlayerFlag = false;
		h1601RestoredPlayerPlays = false;
		h1602SortedLists = false;
		h1603FlightSaved = false;
		h1700RewindBox = false;
		h1703SuicideFreeze = false;
		h1900VideoClickHitChain = false;
		h1901VideoBandFullWidth = false;
		h2170HeldCameraClick = false;
		h1863SuicideNoteText = false;
		c86NewGameHostPrefs = false;
		c296ActionIconClickOff = false;
		h2060AltKeys = false;
		h2083AiIconPref = false;
		h2120HistoryRowColour = false;
		h2100LoadHostPrefs = false;
		h2340MenuScreenPauses = false;
		c301GunsightCursor = false;
		c302ItemCursorReaction = false;
		h2350MovieHotCursor = false;
		c312CharViewCursor = false;
		c306ShotPhoto = false;
		h2280SaveSlotBar = false;
		c311MenuReturnPrefs = false;
	}

	/** every hypothesis switch on (`replay --hyp`) — note: h701IdeaDrop stays off, as in Shiloh */
	static Rules all() {
		Rules r;
		r.h48PlayFirstEnabled = true;
		r.h53Background = true;
		r.h58IfaceLayout = true;
		r.h59Timer = true;
		r.h60PreloadEmIcon = true;
		r.h55Explorable = true;
		r.h61IconDisable = true;
		r.h65Load = true;
		r.h66StartIcons = true;
		r.h67SavedMediaTimers = true;
		r.h68IconClickOff = true;
		r.h69Startup = true;
		r.h70MenuLayout = true;
		r.h71GameStart = true;
		r.h72SaveScreen = true;
		r.h73TriggerLocals = true;
		r.h75NavSameView = true;
		r.h77IitemHitOrder = true;
		r.h74CharView = true;
		r.h80RegVars = true;
		r.h81RegPreferences = true;
		r.h82DeselectInv = true;
		r.h83FadeBack = true;
		r.h91InitSmShootout = true;
		r.h92NativeDisplayProcs = true;
		r.h93FlightProps = true;
		r.h94AiList = true;
		r.h95SaveScreenProcs = true;
		r.h96PdaInitAddr = true;
		r.h97PdaFlipAddr = true;
		r.h76EntryHotspotOrder = true;
		r.h89QueueModel = true;
		r.h90EventCtx = true;
		r.h100PlayerMode = true;
		r.h87CharViewEnable = true;
		r.h88ExitRemoveOrder = true;
		r.h58ItemOrder = true;
		r.h101InventoryEnable = true;
		r.h102LoginInit = true;
		r.h103TimerPauseResume = true;
		r.h124DeactOwnDispatch = true;
		r.h123SharedAssetObject = true;
		r.h125SwapDisc = true;
		r.h126DialogBox = true;
		r.h121IitemKeyOrder = true;
		r.h122IitemDisable = true;
		r.h135ConversationClick = true;
		r.h136DboxHit = true;
		r.h137DboxClose = true;
		r.h138ConversationEnable = true;
		r.h130HitChain = true;
		r.h140SaveScreenOpen = true;
		r.h141GameStartLayouts = true;
		r.h142SaveSlotText = true;
		r.h143SaveComit = true;
		r.h145MediaEndInput = true;
		r.h146StopAllTimers = true;
		r.h147RandGen = true;
		r.h148NodeDone = true;
		r.h149DispEvIcons = true;
		r.h150IconBars = true;
		r.h152InvClick = true;
		r.h153OnInvClick = true;
		r.h155CharViewClick = true;
		r.h1408ReplayCharViewClick = true;
		r.h1409ConvTailMerge = true;
		r.c231ConvHistoryFlag = true;
		r.h160DboxReshow = true;
		r.h165OnIntInvClick = true;
		r.h166Phone = true;
		r.h167PdaEnable = true;
		r.h168DeselectHeld = true;
		r.h169GameMenu = true;
		r.h170InvPanel = true;
		r.h171HeldTools = true;
		r.h172RightClick = true;
		r.h174KeyFocus = true;
		r.h176ItemText = true;
		r.h177PageTurnSound = true;
		r.h178PdaNotes = true;
		r.h179RelocateIface = true;
		r.h180NativeNoops = true;
		r.h181StopPlayers = true;
		r.h182EndGame = true;
		r.h183CharTeleport = true;
		r.h184IitemHeld = true;
		r.h185ShanksVar = true;
		r.h186Email = true;
		r.h187NukeIcons = true;
		r.h188KitIcon = true;
		r.h189Prefs = true;
		r.h190Terminals = true;
		r.h191Login = true;
		r.h192Shootout = true;
		r.h193NodeLinkDone = true;
		r.h194PlayAssetAt = true;
		r.h195Photos = true;
		r.h196AddrBook = true;
		r.h197JournalBible = true;
		r.h198SelectInv = true;
		r.h199InventoryDisable = true;
		r.h200DeselectBeforePanelHide = true;
		r.h201PhoneKeyPostBack = true;
		r.h203ActionIconType3 = true;
		r.h204EmotionIconType3 = true;
		r.h205EvidenceIconType3 = true;
		r.h206IdeaIconType3 = true;
		r.h207IconDeactClearsFlag = true;
		r.h260LoginText = true;
		r.h261TimerPeriodicAlive = true;
		r.h262DboxRows = true;
		r.h263CharViewPlayerEnd = true;
		r.h280SoundNoHold = true;
		r.h320BackgroundSilent = true;
		r.h520WholeMovieBackgroundSound = true;
		r.h343CcRelayout = true;
		r.h360CharViewHeldClick = true;
		r.h361PanelRollInDrop = true;
		r.h362DropResetsInvVar = true;
		r.h363CursorAssetDeact = true;
		r.h403SaveScreenData = true;
		r.h470SaveBuilder = true;
		r.h450GunViewClick = true;
		r.h451ToolComment = true;
		r.h452VideoPlayerHit = true;
		r.h820CharViewHoverRefusal = true;
		r.h821GunShotSound = true;
		r.h823GameEndMainMenu = true;
		r.h570LoginArtIntuit = true;
		r.h573StringText = true;
		r.h574ItemTextStyle = true;
		r.h575Ing = true;
		r.h576TextPanels = true;
		r.h577MailRows = true;
		r.h578Carets = true;
		r.h500LayoutsOverDbox = true;
		r.h501DboxRemovedWhenEmpty = true;
		r.h502DboxHistoryTab = true;
		r.h503HistoryReplay = true;
		r.h1810DboxScroll = true;
		r.h601TeleportClick = true;
		r.h860SetViewLocation = true;
		r.h621AiIcon = true;
		r.h623AiClick = true;
		r.h1923IconMovieOnHover = true;
		r.h624NotePad = true;
		r.h620DimUnderLayout = true;
		r.h650StringCompare = true;
		r.h651DboxReshowQueued = true;
		r.h700DboxIdeaIcons = true;
		r.h701IdeaDrop = false;
		r.c107IdeaClick = true;
		r.h922DboxShowQueued = true;
		r.c61OnePlayer = true;
		r.h702EvidenceSave = true;
		r.h790MediaIndex = true;
		r.h791TextScroll = true;
		r.h792CaretBlink = true;
		r.h793PhotoAlbum = true;
		r.h794Sbase = true;
		r.h795UberParanoia = true;
		r.h796Forward = true;
		r.h797AddrLists = true;
		r.h799LayoutsOverBars = true;
		r.h730SmolShootout = true;
		r.h732LoadLayout = true;
		r.h733FadeStall = true;
		r.h734SelectInv = true;
		r.h736FlightReselect = true;
		r.h890TimerPause = true;
		r.h892PageUpTop = true;
		r.h894DimOnce = true;
		r.h895GameEndNoStart = true;
		r.h896ReplayKeys = true;
		r.h1060TravelStopsPlayed = true;
		r.h1123DboxReshowAfterMedia = true;
		r.h1122BgSkipOnQueuedSetView = true;
		r.h1040LboxTint = true;
		r.h1181SharedIconAsset = true;
		r.h1220BgNoneDeact = true;
		r.h1203TimerMaxDelay = true;
		r.h1281MovieHotspots = true;
		r.h1282MovieHotGun = true;
		r.h1322MovieHotViewRemoval = true;
		r.h1520MovieHotAllCases = true;
		r.h1420BinocViewSwap = true;
		r.h1500IitemDisableNeedsActive = true;
		r.h1581SaveTimerPeriod = true;
		r.h1582KitIconListed = true;
		r.h1585SavePlayedPlayers = true;
		r.h1586SaveViewLayout = true;
		r.h1600SavePlayerFlag = true;
		r.h1601RestoredPlayerPlays = true;
		r.h1602SortedLists = true;
		r.h1603FlightSaved = true;
		r.h1700RewindBox = true;
		r.h1703SuicideFreeze = true;
		r.h1900VideoClickHitChain = true;
		r.h1901VideoBandFullWidth = true;
		r.h2170HeldCameraClick = true;
		r.h1863SuicideNoteText = true;
		r.c86NewGameHostPrefs = true;
		r.c296ActionIconClickOff = true;
		r.h2060AltKeys = true;
		r.h2083AiIconPref = true;
		r.h2120HistoryRowColour = true;
		r.h2100LoadHostPrefs = true;
		r.h2340MenuScreenPauses = true;
		r.c301GunsightCursor = true;
		r.c302ItemCursorReaction = true;
		r.h2350MovieHotCursor = true;
		r.c312CharViewCursor = true;
		r.c306ShotPhoto = true;
		r.h2280SaveSlotBar = true;
		r.c311MenuReturnPrefs = true;

		return r;
	}

	/** The player option "long timers" this rule set runs with (`h1203TimerMaxDelay`). */
	LongTimers longTimers() const { return h1203TimerMaxDelay ? kLongTimersWine : kLongTimersNt; }
	/** Set the player option "long timers" (`xf --long-timers`). */
	void setLongTimers(LongTimers v) { h1203TimerMaxDelay = v == kLongTimersWine; }
};

/** What PDAFlipAddr(m) does (private in Rust). */
struct PdaFlip {
	enum Tag {
		/** show the card `dir` (+-1) steps away, wrapping: Turn(dir) */
		kPdaTurn,
		/** enable (true) / disable the two switched cards: Switch(on) */
		kPdaSwitch,
		/** rebuild the list without showing */
		kPdaRefresh
	} tag;
	int dir;
	bool on;
	PdaFlip() : tag(kPdaRefresh), dir(0), on(false) {}
	bool operator==(const PdaFlip &o) const { return tag == o.tag && dir == o.dir && on == o.on; }
	static PdaFlip Turn(int dir_) { PdaFlip f; f.tag = kPdaTurn; f.dir = dir_; return f; }
	static PdaFlip Switch(bool on_) { PdaFlip f; f.tag = kPdaSwitch; f.on = on_; return f; }
	static PdaFlip Refresh() { return PdaFlip(); }
	/** 0 -> Turn(1), 2 -> Switch(true), 3 -> Switch(false), 4 -> Refresh, else Turn(-1) */
	static PdaFlip of(uint32 mode) {
		switch (mode) {
		case 0: return Turn(1);
		case 2: return Switch(true);
		case 3: return Switch(false);
		case 4: return Refresh();
		default: return Turn(-1);
		}
	}
};

/** Number of save / load slots (H403) */
const uint SAVE_SLOTS = 3;
/** The save screen's and the load screen's layouts (H72, H95) */
const uint32 SAVE_SCREEN = 0x14269;
const uint32 LOAD_SCREEN = 0x142ca;

/** What a key does on the save / load screen (private in Rust). */
struct SaveKey {
	enum Tag {
		/** move the selection by +1 / -1 slot: Step(n) */
		kSaveKeyStep,
		/** SaveLoadComit(1) / SaveLoadComit(0): Commit(arg) */
		kSaveKeyCommit,
		/** Select, Print Screen, Delete: ignored, although their virtual-key codes equal the characters `)`, `,`, `.`
		 * (H403, static) */
		kSaveKeyIgnore,
		/** edit the typed buffer (save mode) */
		kSaveKeyEdit
	} tag;
	int step;
	uint32 commit;
	static const uint32 TAB = 0x09;
	static const uint32 ENTER = 0x0d;
	static const uint32 ESC = 0x1b;
	static const uint32 UP = 0x26;
	static const uint32 DOWN = 0x28;
	static const uint32 SELECT = 0x29;
	static const uint32 PRINT_SCREEN = 0x2c;
	static const uint32 DELETE = 0x2e;
	static const uint32 BACKSPACE = 0x08;
	/** the longest name the buffer takes */
	static const uint MAX_NAME = 21;
	SaveKey() : tag(kSaveKeyEdit), step(0), commit(0) {}
	static SaveKey Step(int n) { SaveKey k; k.tag = kSaveKeyStep; k.step = n; return k; }
	static SaveKey Commit(uint32 a) { SaveKey k; k.tag = kSaveKeyCommit; k.commit = a; return k; }
	static SaveKey Ignore() { SaveKey k; k.tag = kSaveKeyIgnore; return k; }
	static SaveKey Edit() { return SaveKey(); }
	static SaveKey of(uint32 key) {
		switch (key) {
		case TAB:
		case DOWN: return Step(1);
		case UP: return Step(-1);
		case ENTER: return Commit(1);
		case ESC: return Commit(0);
		case SELECT:
		case PRINT_SCREEN:
		case DELETE: return Ignore();
		default: return Edit();
		}
	}
};

/**
 * H308: a StartVideoText(text, day var, time var, flag var) request (FUN_004842b0): the text AssetRef and the three
 * variables' values at the call; `serial` counts the calls (a new overlay each)
 */
struct VideoText {
	uint32 action, asset;
	/** Rust `time` (renamed: `time` is a forbidden symbol in ScummVM) */
	int32 day, timeVal, flag;
	uint32 serial;
	/** H312: the runner's clock (ms) when the request ran (display timing) */
	uint64 at;
	VideoText() : action(0), asset(0), day(0), timeVal(0), flag(0), serial(0), at(0) {}
	bool operator==(const VideoText &o) const {
		return action == o.action && asset == o.asset && day == o.day && timeVal == o.timeVal && flag == o.flag &&
		       serial == o.serial && at == o.at;
	}
};

/**
 * The world (Rust `World<'a>`, Clone). Every member is public: Rust's private fields are visible to all of `world`'s
 * submodules, i.e. to every world .cpp file. Fields named like a method get a leading `_` (`_layouts`, `_explorables`,
 * `_charViews`). Rust `VecDeque` -> Common::Array (push_back / remove_at(0)); `HashSet<K>` -> HashMap<K, bool>.
 */
class World {
public:
	const Hdb *h;
	const Hdb *gam;
	Rules rules;
	Vars vars;
	// --- private in Rust ---
	/** VCEnabled objId -> (target objId, target classId) — XFiles.gam (C15) */
	Common::HashMap<uint32, Tup2<uint32, uint32> > enabledRec;
	/** (classId, objId) -> flag; absent = enabled (C15). Key = key2(classId, objId). */
	Common::HashMap<uint64, byte, Hash64> enabled;
	/** owner -> registered TriggerList (C20) */
	Common::HashMap<uint32, uint32> registered;
	// --- public in Rust ---
	/** H1122: the closed-loop runner sets it before each action: a type-4 (SetView) action message is still queued */
	bool setViewQueued;
	// --- private in Rust ---
	Common::Array<QItem> queue;
	/** C24: messages posted while X runs go before the older pending ones, in post order */
	uint ins;
	bool started;
	// --- public in Rust ---
	Opt<uint32> view;
	Opt<uint32> viewpoint;
	/** the current Node / Location (SetStartView, H125 SwapDisc) */
	Opt<uint32> node;
	Opt<uint32> location;
	// --- private in Rust ---
	/** H125: a SwapDisc's exit still to run: (old ViewPoint, old Location, old Node, new Node, new Location) */
	Opt<Arr<Opt<uint32>, 5> > travel;
	/** H126: the dialogue box: (CharView, VCConversationList, built Conversations with their assets) */
	Opt<Tup3<uint32, uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > dbox;
	/** H126: dialogue boxes posted whose command has not run yet (list) (VecDeque) */
	Common::Array<uint32> dboxPending;
	/** H136: the box's state is 1 (shown: lines in the talk list, hit-testable) */
	bool dboxShown;
	// --- public in Rust ---
	/** H262: VCConversationHistory — Conversations asked (clicked from the talk panel), save order */
	Common::Array<uint32> convHistory;
	/** H502: the box's selected panel: 0 = TALK, 1 = HISTORY */
	byte dboxTab;
	/** H1810: the box panels' scrollers (TALK, HISTORY): the first row shown, reset to the top when the box is shown again */
	Arr<uint, 2> dboxScroll;
	/** H1812: the thumb being dragged — the pointer's offset from the thumb's top at the button-down */
	Opt<int32> dboxDrag;
	/** Display record (H308): the last StartVideoText request — no trigger-level effect (H92), the front-end draws it */
	Opt<VideoText> videoText;
	/** Display aid (H312): the runner's clock, set by `Runner::advance` (no rule reads it) */
	/** Rust `clock` (renamed: `clock()` is a forbidden macro in ScummVM) */
	uint64 clockMs;
	/** HYPOTHESIS H550 (live play only): `Some(base)` makes RandGen / RandGenRange draw the original's value,
	 * `randGenValue` seeded with `base + clock` (standing for timeGetTime) */
	Opt<uint32> liveRand;
	/** H1836 (port feature, the game language): the string table that replaces the HDB's own `XfilesT.dll` strings
	 * (`Hdb::resStrings`) — the English data set's, same ids; null = the HDB's. Set by `Session::set_game_lang`. */
	Common::SharedPtr<Common::HashMap<uint32, Common::String> > langStrings;
	/** H2390 (port feature): the string table SetLanguage reads its text from (`Session::pic_lang`); null = the HDB's own */
	Common::SharedPtr<Common::HashMap<uint32, Common::String> > layoutStrings;
	/** H2390: the last SetLanguage's (text AssetRef, string variable), written again at a game-language switch */
	Opt<Tup2<uint32, uint32> > setLanguage;
	/** H2401 (port feature): the 2.05 HDB's button moves an item's Activation also runs; null = none */
	Common::SharedPtr<LangRelocs> langRelocs;
	/** H1320 (e2e input): without the live generator, the Views DoSmolShootout picked on the original, in order (VecDeque) */
	Common::Array<uint32> smolTracePicks;
	/** H1320: SmIsWillShot1's draws on the original (hit = REG 0x52b0 right after it), in order (VecDeque) */
	Common::Array<bool> smolTraceWill;
	// --- private in Rust ---
	/** H135 / H139: the Conversation whose line is playing and the played assets not yet deactivated */
	Opt<Tup2<uint32, Common::Array<uint32> > > dboxSeq;
	// --- public in Rust ---
	/** H1123: the runner sets it before a line's end command: a non-looping media player is still in its FIFO */
	bool mediaBusy;
	/** H1123: the line's end found media playing; the box decision waits for the FIFO to empty */
	bool dboxReshowWaiting;
	Common::Array<uint32> hotspots;
	// --- private in Rust ---
	Opt<uint32> pendingEntry;
	Common::HashMap<uint32, uint32> vpOfView;
	/** H53: background AssetRef currently chosen for the View */
	Opt<uint32> background;
	/** H58: layouts shown (runtime object exists), with their items and the items' assets, item order (Rust `layouts`) */
	Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > _layouts;
	/** H130: shown layouts set as View by SetIFLAsView; dropped with the layout's hide */
	Common::Array<uint32> layoutsAsView;
	/** H58/H60: runtime objects created but not activated yet: their activation creates the children */
	Common::Array<uint32> pendingChildren;
	// --- public in Rust ---
	/** H165–H174: native device state (devices.h) */
	Devices dev;
	/** H175–H198: native state of the type-6 procedures (procs.h) */
	Procs px;
	/** H570–H578: the FBI computer's native screen state (computer.h) */
	Pc pc;
	/** H621–H623: the AI icon's native state (ai.h) */
	Ai ai;
	/** H624: the PDA note pad's native state (pda.h) */
	NotePad notesUi;
	// --- private in Rust ---
	/** H60: EmotionIcons whose runtime object exists */
	Common::Array<uint32> icons;
	/** H60/H61: EmotionIcons activated and not deactivated, with the assets their activation created */
	Common::Array<Tup2<uint32, Common::Array<uint32> > > iconsActive;
	/** H1181: active inventory objects and the AssetRefs their activation built */
	Common::Array<Tup2<uint32, Common::Array<uint32> > > invAssets;
	/** H55: VCExplorables of the current View registered and active, registration order (Rust `explorables`) */
	Common::Array<uint32> _explorables;
	/** H59: owners in registration order with the timer ids their TriggerList subscribes to */
	Common::Array<Tup2<uint32, Common::Array<byte> > > timerSubs;
	/** H65: the save's start (Node, Location, ViewPoint, View), taken by the next SetStartView */
	Opt<Arr<uint32, 4> > pendingStart;
	// --- public in Rust ---
	/** H65: the save's restore mode (a VCGameState field) */
	int16 restoreMode;
	/** H65 / C30: restore window open */
	bool restoring;
	// --- private in Rust ---
	/** H67: restored timer messages posted and not run yet: (id, ms, periodic), post order (VecDeque) */
	Common::Array<Tup3<byte, uint32, bool> > restoredTimers;
	/** H70: engine-built type-5 messages pending: (layout, mode) (VecDeque) */
	Common::Array<Tup2<uint32, byte> > engineLayouts;
	/** H90: the expired timer id of the next Timer fire (its event-context map {0: id}) */
	Opt<byte> timerCtx;
	/** H97: engine-built type-3 messages pending: (class, objId, state) (VecDeque) */
	Common::Array<Tup3<uint32, uint32, byte> > engineEnables;
	/** H80: the variable bound by RegCurrInvVar (read by SetFLightProps, H93) */
	Opt<uint32> currInvVar;
	/** H80: the "no item" value RegCurrInvVar stored (Inventory_None = 0 in XFiles.gam) */
	int32 currInvNone;
	/** H96: PDA address cards and the shown index */
	Common::Array<uint32> pdaAddrs;
	uint pdaIndex;
	/** H71: the 0xdb79 object exists */
	bool gameIcon;
	/** H140 / H143: the save / load screen returns to the main menu when closed */
	bool saveFromMenu;
	// --- public in Rust ---
	/** H142: the selected save slot */
	uint saveSlot;
	/** H403: the slot names (the front-end fills them from its saves directory) */
	Arr<Common::String, 3> saveNames;
	/** C311: ReturnMainMenu wrote the Preferences to the host's (the front keeps them, as after a Save) */
	bool prefsWritten;
	/** H403: the typed name buffer (None = nothing typed since the slot was selected) */
	Opt<Common::String> saveEdit;
	// --- private in Rust ---
	/** H403: SaveKeyPress ran without a known key (a replayed trace): the typed name is unknown, not empty */
	bool saveNameUnknown;
	/** H67: restored media players posted and not run yet (AssetRef), post order (VecDeque) */
	Common::Array<Tup2<uint32, uint32> > restoredPlayers;
	/** H1601: the saved position (ms) of each restored player (l64 record's third word) */
	Common::HashMap<uint32, uint32> restoredPos;
	/** H100: AssetRefs with a looping player (never removed at media end) (HashSet) */
	Common::HashMap<uint32, bool> loopingPlayers;
	/** H146: timers the core knows to run (id, periodic), start order; engine-built type-2 stop messages pending */
	Common::Array<Tup2<byte, bool> > timersRunning;
	Common::Array<byte> engineTimerStops;
	/** H148: RegCurrNode's variable, RegNode3Vars' four, RegNode6Vars' two */
	Tup3<Opt<uint32>, Opt<Arr<uint32, 4> >, Opt<Arr<uint32, 2> > > nodeVars;
	/** H450: RegViewState's variable */
	Opt<uint32> viewStateVar;
	/** H1420: RegViewSpecial's variable (pub(super)) */
	Opt<uint32> viewSpecialVar;
	/** H145: AssetRefs the core played (type 1 / 7, restored or CharView players) and has not deactivated (HashSet) */
	Common::HashMap<uint32, bool> played;
	/** C61: AssetRefs whose type-1 / type-7 player exists (registered by a play, not deactivated yet) (HashSet) */
	Common::HashMap<uint32, bool> livePlayers;
	/** H68: icons whose state-0 command is pending */
	Common::Array<uint32> iconsOff;
	/** H203–H206: Action / Evidence / Idea icon objects built and not removed (list order) */
	Common::Array<IconObj> iconObjs;
	/** H203–H206: icons in state 1 (placed) */
	Common::Array<uint32> iconState1;
	/** H205: DispEvIcons' flag */
	bool evIconsShown;
	/** H74: VCCharViews of the current View built at its activation and not deactivated, build order (Rust `char_views`) */
	Common::Array<uint32> _charViews;
	// --- public in Rust ---
	/** HYPOTHESIS H1409: a played line's f30 AssetRef -> the f34 AssetRef of the same movie file its player runs on into */
	Common::HashMap<uint32, uint32> mediaTail;
	// --- private in Rust ---
	/** H74: CharViews whose media wrapper registration (TL 0) was predicted and not yet seen by `World::registerOwner` */
	Common::Array<uint32> cvWrapperRegs;
	/** H74: CharViews whose wrapper command is pending, post order */
	Common::Array<uint32> cvPlayers;
	/** H601: the CharView a CharTeleport targets: (View, CharView), kept by the transition object, read by that View's activation */
	Opt<Tup2<uint32, uint32> > teleportCv;
	/** H601: CharViews built with the teleport-click flag (their wrapper queues a mouse command when it is removed) */
	Common::Array<uint32> cvClick;
	/** H74: (AssetRef, CharView) whose media player is posted and not run yet (VecDeque) */
	Common::Array<Tup2<uint32, uint32> > cvAssets;
	/** H76: lifecycle fires held behind queued actions */
	Opt<Held> held;
	// --- public in Rust ---
	/** H701 (provisional): the IdeaIcon picked up by a click, dropped by the next click; C107: the icon being clicked */
	Opt<uint32> ideaDrag;
	/** H1814: the owner the left button went down on and is still held on — IsIItemHeld's answer (H184) */
	Opt<uint32> heldItem;
	// --- private in Rust ---
	/** C107: an idea's answer is being started (H135's state-0 command already came at the button-down) */
	bool ideaAnswerPlaying;
	/** H76 in the closed-loop runner: the runner's command queue places and releases the hold (`h76Held`, `h76ReleaseId`) */
	bool h76External;
	/** H76: id of the last hold */
	uint64 h76Seq;
	/** H89: fires whose posts are awaited before the next command runs (lock-step) */
	Common::Array<Tup2<uint32, byte> > h89Await;
	/** H89: fires that came before their queued command (lock-step) */
	Common::Array<Tup2<uint32, byte> > h89Prefired;
	// --- public in Rust ---
	/** H89: commands run out of order because a message behind them was dispatched / a new transition came (lock-step) */
	uint h89Flushes;
	Common::Array<Out> out;

	// ======== methods (all `impl World` blocks of the world .rs files; the group comment names the implementing .cpp) ========

	// ---- world/mod.rs -> world/world.cpp ----
	/** H550: the drawn value in live play, else None (unknown, H147) */
	Opt<int32> liveRandValue(int32 lo, int32 hi) const;
	World(const Hdb &h, const Hdb &gam, const Rules &rules);
	/** H65: if the gam is a save (has a VCGameState 0x57), take its start (Node, Location, ViewPoint, View) and restore mode for the next SetStartView. ... */
	Opt<Arr<uint32, 4> > loadSavedStart();
	/** H1601: the saved position (ms) a restored player of `asset` resumes at (taken once) */
	Opt<uint32> takeRestoredPosition(uint32 asset);
	/** HYPOTHESIS H100: `asset` has a looping player — at its media end it is not removed. */
	bool playerLoops(uint32 asset) const;
	/** H1585: `asset` has a player a save lists in l64 — a looping one, or (rule on) a type-1 / 7 one still playing (fo-196-end.x l64 = [0xda7e] from action ... */
	bool playerSaved(uint32 asset) const;
	/** H65: the restore window closes (the type-0x14 command with value 0). */
	void endRestore();
	/** C15: VCEnabled flag of (class, objId); no record -> enabled. */
	bool isEnabled(uint32 cls, uint32 id) const;
	/** C20: TriggerList of an owner from its HDB field. View f3c, VCAssetRef f3c & 0xffffff, VCExplorable f44, VCLocaton f6c, VCViewPoint f74 ... */
	Opt<uint32> triggerListOf(uint32 owner) const;
	Common::Array<uint32> navList(uint32 view) const;
	/** HYPOTHESIS H50 (static): the ViewPoint whose list part contains the View (1657/1657 Views are in exactly one list). */
	Opt<uint32> viewpointOf(uint32 view) const;
	/** C6: transition kind from the VCNav's HotSpot type (live globals 0x11c/0x11d/0x11e -> 1/2/3, else 0). The type is read from HotSpot.region.kind — ... */
	uint32 navKind(uint32 vcnav) const;
	/** (trigger, event, ActionList) of the triggers in a TriggerList, in list order. */
	Common::Array<Tup3<uint32, byte, uint32> > triggers(uint32 tl) const;
	/** Register `owner`'s TriggerList (C20). Returns the TL, or None if the owner's TL rule is unknown (then nothing is registered — the caller may supply ... */
	Opt<uint32> registerOwner(uint32 owner); // Rust `register` (a C++ keyword)
	void registerTl(uint32 owner, uint32 tl);
	/** HYPOTHESIS H59 (static, at trigger registration, FUN_00480e70): for every Timer (7) trigger of the TriggerList, every action of its ActionList with a ... */
	Common::Array<byte> timerIds(uint32 tl) const;
	/** HYPOTHESIS H59: registered owners subscribed to timer `id`, registration order (one command per expired id; each object fires Timer iff the id is in ... */
	Common::Array<uint32> timerSubscribers(byte id) const;
	/** HYPOTHESIS H90: a Timer (7) fire for expired timer `id`: the timer command builds the event-context map {0: id} that the fire hands to the trigger. ... */
	void timerCtxNext(byte id);
	/** Fire `event` on `owner` (C19): every trigger of the owner's registered TriggerList whose event (fe8) matches posts its ActionList (fe4), in list ... */
	void fire(uint32 owner, byte ev);
	/** HYPOTHESIS H126 — DisplayDBox (FUN_00481660): a box of the same CharView → nothing; another box → removed first; then the CharView's f48 ... */
	void displayDbox(uint32 cv);
	/** HYPOTHESIS H126 — the dialogue box's command (cmd 0; no Activation fire): every enabled VCConversation of the list (C15) is built (REG TL f3c) and ... */
	bool dboxRun();
	/** H922: the box's queued state-1 command — the box still of `list` and not shown: state 1 (H136 / H700). */
	void dboxShowCmd(uint32 list);
	/** HYPOTHESIS H126 — the box's removal (FUN_004bdc30) deactivates each built Conversation, then its asset. */
	void removeDbox();
	/** H1181: the runtime asset object of AssetRef `a` is held by an active icon other than `owner` (or a shown item) */
	bool iconAssetHeld(uint32 a, uint32 owner) const;
	/** HYPOTHESIS H58/H60: what the activation of a layout / item / emotion icon runtime object creates. */
	void createChildren(uint32 owner);
	/** HYPOTHESIS H74 — the command of a CharView's media wrapper runs (FUN_00480fe0; fo-020 215.97): no Activation fires; the first enabled AssetRef of the ... */
	bool charViewPlayer(uint32 charView);
	/** HYPOTHESIS H66 — the start-icon builder (FUN_00477940), called by SetStartView after the View setup. Each created object is registered by its ... */
	void startIcons(uint32 action, bool load);
	/** HYPOTHESIS H67 — the Load-only head of the start-icon builder (before the start icons): VCGameState f1a8 = a VCIFaceLayout to show (H732); l64: per ... */
	void restoreMediaTimers(uint32 action);
	/** HYPOTHESIS H67: the oldest restored media player's command runs (trace: the player's activation command dispatched; fo-013 134.10 → REG 0x76bf TL 0 ... */
	bool runPlayer();
	/** HYPOTHESIS H145 (H84 path): the media of `asset`'s player ended and the (non-looping) player was removed → the AssetRef's Deactivation, if the core ... */
	bool mediaEnd(uint32 asset);
	/** HYPOTHESIS H68: the state-0 command of `icon` posted by an icon click runs (trace: the state command dispatched on the icon): an active icon is ... */
	bool iconOff(uint32 icon);
	/** HYPOTHESIS H69 — application start (traced fo-005 / fo-009 / fo-017 4.9–20.5 s): AssetRef 0xf3d6 is registered (TL 0) and posted; then, for each id ... */
	void startup();
	/** HYPOTHESIS H71 — game start FUN_0048cd70 (new game: main menu "New"; Load: SaveLoadComit; static + fo-009/010/013.. 017: the game-start media reset ... */
	Common::Array<Tup2<uint32, int32> > prefValues() const;
	/** C86: the host's Preferences written into their variables (each keeps its type, as RegPreferences' read-back, H81 state 5) */
	void setPrefs(Slice<Tup2<uint32, int32> > prefs);
	void gameStart();
	/** Objects of `cls` in XFiles.hdb (objId order) that are enabled now (C15). */
	Common::Array<uint32> enabledOf(uint32 cls) const;
	/** A list blob of the save's VCGameState (H66): little-endian u32 records of `size` bytes (the blob's length / size records). None if the gam has no ... */
	Opt<Common::Array<Common::Array<uint32> > > savedList(const Common::String &field, uint size) const;
	/** First enabled AssetRef of an AssetRefList (not in the C15 table → enabled). */
	Opt<uint32> firstEnabledAsset(uint32 list) const;
	void post(Msg msg, const PostSrc &src);
	/** HYPOTHESIS H201: a message the main loop posts from a native timer's command list goes to the back of the queue, not to the C24 insert point. */
	void postBack(Msg msg, const PostSrc &src);
	/** A queue command starts running: later posts go to the front (C24). */
	void beginDispatch();
	/** The queued action messages, queue order (H89 commands left out). */
	Common::Array<Msg> pending() const;
	/** Dispatch the head of the queue (C24 FIFO + front insertion). */
	Opt<Msg> next();
	/** Dispatch a specific action out of order (used by a driver to follow an external schedule). */
	Opt<Msg> take(uint32 action);
	/** Condition of an action (C21): no prefix -> true; prefix -> H46 operand pair (C22). */
	Opt<bool> condition(const Msg &msg);
	/** Run an action whose condition held (interpreter FUN_00433540, switch on type & 0x7f). */
	void execute(Msg msg);
	void executeMsg(Msg msg);
	/** type 0: variable op on the operand pair after the optional prefix (H46, C22) */
	void execVariable(const Action &a, Slice<byte> body, uint32 trigger);
	/** type 1: play an AssetRefList (C23: blob [u32 AssetRefList][u8]; the AssetRef is registered and activated). Which element plays is HYPOTHESIS H48 ... */
	void execPlay(const Action &a, Slice<byte> body);
	/** HYPOTHESIS H59 — type 2 (FUN_00428700): blob `[u32 ms][u8 id][u8 flags]` (id = byte 4, mode = byte 5 & 0x7f, periodic = byte 5 & 0x80). A running ... */
	void execTimer(const Action &a, Slice<byte> body);
	/** HYPOTHESIS H58 — type 5 (FUN_0044ec80): blob `[u32 VCIFaceLayout][u8 mode]`. Mode 0: unless a runtime object of that layout exists, build one (REG TL ... */
	void execLayout(const Action &a, Slice<byte> body);
	/** HYPOTHESIS H70 / H140: a menu opens the load screen (load mode, "return to the menu" set, show 0x142ca) or the save screen (save mode, "return to the ... */
	void menuScreen(uint32 layout, bool fromMenu);
	/** H143 / H403: SaveLoadComit(arg). Save mode, arg ≠ 0: the typed name, else the slot's name; none → the game's message box and nothing else (not shown ... */
	void saveComit(uint32 action, uint32 arg);
	/** "The screen closes": a hide of the screen `on`; opened from the menu, hides of both screens follow (a hide of a screen not shown does nothing: fo-030 ... */
	void closeSaveScreen(uint32 on);
	/** H403: SaveKeyPress with the event's key: Tab / Down / Up move the selection, Enter / Esc commit / cancel, Select / Print Screen / Delete are ignored ... */
	void saveKey(uint32 action, uint32 key);
	/** The slot one step from the selected one in direction `dir` (±1, wrapping). On the load screen the step goes on to the nearest slot with a name; with ... */
	uint steppedSlot(int dir, bool load) const;
	/** The slot text items of the shown screen (`exetables`: the save or the load screen's list). */
	Common::Array<uint32> slotItems(bool load) const;
	/** Every slot item of the save screen shows its text anew (H142). */
	void showSlotTexts();
	/** The selected save slot's item shows its text anew (H142 / H403). */
	void showSelectedSlotText();
	/** The text a save / load slot item shows (H403): the typed buffer on the selected save slot, else the slot's name. */
	Common::String saveSlotText(uint slot) const;
	/** HYPOTHESIS H70: the engine posts a type-5 message for `layout` / `mode` (action id 0, not an act_post). */
	void engineLayout(uint32 layout, byte mode);
	/** Type 5 (H58) on `layout` with `mode`, run by action `action` (0 = an engine-built message, H70). */
	void layoutCmd(uint32 action, uint32 layout, byte mode);
	/** HYPOTHESIS H58 order: InterfaceItem sort key (f4c & 0xff). */
	uint32 itemKey(uint32 i) const;
	/** HYPOTHESIS H58 order: insert position in the sorted container (FUN_004390e0): key ≥ the last element's → appended; smaller → before the first element ... */
	uint containerInsertPos(Slice<uint32> order, uint32 item) const;
	/** HYPOTHESIS H58 order: `items` inserted one by one (build order) into the layout's sorted container. */
	Common::Array<uint32> itemContainerOrder(const Common::Array<uint32> &items) const;
	/** Where an Enable-built item of a shown layout goes (H58 order; without the rule at the end). */
	uint itemContainerPos(uint32 layout, uint32 item) const;
	/** Layouts shown (H58), with their items. */
	const Common::Array<Tup2<uint32, Common::Array<Tup2<uint32, Opt<uint32> > > > > &layouts() const { return _layouts; }
	/** H130: shown `layout` set as View by SetIFLAsView (its own hit-test category). */
	bool layoutAsView(uint32 layout) const;
	/** type 3: Enable (C16; blob [u32 VCEnabled][u32][u8 state]). The state table is the one the nav filter reads (C15). VCNav targets in the current View's ... */
	void execEnable(const Action &a, Slice<byte> body);
	/** H1124 (e2e `--chained`, a segment boundary = save → Load): the Load's start procedures run RegViewState again (H80: its variable := 0, type 0; H1121 ... */
	void loadRegWrites();
	/** H1122: a type-4 action message is still queued (the runner's queue, or the world's own in lock-step) */
	bool setViewQueuedNow() const;
	/** H1122: the queue walk's test — the queued message's action is of type 4 (SetView) */
	bool isSetViewAction(uint32 action) const;
	/** Type-3 effect on (`cls`, `target`) with `state`, run by action `action` (0 = an engine-built type-3 message, H97). */
	void enableTarget(uint32 action, uint32 target, uint32 cls, byte state);
	/** HYPOTHESIS H101 (static FUN_0049bbc0, post-hoc fo-025: 0x7c6b 402.85 → REG 0x7afb 402.96, Act 415.74 → REG + Act 0x7af7 / 0x7af9 / 0xd53d). */
	void enableInventory(uint32 action, uint32 target, bool on);
	/** HYPOTHESIS H55 (post-hoc fo-005..fo-009): an Enable turning on a member of the current View's f38 list registers it (fo-005 0xf493 → REG 0xac5d, Act ... */
	void enableExplorable(uint32 action, uint32 target, bool was, bool on);
	/** View.f38 (VCExplorableList) members, list order. */
	Common::Array<uint32> explorableList(uint32 view) const;
	void registerExplorable(uint32 x, Opt<uint32> action);
	/** VCExplorables registered and active in the current View (H55). */
	const Common::Array<uint32> &explorables() const { return _explorables; }
	/** type 4: Set View (C18; blob [View][Node][Location][ViewPoint]); the current View -> no transition. */
	void execSetView(const Action &a, Slice<byte> body);
	/** type 6: named procedure (C25). Only procedures whose effect is trace-backed are run. H96: the PDA address list = enabled AssetRefs of InterfaceItem ... */
	void pdaCollect();
	/** H96: show the current address card in InterfaceItem 0x89f8 if its object exists: same asset → nothing; else the old asset is removed (Deact) and the ... */
	void pdaShow();
	/** H72 / H95: load mode = the load screen 0x142ca is shown */
	bool loadScreen() const;
	/** H2280: the selection bar of the shown save / load screen moved to `save_slot` (its rect: the bar's picture and hit rect follow, H179's `item_rects`) ... */
	void saveBarFollow();
	/** H148: SetIsNode3Done — the RegNode3Vars result variable := "node 3 done": the current node is 3, VCVariable 0x1402 is 1, the first bound variable is ... */
	void setNode3Done();
	/** H148: SetIsNode6Done — the RegNode6Vars result variable := the current node is 6 and its first variable is 1. */
	void setNode6Done();
	/** H97 / C52: PDAFlipAddr on the address card list — nothing with fewer than two cards. */
	void pdaFlip(PdaFlip flip);
	/** H93 / H1042 / H1603: SetFLightProps(n, c1, c2) stores the flashlight's dark mode (n = 2), wide beam (c1 = 'O') and brightness class (c2: 'B' 0, 'D' ... */
	void setFlashlightProps(uint32 action, Slice<uint32> args);
	void itemTextAsset(uint32 item);
	void execProc(const Action &a, Slice<byte> body, uint32 trigger);
	/** Click on a nav-hotspot (C1–C3): dest = the VCNav's destView, kind from its HotSpot (C6). */
	void clickNav(uint32 vcnav);
	/** transition_new(dest, kind) and the lifecycle of C23. `vp` = the ViewPoint of `dest` if known; `pre_act` = owners activated after the View's ... */
	void transition(uint32 dest, uint32 kind, const TransSrc &src, Opt<uint32> vp, Slice<uint32> preAct);
	/** C23 after the old View's (and background's) Deactivation: old nav-hotspots, old Explorables, ViewPoint change, Activation of the new View. */
	void exitTail(uint32 dest, Opt<uint32> vp);
	/** HYPOTHESIS H125 — the rest of a SwapDisc travel after the old ViewPoint's Deactivation (fo-027: Deact 0x2b2 390.67, Location 0x12f 390.96 → its 26 ... */
	void travelTail(Opt<uint32> oldLoc, Opt<uint32> oldNode, Opt<uint32> node, Opt<uint32> loc);
	/** H74: deactivate (and forget) the old View's CharViews. */
	void exitCharViews();
	/** H74: build CharView `c` of `view` (TL f54) and post its activation. */
	void buildCharView(uint32 c, uint32 view);
	/** HYPOTHESIS H87 (static FUN_00492170; no traced case): a changed CharView flag. Enable: the current View's f30 list; the member with that objId is ... */
	void enableCharView(uint32 target, bool was, bool on);
	/** The new View was activated: build nav-hotspots of its enabled VCNavs (C15, C23). */
	void viewActivated(uint32 view);
	/** HYPOTHESIS H53: (re)choose the current View's background — first enabled AssetRef of View.f2c. */
	void chooseBackground();
	/** nav-hotspot: registered with TL 0 (C20) and activated (C23). */
	void buildHotspot(uint32 vcnav, const HotspotSrc &src);

	// ---- world/ai.rs -> world/ai.cpp ----
	/** Pref_bArtificialIntuition on (a missing variable counts as on, as the registry default) */
	bool aiPrefOn() const;
	/** H621 / H622: SetAIList / ClearAIList / SetAIGlow (native state only; no registration, event or post — as H94). */
	void aiProc(const Common::String &name, Slice<uint32> args);
	/** The list's actions in order. */
	Common::Array<uint32> aiActions() const;
	/** The action's condition with the AI trigger (no condition → true; not evaluable → false). */
	bool aiCond(uint32 action) const;
	/** HYPOTHESIS H621: the icon is lit (not dimmed) while it glows or an action of the list has a holding condition. The original re-evaluates at SetAIList ... */
	bool aiLit() const;
	/** HYPOTHESIS H623, a click on the icon: glowing → Set View to SetAIGlow's View (if any); else the hint list is walked once round from the remembered ... */
	void aiClick();
	/** The save's AI list (VCGameState f54 list, f58 trigger). */
	void aiSeed();

	// ---- world/computer.rs -> world/computer.cpp ----
	static void pcSet(Common::Array<Tup3<uint32, Src, Style> > &list, uint32 item, const Src &src, Style style);
	/** A native text object in `item` (REG owner 0 + Activation as H102) with `text` */
	void pcText(uint32 item, const Common::String &text, Style style);
	/** `item` shows the text AssetRef `asset` (H176's object) in `style` */
	void pcAssetText(uint32 item, uint32 asset, Style style);
	/** The current text panel shows the asset's text (0: empty); the scroller restarts at the top (H791) */
	void pcPanel(uint32 asset, Style style);
	/** An InterfaceItem's whole f44 AssetRefList */
	Common::Array<uint32> itemList(uint32 item) const;
	/** Adds a mail to the pending-mail list unless it is pending or in the inbox already (as SendEmail, H186) */
	void queueMail(uint32 mail);
	/** The first of `keys` (in order) one of whose words — list entries 1.. — equals `query` (lower case) ignoring letter case: (its position, its whole ... */
	Opt<Tup2<uint, Common::Array<uint32> > > firstKeyed(Slice<uint32> keys, const Common::String &query) const;
	Common::Array<IngRecord> ingRecords() const;
	/** Hides every record's photo and frame item */
	void ingHidePictures();
	/** The record view emptied (also INGClear, H190): pictures and labels off, value texts and the panel empty */
	void ingClear();
	/** Shows record `pos`: its pictures, field notes, 8 texts and the labels; Forward will send its name */
	void ingShowRecord(uint pos);
	/** A fixed reply instead of a record: the view cleared, `text` in the message area, nothing to forward */
	void ingShowReply(uint32 text, Style style);
	/** Nothing to forward: the shown object forgotten, Forward off */
	void ingForgetShown();
	/** INGSearch (H575): look the typed text up in the chosen category, then answer */
	void ingSearch(uint32 action);
	/** Category 'N': the first record named `query`, shown when it lives in `database` */
	IngOutcome ingByName(const Common::String &query, byte database);
	/** The directory entry whose number ends in the 10 characters `number`; None also when an entry before it cannot be read */
	Opt<int32> ingPhoneEntry(const Common::String &number) const;
	/** Category 'P': a 10-character number (spaces, '-', parentheses ignored) in the phone directory */
	IngOutcome ingByPhone(const Common::String &query, uint32 action);
	/** Category 'L': the rental car's plate in Civilian ('Z') or the NSA car's in Gov't/Military ('G') */
	IngOutcome ingByPlate(const Common::String &query, byte database);
	/** H575 / H795: the NSA plate's consequences — its PDA note, and on the first search iUberParanoia + 2 and IFL_bINGHaveSearchedForNSACar := 1; without ... */
	IngOutcome nsaPlateFound();
	/** INGDisplayCook (H575): with 0x13e7 = 0 Mark Cook's record (and once a session its post), else the restricted text */
	void ingDisplayCook(uint32 action);
	/** INGKeyPressed (H575): Enter posts (0x9dcb, 0x9f86); else the key edits the typed text (max 30) and the field shows it */
	void ingKey(uint32 action);
	/** MSKeyPressed (H790): Enter posts (0xe90c, 0xe90d); else the key edits the typed words (max 25), the field shows them and the caret follows */
	void mediaKey(uint32 action);
	/** MediaSearch (H790): "Results on" shows the typed words; the first key item they match gives the article for the panel and for Forward; the typed ... */
	void mediaSearch(uint32 action);
	/** H793: a save's VCPhoto records (class 0x59: f64 = the picture AssetRef, f95 = downloaded), in record order; the camera holds the ones not downloaded ... */
	void pcSeed();
	/** H793: the downloaded photos the album shows (indices into `photos`): from the offset, one per thumbnail slot */
	Common::Array<uint> albumShown() const;
	/** The thumbnail slot item of shown photo `k` (H793) */
	Opt<uint32> albumSlot(uint k) const;
	/** Download usable (its grey picture hidden) or not */
	void photoDownloadButton(bool usable);
	/** Delete usable (its grey picture hidden) or not */
	void photoDeleteButton(bool usable);
	/** PhotoInit (H793): offset and enlargement reset; Download usable iff a photo is still in the camera; Delete not */
	void photoInit();
	/** PhotoDownload (H793): the camera's photos move into the album until it holds 60 (then the "album full" box); an empty camera greys Download; the ... */
	void photoDownload();
	/** The mail screens' text style: Courier New 14 on the computer, 12 on the PDA */
	Style mailStyle() const;
	/** ForwardObject (H796): the compose screen's subject / enclosure for the forwarded object; Send disabled until a recipient is chosen (CreateAddrList) */
	void forwardObject(byte k);
	/** H797: the letter chosen for `card` on note-pad day index `day`: Some((subject, body)) for a written letter, Some(None) for the "Field Notes" ... */
	Opt<Opt<Tup2<uint32, uint32> > > noteLetterFor(uint day, uint32 card) const;
	/** AddrSelPDA's letter (H797): the PDA compose screen's subject and body for the chosen recipient; a letter to Cook is counted at once ... */
	void noteLetter(uint32 card);
	/** H797: 'C' / 'P' / 'T' also choose the list CreateAddrList fills (Cc / the PDA list / To); 'A' / 'B' / 'D' keep it */
	void addrKind(byte k);
	/** H797: the list the rows show: the cards for the pickers, else To / Cc / the PDA list */
	Common::Array<uint32> addrShown() const;
	void addrMarkersOff();
	/** H797: from the offset, each row shows its entry's address (the mail style), a selected card's marker on; the rows left show "" */
	void addrRows();
	/** The list CreateAddrList fills := the selected cards */
	void addrTakeSelected();
	/** EmailSend (H797): with a To or PDA recipient — the recipients (the PDA list, else To then the Cc entries not in To) as positions in the recipients ... */
	void emailSend(uint32 action);
	/** EmailSend for a note-pad letter (H797): the day item's reaction, its reply per recipient; the NSA letter to Cook is answered only while ... */
	void noteSend(uint32 action, Slice<uint> idx);
	/** H577: the 8 shown inbox rows: header texts and read markers */
	void mailRedisplay();
	/** H570–H578: the computer's procedures; true = handled (else the older handlers run) */
	bool pcProc(uint32 action, uint32 trigger, const Common::String &name, Slice<uint32> args);
	/** H578: where a caret item is drawn instead of its rect's top-left */
	Opt<Tup2<int32, int32> > pcItemPos(uint32 item) const;
	/** H570 / H578: the login fields' texts for the front-end: (text item, text, password masked) */
	Arr<Tup2<uint32, Common::String>, 2> pcLoginTexts() const;
	/** H650 / H2390: SetLanguage's write — the string variable `var` gets the text of `asset` from [`World::layout_strings`] (the language of the pictures ... */
	bool setLanguageText(uint32 asset, uint32 var);

	// ---- world/dbox.rs -> world/dbox.cpp ----
	/** H136: the shown box's geometry (None if no box, or it is hidden / not built yet). */
	Opt<DboxLayout> dboxLayout() const;
	Opt<DboxLayout> layoutAny() const;
	/** The selected panel's rows (H1810). */
	Common::Array<int32> dboxRows() const;
	uint dboxScrollTab() const;
	/** HYPOTHESIS H1810 — a scroller step on the selected panel (the arrows: a line up / down; the bar above / below the thumb: a page up / down). Display ... */
	void dboxScrollStep(Scroll step);
	/** HYPOTHESIS H1812 — a button-down on the bar: on the thumb it starts a drag (grab offset = y - thumb top), above it a page up, below it a page down. */
	void dboxBarPress(int32 y);
	/** HYPOTHESIS H1812 — the thumb dragged to pointer `(x, y)` (the drag state of FUN_004823a0): with x within 30 px of the thumb the thumb's top follows y ... */
	void dboxDragTo(int32 x, int32 y);
	/** H262: the text of a line's asset (the first enabled AssetRef of the Conversation's f2c list) as characters (kind 0: XfilesT.dll string, H260 — e.g. ... */
	Opt<Chars> lineText(uint32 a) const;
	/** Window aid: the shown box's lines as (Conversation, rect, text) — the text of each line's asset (H260 / H262). */
	Common::Array<Tup3<uint32, Arr<int16, 4>, Common::String> > dboxLineTexts() const;
	/** Window aid (H262): the shown box has lines in its HISTORY panel (Conversations of the box in the history set). */
	bool dboxHasHistory() const;
	/** The box's built Conversations not in the history set (H262) whose HDB object is enabled (C15) — the lines of the TALK panel. */
	uint dboxTalkLines() const;
	/** HYPOTHESIS H502 — a click on a tab of the shown box (FUN_0044c8f0): that panel is selected. Display only — no event, no state command. */
	void dboxSelectTab(byte tab);
	/** H135: `conv` is a line of the shown box (a Mouse Click on it is the dialogue click). */
	bool dboxLine(uint32 conv) const;
	/** HYPOTHESIS H135 — the line click before its fire: the box hides (state-0 command), the sequence of the first enabled AssetRef of f30 and of f34 is ... */
	bool conversationClicked(uint32 conv);
	/** HYPOTHESIS H135 — nothing to play: after the fire the Conversation is removed and the box gets state 1 again. */
	void conversationUnplayed(uint32 conv);
	/** HYPOTHESIS H139 — a Deactivation of a played asset; after the sequence's last one the Conversation's cmd 0xd removes it if it is disabled now. ... */
	void dboxSeqDeact(uint32 owner);
	/** The end of a played line's sequence (H139 cmd 0xd, then H160 / H501 re-show); with H651 a queued command. */
	void dboxSeqEnd(uint32 conv);
	/** H1123: the View's re-show after the last player of the FIFO ended, when a line's end had found media playing */
	void dboxReshowAfterMedia();
	/** H160 / H501: the re-show's box part (FUN_0041c740) — state 1 if a talk line is left, else removal */
	void dboxViewReshow();
	/** A state command of the box (the box's state handler, FUN_00435d90): 1 = lines in the talk list (shown). */
	void dboxState(bool shown);
	/** HYPOTHESIS H700 — the box's state handler after the Conversations' states: state 1 → every IdeaMap of the CharView's f4c whose IdeaIcon (f28) is ... */
	void dboxIdeaIcons(bool shown);
	/** H701 (provisional): `icon` dropped on CharView `cv` — the IdeaMap's Conversation is built into the box (REG TL f3c, Activation) and played as a ... */
	bool ideaDrop(uint32 cv, uint32 icon);
	/** C107 (traced, `traces/fo-124.jsonl` 63.96–64.37): the button-down on an IdeaIcon of the shown box — the icon's Mouse Click, the drag object, the ... */
	bool ideaIconPress(uint32 icon);
	/** The button-up while an IdeaIcon is dragged, over `target` (the topmost clickable owner under the point).  C107 (traced): released on the icon itself ... */
	void ideaIconRelease(Opt<uint32> target);
	/** Removal of a built Conversation: Deactivation, then its asset (its cmd 12). */
	void removeConversation(uint32 conv);
	/** HYPOTHESIS H137 — a click in the close box (FUN_004bdb70): the box is removed with its Conversations. False if no box is shown. */
	bool dboxClose();
	/** HYPOTHESIS H138 — type-3 Enable / Disable (C15 flag change) of a Conversation while a box is open. */
	void conversationEnable(uint32 target, bool on);

	// ---- world/devices.rs -> world/devices.cpp ----
	/** H170: prefs 'H' (the panel hides itself) — var 0x3d7 */
	bool inventoryHides() const;
	/** Bookkeeping of inventory objects (World::fire hook). */
	void devFired(uint32 owner, byte ev);
	void doActionList(uint32 action, Tup2<uint32, uint32> triggerAl);
	/** Item `item` (of a shown layout) shows AssetRef `asset` (as H96's `pda_show`). */
	void itemShowAsset(uint32 item, uint32 asset);
	void phoneCard();
	/** The held object is removed: its Deactivation — H362: it resets RegCurrInvVar's variable; H1420: the binoculars' (type 1) then switch the View back ... */
	bool heldDrop();
	/** HYPOTHESIS H1420 — the binoculars' View switch (the original's FUN_0051bc70; static; C230 for 0x1ec7 ↔ 0x1ec6, `traces/fo-198.jsonl`): by the value ... */
	bool binocViewSwap(uint32 action, bool on);
	/** Type-6 procedures of the devices; true = handled. */
	bool deviceProc(uint32 action, const Common::String &name, Slice<uint32> args);
	/** HYPOTHESIS H167 (the original's FUN_004a1c70): Enable of the PDA — every inventory object removed (Deact), the PDA built first, then every other ... */
	void pdaEnable(uint32 action);
	/** The deselect on the world's side: the old selection's cursor (f38) gets its Deactivation if it exists. */
	void inventoryDeselect(Opt<uint32> old, FnRef<bool(uint32)> exists);

	// ---- world/h76.rs -> world/h76.cpp ----
	bool h76On() const;
	/** Exit step: hold the transition's tail behind the old View's and background's Deactivation posts. */
	bool h76HoldExit(uint32 dest, Opt<uint32> vp, Opt<uint32> oldBg);
	/** Entry step: take the Activations `view_activated` emitted since `mark` (all but the background's) and hold them behind what is queued; if the View ... */
	void h76HoldEntry(uint mark, Opt<uint32> bgBefore);
	/** `owner` fired `ev` (its posts are queued): no longer awaited. */
	void h76Fired(uint32 owner, byte ev);
	void h76Inserted(uint i);
	void h76Removed(uint i);
	/** queue position `i` lies behind the held fires */
	bool h76Behind(uint i) const;
	/** Emit the held fires if nothing is ahead of them and nothing awaited. */
	void h76Settle();
	/** Closed-loop runner: the runner's queue orders the hold (a marker command posted at the C24 insert point after the step's own posts; whatever is ... */
	void h76SetExternal();
	/** Id of the hold currently pending (None = nothing held). */
	Opt<uint64> h76Held() const;
	/** The runner reached the marker of hold `id`: emit its fires (nothing if a newer step already released it). */
	void h76ReleaseId(uint64 id);
	/** Emit the held fires now. */
	void h76Release();

	// ---- world/h89.rs -> world/h89.cpp ----
	bool h89On() const;
	/** Post an engine command at the C24 insert point (runner: hand it out in post order). */
	void postCmd(const WCmd &c);
	/** Fire owner `o` with `ev` as a queued command (H89) or at once (as before). */
	void fireCmd(uint32 o, byte ev);
	/** The owner's triggers post something on `ev` (its fire's posts must run before the next command). */
	bool h89WillPost(uint32 o, byte ev) const;
	/** Run a command (the runner's dispatch, or the world's own queue in lock-step). */
	void runCmd(const WCmd &c);
	/** `owner` fired `ev` (trace / runner): no longer awaited; a fire that comes before its queued command is noted. */
	void h89Fired(uint32 owner, byte ev);
	/** Run the commands at the head while no fire's posts are awaited (scheduler restart at the head). */
	void h89Pump();
	/** Fallback: a message is dispatched while commands lie ahead of it (an awaited fire never came, or the trace runs out of order) — run those commands ... */
	void h89FlushTo(Opt<uint32> action);
	/** Fallback of a new transition: every command still queued runs first (as H76's release of an older hold). */
	void h89FlushAll();

	// ---- world/icons.rs -> world/icons.cpp ----
	/** The AssetRef an icon shows (H150: first enabled AssetRef of f30). */
	Opt<uint32> iconPicture(uint32 owner) const;
	/** Window aid (H309): an icon's roll-over picture (first enabled AssetRef of f2c) and roll-over text (f3c), as (f2c asset, f3c asset) */
	Tup2<Opt<uint32>, Opt<uint32> > iconRollover(uint32 owner) const;
	/** H150: bar mode — (closed captioning on, rollover text on), from the variables RegPreferences hands over (the "variables → preferences" path of H81 ... */
	Tup2<bool, bool> barModes() const;
	/** H340: Pref_bClosedCaptioning (var 0xa0d ≠ 0) — the movies' text tracks are shown */
	bool closedCaptioning() const;
	/** H155 helper: an inventory value is held (RegCurrInvVar's variable ≠ its "none" value; the none value is var 0x90a Inventory_None = 0 in XFiles.gam). */
	bool inventoryHeld() const;
	/** The current inventory value (RegCurrInvVar's variable), or the "none" value. */
	int32 inventoryValue() const;
	/** HYPOTHESIS H362 — the held object's Deactivation (the original's FUN_00437c20, the same for every kind-0x18 class): RegCurrInvVar's variable is set ... */
	void inventoryValueReset();
	/** HYPOTHESIS H360 / H154 — the reaction test (the original's FUN_004d1f70): with a value held, some event-0 trigger of `tl` has a direct ActionList ... */
	bool reactsToHeld(uint32 tl, byte evTested) const;
	/** HYPOTHESIS H360 — the CharView's refusal slots, as its activation fills them (the original's FUN_0043d3d0): the first member of the f48 ... */
	Opt<Arr<uint32, 9> > refusalSlots(uint32 cv) const;
	/** HYPOTHESIS H360 — the refusal slot for the held inventory value; None = no refusal (nothing held, no refusal slots, or a value without one: talk ... */
	Opt<uint> refusalSlot(const Arr<uint32, 9> *slots) const;
	/** HYPOTHESIS H820 — the CharView's hover handler (static, post-hoc fo-081 61.62 REG 0x4e15 on the clerk, fo-091 104.993 REG 0x4e25 on Skinner): after ... */
	void charViewRolledInto(uint32 cv);
	/** HYPOTHESIS H821 — the gun's shot AssetRef: the application start (the original's FUN_0041b060) registers gun cursor 0x1bf6 and shot 0x87b7 ... */
	uint32 gunShotAsset() const;
	/** CharViews built for the current View (H74), build order. */
	const Common::Array<uint32> &charViews() const { return _charViews; }
	/** HYPOTHESIS H155 — what follows the Mouse Click on a CharView (the original's FUN_00436080): no value held → DisplayDBox iff an enabled Conversation ... */
	bool ideaClick(uint32 owner);
	/** HYPOTHESIS H2170 — the held camera's click (the original's FUN_004f26a0) at screen point `at`; `explorables`: the active Explorables in kind-list ... */
	Common::Array<uint32> cameraShot(Tup2<int32, int32> at, Slice<uint32> explorables, Opt<Tup2<uint32, uint64> > under);
	void charViewClicked(uint32 cv);
	/** H155: the CharView has something to talk about — an enabled Conversation of its f48 VCConversationList or an enabled IdeaIcon ... */
	bool charViewTalks(uint32 cv) const;
	/** H2393: the CharView a CharTeleport of `cv`'s Mouse Click triggers leads to, when it has something to talk about. The first type-6 CharTeleport among ... */
	Opt<uint32> charTeleportTalker(uint32 cv) const;
	/** H126: the CharView whose dialogue box exists (shown or hidden), if any */
	Opt<uint32> dboxCharView() const;
	/** H155: an enabled IdeaIcon (table 9) named by f28 of a VCIdeaMap of the CharView's f4c VCIdeaMapList. */
	bool charViewHasIdeas(uint32 cv) const;
	/** HYPOTHESIS H450 — the gun's click, reached by a View click that hits no CharView / Explorable / nav-hotspot while the gun (held type 7) is held: (1) ... */
	uint32 gunViewClick();
	/** H450 (1): the game-over video the current Location picks for a View shot (0 = none). */
	uint32 gunViewVideo() const;
	/** HYPOTHESIS H451 — the tool comment (the original's FUN_004e2160) after a tool selection changed the value: binoculars 2 / flashlight 8 → refusal slot ... */
	Opt<Tup2<uint32, uint32> > toolComment(int32 value) const;
	/** Queue a CharView-wrapper player posted from outside a dispatch (H451 timer): the runner posts `Cmd::Player`, `run_player` registers it. */
	void queueCharViewPlayer(uint32 asset, uint32 cv);
	/** HYPOTHESIS H152 — the selection changes from `old` to `item` (the original's FUN_004b0710): the old item's cursor object (f38) gets state 0 and is ... */
	void inventorySelect(Opt<uint32> old, uint32 item, FnRef<bool(uint32)> exists);
	/** The deselect: the old selection's cursor object gets state 0 and is removed (Deactivation); H363: its picture AssetRef (the first enabled one of the ... */
	void cursorDeact(uint32 cursor, FnRef<bool(uint32)> exists);
	/** HYPOTHESIS H153 — OnInvClick(var) (the original's FUN_0049b410): if RegCurrInvVar's variable differs from the argument's value, the inventory panel ... */
	void onInvClick(uint32 var);
	/** A kit EvidenceIcon object (bar 5) */
	bool iconKit(uint32 id) const;
	/** The icon's state is 1 (placed in its bar) */
	bool iconState(uint32 id) const;
	/** Icon objects built by the type-3 / start paths (classes 0x47 / 0x49 / 0x4a), list order */
	const Common::Array<IconObj> &iconObjects() const { return iconObjs; }
	/** The state command for `icon` — only a change reaches the bar (H150's state handler) */
	void iconSetState(uint32 id, bool on);
	/** Build + post: REG (TL f40), Activation (its assets built at the Activation, `create_children`). */
	void iconBuild(uint32 cls, uint32 id, bool kit, const RegCause &cause);
	/** The removal of an icon object: state 0 first if it is 1 (the callers queue that state command), then the removal — an activated object gets its ... */
	void iconRemove(uint32 id);
	/** The type-3 Enable / Disable of classes 0x47 / 0x48 / 0x49 / 0x4a, run only when the VCEnabled flag changes (the dispatcher compares the old flag with ... */
	bool iconType3(uint32 action, uint32 cls, uint32 id, bool on);
	/** H700 (the original's FUN_00460360): the IdeaIcons (f28 of each VCIdeaMap of the CharView's f4c list, list order) enabled in table 9 */
	Common::Array<uint32> charViewEnabledIdeas(uint32 cv) const;
	/** An enabled IdeaIcon `icon` named by f28 of a VCIdeaMap of the CharView's f4c list */
	bool charViewHasIdea(uint32 cv, uint32 icon) const;
	/** HYPOTHESIS H205 — DispEvIcons(n) (the original's FUN_004efb20): every active kit EvidenceIcon state 0, the EvidenceIcon display flag set to n ≠ 0 ... */
	void dispEvIcons(uint32 n);
	/** H203–H206 part of NukeAllIcons (H187): every tracked Action / Idea / Evidence icon object state 0 and removed. */
	void nukeIconObjects();

	// ---- world/langlayout.rs -> world/langlayout.cpp ----
	/** H2401: an Activation of `item` takes the other HDB's region and moves for it ([`LangRelocs`]); the last move that holds wins */
	void langRelocate(uint32 item);

	// ---- world/moviehot.rs -> world/moviehot.cpp ----
	/** An AssetRef posted as a player (as the gun's video, H450) */
	void postPlayer(uint32 asset);
	/** H1322: the current View goes — its Deactivation and its movie's at once (the movie hotspot's target goes with the movie), its hotspots and ... */
	Opt<uint32> removeViewAtHit();
	/** RegViewState's variable := `c` (type 0 char) */
	void writeViewState(byte c);
	/** H1520: `man` was hit in the two-man scene of `view`. Its asset list's flags are set directly (no Enable action, no background re-choice: the View ... */
	bool twoMenHit(uint32 view, Man man);
	/** H1322 / H1520: the steps of a hit on hotspot `hotspot`. The parts not modelled are logged. */
	void gunHit(const Hit &hit, uint32 hotspot, Common::Array<Common::String> &log);

	// ---- world/pda.rs -> world/pda.cpp ----
	/** H624: NotePadInit / NoteFlipDay / EnableAllNotes / MainScroll / ScrollTextKill; true = handled. */
	bool noteProc(const Common::String &name, Slice<uint32> args);
	/** The day item's notes. */
	Common::Array<uint32> dayNotes(uint day) const;
	/** Leading days with at least one note in the list. */
	uint noteDays() const;
	/** The address link 0xf7bf shown iff the day's key note (on day 3 also both extra notes) is in the list. */
	void noteLink();
	/** H624: the notes the panel shows — the list's notes of the current day, in list order. */
	Common::Array<uint32> noteAssets() const;

	// ---- world/procs.rs -> world/procs.cpp ----
	/** Window aid (H191 / H260 / H166): the typed text an InterfaceItem shows when its asset is the engine's text asset (slot asset 0, `item_text_asset`) ... */
	Common::Array<Tup3<uint32, Common::String, bool> > typedTexts() const;
	void abUnimpl(uint32 action, const Common::String &what);
	void engineEnable(uint32 item, byte state);
	void writeIfChanged(uint32 var, Opt<int32> v, byte typ);
	/** H2392 (port feature, the game language): a RelocateIFace right edge not right of its left edge would leave the item unclickable (the hit test is l <= ... */
	int32 relocatedRight(uint32 item, int32 l, int32 r) const;
	/** The registered owner whose TriggerList holds `trigger`. */
	Opt<uint32> ownerOfTrigger(uint32 trigger) const;
	/** Enabled AssetRefs of InterfaceItem `item`'s f44 list. */
	Common::Array<uint32> itemAssets(uint32 item) const;
	/** `item` shows `asset` only if it is a text asset (kind 4) and the item's object exists. */
	void itemShowText(uint32 item, uint32 asset);
	/** The message box (FUN_004be800) — engine type-5 show of 0xead3, then an engine Enable of the item. */
	void messageBox(uint32 item);
	/** Type-6 procedures of H175–H198; true = handled. */
	bool abProc(uint32 action, uint32 trigger, const Common::String &name, Slice<uint32> args);
	/** H178 / H186: a save's VCGameState names its VCPDANotes (f3c), VCEmail (f40), VCEmailRead (f44) and pending (f48) objects; their data blobs are ... */
	void abSeed();
	/** H186: SendEmail(asset) adds to the pending list, EmailFlushMess moves pending into the inbox (native state the H92 no-op arm keeps; called before ... */
	void abNativeState(const Common::String &name, Slice<uint32> args);
	/** H181: the media players the core knows (looping ones, played ones not deactivated) whose AssetRef passes `pick` are stopped (removed: ends like a ... */
	void stopPlayers(FnRef<bool(const World &, uint32)> pick);
	/** H183: CharTeleport (FUN_004c56a0). */
	void charTeleport(uint32 action, uint32 trigger, Arr<uint32, 4> nodeLocVpView);
	/** H185 SetShanksVar(flag): the flag is recomputed (type 2, also when unchanged); then, in node 2, the warehouse help mail arrives once nothing of that ... */
	void setShanksVar(uint32 var);
	/** H187 (FUN_0049f3c0, on kinds 0xe, 0xc, 0xf, 0x18, 0x10, 0x12, 0xe, 0x22, 0x1e): each object of the kind lists gets a state-0 command if active ... */
	void nukeAllIcons(uint32 action);
	/** H189 (FUN_004c7840): n = 0 down, 0xb up, else level n − 1; the old level's item disabled, the new one's enabled (only on a change); the variable := ... */
	void volumeStep(uint bar, uint32 n);
	/** The picture item of volume `bar` at `level` (exe table; None without the RU 1.00 exe). */
	Opt<uint32> volumeItem(uint bar, uint level) const;
	/** H190: INGClear empties the record screen: every record's photo and frame items disabled (engine messages), the eight value items get the empty text ... */
	void ingClearTables();
	/** H191 (FUN_004248b0): LoginKeyPress(n) with the key of the current key event (H174). */
	void loginKey(uint32 action, uint32 n);
	/** H191 (FUN_0045a3a0). */
	void pswdConnect(uint32 action, uint32 var);
	/** H260 (b) (LoginInit 'C', FUN_00468f00): only while VCVariable 0x1352 exists; the first-success flag := its value; if it is ≠ 0 (or a second ... */
	void loginPrefill();
	/** H191: PwbkOK (FUN_004b2db0), then LoginInit 'P'. */
	void pwbkOk(uint32 Action, uint32 var);
	/** H191: LoginInit 'P' (FUN_004b2970): user := the password book's user text, password cleared, text assets on 0xc897 / 0xc898, focus 0xc63d (caret ... */
	void loginInitP();
	/** H199 (FUN_00436c20): type-3 Disable of the VCInventory `target` — held → dropped and the selection cleared; active → state 0 (Deactivation); removed. ... */
	void inventoryDisable(uint32 target);
	/** H192: an engine-built type-4 Set View message (action id 0). */
	void engineSetView(uint32 view);
	/** H192: the engine type-4 message runs (as type 4, C18): a transition to the View if it is not the current one. */
	void runEngineView(uint32 view);
	/** H193: RegNode2/4/5Vars, RegLink2/3Vars bind only with every variable present. */
	void bindVars(const Common::String &key, Slice<uint32> vars);
	/** H193: SetIsNode2/4/5Done, SetIsLink2/3Done (SetIsNode2Done = FUN_004ad400, the others alike): the last bound variable := formula (type 2) — nothing ... */
	void nodeLinkDone(const Common::String &name);
	/** H193 / C215 IsoChamberStat(east door, west door, lights, eight console picture flags): exactly the two flags of the chamber's state end 1, the others ... */
	void isoChamber(Slice<uint32> a);
	/** The journal's spread on its two page items; a missing page shows the item's own text */
	void journalShow();
	/** The Bible's spread on its two page items; a missing page leaves the item as it is */
	void bibleShow();

	// ---- world/saving.rs -> world/saving.cpp ----
	/** The world's part of a save over `base` (fields not tracked keep the base's values). */
	SaveState saveState(const SaveState &base) const;

	// ---- world/shootout.rs -> world/shootout.cpp ----
	/** Pref_cActionSceneDifficulty: 'E' / 'H' / other */
	byte actionDifficulty() const;
	Difficulty smolDifficulty() const;
	/** InitSmShootout's native part (the action's own writes zero the variables, H91): binds the variables that exist */
	void smolInit(Slice<uint32> args);
	void smolTimerStop(uint32 n);
	/** H730 procedures; true = handled, false = left to the generic handling. */
	bool smolProc(uint32 action, const Common::String &name, Slice<uint32> args);
	/** DoSmolShootout */
	bool smolNextRound();
	/** SmolGoonShot1 */
	bool smolGoonShot();
	/** SmIsWillShot1(timer): the goon on screen shoots; a hit stops `timer` and plays Willmore's death */
	bool smolTargetShoots(uint32 action, uint32 timer);
	/** SmGoonShoots(result, appearance, timer): variable `appearance` holds 2 (first) or 3 (later); `result` := hit, and a miss stops `timer` */
	bool smolGoonShoots(uint32 result, uint32 appearance, uint32 timer);
	/** H1320: DoSmolShootout with the original's pick `view` (trace input): the goon whose row holds that View becomes the target, its pick count just past ... */
	void smolPickFromTrace(uint32 view);
	/** An AssetRef played as H194's play (REG + Activation) */
	void smolPlay(uint32 action, uint32 asset);
};

/**
 * H1602 (the lists' ordered add, ascending): `x` appended when the list is empty or its last id <= `x`, else inserted
 * before the first id >= `x` (the walk starts at the head — a loaded list keeps its order). `sorted` off: appended.
 * (pub(crate); world.cpp)
 */
void listAdd(Common::Array<uint32> &v, uint32 x, bool sorted);

/**
 * HYPOTHESIS H550 (static, the random draw FUN_00468810): a fresh generator per call, seed = timeGetTime(), one LCG step
 * `seed * 0x41c64e6d + 0x3039`, value = lo + step % (hi - lo + 1) (bounds swapped if hi < lo) — RandGen(var, n) is the
 * range [0, n], both ends included. (world.cpp)
 */
int32 randGenValue(uint32 seed, int32 lo, int32 hi);

} // End of namespace XFiles

#endif
