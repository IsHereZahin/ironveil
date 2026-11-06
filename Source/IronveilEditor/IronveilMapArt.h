#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;
class UTexture2D;

/** The looks of the Bengal Delta's built surfaces: world-projected patterns tinted per look (IronveilMapArt). */
enum class EMapSurface : uint8
{
	BrickRed,
	BrickOld,
	PlasterOchre,
	PlasterPink,
	PlasterBlue,
	PlasterMint,
	PlasterCream,
	PlasterWhite,
	PlasterTerracotta,
	Concrete,
	ConcreteDark,
	TinBlue,
	TinRed,
	TinGreen,
	TinRust,
	TinGrey,
	Rust,
	RustDark,
	Wood,
	WoodDark,
	Bamboo,
	ContainerRed,
	ContainerBlue,
	ContainerGreen,
	ContainerOrange,
	ContainerGrey,
	Window,
	Metal,
	CraneYellow,
	Sandbag,
	Earth,
	Asphalt,
	CanvasRed,
	CanvasBlue,
	CanvasYellow,
	PaintWhite,
	PaintBlack,
	Count
};

/** The generated meshes the map places (besides boxes and tubes). */
enum class EMapMesh : uint8
{
	Cube,
	Cylinder,
	Chimney,
	TreeBroad,
	TreeRain,
	Palm,
	Banana,
	Bamboo,
	Mangrove,
	Bush,
	TeaRow,
	Rock,
	Hull,
	HullOpen,
	Umbrella,
	Count
};

/**
 * The Bengal Delta's art, all made in code (no imported or marketplace assets), under /Game/Maps/BengalDelta/Art:
 * - tiling textures drawn per pixel (grass, dirt, sand, mud, paddy, brick, plaster, concrete, corrugated tin, rust,
 *   wood, asphalt, container ribs) and a water normal map;
 * - master materials: M_BD_Surface (a pattern projected in world space along the face's main axis, so boxes of any
 *   size show bricks at their real size; tinted per look by instances), M_BD_Terrain (five ground textures blended by
 *   the terrain's vertex colours), M_BD_Water (translucent, river-brown to sea-green by a mask), M_BD_Foliage (vertex
 *   colours, two-sided) and M_BD_Road;
 * - meshes: a unit cube and cylinder for instanced building parts, a brick-kiln chimney, trees (broadleaf, rain tree,
 *   coconut palm, banana, bamboo clump, mangrove on its roots), bushes, tea-bush rows, rocks, ship hulls (one cut
 *   open to fight inside) and a beach umbrella, with a lighter LOD each.
 */
namespace IronveilMapArt
{
	struct FLibrary
	{
		UMaterialInterface* Surfaces[static_cast<int32>(EMapSurface::Count)] = {};
		UStaticMesh* Meshes[static_cast<int32>(EMapMesh::Count)] = {};
		UMaterialInterface* Terrain = nullptr;
		UMaterialInterface* Water = nullptr;
		UMaterialInterface* Road = nullptr;
		UMaterialInterface* DirtRoad = nullptr;
		UMaterialInterface* Foliage = nullptr;

		UMaterialInterface* Surface(EMapSurface Look) const { return Surfaces[static_cast<int32>(Look)]; }
		UStaticMesh* Mesh(EMapMesh Kind) const { return Meshes[static_cast<int32>(Kind)]; }
	};

	/** Where the generated art lives. */
	extern const FString ArtRoot;

	/**
	 * Builds every texture, material and mesh. WaterMask (sea 1, river 0 across the map, north up) tells the water
	 * material which colour to take where; it is made with the map's geography.
	 */
	bool Build(UTexture2D* WaterMask, float MapWorldSize, const FVector2D& MapWorldMin, FLibrary& Out);

	/** A texture saved under ArtRoot from linear colours (Size x Size, wrapping, with mips). */
	UTexture2D* SaveTexture(const FString& Name, int32 Size, const TArray<FLinearColor>& Pixels, bool bSRGB, bool bNormalMap, bool bWrap);
}
