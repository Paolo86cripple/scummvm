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

#include "common/events.h"
#include "common/savefile.h"
#include "common/system.h"
#include "graphics/font.h"

#include "blackdahlia/blackdahlia.h"

namespace BlackDahlia {

// The original notebook is a free-text notepad: the player types notes into
// a page drawn over NOTEBOOK.PCX, paged with the NOTE0/NOTE1 arrows, and the
// text (max 10238 chars) is kept in BDAHLIA.TXT between sessions.

static const char *kNotebookFile = "blackdahlia-notebook.txt";
static const uint kNotebookMax = 10238;

Common::String BlackDahliaEngine::loadNotebook() {
	Common::String text;
	Common::InSaveFile *in = _saveFileMan->openForLoading(kNotebookFile);
	if (in) {
		while (!in->eos() && text.size() < kNotebookMax) {
			byte c = in->readByte();
			if (in->eos())
				break;
			if (c != '\r')
				text += (char)c;
		}
		delete in;
	}
	return text;
}

void BlackDahliaEngine::saveNotebook(const Common::String &text) {
	Common::OutSaveFile *out = _saveFileMan->openForSaving(kNotebookFile, false);
	if (!out)
		return;
	out->write(text.c_str(), text.size());
	out->finalize();
	delete out;
}

void BlackDahliaEngine::notebook() {
	PalImage page, prevBtn, nextBtn;
	if (!loadImage("notebook.pcx", page)) {
		showMessage("Notebook graphics not found.");
		return;
	}
	loadImage("note0.bbm", prevBtn);
	loadImage("note1.bbm", nextBtn);

	Common::String text = loadNotebook();
	const int px = (kScreenWidth - page.surf.w) / 2;
	const int py = (kScreenHeight - page.surf.h) / 2;
	const Common::Rect area(px + 22, py + 37, px + page.surf.w - 18, py + page.surf.h - 44);
	const int lh = 19; // ruled-line spacing of NOTEBOOK.PCX
	const int linesPerPage = MAX(1, area.height() / lh);
	const Common::Rect prevR(px + 16, py + page.surf.h - 38, px + 16 + MAX<int>(prevBtn.surf.w, 24), py + page.surf.h - 38 + MAX<int>(prevBtn.surf.h, 24));
	const Common::Rect nextR(px + page.surf.w - 16 - MAX<int>(nextBtn.surf.w, 24), py + page.surf.h - 38, px + page.surf.w - 16, py + page.surf.h - 38 + MAX<int>(nextBtn.surf.h, 24));
	const uint32 ink = _format.RGBToColor(40, 30, 70);
	int curPage = -1; // -1: follow the cursor (end of text)
	bool dirty = false;
	setCursor(0);
	_statusText.clear();

	while (!shouldStop()) {
		// wrap: explicit newlines start paragraphs
		Common::Array<Common::String> lines;
		{
			Common::String para;
			for (uint i = 0; i <= text.size(); i++) {
				if (i == text.size() || text[i] == '\n') {
					Common::Array<Common::String> wrapped;
					if (para.empty())
						lines.push_back(Common::String());
					else {
						_noteFontPtr->wordWrapText(para, area.width(), wrapped);
						for (uint j = 0; j < wrapped.size(); j++)
							lines.push_back(wrapped[j]);
						if (!para.empty() && para.lastChar() == ' ' && !wrapped.empty() && _noteFontPtr->getStringWidth(wrapped.back() + " ") > area.width())
							lines.push_back(Common::String());
					}
					para.clear();
				} else {
					para += text[i];
				}
			}
		}
		int pages = MAX<int>(1, (lines.size() + linesPerPage - 1) / linesPerPage);
		int showPage = curPage < 0 ? pages - 1 : MIN(curPage, pages - 1);

		renderFrame();
		blitPal(_screen, page, px, py);
		if (showPage > 0 && prevBtn.surf.getPixels())
			blitPal(_screen, prevBtn, prevR.left, prevR.top);
		if (showPage < pages - 1 && nextBtn.surf.getPixels())
			blitPal(_screen, nextBtn, nextR.left, nextR.top);
		for (int i = 0; i < linesPerPage; i++) {
			int li = showPage * linesPerPage + i;
			if (li >= (int)lines.size())
				break;
			Common::String s = lines[li];
			if (curPage < 0 && li == (int)lines.size() - 1 && (g_system->getMillis() / 500) % 2 == 0)
				s += "_";
			_noteFontPtr->drawString(&_screen, s, area.left, area.top + i * lh, area.width() + 8, ink);
		}
		_noteFontPtr->drawString(&_screen, Common::String::format("%d of %d", showPage + 1, pages),
		                  px, py + page.surf.h - 30, page.surf.w, ink, Graphics::kTextAlignCenter);
		updateScreen();

		bool done = false;
		Common::Event ev;
		pollCtl();
		while (g_system->getEventManager()->pollEvent(ev)) {
			switch (ev.type) {
			case Common::EVENT_MOUSEMOVE:
				_mouse = ev.mouse;
				updateCursor(false);
				break;
			case Common::EVENT_LBUTTONDOWN:
				_mouse = ev.mouse;
				if (prevR.contains(_mouse) && showPage > 0)
					curPage = showPage - 1;
				else if (nextR.contains(_mouse) && showPage < pages - 1)
					curPage = (showPage + 1 == pages - 1) ? -1 : showPage + 1;
				else if (!Common::Rect(px, py, px + page.surf.w, py + page.surf.h).contains(_mouse))
					done = true;
				else
					curPage = -1;
				break;
			case Common::EVENT_RBUTTONDOWN:
				done = true;
				break;
			case Common::EVENT_KEYDOWN:
				if (ev.kbd.keycode == Common::KEYCODE_ESCAPE) {
					if (!ev.kbdRepeat)
						done = true;
				} else if (ev.kbd.keycode == Common::KEYCODE_PAGEUP) {
					curPage = MAX(0, showPage - 1);
				} else if (ev.kbd.keycode == Common::KEYCODE_PAGEDOWN) {
					curPage = showPage + 1 >= pages - 1 ? -1 : showPage + 1;
				} else if (ev.kbd.keycode == Common::KEYCODE_BACKSPACE) {
					if (!text.empty()) {
						text.deleteLastChar();
						dirty = true;
					}
					curPage = -1;
				} else if (ev.kbd.keycode == Common::KEYCODE_RETURN || ev.kbd.keycode == Common::KEYCODE_KP_ENTER) {
					if (text.size() < kNotebookMax) {
						text += '\n';
						dirty = true;
					}
					curPage = -1;
				} else if (ev.kbd.ascii >= 32 && ev.kbd.ascii < 256 && ev.kbd.ascii != 127 && text.size() < kNotebookMax) {
					text += (char)ev.kbd.ascii;
					dirty = true;
					curPage = -1;
				}
				break;
			case Common::EVENT_QUIT:
			case Common::EVENT_RETURN_TO_LAUNCHER:
				done = true;
				break;
			default:
				break;
			}
		}
		if (done)
			break;
		g_system->delayMillis(15);
	}
	if (dirty)
		saveNotebook(text);
	renderFrame();
}

} // End of namespace BlackDahlia
