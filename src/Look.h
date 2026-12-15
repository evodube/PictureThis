#pragma once

// How big a picture is, from the first bytes of its file: no decoding, so a folder of thousands is sorted by shape at once.
// No game or Windows code in here: tests/ run it.

#include <istream>

namespace pt::look
{
	enum class Shape
	{
		kAny,  // (as a filter: all of them; of a picture: couldn't tell)
		kSquare,
		kLandscape,
		kPortrait
	};

	// Near enough to square fills a square frame with little cut off. (Up to 5 by 4 across; not quite 4 by 5 down, which is the
	// shape of the portrait frames themselves.)
	[[nodiscard]] constexpr Shape ShapeOf(float a_aspect)
	{
		return a_aspect <= 0.0f ? Shape::kAny : a_aspect > 1.25f ? Shape::kLandscape : a_aspect < 0.82f ? Shape::kPortrait : Shape::kSquare;
	}

	// PNG, JPG (the way round its camera was held, too) or WEBP, whatever it's called
	[[nodiscard]] bool SizeOf(std::istream& a_file, int& a_w, int& a_h);
}
