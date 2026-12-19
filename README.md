# ScummVM Blue

ScummVM Blue is a fork of [ScummVM](https://www.scummvm.org/) that adds
adventure games upstream ScummVM does not play yet, mostly late-90s FMV and
CD-ROM titles. Everything ScummVM already supports still works: Blue is
upstream ScummVM plus new engines.

**[Download the latest release](https://github.com/Alexbeav/scummvm-blue/releases/latest)**
(`ScummVM-Blue-win64.zip`, Windows 10/11, 64-bit). Extract the whole zip to a
folder of its own and run `scummvm.exe`. No game data is included; you need
your own copy of each game.

## Games added in Blue

| Game | Version recognised | Engine |
| --- | --- | --- |
| Black Dahlia (Take 2, 1998) | English Windows, 8 CDs | new `blackdahlia` |
| Discworld Noir (Perfect Entertainment, 1999) | English Windows, 3 CDs | upstream `tinsel`, with the missing Noir parts added |
| Hell: A Cyberpunk Thriller (Take-Two, 1994) | English DOS CD | new `hell` |
| The Journeyman Project 3: Legacy of Time (Presto, 1998) | English Windows (GOG) | new `jmp3` |
| Riana Rouge (Black Dragon, 1997) | English Windows, 3 CDs | new `riana` |
| Ripper (Take-Two, 1996) | English DOS, 6 CDs | `ripper` from [ScummVM PR 8076](https://github.com/scummvm/scummvm/pull/8076), with fixes |
| Tex Murphy: Under a Killing Moon (Access, 1994) | English DOS CD 1.97 | new `texmurphy` |
| Tex Murphy: Overseer (Access, 1998) | English Windows (GOG) | `texmurphy` |
| The X-Files Game (HyperBole, 1998) | English DVD edition | new `xfiles`, a C++ port of [Shiloh](https://github.com/Asterber/shiloh) |

Every game on this list plays from New Game to the ending. For all of them
but Discworld Noir this was checked by a full playthrough using only the
inputs a player has: no cheat codes, no debugger, no setting game variables,
no skipping puzzles. Discworld Noir was played to the ending before that rule
existed, and its own run under the rule is under way. From now on a game is
added to Blue only after such a run reaches the ending.

What each one gives you over the original executable is what ScummVM gives
every game: it runs on a modern 64-bit Windows with no compatibility layer,
DOSBox or Windows 98 VM; it plays straight from the disc files, with disc
changes handled for you; and you get ScummVM's saves (any number of slots,
with thumbnails), scaling, fullscreen and key remapping.

Per-game setup (which folders to copy, and the controls) is in
[`dists/blue/README.txt`](dists/blue/README.txt), shipped in the zip as
`README-ScummVM-Blue.txt`. What changed in each release is in the
[release notes](https://github.com/Alexbeav/scummvm-blue/releases).

The new games are marked unstable, so ScummVM asks you to confirm before it
starts them. That is expected for new engines.

## Why a fork

- **Upstream cannot take this code.** These engines were written with AI
  assistance (each pull request here says so). ScummVM's
  [AI guidelines](AI-GUIDELINES.md) reserve AI-assisted work on extensive
  parts of the code for established team members and do not accept code with
  an AI agent as author, so the engines are not offered upstream. They live
  here instead, under the same GPL, with upstream's history intact.
- **Finished games, not work in progress.** Each game is developed on its own
  branch and merged into `master` only after the full playthrough described
  above. Releases are built from `master` by GitHub Actions and smoke-tested
  before they are published.
- **One download.** All the added games come in one portable build: settings
  and saves stay in its own folder, so it does not touch an existing ScummVM
  installation.

## Reporting a bug

For the games added in Blue, open an issue at
<https://github.com/Alexbeav/scummvm-blue/issues> with the game, a save from
just before the problem and a screenshot. Please do not report them to the
ScummVM team: they do not support this fork. For games upstream ScummVM
already supports, check that the bug also happens in an official
[ScummVM build](https://www.scummvm.org/downloads/) and report it
[upstream](https://bugs.scummvm.org/).

## Building

Blue builds like ScummVM; see the
[ScummVM compiling guide](https://wiki.scummvm.org/index.php/Compiling_ScummVM).
The Windows release is built by
[`.github/workflows/blue-windows.yml`](.github/workflows/blue-windows.yml)
(MSVC, x64) and published by
[`.github/workflows/blue-release.yml`](.github/workflows/blue-release.yml).

## About ScummVM

ScummVM lets you play classic graphic point-and-click adventure games, text
adventure games and RPGs, as long as you have the game data files. It replaces
the executables shipped with the games, so they run on modern devices. For
documentation, compatibility lists and the official releases, see
[scummvm.org](https://www.scummvm.org/), the
[user documentation](https://docs.scummvm.org/) and the
[upstream repository](https://github.com/scummvm/scummvm).

## Licence and credits

ScummVM and ScummVM Blue are free software under the GNU General Public
License, version 3 or later ([COPYING](COPYING)). ScummVM is the work of the
[ScummVM team](AUTHORS); Blue only adds to it. The X-Files engine is ported
from Shiloh by Asterber (MIT/Apache-2.0), and the Ripper engine comes from
ScummVM pull request 8076.

This project is not affiliated with the ScummVM team or with the games'
developers and publishers. All game names are trademarks of their owners.
