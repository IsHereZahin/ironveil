#pragma once

#include "CoreMinimal.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;

/**
 * The stone quarry cut into the eastern mountains above the port: its floor below the rock face, a haul ramp up the
 * face, the crusher with its hopper and conveyor, gravel heaps, cut blocks waiting, an excavator, a dump truck and
 * the site office.
 */
namespace IronveilMapQuarry
{
	void Build(FIronveilMapKit& Kit);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
