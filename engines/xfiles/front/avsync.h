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

#ifndef XFILES_FRONT_AVSYNC_H
#define XFILES_FRONT_AVSYNC_H

#include "xfiles/world/types.h"

namespace XFiles {

class Session;
struct Mix;

/**
 * Port of Shiloh `front/avsync.rs`: picture / sound timing of the interactive fronts (port side, no engine code: the
 * original plays its movies through QuickTime, C9). HYPOTHESES H1790–H1795 (RE_NOTES; measured with a probe, not
 * traced against the original — the bottle had no audio driver, E7).
 *
 * The session clock (Session::now, the intro's clock) picks both the video frame and the sound position
 * (Session::audioCues). What reaches the eyes and ears differs by the outputs' latencies: a sample mixed now is heard
 * `L` later (the audio queue of the platform), a frame drawn now is seen about one display refresh later. The fronts
 * therefore delay the picture by the difference (Session::avDelay) — the picture follows the audio clock (what is
 * heard), not the mixer's write head.
 *
 * - WallClock (H1790): wall-clock elapsed time → whole-ms ticks without losing the remainder. The window loop took
 *   `as_millis()` of each iteration and dropped the fraction — ~0.67 ms of a 16.67 ms vsync frame, the game clock ran
 *   ~4 % slow, the sound (played at the device's rate) drifted ahead of the picture and was pulled back 200 ms
 *   (Mix::sync) every ~5 s.
 * - Pump (H1791–H1793): the web sink's queue kept at a fixed depth from the frames the sink reports as consumed (no
 *   wall-clock lead that grows with the audio device's clock drift or the sink's stalls), and the latency estimate that
 *   becomes the picture delay.
 *
 * Renamed: `Report` -> PumpReport, `Step` -> PumpStep (world/h76.h has a Step). Rust `Duration` -> microseconds.
 */

/** HYPOTHESIS H1790: the window loop's clock — whole milliseconds per iteration, the sub-millisecond rest carried to
 * the next one (the game clock = wall time). */
struct WallClock {
	// --- private in Rust ---
	uint64 carryUs;

	WallClock() : carryUs(0) {}
	/** Elapsed wall time (µs; Rust `Duration::as_micros`) since the previous step → ms to tick (`maxMs` clamps a stall,
	 * as the old `dt.min(250)`; the clamped part is dropped, not carried). */
	uint64 step(uint64 elapsedUs, uint64 maxMs);
};

/** Display latency assumed for both fronts: a frame drawn now is on screen at the next refresh (60 Hz). Estimate, not
 * measured (no photodiode); the window and the browser both present on vsync. */
const double DISPLAY_MS = 1000.0 / 60.0;

/** HYPOTHESIS H1794: the window's (SDL) sound latency — a sample mixed in the callback is heard after the buffer that
 * plays meanwhile: on average half a buffer of waiting for the callback (a cue set by the loop is mixed at the next
 * one) plus one buffer (SDL's CoreAudio / WASAPI backends keep two). `samples` = the obtained buffer size in frames. */
double sdlLatencyMs(uint32 samples, uint32 rate);

/** The picture delay for an audio latency `latencyMs` (minus the display's own latency, never negative). */
uint64 pictureDelayMs(double latencyMs);

/** What the sink last said, and how old that is. Rust `avsync::Report`. */
struct PumpReport {
	/** frames taken from the queue so far (dropped ones included) */
	uint64 consumed;
	/** seconds from the report until the first frame not yet taken reaches the graph's output (the AudioWorklet: the
	 * quantum it just took; the ScriptProcessor: its buffer's playback time + the buffer) */
	double leadS;
	/** the sink takes this much at once (the ScriptProcessor's buffer; 0 = continuously, the AudioWorklet's 128-frame
	 * quanta): no frames are taken until it has played that long */
	double blockS;
	/** the AudioContext's own latency, graph output → speaker (baseLatency + outputLatency) */
	double outS;
	/** seconds since the report */
	double ageS;

	PumpReport() : consumed(0), leadS(0.0), blockS(0.0), outS(0.0), ageS(0.0) {}
};

/** What one pump step sends. Rust `avsync::Step`. */
struct PumpStep {
	/** frames of silence first (H1792: the sink ran dry or this is the start — the queue is refilled with silence, so
	 * what is mixed next is heard as late as the estimate says) */
	uint32 silence;
	/** then this many mixed frames */
	uint32 mix;
	/** the latency of the first mixed frame, seconds (mix → heard) */
	double latencyS;

	PumpStep() : silence(0), mix(0), latencyS(0.0) {}
	bool operator==(const PumpStep &o) const { return silence == o.silence && mix == o.mix && latencyS == o.latencyS; }
};

/** HYPOTHESES H1791–H1793: the web front's audio pump (port/web: worker.js → the sink in audio.js, an AudioWorklet or
 * the ScriptProcessor fallback). Each tick the pump tops the sink's queue up to `target` frames and estimates the
 * latency of the frames it mixes, from the sink's last PumpReport. */
struct Pump {
	uint32 rate;
	/** queue depth to keep, frames */
	uint32 target;
	/** frames sent to the sink so far */
	uint64 produced;
	/** smoothed latency (mix → heard), seconds; None before the first estimate */
	Opt<double> latencyS;
	// --- private in Rust ---
	/** the sink ran dry: the next mixing step's latency replaces the estimate (the voices it starts keep it) */
	bool reseed;

	/** Rust `Pump::new`: rate at least 1, reseed on. */
	Pump(uint32 rate_, uint32 target_);
	/** One tick: what to send now (at most a quarter second of mixed frames at once, or the target if it is longer). */
	PumpStep step(const PumpReport &r);
	/** The picture delay (ms) for the current latency estimate. */
	uint64 pictureDelayMs() const;
};

/** HYPOTHESIS H1795: one audio tick of the web front (port/web `xf_pump`, after the frame's `xf_tick`): the pump's
 * step, the voices put where their frames will be heard in step with the picture (a voice off by more than 40 ms is
 * moved — after a stall of the worker; less, its rate is trimmed by up to 0.3 % — the device clock's drift), the
 * picture delay updated. `out` = interleaved stereo int16 to send. */
PumpStep webAudio(Session &s, Mix &mix, Pump &pump, const PumpReport &r, Common::Array<int16> &out);

} // End of namespace XFiles

#endif
