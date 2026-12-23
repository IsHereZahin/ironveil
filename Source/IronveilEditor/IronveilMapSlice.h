#pragma once

#include "CoreMinimal.h"
#include "IronveilMapGeography.h"

struct FIronveilMapPlace;

class FIronveilMapKit;

/**
 * Brackenford, the one-place vertical slice (owner's order, 2026-12-21; Local\Design\Vertical_Slice_Plan_2026-12-21.md):
 * a farm hamlet where a country road meets a farm track, on a valley side rising to a wood edge, refined to shipped
 * quality before that standard spreads to the full map.
 *
 * Round 1 is the junction corner: the country road and its T-junction, the shop with the flat over it, the farmhouse in
 * its walled yard, a fence run and the mouth of the track, the trees, the wood edge and the water tower on the skyline.
 *
 * Only the layout lives here. Everything in it is made by the shared builders (the Kit, the buildings, the fence runs,
 * the trees, the geography), so every fix made for the slice reaches the full map when it is regenerated.
 */
namespace IronveilMapSlice
{
	/** The slice's middle (map metres): the heightfield's frame is the island's, the slice sits in its middle. */
	inline const FVector2D Center(750.0, 750.0);

	/** The share of its open land under grass: farmland, grassed nearly all over, unlike the island's patchy meadows. */
	inline constexpr double MeadowShare = 0.92;
	/** The share of it grown long and going to seed, deep enough to hide a crouching player. */
	inline constexpr double TallShare = 0.25;
	/**
	 * The standing wheat: about 0.9 to 1.6 m tall and close enough to hide a crouching player a couple of metres in
	 * (slice reviews 4 and 5, 2026-12-22: knee-to-waist high and see-through), against the island paddy's 0.7 to 1.2 m.
	 * About 2.75 stools a square metre along its edges, so they hide the crop's body behind them, and under half that
	 * inside, where the body fills it (slice review 6: the whole band at full density cost about 330,000 triangles of a
	 * phone's 400,000; now about 190,000).
	 */
	inline constexpr double GrainScale = 1.35;
	inline constexpr double GrainDensity = 1.45;

	/** The square players move in (map metres); the rest of the heightfield is backdrop. */
	FBox2D PlayableArea();

	/** The ground: the valley side and the hills round it, the country road, the side road and the track, the pads. */
	FIronveilMapGeography::FFlatGround Ground();

	/** Everything standing on it: buildings, walls and fences, yards, trees, power lines, spawn points and loot. */
	void Build(FIronveilMapKit& Kit);

	/** How much of a wood's floor at Metres is a sunlit glade, 0 to 1: grass there, not leaves. */
	double Glade(const FVector2D& Metres);

	/** Its parts by name, for the map's labels and for saying where a player is: each at a spot beside its building. */
	TArray<FIronveilMapPlace> Places();

	/** Where the first player starts (map metres) and which way they look (world yaw). */
	FVector2D StartSpot();
	float StartYaw();
}
