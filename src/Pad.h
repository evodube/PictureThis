#pragma once

// A controller, read straight from XInput: the game gets nothing from it while the menu's open
namespace pt::pad
{
	struct State
	{
		bool          here{ false };
		std::uint16_t buttons{ 0 };  // XINPUT_GAMEPAD_...
		float         lt{ 0 }, rt{ 0 }, lx{ 0 }, ly{ 0 }, rx{ 0 }, ry{ 0 };  // 0..1; -1..1, up and right positive
	};

	[[nodiscard]] State Read();
	[[nodiscard]] bool  PlayStation();  // F4SE Menu Framework's been told it's one of those: its signs on the buttons
}
