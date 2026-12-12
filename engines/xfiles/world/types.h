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

#ifndef XFILES_WORLD_TYPES_H
#define XFILES_WORLD_TYPES_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * Small value types the world headers use for Rust's built-in shapes (not in Shiloh; port helpers):
 * - `[T; N]`           -> Arr<T, N>      (value-initialised, copyable, ==, < lexicographic, brace-init `{a, b, c}`)
 * - `(A, B)`/`(A, B, C)` -> Tup2 / Tup3  (fields first / second / third, value-initialised, ==, < lexicographic)
 * - `&[T]`             -> Slice<T>       (non-owning view of an Array / Arr / C array; Rust's slice methods)
 * - `&dyn Fn(A) -> R`, `impl Fn(A) -> R` -> FnRef<R(A)> (non-owning callable reference, any lambda)
 * - `Vec<char>`        -> Chars          (Unicode scalar values; Rust `char` = uint32)
 */

template<class T, uint N>
struct Arr {
	T v[N];
	Arr() : v() {}
	Arr(std::initializer_list<T> l) : v() {
		uint i = 0;
		for (const T *p = l.begin(); p != l.end() && i < N; ++p)
			v[i++] = *p;
	}
	static uint size() { return N; }
	T &operator[](uint i) { assert(i < N); return v[i]; }
	const T &operator[](uint i) const { assert(i < N); return v[i]; }
	T *begin() { return v; }
	T *end() { return v + N; }
	const T *begin() const { return v; }
	const T *end() const { return v + N; }
	bool operator==(const Arr &o) const {
		for (uint i = 0; i < N; i++)
			if (!(v[i] == o.v[i]))
				return false;
		return true;
	}
	bool operator!=(const Arr &o) const { return !(*this == o); }
	bool operator<(const Arr &o) const {
		for (uint i = 0; i < N; i++) {
			if (v[i] < o.v[i])
				return true;
			if (o.v[i] < v[i])
				return false;
		}
		return false;
	}
	/** Rust's `.contains(&x)` */
	bool contains(const T &x) const {
		for (uint i = 0; i < N; i++)
			if (v[i] == x)
				return true;
		return false;
	}
};

template<class A, class B>
struct Tup2 {
	A first;
	B second;
	Tup2() : first(), second() {}
	Tup2(const A &a, const B &b) : first(a), second(b) {}
	bool operator==(const Tup2 &o) const { return first == o.first && second == o.second; }
	bool operator!=(const Tup2 &o) const { return !(*this == o); }
	bool operator<(const Tup2 &o) const {
		if (first < o.first)
			return true;
		if (o.first < first)
			return false;
		return second < o.second;
	}
};

template<class A, class B, class C>
struct Tup3 {
	A first;
	B second;
	C third;
	Tup3() : first(), second(), third() {}
	Tup3(const A &a, const B &b, const C &c) : first(a), second(b), third(c) {}
	bool operator==(const Tup3 &o) const { return first == o.first && second == o.second && third == o.third; }
	bool operator!=(const Tup3 &o) const { return !(*this == o); }
	bool operator<(const Tup3 &o) const {
		if (first < o.first)
			return true;
		if (o.first < first)
			return false;
		if (second < o.second)
			return true;
		if (o.second < second)
			return false;
		return third < o.third;
	}
};

template<class A, class B>
inline Tup2<A, B> tup(const A &a, const B &b) { return Tup2<A, B>(a, b); }
template<class A, class B, class C>
inline Tup3<A, B, C> tup(const A &a, const B &b, const C &c) { return Tup3<A, B, C>(a, b, c); }

/** Rust `&[T]`: a non-owning view. Out-of-range indexing asserts (Rust panics); `get` is Rust's `.get(i)`. */
template<class T>
struct Slice {
	const T *ptr;
	uint len;
	Slice() : ptr(nullptr), len(0) {}
	Slice(const T *p, uint n) : ptr(p), len(n) {}
	Slice(const Common::Array<T> &a) : ptr(a.data()), len(a.size()) {}
	template<uint N>
	Slice(const Arr<T, N> &a) : ptr(a.v), len(N) {}
	template<uint N>
	Slice(const T (&a)[N]) : ptr(a), len(N) {}
	uint size() const { return len; }
	bool empty() const { return len == 0; }
	const T &operator[](uint i) const { assert(i < len); return ptr[i]; }
	/** Rust `.get(i)`: nullptr = None */
	const T *get(uint i) const { return i < len ? ptr + i : nullptr; }
	const T *first() const { return len ? ptr : nullptr; }
	const T *last() const { return len ? ptr + len - 1 : nullptr; }
	/** Rust `s[from..]` / `s[from..to]` (assert on a bad range, as Rust panics) */
	Slice sub(uint from) const { assert(from <= len); return Slice(ptr + from, len - from); }
	Slice sub(uint from, uint to) const { assert(from <= to && to <= len); return Slice(ptr + from, to - from); }
	/** Rust `s.get(from..to)` */
	Opt<Slice> getRange(uint from, uint to) const {
		if (from > to || to > len)
			return Opt<Slice>();
		return Opt<Slice>(Slice(ptr + from, to - from));
	}
	const T *begin() const { return ptr; }
	const T *end() const { return ptr + len; }
	bool contains(const T &x) const {
		for (uint i = 0; i < len; i++)
			if (ptr[i] == x)
				return true;
		return false;
	}
	Common::Array<T> toVec() const {
		Common::Array<T> r;
		for (uint i = 0; i < len; i++)
			r.push_back(ptr[i]);
		return r;
	}
	bool operator==(const Slice &o) const {
		if (len != o.len)
			return false;
		for (uint i = 0; i < len; i++)
			if (!(ptr[i] == o.ptr[i]))
				return false;
		return true;
	}
	bool operator!=(const Slice &o) const { return !(*this == o); }
};

template<class Sig>
class FnRef;

/** Non-owning reference to a callable (Rust `&dyn Fn` / `impl Fn` parameters). The callable must outlive the call. */
template<class R, class... A>
class FnRef<R(A...)> {
	const void *_obj;
	R (*_cb)(const void *, A...);
	template<class L>
	static R thunk(const void *o, A... a) { return (*static_cast<const L *>(o))(a...); }

public:
	template<class L>
	FnRef(const L &l) : _obj(&l), _cb(&thunk<L>) {}
	R operator()(A... a) const { return _cb(_obj, a...); }
};

/** Rust `Vec<char>` (Unicode scalar values). */
typedef Common::Array<uint32> Chars;

} // End of namespace XFiles

#endif
