#include "View.h"

namespace pt::view
{
	namespace
	{
		struct Flat
		{
			float x, y, w;
		};

		Flat Finish(float a_x, float a_y, float a_w)
		{
			const float by = std::abs(a_w) > 1e-4f ? 0.5f / a_w : 0.0f;
			return { 0.5f + a_x * by, 0.5f - a_y * by, a_w };
		}

		// by the camera as it stands. (The game's own function for it doesn't mind things that are behind you)
		Flat ByCamera(const RE::NiCamera* a_camera, const RE::NiPoint3& a_p)
		{
			const auto& m = a_camera->worldToCam;
			const auto  row = [&](int a_r) { return m[a_r][0] * a_p.x + m[a_r][1] * a_p.y + m[a_r][2] * a_p.z + m[a_r][3]; };
			return Finish(row(0), row(1), row(3));
		}

		// By what the renderer drew the picture on the screen with. While you move, that's a whole frame away from the camera
		// as it stands (read off in game: the two are the same to the last digit when you're still, a frame's step apart when
		// you aren't)
		Flat ByDrawn(const RE::BSGraphics::CameraStateData& a_drawn, const RE::NiPoint3& a_p, bool a_turned)
		{
			float m[4][4];
			std::memcpy(m, a_drawn.camViewData.viewProjUnjittered, sizeof(m));
			const float p[4]{ a_p.x - a_drawn.posAdjust.x, a_p.y - a_drawn.posAdjust.y, a_p.z - a_drawn.posAdjust.z, 1.0f };
			const auto  row = [&](int a_r) {
				float sum = 0.0f;
				for (int i = 0; i < 4; ++i) {
					sum += (a_turned ? m[i][a_r] : m[a_r][i]) * p[i];
				}
				return sum;
			};
			return Finish(row(0), row(1), row(3));
		}

		const RE::BSGraphics::CameraStateData* Drawn(const RE::NiCamera* a_camera)
		{
			auto* state = RE::BSGraphics::State::GetSingleton();
			if (!state) {
				return nullptr;
			}
			if (const auto& all = state->cameraDataCache; all.size() > 0 && all.size() < 64) {
				for (const auto& one : all) {
					if (one.referenceCamera == a_camera) {
						return &one;
					}
				}
			}
			return state->cameraState.referenceCamera == a_camera ? &state->cameraState : nullptr;
		}
	}

	std::optional<std::array<Spot, 8>> Project(const std::array<RE::NiPoint3, 8>& a_points)
	{
		const auto* camera = RE::Main::WorldRootCamera();
		if (!camera) {
			return std::nullopt;
		}
		constexpr float kNear = 5.0f;
		const auto*     drawn = Drawn(camera);
		const auto      stands = ByCamera(camera, a_points[0]);

		// which way round the renderer's numbers are written down: told once, when the two agree
		static int way = -1;
		for (int i = 0; drawn && way < 0 && i < 2; ++i) {
			const auto p = ByDrawn(*drawn, a_points[0], i == 1);
			if (stands.w > kNear && p.w > kNear && std::abs(p.x - stands.x) + std::abs(p.y - stands.y) < 0.002f) {
				way = i;
				log::info("line round it: by what's drawn ({})", i);
			}
		}

		std::array<Spot, 8> out{};
		for (std::size_t i = 0; i < out.size(); ++i) {
			const auto p = drawn && way >= 0 ? ByDrawn(*drawn, a_points[i], way == 1) : ByCamera(camera, a_points[i]);
			if (!(p.w > kNear) || !(std::abs(p.x) < 6.0f) || !(std::abs(p.y) < 6.0f)) {
				return std::nullopt;
			}
			out[i] = { p.x, p.y };
		}

		// (for the log, while you move: the camera a frame ago, now, and what was drawn)
		static DWORD told = 0;
		static int   lines = 0;
		static Flat  last{};
		const auto   before = std::exchange(last, stands);
		if (const DWORD time = ::GetTickCount(); lines < 30 && time - told > 500 && std::abs(stands.x - before.x) > 0.002f) {
			told = time;
			++lines;
			log::info("line round it: camera before {:.4f} {:.4f}, now {:.4f} {:.4f}, drawn {:.4f} {:.4f}", before.x, before.y, stands.x, stands.y, out[0].x, out[0].y);
		}
		return out;
	}
}
