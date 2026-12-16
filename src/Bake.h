#pragma once

// Turning a decoded picture into the texture that goes on a canvas: turned, cropped to the canvas's shape, resized,
// and compressed (BC1 with mips). No game or Windows code in here, so tests/ can run it anywhere.

#include <cstdint>
#include <string>
#include <vector>

namespace pt::bake
{
	struct Image
	{
		int                       w{ 0 };
		int                       h{ 0 };
		std::vector<std::uint8_t> px;  // RGBA8, top row first
	};

	enum class Fit : std::uint8_t
	{
		kFill,     // covers the whole canvas, what doesn't fit is cut off
		kWhole,    // the whole picture, with plain canvas either side of it
		kStretch,  // pulled to the canvas's shape
		kCount
	};

	// Where on the canvas the picture is, as someone looking at it sees it
	struct Nudge
	{
		std::int8_t   x{ 0 }, y{ 0 };  // -100 as far left (up) as it goes, 100 as far right (down)
		std::uint16_t zoom{ 100 };     // percent

		[[nodiscard]] bool operator==(const Nudge&) const = default;
	};
	inline constexpr int kMostZoom = 300;

	// How much bigger than the canvas the picture is, across and down (1: the same, nothing to move that way)
	void Cover(float a_picture, float a_canvas, Fit a_fit, int a_zoom, float& a_across, float& a_down);

	struct Texture
	{
		int                       w{ 0 };
		int                       h{ 0 };
		int                       mips{ 0 };
		std::vector<std::uint8_t> data;  // BC1, every mip one after the other
	};

	// pictures with see-through parts: the blank canvas's colour behind them
	void Flatten(Image& a_img, bool a_white = false);

	// a_quarters quarter turns clockwise
	[[nodiscard]] Image Turn(Image a_img, int a_quarters);

	// rows become columns (for a canvas whose texture lies on its side)
	[[nodiscard]] Image Transpose(const Image& a_img);

	// The size in pixels of a canvas a_aspect wide for each 1 high: its long side a_long at most, and never more than the
	// picture has in it. Both sides a multiple of 4 (BC1 blocks).
	void CanvasSize(int a_srcW, int a_srcH, float a_aspect, Fit a_fit, int a_long, int& a_w, int& a_h);

	// The pixels worth having along the long side of a canvas that's a_units long (the game's, 70 to a metre): a_most on one the
	// size of a museum frame or bigger, fewer on a smaller one (not under 512: the small ones are looked at from close by)
	[[nodiscard]] int PixelsFor(float a_units, int a_most);

	[[nodiscard]] Image Place(Image a_img, int a_w, int a_h, Fit a_fit, const Nudge& a_nudge = {}, bool a_white = false);

	[[nodiscard]] Texture Compress(Image a_img);

	// The lot. a_aspect: the canvas's width / height as someone looking at it sees it. a_sideways: see Transpose.
	[[nodiscard]] Texture Make(Image a_img, float a_aspect, Fit a_fit, int a_quarters, bool a_sideways, int a_long, const Nudge& a_nudge = {}, bool a_white = false);

	// A canvas with nothing on it
	[[nodiscard]] Texture Plain(bool a_white);

	// A finished .dds (DXT1 with its mips): the frames' finishes. False if it's anything else.
	[[nodiscard]] bool ReadDds(const std::vector<std::uint8_t>& a_bytes, Texture& a_tex);

	// For the cache on disk
	[[nodiscard]] std::vector<std::uint8_t> Pack(const Texture& a_tex);
	[[nodiscard]] bool                      Unpack(const std::vector<std::uint8_t>& a_bytes, Texture& a_tex);
	[[nodiscard]] std::size_t               DataSize(int a_w, int a_h, int a_mips);
	[[nodiscard]] std::uint64_t             Hash(const std::string& a_text);
}
