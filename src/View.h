#pragma once

// Where things in the world are on the screen, in the frame that's about to be shown.
namespace pt::view
{
	struct Spot
	{
		float x, y;  // 0..1 across and down the screen
	};

	void Install();  // once; safe to call again (the game's thread)

	// all of a_points, or nothing when any of them is behind you (the render thread)
	[[nodiscard]] std::optional<std::array<Spot, 8>> Project(const std::array<RE::NiPoint3, 8>& a_points);
}
