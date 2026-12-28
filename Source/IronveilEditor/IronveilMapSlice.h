#pragma once

#include "CoreMinimal.h"
#include "IronveilMapGeography.h"

struct FIronveilMapPlace;

class FIronveilMapKit;

namespace IronveilMapBunker
{
	struct FSite;
}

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
	 * How far south the players' land runs (map y): 5 m past the apron of the aircraft bunker, whose barrier closes the strip there.
	 * The land itself goes on as before, painted and planted.
	 */
	inline constexpr double SouthEnd = 512.0;

	/** The land players move in (map metres): the square and what lies south of it as far as SouthEnd; the rest of the heightfield is backdrop. */
	FBox2D PlayableArea();
	/** The square round the hamlet, whose ground is painted in the finer pair of textures (map metres). */
	FBox2D PaintedSquare();
	/** The square the map's picture shows (map metres), all of the players' land in it: 400 m, eight squares of its grid of 50 m each. */
	FBox2D PictureSquare();
	/** What the players see round it from the air near enough to tell a ditch or a gate (map metres): the ground's coarser pair of textures lies over it. */
	FBox2D CountryArea();

	/** The aircraft bunker in the fields south of the pasture, its gate to the south. */
	const IronveilMapBunker::FSite& Bunker();

	/** The ground: the valley side and the hills round it, the country road, the side road and the track, the pads. */
	FIronveilMapGeography::FFlatGround Ground();

	/** Everything standing on it: buildings, walls and fences, yards, trees, power lines, spawn points and loot. */
	void Build(FIronveilMapKit& Kit);

	/** How much of a wood's floor at Metres is a sunlit glade, 0 to 1: grass there, not leaves. */
	double Glade(const FVector2D& Metres);

	/** How bright the ground is by what is done on it, 1 in the open: darker in a ditch, along a hedge's foot and in the tractor's lines over a field. */
	double GroundLight(const FVector2D& Metres);

	/** Its parts by name, for the map's labels and for saying where a player is: each at a spot beside its building. */
	TArray<FIronveilMapPlace> Places();

	/** Where the first player starts (map metres) and which way they look (world yaw). */
	FVector2D StartSpot();
	float StartYaw();
}
