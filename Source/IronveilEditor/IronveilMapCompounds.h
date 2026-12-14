#pragma once

#include "CoreMinimal.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;

/**
 * The small places between the big ones, each with a reason to be where it is and a road or track to it, so no stretch
 * of the map is empty country and there is always cover and some loot within reach on a rotation:
 *  - the bridge market at the Big Bridge's east end (a fuel station, stalls, a bus stop) where the coast road meets
 *    Old Town's main street;
 *  - farmsteads by their paddies (a house of its own design, a cattle shed or barn, haystacks, a yard wall, a tube
 *    well, a grove), north-west and west of the village, south of the Padma, and east and south-east of Old Town;
 *  - the rice mill and its ghat on the lower river, the Jamuna ghat with its footbridge, the fishing hamlet on the
 *    east beach, the clinic on the road north of Old Town, the police post on its road east, and Redbrick Lane's brick
 *    houses up their street from it, each on its own terrace;
 *  - where roads end, what they lead to: the launch ghat at the river end of Old Town's cross street, the ship-breaking
 *    yard's loading apron, and the town's football ground between Old Town and the coast road.
 * Built in map metres (no place shift), each on the levelled ground FIronveilMapGeography keeps for it.
 */
namespace IronveilMapCompounds
{
	void Build(FIronveilMapKit& Kit);

	/** The raised earth bunds between every field's plots, and the straw stack on the west field's harvested plot. */
	void BuildPaddyPaths(FIronveilMapKit& Kit);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
