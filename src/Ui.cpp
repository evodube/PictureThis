#include "Ui.h"

#include "F4SEMenuFramework.h"
#include "Forms.h"
#include "Gallery.h"
#include "Hud.h"
#include "Lang.h"
#include "Looked.h"
#include "MenuWatch.h"
#include "Settings.h"
#include "Sizes.h"
#include "Tasks.h"
#include "Text.h"
#include "Stroll.h"
#include "View.h"

namespace pt::Ui
{
	namespace
	{
		using namespace ImGuiMCP;

		MENU_WINDOW                g_window{ nullptr };
		std::atomic<std::uint32_t> g_target{ 0 };
		std::atomic<bool>          g_framed{ false };   // the target's frame can have another finish
		std::atomic<bool>          g_clean{ false };    // ...and its canvas is white as built
		std::atomic<int>           g_size{ 0 };         // the target's, in percent; 0: not one of ours, its size isn't ours to change
		std::atomic<DWORD>         g_pressed{ 0 };      // when the game's Activate was pressed, until it's been seen to
		std::atomic<DWORD>         g_activated{ 0 };    // when the player last activated anything that isn't a blank
		std::atomic<float>         g_aspect{ 0.0f };    // the target's canvas, width / height
		std::atomic<look::Shape>   g_fits{ look::Shape::kAny };  // the shape of the target's canvas
		std::atomic<bool>          g_typing{ false };   // the search box has the keyboard
		std::atomic<bool>          g_binding{ false };  // the settings page is waiting for a key
		std::atomic<DWORD>         g_pageAt{ 0 };       // ...and when that page was last drawn (closed halfway: not waiting any more)
		std::atomic<bool>          g_fresh{ false };    // just opened

		void OnGame(std::function<void()> a_fn) { tasks::Post(std::move(a_fn)); }

		void Tell(const char* a_text) { RE::SendHUDMessage::ShowHUDMessage(a_text, nullptr, false, false); }

		// (a translation's % must not be read as a format)
		void Say(const char* a_text) { TextUnformatted(a_text); }
		void Say(const std::string& a_text) { TextUnformatted(a_text.c_str()); }
		void Tip(const char* a_text)
		{
			if (IsItemHovered()) {
				SetTooltip("%s", a_text);
			}
		}

		ImVec2 Room()
		{
			ImVec2 v{};
			GetContentRegionAvail(&v);
			return v;
		}

		void SayWrapped(const char* a_text)
		{
			PushTextWrapPos(0.0f);
			Say(a_text);
			PopTextWrapPos();
		}

		bool FitButtons(bake::Fit& a_fit)
		{
			static constexpr std::array<std::pair<const char*, const char*>, 3> kFits{ {
				{ "picture.fit.fill", "picture.fit.fill.tip" },
				{ "picture.fit.whole", "picture.fit.whole.tip" },
				{ "picture.fit.stretch", "picture.fit.stretch.tip" },
			} };
			bool changed = false;
			for (int i = 0; i < 3; ++i) {
				if (i > 0) {
					SameLine();
				}
				PushID(i);
				if (RadioButton(T(kFits[i].first), static_cast<int>(a_fit) == i)) {
					a_fit = static_cast<bake::Fit>(i);
					changed = true;
				}
				Tip(T(kFits[i].second));
				PopID();
			}
			return changed;
		}

		void __stdcall RenderWindow()
		{
			if (!g_window) {
				return;
			}
			const auto [stays, typing] = Hud::Draw({ g_target, g_fresh.exchange(false), g_fits, g_aspect, g_framed, g_clean, g_size });
			g_typing = stays && typing;
			if (!stays) {
				g_window->IsOpen = false;
			}
		}

		std::string KeyName(int a_key)
		{
			if (a_key <= 0) {
				return T("settings.key.none");
			}
			auto scan = ::MapVirtualKeyW(static_cast<UINT>(a_key), MAPVK_VK_TO_VSC);
			switch (a_key) {  // (these share their scan codes with the number pad's)
			case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
			case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK:
				scan |= 0x100;
				break;
			default:
				break;
			}
			wchar_t name[64]{};
			return ::GetKeyNameTextW(static_cast<LONG>(scan << 16), name, static_cast<int>(std::size(name))) > 0 ? Narrow(name) :
			                                                                                                         std::format("{:#x}", a_key);
		}

		void __stdcall RenderSettings()
		{
			auto& s = Settings::Get();
			bool  changed = false;
			g_pageAt = ::GetTickCount();

			static bool armed = false;  // (the click, or a key already held, isn't the answer)
			Say(T("settings.key"));
			Tip(T("settings.key.tip"));
			SameLine();
			if (Button(((g_binding ? std::string(T("settings.key.press")) : KeyName(s.key)) + "##key").c_str())) {
				g_binding = !g_binding;
				armed = false;
			}
			Tip(T("settings.key.tip"));
			SameLine();
			if (Button(T("settings.key.clear"))) {
				s.key = 0;
				g_binding = false;
				changed = true;
			}
			if (g_binding) {
				int down = 0;
				for (int k = VK_BACK; k < 0xFF && !down; ++k) {
					const bool sided = k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU;  // (their left and right ones answer too)
					down = !sided && (::GetAsyncKeyState(k) & 0x8000) ? k : 0;
				}
				if (!down) {
					armed = true;
				} else if (armed) {
					if (down != VK_ESCAPE) {
						s.key = down;
						changed = true;
					}
					g_binding = false;
				}
			}

			static int size = 0;  // (while the list is being picked from)
			static constexpr std::array<int, 3> kSizes{ 512, 1024, 2048 };
			static const char* const            kSizeNames[]{ "512", "1K", "2K" };
			size = 0;
			for (int i = 0; i < 3; ++i) {
				size = s.maxSize >= kSizes[i] ? i : size;
			}
			Separator();
			for (const auto& [name, at] : { std::pair{ "hud.top", &s.topSize }, std::pair{ "hud.bottom", &s.bottomSize } }) {
				SetNextItemWidth(Room().x * 0.3f);
				SliderInt(T(name), at, kLeastMenu, kMostMenu, "%d%%");
				changed |= IsItemDeactivatedAfterEdit();
				*at = std::clamp(*at, kLeastMenu, kMostMenu);
			}
			Separator();
			Say(T("settings.fit"));
			SameLine();
			auto fit = static_cast<bake::Fit>(s.fit);
			if (FitButtons(fit)) {
				s.fit = static_cast<int>(fit);
				changed = true;
			}
			SetNextItemWidth(Room().x * 0.3f);
			if (Combo(T("settings.size"), &size, kSizeNames, 3)) {
				s.maxSize = kSizes[size];
				changed = true;
				OnGame([]() { Gallery::Get().Remake(); });
			}
			Tip(T("settings.size.tip"));
			SetNextItemWidth(Room().x * 0.3f);
			SliderFloat(T("settings.reach"), &s.reach, 100.0f, 2000.0f, "%.0f");
			changed |= IsItemDeactivatedAfterEdit();
			Tip(T("settings.reach.tip"));
			Separator();
			Say(T("settings.folder"));
			SayWrapped(Narrow(files::ShownFolder().wstring()).c_str());
			Tip(T("settings.folder.tip"));
			if (changed) {
				s.Save();
			}
		}

		// every key and button, as the game gets them: true keeps one from it
		bool __stdcall OnInput(RE::InputEvent* a_event)
		{
			if (!a_event || *a_event->eventType != RE::INPUT_EVENT_TYPE::kButton) {
				return false;
			}
			const auto* button = static_cast<const RE::ButtonEvent*>(a_event);
			if (button->QJustPressed() && !menus::Workshop() && !menus::Blocking() && !(g_window && g_window->IsOpen)) {
				if (const char* what = button->strUserEvent.c_str(); what && _stricmp(what, "Activate") == 0) {
					g_pressed = std::max<DWORD>(::GetTickCount(), 1);
				}
			}
			return false;
		}

		struct ActivateSink final : RE::BSTEventSink<RE::TESActivateEvent>
		{
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent& a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				const bool player = a_event.actionRef && a_event.actionRef.get() == RE::PlayerCharacter::GetSingleton();
				const bool blank = player && a_event.objectActivated && forms::IsBlank(a_event.objectActivated.get());
				if (player && !blank) {
					g_activated = ::GetTickCount();
				}
				if (blank && !menus::Workshop()) {
					log::info("{:08X}: activated", a_event.objectActivated->GetFormID());
					OnGame([id = a_event.objectActivated->GetFormID()]() { Open(RE::TESForm::GetFormByID<RE::TESObjectREFR>(id)); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// Activate was pressed, nothing else was activated and the window isn't open: if there's a blank in front of you, that's
		// what was meant. (The glowing lit poster only opened it the first time.)
		void NothingActivated()
		{
			constexpr float kArm = 220.0f;  // about as far as the game lets you activate things
			if (const auto painting = canvas::Aimed(kArm); painting && forms::IsBlank(painting.get())) {
				log::info("{:08X}: opened by the Activate key itself", painting->GetFormID());
				Open(painting.get());
			}
		}

		void KeyPressed()
		{
			if (g_window && g_window->IsOpen) {
				g_window->IsOpen = false;
				return;
			}
			const auto painting = canvas::Aimed(Settings::Get().reach);
			if (!painting) {
				Tell(T("message.aim"));
				return;
			}
			Open(painting.get());
		}
	}

	void Register()
	{
		static bool page = false;
		const auto  host = F4SEMenuFramework_GetHostModule();
		if (!host || !::GetProcAddress(host, "AddWindow")) {
			return;
		}
		if (!page) {
			page = true;
			F4SEMenuFramework::SetSection("Picture This");
			F4SEMenuFramework::AddSectionItem(T("settings.page"), RenderSettings);
		}
		if (!g_window) {
			g_window = F4SEMenuFramework::AddWindow(RenderWindow, true);
			log::info("window {}", g_window ? "ready" : "could not be made");
			if (::GetProcAddress(host, "RegisterInpoutEvent")) {  // (spelled so in the framework)
				F4SEMenuFramework::AddInputEvent(OnInput);
			} else {
				log::info("this F4SE Menu Framework doesn't pass on keys: a blank only opens when the game activates it");
			}
		}
	}

	void Open(RE::TESObjectREFR* a_painting)
	{
		if (!a_painting || !canvas::IsPainting(a_painting) || menus::Blocking()) {
			return;
		}
		Register();
		if (!g_window) {
			Tell(T("message.menu"));
			return;
		}
		g_target = a_painting->GetFormID();
		g_framed = Gallery::Get().HasFrame(g_target);
		g_clean = forms::IsClean(a_painting->GetObjectReference());
		g_size = forms::IsBlank(a_painting) ? forms::SizeOf(a_painting) : 0;
		const float aspect = Gallery::Get().Aspect(g_target);
		g_fits = look::ShapeOf(aspect);
		g_aspect = aspect;
		log::info("{:08X}: opened, its canvas {:.2f} wide for 1 high: {}", g_target.load(), aspect,
			std::array{ "any", "square", "landscape", "portrait" }[static_cast<std::size_t>(g_fits.load())]);
		if (!Gallery::Get().Pictures()) {
			Gallery::Get().Refresh();
		}
		stroll::Install();
		view::Install();
		g_fresh = true;
		g_window->BlockUserInput = true;
		g_window->IsOpen = true;
	}

	void Listen()
	{
		static ActivateSink sink;
		static bool         listening = false;
		if (auto* source = listening ? nullptr : RE::TESActivateEvent::GetEventSource()) {
			source->RegisterSink(&sink);
			listening = true;
		}
	}

	void OnPresent()
	{
		static bool        was = false;
		static DWORD       last = 0;
		static std::atomic<bool> queued{ false };
		const int          key = Settings::Get().key;
		DWORD              owner = 0;
		::GetWindowThreadProcessId(::GetForegroundWindow(), &owner);
		const bool down = key > 0 && owner == ::GetCurrentProcessId() && (::GetAsyncKeyState(key) & 0x8000) != 0;
		const bool open = g_window && g_window->IsOpen.load();
		if (!open) {
			g_typing = false;
			stroll::Set(0.0f, 0.0f);
			stroll::Look(false);
		}
		static bool wasOpen = false;
		if (std::exchange(wasOpen, open) && !open) {
			OnGame([]() { looked::Changed(); });  // (the name of what's in front of you may be new)
		}
		if (g_binding && ::GetTickCount() - g_pageAt > 500) {
			g_binding = false;
		}
		if (down && !was && !g_typing && !g_binding && !menus::Blocking() && (open || !F4SEMenuFramework::IsAnyBlockingWindowOpened())) {
			OnGame(KeyPressed);
		}
		was = down;

		const DWORD now = ::GetTickCount();

		if (const auto at = g_pressed.load(); at && now - at >= 200) {
			g_pressed = 0;
			if (static_cast<std::int32_t>(g_activated.load() - at) < -50 && !open && !menus::Workshop() && !menus::Blocking() &&
				!F4SEMenuFramework::IsAnyBlockingWindowOpened()) {
				OnGame(NothingActivated);
			}
		}

		static std::atomic<bool> steadying{ false };
		if (sizes::Live() && !steadying.exchange(true)) {
			OnGame([]() {
				steadying = false;
				sizes::Steady();
			});
		}

		// where the painting is, for the line round it
		static DWORD             tracked = 0;
		static std::atomic<bool> tracking{ false };
		if (open && (now - tracked >= 60 || stroll::Looking()) && !tracking.exchange(true)) {
			tracked = now;
			OnGame([]() {
				tracking = false;
				stroll::Apply();
				Hud::Track(RE::TESForm::GetFormByID<RE::TESObjectREFR>(g_target));
			});
		}

		if (now - last >= (sizes::Busy() ? 30u : 250u) && !queued.exchange(true)) {
			last = now;
			OnGame([]() {
				queued = false;
				sizes::Tick(g_window && g_window->IsOpen.load());
				Gallery::Get().Update();
			});
		}
	}
}
