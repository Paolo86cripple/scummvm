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

#ifndef XFILES_FRONT_SETTINGS_H
#define XFILES_FRONT_SETTINGS_H

#include "common/path.h"
#include "xfiles/front/pad.h"
#include "xfiles/world/types.h"
#include "xfiles/world/world.h"

namespace XFiles {

class Session;

/**
 * Port of Shiloh `front/settings.rs`: the player's settings (port feature, not the original's: H1750–H1754) — one
 * model for both fronts.
 *
 * OPTIONS lists every player-facing option (key, label, choices, hotkey hint, which fronts show it); Settings holds
 * their values, reads / writes them by key (Settings::get / Settings::set) and as a small text file (`key = value`
 * lines, Settings::toText / Settings::parse). Shiloh's window keeps them in configPath() and draws SettingsUi (F10, or
 * the "Port settings" button on the game's menu screen, MENU_BUTTON); the web front shows the same keys in an HTML
 * dialog. Options that act on the game (Settings::applyKey) go to the Session; the others (scale, volume, full screen,
 * window size, pause) are the host's.
 *
 * HYPOTHESIS H1750 (port choice): settings are host state — never part of a save, never read in headless runs (`xf
 * --frames N --dump DIR` stays deterministic); CLI flags override the file for this run without being written back.
 *
 * C++ (ScummVM): the settings file is a savefile (`g_system->getSavefileManager()`), named by configPath(); no
 * environment variables (forbidden in engines).
 *
 * Renamed (clashes in namespace XFiles: `Opt` is util.h's Option, `Kind` is hdb.h's): struct `Opt` -> SettingOpt, enum
 * `Kind` -> OptKind; `opt` -> settingOpt, `options` -> settingOptions, `DATA` -> SETTINGS_DATA, `choices` ->
 * settingsChoices, `choice_labels` -> settingsChoiceLabels, `label` (pub(super)) -> settingsLabel. File-local in
 * settings.cpp: `ON_OFF`, the screen's layout constants (PANEL [36, 16, 604, 464], ROW0 52, ROW_H 18, VAL_X 250, VAL_W
 * 210, HINT_X 540, CLOSE [520, 24, 596, 44], PREVIEW_Y 314, CROP (80, 48), ZOOM 3) and colours (BG, LINE, FG, DIM,
 * ACCENT), `rows_without(hidden)`, `inside(r, x, y)`, `bar_value(val, x)`, `crop_origin(at)`, `crop_rgb(frame, x, y,
 * w, h)`, `put(...)` (= menuPut), `label_width(s)`, `fit_label(s, w)` (H2380).
 */

/** The subtitle languages a pack can exist for (`xf-prep --en-subs` → `en`, `xf-prep --ru-subs` → `ru`; H955 / H956,
 * `media::subs::LANGS`): (code, name). */
const Arr<Tup2<const char *, const char *>, 2> SUB_LANGS = {
	Tup2<const char *, const char *>("en", "English"),
	Tup2<const char *, const char *>("ru", "Russian"),
};

/** One choice of a list option: (value, label). */
typedef Tup2<const char *, const char *> Choice;

/** How an option's value is chosen. Rust `settings::Kind` (tagged struct). */
struct OptKind {
	enum Tag {
		/** one of (value, label): List(choices) */
		kOptKindList,
		/** 0..=100 percent */
		kOptKindPercent
	} tag;
	/** List: the choices (a static table) */
	Slice<Choice> list;

	OptKind() : tag(kOptKindPercent) {}
	/** By content (value and label strings). */
	bool operator==(const OptKind &o) const;
	bool operator!=(const OptKind &o) const { return !(*this == o); }
	static OptKind List(Slice<Choice> l) { OptKind k; k.tag = kOptKindList; k.list = l; return k; }
	static OptKind Percent() { OptKind k; k.tag = kOptKindPercent; return k; }
};

/** Which fronts show an option. */
enum Fronts {
	kFrontsBoth,
	kFrontsWindow,
	kFrontsWeb,
	/** the window's settings file (and its command line) only — not a row of the menu (the panel is full) */
	kFrontsWindowFile
};

/** One player-facing option. Rust `settings::Opt`. */
struct SettingOpt {
	const char *key;
	const char *label;
	OptKind kind;
	/** the hotkey that changes it too (shown as a hint) */
	const char *hint;
	Fronts fronts;
	/** the choices the web front offers when they differ (the browser scales only pixelated / smooth) */
	Opt<OptKind> webKind;
	/** one line of help */
	const char *help;
};

/** Every option, in menu order (13: scale, window, fullscreen, volume, av_delay, captions, subs, game_lang,
 * long_timers, overlay, pause_hidden, pad, pad_speed). Defined in settings.cpp. */
extern const SettingOpt OPTIONS[13];

/** Rust `settings::opt`: the option of a key (nullptr = none). */
const SettingOpt *settingOpt(const Common::String &key);
/** Rust `settings::options`: the options a front shows (`web`: the web front's, else the window's), in menu order. */
Common::Array<const SettingOpt *> settingOptions(bool web);

/** H2100: the settings key that keeps the host's Preferences (not an option of the screen; written after a Save). */
const char *const HOST_PREFS = "host_prefs";

/** Rust `settings::DATA`: the settings key that remembers where the player's copy of the game is (port feature,
 * `crate::locate`, not ported): the data sources of the last run that found them itself, as a path list (`:`-separated
 * on Unix, `;` on Windows). Not an option of the screen. */
const char *const SETTINGS_DATA = "data";

/** H2100: `var:value` pairs, the variable in hex, the value decimal (`369:1 3d5:72 …`). */
Common::String hostPrefsText(Slice<Tup2<uint32, int32> > prefs);
/** H2100: hostPrefsText() read back; only RegPreferences variables (`PREF_VARS`, world.h). False (err set) on a bad
 * pair. */
bool parseHostPrefs(const Common::String &text, Common::Array<Tup2<uint32, int32> > &out, Common::String *err = nullptr);

/** The settings' values (strings for lists, 0..=100 for the volume), defaults = the port's behaviour without a file
 * (the default constructor = Rust `Default`: scale fsr, window 2, fullscreen off, volume 100, av_delay auto, captions
 * game, subs auto, game_lang ru, long_timers wine, overlay off, pause_hidden on, pad free, pad_speed 100). */
class Settings {
public:
	// --- private in Rust ---
	/** (key, value) in OPTIONS order, then the non-option keys (HOST_PREFS, SETTINGS_DATA) as set */
	Common::Array<Tup2<Common::String, Common::String> > vals;

	Settings();
	bool operator==(const Settings &o) const { return vals == o.vals; }
	bool operator!=(const Settings &o) const { return !(*this == o); }

	/** The value of `key` ("" for an unknown key). */
	const Common::String &get(const Common::String &key) const;
	/** An on / off option is on. */
	bool on(const Common::String &key) const;
	uint32 volume() const;
	/** H1794: the window's picture delay in ms; None = auto (from the audio buffer, avsync.h). */
	Opt<uint64> avDelay() const;
	/** Set `key` to `val` (checked against the option's choices; the volume is clamped to 0..=100). False (err set) for
	 * an unknown key / value. */
	bool set(const Common::String &key, const Common::String &val, Common::String *err = nullptr);
	/** The next (`dir` = 1) or previous (−1) choice of `key`; the volume moves by 5. Returns the new value. */
	Common::String step(const Common::String &key, int32 dir);
	/** step() among the values `only` (H2305: the ones the session's data has; nullptr = every value). */
	Common::String stepIn(const Common::String &key, int32 dir, const Common::StringArray *only);
	/** The label of the current value. */
	Common::String label(const Common::String &key) const;
	/** Copy one key's value from `other`. */
	void copyKey(const Settings &other, const Common::String &key);
	/** `key = value` lines (# comments, unknown keys and bad values are skipped — returned as `warnings`). */
	static Settings parse(const Common::String &text, Common::StringArray &warnings);
	/** parse() over `base` (the defaults of a front, e.g. windowDefault()). */
	static Settings parseOver(const Settings &base, const Common::String &text, Common::StringArray &warnings);
	Common::String toText() const;
	/** The window's defaults: as the default constructor but `pause_hidden` off (H1732: a minimised window runs on
	 * unless asked; the web pauses a hidden tab by default, H1681). */
	static Settings windowDefault();
	/** Read a settings file (a savefile name, configPath()) over `base` (missing = `base`). */
	static Settings load(const Common::String &file, const Settings &base, Common::StringArray &warnings);
	/** Write toText() to the savefile `file`. False (err set) on a write error. */
	bool save(const Common::String &file, Common::String *err = nullptr) const;
	/** H2100: the host's Preferences kept in the file (the original's registry; written after a Save), None = not
	 * yet. */
	Opt<Common::Array<Tup2<uint32, int32> > > hostPrefs() const;
	/** H2100: keep the session's host Preferences (after a Save wrote them, `Session::prefsSaved`). */
	void setHostPrefs(Slice<Tup2<uint32, int32> > prefs);
	/** The remembered game data sources (SETTINGS_DATA; empty = none). */
	Common::Array<Common::Path> dataPaths() const;
	/** Remember the game data sources (SETTINGS_DATA); false (err set) when a path cannot be written in a path list
	 * (it holds the list separator). */
	bool setDataPaths(Slice<Common::Path> paths, Common::String *err = nullptr);
	/** The captions value to force after New Game / Load: None = the game's own preference. */
	Opt<bool> captions() const;
	LongTimers longTimers() const;
	/** Apply a game-side option to the session (captions, subtitle pack, long timers, overlay); other keys are the
	 * host's (None). Returns a log line. */
	Opt<Common::String> applyKey(const Common::String &key, Session &s) const;
	/** H2305: a value the session's data cannot take is replaced (not kept in the file): the game language by the
	 * session's, the subtitle language by `auto` (unless `keepSubs`: `--subs` asked for it by name). */
	void fit(const Session &s, const Common::StringArray &packs, bool keepSubs);
	/** Apply every game-side option (at start; the captions only when forced). */
	Common::StringArray applyGame(Session &s) const;
	/** Take the session's current state of the hotkey-driven game options (F1 overlay, F3 captions) after a hotkey. */
	void follow(const Session &s);
};

/** Load the subtitle pack of `lang` (`off` = none) from the PCM cache dir (pcmCacheDir()) into the session (H1754: the
 * captions read the pack at every frame, so a switch shows at the next cue, mid-movie too). H956: auto = ru, else en,
 * else none. False (err set) when the pack is missing (then none is used); `out` = a log line. */
bool loadSubPack(const Common::String &lang, Session &s, Common::String &out, Common::String *err = nullptr);

/** Rust `config_path` (`XF_CONFIG`, else the user's config dir + `xf-port/settings.txt`): here the savefile name of the
 * settings file, "xf-port-settings.txt" (none when the engine has no savefile manager). */
Opt<Common::String> configPath();

// ---- the window's settings screen (drawn by the port over the paused game)

/** H1751 (port choice): the "Port settings" button on the game's menu screen, under Quit (the original's menu has
 * nothing there: hit rects end at y 421, MENU_ITEMS) — x1 y1 x2 y2. */
const Arr<int32, 4> MENU_BUTTON = {488, 440, 634, 466};

bool menuButtonAt(int32 x, int32 y);
/** Draw the menu screen's "Port settings" button (hovered: brighter). */
void drawMenuButton(Bytes &fb, bool hover);

/** H2060: one line of the Alt hotkeys under the options (altkeys.h) */
const char *const ALT_HELP = "Alt: 0-9 volume, A/M/R/T/V prefs, C captions, P pause, S save, X exit; Shift+Alt: F fps, H spots, I state";

/** What a click on the settings screen did. Rust `settings::UiClick` (tagged struct). */
struct UiClick {
	enum Tag {
		/** the option `key` changed: Changed(key) */
		kUiChanged,
		kUiClose
	} tag;
	/** Changed: an option's key (static) */
	const char *key;

	UiClick() : tag(kUiClose), key(nullptr) {}
	/** By key content. */
	bool operator==(const UiClick &o) const;
	bool operator!=(const UiClick &o) const { return !(*this == o); }
	static UiClick Changed(const char *k) { UiClick c; c.tag = kUiChanged; c.key = k; return c; }
	static UiClick Close() { UiClick c; c.tag = kUiClose; return c; }
};

/** A row's hit areas — Rust `type Row = (&'static Opt, [i32; 4] row, "<", ">", value)`. */
struct SettingsRow {
	const SettingOpt *opt;
	Arr<int32, 4> row;
	Arr<int32, 4> prev;
	Arr<int32, 4> next;
	Arr<int32, 4> val;
	SettingsRow() : opt(nullptr) {}
};

/** Rust `settings::choices`: H2305: the values the session's data offers for the options that depend on it — the game
 * languages (Session::gameLangs) and the subtitle choices (Session::subLangs of the cache's `packs`). A language
 * without data is not offered; an option with a single value is not shown (the window's screen, the web dialog).
 * H2323: German data with nothing to show: no "Subtitles" option. */
Common::Array<Tup2<Common::String, Common::StringArray> > settingsChoices(const Session &s, const Common::StringArray &packs);

/** Rust `settings::choice_labels`: H2380: the labels of the values that depend on the game data, where they say more
 * than the option's own: the game languages, each with its edition and source (Session::gameLangLabels). */
Common::Array<Tup2<Common::String, Common::Array<Tup2<Common::String, Common::String> > > > settingsChoiceLabels(const Session &s);

/** The window's settings screen: open / hovered row; the host owns the Settings. Default constructor = Rust
 * `Default`. */
struct SettingsUi {
	bool open;
	/** the pointer when the screen opened: the scale preview crops around it */
	Opt<Tup2<int32, int32> > focus;
	/** H2305: the values offered per data-dependent option (settingsChoices()); one value = the row is not shown */
	Common::Array<Tup2<Common::String, Common::StringArray> > choices;
	/** H2380: the labels of data-dependent values (settingsChoiceLabels()); others: the option's own */
	Common::Array<Tup2<Common::String, Common::Array<Tup2<Common::String, Common::String> > > > labels;
	Opt<Tup2<int32, int32> > hover;
	// --- private in Rust ---
	/** the volume bar is being dragged */
	bool drag;

	SettingsUi() : open(false), drag(false) {}

	/** The screen opened over the session `s` (only the choices its data has, settingsChoices()). */
	static SettingsUi opened(const Session &s);
	/** The label of `key`'s current value: the data's own (settingsChoiceLabels()) when it has one, else the
	 * option's. */
	Common::String valueLabel(const Settings &set, const Common::String &key) const;
	/** (private in Rust) The values offered for `key` (nullptr = every value of the option). */
	const Common::StringArray *only(const Common::String &key) const;
	/** (private in Rust) The rows shown: an option with a single offered value is left out. */
	Common::Array<SettingsRow> rows() const;
	/** Something clickable is under (x, y) (the host shows a hand pointer). */
	bool clickable(int32 x, int32 y) const;
	/** The controller's snap targets (pad.h): Close, each row's "<" / value / ">". */
	Common::Array<PadTarget> targets() const;
	/** The pointer moved (a held volume bar follows it). */
	Opt<UiClick> motion(int32 x, int32 y, Settings &set);
	void release();
	/** A left click at (x, y): "<" / ">" step the option, a click on the value steps forward (the volume bar takes the
	 * point), Close / outside the panel closes. */
	Opt<UiClick> click(int32 x, int32 y, Settings &set);
	/** The screen: `frame` (the paused game) dimmed, the panel with every window option, its hotkey hint, and the
	 * scale preview (H1752: a crop of `frame` around the pointer's last point, 3× pixelated next to 3× smooth). */
	Bytes draw(Slice<byte> frame, const Settings &set) const;
};

/** Enlarge `px` (w×h RGB) `z` times, each pixel a z×z block. */
Bytes zoomNearest(Slice<byte> px, uint w, uint h, uint z);
/** Enlarge `px` (w×h RGB) `z` times with bilinear filtering (pixel centres, edges clamped — as GL_LINEAR). */
Bytes zoomLinear(Slice<byte> px, uint w, uint h, uint z);

/** Rust `settings::label` (pub(super)): text in Arial 12 (the tiny overlay font when the system has no Arial). */
void settingsLabel(Bytes &fb, int32 x, int32 y, const Common::String &s, Arr<byte, 3> c);

} // End of namespace XFiles

#endif
