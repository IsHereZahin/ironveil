#pragma once

#include "CoreMinimal.h"

class FIronveilMapKit;
struct FIronveilMapPlace;
struct FIronveilShowcaseItem;

/**
 * Places on the middle's high points (2026-11-13): Signal Hill's crest west of the palace and the Lookout spur's end
 * south of it, so taking a height is worth the climb and a squad on top can be fought from cover on its flanks. Each
 * is its own design, built once:
 * - Signal Hill's relay station: a two-floor equipment building with a roof terrace over the whole middle of the map,
 *   its generator shed, a big dish on its plinth, a cable drum and a fuel tank, inside a low concrete wall broken open
 *   on every side;
 * - Lookout Hill's gun post: a six-sided pillbox with its door on one side and a firing slit in each of the other five,
 *   an old coastal gun in its round pit, and a walled trench between the two, entered past the pillbox's corner;
 * - the north-east summit's timber camp (2026-12-14, after the user's reference picture): a trodden yard with piles of
 *   sawn pine logs, stumps up the slope behind, and a log-post shelter under a rusted tin roof on the knoll, pines
 *   along the crest.
 */
namespace IronveilMapHilltops
{
	void Build(FIronveilMapKit& Kit);
	/** Their names on the map. */
	void AddPlaces(TArray<FIronveilMapPlace>& Places);
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);
}
