#pragma once

#include "CoreMinimal.h"

class FIronveilMapKit;

/**
 * The small buildings that make Brackenford a place people work in (gate review G11, 2026-12-23: a handful of houses in
 * open fields): a bus shelter by the junction, the cottage's garage and its log store, a joiner's workshop behind the
 * shop, a hen house below the farm, a pump house by the road and an open steel shelter of bales over the barn. One of
 * each, none like another, each drawn as one mesh and joined to the road, a yard or a fence by its own path.
 */
namespace IronveilMapHamlet
{
	/**
	 * Lays them out, each where its ground is still free (a line in the log says which was not). RoadYAt: the road's
	 * middle (map metres north) at a map x. MergeRoot: where their meshes are saved. ShopDoor and ShopHalf: the corner
	 * shop's door on its front wall, facing south, and half that wall's width (metres), whose forecourt is laid here too.
	 */
	void Build(FIronveilMapKit& Kit, const FString& MergeRoot, const FVector2D& ShopDoor, double ShopHalf, TFunctionRef<double(double)> RoadYAt);
}
