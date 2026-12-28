#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

/**
 * What the aircraft bunker is made of: cast and plain concrete, steel, a masked sheet for everything of wire, the map's
 * granite, the paving and the lamps' glow. Its sheets are drawn by Tools/BuildBunker.py; the rest is the project's own art
 * (T_BD_Wall_*, T_BD_WallWear), so the Brackenford map has to have been made once before.
 *
 * No lamp shines in the game: their light lies in the corners (UV2's second number) and comes out as the surfaces' own glow,
 * the hall's part of it as bright as the actor says (IronveilBunkerData). The day that falls into the hall goes by its gate.
 *
 * A corner carries (IronveilBunkerModel writes it):
 *   UV0  the place on the surface in cm (on Wire its place on the sheet, whose empty part tells the look where on a fence it is; on
 *        Paving the plan's X and Y)
 *   UV1  how far below the ledge the rain falls from and how high over the ground (cm); on cloth how far from the pole and how
 *        far down; on Rocks nothing and the height over the soil; on Paving the lamps' light
 *   UV2  the paint's number + 0.25, up to half as much more by how far the place belongs to the hall, whose lamps the gate's
 *        opening lights (1 in the hall, falling to 0 along the way to the back door), and the lamps' light there
 *   Colour (tone, openness, run-off, 1 away from edges); in the hall the third is how far the sun can reach in; on cloth it is
 *        which side; on Rocks the fourth is each rock's own number; on Works' rods the second is their radius, in ThickestRod.
 *        The gate has (tone, 1 away from edges) in UV3 instead.
 */
namespace IronveilBunkerLook
{
	/** Of BunkerCraft.PAINTS those the importer has to know; a corner carries its paint as a number with the others. */
	constexpr float Bare = 0.f;
	constexpr float Warm = 10.f;
	constexpr float Red = 11.f;
	constexpr float CastWall = 14.f;
	constexpr float Cloth = 17.f;
	constexpr float ClothMark = 18.f;

	/** A rod's radius that fills its byte (cm); a thicker one counts as this. */
	constexpr float ThickestRod = 25.5f;

	/** What switches a lamp's glow (UV2 of SM_Bunker_Lamps, with its strength); a streak is what it leaves in the damp slabs. */
	enum ESwitch
	{
		Steady = 0,
		Hall = 1,
		Warning = 2,
		Streak = 3,
	};

	struct FLooks
	{
		UMaterialInterface* Concrete = nullptr;
		UMaterialInterface* Works = nullptr;
		UMaterialInterface* Gate = nullptr;
		UMaterialInterface* Wire = nullptr;
		UMaterialInterface* Rock = nullptr;
		UMaterialInterface* Paving = nullptr;
		UMaterialInterface* Lamps = nullptr;
	};

	/** Brings in the sheets from SourceFolder and makes the materials, all under Root. */
	bool Build(const FString& SourceFolder, const FString& Root, FLooks& Out);
}
