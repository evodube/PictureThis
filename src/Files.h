#pragma once

#include "Bake.h"
#include "Look.h"

// The pictures' folder, and reading a picture. All of it off the game's threads.
namespace pt::files
{
	struct Picture
	{
		std::wstring path;    // inside the pictures' folder: "Pin-ups\beach.jpg" (what a save remembers)
		std::string  name;    // "beach"
		std::string  folder;  // "Pin-ups" ("" = not in one)
		look::Shape  shape{ look::Shape::kAny };
		float        aspect{ 0.0f };  // width / height; 0: can't tell
	};

	[[nodiscard]] std::vector<Picture> List();  // our picture thread only

	// the file itself: wherever it can really be opened
	[[nodiscard]] std::filesystem::path Locate(const std::wstring& a_picture);

	// A hung picture, wherever it is now: itself, or, when it's been moved to another folder in there, the one with its file
	// name. Empty when it's gone (or several different ones have its name). Our picture thread only.
	[[nodiscard]] std::wstring Follow(const std::wstring& a_picture);

	// the pictures' folder as someone would find it in Explorer
	[[nodiscard]] const std::filesystem::path& ShownFolder();

	// a_most: no need for more pixels than this along the long side. False with a_error if it can't be read.
	[[nodiscard]] bool Decode(const std::filesystem::path& a_path, int a_most, bake::Image& a_out, std::string& a_error);

	// The finished texture for a picture on a canvas: from the cache, or made (and cached)
	[[nodiscard]] bool Make(const std::wstring& a_picture, float a_aspect, bake::Fit a_fit, int a_turn, bool a_sideways, int a_size,
		const bake::Nudge& a_nudge, bool a_white, bake::Texture& a_out, std::string& a_error);

	// (Make keeps the picture it read last, for when it's being moved about: not needed for now)
	void PutAway();

	// one of the frames' finishes (Textures\PictureThis\Frames): see Frames.h
	[[nodiscard]] bool ReadFinish(const std::string& a_file, bake::Texture& a_out, std::string& a_error);

	void TrimCache();  // the oldest go once it's past half a gigabyte
}
