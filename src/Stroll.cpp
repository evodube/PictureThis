#include "Stroll.h"

namespace pt::stroll
{
	namespace
	{
		std::atomic<float> g_right{ 0.0f }, g_forward{ 0.0f };
		std::atomic<bool>  g_moving{ false };

		using Process_t = void (*)(RE::BSInputEventReceiver*, const RE::InputEvent*);
		Process_t g_original{ nullptr };

		// after the game's made up its mind from the frame's input (there isn't any): this is where the player's going
		void Process(RE::BSInputEventReceiver* a_this, const RE::InputEvent* a_head)
		{
			g_original(a_this, a_head);
			Apply();
		}
	}

	void Install()
	{
		auto* controls = RE::PlayerControls::GetSingleton();
		if (g_original || !controls) {
			return;
		}
		// (off the live object: the same on every runtime)
		auto** table = *reinterpret_cast<void***>(static_cast<RE::BSInputEventReceiver*>(controls));
		DWORD  old = 0;
		if (::VirtualProtect(table, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
			g_original = reinterpret_cast<Process_t>(table[0]);
			table[0] = reinterpret_cast<void*>(&Process);
			::VirtualProtect(table, sizeof(void*), old, &old);
			log::info("walking in the menu: ready");
		}
	}

	void Set(float a_right, float a_forward) noexcept
	{
		g_right = a_right;
		g_forward = a_forward;
		if (a_right != 0.0f || a_forward != 0.0f) {
			g_moving = true;
		}
	}

	void Apply()
	{
		if (!g_moving) {
			return;
		}
		const float right = g_right, forward = g_forward;
		if (auto* controls = RE::PlayerControls::GetSingleton()) {
			controls->data.moveInputVec.x = right;
			controls->data.moveInputVec.y = forward;
		}
		if (right == 0.0f && forward == 0.0f) {
			g_moving = false;  // (stopped: the game's own again)
		}
	}
}
