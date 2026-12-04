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
 * after the real bark (scales, ridges, strips, rings), dark in its cracks, its normal map from the same heights; the
 * leaves as sprays on their twigs, each leaf shaded (midrib, veins, a fold, gloss) and the sprays built leaf by leaf
 * the way the species grows them, deepest leaves first and darkest. No spray has a solid middle: the crowns get their
 * fullness from how many sprays hang on their twigs, not from a painted blob.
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

	FBarkSample MangoBark(float U, float V)
	{
		// Mango: dark grey-brown and rough, broken by wandering fissures into small thick scales about twice as tall as
		// wide, a few of them split again by finer cracks, each tilted so one edge stands proud; the fissures reddish
		// brown inside, darkest at the bottom; crumbly, flaking surfaces; grey-green lichen in patches.
		const FBarkPlates Scales = RaggedPlates(U, V, 14, 7, 103, 0.0065f, 0.4f);
		const FBarkPlates Splits = RaggedPlates(U, V, 30, 15, 140, 0.0028f, 0.35f);
		const float Split = Splits.Fissure * FMath::SmoothStep(0.5f, 0.68f, TileNoise(U, V, 7, 6, 141)) * Scales.Body;
		const float Tilt = FMath::Clamp(0.5f + Scales.Offset.Y * 1.1f * (Scales.Plate - 0.5f), 0.f, 1.f);
		const float Rough = Flaky(U, V, 40, 28, 106);
		const float Crumbs = TileNoise(U, V, 192, 192, 107);
		const float Tone = TileFbm(U, V, 5, 4, 3, 109);
		FBarkSample Out;
		Out.Height = (1.f - Scales.Fissure) * (0.42f + 0.26f * Scales.Body + 0.1f * Tilt + 0.07f * Scales.Plate) - 0.16f * Split + 0.09f * Rough * Scales.Body + 0.03f * Crumbs;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.082f, 0.07f, 0.058f), FLinearColor(0.2f, 0.178f, 0.152f), 0.3f * Scales.Plate + 0.35f * Rough + 0.2f * Scales.Body + 0.15f * Tone);
		Color = FMath::Lerp(Color, FLinearColor(0.15f, 0.1f, 0.07f), FMath::SmoothStep(0.55f, 0.8f, Tone) * 0.4f);
		const float Inside = FMath::Max(Scales.Fissure, Split * 0.8f);
		Color = FMath::Lerp(Color, FLinearColor(0.085f, 0.05f, 0.035f), FMath::SmoothStep(0.f, 0.45f, Inside));
		Color = FMath::Lerp(Color, FLinearColor(0.024f, 0.018f, 0.014f), FMath::SmoothStep(0.45f, 1.f, Inside));
		const float Lichen = FMath::SmoothStep(0.64f, 0.7f, TileFbm(U, V, 6, 5, 5, 108)) * Scales.Body;
		Color = FMath::Lerp(Color, FMath::Lerp(FLinearColor(0.22f, 0.23f, 0.18f), FLinearColor(0.3f, 0.31f, 0.25f), Crumbs), Lichen * 0.55f);
		Out.Color = Scaled(Color, 0.9f + 0.2f * Crumbs);
		Out.Roughness = FMath::Lerp(0.96f, 0.8f, Scales.Body * (1.f - Split));
		return Out;
	}

	FBarkSample RainBark(float U, float V)
	{
		// Rain tree: deep V-shaped furrows between long corky ridges that wander, fork and rejoin, the ridges broken
		// across at long uneven intervals by narrower cracks; corky and fibrous along the ridges; dark grey-brown, paler
		// and lichened on the ridges' crowns.
		const FBarkPlates Ridges = RaggedPlates(U, V, 9, 3, 113, 0.013f, 0.45f);
		const float Crown = FMath::Pow(Ridges.Body, 0.6f);
		const float Fibres = TileFbm(U, V, 80, 10, 3, 116);
		const float Cork = Flaky(U, V, 36, 18, 119);
		const float Pits = TileNoise(U, V, 140, 90, 117);
		const float Tone = TileFbm(U, V, 4, 3, 3, 120);
		FBarkSample Out;
		Out.Height = (1.f - Ridges.Fissure) * (0.3f + 0.42f * Crown + 0.12f * Ridges.Plate) + 0.1f * Fibres * Crown + 0.06f * Cork * Crown + 0.03f * Pits;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.078f, 0.066f, 0.054f), FLinearColor(0.18f, 0.158f, 0.132f), 0.35f * Fibres + 0.25f * Cork + 0.2f * Ridges.Plate + 0.2f * Tone);
		Color = FMath::Lerp(FLinearColor(0.07f, 0.045f, 0.032f), Color, FMath::SmoothStep(0.05f, 0.55f, Crown));
		Color = FMath::Lerp(Color, FLinearColor(0.02f, 0.015f, 0.012f), FMath::SmoothStep(0.4f, 1.f, Ridges.Fissure));
		const float Lichen = FMath::SmoothStep(0.62f, 0.7f, TileFbm(U, V, 5, 4, 5, 118)) * FMath::SmoothStep(0.5f, 0.9f, Crown);
		Color = FMath::Lerp(Color, FMath::Lerp(FLinearColor(0.22f, 0.23f, 0.19f), FLinearColor(0.3f, 0.31f, 0.26f), Pits), Lichen * 0.5f);
		Out.Color = Scaled(Color, 0.92f + 0.16f * Pits);
		Out.Roughness = FMath::Lerp(0.97f, 0.84f, Crown);
		return Out;
	}

	FBarkSample BanyanBark(float U, float V)
	{
		// Banyan: smooth pale grey, fine horizontal wrinkles all over and deep folds bunched in patches (where the trunk
		// bends), fine vertical cracks here and there, shallow sinews along the stem where aerial roots fused into it,
		// small lenticels, dark streaks where rain runs down, pale lichen.
		const float Sinew = TileFbm(U, V, 10, 2, 3, 131);
		const float WrinklePhase = V * 46.f + 2.f * TileFbm(U, V, 6, 3, 2, 132);
		const float Wrinkle = FMath::SmoothStep(0.72f, 1.f, FMath::Max(FMath::Sin(2.f * PI * WrinklePhase), 0.f));
		const float Bunch = FMath::SmoothStep(0.45f, 0.72f, TileFbm(U, V, 3, 5, 3, 133));
		// Each crease broken into short pieces of uneven length round the stem, never a ruled line all the way round;
		// faint between the patches, deep and dark in them.
		const float Pieces = FMath::SmoothStep(0.38f, 0.62f, TileFbm(U, V, 18, 46, 2, 141));
		const float Folds = Wrinkle * Pieces * (0.12f + 0.88f * Bunch);
		const FBarkPlates Cracks = RaggedPlates(U, V, 22, 4, 139, 0.0025f, 0.3f);
		const float Crack = Cracks.Fissure * FMath::SmoothStep(0.4f, 0.65f, TileFbm(U, V, 4, 3, 3, 140));
		const FCells Pores = TileCells(U, V, 14, 30, 134);
		const float Dash = FMath::Sqrt(FMath::Square(Pores.Offset.X / 0.018f) + FMath::Square(Pores.Offset.Y / 0.004f));
		const float Lenticel = (1.f - FMath::SmoothStep(0.6f, 1.f, Dash)) * (Hash01(Pores.Id, 3, 135) > 0.45f ? 1.f : 0.f);
		const float Mottle = TileFbm(U, V, 5, 5, 4, 136);
		const float Streak = FMath::SmoothStep(0.55f, 0.8f, TileFbm(U, V, 18, 2, 3, 137));
		const float Lichen = FMath::SmoothStep(0.66f, 0.74f, TileFbm(U, V, 6, 6, 4, 138));
		FBarkSample Out;
		Out.Height = 0.45f + 0.25f * Sinew - 0.32f * Folds - 0.18f * Crack + 0.08f * Lenticel + 0.03f * Mottle;
		// The pale mottle kept soft: the bark reads by its wrinkles and sinews, not by blotches.
		FLinearColor Color = FMath::Lerp(FLinearColor(0.135f, 0.128f, 0.115f), FLinearColor(0.235f, 0.225f, 0.205f), 0.2f + 0.3f * Mottle + 0.5f * Sinew);
		Color = FMath::Lerp(Color, Scaled(Color, 0.42f), Folds * 0.9f);
		Color = FMath::Lerp(Color, FLinearColor(0.07f, 0.062f, 0.054f), Crack * 0.75f);
		Color = FMath::Lerp(Color, FLinearColor(0.11f, 0.1f, 0.088f), Streak * 0.45f);
		Color = FMath::Lerp(Color, FLinearColor(0.24f, 0.16f, 0.1f), Lenticel * 0.6f);
		Color = FMath::Lerp(Color, FLinearColor(0.3f, 0.31f, 0.27f), Lichen * 0.5f);
		Out.Color = Color;
		Out.Roughness = 0.74f + 0.12f * Folds + 0.08f * Crack - 0.06f * Streak;
		return Out;
	}

	FBarkSample CasuarinaBark(float U, float V)
	{
		// Casuarina: rough grey-brown, split by narrow fissures into long thin strips that lift and curl at their edges,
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

	FBarkSample DebdaruBark(float U, float V)
	{
		// The mast tree (debdaru): smooth grey bark, faintly striped up the stem, small raised lenticels across it, a few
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
		Out.Height = 0.5f + 0.07f * Streaks + 0.22f * Lenticel - 0.3f * Crack + 0.04f * Mottle;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.105f, 0.098f, 0.086f), FLinearColor(0.19f, 0.178f, 0.158f), 0.6f * Mottle + 0.4f * Streaks);
		Color = FMath::Lerp(Color, FLinearColor(0.31f, 0.28f, 0.23f), Lenticel * 0.6f);
		Color = FMath::Lerp(Color, FLinearColor(0.06f, 0.05f, 0.042f), Crack * 0.8f);
		Out.Color = Color;
		Out.Roughness = 0.7f + 0.1f * Streaks + 0.15f * Crack;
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
		const float Scar = FMath::Exp(-FMath::Square((V - 0.918f) / 0.004f));
		const float Wax = FMath::SmoothStep(0.7f, 0.85f, V) * (1.f - FMath::SmoothStep(0.86f, 0.885f, V));
		const float Speck = FMath::SmoothStep(0.8f, 0.9f, TileNoise(U, V, 90, 70, 162));
		const float Mottle = TileFbm(U, V, 4, 3, 3, 163);
		FBarkSample Out;
		Out.Height = 0.5f + 0.35f * Node - 0.25f * Scar + 0.03f * Streaks;
		FLinearColor Color = FMath::Lerp(FLinearColor(0.055f, 0.12f, 0.028f), FLinearColor(0.1f, 0.19f, 0.045f), 0.55f * Streaks + 0.45f * Mottle);
		Color = FMath::Lerp(Color, FLinearColor(0.22f, 0.25f, 0.19f), Wax * 0.5f);
		Color = FMath::Lerp(Color, Scaled(Color, 1.12f), Node * 0.5f);
		Color = FMath::Lerp(Color, FLinearColor(0.08f, 0.07f, 0.035f), Scar * 0.8f + Speck * 0.35f);
		Out.Color = Color;
		Out.Roughness = 0.42f + 0.2f * Wax + 0.1f * Speck;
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
	// The sprays, species by species. Each cell is painted as the card it becomes: the anchor is where it joins its
	// twig in the crown, and the spray reaches out about one cell from there.

	/**
	 * Mango (card about 85 cm): a shoot ending in a whorl of long, narrow, pointed leaves, dark and glossy, pale midribs,
	 * a few older leaves along the shoot below it; one cell with a flush of soft copper-red young leaves hanging from
	 * the tip, one a side shoot with its leaves along it.
	 */
	void PaintMango(const FPainter& Painter, int32 Seed, int32 Variant)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.012f, 0.032f, 0.01f }, { 0.02f, 0.052f, 0.015f }, { 0.034f, 0.08f, 0.022f }, { 0.055f, 0.115f, 0.03f }, { 0.085f, 0.155f, 0.042f } };
		const TArray<FLinearColor> Copper = { { 0.14f, 0.04f, 0.025f }, { 0.22f, 0.07f, 0.035f }, { 0.3f, 0.12f, 0.05f } };
		FLeafStyle Leaf;
		Leaf.WidestAt = 0.42f;
		Leaf.BaseShape = 0.8f;
		Leaf.TipShape = 1.3f;
		Leaf.Fold = 0.35f;
		Leaf.Rib = 0.4f;
		Leaf.Veins = 0.35f;
		Leaf.VeinCount = 16.f;
		Leaf.VeinSlant = 0.28f;
		Leaf.Gloss = 0.55f;
		Leaf.Wave = 0.025f;
		Leaf.WaveCount = 4.f;
		Leaf.Petiole = 0.1f;
		FLeafStyle Young = Leaf;
		Young.Gloss = 0.15f;
		Young.Veins = 0.1f;
		Young.Rib = 0.2f;
		Young.Fold = 0.5f;
		const bool bSide = Variant == 3;
		const float Heading = 0.5f * PI + Random.FRandRange(-0.2f, 0.2f);
		const TArray<FVector2f> Shoot = Curve(FVector2f::ZeroVector, Heading, bSide ? 0.66f : 0.4f, Random.FRandRange(-0.3f, 0.3f), 6);
		Twig(Painter, Shoot, 0.016f, 0.008f, FLinearColor(0.07f, 0.06f, 0.035f));
		FJobs Jobs;
		Jobs.Random = &Random;
		const int32 Along = bSide ? 8 : 3;
		for (int32 Index = 0; Index < Along; ++Index)
		{
			float Dir = 0.f;
			const float T = 0.2f + 0.72f * (Index + 0.5f) / Along;
			const FVector2f At = PointOn(Shoot, T, Dir);
			const float Side = Index % 2 ? 1.f : -1.f;
			const float Depth = Random.FRandRange(0.05f, 0.5f);
			Jobs.Add(At, Dir + Side * Random.FRandRange(0.7f, 1.15f), Random.FRandRange(0.26f, 0.33f), Random.FRandRange(0.055f, 0.07f), Depth, Pick(Green, Depth, Random));
		}
		float TipDir = Heading;
		const FVector2f Tip = PointOn(Shoot, 1.f, TipDir);
		const int32 Whorl = bSide ? 5 : Random.RandRange(11, 15);
		for (int32 Index = 0; Index < Whorl; ++Index)
		{
			const float Spread = FMath::Lerp(-2.05f, 2.05f, (Index + Random.FRandRange(0.2f, 0.8f)) / Whorl);
			const float Facing = 1.f - FMath::Abs(Spread) / 2.05f;
			const float Depth = FMath::Clamp(0.35f + 0.6f * Facing + Random.FRandRange(-0.1f, 0.1f), 0.f, 1.f);
			Jobs.Add(Tip, TipDir + Spread, Random.FRandRange(0.27f, 0.36f) * (0.85f + 0.15f * Facing), Random.FRandRange(0.06f, 0.078f), Depth, Pick(Green, Depth, Random));
		}
		if (Variant == 2)
		{
			for (int32 Index = 0; Index < 6; ++Index)
			{
				Jobs.Add(Tip, -0.5f * PI + Random.FRandRange(-0.55f, 0.55f), Random.FRandRange(0.24f, 0.32f), Random.FRandRange(0.04f, 0.05f), 0.92f + 0.01f * Index,
					Pick(Copper, Random.FRand(), Random), 1);
			}
		}
		PaintJobs(Painter, Jobs.List, { Leaf, Young });
	}

	/**
	 * Rain tree (card about 120 cm): three or four twice-compound leaves fanning from a twig, each a rachis with pairs
	 * of pinnae and on them pairs of small oblong leaflets, the outer ones biggest: a fine, feathery spray of fresh
	 * mid-green; one cell with pink powder-puff flowers.
	 */
	void PaintRain(const FPainter& Painter, int32 Seed, int32 Leaves, bool bFlowers)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.018f, 0.042f, 0.012f }, { 0.03f, 0.068f, 0.017f }, { 0.048f, 0.1f, 0.024f }, { 0.074f, 0.138f, 0.033f }, { 0.105f, 0.18f, 0.045f } };
		FLeafStyle Leaflet;
		Leaflet.WidestAt = 0.5f;
		Leaflet.BaseShape = 0.5f;
		Leaflet.TipShape = 0.6f;
		Leaflet.Fold = 0.25f;
		Leaflet.Rib = 0.12f;
		Leaflet.Gloss = 0.25f;
		const TArray<FVector2f> Shoot = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.15f, 0.15f), 0.22f, Random.FRandRange(-0.3f, 0.3f), 3);
		Twig(Painter, Shoot, 0.014f, 0.009f, FLinearColor(0.06f, 0.05f, 0.035f));
		FJobs Jobs;
		Jobs.Random = &Random;
		for (int32 LeafIndex = 0; LeafIndex < Leaves; ++LeafIndex)
		{
			float Dir = 0.f;
			const FVector2f Base = PointOn(Shoot, 0.25f + 0.75f * (LeafIndex + 0.5f) / Leaves, Dir);
			const float Spread = FMath::Lerp(-0.85f, 0.85f, (LeafIndex + Random.FRandRange(0.3f, 0.7f)) / Leaves);
			const float Rachis = Random.FRandRange(0.42f, 0.54f) * (1.f - 0.18f * FMath::Abs(Spread));
			const float LeafDepth = Random.FRand();
			const TArray<FVector2f> Line = Curve(Base, 0.5f * PI + Spread, Rachis, Random.FRandRange(-0.25f, 0.25f), 6);
			Twig(Painter, Line, 0.006f, 0.003f, FLinearColor(0.07f, 0.09f, 0.03f));
			const int32 Pairs = Random.RandRange(3, 4);
			for (int32 Pair = 0; Pair < Pairs; ++Pair)
			{
				float RachisDir = 0.f;
				const float S = 0.22f + 0.78f * (Pair + 0.5f) / Pairs;
				const FVector2f At = PointOn(Line, S, RachisDir);
				for (const float Side : { -1.f, 1.f })
				{
					const TArray<FVector2f> Pinna = Curve(At, RachisDir + Side * Random.FRandRange(0.8f, 1.05f), Random.FRandRange(0.15f, 0.21f) * (0.7f + 0.45f * S),
						-Side * Random.FRandRange(0.1f, 0.3f), 4);
					Twig(Painter, Pinna, 0.003f, 0.002f, FLinearColor(0.08f, 0.1f, 0.035f));
					const int32 Leaflets = Random.RandRange(6, 8);
					for (int32 K = 0; K < Leaflets; ++K)
					{
						float PinnaDir = 0.f;
						const float Q = 0.12f + 0.88f * (K + 0.5f) / Leaflets;
						const FVector2f LeafletAt = PointOn(Pinna, Q, PinnaDir);
						const float Size = 0.75f + 0.45f * Q;
						for (const float LeafSide : { -1.f, 1.f })
						{
							const float Depth = FMath::Clamp(LeafDepth * 0.6f + Q * 0.25f + Random.FRandRange(-0.1f, 0.1f), 0.f, 1.f);
							Jobs.Add(LeafletAt, PinnaDir + LeafSide * Random.FRandRange(0.95f, 1.3f), Random.FRandRange(0.028f, 0.036f) * Size, Random.FRandRange(0.014f, 0.018f) * Size,
								Depth, Pick(Green, Depth, Random), 0, 0.1f);
						}
					}
				}
			}
		}
		PaintJobs(Painter, Jobs.List, { Leaflet });
		if (bFlowers)
		{
			// Powder puffs: long pink stamens, white at their bases, standing out of the leaves.
			for (int32 Head = 0; Head < 3; ++Head)
			{
				const FVector2f Center(Random.FRandRange(-0.22f, 0.22f), Random.FRandRange(0.35f, 0.7f));
				for (int32 Stamen = 0; Stamen < 70; ++Stamen)
				{
					const float Angle = Random.FRandRange(0.f, 2.f * PI);
					const FVector2f End = Center + Dir2(Angle) * Random.FRandRange(0.03f, 0.055f);
					Painter.Line(Center, End, 0.0028f, 0.0018f, FMath::Lerp(FLinearColor(0.75f, 0.62f, 0.62f), FLinearColor(0.62f, 0.12f, 0.28f), Random.FRandRange(0.5f, 1.f)));
					Painter.Disc(End, 0.0025f, FLinearColor(0.55f, 0.05f, 0.12f), 0.f);
				}
			}
		}
	}

	/**
	 * Banyan (card about 85 cm): a stout twig with broad, blunt, leathery leaves alternate along it, very dark green,
	 * their pale veins and midribs showing, a pointed bud at the tip; one cell with pairs of small red figs in the axils.
	 */
	void PaintBanyan(const FPainter& Painter, int32 Seed, bool bFigs)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.01f, 0.026f, 0.01f }, { 0.017f, 0.044f, 0.015f }, { 0.028f, 0.068f, 0.022f }, { 0.045f, 0.098f, 0.032f }, { 0.068f, 0.135f, 0.045f } };
		FLeafStyle Leaf;
		Leaf.WidestAt = 0.46f;
		Leaf.BaseShape = 0.45f;
		Leaf.TipShape = 0.55f;
		Leaf.Fold = 0.18f;
		Leaf.Rib = 0.6f;
		Leaf.Veins = 0.75f;
		Leaf.VeinCount = 6.5f;
		Leaf.VeinSlant = 0.32f;
		Leaf.Gloss = 0.5f;
		Leaf.Petiole = 0.16f;
		FLeafStyle Bud;
		Bud.WidestAt = 0.3f;
		Bud.TipShape = 2.f;
		Bud.Fold = 0.4f;
		const TArray<FVector2f> Shoot = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.22f, 0.22f), 0.7f, Random.FRandRange(-0.35f, 0.35f), 7);
		Twig(Painter, Shoot, 0.018f, 0.008f, FLinearColor(0.09f, 0.075f, 0.05f));
		FJobs Jobs;
		Jobs.Random = &Random;
		TArray<TPair<FVector2f, float>> Axils;
		const int32 Count = Random.RandRange(7, 9);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			float Dir = 0.f;
			const float T = 0.1f + 0.82f * (Index + 0.5f) / Count;
			const FVector2f At = PointOn(Shoot, T, Dir);
			const float Side = Index % 2 ? 1.f : -1.f;
			const float Depth = Random.FRandRange(0.1f, 0.85f);
			Jobs.Add(At, Dir + Side * Random.FRandRange(0.5f, 0.95f), Random.FRandRange(0.19f, 0.24f) * (0.85f + 0.2f * T), Random.FRandRange(0.1f, 0.125f) * (0.85f + 0.2f * T), Depth,
				Pick(Green, Depth, Random));
			Axils.Add({ At, Dir + Side * 0.4f });
		}
		float TipDir = 0.f;
		const FVector2f Tip = PointOn(Shoot, 1.f, TipDir);
		Jobs.Add(Tip, TipDir, 0.06f, 0.016f, 1.f, FLinearColor(0.11f, 0.16f, 0.05f), 1, 0.f);
		PaintJobs(Painter, Jobs.List, { Leaf, Bud });
		if (bFigs)
		{
			for (int32 Index = 0; Index < Axils.Num(); Index += 2)
			{
				for (int32 Fig = 0; Fig < 2; ++Fig)
				{
					const FVector2f At = Axils[Index].Key + Dir2(Axils[Index].Value + (Fig ? 0.6f : -0.2f)) * 0.024f;
					const FLinearColor Color = FMath::Lerp(FLinearColor(0.42f, 0.07f, 0.03f), FLinearColor(0.6f, 0.2f, 0.05f), Random.FRand());
					Painter.Disc(At, Random.FRandRange(0.014f, 0.018f), Color, 1.f);
				}
			}
		}
	}

	/**
	 * Casuarina (hanging card about 70 cm): a thin woody twig across the top, hundreds of fine jointed needle-like
	 * branchlets hanging from it in tassels, one from each of its nodes with a gap between, splaying a little and turning
	 * straight down under their weight (so a crown reads as soft hanging streaks, even far off, not a solid curtain),
	 * grey-green, paler at their tips, a few dry and brown; one cell with small cones on the twig.
	 */
	void PaintCasuarina(const FPainter& Painter, int32 Seed, int32 Count, bool bCones)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Palette = { { 0.045f, 0.064f, 0.044f }, { 0.07f, 0.094f, 0.062f }, { 0.1f, 0.128f, 0.082f }, { 0.135f, 0.165f, 0.104f }, { 0.18f, 0.21f, 0.132f } };
		const float Out = Random.FRandRange(0.15f, 0.45f);
		const float Heading = Random.FRand() < 0.5f ? Out : PI - Out;
		const TArray<FVector2f> Shoot = Curve(FVector2f::ZeroVector, Heading, 0.4f, Random.FRandRange(-0.4f, 0.4f), 5);
		Twig(Painter, Shoot, 0.011f, 0.005f, FLinearColor(0.09f, 0.065f, 0.045f));
		struct FStrand
		{
			FVector2f Start;
			float Angle = 0.f;
			/** Its own gentle curve, so neighbours never lie parallel. */
			float Curl = 0.f;
			float Length = 0.f;
			float Depth = 0.f;
			FLinearColor Color;
		};
		TArray<FStrand> Strands;
		const int32 Tassels = FMath::Max(Count / 28, 4);
		for (int32 Tassel = 0; Tassel < Tassels; ++Tassel)
		{
			const float At = 0.06f + 0.94f * (Tassel + Random.FRandRange(0.2f, 0.8f)) / Tassels;
			const float Hang = Random.FRandRange(0.38f, 0.72f);
			const float Lean = Random.FRandRange(-0.25f, 0.25f);
			const float TasselDepth = Random.FRand();
			const int32 InTassel = FMath::Max(FMath::RoundToInt(Count / static_cast<float>(Tassels) * static_cast<float>(Random.FRandRange(0.7f, 1.3f))), 6);
			for (int32 Index = 0; Index < InTassel; ++Index)
			{
				FStrand& Strand = Strands.AddDefaulted_GetRef();
				float Dir = 0.f;
				Strand.Start = PointOn(Shoot, FMath::Clamp(At + static_cast<float>(Random.FRandRange(-0.015f, 0.015f)), 0.f, 1.f), Dir);
				// Splayed about 15-25 degrees either way, a soft tassel rather than a stiff fringe.
				const float Splay = Lean + Random.FRandRange(-0.42f, 0.42f);
				Strand.Angle = 0.5f * PI + Splay;
				Strand.Curl = Random.FRandRange(-0.05f, 0.05f);
				Strand.Length = Hang * Random.FRandRange(0.55f, 1.f) * (1.f - 0.3f * FMath::Abs(Splay));
				Strand.Depth = FMath::Clamp(TasselDepth + Random.FRandRange(-0.12f, 0.12f), 0.f, 1.f);
				Strand.Color = Random.FRand() < 0.05f ? Scaled(FLinearColor(0.16f, 0.11f, 0.06f), Random.FRandRange(0.8f, 1.2f)) : Pick(Palette, Strand.Depth, Random);
			}
		}
		Strands.StableSort([](const FStrand& A, const FStrand& B) { return A.Depth < B.Depth; });
		constexpr int32 Segments = 7;
		for (const FStrand& Strand : Strands)
		{
			FVector2f At = Strand.Start;
			float Angle = Strand.Angle;
			for (int32 Segment = 0; Segment < Segments; ++Segment)
			{
				// Weight turns it down slowly; its own curve bends it on the way.
				Angle = FMath::Lerp(Angle, 0.5f * PI, 0.12f) + Strand.Curl;
				const FVector2f Next = At + Dir2(Angle) * (Strand.Length / Segments);
				const float T0 = static_cast<float>(Segment) / Segments;
				const float T1 = (Segment + 1.f) / Segments;
				const FLinearColor Color = Segment == Segments - 1 ? FMath::Lerp(Strand.Color, FLinearColor(0.12f, 0.13f, 0.08f), 0.4f) : Strand.Color;
				// Fine as a needle: a tassel reads as threads with sky between them, not as a brush or a pane.
				Painter.Line(At, Next, FMath::Lerp(0.0034f, 0.002f, T0), FMath::Lerp(0.0034f, 0.002f, T1), Color);
				// The joint: a faint sheath of tiny scale leaves, barely wider than the needle.
				const FVector2f Along = Dir2(Angle) * 0.0015f;
				Painter.Line(Next - Along, Next + Along, 0.004f, 0.004f, Scaled(Strand.Color, 0.78f));
				At = Next;
			}
		}
		if (bCones)
		{
			for (int32 Cone = 0; Cone < 4; ++Cone)
			{
				float Dir = 0.f;
				const FVector2f At = PointOn(Shoot, Random.FRandRange(0.2f, 0.9f), Dir) + FVector2f(0.f, 0.02f);
				Painter.Disc(At, Random.FRandRange(0.012f, 0.016f), FLinearColor(0.12f, 0.08f, 0.05f), 1.f);
			}
		}
	}

	/**
	 * Mast tree, debdaru (hanging card about 75 cm): a short twig with long, narrow leaves hanging from it, their margins
	 * strongly waved, dark glossy green: the drooping curtain the tree is known for.
	 */
	void PaintDebdaru(const FPainter& Painter, int32 Seed, int32 Count)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.01f, 0.03f, 0.011f }, { 0.017f, 0.05f, 0.017f }, { 0.028f, 0.076f, 0.025f }, { 0.044f, 0.105f, 0.035f }, { 0.066f, 0.14f, 0.046f } };
		FLeafStyle Leaf;
		Leaf.WidestAt = 0.3f;
		Leaf.BaseShape = 0.75f;
		Leaf.TipShape = 1.55f;
		Leaf.Fold = 0.4f;
		Leaf.Rib = 0.35f;
		Leaf.Veins = 0.25f;
		Leaf.VeinCount = 14.f;
		Leaf.VeinSlant = 0.2f;
		Leaf.Gloss = 0.6f;
		Leaf.Wave = 0.2f;
		Leaf.WaveCount = 5.5f;
		Leaf.Twist = 0.22f;
		Leaf.Petiole = 0.04f;
		const float Out = Random.FRandRange(0.25f, 0.6f);
		const TArray<FVector2f> Shoot = Curve(FVector2f::ZeroVector, Random.FRand() < 0.5f ? Out : PI - Out, 0.26f, Random.FRandRange(-0.3f, 0.3f), 4);
		Twig(Painter, Shoot, 0.012f, 0.006f, FLinearColor(0.08f, 0.07f, 0.05f));
		FJobs Jobs;
		Jobs.Random = &Random;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			float Dir = 0.f;
			const FVector2f At = PointOn(Shoot, 0.08f + 0.92f * (Index + 0.5f) / Count, Dir);
			const float Depth = Random.FRand();
			Jobs.Add(At, 0.5f * PI + Random.FRandRange(-0.4f, 0.4f) + (Index % 2 ? 0.12f : -0.12f), Random.FRandRange(0.3f, 0.42f), Random.FRandRange(0.038f, 0.05f), Depth,
				Pick(Green, Depth, Random), 0, 0.2f);
		}
		PaintJobs(Painter, Jobs.List, { Leaf });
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
	 * Ixora (card about 50 cm): a stem with opposite pairs of glossy oblong leaves, every other pair turned toward the
	 * eye; flowering, a domed head of small four-petalled scarlet flowers at its tip.
	 */
	void PaintIxora(const FPainter& Painter, int32 Seed, bool bFlowers)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.014f, 0.04f, 0.013f }, { 0.024f, 0.066f, 0.02f }, { 0.04f, 0.1f, 0.03f }, { 0.062f, 0.14f, 0.042f }, { 0.092f, 0.185f, 0.058f } };
		FLeafStyle Leaf;
		Leaf.WidestAt = 0.5f;
		Leaf.BaseShape = 0.7f;
		Leaf.TipShape = 0.9f;
		Leaf.Fold = 0.3f;
		Leaf.Rib = 0.3f;
		Leaf.Veins = 0.35f;
		Leaf.VeinCount = 9.f;
		Leaf.VeinSlant = 0.3f;
		Leaf.Gloss = 0.6f;
		Leaf.Petiole = 0.05f;
		FLeafStyle Petal;
		Petal.WidestAt = 0.55f;
		Petal.BaseShape = 0.5f;
		Petal.TipShape = 0.5f;
		Petal.Fold = 0.1f;
		Petal.Rib = 0.f;
		const TArray<FVector2f> Stem = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.15f, 0.15f), 0.58f, Random.FRandRange(-0.25f, 0.25f), 6);
		Twig(Painter, Stem, 0.014f, 0.008f, FLinearColor(0.08f, 0.07f, 0.05f));
		FJobs Jobs;
		Jobs.Random = &Random;
		int32 PairIndex = 0;
		for (float S = 0.14f; S <= 0.98f; S += 0.11f, ++PairIndex)
		{
			float Dir = 0.f;
			const FVector2f At = PointOn(Stem, S, Dir);
			const float Turned = PairIndex % 2 ? 0.55f : 1.f;
			for (const float Side : { -1.f, 1.f })
			{
				const float Depth = FMath::Clamp(0.3f + 0.5f * S + Random.FRandRange(-0.15f, 0.15f), 0.f, 1.f);
				Jobs.Add(At, Dir + Side * Random.FRandRange(0.6f, 0.95f), Random.FRandRange(0.17f, 0.22f) * (1.f - 0.15f * S) * Turned, Random.FRandRange(0.06f, 0.075f), Depth,
					Pick(Green, Depth, Random));
			}
		}
		PaintJobs(Painter, Jobs.List, { Leaf });
		if (bFlowers)
		{
			float Dir = 0.f;
			const FVector2f Head = PointOn(Stem, 1.f, Dir) + Dir2(Dir) * 0.06f;
			struct FFloret
			{
				FVector2f At;
				float Spin;
				FLinearColor Color;
			};
			TArray<FFloret> Florets;
			for (int32 Index = 0; Index < 42; ++Index)
			{
				const FVector2f Offset = Dir2(Random.FRandRange(0.f, 2.f * PI)) * FMath::Sqrt(Random.FRand()) * 0.085f;
				Florets.Add({ Head + FVector2f(Offset.X, Offset.Y * 0.75f), static_cast<float>(Random.FRandRange(0.f, 0.5f * PI)),
					FMath::Lerp(FLinearColor(0.6f, 0.025f, 0.018f), FLinearColor(0.86f, 0.07f, 0.03f), Random.FRand()) });
			}
			Florets.StableSort([](const FFloret& A, const FFloret& B) { return A.At.Y < B.At.Y; });
			for (const FFloret& Floret : Florets)
			{
				for (int32 PetalIndex = 0; PetalIndex < 4; ++PetalIndex)
				{
					Painter.Leaf(Floret.At, Floret.Spin + PetalIndex * 0.5f * PI, 0.022f, 0.016f, Floret.Color, Petal);
				}
				Painter.Disc(Floret.At, 0.0035f, Scaled(Floret.Color, 0.55f), 0.f);
			}
		}
	}

	/**
	 * Wild morning glory, dhol kolmi (card about 55 cm): a stem with heart-shaped leaves alternate on long stalks, soft
	 * mid-green; flowering, pale pink funnels with a dark magenta throat.
	 */
	void PaintKolmi(const FPainter& Painter, int32 Seed, bool bFlowers)
	{
		FRandomStream Random(Seed);
		const TArray<FLinearColor> Green = { { 0.02f, 0.045f, 0.014f }, { 0.032f, 0.07f, 0.02f }, { 0.05f, 0.1f, 0.028f }, { 0.075f, 0.135f, 0.038f }, { 0.105f, 0.17f, 0.05f } };
		FLeafStyle Leaf;
		Leaf.WidestAt = 0.3f;
		Leaf.BaseShape = 0.3f;
		Leaf.TipShape = 1.3f;
		Leaf.Fold = 0.2f;
		Leaf.Rib = 0.3f;
		Leaf.Veins = 0.5f;
		Leaf.VeinCount = 7.f;
		Leaf.VeinSlant = 0.35f;
		Leaf.Gloss = 0.2f;
		Leaf.Petiole = 0.3f;
		const TArray<FVector2f> Stem = Curve(FVector2f::ZeroVector, 0.5f * PI + Random.FRandRange(-0.15f, 0.15f), 0.72f, Random.FRandRange(-0.3f, 0.3f), 7);
		Twig(Painter, Stem, 0.012f, 0.007f, FLinearColor(0.1f, 0.12f, 0.06f));
		FJobs Jobs;
		Jobs.Random = &Random;
		const int32 Count = Random.RandRange(5, 7);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			float Dir = 0.f;
			const FVector2f At = PointOn(Stem, 0.1f + 0.85f * (Index + 0.5f) / Count, Dir);
			const float Side = Index % 2 ? 1.f : -1.f;
			const float Depth = Random.FRand();
			Jobs.Add(At, Dir + Side * Random.FRandRange(0.55f, 1.05f), Random.FRandRange(0.28f, 0.34f), Random.FRandRange(0.17f, 0.21f), Depth, Pick(Green, Depth, Random));
		}
		PaintJobs(Painter, Jobs.List, { Leaf });
		if (bFlowers)
		{
			float Dir = 0.f;
			const FVector2f Top = PointOn(Stem, 1.f, Dir);
			const int32 Flowers = Random.RandRange(3, 5);
			for (int32 Flower = 0; Flower < Flowers; ++Flower)
			{
				const FVector2f At = Top + Dir2(Dir + Random.FRandRange(-0.9f, 0.9f)) * Random.FRandRange(0.03f, 0.14f);
				const float Radius = Random.FRandRange(0.045f, 0.055f);
				Painter.Disc(At, Radius, FMath::Lerp(FLinearColor(0.55f, 0.2f, 0.4f), FLinearColor(0.7f, 0.32f, 0.53f), Random.FRand()), 0.25f);
				for (int32 Rib = 0; Rib < 5; ++Rib)
				{
					const float Angle = Rib * 2.f * PI / 5.f + Random.FRandRange(-0.1f, 0.1f);
					Painter.Line(At, At + Dir2(Angle) * Radius * 0.92f, 0.003f, 0.0015f, FLinearColor(0.42f, 0.12f, 0.3f));
				}
				Painter.Disc(At, Radius * 0.32f, FLinearColor(0.32f, 0.05f, 0.18f), 0.f);
			}
		}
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
	 * are sharpened, so leaves finer than a pixel at range (casuarina needles) stay separate strands instead of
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
		Out.Texture = SaveSheetTexture(FString::Printf(TEXT("T_BD_Leaves_%s"), IronveilMapPlantTextures::SheetName(Sheet)), Canvas, Sheet == ESheet::Casuarina);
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
	case EBark::Mango: return TEXT("Mango");
	case EBark::Rain: return TEXT("Rain");
	case EBark::Banyan: return TEXT("Banyan");
	case EBark::Casuarina: return TEXT("Casuarina");
	case EBark::Debdaru: return TEXT("Debdaru");
	case EBark::Palm: return TEXT("Palm");
	case EBark::Bamboo: return TEXT("Bamboo");
	case EBark::Banana: return TEXT("Banana");
	default: return TEXT("Unknown");
	}
}

const TCHAR* IronveilMapPlantTextures::SheetName(ESheet Sheet)
{
	switch (Sheet)
	{
	case ESheet::Mango: return TEXT("Mango");
	case ESheet::Rain: return TEXT("Rain");
	case ESheet::Banyan: return TEXT("Banyan");
	case ESheet::Casuarina: return TEXT("Casuarina");
	case ESheet::Debdaru: return TEXT("Debdaru");
	case ESheet::Bamboo: return TEXT("Bamboo");
	case ESheet::Shrub: return TEXT("Shrub");
	case ESheet::Banana: return TEXT("Banana");
	case ESheet::Palm: return TEXT("Palm");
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
		{ EBark::Mango, 1024, 9.f, &MangoBark, 90.f },
		{ EBark::Rain, 1024, 11.f, &RainBark, 115.f },
		{ EBark::Banyan, 1024, 5.f, &BanyanBark, 140.f },
		{ EBark::Casuarina, 512, 8.f, &CasuarinaBark, 70.f },
		{ EBark::Debdaru, 512, 5.f, &DebdaruBark, 70.f },
		{ EBark::Palm, 1024, 8.f, &PalmBark, 108.f },
		{ EBark::Bamboo, 512, 6.f, &BambooCulm, 30.f },
		{ EBark::Banana, 512, 5.f, &BananaStem, 70.f } };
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
	// Every sheet: cells 0 and 1 single sprays (for a crown's edge and close by), 2 and 3 clumps of them (its mass).
	auto Upright = [](int32 Count, float Share, float Fan, float Stalk, const FLinearColor& Wood)
	{
		FClump Clump;
		Clump.Count = Count;
		Clump.Share = Share;
		Clump.Fan = Fan;
		Clump.Stalk = Stalk;
		Clump.Wood = Wood;
		return Clump;
	};
	auto Hanging = [](int32 Count, float Share, const FVector2f& Spread, const FLinearColor& Wood)
	{
		FClump Clump;
		Clump.Count = Count;
		Clump.Share = Share;
		Clump.bHanging = true;
		Clump.Spread = Spread;
		Clump.Wood = Wood;
		Clump.WoodWidth = 0.016f;
		return Clump;
	};
	At(ESheet::Mango) = SpraySheet(ESheet::Mango, false, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			// A whorl; a flush of copper young leaves.
			PaintMango(Painter, 1201 + Cell, Cell == 0 ? 0 : 2);
			return 1.f;
		}
		const FClump Clump = Upright(Cell == 2 ? 4 : 5, 0.5f, 1.05f, 0.22f, FLinearColor(0.07f, 0.06f, 0.035f));
		PaintClump(Painter, 1301 + Cell, Clump, [Cell](const FPainter& Sub, int32 Index) { PaintMango(Sub, 1311 + Cell * 10 + Index, Index % 3 == 1 ? 3 : 0); });
		return Clump.Share;
	});
	At(ESheet::Rain) = SpraySheet(ESheet::Rain, false, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			PaintRain(Painter, 1211 + Cell, 4, Cell == 1);
			return 1.f;
		}
		const FClump Clump = Upright(4, 0.5f, 0.9f, 0.2f, FLinearColor(0.06f, 0.05f, 0.035f));
		PaintClump(Painter, 1321 + Cell, Clump, [Cell, &Clump](const FPainter& Sub, int32 Index) { PaintRain(Sub, 1331 + Cell * 10 + Index, 3 + Index % 2, Cell == 3 && Index == Clump.Count - 1); });
		return Clump.Share;
	});
	At(ESheet::Banyan) = SpraySheet(ESheet::Banyan, false, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			PaintBanyan(Painter, 1221 + Cell, Cell == 1);
			return 1.f;
		}
		const FClump Clump = Upright(4, 0.5f, 0.95f, 0.18f, FLinearColor(0.09f, 0.075f, 0.05f));
		PaintClump(Painter, 1341 + Cell, Clump, [Cell](const FPainter& Sub, int32 Index) { PaintBanyan(Sub, 1351 + Cell * 10 + Index, Cell == 3 && Index % 2 == 1); });
		return Clump.Share;
	});
	At(ESheet::Casuarina) = SpraySheet(ESheet::Casuarina, true, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			// Loose tassels with sky between them: fewer strands than a brush.
			PaintCasuarina(Painter, 1231 + Cell, Cell == 1 ? 125 : 160, Cell == 1);
			return 1.f;
		}
		// Separate wisps with sky between them, spread wide and at different depths, so even a far crown reads as
		// drooping tassels and not one blob.
		const FClump Clump = Hanging(Cell == 2 ? 4 : 5, 0.5f, FVector2f(0.24f, 0.2f), FLinearColor(0.09f, 0.065f, 0.045f));
		PaintClump(Painter, 1361 + Cell, Clump, [Cell](const FPainter& Sub, int32 Index) { PaintCasuarina(Sub, 1371 + Cell * 10 + Index, 70, Cell == 3 && Index == 0); });
		return Clump.Share;
	});
	At(ESheet::Debdaru) = SpraySheet(ESheet::Debdaru, true, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			PaintDebdaru(Painter, 1241 + Cell, 9 + Cell);
			return 1.f;
		}
		const FClump Clump = Hanging(Cell == 2 ? 4 : 5, 0.6f, FVector2f(0.15f, 0.2f), FLinearColor(0.08f, 0.07f, 0.05f));
		PaintClump(Painter, 1381 + Cell, Clump, [Cell](const FPainter& Sub, int32 Index) { PaintDebdaru(Sub, 1391 + Cell * 10 + Index, 8 + Index % 3); });
		return Clump.Share;
	});
	At(ESheet::Bamboo) = SpraySheet(ESheet::Bamboo, false, [&](const FPainter& Painter, int32 Cell)
	{
		if (Cell < 2)
		{
			PaintBamboo(Painter, 1251 + Cell, Cell == 1);
			return 1.f;
		}
		const FClump Clump = Upright(4, 0.5f, 0.9f, 0.15f, FLinearColor(0.12f, 0.14f, 0.05f));
		PaintClump(Painter, 1401 + Cell, Clump, [Cell](const FPainter& Sub, int32 Index) { PaintBamboo(Sub, 1411 + Cell * 10 + Index, Cell == 3 && Index == 0); });
		return Clump.Share;
	});
	At(ESheet::Shrub) = SpraySheet(ESheet::Shrub, false, [&](const FPainter& Painter, int32 Cell)
	{
		// Ixora: a spray and a flowering clump; dhol kolmi: the same.
		const bool bIxora = Cell % 2 == 0;
		if (Cell < 2)
		{
			if (bIxora)
			{
				PaintIxora(Painter, 1261, false);
			}
			else
			{
				PaintKolmi(Painter, 1263, false);
			}
			return 1.f;
		}
		const FClump Clump = bIxora ? Upright(3, 0.6f, 0.7f, 0.12f, FLinearColor(0.08f, 0.07f, 0.05f)) : Upright(3, 0.55f, 0.5f, 0.1f, FLinearColor(0.1f, 0.12f, 0.06f));
		PaintClump(Painter, 1421 + Cell, Clump, [bIxora](const FPainter& Sub, int32 Index)
		{
			if (bIxora)
			{
				PaintIxora(Sub, 1431 + Index, Index != 0);
			}
			else
			{
				PaintKolmi(Sub, 1441 + Index, Index == 2);
			}
		});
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
