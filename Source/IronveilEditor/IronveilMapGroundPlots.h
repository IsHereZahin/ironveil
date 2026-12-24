#pragma once

#include "CoreMinimal.h"

/**
 * The open land round the hamlet as a farm leaves it (gate gaps 1 and 4, 2026-12-24: one lawn from the road to the wood):
 * plots 25 to 45 m across, each with a ground of its own, parted by banks, ditches, a baulk and steps in the land, no two
 * edges alike; and the lanes and paths that lead between them to every door, gate and wood. What stands on the edges is
 * built elsewhere (the old hedges and the cover in IronveilMapSlice, the fences with the buildings).
 */
namespace IronveilMapPlots
{
	/** What the plots make of the ground at a map point. */
	struct FLand
	{
		/** Dug out of the land or heaped on it (cm). */
		double Carve = 0.0;
		/** 1 in a wheel rut or on the tread of a path, where nothing grows and nothing is set down. */
		double Trodden = 0.0;
		/** Bare earth, trodden ways included (0 to 1). */
		double Earth = 0.0;
		/** How thick rank grass stands, knee high at most (0 to 1): at the foot of the hedges and fences and in the ditches, nowhere else. */
		double Stand = 0.0;
		/** Drier than the common turf, or below 0 greener. */
		double Dry = 0.0;
		/** Wet ground: a ditch's bottom, a wallow, the ruts (0 to 1). */
		double Damp = 0.0;
		/** Loose hay and straw left lying (0 to 1; the fields' stubble, which shows its rows from 0.76 up, is not in it). */
		double Straw = 0.0;
		/** How little of the Long Field's stubble there is here: 1 on the baulk that parts it. */
		double Unsown = 0.0;
		/** 1 on a plot's edge, gone 3 m from it: where stones and trunks have been thrown. */
		double Edge = 0.0;
		/** 1 inside a plot of any kind: no thicket gets up there and no stone is left lying, they are on its edges. */
		double Plot = 0.0;
		/** Inside the High Field's wet ditch, bed and sides (0 to 1): a green hollow half a metre deep, where nothing is set down. */
		double Wet = 0.0;
		/** 1 inside a plot that is mown, dug or grazed, where the turf never grows rank; inside the hay meadows, where bales lie; and on the dug ground and the young corn. */
		double Kept = 0.0;
		double Hay = 0.0;
		double Dug = 0.0;
		/** How charred the ground is: 1 burnt black, less where the heat only killed the grass. */
		double Burnt = 0.0;
	};

	/** Where the burnt-out saloon stands (map metres) and which way it faces: the ground is scorched to its outline. */
	inline const FVector2D WreckAt(812.0, 697.0);
	inline constexpr float WreckYaw = 64.f;

	/** The land at a map point; the last point asked for is remembered on each thread, as the callers ask for its parts one by one. */
	const FLand& At(const FVector2D& P);

	/** What a man can crouch behind (map metres), the muck heap by the plough's track, and the old pit in the corn he can crouch in: earth, so no mesh stands there, but cover like any other. */
	const TArray<FBox2D>& Heaps();

	/** Every lane and path as it lies on the ground, a point every 8 m or so (map metres): the lanes first, then the paths. */
	TArray<TArray<FVector2D>> Ways();
}
