#pragma once

#include "CoreMinimal.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;
struct FIronveilMapPlace;

/**
 * The Bengal Delta's story, told by what lies about: a cyclone's surge came in from the sea, the delta was evacuated
 * and the army held the roads. So a coaster lies stranded far up the fields, a relief helicopter came down south of
 * Old Town, the south of Old Town is in ruins, the evacuation traffic stands abandoned on the coast road, power poles
 * lean or lie where the wind left them, boats lie in the paddies, and checkpoints and a relief camp mark the army's
 * cordon. Landmarks (a clock tower, a lighthouse, a radio mast, a water tower) make every part of the map easy to name.
 * Open ground gets cover (outcrops, broken walls, pump houses, fallen trees, haystacks, wrecks), spaced apart so the
 * fields stay open between them.
 */
namespace IronveilMapStory
{
	/** Everything above that stands outside the places, after the places and before the trees and spawns. */
	void Build(FIronveilMapKit& Kit);

	/**
	 * A building wrecked by the storm: broken walls at uneven heights with gaps, a fallen slab and heaps of rubble
	 * (cover and a way in from every side). Centre in the metres of the place being built; sizes in cm.
	 */
	void Ruin(FIronveilMapKit& Kit, const FVector2D& CenterMetres, float Yaw, float Width, float Depth, int32 Seed);

	/** Old Town's clock tower in the middle of its square (the square's centre, in the place's metres). */
	void ClockTower(FIronveilMapKit& Kit, const FVector2D& CenterMetres);

	/** The landmarks' names for the map (minor labels), world space. */
	void AddPlaces(TArray<FIronveilMapPlace>& Places);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

	/** What stands by the roads on the map, by the showcase's roads: power poles along them and a checkpoint near Near. */
	void AddShowcaseRoadside(FIronveilMapKit& Kit, const FVector2D& Near);

}
