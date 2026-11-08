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
	Rock,
	/**
	 * Clay roof tiles and slates, with their courses along world X; the Turned ones run along world Y, for a ridge
	 * that runs that way (roof patterns are projected from above, so a roof picks the one whose rows follow its eaves).
	 */
	RoofTile,
	RoofTileTurned,
	RoofSlate,
	RoofSlateTurned,
	/** Cut stone blocks: farmhouses and the manor. */
	Stone,
	/** Old cobbles: the town square and its lanes. */
	Cobble,
	/** Painted timber: shutters and doors. */
	PaintGreen,
	PaintBlue,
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
	/** Other trees of the same kinds, so no two neighbours are the same: a jackfruit and a tall silk-cotton among the
	 * broadleaves, a second rain tree, a taller palm and a wider bush. */
	TreeBroad2,
	TreeBroad3,
	TreeRain2,
	Palm2,
	Bush2,
	/** A triangular prism (base 100 cm wide along Y, 100 cm tall, 100 cm along X): gable ends and pediments. */
	Prism,
	/** A sphere 100 cm across centred on its origin: sunk to its middle in a roof or a drum, a dome. */
	Dome,
	Count
};

/**
 * The Bengal Delta's art, under /Game/Maps/BengalDelta/Art, made in code apart from the photographs:
 * - photographic textures (grass, moss, gravel, rock, brick, concrete, rust, wood, steel) from Epic's Starter Content,
 *   scaled down by IronveilMapPhotos, with drawn stand-ins should they be missing;
 * - tiling textures drawn per pixel (sand, mud, paddy, plaster, corrugated tin, asphalt, container ribs, the road
 *   markings and the tracks' ruts) and a water normal map;
 * - master materials: M_BD_Surface (a pattern projected in world space along the face's main axis, so boxes of any
 *   size show bricks at their real size; tinted per look by instances), M_BD_Terrain (photo grass and moss, gravel,
 *   sand, mud, paddy and rock on steep ground, blended by the terrain's vertex colours and slope, with normal maps),
 *   M_BD_Water (translucent, river-brown to sea-green by a mask), M_BD_Foliage (vertex colours, two-sided),
 *   M_BD_RoadPaved (asphalt with painted edge and centre lines) and M_BD_RoadTrack (packed earth, ruts, grass between);
 * - meshes: a unit cube and cylinder for instanced building parts, a brick-kiln chimney, rocks, ship hulls (one cut
 *   open to fight inside) and a beach umbrella; the plants and ground cover come from IronveilMapFoliage.
 */
namespace IronveilMapArt
{
	struct FLibrary
	{
		UMaterialInterface* Surfaces[static_cast<int32>(EMapSurface::Count)] = {};
		UStaticMesh* Meshes[static_cast<int32>(EMapMesh::Count)] = {};
		UMaterialInterface* Terrain = nullptr;
		UMaterialInterface* Water = nullptr;
		/** The highway: asphalt with edge lines and a centre line. */
		UMaterialInterface* Road = nullptr;
		/** The local roads and town streets: older asphalt, unmarked, worn and crumbling at the edges. */
		UMaterialInterface* LocalRoad = nullptr;
		UMaterialInterface* DirtRoad = nullptr;
		UMaterialInterface* Foliage = nullptr;
		/** The ground cover clumps, one per IronveilMapFoliage::ECover. */
		TArray<UStaticMesh*> GroundCover;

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
