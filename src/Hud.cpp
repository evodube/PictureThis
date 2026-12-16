#include "Hud.h"

#include "F4SEMenuFramework.h"
#include "Canvas.h"
#include "Forms.h"
#include "Frames.h"
#include "Gallery.h"
#include "Lang.h"
#include "Pad.h"
#include "Settings.h"
#include "Sizes.h"
#include "Tasks.h"
#include "Text.h"
#include "Stroll.h"
#include "View.h"

namespace pt::Hud
{
	namespace
	{
		using namespace ImGuiMCP;
		namespace Pen = ImGuiMCP::ImDrawListManager;

		// ---- the painting's corners in the world
		std::mutex                                  g_lock;
		std::optional<std::array<RE::NiPoint3, 8>> g_corners;

		// ---- the menu's own (render thread)
		char               g_search[128]{};
		char               g_name[96]{};
		std::string        g_folder{ "\1" };  // "\1" = all
		look::Shape        g_shape{ look::Shape::kAny };
		float              g_scroll = 0.0f, g_scrollTo = 0.0f;
		bool               g_auto = false;     // just opened: the pictures that fit, once they've been found
		bool               g_options = false;  // the menu's own sizes are being set
		bool               g_centre = false;   // bring the one that's hung into the middle
		bool               g_typed = false;    // something had the keyboard the last time round
		bool               g_find = false;     // the search gets the keyboard
		std::set<ImGuiKey> g_up;               // keys let go of since it opened: the one that opened it isn't meant for it

		// ---- this frame's
		ImDrawList* g_pen = nullptr;
		bool        g_looking = false;  // the right button's held: the mouse turns the view
		bool        g_padOn = false;  // the controller's what was used last
		float       g_k = 1.0f;  // pixels to a unit of the layout, which is 1080 high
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

		// the cursor as the game's menus have it: an arrow in the HUD's colour. Not while it's the controller that's used.
		// (The game's own is drawn with its menus, which are all under this one.)
		void Cursor()
		{
			SetMouseCursor(ImGuiMouseCursor_None);
			ImVec2 at{};
			GetMousePos(&at);
			if (g_padOn || g_looking || at.x < -10000.0f) {
				return;
			}
			const float s = 26.0f * g_k;
			const auto  point = [&](float a_x, float a_y) { return ImVec2{ at.x + a_x * s, at.y + a_y * s }; };
			const ImVec2 tip = point(0.0f, 0.0f), low = point(0.28f, 1.0f), notch = point(0.45f, 0.45f), side = point(1.0f, 0.28f);
			Pen::AddTriangleFilled(g_pen, tip, notch, low, g_main);
			Pen::AddTriangleFilled(g_pen, tip, side, notch, g_main);
			const std::array<ImVec2, 4> edge{ tip, side, notch, low };
			Pen::AddPolyline(g_pen, edge.data(), 4, Black(255), ImDrawFlags_Closed, 2.0f * g_k);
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

		// ---- the controller
		enum Button : std::size_t
		{
			kLeft, kRight, kUp, kDown, kA, kB, kX, kY, kLB, kRB, kLT, kRT, kStart, kR3, kButtons
		};
		std::array<bool, kButtons>          g_push{};   // this frame: pressed, or held long enough to count again
		std::array<bool, kButtons>          g_ready{};  // let go of since the menu opened
		std::array<std::uint64_t, kButtons> g_again{};  // held: when it counts next
		float                               g_rx = 0.0f, g_ry = 0.0f;
		int                                 g_row = -1;       // the line of the panel it's on; -1: the pictures
		int                                 g_line = 0;       // the one being drawn

		void ReadPad(bool a_fresh)
		{
			const auto pad = pad::Read();
			const auto key = [](ImGuiKey a_key) { return IsKeyDown(a_key); };  // (the framework's own reading of it, where it passes that on)
			const auto has = [&](int a_mask) { return (pad.buttons & a_mask) != 0; };
			const std::array<bool, kButtons> down{
				has(0x0004) || pad.lx < -0.5f || key(ImGuiKey_GamepadDpadLeft) || key(ImGuiKey_GamepadLStickLeft),
				has(0x0008) || pad.lx > 0.5f || key(ImGuiKey_GamepadDpadRight) || key(ImGuiKey_GamepadLStickRight),
				has(0x0001) || pad.ly > 0.6f || key(ImGuiKey_GamepadDpadUp) || key(ImGuiKey_GamepadLStickUp),
				has(0x0002) || pad.ly < -0.6f || key(ImGuiKey_GamepadDpadDown) || key(ImGuiKey_GamepadLStickDown),
				has(0x1000) || key(ImGuiKey_GamepadFaceDown),
				has(0x2000) || key(ImGuiKey_GamepadFaceRight),
				has(0x4000) || key(ImGuiKey_GamepadFaceLeft),
				has(0x8000) || key(ImGuiKey_GamepadFaceUp),
				has(0x0100) || key(ImGuiKey_GamepadL1),
				has(0x0200) || key(ImGuiKey_GamepadR1),
				pad.lt > 0.4f || key(ImGuiKey_GamepadL2),
				pad.rt > 0.4f || key(ImGuiKey_GamepadR2),
				has(0x0010) || key(ImGuiKey_GamepadStart),
				has(0x0080) || key(ImGuiKey_GamepadR3),
			};
			if (a_fresh) {
				g_ready.fill(false);
			}
			const auto now = ::GetTickCount64();
			g_push.fill(false);
			bool any = false;
			for (std::size_t i = 0; i < kButtons; ++i) {
				if (!down[i]) {
					g_ready[i] = true;
					g_again[i] = 0;
					continue;
				}
				if (!g_ready[i]) {
					continue;  // (the one that opened it)
				}
				any = true;
				if (!g_again[i]) {
					g_push[i] = true;
					g_again[i] = now + 380;
				} else if (i <= kDown && now >= g_again[i]) {
					g_push[i] = true;
					g_again[i] = now + (g_row < 0 || i >= kUp ? 150 : 70);
				}
			}
			g_rx = pad.rx;
			g_ry = pad.ry;
			any |= g_rx != 0.0f || g_ry != 0.0f;

			static std::uint64_t used = 0;
			const auto*          io = GetIO();
			if (any) {
				used = now;
				g_padOn = true;
			} else if (io && now - used > 500 && (std::abs(io->MouseDelta.x) + std::abs(io->MouseDelta.y) > 3.0f || IsMouseClicked(0) || io->MouseWheel != 0.0f ||
													  IsKeyDown(ImGuiKey_LeftArrow) || IsKeyDown(ImGuiKey_RightArrow))) {
				g_padOn = false;
			}
		}

		// the mouse is on it, unless it's the controller that's being used
		bool Over(float a_x0, float a_y0, float a_x1, float a_y1) { return !g_padOn && IsMouseHoveringRect({ a_x0, a_y0 }, { a_x1, a_y1 }, false); }

		// an arrow in its place, filled in while the mouse is on it
		void LitArrow(float a_x0, float a_y0, float a_x1, float a_y1, int a_right, int a_down, ImU32 a_colour)
		{
			const bool over = Over(a_x0, a_y0, a_x1, a_y1);
			if (over) {
				Box(a_x0, a_y0 + 5.0f * g_k, a_x1, a_y1 - 5.0f * g_k, g_main);
			}
			Arrow((a_x0 + a_x1) * 0.5f, (a_y0 + a_y1) * 0.5f, a_right, a_down, over ? g_ink : a_colour);
		}

		// the next line of the panel: is the controller on it?
		bool Picked() { return g_line++ == g_row && g_padOn; }

		// a sign on a button: < > for the arrows, and PlayStation's
		bool Sign(const std::string& a_key, float a_x, float a_y, ImU32 a_colour)
		{
			const float s = 8.0f * g_k, t = 2.5f * g_k;
			if (a_key == "<" || a_key == ">") {
				Arrow(a_x, a_y, a_key == "<" ? -1 : 1, 0, a_colour);
			} else if (a_key == "#cross") {
				Pen::AddLine(g_pen, { a_x - s, a_y - s }, { a_x + s, a_y + s }, a_colour, t);
				Pen::AddLine(g_pen, { a_x - s, a_y + s }, { a_x + s, a_y - s }, a_colour, t);
			} else if (a_key == "#circle") {
				Pen::AddRect(g_pen, { a_x - s, a_y - s }, { a_x + s, a_y + s }, a_colour, s, 0, t);
			} else if (a_key == "#square") {
				Pen::AddRect(g_pen, { a_x - s, a_y - s }, { a_x + s, a_y + s }, a_colour, 0.0f, 0, t);
			} else if (a_key == "#triangle") {
				const std::array<ImVec2, 3> points{ ImVec2{ a_x, a_y - s }, ImVec2{ a_x + s * 1.1f, a_y + s * 0.8f }, ImVec2{ a_x - s * 1.1f, a_y + s * 0.8f } };
				Pen::AddPolyline(g_pen, points.data(), 3, a_colour, ImDrawFlags_Closed, t);
			} else {
				return false;
			}
			return true;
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

		// the line round the painting itself, where it stands in the world: round all of it, its sides too, from wherever it's
		// looked at
		void Outline(const ImVec2& a_at, const ImVec2& a_screen)
		{
			std::optional<std::array<RE::NiPoint3, 8>> corners;
			{
				std::scoped_lock lock(g_lock);
				corners = g_corners;
			}
			const auto spots = corners ? view::Project(*corners) : std::nullopt;
			// While the view's moving fast it's never quite in step with the picture (frame generation shows the world in
			// between): it fades then, and is back as soon as you're still
			static std::optional<std::array<RE::NiPoint3, 8>> before;
			static view::Spot                                 last{};
			static float                                      shown = 0.0f;
			if (!spots) {
				before.reset();
				shown = 0.0f;
				return;
			}
			const bool  same = before && (*before)[0].x == (*corners)[0].x && (*before)[0].y == (*corners)[0].y && (*before)[0].z == (*corners)[0].z;
			const float moved = same ? std::hypot(((*spots)[0].x - last.x) * a_screen.x, ((*spots)[0].y - last.y) * a_screen.y) / g_k : 0.0f;
			const auto* io = GetIO();
			const float step = io ? std::clamp(io->DeltaTime, 0.0f, 0.1f) : 0.016f;
			const float want = std::clamp(1.0f - (moved - 1.0f) / 2.0f, 0.0f, 1.0f);
			shown = want < shown ? want : std::min(want, shown + step * 6.0f);
			before = corners;
			last = (*spots)[0];
			if (shown <= 0.01f) {
				return;
			}
			std::array<ImVec2, 8> on{};
			for (std::size_t i = 0; i < on.size(); ++i) {
				on[i] = { a_at.x + (*spots)[i].x * a_screen.x, a_at.y + (*spots)[i].y * a_screen.y };
			}
			// the outermost of them, one after the other
			std::ranges::sort(on, [](const ImVec2& a_a, const ImVec2& a_b) { return a_a.x != a_b.x ? a_a.x < a_b.x : a_a.y < a_b.y; });
			const auto turn = [](const ImVec2& a_o, const ImVec2& a_a, const ImVec2& a_b) {
				return (a_a.x - a_o.x) * (a_b.y - a_o.y) - (a_a.y - a_o.y) * (a_b.x - a_o.x);
			};
			std::vector<ImVec2> round;
			for (const bool back : { false, true }) {
				const auto first = round.size();
				for (std::size_t i = 0; i < on.size(); ++i) {
					const auto& p = on[back ? on.size() - 1 - i : i];
					while (round.size() >= first + 2 && turn(round[round.size() - 2], round.back(), p) <= 0.0f) {
						round.pop_back();
					}
					round.push_back(p);
				}
				round.pop_back();
			}
			const int n = static_cast<int>(round.size());
			Pen::AddPolyline(g_pen, round.data(), n, Black(static_cast<int>(150 * shown)), ImDrawFlags_Closed, 6.0f * g_k);
			Pen::AddPolyline(g_pen, round.data(), n, (g_main & 0x00FFFFFF) | (static_cast<ImU32>(255 * shown) << 24), ImDrawFlags_Closed, 2.5f * g_k);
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
			if (a_all.empty()) {
				return out;  // (not found yet: what's been chosen stays)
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

		// the tab that's that many along from the chosen one, round and round; a_clicked if it's none
		int Beside(const std::vector<Tab>& a_tabs, int a_clicked, int a_by)
		{
			const auto on = std::ranges::find(a_tabs, true, &Tab::on);
			const int  n = static_cast<int>(a_tabs.size());
			return a_by && on != a_tabs.end() && n > 1 ? (static_cast<int>(on - a_tabs.begin()) + a_by + n) % n : a_clicked;
		}

		// one line of the panel: what it is, what it's set to, and the arrows either side. -1 or 1 where one's been clicked
		int Row(const char* a_id, const char* a_label, const std::string& a_value, float a_x0, float a_x1, float& a_y, bool a_can, float a_bar = -1.0f, float a_words = 128.0f)
		{
			const float h = 54.0f * g_k, mid = a_y + h * 0.5f;
			const bool  lit = Picked();  // (the controller's; with the mouse, only the arrow it's on)
			if (lit) {
				Box(a_x0, a_y, a_x1, a_y + h, g_main);
			}
			const ImU32 colour = lit ? (a_can ? g_ink : Black(120)) : a_can ? g_main : g_dim;
			Write(Upper(T(a_label)), 24.0f, a_x0 + 18.0f * g_k, mid, colour);
			const float left = a_x0 + a_words * g_k, right = a_x1 - 8.0f * g_k, arrow = 44.0f * g_k;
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
			if (lit && a_can && (g_push[kLeft] || g_push[kRight] || g_push[kA])) {
				by = g_push[kLeft] ? -1 : 1;
			}
			if (a_can) {
				LitArrow(left, a_y, left + arrow, a_y + h, -1, 0, colour);
				LitArrow(right - arrow, a_y, right, a_y + h, 1, 0, colour);
			}
			const float x = (left + right) * 0.5f, room = right - left - arrow * 2;
			Write(Fit(a_value, 24.0f, room), 24.0f, x, a_bar >= 0.0f ? mid - 6.0f * g_k : mid, colour, 0);
			if (a_bar >= 0.0f) {
				const float y = mid + 13.0f * g_k, x0 = x - room * 0.5f + 8.0f * g_k, x1 = x + room * 0.5f - 8.0f * g_k;
				Box(x0, y, x1, y + 5.0f * g_k, lit ? Black(90) : g_dim);
				Box(x0, y, x0 + (x1 - x0) * std::clamp(a_bar, 0.0f, 1.0f), y + 5.0f * g_k, colour);
			}
			a_y += h;
			return by;
		}

		// the pictures, side by side: the one clicked, or null
		const files::Picture* Strip(const std::vector<const files::Picture*>& a_shown, int a_now, float a_x0, float a_x1, float a_y, float a_height, bool a_wheel,
			const files::Picture*& a_hot)
		{
			const float        gap = 26.0f * g_k, pad = 13.0f * g_k, view = a_x1 - a_x0;
			std::vector<float> at(a_shown.size() + 1, 0.0f);
			for (std::size_t i = 0; i < a_shown.size(); ++i) {
				const float aspect = a_shown[i]->aspect > 0.0f ? a_shown[i]->aspect : 1.0f;
				at[i + 1] = at[i] + a_height * std::clamp(aspect, 0.55f, 2.0f) + gap;
			}
			const auto* io = GetIO();
			// (where they come to rest: in the middle when they all fit. They can be moved a few pictures past that, and slide back)
			const float all = at.back() - gap, least = std::min(0.0f, (all - view) * 0.5f), most = all > view ? all - view : least, give = a_height * 1.6f;
			const float step = io ? std::clamp(io->DeltaTime, 0.0f, 0.1f) : 0.016f;
			static float rate = 0.0f;       // how fast they're springing, a second
			static bool  springs = false;   // they've been past the end: back with a bounce
			static float last = -1.0f;
			if (std::exchange(last, all) != all && all <= view) {
				g_scroll = g_scrollTo = least;
				springs = false;
			}
			// taken hold of and pulled along; let go of in mid-pull, it rolls on a bit
			static bool  held = false, pulled = false;
			static float from = 0.0f, was = 0.0f, speed = 0.0f;
			ImVec2       mouse{};
			GetMousePos(&mouse);
			bool let = false;
			if (IsMouseClicked(0) && Over(a_x0, a_y, a_x1, a_y + a_height)) {
				held = true;
				pulled = false;
				from = was = mouse.x;
				speed = 0.0f;
			}
			if (held) {
				if (!IsMouseDown(0)) {
					held = false;
					let = pulled;
					if (pulled) {
						g_scrollTo -= speed * 9.0f;
						springs = g_scrollTo < least || g_scrollTo > most;
						rate = std::clamp(-speed / std::max(step, 0.002f), -2600.0f * g_k, 2600.0f * g_k);
					}
				} else if (pulled || std::abs(mouse.x - from) > 6.0f * g_k) {
					pulled = true;
					// (harder to pull the further past the end they are)
					const float by = was - mouse.x, past = by < 0.0f ? least - g_scroll : g_scroll - most;
					g_scrollTo = g_scroll = g_scroll + by * std::clamp(1.0f - past / give, 0.0f, 1.0f);
					springs = false;
					speed = speed * 0.6f + (mouse.x - was) * 0.4f;
				}
				was = mouse.x;
			}
			if (a_wheel && io && std::abs(io->MouseWheel) > 0.01f && std::abs(io->MouseWheel) < 50.0f) {
				g_scrollTo -= io->MouseWheel * 330.0f * g_k;
				if (g_scrollTo < least - 1.0f || g_scrollTo > most + 1.0f) {
					// nothing more that way: a push against the end
					rate = (springs ? rate : 0.0f) + (g_scrollTo < least ? -2400.0f : 2400.0f) * g_k;
					springs = true;
				}
			}
			if (std::exchange(g_centre, false) && a_now >= 0 && all > view) {
				const auto i = static_cast<std::size_t>(a_now);
				g_scrollTo = (at[i] + at[i + 1] - gap) * 0.5f - view * 0.5f;
			}
			if (!(held && pulled)) {
				g_scrollTo = std::clamp(g_scrollTo, least, most);
				if (springs) {
					constexpr float kStiff = 20.0f, kDamp = 0.42f;  // (how quick, and how soon it's done bouncing)
					for (float left = step; left > 0.0f; left -= 0.004f) {
						const float dt = std::min(left, 0.004f);
						rate += (kStiff * kStiff * (g_scrollTo - g_scroll) - 2.0f * kDamp * kStiff * rate) * dt;
						g_scroll += rate * dt;
					}
					springs = std::abs(rate) > 4.0f || std::abs(g_scrollTo - g_scroll) > 0.5f;
				} else {
					g_scroll += (g_scrollTo - g_scroll) * std::min(1.0f, step * 14.0f);
				}
			}
			if (const float in = std::clamp(g_scroll, least - give, most + give); in != g_scroll) {
				g_scroll = in;
				rate = 0.0f;
			}

			pulled &= held;
			const float           start = a_x0 - g_scroll;
			const files::Picture* clicked = nullptr;
			Pen::PushClipRect(g_pen, { a_x0 - pad, a_y - pad }, { a_x1 + pad, a_y + a_height + pad }, true);
			for (std::size_t i = 0; i < a_shown.size(); ++i) {
				// (whole pixels: the pictures are made to fit them one for one)
				const float x0 = std::round(start + at[i]), x1 = x0 + std::round(at[i + 1] - gap - at[i]), y1 = a_y + a_height;
				if (x1 < a_x0 || x0 > a_x1) {
					continue;  // (a thousand pictures cost nothing)
				}
				const auto& picture = *a_shown[i];
				bool        hot = false;
				PushID(static_cast<int>(i));
				if (Hit("##picture", std::max(x0, a_x0), a_y, std::min(x1, a_x1), y1, &hot) && !let) {
					clicked = &picture;
				}
				hot &= !pulled && !g_padOn;
				PopID();
				a_hot = hot ? &picture : a_hot;
				Box(x0, a_y, x1, y1, g_ink);
				const float shape = picture.aspect > 0.0f ? picture.aspect : 2.0f;
				const float tall = std::max(a_height, (x1 - x0) / shape);
				const auto  thumb = Gallery::Get().Thumbnail(picture.path, static_cast<int>(std::ceil(tall * std::max(shape, 1.0f))));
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
				if (all > view && (way < 0 ? g_scrollTo > 1.0f : g_scrollTo < most - 1.0f)) {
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
		auto&       settings = Settings::Get();
		const float base = std::max(std::min(screen.y / 1080.0f, screen.x / 1600.0f), 0.5f);
		float       k = g_k = base * settings.topSize / 100.0f;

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
		ReadPad(a_scene.fresh);

		auto&      gallery = Gallery::Get();
		const auto now = gallery.On(target);
		const auto all = gallery.Pictures();
		const bool hung = now && !now->picture.empty();
		if (a_scene.fresh) {
			g_search[0] = '\0';
			g_auto = true;
			g_options = false;
			g_row = -1;
			g_up.clear();
			g_typed = g_find = false;
			g_centre = true;
			SetName(now ? now->name : std::string());
		}
		static const std::vector<files::Picture> kNone;
		const auto& pictures = all ? *all : kNone;
		if (g_auto && !pictures.empty()) {
			// the ones that fit this frame; in all of the folders, if the one that was open has none
			g_auto = false;
			g_shape = a_scene.fits;
			if (std::ranges::none_of(pictures, [&](const files::Picture& a_p) { return a_p.folder == g_folder && a_p.shape == g_shape; })) {
				g_folder = "\1";
			}
		}
		const auto  choices = Choose(pictures, a_scene.fits);
		const auto& shown = choices.shown;
		const auto  it = hung ? std::ranges::find(shown, now->picture, [](const files::Picture* a_p) -> const std::wstring& { return a_p->path; }) : shown.end();
		const int   current = it != shown.end() ? static_cast<int>(it - shown.begin()) : -1;
		const auto  hang = [&](const files::Picture& a_picture) {
			OnGame([target, path = a_picture.path]() { Gallery::Get().Hang(target, path); });
		};

		Outline(at, screen);

		// ------------------------------------------------ the controller: up and down the panel, the pictures below it
		const int lines = g_options ? 3 : 7;
		if (g_push[kDown]) {
			g_row = g_row + 1 >= lines ? (g_options ? 0 : -1) : g_row + 1;
		}
		if (g_push[kUp]) {
			g_row = g_row < 0 || (g_options && g_row == 0) ? lines - 1 : g_row - 1;
		}
		const auto options = [&](bool a_open) {
			if (g_options && !a_open) {
				settings.Save();
			}
			g_options = a_open;
			g_row = a_open ? 0 : -1;
		};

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
			g_line = g_options ? 1000 : 0;  // (the controller's in the other panel)
			Box(left, y0, x1, y0 + 3.0f * k, g_main);
			Box(left, y0 + h * 7 + 13.0f * k, x1, y0 + h * 7 + 16.0f * k, g_main);

			// its name
			const auto call = [target]() { OnGame([target, name = std::string(g_name)]() { Gallery::Get().SetName(target, name); }); };
			const bool mine = Picked();
			if (mine) {
				Box(left, y, x1, y + h, g_main);
			}
			const ImU32 ink = mine ? g_ink : g_main;
			Write(Upper(T("picture.name")), 24.0f, left + 18.0f * k, y + h * 0.5f, ink);
			const float button = hung ? 52.0f * k : 8.0f * k;
			// (as it's typed. Esc only stops the typing: the framework would put back what was there before)
			static std::array<char, sizeof(g_name)> typed{};
			std::memcpy(typed.data(), g_name, sizeof(g_name));
			bool changed = Field("##name", T("picture.name.hint"), g_name, sizeof(g_name), left + 140.0f * k, y + h * 0.5f, x1 - button - left - 148.0f * k, ink, mine ? Black(150) : g_dim);
			typing |= IsItemActive();
			if (changed && IsKeyPressed(ImGuiKey_Escape, false)) {
				std::memcpy(g_name, typed.data(), sizeof(g_name));
				changed = false;
			}
			if (changed || IsItemDeactivatedAfterEdit()) {
				call();
			}
			if (hung) {
				bool hot = false;
				if (Hit("##same", x1 - button, y, x1, y + h, &hot) || (mine && g_push[kA])) {
					SetName(Narrow(std::filesystem::path(now->picture).stem().wstring()));
					call();
				}
				hot &= !g_padOn;
				if (hot) {
					Box(x1 - button, y + 5.0f * k, x1, y + h - 5.0f * k, g_main);
				}
				const ImU32 sign = hot ? g_ink : ink;
				// (a little picture)
				const float cx = x1 - button * 0.5f, cy = y + h * 0.5f, w = 12.0f * k, t = 9.0f * k;
				Pen::AddRect(g_pen, { cx - w, cy - t }, { cx + w, cy + t }, sign, 0.0f, 0, 2.5f * k);
				Pen::AddTriangleFilled(g_pen, { cx - w * 0.7f, cy + t * 0.6f }, { cx, cy - t * 0.4f }, { cx + w * 0.7f, cy + t * 0.6f }, sign);
			}
			y += h;

			const int count = static_cast<int>(frames::kCount), finish = now ? now->frame : 0;
			if (const int by = Row("frame", "picture.frame", Upper(T(frames::kFinishes[static_cast<std::size_t>(finish)].label)), left, x1, y, a_scene.framed)) {
				OnGame([target, next = (finish + by + count) % count]() { Gallery::Get().SetFrame(target, next); });
			}
			const bool white = now && now->cloth != Cloth::kBuilt ? now->cloth == Cloth::kWhite : a_scene.clean;
			if (Row("canvas", "picture.canvas", Upper(T(white ? "picture.canvas.clean" : "picture.canvas.dirty")), left, x1, y, true)) {
				OnGame([target, white]() { Gallery::Get().SetCanvas(target, !white); });
			}
			static constexpr std::array<const char*, 3> kFits{ "picture.fit.fill", "picture.fit.whole", "picture.fit.stretch" };
			const auto fit = static_cast<std::size_t>(hung ? now->fit : bake::Fit::kFill);
			if (const int by = Row("fit", "picture.fit", Upper(T(kFits[fit])), left, x1, y, hung)) {
				OnGame([target, next = static_cast<bake::Fit>((static_cast<int>(fit) + by + 3) % 3)]() { Gallery::Get().Change(target, next, 0); });
			}
			const int zoom = hung ? now->nudge.zoom : 100;
			int by = Row("zoom", "picture.zoom", std::format("{}%", zoom), left, x1, y, hung, static_cast<float>(zoom - 100) / (bake::kMostZoom - 100));
			if (const int next = std::clamp(zoom + by * 10, 100, bake::kMostZoom); hung && next != zoom) {
				OnGame([target, next]() { Gallery::Get().Zoom(target, next); });
			}
			const int size = a_scene.size;
			by = Row("size", "picture.size", size ? std::format("{}%", size) : "-", left, x1, y, size > 0,
				size ? static_cast<float>(size - forms::kSmallest) / (forms::kBiggest - forms::kSmallest) : 0.0f);
			if (const int next = std::clamp(size + by * forms::kSizeStep, forms::kSmallest, forms::kBiggest); size > 0 && next != size) {
				a_scene.size = next;
				OnGame([target, next]() { sizes::Change(RE::TESForm::GetFormByID<RE::TESObjectREFR>(target), next); });
			}

			// moving it about: the arrows here, or the controller's right stick. Is there anything to move, this way and that? (not known: there may be)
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
				int         right, down;
			};
			static constexpr std::array<Way, 4> kWays{ {
				{ "##left", -1, 0 },
				{ "##right", 1, 0 },
				{ "##up", 0, -1 },
				{ "##down", 0, 1 },
			} };
			const bool mover = Picked();
			if (mover) {
				Box(left, y, x1, y + h, g_main);
			}
			const ImU32 colour = mover ? g_ink : hung ? g_main : g_dim;
			Write(Upper(T("hud.move")), 24.0f, left + 18.0f * k, y + h * 0.5f, colour);
			float x = left + 128.0f * k;
			PushButtonRepeat(true);
			for (const auto& way : kWays) {
				const bool can = hung && std::abs((way.right ? across : down) - 1.0f) > 0.004f;
				const bool clicked = Hit(way.id, x, y, x + 44.0f * k, y + h);
				if (can) {
					LitArrow(x, y, x + 44.0f * k, y + h, way.right, way.down, colour);
				} else {
					Arrow(x + 22.0f * k, y + h * 0.5f, way.right, way.down, mover ? Black(90) : g_dim);
				}
				const bool pushed = mover && way.right && g_push[way.right < 0 ? kLeft : kRight];
				if ((clicked || pushed) && can) {
					constexpr int kStep = 5;
					OnGame([target, r = way.right * kStep, d = way.down * kStep]() { Gallery::Get().Push(target, r, d); });
				}
				x += 44.0f * k;
			}
			PopButtonRepeat();
			static std::uint64_t pushed = 0;
			if (const auto time = ::GetTickCount64(); hung && (g_rx != 0.0f || g_ry != 0.0f) && time - pushed >= 40) {
				pushed = time;
				const int r = std::abs(across - 1.0f) > 0.004f ? static_cast<int>(std::lround(g_rx * 6.0f)) : 0;
				const int d = std::abs(down - 1.0f) > 0.004f ? static_cast<int>(std::lround(-g_ry * 6.0f)) : 0;
				if (r || d) {
					OnGame([target, r, d]() { Gallery::Get().Push(target, r, d); });
				}
			}
			if ((Hit("##centre", x, y, x1, y + h) || g_push[kR3] || (mover && g_push[kA])) && hung) {
				OnGame([target]() { Gallery::Get().Centre(target); });
			}
			const bool reset = hung && Over(x, y, x1, y + h);
			if (reset) {
				Box(x + 8.0f * k, y + 5.0f * k, x1 - 8.0f * k, y + h - 5.0f * k, g_main);
			}
			Write(Fit(Upper(T("picture.centre")), 24.0f, x1 - x - 12.0f * k), 24.0f, (x + x1) * 0.5f, y + h * 0.5f, reset ? g_ink : colour, 0);
		}

		// ------------------------------------------------ the menu's own sizes: the two halves of it, each for itself
		if (g_options) {
			k = g_k = base;
			const float h = 54.0f * k, head = 46.0f * k, w = 500.0f * k;
			const float left = std::clamp(x0 + plate + 30.0f * k, at.x, std::max(at.x, at.x + screen.x * 0.5f - w * 0.5f)), right = left + w;
			float       y = y0;
			Box(left, y, right, y + head * 2 + h * 3 + 14.0f * k, g_ink);
			Pen::AddRect(g_pen, { left, y }, { right, y + head * 2 + h * 3 + 14.0f * k }, g_main, 0.0f, 0, 3.0f * k);
			g_line = 0;
			const auto half = [&](const char* a_title, const char* a_id, int& a_size) {
				Write(Upper(T(a_title)), 21.0f, left + 18.0f * k, y + head * 0.58f, g_soft);
				y += head;
				PushID(a_id);
				const int by = Row("size", "hud.size", std::format("{}%", a_size), left, right, y, true, static_cast<float>(a_size - kLeastMenu) / (kMostMenu - kLeastMenu), 190.0f);
				a_size = std::clamp(a_size + by * 5, kLeastMenu, kMostMenu);
				PopID();
			};
			half("hud.top", "top", settings.topSize);
			half("hud.bottom", "bottom", settings.bottomSize);
			const bool mine = Picked();
			bool       on = false;
			const bool done = Hit("##done", left, y, right, y + h, &on) || (mine && g_push[kA]);
			if (on || mine) {
				Box(left, y, right, y + h, g_main);
			}
			Write(Upper(T("hud.done")), 24.0f, (left + right) * 0.5f, y + h * 0.5f, on || mine ? g_ink : g_main, 0);
			if (done) {
				options(false);
			}
		}

		// ------------------------------------------------ the pictures, along the bottom
		k = g_k = base * settings.bottomSize / 100.0f;
		const float shade = y1 - 480.0f * k, solid = y1 - 366.0f * k;
		Pen::AddRectFilledMultiColor(g_pen, { at.x, shade }, { at.x + screen.x, solid }, Black(0), Black(0), Black(216), Black(216));
		Pen::AddRectFilledMultiColor(g_pen, { at.x, solid }, { at.x + screen.x, y1 }, Black(216), Black(216), Black(246), Black(246));
		const float folderY = y1 - 344.0f * k, stripY = std::round(y1 - 300.0f * k), stripH = std::round(140.0f * k), shapeY = y1 - 120.0f * k, keysY = y1 - 48.0f * k;
		{
			std::vector<Tab> tabs{ { Upper(T("window.all")), g_folder == "\1" } };
			const bool       some = choices.folders.size() > 1 || (choices.folders.size() == 1 && !choices.folders[0].empty());
			if (some) {
				for (const auto& f : choices.folders) {
					tabs.push_back({ Upper(f.empty() ? std::string(T("window.top")) : f), g_folder == f });
				}
			}
			int i = Tabs("folders", tabs, x0, x1, folderY, 24.0f, 44.0f);
			i = g_options ? i : Beside(tabs, i, g_push[kRB] - g_push[kLB]);
			if (i >= 0) {
				g_folder = i == 0 ? std::string("\1") : choices.folders[static_cast<std::size_t>(i - 1)];
				g_shape = a_scene.fits;  // what fits in there (none: all of it, see Choose)
				g_centre = true;
				g_scrollTo = 0.0f;
			}
			Box(x0, folderY + 22.0f * k, x1, folderY + 24.0f * k, g_dim);
		}
		const files::Picture* hot = nullptr;
		if (shown.empty()) {
			const auto text = !all ? T("window.looking") : all->empty() ? T("window.empty") : T("window.nomatch");
			Write(Fit(text, 22.0f, x1 - x0), 22.0f, (x0 + x1) * 0.5f, stripY + stripH * 0.4f, g_main, 0);
			if (all && all->empty()) {
				Write(Fit(Narrow(files::ShownFolder().wstring()), 20.0f, x1 - x0), 20.0f, (x0 + x1) * 0.5f, stripY + stripH * 0.4f + 34.0f * k, g_soft, 0);
			}
		} else if (const auto* picked = Strip(shown, current, x0 + 40.0f * k, x1 - 40.0f * k, stripY, stripH, !g_options, hot)) {
			hang(*picked);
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
			const float side = std::min(400.0f * k, (x1 - x0) * 0.24f);
			int         i = Tabs("shapes", tabs, x0 + side, x1 - side, shapeY, 22.0f, 40.0f);
			i = g_options ? i : Beside(tabs, i, g_push[kRT] - g_push[kLT]);
			if (i >= 0) {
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
		const bool browsing = g_row < 0 && !g_options;
		{
			// walking about, unless it's a name that's being typed
			const auto held = [&](ImGuiKey a_key) { return !typing && !g_typed && IsKeyDown(a_key) ? 1.0f : 0.0f; };
			stroll::Set(held(ImGuiKey_D) - held(ImGuiKey_A), held(ImGuiKey_W) - held(ImGuiKey_S));
			g_looking = IsMouseDown(1);
			stroll::Look(g_looking);
		}
		if (Pressed(ImGuiKey_LeftArrow, true) || (browsing && g_push[kLeft])) {
			flip(-1);
		}
		if (Pressed(ImGuiKey_RightArrow, true) || (browsing && g_push[kRight])) {
			flip(1);
		}
		if ((Pressed(ImGuiKey_T, false) || g_push[kX]) && hung) {
			turn();
		}
		if ((Pressed(ImGuiKey_R, false) || g_push[kY]) && hung) {
			down();
		}
		g_find |= Pressed(ImGuiKey_F, false);
		if (Pressed(ImGuiKey_O, false) || g_push[kStart]) {
			options(!g_options);
		}
		if (Pressed(ImGuiKey_Escape, false) || g_push[kB]) {
			if (g_options) {
				options(false);
			} else {
				open = false;
			}
		}
		{
			struct Key
			{
				std::string key, what;
				int         does;  // 0: nothing to click
			};
			const bool             ps = g_padOn && pad::PlayStation();
			const std::vector<Key> keys = g_padOn ?
				std::vector<Key>{
					{ "<", "", 1 },
					{ ">", Upper(T("hud.flip")), 2 },
					{ ps ? "L1" : "LB", "", 0 },
					{ ps ? "R1" : "RB", Upper(T("hud.folder")), 0 },
					{ ps ? "L2" : "LT", "", 0 },
					{ ps ? "R2" : "RT", Upper(T("hud.shape")), 0 },
					{ ps ? "#square" : "X", Upper(T("picture.turn")), 4 },
					{ ps ? "#triangle" : "Y", Upper(T("hud.down")), 3 },
					{ ps ? "R" : "RS", Upper(T("hud.move")), 0 },
					{ ps ? "OPTIONS" : "MENU", Upper(T("hud.menu")), 7 },
					{ ps ? "#circle" : "B", Upper(T("hud.exit")), 6 },
				} :
				std::vector<Key>{
					{ "<", "", 1 },
					{ ">", Upper(T("hud.flip")), 2 },
					{ "R", Upper(T("hud.down")), 3 },
					{ "T", Upper(T("picture.turn")), 4 },
					{ "F", Upper(T("hud.find")), 5 },
					{ "WASD", Upper(T("hud.walk")), 0 },
					{ Upper(T("hud.right")), Upper(T("hud.look")), 0 },
					{ "O", Upper(T("hud.menu")), 7 },
					{ Upper(T("hud.esc")), Upper(T("hud.exit")), 6 },
				};
			const float gap = 30.0f * k, between = 10.0f * k, pad = 9.0f * k;
			float       size = 22.0f, w = 0.0f;
			const auto  cap = [&](const Key& a_key) {
				const bool sign = a_key.key == "<" || a_key.key == ">" || a_key.key.starts_with('#');
				return sign ? 32.0f * k : std::max(Width(a_key.key, size) + pad * 2, 32.0f * k);
			};
			const auto  measure = [&](const Key& a_key) {
				return cap(a_key) + (a_key.what.empty() ? between : between + Width(a_key.what, size) + gap);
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
				const float step = measure(key), wide = cap(key);
				bool        on = false;
				PushID(key.does);
				if (key.does && Hit("##key", x, keysY - 20.0f * k, x + step - (key.what.empty() ? 0.0f : gap * 0.5f), keysY + 20.0f * k, &on)) {
					switch (key.does) {
					case 1: flip(-1); break;
					case 2: flip(1); break;
					case 3: if (hung) { down(); } break;
					case 4: if (hung) { turn(); } break;
					case 5: g_find = true; break;
					case 7: options(!g_options); break;
					default: open = false; break;
					}
				}
				PopID();
				if (on) {
					Box(x, keysY - 16.0f * k, x + wide, keysY + 16.0f * k, g_main);
				} else {
					Pen::AddRect(g_pen, { x, keysY - 16.0f * k }, { x + wide, keysY + 16.0f * k }, g_main, 3.0f * k, 0, 2.0f * k);
				}
				if (!Sign(key.key, x + wide * 0.5f, keysY, on ? g_ink : g_main)) {
					Write(key.key, size, x + wide * 0.5f, keysY, on ? g_ink : g_main, 0);
				}
				Write(key.what, size, x + wide + between, keysY, g_main);
				x += step;
			}
		}

		if (!open && g_options) {
			options(false);
		}
		if (!open && std::string_view(g_name) != (now ? std::string_view(now->name) : std::string_view())) {
			OnGame([target, name = std::string(g_name)]() { Gallery::Get().SetName(target, name); });  // (closed with the name still being typed)
		}
		k = g_k = base;
		Cursor();
		g_typed = typing;
		SetCursorScreenPos(at);
		Dummy({ 1.0f, 1.0f });
		End();
		return { open, typing };
	}
}
