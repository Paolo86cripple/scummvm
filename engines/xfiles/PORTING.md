# Porting Shiloh to C++ (engine `xfiles`)

This engine is a line-by-line C++ port of Shiloh (https://github.com/Asterber/shiloh, commit e3dfde0, v0.3.4),
`port/src/`. Shiloh is MIT OR Apache-2.0; ScummVM is GPLv3+. Keep the notices.

The Rust source is Shiloh's `port/src` at that commit.

## Goal: behaviour identical to Shiloh

The engine must do exactly what Shiloh does (Shiloh itself mirrors the original game). Translate faithfully,
function by function, keeping names (snake_case -> camelCase), order of operations, integer widths and
the doc comments (shortened is fine, but keep the research ids such as H59, C24, FUN_00413910 — they are how
the next person checks a rule). Don't "improve" or simplify logic. Don't drop `Rules` flags: every flag stays a
`bool` field, and `Rules::all()` is what the engine uses.

Not ported: `#[cfg(test)]` modules and tests, `iso.rs`, `gentee.rs`, `ppmd*`, `replay.rs`, `e2e.rs`,
`sched_replay.rs`, `locate.rs`, `gpu/`, `bin/`, the web front. Code paths that only exist for those (e.g. trace
replay hooks in `world/run.rs` that take `crate::replay::TraceEv`) are left out; say so in a one-line comment.
`vfs.rs`: only what the core needs (`is_junk_dir`), the rest is replaced by ScummVM's game directory.

## File layout

Mirror Shiloh: `src/hdb.rs` -> `engines/xfiles/hdb.{h,cpp}`, `src/world/run.rs` -> `engines/xfiles/world/run.{h,cpp}`,
`src/world/mod.rs` -> `engines/xfiles/world/world.{h,cpp}`, `src/media/mod.rs` -> `engines/xfiles/media/media.{h,cpp}`,
`src/front/mod.rs` -> `engines/xfiles/front/front.{h,cpp}`. Includes are `#include "xfiles/world/run.h"`.
Every file starts with the header block in `engines/xfiles/util.h` (GPL + Shiloh notice). Add each `.cpp` to
`module.mk` (`world/run.o` etc.).

Namespace `XFiles`. Rust sub-modules that are namespaces of constants (`world::event`, `world::class`) become
nested namespaces (`XFiles::Event`, `XFiles::Cls`).

## Types

- Integers: `u8/u16/u32/u64/i8/i16/i32/i64` -> `byte/uint16/uint32/uint64/int8/int16/int32/int64`; `usize` -> `uint`
  (or `uint32`); `isize` -> `int`. Keep Rust's casts explicit (`as i16` -> `(int16)`). Rust release builds wrap on
  overflow; mirror `wrapping_*`, `saturating_*` (helpers in `util.h`), `checked_*` with explicit code.
  Integer division / `%` on negatives: Rust truncates like C; `rem_euclid`/`div_euclid` need explicit code.
  `f32`/`f64` -> `float`/`double`; `as i32` from float saturates in Rust (NaN -> 0) — write a helper when it matters.
- `Vec<T>` -> `Common::Array<T>`; `VecDeque` -> `Common::Array` or `Common::List` (keep semantics);
  `HashMap<K,V>` -> `Common::HashMap<K,V>` (tuple keys: pack into `uint64` with `key2()` and `Hash64`);
  `HashSet<K>` -> `Common::HashMap<K, bool>`; `BTreeMap/BTreeSet` (ordered!) -> sorted `Common::Array` of pairs
  or a small helper; keep the iteration order Rust has (HashMap order is random in Rust, so code never relies on
  it; BTreeMap order is sorted and code may rely on it).
- `String`/`&str` -> `Common::String`; `&[u8]`/`Vec<u8>` -> `const byte *` + length, or `Bytes`
  (`Common::Array<byte>`).
- `Option<T>` -> `Opt<T>` (`util.h`). For `Option<&T>` use `const T *` (nullptr = None).
- `Result<T, String>` -> `bool` return + `T &out` + `Common::String *err`, or `Opt<T>` when the error is unused.
- Enums with data -> a struct with an `enum Kind` tag plus the union of the fields (see `Value` in `hdb.h`).
  Plain enums -> `enum` with a prefix (`kOutReg`, ...).
- `sort`/`sort_by`/`sort_by_key` are STABLE in Rust: use `stableSort()` from `util.h`, never `Common::sort` for these.
  `sort_unstable*` may use `Common::sort`. `dedup`, `retain`, `contains`, `binary_search_by_key` have helpers.
- Lifetimes: `World<'a>` holds `&'a Hdb` -> `const Hdb *`. `Arc<T>` -> `Common::SharedPtr<T>`.
  `Mutex<T>` (single-threaded use) -> plain `T` (mutable member if needed in a const method).
- Closures -> C++11 lambdas. Iterator chains -> plain loops (clearer and exact).
- `std::fs`/`Path` -> `io.h` (`ioRead`, `ioReadDir`, `ioIsFile`, `ioReadRange`, `pathJoin`, ...), with
  `Common::Path` holding full native paths. Never use stdio. No `printf`/`fprintf`; use `debug(level, ...)`/
  `debugC` if a log line is useful, `warning()` for Shiloh's `eprintln!` warnings.
- No STL (`<vector>`, `<map>`, `<string>`, `<algorithm>` ...): ScummVM forbids it. C++11 only.

## Interfaces already ported (foundation)

- `util.h`: `Opt<T>`, `stableSort`, `dedup`, `retain`, `contains`, `indexOf`, `binarySearchBy`, `key2/Hash64`,
  `satAdd/satSub/...`, `Bytes`.
- `io.h/.cpp`: Shiloh's `io.rs`.
- `hdb.h/.cpp`: Shiloh's `hdb.rs` (`Hdb`, `Record`, `Value`, `ListPart`, `BlobRef`, `schema()`).
  `Hdb::open` calls `textDllStrings(dir)` (to be declared in `pe.h`, from `pe::text_dll_strings`) and
  `ExeTables::beside(dir)` (in `exetables.h`, `struct ExeTables`, default-constructible = empty tables).
  `Hdb::byte_()` is Rust's `byte()` (name clash with the `byte` type).

## Checking your work

Build only the engine objects (fast): from the ScummVM root,
`make engines/xfiles/<file>.o` after `./configure --disable-all-engines --enable-engine=xfiles` (the lead
configures once). Every file must compile with no warnings. When a module you need is not ported yet, write against
the interface you expect and list it in your report.
