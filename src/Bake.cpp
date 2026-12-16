#include "Bake.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _MSC_VER
#	pragma warning(push, 0)
#endif
#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include "stb_dxt.h"
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

namespace pt::bake
{
	namespace
	{
		constexpr std::uint8_t  kCanvas[2][3]{ { 226, 218, 200 }, { 246, 246, 244 } };  // plain canvas, and a white one
		constexpr std::uint32_t kMagic = 0x31435450;          // "PTC1"

		std::size_t At(const Image& a_img, int a_x, int a_y) { return (static_cast<std::size_t>(a_y) * a_img.w + a_x) * 4; }

		Image Blank(int a_w, int a_h)
		{
			return { a_w, a_h, std::vector<std::uint8_t>(static_cast<std::size_t>(a_w) * a_h * 4) };
		}

		// each pixel the average of a 2x2 block
		Image Half(const Image& a_src)
		{
			auto out = Blank(std::max(1, a_src.w / 2), std::max(1, a_src.h / 2));
			for (int y = 0; y < out.h; ++y) {
				const int y0 = std::min(y * 2, a_src.h - 1), y1 = std::min(y * 2 + 1, a_src.h - 1);
				for (int x = 0; x < out.w; ++x) {
					const int x0 = std::min(x * 2, a_src.w - 1), x1 = std::min(x * 2 + 1, a_src.w - 1);
					auto*     o = &out.px[At(out, x, y)];
					for (int k = 0; k < 4; ++k) {
						o[k] = static_cast<std::uint8_t>((a_src.px[At(a_src, x0, y0) + k] + a_src.px[At(a_src, x1, y0) + k] +
															 a_src.px[At(a_src, x0, y1) + k] + a_src.px[At(a_src, x1, y1) + k] + 2) /
														 4);
					}
				}
			}
			return out;
		}

		// the a_cw x a_ch area at (a_cx, a_cy) of a_src, drawn a_w x a_h
		// a picture with bare canvas round it
		Image OnCanvas(const Image& a_pic, int a_w, int a_h, int a_x, int a_y, bool a_white)
		{
			auto out = Blank(a_w, a_h);
			for (std::size_t i = 0; i < out.px.size(); i += 4) {
				std::memcpy(&out.px[i], kCanvas[a_white], 3);
				out.px[i + 3] = 255;
			}
			for (int y = 0; y < a_pic.h; ++y) {
				std::memcpy(&out.px[At(out, a_x, a_y + y)], &a_pic.px[At(a_pic, 0, y)], static_cast<std::size_t>(a_pic.w) * 4);
			}
			return out;
		}

		Image Sample(Image a_src, float a_cx, float a_cy, float a_cw, float a_ch, int a_w, int a_h)
		{
			while (a_cw >= 2.0f * a_w && a_ch >= 2.0f * a_h && a_src.w >= 2 && a_src.h >= 2) {
				a_src = Half(a_src);
				a_cx *= 0.5f;
				a_cy *= 0.5f;
				a_cw *= 0.5f;
				a_ch *= 0.5f;
			}
			auto out = Blank(a_w, a_h);
			for (int y = 0; y < a_h; ++y) {
				const float fy = std::clamp(a_cy + (y + 0.5f) * a_ch / a_h - 0.5f, 0.0f, static_cast<float>(a_src.h - 1));
				const int   y0 = static_cast<int>(fy), y1 = std::min(y0 + 1, a_src.h - 1);
				const float ty = fy - y0;
				for (int x = 0; x < a_w; ++x) {
					const float fx = std::clamp(a_cx + (x + 0.5f) * a_cw / a_w - 0.5f, 0.0f, static_cast<float>(a_src.w - 1));
					const int   x0 = static_cast<int>(fx), x1 = std::min(x0 + 1, a_src.w - 1);
					const float tx = fx - x0;
					auto*       o = &out.px[At(out, x, y)];
					for (int k = 0; k < 4; ++k) {
						const float a = a_src.px[At(a_src, x0, y0) + k], b = a_src.px[At(a_src, x1, y0) + k];
						const float c = a_src.px[At(a_src, x0, y1) + k], d = a_src.px[At(a_src, x1, y1) + k];
						const float top = a + (b - a) * tx, bottom = c + (d - c) * tx;
						o[k] = static_cast<std::uint8_t>(std::clamp(top + (bottom - top) * ty + 0.5f, 0.0f, 255.0f));
					}
				}
			}
			return out;
		}

		int Blocks(int a_size) { return std::max(1, (a_size + 3) / 4); }
	}

	void Flatten(Image& a_img, bool a_white)
	{
		for (std::size_t i = 0; i + 3 < a_img.px.size(); i += 4) {
			const int a = a_img.px[i + 3];
			if (a < 255) {
				for (int k = 0; k < 3; ++k) {
					a_img.px[i + k] = static_cast<std::uint8_t>((a_img.px[i + k] * a + kCanvas[a_white][k] * (255 - a) + 127) / 255);
				}
				a_img.px[i + 3] = 255;
			}
		}
	}

	Image Turn(Image a_img, int a_quarters)
	{
		const int q = ((a_quarters % 4) + 4) % 4;
		if (q == 0) {
			return a_img;
		}
		auto out = q == 2 ? Blank(a_img.w, a_img.h) : Blank(a_img.h, a_img.w);
		for (int y = 0; y < out.h; ++y) {
			for (int x = 0; x < out.w; ++x) {
				const int sx = q == 1 ? y : q == 2 ? a_img.w - 1 - x : a_img.w - 1 - y;
				const int sy = q == 1 ? a_img.h - 1 - x : q == 2 ? a_img.h - 1 - y : x;
				std::memcpy(&out.px[At(out, x, y)], &a_img.px[At(a_img, sx, sy)], 4);
			}
		}
		return out;
	}

	Image Transpose(const Image& a_img)
	{
		auto out = Blank(a_img.h, a_img.w);
		for (int y = 0; y < out.h; ++y) {
			for (int x = 0; x < out.w; ++x) {
				std::memcpy(&out.px[At(out, x, y)], &a_img.px[At(a_img, y, x)], 4);
			}
		}
		return out;
	}

	void CanvasSize(int a_srcW, int a_srcH, float a_aspect, Fit a_fit, int a_long, int& a_w, int& a_h)
	{
		const float aspect = std::clamp(a_aspect, 0.1f, 10.0f);
		const float srcW = static_cast<float>(std::max(1, a_srcW)), srcH = static_cast<float>(std::max(1, a_srcH));
		// the canvas at the picture's own pixel size
		const bool  wider = srcW / srcH > aspect;
		const bool  byHeight = a_fit == Fit::kWhole ? !wider : wider;
		float       w = byHeight ? srcH * aspect : srcW;
		float       h = byHeight ? srcH : srcW / aspect;
		const float scale = std::min(1.0f, static_cast<float>(std::max(64, a_long)) / std::max(w, h));
		const auto  four = [](float a_v) { return std::max(4, static_cast<int>(std::lround(a_v / 4.0f)) * 4); };
		a_w = four(w * scale);
		a_h = four(h * scale);
	}

	int PixelsFor(float a_units, int a_most)
	{
		constexpr float kFull = 90.0f;  // (the square museum frames' canvas is 94)
		const float     wanted = static_cast<float>(a_most) * std::max(a_units, 0.0f) / kFull;
		const int       steps = static_cast<int>(std::ceil(std::min(wanted, static_cast<float>(a_most)) / 256.0f));
		return std::min(std::max(steps, 2) * 256, a_most);
	}

	void Cover(float a_picture, float a_canvas, Fit a_fit, int a_zoom, float& a_across, float& a_down)
	{
		const float wider = std::max(a_picture, 0.001f) / std::max(a_canvas, 0.001f);
		a_across = a_fit == Fit::kFill ? std::max(1.0f, wider) : a_fit == Fit::kWhole ? std::min(1.0f, wider) : 1.0f;
		a_down = a_fit == Fit::kFill ? std::max(1.0f, 1.0f / wider) : a_fit == Fit::kWhole ? std::min(1.0f, 1.0f / wider) : 1.0f;
		const float zoom = static_cast<float>(std::clamp(a_zoom, 100, kMostZoom)) / 100.0f;
		a_across *= zoom;
		a_down *= zoom;
	}

	namespace
	{
		// one way across the canvas: what of it the picture covers, and which part of the picture that is
		struct Span
		{
			int   at, size;    // on the canvas
			float from, part;  // in the picture
		};

		Span Along(int a_canvas, float a_source, float a_cover, int a_nudge)
		{
			const float size = a_canvas * a_cover, over = size - a_canvas;
			const float t = static_cast<float>(std::clamp(a_nudge, -100, 100) + 100) / 200.0f;
			const float start = over > 0.0f ? -over * (1.0f - t) : -over * t;  // to the right: its left edge, or the bare canvas, shows
			const int   a = std::clamp(static_cast<int>(std::lround(start)), 0, a_canvas - 1);
			const int   b = std::clamp(static_cast<int>(std::lround(start + size)), a + 1, a_canvas);
			const float each = a_source / size;
			return { a, b - a, std::clamp((a - start) * each, 0.0f, a_source), (b - a) * each };
		}
	}

	Image Place(Image a_img, int a_w, int a_h, Fit a_fit, const Nudge& a_nudge, bool a_white)
	{
		const float sw = static_cast<float>(a_img.w), sh = static_cast<float>(a_img.h);
		const float aspect = static_cast<float>(a_w) / a_h;
		if (a_nudge != Nudge{}) {
			float across = 1.0f, down = 1.0f;
			Cover(sw / sh, aspect, a_fit, a_nudge.zoom, across, down);
			const auto x = Along(a_w, sw, across, a_nudge.x), y = Along(a_h, sh, down, a_nudge.y);
			auto       pic = Sample(std::move(a_img), x.from, y.from, x.part, y.part, x.size, y.size);
			return x.size == a_w && y.size == a_h ? pic : OnCanvas(pic, a_w, a_h, x.at, y.at, a_white);
		}
		if (a_fit == Fit::kStretch) {
			return Sample(std::move(a_img), 0.0f, 0.0f, sw, sh, a_w, a_h);
		}
		if (a_fit == Fit::kFill) {
			const float cw = sw / sh > aspect ? sh * aspect : sw;
			const float ch = sw / sh > aspect ? sh : sw / aspect;
			return Sample(std::move(a_img), (sw - cw) * 0.5f, (sh - ch) * 0.5f, cw, ch, a_w, a_h);
		}
		const bool wider = sw / sh > aspect;
		const int  pw = wider ? a_w : std::clamp(static_cast<int>(std::lround(a_h * sw / sh)), 1, a_w);
		const int  ph = wider ? std::clamp(static_cast<int>(std::lround(a_w * sh / sw)), 1, a_h) : a_h;
		const auto pic = Sample(std::move(a_img), 0.0f, 0.0f, sw, sh, pw, ph);
		return OnCanvas(pic, a_w, a_h, (a_w - pw) / 2, (a_h - ph) / 2, a_white);
	}

	Texture Compress(Image a_img)
	{
		Texture out{ a_img.w, a_img.h, 1, {} };
		for (int s = std::max(a_img.w, a_img.h); s > 1; s /= 2) {
			++out.mips;
		}
		out.data.reserve(DataSize(out.w, out.h, out.mips));
		for (int m = 0; m < out.mips; ++m) {
			for (int by = 0; by < Blocks(a_img.h); ++by) {
				for (int bx = 0; bx < Blocks(a_img.w); ++bx) {
					std::uint8_t block[64], packed[8];
					for (int i = 0; i < 16; ++i) {
						std::memcpy(block + i * 4, &a_img.px[At(a_img, std::min(bx * 4 + i % 4, a_img.w - 1), std::min(by * 4 + i / 4, a_img.h - 1))], 4);
					}
					stb_compress_dxt_block(packed, block, 0, STB_DXT_HIGHQUAL);
					out.data.insert(out.data.end(), packed, packed + 8);
				}
			}
			if (m + 1 < out.mips) {
				a_img = Half(a_img);
			}
		}
		return out;
	}

	Texture Plain(bool a_white)
	{
		return Make(Blank(64, 64), 1.0f, Fit::kFill, 0, false, 64, {}, a_white);  // (see-through: the canvas shows)
	}

	Texture Make(Image a_img, float a_aspect, Fit a_fit, int a_quarters, bool a_sideways, int a_long, const Nudge& a_nudge, bool a_white)
	{
		Flatten(a_img, a_white);
		a_img = Turn(std::move(a_img), a_quarters);
		int w = 0, h = 0;
		CanvasSize(a_img.w, a_img.h, a_aspect, a_fit, a_long, w, h);
		a_img = Place(std::move(a_img), w, h, a_fit, a_nudge, a_white);
		if (a_sideways) {
			a_img = Transpose(a_img);
		}
		return Compress(std::move(a_img));
	}

	std::size_t DataSize(int a_w, int a_h, int a_mips)
	{
		std::size_t size = 0;
		for (int m = 0; m < a_mips; ++m) {
			size += static_cast<std::size_t>(Blocks(a_w)) * Blocks(a_h) * 8;
			a_w = std::max(1, a_w / 2);
			a_h = std::max(1, a_h / 2);
		}
		return size;
	}

	bool ReadDds(const std::vector<std::uint8_t>& a_bytes, Texture& a_tex)
	{
		constexpr std::size_t kHead = 128;
		if (a_bytes.size() <= kHead || std::memcmp(a_bytes.data(), "DDS ", 4) != 0 || std::memcmp(a_bytes.data() + 84, "DXT1", 4) != 0) {
			return false;
		}
		std::uint32_t h = 0, w = 0, mips = 0;
		std::memcpy(&h, a_bytes.data() + 12, 4);
		std::memcpy(&w, a_bytes.data() + 16, 4);
		std::memcpy(&mips, a_bytes.data() + 28, 4);
		mips = std::max(mips, 1u);
		if (w < 4 || h < 4 || w > 16384 || h > 16384 || w % 4 || h % 4 || mips > 15) {
			return false;
		}
		const auto size = DataSize(static_cast<int>(w), static_cast<int>(h), static_cast<int>(mips));
		if (a_bytes.size() - kHead < size) {
			return false;
		}
		a_tex = { static_cast<int>(w), static_cast<int>(h), static_cast<int>(mips),
			std::vector<std::uint8_t>(a_bytes.begin() + kHead, a_bytes.begin() + static_cast<std::ptrdiff_t>(kHead + size)) };
		return true;
	}

	std::vector<std::uint8_t> Pack(const Texture& a_tex)
	{
		const std::uint32_t       head[4]{ kMagic, static_cast<std::uint32_t>(a_tex.w), static_cast<std::uint32_t>(a_tex.h), static_cast<std::uint32_t>(a_tex.mips) };
		std::vector<std::uint8_t> out(sizeof(head) + a_tex.data.size());
		std::memcpy(out.data(), head, sizeof(head));
		std::copy(a_tex.data.begin(), a_tex.data.end(), out.begin() + sizeof(head));
		return out;
	}

	bool Unpack(const std::vector<std::uint8_t>& a_bytes, Texture& a_tex)
	{
		std::uint32_t head[4]{};
		if (a_bytes.size() < sizeof(head)) {
			return false;
		}
		std::memcpy(head, a_bytes.data(), sizeof(head));
		if (head[0] != kMagic || head[1] < 4 || head[2] < 4 || head[1] > 16384 || head[2] > 16384 || head[1] % 4 || head[2] % 4 || head[3] < 1 ||
			head[3] > 15 || a_bytes.size() - sizeof(head) != DataSize(static_cast<int>(head[1]), static_cast<int>(head[2]), static_cast<int>(head[3]))) {
			return false;
		}
		a_tex.w = static_cast<int>(head[1]);
		a_tex.h = static_cast<int>(head[2]);
		a_tex.mips = static_cast<int>(head[3]);
		a_tex.data.assign(a_bytes.begin() + sizeof(head), a_bytes.end());
		return true;
	}

	std::uint64_t Hash(const std::string& a_text)
	{
		std::uint64_t h = 14695981039346656037ull;  // FNV-1a
		for (const unsigned char c : a_text) {
			h = (h ^ c) * 1099511628211ull;
		}
		return h;
	}
}
