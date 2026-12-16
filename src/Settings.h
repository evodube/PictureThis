#pragma once

namespace pt
{
	inline constexpr int kLeastMenu = 60, kMostMenu = 150;  // percent

	// PictureThis.ini, then PictureThis_user.ini over it (what's changed in game: a new version's INI doesn't undo it)
	struct Settings
	{
		int          key{ 'P' };          // opens the pictures for the painting you're looking at; 0 = none
		float        reach{ 700.0f };     // from how far, in game units
		int          fit{ 0 };            // a newly hung picture: bake::Fit
		int          maxSize{ 1024 };     // a picture's long side, in pixels: 512, 1024 or 2048
		bool         wheel{ true };       // Shift + mouse wheel makes the blank you're looking at bigger or smaller (build mode)
		int          menu{ 0 };           // 0: over the game, like build mode's own; 1: a window
		int          topSize{ 100 }, topBack{ 100 };        // that menu's title and panel: how big, how solid behind (percent)
		int          bottomSize{ 100 }, bottomBack{ 100 };  // ...its pictures, the same
		std::wstring folder{};            // the pictures' folder; empty = Data\PictureThis
		std::string  language{};          // empty = the game's

		static Settings& Get();
		void             Load();
		void             Save() const;

		[[nodiscard]] std::filesystem::path PicturesFolder() const;
	};
}
