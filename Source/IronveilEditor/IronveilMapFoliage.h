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
 * - T_BD_Leaves_<Kind>: painted leaf clusters (broadleaves, shrubs), boughs of needles (the pine) or sprays (bamboo),
 *   the palm's frond and the banana's leaves as strips; MI_BD_Leaves_<Kind> instances of M_BD_Leaves (masked,
 *   two-sided foliage);
 * - T_BD_Bark_<Kind> and its _N normal map (roughness in the albedo's alpha), MI_BD_Bark_<Kind> instances of
 *   M_BD_Bark;
 * - each tree grown from its design: trunk, limbs and branches as continuous tubes, rounded masses of leaf clusters
 *   on the branch ends lit as masses, four LODs from one plan.
 *
 * The ground cover (here): M_BD_Grass and the clumps (short grass, tall grass, flowers, grain) scattered at run time by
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
		/** Ripe grain in the fields. */
		Grain,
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

	/**
	 * A clump of long grass gone to straw, 1 to 1.4 m tall with seed heads, in its own matte grass material
	 * (M_SL_StrawGrass), both saved under Root (SM_SL_StrawGrass): set down one by one in the stands a small map lays
	 * along its hedges and fences.
	 */
	UStaticMesh* BuildStrawGrass(UTexture2D* Macro, const FString& Root);

	/**
	 * Fills the cover actor's grids (height and cover over the playable square) and its kinds. MeadowShare is the share
	 * of the open land grass grows on (about a third on the island, more on a small map's farmland); TallShare the share
	 * of it grown long at the meadows' hearts. GrainScale and GrainDensity size and thicken the standing crop (a small
	 * map's wheat stands taller and closer than the island's paddy).
	 */
	void BakeGroundCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover, double MeadowShare = 0.35,
		double TallShare = 0.13, double GrainScale = 1.0, double GrainDensity = 1.0);
}
