#pragma once

// Making a blank bigger or smaller while build mode may have it in hand
namespace pt::sizes
{
	// what Shift and the wheel mean right now: the blank you're holding in build mode, or else the one you're looking at
	[[nodiscard]] RE::NiPointer<RE::TESObjectREFR> Target();

	// Shown at once, on the model only; the game's own resizing (it may load the model again, and it's what gives it its
	// collision) is left until it's been put down and you've stopped. Percent; what it is then
	int  Change(RE::TESObjectREFR* a_ref, int a_percent);
	void Tick(bool a_choosing);  // the game's thread, a few times a second: that. a_choosing: the menu's open, so not yet
	[[nodiscard]] bool Busy() noexcept;  // one's away for a moment: ticked more often
	void Finish();  // a save's being made: back with it at once
	void Forget();  // another save's being loaded
}
