#include "Lang.h"

#include "LangFile.h"
#include "Settings.h"
#include "Text.h"

namespace pt::lang
{
	namespace
	{
		const Lines& English()
		{
			static const Lines lines{
#define LINE(key, text) { key, text },
#include "Strings.inc"
#undef LINE
			};
			return lines;
		}

		Lines g_lines = English();  // written once, in Load, before any window is drawn

		std::string GameLanguage()
		{
			auto* setting = RE::GetINISetting("sLanguage:General"sv);
			if (setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString && !setting->GetString().empty()) {
				return LowerA(std::string(setting->GetString()));
			}
			return "en";
		}
	}

	void Load()
	{
		const auto& wanted = Settings::Get().language;
		const auto  language = wanted.empty() ? GameLanguage() : LowerA(wanted);
		const auto  path = std::filesystem::path(L"Data\\F4SE\\Plugins\\PictureThis\\Lang") / Widen(language + ".json");
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			log::info("Lang: {} (no {}.json: English)", language, language);
			return;
		}
		const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		Lines             read;
		std::string       error;
		if (!Parse(bytes, read, error)) {
			log::warn("Lang: {}.json, {}", language, error);
		}
		std::size_t used = 0;
		for (auto& [key, text] : read) {
			if (auto it = g_lines.find(key); it != g_lines.end() && !text.empty()) {
				it->second = text;
				++used;
			}
		}
		log::info("Lang: {}.json, {} of {} lines", language, used, g_lines.size());
	}

	const char* T(std::string_view a_key)
	{
		if (const auto it = g_lines.find(a_key); it != g_lines.end()) {
			return it->second.c_str();
		}
		return "?";
	}

	std::string F(std::string_view a_key, std::initializer_list<Arg> a_args)
	{
		const std::string_view text = T(a_key);
		std::string            out;
		for (std::size_t i = 0; i < text.size();) {
			const auto end = text[i] == '{' ? text.find('}', i) : std::string_view::npos;
			if (end != std::string_view::npos) {
				const auto name = text.substr(i + 1, end - i - 1);
				const auto arg = std::ranges::find(a_args, name, &Arg::first);
				if (arg != a_args.end()) {
					out += arg->second;
					i = end + 1;
					continue;
				}
			}
			out += text[i++];
		}
		return out;
	}
}
