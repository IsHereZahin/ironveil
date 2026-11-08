#pragma once

#include "CoreMinimal.h"
#include "IronveilMapKit.h"

struct FIronveilShowcaseItem;

/**
 * The map's homes: twelve European designs that differ in plan, size, floors and roof, not only in paint. Each is
 * built from the kit's building generator (walls with real door and window openings, floors and stairs) plus what
 * makes it read as a house: steep tiled or slate roofs with gable ends, chimneys, shutters, door canopies, a veranda,
 * an awning, a wing, a portico. Colours and details vary with the seed.
 */
enum class EHouseDesign : uint8
{
	/** 8 x 6.5 m, one floor under a steep tiled roof, a chimney, shutters and a picket fence. */
	Cottage,
	/** 15 x 7 m stone longhouse, slate roof and two chimneys, a timber lean-to store at one end. */
	Farmhouse,
	/** 10 x 8.5 m, two floors, tiled roof, a canopy over the door and a low garden wall. */
	FamilyHouse,
	/** Two 6.5 x 9 m halves, two floors, mirrored doors, each half in its own paint. */
	SemiDetached,
	/** Three 6 x 9.5 m houses in a row, two floors, a continuous slate roof, a chimney each. */
	TerraceRow,
	/** 7.6 x 11 m, three floors, a steep gable to the street, balconies, sometimes a shop below. */
	Townhouse,
	/** 18 x 11 m, three floors, flat roof with a parapet, balconies and two entrances. */
	Apartments,
	/** 13 x 9 m, one floor under a low tiled roof, a veranda on posts across the front. */
	Bungalow,
	/** An L: a 11 x 10 m two-floor house and a one-floor wing with its gable forward, slate roofs, a terrace wall. */
	Villa,
	/** 10 x 9 m, a shop with an awning below and a flat above. */
	CornerShop,
	/** 12 x 10 m, two floors of timber walls under a gambrel (Dutch barn) roof. */
	BarnHouse,
	/** 26 x 14 m, three floors of stone, two wings and a portico: the largest, built once on the whole map. */
	Manor,
	Count
};

namespace IronveilMapHouses
{
	/** Half the footprint in metres along the house's width and depth, counting its garden, porch or wings. */
	FVector2D HalfSize(EHouseDesign Design);

	/**
	 * Builds the design centred at Center (metres of the place being built), its front (local -Y) facing as Yaw
	 * turns it, like a building spec.
	 */
	/** bGarden: the cottage's and family house's low garden wall (off for a house standing in a farm's own yard). */
	void Build(FIronveilMapKit& Kit, EHouseDesign Design, const FVector2D& Center, float Yaw, ELootTier Loot, int32 Seed, bool bGarden = true);

	/** How many garden walls have been built (a few houses on the map have one, not all). */
	int32 GardensBuilt();

	const TCHAR* Name(EHouseDesign Design);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
