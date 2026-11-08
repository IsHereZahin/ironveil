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
 * The trees, palms, bamboo, mangroves and bushes (IronveilMapTrees.cpp: BuildPlants, CrownRadius):
 * - T_BD_LeafAtlas: one painted spray per species (mango rosettes, bipinnate rain-tree shoots, hanging mast-tree and
 *   bamboo sprays, black pine needle tufts, mangrove leaves, cherry blossom, maple leaves, two bush sprays) and the
 *   palm frond, for M_BD_Leaves (masked, two-sided);
 * - T_BD_Bark<Type> and its _N normal map (roughness in the albedo's alpha) for fissured, plated, smooth, palm and
 *   bamboo bark, MI_BD_Bark<Type> instances of M_BD_Bark;
 * - each plant grown from its species' recipe: trunk, limbs, branches and twigs as continuous tubes aimed into the
 *   crown's envelope, spray cards on the outer branches, three LODs from one skeleton.
 *
 * The ground cover (here): M_BD_Grass and the clumps (short grass, tall grass, flowers, reeds) scattered at run time by
 * AIronveilGroundCover. Bark, leaves and grass all sway in one wind and the grass fades into the ground at the edge of
 * its ring.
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
