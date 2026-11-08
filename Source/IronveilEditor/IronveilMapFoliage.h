#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"

class AIronveilGroundCover;
class FIronveilMapKit;
class UStaticMesh;
class UTexture2D;

/**
 * The Bengal Delta's plants, made in code under ArtRoot:
 * - T_BD_LeafAtlas: leaves drawn per pixel with alpha (broadleaf clusters, blossom, maple leaves, fine rain-tree
 *   leaflets, bamboo sprays, a palm frond) and T_BD_Bark;
 * - M_BD_Leaves (masked, two-sided), M_BD_Bark and M_BD_Grass (vertex colours), all swaying in one wind, and the grass
 *   fading into the ground at the edge of its ring;
 * - trees (three designs grown and younger, and the island's cherry, maple and pine), bushes, palms, bamboo and
 *   mangroves as branches under leaf cards, three LODs each;
 * - the ground cover clumps (short grass, tall grass, flowers, reeds) scattered at run time by AIronveilGroundCover.
 */
namespace IronveilMapFoliage
{
	/** The ground cover kinds, in the order of the cover map's channels (R, G, B, A). */
	enum class ECover : uint8
	{
		Grass,
		TallGrass,
		Flowers,
		Reeds,
		Count
	};

	/** Builds the textures, materials and plant meshes into Out.Meshes (trees, palms, bamboo, mangrove, bushes). */
	bool BuildPlants(UTexture2D* Macro, IronveilMapArt::FLibrary& Out);

	/**
	 * How far a plant's crown reaches from its trunk at scale 1 (metres): placing a tree, its trunk keeps most of this
	 * from any building (FIronveilMapKit::ClearOfStructures), so the crown does not grow through a wall or a roof.
	 */
	double CrownRadius(EMapMesh Kind);

	/** The ground cover clumps, one per ECover, with their own material instances. */
	bool BuildGroundCover(UTexture2D* Macro, TArray<UStaticMesh*>& OutMeshes);

	/** Fills the cover actor's grids (height and cover over the playable square) and its kinds. */
	void BakeGroundCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover);
}
