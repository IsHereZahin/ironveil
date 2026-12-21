#pragma once

#include "CoreMinimal.h"
#include "IronveilMapGeography.h"

struct FIronveilShowcaseItem;

class FIronveilMapKit;
class FIronveilMapGeography;
class UStaticMesh;
class UMaterialInterface;
struct FIronveilMapPlace;

/**
 * The Bengal Delta's places (Local/Design/Bengal_Delta_Map_Spec.md), all generated: the village, the cantonment, the
 * brick fields and garment factory, the Sundarbans, the tea gardens, Old Town and its covered bazaar, the fort, the
 * ship-breaking yard, the port, the sea beach and the Big Bridge; then road markings, trees and crops, the barrier
 * round the playable area, spawn points and loot.
 */
namespace IronveilMapPlaces
{
	void Build(FIronveilMapKit& Kit);

	/** The names shown on the map, with where each place is (world space). */
	TArray<FIronveilMapPlace> Places();

	/**
	 * Each road's surface as a mesh following the ground, with where to place it: the highway marked, the local roads and
	 * streets plain worn asphalt, the tracks earth. Each is saved as PackagePrefix and its number.
	 */
	bool BuildRoadMeshes(const FIronveilMapGeography& Geography, UMaterialInterface* Highway, UMaterialInterface* Local, UMaterialInterface* Track,
		TArray<IronveilMapTerrain::FTile>& OutMeshes, const FString& PackagePrefix = TEXT("/Game/Maps/BengalDelta/Roads/SM_BD_Road_"));
	/** Painted crossings over each town street where it meets another road, a few metres back from the junction. */
	void BuildCrosswalks(FIronveilMapKit& Kit);
	/** Its reusable objects, for the asset showcase (IronveilMapShowcase). */
	void AddShowcaseItems(TArray<FIronveilShowcaseItem>& Out);

}
