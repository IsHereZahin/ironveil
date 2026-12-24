#pragma once

#include "CoreMinimal.h"
#include "IronveilMapArt.h"
#include "IronveilMapTreeCards.h"

class UMaterialInterface;
class UTexture2D;

/**
 * The temperate woods' conifers (2026-12-23): firs grown in the open, in the forest and young, Scots pines, saplings,
 * half-dead firs and bare snags, each design from more than one seed.
 *
 * How one is made:
 * - Its foliage is photographed boughs. Tools/BuildConiferBoughs.py lays whole boughs together from CC0 scans of real
 *   young firs and pines, every needle in them, and draws each from above, from the side and end-on into one sheet
 *   (T_BD_Boughs_<Kind>).
 * - A bough here is those three views of one bough on cards that cross along its stem: the view from above folded down
 *   either side like a roof, the side view hanging through it, the end view across it. The cards bend along the bough's
 *   own curve, so none is a flat plate, and from any side one of them faces the eye.
 * - A fir carries its boughs in whorls that turn as they climb, the low ones hanging and lifting at their tips, the top
 *   ones reaching up, with smaller boughs between the whorls. A pine carries pads on limbs in tiers over a long bare
 *   trunk, grey below and orange above.
 * - Far off (LOD 2 and 3) a tree is pictures of its own near mesh on two crossed cards (IronveilMapTreeCards), at LOD 2
 *   with its largest boughs still standing out of them.
 * - Its shadow is cast by a stand-in of a few hundred triangles (FLibrary::ShadowCasters).
 */
namespace IronveilMapConifers
{
	/** Builds the sheets, materials and trees into Out.Meshes, and the far woods' pictures. The broadleaves must be built. */
	bool Build(UTexture2D* Macro, IronveilMapArt::FLibrary& Out);

	bool IsConifer(EMapMesh Kind);

	/** The room a conifer keeps among its neighbours at scale 1 (metres in radius), about its crown's reach, for planting; 0 for any other kind. */
	double CrownRadius(EMapMesh Kind);

	/**
	 * The feet of a grown fir's or pine's roots, for a trunk RootTrunk metres in radius: each comes out of the trunk half a
	 * metre up in the trunk's own bark, runs down into the ground beside it and goes on with only its back showing, its
	 * sides and its end well under the soil. Laid on the ground's slope, scaled by FootRadius over RootTrunk.
	 */
	UStaticMesh* BuildRoots(EMapMesh Kind);
	inline constexpr double RootTrunk = 0.25;

	/** A conifer's trunk at the ground at scale 1 (metres in radius, without its flare); 0 for any other kind. */
	double FootRadius(EMapMesh Kind);

	/** Pictures for the woods past the planted trees: single trees and whole stands, all on one material. */
	struct FFarWoods
	{
		UMaterialInterface* Material = nullptr;
		/** Two sides of each tree. */
		TArray<TPair<IronveilMapTreeCards::FCell, IronveilMapTreeCards::FCell>> Conifers;
		TArray<IronveilMapTreeCards::FCell> Broadleaves;
		/** Rows of trees about 40 m long, one behind another. */
		TArray<IronveilMapTreeCards::FCell> Stands;
	};

	const FFarWoods& FarWoods();
}
