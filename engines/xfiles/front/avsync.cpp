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


#include <math.h>

#include "xfiles/front/avsync.h"
#include "xfiles/front/front.h"
#include "xfiles/front/host.h"

namespace XFiles {

namespace {

/** Rust `f64::max` (NaN-ignoring: a NaN operand gives the other) */
double fmaxRs(double a, double b) {
	if (a != a)
		return b;
	if (b != b)
		return a;
	return a > b ? a : b;
}

/** Rust `f64 as u64` (saturating; NaN and negatives -> 0) */
uint64 f64AsU64(double d) {
	if (!(d > 0.0))
		return 0;
	if (d >= 18446744073709551615.0)
		return ~(uint64)0;
	return (uint64)d;
}

} // End of anonymous namespace

uint64 WallClock::step(uint64 elapsedUs, uint64 maxMs) {
	const uint64 us = carryUs + elapsedUs;
	const uint64 ms = us / 1000;
	if (ms > maxMs) {
		carryUs = 0;
		return maxMs;
	}
	carryUs = us % 1000;
	return ms;
}

double sdlLatencyMs(uint32 samples, uint32 rate) {
	return 1.5 * (double)samples * 1000.0 / (double)MAX<uint32>(rate, 1);
}

uint64 pictureDelayMs(double latencyMs) {
	return f64AsU64(round(fmaxRs(latencyMs - DISPLAY_MS, 0.0)));
}

Pump::Pump(uint32 rate_, uint32 target_) : rate(MAX<uint32>(rate_, 1)), target(target_), produced(0), reseed(true) {
}

PumpStep Pump::step(const PumpReport &r) {
	const double frate = (double)rate;
	// frames the sink took since its report (it plays on while the report travels; a report older than 0.1 s
	// means the sink stands still — a suspended context — and is not extrapolated further)
	const double age = CLIP(r.ageS, 0.0, 0.1);
	const uint64 taken = MIN<uint64>(r.consumed + f64AsU64(fmaxRs(age - r.blockS, 0.0) * frate), produced);
	const uint64 queued = produced - taken;
	// H1792: the sink took all that was sent (it ran dry: a worker stall, a hidden tab; or nothing was sent yet)
	const bool dry = r.consumed >= produced;
	uint32 silence, mix;
	if (dry) {
		silence = target;
		mix = 0;
	} else {
		silence = 0;
		mix = (uint32)MIN<uint64>(satSub64((uint64)target, queued), MAX<uint64>((uint64)rate / 4, (uint64)target));
	}
	// H1793: the first frame mixed now is heard after the queue, the sink's own lead and the context's latency
	const double l = (double)(queued + (uint64)silence) / frate + fmaxRs(r.leadS - age, 0.0) + r.outS;
	if (dry) {
		reseed = true;
		if (latencyS.isNone())
			latencyS = Opt<double>(l);
	} else {
		if (latencyS.isSome() && !reseed && fabs(l - *latencyS) < 0.25)
			latencyS = Opt<double>(*latencyS + 0.1 * (l - *latencyS));
		else
			latencyS = Opt<double>(l);
		reseed = false;
	}
	produced += (uint64)(uint32)(silence + mix);
	PumpStep st;
	st.silence = silence;
	st.mix = mix;
	st.latencyS = l;
	return st;
}

uint64 Pump::pictureDelayMs() const {
	return XFiles::pictureDelayMs(latencyS.unwrapOr(0.0) * 1000.0);
}

PumpStep webAudio(Session &s, Mix &mix, Pump &pump, const PumpReport &r, Common::Array<int16> &out) {
	const PumpStep st = pump.step(r);
	s.avDelay = pump.pictureDelayMs();
	// the first mixed frame is heard `st.latencyS` from now, its picture is seen avDelay + a refresh from now
	const double offset = st.latencyS - ((double)s.avDelay + DISPLAY_MS) / 1000.0;
	// a step of silence only mixes nothing: the voices follow at the next step (else they would start one tick late)
	if (st.mix > 0) {
		const Common::Array<AudioCue> cues = s.audioCues();
		mix.syncTo(cues, offset, 0.04, 0.003);
	}
	out.clear();
	out.resize((uint)st.silence * 2);
	const uint n = out.size();
	for (uint i = 0; i < n; i++)
		out[i] = 0;
	out.resize(n + (uint)st.mix * 2);
	for (uint i = n; i < out.size(); i++)
		out[i] = 0;
	mix.fill(out.data() + n, out.size() - n);
	return st;
}

} // End of namespace XFiles
