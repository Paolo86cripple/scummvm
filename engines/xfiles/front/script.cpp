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


#include "common/ustr.h"

#include "xfiles/front/script.h"
#include "xfiles/front/front.h"
#include "xfiles/front/host.h"

namespace XFiles {

namespace {

/** Rust `char::is_whitespace` (the Unicode White_Space property). */
bool isWs(uint32 c) {
	return (c >= 0x09 && c <= 0x0d) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) ||
	       c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x3000;
}

/** Rust `str::trim` */
Common::String trimRs(const Common::String &s) {
	const Common::U32String u(s);
	uint a = 0, b = u.size();
	while (a < b && isWs(u[a]))
		a++;
	while (b > a && isWs(u[b - 1]))
		b--;
	if (a == 0 && b == u.size())
		return s;
	return Common::U32String(u.c_str() + a, b - a).encode();
}

/** Rust `str::split_once(c)` */
bool splitOnce(const Common::String &s, char c, Common::String &a, Common::String &b) {
	for (uint i = 0; i < s.size(); i++)
		if (s[i] == c) {
			a = Common::String(s.c_str(), i);
			b = Common::String(s.c_str() + i + 1);
			return true;
		}
	return false;
}

/** Rust `str::split(c)` (every piece, empty ones included) */
Common::StringArray splitAll(const Common::String &s, char c) {
	Common::StringArray out;
	uint start = 0;
	for (uint i = 0; i <= s.size(); i++)
		if (i == s.size() || s[i] == c) {
			out.push_back(Common::String(s.c_str() + start, i - start));
			start = i + 1;
		}
	return out;
}

/** Rust `u32::from_str_radix(s, radix)` / `s.parse::<u32>()` (an optional '+', then at least one digit) */
Opt<uint32> parseU32(const Common::String &s, uint32 radix) {
	uint i = 0;
	if (s.size() > 0 && s[0] == '+')
		i = 1;
	if (i >= s.size())
		return Opt<uint32>();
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
			return Opt<uint32>();
		if (d >= radix)
			return Opt<uint32>();
		v = v * radix + d;
		if (v > 0xffffffffULL)
			return Opt<uint32>();
	}
	return Opt<uint32>((uint32)v);
}

/** Rust `s.parse::<i32>()` (an optional '+' / '-', then at least one decimal digit) */
Opt<int32> parseI32(const Common::String &s) {
	uint i = 0;
	bool neg = false;
	if (s.size() > 0 && (s[0] == '+' || s[0] == '-')) {
		neg = s[0] == '-';
		i = 1;
	}
	if (i >= s.size())
		return Opt<int32>();
	int64 v = 0;
	for (; i < s.size(); i++) {
		if (s[i] < '0' || s[i] > '9')
			return Opt<int32>();
		v = v * 10 + (s[i] - '0');
		if (v > 0x80000000LL)
			return Opt<int32>();
	}
	if (neg)
		v = -v;
	if (v > 0x7fffffffLL)
		return Opt<int32>();
	return Opt<int32>((int32)v);
}

/** Rust `s.trim_start_matches("0x")` (every leading "0x") */
Common::String trimStart0x(const Common::String &s) {
	uint i = 0;
	while (i + 2 <= s.size() && s[i] == '0' && s[i + 1] == 'x')
		i += 2;
	return Common::String(s.c_str() + i);
}

Opt<Tup2<int32, int32> > pt(const Common::String &s) {
	Common::String xs, ys;
	if (!splitOnce(s, ',', xs, ys))
		return Opt<Tup2<int32, int32> >();
	Opt<int32> x = parseI32(trimRs(xs));
	if (x.isNone())
		return Opt<Tup2<int32, int32> >();
	Opt<int32> y = parseI32(trimRs(ys));
	if (y.isNone())
		return Opt<Tup2<int32, int32> >();
	return Opt<Tup2<int32, int32> >(Tup2<int32, int32>(*x, *y));
}

Opt<uint32> num(const Common::String &s) {
	if (s.hasPrefix("0x"))
		return parseU32(Common::String(s.c_str() + 2), 16);
	return parseU32(s, 10);
}

} // End of anonymous namespace

bool scriptParse(const Common::String &steps, Common::Array<ScriptInput> &out, Common::String *err) {
	out.clear();
	const Common::StringArray parts = splitAll(steps, ';');
	for (uint pi = 0; pi < parts.size(); pi++) {
		const Common::String x = trimRs(parts[pi]);
		if (x.empty())
			continue;
		Common::String k, v;
		if (!splitOnce(x, ':', k, v)) {
			if (err)
				*err = Common::String::format("step %s: KIND:VALUE expected", x.c_str());
			return false;
		}
		const Common::String bad = Common::String::format("step %s: bad value", x.c_str());
		if (k == "p" || k == "x" || k == "m" || k == "r") {
			Opt<Tup2<int32, int32> > p = pt(v);
			if (p.isNone()) {
				if (err)
					*err = bad;
				return false;
			}
			if (k == "m")
				out.push_back(ScriptInput::Move(p->first, p->second));
			else if (k == "r")
				out.push_back(ScriptInput::Right(p->first, p->second));
			else
				out.push_back(ScriptInput::Click(p->first, p->second));
		} else if (k == "h") {
			const Common::StringArray it = splitAll(v, ',');
			// the three pieces (trimmed), as the iterator gives them
			const Opt<int32> hx = it.size() > 0 ? parseI32(trimRs(it[0])) : Opt<int32>();
			const Opt<int32> hy = it.size() > 1 ? parseI32(trimRs(it[1])) : Opt<int32>();
			if (hx.isNone() || hy.isNone() || it.size() < 3) {
				if (err)
					*err = bad;
				return false;
			}
			const Opt<uint32> o = parseU32(trimStart0x(trimRs(it[2])), 16);
			if (o.isNone()) {
				if (err)
					*err = bad;
				return false;
			}
			out.push_back(ScriptInput::Hand(*hx, *hy, *o));
		} else if (k == "o") {
			const Opt<uint32> o = parseU32(trimStart0x(v), 16);
			if (o.isNone()) {
				if (err)
					*err = bad;
				return false;
			}
			out.push_back(ScriptInput::Owner(*o));
		} else if (k == "k") {
			const Opt<uint32> n = num(v);
			if (n.isNone()) {
				if (err)
					*err = bad;
				return false;
			}
			out.push_back(ScriptInput::Key(*n));
		} else if (k == "t") {
			out.push_back(ScriptInput::Type(v));
		} else if (k == "a" || k == "A") {
			const Opt<uint32> c = vk(trimRs(v));
			if (c.isNone() || *c < 0x30 || *c > 0x5a) {
				if (err)
					*err = bad;
				return false;
			}
			out.push_back(ScriptInput::Alt(*c, k == "A"));
		} else {
			if (err)
				*err = Common::String::format("step %s: unknown kind %s", x.c_str(), k.c_str());
			return false;
		}
	}
	return true;
}

void scriptApply(Session &s, const ScriptInput &i) {
	switch (i.tag) {
	case ScriptInput::kInputClick:
		s.hoverAt(i.x, i.y);
		s.clickAt(i.x, i.y);
		break;
	case ScriptInput::kInputMove:
		s.hoverAt(i.x, i.y);
		break;
	case ScriptInput::kInputRight:
		s.mouse = Opt<Tup2<int32, int32> >(Tup2<int32, int32>(i.x, i.y));
		s.r.rightClick(i.x, i.y);
		break;
	case ScriptInput::kInputOwner:
		s.r.click(i.owner);
		break;
	case ScriptInput::kInputHand:
		s.mouse = Opt<Tup2<int32, int32> >(Tup2<int32, int32>(i.x, i.y));
		s.r.hover(Opt<uint32>(i.owner));
		s.r.click(i.owner);
		break;
	case ScriptInput::kInputKey: {
		// the window's key path (Esc → the menu, H169 / H404)
		const Common::String l = hostKey(s, i.vk);
		s.log.push_back(l);
		break;
	}
	case ScriptInput::kInputAlt: {
		const Common::String l = hostAlt(s, i.vk, i.shift).describe();
		s.log.push_back(l);
		break;
	}
	case ScriptInput::kInputType: {
		const Common::U32String t(i.text);
		for (uint ci = 0; ci < t.size(); ci++) {
			// VkKeyScanA as the bot (xfcap.c): '-' / '.' / ',' are VK_OEM_MINUS / PERIOD / COMMA, then their WM_CHAR
			// (H867: two key events)
			const Common::Array<uint32> ks = keyEventsOfChar((uint32)t[ci]);
			for (uint k = 0; k < ks.size(); k++)
				s.r.keyPress(ks[k]);
			settleTimers(s, 100, 900000);
		}
		break;
	}
	default:
		break;
	}
}

} // End of namespace XFiles
