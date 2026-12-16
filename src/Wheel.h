#pragma once

// The mouse wheel, before build mode gets it (it moves what you're holding nearer and further). F4SE Menu Framework only
// listens at the player's controls and the camera: the menus', build mode's too, get theirs separately.
namespace pt::wheel
{
	void Install(void (*a_turned)(bool a_up));  // once; safe to call again
	void Take(bool a_take) noexcept;            // ours from now on, or the game's again
}
