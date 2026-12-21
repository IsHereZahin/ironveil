#include "IronveilMapPlantTextures.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

/*
 * Painted the way bark and leaves are in a good game's foliage: the bark from layers of tiling noise and cells shaped
 * after real bark (scales, ridges, plates, papery bands, rings), dark in its cracks, its normal map from the same
 * heights; a broadleaf's leaves as whole clusters, each leaf shaded (midrib, veins, a fold, gloss), gathered in tufts
 * that are light in their middle and dark at their rim, so a crown built from them is full and reads as masses of
 * leaves; a conifer's as boughs of needles on their twigs.
 */
namespace IronveilMapPlantTexturesDetail
{
	using IronveilMapPlantTextures::EBark;
	using IronveilMapPlantTextures::ESheet;
	using IronveilMapPlantTextures::FCardShape;
	using IronveilMapPlantTextures::FSheet;

	/** Where copies of the textures go for review outside the editor. */
	FString ReviewDir()
	{
		return FPaths::ProjectSavedDir() / TEXT("Vegetation");
	}

	void SaveReviewPng(const FString& Name, const TArray<FColor>& Bytes, int32 Width, int32 Height)
	{
		FImageUtils::SaveImageByExtension(*(ReviewDir() / (Name + TEXT(".png"))), FImageView(Bytes.GetData(), Width, Height));
	}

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

	/**
	 * Bark plates: cells laid out CellsX across and CellsY up the tile and found by distance in cell units, so each
	 * plate takes its cell's shape (long plates for a furrowed bark); the distance to its edge is measured in the tile's
	 * own units, the same across and along, so a break across a plate is drawn no wider than a furrow beside it.
	 */
	struct FPlates
	{
		/** How far the point is from its plate's edge (tile units). */
		float Edge = 1.f;
		int32 Id = 0;
		/** Where in its plate the point is, from the plate's middle (cell units). */
		FVector2f Offset = FVector2f::ZeroVector;
		/** 0 near a furrow between plates side by side, 1 near a break across a plate. */
		float Across = 0.f;
	};

	FPlates TilePlates(float U, float V, int32 CellsX, int32 CellsY, int32 Seed)
	{
		const FVector2f Here(U * CellsX, V * CellsY);
		const int32 IX = FMath::FloorToInt(Here.X);
		const int32 IY = FMath::FloorToInt(Here.Y);
		float F1 = 1e9f;
		float F2 = 1e9f;
		FVector2f P1 = Here;
		FVector2f P2 = Here;
		int32 Id = 0;
		for (int32 DY = -2; DY <= 2; ++DY)
		{
			for (int32 DX = -2; DX <= 2; ++DX)
			{
				const int32 CX = IX + DX;
				const int32 CY = IY + DY;
				const int32 WX = WrapIndex(CX, CellsX);
				const int32 WY = WrapIndex(CY, CellsY);
				const FVector2f Point(CX + 0.15f + 0.7f * Hash01(WX, WY, Seed), CY + 0.15f + 0.7f * Hash01(WX, WY, Seed + 7));
				const float Distance = FVector2f::Distance(Here, Point);
				if (Distance < F1)
				{
					F2 = F1;
					P2 = P1;
					F1 = Distance;
					P1 = Point;
					Id = WY * CellsX + WX;
				}
				else if (Distance < F2)
				{
					F2 = Distance;
					P2 = Point;
				}
			}
		}
		// The bisector between the two nearest points is the edge; its distance in cell units, then in tile units (the
		// edge's normal in tile space is the cell-space normal scaled by the cell counts).
		const FVector2f Between = P1 - P2;
		const FVector2f Normal = Between.SizeSquared() > UE_SMALL_NUMBER ? Between.GetSafeNormal() : FVector2f(1.f, 0.f);
		const float ToEdge = FMath::Max(FVector2f::DotProduct(Here - (P1 + P2) * 0.5f, Normal), 0.f);
		FPlates Out;
		Out.Edge = ToEdge / FMath::Max(FVector2f(Normal.X * CellsX, Normal.Y * CellsY).Size(), UE_SMALL_NUMBER);
		Out.Id = Id;
		Out.Offset = Here - P1;
		Out.Across = FMath::Abs(Normal.Y);
		return Out;
	}

	FLinearColor Scaled(const FLinearColor& Color, float Factor)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, Color.A);
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Bark.

	struct FBarkSample
	{
		/** 0 at the bottom of a crack, 1 on the highest plate. */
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
		// Depth is the cracks' depth in pixels of a 1024 texture, so the slopes stay the same at any size.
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

	/**
	 * Bark plates made natural: their outlines wander and fray (warped at two scales, by Warp cells), the fissures
	 * between them open wider here and narrower there along their length, and some close to hairline cracks.
	 */
	struct FBarkPlates
	{
		/** 0 on a plate, 1 at the bottom of a fissure. */
		float Fissure = 0.f;
		/** 0 at a plate's edge, rising to 1 on its crown. */
		float Body = 1.f;
		/** The plate's own random value. */
		float Plate = 0.f;
		FVector2f Offset = FVector2f::ZeroVector;
		float Across = 0.f;
	};

	FBarkPlates RaggedPlates(float U, float V, int32 CellsX, int32 CellsY, int32 Seed, float Width, float Warp)
	{
		const float CellU = 1.f / CellsX;
		const float CellV = 1.f / CellsY;
		const float WarpU = (TileFbm(U, V, 4, 3, 3, Seed + 1) - 0.5f) * Warp * CellU * 2.f + (TileFbm(U, V, CellsX * 3, CellsY * 3, 2, Seed + 2) - 0.5f) * Warp * CellU * 0.7f;
		const float WarpV = (TileFbm(U, V, 3, 4, 3, Seed + 3) - 0.5f) * Warp * CellV * 2.f + (TileFbm(U, V, CellsX * 3, CellsY * 3, 2, Seed + 4) - 0.5f) * Warp * CellV * 0.7f;
		const FPlates Plates = TilePlates(U + WarpU, V + WarpV, CellsX, CellsY, Seed);
		const float Vary = TileFbm(U, V, CellsX * 2, CellsY * 2, 2, Seed + 5);
		const float Open = FMath::SmoothStep(0.3f, 0.55f, TileNoise(U, V, CellsX, CellsY * 2, Seed + 6));
		const float Wide = Width * (0.35f + 1.3f * Vary) * FMath::Lerp(0.3f, 1.f, Open) * (1.f - 0.45f * Plates.Across);
		FBarkPlates Out;
		Out.Fissure = (1.f - FMath::SmoothStep(0.f, Wide, Plates.Edge)) * FMath::Lerp(0.45f, 1.f, Open);
		Out.Body = FMath::SmoothStep(Wide * 0.6f, Wide * 3.f, Plates.Edge);
		Out.Plate = Hash01(Plates.Id, 1, Seed + 7);
		Out.Offset = Plates.Offset;
		Out.Across = Plates.Across;
		return Out;
	}

	/** Fine ridged noise: the rough, flaky surface of a plate. */
	float Flaky(float U, float V, int32 PeriodX, int32 PeriodY, int32 Seed)
	{
		return 1.f - FMath::Abs(2.f * TileFbm(U, V, PeriodX, PeriodY, 3, Seed) - 1.f);
	}

	/**
	 * Furrowed bark, as on a real trunk: ridges that run up it side by side and wander together, with narrow furrows
	 * between them that open and close along their length (so ridges part and join again) but never turn back on
	 * themselves: no cells, no loops. Finer furrows split some ridges; short cracks cut across them here and there,
	 * each ridge cracked at its own heights.
	 */
	struct FBarkRidges
	{
		/** 0 on a ridge, 1 at the bottom of a furrow. */
		float Furrow = 0.f;
		/** 0 beside a furrow, rising to 1 on the ridge's crown. */
		float Body = 1.f;
		/** A crack across a ridge: 0 none, 1 its bottom. */
		float Break = 0.f;
	};

	FBarkRidges Ridged(float U, float V, int32 Across, int32 Along, float Breaks, int32 Seed)
	{
		// The ridges' sideways wander, in ridge widths: slow and large, with a quicker small one on top.
		const float Wander = (TileFbm(U, V, 2, Along, 3, Seed + 1) - 0.5f) * 2.4f + (TileFbm(U, V, 6, Along * 3, 2, Seed + 2) - 0.5f) * 0.8f;
		auto Stripes = [&](float Count, float Shift, float& Edge, int32& Id)
		{
			const float X = U * Count + Wander * Shift;
			const float Whole = FMath::FloorToFloat(X);
			const float Phase = X - Whole;
			Id = WrapIndex(static_cast<int32>(Whole), static_cast<int32>(Count));
			Edge = FMath::Min(Phase, 1.f - Phase);
		};
		float Edge = 0.f;
		int32 Ridge = 0;
		Stripes(static_cast<float>(Across), 1.f, Edge, Ridge);
		const float Width = 0.07f + 0.14f * TileFbm(U, V, Across, Along * 2, 2, Seed + 3);
		const float Open = FMath::SmoothStep(0.34f, 0.52f, TileNoise(U, V, FMath::Max(Across / 2, 2), Along * 2, Seed + 4));
		float FineEdge = 0.f;
		int32 FineRidge = 0;
		Stripes(static_cast<float>(Across * 2), 1.6f, FineEdge, FineRidge);
		const float Split = (1.f - FMath::SmoothStep(0.f, 0.1f, FineEdge)) * FMath::SmoothStep(0.56f, 0.7f, TileNoise(U, V, 5, Along * 2, Seed + 5));
		FBarkRidges Out;
		Out.Furrow = FMath::Max((1.f - FMath::SmoothStep(0.f, Width, Edge)) * FMath::Lerp(0.2f, 1.f, Open), 0.45f * Split);
		Out.Body = FMath::Pow(FMath::SmoothStep(Width * 0.5f, 0.5f, Edge), 0.6f) * (1.f - 0.3f * Split);
		const float Y = V * Along * 5.f + Hash01(Ridge, 0, Seed + 7) + (TileFbm(U, V, Across, 3, 2, Seed + 6) - 0.5f) * 0.6f;
		const float Level = Y - FMath::FloorToFloat(Y);
		Out.Break = (1.f - FMath::SmoothStep(0.f, 0.05f, FMath::Min(Level, 1.f - Level))) * Breaks * Out.Body
			* FMath::SmoothStep(0.52f, 0.66f, TileNoise(U, V, Across, Along * 4, Seed + 8));
		return Out;
	}

	FBarkSample RidgedBark(float U, float V, const FBarkRidges& Ridges, const FLinearColor& Dark, const FLinearColor& Light, int32 Seed)
	{
		const float Fibres = TileFbm(U, V, 96, 9, 3, Seed + 6);
		const float Flakes = Flaky(U, V, 52, 30, Seed + 7);
		const float Grit = TileNoise(U, V, 200, 200, Seed + 8);
		const float Tone = TileFbm(U, V, 4, 3, 3, Seed + 9);
		const float Deep = FMath::Max(Ridges.Furrow, Ridges.Break * 0.8f);
		FBarkSample Out;
		Out.Height = (1.f - Deep) * (0.3f + 0.4f * Ridges.Body) + 0.12f * Fibres * Ridges.Body + 0.1f * Flakes * Ridges.Body + 0.04f * Grit;
		FLinearColor Color = FMath::Lerp(Dark, Light, FMath::Clamp(0.4f * Ridges.Body + 0.25f * Fibres + 0.2f * Flakes + 0.25f * Tone - 0.05f, 0.f, 1.f));
		// The furrows: warm brown on their sides, near black at the bottom.
		Color = FMath::Lerp(Color, FLinearColor(Dark.R * 0.8f, Dark.G * 0.68f, Dark.B * 0.58f), FMath::SmoothStep(0.f, 0.5f, Deep));
		Color = FMath::Lerp(Color, FLinearColor(0.028f, 0.021f, 0.016f), FMath::SmoothStep(0.5f, 1.f, Deep) * 0.6f);
		const float Lichen = FMath::SmoothStep(0.66f, 0.74f, TileFbm(U, V, 6, 5, 5, Seed + 10)) * FMath::SmoothStep(0.5f, 0.9f, Ridges.Body);
		Color = FMath::Lerp(Color, FMath::Lerp(FLinearColor(0.15f, 0.17f, 0.12f), FLinearColor(0.21f, 0.23f, 0.17f), Grit), Lichen * 0.4f);
		Out.Color = Scaled(Color, 0.88f + 0.24f * Grit);
		Out.Roughness = FMath::Lerp(0.97f, 0.84f, Ridges.Body * (1.f - Deep));
		return Out;
	}

	FBarkSample OakBark(float U, float V)
	{
		// The upright trees: grey-brown, in short thick ridges cut across often, so it breaks into rough blocks.
		return RidgedBark(U, V, Ridged(U, V, 22, 3, 1.f, 103), FLinearColor(0.06f, 0.05f, 0.042f), FLinearColor(0.17f, 0.15f, 0.128f), 103);
	}

	FBarkSample FurrowedBark(float U, float V)
	{
		// The great spreading trees: long heavy ridges and deep furrows, dark brown, seldom cut across.
		return RidgedBark(U, V, Ridged(U, V, 16, 2, 0.4f, 113), FLinearColor(0.052f, 0.04f, 0.031f), FLinearColor(0.155f, 0.128f, 0.1f), 113);
	}

	FBarkSample BirchBark(float U, float V)
	{
		// The slim pale tree: papery off-white bark banded faintly round the stem, crossed by thin dark lenticel lines,
		// broken by rough black scars where branches were shed; a warmer inner bark where a sheet has peeled.
		const float Mottle = TileFbm(U, V, 5, 5, 4, 131);
		const float Bands = TileFbm(U, V, 3, 40, 3, 132);
		const FCells Pores = TileCells(U, V, 7, 30, 134);
		const float Dash = FMath::Sqrt(FMath::Square(Pores.Offset.X / 0.05f) + FMath::Square(Pores.Offset.Y / 0.0035f));
		const float Lenticel = (1.f - FMath::SmoothStep(0.6f, 1.f, Dash)) * (Hash01(Pores.Id, 3, 135) > 0.3f ? 1.f : 0.f);
		const float Rough = Flaky(U, V, 48, 32, 140);
		const FCells Scars = TileCells(U + (TileFbm(U, V, 6, 6, 2, 136) - 0.5f) * 0.05f, V, 3, 4, 137);
		const float ScarShape = FMath::Sqrt(FMath::Square(Scars.Offset.X / 0.09f) + FMath::Square(Scars.Offset.Y / 0.045f)) + 0.35f * (TileFbm(U, V, 24, 24, 3, 138) - 0.5f);
		const float Scar = (1.f - FMath::SmoothStep(0.55f, 1.f, ScarShape)) * (Hash01(Scars.Id, 5, 139) > 0.45f ? 1.f : 0.f);
		const float Peel = FMath::SmoothStep(0.6f, 0.68f, TileFbm(U, V, 4, 9, 4, 141));
		FBarkSample Out;
		Out.Height = 0.55f + 0.05f * Bands - 0.12f * Lenticel - 0.3f * Scar * (0.5f + 0.5f * Rough) + 0.08f * Peel;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.3f, 0.285f, 0.255f), FLinearColor(0.5f, 0.485f, 0.44f), 0.5f * Mottle + 0.5f * Bands);
		Color = FMath::Lerp(Color, FLinearColor(0.36f, 0.27f, 0.19f), Peel * 0.5f);
		Color = FMath::Lerp(Color, FLinearColor(0.05f, 0.042f, 0.036f), Lenticel * 0.85f);
		Color = FMath::Lerp(Color, Scaled(FLinearColor(0.045f, 0.04f, 0.035f), 0.6f + 0.8f * Rough), Scar);
		Out.Color = Color;
		Out.Roughness = 0.62f + 0.3f * Scar + 0.08f * Lenticel;
		return Out;
	}

	FBarkSample PineBark(float U, float V)
	{
		// The pine: rough grey-brown, split by narrow fissures into long thin strips that lift and curl at their edges,
		// flaking, the reddish inner bark showing in the fissures and where flakes have fallen.
		const FBarkPlates Strips = RaggedPlates(U, V, 16, 3, 122, 0.0045f, 0.4f);
		const float Lift = Strips.Body * (1.f - FMath::SmoothStep(0.35f, 0.8f, Strips.Body));
		const float Flakes = Flaky(U, V, 40, 12, 125);
		const float Fallen = FMath::SmoothStep(0.7f, 0.76f, TileFbm(U, V, 10, 6, 4, 127)) * Strips.Body;
		const float Crumbs = TileNoise(U, V, 160, 160, 126);
		FBarkSample Out;
		Out.Height = (1.f - Strips.Fissure) * (0.5f + 0.15f * Strips.Plate + 0.15f * Lift) + 0.1f * Flakes - 0.1f * Fallen + 0.03f * Crumbs;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.1f, 0.086f, 0.073f), FLinearColor(0.21f, 0.185f, 0.158f), 0.4f * Strips.Plate + 0.6f * Flakes);
		Color = FMath::Lerp(Color, FLinearColor(0.2f, 0.11f, 0.07f), Fallen * 0.7f);
		Color = FMath::Lerp(Color, FLinearColor(0.12f, 0.055f, 0.035f), FMath::SmoothStep(0.f, 0.5f, Strips.Fissure) * 0.85f);
		Color = FMath::Lerp(Color, FLinearColor(0.04f, 0.025f, 0.02f), FMath::SmoothStep(0.5f, 1.f, Strips.Fissure));
		Color = FMath::Lerp(Color, Scaled(Color, 1.25f), Lift * 0.5f);
		Out.Color = Scaled(Color, 0.92f + 0.16f * Crumbs);
		Out.Roughness = FMath::Lerp(0.9f, 0.96f, Strips.Fissure);
		return Out;
	}

	/**
	 * The sawn face of a log or a stump, its disc filling the tile: a dark pith; the growth rings, a thin dark band of
	 * late wood each year, wandering a little round the heart; warm heartwood paling to cream sapwood; a thin rim of bark;
	 * drying checks split in from the rim toward the heart; the saw's faint curved scores; all a little greyed by weather.
	 */
	FBarkSample CutWood(float U, float V)
	{
		const float DX = U - 0.5f;
		const float DY = V - 0.5f;
		// Round the disc 0..1, and out from its middle 0 to 1 at the bark's outside.
		const float Around = FMath::Atan2(DY, DX) / (2.f * PI) + 0.5f;
		const float R = FMath::Sqrt(DX * DX + DY * DY) * 2.f;
		const float Wander = (TileNoise(Around, FMath::Min(R, 1.f) * 0.999f, 11, 3, 701) - 0.5f) * 0.06f + (TileNoise(Around, 0.f, 3, 1, 702) - 0.5f) * 0.07f;
		const float Out = R * (1.f + Wander);
		const float Rings = Out * 24.f;
		const float Year = Rings - FMath::FloorToFloat(Rings);
		const float Late = FMath::SmoothStep(0.6f, 0.78f, Year) * (1.f - FMath::SmoothStep(0.86f, 0.97f, Year));
		const float Heart = 1.f - FMath::SmoothStep(0.52f, 0.66f, Out);
		const float Pith = 1.f - FMath::SmoothStep(0.012f, 0.03f, R);
		const float BarkRim = FMath::SmoothStep(0.9f, 0.935f, Out);
		// Drying checks: a few cracks from the rim in toward the heart, each its own length, widening outward.
		float Check = 0.f;
		for (int32 Index = 0; Index < 7; ++Index)
		{
			if (Hash01(Index, 2, 705) < 0.25f)
			{
				continue;
			}
			const float Reach = 0.25f + 0.45f * Hash01(Index, 1, 704);
			const float At = (Index + 0.2f + 0.6f * Hash01(Index, 0, 703)) / 7.f + (TileNoise(Around, R, 1, 6, 706 + Index) - 0.5f) * 0.012f;
			float Off = FMath::Abs(Around - At);
			Off = FMath::Min(Off, 1.f - Off);
			const float Distance = Off * 2.f * PI * R;
			const float Width = 0.003f + 0.016f * FMath::SmoothStep(1.f - Reach, 1.f, R);
			Check = FMath::Max(Check, (1.f - FMath::SmoothStep(Width * 0.4f, Width, Distance)) * FMath::SmoothStep(1.f - Reach, 1.f - Reach + 0.1f, R));
		}
		const float Saw = 0.5f + 0.5f * FMath::Sin(2.f * PI * 64.f * (U + 0.35f * FMath::Square(V - 0.5f)));
		const float Grain = TileFbm(U, V, 48, 48, 3, 707);
		const float Weather = TileFbm(U, V, 4, 4, 3, 708);
		FBarkSample Sample;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.6f, 0.48f, 0.32f), FLinearColor(0.47f, 0.29f, 0.16f), Heart);
		Color = Scaled(Color, 1.f - 0.24f * Late);
		Color = Scaled(Color, 0.92f + 0.14f * Grain - 0.04f * Saw);
		Color = FMath::Lerp(Color, FLinearColor(0.42f, 0.4f, 0.37f), 0.16f + 0.2f * Weather);
		Color = FMath::Lerp(Color, FLinearColor(0.16f, 0.1f, 0.06f), Pith);
		Color = FMath::Lerp(Color, FLinearColor(0.05f, 0.035f, 0.025f), Check);
		Color = FMath::Lerp(Color, FLinearColor(0.13f, 0.095f, 0.07f), BarkRim);
		Sample.Color = Color;
		Sample.Height = 0.6f + 0.05f * Late + 0.03f * Saw + 0.1f * BarkRim - 0.45f * Check - 0.15f * Pith;
		Sample.Roughness = FMath::Lerp(0.84f, 0.95f, FMath::Max(Check, BarkRim));
		return Sample;
	}

	FBarkSample SmoothBark(float U, float V)
	{
		// Shrubs and small trees: smooth grey bark, faintly striped up the stem, small raised lenticels across it, a few
		// shallow cracks where it is old.
		const float Streaks = TileFbm(U, V, 30, 3, 3, 141);
		const float Mottle = TileFbm(U, V, 4, 4, 4, 142);
		const FCells Pores = TileCells(U, V, 9, 26, 143);
		const float Dash = FMath::Sqrt(FMath::Square(Pores.Offset.X / 0.03f) + FMath::Square(Pores.Offset.Y / 0.0045f));
		const float Lenticel = (1.f - FMath::SmoothStep(0.6f, 1.f, Dash)) * (Hash01(Pores.Id, 3, 144) > 0.35f ? 1.f : 0.f);
		// Fine splits up the stem where the bark has stretched, here and there.
		const FPlates Cracks = TilePlates(U + (TileFbm(U, V, 4, 2, 2, 145) - 0.5f) * 0.02f, V, 12, 2, 146);
		const float Crack = (1.f - FMath::SmoothStep(0.f, 0.0018f, Cracks.Edge)) * (1.f - Cracks.Across) * FMath::SmoothStep(0.55f, 0.7f, TileFbm(U, V, 3, 3, 2, 147));
		FBarkSample Out;
		Out.Height = 0.5f + 0.14f * Streaks + 0.3f * Lenticel - 0.3f * Crack + 0.06f * Mottle;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.075f, 0.068f, 0.058f), FLinearColor(0.21f, 0.195f, 0.17f), FMath::Clamp(0.5f * Mottle + 0.5f * Streaks + 0.25f * (TileFbm(U, V, 2, 2, 2, 148) - 0.5f), 0.f, 1.f));
		Color = FMath::Lerp(Color, FLinearColor(0.34f, 0.3f, 0.24f), Lenticel * 0.85f);
		Color = FMath::Lerp(Color, FLinearColor(0.06f, 0.05f, 0.042f), Crack * 0.8f);
		Out.Color = Color;
		Out.Roughness = 0.7f + 0.1f * Streaks + 0.15f * Crack;
		return Out;
	}

	FBarkSample DeadWood(float U, float V)
	{
		// A long-dead tree's wood, the bark fallen away years ago: weathered silver-grey, fine grain running up the stem
		// (U is round it, V up it), darker where rain runs down, and a few long, deep drying checks. No lenticels: those
		// belong to living bark.
		const float Grain = TileFbm(U, V, 64, 2, 3, 721);
		const float Fine = TileFbm(U, V, 160, 4, 2, 722);
		const float Stain = TileFbm(U, V, 6, 2, 3, 723);
		const FPlates Splits = TilePlates(U + (TileFbm(U, V, 3, 2, 2, 724) - 0.5f) * 0.03f, V, 7, 1, 725);
		const float Check = (1.f - FMath::SmoothStep(0.f, 0.004f, Splits.Edge)) * (1.f - Splits.Across) * FMath::SmoothStep(0.45f, 0.6f, TileFbm(U, V, 3, 2, 2, 726));
		FBarkSample Out;
		Out.Height = 0.55f + 0.25f * (Grain - 0.5f) + 0.08f * Fine - 0.5f * Check;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.27f, 0.255f, 0.23f), FLinearColor(0.44f, 0.425f, 0.39f), FMath::Clamp(0.6f * Grain + 0.4f * Fine, 0.f, 1.f));
		Color = FMath::Lerp(Color, FLinearColor(0.17f, 0.15f, 0.125f), FMath::SmoothStep(0.55f, 0.75f, Stain) * 0.5f);
		Color = FMath::Lerp(Color, FLinearColor(0.06f, 0.05f, 0.04f), Check * 0.85f);
		Out.Color = Color;
		Out.Roughness = 0.82f + 0.12f * Check;
		return Out;
	}

	FBarkSample PalmBark(float U, float V)
	{
		// A coconut palm: grey, weathered, ringed by the scars of fallen fronds every few centimetres; each ring a narrow
		// raised lip over a crisp groove, wavy, uneven in spacing; short vertical cracks in the smooth bands between
		// them; browner in the grooves, paler on the lips; some bands browner than others.
		constexpr int32 Rings = 15;
		const float Wave = (TileFbm(U, V, 3, 2, 3, 151) - 0.5f) * 0.9f + (TileFbm(U, V, 9, 4, 2, 152) - 0.5f) * 0.25f;
		const float R = V * Rings + Wave;
		const int32 Ring = FMath::FloorToInt(R);
		const float Phase = R - Ring;
		const int32 RingId = WrapIndex(Ring, Rings);
		const float GrooveWidth = 0.05f + 0.05f * Hash01(RingId, 1, 153);
		const float Groove = 1.f - FMath::SmoothStep(0.f, GrooveWidth, FMath::Min(Phase, 1.f - Phase));
		const float Lip = FMath::Exp(-FMath::Square((Phase - 0.12f) / 0.07f));
		const float X = U * 26.f + (TileFbm(U, V, 4, 8, 2, 155) - 0.5f) * 1.2f;
		const int32 Column = FMath::FloorToInt(X);
		const float Across = X - Column;
		const float CrackLine = 1.f - FMath::SmoothStep(0.f, 0.07f, FMath::Min(Across, 1.f - Across));
		const float Crack = CrackLine * (Hash01(WrapIndex(Column, 26), RingId, 156) > 0.55f ? 1.f : 0.f) * FMath::SmoothStep(0.15f, 0.3f, Phase)
			* (1.f - FMath::SmoothStep(0.75f, 0.9f, Phase));
		const float Mottle = TileFbm(U, V, 5, 5, 4, 157);
		const float Fibre = TileFbm(U, V, 64, 8, 2, 158);
		const float Brown = Hash01(RingId, 2, 159) > 0.7f ? 1.f : 0.f;
		FBarkSample Out;
		Out.Height = 0.55f + 0.2f * Lip - 0.5f * Groove - 0.25f * Crack + 0.06f * Fibre;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.175f, 0.166f, 0.15f), FLinearColor(0.3f, 0.285f, 0.26f), 0.55f * Mottle + 0.45f * Fibre);
		Color = FMath::Lerp(Color, FLinearColor(0.2f, 0.15f, 0.105f), Brown * 0.35f);
		Color = FMath::Lerp(Color, Scaled(Color, 1.15f), Lip * 0.6f);
		Color = FMath::Lerp(Color, FLinearColor(0.07f, 0.058f, 0.046f), FMath::Max(Groove, Crack * 0.8f));
		Out.Color = Color;
		Out.Roughness = 0.84f + 0.1f * Groove;
		return Out;
	}

	FBarkSample BambooCulm(float U, float V)
	{
		// One internode of a bamboo culm: smooth green with fine streaks along it, the node a raised ring near its top
		// with the fallen sheath's scar as a thin line, a band of pale wax just below the node, faint dark specks.
		const float Streaks = TileFbm(U, V, 60, 2, 3, 161);
		const float Node = FMath::Exp(-FMath::Square((V - 0.9f) / 0.014f));
		const float Scar = FMath::Exp(-FMath::Square((V - 0.918f) / 0.009f));
		const float Wax = FMath::SmoothStep(0.7f, 0.85f, V) * (1.f - FMath::SmoothStep(0.86f, 0.885f, V));
		const float Speck = FMath::SmoothStep(0.8f, 0.9f, TileNoise(U, V, 90, 70, 162));
		const float Mottle = TileFbm(U, V, 4, 3, 3, 163);
		FBarkSample Out;
		Out.Height = 0.5f + 0.35f * Node - 0.25f * Scar + 0.03f * Streaks;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.04f, 0.095f, 0.022f), FLinearColor(0.095f, 0.17f, 0.04f), 0.55f * Streaks + 0.45f * Mottle);
		Color = FMath::Lerp(Color, FLinearColor(0.24f, 0.27f, 0.2f), Wax * 0.75f);
		Color = FMath::Lerp(Color, Scaled(Color, 1.12f), Node * 0.5f);
		Color = FMath::Lerp(Color, FLinearColor(0.05f, 0.045f, 0.022f), FMath::Min(Scar * 0.95f + Speck * 0.35f, 1.f));
		Out.Color = Color;
		Out.Roughness = 0.6f + 0.2f * Wax + 0.1f * Speck;
		return Out;
	}

	FBarkSample BananaStem(float U, float V)
	{
		// A banana's pseudostem: the overlapping sheaths of its leaves, their edges running up it as long steps, smooth
		// green-yellow with long dark brown-purple blotches, dry brown strips where the outer sheaths die back.
		const float X = U * 5.f + (TileFbm(U, V, 3, 2, 2, 171) - 0.5f) * 0.6f;
		const float Across = X - FMath::FloorToFloat(X);
		const float Step = FMath::SmoothStep(0.f, 0.035f, Across);
		const float Blotch = FMath::SmoothStep(0.6f, 0.7f, TileFbm(U, V, 14, 3, 4, 172));
		const float Dry = FMath::SmoothStep(0.64f, 0.72f, TileFbm(U, V, 7, 2, 3, 173)) * FMath::SmoothStep(0.55f, 0.95f, Across);
		const float Veins = TileFbm(U, V, 90, 3, 2, 174);
		FBarkSample Out;
		Out.Height = 0.3f + 0.4f * Across * Step + 0.05f * Veins - 0.08f * Dry;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.11f, 0.16f, 0.045f), FLinearColor(0.19f, 0.24f, 0.075f), 0.5f * Veins + 0.5f * Across);
		Color = FMath::Lerp(Color, FLinearColor(0.05f, 0.026f, 0.02f), Blotch * 0.85f);
		Color = FMath::Lerp(Color, FLinearColor(0.22f, 0.15f, 0.08f), Dry);
		Color = FMath::Lerp(FLinearColor(0.04f, 0.05f, 0.02f), Color, Step);
		Out.Color = Color;
		Out.Roughness = 0.55f + 0.3f * Dry;
		return Out;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Painting leaves.

	/** Pixels of a canvas, straight alpha, painted leaf over leaf. */
	struct FPaintCanvas
	{
		int32 Width = 0;
		int32 Height = 0;
		TArray<FLinearColor> Pixels;

		FPaintCanvas(int32 InWidth, int32 InHeight) : Width(InWidth), Height(InHeight)
		{
			Pixels.Init(FLinearColor(0.f, 0.f, 0.f, 0.f), Width * Height);
		}

		void Paint(int32 X, int32 Y, const FLinearColor& Color, float Coverage)
		{
			if (X < 0 || Y < 0 || X >= Width || Y >= Height || Coverage <= 0.f)
			{
				return;
			}
			FLinearColor& Pixel = Pixels[Y * Width + X];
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

	/** A tapering line (twigs, stalks, needles), round: lit on one side. */
	void PaintLine(FPaintCanvas& Canvas, const FPixelRect& Clip, const FVector2f& A, const FVector2f& B, float WidthA, float WidthB, const FLinearColor& Color)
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
		/** The margin's undulation. */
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
	void PaintLeaf(FPaintCanvas& Canvas, const FPixelRect& Clip, const FVector2f& Base, float Angle, float Length, float Width, const FLinearColor& Color, const FLeafStyle& Style)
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
					const float Highlight = Style.Gloss * FMath::Exp(-FMath::Square((T - 0.35f) / 0.22f)) * FMath::Pow(FMath::Max(FMath::Sin(PI * U), 0.f), 1.5f);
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
	 * Paints in a spray's own space: X across (-0.5 .. 0.5 of the cell), Y out from the anchor where the spray joins
	 * its twig: up the image for upright sprays, down it for hanging ones. Angles are in that space too (PI/2 points
	 * straight out from the anchor); lengths are shares of the cell.
	 */
	struct FPainter
	{
		FPaintCanvas* Canvas = nullptr;
		FPixelRect Clip;
		FVector2f Anchor = FVector2f::ZeroVector;
		float Scale = 1.f;
		float YSign = -1.f;
		/** How far the spray's space is turned (radians) in its parent's: a spray within a clump. */
		float Turn = 0.f;

		FVector2f Rotated(const FVector2f& P) const
		{
			const float C = FMath::Cos(Turn);
			const float S = FMath::Sin(Turn);
			return FVector2f(P.X * C - P.Y * S, P.X * S + P.Y * C);
		}
		FVector2f Pixel(const FVector2f& P) const
		{
			const FVector2f R = Rotated(P);
			return Anchor + FVector2f(R.X * Scale, R.Y * Scale * YSign);
		}
		float PixelAngle(float Angle) const { return YSign < 0.f ? -(Angle + Turn) : Angle + Turn; }

		/** A painter for a spray joining this one's at Base, growing toward Angle, at Share of this one's size. */
		FPainter Sub(const FVector2f& Base, float Angle, float Share) const
		{
			FPainter Out = *this;
			Out.Anchor = Pixel(Base);
			Out.Scale = Scale * Share;
			Out.Turn = Turn + Angle - 0.5f * PI;
			return Out;
		}

		void Line(const FVector2f& A, const FVector2f& B, float WidthA, float WidthB, const FLinearColor& Color) const
		{
			PaintLine(*Canvas, Clip, Pixel(A), Pixel(B), WidthA * Scale, WidthB * Scale, Color);
		}

		void Leaf(const FVector2f& Base, float Angle, float Length, float Width, const FLinearColor& Color, const FLeafStyle& Style) const
		{
			PaintLeaf(*Canvas, Clip, Pixel(Base), PixelAngle(Angle), Length * Scale, Width * Scale, Color, Style);
		}

		/** A round fruit, bud or flower: Shine 1 lit as a ball from the upper left, 0 flat. */
		void Disc(const FVector2f& Center, float Radius, const FLinearColor& Color, float Shine) const
		{
			const FVector2f C = Pixel(Center);
			const float R = Radius * Scale;
			for (int32 Y = FMath::Max(FMath::FloorToInt(C.Y - R - 1.f), Clip.MinY); Y <= FMath::Min(FMath::CeilToInt(C.Y + R + 1.f), Clip.MaxY - 1); ++Y)
			{
				for (int32 X = FMath::Max(FMath::FloorToInt(C.X - R - 1.f), Clip.MinX); X <= FMath::Min(FMath::CeilToInt(C.X + R + 1.f), Clip.MaxX - 1); ++X)
				{
					const FVector2f Offset = (FVector2f(X + 0.5f, Y + 0.5f) - C) / FMath::Max(R, 0.5f);
					const float Coverage = (1.f - Offset.Size()) * R + 0.5f;
					if (Coverage <= 0.f)
					{
						continue;
					}
					const float Lit = FMath::Clamp(0.5f - 0.5f * (Offset.X * 0.6f + Offset.Y * 0.8f), 0.f, 1.f);
					const float Spot = FMath::Exp(-(FMath::Square(Offset.X + 0.35f) + FMath::Square(Offset.Y + 0.4f)) / 0.04f) * 0.35f * Shine;
					const FLinearColor Shaded = Scaled(Color, FMath::Lerp(1.f, 0.55f + 0.65f * Lit, Shine));
					Canvas->Paint(X, Y, FLinearColor(Shaded.R + Spot, Shaded.G + Spot, Shaded.B + Spot), Coverage);
				}
			}
		}
	};

	/** A colour from Palette by depth (0 deep in the spray, painted first; 1 on top in the light), with some scatter. */
	FLinearColor Pick(const TArray<FLinearColor>& Palette, float Depth, FRandomStream& Random)
	{
		const float At = FMath::Clamp(Depth * (Palette.Num() - 1) + Random.FRandRange(-0.6f, 0.6f), 0.f, Palette.Num() - 1.f);
		const int32 Low = FMath::FloorToInt(At);
		const int32 High = FMath::Min(Low + 1, Palette.Num() - 1);
		return Scaled(FMath::Lerp(Palette[Low], Palette[High], At - Low), Random.FRandRange(0.92f, 1.08f));
	}

	/** A leaf waiting to be painted, so a spray's leaves go on back to front. */
	struct FLeafJob
	{
		FVector2f Base = FVector2f::ZeroVector;
		float Angle = 0.f;
		float Length = 0.f;
		float Width = 0.f;
		float Depth = 0.f;
		float Curl = 0.f;
		FLinearColor Color;
		int32 Style = 0;
	};

	void PaintJobs(const FPainter& Painter, TArray<FLeafJob>& Jobs, const TArray<FLeafStyle>& Styles)
	{
		Jobs.StableSort([](const FLeafJob& A, const FLeafJob& B) { return A.Depth < B.Depth; });
		for (const FLeafJob& Job : Jobs)
		{
			FLeafStyle Style = Styles[FMath::Clamp(Job.Style, 0, Styles.Num() - 1)];
			Style.Curl = Job.Curl;
			Painter.Leaf(Job.Base, Job.Angle, Job.Length, Job.Width, Job.Color, Style);
		}
	}

	/** A gentle curve from Start heading Angle for Length, turning by Turn (radians) along it, in Segments equal steps. */
	TArray<FVector2f> Curve(const FVector2f& Start, float Angle, float Length, float Turn, int32 Segments)
	{
		TArray<FVector2f> Points;
		Points.Add(Start);
		FVector2f At = Start;
		float Heading = Angle - Turn * 0.5f / Segments;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			Heading += Turn / Segments;
			At += Dir2(Heading) * (Length / Segments);
			Points.Add(At);
		}
		return Points;
	}

	/** The point T (0..1) along a curve of equal steps, and its heading there. */
	FVector2f PointOn(const TArray<FVector2f>& Points, float T, float& OutAngle)
	{
		const float F = FMath::Clamp(T, 0.f, 1.f) * (Points.Num() - 1);
		const int32 Index = FMath::Min(FMath::FloorToInt(F), Points.Num() - 2);
		const FVector2f Step = Points[Index + 1] - Points[Index];
		OutAngle = FMath::Atan2(Step.Y, Step.X);
		return FMath::Lerp(Points[Index], Points[Index + 1], F - Index);
	}

	void Twig(const FPainter& Painter, const TArray<FVector2f>& Points, float WidthA, float WidthB, const FLinearColor& Color)
	{
		for (int32 Index = 0; Index + 1 < Points.Num(); ++Index)
		{
			const float T0 = static_cast<float>(Index) / (Points.Num() - 1);
			const float T1 = static_cast<float>(Index + 1) / (Points.Num() - 1);
			Painter.Line(Points[Index], Points[Index + 1], FMath::Lerp(WidthA, WidthB, T0), FMath::Lerp(WidthA, WidthB, T1), Color);
		}
	}

	struct FJobs
	{
		TArray<FLeafJob> List;
		FRandomStream* Random = nullptr;

		void Add(const FVector2f& Base, float Angle, float Length, float Width, float Depth, const FLinearColor& Color, int32 Style = 0, float CurlRange = 0.15f)
		{
			FLeafJob& Job = List.AddDefaulted_GetRef();
			Job.Base = Base;
			Job.Angle = Angle;
			Job.Length = Length;
			Job.Width = Width;
			Job.Depth = Depth;
			Job.Color = Color;
			Job.Style = Style;
			Job.Curl = Random->FRandRange(-CurlRange, CurlRange);
		}
	};

	/** How a clump gathers several of a species' sprays on one card. */
	struct FClump
	{
		int32 Count = 4;
		/** The sprays' size, a share of a single spray's: the card is drawn bigger by as much (FCardShape::LeafScale). */
		float Share = 0.5f;
		/** Upright: the sprays fan this far (radians) either side of the branchlet they grow from, which is Stalk long. */
		float Fan = 1.f;
		float Stalk = 0.2f;
		/** Hanging: the sprays hang straight down from twigs spread this far across and down from the anchor. */
		bool bHanging = false;
		FVector2f Spread = FVector2f(0.15f, 0.2f);
		FLinearColor Wood = FLinearColor(0.08f, 0.07f, 0.05f);
		float WoodWidth = 0.022f;
	};

	/**
	 * A clump (a card about twice a spray's size): a branchlet forking into several of the species' sprays, the side
	 * ones painted first and the middle ones over them, the middle ones a little bigger (nearer the eye): the leaf mass
	 * of several sprays on one card, so a crown is full with few cards. Spray paints spray Index with its painter.
	 */
	void PaintClump(const FPainter& Painter, int32 Seed, const FClump& Clump, TFunctionRef<void(const FPainter&, int32)> Spray)
	{
		FRandomStream Random(Seed);
		struct FPlace
		{
			FVector2f At = FVector2f::ZeroVector;
			float Angle = 0.f;
			float Share = 1.f;
			float Order = 0.f;
		};
		TArray<FPlace> Places;
		if (Clump.bHanging)
		{
			for (int32 Index = 0; Index < Clump.Count; ++Index)
			{
				const float Across = FMath::Lerp(-Clump.Spread.X, Clump.Spread.X, (Index + Random.FRandRange(0.25f, 0.75f)) / Clump.Count);
				const FVector2f At(Across, Random.FRandRange(0.f, Clump.Spread.Y));
				// Twigs out to each hanging spray from the anchor.
				Twig(Painter, Curve(FVector2f::ZeroVector, FMath::Atan2(At.Y, At.X), At.Size(), Random.FRandRange(-0.3f, 0.3f), 3), Clump.WoodWidth, Clump.WoodWidth * 0.6f, Clump.Wood);
				FPlace& Place = Places.AddDefaulted_GetRef();
				Place.At = At;
				Place.Angle = 0.5f * PI + static_cast<float>(Random.FRandRange(-0.1f, 0.1f));
				Place.Share = Clump.Share * static_cast<float>(Random.FRandRange(0.88f, 1.08f));
				Place.Order = Random.FRand();
			}
		}
		else
		{
			const TArray<FVector2f> Branchlet = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.12f, 0.12f), Clump.Stalk, Random.FRandRange(-0.25f, 0.25f), 4);
			Twig(Painter, Branchlet, Clump.WoodWidth, Clump.WoodWidth * 0.6f, Clump.Wood);
			for (int32 Index = 0; Index < Clump.Count; ++Index)
			{
				float Dir = 0.f;
				const float Spread = FMath::Lerp(-Clump.Fan, Clump.Fan, (Index + Random.FRandRange(0.3f, 0.7f)) / Clump.Count);
				const float Middle = 1.f - FMath::Abs(Spread) / FMath::Max(Clump.Fan, 0.01f);
				FPlace& Place = Places.AddDefaulted_GetRef();
				Place.At = PointOn(Branchlet, FMath::Lerp(0.45f, 1.f, Random.FRand() * (1.f - 0.5f * Middle) + 0.5f * Middle), Dir);
				Place.Angle = Dir + Spread;
				Place.Share = Clump.Share * (0.86f + 0.18f * Middle) * static_cast<float>(Random.FRandRange(0.94f, 1.04f));
				Place.Order = Middle + static_cast<float>(Random.FRandRange(-0.2f, 0.2f));
			}
		}
		Places.StableSort([](const FPlace& A, const FPlace& B) { return A.Order < B.Order; });
		for (int32 Index = 0; Index < Places.Num(); ++Index)
		{
			Spray(Painter.Sub(Places[Index].At, Places[Index].Angle, Places[Index].Share), Index);
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The crowns' cards. A broadleaf's card is a whole leafy cluster, the way a game's foliage is built: a branchlet's
	// tufts of leaves filling the card, dense in its middle and ragged at its rim, each tuft lit as a small ball (its
	// middle leaves in front and light, its rim behind and dark), the upper tufts lighter than the lower. A conifer's
	// card is a bough: the twig, its side twigs either side shortening to the tip, all set with needles.

	/** How a broadleaf's cluster is painted. Lengths are shares of the cell. */
	struct FClusterStyle
	{
		/** From deep in the cluster (painted first) to its sunlit top. */
		TArray<FLinearColor> Palette;
		/** A second colour for a share of the leaves: a flush of young growth or a few turning leaves. */
		TArray<FLinearColor> Accent;
		float AccentShare = 0.f;
		FLeafStyle Leaf;
		FVector2f LeafLength = FVector2f(0.075f, 0.095f);
		/** A leaf's width as a share of its length. */
		float LeafWidth = 0.5f;
		int32 Leaves = 330;
		/** The tufts its leaves gather in. */
		int32 Tufts = 11;
		/** The cluster's half width and half height. */
		FVector2f Radii = FVector2f(0.4f, 0.4f);
		/** Lobes round its outline. */
		float Lumps = 0.14f;
		/** 0: each tuft's leaves held out all round it; toward 1: hanging. */
		float Hang = 0.f;
		FLinearColor Wood = FLinearColor(0.07f, 0.055f, 0.04f);
	};

	void PaintCluster(const FPainter& Painter, int32 Seed, const FClusterStyle& Style)
	{
		FRandomStream Random(Seed);
		const FVector2f Center(0.f, 0.49f);
		const float Phase = Random.FRandRange(0.f, 2.f * PI);
		auto Rim = [&](float Angle) { return 1.f + Style.Lumps * (0.6f * FMath::Sin(3.f * Angle + Phase) + 0.4f * FMath::Sin(5.f * Angle + Phase * 1.9f)); };
		const float StemLength = Style.Radii.Y * 1.5f;
		const TArray<FVector2f> Stem = Curve(FVector2f(0.f, 0.03f), 0.5f * PI + Random.FRandRange(-0.15f, 0.15f), StemLength, Random.FRandRange(-0.3f, 0.3f), 6);
		Twig(Painter, Stem, 0.02f, 0.006f, Style.Wood);

		struct FTuft
		{
			FVector2f At = FVector2f::ZeroVector;
			float Radius = 0.1f;
			float Light = 0.5f;
		};
		TArray<FTuft> Tufts;
		for (int32 Index = 0; Index < Style.Tufts; ++Index)
		{
			const float Share = FMath::Sqrt((Index + 0.5f) / Style.Tufts) * 0.78f;
			const float Angle = Index * 2.39996f + Phase;
			FTuft& Tuft = Tufts.AddDefaulted_GetRef();
			Tuft.At = Center + FVector2f(FMath::Cos(Angle) * Style.Radii.X, FMath::Sin(Angle) * Style.Radii.Y) * (Share * Rim(Angle))
				+ FVector2f(Random.FRandRange(-0.02f, 0.02f), Random.FRandRange(-0.02f, 0.02f));
			Tuft.Radius = FMath::Min(Style.Radii.X, Style.Radii.Y) * Random.FRandRange(0.34f, 0.46f);
			// Lit from above: the upper tufts lighter, each a little its own.
			Tuft.Light = FMath::Clamp(0.5f + 0.4f * (Tuft.At.Y - Center.Y) / Style.Radii.Y + Random.FRandRange(-0.2f, 0.2f), 0.f, 1.f);
			float Heading = 0.f;
			const FVector2f From = PointOn(Stem, FMath::Clamp((Tuft.At.Y - 0.03f) / StemLength - 0.15f, 0.05f, 0.95f), Heading);
			Painter.Line(From, Tuft.At, 0.008f, 0.004f, Style.Wood);
		}

		FJobs Jobs;
		Jobs.Random = &Random;
		for (int32 Index = 0; Index < Style.Leaves; ++Index)
		{
			const FTuft& Tuft = Tufts[Index % Tufts.Num()];
			const float Share = FMath::Sqrt(Random.FRand());
			const float Around = Random.FRandRange(0.f, 2.f * PI);
			const FVector2f At = Tuft.At + Dir2(Around) * (Tuft.Radius * Share);
			const FVector2f Offset = (At - Center) / Style.Radii;
			if (Offset.Size() > Rim(FMath::Atan2(Offset.Y, Offset.X)))
			{
				continue;
			}
			const FVector2f Heading = Dir2(Around + Random.FRandRange(-0.5f, 0.5f)) * (1.f - Style.Hang) + FVector2f(Random.FRandRange(-0.35f, 0.35f), -1.f) * Style.Hang;
			// The middle of a tuft is nearest the eye: painted last and lightest.
			const float Front = 1.f - Share;
			const float Depth = FMath::Clamp(0.12f + 0.5f * Tuft.Light + 0.32f * Front + Random.FRandRange(-0.12f, 0.12f), 0.f, 1.f);
			const bool bAccent = Style.Accent.Num() > 0 && Random.FRand() < Style.AccentShare;
			const float Length = Random.FRandRange(Style.LeafLength.X, Style.LeafLength.Y) * (0.85f + 0.15f * Front);
			Jobs.Add(At, FMath::Atan2(Heading.Y, Heading.X), Length, Length * Style.LeafWidth * Random.FRandRange(0.85f, 1.1f), Depth, Pick(bAccent ? Style.Accent : Style.Palette, Depth, Random));
		}
		PaintJobs(Painter, Jobs.List, { Style.Leaf });
	}

	/** How a conifer's bough is painted. Lengths are shares of the cell. */
	struct FBoughStyle
	{
		TArray<FLinearColor> Palette;
		FLinearColor Wood = FLinearColor(0.075f, 0.05f, 0.035f);
		float NeedleLength = 0.045f;
		/** Needles this far apart along every twig, either side of it. */
		float Spacing = 0.0075f;
		int32 SideTwigs = 24;
		/** The longest side twigs' length. */
		float Width = 0.36f;
	};

	/**
	 * A conifer's bough growing from its anchor: the twig, side twigs either side of it (longest a quarter of the way
	 * out, shortening to the tip, the longer ones forked again), every twig set with needles either side, the shaded
	 * twigs painted first and the lit ones over them.
	 */
	void PaintBough(const FPainter& Painter, int32 Seed, const FBoughStyle& Style)
	{
		FRandomStream Random(Seed);
		struct FTwig
		{
			TArray<FVector2f> Points;
			float Length = 0.f;
			float Light = 0.5f;
		};
		TArray<FTwig> Twigs;
		const TArray<FVector2f> Main = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.06f, 0.06f), 0.9f, Random.FRandRange(-0.18f, 0.18f), 10);
		for (int32 Index = 0; Index < Style.SideTwigs; ++Index)
		{
			const float T = 0.06f + 0.88f * (Index + Random.FRandRange(0.2f, 0.8f)) / Style.SideTwigs;
			float Heading = 0.f;
			const FVector2f At = PointOn(Main, T, Heading);
			const float Side = Index % 2 ? 1.f : -1.f;
			const float Profile = T < 0.25f ? FMath::Lerp(0.55f, 1.f, T / 0.25f) : FMath::Lerp(1.f, 0.12f, (T - 0.25f) / 0.75f);
			FTwig& Twig0 = Twigs.AddDefaulted_GetRef();
			Twig0.Length = Style.Width * Profile * Random.FRandRange(0.85f, 1.1f);
			Twig0.Points = Curve(At, Heading + Side * Random.FRandRange(0.85f, 1.05f), Twig0.Length, -Side * Random.FRandRange(0.15f, 0.4f), 4);
			Twig0.Light = FMath::Clamp(Random.FRandRange(0.2f, 0.7f) + 0.25f * T, 0.f, 1.f);
			Twig(Painter, Twig0.Points, 0.008f * Profile + 0.003f, 0.003f, Style.Wood);
			if (Twig0.Length > 0.16f)
			{
				const TArray<FVector2f> Parent = Twig0.Points;
				const float ParentLength = Twig0.Length;
				const float ParentLight = Twig0.Light;
				for (int32 Fork = 0; Fork < 2; ++Fork)
				{
					float ForkHeading = 0.f;
					const FVector2f ForkAt = PointOn(Parent, 0.35f + 0.28f * Fork + Random.FRandRange(-0.05f, 0.05f), ForkHeading);
					FTwig& Sub = Twigs.AddDefaulted_GetRef();
					Sub.Length = ParentLength * Random.FRandRange(0.3f, 0.42f);
					Sub.Points = Curve(ForkAt, ForkHeading + (Fork % 2 ? 1.f : -1.f) * Side * Random.FRandRange(0.55f, 0.8f), Sub.Length, 0.f, 2);
					Sub.Light = FMath::Clamp(ParentLight + Random.FRandRange(-0.15f, 0.15f), 0.f, 1.f);
				}
			}
		}
		Twig(Painter, Main, 0.016f, 0.005f, Style.Wood);
		FTwig& Leader = Twigs.AddDefaulted_GetRef();
		Leader.Points = Main;
		Leader.Length = 0.9f;
		Leader.Light = 0.8f;
		Twigs.StableSort([](const FTwig& A, const FTwig& B) { return A.Light < B.Light; });
		for (const FTwig& Each : Twigs)
		{
			const int32 Count = FMath::Max(2, FMath::RoundToInt(Each.Length / Style.Spacing));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				for (const float Side : { -1.f, 1.f })
				{
					float Heading = 0.f;
					const FVector2f At = PointOn(Each.Points, (Index + Random.FRand()) / Count, Heading);
					const float Angle = Heading + Side * Random.FRandRange(0.5f, 1.f);
					const float Depth = FMath::Clamp(Each.Light + Random.FRandRange(-0.3f, 0.3f), 0.f, 1.f);
					Painter.Line(At, At + Dir2(Angle) * (Style.NeedleLength * Random.FRandRange(0.75f, 1.15f)), 0.0055f, 0.002f, Pick(Style.Palette, Depth, Random));
				}
			}
		}
	}
	/**
	 * Bamboo (card about 70 cm): a thin twig with two or three branchlets, each ending in a fan of long, narrow leaves
	 * drawn out to a fine point, parallel-veined; one cell yellower, as on older culms, and a few leaves dry.
	 */
	void PaintBamboo(const FPainter& Painter, int32 Seed, bool bYellow)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = bYellow
			? TArray<FLinearColor>{ { 0.04f, 0.06f, 0.012f }, { 0.065f, 0.095f, 0.02f }, { 0.1f, 0.14f, 0.03f }, { 0.14f, 0.18f, 0.04f }, { 0.18f, 0.22f, 0.055f } }
			: TArray<FLinearColor>{ { 0.025f, 0.05f, 0.012f }, { 0.04f, 0.08f, 0.018f }, { 0.065f, 0.12f, 0.027f }, { 0.095f, 0.16f, 0.037f }, { 0.13f, 0.2f, 0.05f } };
		FLeafStyle Leaf;
		Leaf.WidestAt = 0.22f;
		Leaf.BaseShape = 0.45f;
		Leaf.TipShape = 1.7f;
		Leaf.Fold = 0.3f;
		Leaf.Rib = 0.16f;
		Leaf.Veins = 0.3f;
		Leaf.VeinCount = 16.f;
		Leaf.VeinSlant = 0.02f;
		Leaf.Gloss = 0.3f;
		Leaf.Twist = 0.12f;
		Leaf.WaveCount = 3.f;
		Leaf.Petiole = 0.06f;
		const TArray<FVector2f> Main = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.3f, 0.3f), 0.52f, Random.FRandRange(-0.4f, 0.4f), 6);
		Twig(Painter, Main, 0.007f, 0.004f, FLinearColor(0.12f, 0.14f, 0.05f));
		TArray<TPair<FVector2f, float>> Fans;
		float Dir = 0.f;
		const FVector2f End = PointOn(Main, 1.f, Dir);
		Fans.Add({ End, Dir });
		const int32 Branchlets = Random.RandRange(2, 3);
		for (int32 Index = 0; Index < Branchlets; ++Index)
		{
			float BaseDir = 0.f;
			const FVector2f At = PointOn(Main, Random.FRandRange(0.3f, 0.8f), BaseDir);
			const float Side = Index % 2 ? 1.f : -1.f;
			const TArray<FVector2f> Branchlet = Curve(At, BaseDir + Side * Random.FRandRange(0.5f, 0.8f), Random.FRandRange(0.18f, 0.28f), -Side * 0.2f, 3);
			Twig(Painter, Branchlet, 0.004f, 0.0025f, FLinearColor(0.12f, 0.14f, 0.05f));
			float BranchDir = 0.f;
			const FVector2f BranchEnd = PointOn(Branchlet, 1.f, BranchDir);
			Fans.Add({ BranchEnd, BranchDir });
		}
		FJobs Jobs;
		Jobs.Random = &Random;
		for (const TPair<FVector2f, float>& Fan : Fans)
		{
			const int32 Count = Random.RandRange(4, 6);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float Angle = Fan.Value + FMath::Lerp(-1.25f, 1.25f, (Index + 0.5f) / Count) + Random.FRandRange(-0.12f, 0.12f);
				const float Depth = Random.FRand();
				const FLinearColor Color = Random.FRand() < 0.08f ? Scaled(FLinearColor(0.22f, 0.17f, 0.08f), Random.FRandRange(0.85f, 1.15f)) : Pick(Green, Depth, Random);
				Jobs.Add(Fan.Key, Angle, Random.FRandRange(0.23f, 0.33f), Random.FRandRange(0.03f, 0.04f), Depth, Color, 0, 0.2f);
			}
		}
		PaintJobs(Painter, Jobs.List, { Leaf });
	}

	/**
	 * A banana leaf along a strip, base at its left: the thick midrib, the blade's long parallel veins running out and
	 * forward from it, torn into strips from the margin along those veins (the wind does it), the torn edges dried;
	 * the dead leaf brown, shrivelled and shredded.
	 */
	void PaintBananaLeaf(FPaintCanvas& Canvas, const FPixelRect& Rect, int32 Seed, bool bDry)
	{
		FRandomStream Random(Seed);
		const float Width = static_cast<float>(Rect.MaxX - Rect.MinX);
		const float Half = (Rect.MaxY - Rect.MinY) * 0.5f;
		const float MidY = (Rect.MinY + Rect.MaxY) * 0.5f;
		constexpr float Slant = 0.28f;
		struct FTear
		{
			float At;
			float Depth;
			float Gap;
		};
		TArray<FTear> Tears[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const int32 Count = bDry ? Random.RandRange(36, 48) : Random.RandRange(9, 16);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float At = static_cast<float>(Random.FRandRange(0.14f, 0.97f)) * Width;
				const float Depth = static_cast<float>(bDry ? Random.FRandRange(0.4f, 1.f) : Random.FRandRange(0.2f, 0.95f));
				const float Gap = static_cast<float>(Random.FRandRange(1.2f, bDry ? 5.f : 3.5f));
				Tears[Side].Add({ At, Depth, Gap });
			}
		}
		for (int32 Y = Rect.MinY; Y < Rect.MaxY; ++Y)
		{
			for (int32 X = Rect.MinX; X < Rect.MaxX; ++X)
			{
				const float U = (X + 0.5f - Rect.MinX) / Width;
				const float Dy = Y + 0.5f - MidY;
				const int32 Side = Dy < 0.f ? 0 : 1;
				const float Off = FMath::Abs(Dy);
				float Profile = FMath::Pow(FMath::SmoothStep(0.05f, 0.2f, U), 0.6f);
				if (U > 0.82f)
				{
					Profile *= FMath::Sqrt(FMath::Max(1.f - FMath::Square((U - 0.82f) / 0.18f), 0.f));
				}
				float HalfWidth = Half * 0.94f * Profile * (Side ? 1.f : 0.96f);
				HalfWidth *= 1.f - 0.02f * (0.5f + 0.5f * FMath::PerlinNoise1D(U * 90.f + Side * 13.f));
				if (bDry)
				{
					HalfWidth *= 0.7f + 0.12f * FMath::PerlinNoise1D(U * 11.f + Side * 7.f);
				}
				const float RibHalf = FMath::Lerp(9.f, 2.5f, U);
				const bool bRib = Off < RibHalf;
				float Coverage = HalfWidth - Off + 0.5f;
				if (bRib)
				{
					Coverage = FMath::Max(Coverage, RibHalf - Off + 0.5f);
				}
				if (Coverage <= 0.f)
				{
					continue;
				}
				// Torn along the veins, from the margin in; the torn edges dried.
				const float Along = X - Rect.MinX - Off * Slant;
				float Rim = 0.f;
				if (!bRib)
				{
					for (const FTear& Tear : Tears[Side])
					{
						if (Off < HalfWidth * (1.f - Tear.Depth))
						{
							continue;
						}
						// A split along the veins, opening wider toward the margin where the wind worked it apart.
						const float Open = (Off - HalfWidth * (1.f - Tear.Depth)) / FMath::Max(HalfWidth * Tear.Depth, 1.f);
						const float Gap = Tear.Gap * (0.4f + 2.6f * Open);
						const float Distance = FMath::Abs(Along - Tear.At);
						if (Distance < Gap * 0.5f)
						{
							Coverage = 0.f;
							break;
						}
						Rim = FMath::Max(Rim, 1.f - FMath::SmoothStep(Gap * 0.5f, Gap * 0.5f + 3.f, Distance));
					}
				}
				if (Coverage <= 0.f)
				{
					continue;
				}
				const float Mottle = 0.5f + 0.5f * FMath::PerlinNoise2D(FVector2D(X / 40.0, Y / 40.0));
				const float Stripe = 0.5f + 0.5f * FMath::Sin(2.f * PI * Along / 6.f);
				FLinearColor Color;
				if (bDry)
				{
					Color = FMath::Lerp(FLinearColor(0.16f, 0.1f, 0.05f), FLinearColor(0.3f, 0.21f, 0.1f), Mottle);
					Color = Scaled(Color, 0.85f + 0.25f * Stripe);
					if (bRib)
					{
						Color = FLinearColor(0.25f, 0.18f, 0.09f);
					}
				}
				else
				{
					Color = FMath::Lerp(FLinearColor(0.045f, 0.11f, 0.025f), FLinearColor(0.09f, 0.18f, 0.04f), Mottle);
					Color = Scaled(Color, 0.96f + 0.06f * Stripe);
					Color = FMath::Lerp(Color, FLinearColor(0.1f, 0.17f, 0.04f), 1.f - FMath::SmoothStep(RibHalf, RibHalf * 4.f, Off));
					if (bRib)
					{
						Color = FMath::Lerp(FLinearColor(0.22f, 0.27f, 0.1f), FLinearColor(0.16f, 0.21f, 0.07f), Off / RibHalf);
					}
					// A dried rim along the margin, brown patches where the leaf is dying back.
					const float Margin = 1.f - FMath::SmoothStep(1.f, 4.f, HalfWidth - Off);
					const float Necrosis = FMath::SmoothStep(0.7f, 0.8f, 0.5f + 0.5f * FMath::PerlinNoise2D(FVector2D(X / 70.0 + 3.0, Y / 70.0)));
					Color = FMath::Lerp(Color, FLinearColor(0.2f, 0.15f, 0.06f), FMath::Max(Margin * 0.8f, FMath::Max(Rim * 0.7f, Necrosis * 0.85f)) * (bRib ? 0.f : 1.f));
				}
				Canvas.Paint(X, Y, Color, Coverage);
			}
		}
	}

	/**
	 * A coconut frond along a strip: the rib from left (base) to right (tip), its leaflets crowded both sides of it in
	 * two layers and raking toward the tip, longest a third of the way along. Unchanged since 2026-11-13 (the palm's
	 * leaves were kept when the plants were redesigned).
	 */
	void PaintPalmFrond(FPaintCanvas& Canvas, const FPixelRect& Rect)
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

	// -------------------------------------------------------------------------------------------------------------------
	// Sheets.

	constexpr int32 SheetSize = 1024;
	constexpr int32 CellMargin = 6;

	/** Cell Index of a 2 x 2 sheet, its anchor at the middle of its bottom (upright sprays) or its top (hanging). */
	FPainter CellPainter(FPaintCanvas& Canvas, int32 Index, bool bHanging)
	{
		const int32 CellSize = Canvas.Width / 2;
		const int32 MinX = (Index % 2) * CellSize;
		const int32 MinY = (Index / 2) * CellSize;
		FPainter Painter;
		Painter.Canvas = &Canvas;
		Painter.Clip = { MinX + CellMargin, MinY + CellMargin, MinX + CellSize - CellMargin, MinY + CellSize - CellMargin };
		Painter.Scale = static_cast<float>(CellSize - 2 * CellMargin);
		Painter.Anchor = FVector2f(MinX + CellSize * 0.5f, bHanging ? MinY + CellMargin + 2.f : MinY + CellSize - CellMargin - 2.f);
		Painter.YSign = bHanging ? 1.f : -1.f;
		return Painter;
	}

	/**
	 * The painting's 8-sided hull in card units: for eight directions, how far its leaves reach (every pixel over a
	 * quarter opaque), plus a few pixels. The card is cut to it, so little of it is clear pixels the GPU still shades.
	 */
	FCardShape CardShapeOf(const FPaintCanvas& Canvas, const FPainter& Painter)
	{
		FCardShape Shape;
		Shape.Anchor = Painter.Anchor;
		Shape.Scale = Painter.Scale;
		Shape.YSign = Painter.YSign;
		Shape.SheetSize = FVector2f(static_cast<float>(Canvas.Width), static_cast<float>(Canvas.Height));
		auto Local = [&](float X, float Y) { return FVector2f((X - Painter.Anchor.X) / Painter.Scale, (Y - Painter.Anchor.Y) / (Painter.Scale * Painter.YSign)); };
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
				if (Canvas.Pixels[Y * Canvas.Width + X].A < 0.25f)
				{
					continue;
				}
				bAny = true;
				const FVector2f P = Local(X + 0.5f, Y + 0.5f);
				for (int32 Index = 0; Index < 8; ++Index)
				{
					Reach[Index] = FMath::Max(Reach[Index], FVector2f::DotProduct(P, Directions[Index]));
				}
			}
		}
		const FVector2f CornerA = Local(static_cast<float>(Painter.Clip.MinX), static_cast<float>(Painter.Clip.MinY));
		const FVector2f CornerB = Local(static_cast<float>(Painter.Clip.MaxX), static_cast<float>(Painter.Clip.MaxY));
		const FVector2f LimitMin(FMath::Min(CornerA.X, CornerB.X), FMath::Min(CornerA.Y, CornerB.Y));
		const FVector2f LimitMax(FMath::Max(CornerA.X, CornerB.X), FMath::Max(CornerA.Y, CornerB.Y));
		if (!bAny)
		{
			Shape.Outline = { { LimitMin.X, LimitMin.Y }, { LimitMax.X, LimitMin.Y }, { LimitMax.X, LimitMax.Y }, { LimitMin.X, LimitMax.Y } };
			Shape.Middle = (LimitMin + LimitMax) * 0.5f;
			return Shape;
		}
		const float Pad = 3.f / Painter.Scale;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			const FVector2f& A = Directions[Index];
			const FVector2f& B = Directions[(Index + 1) % 8];
			const float MA = Reach[Index] + Pad;
			const float MB = Reach[(Index + 1) % 8] + Pad;
			const float Determinant = A.X * B.Y - A.Y * B.X;
			FVector2f Corner((MA * B.Y - MB * A.Y) / Determinant, (A.X * MB - B.X * MA) / Determinant);
			Corner.X = FMath::Clamp(Corner.X, LimitMin.X, LimitMax.X);
			Corner.Y = FMath::Clamp(Corner.Y, LimitMin.Y, LimitMax.Y);
			Shape.Outline.Add(Corner);
			Shape.Middle += Corner / 8.f;
		}
		return Shape;
	}

	/**
	 * Clear pixels take the colour of the leaves nearby (each region's average, then grown out from the leaves), so the
	 * smaller mips never fringe a spray with another colour.
	 */
	void PadColours(FPaintCanvas& Canvas, const TArray<FPixelRect>& Regions)
	{
		const int32 Width = Canvas.Width;
		const int32 Height = Canvas.Height;
		TArray<int32> RegionOf;
		RegionOf.Init(INDEX_NONE, Width * Height);
		for (int32 Region = 0; Region < Regions.Num(); ++Region)
		{
			const FPixelRect& Rect = Regions[Region];
			FLinearColor Sum(0.f, 0.f, 0.f, 0.f);
			float Weight = 0.f;
			for (int32 Y = Rect.MinY; Y < Rect.MaxY; ++Y)
			{
				for (int32 X = Rect.MinX; X < Rect.MaxX; ++X)
				{
					RegionOf[Y * Width + X] = Region;
					const FLinearColor& Pixel = Canvas.Pixels[Y * Width + X];
					Sum += FLinearColor(Pixel.R, Pixel.G, Pixel.B, 0.f) * Pixel.A;
					Weight += Pixel.A;
				}
			}
			const FLinearColor Average = Weight > 0.f ? Sum / Weight : FLinearColor(0.05f, 0.1f, 0.02f);
			for (int32 Y = Rect.MinY; Y < Rect.MaxY; ++Y)
			{
				for (int32 X = Rect.MinX; X < Rect.MaxX; ++X)
				{
					FLinearColor& Pixel = Canvas.Pixels[Y * Width + X];
					if (Pixel.A <= 0.f)
					{
						Pixel = FLinearColor(Average.R, Average.G, Average.B, 0.f);
					}
				}
			}
		}
		for (int32 Pass = 0; Pass < 4; ++Pass)
		{
			const TArray<FLinearColor> Before = Canvas.Pixels;
			ParallelFor(Height, [&](int32 Y)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					const int32 Region = RegionOf[Y * Width + X];
					if (Before[Y * Width + X].A > 0.f || Region == INDEX_NONE)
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
							if (NX < 0 || NY < 0 || NX >= Width || NY >= Height || RegionOf[NY * Width + NX] != Region)
							{
								continue;
							}
							const FLinearColor& Near = Before[NY * Width + NX];
							const float W = Near.A > 0.f ? 1.f : 0.f;
							Sum += FLinearColor(Near.R, Near.G, Near.B, 0.f) * W;
							Weight += W;
						}
					}
					if (Weight > 0.f)
					{
						const FLinearColor Grown = Sum / Weight;
						// A trace of alpha marks it grown, so the next pass grows from it; cleared at the end.
						Canvas.Pixels[Y * Width + X] = FLinearColor(Grown.R, Grown.G, Grown.B, 1e-6f);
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
	 * A texture with alpha whose mips keep the leaves' coverage, so far crowns do not thin out; with bFineMips its mips
	 * are sharpened, so leaves finer than a pixel at range (pine needles) stay separate strands instead of
	 * averaging to a flat green.
	 */
	UTexture2D* SaveSheetTexture(const FString& Name, const FPaintCanvas& Canvas, bool bFineMips = false)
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
		SaveReviewPng(Name, Bytes, Canvas.Width, Canvas.Height);
		UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Canvas.Width, Canvas.Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_World;
		Texture->bDoScaleMipsForAlphaCoverage = true;
		Texture->AlphaCoverageThresholds = FVector4(0.f, 0.f, 0.f, 0.42f);
		if (bFineMips)
		{
			Texture->MipGenSettings = TMGS_Sharpen4;
		}
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/** A sheet of four sprays or clumps, painted cell by cell; Paint returns the cell's leaf scale (FCardShape::LeafScale). */
	FSheet SpraySheet(ESheet Sheet, bool bHanging, TFunctionRef<float(const FPainter&, int32)> Paint)
	{
		FPaintCanvas Canvas(SheetSize, SheetSize);
		TArray<FPainter> Painters;
		TArray<float> LeafScales;
		TArray<FPixelRect> Regions;
		for (int32 Cell = 0; Cell < 4; ++Cell)
		{
			const FPainter Painter = CellPainter(Canvas, Cell, bHanging);
			const int32 CellSize = SheetSize / 2;
			Regions.Add({ (Cell % 2) * CellSize, (Cell / 2) * CellSize, (Cell % 2 + 1) * CellSize, (Cell / 2 + 1) * CellSize });
			LeafScales.Add(Paint(Painter, Cell));
			Painters.Add(Painter);
		}
		FSheet Out;
		for (int32 Cell = 0; Cell < Painters.Num(); ++Cell)
		{
			FCardShape& Shape = Out.Sprays.Add_GetRef(CardShapeOf(Canvas, Painters[Cell]));
			Shape.LeafScale = LeafScales[Cell];
		}
		PadColours(Canvas, Regions);
		Out.Texture = SaveSheetTexture(FString::Printf(TEXT("T_BD_Leaves_%s"), IronveilMapPlantTextures::SheetName(Sheet)), Canvas, Sheet == ESheet::Pine);
		return Out;
	}

	/** A sheet of long strips, one under the other, each painted across its whole width. */
	FSheet StripSheet(ESheet Sheet, int32 Width, int32 Height, int32 Count, TFunctionRef<void(FPaintCanvas&, const FPixelRect&, int32)> Paint)
	{
		FPaintCanvas Canvas(Width, Height);
		TArray<FPixelRect> Regions;
		FSheet Out;
		const int32 StripHeight = Height / Count;
		for (int32 Strip = 0; Strip < Count; ++Strip)
		{
			const FPixelRect Rect{ 8, Strip * StripHeight + 8, Width - 8, (Strip + 1) * StripHeight - 8 };
			Paint(Canvas, Rect, Strip);
			Regions.Add({ 0, Strip * StripHeight, Width, (Strip + 1) * StripHeight });
			Out.Strips.Add(FBox2f(FVector2f(static_cast<float>(Rect.MinX) / Width, static_cast<float>(Rect.MinY) / Height),
				FVector2f(static_cast<float>(Rect.MaxX) / Width, static_cast<float>(Rect.MaxY) / Height)));
		}
		PadColours(Canvas, Regions);
		Out.Texture = SaveSheetTexture(FString::Printf(TEXT("T_BD_Leaves_%s"), IronveilMapPlantTextures::SheetName(Sheet)), Canvas);
		return Out;
	}
}

const TCHAR* IronveilMapPlantTextures::BarkName(EBark Bark)
{
	switch (Bark)
	{
	case EBark::Oak: return TEXT("Oak");
	case EBark::Furrowed: return TEXT("Furrowed");
	case EBark::Birch: return TEXT("Birch");
	case EBark::Pine: return TEXT("Pine");
	case EBark::Smooth: return TEXT("Smooth");
	case EBark::Palm: return TEXT("Palm");
	case EBark::Bamboo: return TEXT("Bamboo");
	case EBark::Banana: return TEXT("Banana");
	case EBark::CutWood: return TEXT("CutWood");
	case EBark::DeadWood: return TEXT("DeadWood");
	default: return TEXT("Unknown");
	}
}

const TCHAR* IronveilMapPlantTextures::SheetName(ESheet Sheet)
{
	switch (Sheet)
	{
	case ESheet::Canopy: return TEXT("Canopy");
	case ESheet::Shade: return TEXT("Shade");
	case ESheet::Birch: return TEXT("Birch");
	case ESheet::Pine: return TEXT("Pine");
	case ESheet::Bamboo: return TEXT("Bamboo");
	case ESheet::Shrub: return TEXT("Shrub");
	case ESheet::Banana: return TEXT("Banana");
	case ESheet::Palm: return TEXT("Palm");
	case ESheet::Autumn: return TEXT("Autumn");
	default: return TEXT("Unknown");
	}
}

bool IronveilMapPlantTextures::BuildBarks(FBark (&Out)[static_cast<int32>(EBark::Count)])
{
	using namespace IronveilMapPlantTexturesDetail;
	struct FDesign
	{
		EBark Bark;
		int32 Size;
		float Depth;
		FBarkSample (*Sample)(float, float);
		float TileCm;
	};
	const FDesign Designs[] = {
		{ EBark::Oak, 1024, 9.f, &OakBark, 90.f },
		{ EBark::Furrowed, 1024, 11.f, &FurrowedBark, 115.f },
		{ EBark::Birch, 512, 5.f, &BirchBark, 64.f },
		{ EBark::Pine, 512, 8.f, &PineBark, 70.f },
		{ EBark::Smooth, 512, 5.f, &SmoothBark, 70.f },
		{ EBark::Palm, 1024, 8.f, &PalmBark, 108.f },
		{ EBark::Bamboo, 512, 6.f, &BambooCulm, 30.f },
		{ EBark::Banana, 512, 5.f, &BananaStem, 70.f },
		{ EBark::CutWood, 512, 6.f, &CutWood, 50.f },
		{ EBark::DeadWood, 512, 6.f, &DeadWood, 60.f } };
	static_assert(UE_ARRAY_COUNT(Designs) == static_cast<int32>(EBark::Count), "One design per bark.");
	bool bOk = true;
	for (const FDesign& Design : Designs)
	{
		const FBarkPixels Pixels = DrawBark(Design.Size, Design.Depth, Design.Sample);
		const FString Name = FString::Printf(TEXT("T_BD_Bark_%s"), BarkName(Design.Bark));
		FBark& Bark = Out[static_cast<int32>(Design.Bark)];
		Bark.Albedo = IronveilMapArt::SaveTexture(Name, Design.Size, Pixels.Albedo, true, false, true);
		Bark.Normal = IronveilMapArt::SaveTexture(Name + TEXT("_N"), Design.Size, Pixels.Normal, false, true, true);
		Bark.TileCm = Design.TileCm;
		bOk &= Bark.Albedo && Bark.Normal;
		TArray<FColor> Bytes;
		Bytes.SetNumUninitialized(Pixels.Albedo.Num());
		for (int32 Index = 0; Index < Pixels.Albedo.Num(); ++Index)
		{
			const FLinearColor& Pixel = Pixels.Albedo[Index];
			Bytes[Index] = FLinearColor(Pixel.R, Pixel.G, Pixel.B, 1.f).ToFColor(true);
		}
		SaveReviewPng(Name, Bytes, Design.Size, Design.Size);
	}
	return bOk;
}

bool IronveilMapPlantTextures::BuildSheets(FSheet (&Out)[static_cast<int32>(ESheet::Count)])
{
	using namespace IronveilMapPlantTexturesDetail;
	auto At = [&Out](ESheet Sheet) -> FSheet& { return Out[static_cast<int32>(Sheet)]; };
	// Each broadleaf sheet: four leaf clusters, no two alike, so a crown never shows one painting copied.
	FLeafStyle Ovate;
	Ovate.WidestAt = 0.45f;
	Ovate.BaseShape = 0.7f;
	Ovate.TipShape = 0.8f;
	Ovate.Wave = 0.07f;
	Ovate.WaveCount = 4.f;
	Ovate.Fold = 0.3f;
	Ovate.Rib = 0.25f;
	Ovate.Veins = 0.25f;
	Ovate.Gloss = 0.25f;
	FLeafStyle Pointed;
	Pointed.WidestAt = 0.35f;
	Pointed.BaseShape = 0.5f;
	Pointed.TipShape = 1.2f;
	Pointed.Teeth = 0.22f;
	Pointed.TeethCount = 9.f;
	Pointed.Fold = 0.35f;
	Pointed.Rib = 0.25f;
	Pointed.Veins = 0.2f;
	Pointed.Gloss = 0.15f;
	FLeafStyle Small;
	Small.WidestAt = 0.3f;
	Small.BaseShape = 0.45f;
	Small.TipShape = 1.1f;
	Small.Teeth = 0.18f;
	Small.TeethCount = 12.f;
	Small.Fold = 0.3f;
	Small.Rib = 0.2f;
	Small.Petiole = 0.12f;
	FLeafStyle Glossy;
	Glossy.WidestAt = 0.45f;
	Glossy.BaseShape = 0.8f;
	Glossy.TipShape = 0.9f;
	Glossy.Fold = 0.35f;
	Glossy.Rib = 0.3f;
	Glossy.Gloss = 0.5f;

	// The great spreading tree: broad wavy-edged leaves, a deep late-summer green going olive in the light, the one
	// broadleaf still green in the autumn woods (2026-12-21, the owner's gameplay reference): its turning shows only as
	// warmer and cooler limbs (the species' leaf jitter). Single gold leaves dotted through every cluster read as fruit.
	FClusterStyle Canopy;
	Canopy.Palette = { { 0.016f, 0.036f, 0.01f }, { 0.03f, 0.06f, 0.016f }, { 0.052f, 0.088f, 0.022f }, { 0.085f, 0.12f, 0.03f }, { 0.13f, 0.16f, 0.042f } };
	Canopy.Leaf = Ovate;
	Canopy.LeafLength = FVector2f(0.075f, 0.095f);
	Canopy.LeafWidth = 0.55f;
	// The upright tree: pointed, toothed leaves in full autumn orange, deep rust inside the cluster to bright amber in the
	// light, a few still yellow-green.
	FClusterStyle Shade;
	Shade.Palette = { { 0.07f, 0.02f, 0.005f }, { 0.15f, 0.04f, 0.008f }, { 0.28f, 0.085f, 0.012f }, { 0.46f, 0.16f, 0.02f }, { 0.66f, 0.28f, 0.04f } };
	Shade.Accent = { { 0.2f, 0.16f, 0.02f }, { 0.34f, 0.28f, 0.035f }, { 0.48f, 0.4f, 0.06f } };
	Shade.AccentShare = 0.1f;
	Shade.Leaf = Pointed;
	Shade.LeafLength = FVector2f(0.08f, 0.1f);
	Shade.LeafWidth = 0.6f;
	Shade.Leaves = 300;
	// The slim pale tree: small leaves hanging on fine twigs, light and airy, turned autumn gold with a few still green.
	FClusterStyle Birch;
	Birch.Palette = { { 0.08f, 0.05f, 0.006f }, { 0.17f, 0.105f, 0.01f }, { 0.31f, 0.2f, 0.016f }, { 0.5f, 0.34f, 0.03f }, { 0.7f, 0.52f, 0.07f } };
	Birch.Accent = { { 0.06f, 0.1f, 0.016f }, { 0.12f, 0.18f, 0.025f }, { 0.2f, 0.27f, 0.04f } };
	Birch.AccentShare = 0.08f;
	Birch.Leaf = Small;
	Birch.LeafLength = FVector2f(0.052f, 0.068f);
	Birch.LeafWidth = 0.7f;
	Birch.Leaves = 300;
	Birch.Tufts = 13;
	Birch.Radii = FVector2f(0.37f, 0.41f);
	Birch.Lumps = 0.22f;
	Birch.Hang = 0.55f;
	Birch.Wood = FLinearColor(0.05f, 0.04f, 0.035f);
	// The shrubs and the small bushy tree: small glossy leaves, a deep green, pale new growth on two of the cells.
	FClusterStyle Shrub;
	Shrub.Palette = { { 0.012f, 0.035f, 0.01f }, { 0.022f, 0.06f, 0.014f }, { 0.04f, 0.1f, 0.02f }, { 0.065f, 0.15f, 0.028f }, { 0.1f, 0.21f, 0.04f } };
	Shrub.Accent = { { 0.1f, 0.2f, 0.04f }, { 0.16f, 0.3f, 0.06f }, { 0.22f, 0.38f, 0.08f } };
	Shrub.Leaf = Glossy;
	Shrub.LeafLength = FVector2f(0.06f, 0.08f);
	Shrub.LeafWidth = 0.5f;
	Shrub.Leaves = 400;
	Shrub.Tufts = 13;
	// The young upright tree: the same pointed leaves in autumn red, deep crimson to scarlet, a few gone orange.
	FClusterStyle Autumn = Shade;
	Autumn.Palette = { { 0.06f, 0.008f, 0.006f }, { 0.13f, 0.016f, 0.01f }, { 0.25f, 0.032f, 0.016f }, { 0.42f, 0.06f, 0.024f }, { 0.6f, 0.1f, 0.035f } };
	Autumn.Accent = { { 0.3f, 0.09f, 0.012f }, { 0.48f, 0.17f, 0.02f }, { 0.62f, 0.27f, 0.035f } };
	Autumn.AccentShare = 0.14f;
	const TPair<ESheet, FClusterStyle*> Clusters[] = { { ESheet::Canopy, &Canopy }, { ESheet::Shade, &Shade }, { ESheet::Birch, &Birch }, { ESheet::Shrub, &Shrub },
		{ ESheet::Autumn, &Autumn } };
	for (const TPair<ESheet, FClusterStyle*>& Each : Clusters)
	{
		const ESheet Sheet = Each.Key;
		const FClusterStyle& Base = *Each.Value;
		At(Sheet) = SpraySheet(Sheet, false, [&](const FPainter& Painter, int32 Cell)
		{
			FClusterStyle Style = Base;
			Style.Tufts += Cell % 2 ? 2 : 0;
			Style.Radii.X *= Cell == 1 ? 0.92f : 1.f;
			Style.Radii.Y *= Cell == 2 ? 0.92f : 1.f;
			if (Sheet == ESheet::Shrub)
			{
				Style.AccentShare = Cell >= 2 ? 0.14f : 0.f;
			}
			PaintCluster(Painter, 1201 + static_cast<int32>(Sheet) * 20 + Cell, Style);
			return 1.f;
		});
	}
	// The pine: four boughs of dark blue-green needles, paler at the lit twigs.
	FBoughStyle Bough;
	Bough.Palette = { { 0.008f, 0.026f, 0.014f }, { 0.014f, 0.042f, 0.02f }, { 0.024f, 0.066f, 0.027f }, { 0.038f, 0.095f, 0.034f }, { 0.062f, 0.14f, 0.044f } };
	At(ESheet::Pine) = SpraySheet(ESheet::Pine, false, [&](const FPainter& Painter, int32 Cell)
	{
		FBoughStyle Style = Bough;
		Style.SideTwigs = Cell % 2 ? 22 : 26;
		Style.Width = Cell >= 2 ? 0.32f : 0.37f;
		PaintBough(Painter, 1301 + Cell, Style);
		return 1.f;
	});
	const FLinearColor BambooWood(0.12f, 0.14f, 0.05f);
	At(ESheet::Bamboo) = SpraySheet(ESheet::Bamboo, false, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			PaintBamboo(Painter, 1251 + Cell, Cell == 1);
			return 1.f;
		}
		FClump Clump;
		Clump.Count = 4;
		Clump.Share = 0.5f;
		Clump.Fan = 0.9f;
		Clump.Stalk = 0.15f;
		Clump.Wood = BambooWood;
		PaintClump(Painter, 1401 + Cell, Clump, [Cell](const FPainter& Sub, int32 Index) { PaintBamboo(Sub, 1411 + Cell * 10 + Index, Cell == 3 && Index == 0); });
		return Clump.Share;
	});
	At(ESheet::Banana) = StripSheet(ESheet::Banana, 1024, 1024, 2, [](FPaintCanvas& Canvas, const FPixelRect& Rect, int32 Strip) { PaintBananaLeaf(Canvas, Rect, 1271 + Strip, Strip == 1); });
	At(ESheet::Palm) = StripSheet(ESheet::Palm, 2048, 512, 1, [](FPaintCanvas& Canvas, const FPixelRect& Rect, int32) { PaintPalmFrond(Canvas, Rect); });
	bool bOk = true;
	for (const FSheet& Sheet : Out)
	{
		bOk &= Sheet.Texture != nullptr;
	}
	return bOk;
}
