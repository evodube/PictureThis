#include "MenuWatch.h"

namespace pt::menus
{
	namespace
	{
		constexpr std::array<std::string_view, 17> kNames{ "WorkshopMenu", "PauseMenu", "PipboyMenu", "LoadingMenu", "MainMenu", "Console",
			"DialogueMenu", "ContainerMenu", "BarterMenu", "ExamineMenu", "CookingMenu", "TerminalMenu", "LooksMenu", "MessageBoxMenu",
			"SleepWaitMenu", "BookMenu", "LockpickingMenu" };

		std::array<std::atomic<bool>, kNames.size()> g_open{};

		// (CommonLibF4 only declares it) the menu's name, and whether it's opening
		struct EventData
		{
			RE::BSFixedString menuName;
			bool              opening;
		};

		struct Sink final : RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				const auto& e = reinterpret_cast<const EventData&>(a_event);
				if (const char* name = e.menuName.c_str()) {
					for (std::size_t i = 0; i < kNames.size(); ++i) {
						if (kNames[i] == name) {
							g_open[i] = e.opening;
							break;
						}
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void Watch()
	{
		static Sink sink;
		static bool registered = false;
		auto*       ui = RE::UI::GetSingleton();
		if (registered || !ui) {
			return;
		}
		registered = true;
		ui->RegisterSink<RE::MenuOpenCloseEvent>(&sink);
		for (std::size_t i = 0; i < kNames.size(); ++i) {
			g_open[i] = ui->GetMenuOpen(RE::BSFixedString(kNames[i]));
		}
	}

	bool Workshop() noexcept { return g_open[0].load(std::memory_order_relaxed); }

	bool Blocking() noexcept
	{
		for (std::size_t i = 1; i < g_open.size(); ++i) {
			if (g_open[i].load(std::memory_order_relaxed)) {
				return true;
			}
		}
		return false;
	}
}
