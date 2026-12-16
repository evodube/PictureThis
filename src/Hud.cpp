#include "Hud.h"

#include "F4SEMenuFramework.h"
#include "Canvas.h"
#include "Forms.h"
#include "Frames.h"
#include "Gallery.h"
#include "Lang.h"
#include "Sizes.h"
#include "Tasks.h"
#include "Text.h"

namespace pt::Hud
{
	namespace
	{
		using namespace ImGuiMCP;
		namespace Pen = ImGuiMCP::ImDrawListManager;

		// ---- the painting's corners in the world
		std::mutex                                  g_lock;
		std::optional<std::array<RE::NiPoint3, 4>> g_corners;

		// ---- the menu's own (render thread)
		char               g_search[128]{};
		char               g_name[96]{};
		std::string        g_folder{ "\1" };  // "\1" = all
		look::Shape        g_shape{ look::Shape::kAny };
		float              g_scroll = 0.0f, g_scrollTo = 0.0f;
		bool               g_centre = false;   // bring the one that's hung into the middle
		bool               g_typed = false;    // something had the keyboard the last time round
		bool               g_find = false;     // the search gets the keyboard
		std::set<ImGuiKey> g_up;               // keys let go of since it opened: the one that opened it isn't meant for it

		// ---- this frame's
		ImDrawList* g_pen = nullptr;
		float       g_k = 1.0f;  // pixels to a unit of the layout, which is 1080 high
		std::string g_tip;       // what the mouse is on has something to say
		ImU32       g_main = 0, g_soft = 0, g_dim = 0, g_plate = 0, g_ink = 0;

		void OnGame(std::function<void()> a_fn) { tasks::Post(std::move(a_fn)); }

		std::string Upper(const std::string& a_text)
		{
			auto wide = Widen(a_text);
			if (!wide.empty()) {
				::CharUpperBuffW(wide.data(), static_cast<DWORD>(wide.size()));
			}
			return Narrow(wide);
		}

		// the HUD's colour, as it's set in the game
		void Colours()
		{
			static std::array<float, 3> hud{ 77.0f, 255.0f, 151.0f };
			static DWORD                when = 0;
			if (const DWORD now = ::GetTickCount(); !when || now - when > 2000) {
				when = std::max<DWORD>(now, 1);
				std::array<float, 3> read{};
				static constexpr std::array<std::string_view, 3> kNames{ "iHUDColorR:Interface", "iHUDColorG:Interface", "iHUDColorB:Interface" };
				bool all = true;
				for (std::size_t i = 0; i < 3; ++i) {
					const auto* setting = RE::GetINISetting(kNames[i]);
					all &= setting != nullptr;
					read[i] = setting ? std::clamp(static_cast<float>(setting->GetInt()), 0.0f, 255.0f) : 0.0f;
				}
				if (all && read[0] * 0.3f + read[1] * 0.59f + read[2] * 0.11f > 40.0f) {  // (too dark to read by: ours)
					hud = read;
				}
			}
			const auto mix = [](float a_part, std::array<float, 3> a_with, int a_alpha) {
				std::array<int, 3> c{};
				for (std::size_t i = 0; i < 3; ++i) {
					c[i] = static_cast<int>(hud[i] * a_part + a_with[i] * (1.0f - a_part));
				}
				return IM_COL32(c[0], c[1], c[2], a_alpha);
			};
			g_main = mix(1.0f, {}, 255);
			g_soft = mix(0.78f, { 10.0f, 15.0f, 12.0f }, 255);
			g_dim = mix(0.40f, { 8.0f, 10.0f, 9.0f }, 255);
			g_plate = mix(0.10f, { 2.0f, 4.0f, 3.0f }, 228);
			g_ink = mix(0.06f, { 2.0f, 4.0f, 3.0f }, 255);
		}

		ImU32 Black(int a_alpha) { return IM_COL32(2, 4, 3, a_alpha); }

		// ---- lettering: the framework's font, at the nearest size it has that isn't smaller
		ImFont* FontFor(float a_px)
		{
			auto*       font = GetFont();
			const auto* io = GetIO();
			if (const auto* atlas = io ? io->Fonts : nullptr; atlas && atlas->Fonts.Data && atlas->Fonts.Size > 0 && atlas->Fonts.Size < 64) {
				ImFont* best = nullptr;
				for (int i = 0; i < atlas->Fonts.Size; ++i) {
					auto* f = atlas->Fonts.Data[i];
					if (!f || !f->IndexLookup.Data || f->IndexLookup.Size <= 'e' || f->IndexLookup.Data['e'] == static_cast<ImWchar>(-1)) {
						continue;  // (no letters: icons)
					}
					const bool enough = f->FontSize >= a_px, had = best && best->FontSize >= a_px;
					if (!best || (enough && (!had || f->FontSize < best->FontSize)) || (!enough && !had && f->FontSize > best->FontSize)) {
						best = f;
					}
				}
				font = best ? best : font;
			}
			return font;
		}

		float Width(const std::string& a_text, float a_size)
		{
			ImVec2 out{};
			ImFontManger::CalcTextSizeA(&out, FontFor(a_size * g_k), a_size * g_k, FLT_MAX, 0.0f, a_text.c_str(), nullptr, nullptr);
			return out.x;
		}

		// (x, y: pixels; a_y is the middle of the line) -1 from the left, 0 centred on x, 1 up to x
		void Write(const std::string& a_text, float a_size, float a_x, float a_y, ImU32 a_colour, int a_from = -1)
		{
			const float w = a_from == -1 ? 0.0f : Width(a_text, a_size);
			const float x = a_from == -1 ? a_x : a_from == 0 ? a_x - w * 0.5f : a_x - w;
			Pen::AddText(g_pen, FontFor(a_size * g_k), a_size * g_k, { std::floor(x), std::floor(a_y - a_size * g_k * 0.5f) }, a_colour, a_text.c_str(), nullptr, 0.0f, nullptr);
		}

		// ...no wider than a_room: cut short with dots
		std::string Fit(const std::string& a_text, float a_size, float a_room)
		{
			if (Width(a_text, a_size) <= a_room) {
				return a_text;
			}
			auto wide = Widen(a_text);
			while (wide.size() > 1) {
				wide.resize(wide.size() - std::max<std::size_t>(1, wide.size() / 12));
				if (!wide.empty() && wide.back() >= 0xD800 && wide.back() < 0xDC00) {
					wide.pop_back();
				}
				if (auto cut = Narrow(wide) + "..."; Width(cut, a_size) <= a_room) {
					return cut;
				}
			}
			return "...";
		}

		void Box(float a_x0, float a_y0, float a_x1, float a_y1, ImU32 a_colour) { Pen::AddRectFilled(g_pen, { a_x0, a_y0 }, { a_x1, a_y1 }, a_colour, 0.0f, 0); }

		// < > ^ v
		void Arrow(float a_x, float a_y, int a_right, int a_down, ImU32 a_colour)
		{
			const float s = 7.0f * g_k, t = 4.0f * g_k;
			const ImVec2 tip{ a_x + a_right * s * 0.6f, a_y + a_down * s * 0.6f };
			const ImVec2 a{ tip.x - (a_right ? a_right * s : s), tip.y - (a_down ? a_down * s : s) };
			const ImVec2 b{ tip.x - (a_right ? a_right * s : -s), tip.y - (a_down ? a_down * s : -s) };
			const std::array<ImVec2, 3> points{ a, tip, b };
			Pen::AddPolyline(g_pen, points.data(), 3, a_colour, 0, t);
		}

		// what the mouse is on, explained: over everything else, by the mouse
		void ShowTip(const ImVec2& a_at, const ImVec2& a_screen)
		{
			// (once the mouse has rested there a moment: it's in the way otherwise)
			static std::string last;
			static DWORD       since = 0;
			const DWORD        now = ::GetTickCount();
			if (g_tip != last) {
				last = g_tip;
				since = now;
			}
			if (g_tip.empty() || now - since < 600) {
				return;
			}
			constexpr float kSize = 21.0f;
			const float     px = kSize * g_k, pad = 14.0f * g_k, most = 440.0f * g_k;
			ImVec2          size{}, mouse{};
			ImFontManger::CalcTextSizeA(&size, FontFor(px), px, FLT_MAX, most, g_tip.c_str(), nullptr, nullptr);
			GetMousePos(&mouse);
			const float w = size.x + pad * 2, h = size.y + pad * 1.4f;
			const float x = std::clamp(mouse.x - w * 0.5f, a_at.x + 8.0f * g_k, std::max(a_at.x + 8.0f * g_k, a_at.x + a_screen.x - w - 8.0f * g_k));
			const float y = mouse.y - h - 18.0f * g_k < a_at.y ? mouse.y + 34.0f * g_k : mouse.y - h - 18.0f * g_k;
			Box(x, y, x + w, y + h, g_ink);
			Pen::AddRect(g_pen, { x, y }, { x + w, y + h }, g_main, 0.0f, 0, 2.0f * g_k);
			Pen::AddText(g_pen, FontFor(px), px, { std::floor(x + pad), std::floor(y + pad * 0.7f) }, g_main, g_tip.c_str(), nullptr, most, nullptr);
		}

		// something to click: where it is, whether the mouse is on it
		bool Hit(const char* a_id, float a_x0, float a_y0, float a_x1, float a_y1, bool* a_hot = nullptr)
		{
			if (a_x1 - a_x0 < 1.0f || a_y1 - a_y0 < 1.0f) {
				return false;
			}
			SetCursorScreenPos({ a_x0, a_y0 });
			const bool clicked = InvisibleButton(a_id, { a_x1 - a_x0, a_y1 - a_y0 });
			if (a_hot) {
				*a_hot = IsItemHovered();
			}
			return clicked;
		}

		// a key for the menu: not while something's being typed, nor the one that opened it until it's been let go of
		bool Pressed(ImGuiKey a_key, bool a_repeat)
		{
			if (!IsKeyDown(a_key)) {
				g_up.insert(a_key);
				return false;
			}
			return g_up.contains(a_key) && !g_typed && IsKeyPressed(a_key, a_repeat);
		}

		// what's typed into, in the menu's lettering, with nothing round it
		bool Field(const char* a_id, const char* a_hint, char* a_buffer, std::size_t a_size, float a_x, float a_y, float a_width, ImU32 a_colour, ImU32 a_faint)
		{
			constexpr float kSize = 24.0f;
			PushFont(FontFor(kSize * g_k));
			SetWindowFontScale(1.0f);
			const float now = GetFontSize();
			SetWindowFontScale(now > 0.0f ? kSize * g_k / now : 1.0f);
			PushStyleColor(ImGuiCol_Text, a_colour);
			PushStyleColor(ImGuiCol_TextDisabled, a_faint);
			for (const auto c : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_Border }) {
				PushStyleColor(c, IM_COL32(0, 0, 0, 0));
			}
			PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ 0.0f, 6.0f * g_k });
			PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
			SetCursorScreenPos({ a_x, a_y - (kSize * 0.5f + 6.0f) * g_k });
			SetNextItemWidth(a_width);
			const bool changed = InputTextWithHint(a_id, a_hint, a_buffer, a_size);
			PopStyleVar(2);
			PopStyleColor(6);
			SetWindowFontScale(1.0f);
			PopFont();
			return changed;
		}

		void SetName(const std::string& a_name)
		{
			// (cut between letters, never inside one)
			auto n = std::min(a_name.size(), sizeof(g_name) - 1);
			while (n < a_name.size() && n > 0 && (static_cast<unsigned char>(a_name[n]) & 0xC0) == 0x80) {
				--n;
			}
			std::memcpy(g_name, a_name.data(), n);
			g_name[n] = '\0';
		}

		// the line round the painting itself, where it stands in the world
		void Outline(const ImVec2& a_at, const ImVec2& a_screen)
		{
			std::optional<std::array<RE::NiPoint3, 4>> corners;
			{
				std::scoped_lock lock(g_lock);
				corners = g_corners;
			}
			const auto* camera = corners ? RE::Main::WorldRootCamera() : nullptr;
			if (!camera) {
				return;
			}
			std::array<ImVec2, 4> on{};
			for (std::size_t i = 0; i < 4; ++i) {
				float x = 0.0f, y = 0.0f, z = 0.0f;
				if (!camera->WorldPtToScreenPt3((*corners)[i], x, y, z, 1e-5f) || !(std::abs(x) < 6.0f) || !(std::abs(y) < 6.0f)) {
					return;  // (behind you, or as good as)
				}
				on[i] = { a_at.x + x * a_screen.x, a_at.y + (1.0f - y) * a_screen.y };
			}
			for (std::size_t i = 0; i < 4; ++i) {
				Pen::AddLine(g_pen, on[i], on[(i + 1) % 4], Black(150), 6.0f * g_k);
			}
			for (std::size_t i = 0; i < 4; ++i) {
				Pen::AddLine(g_pen, on[i], on[(i + 1) % 4], g_main, 2.5f * g_k);
			}
		}

		struct Choices
		{
			std::vector<std::string>           folders;
			std::array<int, 4>                 counts{};  // what's in the folder that's open, by shape
			std::vector<const files::Picture*> shown;
		};

		Choices Choose(const std::vector<files::Picture>& a_all, look::Shape a_fits)
		{
			Choices out;
			for (const auto& p : a_all) {
				if (std::ranges::find(out.folders, p.folder) == out.folders.end()) {
					out.folders.push_back(p.folder);
				}
			}
			if (g_folder != "\1" && std::ranges::find(out.folders, g_folder) == out.folders.end()) {
				g_folder = "\1";
			}
			for (const auto& p : a_all) {
				if (g_folder == "\1" || p.folder == g_folder) {
					++out.counts[static_cast<std::size_t>(p.shape)];
				}
			}
			if (g_shape != look::Shape::kAny && out.counts[static_cast<std::size_t>(g_shape)] == 0) {
				g_shape = look::Shape::kAny;
			}
			const auto find = LowerW(Widen(g_search));
			for (const auto& p : a_all) {
				if ((g_folder == "\1" || p.folder == g_folder) && (g_shape == look::Shape::kAny || p.shape == g_shape) &&
					(find.empty() || LowerW(p.path).find(find) != std::wstring::npos)) {
					out.shown.push_back(&p);
				}
			}
			if (g_shape == look::Shape::kAny) {
				std::ranges::stable_sort(out.shown, {}, [a_fits](const files::Picture* a_p) {
					return a_p->shape == look::Shape::kAny ? 9 : a_p->shape == a_fits ? 0 : static_cast<int>(a_p->shape);
				});
			}
			return out;
		}

		struct Tab
		{
			std::string text;
			bool        on;
		};

		// a row of words to choose from, the chosen one filled in; with no room for them all, the chosen one's kept in the middle.
		// The one that's been clicked, or -1
		int Tabs(const char* a_id, const std::vector<Tab>& a_tabs, float a_x0, float a_x1, float a_y, float a_size, float a_height)
		{
			const float        pad = 18.0f * g_k, gap = 4.0f * g_k;
			std::vector<float> at(a_tabs.size() + 1, 0.0f);
			std::size_t        on = 0;
			for (std::size_t i = 0; i < a_tabs.size(); ++i) {
				at[i + 1] = at[i] + Width(a_tabs[i].text, a_size) + pad * 2 + gap;
				on = a_tabs[i].on ? i : on;
			}
			const float all = at.back() - gap, room = a_x1 - a_x0;
			const float start = all <= room ? a_x0 + (room - all) * 0.5f :
			                                  a_x0 - std::clamp((at[on] + at[on + 1]) * 0.5f - room * 0.5f, 0.0f, all - room);
			int         clicked = -1;
			Pen::PushClipRect(g_pen, { a_x0, a_y - a_height * g_k }, { a_x1, a_y + a_height * g_k }, true);
			PushID(a_id);
			for (std::size_t i = 0; i < a_tabs.size(); ++i) {
				const float x0 = start + at[i], x1 = start + at[i + 1] - gap;
				if (x1 < a_x0 || x0 > a_x1) {
					continue;
				}
				const float y0 = a_y - a_height * 0.5f * g_k, y1 = a_y + a_height * 0.5f * g_k;
				bool        hot = false;
				PushID(static_cast<int>(i));
				if (Hit("##tab", std::max(x0, a_x0), y0, std::min(x1, a_x1), y1, &hot)) {
					clicked = static_cast<int>(i);
				}
				PopID();
				if (a_tabs[i].on) {
					Box(x0, y0, x1, y1, g_main);
				}
				Write(a_tabs[i].text, a_size, (x0 + x1) * 0.5f, a_y, a_tabs[i].on ? g_ink : hot ? g_main : g_soft, 0);
			}
			PopID();
			Pen::PopClipRect(g_pen);
			return clicked;
		}

		// one line of the panel: what it is, what it's set to, and the arrows either side. -1 or 1 where one's been clicked
		int Row(const char* a_id, const char* a_label, const std::string& a_value, float a_x0, float a_x1, float& a_y, bool a_can, const char* a_tip, float a_bar = -1.0f)
		{
			const float h = 54.0f * g_k, mid = a_y + h * 0.5f;
			const bool  hot = IsMouseHoveringRect({ a_x0, a_y }, { a_x1, a_y + h }, false);
			const bool  lit = hot && a_can;
			if (lit) {
				Box(a_x0, a_y, a_x1, a_y + h, g_main);
			}
			const ImU32 colour = lit ? g_ink : a_can ? g_main : g_dim;
			Write(Upper(T(a_label)), 24.0f, a_x0 + 18.0f * g_k, mid, colour);
			const float left = a_x0 + 128.0f * g_k, right = a_x1 - 8.0f * g_k, arrow = 44.0f * g_k;
			int         by = 0;
			PushID(a_id);
			PushButtonRepeat(true);
			if (Hit("##less", left, a_y, left + arrow, a_y + h) && a_can) {
				by = -1;
			}
			if (Hit("##more", right - arrow, a_y, right, a_y + h) && a_can) {
				by = 1;
			}
			PopButtonRepeat();
			PopID();
			if (a_can) {
				Arrow(left + arrow * 0.5f, mid, -1, 0, colour);
				Arrow(right - arrow * 0.5f, mid, 1, 0, colour);
			}
			const float x = (left + right) * 0.5f, room = right - left - arrow * 2;
			Write(Fit(a_value, 24.0f, room), 24.0f, x, a_bar >= 0.0f ? mid - 6.0f * g_k : mid, colour, 0);
			if (a_bar >= 0.0f) {
				const float y = mid + 13.0f * g_k, x0 = x - room * 0.5f + 8.0f * g_k, x1 = x + room * 0.5f - 8.0f * g_k;
				Box(x0, y, x1, y + 5.0f * g_k, lit ? Black(90) : g_dim);
				Box(x0, y, x0 + (x1 - x0) * std::clamp(a_bar, 0.0f, 1.0f), y + 5.0f * g_k, colour);
			}
			if (hot && a_tip) {
				g_tip = T(a_tip);
			}
			a_y += h;
			return by;
		}

		// the pictures, side by side: the one clicked, or null
		const files::Picture* Strip(const std::vector<const files::Picture*>& a_shown, int a_now, float a_x0, float a_x1, float a_y, float a_height, bool& a_over,
			const files::Picture*& a_hot)
		{
			const float        gap = 26.0f * g_k, pad = 13.0f * g_k, view = a_x1 - a_x0;
			std::vector<float> at(a_shown.size() + 1, 0.0f);
			for (std::size_t i = 0; i < a_shown.size(); ++i) {
				const float aspect = a_shown[i]->aspect > 0.0f ? a_shown[i]->aspect : 1.0f;
				at[i + 1] = at[i] + a_height * std::clamp(aspect, 0.55f, 2.0f) + gap;
			}
			const float all = at.back() - gap, most = std::max(0.0f, all - view);
			a_over = IsMouseHoveringRect({ a_x0 - 60.0f * g_k, a_y - pad }, { a_x1 + 60.0f * g_k, a_y + a_height + pad }, false);
			auto* io = GetIO();
			if (a_over && io && std::abs(io->MouseWheel) > 0.01f && std::abs(io->MouseWheel) < 50.0f) {
				g_scrollTo -= io->MouseWheel * 330.0f * g_k;
			}
			if (std::exchange(g_centre, false) && a_now >= 0) {
				const auto i = static_cast<std::size_t>(a_now);
				g_scrollTo = (at[i] + at[i + 1] - gap) * 0.5f - view * 0.5f;
			}
			g_scrollTo = std::clamp(g_scrollTo, 0.0f, most);
			const float step = io ? std::clamp(io->DeltaTime, 0.0f, 0.1f) : 0.016f;
			g_scroll += (g_scrollTo - g_scroll) * std::min(1.0f, step * 14.0f);
			g_scroll = std::clamp(g_scroll, 0.0f, most);

			const float           start = all <= view ? a_x0 + (view - all) * 0.5f : a_x0 - g_scroll;
			const files::Picture* clicked = nullptr;
			Pen::PushClipRect(g_pen, { a_x0 - pad, a_y - pad }, { a_x1 + pad, a_y + a_height + pad }, true);
			for (std::size_t i = 0; i < a_shown.size(); ++i) {
				const float x0 = start + at[i], x1 = start + at[i + 1] - gap, y1 = a_y + a_height;
				if (x1 < a_x0 || x0 > a_x1) {
					continue;  // (a thousand pictures cost nothing)
				}
				const auto& picture = *a_shown[i];
				bool        hot = false;
				PushID(static_cast<int>(i));
				if (Hit("##picture", std::max(x0, a_x0), a_y, std::min(x1, a_x1), y1, &hot)) {
					clicked = &picture;
				}
				PopID();
				a_hot = hot ? &picture : a_hot;
				Box(x0, a_y, x1, y1, g_ink);
				const auto thumb = Gallery::Get().Thumbnail(picture.path);
				if (thumb.view && thumb.w > 0 && thumb.h > 0) {
					// filling its place: what's over is cut off
					const float is = static_cast<float>(thumb.w) / thumb.h, wants = (x1 - x0) / a_height;
					const float u = is > wants ? (1.0f - wants / is) * 0.5f : 0.0f, v = is > wants ? 0.0f : (1.0f - is / wants) * 0.5f;
					Pen::AddImage(g_pen, thumb.view, { x0, a_y }, { x1, y1 }, { u, v }, { 1.0f - u, 1.0f - v }, IM_COL32_WHITE);
				} else if (thumb.failed) {
					Write(Fit(T("window.unreadable"), 17.0f, x1 - x0 - 8.0f * g_k), 17.0f, (x0 + x1) * 0.5f, (a_y + y1) * 0.5f, g_soft, 0);
				}
				Pen::AddRect(g_pen, { x0, a_y }, { x1, y1 }, hot ? g_main : g_dim, 0.0f, 0, 2.0f * g_k);
				if (static_cast<int>(i) == a_now) {
					// build mode's brackets round the one that's hung
					const float o = 11.0f * g_k, l = 26.0f * g_k, t = 5.0f * g_k;
					for (const bool right : { false, true }) {
						for (const bool low : { false, true }) {
							const float x = right ? x1 + o : x0 - o, y = low ? y1 + o : a_y - o;
							const float dx = right ? -1.0f : 1.0f, dy = low ? -1.0f : 1.0f;
							Box(std::min(x, x + dx * l), std::min(y, y + dy * t), std::max(x, x + dx * l), std::max(y, y + dy * t), g_main);
							Box(std::min(x, x + dx * t), std::min(y, y + dy * l), std::max(x, x + dx * t), std::max(y, y + dy * l), g_main);
						}
					}
				}
			}
			Pen::PopClipRect(g_pen);
			// more of them that way
			for (const int way : { -1, 1 }) {
				if (way < 0 ? g_scrollTo > 1.0f : g_scrollTo < most - 1.0f) {
					const float x = way < 0 ? a_x0 - 34.0f * g_k : a_x1 + 34.0f * g_k, w = 24.0f * g_k;
					bool        hot = false;
					if (Hit(way < 0 ? "##before" : "##after", x - w, a_y, x + w, a_y + a_height, &hot)) {
						g_scrollTo += way * view * 0.8f;
					}
					Arrow(x, a_y + a_height * 0.5f, way, 0, hot ? g_main : g_soft);
				}
			}
			return clicked;
		}
	}

	void Track(RE::TESObjectREFR* a_painting)
	{
		auto             corners = a_painting ? canvas::Corners(a_painting) : std::nullopt;
		std::scoped_lock lock(g_lock);
		g_corners = corners;
	}

	Result Draw(const Scene& a_scene)
	{
		const auto* viewport = GetMainViewport();
		const auto  at = viewport->Pos, screen = viewport->Size;
		const auto  target = a_scene.target;
		bool        open = true, typing = false;
		g_k = std::max(std::min(screen.y / 1080.0f, screen.x / 1600.0f), 0.5f);
		const float k = g_k;

		SetNextWindowPos(at, ImGuiCond_Always, { 0.0f, 0.0f });
		SetNextWindowSize(screen, ImGuiCond_Always);
		PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0f, 0.0f });
		PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		const bool drawn = Begin("###PictureThisHud", nullptr,
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse |
				ImGuiWindowFlags_NoNav);
		PopStyleVar(2);
		if (!drawn) {
			End();
			return { true, false };
		}
		g_pen = GetWindowDrawList();
		Colours();
		g_tip.clear();

		auto&      gallery = Gallery::Get();
		const auto now = gallery.On(target);
		const auto all = gallery.Pictures();
		const bool hung = now && !now->picture.empty();
		if (a_scene.fresh) {
			g_search[0] = '\0';
			g_shape = a_scene.fits;
			g_up.clear();
			g_typed = g_find = false;
			g_centre = true;
			SetName(now ? now->name : std::string());
		}
		static const std::vector<files::Picture> kNone;
		const auto& pictures = all ? *all : kNone;
		const auto  choices = Choose(pictures, a_scene.fits);
		const auto& shown = choices.shown;
		const auto  it = hung ? std::ranges::find(shown, now->picture, [](const files::Picture* a_p) -> const std::wstring& { return a_p->path; }) : shown.end();
		const int   current = it != shown.end() ? static_cast<int>(it - shown.begin()) : -1;
		const auto  hang = [&](const files::Picture& a_picture) {
			OnGame([target, path = a_picture.path]() { Gallery::Get().Hang(target, path); });
		};

		Outline(at, screen);

		// ------------------------------------------------ the title, and what's on it
		const float x0 = at.x + 48.0f * k, x1 = at.x + screen.x - 48.0f * k, y0 = at.y + 40.0f * k, y1 = at.y + screen.y;
		const auto  title = Upper(T("window.title"));
		const auto  onIt = Fit(hung ? Narrow(std::filesystem::path(now->picture).filename().wstring())  : T("hud.nothing"), 21.0f, 420.0f * k);
		const float plate = std::max(Width(title, 42.0f), Width(onIt, 21.0f)) + 40.0f * k;
		Box(x0, y0, x0 + plate, y0 + 92.0f * k, g_plate);
		Box(x0, y0, x0 + plate, y0 + 3.0f * k, g_main);
		Write(title, 42.0f, x0 + 20.0f * k, y0 + 34.0f * k, g_main);
		Write(onIt, 21.0f, x0 + 20.0f * k, y0 + 70.0f * k, g_soft);

		// ------------------------------------------------ the panel: how it's hung
		{
			const float left = x1 - 448.0f * k, h = 54.0f * k;
			float       y = y0 + 8.0f * k;
			Box(left, y0, x1, y0 + h * 7 + 16.0f * k, g_plate);
			Box(left, y0, x1, y0 + 3.0f * k, g_main);
			Box(left, y0 + h * 7 + 13.0f * k, x1, y0 + h * 7 + 16.0f * k, g_main);

			// its name
			const auto call = [target]() { OnGame([target, name = std::string(g_name)]() { Gallery::Get().SetName(target, name); }); };
			const bool over = IsMouseHoveringRect({ left, y }, { x1, y + h }, false);
			if (over) {
				Box(left, y, x1, y + h, g_main);
			}
			const ImU32 ink = over ? g_ink : g_main;
			Write(Upper(T("picture.name")), 24.0f, left + 18.0f * k, y + h * 0.5f, ink);
			const float button = hung ? 52.0f * k : 8.0f * k;
			Field("##name", T("picture.name.hint"), g_name, sizeof(g_name), left + 140.0f * k, y + h * 0.5f, x1 - button - left - 148.0f * k, ink, over ? Black(150) : g_dim);
			typing |= IsItemActive();
			if (IsItemDeactivatedAfterEdit()) {
				call();
			}
			if (IsItemHovered()) {
				g_tip = T("picture.name.tip");
			}
			if (hung) {
				bool hot = false;
				if (Hit("##same", x1 - button, y, x1, y + h, &hot)) {
					SetName(Narrow(std::filesystem::path(now->picture).stem().wstring()));
					call();
				}
				// (a little picture)
				const float cx = x1 - button * 0.5f, cy = y + h * 0.5f, w = 12.0f * k, t = 9.0f * k;
				Pen::AddRect(g_pen, { cx - w, cy - t }, { cx + w, cy + t }, ink, 0.0f, 0, 2.5f * k);
				Pen::AddTriangleFilled(g_pen, { cx - w * 0.7f, cy + t * 0.6f }, { cx, cy - t * 0.4f }, { cx + w * 0.7f, cy + t * 0.6f }, ink);
				if (hot) {
					g_tip = T("picture.name.same");
				}
			}
			y += h;

			const int count = static_cast<int>(frames::kCount), finish = now ? now->frame : 0;
			if (const int by = Row("frame", "picture.frame", Upper(T(frames::kFinishes[static_cast<std::size_t>(finish)].label)), left, x1, y, a_scene.framed,
					a_scene.framed ? nullptr : "picture.frame.none")) {
				OnGame([target, next = (finish + by + count) % count]() { Gallery::Get().SetFrame(target, next); });
			}
			const bool white = now && now->cloth != Cloth::kBuilt ? now->cloth == Cloth::kWhite : a_scene.clean;
			if (Row("canvas", "picture.canvas", Upper(T(white ? "picture.canvas.clean" : "picture.canvas.dirty")), left, x1, y, true, "picture.canvas.tip")) {
				OnGame([target, white]() { Gallery::Get().SetCanvas(target, !white); });
			}
			static constexpr std::array<const char*, 3> kFits{ "picture.fit.fill", "picture.fit.whole", "picture.fit.stretch" };
			static constexpr std::array<const char*, 3> kTips{ "picture.fit.fill.tip", "picture.fit.whole.tip", "picture.fit.stretch.tip" };
			const auto fit = static_cast<std::size_t>(hung ? now->fit : bake::Fit::kFill);
			if (const int by = Row("fit", "picture.fit", Upper(T(kFits[fit])), left, x1, y, hung, kTips[fit])) {
				OnGame([target, next = static_cast<bake::Fit>((static_cast<int>(fit) + by + 3) % 3)]() { Gallery::Get().Change(target, next, 0); });
			}
			const int zoom = hung ? now->nudge.zoom : 100;
			if (const int by = Row("zoom", "picture.zoom", std::format("{}%", zoom), left, x1, y, hung, "picture.zoom.tip", static_cast<float>(zoom - 100) / (bake::kMostZoom - 100))) {
				OnGame([target, next = zoom + by * 10]() { Gallery::Get().Zoom(target, next); });
			}
			const int size = a_scene.size;
			if (const int by = Row("size", "picture.size", size ? std::format("{}%", size) : "-", left, x1, y, size > 0, "picture.size.tip",
					size ? static_cast<float>(size - forms::kSmallest) / (forms::kBiggest - forms::kSmallest) : 0.0f)) {
				const int next = std::clamp(size + by * forms::kSizeStep, forms::kSmallest, forms::kBiggest);
				a_scene.size = next;
				OnGame([target, next]() { sizes::Change(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target), next); });
			}

			// moving it about: the arrows here or on the keyboard. Is there anything to move, this way and that? (not known: there may be)
			float across = 2.0f, down = 2.0f;
			if (hung && a_scene.aspect > 0.0f) {
				const auto mine = std::ranges::find(pictures, now->picture, &files::Picture::path);
				if (mine != pictures.end() && mine->aspect > 0.0f) {
					bake::Cover(now->turn & 1 ? 1.0f / mine->aspect : mine->aspect, a_scene.aspect, now->fit, now->nudge.zoom, across, down);
				}
			}
			struct Way
			{
				const char* id;
				ImGuiKey    key;
				int         right, down;
			};
			static constexpr std::array<Way, 4> kWays{ {
				{ "##left", ImGuiKey_LeftArrow, -1, 0 },
				{ "##right", ImGuiKey_RightArrow, 1, 0 },
				{ "##up", ImGuiKey_UpArrow, 0, -1 },
				{ "##down", ImGuiKey_DownArrow, 0, 1 },
			} };
			const bool hot = hung && IsMouseHoveringRect({ left, y }, { x1, y + h }, false);
			if (hot) {
				Box(left, y, x1, y + h, g_main);
			}
			const ImU32 colour = hot ? g_ink : hung ? g_main : g_dim;
			Write(Upper(T("hud.move")), 24.0f, left + 18.0f * k, y + h * 0.5f, colour);
			float x = left + 128.0f * k;
			PushButtonRepeat(true);
			for (const auto& way : kWays) {
				const bool can = hung && std::abs((way.right ? across : down) - 1.0f) > 0.004f;
				bool       on = false;
				const bool clicked = Hit(way.id, x, y, x + 44.0f * k, y + h, &on);
				Arrow(x + 22.0f * k, y + h * 0.5f, way.right, way.down, can ? colour : hot ? Black(90) : g_dim);
				if (on && hung) {
					g_tip = T(can ? "picture.position.tip" : "picture.position.fits");
				}
				if ((Pressed(way.key, true) || clicked) && can) {
					constexpr int kStep = 5;
					OnGame([target, r = way.right * kStep, d = way.down * kStep]() { Gallery::Get().Push(target, r, d); });
				}
				x += 44.0f * k;
			}
			PopButtonRepeat();
			if (Hit("##centre", x, y, x1, y + h) && hung) {
				OnGame([target]() { Gallery::Get().Centre(target); });
			}
			Write(Fit(Upper(T("picture.centre")), 24.0f, x1 - x - 12.0f * k), 24.0f, (x + x1) * 0.5f, y + h * 0.5f, colour, 0);
		}

		// ------------------------------------------------ the pictures, along the bottom
		const float shade = y1 - 480.0f * k, solid = y1 - 366.0f * k;
		Pen::AddRectFilledMultiColor(g_pen, { at.x, shade }, { at.x + screen.x, solid }, Black(0), Black(0), Black(216), Black(216));
		Pen::AddRectFilledMultiColor(g_pen, { at.x, solid }, { at.x + screen.x, y1 }, Black(216), Black(216), Black(246), Black(246));
		const float folderY = y1 - 344.0f * k, stripY = y1 - 300.0f * k, stripH = 140.0f * k, shapeY = y1 - 120.0f * k, keysY = y1 - 48.0f * k;
		{
			std::vector<Tab> tabs{ { Upper(T("window.all")), g_folder == "\1" } };
			const bool       some = choices.folders.size() > 1 || (choices.folders.size() == 1 && !choices.folders[0].empty());
			if (some) {
				for (const auto& f : choices.folders) {
					tabs.push_back({ Upper(f.empty() ? std::string(T("window.top")) : f), g_folder == f });
				}
			}
			if (const int i = Tabs("folders", tabs, x0, x1, folderY, 24.0f, 44.0f); i >= 0) {
				g_folder = i == 0 ? std::string("\1") : choices.folders[static_cast<std::size_t>(i - 1)];
				g_shape = a_scene.fits;  // what fits in there (none: all of it, see Choose)
				g_centre = true;
				g_scrollTo = 0.0f;
			}
			Box(x0, folderY + 22.0f * k, x1, folderY + 24.0f * k, g_dim);
		}
		bool                  over = false;
		const files::Picture* hot = nullptr;
		if (shown.empty()) {
			const auto text = !all ? T("window.looking") : all->empty() ? T("window.empty") : T("window.nomatch");
			Write(Fit(text, 22.0f, x1 - x0), 22.0f, (x0 + x1) * 0.5f, stripY + stripH * 0.4f, g_main, 0);
			if (all && all->empty()) {
				Write(Fit(Narrow(files::ShownFolder().wstring()), 20.0f, x1 - x0), 20.0f, (x0 + x1) * 0.5f, stripY + stripH * 0.4f + 34.0f * k, g_soft, 0);
			}
		} else if (const auto* picked = Strip(shown, current, x0 + 40.0f * k, x1 - 40.0f * k, stripY, stripH, over, hot)) {
			hang(*picked);
		}
		if (hot) {
			g_tip = Narrow(hot->path).c_str();
		}
		{
			using look::Shape;
			static constexpr std::array<std::pair<Shape, const char*>, 3> kShapes{ {
				{ Shape::kSquare, "window.square" },
				{ Shape::kLandscape, "window.landscape" },
				{ Shape::kPortrait, "window.portrait" },
			} };
			std::vector<Tab>   tabs;
			std::vector<Shape> shapes;
			int                n = 0;
			for (const auto c : choices.counts) {
				n += c;
			}
			tabs.push_back({ std::format("{} ({})", Upper(T("hud.all")), n), g_shape == Shape::kAny });
			shapes.push_back(Shape::kAny);
			for (const auto& [shape, name] : kShapes) {
				if (const int c = choices.counts[static_cast<std::size_t>(shape)]) {
					tabs.push_back({ std::format("{} ({})", Upper(T(name)), c), g_shape == shape });
					shapes.push_back(shape);
				}
			}
			const float side = 400.0f * k;
			if (const int i = Tabs("shapes", tabs, x0 + side, x1 - side, shapeY, 22.0f, 40.0f); i >= 0) {
				g_shape = shapes[static_cast<std::size_t>(i)];
				g_centre = true;
				g_scrollTo = 0.0f;
			}

			// looking for one by name
			if (std::exchange(g_find, false)) {
				SetKeyboardFocusHere(0);
			}
			Field("##search", T("window.search"), g_search, sizeof(g_search), x0 + 8.0f * k, shapeY, side - 60.0f * k, g_main, g_soft);
			const bool searching = IsItemActive();
			typing |= searching;
			Box(x0, shapeY + 20.0f * k, x0 + side - 44.0f * k, shapeY + 22.0f * k, searching ? g_main : g_dim);

			bool       on = false;
			const auto refresh = Upper(T("window.refresh"));
			if (Hit("##refresh", x1 - Width(refresh, 22.0f) - 16.0f * k, shapeY - 20.0f * k, x1, shapeY + 20.0f * k, &on)) {
				gallery.Refresh();
				OnGame([]() { Gallery::Get().Retry(); });
			}
			Write(refresh, 22.0f, x1 - 8.0f * k, shapeY, on ? g_main : g_soft, 1);
		}

		// ------------------------------------------------ the keys, which can be clicked too
		const auto turn = [target]() { OnGame([target]() { Gallery::Get().Change(target, std::nullopt, 1); }); };
		const auto down = [target]() { OnGame([target]() { Gallery::Get().TakeDown(target); }); };
		const auto flip = [&](int a_by) {
			if (!shown.empty()) {
				const int n = static_cast<int>(shown.size());
				hang(*shown[static_cast<std::size_t>(current < 0 ? (a_by > 0 ? 0 : n - 1) : (current + a_by + n) % n)]);
				g_centre = true;
			}
		};
		if (Pressed(ImGuiKey_Q, true)) {
			flip(-1);
		}
		if (Pressed(ImGuiKey_E, true)) {
			flip(1);
		}
		if (Pressed(ImGuiKey_T, false) && hung) {
			turn();
		}
		if (Pressed(ImGuiKey_R, false) && hung) {
			down();
		}
		g_find |= Pressed(ImGuiKey_F, false);
		if (Pressed(ImGuiKey_Escape, false)) {
			open = false;
		}
		{
			struct Key
			{
				std::string key, what;
				int         does;  // 0: nothing to click
			};
			const std::array<Key, 9> keys{ {
				{ "Q", "", 1 },
				{ "E", Upper(T("hud.flip")), 2 },
				{ "R", Upper(T("hud.down")), 3 },
				{ "T", Upper(T("picture.turn")), 4 },
				{ "F", Upper(T("hud.find")), 5 },
				{ Upper(T("hud.arrows")), Upper(T("hud.move")), 0 },
				{ Upper(T("hud.wheel")), Upper(T("picture.zoom")), 0 },
				{ Upper(T("hud.shiftwheel")), Upper(T("picture.size")), 0 },
				{ Upper(T("hud.esc")), Upper(T("hud.exit")), 6 },
			} };
			const float gap = 30.0f * k, between = 10.0f * k, pad = 9.0f * k;
			float       size = 22.0f, w = 0.0f;
			const auto  measure = [&](const Key& a_key) {
				return std::max(Width(a_key.key, size) + pad * 2, 30.0f * k) + (a_key.what.empty() ? between : between + Width(a_key.what, size) + gap);
			};
			for (int pass = 0; pass < 2; ++pass) {
				w = -gap;
				for (const auto& key : keys) {
					w += measure(key);
				}
				if (w > x1 - x0) {
					size *= (x1 - x0) / w;  // (a language with long words)
				}
			}
			float x = (x0 + x1 - w) * 0.5f;
			for (const auto& key : keys) {
				const float step = measure(key), cap = std::max(Width(key.key, size) + pad * 2, 30.0f * k);
				bool        on = false;
				PushID(key.does);
				if (key.does && Hit("##key", x, keysY - 20.0f * k, x + step - (key.what.empty() ? 0.0f : gap * 0.5f), keysY + 20.0f * k, &on)) {
					switch (key.does) {
					case 1: flip(-1); break;
					case 2: flip(1); break;
					case 3: if (hung) { down(); } break;
					case 4: if (hung) { turn(); } break;
					case 5: g_find = true; break;
					default: open = false; break;
					}
				}
				PopID();
				if (on) {
					Box(x, keysY - 16.0f * k, x + cap, keysY + 16.0f * k, g_main);
				} else {
					Pen::AddRect(g_pen, { x, keysY - 16.0f * k }, { x + cap, keysY + 16.0f * k }, g_main, 3.0f * k, 0, 2.0f * k);
				}
				Write(key.key, size, x + cap * 0.5f, keysY, on ? g_ink : g_main, 0);
				Write(key.what, size, x + cap + between, keysY, g_main);
				x += step;
			}
		}

		// ------------------------------------------------ the wheel, anywhere else: zoom, or with Shift the whole thing's size
		const auto* io = GetIO();
		const bool  bottom = IsMouseHoveringRect({ at.x, solid }, { at.x + screen.x, y1 }, false);
		if (io && !over && !bottom && std::abs(io->MouseWheel) > 0.01f && std::abs(io->MouseWheel) < 50.0f) {
			const int by = io->MouseWheel > 0.0f ? 1 : -1;
			if ((::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) {
				if (const int size = a_scene.size; size > 0) {
					const int next = std::clamp(size + by * forms::kSizeStep, forms::kSmallest, forms::kBiggest);
					a_scene.size = next;
					OnGame([target, next]() { sizes::Change(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target), next); });
				}
			} else if (hung) {
				OnGame([target, next = now->nudge.zoom + by * 10]() { Gallery::Get().Zoom(target, next); });
			}
		}

		if (!open && std::string_view(g_name) != (now ? std::string_view(now->name) : std::string_view())) {
			OnGame([target, name = std::string(g_name)]() { Gallery::Get().SetName(target, name); });  // (closed with the name still being typed)
		}
		ShowTip(at, screen);
		g_typed = typing;
		SetCursorScreenPos(at);
		Dummy({ 1.0f, 1.0f });
		End();
		return { open, typing };
	}
}
