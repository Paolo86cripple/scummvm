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


#include "xfiles/front/ai.h"
#include "xfiles/front/cursor.h"
#include "xfiles/front/front.h"
#include "xfiles/front/pda.h"
#include "xfiles/world/ai.h"

namespace XFiles {

namespace {

/** Darken a picture's pixels except the transparent key colour (H63). */
void dimKeepKey(Picture &p) {
	for (uint o = 0; o + 3 <= p.rgb.size(); o += 3) {
		if (p.rgb[o] == KEY[0] && p.rgb[o + 1] == KEY[1] && p.rgb[o + 2] == KEY[2])
			continue;
		for (uint k = 0; k < 3; k++)
			p.rgb[o + k] = pdaDim(p.rgb[o + k]);
	}
}

} // End of anonymous namespace

/** HYPOTHESIS H622 (static, FUN_0043bcb0): while SetAIGlow ≥ 1 the icon plays the 8 entries of XG/56700.pff (0xdd7c's
 * range 0..7) in a loop with the PFF header's durations (as the cursors, H330); otherwise frame 0. */
Opt<Picture> aiFrame(Session &s, uint32 asset) {
	const Opt<Clip> c = s.clip(asset);
	if (!c)
		return Opt<Picture>();
	if (c->ext() != "pff")
		return Opt<Picture>();
	if (!s.pffs.contains(c->file)) {
		Common::SharedPtr<Pff> p(new Pff());
		if (!Pff::open(c->file, *p))
			p.reset();
		s.pffs[c->file] = p;
	}
	const Common::SharedPtr<Pff> pff = s.pffs[c->file];
	if (!pff)
		return Opt<Picture>();
	const uint a = c->start, b = MIN<uint>(MAX(c->end, c->start), pff->len() > 0 ? pff->len() - 1 : 0);
	uint i;
	if (s.r.w.ai.glow && s.r.w.rules.h621AiIcon) {
		const Common::Array<uint32> d = pff->durations();
		Common::Array<uint32> durs;
		for (uint k = a; k <= b; k++)
			durs.push_back(k < d.size() ? d[k] : 0);
		i = a + frameAt(Slice<uint32>(durs), s.now);
	} else {
		i = a;
	}
	Picture p;
	if (!pff->picture(i, p))
		return Opt<Picture>();
	return Opt<Picture>(p);
}

/** Draw the AI icon at (x, y); false = not the AI icon / rule off (the caller draws it). HYPOTHESIS H621: while
 * `World::aiLit` is false the icon is drawn darkened as H620's layer; under a dimming layout (H620) it is drawn plain. */
bool aiDraw(Session &s, Bytes &fb, uint32 owner, int32 x, int32 y) {
	if (owner != AI_ICON || !s.r.w.rules.h621AiIcon)
		return false;
	const Opt<uint32> asset = s.r.w.iconPicture(owner);
	if (!asset)
		return false;
	Opt<Picture> p = aiFrame(s, *asset);
	if (!p)
		return false;
	if (!s.r.w.aiLit() && dimLayout(s).isNone())
		dimKeepKey(*p);
	blit(fb, x, y, *p);
	return true;
}

} // End of namespace XFiles
