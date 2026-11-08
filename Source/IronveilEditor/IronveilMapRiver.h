#pragma once

#include "CoreMinimal.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;

/**
 * The river between the west island and the mainland: its two bridges (a modern steel arch over a concrete deck and an
 * old timber trestle) and the natural cover along its high banks (boulders on the ledges and the bank tops, rocks and
 * driftwood at the water).
 */
namespace IronveilMapRiver
{
	void BuildBridges(FIronveilMapKit& Kit);
	void BuildBanks(FIronveilMapKit& Kit);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
