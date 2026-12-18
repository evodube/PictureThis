#include "Gallery.h"

#include "Forms.h"
#include "Looked.h"

#include "Lang.h"
#include "Settings.h"
#include "Tasks.h"
#include "Text.h"

namespace pt
{
	namespace
	{
		constexpr std::uint32_t kRecord = 'HUNG';
		constexpr std::size_t   kMostThumbs = 400;

		void Tell(std::string a_text)
		{
			log::info("{}", a_text);
			tasks::Post([text = std::move(a_text)]() { RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false, false); });
		}

		RE::TESObjectREFR* RefOf(std::uint32_t a_id) { return RE::TESForm::GetFormByID<RE::TESObjectREFR>(a_id); }

		std::uint32_t BaseOf(RE::TESObjectREFR* a_ref)
		{
			auto* base = a_ref->GetObjectReference();
			return base ? base->GetFormID() : 0;
		}

		// The name the game shows when you look at it. It's kept on the object itself.
		void Call(RE::TESObjectREFR* a_ref, const char* a_name)
		{
			if (!a_ref->extraList) {
				a_ref->extraList.reset(new RE::ExtraDataList());
			}
			const auto* text = a_ref->extraList->GetByType<RE::ExtraTextDisplayData>();
			const char* now = text ? text->displayName.c_str() : nullptr;
			if (!now || std::strcmp(now, a_name) != 0) {
				a_ref->extraList->SetOverrideName(a_name);
			}
		}

		std::string NameOf(const std::wstring& a_picture) { return Narrow(std::filesystem::path(a_picture).filename().wstring()); }

		// (the game's thread)
		bool White(const Hung& a_hung)
		{
			return a_hung.cloth == Cloth::kWhite || (a_hung.cloth == Cloth::kBuilt && forms::IsClean(RE::TESForm::GetFormByID(a_hung.base)));
		}

		std::string KeyOf(const Hung& a_hung, const canvas::Found& a_found)
		{
			return std::format("{}|{}|{}|{:.3f}|{}|{}|{}|{}|{}|{}|{}", Narrow(LowerW(a_hung.picture)), static_cast<int>(a_hung.fit), a_hung.turn,
				a_found.shape.aspect, a_found.shape.sideways ? 1 : 0, a_found.srgb ? 1 : 0, a_hung.nudge.x, a_hung.nudge.y, a_hung.nudge.zoom,
				bake::PixelsFor(a_found.shape.units, Settings::Get().maxSize), White(a_hung) ? 1 : 0);
		}
	}

	Gallery& Gallery::Get()
	{
		static Gallery* gallery = new Gallery;  // (never torn down: its threads and the game's textures outlive exit's order)
		return *gallery;
	}

	void Gallery::Start()
	{
		static std::once_flag once;
		std::call_once(once, [this]() {
			std::thread([this]() { Work(); }).detach();
			std::thread([this]() { WorkThumbs(); }).detach();
		});
	}

	// ------------------------------------------------------------ the game's thread

	void Gallery::Update()
	{
		{
			std::scoped_lock lock(_lock);
			if (_seen != _edits) {
				_seen = _edits;
				_now = _hung;
			}
		}
		const auto& hung = _now;
		std::vector<std::uint32_t> gone;
		auto*                      player = RE::PlayerCharacter::GetSingleton();
		const auto*                ui = RE::UI::GetSingleton();
		const bool                 workshop = ui && ui->GetMenuOpen(RE::WorkshopMenu::MENU_NAME);
		for (const auto& [id, h] : hung) {
			auto* ref = RefOf(id);
			auto  live = _live.find(id);
			// scrapped, stored, or its ID given to something else. One that has no ref at all is kept: that's a painting in a
			// place that isn't loaded, or is still loading as you come back to it. Only in the workshop, by it, with the
			// place loaded round you, does one that was there a moment ago and isn't any more count as scrapped.
			const auto was = _where.find(id);
			if (ref ? ref->IsDeleted() || (h.base && BaseOf(ref) != h.base) :
					  workshop && was != _where.end() && player && player->GetPosition().GetDistance(was->second) < 2500.0f) {
				gone.push_back(id);
				continue;
			}
			if (!ref || !ref->Get3D() || ref->IsDisabled()) {
				if (!workshop) {
					_where.erase(id);  // (only one seen here a moment ago counts)
				}
				if (live != _live.end()) {
					Drop(live);
				}
				continue;
			}
			_where[id] = ref->GetPosition();
			if (live != _live.end()) {
				auto& l = live->second;
				if (l.root.get() != ref->Get3D() || (l.canvas.binding.bound && !canvas::Intact(l.canvas.binding, ref)) ||
					(l.frame.binding.bound && !canvas::Intact(l.frame.binding, ref)) ||
					std::ranges::any_of(l.cover.bindings, [&](const canvas::Binding& a_b) { return !canvas::Intact(a_b, ref); })) {
					Drop(live);  // loaded again, or moved in build mode: measured afresh
					live = _live.end();
				}
			}
			if (live == _live.end()) {
				live = _live.emplace(id, Live{}).first;
				live->second.root.reset(ref->Get3D());
			}
			if (!h.name.empty()) {
				Call(ref, h.name.c_str());
			}
			auto& l = live->second;
			StepCover(l, ref, h);
			if (!h.picture.empty()) {
				Step(l.canvas, ref, h, l);
			}
			if (h.frame) {
				Step(l.frame, ref, h, l);
			}
		}
		for (auto it = _live.begin(); it != _live.end();) {
			const auto here = it++;
			if (!hung.contains(here->first) || std::ranges::find(gone, here->first) != gone.end()) {
				Drop(here);
			}
		}
		if (!gone.empty()) {
			std::scoped_lock lock(_lock);
			for (const auto id : gone) {
				_where.erase(id);
				_hung.erase(id);
			}
			++_edits;
		}
	}

	void Gallery::StepCover(Live& a_live, RE::TESObjectREFR* a_ref, const Hung& a_hung)
	{
		auto&      c = a_live.cover;
		const bool bare = a_hung.picture.empty();
		const int  want = a_hung.cloth == Cloth::kBuilt ? 0 : std::to_underlying(a_hung.cloth) * 2 + (bare ? 1 : 0);
		if (c.want != want) {
			Clear(c);
			c.want = want;
			if (want) {
				c.found = canvas::Cloths(a_ref, a_live.frame.binding.geometry.get(), bare);
			}
		}
		if (c.found.empty()) {
			return;  // nothing to do, or done
		}
		if (c.slot < 0) {
			const auto time = ::GetTickCount64();
			if (time < _fullUntil) {
				return;
			}
			c.slot = TakePlain(White(a_hung), c.found.front().srgb);
			if (c.slot < 0) {
				_fullUntil = time + 2000;
				return;
			}
		}
		State state;
		{
			std::scoped_lock lock(_lock);
			state = _slots[c.slot].state;
		}
		if (state == State::kShown) {
			for (const auto& found : c.found) {
				canvas::Binding binding;
				canvas::Bind(binding, found, canvas::SlotTexture(c.slot).get());
				if (binding.bound) {
					c.bindings.push_back(std::move(binding));
				}
			}
			c.found.clear();
		}
	}

	// the canvas or the frame: found, then its texture asked for, then, once that's there, put on
	void Gallery::Step(Part& a_part, RE::TESObjectREFR* a_ref, const Hung& a_hung, const Live& a_live)
	{
		if (a_part.binding.bound) {
			if (a_part.next < 0) {
				return;
			}
			State ready;
			{
				std::scoped_lock lock(_lock);
				ready = _slots[a_part.next].state;
			}
			if (ready == State::kShown) {
				canvas::Bind(a_part.binding, a_part.found, canvas::SlotTexture(a_part.next).get());  // (takes the old one off)
				Release(a_part.slot);
				a_part.slot = std::exchange(a_part.next, -1);
			}
			if (ready == State::kFailed || !a_part.binding.bound) {
				Clear(a_part);
			}
			return;
		}
		if (a_part.slot < 0) {
			const auto time = ::GetTickCount64();
			if (time < _fullUntil) {
				return;
			}
			const bool   frame = &a_part == &a_live.frame;
			frames::Kind kind{};
			auto         found = frame ? canvas::FindFrame(a_ref, kind) : canvas::Find(a_ref, a_live.frame.binding.geometry.get());
			if (!found) {
				return;
			}
			a_part.slot = frame ? TakeFrame(frames::FileOf(kind, a_hung.frame), *found) : Take(a_hung, *found);
			if (a_part.slot < 0) {
				_fullUntil = time + 2000;  // every slot in use: tried again in a while
				return;
			}
			a_part.found = std::move(*found);
		}
		State state;
		{
			std::scoped_lock lock(_lock);
			state = _slots[a_part.slot].state;
		}
		if (state == State::kShown) {
			canvas::Bind(a_part.binding, a_part.found, canvas::SlotTexture(a_part.slot).get());
			if (!a_part.binding.bound) {
				Clear(a_part);
			}
		}
	}

	void Gallery::Hang(std::uint32_t a_ref, const std::wstring& a_picture)
	{
		auto* ref = RefOf(a_ref);
		if (!ref || !canvas::IsPainting(ref)) {
			return;
		}
		log::info("{:08X}: '{}'", a_ref, Narrow(a_picture));
		{
			std::scoped_lock lock(_lock);
			auto [it, fresh] = _hung.try_emplace(a_ref);
			if (fresh || it->second.picture.empty()) {
				it->second.fit = static_cast<bake::Fit>(Settings::Get().fit);
			}
			it->second.picture = a_picture;
			it->second.nudge = {};
			it->second.base = BaseOf(ref);
			++_edits;
			_told.erase(a_picture);
		}
		if (auto it = _live.find(a_ref); it != _live.end()) {
			Clear(it->second.canvas);
		}
		Update();
	}

	void Gallery::Change(std::uint32_t a_ref, std::optional<bake::Fit> a_fit, int a_turnBy)
	{
		Renew(a_ref, [&](Hung& a_hung) {
			a_hung.fit = a_fit.value_or(a_hung.fit);
			a_hung.turn = static_cast<std::uint8_t>((a_hung.turn + a_turnBy) & 3);
		});
	}

	void Gallery::Push(std::uint32_t a_ref, int a_right, int a_down)
	{
		Renew(a_ref, [&](Hung& a_hung) {
			a_hung.nudge.x = static_cast<std::int8_t>(std::clamp(a_hung.nudge.x + a_right, -100, 100));
			a_hung.nudge.y = static_cast<std::int8_t>(std::clamp(a_hung.nudge.y + a_down, -100, 100));
		});
	}

	void Gallery::Zoom(std::uint32_t a_ref, int a_percent)
	{
		Renew(a_ref, [&](Hung& a_hung) { a_hung.nudge.zoom = static_cast<std::uint16_t>(std::clamp(a_percent, 100, bake::kMostZoom)); });
	}

	void Gallery::Centre(std::uint32_t a_ref)
	{
		Renew(a_ref, [](Hung& a_hung) { a_hung.nudge = {}; });
	}

	void Gallery::Resized(std::uint32_t a_ref, float a_by)
	{
		// (where the game loads the model again for it later, it's measured afresh anyway)
		if (auto it = _live.find(a_ref); it != _live.end() && it->second.canvas.binding.bound) {
			it->second.canvas.found.shape.units *= a_by;
			Renew(a_ref, [](Hung&) {});
		}
	}

	void Gallery::Renew(std::uint32_t a_ref, const std::function<void(Hung&)>& a_change)
	{
		Hung now;
		{
			std::scoped_lock lock(_lock);
			const auto       it = _hung.find(a_ref);
			if (it == _hung.end() || it->second.picture.empty()) {
				return;
			}
			a_change(it->second);
			now = it->second;
			++_edits;
		}
		if (auto it = _live.find(a_ref); it != _live.end()) {
			// the old one stays up until the new one's made (and one asked for in the meantime isn't wanted any more)
			auto& part = it->second.canvas;
			Release(part.next);
			if (part.binding.bound) {
				part.next = Take(now, part.found);
				if (part.next < 0) {
					Clear(part);  // (every slot in use: its own one's free now)
				} else if (part.next == part.slot) {
					Release(part.next);
				}
			} else {
				Clear(part);
			}
		}
		Update();
	}

	void Gallery::TakeDown(std::uint32_t a_ref)
	{
		{
			std::scoped_lock lock(_lock);
			const auto       it = _hung.find(a_ref);
			if (it == _hung.end()) {
				return;
			}
			it->second.picture.clear();
			it->second.turn = 0;
			it->second.nudge = {};
			if (it->second.Nothing()) {
				_hung.erase(it);
			}
			++_edits;
		}
		if (auto it = _live.find(a_ref); it != _live.end()) {
			Clear(it->second.canvas);
		}
		Update();
	}

	void Gallery::SetFrame(std::uint32_t a_ref, int a_finish)
	{
		auto* ref = RefOf(a_ref);
		if (!ref || !canvas::IsPainting(ref) || a_finish < 0 || a_finish >= static_cast<int>(frames::kCount)) {
			return;
		}
		log::info("{:08X}: frame {}", a_ref, a_finish);
		{
			std::scoped_lock lock(_lock);
			auto&            h = _hung[a_ref];
			h.frame = static_cast<std::uint8_t>(a_finish);
			h.base = BaseOf(ref);
			if (h.Nothing()) {
				_hung.erase(a_ref);
			}
			++_edits;
		}
		if (auto it = _live.find(a_ref); it != _live.end()) {
			Clear(it->second.frame);
		}
		Update();
	}

	void Gallery::SetCanvas(std::uint32_t a_ref, bool a_white)
	{
		auto* ref = RefOf(a_ref);
		if (!ref || !canvas::IsPainting(ref)) {
			return;
		}
		log::info("{:08X}: {} canvas", a_ref, a_white ? "white" : "the game's");
		bool bare = false;
		{
			std::scoped_lock lock(_lock);
			auto&            h = _hung[a_ref];
			h.base = BaseOf(ref);
			h.cloth = a_white == forms::IsClean(ref->GetObjectReference()) ? Cloth::kBuilt : a_white ? Cloth::kWhite : Cloth::kOld;
			bare = h.picture.empty();
			if (h.Nothing()) {
				_hung.erase(a_ref);
			}
			++_edits;
		}
		if (!bare) {
			Renew(a_ref, [](Hung&) {});
			return;
		}
		Update();
	}

	void Gallery::SetName(std::uint32_t a_ref, std::string a_name)
	{
		auto* ref = RefOf(a_ref);
		if (!ref || !canvas::IsPainting(ref)) {
			return;
		}
		const auto first = a_name.find_first_not_of(' ');
		a_name = first == std::string::npos ? "" : a_name.substr(first, a_name.find_last_not_of(' ') - first + 1);
		bool had = false;
		{
			std::scoped_lock lock(_lock);
			auto&            h = _hung[a_ref];
			if (h.name == a_name) {
				if (h.Nothing()) {
					_hung.erase(a_ref);
				}
				return;
			}
			had = !h.name.empty();
			h.name = a_name;
			h.base = BaseOf(ref);
			if (h.Nothing()) {
				_hung.erase(a_ref);
			}
			++_edits;
		}
		if (a_name.empty() && had) {
			auto*      base = ref->GetObjectReference();
			const auto own = base ? std::string(RE::TESFullName::GetFullName(*base)) : std::string();
			Call(ref, own.c_str());
		}
		Update();
		looked::Changed();
	}

	float Gallery::Aspect(std::uint32_t a_ref)
	{
		const RE::BSGeometry* frame = nullptr;
		if (const auto it = _live.find(a_ref); it != _live.end()) {
			if (it->second.canvas.slot >= 0) {
				return it->second.canvas.found.shape.aspect;
			}
			frame = it->second.frame.binding.geometry.get();
		}
		const auto found = canvas::Find(RefOf(a_ref), frame);
		return found ? found->shape.aspect : 0.0f;
	}

	bool Gallery::HasFrame(std::uint32_t a_ref)
	{
		if (const auto it = _live.find(a_ref); it != _live.end() && it->second.frame.binding.bound) {
			return true;
		}
		frames::Kind kind{};
		return canvas::FindFrame(RefOf(a_ref), kind).has_value();
	}

	void Gallery::Remake()
	{
		while (!_live.empty()) {
			Drop(_live.begin());
		}
		{
			std::scoped_lock lock(_lock);
			for (auto& s : _slots) {
				s.key.clear();  // (the old size isn't what anyone wants now)
			}
		}
		Update();
	}

	void Gallery::Retry()
	{
		for (auto it = _live.begin(); it != _live.end();) {
			const auto here = it++;
			for (auto* part : { &here->second.canvas, &here->second.frame }) {
				bool failed = false;
				if (part->slot >= 0) {
					std::scoped_lock lock(_lock);
					failed = _slots[part->slot].state == State::kFailed;
				}
				if (failed) {
					Clear(*part);
				}
			}
		}
		{
			std::scoped_lock lock(_lock);
			_told.clear();
		}
		Update();
	}

	void Gallery::Forget()
	{
		while (!_live.empty()) {
			Drop(_live.begin());
		}
		_where.clear();
	}

	void Gallery::Drop(std::map<std::uint32_t, Live>::iterator a_it)
	{
		Clear(a_it->second.canvas);
		Clear(a_it->second.frame);
		Clear(a_it->second.cover);
		_live.erase(a_it);
	}

	int Gallery::Claim(const std::string& a_key, bool a_srgb, const std::wstring& a_picture, std::uint32_t& a_made)
	{
		int free = -1;
		a_made = 0;
		for (int i = 0; i < canvas::kSlots; ++i) {
			auto& s = _slots[i];
			if (s.state != State::kFree && s.state != State::kLeaving && s.key == a_key) {
				++s.users;  // the same one on another painting of this shape
				return i;
			}
			if (free < 0 && s.state == State::kFree) {
				free = i;
			}
		}
		if (free < 0) {
			if (_told.insert(a_picture).second) {
				Tell(F("message.full", { { "picture", NameOf(a_picture) }, { "most", std::to_string(canvas::kSlots) } }));
			}
			return -1;
		}
		auto& s = _slots[free];
		s.state = State::kMaking;
		s.key = a_key;
		s.srgb = a_srgb;
		s.users = 1;
		s.made = ++_made;
		_busy = true;
		a_made = s.made;
		return free;
	}

	int Gallery::TakeFrame(const std::string& a_file, const canvas::Found& a_found)
	{
		Start();
		std::scoped_lock lock(_lock);
		std::uint32_t    made = 0;
		const int        free = Claim(std::format("frame|{}|{}", a_file, a_found.srgb ? 1 : 0), a_found.srgb, Widen(a_file), made);
		if (!made) {
			return free;
		}
		_jobs.push_back([this, free, made, file = a_file]() {
			bake::Texture tex;
			std::string   error;
			const bool    ok = files::ReadFinish(file, tex, error);
			if (!ok) {
				log::error("Textures\\PictureThis\\Frames\\{}: {}", file, error);
			}
			std::scoped_lock lock2(_lock);
			auto&            slot = _slots[free];
			if (slot.made == made && slot.state == State::kMaking) {
				slot.state = ok ? State::kMade : State::kFailed;
				slot.pixels = std::move(tex);
			}
		});
		_wake.notify_one();
		return free;
	}

	int Gallery::TakePlain(bool a_white, bool a_srgb)
	{
		Start();
		std::scoped_lock lock(_lock);
		std::uint32_t    made = 0;
		const int        free = Claim(std::format("plain|{}|{}", a_white ? 1 : 0, a_srgb ? 1 : 0), a_srgb, {}, made);  // (one does for them all)
		if (made) {
			_jobs.push_back([this, free, made, a_white]() {
				auto             plain = bake::Plain(a_white);
				std::scoped_lock lock2(_lock);
				if (auto& slot = _slots[free]; slot.made == made && slot.state == State::kMaking) {
					slot.state = State::kMade;
					slot.pixels = std::move(plain);
				}
			});
			_wake.notify_one();
		}
		return free;
	}

	int Gallery::Take(const Hung& a_hung, const canvas::Found& a_found)
	{
		Start();
		std::scoped_lock lock(_lock);
		std::uint32_t    made = 0;
		const int        free = Claim(KeyOf(a_hung, a_found), a_found.srgb, a_hung.picture, made);
		if (!made) {
			return free;
		}
		_jobs.push_back([this, free, made, hung = a_hung, shape = a_found.shape, white = White(a_hung), size = bake::PixelsFor(a_found.shape.units, Settings::Get().maxSize)]() {
			{
				std::scoped_lock lock2(_lock);
				if (_slots[free].made != made || _slots[free].state != State::kMaking) {
					return;  // (not wanted any more: another nudge came after it)
				}
			}
			bake::Texture tex;
			std::string   error;
			const auto    picture = files::Follow(hung.picture);
			const bool    ok = !picture.empty() && files::Make(picture, shape.aspect, hung.fit, hung.turn, shape.sideways, size, hung.nudge, white, tex, error);
			bool          tell = false;
			{
				std::scoped_lock lock2(_lock);
				if (ok && picture != hung.picture) {
					// moved: every painting with it remembers where it is now (the save too)
					for (auto& [id, h] : _hung) {
						if (h.picture == hung.picture) {
							h.picture = picture;
						}
					}
					++_edits;
					log::info("'{}' is '{}' now", Narrow(hung.picture), Narrow(picture));
				}
				auto& slot = _slots[free];
				if (slot.made != made || slot.state != State::kMaking) {
					return;
				}
				slot.state = ok ? State::kMade : State::kFailed;
				slot.pixels = std::move(tex);
				tell = !ok && _told.insert(hung.picture).second;
			}
			if (tell) {
				log::warn("'{}': {}", Narrow(hung.picture), picture.empty() ? "not in the pictures' folder any more" : error);
				Tell(F(picture.empty() ? "message.gone" : "message.missing", { { "picture", NameOf(hung.picture) } }));
			}
		});
		_wake.notify_one();
		return free;
	}

	void Gallery::Clear(Part& a_part)
	{
		canvas::Unbind(a_part.binding);
		Release(a_part.slot);
		Release(a_part.next);
		a_part = {};
	}

	void Gallery::Clear(Cover& a_cover)
	{
		for (auto& binding : a_cover.bindings) {
			canvas::Unbind(binding);
		}
		Release(a_cover.slot);
		a_cover = {};
	}

	void Gallery::Release(int& a_slot)
	{
		if (a_slot >= 0) {
			std::scoped_lock lock(_lock);
			auto&            s = _slots[a_slot];
			if (--s.users <= 0) {
				s.users = 0;
				s.state = State::kLeaving;
				s.since = _frame;
				_busy = true;
			}
		}
		a_slot = -1;
	}

	// ------------------------------------------------------------ the save

	void Gallery::Save(const F4SE::SerializationInterface* a_intfc)
	{
		std::scoped_lock lock(_lock);
		if (!a_intfc->OpenRecord(kRecord, 5)) {
			return;
		}
		a_intfc->WriteRecordData(static_cast<std::uint32_t>(_hung.size()));
		for (const auto& [id, h] : _hung) {
			const auto name = Narrow(h.picture);
			a_intfc->WriteRecordData(id);
			a_intfc->WriteRecordData(h.base);
			a_intfc->WriteRecordData(static_cast<std::uint8_t>(h.fit));
			a_intfc->WriteRecordData(h.turn);
			a_intfc->WriteRecordData(h.frame);  // (since version 2)
			a_intfc->WriteRecordData(static_cast<std::uint16_t>(name.size()));
			if (!name.empty()) {
				a_intfc->WriteRecordData(name.data(), static_cast<std::uint32_t>(name.size()));
			}
			a_intfc->WriteRecordData(static_cast<std::uint16_t>(h.name.size()));  // (since version 3)
			if (!h.name.empty()) {
				a_intfc->WriteRecordData(h.name.data(), static_cast<std::uint32_t>(h.name.size()));
			}
			a_intfc->WriteRecordData(h.nudge.x);  // (since version 4)
			a_intfc->WriteRecordData(h.nudge.y);
			a_intfc->WriteRecordData(h.nudge.zoom);
			a_intfc->WriteRecordData(std::to_underlying(h.cloth));  // (since version 5)
		}
		log::info("saved {} pictures", _hung.size());
	}

	void Gallery::Load(const F4SE::SerializationInterface* a_intfc)
	{
		std::map<std::uint32_t, Hung> read;
		std::uint32_t                 type = 0, version = 0, length = 0;
		while (a_intfc->GetNextRecordInfo(type, version, length)) {
			if (type != kRecord || version < 1 || version > 5) {
				continue;
			}
			std::uint32_t count = 0;
			a_intfc->ReadRecordData(count);
			for (std::uint32_t i = 0; i < count; ++i) {
				std::uint32_t id = 0, base = 0;
				std::uint8_t  fit = 0, turn = 0, frame = 0;
				std::uint16_t size = 0;
				if (a_intfc->ReadRecordData(id) != sizeof(id) || a_intfc->ReadRecordData(base) != sizeof(base) || a_intfc->ReadRecordData(fit) != sizeof(fit) ||
					a_intfc->ReadRecordData(turn) != sizeof(turn) || (version > 1 && a_intfc->ReadRecordData(frame) != sizeof(frame)) ||
					a_intfc->ReadRecordData(size) != sizeof(size)) {
					break;
				}
				std::string name(size, '\0');
				if (size && a_intfc->ReadRecordData(name.data(), size) != size) {
					break;
				}
				std::string called;
				if (version > 2) {
					if (a_intfc->ReadRecordData(size) != sizeof(size)) {
						break;
					}
					called.resize(size);
					if (size && a_intfc->ReadRecordData(called.data(), size) != size) {
						break;
					}
				}
				bake::Nudge nudge;
				if (version > 3) {
					if (a_intfc->ReadRecordData(nudge.x) != sizeof(nudge.x) || a_intfc->ReadRecordData(nudge.y) != sizeof(nudge.y) ||
						a_intfc->ReadRecordData(nudge.zoom) != sizeof(nudge.zoom)) {
						break;
					}
					nudge.zoom = std::clamp<std::uint16_t>(nudge.zoom, 100, bake::kMostZoom);
				}
				std::uint8_t cloth = 0;
				if (version > 4 && a_intfc->ReadRecordData(cloth) != sizeof(cloth)) {
					break;
				}
				const auto now = a_intfc->ResolveFormID(id);
				const auto nowBase = a_intfc->ResolveFormID(base);
				if (frame >= frames::kCount) {
					frame = 0;
				}
				if (now && nowBase && (frame || !name.empty() || !called.empty() || cloth)) {
					read[*now] = { Widen(name), static_cast<bake::Fit>(std::min<std::uint8_t>(fit, 2)), static_cast<std::uint8_t>(turn & 3), frame, *nowBase, std::move(called), nudge, static_cast<Cloth>(std::min<std::uint8_t>(cloth, 2)) };
				}
			}
		}
		std::scoped_lock lock(_lock);
		_hung = std::move(read);
		++_edits;
		_told.clear();
		log::info("loaded {} pictures", _hung.size());
	}

	void Gallery::Revert()
	{
		std::scoped_lock lock(_lock);
		_hung.clear();
		++_edits;
		_told.clear();
	}

	// ------------------------------------------------------------ the window's

	std::optional<Hung> Gallery::On(std::uint32_t a_ref)
	{
		std::scoped_lock lock(_lock);
		const auto       it = _hung.find(a_ref);
		return it != _hung.end() ? std::optional(it->second) : std::nullopt;
	}

	std::shared_ptr<const std::vector<files::Picture>> Gallery::Pictures()
	{
		std::scoped_lock lock(_lock);
		return _pictures;
	}

	void Gallery::Refresh()
	{
		Start();
		std::scoped_lock lock(_lock);
		_pictures.reset();
		for (auto it = _thumbs.begin(); it != _thumbs.end();) {
			if (it->second.failed) {
				it = _thumbs.erase(it);  // (maybe it can be read now)
			} else {
				++it;
			}
		}
		_jobs.push_front([this]() {
			auto             list = std::make_shared<const std::vector<files::Picture>>(files::List());
			std::scoped_lock lock2(_lock);
			_pictures = std::move(list);
		});
		_wake.notify_one();
	}

	Gallery::Thumb Gallery::Thumbnail(const std::wstring& a_picture, int a_most)
	{
		std::scoped_lock lock(_lock);
		auto&            t = _thumbs[a_picture];
		t.used = _frame;
		const int most = std::clamp(a_most, 32, 2048);
		if (!t.asked && !t.failed && (most > t.most + 2 || most * 3 < t.most * 2)) {  // (the old one's shown meanwhile)
			t.asked = true;
			t.most = most;
			_wanted.push_front(a_picture);
			_wakeThumbs.notify_one();
		}
		return { t.view.Get(), t.w, t.h, t.failed };
	}

	// ------------------------------------------------------------ our threads

	void Gallery::Work()
	{
		(void)::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		files::TrimCache();
		for (;;) {
			std::function<void()> job;
			{
				std::unique_lock lock(_lock);
				if (!_wake.wait_for(lock, std::chrono::seconds(20), [this] { return !_jobs.empty(); })) {
					files::PutAway();
					_wake.wait(lock, [this] { return !_jobs.empty(); });
				}
				job = std::move(_jobs.front());
				_jobs.pop_front();
			}
			try {
				job();
			} catch (const std::exception& e) {
				log::error("making a picture: {}", e.what());
			}
		}
	}

	void Gallery::WorkThumbs()
	{
		(void)::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
		for (;;) {
			std::wstring picture;
			int          most = 0;
			{
				std::unique_lock lock(_lock);
				_wakeThumbs.wait(lock, [this] { return !_wanted.empty(); });
				picture = std::move(_wanted.front());
				_wanted.pop_front();
				// scrolled past before its turn came: asked for again if it's back in view
				const auto it = _thumbs.find(picture);
				if (it == _thumbs.end()) {
					continue;
				}
				if (it->second.used + 120 < _frame) {
					_thumbs.erase(it);
					continue;
				}
				most = it->second.most;
			}
			bake::Image img;
			std::string error;
			bool        ok = false;
			try {
				ok = files::Decode(files::Locate(picture), most, img, error);
			} catch (const std::exception& e) {
				error = e.what();
			}
			if (!ok) {
				log::warn("'{}': {}", Narrow(picture), error);
			}
			std::scoped_lock lock(_lock);
			if (auto it = _thumbs.find(picture); it != _thumbs.end()) {
				it->second.asked = false;
				it->second.failed = !ok;
				it->second.pixels = std::move(img);
			}
		}
	}

	// ------------------------------------------------------------ the render thread

	void Gallery::OnPresent(ID3D11Device* a_device)
	{
		std::scoped_lock lock(_lock);
		++_frame;
		std::erase_if(_old, [this](const auto& o) { return o.first + 8 < _frame; });

		int  uploads = 0;
		bool more = false;
		for (int i = 0; _busy && i < canvas::kSlots; ++i) {
			auto& s = _slots[i];
			more |= s.state == State::kMaking || s.state == State::kMade || s.state == State::kLeaving;
			if (s.state == State::kLeaving && s.since + 4 < _frame) {
				const auto tex = canvas::SlotTexture(i);
				if (s.patched && tex && tex->rendererTexture == s.patched &&
					reinterpret_cast<ID3D11ShaderResourceView*>(s.patched->srView) == s.view.Get()) {
					s.patched->srView = reinterpret_cast<REX::W32::ID3D11ShaderResourceView*>(s.before);
					s.view->Release();  // (the reference the game had on it)
				}
				if (s.view) {
					_old.emplace_back(_frame, s.view);
				}
				s = Slot{};
			} else if (s.state == State::kMade && uploads < 2) {
				const auto tex = canvas::SlotTexture(i);
				if (!tex || !canvas::IsPlaceholder(tex.get())) {
					continue;  // still loading (a texture that isn't our placeholder is never touched)
				}
				++uploads;
				const auto&                         p = s.pixels;
				D3D11_TEXTURE2D_DESC                desc{};
				std::vector<D3D11_SUBRESOURCE_DATA> mips(static_cast<std::size_t>(p.mips));
				const auto*                         at = p.data.data();
				for (int m = 0, w = p.w, h = p.h; m < p.mips; ++m, w = std::max(1, w / 2), h = std::max(1, h / 2)) {
					mips[m].pSysMem = at;
					mips[m].SysMemPitch = static_cast<UINT>(std::max(1, (w + 3) / 4) * 8);
					at += bake::DataSize(w, h, 1);
				}
				desc.Width = static_cast<UINT>(p.w);
				desc.Height = static_cast<UINT>(p.h);
				desc.MipLevels = static_cast<UINT>(p.mips);
				desc.ArraySize = 1;
				desc.Format = s.srgb ? DXGI_FORMAT_BC1_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM;
				desc.SampleDesc.Count = 1;
				desc.Usage = D3D11_USAGE_IMMUTABLE;
				desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				ComPtr<ID3D11Texture2D> texture;
				HRESULT                 hr = a_device->CreateTexture2D(&desc, mips.data(), &texture);
				if (SUCCEEDED(hr)) {
					hr = a_device->CreateShaderResourceView(texture.Get(), nullptr, &s.view);
				}
				s.pixels = {};
				if (FAILED(hr)) {
					log::error("slot {}: no texture ({:#x})", i, static_cast<std::uint32_t>(hr));
					s.state = State::kFailed;
					continue;
				}
				s.patched = tex->rendererTexture;
				s.before = reinterpret_cast<ID3D11ShaderResourceView*>(s.patched->srView);
				s.view->AddRef();  // the game's reference: it may let go of it itself
				s.patched->srView = reinterpret_cast<REX::W32::ID3D11ShaderResourceView*>(s.view.Get());
				s.state = State::kShown;
			}
		}

		_busy = more;

		int minis = 0;
		for (auto& [picture, t] : _thumbs) {
			if (t.pixels.px.empty()) {
				continue;
			}
			if (++minis > 8) {
				break;
			}
			if (t.view) {
				_old.emplace_back(_frame, std::exchange(t.view, nullptr));  // (it may be in this frame still)
			}
			t.w = t.pixels.w;
			t.h = t.pixels.h;
			D3D11_TEXTURE2D_DESC desc{};
			desc.Width = static_cast<UINT>(t.w);
			desc.Height = static_cast<UINT>(t.h);
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D11_USAGE_IMMUTABLE;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			const D3D11_SUBRESOURCE_DATA data{ t.pixels.px.data(), static_cast<UINT>(t.w * 4), 0 };
			ComPtr<ID3D11Texture2D>      texture;
			if (FAILED(a_device->CreateTexture2D(&desc, &data, &texture)) || FAILED(a_device->CreateShaderResourceView(texture.Get(), nullptr, &t.view))) {
				t.failed = true;
			}
			t.pixels = {};
		}
		if (_thumbs.size() > kMostThumbs && _frame % 60 == 0) {
			for (auto it = _thumbs.begin(); it != _thumbs.end();) {
				if (it->second.view && it->second.used + 300 < _frame) {
					_old.emplace_back(_frame, it->second.view);
					it = _thumbs.erase(it);
				} else {
					++it;
				}
			}
		}
	}
}
