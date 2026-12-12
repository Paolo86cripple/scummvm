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

// Port of Shiloh `world/saving.rs`: the state of a running game as a save (`SaveState`, save.h).
//
// HYPOTHESIS H405 (static readers of H65 / H66 / H67 / H126 / H178 / H186 / H262 read backwards, checked only by the
// port's own round trip, not against a save the original wrote at a known state): a save holds
// - every VCEnabled flag and VCVariable value of the session (the world's tables; an unknown (tainted) variable keeps
//   the base file's value),
// - VCGameState Node / Location / ViewPoint / View = the current ones (the saves of the original hold the View of the
//   last transition: post-hoc 33 / 33 bot end saves `data/bot/fo-0NN-end.x` vs the last `transition_new` of `fo-0NN`),
// - la0 = the VCInventory objects alive, activation order (all saves: 0x442b, 0x442f first = creation order),
// - l64 = the looping players (type 7, H100) [AssetRef, 1, position ms] (all saves: flag 1; 0x76bf FO.amv, 0xcc41,
//   0x16daa),
// - l154 = the running timers [id, remaining ms, periodic] (fo-054-end.x [5, 2000, 1], fo-2b3-user.x [0, 0x733b, 0]),
// - f1a4 = the CharView of the shown dialogue box (fo-028-end.x 0x590c, fo-056-end.x 0x55e9),
// - the asked Conversations (0x56), PDA notes (0x58), e-mail inbox / read / pending (0x5a..0x5c).
// ldc / l118 (EvidenceIcons) are empty in every save of the original and not tracked: kept from the base.

#include "xfiles/world/run.h"
#include "xfiles/save.h"

namespace XFiles {

/** The world's part of a save over `base` (fields not tracked keep the base's values). */
SaveState World::saveState(const SaveState &base) const {
	SaveState st = base;
	Common::Array<Tup2<uint64, byte> > en;
	for (Common::HashMap<uint64, byte, Hash64>::const_iterator it = enabled.begin(); it != enabled.end(); ++it)
		en.push_back(tup(it->_key, it->_value));
	// keys (cls, id) are unique: sorting the pairs = sorting by key (key2 packs cls high, id low)
	stableSort(en, [](const Tup2<uint64, byte> &a, const Tup2<uint64, byte> &b) { return a.first < b.first; });
	st.enabled.clear();
	for (uint i = 0; i < en.size(); i++)
		st.enabled.push_back(SaveEnabled((uint32)(en[i].first >> 32), (uint32)en[i].first, en[i].second));
	Common::HashMap<uint32, Tup2<int32, byte> > keep;
	for (uint i = 0; i < base.vars.size(); i++)
		keep[base.vars[i].id] = tup(base.vars[i].value, base.vars[i].type);
	Common::Array<Tup3<uint32, Opt<int32>, byte> > sv = vars.stored();
	st.vars.clear();
	for (uint i = 0; i < sv.size(); i++) {
		uint32 id = sv[i].first;
		if (sv[i].second.isSome()) {
			st.vars.push_back(SaveVar(id, *sv[i].second, sv[i].third));
		} else {
			Common::HashMap<uint32, Tup2<int32, byte> >::const_iterator k = keep.find(id);
			if (k != keep.end())
				st.vars.push_back(SaveVar(id, k->_value.first, k->_value.second));
		}
	}
	// H650 / H475: a string variable whose text the session changed (SetLanguage) is saved with that text (the writer
	// gives it a new VCString objId); the others keep the base's
	if (rules.h650StringCompare) {
		Common::Array<Tup2<uint32, Common::Array<byte> > > ct = vars.changedTexts();
		for (uint i = 0; i < ct.size(); i++) {
			uint32 var = ct[i].first;
			Bytes t = ct[i].second;
			t.push_back(0);
			bool found = false;
			for (uint j = 0; j < st.strings.size(); j++)
				if (st.strings[j].var == var) {
					st.strings[j].text = t;
					found = true;
					break;
				}
			if (!found)
				st.strings.push_back(SaveString(var, t));
		}
	}
	if (node && location && viewpoint && view) {
		st.start[0] = *node;
		st.start[1] = *location;
		st.start[2] = *viewpoint;
		st.start[3] = *view;
	}
	st.charView = dbox ? dbox->first : 0;
	if (rules.h1586SaveViewLayout) {
		// H1586: the VCGameState's f1a8 = the shown layout set as View (the Load's H732 shows it again): fo-060-end.x
		// 0x14968 (SetIFLAsView in fo-060), 0 in every other save; the latest one if several
		uint32 f = 0;
		for (uint i = layoutsAsView.size(); i > 0; i--) {
			uint32 l = layoutsAsView[i - 1];
			bool shown = false;
			for (uint j = 0; j < _layouts.size(); j++)
				if (_layouts[j].first == l) {
					shown = true;
					break;
				}
			if (shown) {
				f = l;
				break;
			}
		}
		st.extra.f1a8 = f;
	}
	if (rules.h205EvidenceIconType3 && rules.h702EvidenceSave) {
		// H702 (port fix; layout of ldc / l118 as read by the Load, H66 / H205): the built EvidenceIcons — non-kit
		// [id, state 1] in ldc, kit ids in l118 — instead of the base save's lists (a port save made after collecting
		// evidence lost them and the Crime Lab showed no evidence icon after its Load)
		const Common::Array<IconObj> &objs = iconObjects();
		st.evidence.clear();
		st.kit.clear();
		for (uint i = 0; i < objs.size(); i++) {
			const IconObj &o = objs[i];
			if (o.cls == Cls::EVIDENCE_ICON && !o.kit) {
				U32Row<2> r;
				r[0] = o.id;
				r[1] = (uint32)iconState(o.id);
				st.evidence.push_back(r);
			}
		}
		for (uint i = 0; i < objs.size(); i++) {
			const IconObj &o = objs[i];
			if (o.cls == Cls::EVIDENCE_ICON && o.kit)
				st.kit.push_back(o.id);
		}
	}
	if (rules.h1603FlightSaved && dev.flightKnown) {
		for (uint i = 0; i < 3; i++)
			st.extra.b190[i] = dev.flight[i]; // H1603: the three flight globals
	}
	if (rules.h262DboxRows)
		st.convHistory = convHistory;
	if (rules.h178PdaNotes)
		st.notes = px.notes;
	if (rules.h621AiIcon) {
		// H621: VCGameState f54 = the AI action list, f58 = its trigger
		st.extra.f4c[2] = ai.list;
		st.extra.f4c[3] = ai.trigger;
	}
	if (rules.h793PhotoAlbum) {
		// H982: the session's photos (H793: picture, downloaded) as VCPhoto records — the base's record of the same
		// picture reused in order (its thumbnail and undecoded fields kept), else the original's record layout without
		// a thumbnail (Photo::make)
		Common::Array<Photo> left = base.photos;
		st.photos.clear();
		for (uint i = 0; i < pc.photos.size(); i++) {
			uint32 pic = pc.photos[i].first;
			bool down = pc.photos[i].second;
			// C306: a shot's record matches the base's only with the same f68 / rect (its thumbnail is that frame)
			Opt<Tup2<uint32, Arr<int16, 4> > > frame;
			if (i < pc.photoFrames.size())
				frame = pc.photoFrames[i];
			int at = -1;
			for (uint j = 0; j < left.size(); j++) {
				const Photo &b = left[j];
				bool same = b.picture() == pic;
				if (same && frame.isSome()) {
					int16 r[4];
					b.rect(r);
					same = b.f68() == frame->first && r[0] == frame->second[0] && r[1] == frame->second[1] &&
					       r[2] == frame->second[2] && r[3] == frame->second[3];
				}
				if (same) {
					at = (int)j;
					break;
				}
			}
			Photo ph;
			if (at >= 0) {
				ph = left[(uint)at];
				left.remove_at((uint)at);
			} else {
				ph = Photo::make(pic, down);
				if (frame)
					ph.setFrame(frame->first, frame->second.v);
			}
			ph.setDownloaded(down);
			st.photos.push_back(ph);
		}
	}
	if (rules.h186Email) {
		st.inbox = px.inbox;
		st.read = px.read;
		st.pending = px.pending;
	}
	return st;
}

/** The runner's part of a save over `base`: the world's, the inventory objects and the timers (H405). The looping
 * players' positions are the front-end's (`Session::save_state`); here they get position 0. */
SaveState Runner::saveState(const SaveState &base) const {
	SaveState st = w.saveState(base);
	st.inventories.clear();
	for (uint i = 0; i < active.size(); i++)
		if (w.h->has(Cls::INVENTORY, active[i]))
			st.inventories.push_back(active[i]);
	st.timers.clear();
	for (uint i = 0; i < timers.size(); i++) {
		const Timer &t = timers[i];
		// H890: a paused timer keeps its delay; H1581: a running periodic one is saved with its period
		uint64 left;
		if (t.paused)
			left = *t.paused;
		else if (t.period && w.rules.h1581SaveTimerPeriod)
			left = *t.period;
		else
			left = satSub64(t.due, now);
		U32Row<3> r;
		r[0] = (uint32)t.id;
		r[1] = (uint32)MIN<uint64>(left, (uint64)0xffffffffu);
		r[2] = (uint32)t.period.isSome();
		st.timers.push_back(r);
	}
	// H1600: the flag is the player's looping flag — 1 for a looping (mode 2 / restored flag-1) player only
	Common::Array<uint32> ps = savePlayers();
	st.players.clear();
	for (uint i = 0; i < ps.size(); i++) {
		uint32 a = ps[i];
		U32Row<3> r;
		r[0] = a;
		r[1] = (uint32)(!w.rules.h1600SavePlayerFlag || w.playerLoops(a));
		r[2] = 0;
		st.players.push_back(r);
	}
	return st;
}

/** H405: the players a save keeps — active AssetRefs with a looping player (H100), activation order. */
Common::Array<uint32> Runner::savePlayers() const {
	Common::Array<uint32> r;
	for (uint i = 0; i < active.size(); i++)
		if (w.playerSaved(active[i]))
			r.push_back(active[i]);
	return r;
}

} // End of namespace XFiles
