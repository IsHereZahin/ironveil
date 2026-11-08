#pragma once

#include "CoreMinimal.h"
#include "IronveilMapGeography.h"
#include "Templates/Function.h"

class FIronveilMapKit;
struct FBuildingSpec;

/**
 * One reusable object for the asset showcase (/Game/Maps/Dev/L_AssetShowcase). Its Build calls the same builder the
 * map calls, so an object changed and approved in the showcase is the object that stands everywhere on the map.
 */
struct FIronveilShowcaseItem
{
	/** The section it stands in: a row (or rows) of its own, sections in the order they are first named. */
	FString Section;
	FString Name;
	/** Its footprint in metres: along its row (map X) and front to back (map Y). */
	FVector2D Size = FVector2D(4.0, 4.0);
	/** Builds it with its middle at Center (map metres on the showcase's flat ground), its front toward the walk south of it. */
	TFunction<void(FIronveilMapKit& Kit, const FVector2D& Center)> Build;
};
using FIronveilShowcaseList = TArray<FIronveilShowcaseItem>;

namespace IronveilMapShowcase
{
	/** The showcase's front faces south, toward the walk in front of each row (map yaw, as FBuildingSpec::Yaw). */
	inline constexpr float FaceWalk = -90.f;

	/** While one is in scope, every building the map raises from a spec of its own is recorded for the showcase. */
	struct FScopedRecording
	{
		FScopedRecording();
		~FScopedRecording();
	};
	/** While one is in scope, the buildings raised belong to a bigger object (a house design, the palace) and are not recorded. */
	struct FScopedPartOf
	{
		FScopedPartOf();
		~FScopedPartOf();
	};
	/** Called by IronveilMapBuild::Building for every building it raises. */
	void RecordBuilding(const FBuildingSpec& Spec, const FString& Name);
	/** Whether a building raised now is part of a bigger object (FScopedPartOf): counted with it, not on its own. */
	bool IsPartOfBigger();

	/** Where everything stands: the items' middles, the ground and roads under them, where a player starts. */
	struct FPlan
	{
		struct FPlaced
		{
			int32 Item = INDEX_NONE;
			FVector2D Center = FVector2D::ZeroVector;
		};
		TArray<FPlaced> Placed;
		/** The rows' walks in front of them (map metres, min and max corners). */
		TArray<FBox2D> Walks;
		/** The section headers: a coloured band at the west end of each section's first row. */
		TArray<TPair<FBox2D, int32>> Headers;
		FIronveilMapGeography::FFlatGround Ground;
		/** Clumps of each kind of ground cover (map metres), one patch per IronveilMapFoliage::ECover. */
		TArray<TArray<FVector2D>> CoverPatches;
		FBox2D Bounds = FBox2D(ForceInit);
		FVector2D Spawn = FVector2D::ZeroVector;
	};

	/** Every reusable object, gathered from each builder's file, and the buildings the map recorded. */
	FIronveilShowcaseList Items();
	/** Lays the items out in rows by section, and the road section south of them. */
	FPlan Lay(const FIronveilShowcaseList& Items);
	/** Raises the ground, the walks and every item on a kit standing on the plan's flat ground. */
	void Build(FIronveilMapKit& Kit, const FPlan& Plan, const FIronveilShowcaseList& Items);
}
