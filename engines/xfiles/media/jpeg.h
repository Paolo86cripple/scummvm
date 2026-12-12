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
 * Portions ported from jpeg-decoder 0.3.2 (https://github.com/image-rs/jpeg-decoder), the JPEG decoder Shiloh
 * (https://github.com/Asterber/shiloh, commit e3dfde0) uses, licensed MIT OR Apache-2.0:
 *
 *   Copyright (c) 2016 The jpeg-decoder Developers
 *
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
 *   documentation files (the "Software"), to deal in the Software without restriction, including without limitation
 *   the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to the following conditions:
 *   The above copyright notice and this permission notice shall be included in all copies or substantial portions of
 *   the Software.
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
 *   WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS
 *   OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 *   OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Changed: translated from Rust to C++ for ScummVM; only the sequential (baseline / extended) Huffman process is
 * ported; the SSSE3 IDCT and YCbCr conversion that Shiloh runs on x86 are emulated in portable code.
 */

#ifndef XFILES_MEDIA_JPEG_H
#define XFILES_MEDIA_JPEG_H

#include "xfiles/util.h"

namespace XFiles {

/**
 * The JPEG decoder of Shiloh's 'jpeg' / 'mjpa' movie samples and QuickTime-JPEG pictures (the `jpeg-decoder` crate,
 * 0.3.2, `default-features = false`): `Decoder::new(data).decode()` + `info()`. Output is the crate's on x86-64 (its
 * SSSE3 IDCT and colour conversion, emulated here), pixel for pixel.
 */
enum JpegPixelFormat {
	kJpegL8,
	kJpegL16,
	kJpegRGB24,
	kJpegCMYK32
};

struct JpegInfo {
	uint16 width;
	uint16 height;
	JpegPixelFormat pixelFormat;
	JpegInfo() : width(0), height(0), pixelFormat(kJpegL8) {}
};

/** Decode one JPEG image: interleaved pixels (1 byte per pixel for L8, 3 for RGB24, 4 for CMYK32). False (err
 * set) on a malformed or unsupported image (progressive, lossless, hierarchical, arithmetic coding). */
bool jpegDecode(const byte *data, uint len, Bytes &pixels, JpegInfo &info, Common::String *err = nullptr);

} // End of namespace XFiles

#endif
