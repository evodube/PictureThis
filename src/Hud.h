#pragma once

#include "Look.h"

// The pictures as build mode would have them: over the game, in the colour of its own HUD, the painting itself in plain view.
// Drawn inside F4SE Menu Framework's window callback.
namespace pt::Hud
{
	struct Scene
	{
		std::uint32_t     target;  // the painting
		bool              fresh;   // just opened
		look::Shape       fits;    // its canvas's shape
		float             aspect;  // ...width / height; 0: can't tell
		bool              framed;  // its frame can have another finish
		bool              clean;   // its canvas is white as built
		std::atomic<int>& size;    // percent; 0: not ours to change
	};

	struct Result
	{
		bool open;
		bool typing;  // something has the keyboard
	};

	[[nodiscard]] Result Draw(const Scene& a_scene);
	void                 Track(RE::TESObjectREFR* a_painting);  // the game's thread, now and then: where it is, for the line round it
}
