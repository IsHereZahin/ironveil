#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"

class AIronveilGroundCover;
class FIronveilMapKit;
class UStaticMesh;
class UTexture2D;

/**
 * The Bengal Delta's plants, made in code under ArtRoot.
 *
 * The trees, palms and bushes (IronveilMapTrees.cpp: BuildPlants, CrownRadius), the map's three species and its bushes:
 * - T_BD_LeafAtlas: one painted clump of leaves per species (the rain tree's feathery leaflets, the casuarina's hanging
 *   needle twigs, a bush's glossy leaves, ixora flowers), solid through their middles, and the palm frond, for
 *   M_BD_Leaves (masked, two-sided);
 * - T_BD_Bark<Type> and its _N normal map (roughness in the albedo's alpha) for fissured, plated, smooth and palm bark,
 *   MI_BD_Bark<Type> instances of M_BD_Bark;
 * - each plant grown from its species' recipe: trunk, limbs and branches as continuous tubes, the crown as clumps of
 *   leaves (a solid core under leaf cards, each lit as a ball), three LODs from one plan.
 *
 * The ground cover (here): M_BD_Grass and the clumps (short grass, tall grass, flowers, reeds) scattered at run time by
 * AIronveilGroundCover, and the cover map of where each grows (meadows, banks, field edges, dunes, round trees; never on
 * worked ground). Bark, leaves and grass all sway in one wind; each grass clump shrinks into its root at the edge of
 * its ring round the player.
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
