#pragma once

#include "CoreMinimal.h"

class FIronveilMapKit;

/**
 * The fences that close the plots of the open land (IronveilMapPlots) from hedge to hedge and from building to building
 * (gate 2, 2026-12-24: lengths of fence stood out in the grass and closed nothing off): post and rail, split rails and
 * stakes with wire by turns, each with a gate or a broken length to go through at least every 25 m. They stop players, who
 * may vault them, and neither eyes nor shots.
 */
namespace IronveilMapPlotFences
{
	/** How far a map point lies from the nearest of them (metres; no more than Far). */
	double Distance(const FVector2D& P, double Far);

	/** Lays them out. MergeRoot: where their meshes are saved. */
	void Build(FIronveilMapKit& Kit, const FString& MergeRoot);

	struct FWalk
	{
		FString Name;
		TArray<FVector2D> Points;
	};

	/** A walk through each gate into its plot and out of it again, for the walk check (map metres). */
	TArray<FWalk> Walks();
}
