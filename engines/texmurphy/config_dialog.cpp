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

#include "texmurphy/config_dialog.h"
#include "texmurphy/ap_archive.h"
#include "texmurphy/exe_data.h"
#include "texmurphy/screen.h"
#include "texmurphy/texmurphy.h"

#include "common/file.h"
#include "common/formats/ini-file.h"
#include "common/ptr.h"
#include "common/system.h"
#include "common/textconsole.h"

namespace TexMurphy {

enum {
	kPaletteElement = 7,
	kTopElement = 8,
	kBottomElement = 9,
	kImagesElement = 10,
	kBottomY = 0xf0,

	kSpots = 0x86cd0,
	kSpotSize = 14,
	kCodeBase = 0x10000, ///< The data has the addresses in the code segment.
	kSpotsEnd = 0xff,
	kFillColor = 0x1d,

	kTestImage = 0,
	kUpImage = 2,
	kDownImage = 4,
	kCheckedImage = 6,
	kUncheckedImage = 7,
	kSetSoundImage = 8,
	kOkImage = 10,
	kHelpImage = 14,
	kCancelImage = 16,
	kStepTicks = 4,
	kMaxVolume = 100,

	// The handlers of the spots.
	kOk = 0x129a8,
	kHelpButton = 0x129e6,
	kHelpKey = 0x129f7,
	kCancel = 0x12a25,
	kTestDrives = 0x12ac6, ///< Up to the next one.
	kDriveArrows = 0x12af3,
	kTestVideo = 0x12ce6,
	kDigitalOn = 0x12d20,
	kDigitalOff = 0x12d31,
	kTestDigital = 0x12d77,
	kDigitalUp = 0x12db0,
	kDigitalDown = 0x12de9,
	kMidiOn = 0x12e22,
	kMidiOff = 0x12e33,
	kTestMidi = 0x12e6c,
	kMidiUp = 0x12ea5,
	kMidiDown = 0x12edb,
	kSetSound = 0x12f55,
	kToggleCaptions = 0x13009,
	kCaptions = 0x13029,
	kHints = 0x13054,
	kSpeed = 0x1307f,
	kMouseSpeed = 0x130ae,
	kTilt = 0x130dd,
	kWindow = 0x13108,
	kQuality = 0x13153,
	kAutoWindow = 0x13182,
	kLetterbox = 0x131a2,
	kHandlerSize = 4,
	kWindowCount = 10,
	kLevelCount = 3,

	// Texts with control codes, and areas of the values.
	kDriveColors = 0x8708c,
	kDriveAreas = 0x8709a,
	kDriveTexts = 0x870d2,
	kRateAreas = 0x870fa,
	kBurstAreas = 0x87132,
	kAreaSize = 14,
	kDriveTextSize = 10,
	kDriveCount = 4,
	kMemoryText = 0x86c1a,
	kMemoryUnit = 0x86bf3,
	kVideoArea = 0x86c9f,
	kVideoText = 0x86cad,
	kVideoWidth = 0x86c85,
	kVideoLabel = 0x86c91,
	kVideoColon = 0x86c97,
	kVideoColors = 0x86cbf,
	kVideoUnit = 0x86c9a,
	kRightWidth = 0x274 - 0x1ee,
	kSoundWidth = 0x9c - 0x10,
	kDigitalColors = 0x871f2,
	kDigitalName = 0x87200,
	kDigitalMode = 0x8720a,
	kDigitalPort = 0x87214,
	kDigitalInterrupt = 0x8721e,
	kDigitalDma = 0x87228,
	kDigitalVolumeText = 0x87232,
	kDigitalVolumeArea = 0x87244,
	kMidiColors = 0x87252,
	kMidiName = 0x87260,
	kMidiPort = 0x8726a,
	kMidiVolumeText = 0x87274,
	kMidiVolumeArea = 0x87286,
	kModes = 0x8704a,
	kMode16BitStereo = 3,

	// The part of the screen that the test of the video card rolls (0x13e4d).
	kRollX = 12,
	kRollY = 10,
	kRollWidth = 0x98,
	kRollHeight = 0x89,
	kRollBytes = 0x36a720,

	kMemory = 13728 ///< In kB, what the original finds in DOSBox with 16 MB.
};

ConfigDialog::ConfigDialog(TexMurphyEngine *engine, Screen &screen, const ExeData &exe) : Dialog(engine, screen, exe, kSpots),
		_game(*engine->game()), _videoSpeed(0), _accepted(false), _reopen(false) {
	// What the setup of the installed game found.
	Common::INIFile file;
	if (!file.loadFromFile(Common::Path("CONFIG.INI")))
		file.loadFromFile(Common::Path("DEFAULT.INI"));
	static const struct {
		const char *section, *key, *fallback;
	} keys[] = {
		{ "DIGI_CONFIG", "IoAddr", "220" }, { "DIGI_CONFIG", "Int", "5" }, { "DIGI_CONFIG", "DMA", "5" }, { "MIDI_CONFIG", "IoAddr", "330" }
	};
	for (uint i = 0; i < ARRAYSIZE(keys); i++) {
		if (!file.getKey(keys[i].key, keys[i].section, _hardware[i]))
			_hardware[i] = keys[i].fallback;
		if (_hardware[i].hasPrefixIgnoreCase("0x"))
			_hardware[i] = _hardware[i].substr(2);
		_hardware[i].toUppercase();
	}
	Common::String value;
	for (uint i = 0; i < kDriveCount; i++)
		_drives += file.getKey(Common::String::format("Disk%u", i + 1), "CD_MAP", value) && !value.empty() ? value[0] : 'D';
	if (file.getKey("TransferRate", "VIDEO", value))
		_videoSpeed = atoi(value.c_str());
}

static Common::Array<byte> readPicture(APArchive &archive, uint element) {
	Common::ScopedPtr<APArchive> part(archive.openNested(element));
	Common::ScopedPtr<Common::SeekableReadStream> stream(part ? part->createRawStream(0) : nullptr);
	if (!stream)
		error("LSGRPH.AP has no picture %u", element);
	return readAll(*stream);
}

void ConfigDialog::load() {
	APArchive archive;
	if (!archive.open("LSGRPH.AP") || archive.size() <= kImagesElement)
		error("Cannot read LSGRPH.AP");
	_top = readPicture(archive, kTopElement);
	_bottom = readPicture(archive, kBottomElement);
	Common::ScopedPtr<APArchive> images(archive.openNested(kImagesElement));
	Common::ScopedPtr<Common::SeekableReadStream> palette(archive.createStream(kPaletteElement));
	if (!images || !palette || palette->read(_screen.palette(), 768) != 768)
		error("LSGRPH.AP has no pictures for the settings");
	loadImages(*images);
}

void ConfigDialog::printCentered(const Common::String &text, int width) {
	_textX += MAX(width - printWidth(text), 0) / 2;
	print(text);
}

void ConfigDialog::drawDigitalVolume() {
	// 0x13725
	_screen.fillRect(rect(kDigitalVolumeArea), kFillColor);
	print(kDigitalVolumeText);
	print(Common::String::format("%d", _game._digitalVolume));
}

void ConfigDialog::drawMidiVolume() {
	// 0x13858
	_screen.fillRect(rect(kMidiVolumeArea), kFillColor);
	print(kMidiVolumeText);
	print(Common::String::format("%d", _game._midiVolume));
}

void ConfigDialog::drawVideoSpeed() {
	// 0x13c70
	_screen.fillRect(rect(kVideoArea), kFillColor);
	const Common::String number = Common::String::format("%u", _videoSpeed);
	print(kVideoText);
	_textX += (kRightWidth - (printWidth(_exe.string(kVideoWidth)) + 1 + printWidth(number))) / 2;
	print(kVideoLabel);
	_textX++;
	print(kVideoColon);
	print(kVideoColors);
	print(number);
	print(kVideoUnit);
}

void ConfigDialog::drawChoice(uint value, uint count, uint32 handler) {
	for (uint32 entry = kSpots; _exe.u8(entry) != kSpotsEnd; entry += kSpotSize) {
		const uint32 address = _exe.u32(entry + 10) + kCodeBase;
		if (address >= handler && address < handler + count * kHandlerSize)
			drawImage((address - handler) / kHandlerSize == value ? kCheckedImage : kUncheckedImage, _exe.u16(entry + 6), _exe.u16(entry + 2));
	}
}

void ConfigDialog::drawChoices() {
	// 0x131c2 to 0x13625
	drawChoice(_game._walkWindow, kWindowCount, kWindow);
	drawChoice(_game._digitalOn ? 0 : 1, 1, kDigitalOn);
	drawChoice(_game._digitalOn ? 1 : 0, 1, kDigitalOff);
	drawChoice(_game._midiOn ? 0 : 1, 1, kMidiOn);
	drawChoice(_game._midiOn ? 1 : 0, 1, kMidiOff);
	drawChoice(_game._textOn ? 0 : 1, 2, kCaptions);
	drawChoice(_game._hintsOn ? 0 : 1, 2, kHints);
	drawChoice(_game._speed, kLevelCount, kSpeed);
	drawChoice(_game._mouseSpeed, kLevelCount, kMouseSpeed);
	drawChoice(_game._swapLook ? 0 : 1, 2, kTilt);
	drawChoice(_game._detail, kLevelCount, kQuality);
	drawChoice(_game._autoWindow ? 0 : 1, 1, kAutoWindow);
	drawChoice(_game._letterbox ? 0 : 1, 1, kLetterbox);
}

void ConfigDialog::drawAll() {
	_screen.clear();
	_screen.drawSprite(_top.data(), _top.size(), 0, 0);
	_screen.drawSprite(_bottom.data(), _bottom.size(), 0, kBottomY);
	_screen.present("dialog");
	_screen.fadeIn(0, 256, 8, "dialog-fade");

	// 0x138a5 and 0x138bc. The rates are empty without a test.
	for (uint i = 0; i < kDriveCount; i++) {
		print(kDriveColors);
		_screen.fillRect(rect(kDriveAreas + i * kAreaSize), kFillColor);
		print(kDriveTexts + i * kDriveTextSize);
		print(Common::String(_drives[i]) + ':');
		_screen.fillRect(rect(kRateAreas + i * kAreaSize), kFillColor);
		_screen.fillRect(rect(kBurstAreas + i * kAreaSize), kFillColor);
	}
	// 0x13bf4
	print(kMemoryText);
	printCentered(Common::String::format("%u", kMemory) + _exe.string(kMemoryUnit), kRightWidth);
	drawVideoSpeed();
	drawChoices();
	// 0x13626
	print(kDigitalColors);
	print(kDigitalName);
	printCentered("Sound Blaster 16", kSoundWidth);
	print(kDigitalMode);
	printCentered(_exe.string(_exe.pointer(kModes + kMode16BitStereo * 4)), kSoundWidth);
	print(kDigitalPort);
	print(_hardware[0] + 'h');
	print(kDigitalInterrupt);
	print(_hardware[1]);
	print(kDigitalDma);
	print(_hardware[2]);
	drawDigitalVolume();
	// 0x137f3
	print(kMidiColors);
	print(kMidiName);
	printCentered("MPU 401 General Midi", kSoundWidth);
	print(kMidiPort);
	print(_hardware[3] + 'h');
	drawMidiVolume();
	_screen.present("dialog");
}

void ConfigDialog::step(int &value, int change, uint index, void (ConfigDialog::*redraw)()) {
	// 0x12db0, 0x12f0f and 0x12f32
	if (value + change < 0 || value + change > kMaxVolume)
		return;
	value += change;
	_engine->syncSoundSettings();
	const Common::Rect area = spot(index);
	const uint image = change > 0 ? kUpImage : kDownImage;
	drawImage(image, area.left, area.top);
	(this->*redraw)();
	_screen.present("dialog-button");
	_engine->waitTicks(kStepTicks);
	drawImage(image + 1, area.left, area.top);
	_screen.present("dialog");
	_engine->waitTicks(kStepTicks);
}

void ConfigDialog::testVideo() {
	// 0x13e4d
	Graphics::Surface &surface = _screen.surface();
	Common::Array<byte> pixels(kRollWidth * kRollHeight);
	for (uint y = 0; y < kRollHeight; y++)
		memcpy(&pixels[y * kRollWidth], surface.getBasePtr(kRollX, kRollY + y), kRollWidth);
	_engine->showMouse(false);
	uint32 time = 0;
	for (uint shift = 1; shift <= kRollHeight; shift++) {
		const uint32 start = g_system->getMillis();
		for (uint y = 0; y < kRollHeight; y++)
			memcpy(surface.getBasePtr(kRollX, kRollY + y), &pixels[(y + shift) % kRollHeight * kRollWidth], kRollWidth);
		// The original times its writes to the video memory, which present() does here. The wait
		// for the retrace only keeps the roll visible and is not timed.
		_screen.present("dialog-roll");
		time += g_system->getMillis() - start;
		_engine->waitRetrace();
	}
	// The time is in 1/120 s.
	const uint32 ticks = MAX<uint32>(time * 120 / 1000, 1);
	_videoSpeed = (kRollBytes << 6) / ((ticks << 16) / 120);
	drawVideoSpeed();
	_screen.present("dialog");
	_engine->showMouse(true);
}

void ConfigDialog::stopSounds() {
	_game._music.stop();
	_game.stopAllSounds();
	_game.playSpecialSound(Common::Array<byte>());
}

void ConfigDialog::help() {
	// 0x129f7
	stopSounds();
	_game.help();
	_reopen = true;
}

bool ConfigDialog::handle(uint index) {
	const uint32 handler = _exe.u32(kSpots + index * kSpotSize + 10) + kCodeBase;
	switch (handler) {
	case kOk:
		_accepted = pressButton(kOkImage, index);
		if (_accepted)
			_game.saveSettings();
		return _accepted;
	case kHelpButton:
		if (pressButton(kHelpImage, index))
			help();
		return _reopen;
	case kHelpKey:
		help();
		return true;
	case kCancel:
		if (!pressButton(kCancelImage, index))
			return false;
		_game.loadSettings();
		return true;
	case kTestVideo:
		if (pressButton(kTestImage, index))
			testVideo();
		return false;
	case kDigitalOn:
	case kDigitalOff:
		_game._digitalOn = handler == kDigitalOn;
		if (!_game._digitalOn)
			_game.playSpecialSound(Common::Array<byte>());
		_engine->syncSoundSettings();
		break;
	case kTestDigital: {
		Common::File file;
		if (_game._digitalOn && pressButton(kTestImage, index) && file.open("TEST.WAV"))
			_game.playSpecialSound(readAll(file));
		return false;
	}
	case kDigitalUp:
	case kDigitalDown:
		step(_game._digitalVolume, handler == kDigitalUp ? 1 : -1, index, &ConfigDialog::drawDigitalVolume);
		return false;
	case kMidiOn:
	case kMidiOff:
		_game._midiOn = handler == kMidiOn;
		if (!_game._midiOn)
			_game._music.stop();
		_engine->syncSoundSettings();
		break;
	case kTestMidi: {
		Common::File file;
		if (_game._midiOn && pressButton(kTestImage, index) && file.open("TEST.HMP")) {
			_game._music.load(readAll(file));
			_game._music.play(false);
		}
		return false;
	}
	case kMidiUp:
	case kMidiDown:
		step(_game._midiVolume, handler == kMidiUp ? 1 : -1, index, &ConfigDialog::drawMidiVolume);
		return false;
	case kSetSound:
		// The setup of the sound cards is the one of ScummVM.
		if (pressButton(kSetSoundImage, index)) {
			_engine->openMainMenuDialog();
			_engine->clearInput();
		}
		return _engine->isLoadRequested();
	case kToggleCaptions:
		_game._textOn = !_game._textOn;
		break;
	case kAutoWindow:
		_game._autoWindow = !_game._autoWindow;
		break;
	case kLetterbox:
		_game._letterbox = !_game._letterbox;
		break;
	default:
		if (handler >= kTestDrives && handler < kDriveArrows) {
			// The test reads a file that is on none of the discs.
			pressButton(kTestImage, index);
			return false;
		}
		if (handler >= kDriveArrows && handler < kTestVideo)
			return false; // There is only one drive.
		if (handler >= kCaptions && handler < kCaptions + 2 * kHandlerSize)
			_game._textOn = handler == kCaptions;
		else if (handler >= kHints && handler < kHints + 2 * kHandlerSize)
			_game._hintsOn = handler == kHints;
		else if (handler >= kTilt && handler < kTilt + 2 * kHandlerSize)
			_game._swapLook = handler == kTilt;
		else if (handler >= kSpeed && handler < kSpeed + kLevelCount * kHandlerSize)
			_game._speed = (handler - kSpeed) / kHandlerSize;
		else if (handler >= kMouseSpeed && handler < kMouseSpeed + kLevelCount * kHandlerSize)
			_game._mouseSpeed = (handler - kMouseSpeed) / kHandlerSize;
		else if (handler >= kWindow && handler < kWindow + kWindowCount * kHandlerSize)
			_game._walkWindow = (handler - kWindow) / kHandlerSize;
		else if (handler >= kQuality && handler < kQuality + kLevelCount * kHandlerSize)
			_game._detail = (handler - kQuality) / kHandlerSize;
		else
			error("The handler %x of the settings is unknown", handler);
		break;
	}
	drawChoices();
	_screen.present("dialog");
	if (handler == kToggleCaptions || handler == kAutoWindow || handler == kLetterbox) {
		// 0x2d47f
		while (!_engine->shouldQuit() && (_engine->isLeftDown() || _engine->isRightDown()))
			_engine->waitTicks(1);
	}
	return false;
}

bool ConfigDialog::run() {
	const Common::Array<byte> song = _game._music.song();
	const bool playing = _game._music.isPlaying();
	do {
		_reopen = false;
		stopSounds();
		_engine->showMouse(false);
		_screen.fadeOut();
		load();
		drawAll();
		_engine->showMouse(true);
		_engine->clearInput();
		bool done = false;
		while (!done && !_engine->shouldQuit() && !_engine->isLoadRequested()) {
			// 0x2d320: the key of a spot, or any button of the mouse as long as it is held.
			_engine->waitTicks(1);
			const byte key = _engine->hasKey() ? UAKMGame::scanCode(_engine->takeKey()) : 0;
			Common::Point pos = _engine->mousePos();
			const bool clicked = _engine->takeClick(pos);
			const bool held = clicked || _engine->takeRightClick() || _engine->isLeftDown() || _engine->isRightDown();
			if (!clicked)
				pos = _engine->mousePos();
			if (!key && !held)
				continue;
			for (uint i = 0; _exe.u8(kSpots + i * kSpotSize) != kSpotsEnd; i++) {
				if ((key && _exe.u8(kSpots + i * kSpotSize) == key) || (held && spot(i).contains(pos))) {
					done = handle(i);
					break;
				}
			}
		}
		stopSounds();
	} while (_reopen && !_engine->shouldQuit());

	_engine->showMouse(false);
	_screen.fadeOut();
	_screen.clear();
	_screen.present("dialog-closed");
	_game.applySettings();
	// 0x2d258: the song starts again.
	_game._music.load(song);
	if (playing)
		_game._music.play(true);
	return _accepted;
}

} // End of namespace TexMurphy
