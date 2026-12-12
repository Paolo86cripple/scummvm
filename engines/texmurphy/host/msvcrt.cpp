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
#include "common/textconsole.h"

// The functions of MSVCRT.dll that RSX.DLL needs, and OLE32.

namespace TexMurphy {
namespace Host {

#define API(name, args) {#name, args, [](Windows &w) -> uint32
#define CRT(name) {name, -1, [](Windows &w) -> uint32

static uint32 sRandom = 1;

static const Api kCrt[] = {
	CRT("??2@YAPAXI@Z") { return w.allocate(w.arg(0)); }},
	CRT("??3@YAXPAX@Z") {
		w.release(w.arg(0));
		return 0;
	}},
	CRT("malloc") { return w.allocate(w.arg(0)); }},
	CRT("calloc") {
		const uint64 total = (uint64)w.arg(0) * w.arg(1);
		if (total > 0xffffffff)
			return 0;
		const uint32 n = (uint32)total, p = w.allocate(n);
		if (n)
			memset(w.cpu().pointer(p, n), 0, n);
		return p;
	}},
	CRT("free") {
		w.release(w.arg(0));
		return 0;
	}},
	CRT("memmove") {
		const uint32 n = w.arg(2);
		if (n)
			memmove(w.cpu().pointer(w.arg(0), n), w.cpu().pointer(w.arg(1), n), n);
		return w.arg(0);
	}},
	CRT("strncpy") {
		const Common::String s = w.text(w.arg(1));
		for (uint32 i = 0; i < w.arg(2); i++)
			w.cpu().write8(w.arg(0) + i, i < s.size() ? s[i] : 0);
		return w.arg(0);
	}},
	CRT("_stricmp") { return w.text(w.arg(0)).compareToIgnoreCase(w.text(w.arg(1))); }},
	CRT("sprintf") { return formatText(w, w.arg(0), w.arg(1), w.cpu()._r[CPU::kESP] + 12); }},
	CRT("rand") {
		sRandom = sRandom * 214013 + 2531011;
		return sRandom >> 16 & 0x7fff;
	}},

	// The floating point arguments of these are in the registers.
	CRT("_ftol") {
		const int64 v = (int64)w.cpu().fpop();
		w.cpu()._r[CPU::kEDX] = (uint32)((uint64)v >> 32);
		return (uint32)v;
	}},
	CRT("_CIfmod") {
		const double b = w.cpu().fpop(), a = w.cpu().fpop();
		w.cpu().fpush(fmod(a, b));
		return 0;
	}},
	CRT("_CIpow") {
		const double b = w.cpu().fpop(), a = w.cpu().fpop();
		w.cpu().fpush(pow(a, b));
		return 0;
	}},
	CRT("_CIacos") {
		w.cpu().fpush(acos(w.cpu().fpop()));
		return 0;
	}},
	CRT("floor") {
		w.cpu().fpush(floor(READ_LE_FLOAT64(w.cpu().pointer(w.cpu()._r[CPU::kESP] + 4, 8))));
		return 0;
	}},

	CRT("_beginthreadex") {
		const uint32 h = w.newThread(w.arg(2), w.arg(3), w.arg(1), (w.arg(4) & 4) != 0);
		if (w.arg(5))
			w.cpu().write32(w.arg(5), dynamic_cast<Thread *>(w.object(h))->id);
		return h;
	}},
	CRT("_endthreadex") {
		w.exitThread();
		return 0;
	}}
};

// RSX.DLL asks if DirectSound is there, and for the 3D sound of the hardware. There is none
// of that, and it is told to use waveOut.
static const Api kSound[] = {
	{"IDirectSound::QueryInterface", 3, nullptr},
	{"IDirectSound::AddRef", 1, [](Windows &) -> uint32 { return 1; }},
	{"IDirectSound::Release", 1, [](Windows &) -> uint32 { return 0; }},
	{"IDirectSound::CreateSoundBuffer", 4, nullptr},
	{"IDirectSound::GetCaps", 2, [](Windows &w) -> uint32 {
		const uint32 size = w.cpu().read32(w.arg(1));
		memset(w.cpu().pointer(w.arg(1) + 4, size - 4), 0, size - 4);
		return 0;
	}},
	{"IDirectSound::DuplicateSoundBuffer", 3, nullptr},
	{"IDirectSound::SetCooperativeLevel", 3, [](Windows &) -> uint32 { return 0; }},
	{"IDirectSound::Compact", 1, nullptr},
	{"IDirectSound::GetSpeakerConfig", 2, nullptr},
	{"IDirectSound::SetSpeakerConfig", 2, [](Windows &) -> uint32 { return 0; }},
	{"IDirectSound::Initialize", 2, [](Windows &) -> uint32 { return 0; }}
};

/** The only other classes are those of RSX.DLL, if it is there. */
static uint32 createInstance(Windows &w) {
	CPU &c = w.cpu();
	const uint32 clsid = w.arg(0), outer = w.arg(1), iid = w.arg(3), to = w.arg(4), id = c.read32(clsid);
	c.write32(to, 0);
	if (id == 0x47d4d946) {
		c.write32(to, w.newInterface(kSound, API_COUNT(kSound)));
		return 0;
	}
	// The sound of rooms: RSX20, the emitters and the listeners.
	const bool rsx = id == 0xe78f7620 || (id >= 0x4b2ce920 && id <= 0x4b2ce923);
	const uint32 m = rsx ? w.loadLibrary("RSX.DLL") : 0;
	const uint32 get = m ? w.exportAddress(m, "DllGetClassObject") : 0;
	if (!get) {
		debug(1, "class %08x is not there", id);
		return 0x80040154;
	}
	const uint32 block = w.allocate(32);
	c.write32(block, 1); // IClassFactory
	c.write32(block + 4, 0);
	c.write32(block + 8, 0xc0);
	c.write32(block + 12, 0x46000000);
	uint32 result = w.call(get, clsid, block, block + 16, 0, 3);
	if (!result) {
		const uint32 factory = c.read32(block + 16), table = c.read32(factory);
		result = w.call(c.read32(table + 12), factory, outer, iid, to, 4);
		w.call(c.read32(table + 8), factory, 0, 0, 0, 1);
	}
	w.release(block);
	debug(1, "class %08x: %08x", id, result);
	return result;
}

static const Api kOle[] = {
	{"CoInitialize", 1, [](Windows &) -> uint32 { return 0; }},
	{"CoUninitialize", 0, [](Windows &) -> uint32 { return 0; }},
	{"CoCreateInstance", 5, createInstance}
};

void addCrt(Windows &w) {
	w.addLibrary("MSVCRT.dll", kCrt, API_COUNT(kCrt));
	w.addLibrary("ole32.dll", kOle, API_COUNT(kOle));
}

} // End of namespace Host
} // End of namespace TexMurphy
