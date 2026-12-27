#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "Misc/PackageName.h"

class FIronveilMapKit;
class FIronveilMeshBuilder;
class UStaticMesh;

/**
 * What the airfield's files share (IronveilMapAirfield, its Paving and Land). Places are in metres in the
 * level's own space, X north and Y east, as on a plan; the sizes of things are in cm, as everywhere in the kit.
 */
namespace IronveilMapAirfieldDetail
{
	/** What is made for the airfield alone. */
	inline constexpr const TCHAR* AirfieldRoot = TEXT("/Game/Maps/Airfield");

	/** The runway, by its middle line, and the taxiway from it to the apron. */
	inline constexpr double RunwayMiddle = IronveilDeparture::RunwayX / 100.0;
	inline constexpr double RunwayHalf = IronveilDeparture::RunwayHalfWidth / 100.0;
	inline constexpr double RunwayEnd = IronveilDeparture::RunwayHalfLength / 100.0;
	inline constexpr double TaxiHalf = 9.0;
	/** The concrete: round the waiting place and the stand, wide enough for the transport's wings as it swings round, and before the hangar. */
	inline const FBox2D Apron(FVector2D(-30.0, -50.0), FVector2D(55.0, 35.0));
	inline const FBox2D Forecourt(FVector2D(-34.0, 34.0), FVector2D(-14.0, 40.4));
	/** The road from the gate meets the apron along this line, so wide to each side. */
	inline constexpr double RoadY = -40.0;
	inline constexpr double RoadHalf = 2.75;
	/** The paving runs on this far past its edge, and breaks up into gravel there. */
	inline constexpr double PavingRim = 0.5;
	/** How much lower than the paving the grass lies (cm). */
	inline constexpr double TurfDrop = 6.0;

	/**
	 * The transport's way from the runway to its stand, which the yellow line and its wheels' tracks follow: off the runway
	 * round one bend, down the taxiway, round another, and straight on to the stand (FArrival in IronveilDeparture.cpp).
	 */
	struct FWayIn
	{
		static constexpr double TurnRadius = 25.0;
		static constexpr double SwingRadius = 8.0;
		static constexpr double Straight = 3.0;

		FVector2D Stand;
		FVector2D Nose;
		/** The bends' middles, and the taxiway's middle line (Y) between them. */
		FVector2D SwingMiddle;
		FVector2D TurnMiddle;
		double TaxiY = 0.0;

		FWayIn();
		/** How far from the line a place on the ground is. */
		double DistanceTo(const FVector2D& At) const;
	};
	const FWayIn& WayIn();

	/** The land over the level's flat ground (cm) at a place: 0 all over the airfield, hills round its edge; and which way it slopes. */
	double LandHeight(const FVector2D& At);
	FVector3f LandNormal(const FVector2D& At);
	/** The same as the grass is drawn: cut into coarse triangles, which a road or a tree must stand on. */
	double DrawnLand(const FVector2D& At);

	/** A slow noise from 0 to 1 over the ground, its lumps about Size metres across. */
	double Patches(const FVector2D& At, double Size, int32 Seed);

	/** A place along an edge that runs out into the grass, and the step from it for a metre's distance: longer in a corner. */
	struct FVergePoint
	{
		FVector2D Edge;
		FVector2D Out;
	};
	/**
	 * Places along a line of edges, a Step apart at most, with the grass to its left hand as X is ahead and Y right (a paving
	 * gone round clockwise on a plan). The first and the last point only say which way the edge comes and goes.
	 */
	TArray<FVergePoint> VergeAlong(const TArray<FVector2D>& Line, double Step);
	/**
	 * Gravel along an edge, thinning out into the grass, in the land's own look: from under the paving's rim down under the
	 * turf, Wide times 3.3 m across. LevelAt is the paving's height there, over the flat ground (cm).
	 */
	void AddVerge(FIronveilMeshBuilder& Mesh, int32 Section, const TArray<FVergePoint>& Points, double Wide, TFunctionRef<double(const FVector2D&)> LevelAt);

	/** The colour a vertex carries for a thing painted (linear) R, G, B in the white paint's look, whose own shade is taken out of it. */
	FLinearColor Painted(float R, float G, float B);

	/** A saved asset of the slice's; null, and an error in the log, where it is missing. */
	template <typename T>
	T* LoadSaved(const FString& Package)
	{
		T* const Asset = LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), *Package, *FPackageName::GetShortName(Package)));
		if (!Asset)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Airfield: %s is missing. Make the slice first (-SliceOnly)."), *Package);
		}
		return Asset;
	}

	/** Runway, taxiway and apron with the gravel round them, solid; and the lamps along their edges. */
	UStaticMesh* BuildPaving(const IronveilMapArt::FLibrary& Art);
	UStaticMesh* BuildLamps(const IronveilMapArt::FLibrary& Art);

	/** The grass of the airfield and the land beyond, the road and the track, each in the level's own space and none solid. False on failure. */
	bool BuildLand(const IronveilMapArt::FLibrary& Art, TArray<UStaticMesh*>& Out);
	/** The trees, near ones and pictures of far ones, and the far hills. False on failure. */
	bool AddLand(FIronveilMapKit& Kit);
}
