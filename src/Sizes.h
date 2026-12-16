#pragma once

// Making a blank bigger or smaller while build mode may have it in hand
namespace pt::sizes
{
	// Shown at once, on the model only; the game's own resizing (it may load the model again, and it's what gives it its
	// collision) is left until it's been put down and you've stopped. Percent; what it is then
	int  Change(RE::TESObjectREFR* a_ref, int a_percent);
	void Tick(bool a_choosing);  // the game's thread, a few times a second: that. a_choosing: the menu's open, so not yet
	// Until then, every frame, as build mode does with what's in your hands: kept where and how big it is (it shook otherwise)
	[[nodiscard]] bool Live() noexcept;
	void Steady();
	[[nodiscard]] bool Busy() noexcept;  // one's away for a moment: ticked more often
	void Finish();  // a save's being made: back with it at once
	void Forget();  // another save's being loaded
}
