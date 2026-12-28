#pragma once

#include "CoreMinimal.h"
#include "IronveilMapBunker.h"

/**
 * The aircraft bunker's second place, a small map of its own beside the asset showcase (/Game/Maps/Dev/L_BunkerShowcase): turned by 135
 * degrees, its strip falling with the land, its front away from the sun. It is set down by the same calls as on Brackenford
 * (IronveilMapBunker), on bare meadow, so whatever is wrong here is the bunker's own fault and not the map's. Not among the showcase's
 * rows: it wants land that is cut, heaped and played on, which a map has on one stretch of its square alone, and there the rows stand.
 */
namespace IronveilMapBunkerShowcase
{
	const IronveilMapBunker::FSite& Bunker();
	/** The players' land (map metres). */
	FBox2D PlayableArea();
	/**
	 * The squares its ground is drawn over, finely and coarsely round that: Brackenford's own two. The ground's slow noises are painted
	 * into one texture for all small maps (IronveilMapGround::PaintNoise), which any other square would paint anew and shift on Brackenford.
	 */
	FBox2D PaintedSquare();
	FBox2D CountryArea();
	FIronveilMapGeography::FFlatGround Ground();
}
