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
 * The trees, palms, bamboo, bananas and shrubs (IronveilMapTrees.cpp: BuildPlants, CrownRadius; their textures from
 * IronveilMapPlantTextures):
 * - T_BD_Leaves_<Species>: each species' painted sprays of leaves on their twigs (the palm's frond and the banana's
 *   leaves as strips), MI_BD_Leaves_<Species> instances of M_BD_Leaves (masked, two-sided foliage);
 * - T_BD_Bark_<Species> and its _N normal map (roughness in the albedo's alpha), each drawn after the real bark,
 *   MI_BD_Bark_<Species> instances of M_BD_Bark;
 * - each plant grown from its species: trunk, limbs, branches and shoots as continuous tubes, leaf sprays anchored on
 *   the shoots and lit as one crown, four LODs from one plan.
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
