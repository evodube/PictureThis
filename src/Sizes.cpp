#include "Sizes.h"

#include "Canvas.h"
#include "Forms.h"
#include "Gallery.h"
#include "MenuWatch.h"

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
			float               shown{ 0.0f };  // the size its model was given in the world
			bool                told{ false };
		};
		std::vector<Pending> g_pending;

		// switched off, so that the game loads it again with its collision at the new size; on again once its model's gone
		struct Away
		{
			RE::ObjectRefHandle ref;
			std::uint64_t       since;
		};
		std::vector<Away> g_away;
		std::atomic<bool> g_busy{ false };
		std::atomic<bool> g_live{ false };  // one's been given another size that the game hasn't settled yet

		// (the lit posters have wires on them: left alone)
		bool Wired(RE::TESObjectREFR* a_ref)
		{
			auto* base = a_ref->GetObjectReference();
			const auto id = base ? base->GetLocalFormID() : 0;
			return id == forms::kLitPosters[0] || id == forms::kLitPosters[1];
		}

		// Where every piece of it is in the world, once it's a_by times the size. (A thing that's standing still doesn't pass
		// its size on to its pieces: the game skips that for what never moves. So they're put there one by one.)
		struct Place
		{
			RE::NiAVObject* piece;
			RE::NiTransform world;
			RE::NiBound     bound;
		};

		void Pieces(RE::NiAVObject* a_piece, const RE::NiPoint3& a_about, float a_by, std::vector<Place>& a_out, int a_depth = 0)
		{
			if (!a_piece || a_depth > 16) {
				return;
			}
			Place p{ a_piece, a_piece->world, a_piece->worldBound };
			p.world.translate = a_about + (p.world.translate - a_about) * a_by;
			p.world.scale *= a_by;
			p.bound.center = a_about + (p.bound.center - a_about) * a_by;
			p.bound.fRadius *= a_by;
			a_out.push_back(p);
			if (auto* node = a_piece->IsNode()) {
				for (auto& child : node->children) {
					Pieces(child.get(), a_about, a_by, a_out, a_depth + 1);
				}
			}
		}

		void Put(const std::vector<Place>& a_places, bool a_redraw = true)
		{
			for (const auto& p : a_places) {
				p.piece->world = p.world;
				p.piece->worldBound = p.bound;
				// where it was the frame before: for what never moves the game doesn't bring this up to date
				p.piece->previousWorld = p.world;
			}
			if (a_redraw && !a_places.empty()) {
				canvas::Redrawn(a_places.front().piece);
			}
		}

		void Show(RE::TESObjectREFR* a_ref, int a_percent)
		{
			const float by = static_cast<float>(a_percent) / static_cast<float>(std::max(forms::SizeOf(a_ref), 1));
			a_ref->refScale = static_cast<std::uint16_t>(a_percent);
			if (auto* root = a_ref->Get3D()) {
				std::vector<Place> places;
				Pieces(root, root->world.translate, by, places);
				root->local.scale *= by;
				RE::NiUpdateData data;
				root->Update(data);
				Put(places);
			}
		}

		// the same, by the game itself: for its collision and the save
		void Settle(RE::TESObjectREFR* a_ref, int a_from)
		{
			const int                     size = forms::SizeOf(a_ref);
			RE::NiPointer<RE::NiAVObject> root(a_ref->Get3D());
			std::vector<Place>            places;
			if (root) {
				Pieces(root.get(), root->world.translate, 1.0f, places);
				root->local.scale *= static_cast<float>(a_from) / static_cast<float>(size);
			}
			a_ref->refScale = static_cast<std::uint16_t>(a_from);  // (or it would think there's nothing to do)
			a_ref->SetScale(static_cast<float>(size) / 100.0f);
			const bool same = root && a_ref->Get3D() == root.get();
			if (same) {
				root->local.scale = places.front().world.scale / (root->parent ? root->parent->world.scale : 1.0f);
				Put(places);
				if (!Wired(a_ref) && !a_ref->IsDisabled()) {
					a_ref->Disable();
					g_away.push_back({ a_ref->GetHandle(), ::GetTickCount64() });
					g_busy = true;
				}
			}
			log::info("{:08X}: {}% now (was {}%){}", a_ref->GetFormID(), forms::SizeOf(a_ref), a_from, same ? (g_busy ? ", loaded again for its collision" : "") : ", its model's being loaded again");
		}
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
		if (const auto* root = a_ref->Get3D()) {
			const auto mine = std::ranges::find_if(g_pending, [&](const Pending& a_p) { return a_p.ref == handle; });
			mine->shown = root->world.scale;
			g_live = true;
		}
		Gallery::Get().Resized(a_ref->GetFormID(), static_cast<float>(now) / static_cast<float>(was));
		return now;
	}

	bool Live() noexcept { return g_live; }

	void Steady()
	{
		for (auto& p : g_pending) {
			const auto ref = p.ref.get();
			auto*      root = ref && !ref->IsDeleted() && !ref->IsDisabled() ? ref->Get3D() : nullptr;
			if (!root || p.shown <= 0.0f || root->world.scale <= 0.0f || (menus::Workshop() && forms::IsHeld(ref.get()))) {
				continue;
			}
			const float by = p.shown / root->world.scale;
			const bool  off = std::abs(by - 1.0f) > 0.001f;
			if (off && !std::exchange(p.told, true)) {
				log::info("{:08X}: the game put it back to {:.3f} on screen, not {:.3f}: held there", ref->GetFormID(), root->world.scale, p.shown);
			}
			std::vector<Place> places;
			Pieces(root, root->world.translate, by, places);
			RE::NiUpdateData data;
			root->Update(data);
			Put(places, off);
		}
	}

	bool Busy() noexcept { return g_busy; }

	void Finish()
	{
		for (const auto& a : g_away) {
			if (const auto ref = a.ref.get(); ref && !ref->IsDeleted()) {
				ref->Enable(false);
			}
		}
		g_away.clear();
		g_busy = false;
	}

	void Tick(bool a_choosing)
	{
		const auto time = ::GetTickCount64();
		std::erase_if(g_away, [&](const Away& a_a) {
			const auto ref = a_a.ref.get();
			if (!ref || ref->IsDeleted()) {
				return true;
			}
			if (ref->Get3D() && time - a_a.since < 1000) {
				return false;
			}
			ref->Enable(false);
			return true;
		});
		g_busy = !g_away.empty();
		if (a_choosing) {
			return;
		}
		std::erase_if(g_pending, [&](const Pending& a_p) {
			const auto ref = a_p.ref.get();
			if (!ref || ref->IsDeleted()) {
				return true;
			}
			if (time - a_p.when < 700 || (menus::Workshop() && forms::IsHeld(ref.get()))) {
				return false;
			}
			if (forms::SizeOf(ref.get()) != a_p.from) {
				Settle(ref.get(), a_p.from);
			}
			return true;
		});
		g_live = !g_pending.empty();
	}

	void Forget()
	{
		g_pending.clear();
		g_live = false;
		g_away.clear();
		g_busy = false;
	}
}
