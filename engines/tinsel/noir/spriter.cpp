/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 * Spriter - 3D Renderer
 */

#include <cmath>
#include "tinsel/noir/spriter.h"

#include "tinsel/handle.h"
#include "tinsel/sysvar.h"
#include "tinsel/tinsel.h"

#include "common/debug.h"
#ifdef ENABLE_EVENTRECORDER
#include "common/config-manager.h"
#endif
#include "common/memstream.h"
#include "common/textconsole.h"
#include "common/rect.h"
#include "common/str.h"
#include "common/file.h"

#include "math/quat.h"

#if defined(USE_TINYGL)
#include "graphics/tinygl/tinygl.h"
#include "graphics/tinygl/zgl.h"
#endif

namespace Tinsel {

#define PALETTE_COUNT 22
#define TEXTURE_COUNT 4
#define MERGE_VERTICES_OFFSET 0.1f // TODO: find the proper ratio, this one is perhaps too big?

static float ConvertAngle(uint32 angle) {
	return ((float(angle & 0xfff) / 4096.0f) * 360.0f);
}

Spriter::Spriter() {
	_textureGenerated = false;
	_trackBounds = false;
	_sequenceGeneration = 0;
	_completedSequences = 0;
	_modelMain.startFrame = 0;
	_animId = 0;
	_animSpeed = 0;
	_animDelay = 0;
	_animDelayMax = 1;
	_modelIdle = true;
	_direction = 0;
	_turnStartDirection = 0;
	_turnStep = 0;
	_turnRemaining = 0;
	_baseAnimationCount = 0;
	_animShadow.overlay = false;
	_lightType = 1;
	_renderPass = DRAW_ALL;
	_lightFrames = 0;
}

Spriter::~Spriter() {
#if defined(USE_TINYGL)
	if (_textureGenerated) {
		tglDeleteTextures(TEXTURE_COUNT, _texture);
	}
#endif
}

const Math::Matrix4& Spriter::MatrixCurrent() const {
	return _currentMatrix->top();
}

void Spriter::MatrixReset() {
	_currentMatrix->clear();

	Math::Matrix4 m;
	_currentMatrix->push(m);
}

void Spriter::MatrixPop() {
	_currentMatrix->pop();
}

void Spriter::MatrixPush() {
	_currentMatrix->push(_currentMatrix->top());
}

void Spriter::MatrixTranslate(float x, float y, float z) {
	Math::Vector3d v {x,y,z};
	_currentMatrix->top().translate(v);
}

void Spriter::MatrixScale(float x, float y, float z) {
	Math::Matrix4 m;
	m.setValue(0, 0, x);
	m.setValue(1, 1, y);
	m.setValue(2, 2, z);
	_currentMatrix->top() = _currentMatrix->top() * m;
}

void Spriter::MatrixRotateX(float angle) {
	Math::Matrix4 &m = _currentMatrix->top();
	m = m * Math::Quaternion::xAxis(angle).toMatrix();
}

void Spriter::MatrixRotateY(float angle) {
	Math::Matrix4 &m = _currentMatrix->top();
	m = m * Math::Quaternion::yAxis(angle).toMatrix();
}

void Spriter::MatrixRotateZ(float angle) {
	Math::Matrix4 &m = _currentMatrix->top();
	m = m * Math::Quaternion::zAxis(angle).toMatrix();
}

void Spriter::SetViewport(int ap) {
	_view.viewport.ap = ap;

	int ratio = ((_view.screenRect.right - _view.screenRect.left) << 12) / ap;
	_view.viewport.width = ratio;
	_view.viewport.height = ratio;

	_view.viewport.ap = (ap + 1800) / 3600;

	_view.viewport.rect = _view.viewRect;
}

void Spriter::Init(int width, int height) {
	_currentMatrix = &_modelMatrix;
	_meshShadow.resize(50);

	_view.screenRect.left   = 0;
	_view.screenRect.top    = 0;
	_view.screenRect.right  = width;
	_view.screenRect.bottom = height;

	_view.centerX = width / 2;
	_view.centerY = height / 2;

	_view.viewRect.left   = -_view.centerX;
	_view.viewRect.top    = -_view.centerY;
	_view.viewRect.right  =  _view.screenRect.right  - _view.screenRect.left - _view.centerX - 1;
	_view.viewRect.bottom =  _view.screenRect.bottom - _view.screenRect.top  - _view.centerY;

	SetViewport(306030);
}

void Spriter::SetCamera(int rotX, int rotY, int rotZ, int posX, int posY, int posZ, int cameraAp) {
	_view.position.set(posX * 0.01f, posY * 0.01f, posZ * 0.01f);
	_view.rotation.set(ConvertAngle(rotX), ConvertAngle(rotY), ConvertAngle(rotZ));

	SetViewport(cameraAp);

	_modelIdle = true;
}

void Spriter::SetLight(int type, int posX, int posY, int posZ) {
	_lightType = type;
	_lightPosition.set(posX * 0.01f, posY * 0.01f, posZ * 0.01f);
	debug(1, "Spriter::SetLight: type %d pos (%d,%d,%d)", type, posX, posY, posZ);
}

void Spriter::TransformSceneXYZ(int x, int y, int z, int& xOut, int& yOut) {
	TransformSceneXYZChecked(x, y, z, xOut, yOut);
}

bool Spriter::TransformSceneXYZChecked(int x, int y, int z, int &xOut, int &yOut) {
	MatrixReset();
	MatrixRotateX(_view.rotation.x());
	MatrixRotateY(_view.rotation.y());
	MatrixRotateZ(_view.rotation.z());
	MatrixTranslate(-_view.position.x(), -_view.position.y(), -_view.position.z());
	MatrixTranslate((float)x / 100.0f, (float)y / 100.0f, (float)z / 100.0f);

	Math::Vector3d v(0,0,0);

	MatrixCurrent().transform(&v, true);

	// Perspective divide matching RenderModel's TinyGL frustum
	// (-1..1 horizontal, +/-screenHeight/screenWidth vertical — a
	// uniform focal factor of screenWidth/2 on both axes; camera-space
	// +y is screen-down, so no extra sign flip).
	float depth = v.z();
	const bool validDepth = depth >= 0.1f;
	if (depth < 0.1f)
		depth = 0.1f;

	float focal = (float)(_view.screenRect.right - _view.screenRect.left) * 0.5f;

	const float sx = v.x() / depth * focal;
	const float sy = v.y() / depth * focal;
	if (!std::isfinite(sx) || !std::isfinite(sy)) {
		xOut = yOut = 0;
		return false;
	}
	// PC 40A948 rounds signed screen offsets before adding the centre.
	xOut = _view.centerX + (int)std::round(CLIP<float>(sx, -1000000000.0f, 1000000000.0f));
	yOut = _view.centerY + (int)std::round(CLIP<float>(sy, -1000000000.0f, 1000000000.0f));
	// PC approximation of the PS1's masked RTPS flags: reject clipped depth
	// and saturated projected coordinates. Playfield bounds are separate.
	return validDepth && xOut >= -2048 && xOut <= 2046 && yOut >= -2048 && yOut <= 2046;
}

bool Spriter::ScreenToSceneGround(int x, int y, int groundY, int &xOut, int &zOut) {
	MatrixReset();
	MatrixRotateX(_view.rotation.x());
	MatrixRotateY(_view.rotation.y());
	MatrixRotateZ(_view.rotation.z());
	MatrixTranslate(-_view.position.x(), -_view.position.y(), -_view.position.z());
	Math::Matrix4 inverse = MatrixCurrent();
	inverse.invertAffineOrthonormal();
	const float focal = (_view.screenRect.right - _view.screenRect.left) * 0.5f;
	Math::Vector3d origin(0, 0, 0), ray((x - _view.centerX) / focal, (y - _view.centerY) / focal, 1);
	inverse.transform(&origin, true);
	inverse.transform(&ray, false);
	if (fabs(ray.y()) < 1e-9)
		return false; // Ray parallel to the fixed-Y plane.
	const double depth = (groundY / 100.0 - origin.y()) / ray.y();
	const double mx = (origin.x() + depth * ray.x()) * 100.0;
	const double mz = (origin.z() + depth * ray.z()) * 100.0;
	if (depth < 0.1 || !std::isfinite(mx) || !std::isfinite(mz) ||
		mx < -2147483647.0 || mx > 2147483647.0 || mz < -2147483647.0 || mz > 2147483647.0)
		return false;
	xOut = (int)round(mx);
	zOut = (int)round(mz);
	return true;
}

void Spriter::LoadH(const Common::String& modelName) {
	Common::String filename = modelName + ".h";

	Common::File f;
	f.open(Common::Path(filename));

	while(!f.eos()) {
		Common::String line = f.readLine();
		if (!line.hasPrefix("#define")) {
			continue;
		}
		line.erase(0, 8); // remove "#define "

		size_t underscorePos = line.findFirstOf('_');

		AnimationInfo *anim = nullptr;

		Common::String name = line.substr(0, underscorePos);

		line.erase(0, name.size() + 1); // remove the underscore too

		if (name.hasPrefix("SHADOW")) {
			anim = &_animShadow;
		} else {
			for (Common::Array<AnimationInfo>::iterator it = _animMain.begin(); it != _animMain.end(); ++it) {
				if (it->name.equals(name)) {
					anim = it;
					break;
				}
			}

			if (anim == nullptr) {
				AnimationInfo tempAnim {};
				tempAnim.name = name;
				_animMain.push_back(tempAnim);
				anim = &_animMain.back();
			}
		}

		size_t spacePos = line.findFirstOf(' ');
		Common::String sub = line.substr(0, spacePos);
		auto val = atoi(line.substr(spacePos).c_str());

		if (sub.equals("MESH_NUM")) {
			anim->meshNum = val;
		} else if (sub.equals("SCALE_NUM")) {
			anim->scaleNum = val;
		} else if (sub.equals("TRANSLATE_NUM")) {
			anim->translateNum = val;
		} else if (sub.equals("ROTATE_NUM")) {
			anim->rotateNum = val;
		}
	}
}

void Spriter::LoadGBL(const Common::String& modelName) {
	Common::String filename = modelName + ".gbl";

	Common::File f;
	f.open(Common::Path(filename));

	while(!f.eos()) {
		Common::String line = f.readLine();
		if (!line.hasPrefix("#define")) {
			continue;
		}
		line.erase(0, 8); // remove "#define "

		size_t underscorePos = line.findFirstOf('_');

		AnimationInfo *anim = nullptr;
		MeshInfo *mesh = nullptr;

		Common::String name = line.substr(0, underscorePos);

		line.erase(0, name.size() + 1); // remove the underscore too

		uint meshId = 0;
		if (name.hasPrefix("SHADOW")) {
			anim = &_animShadow;
			meshId = atoi(name.substr(6).c_str());
			assert(meshId < _meshShadow.size());
			mesh = &_meshShadow[meshId];
		} else {
			for (Common::Array<AnimationInfo>::iterator it = _animMain.begin(); it != _animMain.end(); ++it) {
				if (it->name.equals(name)) {
					anim = it;
					break;
				}
			}
			mesh = &_meshMain;
		}

		assert(anim != nullptr);
		assert(mesh != nullptr);

		size_t spacePos = line.findFirstOf(' ');
		Common::String sub = line.substr(0, spacePos);
		auto val = atoi(line.substr(spacePos).c_str());

		if (sub.equals("MESH_TABLES")) {
			mesh->meshTables = val;
		} else if (sub.equals("MESH_TABLES_hunk")) {
			mesh->meshTablesHunk = val;
		} else if (sub.equals("RENDER_PROGRAM")) {
			mesh->program = val;
		} else if (sub.equals("RENDER_PROGRAM_hunk")) {
			mesh->programHunk = val;
		} else if (sub.equals("TRANSLATE_TABLES")) {
			anim->translateTables = val;
		} else if (sub.equals("TRANSLATE_TABLES_hunk")) {
			anim->translateTablesHunk = val;
		} else if (sub.equals("ROTATE_TABLES")) {
			anim->rotateTables = val;
		} else if (sub.equals("ROTATE_TABLES_hunk")) {
			anim->rotateTablesHunk = val;
		} else if (sub.equals("SCALE_TABLES")) {
			anim->scaleTables = val;
		} else if (sub.equals("SCALE_TABLES_hunk")) {
			anim->scaleTablesHunk = val;
		}
	}
}

#define kPIFF 0x46464950
#define kRBHF 0x46484252
#define kRBHH 0x48484252
#define kBODY 0x59444f42
#define kRELC 0x434c4552

void Spriter::LoadRBH(const Common::String& modelName, Hunks& hunks) {
	Common::String filename = modelName + ".rbh";

	Common::File f;
	f.open(Common::Path(filename));

	uint tag = f.readUint32LE();
	assert(tag == kPIFF);
	uint fileSize = f.readUint32LE();

	tag = f.readUint32LE();
	assert(tag == kRBHF);
	tag = f.readUint32LE();
	assert(tag == kRBHH);
	uint headerSize = f.readUint32LE();
	uint entriesCount = headerSize / 12;

	hunks.resize(entriesCount);
	for (Hunks::iterator it = hunks.begin(); it != hunks.end(); ++it) {
		f.skip(4); // pointer to data
		it->size = f.readUint32LE();
		it->flags = f.readUint16LE();
		f.skip(2); // padding
		it->data.resize(it->size);
	}

	uint entryIdx = 0;
	while (f.pos() < fileSize) {
		tag = f.readUint32LE();
		uint size = f.readUint32LE();
		if (tag == kBODY) {
			f.read(hunks[entryIdx].data.data(), size);
			++entryIdx;
		} else if (tag == kRELC) {
			uint srcIdx = f.readUint32LE();
			uint dstIdx = f.readUint32LE();
			f.skip(size - 8); // ScummVM's implementation does not need to read the offsets for relocation
			hunks[srcIdx].mappingIdx.push_back(dstIdx);
		} else {
			assert(false);
		}
	}
}

void Spriter::LoadVMC(const Common::String& textureName) {
	Common::String filename = textureName + ".vmc";

	Common::File f;
	f.open(Common::Path(filename));

	int16 buffer[4];

	_textureData.resize(4 * 256 * 256);

	while (true) {
		buffer[0] = f.readSint16LE();
		buffer[1] = f.readSint16LE();
		buffer[2] = f.readSint16LE();
		buffer[3] = f.readSint16LE();

		if ((buffer[3] | buffer[0] | buffer[2] | buffer[1]) == 0) break;

		int a = buffer[1];
		int size1 = buffer[2];
		int b = buffer[0];
		int size2 = buffer[3];

		int size = size2 * size1 * 2;

		uint texId = (((a >> 8) & 0xfffU) * 16 + ((b >> 7) & 0xffffU)) & 0xffff;
		if (texId > 3) {
			return;
		}
		uint aAdj = a & 0xff;
		if (a < 0) {
			aAdj = uint(-int(-a & 0xffU));
		}
		uint bAdj = b & 0x7f;
		if (b < 0) {
			bAdj = uint(-int(-b & 0x7fU));
		}

		uint pos = ((((aAdj & 0x1ff) * 128 + (bAdj & 0xffff)) & 0xffff) * 2) + (texId * 65536);

		f.read(_textureData.data() + pos, size);
	}

	UpdateTextures();
}

void Spriter::UpdateTextures() {
#if defined(USE_TINYGL)
	if (_textureGenerated) {
		tglDeleteTextures(TEXTURE_COUNT, _texture);
	}

	tglGenTextures(TEXTURE_COUNT, _texture);
	Common::Array<uint8> tex(256*256*3);

	bool hasPalette = _palette.size() > 0;

	for (uint i = 0; i < TEXTURE_COUNT; ++i) {
		for (uint j = 0; j < 256 * 256; ++j) {
			uint32 index = _textureData[(i * 65536) + j];
			if (hasPalette) {
				// Carry the eight-bit authored index through the RGB565 raster:
				// five bits in red and three in blue, centred within each bin.
				// Green carries the interpolated palette row; ResolvePalette
				// replaces these temporary values before the next scene object.
				tex[(j * 3) + 0] = (index & 0xf8) + 4;
				tex[(j * 3) + 1] = 255;
				tex[(j * 3) + 2] = ((index & 7) << 5) + 16;
			} else {
				tex[(j * 3) + 0] = index;
				tex[(j * 3) + 1] = index;
				tex[(j * 3) + 2] = index;
			}
		}
		tglBindTexture(TGL_TEXTURE_2D, _texture[i]);
		tglTexImage2D(TGL_TEXTURE_2D, 0, TGL_RGB, 256, 256, 0, TGL_RGB, TGL_UNSIGNED_BYTE, tex.data());
		tglTexParameteri(TGL_TEXTURE_2D, TGL_TEXTURE_WRAP_S, TGL_REPEAT);
		tglTexParameteri(TGL_TEXTURE_2D, TGL_TEXTURE_WRAP_T, TGL_REPEAT);
		tglTexParameteri(TGL_TEXTURE_2D, TGL_TEXTURE_MAG_FILTER, TGL_NEAREST);
		tglTexParameteri(TGL_TEXTURE_2D, TGL_TEXTURE_MIN_FILTER, TGL_NEAREST);
		tglBindTexture(TGL_TEXTURE_2D, 0);
	}
#endif
	_textureGenerated = true;
}

void Spriter::SetPalette(SCNHANDLE hPalette) {
	const
	uint32 paletteHeaderSize = 2 + 2;
	uint32 paletteBodySize = PALETTE_COUNT * 256 * sizeof(uint16);

	Common::MemoryReadStream s(_vm->_handle->LockMem(hPalette), paletteHeaderSize + paletteBodySize);

	uint zero = s.readUint16LE();
	uint size = s.readUint16LE();

	if (zero == 0 && size == paletteBodySize) {
		_palette.resize(PALETTE_COUNT * 256);
		for (uint i = 0; i < _palette.size(); ++i)
			_palette[i] = s.readUint16LE();

		UpdateTextures();
	} else {
		warning("unknown palette data");
	}
}

void Spriter::SetSequence(uint animId, uint delay) {
	assert(animId < _animMain.size());

	++_sequenceGeneration;
	_animId = animId;

	if ((!_modelIdle) && (delay != 0)) {
		_modelMain.startFrame = -1;
		_modelMain.time = 0;
		_animDelay = delay;
		_animDelayMax = delay;
		if (!SetEndFrame(_modelMain, _animMain[animId], 0)) {
			error("Spr_SetSeq: Could not set end frame");
		}
	} else {
		// Immediate start: discard any transition delay left over from a
		// previous delayed SetSequence, or the new sequence advances at
		// tDelta / _animDelayMax until the stale counter runs out.
		_animDelay = 0;
		_turnRemaining = 0;
#ifdef ENABLE_EVENTRECORDER
		if (ConfMan.hasKey("noir_test_route"))
			debug(1, "Noir turn reset: sequence %u immediate 1 remaining %u", animId, _turnRemaining);
#endif
		_modelMain.time = 0;
		if (!SetStartFrame(_modelMain, _animMain[animId], 0)) {
			error("Spr_SetSeq: Could not set start frame");
		}
		if (!SetEndFrame(_modelMain, _animMain[animId], _animMain[animId].maxFrame != 0)) {
			error("Spr_SetSeq: Could not set end frame");
		}
	}

	debug(1, "Spriter::SetSequence: anim %u (%s) maxFrame %u delay %u",
		animId, _animMain[animId].name.c_str(), _animMain[animId].maxFrame, delay);
}

Common::Rect Spriter::Draw(int direction, int x, int y, int z, int tDelta) {
	if (_modelIdle) {
		_modelIdle = false;
		_direction = direction;
	}

	_modelMain.position.set((float)x * 0.01f, (float)y * 0.01f, (float)z * 0.01f);
	_modelMain.scale.set(1.0f, 1.0f, 1.0f);

	if ((_animMain[_animId].maxFrame < 2) && (_modelMain.startFrame != -1)) {
		_modelMain.time = 0;
		if (!SetStartFrame(_modelMain, _animMain[_animId], _modelMain.endFrame)) {
			error("Spr_Step: Could not set start frame");
		}
	} else {
		if (_animDelay == 0) {
			_modelMain.time += tDelta;
		} else {
			_animDelay--;
			_modelMain.time += (uint)tDelta / _animDelayMax;
		}

		while (_modelMain.time > 0xFFFF) {
			_modelMain.time -= 0x10000;
			if (!SetStartFrame(_modelMain, _animMain[_animId], _modelMain.endFrame)) {
				error("Spr_Step: Could not set start frame");
			}

			_modelMain.endFrame++;
			if ((int)_animMain[_animId].maxFrame < _modelMain.endFrame) {
				++_completedSequences;
				_modelMain.endFrame = 0;
			}
		}
	}

	// PC406678/406E4C turns over five Draw calls, also while walking.
	// Replacing an active target restarts from its stored original heading.
	if (direction != (int)_direction) {
		const uint start = _turnRemaining ? _turnStartDirection : _direction;
		int delta = (int)start - direction;
		while (delta > 2048)
			delta -= 4096;
		while (delta < -2048)
			delta += 4096;
		_turnStartDirection = start;
		_turnStep = delta / 5;
		_turnRemaining = 5;
	}
	int renderedDirection = direction;
	if (_turnRemaining)
		renderedDirection += (int)--_turnRemaining * _turnStep;
	_direction = direction;
	_modelMain.rotation.set(0, ConvertAngle(renderedDirection), 0);
#ifdef ENABLE_EVENTRECORDER
	if (ConfMan.hasKey("noir_test_route"))
		debug(1, "Noir turn draw: sequence %u requested %d start %u step %d remaining %u rendered %d",
			_animId, direction, _turnStartDirection, _turnStep, _turnRemaining, renderedDirection);
#endif

	// The original renders SHADOW3, or the corresponding walk frame,
	// before the actor using the same model depth buffer (PC407045..719A).
	const uint shadowId = _animId == 2 ? ((_modelMain.endFrame + 17) % 18) + 1 : 3;
	const MeshInfo &shadow = _meshShadow[shadowId];
	_modelShadow.program = _modelShadow.hunks[shadow.programHunk].data.data() + shadow.program;
	_modelShadow.tables.meshes = LoadMeshes(_modelShadow.hunks, shadow.meshTablesHunk, shadow.meshTables, 0);
	const Math::Vector3d lightDelta = _modelMain.position - _lightPosition;
	const float horizontal = lightDelta.x() * lightDelta.x() + lightDelta.z() * lightDelta.z();
	float factor = 0;
	if (lightDelta.y() * lightDelta.y() < horizontal)
		factor = 1.0f / sqrtf(horizontal);
	else if (lightDelta.y() != 0)
		factor = 1.0f / lightDelta.y();
	const float shadowX = lightDelta.x() * factor;
	const float shadowZ = lightDelta.z() * factor;
	_modelShadow.scale.set(1.0f + fabsf(shadowX), _modelMain.scale.y(), 1.0f + fabsf(shadowZ));
	_modelShadow.position.set(_modelMain.position.x() + shadowX * 10.0f,
	                         _modelMain.position.y(), _modelMain.position.z() + shadowZ * 10.0f);
	_modelShadow.rotation.set(_modelMain.rotation.x(), ConvertAngle(renderedDirection + 1024), _modelMain.rotation.z());
	RenderModel(_modelShadow);
	_modelBounds = Common::Rect();
	_trackBounds = true;
	RenderModel(_modelMain);
	_trackBounds = false;

	return Common::Rect {0, 0};
}

Meshes Spriter::LoadMeshes(const Hunks &hunks, uint hunk, uint offset, int frame) {
	assert(hunk < hunks.size());

	Common::MemoryReadStream framesStream(hunks[hunk].data.data(), hunks[hunk].data.size());
	framesStream.skip(offset);

	uint numFrames = framesStream.readUint16LE();
	uint numEntries = framesStream.readUint16LE();

	assert(frame < (int)numFrames);

	framesStream.skip(frame * 4);

	uint meshListOffset = framesStream.readUint32LE();
	uint meshListHunk = hunks[hunk].mappingIdx[0];
	Common::MemoryReadStream meshListStream(hunks[meshListHunk].data.data(), hunks[meshListHunk].data.size());
	meshListStream.skip(meshListOffset);

	Meshes result;
	result.vertexCount = meshListStream.readUint32LE();
	result.normalCount = meshListStream.readUint32LE();
	result.meshes.resize(numEntries);

	// Read all meshes
	for (auto& mesh : result.meshes) {
		uint meshOffset = meshListStream.readUint32LE();
		uint meshHunk = hunks[meshListHunk].mappingIdx[0];

		Common::MemoryReadStream meshStream(hunks[meshHunk].data.data(), hunks[meshHunk].data.size());
		meshStream.skip(meshOffset);

		// Read vertices
		uint verticesOffset = meshStream.readUint32LE();
		uint verticesHunk = hunks[meshHunk].mappingIdx[1];

		mesh.vertices.resize(meshStream.readUint32LE());

		Common::MemoryReadStream verticesStream(hunks[verticesHunk].data.data(), hunks[verticesHunk].data.size());
		verticesStream.skip(verticesOffset);

		for (auto& v : mesh.vertices) {
			v.readFromStream(&verticesStream);
		}

		// Read normals
		uint normalsOffset = meshStream.readUint32LE();
		uint normalsHunk = hunks[meshHunk].mappingIdx[1];

		mesh.normals.resize(meshStream.readUint32LE());

		Common::MemoryReadStream normalsStream(hunks[normalsHunk].data.data(), hunks[normalsHunk].data.size());
		normalsStream.skip(normalsOffset);

		for (auto& n : mesh.normals) {
			n.readFromStream(&normalsStream);
		}

		// Read primitives
		uint primitivesOffset = meshStream.readUint32LE();
		uint primitivesHunk = hunks[meshHunk].mappingIdx[0];

		Common::MemoryReadStream primitivesStream(hunks[primitivesHunk].data.data(), hunks[primitivesHunk].data.size());
		primitivesStream.skip(primitivesOffset);

		while (true) {
			uint primitiveCount = primitivesStream.readUint16LE();
			uint primitiveType = primitivesStream.readUint16LE();
			uint dataSize = primitivesStream.readUint32LE();

			if (primitiveCount == 0) {
				break;
			}

			MeshPart part;
			part.numVertices = (primitiveType & 1) ? 4 : 3;
			part.type = static_cast<MeshPartType>((primitiveType & 0x7f) >> 1);
			part.cull = primitiveType & 0x80;
			part.primitives.resize(primitiveCount);

			int64 start = primitivesStream.pos();
			for (auto& prim : part.primitives) {
				for (uint i = 0; i < 8; ++i) {
					prim.indices[i] = primitivesStream.readUint16LE();
				}

				switch (part.type) {
					case MESH_PART_TYPE_COLOR:
						prim.color = primitivesStream.readUint32LE();
						break;
					case MESH_PART_TYPE_SOLID:
						assert(false); // TODO: not used? maybe in overlay model?
						break;
					case MESH_PART_TYPE_TEXTURE:
						// Has texture
						for (uint i = 0; i < part.numVertices; ++i) {
							prim.uv[i].readFromStream(&primitivesStream);
						}
						prim.texture = primitivesStream.readUint16LE();
						primitivesStream.skip(2); //padding
						break;
				}
			}
			int64 end = primitivesStream.pos();
			assert(dataSize == end - start);

			mesh.parts.push_back(part);
		}
	}

	return result;
}

uint Spriter::GetAnimationFrameCount(const Hunks &hunks, uint hunk, uint offset) {
	assert(hunk < hunks.size());

	Common::MemoryReadStream framesStream(hunks[hunk].data.data(), hunks[hunk].data.size());
	framesStream.skip(offset);

	return framesStream.readUint16LE();
}

void Spriter::InitAnimationFrames(AnimationInfo &anim, const Hunks &hunks, uint flags) {
	uint numFrames = 0;
	if (flags & MODEL_HAS_TRANSLATION_TABLE)
		numFrames = GetAnimationFrameCount(hunks, anim.translateTablesHunk, anim.translateTables);
	if (flags & MODEL_HAS_ROTATION_TABLE) {
		uint n = GetAnimationFrameCount(hunks, anim.rotateTablesHunk, anim.rotateTables);
		numFrames = (numFrames == 0) ? n : MIN(numFrames, n);
	}
	if (flags & MODEL_HAS_SCALE_TABLE) {
		uint n = GetAnimationFrameCount(hunks, anim.scaleTablesHunk, anim.scaleTables);
		numFrames = (numFrames == 0) ? n : MIN(numFrames, n);
	}
	anim.maxFrame = (numFrames > 0) ? numFrames - 1 : 0;
}

template<bool convert>
AnimationData Spriter::LoadAnimationData(const Hunks& hunks, uint hunk, uint offset) {
	assert(hunk < hunks.size());

	Common::MemoryReadStream framesStream(hunks[hunk].data.data(), hunks[hunk].data.size());
	framesStream.skip(offset);

	uint numFrames = framesStream.readUint16LE();
	uint numEntries = framesStream.readUint16LE();

	AnimationData result;
	result.resize(numFrames);

	uint vectorsHunk = hunks[hunk].mappingIdx[0];
	assert(vectorsHunk < hunks.size());

	for (uint frame = 0; frame < numFrames; frame++) {
		auto& vectors = result[frame];
		uint vectorsOffset = framesStream.readUint32LE();

		Common::MemoryReadStream vectorsStream(hunks[vectorsHunk].data.data(), hunks[vectorsHunk].data.size());
		vectorsStream.skip(vectorsOffset);

		vectors.resize(numEntries);

		for (auto& v : vectors) {
			if (convert) {
				uint32 x = vectorsStream.readUint32LE();
				uint32 y = vectorsStream.readUint32LE();
				uint32 z = vectorsStream.readUint32LE();
				v.set(ConvertAngle(x), ConvertAngle(y), ConvertAngle(z));
			} else {
				v.readFromStream(&vectorsStream);
			}
		}
	}

	return result;
}

void Spriter::InitModel(Model &model, MeshInfo &meshInfo, Common::Array<AnimationInfo> &animInfos, uint flags) {
	model.flags = flags;

	model.program             = model.hunks[meshInfo.programHunk].data.data() + meshInfo.program;

	AnimationInfo &animInfo   = animInfos[0];

	model.tables.meshes       = LoadMeshes(model.hunks, meshInfo.meshTablesHunk, meshInfo.meshTables, 0);
	model.tables.translations = LoadAnimationData<false>(model.hunks, animInfo.translateTablesHunk, animInfo.translateTables)[0];
	model.tables.rotations    = LoadAnimationData<true>(model.hunks, animInfo.rotateTablesHunk, animInfo.rotateTables)[0];
	model.tables.scales       = LoadAnimationData<false>(model.hunks, animInfo.scaleTablesHunk, animInfo.scaleTables)[0];

	model.position.set(0.0f, 0.0f, 0.0f);
	model.rotation.set(0.0f, 0.0f, 0.0f);
	model.scale.set(1.0f, 1.0f, 1.0f);

	_currentMatrix = &_modelMatrix;

	MatrixReset();

	// Preprocess model - merge vertices that are close to each other
	RunRenderProgram(model, true);

	bool valid = true;
	if (model.flags & MODEL_HAS_TRANSLATION_TABLE) {
		for (const auto &anim : animInfos) {
			if (anim.translateNum != animInfo.translateNum) {
				valid = false;
			}
		}
		model.tables.translations.clear();
		model.tables.translations.resize(animInfo.translateNum);
	}

	assert(valid); // Warn if animation tables are incorrect

	model.animationCount = animInfos.size();

	// Each animation table starts with its frame count; maxFrame is the last
	// valid frame index. Use the smallest count across the model's table
	// types so a mismatched table can't push SetStartFrame/SetEndFrame out
	// of bounds during playback.
	for (auto &anim : animInfos) {
		InitAnimationFrames(anim, model.hunks, model.flags);
	}
}

void Spriter::RunRenderProgram(Model &model, bool preprocess) {
	uint8* program = model.program;
	uint ip = 0;

	Vectors vertices;
	vertices.reserve(model.tables.meshes.vertexCount);

	Vectors normals;
	normals.resize(model.tables.meshes.normalCount);

	Common::Array<uint16> sameVertices;
	sameVertices.resize(model.tables.meshes.vertexCount);

	bool stop = false;
	do {
		RenderProgramOp opCode = (RenderProgramOp)READ_LE_UINT16(&program[ip]);
		ip += 2;

		switch(opCode) {
			case MATRIX_DUPLICATE: {
				MatrixPush();
				break;
			}
			case MATRIX_REMOVE: {
				MatrixPop();
				break;
			}
			case UNUSED: {
				// TODO: Check where is this used. In some model overlay?
				// uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;
				break;
			}
			case TRANSFORM: {
				uint16 entry = READ_LE_UINT16(&program[ip]);

				Mesh& mesh = model.tables.meshes.meshes[entry];
				ip += 2;

				if (preprocess) {
					FindSimilarVertices(mesh, vertices, sameVertices);
					MergeVertices(mesh, sameVertices);
				} else {
					const uint firstNew = vertices.size();
					TransformMesh(mesh, vertices);
					if (_trackBounds && _renderPass != LIGHT_FACES) {
						// Vertices are now in camera space: project them the
						// same way TransformSceneXYZChecked does.
						const float focal = (_view.screenRect.right - _view.screenRect.left) * 0.5f;
						for (uint i = firstNew; i < vertices.size(); ++i) {
							const float depth = vertices[i].z();
							if (depth < 0.1f)
								continue;
							const int sx = CLIP<int>(_view.centerX + (int)roundf(vertices[i].x() / depth * focal), -4000, 4000);
							const int sy = CLIP<int>(_view.centerY + (int)roundf(vertices[i].y() / depth * focal), -4000, 4000);
							if (_modelBounds.isEmpty())
								_modelBounds = Common::Rect(sx, sy, sx + 1, sy + 1);
							else {
								_modelBounds.left = MIN<int>(_modelBounds.left, sx);
								_modelBounds.top = MIN<int>(_modelBounds.top, sy);
								_modelBounds.right = MAX<int>(_modelBounds.right, sx + 1);
								_modelBounds.bottom = MAX<int>(_modelBounds.bottom, sy + 1);
							}
						}
					}
					if (_renderPass == LIGHT_FACES) {
						AccumulateLight(mesh, vertices);
					} else {
						CalculateNormals(mesh, vertices, normals);
						RenderMesh(mesh, vertices, normals);
					}
				}

				break;
			}
			case TRANSLATE_X: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.translations[entry];
				MatrixTranslate(v.x(), 0, 0);

				break;
			}
			case TRANSLATE_Y: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.translations[entry];
				MatrixTranslate(0, v.y(), 0);

				break;
			}
			case TRANSLATE_Z: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.translations[entry];
				MatrixTranslate(0, 0, v.z());

				break;
			}
			case TRANSLATE_XYZ: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.translations[entry];
				MatrixTranslate(v.x(), v.y(), v.z());

				break;
			}
			case ROTATE_X: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.rotations[entry];
				MatrixRotateX(v.x());

				break;
			}
			case ROTATE_Y: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.rotations[entry];
				MatrixRotateY(v.y());

				break;
			}
			case ROTATE_Z: {
				uint16 entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.rotations[entry];
				MatrixRotateZ(v.z());

				break;
			}
			case STOP: {
				stop = true;
				break;
			}
			case ROTATE_XYZ: {
				uint entry = READ_LE_UINT16(&program[ip]);
				ip += 2;

				Math::Vector3d& v = model.tables.rotations[entry];
				MatrixRotateX(v.x());
				MatrixRotateY(v.y());
				MatrixRotateZ(v.z());

				break;
			}
			default:
			{
				error("UNKNOWN RENDER OP %i\n", opCode);
			}
		}
	} while (!stop);
}

void Spriter::FindSimilarVertices(Mesh& mesh, Vectors& vertices, Common::Array<uint16>& sameVertices) const {
	const Math::Matrix4 &m = MatrixCurrent();

	uint i_start = vertices.size();
	for (uint i = 0; i < mesh.vertices.size(); ++i) {
		Math::Vector3d& vIn = mesh.vertices[i];

		Math::Vector3d vOut = vIn;
		m.transform(&vOut, true);
		vertices.push_back(vOut);

		for (uint j = 0; j < vertices.size() - 1; ++j) {
			float d = vOut.getDistanceTo(vertices[j]);
			if (d < MERGE_VERTICES_OFFSET) {
				sameVertices[i_start + i] = j + 1; // 0 is reserved for "not found"
				break;
			}
		}
	}
}

void Spriter::MergeVertices(Mesh &mesh, Common::Array<uint16>& sameVertices) {
	for (auto& part : mesh.parts) {
		for (auto& prim : part.primitives) {
			for (uint i = 0; i < part.numVertices; ++i) {
				if (sameVertices[prim.indices[i]] != 0) {
					prim.indices[i] = sameVertices[prim.indices[i]] - 1;
				}
			}
		}
	}
}

void Spriter::TransformMesh(Mesh& mesh, Vectors& vertices) {
	// Transformed vertices from previous meshes might be used by the current mesh.
	const Math::Matrix4 &m = MatrixCurrent();

	for (auto& vIn : mesh.vertices) {
		Math::Vector3d vOut = vIn;
		m.transform(&vOut, true);
		vertices.push_back(vOut);
	}
}

void Spriter::CalculateNormals(Mesh& mesh, Vectors& vertices, Vectors &normals) {
	for (auto& part : mesh.parts) {
		// Original COLOR primitives do not address mesh normals.
		if (part.type == MESH_PART_TYPE_COLOR)
			continue;
		for (auto& prim : part.primitives) {
			Math::Vector3d v0 = vertices[prim.indices[0]];
			Math::Vector3d v1 = vertices[prim.indices[1]];
			Math::Vector3d v2 = vertices[prim.indices[2]];

			Math::Vector3d norm = Math::Vector3d::crossProduct(v2 - v0, v1 - v0).getNormalized();

			for (uint i = 0; i < part.numVertices; ++i) {
				normals[prim.indices[i]] += norm;
			}
		}
	}
}

void Spriter::SetModelMatrix(const Model &model, bool light) {
	MatrixReset();
	if (light && _lightType == 2) {
		// Original PC RenderModel aims its point-light view at the model.
		const Math::Vector3d d = model.position - _lightPosition;
		const float horizontal = sqrtf(d.x() * d.x() + d.z() * d.z());
		MatrixRotateX(atan2f(d.y(), horizontal) * 180.0f / float(M_PI));
		MatrixRotateY(-atan2f(d.x(), d.z()) * 180.0f / float(M_PI));
		MatrixTranslate(-_lightPosition.x(), -_lightPosition.y(), -_lightPosition.z());
	} else {
		// Type 1 uses the camera/model direction plus the default zero
		// light rotation; SetView's authored lights are type 2.
		MatrixRotateX(_view.rotation.x());
		MatrixRotateY(_view.rotation.y());
		MatrixRotateZ(_view.rotation.z());
		MatrixTranslate(-_view.position.x(), -_view.position.y(), -_view.position.z());
	}
	MatrixTranslate(model.position.x(), model.position.y(), model.position.z());
	MatrixRotateX(model.rotation.x());
	MatrixRotateY(model.rotation.y());
	MatrixRotateZ(model.rotation.z());
	MatrixScale(model.scale.x(), model.scale.y(), model.scale.z());
}

// PC 0x410D98 uses tan^2(5-degree steps), selecting rows 0..17.
static int LightVertexShade(const Math::Vector3d &v, const Math::Vector3d &a, const Math::Vector3d &b) {
	const Math::Vector3d edge = b - a;
	const float length = edge.x() * edge.x() + edge.y() * edge.y();
	if (length == 0)
		return 0;
	const float t = ((v.x() - a.x()) * edge.x() + (v.y() - a.y()) * edge.y()) / length;
	const Math::Vector3d delta = v - (a + edge * t);
	const float distance = delta.x() * delta.x() + delta.y() * delta.y();
	// The original uses 255 for zero height and compares from row 17.
	// PC 0x410E2A FDIVRP divides projected distance by squared height,
	// rather than its reciprocal. A nonzero height at zero XY distance
	// is dark; a zero height takes the original special value 255.
	const float slope = delta.z() == 0 ? 255.0f :
		distance / (4 * delta.z() * delta.z());
	static const float thresholds[18] = {0, .0076542664f, .0310912039f, .0717967674f,
		.132474333f, .217442825f, .33333334f, .49029058f, .70408821f, 1,
		1.42027664f, 2.03960681f, 3, 4.59890985f, 7.54863214f, 13.92820358f,
		32.1634369f, 130.646103f};
	for (int i = 17; i > 0; --i)
		if (thresholds[i] < slope)
			return i;
	return 0;
}

void Spriter::AccumulateLight(Mesh &mesh, const Vectors &vertices) {
	for (const MeshPart &part : mesh.parts) {
		if (part.type != MESH_PART_TYPE_TEXTURE)
			continue;
		for (const Primitive &prim : part.primitives) {
			Math::Vector3d p[4];
			for (uint i = 0; i < part.numVertices; ++i) {
				p[i] = vertices[prim.indices[i]];
				// PC 0x40EFA0 projects using the original viewport ratios,
				// retaining light-space z for the angular shade calculation.
				const float invDepth = p[i].z() > 1 ? 1.0f / p[i].z() : 1.0f;
				p[i].set(p[i].x() * invDepth * _view.viewport.width,
					p[i].y() * invDepth * _view.viewport.height, p[i].z());
			}
			// PC 0x40E4BC FSUBP leaves CD-AB, not AB-CD. Side 1 is
			// the front face; side 0 contributes only on two-sided parts.
			const int side = (p[2].x() - p[1].x()) * (p[0].y() - p[1].y()) -
				(p[2].y() - p[1].y()) * (p[0].x() - p[1].x()) > 0;
			int shade = 0;
			if (side || part.cull) {
				if (part.numVertices == 3) {
					// PC 0x410550 takes the greatest of the three altitudes.
					for (int i = 0; i < 3; ++i)
						shade = MAX(shade, LightVertexShade(p[i], p[(i + 1) % 3], p[(i + 2) % 3]));
				} else {
					// PC 0x410950 uses the two crossed quad diagonals.
					shade = MAX(LightVertexShade(p[0], p[1], p[3]), LightVertexShade(p[1], p[0], p[2]));
				}
			}
			for (uint i = 0; i < part.numVertices; ++i) {
				const uint index = prim.indices[i];
				_faceShade[side][index] += shade;
				++_faceCount[index];
			}
		}
	}
}

void Spriter::ResolvePalette(const Common::Array<uint> &previousDepth) {
#if defined(USE_TINYGL)
	Graphics::Surface &surface = _vm->screen();
	assert(surface.format == Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0));
	const uint *depth = TinyGL::gl_get_context()->fb->getZBuffer();
	uint count = 0, minShade = PALETTE_COUNT, maxShade = 0;
	for (int y = 0; y < surface.h; ++y) {
		uint16 *pixels = (uint16 *)surface.getBasePtr(0, y);
		for (int x = 0; x < surface.w; ++x) {
			// Shadow pixels already contain RGB. Only a depth change from
			// this textured pass owns a temporary palette index.
			if (depth[y * surface.w + x] == previousDepth[y * surface.w + x])
				continue;
			const uint16 value = pixels[x];
			const uint index = ((value >> 11) << 3) | ((value & 31) >> 2);
			const uint shade = MIN<uint>(((value >> 5) & 63) / 3, PALETTE_COUNT - 1);
			pixels[x] = _palette[shade * 256 + index];
			++count;
			minShade = MIN(minShade, shade);
			maxShade = MAX(maxShade, shade);
		}
	}
	if (++_lightFrames % 120 == 1)
		debug(2, "Noir lighting: type %d palettes %u pixels %u shade %u..%u",
			_lightType, uint(_palette.size() / 256), count, minShade, maxShade);
#endif
}

void Spriter::RenderMesh(Mesh& mesh, Vectors& vertices, Vectors &normals) {
	for(auto& part : mesh.parts) {
		switch(part.type) {
		case MESH_PART_TYPE_COLOR:
			if (_renderPass != DRAW_TEXTURES)
				RenderMeshPartColor(part, vertices);
			break;
		case MESH_PART_TYPE_SOLID:
			// TODO: Check where is this used. In some model overlay?
			// This just uses white color
			// RenderMeshPartColor(part, vertices);
			break;
		case MESH_PART_TYPE_TEXTURE:
			if (_renderPass != DRAW_COLORS)
				RenderMeshPartTexture(part, vertices, normals);
			break;
		}
	}
	return;
}

void Spriter::RenderMeshPartColor(MeshPart& part, Vectors& vertices) {
#if defined(USE_TINYGL)
	if(!part.cull) {
		tglEnable(TGL_CULL_FACE);
	}

	// PC40CBB0 halves the existing RGB565 destination, including for
	// clipped COLOR triangles/quads; packed primitive RGB is unused.
	tglEnable(TGL_BLEND);
	tglBlendFunc(TGL_ZERO, TGL_SRC_ALPHA);
	tglDepthFunc(TGL_LEQUAL);
	tglColor4ub(0, 0, 0, 128);
	for (auto& prim : part.primitives) {

		if (part.numVertices == 4) {
			tglBegin(TGL_QUADS);
		} else {
			tglBegin(TGL_TRIANGLES);
		}
		for (uint32 i = 0; i < part.numVertices; ++i) {
			uint32 index = prim.indices[i];

			Math::Vector3d& v = vertices[index];
			tglVertex3f(v.x(), v.y(), v.z());
		}
		tglEnd();
	}
	tglDisable(TGL_BLEND);
	tglDepthFunc(TGL_LESS);
	tglDisable(TGL_CULL_FACE);
#endif
}

void Spriter::RenderMeshPartTexture(MeshPart& part, Vectors& vertices, Vectors &normals) {
#if defined(USE_TINYGL)
	if (!part.cull) {
		tglEnable(TGL_CULL_FACE);
	}

	tglEnable(TGL_TEXTURE_2D);
	tglColor4f(1.0f, 1.0f, 1.0f, 1.0f);

	for (auto& prim : part.primitives) {
		tglBindTexture(TGL_TEXTURE_2D, _texture[prim.texture]);

		if (part.numVertices == 4) {
			tglBegin(TGL_QUADS);
		} else {
			tglBegin(TGL_TRIANGLES);
		}
		const Math::Vector3d &a = vertices[prim.indices[0]];
		const Math::Vector3d &b = vertices[prim.indices[1]];
		const Math::Vector3d &c = vertices[prim.indices[2]];
		const float ax = a.x() / MAX(a.z(), 0.1f), ay = a.y() / MAX(a.z(), 0.1f);
		const float bx = b.x() / MAX(b.z(), 0.1f), by = b.y() / MAX(b.z(), 0.1f);
		const float cx = c.x() / MAX(c.z(), 0.1f), cy = c.y() / MAX(c.z(), 0.1f);
		const int side = (cx - bx) * (ay - by) - (cy - by) * (ax - bx) > 0;
		for (uint32 i = 0; i < part.numVertices; ++i) {
			uint index = prim.indices[i];
			if (!_palette.empty()) {
				const int shade = CLIP<int>((int)_faceShade[side][index], 0, 17);
				// Three green levels per palette step, with a half
				// bin offset to retain a constant row after raster rounding.
				tglColor4f(1.0f, (shade * 3 + 0.5f) / 63.0f, 1.0f, 1.0f);
			}
			tglTexCoord2f(prim.uv[i].getX() / 256.0f, prim.uv[i].getY() / 256.0f);

			Math::Vector3d n = normals[index].getNormalized();
			tglNormal3f(n.x(), n.y(), n.z());

			Math::Vector3d& v = vertices[index];
			tglVertex3f(v.x(), v.y(), v.z());
		}
		tglEnd();
	}
	tglDisable(TGL_TEXTURE_2D);
	tglDisable(TGL_CULL_FACE);
#endif
}

void Spriter::Load(const Common::String &modelName, const Common::String &textureName) {
	_animMain.clear();
	_modelMain.hunksOverlay.clear();
	LoadH(modelName);
	LoadGBL(modelName);
	LoadRBH(modelName, _modelMain.hunks);
	LoadVMC(modelName);

	InitModel(_modelMain, _meshMain, _animMain, MODEL_HAS_TRANSLATION_TABLE | MODEL_HAS_ROTATION_TABLE);

	// PC406932 shares the base bank and initializes SHADOW1 with flags0.
	// The port owns its parsed bank bytes; keep a separate owned copy.
	_modelShadow.hunks = _modelMain.hunks;
	Common::Array<AnimationInfo> shadowAnimations;
	shadowAnimations.push_back(_animShadow);
	InitModel(_modelShadow, _meshShadow[1], shadowAnimations, 0);
#ifdef ENABLE_EVENTRECORDER
	if (ConfMan.hasKey("noir_test_route"))
		debug(1, "Noir shadow load: models %u shadows %u idle %d remaining %u",
			_modelMain.hunks.size(), _meshShadow.size(), _modelIdle, _turnRemaining);
#endif

	_baseAnimationCount = _animMain.size();

	_modelIdle = true;
	_modelMain.time = 0;
}

void Spriter::LoadOverlay(SCNHANDLE hModelName) {
	// PC 44AAAC/407300 replaces the previous supplemental animation bank,
	// preserving the base model, mesh, textures and sequence numbers.
	assert(_baseAnimationCount != 0);
	_animMain.resize(_baseAnimationCount);
	_modelMain.hunksOverlay.clear();
	if (hModelName != 0) {
		Common::String modelName = (const char *)_vm->_handle->LockMem(hModelName);
		LoadH(modelName);
		LoadGBL(modelName);
		LoadRBH(modelName, _modelMain.hunksOverlay);
		for (uint i = _baseAnimationCount; i < _animMain.size(); ++i) {
			AnimationInfo &anim = _animMain[i];
			anim.overlay = true;
			// Supplemental frames may carry extra joints absent from the base
			// mesh. Keep the base render tables and require their full prefix.
			assert(anim.translateNum >= _modelMain.tables.translations.size());
			assert(anim.rotateNum >= _modelMain.tables.rotations.size());
			InitAnimationFrames(anim, _modelMain.hunksOverlay, _modelMain.flags);
		}
		debug(1, "Noir model overlay: %s base %u total %u", modelName.c_str(), _baseAnimationCount, _animMain.size());
	}
	_modelMain.animationCount = _animMain.size();
	SetSysVar(SV_SPRITER_OVERLAY, hModelName);
}

void lerp3(Vectors &dst, const Vectors &src1, const Vectors &src2, uint t) {
	// PC40A304 blends the frame table into the base model buffer.
	// Only the base joints are render-addressable; do not copy unused
	// supplemental joints past that buffer as the raw-pointer PC loop did.
	assert(dst.size() <= src1.size() && dst.size() <= src2.size());
	// t runs 0 -> 0x10000 as the animation progresses from src1 (the
	// start/current pose) to src2 (the end pose). The weights were
	// swapped before, so every frame interval eased BACKWARD from the
	// next frame to the current one and then snapped forward — a
	// sawtooth stutter on all animation playback and transitions.
	float interpolator = static_cast<float>(t) / 65536.0f;
	float interpolatorInv = 1.0f - interpolator;
	for (uint i = 0; i < dst.size(); ++i) {
		dst[i] = src1[i] * interpolatorInv + src2[i] * interpolator;
	}
}

static inline float shortestAngleDelta(float from, float to) {
	float d = fmodf(to - from, 360.0f);
	if (d > 180.0f)
		d -= 360.0f;
	else if (d < -180.0f)
		d += 360.0f;
	return d;
}

// Angular variant of lerp3 for the rotation tables: blend along the
// shortest arc per component. A plain linear blend in degrees takes the
// long way around whenever a joint angle crosses the +-180 boundary
// between frames (walk-cycle wrap, walk->stand transitions), windmilling
// the limbs through garbage poses — the "ragdoll" glitch. The PS1 got
// this for free from 12-bit fixed-point angle wraparound.
void lerpAngles3(Vectors &dst, const Vectors &src1, const Vectors &src2, uint t) {
	// PC40A304 blends the frame table into the base model buffer.
	// Only the base joints are render-addressable; do not copy unused
	// supplemental joints past that buffer as the raw-pointer PC loop did.
	assert(dst.size() <= src1.size() && dst.size() <= src2.size());
	float interpolator = static_cast<float>(t) / 65536.0f;
	for (uint i = 0; i < dst.size(); ++i) {
		dst[i].set(
			src1[i].x() + shortestAngleDelta(src1[i].x(), src2[i].x()) * interpolator,
			src1[i].y() + shortestAngleDelta(src1[i].y(), src2[i].y()) * interpolator,
			src1[i].z() + shortestAngleDelta(src1[i].z(), src2[i].z()) * interpolator);
	}
}

void Spriter::RenderModel(Model &model) {
	if (model.flags & MODEL_HAS_TRANSLATION_TABLE) {
		if (model.startFrame == -1) {
			lerp3(model.tables.translations, model.tables.translations, model.endTranslateTables[model.endFrame], model.time);
		} else {
			lerp3(model.tables.translations,  model.startTranslateTables[model.startFrame], model.endTranslateTables[model.endFrame], model.time);
		}
	}

	if (model.flags & MODEL_HAS_ROTATION_TABLE) {
		if (model.startFrame == -1) {
			lerpAngles3(model.tables.rotations, model.tables.rotations, model.endRotateTables[model.endFrame], model.time);
		} else {
			lerpAngles3(model.tables.rotations,  model.startRotateTables[model.startFrame], model.endRotateTables[model.endFrame], model.time);
		}
	}

	if (model.flags & MODEL_HAS_SCALE_TABLE) {
		if (model.startFrame == -1) {
			lerp3(model.tables.scales, model.tables.scales, model.endScaleTables[model.endFrame], model.time);
		} else {
			lerp3(model.tables.scales,  model.startScaleTables[model.startFrame], model.endScaleTables[model.endFrame], model.time);
		}
	}

	// Column-vector convention: rightmost transform applies to the mesh
	// first. Mesh verts are scaled and rotated in model space, translated
	// to the scene position, then run through the camera transform
	// R(view) * T(-viewpos) — the same composite TransformSceneXYZ uses, so
	// the rendered model origin lands exactly where TransformSceneXYZ
	// projects model.position. (The previous order applied the view
	// rotation to model-local verts and added position in clip space,
	// which shifted the model whenever it rotated.)
	const bool texturedModel = &model == &_modelMain && !_palette.empty();
	if (texturedModel) {
		for (int side = 0; side < 2; ++side) {
			_faceShade[side].clear();
			_faceShade[side].resize(model.tables.meshes.vertexCount);
		}
		_faceCount.clear();
		_faceCount.resize(model.tables.meshes.vertexCount);
		SetModelMatrix(model, true);
		_renderPass = LIGHT_FACES;
		RunRenderProgram(model, false);
		for (uint i = 0; i < _faceCount.size(); ++i) {
			if (_faceCount[i]) {
				for (int side = 0; side < 2; ++side)
					_faceShade[side][i] = (_faceShade[side][i] + _faceCount[i] * 0.5f) / _faceCount[i];
			}
		}
	}
	SetModelMatrix(model, false);

#if defined(USE_TINYGL)
	tglViewport(0, 0, _vm->screen().w, _vm->screen().h);

	tglMatrixMode(TGL_PROJECTION);
	// Keep rastered feet on the same ground projection as the mover.
	// Noir's 432-line playfield is cropped from a 480-line output.
	const float vertical = (float)_vm->screen().h / _vm->screen().w;
	// The original PC projection clips at Z=1 and has no far plane.
	const TGLfloat projection[16] = {
		1, 0, 0, 0, 0, 1 / vertical, 0, 0,
		0, 0, -1, -1, 0, 0, -2, 0
	};
	tglLoadMatrixf(projection);
	// GL uses bottom left system
	tglScalef(1.0f, -1.0f, 1.0f);
	// Z is inverted in GL, we need to invert the face orientation too.
	tglScalef(1.0f, 1.0f, -1.0f);
	tglFrontFace(TGL_CW);

	tglMatrixMode(TGL_MODELVIEW);
	tglLoadIdentity();

	// TODO: Use GL's view matrix instead of the game one.
	// tglRotatef(_view.rotation.x(), 1.0f, 0.0f, 0.0f);
	// tglRotatef(_view.rotation.y(), 0.0f, 1.0f, 0.0f);
	// tglRotatef(_view.rotation.z(), 0.0f, 0.0f, 1.0f);
	// tglTranslatef(-_view.position.x(), -_view.position.y(), -_view.position.z());

	tglEnable(TGL_DEPTH_TEST);
	tglDepthFunc(TGL_LESS);
	tglDepthMask(TGL_TRUE);
	// TinyGL stores reverse depth: zero marks untouched pixels.
	tglClearDepth(0.0f);
	tglShadeModel(TGL_SMOOTH);

	if (&model == &_modelShadow)
		tglClear(TGL_DEPTH_BUFFER_BIT);
	Common::Array<uint> previousDepth;
	if (texturedModel) {
		const uint *depth = TinyGL::gl_get_context()->fb->getZBuffer();
		previousDepth.resize(_vm->screen().w * _vm->screen().h);
		memcpy(previousDepth.data(), depth, previousDepth.size() * sizeof(uint));
	}

#if 0
	// TODO: Remove. Used only for debugging of the normals calculation and rendering.
	tglEnable(TGL_LIGHTING);
	TGLfloat light_position[] = { 0.0, 0.0, 0.0, 1.0 };
	tglLightfv(TGL_LIGHT0, TGL_POSITION, light_position);
	tglLightf(TGL_LIGHT0, TGL_CONSTANT_ATTENUATION, 1000.0f);
	tglEnable(TGL_LIGHT0);
#endif
#endif

	_renderPass = texturedModel ? DRAW_TEXTURES : DRAW_ALL;
	RunRenderProgram(model, false);

#if defined(USE_TINYGL)
	TinyGL::presentBuffer();
	if (texturedModel) {
		ResolvePalette(previousDepth);
		// Colour primitives retain their existing RGB renderer/depth test.
		SetModelMatrix(model, false);
		_renderPass = DRAW_COLORS;
		RunRenderProgram(model, false);
		TinyGL::presentBuffer();
	}
#endif
}

bool Spriter::SetStartFrame(Model &model, const AnimationInfo &anim, int frame) {
	const Hunks &hunks = anim.overlay ? model.hunksOverlay : model.hunks;
	uint numFrames = 0;
	if ((model.flags & MODEL_HAS_TRANSLATION_TABLE) != 0) {
		model.startTranslateTables = LoadAnimationData<false>(hunks, anim.translateTablesHunk, anim.translateTables);
		numFrames = model.startTranslateTables.size();
	}
	if ((model.flags & MODEL_HAS_ROTATION_TABLE) != 0) {
		model.startRotateTables = LoadAnimationData<true>(hunks, anim.rotateTablesHunk, anim.rotateTables);
		numFrames = model.startRotateTables.size();
	}
	if ((model.flags & MODEL_HAS_SCALE_TABLE) != 0) {
		model.startScaleTables = LoadAnimationData<false>(hunks, anim.scaleTablesHunk, anim.scaleTables);
		numFrames = model.startScaleTables.size();
	}
	if (frame < 0 || frame >= (int)numFrames) {
		return false;
	}
	model.startFrame = frame;
	return true;
}

bool Spriter::SetEndFrame(Model &model, const AnimationInfo &anim, int frame) {
	const Hunks &hunks = anim.overlay ? model.hunksOverlay : model.hunks;
	uint numFrames = 0;
	if ((model.flags & MODEL_HAS_TRANSLATION_TABLE) != 0) {
		model.endTranslateTables = LoadAnimationData<false>(hunks, anim.translateTablesHunk, anim.translateTables);
		numFrames = model.endTranslateTables.size();
	}
	if ((model.flags & MODEL_HAS_ROTATION_TABLE) != 0) {
		model.endRotateTables = LoadAnimationData<true>(hunks, anim.rotateTablesHunk, anim.rotateTables);
		numFrames = model.endRotateTables.size();
	}
	if ((model.flags & MODEL_HAS_SCALE_TABLE) != 0) {
		model.endScaleTables = LoadAnimationData<false>(hunks, anim.scaleTablesHunk, anim.scaleTables);
		numFrames = model.endScaleTables.size();
	}
	if (frame < 0 || frame >= (int)numFrames) {
		return false;
	}
	model.endFrame = frame;
	return true;
}


} // End of namespace Tinsel
