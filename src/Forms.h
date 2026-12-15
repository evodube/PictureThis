#pragma once

// PictureThis.esl (tools/make_esl.py)
namespace pt::forms
{
	inline constexpr auto          kPlugin = "PictureThis.esl"sv;
	inline constexpr std::uint32_t kFirstBlank = 0x800, kLastBlank = 0x832;
	inline constexpr std::uint32_t kMenuList = 0x885;
	inline constexpr std::uint32_t kWallDecorations = 0x001B4AA8;  // FLST WorkshopMenu01Decor02WallDecorations

	// one of our blanks: activating it opens the pictures
	[[nodiscard]] inline bool IsBlank(RE::TESObjectREFR* a_ref)
	{
		auto* base = a_ref ? a_ref->GetObjectReference() : nullptr;
		auto* file = base ? base->GetFile(0) : nullptr;
		return file && file->GetFilename() == kPlugin && base->GetLocalFormID() >= kFirstBlank && base->GetLocalFormID() <= kLastBlank;
	}

	// Decorations > Picture This, after Wall Decorations. Put in when the game's data is loaded, not by overriding the
	// game's list in the plugin: that would undo other mods' changes to it.
	inline void AddBuildMenu()
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		auto* form = data ? data->LookupForm(kMenuList, kPlugin) : nullptr;
		auto* ours = form ? form->As<RE::BGSListForm>() : nullptr;
		auto* walls = RE::TESForm::GetFormByID(kWallDecorations);
		if (!ours || !walls) {
			log::error("build menu: {} isn't loaded: no blanks to build", ours ? "Wall Decorations" : "PictureThis.esl");
			return;
		}
		int added = 0;
		for (auto* list : data->GetFormArray<RE::BGSListForm>()) {
			if (!list || list == ours) {
				continue;
			}
			auto&      entries = list->arrayOfForms;
			const auto at = std::ranges::find(entries, walls);
			if (at != entries.end() && std::ranges::find(entries, static_cast<RE::TESForm*>(ours)) == entries.end()) {
				entries.insert(at + 1, ours);
				log::info("build menu: Picture This added to {:08X}", list->GetFormID());
				++added;
			}
		}
		if (added == 0) {
			log::warn("build menu: no menu with Wall Decorations in it: Picture This isn't in the build menu");
		}
	}
}
