#pragma once

// Translations: Data\F4SE\Plugins\PictureThis\Lang\<language>.json over the English in Strings.inc. <language> is the
// game's own (sLanguage: en, fr, de, it, es, pl, ru, ptbr, ja, cn) unless the INI names one.
namespace pt::lang
{
	void Load();

	[[nodiscard]] const char* T(std::string_view a_key);  // stays valid for the session

	using Arg = std::pair<std::string_view, std::string>;
	[[nodiscard]] std::string F(std::string_view a_key, std::initializer_list<Arg> a_args);
}

namespace pt
{
	using lang::F;
	using lang::T;
}
