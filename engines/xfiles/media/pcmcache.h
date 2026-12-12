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

#ifndef XFILES_MEDIA_PCMCACHE_H
#define XFILES_MEDIA_PCMCACHE_H

#include "xfiles/media/audio.h"

namespace XFiles {

/**
 * Part of Shiloh `media/pcmcache.rs`. In Shiloh this is the PCM cache of the 'QDMC' sound tracks (QDesign Music, 14
 * files: XS/72106–72108.mus, XS/80788.mus, XS/89487.amv and 9 XV movies incl. the New Game intro XV/64421.xmv = asset
 * 0xfba5) that `xf-prep` fills with the user's ffmpeg. The engine decodes those tracks itself (qdmc.h, `media::qdmc`),
 * so the cache entries (`load`, `store`, `is_fresh`) are not ported; what other modules use stays: the cache dir
 * (where the subtitle packs live, subs.h), the movie key, FNV-1a and the WAVE helpers.
 *
 * The cache dir: pcmCacheSetDir() (the front sets it, e.g. from the configuration); none otherwise (Shiloh's
 * `XF_CACHE` / platform user cache dir fallback does not apply in ScummVM).
 */

/** Sub-directory of the cache dir (bump when the layout changes). */
extern const char *const PCMCACHE_SUBDIR;

/** Use `p` as the cache dir from now on. */
void pcmCacheSetDir(const Common::Path &p);
/** The cache dir (pcmCacheSetDir), none if not set. */
Opt<Common::Path> pcmCacheDir();
/** `XV/64421.xmv` -> `xv/64421.xmv` (parent directory name + file name, lower case). */
Common::String pcmCacheKey(const Common::Path &movie);
/** FNV-1a, 64 bit. */
uint64 fnv64(const byte *b, uint len);
/** (wav, json) paths of an entry. */
void pcmCachePaths(const Common::Path &dir, const Common::String &key, Common::Path &wav, Common::Path &json);
/** RIFF WAVE, 16-bit PCM. */
Bytes wavBytes(const Pcm &p);
/** A 16-bit PCM RIFF WAVE (the chunks `fmt ` and `data`, others skipped). */
bool parseWav(const byte *b, uint len, Pcm &out);

} // End of namespace XFiles

#endif
