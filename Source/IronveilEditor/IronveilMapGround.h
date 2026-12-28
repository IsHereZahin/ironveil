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
 * photographed layers its terrain is blended from, the card grass that grows on it, and its
 * roads with their kerbs, gravel shoulders and wheel ruts.
 *
 * Its textures are composed from CC0 scans by Tools\BuildGroundTextures.py into Local\Sources\Ground, which is not in the
 * repository: where that folder is missing the copies saved under ArtRoot are used, so the map builds anywhere.
 */
namespace IronveilMapGround
{
	/** The terrain material's second ground texture (FIronveilMapGeography::FineMix), beside IronveilMapArt::TerrainGroundDetail. */
	inline constexpr const TCHAR* TerrainGroundMix = TEXT("TerrainGroundMix");
	/**
	 * The same two over the country round the playable square, coarser, and the world corner (cm) and side (cm) of what they cover: with
	 * the land's vertices alone, 12.5 m apart, a player gliding down looked out over soft clouds of green and tan with no edge, rut
	 * or ditch in them (drop's world, round 3, 2026-12-27).
	 */
	inline constexpr const TCHAR* TerrainGroundWide = TEXT("TerrainGroundWide");
	inline constexpr const TCHAR* TerrainGroundWideMix = TEXT("TerrainGroundWideMix");
	inline constexpr const TCHAR* TerrainWideOriginX = TEXT("TerrainWideOriginX");
	inline constexpr const TCHAR* TerrainWideOriginY = TEXT("TerrainWideOriginY");
	inline constexpr const TCHAR* TerrainWideSize = TEXT("TerrainWideSize");
	/** What BuildGroundDetail adds to the ground texture's package name for the mix. */
	inline constexpr const TCHAR* MixSuffix = TEXT("_Mix");
	/**
	 * Whether the ground's slow noises, which depend on the place alone, are painted once over the playable square (PaintNoise) and
	 * read there in one read instead of five (and by the grass in one instead of three). False reads them one by one everywhere, as
	 * until 2026-12-25: for taking the same pictures both ways.
	 */
	inline constexpr bool bPaintedNoise = false;
	/** The painted noises in the terrain's and the grass's materials. */
	inline constexpr const TCHAR* TerrainGroundNoise = TEXT("TerrainGroundNoise");
	/** The terrain's look over a small map, which its roads' shoulders and tracks wear too. */
	inline constexpr const TCHAR* TerrainLook = TEXT("/Game/Maps/Slice/MI_Brackenford_Terrain");

	/**
	 * M_SL_Ground: dry and green turf, bare earth, gravel, fallen leaves, needles, chaff and moss, each a photographed layer with
	 * its relief, blended by height so stones and tufts stand out of what lies between them; no layer repeats in sight.
	 * It takes the parameters of the island's detail terrain (IronveilMapArt::MakeGroundDetailInstance) and the mix.
	 */
	UMaterialInterface* BuildTerrainMaterial(UTexture2D* Macro, UTexture2D* NoDetail);
	/**
	 * T_SL_GroundNoise: the macro texture as the ground's code reads it over Area (map metres): R the ground's shade at 64 m, G its
	 * mottling at 18 and 47 m, B its broken edges at 13 m, A the tiler's regions at 30 m.
	 */
	UTexture2D* PaintNoise(const FBox2D& Area);

	/** The ground cover's meshes: two of short grass, tall grass, weeds and fallen leaves, in ECover's order, then the second short grass and the rough grass. */
	bool BuildCover(TArray<UStaticMesh*>& OutMeshes);
	/** A head of greens past their picking, a foot and a half across and a foot high. */
	UStaticMesh* BuildGreens();

	/** Fills the cover actor for a small map: grids of 0.78 m, and the kinds of BuildCover, thinned by the ground textures at DetailPackage. */
	void BakeCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover);

	/** The roads, their kerbs and shoulders, and the tracks, saved as PackagePrefix and a number. */
	bool BuildRoads(const FIronveilMapGeography& Geography, TArray<IronveilMapTerrain::FTile>& OutMeshes, const FString& PackagePrefix);
}
