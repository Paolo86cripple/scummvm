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

#ifndef XFILES_UTIL_H
#define XFILES_UTIL_H

#include "common/array.h"
#include "common/hashmap.h"
#include "common/str.h"
#include "common/scummsys.h"

namespace XFiles {

/**
 * Minimal stand-in for Rust's Option<T> (C++11, no std::optional in ScummVM).
 * T must be default-constructible and copyable.
 */
template<class T>
struct Opt {
	bool has;
	T val;
	Opt() : has(false), val() {}
	Opt(const T &v) : has(true), val(v) {} // implicit, like Some(v)
	static Opt none() { return Opt(); }
	bool isSome() const { return has; }
	bool isNone() const { return !has; }
	explicit operator bool() const { return has; }
	const T &operator*() const { return val; }
	T &operator*() { return val; }
	const T *operator->() const { return &val; }
	T *operator->() { return &val; }
	T unwrapOr(const T &d) const { return has ? val : d; }
	bool operator==(const Opt &o) const { return has == o.has && (!has || val == o.val); }
	bool operator!=(const Opt &o) const { return !(*this == o); }
	void reset() { has = false; val = T(); }
	/** Rust's Option::take(). */
	Opt take() { Opt r = *this; reset(); return r; }
};

/** Stable sort (Rust's sort / sort_by / sort_by_key are stable; Common::sort is not). Merge sort. */
template<class T, class Less>
void stableSort(Common::Array<T> &a, Less less) {
	const uint n = a.size();
	if (n < 2)
		return;
	Common::Array<T> tmp;
	tmp.resize(n);
	for (uint width = 1; width < n; width *= 2) {
		for (uint lo = 0; lo < n; lo += 2 * width) {
			uint mid = MIN(lo + width, n), hi = MIN(lo + 2 * width, n);
			uint i = lo, j = mid, k = lo;
			while (i < mid && j < hi) {
				if (less(a[j], a[i]))
					tmp[k++] = a[j++];
				else
					tmp[k++] = a[i++];
			}
			while (i < mid)
				tmp[k++] = a[i++];
			while (j < hi)
				tmp[k++] = a[j++];
		}
		for (uint i = 0; i < n; i++)
			a[i] = tmp[i];
	}
}

template<class T>
void stableSort(Common::Array<T> &a) {
	stableSort(a, [](const T &x, const T &y) { return x < y; });
}

/** Rust's dedup(): remove consecutive equal elements. */
template<class T>
void dedup(Common::Array<T> &a) {
	if (a.size() < 2)
		return;
	uint w = 1;
	for (uint r = 1; r < a.size(); r++)
		if (!(a[r] == a[w - 1]))
			a[w++] = a[r];
	a.resize(w);
}

template<class T>
bool contains(const Common::Array<T> &a, const T &v) {
	for (uint i = 0; i < a.size(); i++)
		if (a[i] == v)
			return true;
	return false;
}

/** Index of the first element equal to v, or -1. */
template<class T>
int indexOf(const Common::Array<T> &a, const T &v) {
	for (uint i = 0; i < a.size(); i++)
		if (a[i] == v)
			return (int)i;
	return -1;
}

/** Rust's retain(): keep the elements for which keep(x) is true, in order. */
template<class T, class F>
void retain(Common::Array<T> &a, F keep) {
	uint w = 0;
	for (uint r = 0; r < a.size(); r++)
		if (keep(a[r])) {
			if (w != r)
				a[w] = a[r];
			w++;
		}
	a.resize(w);
}

/** Binary search on a sorted array by key. Returns index or -1. */
template<class T, class K, class KeyFn>
int binarySearchBy(const Common::Array<T> &a, const K &key, KeyFn keyOf) {
	int lo = 0, hi = (int)a.size() - 1;
	while (lo <= hi) {
		int mid = lo + (hi - lo) / 2;
		const K k = keyOf(a[mid]);
		if (k == key)
			return mid;
		if (k < key)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return -1;
}

/** Hash for packed 64-bit keys (tuple keys of Rust HashMaps are packed into uint64). */
struct Hash64 {
	uint operator()(uint64 x) const { return (uint)(x ^ (x >> 32) ^ (x >> 17)); }
};
inline uint64 key2(uint32 a, uint32 b) { return ((uint64)a << 32) | b; }

/** Rust saturating arithmetic helpers. */
inline uint32 satSub(uint32 a, uint32 b) { return a > b ? a - b : 0; }
inline uint32 satAdd(uint32 a, uint32 b) { uint32 r = a + b; return r < a ? 0xffffffffu : r; }
inline int32 satAddI(int32 a, int32 b) {
	int64 r = (int64)a + b;
	return r > 0x7fffffff ? 0x7fffffff : (r < -0x7fffffff - 1 ? (int32)(-0x7fffffff - 1) : (int32)r);
}
inline int32 satSubI(int32 a, int32 b) { return satAddI(a, b == (int32)(-0x7fffffff - 1) ? 0x7fffffff : -b); }
inline uint64 satSub64(uint64 a, uint64 b) { return a > b ? a - b : 0; }
inline uint64 satAdd64(uint64 a, uint64 b) { uint64 r = a + b; return r < a ? ~(uint64)0 : r; }

typedef Common::Array<byte> Bytes;

/** Case-insensitive ASCII compare (Rust eq_ignore_ascii_case). */
inline bool eqIgnoreCase(const Common::String &a, const Common::String &b) { return a.equalsIgnoreCase(b); }

} // End of namespace XFiles

#endif
