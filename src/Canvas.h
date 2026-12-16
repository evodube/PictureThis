#pragma once

#include "Frames.h"

// One painting in the world: is it one of ours (or the game's own), where's its canvas, how does its texture lie, and
// putting a texture on that canvas alone.
namespace pt::canvas
{
	// How the canvas's texture runs, for someone looking at the front of the painting
	struct Shape
	{
		float aspect{ 1.0f };         // width / height
		float units{ 100.0f };        // how long its long side is in the game, at the size it's been made
		float u0{ 0 }, v0{ 0 }, u1{ 1 }, v1{ 1 };  // the part of the texture the canvas shows
		bool  sideways{ false };      // the texture's u runs up and down, not across
		bool  flipU{ false };
		bool  flipV{ false };
	};

	struct Binding
	{
		RE::NiPointer<RE::NiAVObject> root;
		RE::NiPointer<RE::BSGeometry> geometry;
		RE::BSShaderMaterial*         material{ nullptr };  // this painting's own copy (a reference of ours on it)
		RE::NiPointer<RE::NiTexture>  texture;              // ours
		RE::NiPointer<RE::NiTexture>  original;
		RE::NiPointer<RE::NiTexture>  originalGlow;         // a lit poster's: what it glows with
		bool                          glows{ false };
		RE::NiPoint2                  offset[2]{};
		RE::NiPoint2                  scale[2]{};
		bool                          bound{ false };
	};

	struct Found
	{
		RE::NiPointer<RE::NiAVObject> root;
		RE::NiPointer<RE::BSGeometry> geometry;
		Shape                         shape;
		bool                          srgb{ false };  // what kind of texture its material takes
	};

	// a blank of ours, or one of the game's paintings of the same models
	[[nodiscard]] bool IsPainting(RE::TESObjectREFR* a_ref);

	// the painting whose front the player's looking at
	[[nodiscard]] RE::NiPointer<RE::TESObjectREFR> Aimed(float a_reach);

	// the four corners of its front in the world, one after the other round it (main thread)
	[[nodiscard]] std::optional<std::array<RE::NiPoint3, 4>> Corners(RE::TESObjectREFR* a_ref);

	// its canvas, if it's loaded (main thread). a_not: the frame, when that has a texture of ours on it already
	[[nodiscard]] std::optional<Found> Find(RE::TESObjectREFR* a_ref, const RE::BSGeometry* a_not = nullptr);

	// everything on it that's canvas: the back of it, the sides of one without a frame, and the front too if that's bare
	[[nodiscard]] std::vector<Found> Cloths(RE::TESObjectREFR* a_ref, const RE::BSGeometry* a_frame, bool a_front);

	// its frame, if it's one there are other finishes for, and which of the game's textures that has
	[[nodiscard]] std::optional<Found> FindFrame(RE::TESObjectREFR* a_ref, frames::Kind& a_kind);

	void               Redrawn(RE::NiAVObject* a_root);  // all of it has changed: no old draw commands kept
	void               Bind(Binding& a_binding, const Found& a_found, RE::NiTexture* a_texture);
	void               Unbind(Binding& a_binding);
	[[nodiscard]] bool Intact(const Binding& a_binding, RE::TESObjectREFR* a_ref);  // still showing what we put there

	// ---- the placeholder textures (Textures\PictureThis\slot000.dds ...)
	inline constexpr int kSlots = 1000;  // as many as tools/make_slots.py writes
	void                                       LoadSlots();  // main thread, a save just loaded: blocking loads are fine
	[[nodiscard]] RE::NiPointer<RE::NiTexture> SlotTexture(int a_slot);
	[[nodiscard]] bool                         IsPlaceholder(RE::NiTexture* a_texture);
}
