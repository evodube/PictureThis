#include "Settings.h"

#include "Text.h"

namespace pt
{
	namespace
	{
		constexpr auto kIni = L".\\Data\\F4SE\\Plugins\\PictureThis.ini";
		constexpr auto kUser = L".\\Data\\F4SE\\Plugins\\PictureThis_user.ini";

		std::wstring Read(const wchar_t* a_section, const wchar_t* a_key, const std::wstring& a_default)
		{
			wchar_t buf[1024]{};
			::GetPrivateProfileStringW(a_section, a_key, a_default.c_str(), buf, static_cast<DWORD>(std::size(buf)), kIni);
			const std::wstring base = buf;
			::GetPrivateProfileStringW(a_section, a_key, base.c_str(), buf, static_cast<DWORD>(std::size(buf)), kUser);
			return buf;
		}

		float Number(const wchar_t* a_section, const wchar_t* a_key, float a_default, float a_min, float a_max)
		{
			const auto text = Read(a_section, a_key, L"");
			try {
				const float v = text.starts_with(L"0x") ? static_cast<float>(std::stoi(text, nullptr, 16)) : std::stof(text);
				return std::isfinite(v) ? std::clamp(v, a_min, a_max) : a_default;
			} catch (...) {
				return a_default;
			}
		}
	}

	Settings& Settings::Get()
	{
		static Settings settings;
		return settings;
	}

	void Settings::Load()
	{
		key = static_cast<int>(Number(L"Keys", L"iChoosePicture", static_cast<float>(key), 0, 254));
		reach = Number(L"General", L"fReach", reach, 100.0f, 5000.0f);
		fit = static_cast<int>(Number(L"General", L"iFit", static_cast<float>(fit), 0, 2));
		const auto size = Number(L"General", L"iMaxSize", static_cast<float>(maxSize), 512, 2048);
		maxSize = size < 1024 ? 512 : size < 2048 ? 1024 : 2048;
		wheel = Number(L"General", L"bWheelResizes", wheel ? 1.0f : 0.0f, 0, 1) >= 0.5f;
		menu = static_cast<int>(Number(L"General", L"iMenu", static_cast<float>(menu), 0, 1));
		const auto percent = [](const wchar_t* a_key, int a_default, int a_least, int a_most) {
			return static_cast<int>(Number(L"Menu", a_key, static_cast<float>(a_default), static_cast<float>(a_least), static_cast<float>(a_most)));
		};
		topSize = percent(L"iTopSize", topSize, kLeastMenu, kMostMenu);
		topBack = percent(L"iTopBackground", topBack, 0, 100);
		bottomSize = percent(L"iBottomSize", bottomSize, kLeastMenu, kMostMenu);
		bottomBack = percent(L"iBottomBackground", bottomBack, 0, 100);
		folder = Read(L"General", L"sPicturesFolder", L"");
		language = Narrow(Read(L"General", L"sLanguage", L""));
		log::info("settings: key {:#x}, pictures up to {} px, folder '{}'", key, maxSize, Narrow(PicturesFolder().wstring()));
	}

	void Settings::Save() const
	{
		const auto put = [](const wchar_t* a_section, const wchar_t* a_key, const std::wstring& a_value) {
			::WritePrivateProfileStringW(a_section, a_key, a_value.c_str(), kUser);
		};
		put(L"Keys", L"iChoosePicture", std::to_wstring(key));
		put(L"General", L"fReach", std::format(L"{:.0f}", reach));
		put(L"General", L"iFit", std::to_wstring(fit));
		put(L"General", L"iMaxSize", std::to_wstring(maxSize));
		put(L"General", L"iMenu", std::to_wstring(menu));
		put(L"Menu", L"iTopSize", std::to_wstring(topSize));
		put(L"Menu", L"iTopBackground", std::to_wstring(topBack));
		put(L"Menu", L"iBottomSize", std::to_wstring(bottomSize));
		put(L"Menu", L"iBottomBackground", std::to_wstring(bottomBack));
		put(L"General", L"bWheelResizes", wheel ? L"1" : L"0");
	}

	std::filesystem::path Settings::PicturesFolder() const
	{
		return folder.empty() ? std::filesystem::path(L"Data\\PictureThis") : std::filesystem::path(folder);
	}
}
