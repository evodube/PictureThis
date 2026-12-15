#include "Frames.h"

#include <utility>

namespace pt::frames
{
	const std::array<Finish, kCount> kFinishes{ {
		{ "picture.frame.built", false, 0 },
		{ "picture.frame.ash", false, 3 },
		{ "picture.frame.birch", false, 4 },
		{ "picture.frame.oak", false, 5 },
		{ "picture.frame.chestnut", false, 6 },
		{ "picture.frame.walnut", false, 7 },
		{ "picture.frame.darkwalnut", false, 8 },
		{ "picture.frame.ebony", false, 9 },
		{ "picture.frame.mahogany", false, 10 },
		{ "picture.frame.black", true, 15 },
		{ "picture.frame.white", true, 14 },
	} };

	Kind KindOf(std::string_view a_texture)
	{
		if (const auto slash = a_texture.find_last_of("\\/"); slash != std::string_view::npos) {
			a_texture.remove_prefix(slash + 1);
		}
		static constexpr std::pair<std::string_view, Kind> kNames[]{
			{ "woodframes01_d.dds", Kind::kWood },
			{ "prewarwoodframes01_d.dds", Kind::kWood },
			{ "framesgeneric01_d.dds", Kind::kGeneric },
			{ "framesgeneric01dirty_d.dds", Kind::kGeneric },
			{ "playerhouse_ruin_bedroomdresser01_d.dds", Kind::kDresser },
			{ "playerhouse_bedroomdresser01_d.dds", Kind::kDresser },
			{ "playerhouse_ruin_crib01_d.dds", Kind::kCrib },
		};
		for (const auto& [name, kind] : kNames) {
			if (a_texture == name) {
				return kind;
			}
		}
		return Kind::kNone;
	}

	std::string FileOf(Kind a_kind, int a_finish)
	{
		if (a_kind == Kind::kNone || a_finish <= 0 || a_finish >= static_cast<int>(kCount)) {
			return {};
		}
		static constexpr const char* kWoods[]{ "", "WoodFrames", "FramesGeneric", "PlayerHouse_Ruin_BedroomDresser", "PlayerHouse_Ruin_Crib" };
		static constexpr const char* kPaints[]{ "", "PaintedFrame", "PaintedFramesGeneric", "PaintedBedroomDresser", "PaintedCrib" };
		const auto&                  f = kFinishes[static_cast<std::size_t>(a_finish)];
		const auto                   number = std::to_string(f.number);
		return std::string((f.painted ? kPaints : kWoods)[static_cast<int>(a_kind)]) + (number.size() < 2 ? "0" : "") + number + "_d.dds";
	}
}
