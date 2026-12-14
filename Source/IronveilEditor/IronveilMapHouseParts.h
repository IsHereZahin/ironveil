#pragma once

#include "CoreMinimal.h"

namespace IronveilMapArt
{
	struct FLibrary;
}

/**
 * The houses' modelled parts (EMapMesh::WindowLeaf and the kinds after it): glazed window leaves, panelled and glazed
 * door leaves, plank door leaves, louvred shutters, gathered curtains, a ceiling fan, three garden fences (painted pickets, a farm's posts and rails, a
 * village's split bamboo) and what stands about a home: a gas bottle, a water drum, a roof tank, an air conditioner's
 * outdoor unit, a satellite dish, a bench, a woodpile, clay pots, washing on a line and a wall lamp. Each is shaped as the
 * real thing is and shaded in its vertex colours (M_BD_Surface multiplies them into the look it is drawn in), with a
 * plainer stand-in for far off.
 */
namespace IronveilMapHouseParts
{
	/** Builds the parts' meshes into Out.Meshes (Out's surfaces must be made first); false if one could not be saved. */
	bool Build(IronveilMapArt::FLibrary& Out);

	/**
	 * A window leaf and a louvred shutter as modelled (cm): hung from the hinge at X = 0, running to X = WindowLeafWidth,
	 * from Z = 0 up, LeafThickness through (centred on Y = 0). Placed scaled to the opening they close.
	 */
	inline constexpr float WindowLeafWidth = 75.f;
	inline constexpr float WindowLeafHeight = 165.f;
	inline constexpr float LeafThickness = 5.f;
	/** A door leaf as modelled, the same way: one of a pair across a 1.5 m doorway. */
	inline constexpr float DoorLeafWidth = 75.f;
	inline constexpr float DoorLeafHeight = 250.f;
	/** A gathered curtain as modelled: hanging from its rail at Z = 0 down to -CurtainDrop, CurtainWidth across X. */
	inline constexpr float CurtainWidth = 32.f;
	inline constexpr float CurtainDrop = 200.f;
	/** One fence section, along X from -FenceLength / 2 with its post at that end, standing on Z = 0. */
	inline constexpr float FenceLength = 200.f;
	inline constexpr float PicketHeight = 95.f;
	inline constexpr float RailFenceHeight = 115.f;
	inline constexpr float BambooFenceHeight = 150.f;
	/** The washing line's run as modelled (cm along X from 0), its cloths hanging from Z = 0. */
	inline constexpr float WashingLength = 260.f;
}
