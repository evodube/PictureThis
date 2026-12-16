#pragma once

// Walking about while the menu's open. The framework keeps every key from the game meanwhile: these are handed to the
// player's controls directly.
namespace pt::stroll
{
	void Install();                             // once; safe to call again
	void Set(float a_right, float a_forward) noexcept;  // -1..1 each; 0, 0: standing still
	void Apply();                               // the game's thread, every frame the menu's open
}
