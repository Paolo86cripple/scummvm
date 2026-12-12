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


#include "common/savefile.h"
#include "common/system.h"
#include "xfiles/front/settings.h"
#include "xfiles/front/font.h"
#include "xfiles/front/front.h"
#include "xfiles/front/menu.h"
#include "xfiles/front/text.h"
#include "xfiles/media/captions.h"
#include "xfiles/media/pcmcache.h"
#include "xfiles/media/subs.h"

namespace XFiles {

// ---- file-local helpers (Rust std semantics)

namespace {

bool setIsWs(uint32 c) {
	return (c >= 0x09 && c <= 0x0d) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
	       c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

/** The UTF-8 character at byte i (its length in n); an invalid byte counts as one non-space character. */
uint32 setUtf8At(const Common::String &s, uint i, uint &n) {
	const byte c = (byte)s[i];
	uint need = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
	if (need == 0 || i + need > s.size()) {
		n = 1;
		return 0xfffd;
	}
	uint32 cp = need == 1 ? c : need == 2 ? (c & 0x1f) : need == 3 ? (c & 0x0f) : (c & 0x07);
	for (uint k = 1; k < need; k++)
		cp = (cp << 6) | ((byte)s[i + k] & 0x3f);
	n = need;
	return cp;
}

/** Rust `str::split_whitespace`. */
Common::StringArray splitWhitespace(const Common::String &s) {
	Common::StringArray out;
	uint i = 0, start = 0;
	bool in = false;
	while (i < s.size()) {
		uint n;
		uint32 c = setUtf8At(s, i, n);
		if (setIsWs(c)) {
			if (in)
				out.push_back(Common::String(s.c_str() + start, i - start));
			in = false;
		} else if (!in) {
			in = true;
			start = i;
		}
		i += n;
	}
	if (in)
		out.push_back(Common::String(s.c_str() + start, s.size() - start));
	return out;
}

/** Rust `std::fs::read_to_string`'s UTF-8 check (strict: no overlongs, surrogates, or code points past U+10FFFF). */
bool validUtf8(const Common::String &s) {
	uint i = 0;
	const uint n = s.size();
	while (i < n) {
		const byte c = (byte)s[i];
		if (c < 0x80) {
			i++;
			continue;
		}
		uint need;
		uint32 cp, min;
		if ((c >> 5) == 6) {
			need = 2;
			cp = c & 0x1f;
			min = 0x80;
		} else if ((c >> 4) == 14) {
			need = 3;
			cp = c & 0x0f;
			min = 0x800;
		} else if ((c >> 3) == 30) {
			need = 4;
			cp = c & 0x07;
			min = 0x10000;
		} else {
			return false;
		}
		if (i + need > n)
			return false;
		for (uint k = 1; k < need; k++) {
			const byte d = (byte)s[i + k];
			if ((d & 0xc0) != 0x80)
				return false;
			cp = (cp << 6) | (d & 0x3f);
		}
		if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
			return false;
		i += need;
	}
	return true;
}

/** Rust `u32::from_str_radix(s, radix)` (an optional `+`, at least one digit, no overflow). */
bool parseU32Radix(const Common::String &s, uint32 radix, uint32 &out) {
	uint i = 0;
	if (i < s.size() && s[i] == '+')
		i++;
	if (i >= s.size())
		return false;
	uint64 v = 0;
	for (; i < s.size(); i++) {
		const char ch = s[i];
		uint32 d;
		if (ch >= '0' && ch <= '9')
			d = (uint32)(ch - '0');
		else if (ch >= 'a' && ch <= 'z')
			d = (uint32)(ch - 'a') + 10;
		else if (ch >= 'A' && ch <= 'Z')
			d = (uint32)(ch - 'A') + 10;
		else
			return false;
		if (d >= radix)
			return false;
		v = v * radix + d;
		if (v > 0xffffffffULL)
			return false;
	}
	out = (uint32)v;
	return true;
}

/** Rust `str::parse::<u64>()`. */
bool parseU64Rust(const Common::String &s, uint64 &out) {
	uint i = 0;
	if (i < s.size() && s[i] == '+')
		i++;
	if (i >= s.size())
		return false;
	uint64 v = 0;
	for (; i < s.size(); i++) {
		if (s[i] < '0' || s[i] > '9')
			return false;
		const uint64 d = (uint64)(s[i] - '0');
		if (v > (0xffffffffffffffffULL - d) / 10)
			return false;
		v = v * 10 + d;
	}
	out = v;
	return true;
}

/** Rust `str::parse::<u32>()`. */
bool parseU32Rust(const Common::String &s, uint32 &out) {
	uint64 v;
	if (!parseU64Rust(s, v) || v > 0xffffffffULL)
		return false;
	out = (uint32)v;
	return true;
}

/** Rust `str::parse::<i32>()` (an optional sign, at least one digit, no overflow). */
bool parseI32Rust(const Common::String &s, int32 &out) {
	uint i = 0;
	bool neg = false;
	if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
		neg = s[i] == '-';
		i++;
	}
	if (i >= s.size())
		return false;
	int64 v = 0;
	for (; i < s.size(); i++) {
		if (s[i] < '0' || s[i] > '9')
			return false;
		v = v * 10 + (s[i] - '0');
		if (v > 0x80000000LL)
			return false;
	}
	if (neg)
		v = -v;
	if (v > 0x7fffffffLL)
		return false;
	out = (int32)v;
	return true;
}

/** Rust `str::parse::<f32>()`: [+-] (inf | infinity | nan | digits [. digits] | . digits) [(e|E) [+-] digits], nothing
 * else (no white space). The validated text is converted by strtod. */
bool parseF32Rust(const Common::String &s, float &out) {
	const char *p = s.c_str();
	const uint n = s.size();
	uint i = 0;
	if (i < n && (p[i] == '+' || p[i] == '-'))
		i++;
	Common::String rest(p + i, n - i);
	if (rest.equalsIgnoreCase("inf") || rest.equalsIgnoreCase("infinity") || rest.equalsIgnoreCase("nan")) {
		const bool neg = i > 0 && p[0] == '-';
		if (rest.equalsIgnoreCase("nan")) {
			out = (float)NAN;
		} else {
			out = (float)HUGE_VAL;
			if (neg)
				out = -out;
		}
		return true;
	}
	uint digits = 0;
	while (i < n && p[i] >= '0' && p[i] <= '9') {
		i++;
		digits++;
	}
	if (i < n && p[i] == '.') {
		i++;
		while (i < n && p[i] >= '0' && p[i] <= '9') {
			i++;
			digits++;
		}
	}
	if (digits == 0)
		return false;
	if (i < n && (p[i] == 'e' || p[i] == 'E')) {
		i++;
		if (i < n && (p[i] == '+' || p[i] == '-'))
			i++;
		uint ed = 0;
		while (i < n && p[i] >= '0' && p[i] <= '9') {
			i++;
			ed++;
		}
		if (ed == 0)
			return false;
	}
	if (i != n)
		return false;
	out = (float)strtod(p, nullptr);
	return true;
}

/** Rust `trim_start_matches(pat)`: every leading `pat` removed. */
Common::String trimStartMatches(const Common::String &s, const char *pat) {
	const uint pl = strlen(pat);
	uint i = 0;
	while (pl > 0 && i + pl <= s.size() && strncmp(s.c_str() + i, pat, pl) == 0)
		i += pl;
	return Common::String(s.c_str() + i, s.size() - i);
}

/** Rust `trim_end_matches(c)`: every trailing `c` removed. */
Common::String trimEndMatches(const Common::String &s, char c) {
	uint z = s.size();
	while (z > 0 && s[z - 1] == c)
		z--;
	return Common::String(s.c_str(), z);
}

/** Rust `str::chars().count()`. */
uint charCount(const Common::String &s) {
	uint c = 0;
	for (uint i = 0; i < s.size(); i++)
		if (((byte)s[i] & 0xc0) != 0x80)
			c++;
	return c;
}

/** Rust's `f32 as u32` (saturating, NaN = 0). */
uint32 f32AsU32(float f) {
	if (f != f || f <= 0.0f)
		return 0;
	if (f >= 4294967295.0f)
		return 0xffffffffu;
	return (uint32)f;
}

/** Rust's `f32 as u8` (saturating, NaN = 0). */
byte f32AsU8(float f) {
	if (f != f || f <= 0.0f)
		return 0;
	if (f >= 255.0f)
		return 255;
	return (byte)f;
}

float clampF(float v, float lo, float hi) {
	if (v < lo)
		v = lo;
	if (v > hi)
		v = hi;
	return v;
}

int32 clampI(int32 v, int32 lo, int32 hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}

} // End of anonymous namespace

// ---- the options

static const Choice ON_OFF[] = {Choice("on", "on"), Choice("off", "off")};

static const Choice SCALE_CH[] = {Choice("fsr", "smooth (FSR)"), Choice("linear", "smooth (linear)"), Choice("nearest", "pixelated")};
static const Choice SCALE_WEB_CH[] = {Choice("nearest", "pixelated"), Choice("linear", "smooth")};
static const Choice WINDOW_CH[] = {Choice("1", "1x (640x480)"), Choice("2", "2x (1280x960)"), Choice("3", "3x (1920x1440)")};
static const Choice AV_DELAY_CH[] = {
	Choice("auto", "auto"),
	Choice("0", "0 ms"),
	Choice("20", "20 ms"),
	Choice("50", "50 ms"),
	Choice("100", "100 ms"),
	Choice("150", "150 ms"),
	Choice("200", "200 ms"),
	Choice("250", "250 ms"),
};
static const Choice CAPTIONS_CH[] = {Choice("game", "as the game"), Choice("on", "on"), Choice("off", "off")};
static const Choice SUBS_CH[] = {Choice("auto", "auto"), Choice("en", "English"), Choice("ru", "Russian"), Choice("off", "off (the game's own)")};
static const Choice GAME_LANG_CH[] = {Choice("ru", "Russian (RU 1.00)"), Choice("en", "English (EN DVD)"), Choice("de", "German (DE CDs)"), Choice("fr", "French (EN DVD)")};
static const Choice LONG_TIMERS_CH[] = {Choice("wine", "Wine / 9x"), Choice("nt", "Windows NT")};
static const Choice PAD_CH[] = {Choice("free", "free pointer"), Choice("centred", "centred pointer (PS1)")};
static const Choice PAD_SPEED_CH[] = {Choice("50", "slow"), Choice("75", "slower"), Choice("100", "normal"), Choice("150", "faster"), Choice("200", "fast")};

/** Every option, in menu order. */
const SettingOpt OPTIONS[13] = {
	{"scale", "Scaling", OptKind::List(SCALE_CH), "F2", kFrontsBoth, Opt<OptKind>(OptKind::List(SCALE_WEB_CH)),
	 "how the 640x480 picture is enlarged"},
	{"window", "Window size", OptKind::List(WINDOW_CH), "", kFrontsWindow, Opt<OptKind>(),
	 "the window's size at start (it stays resizable)"},
	{"fullscreen", "Full screen", OptKind::List(ON_OFF), "F11", kFrontsBoth, Opt<OptKind>(), "the picture fills the screen"},
	{"volume", "Volume", OptKind::Percent(), "Alt+0-9", kFrontsBoth, Opt<OptKind>(),
	 "the port's output volume (times the game's own Volume preference)"},
	{"av_delay", "Picture delay", OptKind::List(AV_DELAY_CH), "", kFrontsWindowFile, Opt<OptKind>(),
	 "movie pictures wait this long for their sound (auto: the audio buffer; more for Bluetooth, H1794)"},
	{"captions", "Subtitles", OptKind::List(CAPTIONS_CH), "F3", kFrontsBoth, Opt<OptKind>(),
	 "the game's closed captions (its own preference when 'as the game')"},
	{"subs", "Subtitle language", OptKind::List(SUBS_CH), "", kFrontsBoth, Opt<OptKind>(),
	 "a subtitle pack made by xf-prep (auto: Russian, else English); not shown without one or over English game data (its own captions)"},
	{"game_lang", "Game language", OptKind::List(GAME_LANG_CH), "", kFrontsBoth, Opt<OptKind>(),
	 "voices and the game's own text: every language of the discs given (Session::set_game_lang; English needs --en-data DIR, H1836; French: the EN DVD's French folder, H2374 / H2380)"},
	{"long_timers", "Long timers", OptKind::List(LONG_TIMERS_CH), "", kFrontsBoth, Opt<OptKind>(),
	 "NT: the Gordon's Hauling bomb goes off 120 s after the manifest"},
	{"overlay", "Show hotspots", OptKind::List(ON_OFF), "F1", kFrontsBoth, Opt<OptKind>(), "outline everything clickable"},
	{"pause_hidden", "Pause when hidden", OptKind::List(ON_OFF), "", kFrontsBoth, Opt<OptKind>(),
	 "stop the game while the window is minimised / the tab is hidden"},
	{"pad", "Controller", OptKind::List(PAD_CH), "", kFrontsBoth, Opt<OptKind>(),
	 "gamepad: left stick = pointer (free, or resting at the View's centre as on the PS1), D-pad = next target"},
	{"pad_speed", "Pointer speed", OptKind::List(PAD_SPEED_CH), "", kFrontsBoth, Opt<OptKind>(),
	 "the free pointer's speed (a trigger held: slower, for precision)"},
};

bool OptKind::operator==(const OptKind &o) const {
	if (tag != o.tag)
		return false;
	if (tag == kOptKindPercent)
		return true;
	if (list.size() != o.list.size())
		return false;
	for (uint i = 0; i < list.size(); i++)
		if (strcmp(list[i].first, o.list[i].first) != 0 || strcmp(list[i].second, o.list[i].second) != 0)
			return false;
	return true;
}

/** The option of a key. */
const SettingOpt *settingOpt(const Common::String &key) {
	for (uint i = 0; i < ARRAYSIZE(OPTIONS); i++)
		if (key == OPTIONS[i].key)
			return &OPTIONS[i];
	return nullptr;
}

/** The options a front shows (`web`: the web front's, else the window's). */
Common::Array<const SettingOpt *> settingOptions(bool web) {
	Common::Array<const SettingOpt *> out;
	for (uint i = 0; i < ARRAYSIZE(OPTIONS); i++) {
		bool show = false;
		switch (OPTIONS[i].fronts) {
		case kFrontsBoth:
			show = true;
			break;
		case kFrontsWindow:
			show = !web;
			break;
		case kFrontsWeb:
			show = web;
			break;
		case kFrontsWindowFile:
			show = false;
			break;
		}
		if (show)
			out.push_back(&OPTIONS[i]);
	}
	return out;
}

/** H2100: `var:value` pairs, the variable in hex, the value decimal (`369:1 3d5:72 …`). */
Common::String hostPrefsText(Slice<Tup2<uint32, int32> > prefs) {
	Common::String out;
	for (uint i = 0; i < prefs.size(); i++) {
		if (i > 0)
			out += " ";
		out += Common::String::format("%x:%d", prefs[i].first, (int)prefs[i].second);
	}
	return out;
}

/** H2100: hostPrefsText read back; only RegPreferences variables (PREF_VARS). */
bool parseHostPrefs(const Common::String &text, Common::Array<Tup2<uint32, int32> > &out, Common::String *err) {
	Common::Array<Tup2<uint32, int32> > res;
	Common::StringArray parts = splitWhitespace(text);
	for (uint i = 0; i < parts.size(); i++) {
		const Common::String &p = parts[i];
		const Common::String bad = Common::String::format("%s: %s? (var:value, var in hex)", HOST_PREFS, p.c_str());
		const char *colon = strchr(p.c_str(), ':');
		uint32 v;
		int32 x;
		bool ok = colon != nullptr;
		if (ok) {
			Common::String vs(p.c_str(), colon - p.c_str());
			Common::String xs(colon + 1);
			ok = parseU32Radix(trimStartMatches(vs, "0x"), 16, v) && parseI32Rust(xs, x);
			if (ok) {
				ok = false;
				for (uint k = 0; k < PREF_VARS.size(); k++)
					if (PREF_VARS[k] == v)
						ok = true;
			}
		}
		if (!ok) {
			if (err)
				*err = bad;
			return false;
		}
		res.push_back(Tup2<uint32, int32>(v, x));
	}
	out = res;
	return true;
}

// ---- Settings

Settings::Settings() {
	typedef Tup2<Common::String, Common::String> KV;
	vals.push_back(KV("scale", "fsr"));
	vals.push_back(KV("window", "2"));
	vals.push_back(KV("fullscreen", "off"));
	vals.push_back(KV("volume", "100"));
	vals.push_back(KV("av_delay", "auto"));
	vals.push_back(KV("captions", "game"));
	vals.push_back(KV("subs", "auto"));
	vals.push_back(KV("game_lang", "ru"));
	vals.push_back(KV("long_timers", "wine"));
	vals.push_back(KV("overlay", "off"));
	vals.push_back(KV("pause_hidden", "on"));
	vals.push_back(KV("pad", "free"));
	vals.push_back(KV("pad_speed", "100"));
}

/** The value of `key` ("" for an unknown key). */
const Common::String &Settings::get(const Common::String &key) const {
	static const Common::String EMPTY;
	for (uint i = 0; i < vals.size(); i++)
		if (vals[i].first == key)
			return vals[i].second;
	return EMPTY;
}

/** An on / off option is on. */
bool Settings::on(const Common::String &key) const {
	return get(key) == "on";
}

uint32 Settings::volume() const {
	uint32 v;
	return parseU32Rust(get("volume"), v) ? v : 100;
}

/** H1794: the window's picture delay in ms; None = auto (from the audio buffer, front::avsync). */
Opt<uint64> Settings::avDelay() const {
	uint64 v;
	if (parseU64Rust(get("av_delay"), v))
		return Opt<uint64>(v);
	return Opt<uint64>();
}

/** Set `key` to `val` (checked against the option's choices; the volume is clamped to 0..=100). */
bool Settings::set(const Common::String &key, const Common::String &val, Common::String *err) {
	typedef Tup2<Common::String, Common::String> KV;
	if (key == HOST_PREFS) {
		Common::Array<Tup2<uint32, int32> > unused;
		if (!parseHostPrefs(val, unused, err))
			return false;
		retain(vals, [](const KV &kv) { return kv.first != HOST_PREFS; });
		if (!trimUnicode(val).empty())
			vals.push_back(KV(HOST_PREFS, trimUnicode(val)));
		return true;
	}
	if (key == SETTINGS_DATA) {
		retain(vals, [](const KV &kv) { return kv.first != SETTINGS_DATA; });
		if (!trimUnicode(val).empty())
			vals.push_back(KV(SETTINGS_DATA, trimUnicode(val)));
		return true;
	}
	const SettingOpt *o = settingOpt(key);
	if (!o) {
		if (err)
			*err = Common::String::format("unknown setting %s", key.c_str());
		return false;
	}
	Common::String v;
	if (o->kind.tag == OptKind::kOptKindList) {
		const Slice<Choice> &ch = o->kind.list;
		// the old web names (pixelated / smooth) are kept readable
		Common::String val2 = val;
		if (key == "scale" && val == "pixelated")
			val2 = "nearest";
		else if (key == "scale" && val == "smooth")
			val2 = "linear";
		else if (key == "long_timers" && (val == "9x" || val == "bottle"))
			val2 = "wine";
		bool found = false;
		for (uint i = 0; i < ch.size(); i++)
			if (val2 == ch[i].first) {
				found = true;
				break;
			}
		if (!found) {
			if (err) {
				Common::String all;
				for (uint i = 0; i < ch.size(); i++) {
					if (i > 0)
						all += " | ";
					all += ch[i].first;
				}
				*err = Common::String::format("%s: %s? (%s)", key.c_str(), val2.c_str(), all.c_str());
			}
			return false;
		}
		v = val2;
	} else {
		float n;
		if (!parseF32Rust(trimEndMatches(trimUnicode(val), '%'), n)) {
			if (err)
				*err = Common::String::format("%s: %s? (0..100)", key.c_str(), val.c_str());
			return false;
		}
		v = Common::String::format("%u", (uint)f32AsU32(clampF(roundf(n), 0.0f, 100.0f)));
	}
	for (uint i = 0; i < vals.size(); i++)
		if (vals[i].first == key) {
			vals[i].second = v;
			break;
		}
	return true;
}

/** The next (`dir` = 1) or previous (−1) choice of `key`; the volume moves by 5. Returns the new value. */
Common::String Settings::step(const Common::String &key, int32 dir) {
	return stepIn(key, dir, nullptr);
}

/** step() among the values `only` (H2305: the ones the session's data has; None = every value). */
Common::String Settings::stepIn(const Common::String &key, int32 dir, const Common::StringArray *only) {
	const SettingOpt *o = settingOpt(key);
	if (!o)
		return Common::String();
	Common::String v;
	if (o->kind.tag == OptKind::kOptKindList) {
		Common::Array<const Choice *> ch;
		for (uint i = 0; i < o->kind.list.size(); i++) {
			const Choice &c = o->kind.list[i];
			if (!only || contains(*only, Common::String(c.first)))
				ch.push_back(&c);
		}
		if (ch.empty())
			return get(key);
		int32 i = 0;
		for (uint k = 0; k < ch.size(); k++)
			if (get(key) == ch[k]->first) {
				i = (int32)k;
				break;
			}
		const int32 len = (int32)ch.size();
		int32 r = (i + dir) % len;
		if (r < 0)
			r += len;
		v = ch[(uint)r]->first;
	} else {
		int32 n = (int32)volume();
		// steps of 5; an odd value (e.g. 1 %) goes to the next multiple of 5
		n = dir > 0 ? (n / 5 + 1) * 5 : ((n + 4) / 5 - 1) * 5;
		v = Common::String::format("%d", (int)clampI(n, 0, 100));
	}
	set(key, v);
	return v;
}

/** The label of the current value. */
Common::String Settings::label(const Common::String &key) const {
	const Common::String &v = get(key);
	const SettingOpt *o = settingOpt(key);
	if (o && o->kind.tag == OptKind::kOptKindList) {
		const Slice<Choice> &ch = o->kind.list;
		for (uint i = 0; i < ch.size(); i++)
			if (v == ch[i].first)
				return Common::String(ch[i].second);
		return v;
	}
	return Common::String::format("%s %%", v.c_str());
}

/** Copy one key's value from `other`. */
void Settings::copyKey(const Settings &other, const Common::String &key) {
	const Common::String v = other.get(key);
	set(key, v);
}

/** `key = value` lines (# comments, unknown keys and bad values are skipped — returned as warnings). */
Settings Settings::parse(const Common::String &text, Common::StringArray &warnings) {
	return parseOver(Settings(), text, warnings);
}

/** parse() over `base` (the defaults of a front, e.g. windowDefault()). */
Settings Settings::parseOver(const Settings &base, const Common::String &text, Common::StringArray &warnings) {
	Settings s = base;
	Common::StringArray warn;
	// Rust `str::lines` (split at \n, a trailing \r dropped — the trim drops it anyway), then trimmed
	uint start = 0;
	while (start < text.size()) {
		const char *nl = strchr(text.c_str() + start, '\n');
		const uint end = nl ? (uint)(nl - text.c_str()) : text.size();
		const Common::String l = trimUnicode(Common::String(text.c_str() + start, end - start));
		start = end + 1;
		if (l.empty() || l.hasPrefix("#"))
			continue;
		const char *eq = strchr(l.c_str(), '=');
		if (eq) {
			const Common::String k(l.c_str(), eq - l.c_str());
			const Common::String v(eq + 1);
			Common::String e;
			if (!s.set(trimUnicode(k), trimUnicode(v), &e))
				warn.push_back(e);
		} else {
			warn.push_back(Common::String::format("not key = value: %s", l.c_str()));
		}
	}
	warnings = warn;
	return s;
}

Common::String Settings::toText() const {
	Common::String out("# The X-Files port: player settings (the in-game settings screen writes this file)\n");
	for (uint i = 0; i < vals.size(); i++)
		out += Common::String::format("%s = %s\n", vals[i].first.c_str(), vals[i].second.c_str());
	return out;
}

/** The window's defaults: as the default but `pause_hidden` off (H1732: a minimised window runs on unless asked; the
 * web pauses a hidden tab by default, H1681). */
Settings Settings::windowDefault() {
	Settings s;
	s.set("pause_hidden", "off");
	return s;
}

/** Read a settings file over `base` (missing = `base`). C++: a savefile; an unreadable or non-UTF-8 file = missing (as
 * Rust's read_to_string error). */
Settings Settings::load(const Common::String &file, const Settings &base, Common::StringArray &warnings) {
	Common::InSaveFile *in = g_system && g_system->getSavefileManager() ? g_system->getSavefileManager()->openForLoading(file) : nullptr;
	if (!in) {
		warnings.clear();
		return base;
	}
	Common::String t;
	char buf[1024];
	bool ok = true;
	while (!in->eos()) {
		const uint32 n = in->read(buf, sizeof(buf));
		if (in->err()) {
			ok = false;
			break;
		}
		if (n == 0)
			break;
		t += Common::String(buf, n);
	}
	delete in;
	if (!ok || !validUtf8(t) || strlen(t.c_str()) != t.size()) {
		// (a NUL byte is valid UTF-8 but Common::String cannot hold the text past it: treated as unreadable)
		warnings.clear();
		return base;
	}
	return parseOver(base, t, warnings);
}

/** Write toText() to the savefile `file` (Rust creates the parent dirs first: none here). */
bool Settings::save(const Common::String &file, Common::String *err) const {
	Common::OutSaveFile *out = g_system && g_system->getSavefileManager() ? g_system->getSavefileManager()->openForSaving(file, false) : nullptr;
	if (!out) {
		if (err)
			*err = Common::String::format("%s: cannot open for writing", file.c_str());
		return false;
	}
	const Common::String t = toText();
	out->write(t.c_str(), t.size());
	out->finalize();
	const bool bad = out->err();
	delete out;
	if (bad) {
		if (err)
			*err = Common::String::format("%s: write error", file.c_str());
		return false;
	}
	return true;
}

/** H2100: the host's Preferences kept in the file (the original's registry; written after a Save), None = not yet. */
Opt<Common::Array<Tup2<uint32, int32> > > Settings::hostPrefs() const {
	Common::Array<Tup2<uint32, int32> > p;
	if (!parseHostPrefs(get(HOST_PREFS), p) || p.empty())
		return Opt<Common::Array<Tup2<uint32, int32> > >();
	return Opt<Common::Array<Tup2<uint32, int32> > >(p);
}

/** H2100: keep the session's host Preferences (after a Save wrote them, `Session::prefsSaved`). */
void Settings::setHostPrefs(Slice<Tup2<uint32, int32> > prefs) {
	set(HOST_PREFS, hostPrefsText(prefs));
}

/** The list separator of `std::env::split_paths` / `join_paths`. */
#ifdef WIN32
static const char PATH_LIST_SEP = ';';
#else
static const char PATH_LIST_SEP = ':';
#endif

/** The remembered game data sources (SETTINGS_DATA; empty = none). Rust `std::env::split_paths` (Windows: `"` quotes
 * a part, the quotes are dropped). */
Common::Array<Common::Path> Settings::dataPaths() const {
	Common::Array<Common::Path> out;
	const Common::String &v = get(SETTINGS_DATA);
	Common::String cur;
	bool inQuote = false;
	for (uint i = 0; i <= v.size(); i++) {
		if (i == v.size() || (v[i] == PATH_LIST_SEP && !inQuote)) {
			if (!cur.empty())
				out.push_back(Common::Path(cur, Common::Path::kNativeSeparator));
			cur.clear();
			continue;
		}
#ifdef WIN32
		if (v[i] == '"') {
			inQuote = !inQuote;
			continue;
		}
#endif
		cur += v[i];
	}
	return out;
}

/** Remember the game data sources (SETTINGS_DATA); false when a path cannot be written in a path list (Rust
 * `std::env::join_paths`; its UTF-8 check does not apply: Common::Path is a string). */
bool Settings::setDataPaths(Slice<Common::Path> paths, Common::String *err) {
	Common::String v;
	for (uint i = 0; i < paths.size(); i++) {
		const Common::String p = paths[i].toString(Common::Path::kNativeSeparator);
		if (i > 0)
			v += PATH_LIST_SEP;
#ifdef WIN32
		if (strchr(p.c_str(), '"')) {
			if (err)
				*err = Common::String::format("%s: path segment contains `\"`", SETTINGS_DATA);
			return false;
		}
		if (strchr(p.c_str(), ';')) {
			v += '"';
			v += p;
			v += '"';
			continue;
		}
#else
		if (strchr(p.c_str(), ':')) {
			if (err)
				*err = Common::String::format("%s: path segment contains separator `:`", SETTINGS_DATA);
			return false;
		}
#endif
		v += p;
	}
	return set(SETTINGS_DATA, v, err);
}

/** The captions value to force after New Game / Load: None = the game's own preference. */
Opt<bool> Settings::captions() const {
	const Common::String &c = get("captions");
	if (c == "on")
		return Opt<bool>(true);
	if (c == "off")
		return Opt<bool>(false);
	return Opt<bool>();
}

LongTimers Settings::longTimers() const {
	// Rust `LongTimers::default()` = Wine
	return longTimersParse(get("long_timers")).unwrapOr(kLongTimersWine);
}

/** The subtitle packs of the PCM cache dir (Rust `subs::packs_in(pcmcache::dir().as_deref())`). */
static Common::StringArray cachePacks() {
	const Opt<Common::Path> d = pcmCacheDir();
	return subsPacksIn(d.isSome() ? &*d : nullptr);
}

/** Apply a game-side option to the session (captions, subtitle pack, long timers, overlay); other keys are the
 * host's (None). Returns a log line. */
Opt<Common::String> Settings::applyKey(const Common::String &key, Session &s) const {
	if (key == "captions") {
		const Opt<bool> c = captions();
		const bool on = c.isSome() ? *c : s.r.w.closedCaptioning();
		s.r.setClosedCaptioning(on);
		const char *why = on && s.noSubtitles(cachePacks())
			? " (H2323 / H2375: the German / French movies carry no subtitles of their own, only a few English "
			  "sound-effect captions; English subtitles need an English pack, xf-prep --en-subs, or an English "
			  "copy, --en-data)"
			: "";
		return Opt<Common::String>(Common::String::format("captions %s%s", on ? "on" : "off", why));
	}
	if (key == "subs") {
		Common::String m, e;
		if (loadSubPack(get("subs"), s, m, &e))
			return Opt<Common::String>(m);
		return Opt<Common::String>(Common::String::format("subtitles: %s", e.c_str()));
	}
	// H1755: the game's data set (voices + texts) — the engine hook; Err while only the installed set exists
	if (key == "game_lang") {
		Common::String e;
		if (s.setGameLang(get("game_lang"), &e)) {
			const Common::String &v = get("game_lang");
			const Common::Array<Tup2<Common::String, Common::String> > ls = s.gameLangLabels();
			for (uint i = 0; i < ls.size(); i++)
				if (ls[i].first == v)
					return Opt<Common::String>(Common::String::format("game language %s: %s", v.c_str(), ls[i].second.c_str()));
			return Opt<Common::String>(Common::String::format("game language %s", v.c_str()));
		}
		return Opt<Common::String>(Common::String::format("game language: %s", e.c_str()));
	}
	if (key == "long_timers") {
		s.r.w.rules.setLongTimers(longTimers());
		return Opt<Common::String>(Common::String::format("long timers %s", get("long_timers").c_str()));
	}
	// H2100: the kept host Preferences (the registry) — the session's, and the running core's variables
	if (key == HOST_PREFS) {
		const Opt<Common::Array<Tup2<uint32, int32> > > p = hostPrefs();
		if (p.isNone())
			return Opt<Common::String>();
		s.hostPrefs = *p;
		s.applyHostPrefs();
		return Opt<Common::String>(Common::String::format("host preferences (%u values)", (uint)s.hostPrefs.size()));
	}
	if (key == "overlay") {
		s._overlay = on("overlay");
		return Opt<Common::String>(Common::String::format("overlay %s", get("overlay").c_str()));
	}
	return Opt<Common::String>();
}

/** H2305: a value the session's data cannot take is replaced (not kept in the file): the game language by the
 * session's, the subtitle language by `auto` (unless `keepSubs`: `--subs` asked for it by name). */
void Settings::fit(const Session &s, const Common::StringArray &packs, bool keepSubs) {
	const Common::Array<Tup2<Common::String, Common::StringArray> > ch = settingsChoices(s, packs);
	for (uint i = 0; i < ch.size(); i++) {
		const Common::String &k = ch[i].first;
		const Common::StringArray &ok = ch[i].second;
		if ((k == "subs" && keepSubs) || contains(ok, get(k)))
			continue;
		const Common::String v = k == "game_lang" ? Common::String(gameLangCode(s.gameLang)) : ok[0];
		set(k, v);
	}
}

/** Apply every game-side option (at start; the captions only when forced). */
Common::StringArray Settings::applyGame(Session &s) const {
	Common::StringArray log;
	static const char *const KEYS[] = {"game_lang", "subs", "long_timers", "overlay"};
	for (uint i = 0; i < ARRAYSIZE(KEYS); i++) {
		const Opt<Common::String> l = applyKey(KEYS[i], s);
		if (l.isSome())
			log.push_back(*l);
	}
	if (captions().isSome()) {
		const Opt<Common::String> l = applyKey("captions", s);
		if (l.isSome())
			log.push_back(*l);
	}
	return log;
}

/** Take the session's current state of the hotkey-driven game options (F1 overlay, F3 captions) after a hotkey. */
void Settings::follow(const Session &s) {
	set("overlay", s._overlay ? "on" : "off");
	set("captions", s.r.w.closedCaptioning() ? "on" : "off");
}

/** Load the subtitle pack of `lang` (`off` = none) from the PCM cache dir into the session (H1754: the captions read
 * the pack at every frame, so a switch shows at the next cue, mid-movie too). False when the pack is missing (then none
 * is used). */
bool loadSubPack(const Common::String &lang, Session &s, Common::String &out, Common::String *err) {
	if (lang == "off") {
		s.subPack.reset();
		out = "subtitle pack off";
		return true;
	}
	const Opt<Common::Path> cache = pcmCacheDir();
	if (cache.isNone()) {
		if (err)
			*err = "no cache dir (pass --cache DIR or set XF_CACHE)";
		return false;
	}
	// H956: auto = ru, else en, else none
	Opt<Pack> pack;
	Common::String e;
	if (Pack::pickFor(*cache, lang, s.dataLang, pack, &e)) {
		if (pack.isSome()) {
			const Common::String m = Common::String::format("%s subtitles for %u movies", pack->lang.c_str(), (uint)pack->movies.items.size());
			s.subPack = Common::SharedPtr<Pack>(new Pack(*pack));
			out = m;
			return true;
		}
		s.subPack.reset();
		out = "no subtitle pack";
		return true;
	}
	s.subPack.reset();
	if (err)
		*err = Common::String::format("%s (make it once with xf-prep, see port/README.md)", e.c_str());
	return false;
}

/** The settings file (Rust: `XF_CONFIG`, else the user's config dir + `xf-port/settings.txt`): here a savefile name;
 * none without a savefile manager (no environment variables in engines). */
Opt<Common::String> configPath() {
	if (!g_system || !g_system->getSavefileManager())
		return Opt<Common::String>();
	return Opt<Common::String>(Common::String("xf-port-settings.txt"));
}

// ---- the window's settings screen (drawn by the port over the paused game)

bool menuButtonAt(int32 x, int32 y) {
	const Arr<int32, 4> r = MENU_BUTTON;
	return x >= r[0] && x < r[2] && y >= r[1] && y < r[3];
}

/** Draw the menu screen's "Port settings" button (hovered: brighter). */
void drawMenuButton(Bytes &fb, bool hover) {
	const Arr<int32, 4> r = MENU_BUTTON;
	const Arr<byte, 3> c = hover ? Arr<byte, 3>{150, 200, 230} : Arr<byte, 3>{70, 110, 140};
	rect(fb, r[0], r[1], r[2] - 1, r[3] - 1, c);
	settingsLabel(fb, r[0] + 8, r[1] + 6, "Port settings  F10", c);
}

static const Arr<int32, 4> PANEL = {36, 16, 604, 464};
static const int32 ROW0 = 52;
static const int32 ROW_H = 18;
static const int32 VAL_X = 250;
static const int32 VAL_W = 210;
static const int32 HINT_X = 540;
static const Arr<int32, 4> SET_CLOSE = {520, 24, 596, 44};
/** the scale preview: a crop of the frame, 3× nearest | 3× linear */
static const int32 PREVIEW_Y = 314;
static const uint CROP_W = 80, CROP_H = 48;
static const uint ZOOM = 3;

static const Arr<byte, 3> SET_BG = {10, 16, 20};
static const Arr<byte, 3> SET_LINE = {40, 70, 90};
static const Arr<byte, 3> SET_FG = {200, 215, 220};
static const Arr<byte, 3> SET_DIM = {110, 130, 140};
static const Arr<byte, 3> SET_ACCENT = {120, 200, 240};

bool UiClick::operator==(const UiClick &o) const {
	if (tag != o.tag)
		return false;
	if (tag == kUiClose)
		return true;
	if (!key || !o.key)
		return key == o.key;
	return strcmp(key, o.key) == 0;
}

/** The screen's rows: every window option but the `hidden` ones. */
static Common::Array<SettingsRow> rowsWithout(const Common::StringArray &hidden) {
	Common::Array<SettingsRow> out;
	const Common::Array<const SettingOpt *> opts = settingOptions(false);
	int32 i = 0;
	for (uint k = 0; k < opts.size(); k++) {
		const SettingOpt *o = opts[k];
		if (contains(hidden, Common::String(o->key)))
			continue;
		const int32 y = ROW0 + i * ROW_H;
		SettingsRow r;
		r.opt = o;
		r.row = Arr<int32, 4>{PANEL[0] + 8, y, PANEL[2] - 8, y + ROW_H};
		r.prev = Arr<int32, 4>{VAL_X - 22, y + 1, VAL_X - 4, y + ROW_H - 2};
		r.next = Arr<int32, 4>{VAL_X + VAL_W + 4, y + 1, VAL_X + VAL_W + 22, y + ROW_H - 2};
		r.val = Arr<int32, 4>{VAL_X, y + 1, VAL_X + VAL_W, y + ROW_H - 2};
		out.push_back(r);
		i++;
	}
	return out;
}

static bool inside(const Arr<int32, 4> &r, int32 x, int32 y) {
	return x >= r[0] && x < r[2] && y >= r[1] && y < r[3];
}

// rows() (#[cfg(test)]): test-only, not ported

/** H2305: the values the session's data offers for the options that depend on it. */
Common::Array<Tup2<Common::String, Common::StringArray> > settingsChoices(const Session &s, const Common::StringArray &packs) {
	typedef Tup2<Common::String, Common::StringArray> C;
	Common::Array<C> v;
	v.push_back(C("game_lang", s.gameLangs()));
	v.push_back(C("subs", s.subLangs(packs)));
	// H2323: German data with nothing to show: no "Subtitles" option (the game's own preference stays as it is)
	if (s.noSubtitles(packs)) {
		Common::StringArray g;
		g.push_back("game");
		v.push_back(C("captions", g));
	}
	return v;
}

/** H2380: the labels of the values that depend on the game data (Session::gameLangLabels: "French — EN DVD Edition
 * 2.05 (XFILES1.mdf, Francais)"). */
Common::Array<Tup2<Common::String, Common::Array<Tup2<Common::String, Common::String> > > > settingsChoiceLabels(const Session &s) {
	typedef Tup2<Common::String, Common::Array<Tup2<Common::String, Common::String> > > L;
	Common::Array<L> v;
	v.push_back(L("game_lang", s.gameLangLabels()));
	return v;
}

/** The screen opened over the session `s` (only the choices its data has, settingsChoices()). */
SettingsUi SettingsUi::opened(const Session &s) {
	SettingsUi u;
	u.open = true;
	u.choices = settingsChoices(s, cachePacks());
	u.labels = settingsChoiceLabels(s);
	u.focus = s.mouse;
	return u;
}

/** The label of `key`'s current value: the data's own (settingsChoiceLabels()) when it has one, else the option's. */
Common::String SettingsUi::valueLabel(const Settings &set, const Common::String &key) const {
	const Common::String &v = set.get(key);
	for (uint i = 0; i < labels.size(); i++) {
		if (labels[i].first != key)
			continue;
		const Common::Array<Tup2<Common::String, Common::String> > &l = labels[i].second;
		for (uint k = 0; k < l.size(); k++)
			if (l[k].first == v)
				return l[k].second;
		break;
	}
	return set.label(key);
}

/** The values offered for `key` (None = every value of the option). */
const Common::StringArray *SettingsUi::only(const Common::String &key) const {
	for (uint i = 0; i < choices.size(); i++)
		if (choices[i].first == key)
			return &choices[i].second;
	return nullptr;
}

/** The rows shown: an option with a single offered value is left out. */
Common::Array<SettingsRow> SettingsUi::rows() const {
	Common::StringArray hidden;
	for (uint i = 0; i < choices.size(); i++)
		if (choices[i].second.size() < 2)
			hidden.push_back(choices[i].first);
	return rowsWithout(hidden);
}

/** Something clickable is under (x, y) (the host shows a hand pointer). */
bool SettingsUi::clickable(int32 x, int32 y) const {
	if (inside(SET_CLOSE, x, y))
		return true;
	const Common::Array<SettingsRow> rs = rows();
	for (uint i = 0; i < rs.size(); i++)
		if (inside(rs[i].prev, x, y) || inside(rs[i].next, x, y) || inside(rs[i].val, x, y))
			return true;
	return false;
}

/** The controller's snap targets (front::pad): Close, each row's "<" / value / ">". */
Common::Array<PadTarget> SettingsUi::targets() const {
	Common::Array<PadTarget> v;
	v.push_back(PadTarget::ofRect(SET_CLOSE));
	const Common::Array<SettingsRow> rs = rows();
	for (uint i = 0; i < rs.size(); i++) {
		v.push_back(PadTarget::ofRect(rs[i].prev));
		v.push_back(PadTarget::ofRect(rs[i].val));
		v.push_back(PadTarget::ofRect(rs[i].next));
	}
	return v;
}

/** The volume bar's value at x. */
static uint32 barValue(const Arr<int32, 4> &val, int32 x) {
	int32 w = val[2] - val[0] - 50;
	if (w < 1)
		w = 1;
	return (uint32)clampI((x - val[0]) * 100 / w, 0, 100);
}

/** The pointer moved (a held volume bar follows it). */
Opt<UiClick> SettingsUi::motion(int32 x, int32 y, Settings &set) {
	hover = Opt<Tup2<int32, int32> >(Tup2<int32, int32>(x, y));
	if (drag) {
		const Common::Array<SettingsRow> rs = rows();
		for (uint i = 0; i < rs.size(); i++) {
			if (rs[i].opt->kind.tag != OptKind::kOptKindPercent)
				continue;
			set.set(rs[i].opt->key, Common::String::format("%u", (uint)barValue(rs[i].val, x)));
			return Opt<UiClick>(UiClick::Changed(rs[i].opt->key));
		}
		return Opt<UiClick>();
	}
	return Opt<UiClick>();
}

void SettingsUi::release() {
	drag = false;
}

/** A left click at (x, y): "<" / ">" step the option, a click on the value steps forward (the volume bar takes the
 * point), Close / outside the panel closes. */
Opt<UiClick> SettingsUi::click(int32 x, int32 y, Settings &set) {
	if (inside(SET_CLOSE, x, y) || !inside(PANEL, x, y)) {
		open = false;
		return Opt<UiClick>(UiClick::Close());
	}
	const Common::Array<SettingsRow> rs = rows();
	for (uint i = 0; i < rs.size(); i++) {
		const SettingOpt *o = rs[i].opt;
		int32 dir;
		if (inside(rs[i].prev, x, y)) {
			dir = -1;
		} else if (inside(rs[i].next, x, y)) {
			dir = 1;
		} else if (inside(rs[i].val, x, y)) {
			if (o->kind.tag == OptKind::kOptKindPercent) {
				drag = true;
				set.set(o->key, Common::String::format("%u", (uint)barValue(rs[i].val, x)));
				return Opt<UiClick>(UiClick::Changed(o->key));
			}
			dir = 1;
		} else {
			continue;
		}
		set.stepIn(o->key, dir, only(o->key));
		return Opt<UiClick>(UiClick::Changed(o->key));
	}
	return Opt<UiClick>();
}

/** The crop's top-left: around `at` (a picture point), else the picture's centre. */
static Tup2<uint, uint> cropOrigin(Opt<Tup2<int32, int32> > at) {
	const Tup2<int32, int32> p = at.unwrapOr(Tup2<int32, int32>(SCREEN_W / 2, SCREEN_H / 2));
	const uint cx = (uint)clampI(p.first - (int32)CROP_W / 2, 0, SCREEN_W - (int32)CROP_W);
	const uint cy = (uint)clampI(p.second - (int32)CROP_H / 2, 0, SCREEN_H - (int32)CROP_H);
	return Tup2<uint, uint>(cx, cy);
}

static Bytes cropRgb(Slice<byte> frame, uint x, uint y, uint w, uint h) {
	Bytes out;
	out.reserve(w * h * 3);
	for (uint row = y; row < y + h; row++) {
		const uint o = (row * (uint)SCREEN_W + x) * 3;
		const Slice<byte> part = frame.sub(o, o + w * 3);
		for (uint i = 0; i < part.size(); i++)
			out.push_back(part[i]);
	}
	return out;
}

/** The width of a label in pixels (settingsLabel's font). */
static int32 labelWidth(const Common::String &s) {
	const TextFace *f = arial12();
	if (f)
		return f->width(s);
	return (int32)charCount(s) * 6;
}

/** H2380: `s` fitted into `w` pixels: whole; else without the edition ("French — EN DVD Edition 2.05 (X.mdf)" →
 * "French (X.mdf)"); else cut with an ellipsis. */
static Common::String fitLabel(const Common::String &s, int32 w) {
	if (labelWidth(s) <= w)
		return s;
	static const char *const DASH = " \xe2\x80\x94 ";
	const char *dash = strstr(s.c_str(), DASH);
	const char *paren = strstr(s.c_str(), " (");
	Common::String t;
	if (dash && paren)
		t = Common::String(s.c_str(), dash - s.c_str()) + Common::String(paren);
	else if (dash)
		t = Common::String(s.c_str(), dash - s.c_str());
	else
		t = s;
	// the char boundaries of t (Rust `t.chars().collect::<Vec<char>>()`)
	Common::Array<uint> starts;
	for (uint i = 0; i < t.size(); i++)
		if (((byte)t[i] & 0xc0) != 0x80)
			starts.push_back(i);
	if (labelWidth(t) <= w)
		return t;
	uint len = starts.size();
	while (len > 1) {
		len--;
		const Common::String u = Common::String(t.c_str(), starts[len]) + "\xe2\x80\xa6";
		if (labelWidth(u) <= w)
			return u;
	}
	return t;
}

/** The screen: `frame` (the paused game) dimmed, the panel with every window option, its hotkey hint, and the scale
 * preview (H1752: a crop of `frame` around the pointer's last point, 3× pixelated next to 3× smooth). */
Bytes SettingsUi::draw(Slice<byte> frame, const Settings &set) const {
	Bytes fb;
	fb.resize(frame.size());
	for (uint i = 0; i < frame.size(); i++)
		fb[i] = frame[i] / 4;
	fill(fb, PANEL[0], PANEL[1], PANEL[2], PANEL[3], SET_BG);
	rect(fb, PANEL[0], PANEL[1], PANEL[2] - 1, PANEL[3] - 1, SET_LINE);
	settingsLabel(fb, PANEL[0] + 16, PANEL[1] + 10, "PORT SETTINGS", SET_ACCENT);
	settingsLabel(fb, PANEL[0] + 150, PANEL[1] + 10, "F10 / Esc: close, changes are saved", SET_DIM);
	const bool hc = hover.isSome() && inside(SET_CLOSE, hover->first, hover->second);
	rect(fb, SET_CLOSE[0], SET_CLOSE[1], SET_CLOSE[2] - 1, SET_CLOSE[3] - 1, hc ? SET_ACCENT : SET_LINE);
	settingsLabel(fb, SET_CLOSE[0] + 20, SET_CLOSE[1] + 4, "Close", hc ? SET_ACCENT : SET_FG);
	Opt<Common::String> help;
	const Common::Array<SettingsRow> rs = rows();
	for (uint ri = 0; ri < rs.size(); ri++) {
		const SettingOpt *o = rs[ri].opt;
		const Arr<int32, 4> &row = rs[ri].row;
		const Arr<int32, 4> &val = rs[ri].val;
		const bool hot = hover.isSome() && inside(row, hover->first, hover->second);
		if (hot) {
			fill(fb, row[0], row[1], row[2], row[3], Arr<byte, 3>{18, 30, 38});
			help = Opt<Common::String>(Common::String(o->help));
		}
		settingsLabel(fb, row[0] + 8, row[1] + 3, o->label, hot ? SET_FG : SET_DIM);
		const Arr<int32, 4> arrows[2] = {rs[ri].prev, rs[ri].next};
		const char *const texts[2] = {"<", ">"};
		for (uint k = 0; k < 2; k++) {
			const Arr<int32, 4> &r = arrows[k];
			const bool h = hover.isSome() && inside(r, hover->first, hover->second);
			rect(fb, r[0], r[1], r[2] - 1, r[3] - 1, h ? SET_ACCENT : SET_LINE);
			settingsLabel(fb, r[0] + 5, r[1] + 2, texts[k], h ? SET_ACCENT : SET_FG);
		}
		if (o->kind.tag == OptKind::kOptKindPercent) {
			const int32 v = (int32)set.volume();
			const int32 w = (val[2] - val[0] - 50) * v / 100;
			rect(fb, val[0], val[1] + 4, val[2] - 51, val[3] - 5, SET_LINE);
			fill(fb, val[0] + 1, val[1] + 5, val[0] + 1 + MAX<int32>(w, 0), val[3] - 5, SET_ACCENT);
			settingsLabel(fb, val[2] - 40, row[1] + 3, set.label(o->key), SET_FG);
		} else {
			// H2380: a long label (a game language's edition and source) is shortened in the box; the help line shows
			// it whole while the row is hovered
			const Common::String full = valueLabel(set, o->key);
			const Common::String t = fitLabel(full, val[2] - val[0] - 10);
			if (hot && t != full)
				help = Opt<Common::String>(full);
			settingsLabel(fb, val[0] + 6, row[1] + 3, t, SET_FG);
		}
		if (o->hint[0] != '\0')
			settingsLabel(fb, HINT_X, row[1] + 3, o->hint, SET_DIM);
	}
	const int32 ly = ROW0 + (int32)rs.size() * ROW_H + 6;
	settingsLabel(fb, PANEL[0] + 16, ly, help.isSome() ? *help : Common::String("Hotkeys at the right also work in the game."), SET_DIM);
	// H2060: the original's Alt hotkeys (front::altkeys)
	settingsLabel(fb, PANEL[0] + 16, ly + 14, ALT_HELP, SET_DIM);
	// the scale preview
	const uint cw = CROP_W, ch = CROP_H;
	const uint zw = cw * ZOOM, zh = ch * ZOOM;
	const int32 gap = 24;
	const int32 x0 = (SCREEN_W - (2 * (int32)zw + gap)) / 2;
	settingsLabel(fb, x0, PREVIEW_Y - 18, "pixelated", set.get("scale") == "nearest" ? SET_ACCENT : SET_DIM);
	settingsLabel(fb, x0 + (int32)zw + gap, PREVIEW_Y - 18, "smooth", set.get("scale") != "nearest" ? SET_ACCENT : SET_DIM);
	const Tup2<uint, uint> c = cropOrigin(focus);
	const Bytes crop = cropRgb(frame, c.first, c.second, cw, ch);
	menuPut(fb, x0, PREVIEW_Y, zoomNearest(crop, cw, ch, ZOOM), zw, zh);
	menuPut(fb, x0 + (int32)zw + gap, PREVIEW_Y, zoomLinear(crop, cw, ch, ZOOM), zw, zh);
	rect(fb, x0 - 1, PREVIEW_Y - 1, x0 + (int32)zw, PREVIEW_Y + (int32)zh, SET_LINE);
	rect(fb, x0 + (int32)zw + gap - 1, PREVIEW_Y - 1, x0 + 2 * (int32)zw + gap, PREVIEW_Y + (int32)zh, SET_LINE);
	return fb;
}

/** Enlarge `px` (w×h RGB) `z` times, each pixel a z×z block. */
Bytes zoomNearest(Slice<byte> px, uint w, uint h, uint z) {
	Bytes out;
	out.resize(w * z * h * z * 3);
	for (uint i = 0; i < out.size(); i++)
		out[i] = 0;
	for (uint y = 0; y < h * z; y++) {
		for (uint x = 0; x < w * z; x++) {
			const uint s = ((y / z) * w + x / z) * 3;
			const uint d = (y * w * z + x) * 3;
			out[d] = px[s];
			out[d + 1] = px[s + 1];
			out[d + 2] = px[s + 2];
		}
	}
	return out;
}

/** Enlarge `px` (w×h RGB) `z` times with bilinear filtering (pixel centres, edges clamped — as GL_LINEAR). */
Bytes zoomLinear(Slice<byte> px, uint w, uint h, uint z) {
	Bytes out;
	out.resize(w * z * h * z * 3);
	for (uint i = 0; i < out.size(); i++)
		out[i] = 0;
	auto at = [&](uint x, uint y, uint c) { return (float)px[(y * w + x) * 3 + c]; };
	for (uint y = 0; y < h * z; y++) {
		const float fy = clampF(((float)y + 0.5f) / (float)z - 0.5f, 0.0f, (float)(h - 1));
		const uint y0 = (uint)floorf(fy);
		const float ty = fy - truncf(fy);
		const uint y1 = MIN<uint>(y0 + 1, h - 1);
		for (uint x = 0; x < w * z; x++) {
			const float fx = clampF(((float)x + 0.5f) / (float)z - 0.5f, 0.0f, (float)(w - 1));
			const uint x0 = (uint)floorf(fx);
			const float tx = fx - truncf(fx);
			const uint x1 = MIN<uint>(x0 + 1, w - 1);
			for (uint c = 0; c < 3; c++) {
				const float top = at(x0, y0, c) * (1.0f - tx) + at(x1, y0, c) * tx;
				const float bot = at(x0, y1, c) * (1.0f - tx) + at(x1, y1, c) * tx;
				out[(y * w * z + x) * 3 + c] = f32AsU8(roundf(top * (1.0f - ty) + bot * ty));
			}
		}
	}
	return out;
}

/** Text in Arial 12 (the tiny overlay font when the system has no Arial). */
void settingsLabel(Bytes &fb, int32 x, int32 y, const Common::String &s, Arr<byte, 3> c) {
	const TextFace *f = arial12();
	if (f)
		f->draw(fb, x, y, s, c);
	else
		fontText(fb, x, y + 1, s, c);
}

} // End of namespace XFiles
