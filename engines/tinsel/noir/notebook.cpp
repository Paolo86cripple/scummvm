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

#include "tinsel/noir/notebook.h"
#include "common/config-manager.h"
#include "common/serializer.h"

#include "tinsel/background.h"
#include "tinsel/dialogs.h"
#include "tinsel/film.h"
#include "tinsel/handle.h"
#include "tinsel/multiobj.h"
#include "tinsel/noir/sysreel.h"
#include "tinsel/pdisplay.h"
#include "tinsel/play.h"
#include "tinsel/polygons.h"
#include "tinsel/timers.h"

namespace Tinsel {

bool Notebook::sync(Common::Serializer &s, bool apply) {
	// A page past the last written one is blank; it is saved as the first page.
	uint32 count = _numPages, page = (_currentPage < _numPages ? _currentPage : 1);
	s.syncAsUint32LE(count);
	s.syncAsUint32LE(page);
	if (count < 1 || count > MAX_PAGES || page >= MAX_PAGES)
		return false;
	for (uint32 i = 0; i < MAX_HYPERS; ++i) {
		HYPERLINK link = _hyperlinks[i];
		s.syncAsSint32LE(link.id1);
		s.syncAsSint32LE(link.id2);
		if ((link.id1 && !_vm->_dialogs->getIsInvObject(link.id1)) ||
			(link.id2 && !_vm->_dialogs->getIsInvObject(link.id2)))
			return false;
		if (s.isLoading() && apply)
			_hyperlinks[i] = link;
	}
	for (uint32 i = 0; i < MAX_PAGES; ++i)
		if (!_pages[i].sync(s, apply))
			return false;
	if (s.isLoading() && apply) {
		_numPages = count;
		_currentPage = page;
		_prevPage = -1;
	}
	return true;
}

Notebook::Notebook() {
	_polygons = instantiateNoteBookPolygons();
	reset();
}

Notebook::~Notebook() {
	delete _polygons;
}

void Notebook::reset() {
	// PC432E90 clears logical notebook state, preserving static polygons.
	// Existing render objects/processes must already have been destroyed.
	for (auto &page : _pages)
		page = NotebookPage();
	for (auto &link : _hyperlinks)
		link = {};
	_numPages = 1;
	_currentPage = 1;
	_prevPage = -1;
	_anim = {};
	_pageAnim = {};
	_object = nullptr;
	_pageObject = nullptr;
	_hoverObj = nullptr;
	_hoverLine = -1;
	_state = BOOKSTATE::CLOSED;
}

void Notebook::addHyperlink(int32 id1, int32 id2) {
	auto *invObject = _vm->_dialogs->getInvObjectT3(id1);

	if (invObject->getTitle() != 0) {
		error("A clue can only be hyperlinked if it only has one title!");
		return;
	}

	invObject = _vm->_dialogs->getInvObjectT3(id2);

	if (invObject->getTitle() != 0) {
		error("A clue can only be hyperlinked if it only has one title!");
		return;
	}

	uint32 i;
	for (i = 0; i < MAX_HYPERS; ++i) {
		int32 curr_id1 = _hyperlinks[i].id1;
		if (curr_id1 == 0) {
			_hyperlinks[i].id1 = id1;
			_hyperlinks[i].id2 = id2;
			return;
		}

		if ((curr_id1 == id1) || (id1 == _hyperlinks[i].id2)) {
			if ((curr_id1 != id2) && (id2 != _hyperlinks[i].id2)) {
				error("A clue/title can only be hyperlinked to one other clue/title!");
			}
			return;
		}
	}

	// No free hyperlink entry was found
	error("Too many hyperlinks");
}

void Notebook::clearNotebookPage() {
	setHover(-1);
	if (_prevPage != -1 && (uint32)_prevPage < _numPages) {
		_pages[_prevPage].clear();
	}
	_prevPage = -1;
	if (_currentPage < _numPages)
		_pages[_currentPage].clear();
}

void Notebook::refresh() {
	auto reel = (_currentPage == 0 ? SysReel::NOTEPAD_CLOSED : SysReel::NOTEPAD_OPEN);
	auto film = GetSystemReelFilm(reel);
	InitStepAnimScript(&_anim, _object, film->reels->script, ONE_SECOND / film->frate);
	clearNotebookPage();
	// The original turns on past the last written page and shows blank pages.
	if (_currentPage != 0 && _currentPage < _numPages) {
		_pages[_currentPage].fillIn();
	}
}

int Notebook::addTitle(const InventoryObjectT3 &invObject) {
	int id = invObject.getId();
	assert(invObject.isNotebookTitle());
	for (uint32 i = 0; i < _numPages; i++) {
		if (_pages[i].getTitle() == id) {
			return i;
		}
	}
	int linkedFromPage = invObject.getUnknown();

	// 0 page is the closed notebook, has no entries.
	if (linkedFromPage != 0) {
		// Allocate a line on the linked from page.
		assert(_pages[linkedFromPage].getTitle() != 0);
		_pages[linkedFromPage].addLine(id);
	}
	int pageIndex = _numPages++;
	_pages[pageIndex].setTitle(id);
	return pageIndex;
}

void Notebook::addClue(const InventoryObjectT3 &invObject) {
	if (invObject.getUnknown() == 0) {
		// PC432CC9 shares one unnamed page for the two sketches.
		int page = getUntitledPage();
		if (page == -1) {
			assert(_numPages < MAX_PAGES);
			page = _numPages++;
		}
		_pages[page].addLine(invObject.getId());
		return;
	}
	// Add title if missing, otherwise just get the page it's on.
	auto titleObject = _vm->_dialogs->getInvObjectT3(invObject.getUnknown());
	int pageIndex = addTitle(*titleObject);
	_pages[pageIndex].addLine(invObject.getId());
	if (invObject.getTitle() != 0) {
		auto secondTitleObject = _vm->_dialogs->getInvObjectT3(invObject.getTitle());
		pageIndex = addTitle(*secondTitleObject);
		_pages[pageIndex].addLine(invObject.getId());
	}
}

void Notebook::addClue(int id) {
	auto invObject = _vm->_dialogs->getInvObjectT3(id);
	if (invObject->isNotebookTitle()) {
		addTitle(*invObject);
	} else {
		addClue(*invObject);
	}
}

bool Notebook::containsClue(int id) {
	for (uint32 i = 1; i < _numPages; ++i)
		if (_pages[i].containsClue(id))
			return true;
	return false;
}

int Notebook::getPageWithTitle(int id) {
	for (uint32 i = 0; i < _numPages; i++) {
		if (_pages[i].getTitle() == id) {
			return i;
		}
	}
	return -1;
}

int Notebook::getUntitledPage() const {
	for (uint32 i = 1; i < _numPages; ++i)
		if (_pages[i].getTitle() == 0)
			return i;
	return -1;
}

// Margin (in pixels) added around each entry when the assist option is on.
static const int ASSIST_MARGIN_X = 10;
static const int ASSIST_MARGIN_Y = 7;

// Finds the entry nearest to the pointer that lies within the assist margin.
int Notebook::assistedLine(const Common::Point &point) const {
	if (_currentPage >= _numPages)
		return -1;
	const bool sketchPage = _pages[_currentPage].getTitle() == 0;
	int best = -1, bestDist = 0x7fffffff;
	for (int i = 0; i < _polygons->numLineRegions(); i++) {
		const Common::Rect r = _polygons->lineBounds(i);
		if (r.isEmpty())
			continue;
		const int entry = sketchPage ? i / 4 : i;
		if (!_pages[_currentPage].getClueForLine(entry))
			continue;
		const int dx = MAX(MAX(r.left - point.x, point.x - (r.right - 1)), 0);
		const int dy = MAX(MAX(r.top - point.y, point.y - (r.bottom - 1)), 0);
		if (dx > ASSIST_MARGIN_X || dy > ASSIST_MARGIN_Y)
			continue;
		if (dx + dy < bestDist) {
			bestDist = dx + dy;
			best = i;
		}
	}
	return best;
}

Common::Rect Notebook::lineRect(int line) const {
	Common::Rect r;
	const bool sketchPage = _currentPage < _numPages && _pages[_currentPage].getTitle() == 0;
	const int first = sketchPage ? line * 4 : line;
	const int last = sketchPage ? first + 3 : first;
	for (int i = first; i <= last; i++) {
		const Common::Rect b = _polygons->lineBounds(i);
		if (b.isEmpty())
			continue;
		if (r.isEmpty())
			r = b;
		else
			r.extend(b);
	}
	return r;
}

void Notebook::setHover(int line) {
	if (line == _hoverLine)
		return;
	MultiDeleteObjectIfExists(FIELD_STATUS, &_hoverObj);
	_hoverLine = -1;
	if (line < 0)
		return;
	const Common::Rect r = lineRect(line);
	if (r.isEmpty())
		return;
	_hoverObj = TranslucentObject(r.width(), r.height());
	MultiInsertObject(_vm->_bg->GetPlayfieldList(FIELD_STATUS), _hoverObj);
	// Above the page and its entries: the dark translucent band shades the line.
	MultiSetAniXYZ(_hoverObj, r.left, r.top, 18);
	_hoverLine = line;
}

int Notebook::pointedLine(const Common::Point &point) const {
	int line = _polygons->lineHit(point);
	if (_assist) {
		// Also look around when the exact hit is an empty line of the page.
		const bool sketch = _currentPage < _numPages && _pages[_currentPage].getTitle() == 0;
		const int entry = (line >= 0 && sketch) ? line / 4 : line;
		const bool hasClue = line >= 0 && _currentPage < _numPages && _pages[_currentPage].getClueForLine(entry) != 0;
		if (!hasClue) {
			const int near = assistedLine(point);
			if (near >= 0)
				line = near;
		}
	}
	// PC43258C gives each entry on the unnamed sketch page four rows.
	if (line >= 0 && _currentPage < _numPages && _pages[_currentPage].getTitle() == 0)
		line /= 4;
	return line;
}

void Notebook::followClue(int id) {
	// PC432788 switches between an entry's two pages, or follows its hyperlink.
	int first = -1, second = -1;
	for (uint32 i = 1; i < _numPages; ++i) {
		if (!_pages[i].containsClue(id))
			continue;
		if (first == -1)
			first = i;
		else
			second = i;
	}
	if (second != -1) {
		setNextPage(_currentPage == (uint32)first ? second : first);
		refresh();
		return;
	}
	for (const HYPERLINK &link : _hyperlinks) {
		int other = link.id1 == id ? link.id2 : (link.id2 == id ? link.id1 : 0);
		if (!other)
			continue;
		for (uint32 i = 1; i < _numPages; ++i) {
			if (_pages[i].containsClue(other)) {
				setNextPage(i);
				refresh();
				return;
			}
		}
	}
}

void Notebook::crossClue(int id) {
	auto invObject = _vm->_dialogs->getInvObjectT3(id);
	if (invObject->isNotebookTitle()) {
		return;
	}
	if (invObject->getUnknown() == 0) {
		int page = getUntitledPage();
		if (page != -1 && _pages[page].containsClue(id))
			_pages[page].crossClue(id);
		return;
	}
	int titles[2] = {
		invObject->getUnknown(),
		invObject->getTitle()
	};
	for (int i = 0; i < 2; i++) {
		if (titles[i] == 0) {
			continue;
		}
		int page = getPageWithTitle(titles[i]);
		// PC 432E4C skips crossing when lookup 431C74 finds no acquired clue.
		if (page != -1 && _pages[page].containsClue(id)) {
			_pages[page].crossClue(id);
		}
	}
}

void InitNotebookAnim(OBJECT **obj, ANIM &anim, SysReel reel, int zPosition) {
	auto film = GetSystemReelFilm(reel);
	MultiDeleteObjectIfExists(FIELD_STATUS, obj);
	*obj = InsertReelObj(film->reels);
	MultiSetZPosition(*obj, zPosition);
	InitStepAnimScript(&anim, *obj, film->reels->script, ONE_SECOND / film->frate);
}

void Notebook::setNextPage(int pageIndex) {
	assert(_prevPage == -1 || _prevPage == (int32)_currentPage); // Check that we've cleaned any outstanding page.
	_prevPage = _currentPage;
	_currentPage = pageIndex;
}

void Notebook::pageFlip(bool up) {
	// Ignore a turn while the page of the last turn is still waiting to be cleared.
	if (_prevPage != -1 && _prevPage != (int32)_currentPage)
		return;
	if (up && _currentPage == 0) {
		// Turning back from the cover closes the book.
		close();
		return;
	}
	if (up ? _currentPage == 1 : _currentPage == 0) {
		// The cover and the first page change places without a turning page.
		setNextPage(up ? 0 : 1);
		refresh();
		return;
	}
	setNextPage(_currentPage + (up ? -1 : 1));
	SysReel reel = (up ? SysReel::NOTEPAD_FLIPUP : SysReel::NOTEPAD_FLIPDOWN);
	InitNotebookAnim(&_pageObject, _pageAnim, reel, 19);
	PlaySoundReels(_vm->_systemReel->get(reel));
	_state = BOOKSTATE::PAGEFLIP;
}

void Notebook::show(bool isOpen, bool keepPage) {
	_assist = ConfMan.hasKey("noir_notebook_assist") && ConfMan.getBool("noir_notebook_assist");
	auto reel = (isOpen ? SysReel::NOTEPAD_OPEN : SysReel::NOTEPAD_OPENING);
	InitNotebookAnim(&_object, _anim, reel, Z_INV_MFRAME);

	_state = (isOpen ? BOOKSTATE::OPENED : BOOKSTATE::OPEN_ANIMATING);
	setNextPage(keepPage && _currentPage ? _currentPage : 1);
	// While the book is still opening, refresh() would replace the opening
	// animation with the open-book reel, which never reports ScriptFinished:
	// the state would stay OPEN_ANIMATING (clues unusable) until a page flip.
	// stepAnimScripts() refreshes when the opening animation ends.
	if (isOpen)
		refresh();
	DisableTags(); // Tags disabled in Notebook
	DisablePointing(); // Pointing disabled in Notebook
}

bool Notebook::isOpen() const {
	return _state != BOOKSTATE::CLOSED;
}

void Notebook::close() {
	clearNotebookPage();
	MultiDeleteObjectIfExists(FIELD_STATUS, &_object);
	MultiDeleteObjectIfExists(FIELD_STATUS, &_pageObject);
	_state = BOOKSTATE::CLOSED;
	if (!_vm->_dialogs->inventoryOrNotebookActive()) {
		EnablePointing();
		EnableTags();
	}
	_vm->_dialogs->hideConversation(false);
}

void Notebook::stepAnimScripts() {
	if (_state == BOOKSTATE::OPEN_ANIMATING) {
		auto state = StepAnimScript(&_anim);
		if (state == ScriptFinished) {
			_state = BOOKSTATE::OPENED;
			refresh();
		}
	}
	if (_state == BOOKSTATE::PAGEFLIP) {
		auto state = StepAnimScript(&_pageAnim);
		if (state == ScriptFinished) {
			MultiDeleteObjectIfExists(FIELD_STATUS, &_pageObject);
			_state = BOOKSTATE::OPENED;
			refresh();
		}
	}
}

int32 Notebook::GetPointedClue(const Common::Point &point, bool includeTitles) const {
	if (_state != BOOKSTATE::OPENED || _currentPage == 0 || _currentPage >= _numPages) {
		return 0;
	}
	int clue = _pages[_currentPage].getClueForLine(pointedLine(point));
	if (clue && !includeTitles && _vm->_dialogs->getInvObjectT3(clue)->isNotebookTitle())
		return 0;
	return clue;
}

int Notebook::pointedEntry(int *x, int *y, bool update) const {
	const int clue = GetPointedClue(Common::Point(*x, *y), true);
	if (!clue)
		return 0;
	if (update)
		_pages[_currentPage].labelPosition(pointedLine(Common::Point(*x, *y)), x, y);
	return clue;
}

bool Notebook::handlePointer(const Common::Point &point) {
	if (!isOpen()) {
		return 0;
	}
	auto inside  = _polygons->isInsideNotebook(point);
	if (inside) {
		auto hit = pointedLine(point);
		if (_currentPage < _numPages)
			_pages[_currentPage].handlePointAtLine(hit);
		if (_assist) {
			const bool hasClue = _state == BOOKSTATE::OPENED && _currentPage != 0 && _currentPage < _numPages &&
				_pages[_currentPage].getClueForLine(hit) != 0;
			setHover(hasClue ? hit : -1);
		}
		return true; // We handled the pointer
	}
	if (_assist)
		setHover(-1);
	return false;
}

bool Notebook::handleEvent(PLR_EVENT pEvent, const Common::Point &coOrds) {
	if (!isOpen()) { // TODO: Clicking outside should close the notebook
		return false;
	}
	switch(pEvent) {
	case PLR_ACTION:
	case PLR_LOOK: {
		const int clue = GetPointedClue(coOrds, pEvent == PLR_ACTION);
		if (!clue) {
			// PC432A29/432AB4: right/action in notebook dead space
			// cancels the held clue; page corners retain their normal action.
			const auto poly = _polygons->mostSpecificHit(coOrds);
			if (poly == NoteBookPoly::NEXT)
				return handleEvent(PLR_PGUP, coOrds);
			if (poly == NoteBookPoly::PREV)
				return handleEvent(PLR_PGDN, coOrds);
			_vm->_dialogs->holdItem(INV_NOICON);
		} else if (pEvent == PLR_LOOK) {
			_vm->_dialogs->invClueEvent(clue, LOOK);
		} else {
			const int held = _vm->_dialogs->whichItemHeld();
			if (!held || _vm->_dialogs->getInvObjectT3(clue)->isNotebookTitle())
				followClue(clue);
			else if (held != clue)
				_vm->_dialogs->invClueEvent(clue, ACTION);
		}
		return true;
	}
	case PLR_WALKTO: {
		// Handle clue-clicks
		auto poly = _polygons->mostSpecificHit(coOrds);
		if (_assist && poly == NoteBookPoly::NONE && GetPointedClue(coOrds, true))
			poly = NoteBookPoly::MAIN; // a click in the widened margin of an entry
		switch (poly) {
		case NoteBookPoly::NEXT:
			handleEvent(PLR_PGUP, coOrds);
			return true;
		case NoteBookPoly::PREV:
			handleEvent(PLR_PGDN, coOrds);
			return true;
		case NoteBookPoly::NONE:
			handleEvent(PLR_ESCAPE, coOrds);
			return true;
		default:
			int clue = GetPointedClue(coOrds, true);
			if (clue && !_vm->_dialogs->isConvWindow() && _vm->_dialogs->getInvObjectT3(clue)->isNotebookTitle()) {
				// An index entry (or a page title): go to its page.
				followClue(clue);
			} else if (clue) {
				const int held = _vm->_dialogs->whichItemHeld();
				if (_vm->_dialogs->isConvWindow())
					_vm->_dialogs->convAction(NOOBJECT, clue);
				else if (_assist && held && held != clue)
					_vm->_dialogs->invClueEvent(clue, ACTION); // second click combines the held clue
				else
					_vm->_dialogs->invClueEvent(clue, PICKUP);
			}
			return true;
		}
	}

	case PLR_ESCAPE:
		close();
		return true;
	case PLR_PGUP:
		pageFlip(true);
		return true;
	case PLR_PGDN:
		pageFlip(false);
		return true;
	case PLR_HOME:
	case PLR_END:
	default:
		return false;
	}
	return false;
}

} // End of namespace Tinsel
