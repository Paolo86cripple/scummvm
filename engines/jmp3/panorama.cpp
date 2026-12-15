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
#include "common/memstream.h"
#include "common/textconsole.h"
#include "image/jpeg.h"

#include "jmp3/detection.h"
#include "jmp3/panorama.h"

namespace JMP3 {

bool NodeArchive::open(const Common::Path &name) {
	close();
	if (!_file.open(name))
		return false;
	_name = name;
	uint32 count = _file.readUint32LE();
	if (count > 100000) {
		close();
		return false;
	}
	for (uint32 i = 0; i < count; i++) {
		Entry e;
		e.offset = _file.readUint32LE();
		e.size = _file.readUint32LE();
		e.id = _file.readUint32LE();
		e.extra = _file.readUint32LE();
		e.flags = _file.readUint32LE();
		_entries.push_back(e);
	}
	debugC(1, kDebugGeneral, "%s: %d entries", name.toString().c_str(), count);
	return true;
}

void NodeArchive::close() {
	_file.close();
	_entries.clear();
	_name = Common::Path();
}

bool NodeArchive::hasNode(int node) const {
	for (const Entry &e : _entries)
		if ((e.id & 0xffff) == (uint32)node)
			return true;
	return false;
}

Graphics::Surface *NodeArchive::loadPanorama(int node, const Graphics::PixelFormat &format, Entry &entry) {
	for (const Entry &e : _entries) {
		if ((e.id & 0xffff) != (uint32)node)
			continue;
		entry = e;
		_file.seek(e.offset);
		Common::SeekableReadStream *s = _file.readStream(e.size);
		if (!s)
			return nullptr;
		Image::JPEGDecoder jpeg;
		jpeg.setOutputPixelFormat(format);
		bool ok = jpeg.loadStream(*s);
		delete s;
		if (!ok || !jpeg.getSurface())
			return nullptr;
		return jpeg.getSurface()->convertTo(format);
	}
	return nullptr;
}

Graphics::Surface *NodeArchive::loadSprite(int key, const Graphics::PixelFormat &format, Entry &entry) {
	for (const Entry &e : _entries) {
		if ((e.id & 0xffff) != (uint32)key || key < 1000)
			continue;
		_file.seek(e.offset);
		Common::SeekableReadStream *s = _file.readStream(e.size);
		if (!s)
			return nullptr;
		Image::JPEGDecoder jpeg;
		jpeg.setOutputPixelFormat(format);
		bool ok = jpeg.loadStream(*s);
		delete s;
		if (!ok || !jpeg.getSurface())
			return nullptr;
		entry = e;
		return jpeg.getSurface()->convertTo(format);
	}
	return nullptr;
}

static const float kDegToRad = 0.017453292519943295f;
static const float kRadToDeg = 57.29577951308232f;

static void mul(float out[3][3], const float a[3][3], const float b[3][3]) {
	float r[3][3];
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++)
			r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
	memcpy(out, r, sizeof(r));
}

static void turn(float m[3][3], int axis, float degrees) {
	const float c = cosf(degrees * kDegToRad), s = sinf(degrees * kDegToRad);
	const float rx[3][3] = {{1, 0, 0}, {0, c, -s}, {0, s, c}};
	const float ry[3][3] = {{c, 0, s}, {0, 1, 0}, {-s, 0, c}};
	const float rz[3][3] = {{c, -s, 0}, {s, c, 0}, {0, 0, 1}};
	mul(m, m, axis == 0 ? rx : axis == 1 ? ry : rz);
}

void PanoramaView::setCamera(float yaw, float pitch, float tiltX, float tiltZ, float rockX, float rockZ) {
	const float identity[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	memcpy(_m, identity, sizeof(_m));
	turn(_m, 1, 90 + tiltZ);
	turn(_m, 0, tiltX);
	turn(_m, 1, yaw - 90);
	turn(_m, 0, -pitch + rockX); // positive pitch looks down
	turn(_m, 2, rockZ);
}

void PanoramaView::setFov(float fov) {
	_focal = (kViewWidth / 2) / tanf(fov * 0.5f * kDegToRad);
}

void PanoramaView::viewToPano(int x, int y, int &px, int &py) const {
	const float f = _focal;
	const float v[3] = {x - kViewWidth / 2 + 0.5f, y - kViewHeight / 2 + 0.5f, f};
	float d[3];
	for (int i = 0; i < 3; i++)
		d[i] = _m[i][0] * v[0] + _m[i][1] * v[1] + _m[i][2] * v[2];
	float lon = atan2f(d[0], d[2]) * kRadToDeg + 180.0f;
	const float lat = atan2f(d[1], sqrtf(d[0] * d[0] + d[2] * d[2])) * kRadToDeg;
	if (lon < 0)
		lon += 360.0f;
	px = CLIP<int>((int)(lon * kPanoWidth / 360.0f), 0, kPanoWidth - 1);
	py = CLIP<int>((int)((lat + 90.0f) * kPanoHeight / 180.0f), 0, kPanoHeight - 1);
}

bool PanoramaView::panoToView(int px, int py, int &x, int &y) const {
	const float lon = (px * 360.0f / kPanoWidth - 180.0f) * kDegToRad;
	const float lat = (py * 180.0f / kPanoHeight - 90.0f) * kDegToRad;
	const float d[3] = {sinf(lon) * cosf(lat), sinf(lat), cosf(lon) * cosf(lat)};
	float v[3];
	for (int i = 0; i < 3; i++)
		v[i] = _m[0][i] * d[0] + _m[1][i] * d[1] + _m[2][i] * d[2];
	if (v[2] <= 0.001f)
		return false;
	const float f = _focal;
	x = (int)(kViewWidth / 2 + CLIP(f * v[0] / v[2], -10000.0f, 10000.0f));
	y = (int)(kViewHeight / 2 + CLIP(f * v[1] / v[2], -10000.0f, 10000.0f));
	return true;
}

void PanoramaView::render(const Graphics::Surface &pano, Graphics::Surface &dst, int dstX, int dstY) const {
	assert(pano.format == dst.format);
	const int bpp = dst.format.bytesPerPixel;
	const float f = _focal;
	const int pw = pano.w, ph = pano.h;

	for (int y = 0; y < kViewHeight; y++) {
		const float vy = y - kViewHeight / 2 + 0.5f;
		float row[3];
		for (int i = 0; i < 3; i++)
			row[i] = _m[i][1] * vy + _m[i][2] * f;
		byte *out = (byte *)dst.getBasePtr(dstX, dstY + y);
		for (int x = 0; x < kViewWidth; x++) {
			float vx = x - kViewWidth / 2 + 0.5f;
			const float dx = row[0] + _m[0][0] * vx, dy = row[1] + _m[1][0] * vx, dz = row[2] + _m[2][0] * vx;
			float lon = atan2f(dx, dz) * kRadToDeg + 180.0f;
			const float lat = atan2f(dy, sqrtf(dx * dx + dz * dz)) * kRadToDeg;
			if (bpp == 4) {
				// Bilinear: wrap across the 0/360 seam, clamp at the poles.
				float fx = lon * pw / 360.0f - 0.5f;
				float fy = CLIP<float>((lat + 90.0f) * ph / 180.0f - 0.5f, 0.0f, ph - 1.001f);
				int x0 = (int)floorf(fx);
				int y0 = (int)fy;
				uint32 wx = (uint32)((fx - x0) * 256.0f);
				uint32 wy = (uint32)((fy - y0) * 256.0f);
				x0 = ((x0 % pw) + pw) % pw;
				int x1 = x0 + 1 == pw ? 0 : x0 + 1;
				const byte *r0 = (const byte *)pano.getBasePtr(0, y0);
				const byte *r1 = (const byte *)pano.getBasePtr(0, y0 + 1);
				const byte *a = r0 + x0 * 4, *b = r0 + x1 * 4, *c = r1 + x0 * 4, *d = r1 + x1 * 4;
				for (int k = 0; k < 4; k++) {
					uint32 top = a[k] * (256 - wx) + b[k] * wx;
					uint32 bot = c[k] * (256 - wx) + d[k] * wx;
					out[k] = (byte)((top * (256 - wy) + bot * wy) >> 16);
				}
			} else {
				int px = CLIP<int>((int)(lon * pw / 360.0f), 0, pw - 1);
				int py = CLIP<int>((int)((lat + 90.0f) * ph / 180.0f), 0, ph - 1);
				const byte *in = (const byte *)pano.getBasePtr(px, py);
				if (bpp == 2)
					*(uint16 *)out = *(const uint16 *)in;
				else
					memcpy(out, in, bpp);
			}
			out += bpp;
		}
	}
}

} // End of namespace JMP3
