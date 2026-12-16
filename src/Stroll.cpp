#include "Stroll.h"

#include <numbers>

namespace pt::stroll
{
	namespace
	{
		std::atomic<float> g_right{ 0.0f }, g_forward{ 0.0f };
		std::atomic<bool>  g_moving{ false };
		std::atomic<int>   g_across{ 0 }, g_down{ 0 };  // how far the mouse has gone that the view hasn't turned yet
		std::atomic<bool>  g_looking{ false };

		// the view, by what the mouse has moved: by the player's own heading and pitch, as fast as the game's set to
		void Turn()
		{
			const int across = g_across.exchange(0), down = g_down.exchange(0);
			auto*     player = across || down ? RE::PlayerCharacter::GetSingleton() : nullptr;
			if (!player) {
				return;
			}
			static const auto* speed = RE::GetINISetting("fMouseHeadingSensitivity:Controls"sv);
			static const auto* invert = RE::GetINISetting("bInvertYValues:Controls"sv);
			const float        by = 0.0022f * (speed ? std::clamp(speed->GetFloat() / 0.03f, 0.3f, 3.0f) : 1.0f);
			constexpr float    kTurn = 2.0f * std::numbers::pi_v<float>, kSteepest = 1.55f;
			if (across) {
				const float to = std::fmod(player->data.angle.z + static_cast<float>(across) * by, kTurn);
				player->SetHeading(to < 0.0f ? to + kTurn : to);
			}
			if (down) {
				player->data.angle.x = std::clamp(player->data.angle.x + static_cast<float>(invert && invert->GetBinary() ? -down : down) * by, -kSteepest, kSteepest);
			}
		}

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

	void Look(bool a_held) noexcept
	{
		static POINT home{}, last{};
		const bool   was = g_looking.exchange(a_held);
		POINT        now{};
		if (!a_held || !::GetCursorPos(&now)) {
			return;
		}
		if (!was) {
			home = last = now;
			return;
		}
		g_across += now.x - last.x;
		g_down += now.y - last.y;
		last = now;
		if ((now.x != home.x || now.y != home.y) && ::SetCursorPos(home.x, home.y)) {
			::GetCursorPos(&last);  // (wherever that's left it)
		}
	}

	bool Looking() noexcept { return g_looking; }

	void Apply()
	{
		Turn();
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
