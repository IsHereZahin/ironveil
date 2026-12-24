#pragma once

#include "CoreMinimal.h"

class FIronveilMapKit;
namespace IronveilMapScans
{
	struct FLibrary;
}

/**
 * What is left of a brick building at the corner of Brackenford's rough meadow: two arms of a wall a brick and a half
 * thick, broken course by course, a window still under its lintel, lime render torn off the inside, and the rubble,
 * moss and nettles at its foot.
 */
namespace IronveilMapRuin
{
	/** Corner: where its two arms meet (map metres); the longer runs east from there and the shorter south. */
	void Build(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Corner, const IronveilMapScans::FLibrary& Scans);
}
