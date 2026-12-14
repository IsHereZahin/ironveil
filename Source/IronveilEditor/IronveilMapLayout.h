#pragma once

#include "CoreMinimal.h"

/**
 * Where the Bengal Delta's places stand on the map: a compact, roughly round island about 1.2 km across in the sea, one
 * landmass low in the west and along the shores, mid ground over the middle (Signal Hill's crest, the palace's rise, Old
 * Town's plateau, the Lookout spur) and high in the east (a ridge along the coast, the north-east summit), and a small
 * island in the west cut off by a deep river. Each place stands at the height of the land there. Each place's builder
 * (IronveilMapPlaces) and the ground made for it are written in the coordinates of its own design; the place is moved
 * onto the map whole, by its shift, so its streets and buildings keep their sizes and layout.
 */
namespace IronveilMapLayout
{
	// Shifts from the places' designs to the map (map = design + shift).
	inline const FVector2D Village(290.0, -140.0);
	inline const FVector2D Cantonment(380.0, -168.0);
	inline const FVector2D BrickFields(65.0, -430.0);
	/** The Sundarbans on the middle of the south coast (since 2026-12-12, where the ship-breaking yard stood before). */
	inline const FVector2D Sundarbans(395.0, -225.0);
	inline const FVector2D TeaGardens(-352.0, -517.0);
	inline const FVector2D OldTown(-186.0, -550.0);
	/** The fort, on the saddle of the eastern upland above Old Town. */
	inline const FVector2D Fort(-318.0, -390.0);
	/**
	 * The ship-breaking yard on the south-west beach (since 2026-12-12, where the Sundarbans stood before), and the port
	 * on the south-east coast.
	 */
	inline const FVector2D ShipYard(-680.0, -57.0);
	inline const FVector2D Port(-360.0, -63.0);

	/** The middle of the map: the abandoned palace on its raised concrete ground. */
	inline const FVector2D PalaceCenter(750.0, 760.0);
	/** The resort on the west island's beach. */
	inline const FVector2D ResortCenter(205.0, 760.0);
	/** The stone quarry cut into the upland's southern flank. */
	inline const FVector2D QuarryCenter(1240.0, 540.0);
	/** The lighthouse on the west island's northern point. */
	inline const FVector2D LighthouseCenter(255.0, 1022.0);
	/** Signal Hill west of the palace, the relay station on its flat top. */
	inline const FVector2D SignalHillCenter(560.0, 700.0);
	/** Lookout Hill south of the palace, the old gun post on its top. */
	inline const FVector2D LookoutHillCenter(850.0, 525.0);
	/** The timber camp on the north-east summit: its yard on the summit's west shoulder, its shelter on the knoll above. */
	inline const FVector2D TimberCampCenter(1236.0, 1040.0);
	inline const FVector2D TimberCampShelter(1251.0, 1054.0);
	/**
	 * Old Town's garden, in the town's design (map = design + OldTown): the lot between the bank's back and the guest
	 * house's, from the street west of it to the street east of it. Its lawn is the one ground in town where grass grows
	 * (IronveilMapFoliage).
	 */
	inline const FVector2D TownGardenCenter(1225.0, 1234.5);
	inline const FVector2D TownGardenHalf(18.4, 24.0);
	/**
	 * The dry hillside (map metres): the Lookout spur's sun-facing south flank, from above the ring road's arc up to the
	 * crest east of the gun post. Its grass is burnt toward straw and its ground broken by pale earth (the terrain and
	 * grass materials, the ground's weights: FIronveilMapGeography::DryHillsideWeight), with bedrock, boulders and groups
	 * of trees along the crest (IronveilMapHilltops).
	 */
	inline const FVector2D DryHillsideCenter(920.0, 493.0);
	inline const FVector2D DryHillsideHalf(72.0, 58.0);
	/**
	 * Redbrick Lane (map metres): a hamlet of brick houses up a street off the main road, on the ridge's west flank
	 * between Old Town and the fort, the police post at its foot. Each house on its own terrace cut into the slope
	 * (FIronveilMapGeography's levelled ground), the store's forecourt where the lane ends, a great tree on the green
	 * beside it and birches along the slope above (IronveilMapCompounds).
	 */
	inline const FVector2D RedbrickLaneCenter(1172.0, 724.0);
	inline const FVector2D RedbrickLaneHalf(60.0, 50.0);

	/** The square the map's picture and its minimap show (map metres): the island with a little sea round it. */
	inline const FVector2D ViewMin(100.0, 100.0);
	constexpr double ViewSize = 1300.0;

	/** A point of the design, moved by its place's shift. */
	inline FVector2D On(const FVector2D& Shift, const FVector2D& Design) { return Design + Shift; }
}
