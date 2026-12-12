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

namespace TexMurphy {

const PlainGameDescriptor texMurphyGames[] = {
	{ "uakm", "Under a Killing Moon" },
	{ "pandora", "The Pandora Directive" },
	{ "overseer", "Tex Murphy: Overseer" },
	{ nullptr, nullptr }
};

// The first 5000 bytes of both EXEs are the same DOS/4GW stub, so the sizes
// and the second file tell the games apart.
const ADGameDescription gameDescriptions[] = {
	{
		"uakm",
		"v1.97",
		AD_ENTRY2s(
			"TEX197.EXE", "edc5b0c0caf3d5b01d344cb555d9a085", 930321,
			"ROOMTEXT.AP", "ac0c8f7b54f7c4790700fea85a060523", 113943),
		Common::EN_ANY,
		Common::kPlatformDOS,
		ADGF_UNSTABLE,
		GUIO1(GUIO_NONE)
	},
	{
		"pandora",
		nullptr,
		AD_ENTRY2s(
			"TEX4.EXE", "edc5b0c0caf3d5b01d344cb555d9a085", 1300693,
			"ROOMCODE.AP", "f064752f1c6323589e6d24f45d5e7dc9", 215272),
		Common::EN_ANY,
		Common::kPlatformDOS,
		ADGF_UNSTABLE,
		GUIO1(GUIO_NONE)
	},
	{
		"overseer",
		nullptr,
		AD_ENTRY2s(
			"OVERSEER.EXE", "60cf10aeb150ba28565392cf9176fc7e", 1818624,
			"SOS9505.DLL", "7b714b4a6a52cf668482dc1abbd4a622", 172032),
		Common::EN_ANY,
		Common::kPlatformWindows,
		ADGF_UNSTABLE,
		GUIO1(GUIO_NONE)
	},

	AD_TABLE_END_MARKER
};

} // End of namespace TexMurphy
