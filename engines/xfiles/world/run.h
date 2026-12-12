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

#ifndef XFILES_WORLD_RUN_H
#define XFILES_WORLD_RUN_H

#include "xfiles/media/hot.h"
#include "xfiles/save.h"
#include "xfiles/world/sched.h"
#include "xfiles/world/world.h"

namespace XFiles {

/**
 * Port of Shiloh `world/run.rs`: the closed-loop runner — the world plus the original's command queue (C24), the
 * scheduler blocks (C26), the media player FIFO (A3), timers (H59), hit testing and the icon bars. The `Runner`
 * methods of devices.rs, moviehot.rs and saving.rs are declared here too (grouped) and implemented in those .cpp files.
 * Not ported: `uneval_from_trace`, `uneval_random_from_trace`, `uneval_random_seq_from_trace` (trace replay,
 * `crate::replay`). File-local in run.cpp: VIEW_TOP, VIEW_BOTTOM, the nested helpers `trim` / `pre`.
 */

/** A command of the runner's queue — Rust `enum Cmd` (tagged struct; build with the static functions named like the variants). */
struct Cmd {
	enum Tag {
		/** Action(msg) */
		kCmdAction,
		/** Fire { owner, ev } */
		kCmdFire,
		/** several fires in one command (old View's Deactivation + its background's, A1): Fires(fires) */
		kCmdFires,
		/** Activation of a transition's new View: command type 0 on the View object (kind 4, C28): ActView(view) */
		kCmdActView,
		/** user click on a nav-hotspot: Mouse Click on the VCNav owner, then nav_exec: NavClick(vcnav) */
		kCmdNavClick,
		/** user click on another registered owner (Mouse Click, C19): Click(owner) */
		kCmdClick,
		/** HYPOTHESIS H59: timer `timer` expired (FUN_0042fa20): Timer (7) on every subscribed registered owner */
		kCmdTimer,
		/** HYPOTHESIS H65: end of the restore window (type-0x14 command with value 0, FUN_00493090; approximated: at the
		 * back of the queue when the window opens) */
		kCmdRestoreEnd,
		/** HYPOTHESIS H67: a restored media player's command (Load, VCGameState l64): Player(asset) */
		kCmdPlayer,
		/** HYPOTHESIS H68: an icon click's state-0 command on an EmotionIcon: IconOff(icon) */
		kCmdIconOff,
		/** HYPOTHESIS H74: the command of a CharView's media wrapper (FUN_00480fe0): CharViewPlayer(charView) */
		kCmdCharViewPlayer,
		/** HYPOTHESIS H76: the place of a View step's held lifecycle fires (world hold id): Held(hold) */
		kCmdHeld,
		/** HYPOTHESIS H126: the dialogue box's command (builds its Conversations): Dbox(list) */
		kCmdDbox,
		/** HYPOTHESIS H137: a click in the dialogue box's close box (FUN_004bdb70) */
		kCmdDboxClose,
		/** HYPOTHESIS H922: the box command's closing state-1 command: DboxShow(list) */
		kCmdDboxShow,
		/** C107: the button-up while an IdeaIcon is dragged, over this owner (None: over nothing): IdeaDrop(target) */
		kCmdIdeaDrop,
		/** HYPOTHESIS H651: the end of a played line's sequence (Conversation cmd 0xd + the View's reshow): DboxSeqEnd(conv) */
		kCmdDboxSeqEnd,
		/** H1123: the View's reshow command after the players a line's end waited for have ended */
		kCmdDboxReshow,
		/** HYPOTHESIS H89: an engine command of the world (View cmd 11, the rest of an exit): World(wcmd) */
		kCmdWorld,
		/** HYPOTHESIS H152: a click on an inventory item (FUN_0049c180): selection, then Mouse Click: InvClick(item) */
		kCmdInvClick,
		/** H450: a View click reached the held gun */
		kCmdGunClick,
		/** H450 / H821: the gun's shot ended — the View's Mouse Click and the video */
		kCmdGunShotDone,
		/** HYPOTHESIS H1282: the click of movie hotspot `id` on the video `movie`: MovieHot { id, movie } */
		kCmdMovieHot,
		/** HYPOTHESIS H601: an engine-queued mouse command (FUN_004cf7e0): hit test at (x, y) when it runs: MouseAt(x, y) */
		kCmdMouseAt
	} tag;
	Msg msg;                          ///< Action
	uint32 owner;                     ///< Fire, Click
	byte ev;                          ///< Fire
	Common::Array<Tup2<uint32, byte> > fires; ///< Fires
	uint32 view;                      ///< ActView
	uint32 vcnav;                     ///< NavClick
	byte timer;                       ///< Timer
	uint32 asset;                     ///< Player
	uint32 icon;                      ///< IconOff
	uint32 charView;                  ///< CharViewPlayer
	uint64 hold;                      ///< Held
	uint32 list;                      ///< Dbox, DboxShow
	Opt<uint32> target;               ///< IdeaDrop
	uint32 conv;                      ///< DboxSeqEnd
	WCmd wcmd;                        ///< World
	uint32 item;                      ///< InvClick
	uint32 id, movie;                 ///< MovieHot
	int32 x, y;                       ///< MouseAt

	Cmd() : tag(kCmdDboxClose), owner(0), ev(0), view(0), vcnav(0), timer(0), asset(0), icon(0), charView(0), hold(0),
	        list(0), conv(0), item(0), id(0), movie(0), x(0), y(0) {}
	bool operator==(const Cmd &o) const {
		return tag == o.tag && msg == o.msg && owner == o.owner && ev == o.ev && fires == o.fires && view == o.view &&
		       vcnav == o.vcnav && timer == o.timer && asset == o.asset && icon == o.icon && charView == o.charView &&
		       hold == o.hold && list == o.list && target == o.target && conv == o.conv && wcmd == o.wcmd &&
		       item == o.item && id == o.id && movie == o.movie && x == o.x && y == o.y;
	}
	bool operator!=(const Cmd &o) const { return !(*this == o); }

	static Cmd make(Tag t) { Cmd c; c.tag = t; return c; }
	static Cmd Action(const Msg &m) { Cmd c = make(kCmdAction); c.msg = m; return c; }
	static Cmd Fire(uint32 owner_, byte ev_) { Cmd c = make(kCmdFire); c.owner = owner_; c.ev = ev_; return c; }
	static Cmd Fires(const Common::Array<Tup2<uint32, byte> > &f) { Cmd c = make(kCmdFires); c.fires = f; return c; }
	static Cmd ActView(uint32 view_) { Cmd c = make(kCmdActView); c.view = view_; return c; }
	static Cmd NavClick(uint32 vcnav_) { Cmd c = make(kCmdNavClick); c.vcnav = vcnav_; return c; }
	static Cmd Click(uint32 owner_) { Cmd c = make(kCmdClick); c.owner = owner_; return c; }
	static Cmd Timer(byte timer_) { Cmd c = make(kCmdTimer); c.timer = timer_; return c; }
	static Cmd RestoreEnd() { return make(kCmdRestoreEnd); }
	static Cmd Player(uint32 asset_) { Cmd c = make(kCmdPlayer); c.asset = asset_; return c; }
	static Cmd IconOff(uint32 icon_) { Cmd c = make(kCmdIconOff); c.icon = icon_; return c; }
	static Cmd CharViewPlayer(uint32 charView_) { Cmd c = make(kCmdCharViewPlayer); c.charView = charView_; return c; }
	static Cmd Held(uint64 hold_) { Cmd c = make(kCmdHeld); c.hold = hold_; return c; }
	static Cmd Dbox(uint32 list_) { Cmd c = make(kCmdDbox); c.list = list_; return c; }
	static Cmd DboxClose() { return make(kCmdDboxClose); }
	static Cmd DboxShow(uint32 list_) { Cmd c = make(kCmdDboxShow); c.list = list_; return c; }
	static Cmd IdeaDrop(Opt<uint32> target_) { Cmd c = make(kCmdIdeaDrop); c.target = target_; return c; }
	static Cmd DboxSeqEnd(uint32 conv_) { Cmd c = make(kCmdDboxSeqEnd); c.conv = conv_; return c; }
	static Cmd DboxReshow() { return make(kCmdDboxReshow); }
	static Cmd World(const WCmd &w) { Cmd c = make(kCmdWorld); c.wcmd = w; return c; }
	static Cmd InvClick(uint32 item_) { Cmd c = make(kCmdInvClick); c.item = item_; return c; }
	static Cmd GunClick() { return make(kCmdGunClick); }
	static Cmd GunShotDone() { return make(kCmdGunShotDone); }
	static Cmd MovieHot(uint32 id_, uint32 movie_) { Cmd c = make(kCmdMovieHot); c.id = id_; c.movie = movie_; return c; }
	static Cmd MouseAt(int32 x_, int32 y_) { Cmd c = make(kCmdMouseAt); c.x = x_; c.y = y_; return c; }
};

/** H1203: the longest delay winmm's `timeSetEvent` accepts under the CrossOver bottle (wPeriodMax) */
const uint64 TIMER_MAX_DELAY = 0xffff;
/** H2063: the pause screen of Alt+P (FUN_00519290: "Pause Game.", item 0xf5ea = x.pff #483 over the whole screen) */
const uint32 ALT_PAUSE_LAYOUT = 0xf5e8;

/** A running timer (H59): id, due time (runner clock, ms), period (Some = periodic). */
struct Timer {
	byte id;
	uint64 due;
	Opt<uint64> period;
	/** H890: paused (no native handle) with this delay; re-armed by the resume */
	Opt<uint64> paused;
	Timer() : id(0), due(0) {}
	bool operator==(const Timer &o) const { return id == o.id && due == o.due && period == o.period && paused == o.paused; }
};

/** A clickable object on screen: owner + rect (x1, y1, x2, y2), screen pixels. */
struct Clickable {
	uint32 owner;
	uint32 cls;
	Arr<int16, 4> rect;
	/** HotSpot / region type (0x11c left, 0x11d right, 0x11e forward, 0x11f…; 0x4454, 0x1bfc for objects) */
	uint32 kind;
	Clickable() : owner(0), cls(0), kind(0) {}
	Clickable(uint32 o, uint32 c, const Arr<int16, 4> &r, uint32 k) : owner(o), cls(c), rect(r), kind(k) {}
	bool operator==(const Clickable &o) const { return owner == o.owner && cls == o.cls && rect == o.rect && kind == o.kind; }
};

/** H150: `Clickable::kind` of an icon placed by its bar */
const uint32 ICON_KIND = 0x1cc;

/** H1700: a core's diagnostic histories (`Runner::takeHistory`) */
struct History {
	Common::Array<Tup2<uint32, uint32> > transitions;
	Common::Array<Msg> posts;
	Common::Array<uint32> execs;
	Common::Array<Tup3<uint32, uint32, Opt<bool> > > conds;
	Common::Array<uint32> regs;
	Common::Array<Tup2<uint32, byte> > lifecycle;
	Common::Array<uint32> activations;
	Common::Array<Common::String> log;
};

/** H2170: the last hit point, set by `Runner::hit` (a const method). Rust: a Mutex (Sync); here a mutable member. */
struct HitPoint {
	mutable Opt<Tup2<int32, int32> > v;
	void set(Opt<Tup2<int32, int32> > p) const { v = p; }
	Opt<Tup2<int32, int32> > get() const { return v; }
};

/**
 * The closed-loop runner (Rust `Runner<'a>`, Clone). Every member is public (Rust-private ones are marked); the field
 * `started` is `_started` (a method has that name).
 */
class Runner {
public:
	World w;
	/** C107: the front holds the left button down (between `buttonPress` and `buttonRelease`); false = clicks are
	 * down + up at once (headless steps, `click`) */
	bool buttonDown;
	// --- private in Rust ---
	/** C107: a button-up that came before the press's command ran (its target) */
	Opt<Opt<uint32> > releaseTarget;
	/** the command queue (VecDeque) */
	Common::Array<Cmd> q;
	uint ins;
	uint seen;
	Blocks blocks;
	// --- public in Rust ---
	/** owners whose Activation ran and whose Deactivation did not (activation order) */
	Common::Array<uint32> active;
	/** every Activation that ran, in order (logs / tests) */
	Common::Array<uint32> activations;
	/** every Activation / Deactivation that ran (owner, event), in order */
	Common::Array<Tup2<uint32, byte> > lifecycle;
	// --- private in Rust ---
	/** owner -> sequence number of its last registration (hit-test stacking, A4) */
	Common::HashMap<uint32, uint> regSeq;
	uint regN;
	// --- public in Rust ---
	/** media player FIFO (A3); head = playing (VecDeque) */
	Common::Array<uint32> media;
	// --- private in Rust ---
	/** H100: assets whose looping player passed its media end and stays (left the FIFO, no Deactivation) */
	Common::Array<uint32> looped;
	/** H1601: where a restored player's media starts (ms into it), taken by the front-end when it starts */
	Common::HashMap<uint32, uint64> startOffset;
	/** (HashSet) */
	Common::HashMap<uint32, bool> backgrounds;
	/** H55: Explorables registered by a View's activation whose Activation is still to be queued (HashSet) */
	Common::HashMap<uint32, bool> entryExplorables;
	// --- public in Rust ---
	/** View background currently shown (H53) */
	Opt<uint32> background;
	/** condition values for actions whose operands the core cannot evaluate (kinds 1/4); default false */
	Common::HashMap<uint32, bool> uneval;
	/** H841: per action, the original's traced values of a RandGen-dependent condition in order — consumed one per
	 * unevaluable dispatch before falling back to `uneval` (VecDeque) */
	Common::HashMap<uint32, Common::Array<bool> > unevalSeq;
	Common::Array<Tup2<uint32, uint32> > transitions;
	/** executed actions (id) and unimplemented cases, for logs / tests */
	Common::Array<uint32> execs;
	/** every condition decided at dispatch: (action, trigger, value; None = not evaluable, `uneval` used) */
	Common::Array<Tup3<uint32, uint32, Opt<bool> > > conds;
	/** every post (action, trigger), in post order */
	Common::Array<Msg> posts;
	Common::Array<Common::String> log;
	// --- private in Rust ---
	Opt<HotspotSrc> lastHotspotSrc;
	// --- public in Rust ---
	/** number of dispatched commands */
	uint dispatched;
	// --- private in Rust ---
	Opt<uint32> hovered;
	// --- public in Rust ---
	/** runner clock (ms), set by the front-end (`advance`); timers (H59) are due on it */
	uint64 now;
	Common::Array<Timer> timers;
	/** registrations taken from outside (`externalRegister`) — inputs the core could not produce */
	Common::Array<uint32> externals;
	/** every registration, in order */
	Common::Array<uint32> regs;
	// --- private in Rust ---
	/** C33: the application start (H69) has run (Rust `started`) */
	bool _started;
	/** H76: id of the world's hold whose marker (`Cmd::Held`) is queued */
	Opt<uint64> marked;
	// --- public in Rust ---
	/** H150: icon bar placement (rects of the icons placed at their Activation) */
	Bars iconBars;
	/** H150: picture size (w, h) per AssetRef — an input from the media files (front-end) */
	Common::HashMap<uint32, Tup2<int16, int16> > assetSizes;
	/** H152: the selected inventory item */
	Opt<uint32> invSelected;
	/** H170: the inventory panel (kind 0x11) is shown (state 1); with its 1000 ms hide after an inventory Enable */
	bool invPanel;
	Opt<uint64> panelHideAt;
	/** H451: the tool-comment player due at (time, AssetRef, CharView) (pub(super)) */
	Opt<Tup3<uint64, uint32, uint32> > toolCommentAt;
	/** H733: no command is dispatched before this game time (FadeToBlack's busy wait) */
	Opt<uint64> stallUntil;
	/** H170: inventory objects registered by a type-3 Enable whose Activation is still to come (pub(super), HashSet) */
	Common::HashMap<uint32, bool> invEnabled;
	/** H169: the in-game menu is open (opened by the top-right object, closed by `menuChoose`) */
	bool menuOpen;
	/** H2340: a screen the menu opened (Save / Load / Options / Help) shows over the live menu */
	bool menuScreen;
	/** H403: save / load requests of the save screens (`Out::SaveGame` / `Out::LoadGame`) for the front-end, in order */
	Common::Array<Out> saveReq;
	/** H361: the previous hover point (the panel's Roll Into test) (pub(super)) */
	Opt<Tup2<int32, int32> > lastHover;
	/** every player registration in order: (runner clock, asset, its cause) — logs / tests of what plays */
	Common::Array<Tup3<uint64, uint32, RegCause> > plays;
	// --- private in Rust ---
	/** H1123: `plays.size()` when the last line's end command was posted (the players started from there on) */
	uint seqEndMark;
	/** H1123: the players a line's end waits for (each a player sequence; the View's reshow command after the last ends) */
	Common::Array<uint32> reshowWait;
	// --- public in Rust ---
	/** every player state switch the runner made (runner clock, asset, state 1 started / 0 stopped) — logs / tests */
	Common::Array<Tup3<uint64, uint32, uint32> > mediaLog;
	/** H821: the gun's shot playing now (its AssetRef) and what runs at its end (pub(super)) */
	Opt<Tup2<uint32, Opt<Cmd> > > gunShot;
	/** H821: every gun shot started: (runner clock, AssetRef) — logs / tests */
	Common::Array<Tup2<uint64, uint32> > shots;
	/** H2170: the point of the last hit test (the held camera's click uses it for its viewfinder) (pub(super)) */
	HitPoint lastHit;
	/** H823: a game runs (the two game-running flags set: the menu shows return.pic and the Save item); cleared by a game
	 * end without the rewind box (H182, FUN_004cc870) */
	bool gameRunning;
	/** H1700: the modal "Try again?" box (AssetRef 0xd3b8) shows — the game stands still until YES / NO (`rewindAnswer`) */
	bool rewindBox;
	/** H1700: the rewind snapshot of the last SaveGameState since the game's Load / start (None = the loaded save itself) */
	Opt<SaveState> rewindSnap;
	/** H1703: the game is frozen (the freeze of hotspots 100 / 500 / 600, H1520): no game time, no world input */
	bool frozen;
	/** H1281 input (the front, from the `.HOT` files): per AssetRef, the hotspots of its movie, times relative to the
	 * asset's start */
	Common::HashMap<uint32, Common::Array<Hotspot> > movieHotspots;
	/** H1281: runner clock at which each playing player started (state 1) (pub(super)) */
	Common::HashMap<uint32, uint64> movieStart;

	// ======== methods (all `impl Runner` blocks; the group comment names the implementing .cpp) ========

	// ---- world/run.rs -> world/run.cpp ----
	Runner(const Hdb &h, const Hdb &gam, const Rules &rules);
	/** New game. What runs between the menu and the first View is not decoded; every trace (fo-005..fo-009) shows the same entry: VCTitle 0x12b is ... */
	Opt<Arr<uint32, 4> > loadGame();
	/** HYPOTHESIS H1661 (static): the application's cold start up to the main menu — the startup (FUN_0041b060, C33 / H69) and the scheduler's run of its ... */
	void boot();
	/** H1661: the main-menu object posted — the menu shows, no game runs. */
	void openMainMenu();
	void newGame();
	/** Register an owner from outside (an input for objects whose creation rule the core does not have, e.g. a trace-observed registration) and activate it. */
	void externalRegister(uint32 owner, uint32 tl);
	/** Fire an event on a registered owner from outside (an input the core cannot generate yet, e.g. Timer Expiration — type-2 actions are not implemented). */
	void externalFire(uint32 owner, byte ev);
	void noteReg(uint32 owner);
	void pushBack(const Cmd &c);
	/** C24: posted while a command runs → before the older pending commands, in post order. */
	void post(const Cmd &c);
	uint pending() const;
	/** C26/C28: the command waits while its (type, kind) cell is raised. */
	bool blocked(const Cmd &c) const;
	/** Dispatch commands until the queue is empty, everything left is blocked, or `budget` commands ran. Returns the number dispatched. */
	uint run(uint budget);
	void dispatch(const Cmd &c);
	void fire(uint32 owner, byte ev);
	/** Port viewer (not game behaviour): show InterfaceLayout `layout` as the engine's type-5 show (H70), e.g. a close-up the bot's saves do not reach (the ... */
	void viewerShowLayout(uint32 layout);
	/** Feed the world's new outputs back (registrations, fires, posts) and empty its internal queue (the runner owns the order). */
	void drain();
	/** Robustness for a long interactive session (the window / web loop, not the headless tools): the diagnostic histories (execs, conds, posts, lifecycle ... */
	void trimHistory(uint max);
	/** Advance the runner clock to `now` (ms): every timer due by then expires — a Timer command goes to the back of the queue (posted from outside any ... */
	void advance(uint64 now);
	/** H1700: the "Try again?" box answered. NO (C255) = H823's game end: no game running, the game-end object (H895), the main menu (H823). YES only closes ... */
	bool rewindAnswer(bool yes);
	/** H1703: the menu's Return unfreezes (the timers re-armed). */
	void unfreeze();
	/** HYPOTHESIS H2062 (static; the original's key handler FUN_0046c390): Alt+A / M / R / T / V flip a boolean Preference — the port's prefs are the ... */
	Opt<bool> altTogglePref(uint32 var);
	/** HYPOTHESIS H2063 (static; the key handler's Alt+P case): Alt+P — on: H1703's freeze (the timers paused) and layout 0xf5e8 ("Pause Game.", x.pff #483 ... */
	bool altPause(bool on);
	/** HYPOTHESIS H2064 (static; the key handler's Alt+S case): Alt+S opens the save screen (layout 0x14269) as the menu's Save does, but not from the menu ... */
	bool altSaveScreen();
	/** H1700: the runner's histories (transitions, posts, executions, conditions, registrations, lifecycle, activations, log), taken out — a rewind's new ... */
	History takeHistory();
	/** H1700: `h` (an earlier core's histories) in front of this core's own. */
	void continueHistory(const History &h);
	/** H890 (the original's timer pause / resume, FUN_0048e640): every running timer is killed and keeps its delay — a periodic one its period, a one-shot ... */
	void timersPause();
	/** H890: every paused timer is re-armed with its stored delay from now. */
	void timersResume();
	/** H1203 (static; the original's timer arm, FUN_00428d50: `timeSetEvent` with the delay, the handle stored only if it returns non-zero; CrossOver's ... */
	bool noNativeTimer(uint64 ms) const;
	/** H890 (FUN_004a4fa0, at the end of each scheduler pass): after a PDA pause, once no layout is shown the flag is cleared and the timers resumed. */
	void pdaResumeCheck();
	/** One-shot timers still running (H451's engine timer included). */
	uint oneShotTimers() const;
	void mediaPush(uint32 asset);
	/** H280: whether a player holds the FIFO (the ones behind it wait): every player under A3; with H280 only a video kind (H51 inputs; unknown kind → ... */
	bool mediaHolds(uint32 asset) const;
	/** The players playing now, in FIFO order: A3 the front only; H280 every player from the front up to and including the first one that holds the FIFO (a ... */
	Common::Array<uint32> started() const;
	Common::Array<uint32> startedFifo() const;
	/** H821 (the original's gun-shot player, FUN_004cb440): the gun's shot player (AssetRef [`World::gun_shot_asset`]) (re)started; `then` runs at its end ... */
	bool gunShotStart(const Opt<Cmd> &then);
	/** State 1 (C26 block switch) for the players started since `before`. */
	void mediaStarts(Slice<uint32> before);
	/** Take FIFO entry `i` out: state 0 if it was playing, then state 1 for the players that start because of it. */
	void mediaRemove(uint i);
	void mediaState(uint32 asset, uint32 state);
	/** The asset shown as playing: the head of the media FIFO (A3); with H280 the video among the started players if one plays, else the head. None iff ... */
	Opt<uint32> videoPlaying() const;
	Opt<uint32> playing() const;
	/** H1601: the position (ms) `asset`'s media starts at — a restored player's saved position, else 0 (taken once) */
	uint64 takeStartOffset(uint32 asset);
	/** Assets whose looping player (H100) passed its media end and still exists — the front-end plays them again. */
	Common::Array<uint32> looping() const;
	/** The front-end's clock says `asset` ended: the next media starts, then its Deactivation fires (C23). HYPOTHESIS H100: a looping player (type 1/7 mode ... */
	void mediaEnded(uint32 asset);
	/** HYPOTHESIS H100 mode 3: a stopped player (in the FIFO, or a looping one past its media end) ends like a media end: it leaves the FIFO / the loop set ... */
	void playerStop(uint32 asset);
	/** The pointer moved onto `owner` (None = onto nothing): Roll Out Of the previous owner, Roll Into the new one (events 5 / 4, C19). On the traced ... */
	void hover(Opt<uint32> owner);
	/** A click that hit `c` (the topmost clickable at the point): the dialogue box's body (H136) swallows it, its close box closes it (H137); anything else ... */
	bool clickClickable(const Clickable &c);
	/** The pointer left the picture (e.g. to the game menu's buttons): Roll Out Of the hovered owner, and the next point in the inventory strip enters it ... */
	void pointerOff();
	/** The front's left button went down (a click follows through [`Runner::click`]); the button-up is [`Runner::button_release`]. Only a dragged IdeaIcon ... */
	void buttonPress();
	/** The front's left button went up over `target` (the topmost clickable owner under the pointer): a dragged IdeaIcon is dropped there (C107 / H921). */
	void buttonRelease(Opt<uint32> target);
	/** User click on an owner: a nav-hotspot of the current View → NavClick, the shown dialogue box (its VCConversationList) → close (H137), any other ... */
	bool click(uint32 owner);
	/** What can be clicked now, topmost first: active nav-hotspots of the current View (rect of the VCNav's HotSpot) and active owners that have a region ... */
	Common::Array<Clickable> clickables() const;
	/** HYPOTHESIS H150: an Activation places an icon in its bar (the icon's state 1), a Deactivation takes it out. An EmotionIcon is placed only while ... */
	void iconLifecycle(uint32 owner, byte ev);
	/** H343: switch closed captioning (the original's key handler, key 'C' / the port's F3 and `--subtitles`): var 0xa0d set to `on` (type 2, as ... */
	void setClosedCaptioning(bool on);
	/** H343: the placed icons of bars 1–3 placed again from the start the captioning mode gives, in placement order (FUN_004684b0; with ... */
	void ccRelayout();
	/** C311 (`traces/fo-266.jsonl`, `traces/fo-267.jsonl`): the in-game menu's Return applies the Preferences (the routine the Load / New Game start runs ... */
	void applyPrefs();
	/** C299 / H2083 (`traces/fo-250.jsonl`; the original's AI-icon refresh, FUN_00452780): with the pref off the AI icon is taken out of its bar, with it on ... */
	void aiIconRefresh();
	/** H150: place `owner` in its bar (the icon's state 1) with the size of its picture. */
	void placeIcon(uint32 owner);
	/** HYPOTHESIS H150: placed active icons as clickables in the chain's band order — bottom: ActionIcons (bar 1), EvidenceIcons (4), EmotionIcons (3) ... */
	Common::Array<Clickable> iconClickables() const;
	/** HYPOTHESIS H136: the shown dialogue box's clickables, topmost first — its lines (owner = Conversation, only those activated), the close box (owner = ... */
	Common::Array<Clickable> dboxClickables() const;
	/** Topmost clickable containing screen point (x, y). HYPOTHESIS H1815 (port choice, the mouse wheel): the clickable InterfaceItem nearest to `(x, y)` ... */
	Opt<uint32> wheelItem(int32 x, int32 y, bool down) const;
	Opt<Clickable> hit(int32 x, int32 y) const;
	/** [`Runner::hit`] over a list [`Runner::clickables`] gave (one list, many points: the controller's snap targets, front::pad), without noting the point ... */
	const Clickable *hitIn(Slice<Clickable> list, int32 x, int32 y) const;
	// uneval_from_trace: trace-replay only (crate::replay), not ported
	// uneval_random_from_trace: trace-replay only (crate::replay), not ported
	// uneval_random_seq_from_trace: trace-replay only (crate::replay), not ported

	// ---- world/devices.rs -> world/devices.cpp ----
	/** Requests of the world (H165 / H167 / H168): selection and panel state live here. */
	void deviceRequests();
	/** H734 (the original's SelectInv, FUN_0050a390): the held object dropped if there is one, the panel's state-1 command, then a type-2 click command on ... */
	void selectInv(uint32 item);
	/** The drop of a held object (the original's FUN_00429f00): the selected item's bar object gets state 0 while the panel is hidden (prefs 'H'), the held ... */
	bool dropHeld();
	void deselect();
	/** H170: the panel's state (the original's FUN_00437050): shown → every active inventory object placed (bar 2, activation order); hidden → every one but ... */
	void panelSet(bool shown);
	/** H170: with prefs 'H' an inventory object's Activation places it only while the panel is shown; an object built by a type-3 Enable shows the panel for ... */
	bool panelActivation(uint32 owner);
	/** Clock hook (H170): the 1000 ms panel hide. */
	void panelTick();
	/** Clock hook (H451): the tool comment's timer expired → its player is posted (outside any dispatch: queue back). */
	void toolCommentTick();
	/** H450: the held gun as a clickable (type 7, its rect = the cursor's, taken as the whole View band). */
	Opt<Clickable> gunClickable() const;
	/** HYPOTHESIS H2170 (the original's hit test FUN_00519e40, category 3): the held camera (type 2) when its rect (taken as its viewfinder: centred on the ... */
	Opt<Clickable> cameraClickable() const;
	/** H2170: the held camera clicked at the last hit point: reacting CharView / Explorable Mouse Clicks. */
	void cameraClick();
	/** H452: a started video player (H51 video kind) takes clicks in the movie area (600×240 at (20,90): the display rect of a View movie; larger movies not ... */
	Opt<Clickable> videoPlayerClickable() const;
	/** H169 / H170: engine clickables without an HDB owner, appended to the band categories. */
	Common::Array<Clickable> engineClickables() const;
	/** The pointer moved to (x, y): hover as H134 plus the panel (H170): a hover point inside the panel rect that hits no icon shows it, a hover point ... */
	Opt<Clickable> hoverAt(int32 x, int32 y);
	/** H169: click on the top-right engine object = Esc: held object dropped, the menu shown (native, not modelled). */
	bool engineClick(uint32 owner);
	/** H169 (the original's FUN_004525f0: the kind-0x1a click and the Esc key): the held object dropped, the menu shown. */
	void openMenu();
	/** H2340: the game is paused by the menu — the menu shows, or a screen it opened (Save / Load / Options / Help) is still up over it. */
	bool gamePaused() const;
	/** H2340: a screen the menu opened is still shown over the live menu. */
	bool menuScreenUp() const;
	/** H169: the in-game menu's choice — Save (H140: layout 0x14269), Load (H70: 0x142ca), Options (H404: 0xc24a), Help (H404: 0xc51c) or back to the game ... */
	void menuChoose(MenuChoice c);
	/** H172: right click = Double Click (event 1) on the hit owner; an inventory item also hides the panel. */
	Opt<Clickable> rightClick(int32 x, int32 y);
	/** H174: a key press goes to the focused InterfaceItem as event 3 (its trigger reads the key, e.g. PhoneKeyPress). */
	bool keyPress(uint32 code);
	/** H165 input: a player shows a video now (the PDA is refused). */
	void setVideoVisible(bool on);

	// ---- world/moviehot.rs -> world/moviehot.cpp ----
	/** H1281: the active movie-hotspot targets, list order (the View background and each started video from its start, its hotspots by t0 — targets are ... */
	Common::Array<Clickable> movieHotClickables() const;
	/** H1282 / H1520: a shot at hotspot `id` of `movie` — its [`reactions`] (the gun = held type 7; rule H1282 off = as if the gun were held), each with the ... */
	void movieHotClick(uint32 id, uint32 movie);
	/** H1281: the click of a target owner (from [`Runner::engine_click`]): queued like a mouse command's handler. */
	bool movieHotEngineClick(uint32 owner);

	// ---- world/saving.rs -> world/saving.cpp ----
	/** The runner's part of a save over `base`: the world's, the inventory objects and the timers (H405). The looping players' positions are the front-end's ... */
	SaveState saveState(const SaveState &base) const;
	/** H405: the players a save keeps — active AssetRefs with a looping player (H100), activation order. */
	Common::Array<uint32> savePlayers() const;
};

/** H603: the RandGen / RandGenRange actions of the HDB -> the variable each writes (first argument) (run.cpp) */
Common::HashMap<uint32, uint32> randomActions(const Hdb &h);

} // End of namespace XFiles

#endif
