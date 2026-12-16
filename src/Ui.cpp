#include "Ui.h"

#include "F4SEMenuFramework.h"
#include "Forms.h"
#include "Gallery.h"
#include "Hud.h"
#include "Lang.h"
#include "MenuWatch.h"
#include "Settings.h"
#include "Sizes.h"
#include "Tasks.h"
#include "Text.h"
#include "Wheel.h"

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
		std::atomic<bool>          g_shift{ false };    // Shift's held in build mode: the wheel makes a blank bigger or smaller
		std::atomic<DWORD>         g_pressed{ 0 };      // when the game's Activate was pressed, until it's been seen to
		std::atomic<DWORD>         g_activated{ 0 };    // when the player last activated anything that isn't a blank
		std::atomic<float>         g_aspect{ 0.0f };    // the target's canvas, width / height
		std::atomic<look::Shape>   g_fits{ look::Shape::kAny };  // the shape of the target's canvas
		std::atomic<bool>          g_typing{ false };   // the search box has the keyboard
		std::atomic<bool>          g_binding{ false };  // the settings page is waiting for a key
		std::atomic<DWORD>         g_pageAt{ 0 };       // ...and when that page was last drawn (closed halfway: not waiting any more)
		std::atomic<bool>          g_fresh{ false };    // just opened

		// the window's own (render thread)
		char        g_search[128]{};
		char        g_name[96]{};
		std::string g_folder{ "\1" };  // "\1" = all
		look::Shape g_shape{ look::Shape::kAny };  // ...and in it, only these
		float       g_tile = 150.0f;

		void OnGame(std::function<void()> a_fn) { tasks::Post(std::move(a_fn)); }

		void Tell(const char* a_text) { RE::SendHUDMessage::ShowHUDMessage(a_text, nullptr, false, false); }

		// (a translation's % must not be read as a format)
		void Say(const char* a_text) { TextUnformatted(a_text); }
		void Say(const std::string& a_text) { TextUnformatted(a_text.c_str()); }
		void Dim(const char* a_text) { TextDisabled("%s", a_text); }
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

		// One picture: its thumbnail with the name under it. True when it's clicked.
		bool Tile(const files::Picture& a_picture, bool a_now)
		{
			const float  name = GetTextLineHeight() + 6.0f;
			const ImVec2 size{ g_tile, g_tile + name };
			ImVec2       at{};
			GetCursorScreenPos(&at);
			const bool clicked = InvisibleButton("##tile", size);
			if (!IsItemVisible()) {
				return clicked;
			}
			const bool hot = IsItemHovered();
			auto*      draw = GetWindowDrawList();
			const auto box = ImVec2{ at.x + size.x, at.y + size.y };
			ImDrawListManager::AddRectFilled(draw, at, box, hot ? IM_COL32(70, 78, 70, 255) : IM_COL32(32, 35, 33, 255), 4.0f, 0);
			const auto thumb = Gallery::Get().Thumbnail(a_picture.path);
			if (thumb.view && thumb.w > 0 && thumb.h > 0) {
				const float  scale = (g_tile - 10.0f) / static_cast<float>(std::max(thumb.w, thumb.h));
				const ImVec2 half{ thumb.w * scale * 0.5f, thumb.h * scale * 0.5f };
				const ImVec2 mid{ at.x + g_tile * 0.5f, at.y + g_tile * 0.5f };
				ImDrawListManager::AddImage(draw, thumb.view, { mid.x - half.x, mid.y - half.y }, { mid.x + half.x, mid.y + half.y }, { 0.0f, 0.0f },
					{ 1.0f, 1.0f }, IM_COL32_WHITE);
			} else if (thumb.failed) {
				ImDrawListManager::AddText(draw, { at.x + 8.0f, at.y + g_tile * 0.45f }, IM_COL32(190, 120, 100, 255), T("window.unreadable"));
			}
			ImDrawListManager::PushClipRect(draw, { at.x + 6.0f, at.y + g_tile }, { box.x - 6.0f, box.y }, true);
			ImDrawListManager::AddText(draw, { at.x + 6.0f, at.y + g_tile + 1.0f }, IM_COL32(225, 225, 215, 255), a_picture.name.c_str());
			ImDrawListManager::PopClipRect(draw);
			if (a_now) {
				ImDrawListManager::AddRect(draw, at, box, IM_COL32(120, 220, 130, 255), 4.0f, 0, 3.0f);
			}
			if (hot) {
				SetTooltip("%s", Narrow(a_picture.path).c_str());
			}
			return clicked;
		}

		// Moving the picture about on its canvas: the arrows here, and zooming in
		void Position(const std::optional<Hung>& a_now, bool a_hung, const std::vector<files::Picture>* a_all, std::uint32_t a_target)
		{
			// is there anything to move, this way and that? (not known: there may be)
			float across = 2.0f, down = 2.0f;
			if (a_hung && a_all && g_aspect > 0.0f) {
				const auto it = std::ranges::find(*a_all, a_now->picture, &files::Picture::path);
				if (it != a_all->end() && it->aspect > 0.0f) {
					bake::Cover(a_now->turn & 1 ? 1.0f / it->aspect : it->aspect, g_aspect, a_now->fit, a_now->nudge.zoom, across, down);
				}
			}
			const bool sideways = a_hung && std::abs(across - 1.0f) > 0.004f, upright = a_hung && std::abs(down - 1.0f) > 0.004f;
			struct Way
			{
				const char* id;
				ImGuiDir    dir;
				int         right, down;
			};
			static constexpr std::array<Way, 4> kWays{ {
				{ "##left", ImGuiDir_Left, -1, 0 },
				{ "##right", ImGuiDir_Right, 1, 0 },
				{ "##up", ImGuiDir_Up, 0, -1 },
				{ "##down", ImGuiDir_Down, 0, 1 },
			} };
			Say(T("picture.position"));
			PushButtonRepeat(true);
			for (const auto& way : kWays) {
				const bool can = way.right ? sideways : upright;
				SameLine();
				BeginDisabled(!can);
				const bool clicked = ArrowButton(way.id, way.dir);
				EndDisabled();
				if (IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
					SetTooltip("%s", T(can || !a_hung ? "picture.position.tip" : "picture.position.fits"));
				}
				if (can && clicked) {
					constexpr int kStep = 5;
					OnGame([a_target, r = way.right * kStep, d = way.down * kStep]() { Gallery::Get().Push(a_target, r, d); });
				}
			}
			PopButtonRepeat();
			BeginDisabled(!a_hung);
			SameLine();
			int zoom = a_hung ? a_now->nudge.zoom : 100;
			SetNextItemWidth(Room().x * 0.35f);
			if (SliderInt(T("picture.zoom"), &zoom, 100, bake::kMostZoom, "%d%%")) {
				OnGame([a_target, zoom]() { Gallery::Get().Zoom(a_target, zoom); });
			}
			Tip(T("picture.zoom.tip"));
			SameLine();
			if (Button(T("picture.centre"))) {
				OnGame([a_target]() { Gallery::Get().Centre(a_target); });
			}
			Tip(T("picture.centre.tip"));
			EndDisabled();
		}

		void Pictures(const std::vector<files::Picture>& a_all, const std::optional<Hung>& a_now, std::uint32_t a_target, float a_bottom)
		{
			std::vector<std::string> folders;
			for (const auto& p : a_all) {
				if (std::ranges::find(folders, p.folder) == folders.end()) {
					folders.push_back(p.folder);
				}
			}
			const bool some = folders.size() > 1 || (folders.size() == 1 && !folders[0].empty());
			using look::Shape;
			static constexpr std::array<std::pair<Shape, const char*>, 3> kShapes{ {
				{ Shape::kSquare, "window.square" },
				{ Shape::kLandscape, "window.landscape" },
				{ Shape::kPortrait, "window.portrait" },
			} };
			if (g_folder != "\1" && std::ranges::find(folders, g_folder) == folders.end()) {
				g_folder = "\1";
			}
			std::array<int, 4> counts{};  // what's in the folder that's open, by shape
			for (const auto& p : a_all) {
				if (g_folder == "\1" || p.folder == g_folder) {
					++counts[static_cast<std::size_t>(p.shape)];
				}
			}
			if (g_shape != Shape::kAny && counts[static_cast<std::size_t>(g_shape)] == 0) {
				g_shape = Shape::kAny;
			}
			if (BeginChild("##folders", { Room().x * 0.2f, -a_bottom }, ImGuiChildFlags_Border)) {
				// a folder, and under the open one its pictures by shape
				const auto line = [&](const std::string& a_folder, const char* a_name) {
					PushID(a_folder.c_str());
					const bool here = g_folder == a_folder;
					if (Selectable(a_name, here && g_shape == Shape::kAny)) {
						// another folder: what fits in there; the open one: all of it
						g_shape = here ? Shape::kAny : g_fits.load();
						g_folder = a_folder;
					}
					if (here) {
						Indent();
						for (const auto& [shape, name] : kShapes) {
							if (const int n = counts[static_cast<std::size_t>(shape)]; n > 0) {
								if (Selectable(std::format("{} ({})###{}", T(name), n, name).c_str(), g_shape == shape)) {
									g_shape = shape;
								}
							}
						}
						Unindent();
					}
					PopID();
				};
				line("\1", T("window.all"));
				if (some) {
					for (const auto& f : folders) {
						line(f, f.empty() ? T("window.top") : f.c_str());
					}
				}
			}
			EndChild();
			SameLine();
			if (BeginChild("##pictures", { 0.0f, -a_bottom }, ImGuiChildFlags_Border)) {
				const auto                         find = LowerW(Widen(g_search));
				std::vector<const files::Picture*> shown;
				for (const auto& p : a_all) {
					if ((g_folder == "\1" || p.folder == g_folder) && (g_shape == Shape::kAny || p.shape == g_shape) && (find.empty() || LowerW(p.path).find(find) != std::wstring::npos)) {
						shown.push_back(&p);
					}
				}
				if (g_shape == Shape::kAny) {
					// by shape, the ones that fit this frame first (those it couldn't tell, last)
					const auto place = [fits = g_fits.load()](const files::Picture* a_p) {
						return a_p->shape == Shape::kAny ? 9 : a_p->shape == fits ? 0 : static_cast<int>(a_p->shape);
					};
					std::ranges::stable_sort(shown, {}, place);
				}
				if (shown.empty()) {
					Dim(T("window.nomatch"));
				}
				constexpr float gap = 8.0f;
				const int       across = std::max(1, static_cast<int>((Room().x + gap) / (g_tile + gap)));
				const float     row = g_tile + GetTextLineHeight() + 6.0f + gap;
				const int       rows = (static_cast<int>(shown.size()) + across - 1) / across;
				const float     top = GetScrollY(), height = GetWindowHeight();
				PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ gap, gap });
				// only the rows in view (a thousand pictures cost nothing): space for the rest
				const int first = std::clamp(static_cast<int>(top / row) - 1, 0, std::max(0, rows - 1));
				const int last = std::min(rows, static_cast<int>((top + height) / row) + 2);
				if (first > 0) {
					Dummy({ 1.0f, first * row - gap });
				}
				for (int r = first; r < last; ++r) {
					for (int c = 0; c < across; ++c) {
						const auto i = static_cast<std::size_t>(r * across + c);
						if (i >= shown.size()) {
							break;
						}
						if (c > 0) {
							SameLine();
						}
						PushID(static_cast<int>(i));
						if (Tile(*shown[i], a_now && a_now->picture == shown[i]->path)) {
							OnGame([a_target, path = shown[i]->path]() { Gallery::Get().Hang(a_target, path); });
						}
						PopID();
					}
				}
				if (last < rows) {
					Dummy({ 1.0f, (rows - last) * row - gap });
				}
				PopStyleVar(1);
			}
			EndChild();
		}

		void __stdcall RenderWindow()
		{
			const auto target = g_target.load();
			auto*      viewport = GetMainViewport();
			if (!viewport || !g_window) {
				return;
			}
			const bool fresh = g_fresh.exchange(false);
			if (Settings::Get().menu == 0) {
				const auto [stays, typing] = Hud::Draw({ target, fresh, g_fits, g_aspect, g_framed, g_clean, g_size });
				g_typing = typing;
				if (!stays) {
					g_typing = false;
					g_window->IsOpen = false;
				}
				return;
			}
			SetNextWindowPos({ viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f }, ImGuiCond_Appearing, { 0.5f, 0.5f });
			SetNextWindowSize({ viewport->Size.x * 0.6f, viewport->Size.y * 0.7f }, ImGuiCond_FirstUseEver);
			g_tile = std::clamp(viewport->Size.y * 0.13f, 100.0f, 280.0f);
			bool       open = true;
			const auto title = std::string(T("window.title")) + "###PictureThis";
			if (Begin(title.c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
				auto&      gallery = Gallery::Get();
				const auto now = gallery.On(target);
				const auto all = gallery.Pictures();

				const bool hung = now && !now->picture.empty();
				if (hung) {
					Say(F("window.now", { { "picture", Narrow(now->picture) } }));
				} else {
					Dim(T("window.blank"));
				}
				SetNextItemWidth(Room().x * 0.4f);
				const auto rename = [](const std::string& a_name) {
					// (cut between letters, never inside one)
					auto n = std::min(a_name.size(), sizeof(g_name) - 1);
					while (n < a_name.size() && n > 0 && (static_cast<unsigned char>(a_name[n]) & 0xC0) == 0x80) {
						--n;
					}
					std::memcpy(g_name, a_name.data(), n);
					g_name[n] = '\0';
				};
				if (fresh) {
					g_search[0] = '\0';
					g_shape = g_fits;  // the pictures that fit this one (the folder has none: all of it, see Pictures)
					rename(now ? now->name : std::string());
				}
				InputTextWithHint("##search", T("window.search"), g_search, sizeof(g_search));
				bool typing = IsItemActive();
				SameLine();
				if (Button(T("window.refresh"))) {
					gallery.Refresh();
					OnGame([]() { Gallery::Get().Retry(); });
				}
				if (all) {
					SameLine();
					Dim(all->size() == 1 ? T("window.count.one") : F("window.count.other", { { "n", std::to_string(all->size()) } }).c_str());
				}

				const float bottom = GetFrameHeightWithSpacing() * 5.0f + 6.0f;
				if (!all || all->empty()) {
					if (BeginChild("##none", { 0.0f, -bottom }, ImGuiChildFlags_Border)) {
						if (all) {
							SayWrapped(T("window.empty"));
							SayWrapped(Narrow(files::ShownFolder().wstring()).c_str());
						} else {
							Dim(T("window.looking"));
						}
					}
					EndChild();
				} else {
					Pictures(*all, now, target, bottom);
				}

				const auto call = [target]() { OnGame([target, name = std::string(g_name)]() { Gallery::Get().SetName(target, name); }); };
				SetNextItemWidth(Room().x * 0.4f);
				InputTextWithHint(T("picture.name"), T("picture.name.hint"), g_name, sizeof(g_name));
				typing |= IsItemActive();
				g_typing = typing;
				if (IsItemDeactivatedAfterEdit()) {
					call();
				}
				Tip(T("picture.name.tip"));
				SameLine();
				BeginDisabled(!hung);
				if (Button(T("picture.name.same"))) {
					rename(Narrow(std::filesystem::path(now->picture).stem().wstring()));
					call();
				}
				EndDisabled();

				Say(T("picture.canvas"));
				const bool white = now && now->cloth != Cloth::kBuilt ? now->cloth == Cloth::kWhite : g_clean.load();
				for (const bool clean : { false, true }) {
					SameLine();
					if (RadioButton(T(clean ? "picture.canvas.clean" : "picture.canvas.dirty"), white == clean) && white != clean) {
						OnGame([target, clean]() { Gallery::Get().SetCanvas(target, clean); });
					}
					Tip(T("picture.canvas.tip"));
				}

				const bool framed = g_framed;
				BeginDisabled(!framed);
				std::array<const char*, frames::kCount> finishes{};
				for (std::size_t i = 0; i < finishes.size(); ++i) {
					finishes[i] = T(frames::kFinishes[i].label);
				}
				int finish = now ? now->frame : 0;
				SetNextItemWidth(Room().x * 0.25f);
				if (Combo(T("picture.frame"), &finish, finishes.data(), static_cast<int>(finishes.size()))) {
					OnGame([target, finish]() { Gallery::Get().SetFrame(target, finish); });
				}
				EndDisabled();
				if (!framed) {
					SameLine();
					Dim(T("picture.frame.none"));
				}

				SameLine();
				static int size = 0;  // (while it's being dragged)
				static bool sizing = false;
				if (!sizing) {
					size = g_size;
				}
				BeginDisabled(size == 0);
				const auto resize = [target](int a_size) {
					OnGame([target, a_size]() { g_size = sizes::Change(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target), a_size); });
				};
				int shown = size ? size : 100;
				SetNextItemWidth(Room().x * 0.35f);
				if (SliderInt(T("picture.size"), &shown, forms::kSmallest, forms::kBiggest, "%d%%")) {
					size = std::clamp(shown, forms::kSmallest, forms::kBiggest);
				}
				sizing = IsItemActive();
				typing |= sizing;  // (Ctrl + click: a number can be typed)
				g_typing = typing;
				if (IsItemDeactivatedAfterEdit()) {
					resize(size);
					g_size = size;
				}
				Tip(T("picture.size.tip"));
				SameLine();
				if (Button("100%")) {
					resize(100);
				}
				EndDisabled();

				Position(now, hung, all ? all.get() : nullptr, target);

				BeginDisabled(!hung);
				auto fit = hung ? now->fit : static_cast<bake::Fit>(Settings::Get().fit);
				Say(T("picture.fit"));
				SameLine();
				if (FitButtons(fit)) {
					OnGame([target, fit]() { Gallery::Get().Change(target, fit, 0); });
				}
				SameLine();
				if (Button(T("picture.turn"))) {
					OnGame([target]() { Gallery::Get().Change(target, std::nullopt, 1); });
				}
				Tip(T("picture.turn.tip"));
				SameLine();
				if (Button(T("picture.remove"))) {
					OnGame([target]() { Gallery::Get().TakeDown(target); });
				}
				Tip(T("picture.remove.tip"));
				EndDisabled();
				SameLine();
				if (Button(T("window.close")) || (!fresh && IsKeyPressed(ImGuiKey_Escape, false))) {
					open = false;
				}
				if (!open && !fresh) {
					call();  // (closed with the name still being typed)
				}
			}
			End();
			if (!open) {
				g_typing = false;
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
			Say(T("settings.menu"));
			for (int i = 0; i < 2; ++i) {
				SameLine();
				if (RadioButton(T(i == 0 ? "settings.menu.hud" : "settings.menu.window"), s.menu == i)) {
					s.menu = i;
					changed = true;
				}
			}
			BeginDisabled(s.menu != 0);
			const auto half = [&](const char* a_title, int& a_size, int& a_back) {
				Say(T(a_title));
				PushID(a_title);
				SetNextItemWidth(Room().x * 0.3f);
				SliderInt(T("hud.size"), &a_size, kLeastMenu, kMostMenu, "%d%%");
				changed |= IsItemDeactivatedAfterEdit();
				a_size = std::clamp(a_size, kLeastMenu, kMostMenu);
				SameLine();
				SetNextItemWidth(Room().x * 0.5f);
				SliderInt(T("hud.back"), &a_back, 0, 100, "%d%%");
				changed |= IsItemDeactivatedAfterEdit();
				a_back = std::clamp(a_back, 0, 100);
				PopID();
			};
			half("hud.top", s.topSize, s.topBack);
			half("hud.bottom", s.bottomSize, s.bottomBack);
			EndDisabled();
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
			changed |= Checkbox(T("settings.wheel"), &s.wheel);
			Tip(T("settings.wheel.tip"));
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

		// (in the middle of the game handing out the frame's input: the resizing waits for its turn)
		void WheelTurned(bool a_up)
		{
			OnGame([by = a_up ? forms::kSizeStep : -forms::kSizeStep]() {
				if (const auto ref = sizes::Target()) {
					sizes::Change(ref.get(), forms::SizeOf(ref.get()) + by);
				}
			});
		}

		// build mode with Shift held: is there a blank for the wheel to resize? (if not, the wheel's the game's as ever)
		void LookForWheel()
		{
			const auto  ref = sizes::Target();
			static bool told[2]{};
			if (!std::exchange(told[ref ? 1 : 0], true)) {
				if (ref) {
					log::info("{:08X}: Shift held in build mode: the wheel makes it bigger or smaller (now {}%{})", ref->GetFormID(),
						forms::SizeOf(ref.get()), forms::IsHeld(ref.get()) ? ", in hand" : "");
				} else {
					log::info("Shift held in build mode, but there's no blank in hand or in front of you");
				}
			}
			wheel::Take(ref && g_shift);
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
		wheel::Install(WheelTurned);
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
		}
		if (g_binding && ::GetTickCount() - g_pageAt > 500) {
			g_binding = false;
		}
		if (down && !was && !g_typing && !g_binding && !menus::Blocking() && (open || !F4SEMenuFramework::IsAnyBlockingWindowOpened())) {
			OnGame(KeyPressed);
		}
		was = down;

		const DWORD now = ::GetTickCount();

		static DWORD             looked = 0;
		static std::atomic<bool> looking{ false };
		const bool shift = owner == ::GetCurrentProcessId() && (::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
		if (!shift || !Settings::Get().wheel || open || !menus::Workshop() || menus::Blocking()) {
			g_shift = false;
			wheel::Take(false);
		} else if (g_shift = true; now - looked >= 80 && !looking.exchange(true)) {
			looked = now;
			OnGame([]() {
				looking = false;
				LookForWheel();
			});
		}

		if (const auto at = g_pressed.load(); at && now - at >= 200) {
			g_pressed = 0;
			if (static_cast<std::int32_t>(g_activated.load() - at) < -50 && !open && !menus::Workshop() && !menus::Blocking() &&
				!F4SEMenuFramework::IsAnyBlockingWindowOpened()) {
				OnGame(NothingActivated);
			}
		}

		// where the painting is, for the line round it
		static DWORD             tracked = 0;
		static std::atomic<bool> tracking{ false };
		if (open && Settings::Get().menu == 0 && now - tracked >= 60 && !tracking.exchange(true)) {
			tracked = now;
			OnGame([]() {
				tracking = false;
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
