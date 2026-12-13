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
 */

#include "common/debug.h"
#include "common/endian.h"
#include "common/memstream.h"
#include "common/textconsole.h"
#include "common/substream.h"
#include "image/codecs/codec.h"

#include "riana/pict.h"

namespace Riana {

bool Picture::solid(int x, int y) const {
	if (x < 0 || y < 0 || x >= surface.w || y >= surface.h)
		return false;
	return mask.empty() || mask[y * surface.w + x];
}

static Graphics::PixelFormat rgb555() {
	return Graphics::PixelFormat(2, 5, 5, 5, 0, 10, 5, 0, 0);
}

static Common::Rect readRect(Common::SeekableReadStream &s) {
	Common::Rect r;
	r.top = s.readSint16BE();
	r.left = s.readSint16BE();
	r.bottom = s.readSint16BE();
	r.right = s.readSint16BE();
	return r;
}

/** Decode a DirectBitsRect or PackBitsRect opcode into a 16-bit surface. */
static bool decodeBits(Common::SeekableReadStream &s, bool direct, const Common::Rect &frame, Graphics::Surface &dst) {
	const Graphics::PixelFormat format = rgb555();
	if (direct)
		s.skip(4);
	const uint16 rowWord = s.readUint16BE();
	const uint rowBytes = rowWord & 0x3fff;
	const Common::Rect bounds = readRect(s);
	if (!direct && !(rowWord & 0x8000)) {
		warning("PICT: 1-bit bitmap");
		return false;
	}
	s.skip(2);
	const uint16 packType = s.readUint16BE();
	s.skip(4 + 4 + 4 + 2);
	const uint pixelSize = s.readUint16BE();
	const uint cmpCount = s.readUint16BE();
	s.skip(2 + 4 + 4 + 4);

	uint16 palette[256];
	memset(palette, 0, sizeof(palette));
	if (!direct) {
		s.skip(4);
		const uint16 flags = s.readUint16BE();
		const uint count = s.readUint16BE() + 1;
		for (uint i = 0; i < count; i++) {
			const uint16 value = s.readUint16BE();
			const byte r = s.readUint16BE() >> 8;
			const byte g = s.readUint16BE() >> 8;
			const byte b = s.readUint16BE() >> 8;
			palette[((flags & 0x8000) ? i : value) & 0xff] = format.RGBToColor(r, g, b);
		}
	}

	const Common::Rect srcRect = readRect(s), dstRect = readRect(s);
	s.skip(2);
	if (pixelSize != 8 && pixelSize != 16 && pixelSize != 32 && pixelSize != 4 && pixelSize != 1) {
		warning("PICT: pixel size %u", pixelSize);
		return false;
	}

	const bool packed = rowBytes >= 8 && packType != 1 && packType != 2;
	const uint unit = (direct && pixelSize == 16) ? 2 : 1;
	const uint lineBytes = (direct && pixelSize == 32 && packed) ? bounds.width() * cmpCount : rowBytes;
	Common::Array<byte> line(MAX<uint>(lineBytes, rowBytes) + 256);

	for (int y = bounds.top; y < bounds.bottom; y++) {
		if (packed) {
			const uint size = rowBytes > 250 ? s.readUint16BE() : s.readByte();
			Common::Array<byte> in(size);
			if (size && s.read(&in[0], size) != size)
				return false;
			uint o = 0;
			for (uint i = 0; i < size && o < lineBytes;) {
				const int8 c = (int8)in[i++];
				if (c == -128)
					continue;
				if (c >= 0) {
					uint n = (c + 1) * unit;
					while (n-- && i < size && o < line.size())
						line[o++] = in[i++];
				} else {
					for (int k = 0; k < 1 - c; k++)
						for (uint u = 0; u < unit && i + u < size && o < line.size(); u++)
							line[o++] = in[i + u];
					i += unit;
				}
			}
		} else if (s.read(&line[0], rowBytes) != rowBytes) {
			return false;
		}

		const int dy = y - srcRect.top + dstRect.top - frame.top;
		if (y < srcRect.top || y >= srcRect.bottom || dy < 0 || dy >= dst.h)
			continue;
		for (int x = srcRect.left; x < srcRect.right; x++) {
			const int sx = x - bounds.left, dx = x - srcRect.left + dstRect.left - frame.left;
			if (dx < 0 || dx >= dst.w || sx < 0 || sx >= bounds.width())
				continue;
			uint16 color;
			if (pixelSize == 16) {
				color = READ_BE_UINT16(&line[sx * 2]) & 0x7fff;
			} else if (pixelSize == 32) {
				const uint w = bounds.width(), skip = cmpCount == 4 ? w : 0;
				if (packed)
					color = format.RGBToColor(line[skip + sx], line[skip + w + sx], line[skip + 2 * w + sx]);
				else
					color = format.RGBToColor(line[sx * 4 + 1], line[sx * 4 + 2], line[sx * 4 + 3]);
			} else {
				const uint perByte = 8 / pixelSize;
				const byte b = line[sx / perByte] >> ((perByte - 1 - sx % perByte) * pixelSize);
				color = palette[b & ((1 << pixelSize) - 1)];
			}
			dst.setPixel(dx, dy, color);
		}
	}
	return true;
}

/** Decode a CompressedQuickTime opcode into a 16-bit surface. */
static bool decodeCompressed(Common::SeekableReadStream &s, const Common::Rect &frame, Graphics::Surface &dst) {
	const uint32 dataSize = s.readUint32BE();
	const int64 start = s.pos();
	s.skip(2 + 6 * 4);
	const int x0 = (int16)s.readUint16BE() - frame.left;
	s.skip(2);
	const int y0 = (int16)s.readUint16BE() - frame.top;
	s.skip(2 + 4);
	const uint32 matteSize = s.readUint32BE();
	s.skip(8 + 2 + 8 + 4);
	const uint32 maskSize = s.readUint32BE();
	s.skip(matteSize + maskSize);

	const int64 desc = s.pos();
	const uint32 descSize = s.readUint32BE();
	const uint32 tag = s.readUint32BE();
	s.skip(24);
	const uint16 width = s.readUint16BE();
	const uint16 height = s.readUint16BE();
	s.skip(8);
	const uint32 imageSize = s.readUint32BE();
	s.skip(34);
	const uint16 depth = s.readUint16BE();
	s.seek(desc + descSize);

	Image::Codec *codec = Image::createQuickTimeCodec(tag, width, height, depth);
	if (!codec)
		return false;
	Common::SeekableSubReadStream data(&s, s.pos(), s.pos() + imageSize);
	const Graphics::Surface *image = codec->decodeFrame(data);
	if (image) {
		Graphics::Surface *conv = image->convertTo(rgb555(), codec->getPalette());
		for (int y = 0; y < conv->h; y++)
			for (int x = 0; x < conv->w; x++)
				if (x0 + x >= 0 && x0 + x < dst.w && y0 + y >= 0 && y0 + y < dst.h)
					dst.setPixel(x0 + x, y0 + y, conv->getPixel(x, y));
		conv->free();
		delete conv;
	}
	delete codec;
	s.seek(start + dataSize);
	s.skip(s.pos() & 1);
	return image != nullptr;
}

bool decodePicture(const Common::Array<byte> &data, const Graphics::PixelFormat &format, bool transparent, Picture &out) {
	if (data.size() < 34)
		return false;
	const uint32 size = MIN<uint32>(READ_BE_UINT32(&data[16]), data.size() - 20);
	// The size field, then the frame.
	if (size < 10)
		return false;
	Common::Array<byte> pict(size);
	memcpy(&pict[0], &data[20], size);
	// The decoder takes a size of 0 as a sign of a file header.
	if (READ_BE_UINT16(&pict[0]) == 0)
		pict[1] = 1;

	Common::MemoryReadStream s(&pict[0], size);
	s.skip(2);
	const Common::Rect frame = readRect(s);
	if (frame.isEmpty())
		return false;

	Graphics::Surface raw;
	raw.create(frame.width(), frame.height(), rgb555());
	bool drawn = false, compressed = false, done = false;
	while (!done && s.pos() + 2 <= s.size()) {
		const uint16 op = s.readUint16BE();
		switch (op) {
		case 0x0000: // NOP
		case 0x001e: // DefHilite
			break;
		case 0x0011: // Version
			s.skip(2);
			break;
		case 0x0c00: // Header
			s.skip(24);
			break;
		case 0x0001: // Clip
			s.skip((s.readUint16BE() - 2 + 1) & ~1);
			break;
		case 0x00a0: // ShortComment
			s.skip(2);
			break;
		case 0x00a1: // LongComment
			s.skip(2);
			s.skip((s.readUint16BE() + 1) & ~1);
			break;
		case 0x0098: // PackBitsRect
		case 0x009a: // DirectBitsRect
			// After a compressed picture, this is only a text for systems without QuickTime.
			if (compressed)
				done = true;
			else if (decodeBits(s, op == 0x009a, frame, raw))
				drawn = true;
			else
				done = true;
			s.skip(s.pos() & 1);
			break;
		case 0x8200: // CompressedQuickTime
			if (decodeCompressed(s, frame, raw))
				drawn = compressed = true;
			else
				done = true;
			break;
		case 0x00ff:
			done = true;
			break;
		default:
			if (!compressed)
				warning("PICT: opcode %04x", op);
			done = true;
		}
	}

	Graphics::Surface *conv = raw.convertTo(format);
	out.surface.free();
	out.surface.copyFrom(*conv);
	conv->free();
	delete conv;
	out.mask.clear();
	if (transparent) {
		out.mask.resize(raw.w * raw.h);
		const uint32 key = raw.getPixel(0, 0);
		for (int y = 0; y < raw.h; y++)
			for (int x = 0; x < raw.w; x++)
				out.mask[y * raw.w + x] = raw.getPixel(x, y) != key;
	}
	raw.free();
	if (!drawn)
		warning("PICT: nothing drawn");
	return drawn;
}

} // End of namespace Riana
