#include "Sizes.h"

#include "Canvas.h"
#include "Forms.h"
#include "Gallery.h"
#include "MenuWatch.h"
#include "Settings.h"

namespace pt::sizes
{
	namespace
	{
		// (the game's thread only)
		struct Pending
		{
			RE::ObjectRefHandle ref;
			int                 from;  // the size the game last gave it
			std::uint64_t       when;  // last changed
		};
		std::vector<Pending> g_pending;

		void Show(RE::TESObjectREFR* a_ref, int a_percent)
		{
			const float by = static_cast<float>(a_percent) / static_cast<float>(std::max(forms::SizeOf(a_ref), 1));
			a_ref->refScale = static_cast<std::uint16_t>(a_percent);
			if (auto* root = a_ref->Get3D()) {
				root->local.scale *= by;
				RE::NiUpdateData data;
				root->Update(data);
			}
		}
	}

	RE::NiPointer<RE::TESObjectREFR> Target()
	{
		if (!menus::Workshop()) {
			return {};
		}
		if (const auto* held = RE::Workshop::GetPlacementItem(); held && *held) {
			if (auto ref = held->get()) {
				return forms::IsBlank(ref.get()) ? ref : nullptr;  // (something else in hand: the wheel moves that)
			}
		}
		auto aimed = canvas::Aimed(Settings::Get().reach);
		return aimed && forms::IsBlank(aimed.get()) ? aimed : nullptr;
	}

	int Change(RE::TESObjectREFR* a_ref, int a_percent)
	{
		if (!a_ref) {
			return 100;
		}
		const int was = forms::SizeOf(a_ref), now = std::clamp(a_percent, forms::kSmallest, forms::kBiggest);
		if (now == was || was <= 0) {
			return was;
		}
		const auto handle = a_ref->GetHandle();
		const auto it = std::ranges::find_if(g_pending, [&](const Pending& a_p) { return a_p.ref == handle; });
		if (it == g_pending.end()) {
			g_pending.push_back({ handle, was, ::GetTickCount64() });
		} else {
			it->when = ::GetTickCount64();
		}
		Show(a_ref, now);
		Gallery::Get().Resized(a_ref->GetFormID(), static_cast<float>(now) / static_cast<float>(was));
		return now;
	}

	void Tick()
	{
		const auto time = ::GetTickCount64();
		std::erase_if(g_pending, [&](const Pending& a_p) {
			const auto ref = a_p.ref.get();
			if (!ref || ref->IsDeleted()) {
				return true;
			}
			if (time - a_p.when < 400 || (menus::Workshop() && forms::IsHeld(ref.get()))) {
				return false;
			}
			const int size = forms::SizeOf(ref.get());
			if (size != a_p.from) {
				Show(ref.get(), a_p.from);  // (or the game would think there's nothing to do)
				ref->SetScale(static_cast<float>(size) / 100.0f);
				log::info("{:08X}: {}% now (was {}%)", ref->GetFormID(), forms::SizeOf(ref.get()), a_p.from);
			}
			return true;
		});
	}

	void Forget() { g_pending.clear(); }
}
