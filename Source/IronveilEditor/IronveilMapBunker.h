#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "IronveilMapGeography.h"

class FIronveilMapKit;
class UMaterialInterface;
class UStaticMesh;
class UWorld;

namespace IronveilMapScans
{
	struct FLibrary;
}

/**
 * Sets the aircraft bunker (IronveilBunkerModel, AIronveilAircraftBunker) down on a small map: any place, any way round, any strip.
 * A map does so in four steps, each where it makes that part of itself:
 *
 *   Lay        in its ground: the hill grows out of the land, apron and strip lie on even ground, nothing of the fields runs under them;
 *              the log says whether the place suits it, and if not, why
 *   Claim      first of all it builds: nothing else is set down there; the ways over and round it for the walk check; three starts;
 *              what lies in its hall
 *   BuildStrip once its ground is saved: the strip, made for the way the land rises there, and the fringe of earth and grass the land lays
 *              over the paving's edge all round
 *   Place      in its level: the actor with its meshes, the hill in the land's own material
 *
 * The bunker's space is the actor's (cm; here in metres): 0 the middle of the threshold, on the floor; X out of the gate, Y to the
 * right of whoever walks out.
 */
namespace IronveilMapBunker
{
	/** Half the strip's width (m), with the earth that is washed over its rim. */
	inline constexpr double StripHalf = 12.45;

	struct FSite
	{
		/** What the players call it. */
		const TCHAR* Name;
		/** The middle of its threshold (map metres), the way out of the gate (world yaw) and the floor's height (world cm). */
		FVector2D Mouth;
		float Yaw;
		double Level;
		/** How the strip rises beyond the level apron: height for length, below 0 where it falls. */
		float StripRise;
		/** How far out of the gate (m) the barrier closes the strip: before the end of the land the players reach. */
		double BarrierAt;

		FVector2D ToLocal(const FVector2D& Map) const;
		FVector2D ToMap(const FVector2D& Local) const;
		/** The same place as the match's start works with it. */
		FIronveilDepartureSite InWorld() const;
	};

	/** The last thing done to a small map's ground: it takes over what the ground is made of wherever the bunker lies. Players is the land they reach. */
	void Lay(FIronveilMapGeography::FFlatGround& Ground, const FSite& Site, const FBox2D& Players);

	void Claim(FIronveilMapKit& Kit, const FSite& Site);

	/** Beside these steps, for a map that has the scans: low bushes round the hill's rear foot, which alone ran out into the meadow as a bare cone. */
	void Bushes(FIronveilMapKit& Kit, const IronveilMapScans::FLibrary& Scans, const FSite& Site);

	/** How far a point (map metres) lies from the strip and from the way the aircraft climbs out over beyond it: nothing tall stands near. */
	double FlightGap(const FSite& Site, const FVector2D& Map);

	/** The edge of all that is paved, once round it (m, the bunker's space), from beside the gate over the players' side and the strip's end back to it. */
	TConstArrayView<FVector2D> PavingEdge();

	UStaticMesh* BuildStrip(const FIronveilMapGeography& Ground, const FSite& Site, const FString& PackageName);

	/** False when a part of it is missing, which the log names. */
	bool Place(UWorld& World, const FSite& Site, UMaterialInterface* Land, UStaticMesh* Strip, const FString& Folder);
}
