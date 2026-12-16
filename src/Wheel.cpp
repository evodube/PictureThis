#include "Wheel.h"

namespace pt::wheel
{
	namespace
	{
		std::atomic<bool> g_take{ false };
		void (*g_turned)(bool){ nullptr };

		using Process_t = void (*)(RE::BSInputEventReceiver*, const RE::InputEvent*);

		void Look(const RE::InputEvent* a_head)
		{
			if (!g_take.load(std::memory_order_relaxed)) {
				return;
			}
			for (auto* e = a_head; e; e = e->next) {
				if (*e->eventType != RE::INPUT_EVENT_TYPE::kButton || *e->device != RE::INPUT_DEVICE::kMouse) {
					continue;
				}
				auto* b = const_cast<RE::ButtonEvent*>(static_cast<const RE::ButtonEvent*>(e));
				const bool up = b->idCode == std::to_underlying(RE::BS_BUTTON_CODE::kWheelUp);
				if (!up && b->idCode != std::to_underlying(RE::BS_BUTTON_CODE::kWheelDown)) {
					continue;
				}
				const bool turned = b->value != 0.0f;
				// nothing anyone else acts on, the next of these three to get it included (the game fills events in anew each time)
				b->disabled = true;
				b->idCode = 0xFF;
				b->value = 0.0f;
				b->heldDownSecs = 0.0f;
				if (turned) {
					g_turned(up);
				}
			}
		}

		template <int N>
		struct Hook
		{
			static inline Process_t original{ nullptr };

			static void Process(RE::BSInputEventReceiver* a_this, const RE::InputEvent* a_head)
			{
				Look(a_head);
				original(a_this, a_head);
			}

			// (off the live object: the same on every runtime)
			static bool On(RE::BSInputEventReceiver* a_receiver)
			{
				if (original || !a_receiver) {
					return original != nullptr;
				}
				auto** table = *reinterpret_cast<void***>(a_receiver);
				DWORD  old = 0;
				if (!::VirtualProtect(table, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
					return false;
				}
				original = reinterpret_cast<Process_t>(table[0]);
				table[0] = reinterpret_cast<void*>(&Process);
				::VirtualProtect(table, sizeof(void*), old, &old);
				return true;
			}
		};
	}

	void Install(void (*a_turned)(bool))
	{
		static int told = -1;
		g_turned = a_turned;
		const bool menu = Hook<0>::On(RE::MenuControls::GetSingleton());
		const bool player = Hook<1>::On(RE::PlayerControls::GetSingleton());
		const bool camera = Hook<2>::On(RE::PlayerCamera::GetSingleton());
		if (const int now = menu + player * 2 + camera * 4; std::exchange(told, now) != now) {
			log::info("mouse wheel: menus {}, player {}, camera {}", menu ? "on" : "not found", player ? "on" : "not found", camera ? "on" : "not found");
		}
	}

	void Take(bool a_take) noexcept { g_take.store(a_take, std::memory_order_relaxed); }
}
