#pragma once

#include "CoreMinimal.h"
#include "IronveilMapKit.h"

struct FIronveilShowcaseItem;

/**
 * The map's homes: designs that differ in plan, size, floors, walls and roof, not only in paint, town houses and the
 * delta's village homes of tin, earth, bamboo and brick. Each is
 * built from the kit's building generator (walls with real door and window openings, floors and stairs) plus what
 * makes it read as a house: steep tiled or slate roofs with gable ends, chimneys, shutters, door canopies, a veranda,
 * an awning, a portico. The map holds one of each design.
 */
enum class EHouseDesign : uint8
{
	/** 8 x 6.5 m, one floor under a steep tiled roof, a chimney, shutters and a picket fence. */
	Cottage,
	/** 15 x 7 m stone longhouse, slate roof and two chimneys. */
	Farmhouse,
	/** 12 x 9 m, two floors, tiled roof, a canopy over the door and a low garden wall. */
	FamilyHouse,
	/** 7.6 x 11 m, two floors, a steep gable to the street, a balcony, sometimes a shop below. */
	Townhouse,
	/** 18 x 11 m, two floors of flats, flat roof with a parapet, balconies. */
	Apartments,
	/** 13 x 9 m, one floor under a low tiled roof, a veranda on posts across the front. */
	Bungalow,
	/** 11 x 10 m, two floors, slate roof, shutters, a stone terrace wall before it. */
	Villa,
	/** 12 x 9 m, a shop with an awning below and a flat above. */
	CornerShop,
	/** 12 x 10 m, two floors of timber walls under a gambrel (Dutch barn) roof. */
	BarnHouse,
	/** 26 x 14 m, three floors of stone and a portico: one of the map's two landmarks. */
	Manor,
	/** 11 x 8 m, two floors under a flat roof, the upper one reached by a stair up the front to its own door. */
	OutsideStairHouse,
	/** 10.5 x 8 m, one floor of corrugated tin on a brick plinth under a red tin roof, a canopy over the door. */
	TinHouse,
	/** 12 x 7 m, one floor of earth walls under a grey tin roof, a veranda on bamboo posts along the front. */
	MudHouse,
	/** 11 x 9 m, two floors of old brick under a blue tin roof, shutters and a balcony. */
	BrickTinHouse,
	/** 9 x 7 m, one room of woven bamboo under a steep thatch-coloured roof. */
	BambooHouse,
	/** 10 x 8.5 m, two floors of red brick banded in white at the floor and the parapet, a stair hut on its flat roof. */
	BandedBrickHouse,
	/** 13 x 8 m, two floors: red brick below, pale blue render above, a balcony in the middle, tanks on its flat roof. */
	BrickRenderHouse,
	/** 9.5 x 7.5 m, one floor of old brick under a red tile roof, brick lintels and a brick-walled front garden. */
	BrickCottage,
	/** 9 x 7.5 m, one room of brick under a rusty tin shed roof, its front opened with a shutter under a tin canopy. */
	HamletStore,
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

	const TCHAR* Name(EHouseDesign Design);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
