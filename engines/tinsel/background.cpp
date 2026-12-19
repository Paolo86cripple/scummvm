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
 * Background handling code.
 */

#include "tinsel/background.h"
#include "tinsel/cliprect.h"	// object clip rect defs
#include "tinsel/font.h"
#include "tinsel/graphics.h"
#include "tinsel/movers.h"
#include "tinsel/multiobj.h"
#include "tinsel/sched.h"	// process sheduler defs
#include "tinsel/object.h"
#include "tinsel/pid.h"	// process identifiers
#include "tinsel/polygons.h"
#include "tinsel/tinsel.h"
#include "tinsel/noir/spriter.h"

namespace Tinsel {

Background::Background(Font* font) : _font(font), _pCurBgnd(nullptr), _hBgPal(0), _BGspeed(0), _hBackground(0), _bDoFadeIn(false), _bgReels(0) {
	for (int i = 0; i < MAX_BG; i++) {
		_pBG[i] = nullptr;
		_thisAnim[i].pObject = nullptr;
	}
}

Background::~Background() {
	ResetBackground();
}

/**
 * Called to initialize a background.
 */
void Background::InitBackground() {
	ResetBackground();

	// set current background
	_pCurBgnd = new BACKGND();
	_pCurBgnd->rgbSkyColor = BLACK;
	_pCurBgnd->ptInitWorld = Common::Point(0, 0);
	_pCurBgnd->rcScrollLimits = Common::Rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
	_pCurBgnd->refreshRate = 0;	// no background update process
	_pCurBgnd->pXscrollTable = nullptr;
	_pCurBgnd->pYscrollTable = nullptr;
	_pCurBgnd->bAutoErase = false;

	int numPlayFields = 2;
	if (TinselVersion == 3) {
		numPlayFields = 9;
	}
	for (int i = 0; i < numPlayFields; ++i) {
		PLAYFIELD playfield = {
		    NULL,                                            // display list
		    0,                                               // init field x
		    0,                                               // init field y
		    0,                                               // x vel
		    0,                                               // y vel
		    Common::Rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT), // clip rect
		    false                                            // moved flag
		};
		_pCurBgnd->fieldArray.push_back(playfield);
	}

	// init background sky color
	SetBgndColor(_pCurBgnd->rgbSkyColor);
}

/**
 * Sets the xy position of the specified playfield in the current background.
 * @param which			Which playfield
 * @param newXpos		New x position
 * @param newYpos		New y position
 */

void Background::PlayfieldSetPos(unsigned int which, int newXpos, int newYpos) {
	PLAYFIELD *pPlayfield;	// pointer to relavent playfield

	// make sure there is a background
	assert(_pCurBgnd != NULL);

	// make sure the playfield number is in range
	assert(which < _pCurBgnd->fieldArray.size());

	// get playfield pointer
	pPlayfield = &_pCurBgnd->fieldArray[which];

	// set new integer position
	pPlayfield->fieldX = intToFrac(newXpos);
	pPlayfield->fieldY = intToFrac(newYpos);

	// set moved flag
	pPlayfield->bMoved = true;
}

/**
 * Returns the xy position of the specified playfield in the current background.
 * @param which			Which playfield
 * @param pXpos			Returns current x position
 * @param pYpos			Returns current y position
 */

void Background::PlayfieldGetPos(unsigned int which, int *pXpos, int *pYpos) {
	PLAYFIELD *pPlayfield;	// pointer to relavent playfield

	// make sure there is a background
	assert(_pCurBgnd != NULL);

	// make sure the playfield number is in range
	assert(which < _pCurBgnd->fieldArray.size());

	// get playfield pointer
	pPlayfield = &_pCurBgnd->fieldArray[which];

	// get current integer position
	*pXpos = fracToInt(pPlayfield->fieldX);
	*pYpos = fracToInt(pPlayfield->fieldY);
}

/**
 * Returns the x position of the center of the specified playfield
 * @param which			Which playfield
 */

int Background::PlayfieldGetCenterX(unsigned int which) {
	PLAYFIELD *pPlayfield; // pointer to relavent playfield

	// make sure there is a background
	assert(_pCurBgnd != NULL);

	// make sure the playfield number is in range
	assert(which < _pCurBgnd->fieldArray.size());

	// get playfield pointer
	pPlayfield = &_pCurBgnd->fieldArray[which];

	// get current integer position
	return fracToInt(pPlayfield->fieldX) + SCREEN_WIDTH/2;
}

/**
 * Returns the display list for the specified playfield.
 * @param which			Which playfield
 */

OBJECT **Background::GetPlayfieldList(unsigned int which) {
	PLAYFIELD *pPlayfield;	// pointer to relavent playfield

	// make sure there is a background
	assert(_pCurBgnd != NULL);

	// make sure the playfield number is in range
	assert(which < _pCurBgnd->fieldArray.size());

	// get playfield pointer
	pPlayfield = &_pCurBgnd->fieldArray[which];

	// return the display list pointer for this playfield
	return &pPlayfield->pDispList;
}

int Background::PlayfieldToPlane(OBJECT **playfield) const {
	assert(_pCurBgnd != nullptr);
	for (uint i = 0; i < _pCurBgnd->fieldArray.size(); ++i)
		if (&_pCurBgnd->fieldArray[i].pDispList == playfield)
			return i;
	error("PlayfieldToPlane: unregistered playfield");
}

/**
 * Draws all the playfield object lists for the current background.
 * The playfield velocity is added to the playfield position in order
 * to scroll each playfield before it is drawn.
 */

void Background::DrawBackgnd() {
	PLAYFIELD *pPlay;	// playfield pointer
	int prevX, prevY;	// save interger part of position
	Common::Point ptWin;	// window top left

	if (_pCurBgnd == NULL)
		return;		// no current background

	// scroll each background playfield
	for (unsigned int i = 0; i < _pCurBgnd->fieldArray.size(); i++) {
		// get pointer to correct playfield
		pPlay = &_pCurBgnd->fieldArray[i];

		// save integer part of position
		prevX = fracToInt(pPlay->fieldX);
		prevY = fracToInt(pPlay->fieldY);

		// update scrolling
		pPlay->fieldX += pPlay->fieldXvel;
		pPlay->fieldY += pPlay->fieldYvel;

		// convert fixed point window pos to a int
		ptWin.x = fracToInt(pPlay->fieldX);
		ptWin.y = fracToInt(pPlay->fieldY);

		// set the moved flag if the playfield has moved
		if (prevX != ptWin.x || prevY != ptWin.y)
			pPlay->bMoved = true;

		// sort the display list for this background - just in case somebody has changed object Z positions
		SortObjectList(&pPlay->pDispList);

		// generate clipping rects for all objects that have moved etc.
		FindMovingObjects(&pPlay->pDispList, &ptWin,
			&pPlay->rcClip,	false, pPlay->bMoved);

		// clear playfield moved flag
		pPlay->bMoved = false;
	}

	// merge the clipping rectangles
	MergeClipRect();

	// Tinsel 3 pre-pass: add a dirty rect covering each playfield that
	// contains a 3D model, BEFORE the rendering loop. This way the 2D
	// background objects (which iterate clipRects to decide what to repaint)
	// see Lewton's area in the dirty list and repaint the BG underneath
	// him each frame. Without this, the BG doesn't get refreshed in his
	// area between frames, so his previous frame's pixels remain and the
	// new frame's draw lays on top — producing a ghost-trail effect.
	if (TinselVersion == 3) {
		for (unsigned int i = 0; i < _pCurBgnd->fieldArray.size(); i++) {
			PLAYFIELD *pPlay3 = &_pCurBgnd->fieldArray[i];
			for (OBJECT *pObj3 = pPlay3->pDispList; pObj3 != NULL; pObj3 = pObj3->pNext) {
				if (pObj3->flags & DMA_3D) {
					AddClipRect(pPlay3->rcClip);
					break;
				}
			}
		}
		MergeClipRect();
	}

	// redraw all playfields within the clipping rectangles
	const RectList &clipRects = GetClipRects();

	// Noir 3D model's cliprect is updated for rendering.
	if (TinselVersion == 3) {
		// Preserve playfield and Z/Y order for both 2D and 3D objects.
		// Noir's original object draw dispatch handles DMA_3D in-place
		// (PS1 FUN_80053c00), before later foreground/status objects.
		// The full playfield dirty rectangle above still erases old model pixels.
		for (unsigned int i = 0; i < _pCurBgnd->fieldArray.size(); i++) {
			pPlay = &_pCurBgnd->fieldArray[i];
			ptWin.x = fracToInt(pPlay->fieldX);
			ptWin.y = fracToInt(pPlay->fieldY);

			for (OBJECT *pObj = pPlay->pDispList; pObj != NULL; pObj = pObj->pNext) {
				if ((pObj->flags & DMA_3D) == 0) {
					for (RectList::const_iterator r = clipRects.begin(); r != clipRects.end(); ++r) {
						Common::Rect rcPlayClip;
						if (IntersectRectangle(rcPlayClip, pPlay->rcClip, *r))
							UpdateClipRectSingle(pObj, &ptWin, &rcPlayClip);
					}
					continue;
				}

				// Render the 3D actor at its current scene position.
				int sprX, sprY, sprZ;
				int sprDir = 0;
				MOVER *pMover3D = GetMoverByObject(pObj);
				if (MoverHidden(pMover3D))
					continue;
				if (pMover3D != nullptr && pMover3D->bPos3D) {
					sprX = pMover3D->posX;
					sprY = pMover3D->posY;
					sprZ = pMover3D->posZ;
					sprDir = pMover3D->dir3D;
				} else {
					int objX = fracToInt(pObj->xPos);
					int objY = fracToInt(pObj->yPos);
					sprX = objX;
					sprY = objY;
					sprZ = fracToInt(pObj->zPos);
					NoirGroundPlaneTo3D(objX, objY, sprX, sprY, sprZ);
					if (pMover3D != nullptr)
						sprDir = pMover3D->dir3D;
				}
				// PC449860 passes the owning mover's +0x1c animation delta.
				const int animDelta = pMover3D ? pMover3D->animSpeed : 0x10000;
				Common::Rect modelRect = _vm->_spriter->Draw(sprDir, sprX, sprY, sprZ, animDelta);

				// Remember where the model really is on screen, for hotspots
				if (pMover3D != nullptr) {
					const Common::Rect &b = _vm->_spriter->ModelBounds();
					pMover3D->bHit3D = !b.isEmpty();
					if (pMover3D->bHit3D) {
						pMover3D->hitX1 = b.left;
						pMover3D->hitY1 = b.top;
						pMover3D->hitX2 = b.right - 1;
						pMover3D->hitY2 = b.bottom - 1;
					}
				}

				// Fall back to playfield rect when Draw returns empty bbox
				if (modelRect.isEmpty())
					modelRect = pPlay->rcClip;
				AddClipRect(modelRect);
			}
		}
	} else {
		for (RectList::const_iterator r = clipRects.begin(); r != clipRects.end(); ++r) {
			// clear the clip rectangle on the virtual screen
			// for each background playfield
			for (unsigned int i = 0; i < _pCurBgnd->fieldArray.size(); i++) {
				Common::Rect rcPlayClip;	// clip rect for this playfield

				// get pointer to correct playfield
				pPlay = &_pCurBgnd->fieldArray[i];

				// convert fixed point window pos to a int
				ptWin.x = fracToInt(pPlay->fieldX);
				ptWin.y = fracToInt(pPlay->fieldY);

				if (IntersectRectangle(rcPlayClip, pPlay->rcClip, *r))
					// redraw all objects within this clipping rect
					UpdateClipRect(&pPlay->pDispList, &ptWin,	&rcPlayClip);
			}
		}
	}

	if (TinselVersion != 3) {
		// transfer any new palettes to the video DAC
		PalettesToVideoDAC();
	}

	// update the screen within the clipping rectangles
	for (RectList::const_iterator r = clipRects.begin(); r != clipRects.end(); ++r) {
		UpdateScreenRect(*r);
	}

	g_system->updateScreen();

	// delete all the clipping rectangles
	ResetClipRect();
}

int Background::BgWidth() {
	assert(_pBG[0]);
	return MultiRightmost(_pBG[0]) + 1;
}

int Background::BgHeight() {
	assert(_pBG[0]);
	return MultiLowest(_pBG[0]) + 1;
}

void Background::SetBackPal(SCNHANDLE hPal) {
	_hBgPal = hPal;

	_font->FettleFontPal(_hBgPal);
	CreateTranslucentPalette(_hBgPal);
}

void Background::DropBackground() {
	_pBG[0] = nullptr;	// No background

	if (TinselVersion <= 1)
		_hBgPal = 0;	// No background palette
}

void Background::ChangePalette(SCNHANDLE hPal) {
	SwapPalette(FindPalette(_hBgPal), hPal);
	SetBackPal(hPal);
}

void Background::WaitForBG(CORO_PARAM) {
	CORO_BEGIN_CONTEXT;
	CORO_END_CONTEXT(_ctx);

	CORO_BEGIN_CODE(_ctx);

	while (_pBG[0] == nullptr) {
		CORO_SLEEP(1);
	}

	CORO_END_CODE;
}

} // End of namespace Tinsel
