#include "Looked.h"

namespace pt::looked
{
	namespace
	{
		using Event = RE::PickRefStateChangedEvent;
		using Source = RE::BSTGlobalEvent::EventSource<Event>;
		using Killed = RE::BSTGlobalEvent::KillSDMEvent;

		// The game has a source of its own for each kind of global event, all of them listed with the one that takes them down
		// at the end. The one for this is told by its type's name in the game's own records.
		Source* Find()
		{
			struct Locator
			{
				std::uint32_t signature, offset, constructor, type;
			};
			auto* all = RE::BSTGlobalEvent::GetSingleton();
			if (!all) {
				return nullptr;
			}
			static const REL::Relocation<std::uintptr_t> wanted{ RE::RTTI::BSTGlobalEvent__EventSource_PickRefStateChangedEvent_ };
			const auto  base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
			const auto& sinks = *reinterpret_cast<const RE::BSTArray<RE::BSTEventSink<Killed>*>*>(reinterpret_cast<std::uintptr_t>(&all->eventSourceSDMKiller) + 0x08);
			for (auto* sink : sinks) {
				const auto* table = sink ? *reinterpret_cast<const Locator* const* const*>(sink) : nullptr;
				const auto  at = reinterpret_cast<std::uintptr_t>(table);
				if (at < base || at > base + 0x10000000) {
					continue;  // (another mod's)
				}
				if (const auto* locator = table[-1]; locator && locator->offset == 0 && base + locator->type == wanted.address()) {
					return static_cast<Source*>(sink);
				}
			}
			return nullptr;
		}
	}

	void Changed()
	{
		static Source* source = nullptr;
		static bool    told = false;
		if (!source) {
			source = Find();
			if (!std::exchange(told, true)) {
				log::info("names in view: {}", source ? "brought up to date at once" : "not till you look again");
			}
		}
		if (source) {
			Event event;
			event.optionalValue = RE::BSTOptional<bool>(true);
			source->Notify(event);
		}
	}
}
