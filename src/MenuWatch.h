#pragma once

// Which of the game's menus are open, from its open/close events. (Asking the UI each frame holds a reference to the menu
// itself, which in Real Videos left the workshop menu's icons stuck on screen.)
namespace pt::menus
{
	void               Watch();  // once; safe to call again
	[[nodiscard]] bool Workshop() noexcept;
	[[nodiscard]] bool Blocking() noexcept;  // one where our key means nothing (any but the workshop's)
}
