#pragma once

// The window you choose a picture in, and the settings page: both drawn by F4SE Menu Framework.
namespace pt::Ui
{
	void Register();  // safe to call again
	void Open(RE::TESObjectREFR* a_painting);  // the game's thread
	void Listen();     // E on a blank
	void OnPresent();  // the key, and the paintings' regular look-over
}
