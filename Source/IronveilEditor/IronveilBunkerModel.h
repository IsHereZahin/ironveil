#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;
class UStaticMesh;

/**
 * Brings in the aircraft bunker modelled by Tools/BuildBunker.py, all under /Game/World/Bunker:
 *
 *   SM_Bunker          hill, portal, hall, everything on and before it and the apron: six draws near, five and four further off
 *   SK_Bunker_Gate     the four leaves and the two small doors on six bones straight under the root, each at its own place shut
 *   SM_Bunker_Lamps    the glow of its lamps, and what they leave in the damp slabs
 *   SM_Bunker_Rails    never drawn: the bodies that stop a player and nothing else
 *   SM_Bunker_Barrier  what closes the strip where a map's land ends
 *
 * Each has three levels, changing at 100 and 250 m. AIronveilAircraftBunker puts them together; IronveilMapBunker sets it down.
 *
 *   python Tools/BuildBunker.py (when the model changes), then
 *   UnrealEditor-Cmd.exe Ironveil.uproject -run=IronveilItems -Sheet=Bunker -unattended -nullrhi
 */
namespace IronveilBunkerModel
{
	inline constexpr TCHAR Root[] = TEXT("/Game/World/Bunker");

	/** The hill's place among SM_Bunker's materials. It has none of its own: it is given that of the land it is put into. */
	inline constexpr int32 HillSlot = 3;
	/** The paving's, which the strip is laid in as well. */
	inline constexpr int32 PavingSlot = 5;
	/**
	 * How steep the hill's turf looks to the light, as a share of its true slope. Its far side falls away more steeply than the sun stands, and
	 * lay there without any light of it: from above a pit in the meadow, and on the ground a slope on which nobody was seen (2026-12-28).
	 */
	inline constexpr float TurfGentle = 0.5f;

	bool Build();

	/** One of the asset's meshes as saved, or null, which the log says. */
	UStaticMesh* LoadPart(const TCHAR* Name);
	USkeletalMesh* LoadGate();

	/** A way a player goes over or round the bunker, in its own space (cm). A place at OnTheLand or under it lies on the land there. */
	struct FWay
	{
		FString Name;
		TArray<FVector> Places;
	};
	inline constexpr double OnTheLand = -9000.0;
	bool ReadWays(TArray<FWay>& Out);

	/** The hill's turf: its heights and what it is made of, for whatever is laid or grows on it. */
	struct FTurf
	{
		struct FCorner
		{
			/** In the bunker's space (cm). */
			FVector3f Place;
			/** 0 to 1 each: green to dry; open earth; stones in it. */
			float Dry;
			float Earth;
			float Stony;
		};
		TArray<FCorner> Corners;
		/** Three corners each. */
		TArray<int32> Triangles;
	};
	bool ReadTurf(FTurf& Out);
}
