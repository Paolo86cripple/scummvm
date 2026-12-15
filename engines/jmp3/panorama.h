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

#ifndef JMP3_PANORAMA_H
#define JMP3_PANORAMA_H

#include "common/array.h"
#include "common/file.h"
#include "common/path.h"
#include "graphics/pixelformat.h"
#include "graphics/surface.h"

namespace JMP3 {

/**
 * <code>nodes.arc: u32 count, then count x {offset, size, id, extra, flags}.
 * Every entry is a JPEG. A low half of the id below 1000 is the 1536x768
 * equirectangular panorama of that node; the high half of the id and the low
 * half of extra tilt its horizon (degrees). Other entries are sprites
 * (id = x << 16 | state * 1000 + node, extra = frames << 16 | y).
 */
class NodeArchive {
public:
	struct Entry {
		uint32 offset, size, id, extra, flags;
	};

	bool open(const Common::Path &name);
	void close();
	bool isOpen() const { return _file.isOpen(); }
	const Common::Path &name() const { return _name; }
	const Common::Array<Entry> &entries() const { return _entries; }
	bool hasNode(int node) const;
	/** Decode node <node>'s panorama into a new surface in <format>; <entry> gets its record. */
	Graphics::Surface *loadPanorama(int node, const Graphics::PixelFormat &format, Entry &entry);
	/** Decode the overlay sprite with key <key> (state * 1000 + node); <entry> gets its record. */
	Graphics::Surface *loadSprite(int key, const Graphics::PixelFormat &format, Entry &entry);

private:
	Common::File _file;
	Common::Path _name;
	Common::Array<Entry> _entries;
};

enum {
	kPanoWidth = 1536,
	kPanoHeight = 768,
	kViewWidth = 640,
	kViewHeight = 280,
	kViewX = 0,
	kViewY = 64
};

/**
 * Rectilinear view of an equirectangular panorama, 640x280 at 90 degrees
 * horizontal field of view (Legacy.exe pano parameters at 0x456d50).
 * Angles follow Legacy.exe: yaw in degrees, the panorama column is
 * (yaw + 180) * 1536 / 360; pitch in degrees, positive looks down,
 * clamped to [-80, 60] like FUN_00415220.
 */
class PanoramaView {
public:
	static const int kMinPitch = -80;
	static const int kMaxPitch = 60;

	/**
	 * FUN_00402100's camera: the view turned by yaw and pitch, inside a
	 * panorama that was shot with its horizon tilted by tiltX and tiltZ
	 * degrees; the rocking turns it further about the view axes.
	 */
	void setCamera(float yaw, float pitch, float tiltX = 0, float tiltZ = 0, float rockX = 0, float rockZ = 0);
	/**
	 * <fov> is the horizontal field of view in degrees; the time-jump warp
	 * widens it to 179. It applies to render() and both conversions.
	 */
	void setFov(float fov);
	void render(const Graphics::Surface &pano, Graphics::Surface &dst, int dstX, int dstY) const;
	/** Panorama pixel under view pixel (x, y). */
	void viewToPano(int x, int y, int &px, int &py) const;
	/** View pixel of a panorama pixel; false behind the camera. */
	bool panoToView(int px, int py, int &x, int &y) const;

private:
	float _m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; // x right, y down, z forward
	float _focal = kViewWidth / 2; // a 90 degree view
};

} // End of namespace JMP3

#endif
