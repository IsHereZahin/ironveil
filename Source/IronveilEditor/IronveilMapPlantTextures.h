#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * The Bengal Delta plants' textures (IronveilMapTrees.cpp grows the plants that wear them):
 * - one bark per kind of tree: a tiling albedo (roughness in its alpha) and a normal map, from a photo scan or, for
 *   the birch, the dead wood and the tropical plants, painted in code;
 * - one leaf sheet per kind: cells, each a whole branchlet cut out by alpha. The broadleaves', shrubs' and conifers'
 *   are laid together from photo-scanned leaves and twigs (Tools/BuildScannedPlants.py) with a normal map; the bamboo's
 *   sprays, the coconut frond and the banana's leaves (long strips) are painted in code.
 * Copies of every texture go to Saved/Vegetation as PNGs, for review outside the editor.
 */
namespace IronveilMapPlantTextures
{
	enum class EBark : uint8
	{
		/** Dark grey-brown, broken into small blocky scales: the upright trees. */
		Oak,
		/** Deep vertical furrows between long corky ridges: the great spreading trees. */
		Furrowed,
		/** Papery off-white, thin dark lenticel lines, black scars: the slim pale tree. */
		Birch,
		/** Grey-brown plates over reddish inner bark: the pine. */
		Pine,
		/** Smooth grey with lenticels: shrubs and the small bushy tree. */
		Smooth,
		/** A coconut palm's ring scars. */
		Palm,
		/** One internode of a bamboo culm, its node near the top. */
		Bamboo,
		/** A banana's pseudostem: overlapping sheaths, blotched. */
		Banana,
		/**
		 * Not a bark: the sawn face of a log or a stump, its disc filling the tile (rings round the middle, a rim of bark
		 * at the tile's inscribed circle), laid on a cut end's own planar UVs.
		 */
		CutWood,
		/** A long-dead tree's bare wood, its bark gone: silver-grey, grained, split by drying checks (the snag). */
		DeadWood,
		/** Dark grey-brown, finely scaled, green at the foot: the fir. */
		Fir,
		Count
	};

	struct FBark
	{
		UTexture2D* Albedo = nullptr;
		UTexture2D* Normal = nullptr;
		/** The tile's size round a stem (cm): stems wrap it a whole number of times, keeping it square. */
		float TileCm = 100.f;
	};

	/** Draws and saves every bark (T_BD_Bark_<Name>, _N). */
	bool BuildBarks(FBark (&Out)[static_cast<int32>(EBark::Count)]);

	enum class ESheet : uint8
	{
		/** Broad wavy-edged leaves, a deep late-summer green with a few turning: the great spreading trees. */
		Canopy,
		/** Pointed toothed leaves in autumn orange: the upright trees. */
		Shade,
		/** Small leaves hanging on fine twigs, autumn gold: the slim pale tree. */
		Birch,
		/** A pine's branch ends: forking shoots ending in brushes of long needles. */
		Pine,
		/** Small glossy leaves: the shrubs and the small bushy tree. */
		Shrub,
		Bamboo,
		/** Two strips: a green leaf and a dead one. */
		Banana,
		/** One strip: the coconut frond. */
		Palm,
		/** The upright tree's pointed leaves in autumn red: the young upright trees. */
		Autumn,
		/** Three whole boughs, two branchlets seen close, and a bare dead one (FirBoughs and on). */
		Fir,
		Count
	};

	/**
	 * How a spray's painting sits on a card. Card units: X across (-0.5 .. 0.5 of the cell), Y out from the anchor
	 * where the spray joins its twig (0 .. about 1), the way the spray grows: up the image for upright sprays, down it
	 * for hanging ones.
	 */
	struct FCardShape
	{
		/** Eight corners hugging the painting, so little of the card is clear pixels, and their middle. */
		TArray<FVector2f> Outline;
		FVector2f Middle = FVector2f::ZeroVector;
		/** The anchor and the scale in the sheet's pixels, the way Y runs in the image, the sheet's size. */
		FVector2f Anchor = FVector2f::ZeroVector;
		float Scale = 1.f;
		float YSign = -1.f;
		FVector2f SheetSize = FVector2f(1.f, 1.f);
		/**
		 * The painting's leaves against a single spray's: 1 for a spray, about 0.5 for a clump of several painted at half
		 * their size, which the card is drawn bigger by, so its leaves are the species' size.
		 */
		float LeafScale = 1.f;

		FVector2f UV(const FVector2f& Local) const
		{
			return FVector2f((Anchor.X + Local.X * Scale) / SheetSize.X, (Anchor.Y + Local.Y * Scale * YSign) / SheetSize.Y);
		}
	};

	/** The fir sheet's cells: whole boughs first, then hanging branchlets, then the dead twigs of a trunk's foot. */
	constexpr int32 FirBoughs = 3;
	constexpr int32 FirBranchlets = 2;
	constexpr int32 FirDeadTwigs = FirBoughs + FirBranchlets;

	/** A place on a sheet inside a leaf, opaque all round, and its colour (linear): where thin wood drawn with the leaves is coloured from. */
	struct FLeafSpot
	{
		FVector2f UV = FVector2f::ZeroVector;
		FLinearColor Color = FLinearColor::White;
	};

	struct FSheet
	{
		UTexture2D* Texture = nullptr;
		/** The leaves' own normals; none on a painted sheet. */
		UTexture2D* Normal = nullptr;
		/** On a scanned sheet. */
		FLeafSpot Spot;
		/** Its sprays, one per cell. */
		TArray<FCardShape> Sprays;
		/** Its strips (the palm frond, the banana's leaves) as UV boxes: base at Min.X, tip at Max.X, midrib halfway. */
		TArray<FBox2f> Strips;
	};

	/** Imports or paints and saves every sheet (T_BD_Leaves_<Name>, and _N for a scanned one). */
	bool BuildSheets(FSheet (&Out)[static_cast<int32>(ESheet::Count)]);

	/** A short name for logs and asset names. */
	const TCHAR* BarkName(EBark Bark);
	const TCHAR* SheetName(ESheet Sheet);
}
