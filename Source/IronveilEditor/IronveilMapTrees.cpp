#include "IronveilMapFoliage.h"

#include "Async/ParallelFor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

/*
 * The map's trees, palms and bushes (2026-11-13), built the way stylized game foliage is, so a crown reads as a full,
 * lit volume from every side and at every distance rather than as scattered paper cards:
 *
 * - Structure first. A trunk with a root flare and an uneven section, limbs and branches as continuous tapering tubes
 *   along curves, every child starting inside its parent with a swollen collar; clear of leaves up to well over a
 *   player's head, so trunks are cover and the ground under a crown can be seen across.
 * - The crown as clumps. A crown is a handful of big rounded masses of leaves (a rain tree's umbrella of twenty-odd, a
 *   casuarina's tiers hanging from its branches, a bush's few), each fed by a branch. A clump is a solid core (a lumpy
 *   ball in its own leaves, so no sky shows through the middle of a crown) wrapped in leaf cards over its outer side
 *   (their painted leaves breaking its outline).
 * - Lit as volumes. Every vertex of a clump takes the normal of the clump's own rounded surface, blended a little with
 *   the crown's and tipped toward the sky, so each clump shades like a ball (light on top, darker beneath) whichever
 *   way its cards face, and the crown reads as a cluster of lit lobes, the way the best mobile shooters' trees do.
 *   Clumps on top and outside are brighter than those underneath and inside; each clump has its own shade of green.
 * - Leaves as painted clumps. T_BD_LeafAtlas holds one painted mass per species (rain tree leaflets in feathery pairs,
 *   casuarina's hanging needle twigs, a bush's glossy leaves, ixora flowers) and the palm frond, opaque through their
 *   middles and leafy at their edges; each card is cut to its painting's eight-sided outline (less clear area to shade,
 *   which matters most on phones).
 * - Bark as PBR: tiling albedo (roughness in alpha) and a normal map per bark type: fissured ridges, plated bark,
 *   smooth bark with lenticels, a palm's ring scars.
 * - Four LODs from one plan, so the shape never changes when they switch: every card; half the cards, larger; the
 *   cores with one card each; far off, the cores alone, grown to the crown's outline (trees are drawn to 600 m).
 */
namespace IronveilMapTreesDetail
{
	// -------------------------------------------------------------------------------------------------------------------
	// Noise that tiles.

	float Hash01(int32 X, int32 Y, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	int32 WrapIndex(int32 Value, int32 Period)
	{
		return ((Value % Period) + Period) % Period;
	}

	/** Smooth value noise on a grid of PeriodX by PeriodY cells over the unit tile, wrapping at its edges. */
	float TileNoise(float U, float V, int32 PeriodX, int32 PeriodY, int32 Seed)
	{
		const float X = U * PeriodX;
		const float Y = V * PeriodY;
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = FMath::SmoothStep(0.f, 1.f, X - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, Y - IY);
		auto At = [&](int32 CX, int32 CY) { return Hash01(WrapIndex(CX, PeriodX), WrapIndex(CY, PeriodY), Seed); };
		return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
	}

	/** Octaves of TileNoise, each twice as fine and half as strong; 0..1. */
	float TileFbm(float U, float V, int32 PeriodX, int32 PeriodY, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Weight = 1.f;
		float Total = 0.f;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += TileNoise(U, V, PeriodX << Octave, PeriodY << Octave, Seed + Octave * 31) * Weight;
			Total += Weight;
			Weight *= 0.5f;
		}
		return Sum / Total;
	}

	/** Cellular noise over the unit tile: distances to the nearest and second nearest cell points, the nearest's id and offset. */
	struct FCells
	{
		float F1 = 10.f;
		float F2 = 10.f;
		int32 Id = 0;
		FVector2f Offset = FVector2f::ZeroVector;
	};

	FCells TileCells(float U, float V, int32 CellsX, int32 CellsY, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(U * CellsX);
		const int32 IY = FMath::FloorToInt(V * CellsY);
		// Long cells: the nearest point can be several cells away across their short side.
		const int32 RangeX = 1 + FMath::CeilToInt(static_cast<float>(CellsX) / CellsY);
		const int32 RangeY = 1 + FMath::CeilToInt(static_cast<float>(CellsY) / CellsX);
		FCells Out;
		for (int32 DY = -RangeY; DY <= RangeY; ++DY)
		{
			for (int32 DX = -RangeX; DX <= RangeX; ++DX)
			{
				const int32 CX = IX + DX;
				const int32 CY = IY + DY;
				const int32 WX = WrapIndex(CX, CellsX);
				const int32 WY = WrapIndex(CY, CellsY);
				const FVector2f Point((CX + 0.1f + 0.8f * Hash01(WX, WY, Seed)) / CellsX, (CY + 0.1f + 0.8f * Hash01(WX, WY, Seed + 7)) / CellsY);
				const FVector2f Offset(U - Point.X, V - Point.Y);
				const float Distance = Offset.Size();
				if (Distance < Out.F1)
				{
					Out.F2 = Out.F1;
					Out.F1 = Distance;
					Out.Id = WY * CellsX + WX;
					Out.Offset = Offset;
				}
				else if (Distance < Out.F2)
				{
					Out.F2 = Distance;
				}
			}
		}
		return Out;
	}

	FLinearColor Scaled(const FLinearColor& Color, float Factor)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, Color.A);
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Bark: tiling PBR textures, one design per bark type.

	enum class EBark : uint8
	{
		/** Fissured, interlacing ridges in long plates: the rain tree. */
		Rough,
		/** Plates flaking in layers, rusty fissures between: the casuarina. */
		Plated,
		/** Smooth, with lenticels and faint streaks: the bushes' stems. */
		Smooth,
		/** A coconut palm's ring scars. */
		Palm,
		Count
	};

	struct FBarkSample
	{
		/** 0 at the bottom of a furrow, 1 on top of a plate. */
		float Height = 0.5f;
		FLinearColor Color;
		float Roughness = 0.9f;
	};

	struct FBarkPixels
	{
		TArray<FLinearColor> Albedo;
		TArray<FLinearColor> Normal;
	};

	/** Samples a design over the tile; the normal map comes from its heights (DirectX-style, as the engine expects). */
	FBarkPixels DrawBark(int32 Size, float Depth, FBarkSample (*Sample)(float, float))
	{
		FBarkPixels Out;
		Out.Albedo.SetNumUninitialized(Size * Size);
		Out.Normal.SetNumUninitialized(Size * Size);
		TArray<float> Heights;
		Heights.SetNumUninitialized(Size * Size);
		ParallelFor(Size, [&](int32 Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const FBarkSample Value = Sample((X + 0.5f) / Size, (Y + 0.5f) / Size);
				Heights[Y * Size + X] = Value.Height;
				Out.Albedo[Y * Size + X] = FLinearColor(Value.Color.R, Value.Color.G, Value.Color.B, FMath::Clamp(Value.Roughness, 0.f, 1.f));
			}
		});
		// Depth is the furrows' depth in pixels of this texture's width, so the slopes stay the same at any size.
		const float Strength = Depth * Size / 1024.f;
		ParallelFor(Size, [&](int32 Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float DX = Heights[Y * Size + WrapIndex(X + 1, Size)] - Heights[Y * Size + WrapIndex(X - 1, Size)];
				const float DY = Heights[WrapIndex(Y + 1, Size) * Size + X] - Heights[WrapIndex(Y - 1, Size) * Size + X];
				const FVector3f Normal = FVector3f(-DX * Strength, -DY * Strength, 1.f).GetSafeNormal();
				Out.Normal[Y * Size + X] = FLinearColor(Normal.X * 0.5f + 0.5f, Normal.Y * 0.5f + 0.5f, Normal.Z * 0.5f + 0.5f, 1.f);
			}
		});
		return Out;
	}

	/** One layer of ridges up the stem: 1 on a ridge's crown, 0 in the furrow between ridges; which ridge, and how far across it. */
	float RidgeLayer(float U, float V, int32 Ridges, float Warp, float FurrowWidth, int32& Ridge)
	{
		const float X = U * Ridges + Warp;
		const int32 Column = FMath::FloorToInt(X);
		const float Across = X - Column;
		Ridge = WrapIndex(Column, Ridges);
		return FMath::Pow(FMath::SmoothStep(0.f, FurrowWidth, Across) * FMath::SmoothStep(0.f, FurrowWidth, 1.f - Across), 0.6f);
	}

	FBarkSample RoughBark(float U, float V)
	{
		// Long ridges up the trunk, split by deep furrows that wander, fork and join again (two layers of ridges, one
		// taking over from the other in patches), each ridge cracked across here and there into long plates.
		constexpr int32 Ridges = 14;
		const float WarpA = (TileFbm(U, V, 3, 2, 3, 11) - 0.5f) * 1.8f + (TileFbm(U, V, 8, 3, 2, 12) - 0.5f) * 0.5f;
		const float WarpB = (TileFbm(U, V, 3, 2, 3, 21) - 0.5f) * 1.8f + 0.5f;
		const float FurrowWidth = 0.26f + 0.18f * TileNoise(U, V, 9, 4, 15);
		int32 RidgeA = 0;
		int32 RidgeB = 0;
		const float LayerA = RidgeLayer(U, V, Ridges, WarpA, FurrowWidth, RidgeA);
		const float LayerB = RidgeLayer(U, V, Ridges, WarpB, FurrowWidth, RidgeB);
		const float Interlace = FMath::SmoothStep(0.45f, 0.6f, TileFbm(U, V, 4, 2, 2, 18));
		const float Profile = FMath::Lerp(LayerA, FMath::Min(LayerA, LayerB), Interlace);
		// Cracks across each ridge at its own places.
		const int32 Breaks = 2 + static_cast<int32>(Hash01(RidgeA, 1, 13) * 3.f);
		const float Along = V * Breaks + Hash01(RidgeA, 2, 14);
		const int32 Segment = FMath::FloorToInt(Along);
		const float AlongShare = Along - Segment;
		const float Crack = (1.f - FMath::SmoothStep(0.f, 0.05f, FMath::Min(AlongShare, 1.f - AlongShare))) * (Hash01(RidgeA, WrapIndex(Segment, Breaks), 16) > 0.35f ? 1.f : 0.f);
		const float Plate = Hash01(RidgeA, WrapIndex(Segment, Breaks), 17);
		const float Fibres = TileFbm(U, V, 64, 6, 3, 19);
		const float Crumbs = TileNoise(U, V, 160, 160, 20);
		FBarkSample Out;
		const float Ridge = Profile * (1.f - 0.75f * Crack);
		Out.Height = Ridge * (0.7f + 0.2f * Plate) + 0.1f * Fibres * Ridge + 0.04f * Crumbs;
		const FLinearColor RidgeColor = FMath::Lerp(FLinearColor(0.075f, 0.054f, 0.038f), FLinearColor(0.15f, 0.115f, 0.085f), 0.45f * Plate + 0.55f * Fibres);
		const FLinearColor FurrowColor(0.024f, 0.013f, 0.008f);
		FLinearColor Color = FMath::Lerp(FurrowColor, RidgeColor, FMath::SmoothStep(0.08f, 0.85f, Ridge));
		// Weathered grey and pale lichen on the ridges' crowns.
		const float Lichen = FMath::SmoothStep(0.62f, 0.72f, TileFbm(U, V, 5, 3, 4, 22)) * FMath::SmoothStep(0.6f, 0.9f, Ridge);
		Color = FMath::Lerp(Color, FLinearColor(0.17f, 0.16f, 0.13f), Lichen * 0.45f + 0.15f * FMath::SmoothStep(0.85f, 1.f, Ridge) * Plate);
		Out.Color = Scaled(Color, 0.9f + 0.2f * Crumbs);
		Out.Roughness = FMath::Lerp(0.97f, 0.84f, Ridge);
		return Out;
	}

	FBarkSample PlatedBark(float U, float V)
	{
		// Irregular plates, nearly as wide as tall, deep rusty fissures between, each plate flaking in thin layers.
		const float WarpU = (TileFbm(U, V, 4, 4, 3, 21) - 0.5f) * 0.12f;
		const float WarpV = (TileFbm(U, V, 4, 4, 3, 22) - 0.5f) * 0.12f;
		const FCells Plates = TileCells(U + WarpU, V + WarpV, 6, 4, 23);
		const float Edge = Plates.F2 - Plates.F1;
		const float Width = 0.018f + 0.02f * TileNoise(U, V, 5, 5, 24);
		const float Furrow = 1.f - FMath::SmoothStep(0.f, Width, Edge);
		const FCells Flakes = TileCells(U + WarpU * 0.5f, V, 18, 13, 25);
		const float Crack = (1.f - FMath::SmoothStep(0.f, 0.007f, Flakes.F2 - Flakes.F1)) * (1.f - Furrow);
		const float Plate = Hash01(Plates.Id, 1, 26);
		const float Layer = Hash01(Flakes.Id, 2, 27);
		const float Crumbs = TileNoise(U, V, 128, 128, 28);
		FBarkSample Out;
		Out.Height = (1.f - Furrow) * (0.45f + 0.22f * FMath::SmoothStep(0.f, Width * 2.5f, Edge) + 0.12f * Plate + 0.12f * Layer) - 0.12f * Crack + 0.04f * Crumbs;
		const FLinearColor PlateColor = FMath::Lerp(FLinearColor(0.055f, 0.05f, 0.046f), FLinearColor(0.15f, 0.14f, 0.13f), 0.45f * Plate + 0.55f * Layer);
		const FLinearColor FurrowColor(0.11f, 0.045f, 0.022f);
		FLinearColor Color = FMath::Lerp(PlateColor, FurrowColor, Furrow);
		Color = FMath::Lerp(Color, FLinearColor(0.035f, 0.03f, 0.028f), Crack * 0.7f);
		Out.Color = Scaled(Color, 0.9f + 0.2f * Crumbs);
		Out.Roughness = FMath::Lerp(0.78f, 0.95f, FMath::Max(Furrow, Crack));
		return Out;
	}

	FBarkSample SmoothBark(float U, float V)
	{
		// Smooth bark: faint streaks up the stem, mottling, bands where it peels across, and lenticels: short raised
		// dashes across the stem.
		const float Streaks = TileFbm(U, V, 24, 2, 3, 31);
		const float Mottle = TileFbm(U, V, 4, 4, 4, 32);
		const FCells Pores = TileCells(U, V, 7, 22, 33);
		const float Dash = FMath::Sqrt(FMath::Square(Pores.Offset.X / 0.032f) + FMath::Square(Pores.Offset.Y / 0.0045f));
		const float Lenticel = (1.f - FMath::SmoothStep(0.65f, 1.f, Dash)) * (Hash01(Pores.Id, 3, 34) > 0.3f ? 1.f : 0.f);
		const float Peel = FMath::SmoothStep(0.64f, 0.72f, TileFbm(U, V, 2, 10, 2, 35));
		FBarkSample Out;
		Out.Height = 0.5f + 0.08f * Streaks + 0.28f * Lenticel - 0.1f * Peel + 0.04f * Mottle;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.16f, 0.14f, 0.125f), FLinearColor(0.27f, 0.24f, 0.215f), 0.6f * Mottle + 0.4f * Streaks);
		Color = FMath::Lerp(Color, Scaled(Color, 0.72f), Peel * 0.6f);
		Color = FMath::Lerp(Color, FLinearColor(0.3f, 0.25f, 0.18f), Lenticel * 0.75f);
		Out.Color = Color;
		Out.Roughness = 0.62f + 0.1f * Streaks + 0.2f * Lenticel - 0.12f * Peel;
		return Out;
	}

	FBarkSample PalmBark(float U, float V)
	{
		// Ring scars where old fronds fell, seven to the tile, uneven and a little wavy, fine cracks up between them.
		constexpr float Rings = 7.f;
		const float Wave = (TileFbm(U, V, 3, 1, 2, 41) - 0.5f) * 0.7f;
		const float R = V * Rings + Wave;
		const float Phase = R - FMath::FloorToFloat(R);
		const float Groove = 1.f - FMath::SmoothStep(0.f, 0.1f, FMath::Min(Phase, 1.f - Phase) * 2.f);
		const float Swell = FMath::Exp(-FMath::Square((Phase - 0.22f) / 0.1f));
		const FCells Cracks = TileCells(U, V, 16, 3, 42);
		const float Crack = 1.f - FMath::SmoothStep(0.f, 0.005f, Cracks.F2 - Cracks.F1);
		const float Fibres = TileFbm(U, V, 40, 5, 2, 43);
		const float Band = TileNoise(U, R / Rings, 2, 7, 44);
		FBarkSample Out;
		Out.Height = 0.55f + 0.22f * Swell - 0.45f * Groove - 0.18f * Crack + 0.08f * Fibres;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.17f, 0.16f, 0.145f), FLinearColor(0.29f, 0.27f, 0.24f), 0.5f * Band + 0.5f * Fibres);
		Color = FMath::Lerp(Color, FLinearColor(0.2f, 0.15f, 0.1f), FMath::SmoothStep(0.6f, 0.8f, Band) * 0.4f);
		Color = FMath::Lerp(Color, FLinearColor(0.06f, 0.05f, 0.042f), FMath::Max(Groove, Crack * 0.7f));
		Out.Color = Color;
		Out.Roughness = 0.82f + 0.12f * Groove;
		return Out;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The leaf atlas: a 4 x 4 grid of 512-pixel cells, one painted clump of leaves per cell, centred in it, and the palm
	// frond along the bottom row.

	enum class ELeafCell : uint8
	{
		/** The rain tree's fine, feathery leaves: leaflets in pairs along their stalks. */
		RainA,
		RainB,
		/** The casuarina's hanging needle-like twigs. */
		CasuarinaA,
		CasuarinaB,
		/** A bush's glossy leaves, and the same with red ixora flowers. */
		Bush,
		BushFlower,
		Count
	};

	constexpr int32 AtlasSize = 2048;
	constexpr int32 CellSize = AtlasSize / 4;
	constexpr int32 CellMargin = 8;

	/** Pixels of a canvas, straight alpha, painted leaf over leaf. */
	struct FLeafCanvas
	{
		int32 Size = 0;
		TArray<FLinearColor> Pixels;

		explicit FLeafCanvas(int32 InSize) : Size(InSize)
		{
			Pixels.Init(FLinearColor(0.f, 0.f, 0.f, 0.f), Size * Size);
		}

		void Paint(int32 X, int32 Y, const FLinearColor& Color, float Coverage)
		{
			if (X < 0 || Y < 0 || X >= Size || Y >= Size || Coverage <= 0.f)
			{
				return;
			}
			FLinearColor& Pixel = Pixels[Y * Size + X];
			const float Alpha = FMath::Min(Coverage, 1.f);
			const float Out = Alpha + Pixel.A * (1.f - Alpha);
			const float Keep = Pixel.A * (1.f - Alpha);
			Pixel = FLinearColor((Color.R * Alpha + Pixel.R * Keep) / Out, (Color.G * Alpha + Pixel.G * Keep) / Out, (Color.B * Alpha + Pixel.B * Keep) / Out, Out);
		}
	};

	struct FPixelRect
	{
		int32 MinX = 0;
		int32 MinY = 0;
		int32 MaxX = 0;
		int32 MaxY = 0;
	};

	/** A tapering line (twigs, stalks, needles). */
	void PaintLine(FLeafCanvas& Canvas, const FPixelRect& Clip, const FVector2f& A, const FVector2f& B, float WidthA, float WidthB, const FLinearColor& Color)
	{
		const float Reach = FMath::Max(WidthA, WidthB) + 2.f;
		const int32 X0 = FMath::Max(FMath::FloorToInt(FMath::Min(A.X, B.X) - Reach), Clip.MinX);
		const int32 X1 = FMath::Min(FMath::CeilToInt(FMath::Max(A.X, B.X) + Reach), Clip.MaxX - 1);
		const int32 Y0 = FMath::Max(FMath::FloorToInt(FMath::Min(A.Y, B.Y) - Reach), Clip.MinY);
		const int32 Y1 = FMath::Min(FMath::CeilToInt(FMath::Max(A.Y, B.Y) + Reach), Clip.MaxY - 1);
		const FVector2f AB = B - A;
		const float LengthSquared = FMath::Max(AB.SizeSquared(), 0.0001f);
		const FVector2f Side = FVector2f(-AB.Y, AB.X).GetSafeNormal();
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2f P(X + 0.5f, Y + 0.5f);
				const float T = FMath::Clamp(FVector2f::DotProduct(P - A, AB) / LengthSquared, 0.f, 1.f);
				const FVector2f Nearest = A + AB * T;
				const float Distance = FVector2f::Distance(P, Nearest);
				const float Half = FMath::Max(FMath::Lerp(WidthA, WidthB, T) * 0.5f, 0.35f);
				// Round: lit on one side.
				const float Across = FVector2f::DotProduct(P - Nearest, Side) / Half;
				Canvas.Paint(X, Y, Scaled(Color, 0.85f + 0.3f * FMath::Clamp(Across * 0.5f + 0.5f, 0.f, 1.f)), Half - Distance + 0.5f);
			}
		}
	}

	/** How a leaf is shaped and shaded. Lengths are shares of the leaf's length or width. */
	struct FLeafStyle
	{
		/** Where along the blade it is widest. */
		float WidestAt = 0.4f;
		/** Shape below the widest point: under 1 blunt, over 1 tapered. */
		float BaseShape = 0.6f;
		/** Shape above it: under 0.6 rounded, over 1 drawn out to a point. */
		float TipShape = 1.f;
		/** The margin's undulation, as on a mast tree's leaves. */
		float Wave = 0.f;
		float WaveCount = 5.f;
		/** Serrated margin. */
		float Teeth = 0.f;
		float TeethCount = 20.f;
		float Veins = 0.f;
		float VeinCount = 9.f;
		float VeinSlant = 0.14f;
		float Gloss = 0.f;
		/** The two halves either side of the midrib lit differently, as if folded along it. */
		float Fold = 0.25f;
		float Rib = 0.15f;
		/** The midrib's sideways bow, as a share of the width. */
		float Curl = 0.f;
		/** Light and dark along an undulating leaf. */
		float Twist = 0.f;
		/** The stalk, as a share of the whole length. */
		float Petiole = 0.f;
	};

	float LeafProfile(const FLeafStyle& Style, float U)
	{
		if (U < Style.WidestAt)
		{
			const float X = 1.f - U / Style.WidestAt;
			return FMath::Pow(FMath::Max(1.f - X * X, 0.f), Style.BaseShape);
		}
		const float X = (U - Style.WidestAt) / (1.f - Style.WidestAt);
		return FMath::Pow(FMath::Max(1.f - X * X, 0.f), Style.TipShape);
	}

	/** One leaf from the end of its stalk along Angle: the blade, the midrib, veins, a sheen on glossy leaves. */
	void PaintLeaf(FLeafCanvas& Canvas, const FPixelRect& Clip, const FVector2f& Base, float Angle, float Length, float Width, const FLinearColor& Color, const FLeafStyle& Style)
	{
		const FVector2f Along(FMath::Cos(Angle), FMath::Sin(Angle));
		const FVector2f Across(-Along.Y, Along.X);
		const float Stalk = Length * Style.Petiole;
		if (Stalk > 0.5f)
		{
			PaintLine(Canvas, Clip, Base, Base + Along * Stalk, FMath::Max(Width * 0.08f, 1.3f), FMath::Max(Width * 0.06f, 1.f), Scaled(Color, 0.75f));
		}
		const FVector2f Start = Base + Along * Stalk;
		const float Blade = FMath::Max(Length - Stalk, 1.f);
		const FVector2f Tip = Start + Along * Blade;
		const float Reach = Width * (0.6f + Style.Wave + FMath::Abs(Style.Curl)) + 2.f;
		const int32 X0 = FMath::Max(FMath::FloorToInt(FMath::Min(Start.X, Tip.X) - Reach), Clip.MinX);
		const int32 X1 = FMath::Min(FMath::CeilToInt(FMath::Max(Start.X, Tip.X) + Reach), Clip.MaxX - 1);
		const int32 Y0 = FMath::Max(FMath::FloorToInt(FMath::Min(Start.Y, Tip.Y) - Reach), Clip.MinY);
		const int32 Y1 = FMath::Min(FMath::CeilToInt(FMath::Max(Start.Y, Tip.Y) + Reach), Clip.MaxY - 1);
		const FLinearColor Sheen(Color.R * 1.7f + 0.035f, Color.G * 1.55f + 0.045f, Color.B * 1.7f + 0.035f);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2f Offset = FVector2f(X + 0.5f, Y + 0.5f) - Start;
				const float S = FVector2f::DotProduct(Offset, Along);
				if (S < 0.f || S > Blade)
				{
					continue;
				}
				const float U = S / Blade;
				const float Off = FVector2f::DotProduct(Offset, Across) - Style.Curl * Width * FMath::Sin(PI * U);
				float Half = 0.5f * Width * LeafProfile(Style, U);
				if (Style.Wave > 0.f)
				{
					Half *= 1.f + Style.Wave * FMath::Sin(2.f * PI * Style.WaveCount * U);
				}
				if (Style.Teeth > 0.f)
				{
					Half *= 1.f - Style.Teeth * FMath::Frac(U * Style.TeethCount + (Off > 0.f ? 0.5f : 0.f));
				}
				const float Coverage = Half - FMath::Abs(Off) + 0.5f;
				if (Coverage <= 0.f)
				{
					continue;
				}
				const float T = Half > 0.01f ? FMath::Clamp(Off / Half, -1.f, 1.f) : 0.f;
				float Shade = 0.8f + 0.2f * FMath::Sqrt(1.f - FMath::Abs(T));
				Shade *= T > 0.f ? 1.f + Style.Fold * 0.5f : 1.f - Style.Fold * 0.35f;
				if (Style.Twist > 0.f)
				{
					Shade *= 1.f + Style.Twist * FMath::Sin(2.f * PI * Style.WaveCount * U + 0.8f) * (T > 0.f ? 1.f : -1.f);
				}
				const float RibHalf = FMath::Max(Width * 0.035f, 0.7f) * (1.f - 0.6f * U);
				if (FMath::Abs(Off) < RibHalf && U < 0.95f)
				{
					Shade *= 1.f + Style.Rib;
				}
				if (Style.Veins > 0.f)
				{
					const float Q = (U - FMath::Abs(T) * Style.VeinSlant) * Style.VeinCount;
					const float D = FMath::Abs(Q - FMath::RoundToFloat(Q));
					Shade *= 1.f + Style.Veins * 0.2f * (1.f - FMath::SmoothStep(0.f, 0.1f, D)) * (1.f - FMath::Abs(T));
				}
				Shade *= 0.8f + 0.2f * FMath::SmoothStep(0.f, 0.25f, U);
				if (FMath::Abs(T) > 0.86f)
				{
					Shade *= 0.9f;
				}
				Shade *= 0.96f + 0.08f * Hash01(X, Y, 991);
				FLinearColor Out = Scaled(Color, Shade);
				if (Style.Gloss > 0.f)
				{
					const float Highlight = Style.Gloss * FMath::Exp(-FMath::Square((T - 0.35f) / 0.22f)) * FMath::Pow(FMath::Sin(PI * U), 1.5f);
					Out = FMath::Lerp(Out, Sheen, Highlight * 0.3f);
				}
				Canvas.Paint(X, Y, Out, Coverage);
			}
		}
	}

	FVector2f Dir2(float Angle)
	{
		return FVector2f(FMath::Cos(Angle), FMath::Sin(Angle));
	}

	/**
	 * Paints in one cell's own space: X across (-0.5 .. 0.5), Y out from the anchor (0 .. 1) where the card hangs off its
	 * branch: up the image for most sprays, down it for hanging ones. Angles are in that space too (PI/2 points away
	 * from the anchor); lengths are shares of the cell.
	 */
	struct FCellPainter
	{
		FLeafCanvas* Canvas = nullptr;
		FPixelRect Clip;
		FVector2f Origin;
		float Scale = 1.f;
		float YSign = -1.f;

		FVector2f Pixel(const FVector2f& P) const { return Origin + FVector2f(P.X * Scale, P.Y * Scale * YSign); }
		float PixelAngle(float Angle) const { return YSign < 0.f ? -Angle : Angle; }

		void Line(const FVector2f& A, const FVector2f& B, float WidthA, float WidthB, const FLinearColor& Color) const
		{
			PaintLine(*Canvas, Clip, Pixel(A), Pixel(B), WidthA * Scale, WidthB * Scale, Color);
		}

		void Leaf(const FVector2f& Base, float Angle, float Length, float Width, const FLinearColor& Color, const FLeafStyle& Style) const
		{
			PaintLeaf(*Canvas, Clip, Pixel(Base), PixelAngle(Angle), Length * Scale, Width * Scale, Color, Style);
		}
	};

	/** A cell's painter: X across and Y up the image, both -0.5 .. 0.5 from the cell's middle, where its card is centred. */
	FCellPainter CellPainter(FLeafCanvas& Canvas, ELeafCell Cell)
	{
		const int32 Index = static_cast<int32>(Cell);
		const int32 MinX = (Index % 4) * CellSize;
		const int32 MinY = (Index / 4) * CellSize;
		FCellPainter Painter;
		Painter.Canvas = &Canvas;
		Painter.Clip = { MinX + CellMargin, MinY + CellMargin, MinX + CellSize - CellMargin, MinY + CellSize - CellMargin };
		Painter.Scale = static_cast<float>(CellSize - 2 * CellMargin);
		Painter.Origin = FVector2f(MinX + CellSize * 0.5f, MinY + CellSize * 0.5f);
		Painter.YSign = -1.f;
		return Painter;
	}

	/** A colour from Palette by depth (0 deep in the spray, painted first; 1 on top in the light), with some scatter. */
	FLinearColor Pick(const TArray<FLinearColor>& Palette, float Depth, FRandomStream& Random)
	{
		const float At = FMath::Clamp(Depth * (Palette.Num() - 1) + Random.FRandRange(-0.7f, 0.7f), 0.f, Palette.Num() - 1.f);
		const int32 Low = FMath::FloorToInt(At);
		const int32 High = FMath::Min(Low + 1, Palette.Num() - 1);
		return Scaled(FMath::Lerp(Palette[Low], Palette[High], At - Low), Random.FRandRange(0.92f, 1.08f));
	}

	/** A leaf waiting to be painted, so a spray's leaves go on back to front. */
	struct FLeafJob
	{
		FVector2f Base;
		float Angle = 0.f;
		float Length = 0.f;
		float Width = 0.f;
		float Depth = 0.f;
		float Curl = 0.f;
		int32 Palette = 0;
	};

	void PaintJobs(const FCellPainter& Painter, TArray<FLeafJob>& Jobs, const TArray<TArray<FLinearColor>>& Palettes, FLeafStyle Style, FRandomStream& Random)
	{
		Jobs.Sort([](const FLeafJob& A, const FLeafJob& B) { return A.Depth < B.Depth; });
		for (const FLeafJob& Job : Jobs)
		{
			Style.Curl = Job.Curl;
			Painter.Leaf(Job.Base, Job.Angle, Job.Length, Job.Width, Pick(Palettes[Job.Palette], Job.Depth, Random), Style);
		}
	}

	/** How a clump of leaves is painted. Lengths are shares of the cell. */
	struct FClumpPaint
	{
		/** From deep inside the clump (painted first, darkest) to its sunlit outer leaves. */
		TArray<FLinearColor> Palette;
		FLeafStyle Leaf;
		/** Leaflets in pairs along short stalks (a rain tree's feathery shoots), or single leaves (a bush). */
		bool bPinnate = false;
		int32 Sprays = 100;
		int32 Pairs = 8;
		FVector2f LeafLength = FVector2f(0.04f, 0.055f);
		FVector2f LeafWidth = FVector2f(0.02f, 0.028f);
		/** The solid mass's radius. */
		float Radius = 0.33f;
		/** Heads of red ixora flowers among the leaves. */
		int32 Flowers = 0;
	};

	/**
	 * A clump of leaves centred in its cell: a solid mass (so a card is opaque through its middle and no sky shows
	 * through a crown), its outline lobed; leaves over it from the middle out, the deepest darkest, reaching past the
	 * mass at its edge so the clump's outline is leaves.
	 */
	void PaintClump(const FCellPainter& Painter, int32 Seed, const FClumpPaint& Style)
	{
		FRandomStream Random(Seed);
		const float Phases[3] = { Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(0.f, 2.f * PI) };
		auto Reach = [&](float Angle)
		{
			return Style.Radius * (1.f + 0.09f * FMath::Sin(3.f * Angle + Phases[0]) + 0.06f * FMath::Sin(5.f * Angle + Phases[1]) + 0.04f * FMath::Sin(8.f * Angle + Phases[2]));
		};
		FLeafCanvas& Canvas = *Painter.Canvas;
		const FLinearColor& Deep = Style.Palette[0];
		for (int32 Y = Painter.Clip.MinY; Y < Painter.Clip.MaxY; ++Y)
		{
			for (int32 X = Painter.Clip.MinX; X < Painter.Clip.MaxX; ++X)
			{
				const FVector2f Local((X + 0.5f - Painter.Origin.X) / Painter.Scale, (Y + 0.5f - Painter.Origin.Y) / (Painter.Scale * Painter.YSign));
				const float Edge = Reach(FMath::Atan2(Local.Y, Local.X)) * 0.86f;
				const float Coverage = (Edge - Local.Size()) * Painter.Scale + 0.5f;
				if (Coverage <= 0.f)
				{
					continue;
				}
				// Mottled, a little lighter toward its edge.
				const float Mottle = FMath::PerlinNoise2D(FVector2D(X / 9.0, Y / 9.0));
				const float Out = Local.Size() / FMath::Max(Edge, 0.01f);
				Canvas.Paint(X, Y, Scaled(Deep, (0.8f + 0.3f * Out) * (0.9f + 0.18f * Mottle)), Coverage);
			}
		}
		TArray<FLeafJob> Jobs;
		for (int32 Spray = 0; Spray < Style.Sprays; ++Spray)
		{
			const float Angle = Random.FRandRange(0.f, 2.f * PI);
			const float Edge = Reach(Angle);
			// Evenly over the mass, pointing out from its middle; the deepest (in the middle and low) painted first.
			const float Out = FMath::Sqrt(Random.FRand()) * Edge * 0.9f;
			const FVector2f Base = Dir2(Angle) * Out;
			const float Depth = FMath::Clamp(0.6f * Out / Edge + 0.4f * (0.5f + 0.5f * Base.Y / Style.Radius) + Random.FRandRange(-0.12f, 0.12f), 0.f, 1.f);
			const float Heading = Angle + Random.FRandRange(-0.65f, 0.65f);
			if (Style.bPinnate)
			{
				const float Stalk = Random.FRandRange(0.075f, 0.12f);
				for (int32 Pair = 0; Pair < Style.Pairs; ++Pair)
				{
					const float T = (Pair + 0.5f) / Style.Pairs;
					const FVector2f At = Base + Dir2(Heading) * Stalk * T;
					const float Size = 1.f - 0.4f * T;
					for (const float Side : { -1.f, 1.f })
					{
						FLeafJob Job;
						Job.Base = At;
						Job.Angle = Heading + Side * Random.FRandRange(0.85f, 1.2f) * (1.f - 0.25f * T);
						Job.Length = Random.FRandRange(Style.LeafLength.X, Style.LeafLength.Y) * Size;
						Job.Width = Random.FRandRange(Style.LeafWidth.X, Style.LeafWidth.Y) * Size;
						Job.Depth = Depth;
						Job.Curl = Side * Random.FRandRange(0.f, 0.12f);
						Jobs.Add(Job);
					}
				}
				FLeafJob Tip;
				Tip.Base = Base + Dir2(Heading) * Stalk;
				Tip.Angle = Heading;
				Tip.Length = Style.LeafLength.X * 0.8f;
				Tip.Width = Style.LeafWidth.X * 0.8f;
				Tip.Depth = Depth;
				Jobs.Add(Tip);
			}
			else
			{
				FLeafJob Job;
				Job.Base = Base;
				Job.Angle = Heading;
				Job.Length = Random.FRandRange(Style.LeafLength.X, Style.LeafLength.Y);
				Job.Width = Random.FRandRange(Style.LeafWidth.X, Style.LeafWidth.Y);
				Job.Depth = Depth;
				Job.Curl = Random.FRandRange(-0.15f, 0.15f);
				Jobs.Add(Job);
			}
		}
		PaintJobs(Painter, Jobs, { Style.Palette }, Style.Leaf, Random);

		// Ixora: round heads of small red florets out among the upper leaves.
		FLeafStyle Petal;
		Petal.WidestAt = 0.55f;
		Petal.BaseShape = 0.5f;
		Petal.TipShape = 0.5f;
		Petal.Fold = 0.1f;
		Petal.Rib = 0.f;
		for (int32 Flower = 0; Flower < Style.Flowers; ++Flower)
		{
			const float Angle = Random.FRandRange(0.15f * PI, 0.85f * PI) + (Random.FRand() < 0.3f ? PI : 0.f);
			const FVector2f Head = Dir2(Angle) * FMath::Sqrt(Random.FRandRange(0.15f, 1.f)) * Style.Radius * 0.9f;
			for (int32 Floret = 0; Floret < 16; ++Floret)
			{
				const FVector2f At = Head + Dir2(Random.FRandRange(0.f, 2.f * PI)) * Random.FRandRange(0.f, 0.035f);
				const FLinearColor Red = FMath::Lerp(FLinearColor(0.42f, 0.04f, 0.02f), FLinearColor(0.75f, 0.16f, 0.04f), Random.FRand());
				for (int32 PetalIndex = 0; PetalIndex < 4; ++PetalIndex)
				{
					Painter.Leaf(At, PetalIndex * 0.5f * PI + Random.FRandRange(-0.2f, 0.2f), 0.012f, 0.009f, Red, Petal);
				}
			}
		}
	}

	/**
	 * A casuarina's tuft: its jointed, needle-like twigs hanging from a branchlet across the top in long fine strands,
	 * crowded and dark in the middle (painted solid there), splaying, wispier and paler toward their ends.
	 */
	void PaintCasuarina(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Palette = { { 0.02f, 0.04f, 0.02f }, { 0.04f, 0.07f, 0.032f }, { 0.065f, 0.11f, 0.05f }, { 0.1f, 0.16f, 0.07f }, { 0.14f, 0.205f, 0.09f } };
		FLeafCanvas& Canvas = *Painter.Canvas;
		// The mass: a drop hanging from the top, widest a third of the way down.
		auto HalfWidth = [](float Down)
		{
			// The sine clamped: sin(pi) is a hair under zero in float, and a fractional power of that is NaN.
			return Down < 0.f || Down > 1.f ? 0.f : 0.3f * FMath::Pow(FMath::Max(FMath::Sin(PI * FMath::Min(Down * 1.25f, 1.f)), 0.f), 0.6f) * (1.f - 0.45f * Down);
		};
		for (int32 Y = Painter.Clip.MinY; Y < Painter.Clip.MaxY; ++Y)
		{
			for (int32 X = Painter.Clip.MinX; X < Painter.Clip.MaxX; ++X)
			{
				const FVector2f Local((X + 0.5f - Painter.Origin.X) / Painter.Scale, (Y + 0.5f - Painter.Origin.Y) / (Painter.Scale * Painter.YSign));
				const float Down = (0.3f - Local.Y) / 0.62f;
				const float Coverage = (HalfWidth(Down) * 0.85f - FMath::Abs(Local.X)) * Painter.Scale + 0.5f;
				if (Coverage <= 0.f)
				{
					continue;
				}
				const float Mottle = FMath::PerlinNoise2D(FVector2D(X / 7.0, Y / 13.0));
				Canvas.Paint(X, Y, Scaled(Palette[0], 0.9f + 0.2f * Mottle), Coverage);
			}
		}
		// The strands, from along the top: hanging, splaying a little toward the sides, curving down under their weight.
		struct FStrand
		{
			FVector2f Start;
			float Angle = 0.f;
			float Length = 0.f;
			float Depth = 0.f;
		};
		TArray<FStrand> Strands;
		for (int32 Index = 0; Index < 420; ++Index)
		{
			const float Across = Random.FRandRange(-1.f, 1.f);
			FStrand Strand;
			Strand.Start = FVector2f(Across * 0.28f, Random.FRandRange(0.08f, 0.36f) - 0.12f * Across * Across);
			Strand.Angle = -0.5f * PI + Across * 0.45f + Random.FRandRange(-0.18f, 0.18f);
			Strand.Length = Random.FRandRange(0.24f, 0.5f) * (1.f - 0.35f * FMath::Abs(Across));
			Strand.Depth = FMath::Clamp(0.5f + 0.5f * FMath::Abs(Across) + Random.FRandRange(-0.3f, 0.3f), 0.f, 1.f);
			Strands.Add(Strand);
		}
		Strands.Sort([](const FStrand& A, const FStrand& B) { return A.Depth < B.Depth; });
		for (const FStrand& Strand : Strands)
		{
			const FLinearColor Color = Pick(Palette, Strand.Depth, Random);
			FVector2f At = Strand.Start;
			float Angle = Strand.Angle;
			constexpr int32 Segments = 4;
			for (int32 Segment = 0; Segment < Segments; ++Segment)
			{
				// Each joint turns it further toward straight down.
				Angle = FMath::Lerp(Angle, -0.5f * PI, 0.3f);
				const FVector2f Next = At + Dir2(Angle) * Strand.Length / Segments;
				const float T0 = static_cast<float>(Segment) / Segments;
				const float T1 = (Segment + 1.f) / Segments;
				Painter.Line(At, Next, FMath::Lerp(0.011f, 0.004f, T0), FMath::Lerp(0.011f, 0.004f, T1), Scaled(Color, 1.f + 0.12f * T1));
				At = Next;
			}
		}
	}

	/**
	 * A coconut frond along the bottom row: the rib from left (base) to right (tip), its leaflets crowded both sides of
	 * it in two layers and raking toward the tip, longest a third of the way along.
	 */
	void PaintPalmFrond(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(844);
		const float MidY = (Rect.MinY + Rect.MaxY) * 0.5f;
		const float Start = static_cast<float>(Rect.MinX);
		const float Span = static_cast<float>(Rect.MaxX - Rect.MinX);
		const float Reach = (Rect.MaxY - Rect.MinY) * 0.48f;
		FLeafStyle Style;
		Style.WidestAt = 0.3f;
		Style.BaseShape = 0.5f;
		Style.TipShape = 1.3f;
		Style.Fold = 0.35f;
		Style.Rib = 0.2f;
		Style.Gloss = 0.35f;
		const TArray<FLinearColor> Palette = { { 0.06f, 0.1f, 0.022f }, { 0.1f, 0.15f, 0.03f }, { 0.15f, 0.2f, 0.04f }, { 0.21f, 0.26f, 0.055f } };
		constexpr int32 Leaflets = 86;
		for (int32 Layer = 0; Layer < 2; ++Layer)
		{
			for (int32 Index = 0; Index < Leaflets; ++Index)
			{
				const float U = 0.1f + 0.88f * (Index + (Layer ? 0.5f : 0.f)) / Leaflets;
				const FVector2f At(Start + Span * U, MidY);
				const float Envelope = FMath::Pow(FMath::Max(FMath::Sin(PI * FMath::Min((U - 0.08f) * 1.2f, 1.f)), 0.f), 0.4f) * (1.f - 0.3f * U);
				for (const float Side : { -1.f, 1.f })
				{
					const float Angle = Side * Random.FRandRange(0.55f, 0.72f);
					const FLinearColor Color = Pick(Palette, FMath::Clamp(0.35f * Layer + 0.4f * Random.FRand() + 0.3f * U, 0.f, 1.f), Random);
					const float Length = Reach * Envelope / FMath::Sin(FMath::Abs(Angle)) * Random.FRandRange(0.88f, 1.f) + 10.f;
					Style.Curl = Side * Random.FRandRange(0.05f, 0.18f);
					PaintLeaf(Canvas, Rect, At, Angle, Length, Random.FRandRange(15.f, 21.f), Color, Style);
				}
			}
		}
		PaintLine(Canvas, Rect, FVector2f(Start, MidY), FVector2f(Start + Span, MidY), 14.f, 3.f, FLinearColor(0.2f, 0.18f, 0.06f));
	}

	/** Where a spray's card goes on its cell: its 8-sided outline in cell space and the mapping to atlas UVs. */
	struct FCardShape
	{
		TArray<FVector2f> Outline;
		FVector2f Middle = FVector2f::ZeroVector;
		FVector2f Origin = FVector2f::ZeroVector;
		float Scale = 1.f;
		float YSign = -1.f;

		FVector2f UV(const FVector2f& Local) const
		{
			return FVector2f((Origin.X + Local.X * Scale) / AtlasSize, (Origin.Y + Local.Y * Scale * YSign) / AtlasSize);
		}
	};

	/**
	 * The painting's 8-sided hull: for eight directions, how far its leaves reach (every pixel over a quarter opaque),
	 * plus a few pixels. The card is cut to it, so little of it is clear pixels the GPU still has to shade.
	 */
	FCardShape CardShapeOf(const FLeafCanvas& Canvas, ELeafCell Cell)
	{
		const FCellPainter Painter = CellPainter(const_cast<FLeafCanvas&>(Canvas), Cell);
		FCardShape Shape;
		Shape.Origin = Painter.Origin;
		Shape.Scale = Painter.Scale;
		Shape.YSign = Painter.YSign;
		FVector2f Directions[8];
		float Reach[8];
		for (int32 Index = 0; Index < 8; ++Index)
		{
			Directions[Index] = Dir2(Index * 0.25f * PI);
			Reach[Index] = -10.f;
		}
		bool bAny = false;
		for (int32 Y = Painter.Clip.MinY; Y < Painter.Clip.MaxY; ++Y)
		{
			for (int32 X = Painter.Clip.MinX; X < Painter.Clip.MaxX; ++X)
			{
				if (Canvas.Pixels[Y * Canvas.Size + X].A < 0.25f)
				{
					continue;
				}
				bAny = true;
				const FVector2f Local((X + 0.5f - Painter.Origin.X) / Painter.Scale, (Y + 0.5f - Painter.Origin.Y) / (Painter.Scale * Painter.YSign));
				for (int32 Index = 0; Index < 8; ++Index)
				{
					Reach[Index] = FMath::Max(Reach[Index], FVector2f::DotProduct(Local, Directions[Index]));
				}
			}
		}
		if (!bAny)
		{
			Shape.Outline = { { -0.5f, -0.5f }, { 0.5f, -0.5f }, { 0.5f, 0.5f }, { -0.5f, 0.5f } };
			Shape.Middle = FVector2f::ZeroVector;
			return Shape;
		}
		const float Pad = 3.f / Painter.Scale;
		const float Limit = 0.5f + static_cast<float>(CellMargin) / Painter.Scale;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector2f& A = Directions[Index];
			const FVector2f& B = Directions[(Index + 1) % 8];
			const float MA = Reach[Index] + Pad;
			const float MB = Reach[(Index + 1) % 8] + Pad;
			const float Determinant = A.X * B.Y - A.Y * B.X;
			FVector2f Corner((MA * B.Y - MB * A.Y) / Determinant, (A.X * MB - B.X * MA) / Determinant);
			Corner.X = FMath::Clamp(Corner.X, -Limit, Limit);
			Corner.Y = FMath::Clamp(Corner.Y, -Limit, Limit);
			Shape.Outline.Add(Corner);
			Shape.Middle += Corner / 8.f;
		}
		return Shape;
	}

	struct FLeafAtlas
	{
		FLeafCanvas Canvas{ AtlasSize };
		FCardShape Shapes[static_cast<int32>(ELeafCell::Count)];
		/** The palm frond's strip, as UVs. */
		FVector2f FrondMin;
		FVector2f FrondMax;

		const FCardShape& Shape(ELeafCell Cell) const { return Shapes[static_cast<int32>(Cell)]; }
	};

	/**
	 * Clear pixels take the colour of the leaves nearby (each cell's average, then grown out from the leaves), so the
	 * smaller mips never fringe a spray with another colour.
	 */
	void PadColours(FLeafCanvas& Canvas)
	{
		const int32 Size = Canvas.Size;
		for (int32 CellY = 0; CellY < 4; ++CellY)
		{
			for (int32 CellX = 0; CellX < 4; ++CellX)
			{
				FLinearColor Sum(0.f, 0.f, 0.f, 0.f);
				float Weight = 0.f;
				for (int32 Y = CellY * CellSize; Y < (CellY + 1) * CellSize; ++Y)
				{
					for (int32 X = CellX * CellSize; X < (CellX + 1) * CellSize; ++X)
					{
						const FLinearColor& Pixel = Canvas.Pixels[Y * Size + X];
						Sum += FLinearColor(Pixel.R, Pixel.G, Pixel.B, 0.f) * Pixel.A;
						Weight += Pixel.A;
					}
				}
				const FLinearColor Average = Weight > 0.f ? Sum / Weight : FLinearColor(0.05f, 0.1f, 0.02f);
				for (int32 Y = CellY * CellSize; Y < (CellY + 1) * CellSize; ++Y)
				{
					for (int32 X = CellX * CellSize; X < (CellX + 1) * CellSize; ++X)
					{
						FLinearColor& Pixel = Canvas.Pixels[Y * Size + X];
						if (Pixel.A <= 0.f)
						{
							Pixel = FLinearColor(Average.R, Average.G, Average.B, 0.f);
						}
					}
				}
			}
		}
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			const TArray<FLinearColor> Before = Canvas.Pixels;
			ParallelFor(Size, [&](int32 Y)
			{
				for (int32 X = 0; X < Size; ++X)
				{
					if (Before[Y * Size + X].A > 0.f)
					{
						continue;
					}
					FLinearColor Sum(0.f, 0.f, 0.f, 0.f);
					float Weight = 0.f;
					for (int32 DY = -1; DY <= 1; ++DY)
					{
						for (int32 DX = -1; DX <= 1; ++DX)
						{
							const int32 NX = X + DX;
							const int32 NY = Y + DY;
							if (NX < 0 || NY < 0 || NX >= Size || NY >= Size || NX / CellSize != X / CellSize || NY / CellSize != Y / CellSize)
							{
								continue;
							}
							const FLinearColor& Near = Before[NY * Size + NX];
							const float W = Near.A > 0.f ? 1.f : 0.f;
							Sum += FLinearColor(Near.R, Near.G, Near.B, 0.f) * W;
							Weight += W;
						}
					}
					if (Weight > 0.f)
					{
						const FLinearColor Grown = Sum / Weight;
						// A trace of alpha marks it grown, so the next pass grows from it; cleared at the end.
						Canvas.Pixels[Y * Size + X] = FLinearColor(Grown.R, Grown.G, Grown.B, 1e-6f);
					}
				}
			});
		}
		for (FLinearColor& Pixel : Canvas.Pixels)
		{
			if (Pixel.A < 0.001f)
			{
				Pixel.A = 0.f;
			}
		}
	}

	/** The rain tree's leaves: fresh yellow-greens, leaflets in pairs along feathery shoots. */
	FClumpPaint RainPaint(bool bDense)
	{
		FClumpPaint Paint;
		Paint.Palette = { { 0.03f, 0.06f, 0.012f }, { 0.055f, 0.11f, 0.02f }, { 0.095f, 0.18f, 0.03f }, { 0.15f, 0.26f, 0.045f }, { 0.215f, 0.33f, 0.065f } };
		Paint.Leaf.WidestAt = 0.5f;
		Paint.Leaf.BaseShape = 0.55f;
		Paint.Leaf.TipShape = 0.65f;
		Paint.Leaf.Fold = 0.2f;
		Paint.Leaf.Rib = 0.1f;
		Paint.Leaf.Gloss = 0.2f;
		Paint.bPinnate = true;
		Paint.Sprays = bDense ? 150 : 125;
		Paint.Pairs = 8;
		Paint.LeafLength = FVector2f(0.036f, 0.05f);
		Paint.LeafWidth = FVector2f(0.019f, 0.026f);
		Paint.Radius = bDense ? 0.34f : 0.32f;
		return Paint;
	}

	/** A bush's leaves: glossy deep greens, single, veined; with flowers, red ixora heads among them. */
	FClumpPaint BushPaint(bool bFlowers)
	{
		FClumpPaint Paint;
		Paint.Palette = { { 0.018f, 0.045f, 0.012f }, { 0.032f, 0.08f, 0.018f }, { 0.055f, 0.125f, 0.026f }, { 0.09f, 0.19f, 0.04f }, { 0.14f, 0.26f, 0.06f } };
		Paint.Leaf.WidestAt = 0.45f;
		Paint.Leaf.BaseShape = 0.7f;
		Paint.Leaf.TipShape = 1.1f;
		Paint.Leaf.Fold = 0.3f;
		Paint.Leaf.Rib = 0.2f;
		Paint.Leaf.Veins = 0.4f;
		Paint.Leaf.VeinCount = 7.f;
		Paint.Leaf.Gloss = 0.55f;
		Paint.Sprays = 230;
		Paint.LeafLength = FVector2f(0.075f, 0.1f);
		Paint.LeafWidth = FVector2f(0.035f, 0.048f);
		Paint.Radius = 0.31f;
		Paint.Flowers = bFlowers ? 7 : 0;
		return Paint;
	}

	void PaintAtlas(FLeafAtlas& Atlas)
	{
		FLeafCanvas& Canvas = Atlas.Canvas;
		PaintClump(CellPainter(Canvas, ELeafCell::RainA), 822, RainPaint(false));
		PaintClump(CellPainter(Canvas, ELeafCell::RainB), 823, RainPaint(true));
		PaintCasuarina(CellPainter(Canvas, ELeafCell::CasuarinaA), 841);
		PaintCasuarina(CellPainter(Canvas, ELeafCell::CasuarinaB), 842);
		PaintClump(CellPainter(Canvas, ELeafCell::Bush), 861, BushPaint(false));
		PaintClump(CellPainter(Canvas, ELeafCell::BushFlower), 862, BushPaint(true));
		const FPixelRect Frond{ CellMargin, 3 * CellSize + CellMargin, AtlasSize - CellMargin, AtlasSize - CellMargin };
		PaintPalmFrond(Canvas, Frond);
		Atlas.FrondMin = FVector2f(static_cast<float>(Frond.MinX) / AtlasSize, static_cast<float>(Frond.MinY) / AtlasSize);
		Atlas.FrondMax = FVector2f(static_cast<float>(Frond.MaxX) / AtlasSize, static_cast<float>(Frond.MaxY) / AtlasSize);
		for (int32 Index = 0; Index < static_cast<int32>(ELeafCell::Count); ++Index)
		{
			Atlas.Shapes[Index] = CardShapeOf(Canvas, static_cast<ELeafCell>(Index));
		}
		PadColours(Canvas);
	}

	/** A texture with alpha whose mips keep the leaves' coverage, so far trees do not thin out. */
	UTexture2D* SaveLeafTexture(const FString& Name, const FLeafCanvas& Canvas)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		TArray<FColor> Bytes;
		Bytes.SetNumUninitialized(Canvas.Pixels.Num());
		for (int32 Index = 0; Index < Canvas.Pixels.Num(); ++Index)
		{
			Bytes[Index] = Canvas.Pixels[Index].ToFColor(true);
		}
		// A PNG copy under Saved (not in source control), to look at the leaves outside the editor.
		FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / (Name + TEXT(".png"))), FImageView(Bytes.GetData(), Canvas.Size, Canvas.Size));
		UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Canvas.Size, Canvas.Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_World;
		Texture->bDoScaleMipsForAlphaCoverage = true;
		Texture->AlphaCoverageThresholds = FVector4(0.f, 0.f, 0.f, 0.42f);
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Materials.

	using FPin = FIronveilMaterialPin;

	/** Bark and leaves sway together: the same wind, weighted by the vertex alpha (0 at the root, 1 at the tips). */
	constexpr float TreeWindAmplitude = 16.f;
	constexpr float TreeWindSpeed = 1.1f;

	UMaterial* MakeLeavesMaterial(UTexture2D* Atlas, UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Leaves"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Masked;
		Material->TwoSided = true;
		Material->OpacityMaskClipValue = 0.42f;
		Material->SetShadingModel(MSM_TwoSidedFoliage);
		FIronveilMaterialGraph Graph(*Material);
		const FPin Leaves = Graph.Texture(Atlas, Graph.TexCoord(0));
		const FPin Vertex = Graph.VertexColor();
		const FPin Tint = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		const FPin BackShade = Graph.Lerp(Graph.Scalar(0.8f), Graph.Scalar(1.f), Graph.Add(Graph.Mul(Graph.TwoSidedSign(), Graph.Scalar(0.5f)), Graph.Scalar(0.5f)));
		const FPin Albedo = Graph.Mul(Graph.Mul(Leaves, Tint), Graph.MacroVariation(Macro, 0.12f));
		Graph.Output(Graph.Mul(Albedo, BackShade), MP_BaseColor);
		// Sunlight through the leaves, a little warmer than their colour: the shaded side of a crown glows instead of
		// going black (the two-sided foliage model, supported on phones too).
		Graph.Output(Graph.Mul(Albedo, Graph.Color(FLinearColor(0.68f, 0.78f, 0.42f))), MP_SubsurfaceColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output({ Leaves.Expression, 4 }, MP_OpacityMask);
		// Matte, with little specular: seen at a glancing angle, leaves would mirror the sky and wash out to white; the
		// gloss is painted into the leaves instead.
		Graph.Output(Graph.Scalar(0.85f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.1f), MP_Specular);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, TreeWindAmplitude, TreeWindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** M_BD_Bark: albedo (roughness in its alpha) and normal map as parameters, times the vertex tint and shade. */
	UMaterial* MakeBarkMaterial(UTexture2D* Albedo, UTexture2D* Normal, UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Bark"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Bark = Graph.TextureParameter(TEXT("Bark"), Albedo, UV);
		const FPin BarkNormal = Graph.TextureParameter(TEXT("BarkNormal"), Normal, UV, /*bNormalMap*/ true);
		const FPin Vertex = Graph.VertexColor();
		const FPin Tint = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		Graph.Output(Graph.Mul(Graph.Mul({ Bark.Expression, 0 }, Tint), Graph.MacroVariation(Macro, 0.1f)), MP_BaseColor);
		Graph.Output({ Bark.Expression, 4 }, MP_Roughness);
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
		Graph.Output({ BarkNormal.Expression, 0 }, MP_Normal);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, TreeWindAmplitude, TreeWindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeBarkInstance(UMaterial* Parent, const FString& Name, UTexture2D* Albedo, UTexture2D* Normal)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !Parent || !Albedo || !Normal)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Bark")), Albedo);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BarkNormal")), Normal);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The crown's envelope: the space a species fills, its silhouette.

	struct FEnvelope
	{
		/** The crown's axis (X, Y); Z unused. */
		FVector3f Center = FVector3f::ZeroVector;
		float Bottom = 300.f;
		float Top = 1100.f;
		float Radius = 550.f;
		/** Its Y radius over its X radius. */
		float Squash = 1.f;
		/** Height share where it is widest. */
		float WidestAt = 0.45f;
		/** Shapes below and above the widest point: 0.5 round, less boxy (flat), more tapering. */
		float Lower = 0.5f;
		float Upper = 0.5f;
		/** Lobes round it, so no crown is a smooth ball. */
		float Lumps = 0.1f;
		float Phase = 0.f;

		float RadiusAt(float H, float Azimuth) const
		{
			const float X = H < WidestAt ? (WidestAt - H) / WidestAt : (H - WidestAt) / (1.f - WidestAt);
			const float Profile = FMath::Pow(FMath::Max(1.f - X * X, 0.f), H < WidestAt ? Lower : Upper);
			const float Lump = 1.f + Lumps * (0.55f * FMath::Cos(3.f * Azimuth + Phase + 2.5f * H) + 0.3f * FMath::Cos(5.f * Azimuth + Phase * 1.7f - 3.f * H)
				+ 0.15f * FMath::Cos(2.f * Azimuth + Phase * 0.6f));
			return Radius * Profile * Lump;
		}

		/** 0 on the axis, 1 on the surface, over 1 outside. */
		float Inside(const FVector3f& P) const
		{
			const float H = (P.Z - Bottom) / (Top - Bottom);
			if (H <= 0.f || H >= 1.f)
			{
				return 10.f;
			}
			const float DX = P.X - Center.X;
			const float DY = (P.Y - Center.Y) / Squash;
			const float R = RadiusAt(H, FMath::Atan2(DY, DX));
			return R > 1.f ? FMath::Sqrt(DX * DX + DY * DY) / R : 10.f;
		}

		/** How far along Direction from From the envelope ends (having entered it, if From starts below it). */
		float DistanceToSurface(const FVector3f& From, const FVector3f& Direction) const
		{
			bool bEntered = false;
			float LastInside = 0.f;
			for (float T = 0.f; T < 4000.f; T += 10.f)
			{
				if (Inside(From + Direction * T) <= 1.f)
				{
					bEntered = true;
					LastInside = T;
				}
				else if (bEntered)
				{
					break;
				}
			}
			return bEntered ? LastInside : Radius * 0.4f;
		}

		float HeightShare(const FVector3f& P) const
		{
			return FMath::Clamp((P.Z - Bottom) / (Top - Bottom), 0.f, 1.f);
		}
	};

	// -------------------------------------------------------------------------------------------------------------------
	// Stems: trunks, limbs, branches and twigs as continuous tapering tubes.

	constexpr int32 BarkSection = 0;
	constexpr int32 LeafSection = 1;
	constexpr float GoldenAngle = 2.39996f;

	struct FStem
	{
		TArray<FVector3f> Points;
		TArray<float> Radii;
		TArray<float> Lengths;
		int32 Level = 0;
		float WindStart = 0.f;
		float WindEnd = 0.f;
		/** The root flare at the foot of a trunk: how much wider, and in how many lobes. */
		float Flare = 0.f;
		int32 FlareLobes = 5;
		float FlareHeight = 100.f;
		float FlarePhase = 0.f;
		/** An uneven section, so a trunk is never a perfect cylinder. */
		float Bumpy = 0.f;
		float BumpPhase = 0.f;
		/** A prop root or a culm base: it ends in the ground, no tip. */
		bool bBuried = false;
		/** Bark dark where it meets the ground (trunks) or its parent (in the crotch). */
		bool bGrounded = false;

		float Length() const { return Lengths.Num() ? Lengths.Last() : 0.f; }

		int32 Find(float T, float& Alpha) const
		{
			const float Distance = FMath::Clamp(T, 0.f, 1.f) * Length();
			int32 Index = 0;
			while (Index + 2 < Lengths.Num() && Lengths[Index + 1] < Distance)
			{
				++Index;
			}
			const float Span = FMath::Max(Lengths[Index + 1] - Lengths[Index], 0.001f);
			Alpha = FMath::Clamp((Distance - Lengths[Index]) / Span, 0.f, 1.f);
			return Index;
		}

		FVector3f At(float T) const
		{
			float Alpha = 0.f;
			const int32 Index = Find(T, Alpha);
			return FMath::Lerp(Points[Index], Points[Index + 1], Alpha);
		}

		FVector3f DirectionAt(float T) const
		{
			float Alpha = 0.f;
			const int32 Index = Find(T, Alpha);
			const FVector3f Here = (Points[Index + 1] - Points[Index]).GetSafeNormal();
			const int32 Next = FMath::Min(Index + 1, Points.Num() - 2);
			const FVector3f There = (Points[Next + 1] - Points[Next]).GetSafeNormal();
			return FMath::Lerp(Here, There, Alpha).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		}

		float RadiusAt(float T) const
		{
			float Alpha = 0.f;
			const int32 Index = Find(T, Alpha);
			return FMath::Lerp(Radii[Index], Radii[Index + 1], Alpha);
		}

		float WindAt(float T) const { return FMath::Lerp(WindStart, WindEnd, FMath::Clamp(T, 0.f, 1.f)); }
	};

	FVector3f Bezier(const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, float T)
	{
		const float S = 1.f - T;
		return A * (S * S * S) + B * (3.f * S * S * T) + C * (3.f * S * T * T) + D * (T * T * T);
	}

	void Perpendiculars(const FVector3f& Direction, FVector3f& A, FVector3f& B)
	{
		const FVector3f Helper = FMath::Abs(Direction.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector;
		A = FVector3f::CrossProduct(Helper, Direction).GetSafeNormal();
		B = FVector3f::CrossProduct(Direction, A);
	}

	/** A stem along a curve from Start (leaving along StartDirection) to End (arriving along EndDirection), bowed a little sideways. */
	FStem MakeStem(const FVector3f& Start, const FVector3f& StartDirection, const FVector3f& End, const FVector3f& EndDirection, float StartRadius, float EndRadius, float Wiggle,
		FRandomStream& Random, int32 Samples)
	{
		FStem Stem;
		const float Span = FVector3f::Distance(Start, End);
		const FVector3f C1 = Start + StartDirection * Span * 0.36f;
		const FVector3f C2 = End - EndDirection * Span * 0.36f;
		FVector3f SideA;
		FVector3f SideB;
		Perpendiculars((End - Start).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector), SideA, SideB);
		const float Phase = Random.FRandRange(0.f, 2.f * PI);
		const FVector3f Bow = (SideA * FMath::Cos(Phase) + SideB * FMath::Sin(Phase)) * Wiggle * Span;
		const FVector3f Kink = (SideA * FMath::Sin(Phase) - SideB * FMath::Cos(Phase)) * Wiggle * Span * 0.45f;
		float Length = 0.f;
		for (int32 Index = 0; Index <= Samples; ++Index)
		{
			const float T = static_cast<float>(Index) / Samples;
			const FVector3f Point = Bezier(Start, C1, C2, End, T) + Bow * FMath::Sin(PI * T) + Kink * FMath::Sin(2.f * PI * T);
			if (Index > 0)
			{
				Length += FVector3f::Distance(Point, Stem.Points.Last());
			}
			Stem.Points.Add(Point);
			Stem.Lengths.Add(Length);
			Stem.Radii.Add(FMath::Lerp(StartRadius, EndRadius, FMath::Pow(T, 0.85f)));
		}
		return Stem;
	}

	FLinearColor WithWind(const FLinearColor& Color, float Wind)
	{
		return FLinearColor(FMath::Clamp(Color.R, 0.f, 1.f), FMath::Clamp(Color.G, 0.f, 1.f), FMath::Clamp(Color.B, 0.f, 1.f), FMath::Clamp(Wind, 0.f, 1.f));
	}

	/**
	 * A stem's bark: Rings + 1 rings of Sides + 1 vertices (the seam doubled for its UVs), the trunk's rings closer
	 * near the ground where its flare is. UVs go a whole number of times round and keep the texture square along the
	 * stem; tangents run with U, for the normal map. Normals come from the surface itself, so flares and bumps light.
	 */
	void AddStemMesh(FIronveilMeshBuilder& Mesh, const FStem& Stem, int32 Sides, int32 Rings, const FLinearColor& Tint, float BarkTile, bool bMoss)
	{
		const float Length = Stem.Length();
		if (Length < 1.f || Sides < 3 || Rings < 1)
		{
			return;
		}
		const float Round = 2.f * PI * FMath::Max(Stem.RadiusAt(0.5f), 0.5f);
		const int32 Wraps = FMath::Max(1, FMath::RoundToInt(Round / BarkTile));
		const float TileLength = Round / Wraps;
		const int32 Columns = Sides + 1;

		TArray<FVector3f> Positions;
		TArray<FVector3f> Radials;
		TArray<float> Ts;
		Positions.SetNumUninitialized((Rings + 1) * Columns);
		Radials.SetNumUninitialized((Rings + 1) * Columns);
		FVector3f A;
		FVector3f B;
		Perpendiculars(Stem.DirectionAt(0.f), A, B);
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			float T = static_cast<float>(Ring) / Rings;
			if (Stem.Flare > 0.f)
			{
				T = FMath::Pow(T, 1.6f);
			}
			Ts.Add(T);
			const FVector3f Center = Stem.At(T);
			const FVector3f Tangent = Stem.DirectionAt(T);
			// Carried along the stem without twisting.
			A = (A - Tangent * FVector3f::DotProduct(A, Tangent)).GetSafeNormal(UE_SMALL_NUMBER, A);
			B = FVector3f::CrossProduct(Tangent, A);
			const float Along = T * Length;
			const float Radius = Stem.RadiusAt(T);
			const float Flare = Stem.Flare > 0.f ? Stem.Flare * FMath::Square(1.f - FMath::SmoothStep(0.f, Stem.FlareHeight, FMath::Max(Center.Z, 0.f))) : 0.f;
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const float Theta = 2.f * PI * (Column % Sides) / Sides;
				const FVector3f Radial = A * FMath::Cos(Theta) + B * FMath::Sin(Theta);
				float R = Radius;
				if (Stem.Bumpy > 0.f)
				{
					R *= 1.f + Stem.Bumpy * (0.6f * FMath::Sin(2.f * Theta + Stem.BumpPhase + Along * 0.011f) + 0.4f * FMath::Sin(3.f * Theta + Stem.BumpPhase * 1.3f - Along * 0.017f));
				}
				if (Flare > 0.f)
				{
					const float Lobe = FMath::Pow(0.5f + 0.5f * FMath::Cos(Stem.FlareLobes * Theta + Stem.FlarePhase), 3.f);
					R *= 1.f + Flare * (0.35f + 0.65f * Lobe);
				}
				Positions[Ring * Columns + Column] = Center + Radial * R;
				Radials[Ring * Columns + Column] = Radial;
			}
		}

		TArray<int32> Vertices;
		Vertices.SetNumUninitialized((Rings + 1) * Columns);
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float T = Ts[Ring];
			const FVector3f Center = Stem.At(T);
			float Shade = 1.f;
			if (Stem.bGrounded)
			{
				Shade *= FMath::Lerp(0.6f, 1.f, FMath::SmoothStep(-20.f, 150.f, Center.Z));
			}
			else
			{
				// Dark in the crotch where it leaves its parent.
				Shade *= FMath::Lerp(0.72f, 1.f, FMath::SmoothStep(0.f, 0.14f, T));
			}
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 Previous = Column == 0 ? Sides - 1 : Column - 1;
				const int32 Next = Column == Sides ? 1 : Column + 1;
				const FVector3f Around = Positions[Ring * Columns + Next] - Positions[Ring * Columns + Previous];
				const FVector3f Up = Positions[FMath::Min(Ring + 1, Rings) * Columns + Column] - Positions[FMath::Max(Ring - 1, 0) * Columns + Column];
				FVector3f Normal = FVector3f::CrossProduct(Up, Around).GetSafeNormal(UE_SMALL_NUMBER, Radials[Ring * Columns + Column]);
				if (FVector3f::DotProduct(Normal, Radials[Ring * Columns + Column]) < 0.f)
				{
					Normal = -Normal;
				}
				FLinearColor Color = Scaled(Tint, Shade);
				if (bMoss && Stem.bGrounded)
				{
					// A green bloom of moss and algae low on the shady side.
					const float Theta = 2.f * PI * (Column % Sides) / Sides;
					const float Moss = (1.f - FMath::SmoothStep(0.f, 190.f, Center.Z)) * FMath::Max(FMath::Cos(Theta - 0.6f), 0.f) * 0.55f;
					Color = FMath::Lerp(Color, FLinearColor(Color.R * 0.72f, Color.G * 0.92f, Color.B * 0.55f), Moss);
				}
				const FVector2f UV(static_cast<float>(Column) / Sides * Wraps, T * Length / TileLength);
				const int32 Vertex = Mesh.AddVertex(Positions[Ring * Columns + Column], Normal, WithWind(Color, Stem.WindAt(T)), UV);
				Mesh.SetTangent(Vertex, Around.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::CrossProduct(Stem.DirectionAt(T), Normal)));
				Vertices[Ring * Columns + Column] = Vertex;
			}
		}
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				const FVector3f Facing = (Radials[Ring * Columns + Column] + Radials[Ring * Columns + Column + 1]).GetSafeNormal();
				Mesh.AddQuad(BarkSection, Vertices[Ring * Columns + Column], Vertices[Ring * Columns + Column + 1], Vertices[(Ring + 1) * Columns + Column + 1],
					Vertices[(Ring + 1) * Columns + Column], Facing);
			}
		}
		if (!Stem.bBuried)
		{
			// A short rounded tip, so a cut-off branch never shows a hole.
			const FVector3f Direction = Stem.DirectionAt(1.f);
			const FVector3f TipPoint = Stem.At(1.f) + Direction * Stem.RadiusAt(1.f) * 1.3f;
			const int32 Tip = Mesh.AddVertex(TipPoint, Direction, WithWind(Tint, Stem.WindEnd), FVector2f(0.5f * Wraps, (Length + Stem.RadiusAt(1.f)) / TileLength));
			for (int32 Column = 0; Column < Sides; ++Column)
			{
				Mesh.AddTriangle(BarkSection, Vertices[Rings * Columns + Column], Vertices[Rings * Columns + Column + 1], Tip, Direction);
			}
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Growing a tree from its recipe.

	/** How a crown's clumps are laid out. */
	enum class ECrown : uint8
	{
		/** Spread evenly over the crown's envelope, each fed by a branch from the nearest limb (rain tree, bushes). */
		Envelope,
		/** One at the end of every branch up a straight leader, hanging from it in tiers (the casuarina). */
		BranchTips
	};

	/** One order of branching: limbs off the trunk, branches off limbs, twigs off branches. */
	struct FStemLevel
	{
		int32 Count = 0;
		/** Where along the parent they leave it. */
		FVector2f Along = FVector2f(0.3f, 1.f);
		/** Degrees off the parent's direction. */
		FVector2f Angle = FVector2f(30.f, 55.f);
		/** How far toward the envelope's surface they reach. */
		FVector2f Reach = FVector2f(0.7f, 0.95f);
		/** At most this share of the parent's length. */
		float MaxLength = 1.f;
		/** The base radius as a share of the parent's there (pipe model), and the tip's as a share of the base. */
		float Radius = 0.6f;
		float Tip = 0.3f;
		/** The end turns up (over 0) or droops (under 0). */
		float Bend = 0.f;
		/** Pushed away from the crown's axis. */
		float Out = 0.3f;
		/** The rise or fall of the direction damped: layered, level branches. */
		float Flatten = 0.f;
		float Wiggle = 0.06f;
	};

	struct FTreeRecipe
	{
		int32 Seed = 1;
		int32 Stems = 1;
		float StemSpread = 0.f;
		/** To the fork, or to the top for a tree with a leader (bExcurrent). */
		float TrunkHeight = 300.f;
		float TrunkRadius = 35.f;
		float TrunkTip = 0.65f;
		float Lean = 0.04f;
		float Sinuous = 0.04f;
		float Flare = 0.35f;
		int32 FlareLobes = 5;
		float FlareHeight = 110.f;
		bool bExcurrent = false;
		int32 PropRoots = 0;

		FEnvelope Envelope;
		TArray<FStemLevel> Levels;

		ECrown Crown = ECrown::Envelope;
		/** A clump's radius: the range for an envelope's clumps, the top's and the bottom's for branch tips (cm). */
		FVector2f ClumpRadius = FVector2f(250.f, 320.f);
		/** Clumps on an envelope keep this far apart, middle to middle (cm). */
		float ClumpGap = 400.f;
		int32 MaxClumps = 30;
		/** How deep a clump sits under the envelope's surface, as a share of its radius. */
		float ClumpSink = 0.85f;
		/** Its height over its width. */
		float ClumpSquash = 0.85f;
		/** The share of the clumps tried on the underside of the crown that are kept (it is thinner there). */
		float Underside = 0.3f;
		/** Clumps inside the crown, so no light shows through its middle. */
		int32 InnerClumps = 2;
		/** No clump's middle under this height (a bush's on the ground). */
		float ClumpFloor = -1000.f;

		ELeafCell Cell = ELeafCell::RainA;
		ELeafCell AltCell = ELeafCell::RainA;
		float AltShare = 0.f;
		/** Leaf cards on a clump at full detail. */
		int32 CardsPerClump = 12;
		/** A card's width as a share of its clump's diameter. */
		float CardScale = 0.95f;
		/** The painting hangs (casuarina): its cards turn less about their faces. */
		bool bHanging = false;
		/** The solid core's size as a share of its clump's. */
		float CoreScale = 0.8f;
		FLinearColor LeafTint = FLinearColor(0.95f, 0.95f, 0.95f);
		/** Each clump's own shade of green: how far each channel moves either way. */
		FLinearColor LeafJitter = FLinearColor(0.1f, 0.04f, -0.1f);
		/** The vertex shade deep inside and under the crown (1 on its sunlit top); the material squares it, about. */
		float InnerShade = 0.74f;
		float Wind = 1.f;

		EBark Bark = EBark::Rough;
		FLinearColor BarkTint = FLinearColor::White;
	};

	struct FSkeleton
	{
		TArray<FStem> Stems;
	};

	FSkeleton GrowTree(const FTreeRecipe& Recipe)
	{
		FRandomStream Random(Recipe.Seed);
		FSkeleton Tree;
		const FEnvelope& Crown = Recipe.Envelope;
		const float StartYaw = Random.FRandRange(0.f, 2.f * PI);
		for (int32 Index = 0; Index < Recipe.Stems; ++Index)
		{
			const float Yaw = StartYaw + 2.f * PI * Index / Recipe.Stems + Random.FRandRange(-0.35f, 0.35f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const float Spread = Recipe.Stems > 1 ? FMath::DegreesToRadians(Recipe.StemSpread * Random.FRandRange(0.7f, 1.2f)) : 0.f;
			const float LeanYaw = Random.FRandRange(0.f, 2.f * PI);
			const FVector3f LeanDirection(FMath::Cos(LeanYaw), FMath::Sin(LeanYaw), 0.f);
			const FVector3f Base = Out * (Recipe.Stems > 1 ? Recipe.TrunkRadius * 0.9f : 0.f) + FVector3f(0.f, 0.f, -40.f);
			const FVector3f Up = FVector3f::UpVector * FMath::Cos(Spread) + Out * FMath::Sin(Spread);
			const float Height = Recipe.TrunkHeight * (Recipe.Stems > 1 ? Random.FRandRange(0.85f, 1.1f) : 1.f);
			const FVector3f Top = Base + Up * (Height + 40.f) + LeanDirection * Recipe.Lean * Height;
			const FVector3f TopDirection = (Up + LeanDirection * Recipe.Lean * 0.6f).GetSafeNormal();
			FStem Trunk = MakeStem(Base, Up, Top, TopDirection, Recipe.TrunkRadius, Recipe.TrunkRadius * Recipe.TrunkTip, Recipe.Sinuous, Random, 20);
			Trunk.Level = 0;
			Trunk.WindEnd = Recipe.bExcurrent ? 0.3f * Recipe.Wind : 0.06f * Recipe.Wind;
			Trunk.Flare = Recipe.Flare;
			Trunk.FlareLobes = Recipe.FlareLobes;
			Trunk.FlareHeight = Recipe.FlareHeight;
			Trunk.FlarePhase = Random.FRandRange(0.f, 2.f * PI);
			Trunk.Bumpy = Recipe.TrunkRadius > 12.f ? 0.05f : 0.f;
			Trunk.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
			Trunk.bGrounded = true;
			Tree.Stems.Add(MoveTemp(Trunk));
		}

		int32 First = 0;
		int32 Last = Tree.Stems.Num();
		for (int32 LevelIndex = 0; LevelIndex < Recipe.Levels.Num(); ++LevelIndex)
		{
			const FStemLevel& Level = Recipe.Levels[LevelIndex];
			const int32 NextFirst = Tree.Stems.Num();
			for (int32 ParentIndex = First; ParentIndex < Last; ++ParentIndex)
			{
				const FStem Parent = Tree.Stems[ParentIndex];
				const float Phase = Random.FRandRange(0.f, 2.f * PI);
				for (int32 Child = 0; Child < Level.Count; ++Child)
				{
					const float T = FMath::Lerp(Level.Along.X, Level.Along.Y, (Child + Random.FRandRange(0.25f, 0.75f)) / Level.Count);
					const FVector3f Start = Parent.At(T);
					const FVector3f ParentDirection = Parent.DirectionAt(T);
					FVector3f A;
					FVector3f B;
					Perpendiculars(ParentDirection, A, B);
					const float Azimuth = Phase + Child * GoldenAngle + Random.FRandRange(-0.3f, 0.3f);
					const FVector3f Around = A * FMath::Cos(Azimuth) + B * FMath::Sin(Azimuth);
					const float Angle = FMath::DegreesToRadians(Random.FRandRange(Level.Angle.X, Level.Angle.Y));
					FVector3f Direction = ParentDirection * FMath::Cos(Angle) + Around * FMath::Sin(Angle);
					FVector3f Outward(Start.X - Crown.Center.X, Start.Y - Crown.Center.Y, 0.f);
					Outward = Outward.Size() > 15.f ? Outward.GetSafeNormal() : FVector3f(Around.X, Around.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
					Direction += Outward * Level.Out;
					Direction.Z *= 1.f - Level.Flatten;
					// Never steeply down: a branch below its limb reads as a dead one hanging.
					Direction.Z = FMath::Max(Direction.Z, -0.2f);
					Direction = Direction.GetSafeNormal(UE_SMALL_NUMBER, Outward);
					// Never back in toward the trunk.
					const float Inward = -FVector3f::DotProduct(FVector3f(Direction.X, Direction.Y, 0.f), Outward);
					if (Inward > 0.15f)
					{
						Direction = (Direction + Outward * (Inward + 0.15f)).GetSafeNormal(UE_SMALL_NUMBER, Outward);
					}
					const float ToEdge = Crown.DistanceToSurface(Start, Direction);
					const float Length = FMath::Min(ToEdge * Random.FRandRange(Level.Reach.X, Level.Reach.Y), Parent.Length() * Level.MaxLength);
					if (Length < 25.f)
					{
						continue;
					}
					const FVector3f End = Start + Direction * Length + FVector3f(0.f, 0.f, Level.Bend * Length * 0.3f);
					const FVector3f EndDirection = (Direction + FVector3f(0.f, 0.f, Level.Bend)).GetSafeNormal(UE_SMALL_NUMBER, Direction);
					const float ParentRadius = Parent.RadiusAt(T);
					const float Radius = ParentRadius * FMath::Min(Level.Radius, 0.8f);
					// Swollen where it leaves its parent: the branch collar.
					FStem Stem = MakeStem(Start, Direction, End, EndDirection, Radius * 1.15f, Radius * Level.Tip, Level.Wiggle, Random, LevelIndex == 0 ? 12 : 8);
					for (int32 Point = 0; Point < Stem.Radii.Num(); ++Point)
					{
						const float Collar = 1.f - FMath::SmoothStep(0.f, ParentRadius * 2.5f + 10.f, Stem.Lengths[Point]);
						Stem.Radii[Point] = FMath::Lerp(Radius * Level.Tip, Radius, FMath::Pow(1.f - Stem.Lengths[Point] / FMath::Max(Stem.Length(), 1.f), 0.9f)) * (1.f + 0.25f * Collar);
					}
					Stem.Level = LevelIndex + 1;
					Stem.WindStart = Parent.WindAt(T);
					Stem.WindEnd = FMath::Min(Stem.WindStart + (0.2f + 0.45f * Length / Crown.Radius) * Recipe.Wind, 1.f);
					Stem.Bumpy = LevelIndex == 0 && Radius > 8.f ? 0.03f : 0.f;
					Stem.BumpPhase = Random.FRandRange(0.f, 2.f * PI);
					Tree.Stems.Add(MoveTemp(Stem));
				}
			}
			First = NextFirst;
			Last = Tree.Stems.Num();
		}

		// A mangrove's prop roots: arching out from the trunk and down into the mud.
		for (int32 Root = 0; Root < Recipe.PropRoots; ++Root)
		{
			const FStem& Trunk = Tree.Stems[0];
			const float Yaw = StartYaw + 2.f * PI * Root / Recipe.PropRoots + Random.FRandRange(-0.25f, 0.25f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const float T = Random.FRandRange(0.28f, 0.48f);
			const FVector3f Start = Trunk.At(T);
			const FVector3f End = FVector3f(Start.X, Start.Y, 0.f) + Out * Random.FRandRange(150.f, 220.f) - FVector3f(0.f, 0.f, 35.f);
			const float Radius = Random.FRandRange(5.f, 7.5f);
			FStem Stem = MakeStem(Start, (Out * 0.8f + FVector3f(0.f, 0.f, 0.45f)).GetSafeNormal(), End, (Out * 0.25f - FVector3f::UpVector).GetSafeNormal(), Radius, Radius * 0.75f, 0.05f, Random, 10);
			Stem.Level = 1;
			Stem.bBuried = true;
			Stem.bGrounded = true;
			Tree.Stems.Add(MoveTemp(Stem));
		}
		return Tree;
	}

	/** How finely to draw a stem at an LOD; false to leave it out. */
	bool StemDetail(const FStem& Stem, int32 LOD, int32& Sides, int32& Rings)
	{
		const float Radius = Stem.RadiusAt(0.f);
		const float Length = Stem.Length();
		const bool bTrunk = Stem.bGrounded && !Stem.bBuried;
		if (LOD == 0)
		{
			Sides = FMath::Clamp(FMath::RoundToInt(Radius / 4.f) + 3, 3, 12);
			Rings = bTrunk ? FMath::Clamp(FMath::RoundToInt(Length / 45.f), Stem.Flare > 0.f ? 10 : 4, 16) : FMath::Clamp(FMath::RoundToInt(Length / 60.f), 1, 8);
			return true;
		}
		if (LOD == 1)
		{
			if (Radius < 2.f || Stem.Level >= 3)
			{
				return false;
			}
			Sides = FMath::Clamp(FMath::RoundToInt(Radius / 7.f) + 3, 3, 8);
			Rings = bTrunk ? FMath::Clamp(FMath::RoundToInt(Length / 110.f), Stem.Flare > 0.f ? 5 : 2, 8) : FMath::Clamp(FMath::RoundToInt(Length / 110.f), 1, 4);
			return true;
		}
		if (LOD >= 3)
		{
			// The farthest: the trunk alone.
			Sides = 4;
			Rings = 2;
			return bTrunk;
		}
		if (Radius < 9.f || Stem.Level >= 2 || Stem.bBuried)
		{
			return false;
		}
		Sides = FMath::Clamp(FMath::RoundToInt(Radius / 10.f) + 3, 4, 6);
		Rings = bTrunk ? 3 : 2;
		return true;
	}

	/** Bark texture tile size (cm round a stem). */
	float BarkTile(EBark Bark)
	{
		switch (Bark)
		{
		case EBark::Rough: return 110.f;
		case EBark::Plated: return 90.f;
		case EBark::Smooth: return 80.f;
		case EBark::Palm: return 120.f;
		default: return 200.f;
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Crowns: clumps of leaves, each a solid core under leaf cards, lit as a ball.

	/** Smooth 3D value noise, -1 .. 1: lumps on a core. */
	float LumpNoise(const FVector3f& P, int32 Seed)
	{
		const int32 X = FMath::FloorToInt(P.X);
		const int32 Y = FMath::FloorToInt(P.Y);
		const int32 Z = FMath::FloorToInt(P.Z);
		const float FX = FMath::SmoothStep(0.f, 1.f, P.X - X);
		const float FY = FMath::SmoothStep(0.f, 1.f, P.Y - Y);
		const float FZ = FMath::SmoothStep(0.f, 1.f, P.Z - Z);
		auto Corner = [&](int32 DX, int32 DY, int32 DZ) { return Hash01(X + DX + (Z + DZ) * 7919, Y + DY - (Z + DZ) * 104729, Seed); };
		const float Bottom = FMath::Lerp(FMath::Lerp(Corner(0, 0, 0), Corner(1, 0, 0), FX), FMath::Lerp(Corner(0, 1, 0), Corner(1, 1, 0), FX), FY);
		const float Top = FMath::Lerp(FMath::Lerp(Corner(0, 0, 1), Corner(1, 0, 1), FX), FMath::Lerp(Corner(0, 1, 1), Corner(1, 1, 1), FX), FY);
		return FMath::Lerp(Bottom, Top, FZ) * 2.f - 1.f;
	}

	/** A ball of leaves in a crown: a solid core with leaf cards over its outer side. */
	struct FClump
	{
		FVector3f Center = FVector3f::ZeroVector;
		FVector3f Radii = FVector3f(100.f);
		/** 0 deep inside or under the crown, 1 on its top and outside: how much sky it sees. */
		float Exposure = 1.f;
		/** -1 .. 1: its own shade of the species' green. */
		float Hue = 0.f;
		/** How far its branch sways it (the vertex alpha). */
		float Wind = 0.6f;
	};

	/** The crown as a whole: which way is out of it anywhere (a spreading crown's from its middle, a column's from its axis). */
	struct FCrownLight
	{
		FVector3f Middle = FVector3f::ZeroVector;
		FVector3f Radii = FVector3f(500.f);
		bool bColumn = false;

		FVector3f Outward(const FVector3f& P) const
		{
			if (bColumn)
			{
				return FVector3f(P.X - Middle.X, P.Y - Middle.Y, (P.Z - Middle.Z) * 0.12f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			}
			return ((P - Middle) / (Radii * Radii)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		}
	};

	/** A plant planned once and built at every LOD from the same plan, so its shape never changes when they switch. */
	struct FPlant
	{
		FSkeleton Tree;
		TArray<FClump> Clumps;
		FCrownLight Light;
	};

	/**
	 * A spreading crown's clumps: points scattered over its envelope's surface no closer than ClumpGap (fewer on its
	 * underside), each clump sunk into the surface so its outer half makes the crown's outline; a few more inside.
	 */
	TArray<FClump> EnvelopeClumps(const FTreeRecipe& Recipe, const FCrownLight& Light, FRandomStream& Random)
	{
		const FEnvelope& Crown = Recipe.Envelope;
		TArray<FClump> Clumps;
		for (int32 Try = 0; Try < 1200 && Clumps.Num() < Recipe.MaxClumps; ++Try)
		{
			const FVector3f Direction(Random.VRand());
			if (Direction.Z < -0.3f && Random.FRand() > Recipe.Underside)
			{
				continue;
			}
			const FVector3f Surface = Light.Middle + Direction * Crown.DistanceToSurface(Light.Middle, Direction);
			const FVector3f Normal = Light.Outward(Surface);
			const float Radius = Random.FRandRange(Recipe.ClumpRadius.X, Recipe.ClumpRadius.Y);
			const FVector3f Center = Surface - Normal * Radius * Recipe.ClumpSink;
			if (Center.Z < Recipe.ClumpFloor)
			{
				continue;
			}
			bool bClear = true;
			for (const FClump& Other : Clumps)
			{
				bClear &= FVector3f::DistSquared(Other.Center, Center) >= FMath::Square(Recipe.ClumpGap);
			}
			if (!bClear)
			{
				continue;
			}
			FClump& Clump = Clumps.AddDefaulted_GetRef();
			Clump.Center = Center;
			Clump.Radii = FVector3f(Radius, Radius, Radius * Recipe.ClumpSquash);
			Clump.Exposure = FMath::Clamp(0.55f + 0.45f * Normal.Z, 0.f, 1.f);
			Clump.Hue = Random.FRandRange(-1.f, 1.f);
		}
		for (int32 Index = 0; Index < Recipe.InnerClumps; ++Index)
		{
			FVector3f Direction(Random.VRand());
			Direction.Z = Direction.Z * 0.4f + 0.15f;
			Direction = Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			FClump& Clump = Clumps.AddDefaulted_GetRef();
			Clump.Center = Light.Middle + Direction * Crown.DistanceToSurface(Light.Middle, Direction) * Random.FRandRange(0.3f, 0.5f);
			Clump.Radii = FVector3f(Recipe.ClumpRadius.Y, Recipe.ClumpRadius.Y, Recipe.ClumpRadius.Y * Recipe.ClumpSquash);
			Clump.Exposure = 0.15f;
			Clump.Hue = Random.FRandRange(-1.f, 1.f);
		}
		return Clumps;
	}

	/**
	 * A columnar crown's clumps: one hanging from the end of every branch up the leader (big low down, small at the
	 * top), a second along each long branch, and one capping the leader.
	 */
	TArray<FClump> TipClumps(const FSkeleton& Tree, const FTreeRecipe& Recipe, FRandomStream& Random)
	{
		const FEnvelope& Crown = Recipe.Envelope;
		TArray<FClump> Clumps;
		auto Add = [&](const FVector3f& Center, float Radius, float Height, float Wind)
		{
			FClump& Clump = Clumps.AddDefaulted_GetRef();
			Clump.Center = Center;
			Clump.Radii = FVector3f(Radius, Radius, Radius * Recipe.ClumpSquash);
			Clump.Exposure = 0.35f + 0.65f * Height;
			Clump.Hue = Random.FRandRange(-1.f, 1.f);
			Clump.Wind = Wind;
		};
		for (const FStem& Stem : Tree.Stems)
		{
			const bool bLeader = Stem.Level == 0;
			if ((Stem.Level != 1 && !bLeader) || Stem.bBuried)
			{
				continue;
			}
			const FVector3f Tip = Stem.At(1.f);
			const float Height = Crown.HeightShare(Tip);
			const float Radius = FMath::Lerp(Recipe.ClumpRadius.Y, Recipe.ClumpRadius.X, Height) * Random.FRandRange(0.88f, 1.12f);
			if (bLeader)
			{
				Add(Tip - FVector3f(0.f, 0.f, Radius * 0.5f), Radius, 1.f, Stem.WindEnd);
				continue;
			}
			// Hanging from the branch's end, a little out from it.
			const FVector3f Out = FVector3f(Tip.X - Crown.Center.X, Tip.Y - Crown.Center.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
			Add(Tip + Out * Radius * 0.2f - FVector3f(0.f, 0.f, Radius * 0.35f), Radius, Height, Stem.WindEnd);
			if (Stem.Length() > Radius * 2.2f)
			{
				Add(Stem.At(0.5f) - FVector3f(0.f, 0.f, Radius * 0.3f), Radius * 0.75f, Height, Stem.WindAt(0.5f));
			}
		}
		return Clumps;
	}

	/** A branch from the nearest limb out into every clump, ending inside its core, so the clump sways with it. */
	void AddClumpBranches(FPlant& Plant, const FTreeRecipe& Recipe, FRandomStream& Random)
	{
		const int32 Grown = Plant.Tree.Stems.Num();
		for (FClump& Clump : Plant.Clumps)
		{
			float Best = TNumericLimits<float>::Max();
			FVector3f From = Plant.Tree.Stems[0].At(1.f);
			FVector3f FromDirection = FVector3f::UpVector;
			float FromRadius = 5.f;
			float FromWind = 0.f;
			for (int32 Index = 0; Index < Grown; ++Index)
			{
				const FStem& Stem = Plant.Tree.Stems[Index];
				if (Stem.bBuried)
				{
					continue;
				}
				for (float T = 0.35f; T <= 1.001f; T += 0.08f)
				{
					const FVector3f P = Stem.At(T);
					const float Distance = FVector3f::DistSquared(P, Clump.Center);
					if (Distance < Best)
					{
						Best = Distance;
						From = P;
						FromDirection = Stem.DirectionAt(T);
						FromRadius = Stem.RadiusAt(T);
						FromWind = Stem.WindAt(T);
					}
				}
			}
			const FVector3f Toward = (Clump.Center - From).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			const FVector3f To = Clump.Center - Toward * Clump.Radii.X * 0.3f;
			const float Span = FVector3f::Distance(From, To);
			Clump.Wind = FMath::Min(FromWind + (0.1f + 0.25f * Span / FMath::Max(Recipe.Envelope.Radius, 1.f)) * Recipe.Wind, 1.f);
			// A clump the limbs already reach into needs no branch; one below its limb would hang from it like a string.
			if (Span < 40.f || Toward.Z < -0.35f)
			{
				continue;
			}
			const float Radius = FMath::Min(FromRadius * 0.75f, 4.f + Clump.Radii.X * 0.045f);
			FStem Branch = MakeStem(From, (FromDirection + Toward).GetSafeNormal(UE_SMALL_NUMBER, Toward), To, Toward, Radius, Radius * 0.55f, 0.06f, Random, 6);
			Branch.Level = 3;
			Branch.WindStart = FromWind;
			Branch.WindEnd = Clump.Wind;
			Plant.Tree.Stems.Add(MoveTemp(Branch));
		}
	}

	FPlant PlanPlant(const FTreeRecipe& Recipe)
	{
		FPlant Plant;
		Plant.Tree = GrowTree(Recipe);
		const FEnvelope& Crown = Recipe.Envelope;
		Plant.Light.Middle = FVector3f(Crown.Center.X, Crown.Center.Y, FMath::Lerp(Crown.Bottom, Crown.Top, Crown.WidestAt));
		Plant.Light.Radii = FVector3f(Crown.Radius, Crown.Radius * Crown.Squash, FMath::Max(Crown.Top - Crown.Bottom, 1.f) * 0.5f);
		Plant.Light.bColumn = Recipe.Crown == ECrown::BranchTips;
		FRandomStream Random(Recipe.Seed * 31 + 7);
		if (Recipe.Crown == ECrown::BranchTips)
		{
			Plant.Clumps = TipClumps(Plant.Tree, Recipe, Random);
		}
		else
		{
			Plant.Clumps = EnvelopeClumps(Recipe, Plant.Light, Random);
			AddClumpBranches(Plant, Recipe, Random);
		}
		return Plant;
	}

	/**
	 * A vertex of a clump: its normal from the clump's own rounded surface (blended a little with the crown's and tipped
	 * to the sky, so each clump shades as a ball and the crown as a cluster of them), its shade from how high on the
	 * clump it is and how much sky the clump sees, the clump's own green, its sway.
	 */
	int32 ClumpVertex(FIronveilMeshBuilder& Mesh, const FClump& Clump, const FCrownLight& Light, const FTreeRecipe& Recipe, const FLinearColor& Base, const FVector3f& P,
		const FVector2f& UV, float Darken)
	{
		const FVector3f Own = ((P - Clump.Center) / (Clump.Radii * Clump.Radii)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f Normal = (Own * 0.7f + Light.Outward(P) * 0.3f + FVector3f(0.f, 0.f, 0.25f)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const float Lit = FMath::Clamp(0.2f + 0.45f * Clump.Exposure + 0.35f * (0.5f + 0.5f * Own.Z), 0.f, 1.f);
		const float Shade = FMath::Lerp(Recipe.InnerShade, 1.f, Lit) * Darken;
		return Mesh.AddVertex(P, Normal, WithWind(Scaled(Base, Shade), Clump.Wind), UV);
	}

	/** Where a painting's solid mass is, for a core's UVs: its middle and how far from it they may reach (cell units). */
	void CoreArea(ELeafCell Cell, FVector2f& OutCenter, float& OutReach)
	{
		const bool bTuft = Cell == ELeafCell::CasuarinaA || Cell == ELeafCell::CasuarinaB;
		OutCenter = bTuft ? FVector2f(0.f, 0.08f) : FVector2f::ZeroVector;
		OutReach = bTuft ? 0.11f : 0.17f;
	}

	/**
	 * A clump's solid core: an octahedron split Detail times into a lumpy ball, in its painting's own solid middle, a
	 * little darker than the cards over it.
	 */
	void AddCore(FIronveilMeshBuilder& Mesh, const FCardShape& Sprite, ELeafCell Cell, const FClump& Clump, const FCrownLight& Light, const FTreeRecipe& Recipe,
		const FLinearColor& Base, int32 Detail, int32 Seed, float Grow = 1.f)
	{
		TArray<FVector3f> Directions = { FVector3f(1, 0, 0), FVector3f(-1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, -1, 0), FVector3f(0, 0, 1), FVector3f(0, 0, -1) };
		TArray<FIntVector> Faces = { FIntVector(4, 0, 2), FIntVector(4, 2, 1), FIntVector(4, 1, 3), FIntVector(4, 3, 0), FIntVector(5, 2, 0), FIntVector(5, 1, 2),
			FIntVector(5, 3, 1), FIntVector(5, 0, 3) };
		for (int32 Level = 0; Level < Detail; ++Level)
		{
			TMap<uint64, int32> Midpoints;
			auto Midpoint = [&](int32 A, int32 B) -> int32
			{
				const uint64 Key = (static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint64>(FMath::Max(A, B));
				if (const int32* Found = Midpoints.Find(Key))
				{
					return *Found;
				}
				const int32 Index = Directions.Add(((Directions[A] + Directions[B]) * 0.5f).GetSafeNormal());
				Midpoints.Add(Key, Index);
				return Index;
			};
			TArray<FIntVector> Split;
			for (const FIntVector& Face : Faces)
			{
				const int32 AB = Midpoint(Face.X, Face.Y);
				const int32 BC = Midpoint(Face.Y, Face.Z);
				const int32 CA = Midpoint(Face.Z, Face.X);
				Split.Add(FIntVector(Face.X, AB, CA));
				Split.Add(FIntVector(AB, Face.Y, BC));
				Split.Add(FIntVector(CA, BC, Face.Z));
				Split.Add(FIntVector(AB, BC, CA));
			}
			Faces = MoveTemp(Split);
		}
		FVector2f Middle;
		float Reach = 0.f;
		CoreArea(Cell, Middle, Reach);
		const FVector3f Radii = Clump.Radii * Recipe.CoreScale * Grow;
		TArray<int32> Vertices;
		for (const FVector3f& Direction : Directions)
		{
			const FVector3f P = Clump.Center + Direction * Radii * (1.f + 0.16f * LumpNoise(Direction * 1.9f + FVector3f(Seed * 0.37f), Seed));
			const FVector2f Local = Middle + FVector2f(Direction.X * 0.7f + Direction.Y * 0.3f, Direction.Z * 0.7f - Direction.Y * 0.3f) * Reach;
			Vertices.Add(ClumpVertex(Mesh, Clump, Light, Recipe, Base, P, Sprite.UV(Local), 0.9f));
		}
		for (const FIntVector& Face : Faces)
		{
			Mesh.AddTriangle(LeafSection, Vertices[Face.X], Vertices[Face.Y], Vertices[Face.Z], Directions[Face.X] + Directions[Face.Y] + Directions[Face.Z]);
		}
	}

	/** One leaf card on a clump, cut to its painting's outline and cupped a little round the clump's middle. */
	void AddClumpCard(FIronveilMeshBuilder& Mesh, const FCardShape& Shape, const FVector3f& Center, const FVector3f& Axis, const FVector3f& Facing, float Size, bool bMirror,
		const FClump& Clump, const FCrownLight& Light, const FTreeRecipe& Recipe, const FLinearColor& Base)
	{
		constexpr float Cup = 0.12f;
		const FVector3f Across = FVector3f::CrossProduct(Axis, Facing) * (bMirror ? -1.f : 1.f);
		auto Place = [&](const FVector2f& Local)
		{
			const FVector3f P = Center + Across * (Local.X * Size) + Axis * (Local.Y * Size) - Facing * (Cup * (Local.X * Local.X + Local.Y * Local.Y) * Size);
			return ClumpVertex(Mesh, Clump, Light, Recipe, Base, P, Shape.UV(Local), 1.f);
		};
		const int32 Middle = Place(Shape.Middle);
		TArray<int32, TInlineAllocator<8>> Ring;
		for (const FVector2f& Point : Shape.Outline)
		{
			Ring.Add(Place(Point));
		}
		for (int32 Index = 0; Index < Ring.Num(); ++Index)
		{
			Mesh.AddTriangle(LeafSection, Middle, Ring[Index], Ring[(Index + 1) % Ring.Num()], Facing);
		}
	}

	/**
	 * A clump at an LOD: its core, and its cards spread evenly over its outer side (a spiral over a cap reaching well
	 * past its side, turned at random for each clump), facing out with their paintings upright.
	 */
	void AddClump(FIronveilMeshBuilder& Mesh, const FLeafAtlas& Atlas, const FTreeRecipe& Recipe, const FCrownLight& Light, const FClump& Clump, int32 Index, int32 LOD)
	{
		FRandomStream Random(Recipe.Seed * 977 + Index * 131);
		const FLinearColor& Tint = Recipe.LeafTint;
		const FLinearColor& Jitter = Recipe.LeafJitter;
		const FLinearColor Base(Tint.R * (1.f + Clump.Hue * Jitter.R), Tint.G * (1.f + Clump.Hue * Jitter.G), Tint.B * (1.f + Clump.Hue * Jitter.B), 1.f);
		// The farthest LOD is the cores alone, grown to the crown's outline the cards made.
		AddCore(Mesh, Atlas.Shape(Recipe.Cell), Recipe.Cell, Clump, Light, Recipe, Base, LOD < 2 ? 1 : 0, Recipe.Seed + Index * 3, LOD >= 3 ? 1.35f : 1.f);
		const int32 Cards = LOD == 0 ? Recipe.CardsPerClump : (LOD == 1 ? FMath::Max(3, (Recipe.CardsPerClump + 1) / 2) : (LOD == 2 ? 1 : 0));
		const float Grow = LOD == 0 ? 1.f : (LOD == 1 ? 1.22f : 1.5f);
		const FVector3f Out = Light.Outward(Clump.Center);
		FVector3f A;
		FVector3f B;
		Perpendiculars(Out, A, B);
		const float Spin = Random.FRandRange(0.f, 2.f * PI);
		// The cap reaches about 125 degrees from straight out of the crown, so a clump's underside, seen from under the
		// crown, is leaves too; only its inner side, never seen, is bare.
		constexpr float CapEdge = -0.55f;
		for (int32 Card = 0; Card < Cards; ++Card)
		{
			FVector3f Direction;
			if (Cards == 1)
			{
				Direction = (Out + FVector3f(0.f, 0.f, 0.4f)).GetSafeNormal(UE_SMALL_NUMBER, Out);
			}
			else
			{
				const float Z = 1.f - (1.f - CapEdge) * (Card + 0.5f) / Cards;
				const float Ring = FMath::Sqrt(FMath::Max(1.f - Z * Z, 0.f));
				const float Phi = Spin + Card * GoldenAngle;
				Direction = (Out * Z + A * (Ring * FMath::Cos(Phi)) + B * (Ring * FMath::Sin(Phi)) + FVector3f(Random.VRand()) * 0.15f).GetSafeNormal(UE_SMALL_NUMBER, Out);
			}
			const FVector3f Spot = Clump.Center + Direction * Clump.Radii * Random.FRandRange(0.5f, 0.8f);
			const FVector3f Facing = (Direction + FVector3f(Random.VRand()) * 0.3f).GetSafeNormal(UE_SMALL_NUMBER, Direction);
			// The painting upright where the card can show it so, turned some way about its face.
			FVector3f Axis = FVector3f::UpVector - Facing * FVector3f::DotProduct(FVector3f::UpVector, Facing);
			if (Axis.SizeSquared() < 0.05f)
			{
				Axis = A - Facing * FVector3f::DotProduct(A, Facing);
			}
			Axis = Axis.GetSafeNormal(UE_SMALL_NUMBER, A);
			const float Roll = Recipe.bHanging ? Random.FRandRange(-0.2f, 0.2f) : Random.FRandRange(-0.8f, 0.8f);
			const FVector3f Side = FVector3f::CrossProduct(Facing, Axis);
			Axis = (Axis * FMath::Cos(Roll) + Side * FMath::Sin(Roll)).GetSafeNormal(UE_SMALL_NUMBER, Axis);
			const float Size = 2.f * Clump.Radii.X * Recipe.CardScale * Random.FRandRange(0.85f, 1.15f) * Grow;
			const ELeafCell Cell = Random.FRand() < Recipe.AltShare ? Recipe.AltCell : Recipe.Cell;
			AddClumpCard(Mesh, Atlas.Shape(Cell), Spot, Axis, Facing, Size, Random.FRand() < 0.5f, Clump, Light, Recipe, Base);
		}
	}

	void BuildTree(FIronveilMeshBuilder& Mesh, const FTreeRecipe& Recipe, const FLeafAtlas& Atlas, int32 LOD)
	{
		const FPlant Plant = PlanPlant(Recipe);
		for (const FStem& Stem : Plant.Tree.Stems)
		{
			int32 Sides = 0;
			int32 Rings = 0;
			if (StemDetail(Stem, LOD, Sides, Rings))
			{
				AddStemMesh(Mesh, Stem, Sides, Rings, Recipe.BarkTint, BarkTile(Recipe.Bark), Recipe.Bark == EBark::Rough);
			}
		}
		for (int32 Index = 0; Index < Plant.Clumps.Num(); ++Index)
		{
			AddClump(Mesh, Atlas, Recipe, Plant.Light, Plant.Clumps[Index], Index, LOD);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Palms: their own shape.

	/**
	 * A coconut palm: a curving, ringed trunk on a swollen base; a full crown of fronds in a spiral, the young ones held
	 * up, the old ones arching over and drooping, each a rib with its leaflets either side in a V that deepens toward the
	 * tip; two dead fronds hanging brown against the trunk; coconuts and frond bases at the crown. The tall one is
	 * straighter, with fewer fronds.
	 */
	void BuildPalm(FIronveilMeshBuilder& Mesh, const FLeafAtlas& Atlas, bool bTall, int32 LOD)
	{
		FRandomStream Random(bTall ? 86 : 85);
		const float Height = bTall ? 1480.f : 1200.f;
		const float Curve = bTall ? 100.f : 210.f;
		const FVector3f Base(0.f, 0.f, -30.f);
		const FVector3f Top(Curve, Random.FRandRange(-25.f, 25.f), Height);
		FStem Trunk = MakeStem(Base, FVector3f(Curve * 1.1f / Height, 0.f, 1.f).GetSafeNormal(), Top, FVector3f(-0.06f, 0.f, 1.f).GetSafeNormal(), 24.f, 16.f, 0.012f, Random, 20);
		Trunk.Flare = 0.55f;
		Trunk.FlareLobes = 0;
		Trunk.FlareHeight = 90.f;
		Trunk.WindEnd = 0.3f;
		Trunk.Bumpy = 0.03f;
		Trunk.bGrounded = true;
		AddStemMesh(Mesh, Trunk, LOD == 0 ? 10 : (LOD == 1 ? 7 : (LOD == 2 ? 5 : 4)), LOD == 0 ? 14 : (LOD == 1 ? 6 : 3), FLinearColor(0.95f, 0.92f, 0.88f), BarkTile(EBark::Palm), false);

		const FVector3f Crown = Top + FVector3f(0.f, 0.f, 10.f);
		const int32 Green = bTall ? 22 : 26;
		constexpr int32 Dead = 2;
		const int32 Steps = LOD == 0 ? 9 : (LOD == 1 ? 5 : (LOD == 2 ? 3 : 2));
		const float Start = Random.FRandRange(0.f, 2.f * PI);
		const FVector3f LightCenter = Crown - FVector3f(0.f, 0.f, 150.f);
		for (int32 Frond = 0; Frond < Green + Dead; ++Frond)
		{
			FRandomStream FrondRandom(Frond * 31 + (bTall ? 7 : 3));
			const bool bDead = Frond >= Green;
			// The LODs keep a share of the fronds, spread round the crown; the far ones drop the dead.
			const bool bShown = LOD == 0 || (LOD == 1 ? Frond % 3 != 2 : (Frond % (LOD == 2 ? 2 : 3) == 0 && !bDead));
			const float Yaw = Start + Frond * GoldenAngle + FrondRandom.FRandRange(-0.15f, 0.15f);
			const float Age = bDead ? 1.f : (Frond + 0.5f) / Green;
			if (!bShown)
			{
				continue;
			}
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Out.Y, Out.X, 0.f);
			const float Elevation = FMath::DegreesToRadians(bDead ? FrondRandom.FRandRange(-78.f, -62.f) : FMath::Lerp(64.f, -24.f, Age) + FrondRandom.FRandRange(-7.f, 7.f));
			const float Length = (bDead ? 420.f : FMath::Lerp(440.f, 620.f, FMath::Min(Age * 1.5f, 1.f))) * FrondRandom.FRandRange(0.92f, 1.06f);
			const float Droop = bDead ? 0.15f : FMath::Lerp(0.3f, 0.95f, Age);
			const FVector3f Direction = Out * FMath::Cos(Elevation) + FVector3f::UpVector * FMath::Sin(Elevation);
			const float HalfWidth = bDead ? 60.f : FMath::Lerp(125.f, 160.f, Age);
			const FVector3f Root = Crown + Out * 14.f;
			int32 Previous[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const FVector3f Rib = Root + Direction * Length * T - FVector3f(0.f, 0.f, Droop * Length * T * T * 0.55f);
				const float Fold = FMath::DegreesToRadians(bDead ? 72.f : FMath::Lerp(14.f, 42.f, T));
				const float Width = HalfWidth * FMath::Min(T * 3.5f + 0.12f, 1.f) * (1.f - 0.35f * T * T);
				const FVector3f Left = Rib - Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
				const FVector3f Right = Rib + Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
				const float U = FMath::Lerp(Atlas.FrondMin.X, Atlas.FrondMax.X, T);
				const float Shade = FMath::Lerp(0.74f, 1.f, FMath::Clamp(0.45f + 0.4f * T + 0.3f * (1.f - Age), 0.f, 1.f));
				const FLinearColor Color = bDead ? FLinearColor(0.95f * Shade, 0.66f * Shade, 0.34f * Shade) : FLinearColor(0.97f * Shade, 0.97f * Shade, 0.9f * Shade);
				const float Wind = bDead ? 0.3f + 0.3f * T : 0.35f + 0.65f * T;
				auto Normal = [&](const FVector3f& P) { return FMath::Lerp(FVector3f::UpVector, (P - LightCenter).GetSafeNormal(), 0.55f).GetSafeNormal(); };
				int32 Row[3];
				Row[0] = Mesh.AddVertex(Left, Normal(Left), WithWind(Color, Wind), FVector2f(U, Atlas.FrondMin.Y));
				Row[1] = Mesh.AddVertex(Rib, Normal(Rib), WithWind(Color, Wind), FVector2f(U, (Atlas.FrondMin.Y + Atlas.FrondMax.Y) * 0.5f));
				Row[2] = Mesh.AddVertex(Right, Normal(Right), WithWind(Color, Wind), FVector2f(U, Atlas.FrondMax.Y));
				if (Step > 0)
				{
					Mesh.AddQuad(LeafSection, Previous[0], Row[0], Row[1], Previous[1], FVector3f::UpVector);
					Mesh.AddQuad(LeafSection, Previous[1], Row[1], Row[2], Previous[2], FVector3f::UpVector);
				}
				FMemory::Memcpy(Previous, Row, sizeof(Row));
			}
			if (LOD == 0)
			{
				// The frond's woody base wrapped round the crown.
				FRandomStream BootRandom(Frond);
				FStem Boot = MakeStem(Crown - FVector3f(0.f, 0.f, 35.f), (Out * 0.4f + FVector3f::UpVector).GetSafeNormal(), Root + Direction * 40.f, Direction, 9.f, 4.f, 0.f, BootRandom, 3);
				Boot.WindStart = 0.3f;
				Boot.WindEnd = 0.4f;
				AddStemMesh(Mesh, Boot, 4, 2, FLinearColor(0.75f, 0.68f, 0.55f), BarkTile(EBark::Palm), false);
			}
		}
		if (LOD < 2)
		{
			const int32 Nuts = LOD == 0 ? 9 : 5;
			for (int32 Nut = 0; Nut < Nuts; ++Nut)
			{
				const float Yaw = Nut * 0.75f + 0.4f;
				const FVector3f Center = Crown + FVector3f(FMath::Cos(Yaw) * 26.f, FMath::Sin(Yaw) * 26.f, -42.f - (Nut % 3) * 14.f);
				Mesh.AddBlob(BarkSection, Center, FVector3f(13.f, 13.f, 14.f), 1, 0.04f, 900 + Nut, [](const FVector3f&) { return FLinearColor(0.62f, 0.66f, 0.3f, 0.3f); });
			}
		}
	}

	FIronveilMeshCollisionShapes TrunkShape(float Radius, float Height)
	{
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, Height * 0.5f), Radius, FMath::Max(Height - Radius * 2.f, 0.f) });
		return Shapes;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The species.

	FStemLevel Level(int32 Count, FVector2f Along, FVector2f Angle, FVector2f Reach, float MaxLength, float Radius, float Tip, float Bend, float Out, float Flatten, float Wiggle)
	{
		FStemLevel Result;
		Result.Count = Count;
		Result.Along = Along;
		Result.Angle = Angle;
		Result.Reach = Reach;
		Result.MaxLength = MaxLength;
		Result.Radius = Radius;
		Result.Tip = Tip;
		Result.Bend = Bend;
		Result.Out = Out;
		Result.Flatten = Flatten;
		Result.Wiggle = Wiggle;
		return Result;
	}

	/**
	 * Rain tree: a massive flared trunk forking at about 5 m into great limbs that spread out nearly level and turn up at
	 * their ends, under a wide umbrella of big, feathery clumps of fresh green, domed on top and flatter beneath; the
	 * crown starts high (about 7 m for a grown tree), so the ground under it can be seen and fought across.
	 */
	FTreeRecipe Rain(float Size, int32 Seed)
	{
		FTreeRecipe Recipe;
		Recipe.Seed = Seed;
		Recipe.TrunkHeight = 470.f * Size;
		Recipe.TrunkRadius = 58.f * Size;
		Recipe.TrunkTip = 0.72f;
		Recipe.Lean = 0.03f;
		Recipe.Sinuous = 0.04f;
		Recipe.Flare = 0.55f;
		Recipe.FlareLobes = 6;
		Recipe.FlareHeight = 140.f;
		Recipe.Envelope.Bottom = 720.f * Size;
		Recipe.Envelope.Top = 1520.f * Size;
		Recipe.Envelope.Radius = 880.f * Size;
		Recipe.Envelope.WidestAt = 0.3f;
		Recipe.Envelope.Lower = 0.15f;
		Recipe.Envelope.Upper = 0.38f;
		Recipe.Envelope.Lumps = 0.14f;
		Recipe.Envelope.Phase = Seed * 1.7f;
		Recipe.Levels = {
			Level(5, { 0.8f, 1.f }, { 52.f, 72.f }, { 0.55f, 0.72f }, 3.5f, 0.68f, 0.5f, 0.35f, 0.9f, 0.3f, 0.06f),
			Level(3, { 0.35f, 1.f }, { 22.f, 45.f }, { 0.7f, 0.9f }, 0.7f, 0.6f, 0.45f, 0.2f, 0.5f, 0.15f, 0.08f) };
		Recipe.ClumpRadius = FVector2f(280.f, 360.f) * Size;
		Recipe.ClumpGap = 410.f * Size;
		Recipe.MaxClumps = 30;
		Recipe.ClumpSink = 0.85f;
		Recipe.ClumpSquash = 0.72f;
		Recipe.Underside = 0.35f;
		Recipe.InnerClumps = 3;
		Recipe.Cell = ELeafCell::RainA;
		Recipe.AltCell = ELeafCell::RainB;
		Recipe.AltShare = 0.45f;
		Recipe.CardsPerClump = 14;
		Recipe.CardScale = 0.95f;
		Recipe.InnerShade = 0.74f;
		Recipe.Bark = EBark::Rough;
		Recipe.BarkTint = FLinearColor(0.88f, 0.82f, 0.74f);
		return Recipe;
	}

	/**
	 * Casuarina (jhau): a straight trunk to the very top, short branches all the way up, each with a soft clump of
	 * drooping needle twigs hanging from its end: a tall, narrow, feathery column, widest low down, tapering to its top,
	 * grey-green.
	 */
	FTreeRecipe Casuarina()
	{
		FTreeRecipe Recipe;
		Recipe.Seed = 25;
		Recipe.bExcurrent = true;
		Recipe.TrunkHeight = 1850.f;
		Recipe.TrunkRadius = 32.f;
		Recipe.TrunkTip = 0.14f;
		Recipe.Lean = 0.025f;
		Recipe.Sinuous = 0.025f;
		Recipe.Flare = 0.3f;
		Recipe.FlareLobes = 5;
		Recipe.FlareHeight = 90.f;
		Recipe.Envelope.Bottom = 400.f;
		Recipe.Envelope.Top = 1950.f;
		Recipe.Envelope.Radius = 360.f;
		Recipe.Envelope.WidestAt = 0.18f;
		Recipe.Envelope.Lower = 0.5f;
		Recipe.Envelope.Upper = 1.f;
		Recipe.Envelope.Lumps = 0.15f;
		Recipe.Envelope.Phase = 1.9f;
		Recipe.Levels = { Level(19, { 0.22f, 0.95f }, { 60.f, 85.f }, { 0.75f, 0.95f }, 0.22f, 0.3f, 0.35f, 0.25f, 0.2f, 0.5f, 0.1f) };
		Recipe.Crown = ECrown::BranchTips;
		Recipe.ClumpRadius = FVector2f(85.f, 170.f);
		Recipe.ClumpSquash = 1.35f;
		Recipe.Cell = ELeafCell::CasuarinaA;
		Recipe.AltCell = ELeafCell::CasuarinaB;
		Recipe.AltShare = 0.5f;
		Recipe.CardsPerClump = 10;
		Recipe.CardScale = 1.15f;
		Recipe.bHanging = true;
		Recipe.CoreScale = 0.6f;
		Recipe.InnerShade = 0.8f;
		Recipe.LeafTint = FLinearColor(1.f, 1.f, 1.f);
		Recipe.LeafJitter = FLinearColor(0.06f, 0.03f, 0.06f);
		Recipe.Bark = EBark::Plated;
		Recipe.BarkTint = FLinearColor(0.92f, 0.86f, 0.8f);
		return Recipe;
	}

	/**
	 * A bush: stems fanning from the ground under a dense, rounded mass of glossy leaves in a few clumps reaching down
	 * its sides; the wide one lower, broader and lobed, with red ixora flowers. Bushes never sway (no wind weight
	 * anywhere), so they stand still however a player moves round or through them.
	 */
	FTreeRecipe Bush(bool bWide)
	{
		FTreeRecipe Recipe;
		Recipe.Seed = bWide ? 53 : 52;
		Recipe.Stems = bWide ? 6 : 5;
		Recipe.StemSpread = 40.f;
		Recipe.TrunkHeight = bWide ? 45.f : 55.f;
		Recipe.TrunkRadius = 3.5f;
		Recipe.TrunkTip = 0.6f;
		Recipe.Lean = 0.f;
		Recipe.Sinuous = 0.08f;
		Recipe.Flare = 0.f;
		Recipe.Envelope.Bottom = 5.f;
		Recipe.Envelope.Top = bWide ? 100.f : 120.f;
		Recipe.Envelope.Radius = bWide ? 82.f : 56.f;
		Recipe.Envelope.Squash = bWide ? 0.8f : 0.92f;
		Recipe.Envelope.WidestAt = 0.45f;
		Recipe.Envelope.Lower = 0.35f;
		Recipe.Envelope.Upper = 0.5f;
		Recipe.Envelope.Lumps = bWide ? 0.25f : 0.15f;
		Recipe.Envelope.Phase = bWide ? 2.4f : 1.1f;
		Recipe.Levels = { Level(3, { 0.5f, 1.f }, { 20.f, 45.f }, { 0.8f, 1.f }, 2.f, 0.7f, 0.4f, 0.1f, 0.5f, 0.f, 0.1f) };
		Recipe.ClumpRadius = bWide ? FVector2f(36.f, 48.f) : FVector2f(34.f, 44.f);
		Recipe.ClumpGap = bWide ? 46.f : 42.f;
		Recipe.MaxClumps = bWide ? 13 : 9;
		Recipe.ClumpSink = 0.8f;
		Recipe.ClumpSquash = 0.85f;
		Recipe.Underside = 0.6f;
		Recipe.InnerClumps = 1;
		Recipe.ClumpFloor = 25.f;
		Recipe.Cell = ELeafCell::Bush;
		Recipe.AltCell = ELeafCell::BushFlower;
		Recipe.AltShare = bWide ? 0.4f : 0.f;
		Recipe.CardsPerClump = 8;
		Recipe.CardScale = 1.f;
		Recipe.InnerShade = 0.7f;
		Recipe.Wind = 0.f;
		Recipe.Bark = EBark::Smooth;
		Recipe.BarkTint = FLinearColor(0.6f, 0.55f, 0.5f);
		return Recipe;
	}

	bool Build(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
	{
		const double Start = FPlatformTime::Seconds();
		TUniquePtr<FLeafAtlas> Atlas = MakeUnique<FLeafAtlas>();
		PaintAtlas(*Atlas);
		UTexture2D* LeafTexture = SaveLeafTexture(TEXT("T_BD_LeafAtlas"), Atlas->Canvas);

		struct FBarkDesign
		{
			const TCHAR* Name;
			int32 Size;
			float Depth;
			FBarkSample (*Sample)(float, float);
		};
		const FBarkDesign Designs[] = {
			{ TEXT("Rough"), 1024, 9.f, &RoughBark },
			{ TEXT("Plated"), 512, 9.f, &PlatedBark },
			{ TEXT("Smooth"), 512, 5.f, &SmoothBark },
			{ TEXT("Palm"), 512, 8.f, &PalmBark } };
		static_assert(UE_ARRAY_COUNT(Designs) == static_cast<int32>(EBark::Count), "One design per bark type.");
		UTexture2D* Albedos[UE_ARRAY_COUNT(Designs)] = {};
		UTexture2D* Normals[UE_ARRAY_COUNT(Designs)] = {};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Designs); ++Index)
		{
			const FBarkDesign& Design = Designs[Index];
			const FBarkPixels Pixels = DrawBark(Design.Size, Design.Depth, Design.Sample);
			Albedos[Index] = IronveilMapArt::SaveTexture(FString::Printf(TEXT("T_BD_Bark%s"), Design.Name), Design.Size, Pixels.Albedo, true, false, true);
			Normals[Index] = IronveilMapArt::SaveTexture(FString::Printf(TEXT("T_BD_Bark%s_N"), Design.Name), Design.Size, Pixels.Normal, false, true, true);
		}
		UMaterial* Leaves = LeafTexture ? MakeLeavesMaterial(LeafTexture, Macro) : nullptr;
		UMaterial* BarkParent = Albedos[0] && Normals[0] ? MakeBarkMaterial(Albedos[0], Normals[0], Macro) : nullptr;
		UMaterialInterface* Barks[UE_ARRAY_COUNT(Designs)] = {};
		bool bOk = Leaves && BarkParent;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Designs) && bOk; ++Index)
		{
			Barks[Index] = MakeBarkInstance(BarkParent, FString::Printf(TEXT("MI_BD_Bark%s"), Designs[Index].Name), Albedos[Index], Normals[Index]);
			bOk &= Barks[Index] != nullptr;
		}
		if (!bOk)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta plants: the leaf or bark textures or materials could not be made."));
			return false;
		}

		auto Save = [&](EMapMesh Kind, const TCHAR* Name, EBark Bark, TFunctionRef<void(FIronveilMeshBuilder&, int32)> BuildIt, const FIronveilMeshCollisionShapes& Shapes,
			const TArray<float>& ScreenSizes)
		{
			TArray<FIronveilMeshBuilder> LODs;
			TArray<const FIronveilMeshBuilder*> Pointers;
			LODs.Reserve(ScreenSizes.Num());
			for (int32 LOD = 0; LOD < ScreenSizes.Num(); ++LOD)
			{
				BuildIt(LODs.Emplace_GetRef(2), LOD);
			}
			for (const FIronveilMeshBuilder& LOD : LODs)
			{
				Pointers.Add(&LOD);
			}
			const EIronveilMeshCollision Collision = (Shapes.Boxes.Num() + Shapes.Capsules.Num()) > 0 ? EIronveilMeshCollision::Simple : EIronveilMeshCollision::None;
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Name, Pointers, ScreenSizes, { Barks[static_cast<int32>(Bark)], Leaves }, Collision, Shapes);
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d / %d / %d triangles."), Name, LODs[0].NumTriangles(), LODs.Num() > 1 ? LODs[1].NumTriangles() : 0,
				LODs.Num() > 2 ? LODs[2].NumTriangles() : 0);
			bOk &= Mesh != nullptr;
		};
		const FLeafAtlas& Leaf = *Atlas;
		auto Tree = [&](EMapMesh Kind, const TCHAR* Name, const FTreeRecipe& Recipe, const FIronveilMeshCollisionShapes& Shapes, const TArray<float>& ScreenSizes)
		{
			Save(Kind, Name, Recipe.Bark, [&Recipe, &Leaf](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildTree(Mesh, Recipe, Leaf, LOD); }, Shapes, ScreenSizes);
		};
		// The fourth, for trees far off: their cores alone.
		const TArray<float> TreeLODs = { 1.f, 0.3f, 0.09f, 0.035f };
		// Bushes keep their full build until they are small on screen, so they never change shape near a player.
		const TArray<float> BushLODs = { 1.f, 0.05f, 0.02f };

		// The map's three species (FIronveilMapKit::ApprovedPlant): the rain tree grown and young, so neighbours differ in
		// size and shape, the casuarina, and two coconut palms; and its few bushes.
		Tree(EMapMesh::TreeRain, TEXT("SM_BD_TreeRain"), Rain(1.f, 2), TrunkShape(60.f, 560.f), TreeLODs);
		Tree(EMapMesh::TreeRain2, TEXT("SM_BD_TreeRain2"), Rain(0.78f, 6), TrunkShape(46.f, 430.f), TreeLODs);
		Tree(EMapMesh::Pine, TEXT("SM_BD_Pine"), Casuarina(), TrunkShape(34.f, 700.f), TreeLODs);
		Tree(EMapMesh::Bush, TEXT("SM_BD_Bush"), Bush(false), {}, BushLODs);
		Tree(EMapMesh::Bush2, TEXT("SM_BD_Bush2"), Bush(true), {}, BushLODs);
		Save(EMapMesh::Palm, TEXT("SM_BD_Palm"), EBark::Palm, [&Leaf](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Leaf, false, LOD); }, TrunkShape(22.f, 600.f), TreeLODs);
		Save(EMapMesh::Palm2, TEXT("SM_BD_Palm2"), EBark::Palm, [&Leaf](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Leaf, true, LOD); }, TrunkShape(22.f, 750.f), TreeLODs);
		// The kinds the map no longer plants share the approved meshes, so nothing that still names one draws nothing.
		const TPair<EMapMesh, EMapMesh> Aliases[] = { { EMapMesh::TreeBroad, EMapMesh::TreeRain }, { EMapMesh::TreeBroad2, EMapMesh::TreeRain2 },
			{ EMapMesh::TreeBroad3, EMapMesh::Pine }, { EMapMesh::TreeColumn2, EMapMesh::Pine }, { EMapMesh::Cherry, EMapMesh::TreeRain }, { EMapMesh::Maple, EMapMesh::TreeRain },
			{ EMapMesh::Mangrove, EMapMesh::Palm }, { EMapMesh::Bamboo, EMapMesh::Palm } };
		for (const TPair<EMapMesh, EMapMesh>& Alias : Aliases)
		{
			Out.Meshes[static_cast<int32>(Alias.Key)] = Out.Meshes[static_cast<int32>(Alias.Value)];
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Bengal Delta plants built in %.1f s."), FPlatformTime::Seconds() - Start);
		return bOk;
	}
}

bool IronveilMapFoliage::BuildPlants(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
{
	return IronveilMapTreesDetail::Build(Macro, Out);
}

double IronveilMapFoliage::CrownRadius(EMapMesh Kind)
{
	switch (Kind)
	{
	case EMapMesh::TreeBroad: return 6.4;
	case EMapMesh::TreeBroad2: return 5.3;
	case EMapMesh::TreeBroad3: return 2.6;
	case EMapMesh::TreeColumn2: return 2.1;
	case EMapMesh::TreeRain: return 10.2;
	case EMapMesh::TreeRain2: return 8.0;
	case EMapMesh::Cherry: return 5.2;
	case EMapMesh::Maple: return 4.5;
	case EMapMesh::Pine: return 4.6;
	case EMapMesh::Palm:
	case EMapMesh::Palm2: return 5.2;
	case EMapMesh::Bamboo: return 3.0;
	case EMapMesh::Mangrove: return 3.0;
	default: return 1.0;
	}
}
