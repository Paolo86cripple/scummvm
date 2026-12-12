# Implementing `engines/xfiles/front/` (Shiloh `port/src/front/`)

The headers are the fixed interface; implement the `.cpp` files against them without changing declarations (if a
declaration is wrong, tell the lead: other workers code against it). Follow `../PORTING.md` and
`../world/IMPLEMENTING.md` first (Arr, Tup2/Tup3, Slice, FnRef, tagged-struct enums with static factories, `_` prefix
for field/method clashes, `clockMs`). Every `.cpp` starts with the header block of `util.h`, includes its own header
(and `front.h` when it touches `Session`), and is added to `engines/xfiles/module.mk` as `front/<name>.o`.

## Which Rust goes where

| Rust file | Header (types, consts, free fns) | `.cpp` implements |
|---|---|---|
| `front/mod.rs` | `front.h` | `front.cpp`: `Session::` methods of the `// ---- front/mod.rs` group (both constructors = `new` / `with_rules`, the copy constructor + `operator=` = Rust's `impl Clone`), `Slots::` (save.rs `Slots`, on the savefile manager), `rules`, `rulesHyp`, `iconAssetSizes`, `movieTime`, `userCaption`, `fill`, `alphaPx`, `blit`, `blitKey`, `blitFn`, `rect`, `writePpm`, `settle`, `settleTimers`, `smoke`, `userClick`, `clickPoint` |
| `front/intro.rs` | `intro.h` (`Intro`, `IntroStart`, consts) | `intro.cpp`: `Session::` intro group |
| `front/light.rs` | `light.h` | `light.cpp`: `Session::lighting`, `beamScale`, `beamLevel`, `bandCopy`, `tintBand`, `scaledMask`, `drawBeam`, `drawBinoc`, `drawViewfinder`; file-local `BLEND_AT_0X80`, `BAND` |
| `front/menu.rs` | `menu.h` | `menu.cpp`: `MenuUi::` methods, `Session::` menu group, `menuPut` |
| `front/rewind.rs` | `rewind.h` | `rewind.cpp`: `rewindButtonAt`, `Session::` rewind group |
| `front/host.rs` | `host.h` | `host.cpp`: `vk`, `keyEventsOfChar`, `charOfOemVk`, `vkOfChar`, `endPlaying`, `introAbort`, `hostRequest`, `hostKey`, `hostAlt`, `hostVolume`, `hostButton`, `hostRelease`, `hostWheel`, `hostMotion`, `gameCursorShown`, `Voice::pos`, `Mix::fill/sync/syncTo` |
| `front/altkeys.rs` | `altkeys.h` | `altkeys.cpp`: `Fps::`, `AltOut::operator==/describe`, `volumePct`, `stateText`, `altKey`, `altResume`, `altDraw` |
| `front/ui.rs` | `ui.h` | `ui.cpp`: `drawDbox`, `drawBars`, `hoveredIcon`, `assetFrame`, `drawItemTexts`, `cursorId`, `drawCursor`, `videoTextLines`, `videoTextShown`, `drawVideoText`, `uiDraw`, `drawDboxLayer`, `wrapWords`, `drawCaptions` |
| `front/cursor.rs` | `cursor.h` | `cursor.cpp`: `cursorShape`, `cursorFrames`, `frameAt`, `cursorDraw` |
| `front/doc.rs` | `doc.h` | `doc.cpp`: `itemStyle`, `docFace`, `faceLang`, `docFacesFree`, `decodeCp1251/1252`, `decodeText`, `xtxText`, `xtxTextLang`, `docLayout`, `docDrawText`, `shownDocuments`, `drawDocuments` |
| `front/computer.rs` | `computer.h` | `computer.cpp`: `fileText`, `computerAssetText`, `computerDrawText`, `caretAsset`, `computerHandles`, `computerDraw`, `computerDrawOnly`, `computerCachesFree` |
| `front/pda.rs` | `pda.h` | `pda.cpp`: `pdaDim`, `dimFrame`, `dimLayout`, `composeDimmed`, `noteText`, `noteLines`, `drawNotePad` |
| `front/ai.rs` | `ai.h` | `ai.cpp`: `aiFrame`, `aiDraw` |
| `front/avsync.rs` | `avsync.h` | `avsync.cpp`: `WallClock::step`, `sdlLatencyMs`, `pictureDelayMs`, `Pump::`, `webAudio` |
| `front/script.rs` | `script.h` | `script.cpp`: `scriptParse`, `scriptApply` |
| `front/settings.rs` | `settings.h` | `settings.cpp`: `OPTIONS` (13 entries, menu order), `settingOpt`, `settingOptions`, `hostPrefsText`, `parseHostPrefs`, `Settings::`, `loadSubPack`, `configPath`, `menuButtonAt`, `drawMenuButton`, `OptKind::/UiClick::operator==`, `settingsChoices`, `settingsChoiceLabels`, `SettingsUi::`, `zoomNearest`, `zoomLinear`, `settingsLabel` |
| `front/text.rs` | `text.h` | `text.cpp`: `setFontDir`, `fontDirs`, `TextFace::`, `courier12`, `drawCourier*`, `courier15Bold`, `arial12`, `textFacesFree` |
| `front/font.rs` | `font.h` | `font.cpp`: `fontText` (+ file-local `GLYPHS`) |
| `front/pad.rs` | `pad.h` | `pad.cpp`: `PadIn::active`, `PadCfg::fromSettings`, `PadTarget::`, `padDeadzone`, `freeSpeed`, `freeStep`, `centredTarget`, `glide`, `padSnap`, `padCycle`, `padTargets`, `Pad::`, `padApply`, `drawPointer` |

Each header's top comment lists the renames and the Rust items that are file-local (private consts, helpers used only
in function bodies): define those in the `.cpp` (`static` or an anonymous namespace) with their Rust doc comment.
A file-local name that collides with one in namespace `XFiles` (e.g. settings.rs' `CLOSE` vs world/dbox.h's `CLOSE`,
rewind.rs' `rect` vs front.h's `rect`) gets a prefix — unqualified lookup would be ambiguous.

Not ported (one-line comment where they were): `#[cfg(test)]` modules, `trace_route`, `trace_route_with`,
`route_fo009_core`, `route_fo009` (`crate::replay`), text.rs' `Poly` / `winding` / the skrifa `OutlinePen` impl
(FreeType rasterises, see below).

## Cross-file dependencies

- front.cpp (mod.rs) -> intro (`introTick`, `renderIntro`, `introAudio`), menu (`menuTick`, `menuHover`, `menuClick`,
  `renderMenu`, `menuAudio`), rewind (`rewindTick`, `rewindClick`, `renderRewind`), light (`lighting`, `bandCopy`,
  `tintBand`, `drawBeam`, `drawBinoc`, `drawViewfinder`, the mask AssetRefs), ui (`uiDraw`, `drawDboxLayer`), pda
  (`composeDimmed`), computer (`caretAsset`), altkeys (`altDraw`), font (`fontText`, the overlay labels).
- host.cpp -> front.cpp (`hoverAt`, `clickAt`, `pressAt`, `releaseAt`, `wheel`), intro (`introPlaying`, `introSkip`),
  menu (`menuHover`, `menuClick`, `menuChoose`), rewind (`rewindButtonAt`, `rewindClick`), altkeys (`altKey`,
  `altResume`), cursor (`cursorShape`).
- intro.cpp -> front.cpp (`applyHostPrefs`, `clip`, `duration`, `frame`, `player`, `sound`).
- menu.cpp -> front.cpp (`clip`, `langFile`, `picture`, `player`, `sound`), intro (`VAR_SKIP_INTRO`).
- rewind.cpp -> front.cpp (`clip`, `langFile`, `photoPicture`, `player`, `reload`, `saveBytes`-like writer), menu
  (`menuTick`, `CLICK_SOUND`, `menuPut`), text (`courier15Bold`), font (`fontText`).
- ui.cpp -> front.cpp (`captions`, `clip`, `frame`, `picture`, `blitFn`), ai (`aiDraw`), computer (`computerDraw`,
  `computerHandles`), cursor (`CursorShape`, `cursorShape`, `cursorDraw`), doc (`drawDocuments`), pda (`drawNotePad`),
  text (`arial12`, `courier15Bold`, `drawCourier*`), font.
- pda.cpp -> front.cpp (`picture`, `blit`), computer (`caretAsset`, `computerDrawOnly`), doc (`drawDocuments`,
  `docLayout`, `xtxText(Lang)`), text (`courier12`, `drawCourierClip`), ui (`FULL_SCREEN_LAYOUTS`, `drawBars`,
  `drawCaptions`, `drawCursor`, `drawDbox`, `drawItemTexts`, `drawVideoText`, `uiDraw`).
- computer.cpp -> front.cpp (`clip`, `fileLang`, `langFile`, `photoPicture`), cursor (`frameAt`), doc (`DocAlign`,
  `DocFont`, `DocStyle`, `docDrawText`, `faceLang`, `docLayout`), text (`TextFace`), font.
- doc.cpp -> front.cpp (`fileLang`, `langFile`, `overlay`), computer (`computerHandles`), text (`TextFace`,
  `fontDirs`).
- cursor.cpp -> front.cpp (`clip`, `pffs`); `peCursor` (pe.h) on XFiles.exe beside the data.
- ai.cpp -> front.cpp (`clip`, `pffs`, `blit`), cursor (`frameAt`), pda (`pdaDim`, `dimLayout`).
- light.cpp -> text (`arial12`). altkeys.cpp -> intro (`introPlaying`), host (`introAbort`, `hostKey`), settings
  (`settingsLabel`), font, front.cpp (`fill`, `rect`).
- settings.cpp -> front.cpp (`applyHostPrefs`, `captions`, `gameLangLabels`, `gameLangs`, `noSubtitles`, `subLangs`,
  `setGameLang`), menu (`menuPut`), pad (`PadTarget`), text (`arial12`), font; `Pack::pickFor`, `pcmCacheDir`.
- pad.cpp -> host (`MouseButton`, `hostButton`, `hostMotion`, `hostRelease`), menu (`MENU_ITEMS`), rewind (`YES_RECT`,
  `NO_RECT`), settings (`MENU_BUTTON`, `Settings`); `Runner::hitIn`, `GUN_OWNER` / `CAMERA_OWNER` / `VIDEO_OWNER`
  (world/devices.h).
- script.cpp -> host (`vk`, `keyEventsOfChar`, `hostKey`, `hostAlt`), front.cpp (`hoverAt`, `clickAt`, `settle`).
- avsync.cpp -> host (`Mix::syncTo`, `Mix::fill`), front.cpp (`audioCues`).
- Into the core: `Runner` / `World` (world/run.h, world/world.h; Rust snake_case -> camelCase, e.g. `r.w.dbox_layout()`
  -> `r.w.dboxLayout()`, `r.clickables()`, `r.hit(x, y)`, `r.menu_open` -> `r.menuOpen`); world/dbox.h (`TALK`,
  `LINE_H_262`, `SCREEN_W`), world/devices.h (`assetText`, `MenuChoice`), world/computer.h (`assetString`, `normalize`,
  `Style`, `Src`, `Face`), world/moviehot.h (`isMovieHot`, `hoverCursor`, `relativeToStart`), world/langlayout.h
  (`LangRelocs::fromHdbs`), world/ai.h (`AI_ICON`), world/pda.h (`NOTE_PANEL`, `NOTE_DAY_TEXT`). Media: media.h
  (`MediaLib`, `Clip`, `MoviePlayer`, `sound`, `FRAME_W/H`), pict.h (`Pff`, `Picture`, `scale`), captions.h (`Caption`,
  `Cue`, `parseSrt`, `cueAt`), subs.h (`Pack`, `subsPacksIn`), lang.h (`GameLang`, `EnData`, `dataLang`, `label`,
  `isLangKey`, `swapsPictures`), pcmcache.h (`pcmCacheDir`); save.h (`SaveState`, `WriteReport`, `gameStateId`,
  `saveWrite`, `saveBuild`, `saveSanitize`, `Photo`). A core method front needs that is missing: tell the lead.

## Translation decisions (keep them consistent)

**Names.** Rust module-level free functions / constants live flat in namespace `XFiles`, so the generic ones got the
module's name (`ui::draw` -> `uiDraw`, `cursor::draw` -> `cursorDraw`, `host::key` -> `hostKey`, `pad::A` -> `PAD_A`,
`menu::LEFT` -> `MENU_LEFT`, ...) and the types that clash were renamed: `front::Cue` -> `AudioCue` (captions.h's `Cue`
is Rust's `SubCue`), `front::Step` -> `SmokeStep`, `avsync::Step` / `Report` -> `PumpStep` / `PumpReport`,
`text::Face` -> `TextFace` (world/computer.h's `Face`), `settings::Opt` / `Kind` -> `SettingOpt` / `OptKind`,
`cursor::Shape` / `Frame` -> `CursorShape` / `CursorFrame`, `doc::Align` -> `DocAlign`, `intro::Start` ->
`IntroStart`, `script::Input` -> `ScriptInput`, `host::Button` / `Pointer` -> `MouseButton` / `PointerShape`,
`pad::Mode` / `Dir` / `Target` -> `PadMode` / `PadDir` / `PadTarget`. world/dbox.h already has `SCREEN_W` (640, int32:
used as front's), `VIEW_X`, `BOX_W/H/Y`, `SCROLL_UP/BAR/DOWN`: front's became `MOVIE_X` / `MOVIE_Y` (int32),
`REWIND_BOX_*`, `DBOX_SCROLL_*`. Every header's top comment lists its renames. `clock` (forbidden symbol) ->
`clockMs` (Intro, MenuUi).

**Session.** `Session<'a>` holds `&'a Hdb` twice: the runner's `World::h` / `World::gam` (`const Hdb *`). Callers keep
the HDBs alive; `reload(gam)` takes a `const Hdb &` the caller owns. Rust's `Box::leak(Hdb::from_bytes(b))` in
`rewindYes` becomes `ownedGams.push_back(Hdb::fromBytes(b))` (SharedPtr; copies of the session share them).
All members are public (Rust-private ones marked) — the Rust submodules read `s.pffs`, `s.pictures`, `s.frame()`...
Fields renamed for method clashes: `_overlay` (the F1 flag; `overlay(lang)` is the method), `_slotLang`,
`_langRelocs`; `template` -> `_template`. The copy constructor / `operator=` implement Rust's `impl Clone`:
`players`, `pffs`, `pictures`, `shotPictures` start empty, everything else is copied.

**Caches.** `HashMap<PathBuf, Option<X>>` of big decoded objects -> `HashMap<Common::Path, SharedPtr<X>,
Common::Path::Hash>` (entry present = looked up; null = Rust `None`): `players`, `pffs`, `sounds`. Small values keep
`Opt` (`clips`, `pictures`, `srts`, `pffHeads`). Tuple keys use `Tup2` / `Tup3` with the hash functors of front.h
(`SlotKeyHash`, `ShotKeyHash`, `PicKeyHash`). `picture(asset)` returns a pointer into `pictures` (valid until the map is
cleared — Common::HashMap nodes do not move). `trimSounds`' "a mixer still holds it" = `SharedPtr::refCount() > 1`.
`Option<Arc<T>>` -> `SharedPtr<T>` (null = None). Rust's `OnceLock` / leaked statics (text.rs faces, doc.rs `face_from`,
computer.rs `face` / `file_text`) become file-static caches owning their objects; `textFacesFree`, `docFacesFree`,
`computerCachesFree` (port additions) free them — the engine calls them on shutdown.

**Frames and pixels.** The frame is `Bytes` of `SCREEN_W * SCREEN_H * 3` RGB24 (`fb: &mut [u8]` -> `Bytes &fb`,
`render` returns `Bytes`). Read-only pixel inputs are `Slice<byte>`. Colours `[u8; 3]` -> `Arr<byte, 3>`, rects
`[i32; 4]` -> `Arr<int32, 4>`, points `(i32, i32)` -> `Tup2<int32, int32>`. `Mix::fill(&mut [i16])` -> `(int16 *, uint
n)`.

**Strings.** `&str` -> `const Common::String &` (UTF-8). Text drawing iterates Unicode scalar values (decode the
UTF-8; `Common::U32String` is fine inside a function). `&'static str` in tables -> `const char *`; in returned
containers -> `Common::String` / `Common::StringArray` (e.g. `gameLangs`). `Result<T, String>` -> `bool` + out param +
`Common::String *err`; `Result<(), String>` -> `bool` + `err`.

**Text (text.h).** Shiloh rasterises with skrifa (TrueType interpreter, `Target::Mono`, non-zero winding by pixel
centres). The port uses ScummVM's FreeType wrapper: `Graphics::loadTTFFont(new Common::MemoryReadStream(data...),
DisposeAfterUse::YES, (int)px, Graphics::kTTFSizeModeCharacter, 0, 0, Graphics::kTTFRenderModeMonochrome)` keeps
FreeType's bytecode hinting with FT_LOAD_TARGET_MONO, which is what GDI's non-anti-aliased text does. A glyph is drawn
once with `Font::drawChar` into a 1-byte-per-pixel `Graphics::Surface` sized by `Font::getBoundingBox(ch)`, its set
pixels become `Glyph::bits`, its advance `Font::getCharWidth(ch)`; keep the Rust metrics: `advance` = round(advance of
'M'), `ascent` = round(the font's ascent) unless the caller overrides it (`courier12`: 12; doc.cpp: GDI metrics). doc.rs
reads VDMX / head / OS/2 from the file bytes (`TextFace::data()`). The SYSTEM_FONT face is at 0.8 × size (12.8 px):
`loadTTFFont` takes whole pixels — round, and note it (no screenshot pins it anyway). `font_dirs`: no getenv in engines
— the dir of `setFontDir` (the engine passes ScummVM's `extrapath`), then the Rust system dirs.

**Host side.** `save::Slots` was not ported by save.h; front.h declares `Slots` on the savefile manager (a "path" is a
savefile name in a `Common::Path`; `loadReq` / `HostReq::Load` carry it; the host opens it with `Hdb::fromBytes`).
The settings file is a savefile named by `configPath()`; `writePpm` writes to a `Common::WriteStream` (`smoke` opens a
`Common::DumpFile` per frame). `avsync`'s `Duration` -> microseconds (`WallClock::step(elapsedUs, maxMs)`).

**Assumptions about media/ (from the headers present):** `MoviePlayer::open(path, out, err)`, `Pff::open/rangesOf/
picture/durations/entry`, `Picture { width, height, rgb, alpha }`, `Pcm { rate, channels, samples }`, `Caption`,
`Cue` (SubRip), `Pack::pickFor/cues`, `sound(path, out, err)`, `qdmc`, `MediaLib::find/resolve/movieHotspots`,
`EnData { index, strings, lang, build, source }`, `EnIndex::langPath/picPath/find`.
