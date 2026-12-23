#pragma once

#include "CoreMinimal.h"
#include "IronveilMapKit.h"

/**
 * How each of the slice's buildings is furnished (FBuildingSpec::Furnish): every room laid out by hand for what it is
 * used for, its big pieces along the walls and in the floor where a fight wants cover, the ways through left open. Each
 * returns false for a floor it has nothing for.
 */
namespace IronveilMapRooms
{
	/** The corner shop: aisles, a counter and coolers below, its back store behind the stair; the owner's flat above. */
	bool Shop(FIronveilMapKit& Kit, const FRoomSpace& Place);
	/** One room to cook, eat, sit and sleep in, a stove in the middle of its back wall. */
	bool Farmhouse(FIronveilMapKit& Kit, const FRoomSpace& Place);
	bool Cottage(FIronveilMapKit& Kit, const FRoomSpace& Place);
	/** A bench and tools down one end, feed, straw and pallets down the other. */
	bool Barn(FIronveilMapKit& Kit, const FRoomSpace& Place);
	bool Garage(FIronveilMapKit& Kit, const FRoomSpace& Place);
	bool Workshop(FIronveilMapKit& Kit, const FRoomSpace& Place);
}
