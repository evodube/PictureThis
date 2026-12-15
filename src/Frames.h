#pragma once

// The finishes a frame can have. The game's frames take their colour from a few shared textures; FRAMED by Glitchfinder has
// those same textures in other woods (Textures\PictureThis\Frames, its files unchanged), so one goes in place of the other.
// No game code in here: tests/ run it.

#include <array>
#include <string>
#include <string_view>

namespace pt::frames
{
	struct Finish
	{
		const char* label;    // Strings.inc
		bool        painted;  // which of FRAMED's sets
		int         number;   // ...and the one in it; 0: as built
	};

	// Saves have a place in this list: never move one, new ones go at the end.
	inline constexpr std::size_t              kCount = 11;
	extern const std::array<Finish, kCount> kFinishes;

	// which of the game's shared textures
	enum class Kind
	{
		kNone,
		kWood,     // the museum's frames, all sizes
		kGeneric,  // the desk frames
		kDresser,  // the "modern" ones
		kCrib
	};

	// a_texture: a texture's path, lower case. kNone: not a frame there's anything else for.
	[[nodiscard]] Kind KindOf(std::string_view a_texture);

	// "WoodFrames05_d.dds"
	[[nodiscard]] std::string FileOf(Kind a_kind, int a_finish);
}
