#include "../src/Bake.h"
#include "../src/Frames.h"
#include "../src/LangFile.h"
#include "../src/Look.h"
#include "../src/Walk.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

using namespace pt;

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++g_failed; } } while (0)

// four colours: top left red, top right green, bottom left blue, bottom right white
static bake::Image Corners(int w, int h)
{
	bake::Image i{ w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h * 4) };
	for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
		const bool r = x >= w / 2, b = y >= h / 2;
		auto* p = &i.px[(y * w + x) * 4];
		p[0] = (!r && !b) || (r && b) ? 255 : 0;
		p[1] = r ? 255 : 0;
		p[2] = b ? 255 : 0;
		p[3] = 255;
	}
	return i;
}
static char At(const bake::Image& i, int x, int y)
{
	const auto* p = &i.px[(y * i.w + x) * 4];
	const int k = (p[0] > 127) | (p[1] > 127) << 1 | (p[2] > 127) << 2;
	return k == 1 ? 'r' : k == 2 ? 'g' : k == 4 ? 'b' : k == 7 ? 'w' : '?';
}
static std::string Look(const bake::Image& i)  // the corners, as they're read: top left, top right, bottom left, bottom right
{
	const int x = i.w / 8, y = i.h / 8;
	return { At(i, x, y), At(i, i.w - 1 - x, y), At(i, x, i.h - 1 - y), At(i, i.w - 1 - x, i.h - 1 - y) };
}

int main()
{
	using bake::Fit;
	const auto src = Corners(64, 32);
	CHECK(Look(src) == "rgbw");
	const auto one = bake::Turn(src, 1);  // clockwise: the bottom left corner comes to the top left
	CHECK(one.w == 32 && one.h == 64 && Look(one) == "brwg");
	CHECK(Look(bake::Turn(src, 2)) == "wbgr");
	CHECK(Look(bake::Turn(src, 3)) == "gwrb");
	CHECK(Look(bake::Turn(src, -1)) == "gwrb" && bake::Turn(src, 4).px == src.px);
	CHECK(bake::Turn(bake::Turn(src, 1), 3).px == src.px);
	CHECK(Look(bake::Transpose(src)) == "rbgw" && bake::Transpose(bake::Transpose(src)).px == src.px);

	// sizes: the canvas's shape, multiples of 4, the limit kept, nothing blown up past the picture
	for (float aspect : { 1.0f, 168.f / 104, 124.f / 148, 0.5f }) for (auto fit : { Fit::kFill, Fit::kWhole, Fit::kStretch })
		for (auto [w, h] : { std::pair{ 4000, 3000 }, { 600, 900 }, { 1920, 1080 }, { 50, 50 } }) for (int lim : { 512, 2048 }) {
			int cw = 0, ch = 0;
			bake::CanvasSize(w, h, aspect, fit, lim, cw, ch);
			CHECK(cw % 4 == 0 && ch % 4 == 0 && cw >= 4 && ch >= 4 && std::max(cw, ch) <= lim);
			CHECK(std::abs(static_cast<float>(cw) / ch - aspect) < aspect * 0.12f);
		}

	// fill cuts the sides evenly, whole leaves canvas, stretch keeps all of it
	CHECK(Look(bake::Place(Corners(400, 100), 100, 100, Fit::kFill)) == "rgbw");
	const auto whole = bake::Place(Corners(400, 100), 100, 100, Fit::kWhole);
	CHECK(whole.px[0] == 226 && whole.px[(50 * 100 + 10) * 4 + 3] == 255 && At(whole, 10, 40) == 'r' && At(whole, 90, 60) == 'w');
	CHECK(Look(bake::Place(Corners(400, 100), 100, 100, Fit::kStretch)) == "rgbw");

	// moved and zoomed: to the left its right end shows, a plain middle is what it was, bare canvas where a whole picture's been moved
	using bake::Nudge;
	CHECK(Look(bake::Place(Corners(400, 100), 100, 100, Fit::kFill, Nudge{ -100, 0, 100 })) == "ggww");
	CHECK(Look(bake::Place(Corners(400, 100), 100, 100, Fit::kFill, Nudge{ 100, 0, 100 })) == "rrbb");
	CHECK(Look(bake::Place(Corners(100, 400), 100, 100, Fit::kFill, Nudge{ 0, -100, 100 })) == "bwbw");
	CHECK(Look(bake::Place(Corners(100, 100), 100, 100, Fit::kFill, Nudge{ 100, 100, 200 })) == "rrrr");
	CHECK(Look(bake::Place(Corners(100, 100), 100, 100, Fit::kFill, Nudge{ -100, -100, 300 })) == "wwww");
	const auto top = bake::Place(Corners(400, 100), 100, 100, Fit::kWhole, Nudge{ 0, -100, 100 });
	CHECK(At(top, 10, 3) == 'r' && At(top, 90, 20) == 'w' && top.px[(60 * 100 + 10) * 4] == 226);
	for (auto fit : { Fit::kFill, Fit::kWhole, Fit::kStretch }) for (auto [w, h] : { std::pair{ 3, 900 }, { 900, 3 }, { 640, 480 }, { 1, 1 } })
		for (int x : { -100, -35, 0, 100 }) for (int y : { -100, 5, 100 }) for (int z : { 100, 130, 300 }) {
			const auto placed = bake::Place(Corners(w, h), 64, 88, fit, Nudge{ static_cast<std::int8_t>(x), static_cast<std::int8_t>(y), static_cast<std::uint16_t>(z) });
			CHECK(placed.w == 64 && placed.h == 88 && placed.px.size() == 64u * 88u * 4u && placed.px[3] == 255);
		}
	float across = 0, down = 0;
	bake::Cover(1.0f, 1.0f, Fit::kFill, 100, across, down);
	CHECK(across == 1.0f && down == 1.0f);
	bake::Cover(0.5f, 1.0f, Fit::kFill, 100, across, down);
	CHECK(across == 1.0f && down == 2.0f);
	bake::Cover(0.5f, 1.0f, Fit::kWhole, 200, across, down);
	CHECK(across == 1.0f && down == 2.0f);

	// as many pixels as the frame's worth: a desk frame, a small poster, a museum frame, a billboard
	CHECK(bake::PixelsFor(17, 2048) == 512 && bake::PixelsFor(50, 2048) == 1280 && bake::PixelsFor(94, 2048) == 2048 && bake::PixelsFor(497, 2048) == 2048);
	CHECK(bake::PixelsFor(17, 1024) == 512 && bake::PixelsFor(50, 1024) == 768 && bake::PixelsFor(94, 1024) == 1024 && bake::PixelsFor(17, 512) == 512);

	// a white canvas: bare, round a picture, and through one
	{
		const auto round = bake::Place(Corners(400, 100), 100, 100, Fit::kWhole, {}, true);
		CHECK(round.px[(3 * 100 + 50) * 4] == 246 && round.px[(3 * 100 + 50) * 4 + 2] == 244);
		const auto moved = bake::Place(Corners(400, 100), 100, 100, Fit::kWhole, Nudge{ 0, -100, 100 }, true);
		CHECK(moved.px[(60 * 100 + 10) * 4] == 246);
		const auto white = bake::Plain(true);
		CHECK(white.w == 64 && white.h == 64 && white.mips > 1);
		CHECK(white.data.size() > 8 && white.data[0] == 0xBE && white.data[1] == 0xF7);  // (565)
		CHECK(bake::Plain(false).data[0] != 0xBE);
	}

	// see-through parts show canvas
	auto clear = Corners(8, 8);
	for (std::size_t i = 3; i < clear.px.size(); i += 4) clear.px[i] = 0;
	bake::Flatten(clear);
	CHECK(clear.px[0] == 226 && clear.px[1] == 218 && clear.px[3] == 255);

	// compressed: the right amount of data, and the cache gives it back
	const auto tex = bake::Make(Corners(500, 333), 168.f / 104, Fit::kFill, 0, false, 256);
	CHECK(tex.w == 256 && tex.mips == 9 && tex.data.size() == bake::DataSize(tex.w, tex.h, tex.mips));
	bake::Texture back;
	auto packed = bake::Pack(tex);
	CHECK(bake::Unpack(packed, back) && back.data == tex.data && back.w == tex.w && back.h == tex.h);
	packed.pop_back();
	CHECK(!bake::Unpack(packed, back) && !bake::Unpack({}, back));
	const auto side = bake::Make(Corners(500, 333), 168.f / 104, Fit::kFill, 0, true, 256);
	CHECK(side.w == tex.h && side.h == tex.w);
	(void)bake::Make(Corners(1, 1), 1.0f, Fit::kWhole, 1, false, 2048);

	// translations
	lang::Lines lines;
	std::string err;
	CHECK(lang::Parse("\xEF\xBB\xBF{\n \"a\": \"x \\\"y\\\"\\n\\u00e9\",\n \"b\": \"\"\n}", lines, err) && lines["a"] == "x \"y\"\n\xC3\xA9" && lines.contains("b"));
	lines.clear();
	CHECK(!lang::Parse("{\n\"a\": \"1\"\n\"b\": \"2\"}", lines, err) && err.starts_with("line 3") && lines["a"] == "1");
	CHECK(!lang::Parse("", lines, err) && !lang::Parse("{\"a\":", lines, err) && !lang::Parse("{\"a\":\"\\u12", lines, err));
	lines.clear();
	CHECK(lang::Parse(std::string_view("\xFF\xFE{\0\"\0a\0\"\0:\0\"\0\xE9\0\"\0}\0", 20), lines, err) && lines["a"] == "\xC3\xA9");

	// folders in folders; one that isn't there doesn't stop anything
	namespace fs = std::filesystem;
	const auto root = fs::temp_directory_path() / "picturethis_walk";
	fs::remove_all(root);
	fs::create_directories(root / "a" / "b" / "c");
	fs::create_directories(root / "empty");
	for (const auto* f : { "1.png", "a/2.png", "a/b/c/3.png" }) std::ofstream(root / f) << "x";
	fs::create_directory_symlink(root, root / "a" / "loop");
	std::vector<std::pair<fs::path, std::string>> problems;
	const auto files = files::Walk(root, problems);
	for (const auto* f : { "1.png", "a/2.png", "a/b/c/3.png" }) CHECK(std::find(files.begin(), files.end(), root / f) != files.end());
	CHECK(problems.empty());
	CHECK(files::Walk(root / "nowhere", problems).empty() && problems.size() == 1);
	fs::remove_all(root);

	// the frames' finishes: each one there for every kind of frame, and readable (run from the repo's folder)
	using frames::Kind;
	for (const auto kind : { Kind::kWood, Kind::kGeneric, Kind::kDresser, Kind::kCrib }) {
		CHECK(frames::FileOf(kind, 0).empty());
		for (int i = 1; i < static_cast<int>(frames::kFinishes.size()); ++i) {
			std::ifstream                   in("dist/Data/Textures/PictureThis/Frames/" + frames::FileOf(kind, i), std::ios::binary);
			const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			bake::Texture                   tex;
			CHECK(bake::ReadDds(bytes, tex) && tex.w >= 512 && tex.mips >= 10 && tex.data.size() == bake::DataSize(tex.w, tex.h, tex.mips));
			CHECK(!bake::ReadDds({ bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(bytes.size() / 2) }, tex));
		}
	}
	CHECK(frames::KindOf("textures/setdressing/woodframes01_d.dds") == Kind::kWood && frames::KindOf("setdressing\\prewarwoodframes01_d.dds") == Kind::kWood);
	CHECK(frames::KindOf("setdressing/paintingcanvas01_d.dds") == Kind::kNone && frames::KindOf("") == Kind::kNone && frames::FileOf(Kind::kNone, 3).empty());

	// a picture's size from its first bytes
	using look::Shape;
	CHECK(look::ShapeOf(1.0f) == Shape::kSquare && look::ShapeOf(1.5f) == Shape::kLandscape && look::ShapeOf(0.667f) == Shape::kPortrait && look::ShapeOf(0.0f) == Shape::kAny);
	CHECK(look::ShapeOf(0.836f) == Shape::kSquare && look::ShapeOf(0.8f) == Shape::kPortrait && look::ShapeOf(1.25f) == Shape::kSquare && look::ShapeOf(1.42f) == Shape::kLandscape);
	for (const auto* f : { "a.png", "a.jpg", "progressive.jpg", "a.webp", "lossless.webp", "alpha.webp" }) {
		std::ifstream in(std::string("tests/pictures/") + f, std::ios::binary);
		int           w = 0, h = 0;
		CHECK(look::SizeOf(in, w, h) && w == 60 && h == 40);
	}
	{
		std::ifstream in("tests/pictures/onitsside.jpg", std::ios::binary);
		int           w = 0, h = 0;
		CHECK(look::SizeOf(in, w, h) && w == 40 && h == 60);
		std::ifstream     whole("tests/pictures/onitsside.jpg", std::ios::binary);
		const std::string bytes((std::istreambuf_iterator<char>(whole)), std::istreambuf_iterator<char>());
		for (std::size_t n = 0; n < bytes.size(); n += 3) {  // cut short anywhere: no size, or the right one
			std::istringstream cut(bytes.substr(0, n));
			CHECK(!look::SizeOf(cut, w, h) || (w == 40 && h == 60));
		}
		std::istringstream text("not a picture at all, just some words in a file");
		CHECK(!look::SizeOf(text, w, h) && w == 0 && h == 0);
	}

	std::puts(g_failed ? "FAILED" : "all passed");
	return g_failed ? 1 : 0;
}
