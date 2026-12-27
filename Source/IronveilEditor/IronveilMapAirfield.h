#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"

class FIronveilMapKit;
class UStaticMesh;

/**
 * Harrow Airfield, the small forward airstrip a match opens on (/Game/Maps/L_Airfield): streamed in far beyond the match's
 * land (AIronveilDepartureScene) and lit by the match's own level. All its places are those of Drop/IronveilDeparture.h, in
 * the level's own space: world X north, world Y east, the flat ground GroundHeight up, the runway along Y at RunwayX.
 */
namespace IronveilMapAirfield
{
	/** The slice's art the airfield is made from, as it was last saved, so making it changes nothing of the maps; false where a piece is missing. */
	bool LoadArt(IronveilMapArt::FLibrary& Out);

	/** A mesh of the level's own ground. Each lies where it belongs with its origin at the level's. */
	struct FGround
	{
		UStaticMesh* Mesh = nullptr;
		bool bSolid = false;
	};

	/** The ground: runway, taxiway and apron, solid, with their lamps, and the grass, the road and the hills round them. False on failure. */
	bool BuildGround(const IronveilMapArt::FLibrary& Art, TArray<FGround>& Out);

	/** What stands on it: the trees round it, and the unseen walls round the waiting players. False on failure. */
	bool Build(FIronveilMapKit& Kit);
}
