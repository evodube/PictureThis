#pragma once

// PictureThis.esl (tools/make_esl.py)
namespace pt::forms
{
	inline constexpr auto          kPlugin = "PictureThis.esl"sv;
	inline constexpr std::uint32_t kFirstBlank = 0x800, kLastBlank = 0x832;  // the game's models
	inline constexpr std::uint32_t kFirstOwn = 0x890, kLastOwn = 0x8CF;      // our own
	inline constexpr std::uint32_t kCleanCanvas[2] = { 0x8AC, 0x8AD };       // ...Canvas 1 and 2 (Clean): the game's models, but white
	inline constexpr std::uint32_t kLitPosters[2] = { 0x89A, 0x89B };
	inline constexpr std::uint32_t kMenuList = 0x885;
	inline constexpr std::uint32_t kLitMenu = 0x911;  // KYWD: the lit posters, Contraptions' frames
	inline constexpr auto          kContraptions = "DLCworkshop02.esm"sv;
	inline constexpr std::uint32_t kWallDecorations = 0x001B4AA8;  // FLST WorkshopMenu01Decor02WallDecorations

	// one of our blanks: activating it opens the pictures
	[[nodiscard]] inline bool IsBlank(RE::TESObjectREFR* a_ref)
	{
		auto* base = a_ref ? a_ref->GetObjectReference() : nullptr;
		auto* file = base ? base->GetFile(0) : nullptr;
		if (!file || file->GetFilename() != kPlugin) {
			return false;
		}
		const auto id = base->GetLocalFormID();
		return (id >= kFirstBlank && id <= kLastBlank) || (id >= kFirstOwn && id <= kLastOwn);
	}

	// one of the clean frames (Square (Clean), Desk Frame 1 (Clean)...): its canvas is white as built
	[[nodiscard]] inline bool IsClean(RE::TESForm* a_base)
	{
		const auto* file = a_base ? a_base->GetFile(0) : nullptr;
		auto*       model = file && file->GetFilename() == kPlugin ? a_base->As<RE::TESModel>() : nullptr;
		const char* path = model ? model->GetModel() : nullptr;
		if (!path) {
			return false;
		}
		if (std::ranges::find(kCleanCanvas, a_base->GetLocalFormID()) != std::end(kCleanCanvas)) {
			return true;
		}
		std::string name = path;
		std::ranges::transform(name, name.begin(), [](unsigned char a_c) { return static_cast<char>(std::tolower(a_c)); });
		return name.ends_with("prewar.nif") || name.ends_with("clean.nif");
	}

	// How big it is, in percent
	inline constexpr int kSmallest = 25, kBiggest = 400, kSizeStep = 5;

	[[nodiscard]] inline int SizeOf(const RE::TESObjectREFR* a_ref) { return a_ref ? a_ref->refScale : 100; }

	// The one being placed or moved in build mode right now: the game has its model in hand
	[[nodiscard]] inline bool IsHeld(const RE::TESObjectREFR* a_ref)
	{
		const auto* held = RE::Workshop::GetPlacementItem();
		return held && *held && held->get().get() == a_ref;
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
		if (const auto* dlc = data->LookupModByName(kContraptions); !dlc || dlc->compileIndex == 0xFF) {
			auto&      menus = ours->arrayOfForms;
			const auto lit = std::ranges::find(menus, data->LookupForm(kLitMenu, kPlugin));
			if (lit != menus.end()) {
				menus.erase(lit);
				log::info("build menu: no Lit Posters, the Contraptions Workshop DLC isn't loaded");
			}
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
