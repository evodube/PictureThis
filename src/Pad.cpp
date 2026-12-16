#include "Pad.h"

#include "Text.h"

#include <Xinput.h>

namespace pt::pad
{
	namespace
	{
		using Get_t = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

		Get_t Function()
		{
			static const Get_t function = []() -> Get_t {
				for (const auto* name : { L"xinput1_3.dll", L"xinput1_4.dll", L"xinput9_1_0.dll" }) {
					if (const auto dll = ::GetModuleHandleW(name)) {
						if (const auto found = ::GetProcAddress(dll, "XInputGetState")) {
							return reinterpret_cast<Get_t>(found);
						}
					}
				}
				const auto dll = ::LoadLibraryW(L"xinput1_4.dll");
				return dll ? reinterpret_cast<Get_t>(::GetProcAddress(dll, "XInputGetState")) : nullptr;
			}();
			return function;
		}

		float Stick(SHORT a_value)
		{
			constexpr float kDead = 8000.0f;
			const float     v = static_cast<float>(a_value), size = std::abs(v);
			return size <= kDead ? 0.0f : std::clamp((size - kDead) / (32767.0f - kDead), 0.0f, 1.0f) * (v < 0.0f ? -1.0f : 1.0f);
		}
	}

	State Read()
	{
		static DWORD which = 0, looked = 0;
		static bool  found = false;
		State        out;
		const auto   get = Function();
		if (!get) {
			return out;
		}
		XINPUT_STATE state{};
		if (found && get(which, &state) != ERROR_SUCCESS) {
			found = false;
		}
		// (asking for one that isn't there is slow: not every frame)
		if (const DWORD now = ::GetTickCount(); !found && (!looked || now - looked > 2000)) {
			looked = std::max<DWORD>(now, 1);
			for (DWORD i = 0; i < XUSER_MAX_COUNT && !found; ++i) {
				if (get(i, &state) == ERROR_SUCCESS) {
					which = i;
					found = true;
				}
			}
		}
		if (!found) {
			return out;
		}
		const auto& g = state.Gamepad;
		out.here = true;
		out.buttons = g.wButtons;
		out.lt = g.bLeftTrigger / 255.0f;
		out.rt = g.bRightTrigger / 255.0f;
		out.lx = Stick(g.sThumbLX);
		out.ly = Stick(g.sThumbLY);
		out.rx = Stick(g.sThumbRX);
		out.ry = Stick(g.sThumbRY);
		return out;
	}

	bool PlayStation()
	{
		static const bool is = []() {
			wchar_t text[32]{};
			::GetPrivateProfileStringW(L"Gamepad", L"GlyphStyle", L"", text, static_cast<DWORD>(std::size(text)), L".\\Data\\F4SE\\Plugins\\F4SEMenuFramework.ini");
			return LowerW(text).find(L"playstation") != std::wstring::npos;
		}();
		return is;
	}
}
