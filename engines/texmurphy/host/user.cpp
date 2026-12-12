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

#include "texmurphy/host/windows.h"

#include "common/debug.h"
#include "common/system.h"
#include "common/textconsole.h"

// USER32.

namespace TexMurphy {
namespace Host {

#define API(name, args) {#name, args, [](Windows &w) -> uint32
#define NOTHING(name, args, result) {#name, args, [](Windows &) -> uint32 { return result; }}

enum {
	kWindow = 0x8000,
	kDesktop = 0x8004,
	kFirstCursor = 0x8100
};

uint32 formatText(Windows &w, uint32 to, uint32 formatAddress, uint32 args) {
	const Common::String f = w.text(formatAddress);
	Common::String s;
	for (uint i = 0; i < f.size(); i++) {
		if (f[i] != '%') {
			s += f[i];
			continue;
		}
		Common::String spec = "%";
		for (i++; i < f.size() && (Common::isDigit(f[i]) || f[i] == '-' || f[i] == '#' || f[i] == '.'); i++)
			spec += f[i];
		while (i < f.size() && (f[i] == 'l' || f[i] == 'h'))
			i++;
		const char c = i < f.size() ? f[i] : '%';
		if (c == '%') {
			s += '%';
			continue;
		}
		const uint32 v = w.cpu().read32(args);
		args += 4;
		spec += c;
		switch (c) {
		case 'd':
		case 'i':
		case 'u':
		case 'x':
		case 'X':
		case 'c':
			s += Common::String::format(spec.c_str(), v);
			break;
		case 's':
			s += Common::String::format(spec.c_str(), w.text(v).c_str());
			break;
		default:
			w.unknown("a format of wsprintf");
		}
	}
	w.setText(to, s, s.size() + 1);
	return s.size();
}

/** The characters of the keys of a US keyboard. */
static byte character(Windows &w, byte key) {
	const bool shift = w._keys[16];
	if (w._keys[17])
		return key >= 'A' && key <= 'Z' ? key - 64 : 0;
	if (key >= 'A' && key <= 'Z')
		return shift ? key : key + 32;
	if (key >= '0' && key <= '9')
		return shift ? ")!@#$%^&*("[key - '0'] : key;
	if (key >= 0x60 && key <= 0x69)
		return key - 0x60 + '0';
	switch (key) {
	case 8:
	case 9:
	case 13:
	case 27:
	case 32:
		return key;
	case 106:
		return '*';
	case 107:
		return '+';
	case 109:
		return '-';
	case 110:
		return '.';
	case 111:
		return '/';
	case 186:
		return shift ? ':' : ';';
	case 187:
		return shift ? '+' : '=';
	case 188:
		return shift ? '<' : ',';
	case 189:
		return shift ? '_' : '-';
	case 190:
		return shift ? '>' : '.';
	case 191:
		return shift ? '?' : '/';
	case 192:
		return shift ? '~' : '`';
	case 219:
		return shift ? '{' : '[';
	case 220:
		return shift ? '|' : '\\';
	case 221:
		return shift ? '}' : ']';
	case 222:
		return shift ? '"' : '\'';
	default:
		return 0;
	}
}

static uint32 dispatch(Windows &w, uint32 m) {
	CPU &c = w.cpu();
	const uint32 message = c.read32(m + 4), l = c.read32(m + 12);
	if (message == 0x113 && l)
		return w.call(l, c.read32(m), message, c.read32(m + 8), w.now());
	return w.sendMessage(c.read32(m), message, c.read32(m + 8), l);
}

static const Api kUser[] = {
	// Windows.
	API(RegisterClassA, 1) {
		w._windowProc = w.cpu().read32(w.arg(0) + 4);
		return 0xc001;
	}},
	API(CreateWindowExA, 12) {
		if (w._window)
			w.unknown("a second window");
		w._window = kWindow;
		const uint32 cs = w.allocate(64);
		w.cpu().write32(cs, w.arg(11));
		w.sendMessage(kWindow, 0x81, 0, cs);
		w.sendMessage(kWindow, 1, 0, cs);
		w.release(cs);
		w.postMessage(kWindow, 0x1c, 1, 0);
		return kWindow;
	}},
	API(DestroyWindow, 1) {
		if (w._window) {
			w._window = 0;
			w.sendMessage(kWindow, 2, 0, 0);
		}
		return 1;
	}},
	API(DefWindowProcA, 4) {
		if (w.arg(1) == 0x81)
			return 1;
		if (w.arg(1) == 0x10 && w._window) {
			w._window = 0;
			w.sendMessage(kWindow, 2, 0, 0);
		}
		return 0;
	}},
	NOTHING(ShowWindow, 2, 0),
	NOTHING(UpdateWindow, 1, 1),
	NOTHING(SetWindowPos, 7, 1),
	NOTHING(BringWindowToTop, 1, 1),
	NOTHING(RedrawWindow, 4, 1),
	API(SetFocus, 1) { return w.arg(0); }},
	API(IsWindow, 1) { return w.arg(0) == kWindow && w._window; }},
	API(IsWindowVisible, 1) { return w.arg(0) == kWindow && w._window; }},
	NOTHING(FindWindowA, 2, 0),
	NOTHING(GetDesktopWindow, 0, kDesktop),
	API(GetWindowRect, 2) {
		w.cpu().write32(w.arg(1), 0);
		w.cpu().write32(w.arg(1) + 4, 0);
		w.cpu().write32(w.arg(1) + 8, w._screenW);
		w.cpu().write32(w.arg(1) + 12, w._screenH);
		return 1;
	}},
	API(BeginPaint, 2) {
		memset(w.cpu().pointer(w.arg(1), 64), 0, 64);
		return 0x8200;
	}},
	NOTHING(EndPaint, 2, 1),
	API(GetSystemMetrics, 1) {
		switch (w.arg(0)) {
		case 0:
		case 16:
			return w._screenW;
		case 1:
		case 17:
			return w._screenH;
		case 19:
			return 1; // a mouse
		case 23:
			return 0; // swapped buttons
		case 43:
			return 3; // buttons
		default:
			w.unknown(Common::String::format("GetSystemMetrics %d", w.arg(0)).c_str());
			return 0;
		}
	}},
	API(MessageBoxA, 4) {
		const Common::String t = w.text(w.arg(1));
		w.unknown(Common::String::format("message: %s", t.c_str()).c_str());
		return 1;
	}},

	// Messages.
	API(PeekMessageA, 5) {
		// Not in Flip itself: there the cursor is not drawn yet.
		if (w._flipped)
			w.waitForRefresh();
		w.idle();
		return w.takeMessage(w.arg(0), w.arg(1), w.arg(2), w.arg(3), (w.arg(4) & 1) != 0);
	}},
	API(GetMessageA, 4) {
		while (!w.takeMessage(w.arg(0), w.arg(1), w.arg(2), w.arg(3), true))
			if (!w.block() || w.cpu().hasQuit())
				return 0;
		return w.cpu().read32(w.arg(0) + 4) != 0x12;
	}},
	API(TranslateMessage, 1) {
		CPU &c = w.cpu();
		const uint32 m = w.arg(0), message = c.read32(m + 4);
		if (message != 0x100 && message != 0x104)
			return 0;
		const byte ch = character(w, c.read32(m + 8));
		if (ch)
			w.postMessageFirst(c.read32(m), message + 2, ch, c.read32(m + 12));
		return 1;
	}},
	API(DispatchMessageA, 1) { return dispatch(w, w.arg(0)); }},
	API(PostMessageA, 4) {
		w.postMessage(w.arg(0), w.arg(1), w.arg(2), w.arg(3));
		return 1;
	}},
	API(SendMessageA, 4) { return w.sendMessage(w.arg(0), w.arg(1), w.arg(2), w.arg(3)); }},
	API(PostQuitMessage, 1) {
		w.postMessage(0, 0x12, w.arg(0), 0);
		return 0;
	}},
	API(SetTimer, 4) {
		const uint32 id = w.arg(1) ? w.arg(1) : 0x7000;
		w.setTimer(w.arg(0), id, w.arg(2), w.arg(3));
		return id;
	}},
	API(KillTimer, 2) { return w.killTimer(w.arg(0), w.arg(1)); }},

	// Keyboard and mouse.
	API(GetAsyncKeyState, 1) {
		w.poll();
		const byte k = w.arg(0);
		const uint32 r = (w._keys[k] ? 0x8000 : 0) | (w._pressed[k] ? 1 : 0);
		w._pressed[k] = false;
		return r;
	}},
	API(GetKeyboardState, 1) {
		for (int i = 0; i < 256; i++)
			w.cpu().write8(w.arg(0) + i, w._keys[i] ? 0x80 : 0);
		return 1;
	}},
	API(SetKeyboardState, 1) {
		for (int i = 0; i < 256; i++)
			w._keys[i] = (w.cpu().read8(w.arg(0) + i) & 0x80) != 0;
		return 1;
	}},
	API(GetCursorPos, 1) {
		w.poll();
		w.cpu().write32(w.arg(0), (uint32)(int32)w._mouse.x);
		w.cpu().write32(w.arg(0) + 4, (uint32)(int32)w._mouse.y);
		return 1;
	}},
	API(SetCursorPos, 2) {
		w._mouse.x = (int16)w.arg(0);
		w._mouse.y = (int16)w.arg(1);
		w._system->warpMouse(w._mouse.x, w._mouse.y);
		return 1;
	}},
	API(LoadCursorA, 2) { return kFirstCursor + (w.arg(1) & 0xff) * 4; }},
	API(LoadIconA, 2) { return 0x8180; }},
	API(GetCursor, 0) { return w._cursor; }},
	API(SetCursor, 1) {
		const uint32 old = w._cursor;
		w._cursor = w.arg(0);
		return old;
	}},
	API(ShowCursor, 1) { return w._cursorCount += w.arg(0) ? 1 : -1; }},
	NOTHING(ClipCursor, 1, 1),
	NOTHING(GetSysColor, 1, 0xc0c0c0),

	// Text.
	API(LoadStringA, 4) {
		const Common::String s = w.resourceString(w.arg(0), w.arg(1));
		w.setText(w.arg(2), s, w.arg(3));
		return MIN<uint32>(s.size(), w.arg(3) - 1);
	}},
	API(wsprintfA, -1) { return formatText(w, w.arg(0), w.arg(1), w.cpu()._r[CPU::kESP] + 12); }},
	API(wvsprintfA, 3) { return formatText(w, w.arg(0), w.arg(1), w.arg(2)); }},
	API(CharUpperBuffA, 2) {
		for (uint32 i = 0; i < w.arg(1); i++)
			w.cpu().write8(w.arg(0) + i, toupper(w.cpu().read8(w.arg(0) + i)));
		return w.arg(1);
	}}
};

// The only drawing is that of DirectDraw.
static const Api kGdi[] = {
	API(GetStockObject, 1) { return 0x8300 + w.arg(0) * 4; }}
};

void addUser(Windows &w) {
	w.addLibrary("GDI32.dll", kGdi, API_COUNT(kGdi));
	w.addLibrary("USER32.dll", kUser, API_COUNT(kUser));
}

} // End of namespace Host
} // End of namespace TexMurphy
