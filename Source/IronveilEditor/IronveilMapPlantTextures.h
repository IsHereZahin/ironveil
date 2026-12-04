#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * The Bengal Delta plants' textures, painted in code (IronveilMapTrees.cpp grows the plants that wear them):
 * - one bark per species, drawn after the real tree's: a tiling albedo (roughness in its alpha) and a normal map;
 * - one leaf sheet per species: each cell a spray of that species' leaves on its twig, cut out by alpha, painted the
 *   way the leaves really grow (a mango's whorl at the shoot's tip, a rain tree's feathery compound leaves, a
 *   casuarina's hanging needles), or a clump of several such sprays on a branchlet, which fills a crown with few
 *   cards; the coconut frond (unchanged since 2026-11-13) and the banana's leaves as long strips.
 * Copies of every texture go to Saved/Vegetation as PNGs, for review outside the editor.
 */
namespace IronveilMapPlantTextures
{
	enum class EBark : uint8
	{
		/** Dark grey-brown, broken into small blocky scales. */
		Mango,
		/** Deep vertical furrows between long corky ridges. */
		Rain,
		/** Smooth pale grey, wrinkled, with sinews where aerial roots fused. */
		Banyan,
		/** Grey-brown strips peeling over reddish inner bark. */
		Casuarina,
		/** Smooth grey with lenticels: the mast tree and the shrubs' stems. */
		Debdaru,
		/** A coconut palm's ring scars. */
		Palm,
		/** One internode of a bamboo culm, its node near the top. */
		Bamboo,
		/** A banana's pseudostem: overlapping sheaths, blotched. */
		Banana,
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
		Mango,
		Rain,
		Banyan,
		Casuarina,
		Debdaru,
		Bamboo,
		/** Ixora (two cells: leaves, flowering) and the wild morning-glory shrub (the same). */
		Shrub,
		/** Two strips: a green leaf and a dead one. */
		Banana,
		/** One strip: the coconut frond. */
		Palm,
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

	struct FSheet
	{
		UTexture2D* Texture = nullptr;
		/** Its sprays, one per cell. */
		TArray<FCardShape> Sprays;
		/** Its strips (the palm frond, the banana's leaves) as UV boxes: base at Min.X, tip at Max.X, midrib halfway. */
		TArray<FBox2f> Strips;
	};

	/** Paints and saves every sheet (T_BD_Leaves_<Name>). */
	bool BuildSheets(FSheet (&Out)[static_cast<int32>(ESheet::Count)]);

	/** A short name for logs and asset names. */
	const TCHAR* BarkName(EBark Bark);
	const TCHAR* SheetName(ESheet Sheet);
}
