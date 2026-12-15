#pragma once

namespace pt
{
	inline std::string Narrow(const std::wstring& a_str)
	{
		if (a_str.empty()) {
			return {};
		}
		const int   len = ::WideCharToMultiByte(CP_UTF8, 0, a_str.c_str(), static_cast<int>(a_str.size()), nullptr, 0, nullptr, nullptr);
		std::string out(static_cast<std::size_t>(len), '\0');
		::WideCharToMultiByte(CP_UTF8, 0, a_str.c_str(), static_cast<int>(a_str.size()), out.data(), len, nullptr, nullptr);
		return out;
	}

	inline std::wstring Widen(const std::string& a_str)
	{
		if (a_str.empty()) {
			return {};
		}
		const int    len = ::MultiByteToWideChar(CP_UTF8, 0, a_str.c_str(), static_cast<int>(a_str.size()), nullptr, 0);
		std::wstring out(static_cast<std::size_t>(len), L'\0');
		::MultiByteToWideChar(CP_UTF8, 0, a_str.c_str(), static_cast<int>(a_str.size()), out.data(), len);
		return out;
	}

	inline std::wstring LowerW(std::wstring a_str)
	{
		if (!a_str.empty()) {
			::CharLowerBuffW(a_str.data(), static_cast<DWORD>(a_str.size()));  // (accented letters too)
		}
		return a_str;
	}

	inline std::string LowerA(std::string a_str)
	{
		std::ranges::transform(a_str, a_str.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return a_str;
	}
}
