#pragma once

#include "CoreMinimal.h"

class FIronveilMapKit;

namespace IronveilMapScans
{
	struct FLibrary;
}

/**
 * What farming left standing on Brackenford's open land (gate 1, 2026-12-23: fields with no fence, wall or structure in
 * them): a stock pen with its trough, the corner of a brick building long gone, a silage clamp, a railway van put down as a
 * field shelter, a trough at a standpipe, the old fences between the plots, the wall and sheeting behind the hut, and the
 * farmyard's cart, saw horse and churns. One of each, none like another.
 */
namespace IronveilMapFarmland
{
	/** Lays them out, each where its ground is still free (a line in the log says which was not). MergeRoot: where their meshes are saved. */
	void Build(FIronveilMapKit& Kit, const FString& MergeRoot, const IronveilMapScans::FLibrary& Scans);
}
