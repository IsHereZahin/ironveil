#pragma once

#include "CoreMinimal.h"
#include "IronveilMapGeography.h"

class AIronveilGroundCover;
class FIronveilMapKit;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;

/**
 * A small map's ground close up (2026-12-23, Local\Design\Mood_Map_Tracks_2026-12-23.md, gaps G5, G6, G12, G15, G16): the
 * photographed layers its terrain is blended from, the card grass that grows on it, the crop and the stubble, and its
 * roads with their kerbs, gravel shoulders and wheel ruts.
 *
 * Its textures are composed from CC0 scans by Tools\BuildGroundTextures.py into Local\Sources\Ground, which is not in the
 * repository: where that folder is missing the copies saved under ArtRoot are used, so the map builds anywhere.
 */
namespace IronveilMapGround
{
	/** The terrain material's second ground texture (FIronveilMapGeography::FineMix), beside IronveilMapArt::TerrainGroundDetail. */
	inline constexpr const TCHAR* TerrainGroundMix = TEXT("TerrainGroundMix");
	/** What BuildGroundDetail adds to the ground texture's package name for the mix. */
	inline constexpr const TCHAR* MixSuffix = TEXT("_Mix");
	/** The terrain's look over a small map, which its roads' shoulders and tracks wear too. */
	inline constexpr const TCHAR* TerrainLook = TEXT("/Game/Maps/Slice/MI_Brackenford_Terrain");

	/**
	 * M_SL_Ground: dry and green turf, bare earth, gravel, fallen leaves, needles, chaff and moss, each a photographed layer with
	 * its relief, blended by height so stones and tufts stand out of what lies between them; no layer repeats in sight.
	 * It takes the parameters of the island's detail terrain (IronveilMapArt::MakeGroundDetailInstance) and the mix.
	 */
	UMaterialInterface* BuildTerrainMaterial(UTexture2D* Macro, UTexture2D* NoDetail);

	/** The ground cover's meshes: two of short grass, tall grass, weeds and fallen leaves, in ECover's order, then the second short grass and the rough grass. */
	bool BuildCover(TArray<UStaticMesh*>& OutMeshes);
	/** A clump of long grass gone to straw, 1 to 1.3 m tall. */
	UStaticMesh* BuildStraw();
	/** A stool of standing wheat, about a metre tall, with its ears seen from above. */
	UStaticMesh* BuildWheat();
	/** Six tufts of cut stubble in two short rows along the mesh's X. */
	UStaticMesh* BuildStubble();
	/**
	 * The roots of a tree whose trunk is TrunkRadius cm thick at its foot, running out over the ground and into it: half
	 * round, mossy on top, in the bark named (MI_BD_Bark_<Bark>). Laid on the ground's slope round the trunk.
	 */
	UStaticMesh* BuildRoots(const TCHAR* Bark, float TrunkRadius, int32 Seed);

	/** Fills the cover actor for a small map: grids of 0.78 m, and the kinds of BuildCover, thinned by the ground textures at DetailPackage. */
	void BakeCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover);

	/** The roads, their kerbs and shoulders, and the tracks, saved as PackagePrefix and a number. */
	bool BuildRoads(const FIronveilMapGeography& Geography, TArray<IronveilMapTerrain::FTile>& OutMeshes, const FString& PackagePrefix);
}
