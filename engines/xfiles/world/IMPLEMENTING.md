# Implementing `engines/xfiles/world/` (Shiloh `port/src/world/`)

The headers are the fixed interface; implement the `.cpp` files against them without changing declarations
(if a declaration is wrong, tell the lead: other workers code against it). Follow `../PORTING.md` first.
Every `.cpp` starts with the header block of `util.h`, includes its own header (and `world.h` / `run.h` as needed),
and is added to `engines/xfiles/module.mk` as `world/<name>.o`.

## Which Rust goes where

| Rust file | Header (types, consts, free fns) | `.cpp` implements |
|---|---|---|
| `world/mod.rs` | `world.h` | `world.cpp`: `World::` methods of the `// ---- world/mod.rs` group, `World::World`, `listAdd`, `randGenValue`, `longTimersParse`, `longTimersName` (`Rules::all`, `PdaFlip::of`, `SaveKey::of` are inline) |
| `world/action.rs` | `action.h` | `action.cpp`: `be32`, `Action::load/condition/body`, `Operands::parse`, `ProcCall::parse` |
| `world/vars.rs` | `vars.h` | `vars.cpp`: all `Vars::` methods; file-local `LocalKind`, `LOCAL_GROUPS`, `localSlot`, `singleChar`, `read` |
| `world/sched.rs` | `sched.h` | `sched.cpp`: `Blocks::` methods, `mediaInputsH51` |
| `world/h76.rs` | `h76.h` (`Step`, `Held`) | `h76.cpp`: `World::h76*` group |
| `world/h89.rs` | `h89.h` (`WCmd`; `QItem` is in `world.h`) | `h89.cpp`: `World::` h89 group (`postCmd`, `runCmd`, ...) |
| `world/ai.rs` | `ai.h` | `ai.cpp`: `World::` ai group |
| `world/pda.rs` | `pda.h` | `pda.cpp`: `World::` pda group |
| `world/dbox.rs` | `dbox.h` | `dbox.cpp`: `wrapBlock`, `wrapLines`, `scrollRows`, `scrollMax`, `scrollStep`, `World::` dbox group; file-local `cp1251(uint32)`, `r16`, `sameMovie` |
| `world/devices.rs` | `devices.h` | `devices.cpp`: `binocKind`, `phoneNumbers`, `assetText`, `assetTextIn`, `dial`, `World::` devices group, `Runner::` devices group (in `run.h`) |
| `world/icons.rs` | `icons.h` | `icons.cpp`: `barOf`, `barBottom`, `Bars::place/remove`, `World::` icons group (both `impl` blocks) |
| `world/langlayout.rs` | `langlayout.h` | `langlayout.cpp`: `LangRelocs::fromHdbs`, `World::langRelocate` |
| `world/moviehot.rs` | `moviehot.h` | `moviehot.cpp`: `reactions`, `isMovieHot`, `hoverCursor`, `targetRect`, `relativeToStart`, `World::` + `Runner::` moviehot groups, the `Hit` tables |
| `world/procs.rs` | `procs.h` | `procs.cpp`: `Book::` methods, `assetIsText`, `assetIsSound`, `loginChar`, `World::` procs group (incl. `typedTexts`) |
| `world/computer.rs` (Rust `procs::computer`) | `computer.h` | `computer.cpp`: `colour`, `assetString(In)`, `isTextFile`, `toCp1251`, `cp1252`, `cp1251(Slice<byte>)`, `normalize`, `mailHeader`, `World::` computer group (`pcSet` is a static member) |
| `world/shootout.rs` | `shootout.h` | `shootout.cpp`: `difficultyFromPref`, `Goon::appearance`, `Smol::standingFrom/appear`, `World::` shootout group |
| `world/run.rs` | `run.h` | `run.cpp`: `Runner::` run group (`Runner::Runner` = `Runner::new`), `randomActions` |
| `world/saving.rs` | — (no types) | `saving.cpp`: `World::saveState`, `Runner::saveState`, `Runner::savePlayers` |

In `world.h` / `run.h` the methods are grouped by a comment `// ---- world/<file>.rs -> world/<file>.cpp ----`:
that comment names the `.cpp` that implements the group. Each header's top comment lists the Rust items that are
file-local (private consts, private helper types / fns used only in function bodies): define those in the `.cpp`
(`static` or an anonymous namespace), with their Rust doc comment.

Not ported (one-line comment where they were): `#[cfg(test)]` modules, `Runner::uneval_from_trace`,
`uneval_random_from_trace`, `uneval_random_seq_from_trace`, `shootout::picks_from_trace` (`crate::replay`).

## Cross-file dependencies (calls into other world files)

- world.cpp (mod.rs) -> action (`be32`), ai (`aiProc`, `aiSeed`), computer (`pcProc`, `pcSeed`, `setLanguageText`),
  dbox (`conversationClicked/Enable/Unplayed`, `dboxLine`, `dboxSeqDeact`, `dboxState`), devices (`devFired`,
  `deviceProc`, `pdaEnable`), h76 (all `h76*`), h89 (`fireCmd`, `h89Fired`, `h89FlushAll/To`, `h89On`, `h89Pump`,
  `postCmd`), icons (`dispEvIcons`, `iconRemove`, `iconSetState`, `iconType3`, `onInvClick`), langlayout
  (`langRelocate`), procs (`abNativeState`, `abProc`, `abSeed`, `inventoryDisable`, `loginChar`, `runEngineView`).
- run.cpp -> world.cpp (`charViewPlayer`, `clickNav`, `condition`, `dboxRun`, `dboxShowCmd`, `endRestore`,
  `engineLayout`, `execute`, `fire`, `gameStart`, `iconOff`, `isEnabled`, `isSetViewAction`, `itemKey`,
  `layoutAsView`, `layouts`, `loadSavedStart`, `menuScreen`, `next`, `playerLoops`, `post`, `registerTl`, `runPlayer`,
  `startup`, `takeRestoredPosition`, `timerCtxNext`, `timerSubscribers`, `triggerListOf`), ai, dbox, devices (both
  `World::` and `Runner::`), h76 (`h76Held`, `h76ReleaseId`, `h76SetExternal`), h89 (`runCmd`), icons, moviehot
  (`movieHotClick(ables)`), saving (`saveState`), sched (`Blocks`, `mediaInputsH51`).
- procs.cpp -> devices (`assetText`, `doActionList`, `inventoryHides`, `itemShowAsset`), icons (`nukeIconObjects`),
  world.cpp (`engineLayout`, `iconAssetHeld`, `iconOff`, `isEnabled`, `itemTextAsset`, `layoutCmd`, `layouts`,
  `listAdd`, `liveRandValue`, `post`, `saveSlotText`, `transition`, `triggerListOf`, `triggers`, `viewpointOf`),
  pda (`noteProc`), shootout (`smolInit`, `smolProc`).
- computer.cpp -> devices (`assetTextIn`, `doActionList`, `itemShowAsset`), world.cpp (`itemTextAsset`, `listAdd`,
  `post`), pda (`noteAssets`), procs (`abProc`, `abUnimpl`, `assetIsText`, `engineEnable`, `itemAssets`,
  `messageBox`); `PcTables` from `xfiles/exetables.h` (`h->exe->pc...`).
- dbox.cpp -> devices (`assetText`), icons (`charViewEnabledIdeas`, `charViewHasIdeas`, `iconBuild`, `iconRemove`,
  `iconSetState`), world.cpp (`fire`, `firstEnabledAsset`, `isEnabled`, `listAdd`, `removeDbox`, `triggerListOf`);
  `xfiles/media/asset.h` only in Rust tests.
- devices.cpp -> icons (`cameraShot`, `cursorDeact`, `inventoryHeld`, `inventoryValue(Reset)`, `onInvClick`,
  `queueCharViewPlayer`, `toolComment`), world.cpp (`enabledOf`, `engineLayout`, `isEnabled`, `itemTextAsset`,
  `layouts`, `menuScreen`, `post`, `postBack`, `triggerListOf`), moviehot (`isMovieHot`, `movieHotEngineClick`),
  run.cpp (`applyPrefs`, `drain`, `gunShotStart`, `hit`, `hover`, `placeIcon`, `pushBack`, `started`, `timersPause`,
  `unfreeze`, `videoPlaying`), sched (`mediaInputsH51`).
- icons.cpp -> dbox (`ideaDrop`), world.cpp (`displayDbox`, `fire`, `firstEnabledAsset`, `iconAssetHeld`,
  `isEnabled`, `triggerListOf`, `triggers`, `viewpointOf`).
- moviehot.cpp -> h89 (`fireCmd`), icons (`inventoryValue`), world.cpp (`engineLayout`, `exitCharViews`, `isEnabled`,
  `liveRandValue`, `take`, `transition`, `viewpointOf`), procs (`engineSetView`), run.cpp (`gunShotStart`,
  `pushBack`, `started`), sched (`mediaInputsH51`), shootout (`actionDifficulty`); `Hotspot` (`xfiles/media/hot.h`).
- ai.cpp -> dbox (`dboxClose`, `dboxLayout`), world.cpp (`post`), procs (`engineSetView`).
- pda.cpp, shootout.cpp -> world.cpp (`listAdd`, `post`, `liveRandValue`, `triggerListOf`), procs (`engineSetView`).
- h76.cpp / h89.cpp -> world.cpp (`exitTail`, `beginDispatch`, `chooseBackground`, `triggerListOf`, `triggers`).
- langlayout.cpp -> procs (`relocatedRight`). saving.cpp -> icons (`iconObjects`, `iconState`), world.cpp
  (`playerLoops`, `playerSaved`); `SaveState`, `Photo` (`xfiles/save.h`).

## Translation decisions (keep them consistent)

**Shapes (`types.h`).** `[T; N]` -> `Arr<T, N>` (value-initialised, `{a, b, c}` brace init, `==`, `<`); `(A, B)` /
`(A, B, C)` -> `Tup2` / `Tup3` (`first`, `second`, `third`; `tup(a, b)` builds one); `&[T]` parameters -> `Slice<T>`
by value (constructible from `Common::Array`, `Arr`, C arrays; `s.get(i)` = Rust `.get(i)` (nullptr = None),
`s.sub(a, b)` = `s[a..b]`, `s.getRange(a, b)` = `s.get(a..b)`); `&dyn Fn` / `impl Fn` parameters -> `FnRef<R(A...)>`
(pass a lambda directly); `Vec<char>` -> `Chars` (`Common::Array<uint32>`, Rust `char` = `uint32` code point);
a method returning `&[T]` of a field returns `const Common::Array<T> &`.

**Containers.** `VecDeque` -> `Common::Array` (`push_back`, `push_front` = `insert_at(0, x)`, `pop_front` =
`front()` + `remove_at(0)`). `HashSet<K>` -> `Common::HashMap<K, bool>` (insert `m[k] = true`, test `m.contains(k)`).
The only tuple-keyed map, `World::enabled` (Rust `HashMap<(u32, u32), u8>` keyed `(cls, id)`), is
`HashMap<uint64, byte, Hash64>` keyed `key2(cls, id)`. `Arc<T>` (`langStrings`, `layoutStrings`, `langRelocs`) ->
`Common::SharedPtr<T>`, null = None. `Option<&T>` -> `const T *`. `&'static str` -> `const char *`; `HashMap<&str,_>`
-> `HashMap<Common::String, _>`.

**Enums with data** are tagged structs: `tag` (`enum Tag { k<Enum><Variant>, ... }`), the union of the variants'
fields, value-initialised, field-wise `operator==` (so build values only through the factories, which leave the
other fields at their defaults). Build with the static factory named exactly like the Rust variant:
`Out::Reg(owner, Opt<uint32>(tl), RegCause::ViewPoint())`, `Out::Post(msg, PostSrc::Event(owner, ev))`,
`Out::Timer(id, Opt<Tup2<uint32, bool> >(tup(ms, periodic)))`, `Cmd::World(WCmd::ViewBuild(v))`,
`QItem::Msg(m)`. Match with `o.tag == Out::kOutFire && o.owner == x`. Field renames where Rust reuses a name with
another type: `Out` Post.src -> `postSrc`, Transition.src -> `transSrc`, Hotspot.src -> `hotspotSrc`,
IconState.state -> `iconState`, DboxState.state -> `dboxState`, Command(..) -> `cmd`; `RegCause::Explorable`'s
`Option<u32>` -> `optAction`; tuple variants get named fields (see the `///<` comments: e.g. `SetResult`
UnknownVariable/RhsUnknown/DivByZero -> `var`, UnknownOp -> `op`; `Cmd` Timer -> `timer`, Held -> `hold`,
World -> `wcmd`, IdeaDrop -> `target`). Plain enums: `kScrollLineUp`, `kMenuNew`, `kFaceCourier`, `kManOne`,
`kLongTimersWine`, ...; methods of plain enums become free functions (`difficultyFromPref`, `longTimersParse`,
`longTimersName`) or file-local helpers (`manSurvivor`).

**Names.** snake_case -> camelCase. C++ / ScummVM clashes: `World::register` -> `registerOwner`; fields that share a
method's name get a `_` prefix (`World::_layouts`, `_explorables`, `_charViews`, `Runner::_started`); forbidden
ScummVM symbols: `World::clock` -> `clockMs`, `VideoText::time` -> `timeVal`. Rust `new` -> constructors
(`World(const Hdb &h, const Hdb &gam, const Rules &)` stores `&h`, `&gam`; the Hdb pointers are never null).
`Default::default()` -> the default constructor (`Procs()` sets `playOnce` to true, as Shiloh's `impl Default`).
Destructured parameters got a name: `doActionList(action, Tup2 triggerAl)`, `charTeleport(..., Arr<uint32,4>
nodeLocVpView)`, `Bars::place(bar, owner, Tup2 wh, alt)`.

**Visibility.** Everything in `World` / `Runner` and the state structs is `public` (Rust-private members are under
`// --- private in Rust ---`): Rust privacy is per module and every world file sees `World`'s private fields.

**Constants** keep their Rust UPPER_CASE names in namespace `XFiles` (`Event::`, `Cls::`, `Sched::`,
`Sched::Kind::`, `Sched::Cmd::` for the Rust const modules); `[T; N]` constants are `const Arr<T, N>`.

**Parameters.** Small values (`Opt<uint32>`, `Tup2<...>` of scalars, `Arr` of scalars, `Msg`, `Style`, `Clickable`,
`Operands`) by value; anything holding a `Common::` container (`Common::String`, arrays, `Src`, `Out`, `RegCause`,
`WCmd`, `Cmd`, `SaveState`, `Hit`) by `const &`. `&mut Vec<T>` -> `Common::Array<T> &`.

**Copying.** `World` and `Runner` are copied by value (Rust `#[derive(Clone)]`): keep every member copyable (no raw
owning pointers). `HitPoint` (a Mutex in Rust) is a `mutable` `Opt<Tup2<int32,int32>>`, set from const methods.

**External types assumed** (other workers): `xfiles/save.h` -> `SaveState` (default-constructible, copyable;
`Runner::rewindSnap` is `Opt<SaveState>`), `Photo`; `xfiles/media/hot.h` -> `Hotspot` (`id`, `rect`, `t0`, `t1`);
`xfiles/exetables.h` -> `ExeTables` (`Hdb::exe`) and `PcTables` (used only in computer.cpp); `xfiles/media/asset.h`
(`AssetBlob`) is only used by Rust tests.
