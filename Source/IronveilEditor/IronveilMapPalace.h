#pragma once

#include "CoreMinimal.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;

/**
 * The abandoned palace in the middle of the map, on raised ground paved in concrete from edge to edge: the three-storey
 * palace on a stone podium with its grand stairs, the open forecourt with a dry fountain, the staff's quarters, the
 * kitchen block, the gatehouses, the palace's own garage with its cars, and a low compound wall broken open on every
 * side.
 */
namespace IronveilMapPalace
{
	void Build(FIronveilMapKit& Kit);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
