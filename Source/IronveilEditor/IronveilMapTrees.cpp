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
 * The map's trees, palms, bamboo, mangroves and bushes, grown in code the way production foliage is built:
 *
 * - Structure first. A trunk with a root flare and an uneven section, limbs, branches and twigs, each a continuous
 *   tapering tube along a curve, every child starting inside its parent with a swollen collar. The limbs are aimed at
 *   the species' crown envelope (a mango's dome, a rain tree's umbrella, a mast tree's column), so the silhouette comes
 *   from the branching, not from a ball of cards.
 * - Leaves as cluster cards: each card is a whole spray (a mango rosette, a bipinnate rain-tree shoot, a hanging
 *   mast-tree branchlet, pine needle tufts...) painted with its twig starting at the card's anchor, so the card hangs
 *   off its branch. Cards are cut to the spray's eight-sided hull (less clear area for the GPU to shade, which matters
 *   most on phones), cupped and folded so they are not flat, lit with normals rounded over the crown, darker deep
 *   inside and underneath.
 * - Bark as PBR: tiling albedo (roughness in alpha) and a normal map per bark type, made from cellular and fractal
 *   noise: fissured ridges, black pine's plates, smooth bark with lenticels, a palm's ring scars, bamboo's nodes.
 *   UVs wrap a whole number of times round each stem and keep the texture square along it.
 * - Three LODs from one skeleton, so the shape never changes when they switch: full detail; fewer, larger cards and
 *   simpler stems; a couple of dozen large cards over the trunk and main limbs.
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
		/** Fissured, interlacing ridges in long plates: mango, rain tree, mangrove. */
		Rough,
		/** Black pine: dark plates flaking in layers, rusty fissures between. */
		Plated,
		/** Smooth, with lenticels and faint streaks: cherry, maple, the mast tree. */
		Smooth,
		/** A coconut palm's ring scars. */
		Palm,
		/** A bamboo culm, one node per tile. */
		Bamboo,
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

	FBarkSample BambooBark(float U, float V)
	{
		// A node at the bottom of the tile: a raised ring, a pale waxy band above it; long faint streaks between.
		const float Node = FMath::Exp(-FMath::Square((V - 0.025f) / 0.014f)) + FMath::Exp(-FMath::Square((V - 1.025f) / 0.014f));
		const float Wax = FMath::SmoothStep(0.035f, 0.05f, V) * (1.f - FMath::SmoothStep(0.08f, 0.16f, V));
		const float Below = FMath::SmoothStep(0.9f, 0.995f, V);
		const float Streaks = TileFbm(U, V, 40, 1, 2, 51);
		const float Blotch = FMath::SmoothStep(0.62f, 0.75f, TileFbm(U, V, 3, 2, 3, 52));
		FBarkSample Out;
		Out.Height = 0.5f + 0.4f * Node + 0.05f * Streaks - 0.08f * Below;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.1f, 0.16f, 0.035f), FLinearColor(0.16f, 0.24f, 0.06f), Streaks);
		Color = FMath::Lerp(Color, FLinearColor(0.26f, 0.25f, 0.08f), Blotch * 0.6f);
		Color = FMath::Lerp(Color, FLinearColor(0.07f, 0.09f, 0.03f), FMath::Min(Node, 1.f) * 0.7f + Below * 0.25f);
		Color = FMath::Lerp(Color, FLinearColor(0.3f, 0.33f, 0.24f), Wax * 0.55f);
		Out.Color = Color;
		Out.Roughness = 0.42f + 0.3f * Wax + 0.15f * FMath::Min(Node, 1.f);
		return Out;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The leaf atlas: a 4 x 4 grid of 512-pixel cells, one spray per cell, and the palm frond along the bottom row.

	enum class ELeafCell : uint8
	{
		MangoA,
		/** A mango spray with a limp, bronze flush of new leaves. */
		MangoB,
		RainA,
		RainB,
		/** Hanging: a mast tree's drooping branchlet. */
		Mast,
		PineTuft,
		Mangrove,
		Bush,
		Blossom,
		Maple,
		/** Hanging: a bamboo branchlet's fans of leaves. */
		Bamboo,
		BushFlower,
		Count
	};

	constexpr int32 AtlasSize = 2048;
	constexpr int32 CellSize = AtlasSize / 4;
	constexpr int32 CellMargin = 8;

	bool IsHanging(ELeafCell Cell)
	{
		return Cell == ELeafCell::Mast || Cell == ELeafCell::Bamboo;
	}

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

	FCellPainter CellPainter(FLeafCanvas& Canvas, ELeafCell Cell)
	{
		const int32 Index = static_cast<int32>(Cell);
		const int32 MinX = (Index % 4) * CellSize;
		const int32 MinY = (Index / 4) * CellSize;
		const bool bHanging = IsHanging(Cell);
		FCellPainter Painter;
		Painter.Canvas = &Canvas;
		Painter.Clip = { MinX + CellMargin, MinY + CellMargin, MinX + CellSize - CellMargin, MinY + CellSize - CellMargin };
		Painter.Scale = static_cast<float>(CellSize - 2 * CellMargin);
		Painter.Origin = FVector2f(MinX + CellSize * 0.5f, bHanging ? static_cast<float>(MinY + CellMargin) : static_cast<float>(MinY + CellSize - CellMargin));
		Painter.YSign = bHanging ? 1.f : -1.f;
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

	const FLinearColor TwigBrown(0.06f, 0.045f, 0.032f);

	/** A twig's tip, where a spray's leaves crowd. */
	struct FTwigTip
	{
		FVector2f At;
		float Heading = 0.f;
	};

	struct FTwigStyle
	{
		/** Children at each fork. */
		FIntPoint Children = FIntPoint(2, 3);
		/** Radians between neighbouring children. */
		float Spread = 0.7f;
		/** Each child's length as a share of its parent's. */
		FVector2f Shrink = FVector2f(0.62f, 0.78f);
		/** Children turn toward the cell's bottom (hanging sprays) or its top. */
		float Droop = 0.f;
		FLinearColor Color = TwigBrown;
	};

	/**
	 * A branching twig from From along Heading, forking Depth times, kept inside the cell; every segment and tip is
	 * recorded for the leaves to hang on.
	 */
	void PaintTwigs(const FCellPainter& Painter, FRandomStream& Random, const FVector2f& From, float Heading, float Length, float Width, int32 Depth, const FTwigStyle& Style,
		TArray<FTwigTip>& Tips, TArray<TPair<FVector2f, FVector2f>>& Segments)
	{
		FVector2f To = From + Dir2(Heading) * Length;
		// Shortened to stay inside the cell, short of its edges.
		for (int32 Try = 0; Try < 8 && (FMath::Abs(To.X) > 0.4f || To.Y < 0.04f || To.Y > 0.8f); ++Try)
		{
			Length *= 0.8f;
			To = From + Dir2(Heading) * Length;
		}
		Painter.Line(From, To, Width, Width * 0.72f, Style.Color);
		Segments.Emplace(From, To);
		if (Depth <= 0)
		{
			Tips.Add({ To, Heading });
			return;
		}
		const int32 Children = Random.RandRange(Style.Children.X, Style.Children.Y);
		for (int32 Child = 0; Child < Children; ++Child)
		{
			float ChildHeading = Heading + (Child - (Children - 1) * 0.5f) * Style.Spread + Random.FRandRange(-0.18f, 0.18f);
			ChildHeading -= Style.Droop * FMath::Cos(ChildHeading);
			PaintTwigs(Painter, Random, To, ChildHeading, Length * Random.FRandRange(Style.Shrink.X, Style.Shrink.Y), Width * 0.72f, Depth - 1, Style, Tips, Segments);
		}
	}

	FVector2f AlongSegments(const TArray<TPair<FVector2f, FVector2f>>& Segments, FRandomStream& Random, float& Heading)
	{
		const TPair<FVector2f, FVector2f>& Segment = Segments[Random.RandHelper(Segments.Num())];
		const FVector2f Along = Segment.Value - Segment.Key;
		Heading = FMath::Atan2(Along.Y, Along.X);
		return FMath::Lerp(Segment.Key, Segment.Value, Random.FRandRange(0.2f, 1.f));
	}

	/**
	 * Mango, a leafy branch section: twigs forking twice into short shoots, each ending in a crowded rosette of long,
	 * lanceolate leaves (glossy, dark, with lateral veins) that sag as they spread, and odd leaves along the twigs.
	 * With a flush, one rosette is new growth: limp and bronze.
	 */
	void PaintMango(const FCellPainter& Painter, int32 Seed, bool bFlush)
	{
		FRandomStream Random(Seed);
		const TArray<TArray<FLinearColor>> Palettes = {
			{ { 0.014f, 0.032f, 0.01f }, { 0.024f, 0.054f, 0.014f }, { 0.037f, 0.08f, 0.019f }, { 0.054f, 0.108f, 0.025f }, { 0.074f, 0.137f, 0.031f } },
			{ { 0.085f, 0.03f, 0.016f }, { 0.13f, 0.05f, 0.024f }, { 0.18f, 0.08f, 0.034f } } };
		FLeafStyle Style;
		Style.WidestAt = 0.45f;
		Style.BaseShape = 0.75f;
		Style.TipShape = 1.2f;
		Style.Wave = 0.04f;
		Style.WaveCount = 3.f;
		Style.Veins = 0.7f;
		Style.VeinCount = 13.f;
		Style.Gloss = 0.6f;
		Style.Fold = 0.32f;
		Style.Rib = 0.3f;
		Style.Petiole = 0.1f;
		FTwigStyle Twig;
		Twig.Children = FIntPoint(3, 3);
		Twig.Spread = 0.62f;
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.1f, 0.1f), 0.26f, 0.024f, 2, Twig, Tips, Segments);
		const int32 Young = bFlush ? Random.RandHelper(Tips.Num()) : INDEX_NONE;

		TArray<FLeafJob> Jobs;
		for (int32 Index = 0; Index < Tips.Num(); ++Index)
		{
			const FTwigTip& Tip = Tips[Index];
			const bool bYoung = Index == Young;
			const int32 Count = bYoung ? 7 : 12;
			const float Size = Random.FRandRange(0.88f, 1.08f);
			for (int32 Leaf = 0; Leaf < Count; ++Leaf)
			{
				FLeafJob Job;
				Job.Base = Tip.At;
				Job.Curl = Random.FRandRange(-0.18f, 0.18f);
				if (bYoung)
				{
					Job.Angle = -0.5f * PI + Random.FRandRange(-0.7f, 0.7f);
					Job.Length = Random.FRandRange(0.11f, 0.14f) * Size;
					Job.Width = Job.Length * Random.FRandRange(0.2f, 0.24f);
					Job.Depth = Random.FRandRange(0.4f, 0.9f);
					Job.Palette = 1;
				}
				else
				{
					const float Spread = FMath::Lerp(-2.7f, 2.7f, (Leaf + Random.FRandRange(0.2f, 0.8f)) / Count);
					float Angle = Tip.Heading + Spread;
					// Spread out to the side, a long leaf sags toward the ground.
					if (FMath::Abs(Spread) > 0.6f)
					{
						Angle += (FMath::Cos(Angle) > 0.f ? -1.f : 1.f) * 0.35f * (FMath::Abs(Spread) - 0.6f);
					}
					Job.Angle = Angle;
					Job.Length = Random.FRandRange(0.12f, 0.165f) * Size;
					Job.Width = Job.Length * Random.FRandRange(0.25f, 0.3f);
					Job.Depth = FMath::Clamp(0.45f + 0.3f * FMath::Sin(Angle) + Random.FRandRange(-0.2f, 0.25f), 0.f, 1.f);
				}
				Jobs.Add(Job);
			}
		}
		for (int32 Leaf = 0; Leaf < 60; ++Leaf)
		{
			float Heading = 0.f;
			FLeafJob Job;
			Job.Base = AlongSegments(Segments, Random, Heading);
			Job.Angle = Heading + (Leaf % 2 ? 1.f : -1.f) * Random.FRandRange(0.6f, 1.5f);
			Job.Length = Random.FRandRange(0.11f, 0.15f);
			Job.Width = Job.Length * Random.FRandRange(0.25f, 0.3f);
			Job.Curl = Random.FRandRange(-0.18f, 0.18f);
			Job.Depth = Random.FRandRange(0.f, 0.5f);
			Jobs.Add(Job);
		}
		PaintJobs(Painter, Jobs, Palettes, Style, Random);
	}

	/** One bipinnate rain-tree leaf: a stalk with pairs of pinnae carrying pairs of leaflets that grow toward the pinna's tip. */
	void PaintBipinnate(const FCellPainter& Painter, FRandomStream& Random, const FVector2f& Base, float Angle, float Rachis, const FLinearColor& Color, const FLeafStyle& Leaflet,
		float Scale)
	{
		const FVector2f Direction = Dir2(Angle);
		Painter.Line(Base, Base + Direction * Rachis, 0.005f, 0.0025f, Scaled(Color, 0.6f));
		constexpr int32 Pinnae = 3;
		for (int32 Pinna = 0; Pinna < Pinnae; ++Pinna)
		{
			const float S = 0.38f + 0.62f * Pinna / (Pinnae - 1);
			const FVector2f At = Base + Direction * Rachis * S;
			for (const float Side : { -1.f, 1.f })
			{
				const float PinnaAngle = Angle + Side * Random.FRandRange(0.45f, 0.75f) * (Pinna == Pinnae - 1 ? 0.55f : 1.f);
				const float PinnaLength = Rachis * Random.FRandRange(0.62f, 0.78f) * (0.8f + 0.2f * S);
				const FVector2f PinnaDirection = Dir2(PinnaAngle);
				Painter.Line(At, At + PinnaDirection * PinnaLength, 0.003f, 0.0015f, Scaled(Color, 0.55f));
				constexpr int32 Pairs = 7;
				for (int32 Pair = 0; Pair < Pairs; ++Pair)
				{
					const float Q = (Pair + 0.6f) / Pairs;
					const FVector2f LeafletBase = At + PinnaDirection * PinnaLength * Q;
					const float Size = (0.012f + 0.016f * Q) * Scale;
					for (const float LeafletSide : { -1.f, 1.f })
					{
						const float LeafletAngle = PinnaAngle + LeafletSide * Random.FRandRange(1.f, 1.3f) * (1.f - 0.3f * Q);
						Painter.Leaf(LeafletBase, LeafletAngle, Size, Size * Random.FRandRange(0.52f, 0.64f), Scaled(Color, Random.FRandRange(0.86f, 1.14f)), Leaflet);
					}
				}
			}
		}
	}

	/**
	 * Rain tree, a leafy branch section: forking shoots with bipinnate leaves along them and fanned at their tips, fine
	 * and feathery, sky showing through.
	 */
	void PaintRain(const FCellPainter& Painter, int32 Seed, float Density)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.02f, 0.046f, 0.012f }, { 0.033f, 0.072f, 0.017f }, { 0.05f, 0.102f, 0.022f }, { 0.072f, 0.135f, 0.028f }, { 0.094f, 0.16f, 0.035f } };
		FLeafStyle Leaflet;
		Leaflet.WidestAt = 0.42f;
		Leaflet.BaseShape = 0.45f;
		Leaflet.TipShape = 0.75f;
		Leaflet.Fold = 0.22f;
		Leaflet.Rib = 0.12f;
		Leaflet.Gloss = 0.3f;
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 3);
		Twig.Spread = 0.7f;
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.12f, 0.12f), 0.25f, 0.02f, 2, Twig, Tips, Segments);
		struct FLeaf
		{
			FVector2f Base;
			float Angle;
			float Depth;
		};
		TArray<FLeaf> Leaves;
		for (const FTwigTip& Tip : Tips)
		{
			for (int32 Leaf = 0; Leaf < 3; ++Leaf)
			{
				Leaves.Add({ Tip.At, static_cast<float>(Tip.Heading + (Leaf - 1) * Random.FRandRange(0.6f, 0.9f)), static_cast<float>(Random.FRandRange(0.4f, 1.f)) });
			}
		}
		const int32 Along = FMath::RoundToInt(26 * Density);
		for (int32 Leaf = 0; Leaf < Along; ++Leaf)
		{
			float Heading = 0.f;
			const FVector2f Base = AlongSegments(Segments, Random, Heading);
			Leaves.Add({ Base, static_cast<float>(Heading + (Leaf % 2 ? 1.f : -1.f) * Random.FRandRange(0.7f, 1.3f)), static_cast<float>(Random.FRandRange(0.f, 0.6f)) });
		}
		Leaves.Sort([](const FLeaf& A, const FLeaf& B) { return A.Depth < B.Depth; });
		for (const FLeaf& Leaf : Leaves)
		{
			PaintBipinnate(Painter, Random, Leaf.Base, Leaf.Angle, Random.FRandRange(0.12f, 0.16f), Pick(Green, Leaf.Depth, Random), Leaflet, FMath::Sqrt(Density));
		}
	}

	/** Mast tree: branchlets hanging from the anchor, long narrow leaves with wavy margins hanging close along them. */
	void PaintMast(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		const TArray<TArray<FLinearColor>> Palettes = { { { 0.024f, 0.058f, 0.013f }, { 0.04f, 0.088f, 0.019f }, { 0.062f, 0.125f, 0.025f }, { 0.088f, 0.16f, 0.032f }, { 0.112f, 0.19f, 0.04f } } };
		FLeafStyle Style;
		Style.WidestAt = 0.3f;
		Style.BaseShape = 0.7f;
		Style.TipShape = 1.6f;
		Style.Wave = 0.2f;
		Style.WaveCount = 5.5f;
		Style.Twist = 0.18f;
		Style.Gloss = 0.45f;
		Style.Veins = 0.25f;
		Style.VeinCount = 16.f;
		Style.Rib = 0.2f;
		Style.Fold = 0.25f;
		Style.Petiole = 0.05f;
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 2);
		Twig.Spread = 0.5f;
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		for (const float Heading : { 0.5f * PI - 0.32f, 0.5f * PI + 0.05f, 0.5f * PI + 0.38f })
		{
			PaintTwigs(Painter, Random, FVector2f::ZeroVector, Heading + Random.FRandRange(-0.08f, 0.08f), Random.FRandRange(0.28f, 0.36f), 0.012f, 1, Twig, Tips, Segments);
		}
		TArray<FLeafJob> Jobs;
		for (int32 Leaf = 0; Leaf < 90; ++Leaf)
		{
			float Heading = 0.f;
			FLeafJob Job;
			Job.Base = AlongSegments(Segments, Random, Heading);
			Job.Angle = 0.5f * PI + (Leaf % 2 ? 1.f : -1.f) * Random.FRandRange(0.08f, 0.45f);
			Job.Length = Random.FRandRange(0.17f, 0.24f);
			Job.Width = Job.Length * Random.FRandRange(0.13f, 0.16f);
			Job.Curl = Random.FRandRange(-0.3f, 0.3f);
			Job.Depth = Random.FRand();
			Jobs.Add(Job);
		}
		PaintJobs(Painter, Jobs, Palettes, Style, Random);
	}

	/** Black pine: a branchlet forking into shoots, each a dense brush of needles pointing forward, a pale candle at its tip. */
	void PaintPine(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Needle = { { 0.01f, 0.026f, 0.014f }, { 0.016f, 0.04f, 0.02f }, { 0.026f, 0.056f, 0.026f }, { 0.04f, 0.076f, 0.032f } };
		const FLinearColor Candle(0.2f, 0.21f, 0.11f);
		FTwigStyle Twig;
		Twig.Children = FIntPoint(3, 3);
		Twig.Spread = 0.62f;
		Twig.Shrink = FVector2f(0.72f, 0.86f);
		Twig.Color = FLinearColor(0.09f, 0.062f, 0.04f);
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.1f, 0.1f), 0.28f, 0.02f, 2, Twig, Tips, Segments);
		for (int32 Index = 0; Index < Segments.Num(); ++Index)
		{
			const TPair<FVector2f, FVector2f>& Segment = Segments[Index];
			const FVector2f Along = (Segment.Value - Segment.Key).GetSafeNormal();
			const float Heading = FMath::Atan2(Along.Y, Along.X);
			const float Length = FVector2f::Distance(Segment.Key, Segment.Value);
			for (float S = Index == 0 ? 0.45f : 0.1f; S <= 1.f; S += 0.0045f / FMath::Max(Length, 0.01f))
			{
				const FVector2f At = FMath::Lerp(Segment.Key, Segment.Value, S);
				for (const float Side : { -1.f, 1.f })
				{
					const float Angle = Heading + Side * Random.FRandRange(0.3f, 1.1f);
					const FLinearColor Color = Pick(Needle, FMath::Clamp(0.2f + 0.5f * S + Random.FRandRange(-0.25f, 0.25f), 0.f, 1.f), Random);
					Painter.Line(At, At + Dir2(Angle) * Random.FRandRange(0.09f, 0.13f), 0.006f, 0.0016f, Color);
				}
			}
		}
		for (const FTwigTip& Tip : Tips)
		{
			Painter.Line(Tip.At, Tip.At + Dir2(Tip.Heading) * 0.035f, 0.01f, 0.006f, Candle);
		}
	}

	/** Mangrove: forking twigs ending in crowded opposite pairs of thick, glossy elliptic leaves; long green propagules hang among them. */
	void PaintMangrove(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		const TArray<TArray<FLinearColor>> Palettes = {
			{ { 0.018f, 0.042f, 0.012f }, { 0.03f, 0.066f, 0.016f }, { 0.045f, 0.09f, 0.02f }, { 0.062f, 0.118f, 0.026f } },
			{ { 0.09f, 0.11f, 0.028f }, { 0.13f, 0.15f, 0.036f } } };
		FLeafStyle Style;
		Style.WidestAt = 0.5f;
		Style.BaseShape = 0.6f;
		Style.TipShape = 0.75f;
		Style.Gloss = 0.7f;
		Style.Veins = 0.15f;
		Style.VeinCount = 10.f;
		Style.Rib = 0.3f;
		Style.Fold = 0.3f;
		Style.Petiole = 0.12f;
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 3);
		Twig.Spread = 0.7f;
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.1f, 0.1f), 0.24f, 0.022f, 2, Twig, Tips, Segments);
		TArray<FLeafJob> Jobs;
		for (int32 Index = 0; Index < Tips.Num(); ++Index)
		{
			const FTwigTip& Tip = Tips[Index];
			const FVector2f Back = Dir2(Tip.Heading);
			for (int32 Pair = 0; Pair < 4; ++Pair)
			{
				for (const float Side : { -1.f, 1.f })
				{
					FLeafJob Job;
					Job.Base = Tip.At - Back * (0.03f * Pair);
					// The older pairs lower down spread wider and droop.
					Job.Angle = Tip.Heading + Side * (0.4f + 0.34f * Pair + Random.FRandRange(-0.12f, 0.12f));
					Job.Length = Random.FRandRange(0.1f, 0.13f);
					Job.Width = Job.Length * Random.FRandRange(0.46f, 0.52f);
					Job.Curl = Random.FRandRange(-0.1f, 0.1f);
					Job.Depth = FMath::Clamp(0.8f - 0.18f * Pair + Random.FRandRange(-0.15f, 0.15f), 0.f, 1.f);
					Job.Palette = Pair == 3 && Random.FRand() < 0.35f ? 1 : 0;
					Jobs.Add(Job);
				}
			}
			if (Index % 3 == 0)
			{
				// A propagule: a long green pod hanging from among the leaves.
				const FVector2f Hang = Tip.At + FVector2f(Random.FRandRange(-0.02f, 0.02f), -0.2f);
				Painter.Line(Tip.At, Hang, 0.008f, 0.012f, FLinearColor(0.1f, 0.14f, 0.035f));
			}
		}
		PaintJobs(Painter, Jobs, Palettes, Style, Random);
	}

	/** A shrub's spray: a dense mass of small ovate leaves on fanning twigs; with flowers, round heads of red ixora florets. */
	void PaintBush(const FCellPainter& Painter, int32 Seed, bool bFlowers)
	{
		FRandomStream Random(Seed);
		const TArray<TArray<FLinearColor>> Palettes = { { { 0.02f, 0.048f, 0.012f }, { 0.035f, 0.077f, 0.017f }, { 0.054f, 0.106f, 0.022f }, { 0.078f, 0.14f, 0.028f }, { 0.1f, 0.17f, 0.036f } } };
		FLeafStyle Style;
		Style.WidestAt = 0.38f;
		Style.BaseShape = 0.55f;
		Style.TipShape = 1.f;
		Style.Gloss = 0.4f;
		Style.Veins = 0.45f;
		Style.VeinCount = 7.f;
		Style.Rib = 0.25f;
		Style.Petiole = 0.08f;
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 3);
		Twig.Spread = 0.6f;
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		for (int32 Stem = 0; Stem < 3; ++Stem)
		{
			PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + (Stem - 1) * 0.55f + Random.FRandRange(-0.1f, 0.1f), 0.24f, 0.016f, 2, Twig, Tips, Segments);
		}
		TArray<FLeafJob> Jobs;
		const int32 Leaves = bFlowers ? 210 : 260;
		for (int32 Leaf = 0; Leaf < Leaves; ++Leaf)
		{
			float Heading = 0.f;
			FLeafJob Job;
			Job.Base = AlongSegments(Segments, Random, Heading);
			Job.Angle = Heading + (Leaf % 2 ? 1.f : -1.f) * Random.FRandRange(0.35f, 1.3f);
			Job.Length = Random.FRandRange(0.07f, 0.1f);
			Job.Width = Job.Length * Random.FRandRange(0.45f, 0.52f);
			Job.Curl = Random.FRandRange(-0.15f, 0.15f);
			Job.Depth = Random.FRand();
			Jobs.Add(Job);
		}
		PaintJobs(Painter, Jobs, Palettes, Style, Random);
		if (!bFlowers)
		{
			return;
		}
		FLeafStyle Petal;
		Petal.WidestAt = 0.6f;
		Petal.BaseShape = 0.9f;
		Petal.TipShape = 0.5f;
		Petal.Fold = 0.1f;
		Petal.Rib = 0.f;
		for (int32 Head = 0; Head < FMath::Min(Tips.Num(), 6); ++Head)
		{
			const FVector2f Center = Tips[(Head * 3 + 1) % Tips.Num()].At;
			for (int32 Floret = 0; Floret < 26; ++Floret)
			{
				const FVector2f At = Center + Dir2(Random.FRandRange(0.f, 2.f * PI)) * 0.05f * FMath::Sqrt(Random.FRand());
				const FLinearColor Color = FMath::Lerp(FLinearColor(0.5f, 0.05f, 0.025f), FLinearColor(0.72f, 0.17f, 0.04f), Random.FRand());
				const float Turn = Random.FRandRange(0.f, 0.5f * PI);
				for (int32 Index = 0; Index < 4; ++Index)
				{
					Painter.Leaf(At, Turn + 0.5f * PI * Index, 0.016f, 0.012f, Color, Petal);
				}
			}
		}
	}

	/**
	 * Cherry in full blossom: forking twigs crowded along their length with clusters of five-petalled flowers on short
	 * stalks and a few young bronze leaves; painted in pale pinks so each tree's tint sets the colour.
	 */
	void PaintBlossom(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 3);
		Twig.Spread = 0.6f;
		Twig.Color = FLinearColor(0.055f, 0.035f, 0.03f);
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.1f, 0.1f), 0.24f, 0.018f, 3, Twig, Tips, Segments);
		FLeafStyle LeafStyle;
		LeafStyle.WidestAt = 0.45f;
		LeafStyle.TipShape = 1.3f;
		LeafStyle.Teeth = 0.08f;
		LeafStyle.TeethCount = 14.f;
		LeafStyle.Veins = 0.3f;
		LeafStyle.Petiole = 0.15f;
		for (int32 Leaf = 0; Leaf < 22; ++Leaf)
		{
			float Heading = 0.f;
			const FVector2f Base = AlongSegments(Segments, Random, Heading);
			Painter.Leaf(Base, Heading + Random.FRandRange(-1.f, 1.f), Random.FRandRange(0.04f, 0.055f), 0.019f, FLinearColor(0.11f, 0.07f, 0.035f), LeafStyle);
		}
		FLeafStyle Petal;
		Petal.WidestAt = 0.72f;
		Petal.BaseShape = 0.9f;
		Petal.TipShape = 0.35f;
		Petal.Fold = 0.1f;
		Petal.Rib = 0.f;
		for (int32 Cluster = 0; Cluster < 120; ++Cluster)
		{
			float Heading = 0.f;
			const FVector2f Spur = AlongSegments(Segments, Random, Heading);
			const int32 Flowers = Random.RandRange(3, 5);
			for (int32 Flower = 0; Flower < Flowers; ++Flower)
			{
				const FVector2f Middle = Spur + Dir2(Random.FRandRange(0.f, 2.f * PI)) * Random.FRandRange(0.012f, 0.03f);
				Painter.Line(Spur, Middle, 0.0025f, 0.0015f, FLinearColor(0.1f, 0.1f, 0.04f));
				const float Size = Random.FRandRange(0.012f, 0.016f);
				const float Shade = Random.FRandRange(0.8f, 0.97f);
				const float Turn = Random.FRandRange(0.f, 2.f * PI);
				for (int32 Index = 0; Index < 5; ++Index)
				{
					Painter.Leaf(Middle, Turn + 2.f * PI * Index / 5.f, Size, Size * 0.9f, FLinearColor(Shade, Shade * 0.9f, Shade * 0.93f), Petal);
				}
				Painter.Line(Middle - FVector2f(0.003f, 0.f), Middle + FVector2f(0.003f, 0.f), 0.006f, 0.006f, FLinearColor(0.55f, 0.36f, 0.38f));
			}
		}
	}

	/**
	 * Japanese maple: forking twigs carrying hand-shaped leaves of seven deep, serrated lobes on long stalks, held flat
	 * in layers; pale greys so each tree's tint gives the red or orange.
	 */
	void PaintMaple(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 2);
		Twig.Spread = 0.9f;
		Twig.Color = FLinearColor(0.12f, 0.065f, 0.045f);
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		PaintTwigs(Painter, Random, FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.1f, 0.1f), 0.22f, 0.014f, 3, Twig, Tips, Segments);
		FLeafStyle Lobe;
		Lobe.WidestAt = 0.45f;
		Lobe.BaseShape = 0.7f;
		Lobe.TipShape = 1.5f;
		Lobe.Teeth = 0.18f;
		Lobe.TeethCount = 8.f;
		Lobe.Rib = 0.14f;
		Lobe.Fold = 0.15f;
		const float Offsets[] = { -1.9f, -1.25f, -0.62f, 0.f, 0.62f, 1.25f, 1.9f };
		const float Lengths[] = { 0.5f, 0.75f, 0.92f, 1.f, 0.92f, 0.75f, 0.5f };
		for (int32 Leaf = 0; Leaf < 80; ++Leaf)
		{
			float Heading = 0.f;
			const FVector2f Node = AlongSegments(Segments, Random, Heading);
			const float LeafHeading = Heading + (Leaf % 2 ? 1.f : -1.f) * Random.FRandRange(0.3f, 1.1f);
			const FVector2f Heart = Node + Dir2(LeafHeading) * Random.FRandRange(0.035f, 0.055f);
			Painter.Line(Node, Heart, 0.003f, 0.002f, Twig.Color);
			const float Size = Random.FRandRange(0.05f, 0.065f);
			const float Shade = Random.FRandRange(0.55f, 0.92f);
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Offsets); ++Index)
			{
				const float Length = Size * Lengths[Index];
				Painter.Leaf(Heart, LeafHeading + Offsets[Index], Length, Length * 0.3f, FLinearColor(Shade, Shade, Shade), Lobe);
			}
		}
	}

	/** Bamboo: thin branchlets hanging from the anchor with fans of narrow leaves drooping from them. */
	void PaintBamboo(const FCellPainter& Painter, int32 Seed)
	{
		FRandomStream Random(Seed);
		const TArray<TArray<FLinearColor>> Palettes = { { { 0.036f, 0.078f, 0.017f }, { 0.056f, 0.11f, 0.022f }, { 0.082f, 0.145f, 0.028f }, { 0.115f, 0.185f, 0.038f } } };
		FLeafStyle Style;
		Style.WidestAt = 0.25f;
		Style.BaseShape = 0.45f;
		Style.TipShape = 1.8f;
		Style.Fold = 0.35f;
		Style.Rib = 0.12f;
		Style.Gloss = 0.25f;
		Style.Petiole = 0.04f;
		FTwigStyle Twig;
		Twig.Children = FIntPoint(2, 2);
		Twig.Spread = 0.45f;
		Twig.Color = FLinearColor(0.11f, 0.13f, 0.04f);
		TArray<FTwigTip> Tips;
		TArray<TPair<FVector2f, FVector2f>> Segments;
		for (const float Heading : { 0.5f * PI - 0.4f, 0.5f * PI, 0.5f * PI + 0.4f })
		{
			PaintTwigs(Painter, Random, FVector2f::ZeroVector, Heading + Random.FRandRange(-0.1f, 0.1f), Random.FRandRange(0.24f, 0.3f), 0.008f, 1, Twig, Tips, Segments);
		}
		TArray<FLeafJob> Jobs;
		for (int32 Fan = 0; Fan < 30; ++Fan)
		{
			float Heading = 0.f;
			const FVector2f Base = AlongSegments(Segments, Random, Heading);
			const int32 Count = Random.RandRange(6, 9);
			for (int32 Leaf = 0; Leaf < Count; ++Leaf)
			{
				FLeafJob Job;
				Job.Base = Base;
				Job.Angle = 0.5f * PI + FMath::Lerp(-0.95f, 0.95f, (Leaf + Random.FRandRange(0.2f, 0.8f)) / Count);
				Job.Length = Random.FRandRange(0.12f, 0.16f);
				Job.Width = Job.Length * Random.FRandRange(0.11f, 0.14f);
				Job.Curl = Random.FRandRange(-0.25f, 0.25f);
				Job.Depth = Random.FRand();
				Jobs.Add(Job);
			}
		}
		PaintJobs(Painter, Jobs, Palettes, Style, Random);
	}

	/** A coconut frond along the bottom row: the rib left (base) to right (tip), leaflets raking toward the tip. */
	void PaintPalmFrond(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(844);
		const float MidY = (Rect.MinY + Rect.MaxY) * 0.5f;
		const float Start = static_cast<float>(Rect.MinX);
		const float Span = static_cast<float>(Rect.MaxX - Rect.MinX);
		const float Reach = (Rect.MaxY - Rect.MinY) * 0.48f;
		FLeafStyle Style;
		Style.WidestAt = 0.35f;
		Style.BaseShape = 0.5f;
		Style.TipShape = 1.4f;
		Style.Fold = 0.4f;
		Style.Rib = 0.25f;
		Style.Gloss = 0.3f;
		constexpr int32 Leaflets = 66;
		for (int32 Index = 0; Index < Leaflets; ++Index)
		{
			const float U = 0.12f + 0.86f * Index / Leaflets;
			const FVector2f At(Start + Span * U, MidY);
			// Longest a third of the way along, shorter toward the tip.
			const float Envelope = FMath::Pow(FMath::Max(FMath::Sin(PI * FMath::Min((U - 0.1f) * 1.25f, 1.f)), 0.f), 0.45f) * (1.f - 0.35f * U);
			for (const float Side : { -1.f, 1.f })
			{
				const float Angle = Side * Random.FRandRange(0.6f, 0.78f);
				const FLinearColor Color = FMath::Lerp(FLinearColor(0.035f, 0.085f, 0.018f), FLinearColor(0.15f, 0.19f, 0.042f), Random.FRand() * 0.55f + U * 0.45f);
				const float Length = Reach * Envelope / FMath::Sin(FMath::Abs(Angle)) * Random.FRandRange(0.85f, 1.f) + 10.f;
				Style.Curl = Side * Random.FRandRange(0.05f, 0.2f);
				PaintLeaf(Canvas, Rect, At, Angle, Length, Random.FRandRange(12.f, 16.f), Color, Style);
			}
		}
		PaintLine(Canvas, Rect, FVector2f(Start, MidY), FVector2f(Start + Span, MidY), 13.f, 3.f, FLinearColor(0.16f, 0.15f, 0.05f));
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
	 * The spray's 8-sided hull: for eight directions, how far its leaves reach (every pixel over a quarter opaque),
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
			Shape.Outline = { { -0.5f, 0.f }, { 0.5f, 0.f }, { 0.5f, 1.f }, { -0.5f, 1.f } };
			Shape.Middle = FVector2f(0.f, 0.5f);
			return Shape;
		}
		const float Pad = 3.f / Painter.Scale;
		const float MinY = -static_cast<float>(CellMargin) / Painter.Scale;
		const float MaxY = 1.f + static_cast<float>(CellMargin) / Painter.Scale;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector2f& A = Directions[Index];
			const FVector2f& B = Directions[(Index + 1) % 8];
			const float MA = Reach[Index] + Pad;
			const float MB = Reach[(Index + 1) % 8] + Pad;
			const float Determinant = A.X * B.Y - A.Y * B.X;
			FVector2f Corner((MA * B.Y - MB * A.Y) / Determinant, (A.X * MB - B.X * MA) / Determinant);
			Corner.X = FMath::Clamp(Corner.X, -0.5f - Pad, 0.5f + Pad);
			Corner.Y = FMath::Clamp(Corner.Y, MinY, MaxY);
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

	/**
	 * Each spray lit as one clump from above, as foliage reads best in a game: lighter toward its top (the far end of
	 * an upright spray, the anchor of a hanging one), darker toward its underside; greens shifted toward olive.
	 */
	void GradeCell(FLeafCanvas& Canvas, ELeafCell Cell, bool bOlive)
	{
		const FCellPainter Painter = CellPainter(Canvas, Cell);
		const bool bHanging = IsHanging(Cell);
		for (int32 Y = Painter.Clip.MinY; Y < Painter.Clip.MaxY; ++Y)
		{
			const float Out = FMath::Clamp((Y + 0.5f - Painter.Origin.Y) / (Painter.Scale * Painter.YSign), 0.f, 1.f);
			const float Light = bHanging ? FMath::Lerp(1.12f, 0.74f, Out) : FMath::Lerp(0.74f, 1.12f, Out);
			for (int32 X = Painter.Clip.MinX; X < Painter.Clip.MaxX; ++X)
			{
				FLinearColor& Pixel = Canvas.Pixels[Y * Canvas.Size + X];
				if (Pixel.A <= 0.f)
				{
					continue;
				}
				const FLinearColor Lit = Scaled(Pixel, Light);
				Pixel = bOlive ? FLinearColor(Lit.R * 1.15f + Lit.G * 0.2f, Lit.G * 0.97f, Lit.B * 0.9f, Pixel.A) : Lit;
			}
		}
	}

	void PaintAtlas(FLeafAtlas& Atlas)
	{
		FLeafCanvas& Canvas = Atlas.Canvas;
		PaintMango(CellPainter(Canvas, ELeafCell::MangoA), 811, false);
		PaintMango(CellPainter(Canvas, ELeafCell::MangoB), 812, true);
		PaintRain(CellPainter(Canvas, ELeafCell::RainA), 822, 1.f);
		PaintRain(CellPainter(Canvas, ELeafCell::RainB), 823, 1.25f);
		PaintMast(CellPainter(Canvas, ELeafCell::Mast), 831);
		PaintPine(CellPainter(Canvas, ELeafCell::PineTuft), 841);
		PaintMangrove(CellPainter(Canvas, ELeafCell::Mangrove), 851);
		PaintBush(CellPainter(Canvas, ELeafCell::Bush), 861, false);
		PaintBlossom(CellPainter(Canvas, ELeafCell::Blossom), 866);
		PaintMaple(CellPainter(Canvas, ELeafCell::Maple), 877);
		PaintBamboo(CellPainter(Canvas, ELeafCell::Bamboo), 833);
		PaintBush(CellPainter(Canvas, ELeafCell::BushFlower), 862, true);
		const FPixelRect Frond{ CellMargin, 3 * CellSize + CellMargin, AtlasSize - CellMargin, AtlasSize - CellMargin };
		PaintPalmFrond(Canvas, Frond);
		Atlas.FrondMin = FVector2f(static_cast<float>(Frond.MinX) / AtlasSize, static_cast<float>(Frond.MinY) / AtlasSize);
		Atlas.FrondMax = FVector2f(static_cast<float>(Frond.MaxX) / AtlasSize, static_cast<float>(Frond.MaxY) / AtlasSize);
		for (int32 Index = 0; Index < static_cast<int32>(ELeafCell::Count); ++Index)
		{
			const ELeafCell Cell = static_cast<ELeafCell>(Index);
			Atlas.Shapes[Index] = CardShapeOf(Canvas, Cell);
			GradeCell(Canvas, Cell, Cell != ELeafCell::Blossom && Cell != ELeafCell::Maple && Cell != ELeafCell::BushFlower);
		}
		// The frond toward olive too.
		for (int32 Y = Frond.MinY; Y < Frond.MaxY; ++Y)
		{
			for (int32 X = Frond.MinX; X < Frond.MaxX; ++X)
			{
				FLinearColor& Pixel = Canvas.Pixels[Y * Canvas.Size + X];
				Pixel = FLinearColor(Pixel.R * 1.15f + Pixel.G * 0.2f, Pixel.G * 0.97f, Pixel.B * 0.9f, Pixel.A);
			}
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

	enum class ECardMode : uint8
	{
		/** Sprays held out and up from their branches. */
		Upright,
		/** Sprays hanging from their branches (mast tree, bamboo). */
		Hanging,
		/** Needle tufts facing the sky in flat pads (pine). */
		Pad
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

		ELeafCell Cell = ELeafCell::MangoA;
		ELeafCell AltCell = ELeafCell::MangoA;
		float AltShare = 0.f;
		ECardMode Mode = ECardMode::Upright;
		int32 Cards = 200;
		float CardSize = 100.f;
		int32 FarCards = 24;
		/** The lowest level whose stems carry leaves along most of their length; the level above carries them from LimbCards on. */
		int32 CardLevel = 2;
		float LimbCards = 0.4f;
		/** A leader carries leaves from this share of its height up (1: none). */
		float TrunkCards = 1.f;
		FLinearColor LeafTint = FLinearColor(0.92f, 0.92f, 0.92f);
		/** Per-card colour scatter, per channel. */
		FLinearColor LeafJitter = FLinearColor(0.12f, 0.05f, -0.12f);
		float InnerShade = 0.45f;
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
	// Leaf cards.

	struct FCardSpot
	{
		FVector3f Anchor;
		FVector3f Direction;
		float Wind = 1.f;
		/** The crown's surface normal where the spray reaches (zero: not known). */
		FVector3f Surface = FVector3f::ZeroVector;
	};

	struct FCard
	{
		FVector3f Anchor;
		/** Out along the spray, from its anchor. */
		FVector3f Axis;
		FVector3f Normal;
		float Size = 100.f;
		bool bMirror = false;
		ELeafCell Cell = ELeafCell::MangoA;
		FLinearColor Color;
		float Wind = 1.f;
	};

	/** Places along the leafy stems where a spray can hang, from each tip back. */
	TArray<FCardSpot> CardSpots(const FSkeleton& Tree, const FTreeRecipe& Recipe)
	{
		TArray<FCardSpot> Spots;
		constexpr float Spacing = 30.f;
		for (const FStem& Stem : Tree.Stems)
		{
			if (Stem.bBuried)
			{
				continue;
			}
			float From = 1.f;
			if (Stem.Level >= Recipe.CardLevel)
			{
				From = 0.25f;
			}
			else if (Stem.Level == 0 && Recipe.TrunkCards < 1.f)
			{
				From = Recipe.TrunkCards;
			}
			else if (Stem.Level == Recipe.CardLevel - 1)
			{
				From = Recipe.LimbCards;
			}
			else
			{
				continue;
			}
			const float Length = Stem.Length();
			for (float Distance = Length; Distance >= From * Length - 0.01f; Distance -= Spacing)
			{
				const float T = Distance / FMath::Max(Length, 1.f);
				Spots.Add({ Stem.At(T), Stem.DirectionAt(T), Stem.WindAt(T) });
			}
		}
		return Spots;
	}

	FCard MakeCard(const FCardSpot& Spot, const FTreeRecipe& Recipe, FRandomStream& Random)
	{
		const FEnvelope& Crown = Recipe.Envelope;
		const FVector3f Jitter(Random.VRand());
		const FVector3f Anchor = Spot.Anchor;
		FVector3f Out(Anchor.X - Crown.Center.X, Anchor.Y - Crown.Center.Y, 0.f);
		Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector3f(Jitter.X, Jitter.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector));
		const float Height = Crown.HeightShare(Anchor);
		const FVector3f Up = FVector3f::UpVector;
		const FVector3f Turn(Random.VRand());
		// Each spray faces out of the crown's surface where it reaches (so the crown is full seen from any side) and
		// grows along that surface: up it for most, down it for hanging sprays, turned some way either side.
		const FVector3f Surface = Spot.Surface.IsNearlyZero() ? (Out + Up * 0.5f).GetSafeNormal() : Spot.Surface;
		FVector3f Uphill = Up - Surface * FVector3f::DotProduct(Up, Surface);
		Uphill = Uphill.SizeSquared() > 0.04f ? Uphill.GetSafeNormal() : (Spot.Direction - Surface * FVector3f::DotProduct(Spot.Direction, Surface)).GetSafeNormal(UE_SMALL_NUMBER, Out);
		const FVector3f Across = FVector3f::CrossProduct(Surface, Uphill);
		float Swing = Random.FRandRange(-1.2f, 1.2f);
		float Lift = 0.3f;
		if (Recipe.Mode == ECardMode::Hanging)
		{
			Uphill = -Uphill;
			Swing *= 0.45f;
			Lift = 0.15f;
		}
		else if (Recipe.Mode == ECardMode::Pad)
		{
			Lift = 0.2f;
		}
		FVector3f Axis = (Uphill * FMath::Cos(Swing) + Across * FMath::Sin(Swing) + Surface * Lift + Turn * 0.15f).GetSafeNormal(UE_SMALL_NUMBER, Uphill);
		FVector3f Facing = Surface + Turn * 0.35f;
		Facing = (Facing - Axis * FVector3f::DotProduct(Facing, Axis)).GetSafeNormal(UE_SMALL_NUMBER, Surface);

		FCard Card;
		Card.Anchor = Anchor;
		Card.Axis = Axis;
		Card.Normal = Facing;
		Card.Size = Recipe.CardSize * Random.FRandRange(0.82f, 1.18f);
		Card.bMirror = Random.FRand() < 0.5f;
		Card.Cell = Random.FRand() < Recipe.AltShare ? Recipe.AltCell : Recipe.Cell;
		// Dark deep in the crown and low down, light on its outside and top.
		const float Outer = FMath::Clamp(Crown.Inside(Anchor), 0.f, 1.f);
		const float Light = FMath::Clamp(0.1f + 0.6f * Outer + 0.35f * Height + Random.FRandRange(-0.06f, 0.06f), 0.f, 1.f);
		const float Shade = FMath::Lerp(Recipe.InnerShade, 1.f, Light);
		const float Hue = Random.FRandRange(-1.f, 1.f);
		const FLinearColor& Tint = Recipe.LeafTint;
		const FLinearColor& Jitters = Recipe.LeafJitter;
		Card.Color = FLinearColor(Tint.R * (1.f + Hue * Jitters.R) * Shade, Tint.G * (1.f + Hue * Jitters.G) * Shade, Tint.B * (1.f + Hue * Jitters.B) * Shade, 1.f);
		const float Spread = FVector2f(Anchor.X - Crown.Center.X, Anchor.Y - Crown.Center.Y).Size() / FMath::Max(Crown.Radius, 1.f);
		Card.Wind = Recipe.Wind * FMath::Clamp(FMath::Max(Spot.Wind, 0.45f + 0.55f * Spread), 0.f, 1.f);
		return Card;
	}

	/**
	 * Where the sprays should reach: spread evenly over the crown's envelope (directions from its middle in every
	 * direction alike, most near its surface, the rest inside it) or, for a pine, over flat cloud pads at the end of
	 * each branch and on top of the leader.
	 */
	struct FCardTarget
	{
		FVector3f Point;
		FVector3f Surface;
	};

	TArray<FCardTarget> CardTargets(const FSkeleton& Tree, const FTreeRecipe& Recipe, FRandomStream& Random)
	{
		TArray<FCardTarget> Targets;
		const FEnvelope& Crown = Recipe.Envelope;
		if (Recipe.Mode == ECardMode::Pad)
		{
			struct FPad
			{
				FVector3f Center;
				float Radius;
			};
			TArray<FPad> Pads;
			float Total = 0.f;
			for (const FStem& Stem : Tree.Stems)
			{
				if ((Stem.Level == 1 && !Stem.bBuried) || (Stem.Level == 0 && Recipe.bExcurrent))
				{
					const float Radius = FMath::Clamp(Stem.Length() * 0.55f, 110.f, 200.f);
					Pads.Add({ Stem.At(1.f) + FVector3f(0.f, 0.f, 25.f), Radius });
					Total += Radius * Radius;
				}
			}
			for (const FPad& Pad : Pads)
			{
				const int32 Count = FMath::Max(3, FMath::RoundToInt(Recipe.Cards * Pad.Radius * Pad.Radius / FMath::Max(Total, 1.f)));
				for (int32 Index = 0; Index < Count; ++Index)
				{
					FVector3f Direction(Random.VRand());
					Direction.Z = FMath::Max(Direction.Z, -0.25f);
					const float Reach = FMath::Sqrt(Random.FRandRange(0.25f, 1.f));
					const FVector3f Surface = FVector3f(Direction.X, Direction.Y, Direction.Z / 0.38f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
					Targets.Add({ Pad.Center + FVector3f(Direction.X * Pad.Radius, Direction.Y * Pad.Radius, Direction.Z * Pad.Radius * 0.38f) * Reach, Surface });
				}
			}
			return Targets;
		}
		const FVector3f Middle(Crown.Center.X, Crown.Center.Y, FMath::Lerp(Crown.Bottom, Crown.Top, Crown.WidestAt));
		const int32 Shell = Recipe.Cards * 4 / 5;
		const float Height = Crown.Top - Crown.Bottom;
		if (Height > 2.6f * Crown.Radius)
		{
			// A tall column (mast tree): spread by height, weighted by the column's width there, so its top is as
			// full as its middle (directions from one point would leave the top bare).
			for (int32 Index = 0; Index < Recipe.Cards; ++Index)
			{
				float H = 0.f;
				float Azimuth = 0.f;
				float R = 0.f;
				for (int32 Try = 0; Try < 16; ++Try)
				{
					H = Random.FRandRange(0.02f, 0.98f);
					Azimuth = Random.FRandRange(0.f, 2.f * PI);
					R = Crown.RadiusAt(H, Azimuth);
					if (Random.FRand() * Crown.Radius * 1.15f <= R + Crown.Radius * 0.25f)
					{
						break;
					}
				}
				const FVector3f Out(FMath::Cos(Azimuth), FMath::Sin(Azimuth) * Crown.Squash, 0.f);
				const float Reach = Index < Shell ? Random.FRandRange(0.72f, 1.f) : Random.FRandRange(0.2f, 0.72f);
				const float Slope = (Crown.RadiusAt(FMath::Min(H + 0.02f, 1.f), Azimuth) - Crown.RadiusAt(FMath::Max(H - 0.02f, 0.f), Azimuth)) / (0.04f * Height);
				const FVector3f Surface = (Out - FVector3f::UpVector * Slope).GetSafeNormal(UE_SMALL_NUMBER, Out);
				Targets.Add({ FVector3f(Crown.Center.X, Crown.Center.Y, Crown.Bottom + H * Height) + Out * R * Reach, Surface });
			}
			return Targets;
		}
		for (int32 Index = 0; Index < Recipe.Cards; ++Index)
		{
			const FVector3f Direction(Random.VRand());
			const float ToSurface = Crown.DistanceToSurface(Middle, Direction);
			const float Reach = Index < Shell ? Random.FRandRange(0.72f, 1.f) : Random.FRandRange(0.2f, 0.72f);
			// The envelope's normal there, from its proportions (wide crowns face up more than out on top).
			const FVector3f Radii(Crown.Radius, Crown.Radius * Crown.Squash, FMath::Max(Crown.Top - Crown.Bottom, 1.f) * 0.5f);
			const FVector3f Surface = (Direction / (Radii * Radii) * (Radii.X * Radii.X)).GetSafeNormal(UE_SMALL_NUMBER, Direction);
			Targets.Add({ Middle + Direction * ToSurface * Reach, Surface });
		}
		return Targets;
	}

	/**
	 * The full set of cards: one reaching toward each target from the nearest leafy branch (its anchor at most half a
	 * card from the wood), so the crown is evenly full and every spray still grows out of a branch.
	 */
	TArray<FCard> PlaceCards(const FSkeleton& Tree, const FTreeRecipe& Recipe)
	{
		FRandomStream Random(Recipe.Seed * 7 + 3);
		const TArray<FCardSpot> Spots = CardSpots(Tree, Recipe);
		TArray<FCard> Cards;
		if (Spots.Num() == 0)
		{
			return Cards;
		}
		const TArray<FCardTarget> Targets = CardTargets(Tree, Recipe, Random);
		for (int32 Index = 0; Index < Targets.Num(); ++Index)
		{
			const FVector3f& Target = Targets[Index].Point;
			int32 Nearest = 0;
			float Best = TNumericLimits<float>::Max();
			for (int32 Spot = 0; Spot < Spots.Num(); ++Spot)
			{
				const float Distance = FVector3f::DistSquared(Spots[Spot].Anchor, Target);
				if (Distance < Best)
				{
					Best = Distance;
					Nearest = Spot;
				}
			}
			const FCardSpot& From = Spots[Nearest];
			const FVector3f Toward = Target - From.Anchor;
			FCardSpot Spot = From;
			Spot.Anchor = From.Anchor + Toward.GetClampedToMaxSize(Recipe.CardSize * 0.55f);
			Spot.Surface = Targets[Index].Surface;
			Spot.Direction = (Toward.GetSafeNormal(UE_SMALL_NUMBER, From.Direction) * 0.7f + From.Direction * 0.3f).GetSafeNormal(UE_SMALL_NUMBER, From.Direction);
			FRandomStream CardRandom(Recipe.Seed * 1009 + Index * 17);
			Cards.Add(MakeCard(Spot, Recipe, CardRandom));
		}
		return Cards;
	}

	/**
	 * Fewer, larger cards for a far LOD: picked evenly over the crown (each the farthest from those already picked,
	 * starting from the highest), grown so they cover as much, and drawn in toward the trunk as they grow.
	 */
	TArray<FCard> ThinCards(const TArray<FCard>& Cards, int32 Count, float Grow, float PullIn)
	{
		TArray<FCard> Out;
		if (Cards.Num() == 0 || Count <= 0)
		{
			return Out;
		}
		TArray<float> Nearest;
		Nearest.Init(TNumericLimits<float>::Max(), Cards.Num());
		int32 Pick = 0;
		for (int32 Index = 1; Index < Cards.Num(); ++Index)
		{
			if (Cards[Index].Anchor.Z > Cards[Pick].Anchor.Z)
			{
				Pick = Index;
			}
		}
		for (int32 Taken = 0; Taken < FMath::Min(Count, Cards.Num()); ++Taken)
		{
			FCard Card = Cards[Pick];
			Card.Anchor -= Card.Axis * Card.Size * PullIn;
			Card.Size *= Grow;
			Out.Add(Card);
			int32 Farthest = 0;
			float Best = -1.f;
			for (int32 Index = 0; Index < Cards.Num(); ++Index)
			{
				Nearest[Index] = FMath::Min(Nearest[Index], FVector3f::DistSquared(Cards[Index].Anchor, Cards[Pick].Anchor));
				if (Nearest[Index] > Best)
				{
					Best = Nearest[Index];
					Farthest = Index;
				}
			}
			Pick = Farthest;
		}
		return Out;
	}

	/**
	 * One spray card cut to its outline, fanned from its middle: cupped along its length and folded along its middle
	 * so it is not a flat plane; normals rounded over the crown (never facing far down), so the crown is lit as one mass.
	 */
	void AddCard(FIronveilMeshBuilder& Mesh, const FCardShape& Shape, const FCard& Card, const FVector3f& LightCenter, const FVector3f& LightRadii)
	{
		constexpr float Cup = 0.16f;
		constexpr float Fold = 0.12f;
		const FVector3f Across = FVector3f::CrossProduct(Card.Axis, Card.Normal) * (Card.bMirror ? -1.f : 1.f);
		auto Place = [&](const FVector2f& Local)
		{
			const FVector3f P = Card.Anchor + Across * (Local.X * Card.Size) + Card.Axis * (Local.Y * Card.Size)
				+ Card.Normal * ((Cup * Local.Y * Local.Y - Fold * FMath::Abs(Local.X)) * Card.Size);
			const FVector3f Round = ((P - LightCenter) / LightRadii).GetSafeNormal(UE_SMALL_NUMBER, Card.Normal);
			const FVector3f Front = FVector3f::DotProduct(Card.Normal, Round) >= 0.f ? Card.Normal : -Card.Normal;
			// Rounded over the crown, and tipped toward the sky so its shaded side still catches some sun (no crown is
			// black on one side).
			FVector3f Normal = FMath::Lerp(Front, Round, 0.72f).GetSafeNormal(UE_SMALL_NUMBER, Front) + FVector3f(0.f, 0.f, 0.4f);
			Normal.Z = FMath::Max(Normal.Z, -0.1f);
			return Mesh.AddVertex(P, Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector), WithWind(Card.Color, Card.Wind), Shape.UV(Local));
		};
		const int32 Middle = Place(Shape.Middle);
		TArray<int32, TInlineAllocator<8>> Ring;
		for (const FVector2f& Point : Shape.Outline)
		{
			Ring.Add(Place(Point));
		}
		for (int32 Index = 0; Index < Ring.Num(); ++Index)
		{
			Mesh.AddTriangle(LeafSection, Middle, Ring[Index], Ring[(Index + 1) % Ring.Num()], Card.Normal);
		}
	}

	void AddCards(FIronveilMeshBuilder& Mesh, const FLeafAtlas& Atlas, const TArray<FCard>& Cards, const FEnvelope& Crown)
	{
		const FVector3f LightCenter(Crown.Center.X, Crown.Center.Y, Crown.Bottom + (Crown.Top - Crown.Bottom) * 0.3f);
		const FVector3f LightRadii(Crown.Radius, Crown.Radius * Crown.Squash, (Crown.Top - Crown.Bottom) * 0.6f);
		for (const FCard& Card : Cards)
		{
			AddCard(Mesh, Atlas.Shape(Card.Cell), Card, LightCenter, LightRadii);
		}
	}

	TArray<FCard> CardsForLOD(const TArray<FCard>& Cards, int32 LOD, int32 FarCards)
	{
		if (LOD == 0)
		{
			return Cards;
		}
		return LOD == 1 ? ThinCards(Cards, Cards.Num() * 2 / 5, 1.55f, 0.15f) : ThinCards(Cards, FarCards, 2.5f, 0.3f);
	}

	void BuildTree(FIronveilMeshBuilder& Mesh, const FTreeRecipe& Recipe, const FLeafAtlas& Atlas, int32 LOD)
	{
		const FSkeleton Tree = GrowTree(Recipe);
		for (const FStem& Stem : Tree.Stems)
		{
			int32 Sides = 0;
			int32 Rings = 0;
			if (StemDetail(Stem, LOD, Sides, Rings))
			{
				AddStemMesh(Mesh, Stem, Sides, Rings, Recipe.BarkTint, BarkTile(Recipe.Bark), Recipe.Bark == EBark::Rough);
			}
		}
		AddCards(Mesh, Atlas, CardsForLOD(PlaceCards(Tree, Recipe), LOD, Recipe.FarCards), Recipe.Envelope);
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Palms and bamboo: their own shapes.

	/**
	 * A coconut palm: a curving, ringed trunk on a swollen base; a crown of fronds in a spiral, the young ones held
	 * up, the old ones arching over and drooping, each a rib with its leaflets hanging either side in a V that deepens
	 * toward the tip; coconuts and frond bases at the crown. The tall one is straighter, with fewer fronds.
	 */
	void BuildPalm(FIronveilMeshBuilder& Mesh, const FLeafAtlas& Atlas, bool bTall, int32 LOD)
	{
		FRandomStream Random(bTall ? 86 : 85);
		const float Height = bTall ? 1500.f : 1200.f;
		const float Curve = bTall ? 60.f : 150.f;
		const FVector3f Base(0.f, 0.f, -30.f);
		const FVector3f Top(Curve, Random.FRandRange(-20.f, 20.f), Height);
		FStem Trunk = MakeStem(Base, FVector3f(Curve * 0.9f / Height, 0.f, 1.f).GetSafeNormal(), Top, FVector3f(-0.08f, 0.f, 1.f).GetSafeNormal(), 21.f, 14.f, 0.012f, Random, 20);
		Trunk.Flare = 0.5f;
		Trunk.FlareLobes = 0;
		Trunk.FlareHeight = 80.f;
		Trunk.WindEnd = 0.3f;
		Trunk.Bumpy = 0.03f;
		Trunk.bGrounded = true;
		const FLinearColor TrunkTint(0.95f, 0.92f, 0.88f);
		AddStemMesh(Mesh, Trunk, LOD == 0 ? 10 : (LOD == 1 ? 7 : 5), LOD == 0 ? 14 : (LOD == 1 ? 6 : 3), TrunkTint, BarkTile(EBark::Palm), false);

		const FVector3f Crown = Top + FVector3f(0.f, 0.f, 10.f);
		const int32 AllFronds = bTall ? 16 : 18;
		const int32 Fronds = LOD == 0 ? AllFronds : (LOD == 1 ? AllFronds * 2 / 3 : AllFronds / 2);
		const int32 Steps = LOD == 0 ? 8 : (LOD == 1 ? 4 : 3);
		const float Start = Random.FRandRange(0.f, 2.f * PI);
		const FVector3f LightCenter = Crown - FVector3f(0.f, 0.f, 120.f);
		for (int32 Frond = 0; Frond < AllFronds; ++Frond)
		{
			FRandomStream FrondRandom(Frond * 31 + (bTall ? 7 : 3));
			// LODs keep every other frond, spread round the crown.
			const bool bShown = LOD == 0 || (LOD == 1 ? Frond % 3 != 2 : Frond % 2 == 0);
			const float Yaw = Start + Frond * GoldenAngle + FrondRandom.FRandRange(-0.15f, 0.15f);
			const float Age = (Frond + 0.5f) / AllFronds;
			if (!bShown)
			{
				continue;
			}
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Out.Y, Out.X, 0.f);
			const float Elevation = FMath::DegreesToRadians(FMath::Lerp(62.f, -18.f, Age) + FrondRandom.FRandRange(-8.f, 8.f));
			const float Length = FMath::Lerp(360.f, 500.f, FMath::Min(Age * 1.6f, 1.f)) * FrondRandom.FRandRange(0.92f, 1.06f);
			const float Droop = FMath::Lerp(0.25f, 0.8f, Age);
			const FVector3f Direction = Out * FMath::Cos(Elevation) + FVector3f::UpVector * FMath::Sin(Elevation);
			const float HalfWidth = FMath::Lerp(80.f, 95.f, Age);
			const FVector3f Root = Crown + Out * 12.f;
			const float Older = Age > 0.85f ? 0.85f : 1.f;
			int32 Previous[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const FVector3f Rib = Root + Direction * Length * T - FVector3f(0.f, 0.f, Droop * Length * T * T * 0.55f);
				const float Fold = FMath::DegreesToRadians(FMath::Lerp(18.f, 48.f, T));
				const float Width = HalfWidth * FMath::Min(T * 3.f + 0.15f, 1.f);
				const FVector3f Left = Rib - Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
				const FVector3f Right = Rib + Across * Width * FMath::Cos(Fold) - FVector3f(0.f, 0.f, Width * FMath::Sin(Fold));
				const float U = FMath::Lerp(Atlas.FrondMin.X, Atlas.FrondMax.X, T);
				const float Shade = FMath::Lerp(0.62f, 1.f, FMath::Clamp(0.4f + 0.5f * T + 0.3f * (1.f - Age), 0.f, 1.f)) * Older;
				const FLinearColor Color = WithWind(FLinearColor(0.95f * Shade, 0.95f * Shade, (Age > 0.85f ? 0.7f : 0.9f) * Shade), 0.35f + 0.65f * T);
				auto Normal = [&](const FVector3f& P) { return FMath::Lerp(FVector3f::UpVector, (P - LightCenter).GetSafeNormal(), 0.6f).GetSafeNormal(); };
				int32 Row[3];
				Row[0] = Mesh.AddVertex(Left, Normal(Left), Color, FVector2f(U, Atlas.FrondMin.Y));
				Row[1] = Mesh.AddVertex(Rib, Normal(Rib), Color, FVector2f(U, (Atlas.FrondMin.Y + Atlas.FrondMax.Y) * 0.5f));
				Row[2] = Mesh.AddVertex(Right, Normal(Right), Color, FVector2f(U, Atlas.FrondMax.Y));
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
		if (LOD == 0)
		{
			for (int32 Nut = 0; Nut < 7; ++Nut)
			{
				const float Yaw = Nut * 0.9f + 0.4f;
				const FVector3f Center = Crown + FVector3f(FMath::Cos(Yaw) * 24.f, FMath::Sin(Yaw) * 24.f, -42.f - (Nut % 3) * 14.f);
				Mesh.AddBlob(BarkSection, Center, FVector3f(12.f, 12.f, 13.f), 1, 0.04f, 900 + Nut, [](const FVector3f&) { return FLinearColor(0.62f, 0.66f, 0.3f, 0.3f); });
			}
		}
	}

	/**
	 * A bamboo clump: culms rising from a tight base and arching out under the weight of their leaves, nodes every
	 * hand's width (in the bark texture), hanging sprays from the upper half and a drooping spray at each tip.
	 */
	void BuildBamboo(FIronveilMeshBuilder& Mesh, const FLeafAtlas& Atlas, int32 LOD)
	{
		FRandomStream Random(74);
		constexpr int32 AllCulms = 16;
		const int32 Culms = LOD == 0 ? AllCulms : (LOD == 1 ? 9 : 5);
		const FCardShape& Spray = Atlas.Shape(ELeafCell::Bamboo);
		const FVector3f LightCenter(0.f, 0.f, 450.f);
		const FVector3f LightRadii(260.f, 260.f, 600.f);
		for (int32 Index = 0; Index < AllCulms; ++Index)
		{
			FRandomStream CulmRandom(Index * 13 + 5);
			const float Yaw = Index * GoldenAngle + CulmRandom.FRandRange(-0.2f, 0.2f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const float Spread = CulmRandom.FRandRange(5.f, 45.f);
			const float Height = CulmRandom.FRandRange(1100.f, 1450.f);
			const float Lean = FMath::DegreesToRadians(CulmRandom.FRandRange(4.f, 14.f));
			const float Arch = CulmRandom.FRandRange(0.24f, 0.42f);
			const float Radius = CulmRandom.FRandRange(4.f, 5.6f);
			const FLinearColor Tints[] = { { 1.f, 1.f, 1.f }, { 1.f, 0.96f, 0.72f }, { 0.86f, 0.9f, 0.86f }, { 0.95f, 0.98f, 0.85f } };
			const FLinearColor Tint = Tints[Index % UE_ARRAY_COUNT(Tints)];
			if (Index >= Culms)
			{
				continue;
			}
			const FVector3f Base = Out * Spread - FVector3f(0.f, 0.f, 20.f);
			const FVector3f StartDirection = FVector3f::UpVector * FMath::Cos(Lean) + Out * FMath::Sin(Lean);
			const FVector3f End = Base + StartDirection * Height * 0.88f + Out * Height * Arch;
			const FVector3f EndDirection = (Out * 0.9f + FVector3f::UpVector * 0.55f).GetSafeNormal();
			FStem Culm = MakeStem(Base, StartDirection, End, EndDirection, Radius, Radius * 0.45f, 0.01f, CulmRandom, 12);
			Culm.WindStart = 0.f;
			Culm.WindEnd = 0.9f;
			Culm.bGrounded = true;
			AddStemMesh(Mesh, Culm, LOD == 0 ? 6 : (LOD == 1 ? 4 : 3), LOD == 0 ? 8 : (LOD == 1 ? 4 : 2), Tint, 1000.f, false);

			const int32 AllSprays = 14;
			for (int32 SprayIndex = 0; SprayIndex < AllSprays; ++SprayIndex)
			{
				const bool bShown = LOD == 0 || (LOD == 1 ? SprayIndex % 2 == 0 : SprayIndex % 3 == 0);
				const float T = SprayIndex == AllSprays - 1 ? 1.f : FMath::Lerp(0.35f, 0.96f, static_cast<float>(SprayIndex) / (AllSprays - 1));
				const float SideYaw = Yaw + (SprayIndex % 2 ? 1.f : -1.f) * CulmRandom.FRandRange(0.8f, 1.6f);
				const FVector3f Side(FMath::Cos(SideYaw), FMath::Sin(SideYaw), 0.f);
				const FVector3f On = Culm.At(T);
				const FVector3f Anchor = On + Side * CulmRandom.FRandRange(25.f, 55.f) + FVector3f(0.f, 0.f, CulmRandom.FRandRange(-10.f, 15.f));
				const FVector3f Turn(CulmRandom.VRand());
				const float Size = 200.f * CulmRandom.FRandRange(0.85f, 1.15f);
				if (!bShown)
				{
					continue;
				}
				if (LOD == 0)
				{
					FStem Branch = MakeStem(On, (Side + FVector3f(0.f, 0.f, 0.3f)).GetSafeNormal(), Anchor, Side, 1.4f, 0.8f, 0.f, CulmRandom, 2);
					Branch.WindStart = Culm.WindAt(T);
					Branch.WindEnd = Culm.WindAt(T) + 0.1f;
					AddStemMesh(Mesh, Branch, 3, 1, Tint, 1000.f, false);
				}
				FCard Card;
				Card.Anchor = Anchor;
				Card.Axis = (-FVector3f::UpVector * 0.8f + Side * 0.5f + Turn * 0.25f).GetSafeNormal();
				Card.Normal = (Side + Turn * 0.6f - Card.Axis * FVector3f::DotProduct(Side + Turn * 0.6f, Card.Axis)).GetSafeNormal(UE_SMALL_NUMBER, Out);
				Card.Size = LOD == 0 ? Size : (LOD == 1 ? Size * 1.4f : Size * 2.f);
				Card.bMirror = SprayIndex % 2 == 0;
				Card.Cell = ELeafCell::Bamboo;
				const float Shade = FMath::Lerp(0.6f, 1.f, T);
				Card.Color = FLinearColor(0.95f * Shade * Tint.R, 0.95f * Shade * Tint.G, 0.95f * Shade * FMath::Min(Tint.B + 0.1f, 1.f), 1.f);
				Card.Wind = FMath::Clamp(0.5f + 0.5f * T, 0.f, 1.f);
				AddCard(Mesh, Spray, Card, LightCenter, LightRadii);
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
	 * Mango: a short, stout, flared trunk forking low into a few thick limbs that divide again and again into a
	 * dense, dark, rounded dome, full down its sides; glossy leaf rosettes, some with a bronze flush.
	 */
	FTreeRecipe Mango(float Size, int32 Seed)
	{
		FTreeRecipe Recipe;
		Recipe.Seed = Seed;
		Recipe.TrunkHeight = 420.f * Size;
		Recipe.TrunkRadius = 46.f * Size;
		Recipe.TrunkTip = 0.7f;
		Recipe.Lean = 0.04f;
		Recipe.Sinuous = 0.05f;
		Recipe.Flare = 0.5f;
		Recipe.FlareLobes = 5;
		Recipe.FlareHeight = 110.f;
		Recipe.Envelope.Bottom = 400.f * Size;
		Recipe.Envelope.Top = 1500.f * Size;
		Recipe.Envelope.Radius = 540.f * Size;
		Recipe.Envelope.WidestAt = 0.42f;
		Recipe.Envelope.Lower = 0.35f;
		Recipe.Envelope.Upper = 0.55f;
		Recipe.Envelope.Lumps = 0.12f;
		Recipe.Envelope.Phase = Seed * 1.3f;
		Recipe.Levels = {
			Level(5, { 0.84f, 1.f }, { 30.f, 55.f }, { 0.5f, 0.7f }, 3.f, 0.62f, 0.35f, 0.25f, 0.6f, 0.f, 0.07f),
			Level(4, { 0.3f, 1.f }, { 30.f, 55.f }, { 0.75f, 0.95f }, 0.9f, 0.55f, 0.3f, 0.1f, 0.4f, 0.f, 0.08f),
			Level(3, { 0.35f, 1.f }, { 30.f, 60.f }, { 0.85f, 1.05f }, 0.6f, 0.6f, 0.4f, 0.05f, 0.3f, 0.f, 0.1f) };
		Recipe.Cell = ELeafCell::MangoA;
		Recipe.AltCell = ELeafCell::MangoB;
		Recipe.AltShare = 0.1f;
		Recipe.LeafTint = FLinearColor(0.85f, 0.85f, 0.85f);
		Recipe.Cards = FMath::RoundToInt(270 * Size * Size);
		Recipe.CardSize = 200.f * FMath::Sqrt(Size);
		Recipe.FarCards = 24;
		Recipe.InnerShade = 0.55f;
		Recipe.Bark = EBark::Rough;
		Recipe.BarkTint = FLinearColor(0.9f, 0.84f, 0.76f);
		return Recipe;
	}

	/**
	 * Rain tree: a massive trunk branching low into great limbs that spread out nearly level and turn up at their
	 * ends, under a wide umbrella of fine, feathery leaves, flat beneath and domed on top.
	 */
	FTreeRecipe Rain(float Size, int32 Seed)
	{
		FTreeRecipe Recipe;
		Recipe.Seed = Seed;
		Recipe.TrunkHeight = 480.f * Size;
		Recipe.TrunkRadius = 60.f * Size;
		Recipe.TrunkTip = 0.7f;
		Recipe.Lean = 0.03f;
		Recipe.Sinuous = 0.04f;
		Recipe.Flare = 0.55f;
		Recipe.FlareLobes = 6;
		Recipe.FlareHeight = 140.f;
		Recipe.Envelope.Bottom = 750.f * Size;
		Recipe.Envelope.Top = 1700.f * Size;
		Recipe.Envelope.Radius = 830.f * Size;
		Recipe.Envelope.WidestAt = 0.3f;
		Recipe.Envelope.Lower = 0.18f;
		Recipe.Envelope.Upper = 0.4f;
		Recipe.Envelope.Lumps = 0.1f;
		Recipe.Envelope.Phase = Seed * 1.7f;
		Recipe.Levels = {
			Level(6, { 0.85f, 1.f }, { 50.f, 72.f }, { 0.55f, 0.72f }, 3.5f, 0.58f, 0.35f, 0.45f, 0.8f, 0.2f, 0.06f),
			Level(5, { 0.25f, 1.f }, { 25.f, 50.f }, { 0.8f, 1.f }, 0.75f, 0.55f, 0.3f, 0.25f, 0.5f, 0.15f, 0.08f),
			Level(3, { 0.4f, 1.f }, { 25.f, 55.f }, { 0.85f, 1.05f }, 0.55f, 0.6f, 0.4f, 0.15f, 0.3f, 0.f, 0.1f) };
		Recipe.Cell = ELeafCell::RainA;
		Recipe.AltCell = ELeafCell::RainB;
		Recipe.AltShare = 0.35f;
		Recipe.Cards = FMath::RoundToInt(250 * Size * Size);
		Recipe.CardSize = 240.f * FMath::Sqrt(Size);
		Recipe.FarCards = 26;
		Recipe.InnerShade = 0.6f;
		Recipe.Bark = EBark::Rough;
		Recipe.BarkTint = FLinearColor(0.85f, 0.8f, 0.74f);
		return Recipe;
	}

	/**
	 * Mast tree: a straight leader to the very top with short branches all the way up drooping under curtains of
	 * long, wavy, hanging leaves: a narrow column, widest low down, tapering to a point.
	 */
	FTreeRecipe Mast(float Size, int32 Seed)
	{
		FTreeRecipe Recipe;
		Recipe.Seed = Seed;
		Recipe.bExcurrent = true;
		Recipe.TrunkHeight = 1900.f * Size;
		Recipe.TrunkRadius = 34.f * Size;
		Recipe.TrunkTip = 0.12f;
		Recipe.Lean = 0.01f;
		Recipe.Sinuous = 0.015f;
		Recipe.Flare = 0.25f;
		Recipe.FlareLobes = 4;
		Recipe.FlareHeight = 80.f;
		Recipe.Envelope.Bottom = 180.f * Size;
		Recipe.Envelope.Top = 1980.f * Size;
		Recipe.Envelope.Radius = 200.f * Size;
		Recipe.Envelope.WidestAt = 0.22f;
		Recipe.Envelope.Lower = 0.4f;
		Recipe.Envelope.Upper = 1.1f;
		Recipe.Envelope.Lumps = 0.06f;
		Recipe.Envelope.Phase = Seed * 0.9f;
		Recipe.Levels = {
			Level(FMath::RoundToInt(38 * Size), { 0.06f, 0.97f }, { 70.f, 100.f }, { 0.8f, 1.f }, 0.3f, 0.25f, 0.3f, -0.5f, 0.f, 0.f, 0.08f),
			Level(2, { 0.4f, 1.f }, { 30.f, 50.f }, { 0.9f, 1.05f }, 0.6f, 0.6f, 0.35f, -0.6f, 0.2f, 0.f, 0.08f) };
		Recipe.Cell = ELeafCell::Mast;
		Recipe.Mode = ECardMode::Hanging;
		Recipe.CardLevel = 1;
		Recipe.Cards = FMath::RoundToInt(230 * Size);
		Recipe.TrunkCards = 0.12f;
		Recipe.CardSize = 150.f * FMath::Sqrt(Size);
		Recipe.FarCards = 22;
		Recipe.InnerShade = 0.6f;
		Recipe.Bark = EBark::Smooth;
		Recipe.BarkTint = FLinearColor(0.85f, 0.8f, 0.75f);
		return Recipe;
	}

	/** Cherry in blossom: a short trunk spreading into a wide, flat-topped vase of pink flowering sprays. */
	FTreeRecipe Cherry()
	{
		FTreeRecipe Recipe;
		Recipe.Seed = 21;
		Recipe.TrunkHeight = 300.f;
		Recipe.TrunkRadius = 28.f;
		Recipe.TrunkTip = 0.7f;
		Recipe.Lean = 0.06f;
		Recipe.Sinuous = 0.08f;
		Recipe.Flare = 0.25f;
		Recipe.FlareLobes = 4;
		Recipe.Envelope.Bottom = 320.f;
		Recipe.Envelope.Top = 940.f;
		Recipe.Envelope.Radius = 430.f;
		Recipe.Envelope.WidestAt = 0.55f;
		Recipe.Envelope.Lower = 0.4f;
		Recipe.Envelope.Upper = 0.4f;
		Recipe.Envelope.Lumps = 0.14f;
		Recipe.Envelope.Phase = 2.1f;
		Recipe.Levels = {
			Level(5, { 0.8f, 1.f }, { 40.f, 65.f }, { 0.55f, 0.75f }, 3.5f, 0.6f, 0.35f, 0.3f, 0.7f, 0.f, 0.1f),
			Level(4, { 0.3f, 1.f }, { 30.f, 55.f }, { 0.8f, 1.f }, 0.8f, 0.55f, 0.3f, 0.15f, 0.4f, 0.f, 0.1f),
			Level(3, { 0.35f, 1.f }, { 30.f, 60.f }, { 0.85f, 1.05f }, 0.55f, 0.6f, 0.4f, 0.1f, 0.3f, 0.f, 0.1f) };
		Recipe.Cell = ELeafCell::Blossom;
		Recipe.Cards = 230;
		Recipe.CardSize = 150.f;
		Recipe.LeafTint = FLinearColor(1.f, 0.56f, 0.6f);
		Recipe.LeafJitter = FLinearColor(0.f, 0.12f, 0.08f);
		Recipe.InnerShade = 0.65f;
		Recipe.Bark = EBark::Smooth;
		Recipe.BarkTint = FLinearColor(0.72f, 0.52f, 0.46f);
		return Recipe;
	}

	/** Japanese maple: several sinuous stems from the ground, level layered branches, a rounded crown of red leaves. */
	FTreeRecipe Maple()
	{
		FTreeRecipe Recipe;
		Recipe.Seed = 23;
		Recipe.Stems = 3;
		Recipe.StemSpread = 18.f;
		Recipe.TrunkHeight = 270.f;
		Recipe.TrunkRadius = 17.f;
		Recipe.TrunkTip = 0.7f;
		Recipe.Lean = 0.f;
		Recipe.Sinuous = 0.12f;
		Recipe.Flare = 0.2f;
		Recipe.FlareLobes = 3;
		Recipe.Envelope.Bottom = 290.f;
		Recipe.Envelope.Top = 930.f;
		Recipe.Envelope.Radius = 360.f;
		Recipe.Envelope.WidestAt = 0.5f;
		Recipe.Envelope.Lower = 0.45f;
		Recipe.Envelope.Upper = 0.5f;
		Recipe.Envelope.Lumps = 0.15f;
		Recipe.Envelope.Phase = 0.7f;
		Recipe.Levels = {
			Level(3, { 0.7f, 1.f }, { 25.f, 50.f }, { 0.6f, 0.8f }, 3.f, 0.65f, 0.35f, 0.2f, 0.6f, 0.f, 0.12f),
			Level(4, { 0.3f, 1.f }, { 40.f, 70.f }, { 0.8f, 1.f }, 0.8f, 0.55f, 0.3f, 0.05f, 0.3f, 0.35f, 0.1f),
			Level(3, { 0.35f, 1.f }, { 35.f, 65.f }, { 0.85f, 1.05f }, 0.55f, 0.6f, 0.4f, 0.f, 0.3f, 0.4f, 0.1f) };
		Recipe.Cell = ELeafCell::Maple;
		Recipe.Cards = 220;
		Recipe.CardSize = 130.f;
		Recipe.LeafTint = FLinearColor(1.f, 0.3f, 0.12f);
		Recipe.LeafJitter = FLinearColor(0.f, 0.6f, 0.2f);
		Recipe.InnerShade = 0.6f;
		Recipe.Bark = EBark::Smooth;
		Recipe.BarkTint = FLinearColor(0.72f, 0.72f, 0.66f);
		return Recipe;
	}

	/**
	 * Black pine grown tall: a straight trunk to the top, tiers of level branches all the way up (longest low down),
	 * each ending in a dense, flat pad of dark needles, the tiers drawing in to a point: a layered conifer you can see
	 * under and shoot past between the tiers.
	 */
	FTreeRecipe Pine()
	{
		FTreeRecipe Recipe;
		Recipe.Seed = 25;
		Recipe.bExcurrent = true;
		Recipe.TrunkHeight = 1450.f;
		Recipe.TrunkRadius = 38.f;
		Recipe.TrunkTip = 0.12f;
		Recipe.Lean = 0.05f;
		Recipe.Sinuous = 0.04f;
		Recipe.Flare = 0.3f;
		Recipe.FlareLobes = 5;
		Recipe.Envelope.Bottom = 350.f;
		Recipe.Envelope.Top = 1500.f;
		Recipe.Envelope.Radius = 400.f;
		Recipe.Envelope.WidestAt = 0.25f;
		Recipe.Envelope.Lower = 0.3f;
		Recipe.Envelope.Upper = 0.9f;
		Recipe.Envelope.Lumps = 0.2f;
		Recipe.Envelope.Phase = 1.9f;
		Recipe.Levels = {
			Level(16, { 0.22f, 0.95f }, { 75.f, 100.f }, { 0.8f, 1.f }, 0.35f, 0.3f, 0.3f, 0.15f, 0.3f, 0.6f, 0.1f),
			Level(4, { 0.4f, 1.f }, { 35.f, 65.f }, { 0.9f, 1.05f }, 0.4f, 0.6f, 0.4f, 0.1f, 0.3f, 0.7f, 0.1f) };
		Recipe.Cell = ELeafCell::PineTuft;
		Recipe.Mode = ECardMode::Pad;
		Recipe.Cards = 380;
		Recipe.TrunkCards = 0.9f;
		Recipe.LimbCards = 0.4f;
		Recipe.CardSize = 150.f;
		Recipe.FarCards = 26;
		Recipe.InnerShade = 0.6f;
		Recipe.LeafJitter = FLinearColor(0.08f, 0.05f, 0.f);
		Recipe.Bark = EBark::Plated;
		return Recipe;
	}

	/** Mangrove: a short trunk on arching prop roots under a low, dense, rounded crown of leathery leaves. */
	FTreeRecipe Mangrove()
	{
		FTreeRecipe Recipe;
		Recipe.Seed = 41;
		Recipe.TrunkHeight = 480.f;
		Recipe.TrunkRadius = 22.f;
		Recipe.TrunkTip = 0.7f;
		Recipe.Lean = 0.05f;
		Recipe.Flare = 0.f;
		Recipe.PropRoots = 9;
		Recipe.Envelope.Bottom = 380.f;
		Recipe.Envelope.Top = 850.f;
		Recipe.Envelope.Radius = 225.f;
		Recipe.Envelope.WidestAt = 0.4f;
		Recipe.Envelope.Lower = 0.35f;
		Recipe.Envelope.Upper = 0.5f;
		Recipe.Envelope.Lumps = 0.15f;
		Recipe.Envelope.Phase = 0.4f;
		Recipe.Levels = {
			Level(4, { 0.8f, 1.f }, { 35.f, 60.f }, { 0.55f, 0.75f }, 3.f, 0.6f, 0.35f, 0.2f, 0.6f, 0.f, 0.08f),
			Level(4, { 0.3f, 1.f }, { 30.f, 60.f }, { 0.85f, 1.05f }, 0.8f, 0.55f, 0.35f, 0.1f, 0.4f, 0.f, 0.1f) };
		Recipe.Cell = ELeafCell::Mangrove;
		Recipe.Cards = 130;
		Recipe.CardSize = 130.f;
		Recipe.FarCards = 18;
		Recipe.InnerShade = 0.55f;
		Recipe.Wind = 0.7f;
		Recipe.Bark = EBark::Rough;
		Recipe.BarkTint = FLinearColor(1.f, 0.95f, 0.9f);
		return Recipe;
	}

	/**
	 * A bush: stems fanning from the ground under a dense, rounded mass of small leaves reaching down its sides; the
	 * wide one lower, broader and lobed, with red ixora flowers. Bushes never sway (no wind weight anywhere), so they
	 * stand still however a player moves round or through them.
	 */
	FTreeRecipe Bush(bool bWide)
	{
		FTreeRecipe Recipe;
		Recipe.Seed = bWide ? 53 : 52;
		Recipe.Stems = bWide ? 6 : 5;
		Recipe.StemSpread = 40.f;
		Recipe.TrunkHeight = bWide ? 55.f : 60.f;
		Recipe.TrunkRadius = 3.5f;
		Recipe.TrunkTip = 0.6f;
		Recipe.Lean = 0.f;
		Recipe.Sinuous = 0.08f;
		Recipe.Flare = 0.f;
		Recipe.Envelope.Bottom = 5.f;
		Recipe.Envelope.Top = bWide ? 90.f : 115.f;
		Recipe.Envelope.Radius = bWide ? 75.f : 50.f;
		Recipe.Envelope.Squash = bWide ? 0.8f : 0.92f;
		Recipe.Envelope.WidestAt = 0.45f;
		Recipe.Envelope.Lower = 0.3f;
		Recipe.Envelope.Upper = 0.5f;
		Recipe.Envelope.Lumps = bWide ? 0.25f : 0.12f;
		Recipe.Envelope.Phase = bWide ? 2.4f : 1.1f;
		Recipe.Levels = { Level(3, { 0.5f, 1.f }, { 20.f, 45.f }, { 0.8f, 1.f }, 2.f, 0.7f, 0.4f, 0.1f, 0.5f, 0.f, 0.1f) };
		Recipe.Cell = ELeafCell::Bush;
		Recipe.AltCell = ELeafCell::BushFlower;
		Recipe.AltShare = bWide ? 0.35f : 0.f;
		Recipe.CardLevel = 1;
		Recipe.Cards = bWide ? 80 : 60;
		Recipe.LimbCards = 0.3f;
		Recipe.CardSize = bWide ? 90.f : 85.f;
		Recipe.FarCards = 12;
		Recipe.InnerShade = 0.5f;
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
			{ TEXT("Palm"), 512, 8.f, &PalmBark },
			{ TEXT("Bamboo"), 512, 6.f, &BambooBark } };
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
		const TArray<float> TreeLODs = { 1.f, 0.3f, 0.09f };
		// Bushes keep their full build until they are small on screen, so they never change shape near a player.
		const TArray<float> BushLODs = { 1.f, 0.05f, 0.02f };

		// The big trees: three designs (a round mango, a wide rain tree, a tall narrow mast tree), each in two sizes, so
		// no two neighbours look alike in shape or in size.
		Tree(EMapMesh::TreeBroad, TEXT("SM_BD_TreeBroad"), Mango(1.f, 1), TrunkShape(48.f, 480.f), TreeLODs);
		Tree(EMapMesh::TreeBroad2, TEXT("SM_BD_TreeBroad2"), Mango(0.82f, 3), TrunkShape(40.f, 400.f), TreeLODs);
		Tree(EMapMesh::TreeRain, TEXT("SM_BD_TreeRain"), Rain(1.f, 2), TrunkShape(62.f, 560.f), TreeLODs);
		Tree(EMapMesh::TreeRain2, TEXT("SM_BD_TreeRain2"), Rain(0.75f, 6), TrunkShape(46.f, 420.f), TreeLODs);
		Tree(EMapMesh::TreeBroad3, TEXT("SM_BD_TreeBroad3"), Mast(1.f, 5), TrunkShape(34.f, 1700.f), TreeLODs);
		Tree(EMapMesh::TreeColumn2, TEXT("SM_BD_TreeColumn2"), Mast(0.8f, 7), TrunkShape(28.f, 1350.f), TreeLODs);
		// The west island's garden trees.
		Tree(EMapMesh::Cherry, TEXT("SM_BD_Cherry"), Cherry(), TrunkShape(29.f, 340.f), TreeLODs);
		Tree(EMapMesh::Maple, TEXT("SM_BD_Maple"), Maple(), TrunkShape(30.f, 300.f), TreeLODs);
		Tree(EMapMesh::Pine, TEXT("SM_BD_Pine"), Pine(), TrunkShape(40.f, 600.f), TreeLODs);
		Tree(EMapMesh::Mangrove, TEXT("SM_BD_Mangrove"), Mangrove(), TrunkShape(27.f, 450.f), TreeLODs);
		Tree(EMapMesh::Bush, TEXT("SM_BD_Bush"), Bush(false), {}, BushLODs);
		Tree(EMapMesh::Bush2, TEXT("SM_BD_Bush2"), Bush(true), {}, BushLODs);
		Save(EMapMesh::Palm, TEXT("SM_BD_Palm"), EBark::Palm, [&Leaf](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Leaf, false, LOD); }, TrunkShape(22.f, 600.f), TreeLODs);
		Save(EMapMesh::Palm2, TEXT("SM_BD_Palm2"), EBark::Palm, [&Leaf](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPalm(Mesh, Leaf, true, LOD); }, TrunkShape(22.f, 750.f), TreeLODs);
		Save(EMapMesh::Bamboo, TEXT("SM_BD_Bamboo"), EBark::Bamboo, [&Leaf](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildBamboo(Mesh, Leaf, LOD); }, TrunkShape(60.f, 600.f), TreeLODs);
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
	case EMapMesh::TreeRain: return 9.6;
	case EMapMesh::TreeRain2: return 7.2;
	case EMapMesh::Cherry: return 5.2;
	case EMapMesh::Maple: return 4.5;
	case EMapMesh::Pine: return 4.6;
	case EMapMesh::Palm:
	case EMapMesh::Palm2: return 4.5;
	case EMapMesh::Bamboo: return 3.0;
	case EMapMesh::Mangrove: return 3.0;
	default: return 1.0;
	}
}
