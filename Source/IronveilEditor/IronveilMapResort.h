#pragma once

#include "CoreMinimal.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;

/**
 * Blossom Bay, the resort on the west island's beach: the hotel facing the sunset, cottages along the sand, a drained
 * pool on its deck, a beach bar, a lifeguard tower, umbrellas and loungers, boats and a jetty, and a small garden
 * with stone lanterns and a pavilion among the island's cherry, maple and pine trees.
 */
namespace IronveilMapResort
{
	void Build(FIronveilMapKit& Kit);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
