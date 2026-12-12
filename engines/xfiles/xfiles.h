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

#ifndef XFILES_XFILES_H
#define XFILES_XFILES_H

#include "audio/mixer.h"
#include "common/mutex.h"
#include "common/ptr.h"
#include "engines/advancedDetector.h"
#include "engines/engine.h"
#include "graphics/surface.h"

#include "xfiles/front/host.h"

namespace XFiles {

class Hdb;
class Session;
class MixStream;

/**
 * The ScummVM front of the port (Shiloh `bin/xf.rs`'s window loop): ScummVM events become the Session's input calls,
 * the Session's 640x480 frame goes to the screen, its audio cues to the software mixer (front/host.h Mix) that
 * ScummVM's mixer pulls. Saves are ScummVM savefiles holding the original's `.x` bytes (thumbnail + header from
 * ScummVM's extended saves), so there are as many slots as ScummVM offers.
 */
class XFilesEngine : public Engine {
public:
	XFilesEngine(OSystem *syst, const ADGameDescription *desc);
	~XFilesEngine() override;

	Common::Error run() override;
	bool hasFeature(EngineFeature f) const override;

	bool canLoadGameStateCurrently(Common::U32String *msg = nullptr) override;
	bool canSaveGameStateCurrently(Common::U32String *msg = nullptr) override;
	Common::Error loadGameStream(Common::SeekableReadStream *stream) override;
	Common::Error saveGameStream(Common::WriteStream *stream, bool isAutosave = false) override;
	void pauseEngineIntern(bool pause) override;

	/** The game's own save / load screens opened (Esc menu → Save / Load): ScummVM's dialogs instead. */
	void openSaveDialog();
	void openLoadDialog();

private:
	const ADGameDescription *_desc;
	Common::Path _data;
	Common::SharedPtr<Hdb> _hdb;
	Common::SharedPtr<Hdb> _gam;
	/** every gam / save the session was reloaded from (the session keeps references, Rust's Box::leak) */
	Common::Array<Common::SharedPtr<Hdb> > _keep;
	Session *_sess;
	MixStream *_mix;
	Audio::SoundHandle _mixHandle;
	Graphics::Surface _screen;
	PointerShape _pointer;
	bool _quit;
	/** headless control (xf_ctl): commands appended to a text file, one reply file per command */
	Common::String _ctlPath;
	uint32 _ctlPos;
	uint32 _ctlSeq;
	/** xf_ctl_player: the control file takes player input only (pointer, buttons, keys) and waiting */
	bool _ctlPlayer;

	bool hostRequestLoop();
	void reloadFrom(const Common::SharedPtr<Hdb> &g, bool load);
	void present();
	void handleEvents();
	void setPointer(PointerShape p);
	void ctlPoll();
	bool ctlCommand(const Common::String &line, Common::String &reply);
	bool ctlPlayerCommand(const Common::String &cmd, const Common::String &arg, Common::String &reply);
	void keyDown(uint32 vk, bool space);
	bool choiceShown();
};

} // End of namespace XFiles

#endif
