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

		// by the camera itself, as it is now. (The game's own function for it doesn't mind things that are behind you)
		Flat ByCamera(const RE::NiCamera* a_camera, const RE::NiPoint3& a_p)
		{
			const auto& m = a_camera->worldToCam;
			const auto  row = [&](int a_r) { return m[a_r][0] * a_p.x + m[a_r][1] * a_p.y + m[a_r][2] * a_p.z + m[a_r][3]; };
			return Finish(row(0), row(1), row(3));
		}

		// by what the renderer last drew that camera's picture with: the camera may have moved on since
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
		constexpr float    kNear = 5.0f;
		std::array<Flat, 8> now{};
		for (std::size_t i = 0; i < now.size(); ++i) {
			now[i] = ByCamera(camera, a_points[i]);
			if (!(now[i].w > kNear) || !(std::abs(now[i].x) < 6.0f) || !(std::abs(now[i].y) < 6.0f)) {
				return std::nullopt;
			}
		}
		// the renderer's: whichever way its numbers are written down, the right one's close to the camera's own
		const auto* drawn = Drawn(camera);
		int         way = -1;
		float       off = 0.25f;
		for (int i = 0; drawn && i < 2; ++i) {
			const auto  p = ByDrawn(*drawn, a_points[0], i == 1);
			const float apart = std::abs(p.x - now[0].x) + std::abs(p.y - now[0].y);
			if (p.w > kNear && apart < off) {
				off = apart;
				way = i;
			}
		}
		std::array<Spot, 8> out{};
		for (std::size_t i = 0; i < out.size(); ++i) {
			const auto p = way < 0 ? now[i] : ByDrawn(*drawn, a_points[i], way == 1);
			out[i] = { p.x, p.y };
		}
		// (for the log: how far apart the two are, standing still and moving)
		static DWORD told = 0;
		static int   lines = 0;
		static Spot  last{};
		const float  moved = std::abs(out[0].x - last.x) + std::abs(out[0].y - last.y);
		last = out[0];
		if (const DWORD time = ::GetTickCount(); lines < 40 && time - told > 1000) {
			told = time;
			++lines;
			log::info("line round it: camera {:.4f} {:.4f}, drawn {} {:.4f} {:.4f}, moved {:.4f}", now[0].x, now[0].y, way, out[0].x, out[0].y, moved);
		}
		return out;
	}
}
