#include "IronveilMapArt.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapConifers.h"
#include "IronveilMapFoliage.h"
#include "IronveilMapGeography.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapFittings.h"
#include "IronveilMapGround.h"
#include "IronveilMapHouseParts.h"
#include "IronveilMapLayout.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMapProps.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

FString IronveilMapArt::ArtRoot = TEXT("/Game/Maps/BengalDelta/Art");
const TCHAR* const IronveilMapArt::SliceArtRoot = TEXT("/Game/Maps/Slice/Art");

namespace
{
	// ---------------------------------------------------------------------------------------------------------------
	// Noise that tiles: the lattice wraps every Period cells, so a texture drawn with it repeats without a seam.

	float Hash2(int32 X, int32 Y, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Value noise 0..1 at (X, Y) in cells, wrapping every Period cells. */
	float TileNoise(float X, float Y, int32 Period, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = FMath::SmoothStep(0.f, 1.f, X - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, Y - IY);
		auto At = [&](int32 CX, int32 CY) { return Hash2(((CX % Period) + Period) % Period, ((CY % Period) + Period) % Period, Seed); };
		return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
	}

	/**
	 * Value noise 0..1 stretched one way: CellsX cells across the texture and CellsY down it, wrapping each way, for
	 * features long in one direction (strands of straw).
	 */
	float StreakNoise(float U, float V, int32 CellsX, int32 CellsY, int32 Seed)
	{
		const float X = U * CellsX;
		const float Y = V * CellsY;
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = FMath::SmoothStep(0.f, 1.f, X - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, Y - IY);
		auto At = [&](int32 CX, int32 CY) { return Hash2(((CX % CellsX) + CellsX) % CellsX, ((CY % CellsY) + CellsY) % CellsY, Seed); };
		return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
	}

	/** Fractal noise 0..1 over a texture: U, V in 0..1, BaseCells across at the coarsest octave. */
	float TileFbm(float U, float V, int32 BaseCells, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Weight = 0.5f;
		float Total = 0.f;
		int32 Cells = BaseCells;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += TileNoise(U * Cells, V * Cells, Cells, Seed + Octave * 31) * Weight;
			Total += Weight;
			Weight *= 0.5f;
			Cells *= 2;
		}
		return Sum / Total;
	}

	using FPixelFunction = TFunctionRef<FLinearColor(float /*U*/, float /*V*/)>;

	TArray<FLinearColor> Draw(int32 Size, FPixelFunction Pixel)
	{
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				Pixels[Y * Size + X] = Pixel((X + 0.5f) / Size, (Y + 0.5f) / Size);
			}
		}
		return Pixels;
	}

	FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float Alpha)
	{
		return FMath::Lerp(A, B, FMath::Clamp(Alpha, 0.f, 1.f));
	}

	/**
	 * A tiling normal map from a drawn texture, its brightness read as height (2026-12-21 look-and-feel audit 1: every
	 * surface was flat colour, so a wall's bricks, a sheet's ribs and a board's joints vanished in the sun). The painters
	 * draw joints, grooves, troughs and pits dark, so dark reads as low. The shade is spread to 0..1 first, then DepthCm
	 * is the relief from the darkest texel to the lightest and TileCm the width the texture covers, so slopes are true to
	 * size. Slopes from a Sobel filter (smoother than one texel's step). Stored the engine's way round: X along U, Y along
	 * V (down the texture), each pointing toward lower ground.
	 */
	TArray<FLinearColor> NormalsFromShade(const TArray<FLinearColor>& Pixels, int32 Size, float TileCm, float DepthCm)
	{
		TArray<float> Height;
		Height.SetNumUninitialized(Pixels.Num());
		float Low = TNumericLimits<float>::Max();
		float High = TNumericLimits<float>::Lowest();
		for (int32 Index = 0; Index < Pixels.Num(); ++Index)
		{
			Height[Index] = Pixels[Index].GetLuminance();
			Low = FMath::Min(Low, Height[Index]);
			High = FMath::Max(High, Height[Index]);
		}
		const float Scale = DepthCm / FMath::Max(High - Low, 1e-4f);
		const float Texel = TileCm / Size;
		auto At = [&](int32 X, int32 Y) { return Height[((Y + Size) % Size) * Size + (X + Size) % Size] * Scale; };
		TArray<FLinearColor> Normals;
		Normals.SetNumUninitialized(Pixels.Num());
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float AlongU = (At(X + 1, Y - 1) + 2.f * At(X + 1, Y) + At(X + 1, Y + 1)) - (At(X - 1, Y - 1) + 2.f * At(X - 1, Y) + At(X - 1, Y + 1));
				const float AlongV = (At(X - 1, Y + 1) + 2.f * At(X, Y + 1) + At(X + 1, Y + 1)) - (At(X - 1, Y - 1) + 2.f * At(X, Y - 1) + At(X + 1, Y - 1));
				const FVector3f Normal = FVector3f(-AlongU / (8.f * Texel), -AlongV / (8.f * Texel), 1.f).GetSafeNormal();
				Normals[Y * Size + X] = FLinearColor(0.5f + 0.5f * Normal.X, 0.5f + 0.5f * Normal.Y, 0.5f + 0.5f * Normal.Z, 1.f);
			}
		}
		return Normals;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The tiling textures. Each covers the tile size its material uses (noted per texture), so features are true to size.

	/** 4 m: short grass in soft clumps, without features big enough to show the repeat. */
	FLinearColor GrassPixel(float U, float V)
	{
		const float Large = TileFbm(U, V, 8, 4, 11);
		const float Blades = TileNoise(U * 256.f, V * 256.f, 256, 12) * 0.6f + TileNoise(U * 128.f, V * 128.f, 128, 14) * 0.4f;
		const float Dry = FMath::SmoothStep(0.6f, 0.85f, TileFbm(U, V, 12, 2, 13));
		FLinearColor Color = Mix(FLinearColor(0.06f, 0.135f, 0.032f), FLinearColor(0.095f, 0.2f, 0.045f), Large);
		Color = Mix(Color, FLinearColor(0.15f, 0.18f, 0.06f), Dry * 0.25f);
		return Color * (0.82f + 0.36f * Blades);
	}

	/** 4 m: packed earth with pebbles. */
	FLinearColor DirtPixel(float U, float V)
	{
		const float Large = TileFbm(U, V, 5, 4, 21);
		const float Pebble = FMath::SmoothStep(0.82f, 0.9f, TileNoise(U * 140.f, V * 140.f, 140, 22));
		const float Fine = TileNoise(U * 300.f, V * 300.f, 300, 23);
		FLinearColor Color = Mix(FLinearColor(0.15f, 0.095f, 0.055f), FLinearColor(0.23f, 0.16f, 0.1f), Large);
		Color = Mix(Color, FLinearColor(0.27f, 0.23f, 0.19f), Pebble * 0.6f);
		return Color * (0.85f + 0.3f * Fine);
	}

	/**
	 * 4 m: pale grey-white sand with wind ripples, as on the user's reference beach (2026-12-14): the ripples' crests
	 * sharp and their troughs soft, so they read as ridges rather than stripes.
	 */
	FLinearColor SandPixel(float U, float V)
	{
		const float Warp = TileFbm(U, V, 4, 3, 31);
		const float Ripple = FMath::Pow(0.5f + 0.5f * FMath::Sin((U * 18.f + Warp * 3.f) * 2.f * PI), 3.f);
		const float Fine = TileNoise(U * 380.f, V * 380.f, 380, 32);
		FLinearColor Color = Mix(FLinearColor(0.46f, 0.44f, 0.39f), FLinearColor(0.63f, 0.61f, 0.55f), TileFbm(U, V, 3, 3, 33));
		return Color * (0.88f + 0.16f * Ripple + 0.12f * (Fine - 0.5f));
	}

	/** 4 m: wet delta mud with shiny puddles. */
	FLinearColor MudPixel(float U, float V)
	{
		const float Large = TileFbm(U, V, 4, 4, 41);
		const float Puddle = FMath::SmoothStep(0.66f, 0.72f, TileFbm(U, V, 6, 3, 42));
		FLinearColor Color = Mix(FLinearColor(0.08f, 0.065f, 0.045f), FLinearColor(0.15f, 0.12f, 0.08f), Large);
		return Mix(Color, FLinearColor(0.05f, 0.06f, 0.06f), Puddle * 0.7f);
	}

	/**
	 * 4 m: a ripe grain field from above (2026-12-14, the user's reference field): pale straw in drill rows 25 cm apart
	 * over dry earth, the rows wavering, the cut stalks in each a fine speckle, loose straw lying about and bare earth
	 * showing in soft patches; under the standing grain, and the stubble of the cut plot.
	 */
	FLinearColor FieldPixel(float U, float V)
	{
		const float Wobble = (TileFbm(U, V, 8, 2, 55) - 0.5f) * 0.25f;
		const float Row = FMath::Fmod(U * 16.f + Wobble, 1.f);
		// Straw lies between the rows too, so they show as a texture rather than hard stripes (slice review 5, 2026-12-22:
		// the stubble read as a striped sheet; the rows' contrast halved at the same mean).
		const float InRow = 0.4f + 0.6f * (1.f - FMath::SmoothStep(0.15f, 0.45f, FMath::Abs(Row - 0.5f)));
		const float Stalks = TileNoise(U * 256.f, V * 256.f, 256, 51);
		const float Loose = StreakNoise(U, V, 48, 192, 57);
		const float Straw = FMath::Clamp(InRow * (0.4f + 0.6f * Stalks) * 0.52f + 0.25f * Loose + 0.1f * Stalks, 0.f, 1.f);
		const float Bare = FMath::SmoothStep(0.6f, 0.76f, TileFbm(U, V, 3, 3, 58));
		const FLinearColor Earth = Mix(FLinearColor(0.12f, 0.085f, 0.045f), FLinearColor(0.17f, 0.12f, 0.065f), TileFbm(U, V, 4, 3, 52));
		const FLinearColor Gold = Mix(FLinearColor(0.28f, 0.21f, 0.09f), FLinearColor(0.4f, 0.31f, 0.14f), TileFbm(U, V, 3, 3, 53));
		return Mix(Mix(Earth, Gold, 0.3f + 0.7f * Straw), Earth, Bare * 0.5f);
	}

	/**
	 * 1.6 m: stacked straw, its stalks hanging down the sides in strands (the surface material runs V down a wall): old
	 * gold and brown, dark in the gaps between strands, greyed in patches where the weather has bleached the outer stalks.
	 */
	FLinearColor StrawPixel(float U, float V)
	{
		const float Warp = TileFbm(U, V, 6, 2, 61) - 0.5f;
		const float Strand = StreakNoise(U + Warp * 0.04f, V, 120, 8, 62);
		const float Fine = StreakNoise(U + Warp * 0.03f, V, 256, 20, 63);
		const float Fibre = Strand * 0.6f + Fine * 0.4f;
		const float Gap = 1.f - FMath::SmoothStep(0.12f, 0.38f, Fibre);
		const float Bleached = FMath::SmoothStep(0.52f, 0.72f, TileFbm(U, V, 5, 3, 64));
		FLinearColor Color = Mix(FLinearColor(0.2f, 0.135f, 0.045f), FLinearColor(0.42f, 0.31f, 0.12f), Fibre);
		Color = Mix(Color, FLinearColor(0.27f, 0.25f, 0.2f), Bleached * 0.55f);
		return Mix(Color, FLinearColor(0.05f, 0.035f, 0.015f), Gap * 0.85f);
	}

	/** 1 m: red bricks 25 x 7 cm in running bond, with mortar. */
	FLinearColor BrickPixel(float U, float V)
	{
		constexpr float Rows = 13.f;
		constexpr float Columns = 4.f;
		const float RowF = V * Rows;
		const int32 Row = FMath::FloorToInt(RowF);
		const float Shift = (Row % 2) * 0.5f;
		const float ColumnF = U * Columns + Shift;
		const int32 Column = FMath::FloorToInt(ColumnF);
		const float InRow = RowF - Row;
		const float InColumn = ColumnF - Column;
		const bool bMortar = InRow < 0.13f || InColumn < 0.04f;
		const float Tone = Hash2((Column % 4 + 4) % 4, Row, 61);
		const float Grain = TileNoise(U * 200.f, V * 200.f, 200, 62);
		if (bMortar)
		{
			return FLinearColor(0.32f, 0.3f, 0.27f) * (0.85f + 0.3f * Grain);
		}
		FLinearColor Brick = Mix(FLinearColor(0.3f, 0.08f, 0.04f), FLinearColor(0.45f, 0.16f, 0.07f), Tone);
		Brick = Mix(Brick, FLinearColor(0.2f, 0.08f, 0.05f), FMath::SmoothStep(0.85f, 1.f, Hash2(Column + 7, Row, 63)) * 0.6f);
		return Brick * (0.85f + 0.3f * Grain);
	}

	/**
	 * 1 m: clay roof tiles, three courses of five, each tile rounded across and shadowed under the course above, its
	 * colour varied tile by tile (the material tints the whole). Courses run along U; bTurned runs them along V.
	 */
	FLinearColor RoofTilePixel(float U, float V, bool bTurned)
	{
		if (bTurned)
		{
			Swap(U, V);
		}
		constexpr float Courses = 3.f;
		constexpr float Across = 5.f;
		const float RowF = V * Courses;
		const int32 Row = FMath::FloorToInt(RowF);
		const float InRow = RowF - Row;
		const float ColumnF = U * Across + (Row % 2) * 0.5f;
		const int32 Column = FMath::FloorToInt(ColumnF);
		const float InColumn = ColumnF - Column;
		const float Round = 0.72f + 0.28f * FMath::Sin(PI * InColumn);
		const float UnderLap = 1.f - 0.55f * FMath::SmoothStep(0.8f, 1.f, InRow);
		const float Tone = Hash2((Column % 5 + 5) % 5, Row % 3, 91);
		const float Grain = TileNoise(U * 160.f, V * 160.f, 160, 92);
		const FLinearColor Clay = Mix(FLinearColor(0.42f, 0.13f, 0.06f), FLinearColor(0.55f, 0.24f, 0.1f), Tone);
		return Clay * Round * UnderLap * (0.88f + 0.24f * Grain);
	}

	/** 1 m: slates, four courses of staggered rectangles with dark joints, each slate a slightly different grey. */
	FLinearColor SlatePixel(float U, float V, bool bTurned)
	{
		if (bTurned)
		{
			Swap(U, V);
		}
		constexpr float Courses = 4.f;
		constexpr float Across = 4.f;
		const float RowF = V * Courses;
		const int32 Row = FMath::FloorToInt(RowF);
		const float InRow = RowF - Row;
		const float ColumnF = U * Across + (Row % 2) * 0.5f;
		const int32 Column = FMath::FloorToInt(ColumnF);
		const float InColumn = ColumnF - Column;
		const bool bJoint = InRow > 0.93f || InColumn < 0.025f;
		const float Tone = Hash2((Column % 4 + 4) % 4, Row % 4, 93);
		const float Grain = TileFbm(U, V, 16, 2, 94);
		if (bJoint)
		{
			return FLinearColor(0.03f, 0.035f, 0.04f);
		}
		const float Shade = (0.16f + 0.08f * Tone) * (0.85f + 0.3f * Grain) * (1.f - 0.25f * FMath::SmoothStep(0.7f, 0.93f, InRow));
		return FLinearColor(Shade, Shade * 1.04f, Shade * 1.12f);
	}

	/**
	 * 2 m along one course of clay tiles (M_BD_Roof: U along the course, V from its upper edge down to its lip): eight
	 * tiles side by side, each cambered across and a little different in colour, one in a few fired darker, a dark joint
	 * between them widening where their lower corners are rounded off, grime gathered toward the lower edge where the
	 * rain runs off, and a few pale spots of lichen.
	 */
	FLinearColor TileCoursePixel(float U, float V)
	{
		constexpr int32 Across = 8;
		const float ColumnF = U * Across;
		const int32 Column = FMath::FloorToInt(ColumnF) % Across;
		const float In = ColumnF - FMath::FloorToInt(ColumnF);
		const float Edge = FMath::Min(In, 1.f - In);
		const float Corner = FMath::Max(0.f, (V - 0.88f) / 0.12f);
		const float JointWidth = 0.02f + 0.1f * Corner * Corner;
		const float Body = FMath::SmoothStep(JointWidth, JointWidth + 0.025f, Edge);
		const float Camber = 0.82f + 0.18f * FMath::Sin(PI * In);
		// The texture is 2 m across but one course (32 cm) down, so noise takes about six times the cells across as down
		// to come out round.
		FLinearColor Clay = Mix(FLinearColor(0.44f, 0.15f, 0.06f), FLinearColor(0.6f, 0.25f, 0.1f), Hash2(Column, 0, 301));
		if (Hash2(Column, 1, 302) > 0.78f)
		{
			Clay = Mix(Clay, FLinearColor(0.3f, 0.11f, 0.055f), 0.7f);
		}
		const float Grain = StreakNoise(U, V, 128, 20, 303);
		const float Grime = FMath::SmoothStep(0.5f, 1.f, V) * (0.4f + 0.6f * StreakNoise(U, V, 64, 4, 304));
		const float Shaded = FMath::Lerp(0.82f, 1.f, FMath::SmoothStep(0.f, 0.2f, V));
		FLinearColor Tile = Clay * Camber * Shaded * (0.86f + 0.28f * Grain) * (1.f - 0.3f * Grime);
		const float Patches = 0.6f * StreakNoise(U, V, 32, 4, 305) + 0.4f * StreakNoise(U, V, 64, 8, 306);
		const float Lichen = FMath::SmoothStep(0.73f, 0.79f, Patches);
		Tile = Mix(Tile, FLinearColor(0.25f, 0.23f, 0.15f) * (0.85f + 0.3f * Grain), Lichen * 0.45f);
		return Mix(FLinearColor(0.07f, 0.045f, 0.035f), Tile, Body);
	}

	/**
	 * 2 m along one course of slates (as TileCoursePixel): seven slates of uneven widths with a fine dark joint between,
	 * each its own blue-grey (one in a few purple), split along its cleavage in faint streaks running down it, and its
	 * lower edge dressed rough and a shade darker.
	 */
	FLinearColor SlateCoursePixel(float U, float V)
	{
		constexpr int32 Count = 7;
		// Each joint is moved a little off the even spacing, the same way every time round, so the course repeats.
		const auto JointAt = [](int32 Index)
		{
			const int32 Wrapped = ((Index % Count) + Count) % Count;
			return (Index + 0.32f * (Hash2(Wrapped, 0, 311) - 0.5f)) / Count;
		};
		int32 Slate = FMath::FloorToInt(U * Count);
		if (U < JointAt(Slate))
		{
			--Slate;
		}
		else if (U >= JointAt(Slate + 1))
		{
			++Slate;
		}
		const int32 Id = ((Slate % Count) + Count) % Count;
		const float Edge = FMath::Min(U - JointAt(Slate), JointAt(Slate + 1) - U) * Count;
		const float Body = FMath::SmoothStep(0.012f, 0.03f, Edge);
		FLinearColor Stone = Mix(FLinearColor(0.12f, 0.13f, 0.145f), FLinearColor(0.19f, 0.2f, 0.215f), Hash2(Id, 1, 312));
		if (Hash2(Id, 2, 313) > 0.85f)
		{
			Stone = Mix(Stone, FLinearColor(0.18f, 0.155f, 0.175f), 0.5f);
		}
		const float Cleave = StreakNoise(U, V, 128, 4, 314);
		const float Grain = StreakNoise(U, V, 256, 30, 315);
		const float Rough = 0.955f - 0.035f * TileNoise(U * 96.f, 0.5f, 96, 316);
		const float Dressed = V > Rough ? 0.7f : 1.f;
		const float Shaded = FMath::Lerp(0.8f, 1.f, FMath::SmoothStep(0.f, 0.2f, V));
		const FLinearColor Face = Stone * (0.86f + 0.2f * Cleave) * (0.92f + 0.16f * Grain) * Dressed * Shaded;
		return Mix(FLinearColor(0.025f, 0.028f, 0.032f), Face, Body);
	}

	/**
	 * 1.6 m of half-round ridge tiles (M_BD_Roof: U along the ridge, V round it, its first and last tenth the mortar
	 * they are bedded in): four tiles, each a little different, mortar pointed into the joint where each overlaps the
	 * next and a shadow under the overlap; clay, or the dark grey laid on a slate roof.
	 */
	FLinearColor RidgePixel(float U, float V, bool bSlate)
	{
		const float Grain = TileNoise(U * 160.f, V * 40.f, 160, 321);
		const FLinearColor Mortar = FLinearColor(0.5f, 0.48f, 0.45f) * (0.8f + 0.35f * TileNoise(U * 80.f, V * 20.f, 80, 322));
		if (V < 0.1f || V > 0.9f)
		{
			return Mortar;
		}
		constexpr int32 Across = 4;
		const float ColumnF = U * Across;
		const int32 Column = FMath::FloorToInt(ColumnF) % Across;
		const float In = ColumnF - FMath::FloorToInt(ColumnF);
		const float Tone = Hash2(Column, 0, 323);
		const FLinearColor Base = bSlate ? Mix(FLinearColor(0.13f, 0.135f, 0.15f), FLinearColor(0.19f, 0.19f, 0.21f), Tone)
			: Mix(FLinearColor(0.48f, 0.18f, 0.08f), FLinearColor(0.6f, 0.27f, 0.12f), Tone);
		const float Shadow = 0.78f + 0.22f * FMath::SmoothStep(0.04f, 0.16f, In);
		const float Joint = 1.f - FMath::SmoothStep(0.02f, 0.05f, In);
		return Mix(Base * Shadow * (0.86f + 0.28f * Grain), Mortar, Joint);
	}

	/**
	 * One painted corrugated sheet, for M_BD_Roof's tin (U across its 90 cm, V down its length; the corrugations are
	 * modelled): chalky, patchy paint, which the material tints (alpha 1); rows of nail heads near both ends, rust bled
	 * down from the upper row's, rust gathered along the lower edge and in patches, and dirt run down in streaks, left
	 * bare of the tint (alpha 0).
	 */
	FLinearColor TinSheetPixel(float U, float V)
	{
		const float Chalk = 0.8f + 0.25f * TileFbm(U, V, 4, 4, 331);
		const float Dirt = StreakNoise(U, V, 24, 2, 332);
		// A nail through every second crest, 15 cm apart, in a row 6% in from each end of a sheet about 2 m long.
		const float NailF = U * 6.f;
		const int32 NailIndex = FMath::FloorToInt(NailF) % 6;
		const float Across = (NailF - FMath::FloorToInt(NailF) - 0.5f) * 15.f;
		float Head = 0.f;
		for (const float Row : { 0.06f, 0.94f })
		{
			const float Distance = FMath::Sqrt(Across * Across + FMath::Square((V - Row) * 200.f));
			Head = FMath::Max(Head, 1.f - FMath::SmoothStep(0.25f, 0.45f, Distance));
		}
		// Rust bleeds in a thin run from one or two of the upper row's nails, each its own way down: a few, so a long
		// roof's rows of sheets never line up in a pattern.
		const float Bleeds = Hash2(NailIndex, 1, 336) > 0.72f ? 1.f : 0.f;
		const float Reach = 0.05f + 0.15f * Hash2(NailIndex, 0, 333);
		const float Bleed = Bleeds * (1.f - FMath::SmoothStep(0.15f, 0.7f, FMath::Abs(Across))) * FMath::SmoothStep(0.06f, 0.08f, V) * (1.f - FMath::SmoothStep(0.06f + Reach * 0.4f, 0.06f + Reach, V));
		const float Edge = FMath::SmoothStep(0.94f, 1.f, V) * (0.15f + 0.3f * StreakNoise(U, V, 32, 4, 334));
		const float Patch = FMath::SmoothStep(0.72f, 0.77f, TileFbm(U, V, 3, 4, 335));
		// Patches only faintly: every sheet of a row has them at the same height, so strong ones would line up.
		const float Rust = FMath::Clamp(FMath::Max3(Bleed * 0.4f, Edge, Patch * 0.14f), 0.f, 1.f);
		const float Paint = Chalk * (0.9f + 0.12f * Dirt);
		const FLinearColor Bare = Mix(Mix(FLinearColor(0.2f, 0.08f, 0.03f), FLinearColor(0.36f, 0.16f, 0.06f), Dirt), FLinearColor(0.42f, 0.42f, 0.42f), Head);
		const float BareShare = FMath::Max(Rust, Head * 0.6f);
		// The material gives RGB * Lerp(1, Tint, A), so a part-rusted texel stores the sum of its tinted paint and its
		// bare rust with the paint's share of the brightness as alpha: then it tints only the paint, never the rust, and
		// a faint stain darkens toward rust instead of fading to untinted grey.
		const float PaintPart = (1.f - BareShare) * Paint;
		const float BarePart = BareShare * Bare.GetLuminance();
		FLinearColor Out = FLinearColor(PaintPart, PaintPart, PaintPart) + Bare * BareShare;
		Out.A = PaintPart / FMath::Max(PaintPart + BarePart, 1e-4f);
		return Out;
	}

	/**
	 * 2 m: lime render, near white (the material tints it): a fine sand grain, broad patches where the trowel and the
	 * paint went on unevenly, and faint soft runs down from the ledges. No narrow streaks: 5 cm ones read as boarding.
	 */
	FLinearColor PlasterPixel(float U, float V)
	{
		const float Mottle = TileFbm(U, V, 6, 4, 71);
		const float Fine = TileNoise(U * 256.f, V * 256.f, 256, 73);
		const float Trowel = TileFbm(U, V, 8, 3, 74);
		// Runs about 50 cm wide and a metre long (V runs down a wall), never more than a shade darker.
		const float Runs = FMath::SmoothStep(0.62f, 0.9f, StreakNoise(U, V, 4, 2, 75));
		const float Shade = 0.9f + 0.1f * (Mottle - 0.5f) + 0.07f * (Trowel - 0.5f) + 0.05f * (Fine - 0.5f) - 0.05f * Runs;
		return FLinearColor(Shade, Shade, Shade);
	}


	/**
	 * 1 m: a boarded floor, eight honey-toned boards across with fine dark joints, each board butted end to end at its own
	 * place, grain and growth figure along the boards, every board a shade of its own and the middle of each a little worn.
	 */
	FLinearColor BoardsPixel(float U, float V)
	{
		constexpr int32 Boards = 8;
		const float BoardF = V * Boards;
		const int32 Board = FMath::FloorToInt(BoardF);
		const float Across = BoardF - Board;
		// Each board in two lengths across the tile, the butt joint at its own place.
		const float Joint = Hash2(Board, 0, 161);
		const float Along = FMath::Frac(U - Joint);
		const int32 Piece = Board * 2 + (U < Joint ? 0 : 1);
		const bool bGap = Across < 0.05f || Along < 0.006f;
		if (bGap)
		{
			return FLinearColor(0.07f, 0.045f, 0.025f);
		}
		const float Tone = Hash2(Piece, 1, 162);
		const float Grain = TileNoise(U * 4.f, V * 160.f, 4, 163 + (Piece % 7));
		const float Figure = 0.5f + 0.5f * FMath::Sin(2.f * PI * (V * Boards * 3.f + 2.f * TileFbm(U, V, 4, 3, 164)));
		const float Worn = 1.f - FMath::Square((Across - 0.5f) * 2.f);
		const FLinearColor Base = Mix(FLinearColor(0.38f, 0.23f, 0.12f), FLinearColor(0.56f, 0.37f, 0.2f), Tone);
		return Base * (0.82f + 0.16f * Grain + 0.06f * Figure + 0.05f * Worn);
	}

	/** 1 m: unglazed quarry tiles, 25 cm square in four rows, each a burnt shade of its own, set in grey grout. */
	FLinearColor TilesPixel(float U, float V)
	{
		constexpr float Count = 4.f;
		const int32 TileX = FMath::FloorToInt(U * Count);
		const int32 TileY = FMath::FloorToInt(V * Count);
		const float InX = U * Count - TileX;
		const float InY = V * Count - TileY;
		const float Edge = FMath::Min(FMath::Min(InX, 1.f - InX), FMath::Min(InY, 1.f - InY));
		const float Grain = TileNoise(U * 160.f, V * 160.f, 160, 171);
		if (Edge < 0.025f)
		{
			return FLinearColor(0.42f, 0.4f, 0.37f) * (0.9f + 0.2f * Grain);
		}
		const float Tone = Hash2(TileX, TileY, 172);
		const FLinearColor Clay = Mix(FLinearColor(0.42f, 0.17f, 0.09f), FLinearColor(0.6f, 0.29f, 0.16f), Tone);
		// Worn paler toward the middle of each tile, darker at its edges where the dirt settles.
		const float Rim = FMath::SmoothStep(0.025f, 0.12f, Edge);
		return Clay * (0.8f + 0.12f * Rim + 0.14f * Grain);
	}

	/**
	 * 1 m: a pool's glazed tiles, 12.5 cm square (eight to the metre), each its own shade between white and the palest
	 * aqua, the glaze swelling a little toward each tile's middle, in pale grey grout; a few tiles dulled where the glaze
	 * has gone, and faint blotches where the water dried. Drawn near white: a look tints it (pale for a pool's lining,
	 * deep blue for the band at its water line).
	 */
	FLinearColor PoolTilesPixel(float U, float V)
	{
		constexpr int32 Count = 8;
		const float X = U * Count;
		const float Y = V * Count;
		const int32 TileX = FMath::FloorToInt(X);
		const int32 TileY = FMath::FloorToInt(Y);
		const float InX = X - TileX;
		const float InY = Y - TileY;
		const float Edge = FMath::Min(FMath::Min(InX, 1.f - InX), FMath::Min(InY, 1.f - InY));
		const float Grain = TileNoise(U * 256.f, V * 256.f, 256, 191);
		const float Grout = 1.f - FMath::SmoothStep(0.018f, 0.04f, Edge);
		const float Pillow = FMath::SmoothStep(0.04f, 0.22f, Edge);
		const float Tone = Hash2(TileX, TileY, 192);
		const float Dull = FMath::SmoothStep(0.92f, 0.95f, Hash2(TileX, TileY, 193));
		const float Blotch = FMath::SmoothStep(0.55f, 0.8f, TileFbm(U, V, 4, 3, 194));
		FLinearColor Glaze = Mix(FLinearColor(0.93f, 0.95f, 0.95f), FLinearColor(0.83f, 0.9f, 0.92f), Tone);
		Glaze = Mix(Glaze, FLinearColor(0.74f, 0.74f, 0.7f), Dull * 0.7f);
		Glaze = Glaze * (0.9f + 0.06f * Pillow + 0.04f * Grain) * (1.f - 0.12f * Blotch);
		const FLinearColor Joint = FLinearColor(0.6f, 0.6f, 0.57f) * (0.85f + 0.3f * Grain) * (1.f - 0.25f * Blotch);
		return Mix(Glaze, Joint, Grout);
	}

	/**
	 * 1 m: fallen leaves over damp dark earth, four layers deep: broad leaves 5 to 10 cm long in the autumn trees' colours
	 * (orange, red, gold, and brown going dark as they rot), each a pointed oval turned its own way with a paler midrib,
	 * cupped so its middle catches the light; each layer over the one below it, the lowest the darkest.
	 */
	FLinearColor LeafLitterPixel(float U, float V)
	{
		const FLinearColor Colours[] = { FLinearColor(0.66f, 0.28f, 0.07f), FLinearColor(0.56f, 0.13f, 0.05f), FLinearColor(0.7f, 0.5f, 0.12f),
			FLinearColor(0.44f, 0.26f, 0.1f), FLinearColor(0.3f, 0.19f, 0.09f) };
		const float Grain = TileNoise(U * 256.f, V * 256.f, 256, 201);
		FLinearColor Color = FLinearColor(0.13f, 0.1f, 0.07f) * (0.8f + 0.4f * Grain);
		for (int32 Layer = 0; Layer < 4; ++Layer)
		{
			// A leaf to each cell of the layer, its middle anywhere in it; a leaf from a neighbouring cell may reach over.
			const int32 Cells = 12 + Layer * 3;
			const float X = U * Cells;
			const float Y = V * Cells;
			const int32 CX = FMath::FloorToInt(X);
			const int32 CY = FMath::FloorToInt(Y);
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					// The cell's key wraps round the tile, so the leaves meet across its edges.
					const int32 KX = ((CX + DX) % Cells + Cells) % Cells;
					const int32 KY = ((CY + DY) % Cells + Cells) % Cells;
					const int32 Seed = 202 + Layer * 16;
					const float AlongX = X - (CX + DX + 0.15f + 0.7f * Hash2(KX, KY, Seed));
					const float AlongY = Y - (CY + DY + 0.15f + 0.7f * Hash2(KX, KY, Seed + 1));
					const float Angle = 2.f * PI * Hash2(KX, KY, Seed + 2);
					const float Length = (0.3f + 0.3f * Hash2(KX, KY, Seed + 3)) * Cells / 12.f;
					const float Width = Length * (0.5f + 0.2f * Hash2(KX, KY, Seed + 4));
					const float A = AlongX * FMath::Cos(Angle) + AlongY * FMath::Sin(Angle);
					const float B = -AlongX * FMath::Sin(Angle) + AlongY * FMath::Cos(Angle);
					// Narrowing toward its tip (+A).
					const float Taper = 1.f - 0.4f * FMath::Clamp(A / Length, 0.f, 1.f);
					const float Inside = FMath::Square(A / Length) + FMath::Square(B / (Width * Taper));
					if (Inside < 1.f)
					{
						const FLinearColor Leaf = Colours[FMath::Min(4, FMath::FloorToInt(5.f * Hash2(KX, KY, Seed + 5)))];
						const float Rib = (FMath::Abs(B) < 0.06f * Width && A < 0.9f * Length) ? 1.25f : 1.f;
						Color = Leaf * Rib * (0.75f + 0.1f * Layer) * (0.85f + 0.25f * (1.f - Inside)) * (0.9f + 0.2f * Grain);
					}
				}
			}
		}
		return Color;
	}

	/**
	 * 1 m: terrazzo, the polished floor of town flats and offices: marble chips of white, grey, black and rust in a warm
	 * grey cement, a brass dividing strip along the tile's edges (a metre grid).
	 */
	FLinearColor TerrazzoPixel(float U, float V)
	{
		if (U < 0.004f || V < 0.004f)
		{
			return FLinearColor(0.55f, 0.44f, 0.24f);
		}
		FLinearColor Color(0.62f, 0.6f, 0.56f);
		for (int32 Layer = 0; Layer < 3; ++Layer)
		{
			const int32 Cells = 70 + Layer * 45;
			const float X = U * Cells;
			const float Y = V * Cells;
			const int32 CX = FMath::FloorToInt(X);
			const int32 CY = FMath::FloorToInt(Y);
			// The chip in this cell: its middle jittered, its size and colour from the cell.
			const float JX = CX + 0.2f + 0.6f * Hash2(CX % Cells, CY % Cells, 181 + Layer);
			const float JY = CY + 0.2f + 0.6f * Hash2(CX % Cells, CY % Cells, 191 + Layer);
			const float Size = 0.18f + 0.22f * Hash2(CX % Cells, CY % Cells, 201 + Layer);
			const float Distance = FMath::Sqrt(FMath::Square(X - JX) + FMath::Square(Y - JY));
			if (Distance < Size)
			{
				const float Kind = Hash2(CX % Cells, CY % Cells, 211 + Layer);
				Color = Kind < 0.4f ? FLinearColor(0.82f, 0.8f, 0.76f) : (Kind < 0.7f ? FLinearColor(0.45f, 0.44f, 0.42f) : (Kind < 0.88f ? FLinearColor(0.16f, 0.15f, 0.15f) : FLinearColor(0.55f, 0.3f, 0.2f)));
			}
		}
		return Color * (0.94f + 0.12f * TileNoise(U * 50.f, V * 50.f, 50, 221));
	}

	/**
	 * 2 m: board-and-batten cladding: ten boards standing side by side, a batten 5 cm wide over each joint with its
	 * shadow on the board beside it, the grain running down the boards and the weather patchy across them. Grey, so the
	 * look's tint is its paint or tar.
	 */
	FLinearColor BattenPixel(float U, float V)
	{
		constexpr float Boards = 10.f;
		const float BoardF = U * Boards;
		const int32 Board = FMath::FloorToInt(BoardF);
		const float Across = BoardF - Board;
		const float Grain = StreakNoise(U, V, 300, 6, 241);
		const float Weather = TileFbm(U, V, 4, 4, 242);
		const float Tone = Hash2(Board, 0, 243);
		float Shade = (0.8f + 0.1f * Tone) * (0.88f + 0.14f * Grain) * (0.92f + 0.16f * (Weather - 0.5f));
		if (Across < 0.25f)
		{
			// The batten's face, lit, its edges darker.
			Shade *= Across < 0.03f || Across > 0.22f ? 0.8f : 1.08f;
		}
		else if (Across < 0.33f)
		{
			Shade *= FMath::Lerp(0.45f, 0.9f, (Across - 0.25f) / 0.08f);
		}
		return FLinearColor(Shade, Shade, Shade);
	}

	/**
	 * 1 m: woven split bamboo (bera) in a twill on the diagonal, its strips 2 cm wide, each rounded across, dipping where
	 * it passes under, a shade of its own, the gaps between dark: drawn in its own golden colours.
	 */
	FLinearColor WeavePixel(float U, float V)
	{
		// An even count, so the weave's pattern repeats exactly across the texture's edges.
		constexpr float Count = 32.f;
		const float S = (U + V) * Count;
		const float T = (U - V) * Count + 1024.f;
		const int32 I = FMath::FloorToInt(S);
		const int32 J = FMath::FloorToInt(T);
		const bool bFirstOver = (((I + J) >> 1) & 1) == 0;
		const float Across = bFirstOver ? S - I : T - J;
		const float Along = bFirstOver ? ((J & 1) + (T - J)) * 0.5f : ((I & 1) + (S - I)) * 0.5f;
		const int32 Strip = ((bFirstOver ? I : J) % 32 + 32) % 32;
		const float Tone = Hash2(Strip, bFirstOver ? 0 : 1, 251);
		const float Round = 0.72f + 0.28f * FMath::Sin(PI * Across);
		const float Dip = 0.8f + 0.2f * FMath::Sin(PI * Along);
		const float Edge = Across < 0.07f || Across > 0.93f ? 0.35f : 1.f;
		const FLinearColor Base = Mix(FLinearColor(0.5f, 0.38f, 0.21f), FLinearColor(0.7f, 0.57f, 0.34f), Tone);
		return Base * (Round * Dip * Edge * (0.92f + 0.12f * TileNoise(U * 128.f, V * 128.f, 128, 252)));
	}

	/**
	 * 2 m: earth plaster smoothed by hand: warm clay with fine grit through it, broad lighter and darker sweeps, faint
	 * rings where the palm went round, and a few fine shrinkage cracks; drawn in its own colours.
	 */
	FLinearColor MudPlasterPixel(float U, float V)
	{
		const float Broad = TileFbm(U, V, 3, 4, 261);
		const float Grit = TileNoise(U * 300.f, V * 300.f, 300, 262);
		constexpr int32 Cells = 7;
		const float X = U * Cells;
		const float Y = V * Cells;
		const int32 CX = FMath::FloorToInt(X);
		const int32 CY = FMath::FloorToInt(Y);
		const float JX = CX + 0.3f + 0.4f * Hash2(CX % Cells, CY % Cells, 263);
		const float JY = CY + 0.3f + 0.4f * Hash2(CX % Cells, CY % Cells, 264);
		const float Distance = FMath::Sqrt(FMath::Square(X - JX) + FMath::Square(Y - JY));
		const float Swirl = FMath::Sin(Distance * 2.f * PI * 5.f) * (1.f - FMath::SmoothStep(0.25f, 0.5f, Distance));
		const float CrackLine = FMath::Abs(TileFbm(U, V, 5, 3, 265) - 0.5f);
		const float Crack = (1.f - FMath::SmoothStep(0.004f, 0.01f, CrackLine)) * FMath::SmoothStep(0.62f, 0.7f, TileFbm(U, V, 2, 2, 266));
		const FLinearColor Clay = Mix(FLinearColor(0.46f, 0.33f, 0.21f), FLinearColor(0.6f, 0.45f, 0.3f), Broad);
		return Clay * ((0.92f + 0.1f * Grit) * (1.f + 0.05f * Swirl) * (1.f - 0.35f * Crack));
	}

	/** 2 m: cast concrete with pores and faint formwork lines. */
	/**
	 * 1.6 m: red clay pavers 20 x 10 cm laid in herringbone, sand swept into the joints: each paver its own red, now and
	 * then a dark over-fired one, worn paler where feet go most, moss in the joints in damp patches. Herringbone looks
	 * the same along either axis, so a path takes it whichever way it runs.
	 */
	FLinearColor PaversPixel(float U, float V)
	{
		// In paver widths (10 cm): the bond repeats every 4 each way, so 16 fit the tile exactly.
		constexpr int32 Units = 16;
		const float X = U * Units;
		const float Y = V * Units;
		const int32 CX = FMath::FloorToInt(X);
		const int32 CY = FMath::FloorToInt(Y);
		const float FX = X - CX;
		const float FY = Y - CY;
		// Each 10 cm cell is half a paver; which half follows from the cell's diagonal (the bond climbs one cell each
		// step): the paver's corner cell, whether it lies along X, and the point's place along it (0..1) and across it.
		int32 BX = CX;
		int32 BY = CY;
		bool bAlongX = true;
		float Along = 0.f;
		float Across = 0.f;
		switch (((CY - CX) % 4 + 4) % 4)
		{
		case 3: BX = CX - 1; Along = (1.f + FX) * 0.5f; Across = FY; break;
		case 0: Along = FX * 0.5f; Across = FY; break;
		case 1: bAlongX = false; Along = FY * 0.5f; Across = FX; break;
		default: BY = CY - 1; bAlongX = false; Along = (1.f + FY) * 0.5f; Across = FX; break;
		}
		// How far in from the paver's nearest edge, in paver widths.
		const float Edge = FMath::Min(FMath::Min(Along, 1.f - Along) * 2.f, FMath::Min(Across, 1.f - Across));
		const float Joint = 1.f - FMath::SmoothStep(0.035f, 0.075f, Edge);
		const float Arris = 1.f - FMath::SmoothStep(0.075f, 0.17f, Edge);
		const int32 Key = (((BX % Units) + Units) % Units) * 64 + (((BY % Units) + Units) % Units) * 2 + (bAlongX ? 1 : 0);
		const float Tone = Hash2(Key, 5, 171);
		const float Burnt = FMath::SmoothStep(0.9f, 0.97f, Hash2(Key, 9, 172));
		const float Grain = TileNoise(U * 320.f, V * 320.f, 320, 173);
		const float Worn = FMath::SmoothStep(0.5f, 0.75f, TileFbm(U, V, 3, 3, 174));
		const float Moss = FMath::SmoothStep(0.6f, 0.75f, TileFbm(U, V, 4, 3, 175));
		FLinearColor Clay = Mix(FLinearColor(0.34f, 0.1f, 0.05f), FLinearColor(0.5f, 0.2f, 0.09f), Tone);
		Clay = Mix(Clay, FLinearColor(0.2f, 0.07f, 0.045f), Burnt * 0.8f);
		Clay = Mix(Clay, FLinearColor(0.52f, 0.33f, 0.24f), Worn * 0.3f);
		Clay = Clay * (0.86f + 0.26f * Grain) * (1.f - 0.18f * Arris);
		const FLinearColor Sand = Mix(FLinearColor(0.3f, 0.27f, 0.21f), FLinearColor(0.1f, 0.13f, 0.05f), Moss);
		return Mix(Clay, Sand * (0.8f + 0.4f * Grain), Joint);
	}

	FLinearColor ConcretePixel(float U, float V)
	{
		const float Mottle = TileFbm(U, V, 5, 4, 81);
		const float Pore = FMath::SmoothStep(0.86f, 0.9f, TileNoise(U * 180.f, V * 180.f, 180, 82));
		const float Line = FMath::Fmod(V * 2.f, 1.f) < 0.01f ? 0.85f : 1.f;
		const float Shade = (0.58f + 0.16f * Mottle - 0.2f * Pore) * Line;
		return FLinearColor(Shade, Shade, Shade * 0.98f);
	}

	/**
	 * Pale weathered granite (2026-12-21 look-and-feel audit 1): the reference's boulders on the slopes and by the river
	 * are light grey with a warm cast, not the dark slate the rocks wore. Broad mottling, flecks of dark mica and white
	 * quartz, and patches of pale yellow-green lichen.
	 */
	FLinearColor GranitePixel(float U, float V)
	{
		const float Mottle = TileFbm(U, V, 4, 4, 611);
		const float Grain = TileNoise(U * 200.f, V * 200.f, 200, 612);
		const float Mica = FMath::SmoothStep(0.8f, 0.86f, Grain);
		const float Quartz = 1.f - FMath::SmoothStep(0.12f, 0.18f, Grain);
		const float Shade = 0.6f + 0.14f * Mottle - 0.3f * Mica + 0.12f * Quartz;
		const FLinearColor Stone(Shade, Shade * 0.98f, Shade * 0.93f);
		const float Lichen = FMath::SmoothStep(0.6f, 0.68f, TileFbm(U + 0.31f, V + 0.17f, 6, 4, 613)) * 0.65f;
		return Mix(Stone, FLinearColor(0.64f, 0.63f, 0.45f) * (0.9f + 0.1f * Mottle), Lichen);
	}

	/**
	 * 1 m: corrugated sheet (13 waves), tinted per wall, with faint rust run down a few of its troughs: runs, not spots,
	 * as a tile that repeats every metre would set spots out in a grid.
	 */
	FLinearColor TinPixel(float U, float V)
	{
		const float Wave = 0.5f + 0.5f * FMath::Cos(U * 13.f * 2.f * PI);
		const float Stain = FMath::SmoothStep(0.62f, 0.95f, StreakNoise(U, V, 26, 2, 91)) * 0.35f;
		const float Shade = 0.62f + 0.38f * Wave;
		const FLinearColor Paint(Shade, Shade, Shade);
		return Mix(Paint, FLinearColor(0.32f, 0.16f, 0.07f) * Shade, Stain);
	}

	/** 1 m: a roller door's slats, the tin's waves turned to run across it, so on a wall they lie level. */
	FLinearColor ShutterPixel(float U, float V)
	{
		return TinPixel(V, U);
	}

	/**
	 * 1 m: a warehouse's profiled cladding, its ribs level (V runs up a wall): five trapezoid ribs a metre, each a narrow lit
	 * crest, a shadowed flank and a wide pan with a stiffener line, and dirt run down from the eaves in streaks.
	 */
	FLinearColor CladdingPixel(float U, float V)
	{
		const float Phase = FMath::Frac(V * 5.f);
		float Shade = 0.84f;
		if (Phase < 0.16f)
		{
			Shade = 1.f;
		}
		else if (Phase < 0.24f)
		{
			Shade = 0.58f;
		}
		else if (Phase > 0.92f)
		{
			Shade = 0.94f;
		}
		else if (Phase > 0.57f && Phase < 0.6f)
		{
			Shade = 0.76f;
		}
		// Dirt in soft patches over the sheet, never in blocks (which read as tiles).
		const float Dirt = FMath::SmoothStep(0.5f, 0.9f, TileFbm(U, V, 4, 3, 95)) * 0.16f;
		Shade *= 1.f - Dirt;
		return FLinearColor(Shade, Shade, Shade);
	}

	/** 1.2 m: pine boards weathered silver-grey, the grain in fine streaks up them, a little brown left in places. */
	FLinearColor WeatheredWoodPixel(float U, float V)
	{
		const float Grain = StreakNoise(U, V, 48, 3, 821);
		const float Fine = StreakNoise(U, V, 160, 5, 822);
		const float Warm = TileFbm(U, V, 3, 3, 823);
		const float Shade = 0.74f + 0.18f * Grain + 0.1f * Fine;
		return Mix(FLinearColor(0.6f, 0.59f, 0.56f), FLinearColor(0.58f, 0.5f, 0.4f), FMath::SmoothStep(0.55f, 0.8f, Warm) * 0.5f) * Shade;
	}

	/**
	 * 40 cm: galvanised chain-link, six diamonds across, the wire in its alpha (the mask) and a little brighter where it
	 * catches the light at the crossings.
	 */
	FLinearColor ChainLinkPixel(float U, float V)
	{
		constexpr float Diamonds = 6.f;
		constexpr float Wire = 0.055f;
		float Mask = 0.f;
		float Light = 0.f;
		for (const float Turn : { 1.f, -1.f })
		{
			const float Along = (U + Turn * V) * Diamonds;
			const float Off = FMath::Abs(Along - FMath::RoundToFloat(Along));
			const float Strand = 1.f - FMath::SmoothStep(Wire * 0.55f, Wire, Off);
			Mask = FMath::Max(Mask, Strand);
			Light += Strand * 0.5f;
		}
		const float Shade = 0.72f + 0.2f * FMath::Min(Light, 1.f) + 0.08f * TileNoise(U * 24.f, V * 24.f, 24, 811);
		return FLinearColor(Shade, Shade, Shade * 1.02f, Mask);
	}

	/**
	 * The far skyline's steelwork, one face of each tower: a power pylon in the left half and a radio mast with its
	 * platforms in the right, each as high as the image and half as wide (IronveilMapArt::SkylineArm and the others say
	 * where its parts are); in the top left corner a solid patch the pylons' cables are drawn from. The alpha is how much
	 * of each pixel is steel. Weathered nearly black and its members twice their true width: at 300 to 500 m in the
	 * valley's haze true ones were hairlines against the clouds (gate 2, 2026-12-24).
	 */
	FLinearColor SkylinePixel(float U, float V)
	{
		constexpr float Texel = 1.f / 768.f;
		const bool bMast = U >= 0.5f;
		const FVector2f P(((bMast ? U - 0.5f : U) - 0.25f), 1.f - V);
		if (!bMast && P.X < -0.225f && P.Y > 0.95f)
		{
			return FLinearColor(0.028f, 0.029f, 0.031f, 1.f);
		}
		float Steel = 0.f;
		// Both sides of the tower at once: it is the same left and right.
		const FVector2f Q(FMath::Abs(P.X), P.Y);
		auto Bar = [&Steel](const FVector2f& At, const FVector2f& A, const FVector2f& B, float Width)
		{
			const FVector2f Run = B - A;
			const float T = FMath::Clamp(FVector2f::DotProduct(At - A, Run) / FMath::Max(Run.SizeSquared(), 1e-8f), 0.f, 1.f);
			const float Off = (At - (A + Run * T)).Size();
			Steel = FMath::Max(Steel, 1.f - FMath::SmoothStep(Width * 0.5f, Width * 0.5f + Texel, Off));
		};
		if (bMast)
		{
			using IronveilMapArt::SkylineMastHalf;
			constexpr float Deck = IronveilMapArt::SkylineMastDeck;
			Bar(Q, FVector2f(SkylineMastHalf(0.f), 0.f), FVector2f(SkylineMastHalf(0.66f), 0.66f), 0.0085f);
			Bar(Q, FVector2f(SkylineMastHalf(0.66f), 0.66f), FVector2f(SkylineMastHalf(0.88f), 0.88f), 0.0075f);
			// Its braces cross in panels about as high as they are wide.
			const float Joints[] = { 0.f, 0.115f, 0.215f, 0.3f, 0.375f, 0.44f, 0.5f, 0.555f, 0.608f, 0.66f, 0.704f, 0.748f, 0.792f, 0.836f, 0.88f };
			for (int32 Joint = 0; Joint + 1 < UE_ARRAY_COUNT(Joints); ++Joint)
			{
				const float Low = Joints[Joint];
				const float High = Joints[Joint + 1];
				if (P.Y > Low - 0.01f && P.Y < High + 0.01f)
				{
					Bar(P, FVector2f(-SkylineMastHalf(Low), Low), FVector2f(SkylineMastHalf(High), High), 0.0042f);
					Bar(P, FVector2f(SkylineMastHalf(Low), Low), FVector2f(-SkylineMastHalf(High), High), 0.0042f);
					Bar(Q, FVector2f(0.f, High), FVector2f(SkylineMastHalf(High), High), 0.0042f);
				}
			}
			for (const float Floor : { 0.66f, 0.77f, 0.88f })
			{
				Bar(Q, FVector2f(0.f, Floor), FVector2f(Deck, Floor), 0.007f);
				Bar(Q, FVector2f(SkylineMastHalf(Floor), Floor - 0.022f), FVector2f(Deck, Floor), 0.004f);
				Bar(Q, FVector2f(0.f, Floor + 0.015f), FVector2f(Deck, Floor + 0.015f), 0.003f);
				Bar(Q, FVector2f(Deck, Floor), FVector2f(Deck, Floor + 0.015f), 0.0035f);
				Bar(Q, FVector2f(Deck * 0.5f, Floor), FVector2f(Deck * 0.5f, Floor + 0.015f), 0.003f);
			}
			// The dishes on its platforms' rails, seen side on and from the front.
			for (const FVector3f& Dish : { FVector3f(0.03f, 0.8f, 0.022f), FVector3f(-0.034f, 0.69f, 0.026f), FVector3f(0.012f, 0.695f, 0.018f), FVector3f(-0.022f, 0.905f, 0.016f) })
			{
				Bar(P, FVector2f(Dish.X, Dish.Y - 0.005f), FVector2f(Dish.X, Dish.Y + 0.005f), Dish.Z);
			}
			Bar(Q, FVector2f(0.f, 0.88f), FVector2f(0.f, 0.96f), 0.008f);
			Bar(Q, FVector2f(0.f, 0.96f), FVector2f(0.f, 1.f), 0.0045f);
			Bar(Q, FVector2f(0.03f, 0.88f), FVector2f(0.03f, 0.945f), 0.0035f);
			// Its head painted in bands for the airmen, the red weathered to a dull rust: any brighter the haze turns it violet.
			const bool bRed = P.Y > 0.66f && FMath::FloorToInt32((P.Y - 0.66f) / 0.11f) % 2 == 0;
			const FLinearColor Paint = bRed ? FLinearColor(0.07f, 0.03f, 0.021f) : FLinearColor(0.032f, 0.033f, 0.035f);
			return FLinearColor(Paint.R, Paint.G, Paint.B, Steel);
		}
		auto HalfAt = [](float Y) { return IronveilMapArt::SkylinePylonHalf(Y); };
		Bar(Q, FVector2f(HalfAt(0.f), 0.f), FVector2f(HalfAt(0.58f), 0.58f), 0.009f);
		Bar(Q, FVector2f(HalfAt(0.58f), 0.58f), FVector2f(HalfAt(0.94f), 0.94f), 0.008f);
		Bar(Q, FVector2f(HalfAt(0.94f), 0.94f), FVector2f(0.f, 1.f), 0.0065f);
		const float Levels[] = { 0.f, 0.15f, 0.28f, 0.39f, 0.48f, 0.55f, 0.61f, 0.67f, 0.73f, 0.79f, 0.85f, 0.9f, 0.94f };
		for (int32 Level = 0; Level + 1 < UE_ARRAY_COUNT(Levels); ++Level)
		{
			const float Low = Levels[Level];
			const float High = Levels[Level + 1];
			if (P.Y < Low - 0.01f || P.Y > High + 0.01f)
			{
				continue;
			}
			Bar(P, FVector2f(-HalfAt(Low), Low), FVector2f(HalfAt(High), High), 0.0046f);
			Bar(P, FVector2f(HalfAt(Low), Low), FVector2f(-HalfAt(High), High), 0.0046f);
			Bar(Q, FVector2f(0.f, High), FVector2f(HalfAt(High), High), 0.0046f);
		}
		for (int32 Arm = 0; Arm < IronveilMapArt::SkylineArms; ++Arm)
		{
			const FVector2f Tip = IronveilMapArt::SkylineArm(Arm);
			const float Root = HalfAt(Tip.Y);
			Bar(Q, FVector2f(Root, Tip.Y - 0.012f), Tip, 0.0062f);
			Bar(Q, FVector2f(Root, Tip.Y + 0.034f), Tip, 0.0054f);
			for (const float Along : { 0.3f, 0.6f })
			{
				const float X = FMath::Lerp(Root, Tip.X, Along);
				Bar(Q, FVector2f(X, FMath::Lerp(Tip.Y - 0.012f, Tip.Y, Along)), FVector2f(X, FMath::Lerp(Tip.Y + 0.034f, Tip.Y, Along)), 0.0036f);
			}
			// The strings of insulators the cables hang from.
			Bar(Q, Tip, Tip - FVector2f(0.f, IronveilMapArt::SkylineInsulator), 0.0055f);
		}
		const float Shade = 0.03f + 0.01f * TileNoise(U * 40.f, V * 20.f, 40, 961);
		return FLinearColor(Shade, Shade * 1.01f, Shade * 1.03f, Steel);
	}

	/** 4 m: a ship's steel, its dark paint mostly rusted through, streaked downward. */
	FLinearColor RustPixel(float U, float V)
	{
		// Rusted through and streaked downward, with flakes of old red-brown paint and dark scale.
		const float Patch = TileFbm(U, V, 6, 5, 101);
		const float Streak = TileNoise(U * 48.f, V * 2.f, 48, 102);
		const float Fine = TileNoise(U * 220.f, V * 220.f, 220, 103);
		const FLinearColor Rust = Mix(FLinearColor(0.2f, 0.075f, 0.025f), FLinearColor(0.36f, 0.15f, 0.05f), Streak * 0.7f + Fine * 0.3f);
		const FLinearColor Paint(0.16f, 0.06f, 0.045f);
		const FLinearColor Scale(0.07f, 0.045f, 0.03f);
		FLinearColor Color = Mix(Rust, Paint, FMath::SmoothStep(0.62f, 0.7f, Patch) * 0.8f);
		Color = Mix(Color, Scale, FMath::SmoothStep(0.25f, 0.32f, 1.f - Patch) * 0.6f);
		return Color * (0.85f + 0.3f * Fine);
	}

	/** 1 m: planks 15 cm wide with grain. */
	FLinearColor WoodPixel(float U, float V)
	{
		const float PlankF = V * 6.66f;
		const int32 Plank = FMath::FloorToInt(PlankF);
		const bool bGap = (PlankF - Plank) < 0.04f;
		const float Grain = TileNoise(U * 6.f, V * 120.f, 6, 111 + Plank);
		const float Tone = Hash2(Plank, 0, 112);
		if (bGap)
		{
			return FLinearColor(0.04f, 0.03f, 0.02f);
		}
		const FLinearColor Base = Mix(FLinearColor(0.2f, 0.11f, 0.05f), FLinearColor(0.32f, 0.19f, 0.09f), Tone);
		return Base * (0.8f + 0.35f * Grain);
	}

	/**
	 * 1 m: furniture veneer, a fine straight grain running along V with the soft bands of the growth rings across it and
	 * broad lighter and darker figure, no boards or joints, for cabinets, tops and frames seen up close (tinted per look).
	 */
	FLinearColor VeneerPixel(float U, float V)
	{
		const float Fibres = TileNoise(U * 160.f, V * 8.f, 8, 131);
		const float Rings = 0.5f + 0.5f * FMath::Sin(2.f * PI * (U * 12.f + 0.35f * TileFbm(U, V, 4, 3, 132)));
		const float Figure = TileFbm(U, V, 3, 3, 133);
		const float Value = (0.78f + 0.22f * Fibres) * (0.86f + 0.14f * Rings) * (0.9f + 0.2f * Figure);
		return Mix(FLinearColor(0.36f, 0.22f, 0.12f), FLinearColor(0.5f, 0.33f, 0.18f), Figure) * Value;
	}

	/**
	 * 4 m: even mid-grey asphalt, as on the user's reference road (2026-12-14): fine aggregate in a weathered binder,
	 * pale chips and dark pits among it, soft paler and darker patches, and only faint hairline cracks. Slightly warm,
	 * so the blue sky light leaves it neutral grey rather than blue-black.
	 */
	FLinearColor AsphaltPixel(float U, float V)
	{
		const float Grain = TileNoise(U * 400.f, V * 400.f, 400, 121);
		const float Stone = TileNoise(U * 170.f, V * 170.f, 170, 124);
		const float Patch = TileFbm(U, V, 4, 4, 122);
		const float Crack = 1.f - FMath::SmoothStep(0.0f, 0.005f, FMath::Abs(TileFbm(U, V, 3, 4, 123) - 0.5f));
		float Shade = 0.12f + 0.04f * (Patch - 0.5f) + 0.04f * (Grain - 0.5f);
		Shade += Stone > 0.84f ? 0.045f : (Stone < 0.12f ? -0.02f : 0.f);
		Shade *= 1.f - 0.22f * Crack;
		return FLinearColor(Shade * 1.03f, Shade, Shade * 0.95f);
	}

	/** 2 m: a container's ribbed side (ribs 28 cm apart) with grime; tinted per container. */
	FLinearColor ContainerPixel(float U, float V)
	{
		const float Phase = FMath::Fmod(U * 7.f, 1.f);
		const float Rib = Phase < 0.5f ? 0.92f : (Phase < 0.6f || Phase > 0.9f ? 0.72f : 1.f);
		const float Grime = TileFbm(U, V, 4, 4, 131);
		const float Shade = Rib * (0.78f + 0.22f * Grime);
		return FLinearColor(Shade, Shade, Shade);
	}

	/** 64 m: slow light and dark variation laid over every surface, so repeats do not show. */
	FLinearColor MacroPixel(float U, float V)
	{
		const float Value = TileFbm(U, V, 4, 5, 141);
		return FLinearColor(Value, Value, Value);
	}

	/**
	 * A paved road's markings across its width (U, edge to edge: 7.5 m on the main road) and 9 m along it (V), as on
	 * the user's reference road (2026-12-14): R white paint (an edge line about 15 cm wide set in about 35 cm from each
	 * edge, and a 3 m centre dash about 12 cm wide every 9 m, the paint only lightly worn), G the faintly polished wheel
	 * tracks, B the tarmac's outer edge (a narrow worn band, the shoulder beyond it).
	 */
	FLinearColor RoadLinesPixel(float U, float V)
	{
		const bool bEdgeLine = (U > 0.046f && U < 0.066f) || (U > 0.934f && U < 0.954f);
		const bool bCentreDash = FMath::Abs(U - 0.5f) < 0.008f && V < 0.34f;
		const float Flake = TileNoise(U * 64.f, V * 64.f, 64, 161);
		const float Paint = (bEdgeLine || bCentreDash) ? (Flake > 0.12f ? 1.f : 0.6f) : 0.f;
		const float Wear = FMath::Clamp(FMath::Max(1.f - FMath::Abs(U - 0.27f) / 0.09f, 1.f - FMath::Abs(U - 0.73f) / 0.09f), 0.f, 1.f) * 0.5f;
		const float Edge = FMath::Clamp(FMath::Max(1.f - U / 0.018f, (U - 0.982f) / 0.018f), 0.f, 1.f) * (0.7f + 0.3f * TileNoise(U * 32.f, V * 32.f, 32, 162));
		return FLinearColor(Paint, Wear, Edge);
	}

	/**
	 * A local road or town street across its width (U) and 9 m along it (V), in the same channels as RoadLinesPixel: no
	 * paint, the wheel tracks worn darker, the edges worn a little further in and raggedly.
	 */
	FLinearColor LocalRoadPixel(float U, float V)
	{
		const float Wear = FMath::Clamp(FMath::Max(1.f - FMath::Abs(U - 0.3f) / 0.1f, 1.f - FMath::Abs(U - 0.7f) / 0.1f), 0.f, 1.f) * 0.6f;
		const float Reach = 0.025f + 0.025f * TileNoise(U * 8.f, V * 16.f, 16, 163);
		const float Edge = FMath::Clamp(FMath::Max(1.f - U / Reach, (U - (1.f - Reach)) / Reach), 0.f, 1.f) * (0.6f + 0.4f * TileNoise(U * 32.f, V * 32.f, 32, 164));
		return FLinearColor(0.f, Wear, Edge);
	}

	/** StreakNoise summed over octaves: CellsX across and CellsY down at the coarsest, for features sized in metres on a stretched texture. */
	float StreakFbm(float U, float V, int32 CellsX, int32 CellsY, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Weight = 0.5f;
		float Total = 0.f;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += StreakNoise(U, V, CellsX << Octave, CellsY << Octave, Seed + Octave * 31) * Weight;
			Total += Weight;
			Weight *= 0.5f;
		}
		return Sum / Total;
	}

	/**
	 * How far a point (X, Y metres) lies from the edge between two cells of a scattered network Cell metres across: the
	 * gap between its nearest and second-nearest seeds, 0 on an edge. The seeds repeat every RowsY cells along Y, so a
	 * texture drawn with it tiles that way.
	 */
	float CellEdge(float X, float Y, float Cell, int32 RowsY, int32 Seed)
	{
		const int32 CX = FMath::FloorToInt(X / Cell);
		const int32 CY = FMath::FloorToInt(Y / Cell);
		float Nearest = TNumericLimits<float>::Max();
		float Second = TNumericLimits<float>::Max();
		for (int32 DY = -1; DY <= 1; ++DY)
		{
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				const int32 IX = CX + DX;
				const int32 IY = CY + DY;
				const int32 Row = ((IY % RowsY) + RowsY) % RowsY;
				const float SeedX = (IX + 0.1f + 0.8f * Hash2(IX, Row, Seed)) * Cell;
				const float SeedY = (IY + 0.1f + 0.8f * Hash2(IX, Row, Seed + 1)) * Cell;
				const float Distance = FMath::Sqrt(FMath::Square(X - SeedX) + FMath::Square(Y - SeedY));
				if (Distance < Nearest)
				{
					Second = Nearest;
					Nearest = Distance;
				}
				else if (Distance < Second)
				{
					Second = Distance;
				}
			}
		}
		return Second - Nearest;
	}

	/** 1 on a crack's line DistanceCm from it, falling to 0 a little past its half width. */
	float CrackLine(float DistanceCm, float HalfWidthCm)
	{
		return 1.f - FMath::SmoothStep(HalfWidthCm * 0.5f, HalfWidthCm * 1.5f, DistanceCm);
	}

	/**
	 * A paved road's repairs and what lies on it, across its width (U, about 7 m) and 36 m along it (V, the road's own
	 * UVs at a quarter scale), as on the reference's roads (frame 14): R a patch cut square and relaid (each patch one
	 * rank, 0.3 to 1, over all of it, so the material can show more or fewer of them, each whole), G a crack sealed with
	 * tar (a joint meandering down the middle, cracks along the edges and across the road, crazing in a wheel track), B a
	 * fallen leaf blown against the edge (0 none, 0.35 to 1 its hue).
	 */
	FLinearColor RoadRepairPixel(float U, float V)
	{
		constexpr float Width = 7.f;
		constexpr float Length = 36.f;
		const float Along = V * Length;

		// One chance of a patch in each 6 m, laid wholly inside it so the texture tiles.
		float Patch = 0.f;
		const int32 Cell = FMath::FloorToInt(Along / 6.f);
		const float Kind = Hash2(Cell, 0, 191);
		if (Kind < 0.7f)
		{
			float Left = 0.f;
			float Right = 0.f;
			float Long = 0.f;
			if (Kind < 0.3f)
			{
				// One lane relaid.
				const bool bFar = Hash2(Cell, 1, 191) > 0.5f;
				Left = bFar ? 0.52f : 0.07f;
				Right = bFar ? 0.93f : 0.48f;
				Long = 2.f + 3.2f * Hash2(Cell, 2, 191);
			}
			else if (Kind < 0.42f)
			{
				// A trench cut across the road for a pipe or a cable.
				Left = 0.02f;
				Right = 0.98f;
				Long = 0.8f + 0.5f * Hash2(Cell, 2, 191);
			}
			else
			{
				// A pothole squared off and filled, in a wheel track.
				const float Track = Hash2(Cell, 1, 191) > 0.5f ? 0.73f : 0.27f;
				const float Half = 0.07f + 0.06f * Hash2(Cell, 3, 191);
				Left = Track - Half;
				Right = Track + Half;
				Long = 0.9f + 0.9f * Hash2(Cell, 2, 191);
			}
			const float From = Cell * 6.f + 0.3f + (5.4f - Long) * Hash2(Cell, 4, 191);
			if (U > Left && U < Right && Along > From && Along < From + Long)
			{
				Patch = 0.3f + 0.7f * Hash2(Cell, 5, 191);
			}
		}

		// The joint down the middle, wandering a little and jagged, sealed in stretches.
		const float Joint = 0.5f + 0.02f * (StreakNoise(0.5f, V, 1, 24, 193) - 0.5f) + 0.004f * (StreakNoise(U, V, 4, 360, 195) - 0.5f);
		float Crack = CrackLine(FMath::Abs(U - Joint) * Width * 100.f, 1.6f) * FMath::SmoothStep(0.42f, 0.52f, StreakNoise(0.5f, V, 1, 12, 194));
		// Along the edges, where the road's shoulder has settled.
		for (const float Side : { 0.1f, 0.9f })
		{
			const float Line = Side + 0.025f * (StreakNoise(Side, V, 2, 30, 196) - 0.5f) + 0.004f * (StreakNoise(U, V, 4, 360, 197) - 0.5f);
			Crack = FMath::Max(Crack, CrackLine(FMath::Abs(U - Line) * Width * 100.f, 1.4f) * FMath::SmoothStep(0.55f, 0.65f, StreakNoise(Side, V, 1, 9, 198)));
		}
		// Across the road: a chance in each 3 m, wholly inside it; most reach only part way.
		const int32 Band = FMath::FloorToInt(Along / 3.f);
		if (Hash2(Band, 0, 199) < 0.22f)
		{
			const float Start = Hash2(Band, 1, 199) * 0.45f;
			const float End = FMath::Min(Start + 0.2f + 0.55f * Hash2(Band, 2, 199), 1.f);
			const float At = Band * 3.f + 0.5f + 2.f * Hash2(Band, 3, 199) + 0.5f * (StreakFbm(U, 0.5f, 8, 1, 2, 200) - 0.5f) + 0.03f * (StreakNoise(U, 0.5f, 64, 1, 201) - 0.5f);
			const float Reach = FMath::SmoothStep(Start, Start + 0.04f, U) * (1.f - FMath::SmoothStep(End - 0.04f, End, U));
			Crack = FMath::Max(Crack, CrackLine(FMath::Abs(Along - At) * 100.f, 3.f) * Reach);
		}
		// Crazing in stretches of a wheel track, where the surface has fatigued: a network of small polygons (about 25 cm),
		// their edges a little ragged.
		const float Tracks = FMath::Max(1.f - FMath::SmoothStep(0.05f, 0.09f, FMath::Abs(U - 0.27f)), 1.f - FMath::SmoothStep(0.05f, 0.09f, FMath::Abs(U - 0.73f)));
		const float Fatigued = Tracks * FMath::SmoothStep(0.62f, 0.7f, StreakNoise(U, V, 3, 18, 202));
		if (Fatigued > 0.f)
		{
			const float Ragged = 0.03f * (StreakNoise(U, V, 56, 288, 203) - 0.5f);
			const float Edge = CellEdge(U * Width + Ragged, Along - Ragged, 0.25f, 144, 204);
			Crack = FMath::Max(Crack, (1.f - FMath::SmoothStep(0.012f, 0.03f, Edge)) * Fatigued);
		}
		// A patch is fresh, with no cracks yet.
		Crack *= Patch > 0.f ? 0.f : 1.f;

		// Leaves drift against the edges, thickest at the kerb and in drifts along it.
		const float FromEdge = FMath::Min(U, 1.f - U) * Width;
		const float Drift = (1.f - FMath::SmoothStep(0.1f, 0.9f, FromEdge)) * (0.25f + 0.75f * StreakNoise(U, V, 2, 24, 205));
		float Leaf = 0.f;
		// 512 cells along, so they meet across the texture's seam.
		constexpr float LeafCell = Length / 512.f;
		const float CellX = U * Width / LeafCell;
		const float CellY = Along / LeafCell;
		const int32 LeafX = FMath::FloorToInt(CellX);
		const int32 LeafY = FMath::FloorToInt(CellY);
		constexpr int32 LeafRows = 512;
		for (int32 DY = -1; DY <= 1 && Leaf == 0.f; ++DY)
		{
			for (int32 DX = -1; DX <= 1 && Leaf == 0.f; ++DX)
			{
				const int32 X = LeafX + DX;
				const int32 Y = ((LeafY + DY) % LeafRows + LeafRows) % LeafRows;
				if (Hash2(X, Y, 206) > Drift * 0.45f)
				{
					continue;
				}
				// A leaf 4 to 7 cm long, lying at any angle.
				const float Angle = Hash2(X, Y, 207) * PI;
				const float Size = (0.04f + 0.03f * Hash2(X, Y, 208)) * 0.5f;
				float DXm = (CellX - (X + Hash2(X, Y, 209))) * LeafCell;
				float DYm = (CellY - (LeafY + DY + Hash2(X, Y, 210))) * LeafCell;
				const float Lengthwise = DXm * FMath::Cos(Angle) + DYm * FMath::Sin(Angle);
				const float Crosswise = -DXm * FMath::Sin(Angle) + DYm * FMath::Cos(Angle);
				if (FMath::Square(Lengthwise / Size) + FMath::Square(Crosswise / (Size * 0.55f)) < 1.f)
				{
					Leaf = 0.35f + 0.65f * Hash2(X, Y, 211);
				}
			}
		}
		return FLinearColor(Patch, Crack, Leaf);
	}

	/** A dirt track across its width (U) and 9 m along it (V): R the wheel ruts, G grass down the middle and the verges, B puddles in the ruts. */
	FLinearColor TrackPixel(float U, float V)
	{
		const float Wobble = (TileNoise(V * 8.f, 0.5f, 8, 171) - 0.5f) * 0.05f;
		const float Rut = FMath::Clamp(FMath::Max(1.f - FMath::Abs(U - 0.28f - Wobble) / 0.085f, 1.f - FMath::Abs(U - 0.72f - Wobble) / 0.085f), 0.f, 1.f);
		const float Patchy = TileNoise(U * 16.f, V * 16.f, 16, 172);
		const float Middle = 1.f - FMath::SmoothStep(0.05f, 0.11f, FMath::Abs(U - 0.5f - Wobble));
		const float Grass = FMath::Clamp(Middle * (0.3f + 0.75f * Patchy), 0.f, 1.f);
		const float Puddle = FMath::SmoothStep(0.68f, 0.76f, TileNoise(U * 6.f, V * 6.f, 6, 173)) * FMath::Clamp(Rut * 1.5f, 0.f, 1.f);
		return FLinearColor(Rut, Grass, Puddle);
	}

	/**
	 * A footpath across its width (U) and 6 m along it (V): R its tread worn a little darker down the middle, G grass
	 * fraying in over its ragged edges and in a few tufts on it, B nothing (no ruts, so no puddles). Past the tread (U under
	 * 0.2 or over 0.8, the ribbon's fringe) the grass shows a little earth, as the terrain's worn band does there.
	 */
	FLinearColor PathPixel(float U, float V)
	{
		// The tread wanders a little along the path and frays at two scales, so its edge never reads as a laid strip.
		const float Wander = (TileNoise(V * 6.f, 0.5f, 6, 181) - 0.5f) * 0.08f;
		const float Fray = (TileNoise(U * 12.f, V * 12.f, 12, 182) - 0.5f) * 0.12f + (TileNoise(U * 40.f, V * 40.f, 40, 183) - 0.5f) * 0.05f;
		const float Across = FMath::Abs(U - 0.5f - Wander);
		const float Verge = FMath::SmoothStep(0.25f, 0.33f, Across + Fray);
		const float Tufts = FMath::SmoothStep(0.76f, 0.86f, TileNoise(U * 16.f, V * 16.f, 16, 184)) * 0.5f;
		const float Tread = (1.f - FMath::SmoothStep(0.f, 0.16f, Across)) * 0.35f;
		return FLinearColor(Tread, FMath::Max(Verge * 0.7f, Tufts * (1.f - Verge)), 0.f);
	}

	/** 8 m: small waves, as a tangent-space normal map. */
	TArray<FLinearColor> DrawWaterNormals(int32 Size)
	{
		TArray<float> Heights;
		Heights.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float U = (X + 0.5f) / Size;
				const float V = (Y + 0.5f) / Size;
				Heights[Y * Size + X] = TileFbm(U, V, 6, 5, 151);
			}
		}
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		// The slope a pixel apart, kept the same at any size.
		const float Strength = 6.f * Size / 256.f;
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				auto H = [&](int32 PX, int32 PY) { return Heights[((PY + Size) % Size) * Size + ((PX + Size) % Size)]; };
				const float DX = (H(X + 1, Y) - H(X - 1, Y)) * Strength;
				const float DY = (H(X, Y + 1) - H(X, Y - 1)) * Strength;
				const FVector3f Normal = FVector3f(-DX, -DY, 1.f).GetSafeNormal();
				Pixels[Y * Size + X] = FLinearColor(Normal.X * 0.5f + 0.5f, Normal.Y * 0.5f + 0.5f, Normal.Z * 0.5f + 0.5f);
			}
		}
		return Pixels;
	}

	/**
	 * 6 km of sky seen from below, tiling: big heaps of fair-weather cumulus, a kilometre or two across, with wide blue
	 * gaps between them (A the cover, a little under half the sky), firm at their edges: white and thin at their rims,
	 * lumpy with billows, and grey-blue under their thick flat bases, as cumulus are from below.
	 */
	FLinearColor CloudPixel(float U, float V)
	{
		const float Heaps = TileFbm(U, V, 2, 3, 9101);
		const float Billows = TileFbm(U, V, 10, 4, 9133);
		const float Lumps = TileFbm(U, V, 24, 2, 9157);
		const float Shape = Heaps * 0.8f + Billows * 0.28f;
		const float Thick = FMath::SmoothStep(0.58f, 0.78f, Shape);
		const float Shade = Thick * (0.7f + 0.3f * Billows) * (0.75f + 0.5f * Lumps);
		FLinearColor Color = Mix(FLinearColor(0.99f, 0.99f, 1.f), FLinearColor(0.6f, 0.64f, 0.72f), Shade);
		Color.A = FMath::SmoothStep(0.51f, 0.61f, Shape);
		return Color;
	}

	/** The horizon's cloud band (BuildCloudBand): its bottom and top over the sea (cm), and its distance out. */
	constexpr float CloudBandBottom = 60000.f;
	constexpr float CloudBandTop = 360000.f;
	constexpr float CloudBandRadius = 1600000.f;
	/** A quarter of the way round the band at its distance (km): the width one strip of CloudBandPixel covers. */
	constexpr float CloudBandStripKm = 2.f * PI * CloudBandRadius / 100000.f / 4.f;

	/**
	 * The cumulus low over the horizon seen from the side (2026-12-21, the owner's gameplay reference), where the dome's
	 * clouds, seen edge on, would only be thin streaks: two strips one over the other (V 0..0.5 and 0.5..1, each a
	 * quarter of the way round the horizon and the band's height), each a row of heaps on flat bases at about one level,
	 * each heap a body of big billows crowned with smaller ones, every billow lit on its sunward side and shaded on the
	 * other, greying toward the base; soft broken edges. Clear sky at both ends of a strip, so any strip joins any other.
	 */
	FLinearColor CloudBandPixel(float U, float V)
	{
		const int32 Strip = V < 0.5f ? 0 : 1;
		const float HeightKm = (1.f - (V - 0.5f * Strip) * 2.f) * (CloudBandTop - CloudBandBottom) / 100000.f;
		const float AlongKm = U * CloudBandStripKm;
		// The sun high and to one side, the same for every billow (the drawn light never contradicts itself).
		const FVector3f Sun = FVector3f(-0.35f, 0.75f, 0.55f).GetSafeNormal();
		constexpr int32 Heaps = 6;
		constexpr int32 Puffs = 26;
		float Best = -1.f;
		FVector3f Normal = FVector3f::UpVector;
		float HeapTop = 1.f;
		float Base = 0.f;
		const float StripBase = 0.25f + 0.2f * Hash2(Strip, 4, 9290);
		for (int32 Heap = 0; Heap < Heaps; ++Heap)
		{
			const int32 Seed = 9200 + Strip * 100 + Heap * 7;
			if (Hash2(Heap, Strip, Seed) < 0.15f)
			{
				continue;
			}
			// Each heap in its own slot, clear of the strip's ends.
			const float Center = (0.1f + 0.8f * (Heap + 0.5f) / Heaps + (Hash2(Heap, 1, Seed) - 0.5f) * 0.03f) * CloudBandStripKm;
			const float Width = 1.2f + 1.8f * Hash2(Heap, 2, Seed);
			const float Tall = 0.35f + 1.4f * FMath::Square(Hash2(Heap, 3, Seed));
			const float HeapBase = StripBase + 0.06f * Hash2(Heap, 8, Seed);
			if (FMath::Abs(AlongKm - Center) > 0.5f * Width + 0.9f)
			{
				continue;
			}
			const float Scale = FMath::Clamp(Width * 0.5f, 0.7f, 1.3f);
			for (int32 Puff = 0; Puff < Puffs; ++Puff)
			{
				// The first billows big and low (the heap's body), the later ones smaller and out on its outline.
				const float Rank = (Puff + 0.5f) / Puffs;
				const float Radius = FMath::Lerp(0.42f, 0.13f, Rank) * (0.8f + 0.4f * Hash2(Puff, 6, Seed)) * Scale;
				const float Across = (Hash2(Puff, 5, Seed) - 0.5f) * Width * FMath::Lerp(0.6f, 1.f, Rank);
				const float Crown = Tall * FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(2.f * Across / Width)));
				const float Up = FMath::Lerp(Radius * 0.5f, FMath::Max(Radius * 0.5f, Crown), FMath::Lerp(0.3f, 1.f, Rank) * (0.6f + 0.4f * Hash2(Puff, 7, Seed)));
				const float DX = AlongKm - (Center + Across);
				const float DY = HeightKm - (HeapBase + Up);
				const float Distance = FMath::Sqrt(DX * DX + DY * DY);
				const float Inside = 1.f - Distance / Radius;
				if (Inside > Best)
				{
					Best = Inside;
					Normal = FVector3f(DX / Radius, DY / Radius, FMath::Sqrt(FMath::Max(0.f, 1.f - FMath::Square(Distance / Radius))));
					HeapTop = FMath::Max(0.3f, Tall + 0.3f);
					Base = HeapBase;
				}
			}
		}
		const float Edge = (TileFbm(U, V, 24, 3, 9301) - 0.5f) * 0.25f;
		const float Above = HeightKm - Base;
		const float Alpha = FMath::SmoothStep(0.f, 0.2f, Best + Edge) * FMath::SmoothStep(-0.03f, 0.12f, Above);
		const float Lit = FMath::Clamp(FVector3f::DotProduct(Normal, Sun), 0.f, 1.f);
		const float Height = FMath::Clamp(Above / HeapTop, 0.f, 1.f);
		const float Light = FMath::Clamp(0.22f + 0.55f * Lit + 0.25f * Height, 0.f, 1.f) * FMath::Lerp(0.8f, 1.f, FMath::SmoothStep(0.f, 0.25f, Above));
		FLinearColor Color = Mix(FLinearColor(0.52f, 0.56f, 0.64f), FLinearColor(0.93f, 0.94f, 0.96f), Light);
		Color.A = Alpha;
		return Color;
	}

	/**
	 * The far shore's hills round the sea (2026-12-21, the owner's gameplay reference, whose valleys end in hazy hills):
	 * the ridge's height (m) at an angle round the map, 0..1, from a few waves round the circle, so it joins up all the
	 * way round, varied enough that no two stretches look alike.
	 */
	float FarRidge(float Angle, int32 Seed)
	{
		static constexpr int32 Waves[] = { 2, 3, 5, 9, 14, 23, 37, 61, 97 };
		static constexpr float Weights[] = { 0.3f, 0.45f, 0.35f, 0.22f, 0.14f, 0.08f, 0.05f, 0.03f, 0.02f };
		static_assert(UE_ARRAY_COUNT(Waves) == UE_ARRAY_COUNT(Weights));
		float Sum = 0.f;
		float Total = 0.f;
		for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Waves)); ++Index)
		{
			const float Phase = 2.f * PI * Hash2(Index, Seed, 9400);
			Sum += Weights[Index] * FMath::Sin(Waves[Index] * Angle + Phase);
			Total += Weights[Index];
		}
		return 0.5f + 0.5f * Sum / Total;
	}

	/**
	 * Fine detail round the far shore, 0..1 at an angle round the map: waves a few hundred metres long at the hills'
	 * distance (SM_BD_FarHills is drawn every half degree, four or more points to the shortest), for spurs and gullies
	 * down their slopes and a broken ridge line.
	 */
	float FarSpurs(float Angle, int32 Seed)
	{
		static constexpr int32 Waves[] = { 29, 43, 67, 101, 151 };
		static constexpr float Weights[] = { 0.35f, 0.3f, 0.2f, 0.1f, 0.05f };
		static_assert(UE_ARRAY_COUNT(Waves) == UE_ARRAY_COUNT(Weights));
		float Sum = 0.f;
		for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Waves)); ++Index)
		{
			Sum += Weights[Index] * FMath::Sin(Waves[Index] * Angle + 2.f * PI * Hash2(Index, Seed, 9450));
		}
		return 0.5f + 0.5f * Sum;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Materials, built with FIronveilMaterialGraph.

	using FPin = FIronveilMaterialPin;
	using FGraph = FIronveilMaterialGraph;

	UMaterial* NewMaterial(const FString& Name)
	{
		return IronveilMapMaterials::New(IronveilMapArt::ArtRoot, Name);
	}

	void UseOnInstances(UMaterial* Material)
	{
		IronveilMapMaterials::UseOnInstances(Material);
	}

	UMaterial* FinishMaterial(UMaterial* Material, const FGraph& Graph)
	{
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * M_BD_Surface: Pattern projected along the face's main axis at TileSize, times Tint, the vertex colours and the macro
	 * variation. Walls take (horizontal, -height) so rows run level; floors and roofs take world X and Y. The vertex
	 * colours carry a modelled prop's shading (IronveilMapProps: darker in its hollows and where it meets the ground);
	 * plain parts are white, so it changes nothing on them.
	 */
	UMaterial* MakeSurfaceMaterial(UTexture2D* DefaultPattern, UTexture2D* FlatBumps, UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Surface"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		// The relief is worked out in the world (below), as the pattern is projected rather than laid along the mesh.
		Material->bTangentSpaceNormal = false;
		// The world height the rain runs from over each vertex, for the streaks under each ledge (below), worked out in the
		// vertex shader, where an instance's own transform is known (the mesh's bounds will not do: an instanced mesh's
		// are its whole component's). A merged building (FIronveilMapKit::BeginMerge) carries it in its second UV channel,
		// its x the world height and its y as -1000 less the vertex's height over the ground; a kit box's is its unit
		// cube's top (half its scaled height over its middle). The second channel out marks either, so a built mesh, whose
		// top this is not, gets no ledge streaks.
		Material->NumCustomizedUVs = 1;
		FGraph Graph(*Material);
		const FPin MeshData = Graph.TexCoord(1);
		const FPin Merged = Graph.Custom(TEXT("return Data.y < -500.0 ? 1.0 : 0.0;"), { { TEXT("Data"), MeshData } }, 1);
		const FPin Upright = Graph.LocalToWorldVector(Graph.Color(FLinearColor(0.f, 0.f, 1.f)));
		const FPin HalfHeight = Graph.Mul(Graph.Power(Graph.Dot(Upright, Upright), 0.5f), Graph.Scalar(50.f));
		const FPin PieceTop = Graph.Lerp(Graph.Add(Graph.Mask(Graph.ObjectPosition(), false, false, true), HalfHeight), Graph.Mask(MeshData, true, false), Merged);
		const FPin OnCube = Graph.Custom(TEXT("return abs(abs(Z) - 50.0) < 0.5 ? 1.0 : 0.0;"), { { TEXT("Z"), Graph.Mask(Graph.MeshPosition(), false, false, true) } }, 1);
		Graph.Output(Graph.Append(PieceTop, Graph.Max(OnCube, Merged)), MP_CustomizedUVs0);
		const FPin World = Graph.WorldPosition();
		const FPin Position = Graph.Div(World, Graph.ScalarParameter(TEXT("TileSize"), 100.f));
		const FPin VertexNormal = Graph.VertexNormal();
		const FPin Normal = Graph.Abs(VertexNormal);
		const FPin NX = Graph.Mask(Normal, true, false);
		const FPin NY = Graph.Mask(Normal, false, true);
		const FPin NZ = Graph.Mask(Normal, false, false, true);
		const FPin OnX = Graph.Step(NY, NX);
		const FPin OnFloor = Graph.Step(Graph.Max(NX, NY), NZ);
		const FPin Down = Graph.Mul(Graph.Mask(Position, false, false, true), Graph.Scalar(-1.f));
		const FPin FacingX = Graph.Append(Graph.Mask(Position, false, true), Down);
		const FPin FacingY = Graph.Append(Graph.Mask(Position, true, false), Down);
		const FPin Wall = Graph.Lerp(FacingY, FacingX, OnX);
		const FPin UV = Graph.Lerp(Wall, Graph.Mask(Position, true, true), OnFloor);
		const FPin Pattern = Graph.TextureParameter(TEXT("Pattern"), DefaultPattern, UV);

		// Relief (2026-12-21 look-and-feel audit 1): the pattern's normal map turned into the world along the directions
		// its U and V run in on this face (walls: along the wall and down it; floors: world X and Y), so bricks, ribs,
		// boards and pits catch the low sun. Bump scales it per look.
		const FPin AlongU = Graph.Lerp(Graph.Lerp(Graph.Color(FLinearColor(1.f, 0.f, 0.f)), Graph.Color(FLinearColor(0.f, 1.f, 0.f)), OnX), Graph.Color(FLinearColor(1.f, 0.f, 0.f)), OnFloor);
		const FPin AlongV = Graph.Lerp(Graph.Color(FLinearColor(0.f, 0.f, -1.f)), Graph.Color(FLinearColor(0.f, 1.f, 0.f)), OnFloor);
		const FPin Bumps = Graph.TextureParameter(TEXT("Bumps"), FlatBumps, UV, true);
		const FPin Bump = Graph.ScalarParameter(TEXT("Bump"), 1.f);
		const FPin Tilt = Graph.Add(Graph.Mul(AlongU, Graph.Mul(Graph.Mask(Bumps, true, false), Bump)), Graph.Mul(AlongV, Graph.Mul(Graph.Mask(Bumps, false, true), Bump)));
		Graph.Output(Graph.Normalize(Graph.Add(VertexNormal, Tilt)), MP_Normal);

		// Weather (the same audit): soft streaks run down the walls, about 40 cm wide and under a metre or two long, from the
		// macro texture stretched tall, darker and duller where they run; sparse, so no wall is smeared from eave to foot
		// (2026-12-22 slice review). Walls only; Grime sets how much per look.
		const FPin Across = Graph.Lerp(Graph.Mask(World, true, false), Graph.Mask(World, false, true), OnX);
		const FPin StreakUV = Graph.Append(Graph.Div(Across, Graph.Scalar(160.f)), Graph.Div(Graph.Mask(World, false, false, true), Graph.Scalar(450.f)));
		const FPin Streaks = Graph.Saturate(Graph.Mul(Graph.Sub(Graph.Texture(Macro, StreakUV), Graph.Scalar(0.58f)), Graph.Scalar(4.f)));
		// And where rain runs off a ledge (slice review 8, 2026-12-22: plain clean walls): under every sill, parapet,
		// floor band and coping, the top of each piece, a faint drip line, and streaks hanging from it in loose groups
		// along the ledge with clean stretches between, each streak its own width and half a metre to two long, fading
		// as it runs down. The noise sits around 0.48 (0.41-0.55 in half its texels), so it is stretched hard; a single
		// spacing read as a row of even stripes, like siding.
		const FPin Top = Graph.Mask(Graph.TexCoord(0), true, false);
		const FPin Below = Graph.Custom(TEXT("return Top - Pos.z;"), { { TEXT("Top"), Top }, { TEXT("Pos"), World } }, 1);
		auto Band = [&Graph, &Macro](const FPin& At, float From, float Stretch)
		{
			return Graph.Saturate(Graph.Mul(Graph.Sub(FPin{ Graph.Texture(Macro, At).Expression, 1 }, Graph.Scalar(From)), Graph.Scalar(Stretch)));
		};
		const FPin Groups = Band(Graph.Append(Graph.Div(Across, Graph.Scalar(260.f)), Graph.Div(Top, Graph.Scalar(700.f))), 0.41f, 5.f);
		const FPin Lines = Band(Graph.Append(Graph.Div(Across, Graph.Scalar(48.f)), Graph.Add(Graph.Div(Top, Graph.Scalar(900.f)), Graph.Scalar(0.21f))), 0.45f, 7.f);
		const FPin Reach = Graph.Add(Graph.Scalar(50.f), Graph.Mul(Graph.Scalar(170.f),
			FPin{ Graph.Texture(Macro, Graph.Append(Graph.Div(Across, Graph.Scalar(130.f)), Graph.Scalar(0.37f))).Expression, 1 }));
		const FPin Started = Graph.Saturate(Graph.Div(Below, Graph.Scalar(4.f)));
		const FPin Fading = Graph.OneMinus(Graph.Saturate(Graph.Div(Below, Reach)));
		const FPin Hanging = Graph.Mul(Graph.Mul(Graph.Mul(Groups, Lines), Graph.Mul(Fading, Fading)), Started);
		const FPin DripLine = Graph.Mul(Graph.Mul(Graph.OneMinus(Graph.Saturate(Graph.Div(Below, Graph.Scalar(14.f)))), Started),
			Graph.Add(Graph.Scalar(0.3f), Graph.Mul(Groups, Graph.Scalar(0.2f))));
		const FPin OnWall = Graph.Mul(Graph.OneMinus(OnFloor), Graph.ScalarParameter(TEXT("Grime"), 0.f));
		// Darker under the ledges than the scattered streaks, as the run-off carries the dirt there; at half strength they
		// did not show from 10 m (slice review 9).
		const FPin UnderLedge = Graph.Mul(Graph.Max(Hanging, DripLine), Graph.Mul(Graph.Mask(Graph.TexCoord(0), false, true), Graph.Scalar(0.85f)));
		// A merged building's dirty foot (slice review D8): splashed earth up to 25-60 cm, its top edge ragged along the
		// wall, darkest where the wall meets the ground. Only merged parts know their height over the ground.
		const FPin OverGround = Graph.Custom(TEXT("return Data.y < -500.0 ? -1000.0 - Data.y : 10000.0;"), { { TEXT("Data"), MeshData } }, 1);
		// Its top ragged at two sizes, a metre and 10-20 cm, so it reads as splashes rather than a painted band from 10 m
		// (slice review 10, 2026-12-22). The noise repeats 4 cells a tile and sits round 0.48 (0.32-0.65 in 80% of it).
		auto Swing = [&Graph, &Macro, &Across](float Spacing, float Row, float Reach)
		{
			const FPin Value = { Graph.Texture(Macro, Graph.Append(Graph.Div(Across, Graph.Scalar(Spacing)), Graph.Scalar(Row))).Expression, 1 };
			return Graph.Mul(Graph.Sub(Value, Graph.Scalar(0.48f)), Graph.Scalar(Reach));
		};
		const FPin SplashTop = Graph.Add(Graph.Add(Graph.Scalar(42.f), Swing(400.f, 0.71f, 60.f)), Swing(60.f, 0.33f, 50.f));
		const FPin Splashed = Graph.Saturate(Graph.Div(Graph.Sub(SplashTop, OverGround), Graph.Scalar(10.f)));
		// Heaviest in the bottom 15 cm, thinning to its top.
		const FPin Thick = Graph.Add(Graph.Scalar(0.35f), Graph.Mul(Graph.Scalar(0.45f), Graph.OneMinus(Graph.Saturate(Graph.Div(Graph.Sub(OverGround, Graph.Scalar(15.f)), Graph.Scalar(20.f))))));
		const FPin Foot = Graph.Mul(Graph.Mul(Splashed, Thick), Graph.OneMinus(OnFloor));
		const FPin Grime = Graph.Mul(Graph.Max(Graph.Mul(Graph.Mask(Streaks, true, false), Graph.Scalar(0.28f)), UnderLedge), OnWall);

		const FPin Shading = Graph.Mask(Graph.VertexColor(), true, true, true);
		const FPin Tinted = Graph.Mul(Graph.Mul(Pattern, Graph.ColorParameter(TEXT("Tint"), FLinearColor::White)), Shading);
		// Earth, the same on every look (round 10, 2026-12-22: scaled by the look's grime and darkening only, it vanished on
		// render and on the dark socles): dark mud on a pale wall, pale dust on a dark socle, so it shows on both (slice
		// review 10: a mud colour added nothing to the dark plinths).
		const FPin Lightness = Graph.Dot(Tinted, Graph.Color(FLinearColor(0.3f, 0.59f, 0.11f)));
		const FPin Earth = Graph.Lerp(Graph.Color(FLinearColor(0.17f, 0.145f, 0.115f)), Graph.Color(FLinearColor(0.07f, 0.055f, 0.04f)),
			Graph.Saturate(Graph.Div(Graph.Sub(Lightness, Graph.Scalar(0.06f)), Graph.Scalar(0.15f))));
		// Grime is a warm grey-brown, so it takes more blue than red out (slice review 9: neutral grey read as shadow).
		const FPin Weathered = Graph.Lerp(Graph.Mul(Tinted, Graph.OneMinus(Graph.Mul(Grime, Graph.Color(FLinearColor(0.85f, 0.95f, 1.1f))))), Earth, Foot);
		// A merged building's walls also hold the light as a built wall does (slice review 10): darker where they meet the
		// ground (the bottom 25 cm) and in the lee of each ledge and eave (60 cm under it), and two or three soft stains a
		// wall, a metre to three across, a little darker and warmer. A kit box knows neither, so the island is unchanged.
		const FPin MergedWall = Graph.Mul(Merged, Graph.OneMinus(OnFloor));
		const FPin Contact = Graph.Mul(Graph.OneMinus(Graph.Saturate(Graph.Div(OverGround, Graph.Scalar(25.f)))), Graph.Scalar(0.3f));
		const FPin Lee = Graph.Mul(Graph.OneMinus(Graph.Saturate(Graph.Div(Below, Graph.Scalar(60.f)))), Graph.Scalar(0.2f));
		// The stains in cells about 1.3 m across and twice as tall, as water runs down a wall, over a sixth of it (at a
		// 0.6 m cell and a lower threshold they blotched every wall like camouflage; round ones read as airbrushed: round
		// 11), on outside walls only (an indoor vertex stands 200 m under its ledge).
		const FPin StainNoise = FPin{ Graph.Texture(Macro, Graph.Append(Graph.Div(Across, Graph.Scalar(520.f)), Graph.Add(Graph.Div(Graph.Mask(World, false, false, true), Graph.Scalar(1100.f)), Graph.Scalar(0.17f)))).Expression, 1 };
		const FPin Outside = Graph.Step(Below, Graph.Scalar(10000.f));
		const FPin Stain = Graph.Mul(Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(StainNoise, Graph.Scalar(0.6f)), Graph.Scalar(8.f))), Graph.Scalar(0.13f)), Outside);
		const FPin Held = Graph.Mul(Graph.Mul(Graph.OneMinus(Graph.Mul(Contact, MergedWall)), Graph.OneMinus(Graph.Mul(Lee, MergedWall))),
			Graph.OneMinus(Graph.Mul(Graph.Mul(Stain, MergedWall), Graph.Color(FLinearColor(0.92f, 1.f, 1.1f)))));
		Graph.Output(Graph.Mul(Graph.Mul(Weathered, Held), Graph.MacroVariation(Macro, 0.12f)), MP_BaseColor);
		Graph.Output(Graph.Add(Graph.ScalarParameter(TEXT("Roughness"), 0.85f), Graph.Mul(Graph.Max(Grime, Foot), Graph.Scalar(0.2f))), MP_Roughness);
		Graph.Output(Graph.ScalarParameter(TEXT("Metallic"), 0.f), MP_Metallic);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * What a window pane reflects (M_BD_Glass, M_BD_Interior; 2026-12-21 look-and-feel audit 1: windows were near-black
	 * metal, so every one read as a hole), as the pane's own colour, from the view reflected off it (V - 2 (N.V) N): the
	 * ground's warm grey below, a dark treeline whose top rises and falls around the compass, soft-edged (gate review G8,
	 * 2026-12-23: a peak drawn every few degrees read as saw teeth), drifting along a wall so neighbouring panes differ, and the sky over it, pale at the horizon and deep blue above. The horizon sits a little
	 * low, so a pane seen from the street holds trees across its lower part and sky over them, not one flat grey (slice
	 * review 8, 2026-12-22). A phone, which draws no reflections, still sees glass; on PC the low roughness lays the real
	 * reflection over it. No texture: cheap.
	 */
	const TCHAR* const ReflectionCode = TEXT(R"(
float3 V = normalize(Rel);
float3 R = V - 2.0 * dot(N, V) * N;
float Az = atan2(R.y, R.x) + dot(Pane, float2(0.0009, 0.0013));
float Top = 0.03 + 0.02 * sin(Az * 7.0) + 0.012 * sin(Az * 17.0 + 1.3) + 0.009 * sin(Az * 43.0 + 0.4) + 0.006 * sin(Az * 101.0 + 2.1);
float3 Ground = float3(0.1, 0.094, 0.078);
float3 Trees = float3(0.03, 0.05, 0.032);
float3 Sky = lerp(float3(0.5, 0.57, 0.66), float3(0.22, 0.36, 0.68), saturate((R.z - Top) / 0.4));
float3 Low = lerp(Ground, Trees, saturate((R.z + 0.16) / 0.06));
return lerp(Low, Sky, smoothstep(Top - 0.02, Top + 0.02, R.z));
)");

	FPin GlassReflection(FGraph& Graph)
	{
		return Graph.Custom(ReflectionCode, { { TEXT("Rel"), Graph.CameraRelativePosition() }, { TEXT("N"), Graph.VertexNormal() },
			{ TEXT("Pane"), Graph.Mask(Graph.WorldPosition(), true, true) } }, 3);
	}

	UMaterial* MakeGlassMaterial()
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Glass"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		FGraph Graph(*Material);
		const FPin Glancing = Graph.Lerp(Graph.Scalar(0.62f), Graph.Scalar(1.f), Graph.Fresnel(3.f));
		Graph.Output(Graph.Mul(Graph.Mul(GlassReflection(Graph), Glancing), Graph.ColorParameter(TEXT("Tint"), FLinearColor::White)), MP_BaseColor);
		Graph.Output(Graph.ScalarParameter(TEXT("Roughness"), 0.06f), MP_Roughness);
		Graph.Output(Graph.ScalarParameter(TEXT("Metallic"), 0.f), MP_Metallic);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * The room behind an M_BD_Interior pane, in HLSL: the view followed from the pane into a box room behind it (3.6 m
	 * between its side walls, its floor Sill under the pane's foot, 2.9 m to the ceiling, 5 m deep) and the colour of
	 * the wall, floor or ceiling it meets. With Stock, a shop: shelves of goods along the back wall, terrazzo, panel
	 * lights; without, a lived-in room, dimmer than a lit shop: painted walls, boards, a picture or a dresser. Darker
	 * deep in and in the corners.
	 */
	const TCHAR* const InteriorCode = TEXT(R"(
float3 n = normalize(N);
float3 across = normalize(cross(float3(0, 0, 1), n));
float3 v = normalize(Pos - Cam);
float3 d = float3(dot(v, across), v.z, max(-dot(v, n), 0.05));
const float Wide = 360.0;
const float High = 290.0;
const float Deep = 500.0;
float a = dot(Pos, across) / Wide;
float cell = floor(a);
float x = (a - cell) * Wide;
float y = Pos.z - (Foot - Sill);
float tx = d.x > 0.0 ? (Wide - x) / max(d.x, 0.0001) : x / max(-d.x, 0.0001);
float ty = d.y > 0.0 ? (High - y) / max(d.y, 0.0001) : y / max(-d.y, 0.0001);
float tz = Deep / d.z;
float t = min(tz, min(tx, ty));
float3 p = float3(x + d.x * t, y + d.y * t, d.z * t);
float hash = frac(sin(cell * 12.9898 + Foot * 0.0137) * 43758.5453);
float3 wall = Stock > 0.5 ? float3(0.7, 0.69, 0.64) : lerp(float3(0.62, 0.55, 0.45), float3(0.5, 0.56, 0.6), hash);
float3 color = wall;
if (t == tz)
{
	if (Stock > 0.5)
	{
		float bay = (p.y - 18.0) / 44.0;
		float shelf = floor(bay);
		float inBay = (bay - shelf) * 44.0;
		if (shelf >= 0.0 && shelf < 4.0)
		{
			float slot = floor(p.x / 21.0);
			float pick = frac(sin(dot(float3(slot, shelf, cell), float3(12.9898, 78.233, 37.719))) * 43758.5453);
			float pick2 = frac(pick * 7.31 + 0.17);
			float tall = lerp(12.0, 32.0, pick2);
			float edge = frac(p.x / 21.0);
			float3 goods[5] = { float3(0.62, 0.12, 0.08), float3(0.12, 0.3, 0.62), float3(0.8, 0.62, 0.16), float3(0.18, 0.48, 0.26), float3(0.82, 0.8, 0.74) };
			float3 product = goods[(int)min(pick2 * 5.0, 4.0)] * lerp(0.75, 1.1, pick);
			color = (inBay > 4.0 && inBay - 4.0 < tall && edge > 0.07 && pick > 0.1) ? product : float3(0.16, 0.15, 0.14);
			color = inBay < 4.0 ? float3(0.78, 0.78, 0.75) : color;
		}
	}
	else
	{
		float2 q = float2(p.x - Wide * 0.5, p.y - 150.0);
		color = (abs(q.x) < 45.0 && abs(q.y) < 30.0 && hash > 0.4) ? float3(0.3, 0.25, 0.2) : color;
		color = (p.y < 85.0 && abs(p.x - Wide * 0.35) < 70.0 && hash < 0.6) ? float3(0.28, 0.18, 0.11) : color;
	}
}
else if (t == ty)
{
	if (d.y < 0.0)
	{
		color = Stock > 0.5 ? float3(0.46, 0.45, 0.42) * (0.94 + 0.06 * step(0.5, frac((p.x + p.z) / 80.0))) : float3(0.32, 0.21, 0.12) * (0.85 + 0.15 * step(0.5, frac(p.x / 18.0)));
	}
	else
	{
		float lit = step(0.35, frac(p.z / 160.0)) * step(frac(p.z / 160.0), 0.6) * step(0.3, frac(p.x / 120.0)) * step(frac(p.x / 120.0), 0.7);
		color = lerp(float3(0.82, 0.82, 0.8), float3(1.0, 1.0, 0.96), lit * step(0.5, Stock));
	}
}
else
{
	color = wall * (p.y < 100.0 ? 0.85 : 1.0);
}
float depth = saturate(p.z / Deep);
float corner = min(min(p.x, Wide - p.x), min(p.y, High - p.y));
return color * lerp(1.0, 0.45, depth) * lerp(0.75, 1.0, saturate(corner / 40.0)) * (Stock > 0.5 ? 1.0 : 0.55);
)");

	/**
	 * M_BD_Interior: a pane with a room behind it (InteriorCode; slice review 7, 2026-12-22: the shop's windows read as
	 * black panels). The room lights itself (emissive, about a third of a sunlit wall's brightness at InteriorLight), so
	 * a pane in shade still shows it, and the land and sky reflect over it as on M_BD_Glass, more at a glancing view.
	 * Opaque: a pane still stops players and shots (the side a player inside sees is plain glass). The pane's foot is
	 * taken from its instance (customized UVs: its middle less half its height), so a pane of any size and height gets
	 * its room's floor in the right place.
	 */
	UMaterial* MakeInteriorMaterial()
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Interior"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		Material->NumCustomizedUVs = 1;
		FGraph Graph(*Material);
		const FPin Upright = Graph.LocalToWorldVector(Graph.Color(FLinearColor(0.f, 0.f, 1.f)));
		const FPin HalfHeight = Graph.Mul(Graph.Power(Graph.Dot(Upright, Upright), 0.5f), Graph.Scalar(50.f));
		const FPin Foot = Graph.Sub(Graph.Mask(Graph.ObjectPosition(), false, false, true), HalfHeight);
		Graph.Output(Graph.Append(Foot, Graph.Scalar(0.f)), MP_CustomizedUVs0);
		const FPin Room = Graph.Custom(InteriorCode,
			{ { TEXT("Pos"), Graph.WorldPosition() }, { TEXT("Cam"), Graph.CameraPosition() }, { TEXT("N"), Graph.VertexNormal() },
				{ TEXT("Foot"), Graph.Mask(Graph.TexCoord(0), true, false) }, { TEXT("Stock"), Graph.ScalarParameter(TEXT("Stock"), 0.f) },
				{ TEXT("Sill"), Graph.ScalarParameter(TEXT("Sill"), 85.f) } },
			3);
		const FPin Reflecting = Graph.Lerp(Graph.Scalar(0.28f), Graph.Scalar(0.92f), Graph.Fresnel(3.f));
		Graph.Output(Graph.Mul(Graph.Mul(GlassReflection(Graph), Reflecting), Graph.ColorParameter(TEXT("Tint"), FLinearColor::White)), MP_BaseColor);
		Graph.Output(Graph.Mul(Graph.Mul(Room, Graph.OneMinus(Reflecting)), Graph.ScalarParameter(TEXT("InteriorLight"), 0.55f)), MP_EmissiveColor);
		Graph.Output(Graph.ScalarParameter(TEXT("Roughness"), 0.06f), MP_Roughness);
		Graph.Output(Graph.ScalarParameter(TEXT("Metallic"), 0.f), MP_Metallic);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * M_BD_Roof: a roof's courses and ridge tiles (IronveilMapProps), drawn along the mesh rather than projected. U runs
	 * along the mesh's X at its true length in the world (the instance's stretch taken out, TileSize to a repeat), so a
	 * tile keeps its width on a course of any length and lines up with a roof standing at any angle; V comes from the
	 * mesh (down one course, or round a ridge tile). Each course starts at its own place in the pattern, as tiles are
	 * laid breaking joint. Worked out per vertex (customized UVs), where the instance's transform is at hand. Times Tint,
	 * the vertex colours and the macro variation.
	 */
	UMaterial* MakeRoofMaterial(UTexture2D* DefaultPattern, UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Roof"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		Material->NumCustomizedUVs = 1;
		FGraph Graph(*Material);
		const FPin MeshUV = Graph.TexCoord(0);
		const FPin AlongX = Graph.LocalToWorldVector(Graph.Color(FLinearColor(1.f, 0.f, 0.f)));
		const FPin Stretch = Graph.Power(Graph.Dot(AlongX, AlongX), 0.5f);
		const FPin Length = Graph.Mul(Graph.Mul(Graph.Mask(MeshUV, true, false), Stretch), Graph.Scalar(100.f));
		const FPin Along = Graph.Add(Graph.Div(Length, Graph.ScalarParameter(TEXT("TileSize"), 200.f)), Graph.Mul(Graph.PerInstanceRandom(), Graph.Scalar(7.37f)));
		Graph.Output(Graph.Append(Along, Graph.Mask(MeshUV, false, true)), MP_CustomizedUVs0);
		// The tint paints where the pattern's alpha says (a tin sheet's paint, not its rust); every piece a shade apart.
		const FPin Pattern = Graph.TextureParameter(TEXT("Pattern"), DefaultPattern, Graph.TexCoord(0));
		const FPin Painted = Graph.Lerp(Pattern, Graph.Mul(Pattern, Graph.ColorParameter(TEXT("Tint"), FLinearColor::White)), FPin{ Pattern.Expression, 4 });
		const FPin Shading = Graph.Mul(Graph.Mask(Graph.VertexColor(), true, true, true), Graph.Lerp(Graph.Scalar(0.94f), Graph.Scalar(1.06f), Graph.PerInstanceRandom()));
		Graph.Output(Graph.Mul(Graph.Mul(Painted, Shading), Graph.MacroVariation(Macro, 0.1f)), MP_BaseColor);
		Graph.Output(Graph.ScalarParameter(TEXT("Roughness"), 0.8f), MP_Roughness);
		Graph.Output(Graph.ScalarParameter(TEXT("Metallic"), 0.f), MP_Metallic);
		return FinishMaterial(Material, Graph);
	}

	/** What M_BD_Terrain blends: photographs where the project has them, else the drawn textures (normals may be null). */
	struct FTerrainLayers
	{
		UTexture2D* Grass = nullptr;
		UTexture2D* GrassNormal = nullptr;
		UTexture2D* Moss = nullptr;
		UTexture2D* Dirt = nullptr;
		UTexture2D* DirtNormal = nullptr;
		UTexture2D* Rock = nullptr;
		UTexture2D* RockNormal = nullptr;
		UTexture2D* Sand = nullptr;
		UTexture2D* Mud = nullptr;
		UTexture2D* Field = nullptr;
		UTexture2D* Macro = nullptr;
		/** Fallen leaves, for a small map's wood floor (M_BD_TerrainDetail only). */
		UTexture2D* Litter = nullptr;
	};

	/**
	 * The photographed grass and earth, tinted to late-season country (2026-12-21, the owner's gameplay reference): a
	 * yellow-olive grass going dry (no lawn green), and a warm brown earth like leaf litter.
	 */
	const FLinearColor TerrainGrassTint(0.6f, 0.55f, 0.36f);
	// Lighter and less red (slice review 6, 2026-12-22: sunlit earth read about sRGB 125, 92, 72 against the reference's
	// 160-175, 120-140, 85-100, and ploughed ground mauve from the air).
	const FLinearColor TerrainDirtTint(0.92f, 0.7f, 0.46f);
	const FLinearColor TerrainRockTint(0.5f, 0.46f, 0.4f);
	/** On the dry hillside: the grass's green burnt toward straw, the earth and the rock bleached paler (multipliers). */
	const FLinearColor TerrainDryGrass(1.45f, 1.02f, 0.6f);
	const FLinearColor TerrainDryEarth(1.25f, 1.42f, 1.7f);
	/** The ripe grain's gold as a mass seen from afar (linear: the ears' and stalks' vertex colours, shaded). */
	const FLinearColor TerrainCropTint(0.2f, 0.14f, 0.037f);
	/**
	 * The photographed leaf litter darkened to a wood floor's brown, darker than the lawn beside it (round 10, 2026-12-22:
	 * untinted it lit to about sRGB 226, 179, 107, a pale orange carpet that read as sand from the air; at 0.5, 0.5, 0.72
	 * it was still pale and, with the extra blue, pink beside the olive grass; at 0.3, 0.3, 0.36 mauve in the shade, where
	 * the sky lights it blue: slice review 10; warmer at 0.32, 0.3, 0.29 it lit brighter than the lawn in sun).
	 */
	const FLinearColor TerrainLitterTint(0.27f, 0.255f, 0.245f);
	/** A small map's rank grass gone to straw, times its lawn (linear; slice review 11, 2026-12-22: toward sRGB 140, 115, 64). */
	const FLinearColor TerrainRankStraw(1.9f, 1.5f, 1.7f);
	/** A wood's earth under its litter: damp humus, darker and warmer than the yards' dust (times the earth). */
	const FLinearColor TerrainDuffTint(0.6f, 0.5f, 0.42f);
	/** The far woods' canopy seen from the hamlet: conifers in shade (linear), and autumn crowns in patches. */
	const FLinearColor TerrainCanopyTint(0.018f, 0.032f, 0.018f);
	const FLinearColor TerrainCanopyAutumn(0.16f, 0.055f, 0.012f);

	/**
	 * M_BD_Terrain, seen from above in 4 m tiles: grass (with patches of moss green over tens of metres against the
	 * repetition), overlaid by the fields' stubble (vertex alpha; the crop's gold far off), dirt (red), rock where the
	 * ground is steep, mud (blue) and sand (green); normal maps for the grass, the dirt and the rock. Eleven textures, so
	 * phones' sampler limit holds with the renderer's own shadow and sky textures.
	 *
	 * With NoDetail, M_BD_TerrainDetail instead: a small map's ground, which has no water, so no mud or sand, and in their
	 * place a ground texture over its playable square (TerrainGroundDetail, NoDetail until an instance sets it) that
	 * gives the dirt and the fields finer than the vertices' 3.125 m (a wall's foot, a footpath, wheel ruts), the earth
	 * breaking through the grass in patches rather than tinting it (slice review 4, 2026-12-22), and fallen leaves over the
	 * earth where the texture's blue says (a wood's floor). Eleven textures.
	 */
	UMaterial* MakeTerrainMaterial(const FTerrainLayers& Layers, UTexture2D* NoDetail = nullptr)
	{
		const bool bDetail = NoDetail != nullptr;
		UMaterial* Material = NewMaterial(bDetail ? TEXT("M_BD_TerrainDetail") : TEXT("M_BD_Terrain"));
		if (!Material)
		{
			return nullptr;
		}
		FGraph Graph(*Material);
		const FPin XY = Graph.Mask(Graph.WorldPosition(), true, true);
		const FPin UV = Graph.Div(XY, Graph.Scalar(400.f));
		const FPin Weights = Graph.VertexColor();
		FPin DirtWeight = { Weights.Expression, 1 };
		FPin FieldWeight = { Weights.Expression, 4 };
		// The detail terrain's wear before its threshold: light wear dries the grass rather than baring it.
		FPin Wear = DirtWeight;
		FPin LitterWeight = Graph.Scalar(0.f);
		// How much light reaches the ground, 1 in the open (the detail texture's alpha): darker round each trunk's foot.
		FPin Lit = Graph.Scalar(1.f);
		if (bDetail)
		{
			const FPin Origin = Graph.Append(Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginX, 0.f), Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginY, 0.f));
			const FPin DetailUV = Graph.Div(Graph.Sub(XY, Origin), Graph.ScalarParameter(IronveilMapArt::TerrainDetailSize, 1.f));
			const FPin Detail = Graph.TextureParameter(IronveilMapArt::TerrainGroundDetail, NoDetail, DetailUV);
			// The texture inside the square, faded into the vertex colours over its outer 1% (3 m on the slice).
			auto Edge = [&Graph](const FPin& Share) { return Graph.Saturate(Graph.Mul(Share, Graph.Scalar(100.f))); };
			const FPin U = Graph.Mask(DetailUV, true, false);
			const FPin V = Graph.Mask(DetailUV, false, true);
			const FPin Inside = Graph.Mul(Graph.Mul(Edge(U), Edge(Graph.OneMinus(U))), Graph.Mul(Edge(V), Edge(Graph.OneMinus(V))));
			DirtWeight = Graph.Lerp(DirtWeight, { Detail.Expression, 1 }, Inside);
			FieldWeight = Graph.Lerp(FieldWeight, { Detail.Expression, 2 }, Inside);
			LitterWeight = Graph.Mul({ Detail.Expression, 3 }, Inside);
			Lit = Graph.Lerp(Graph.Scalar(1.f), { Detail.Expression, 4 }, Inside);
			Wear = DirtWeight;
			// Earth through grass by a threshold broken by metre-sized noise: worn ground (0.85) is earth all over, half-worn
			// ground (0.5) earth in patches with grass between. The noise fades out below 0.4 and is gone by 0.12, so
			// untrodden lawn never breaks to earth (slice review 5, 2026-12-22: bare spots freckled every lawn).
			const FPin Breakup = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(400.f)), Graph.Scalar(0.23f))).Expression, 1 };
			// Ground worn past 0.75 (a rut, a yard) never breaks either (slice review 6, 2026-12-22: a rut vanished into grass
			// for 40% of its length where the noise ran low).
			const FPin Trodden = Graph.Saturate(Graph.Div(Graph.Sub(DirtWeight, Graph.Scalar(0.12f)), Graph.Scalar(0.28f)));
			const FPin Unbroken = Graph.Saturate(Graph.Mul(Graph.OneMinus(DirtWeight), Graph.Scalar(4.f)));
			// Nor does a wood's floor: its noise repeats every 4 m and laid grass on the litter in a grid of cobbles (vegetation
			// review 10, 2026-12-22). Its glades are in the baked wear instead.
			const FPin Breaks = Graph.Mul(Graph.Mul(Trodden, Unbroken), Graph.OneMinus(LitterWeight));
			DirtWeight = Graph.Saturate(Graph.Mul(Graph.Add(Graph.Sub(DirtWeight, Graph.Scalar(0.35f)),
				Graph.Mul(Graph.Mul(Graph.Sub(Breakup, Graph.Scalar(0.5f)), Graph.Scalar(1.6f)), Breaks)), Graph.Scalar(3.5f)));
		}
		// One macro sample gives both the moss patches and the slow light and dark variation.
		const FPin Patches = { Graph.Texture(Layers.Macro, Graph.Div(XY, Graph.Scalar(6400.f))).Expression, 1 };
		const FPin Variation = Graph.Add(Graph.Scalar(0.84f), Graph.Mul(Patches, Graph.Scalar(0.32f)));
		// The dry hillside (the user's reference photo_3): its grass burnt toward straw, greener in the hollows the macro
		// patches mark; its earth and rock bleached, and rock showing from a gentler slope.
		const FPin Dry = IronveilMapArt::DryHillsideWeight(Graph, Patches);

		FPin Grass = Graph.Texture(Layers.Grass, UV);
		// No moss on the dry hillside's sun-baked slope.
		const FPin MossPatch = Graph.Mul(Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(Patches, Graph.Scalar(0.4f)), Graph.Scalar(2.f))), Graph.Scalar(0.5f)),
			Graph.OneMinus(Graph.Mul(Dry, Graph.Scalar(0.85f))));
		Grass = Graph.Mul(Graph.Lerp(Grass, Graph.Texture(Layers.Moss, Graph.Div(XY, Graph.Scalar(330.f))), MossPatch), Graph.Color(TerrainGrassTint));
		Grass = Graph.Lerp(Grass, Graph.Mul(Grass, Graph.Color(TerrainDryGrass)), Graph.Mul(Dry, Graph.Sub(Graph.Scalar(1.f), Graph.Mul(Patches, Graph.Scalar(0.25f)))));
		// Late-season straw patches all over the open grass, tens of metres across, so the green breaks into green and
		// gold as in the reference rather than one even lawn: the macro read at two sizes that never line up, so the
		// patches never fall into a grid. (Bare earth is laid by use, in the vertex weights: IronveilMapGeography.)
		const FPin StrawA = { Graph.Texture(Layers.Macro, Graph.Div(XY, Graph.Scalar(2300.f))).Expression, 1 };
		const FPin StrawB = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(5900.f)), Graph.Scalar(0.37f))).Expression, 1 };
		// A third, finer read (about 8 m) breaks each patch up, so up close the lawn is never one even green (slice review 3,
		// 2026-12-22).
		const FPin StrawC = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(800.f)), Graph.Scalar(0.61f))).Expression, 1 };
		const FPin StrawPatches = Graph.Add(Graph.Add(Graph.Mul(StrawA, Graph.Scalar(0.4f)), Graph.Mul(StrawB, Graph.Scalar(0.35f))), Graph.Mul(StrawC, Graph.Scalar(0.25f)));
		// Soft-edged and only partly gold (review 2026-12-22: the sharper patches read as camouflage from the air).
		const FPin Straw = Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(StrawPatches, Graph.Scalar(0.34f)), Graph.Scalar(1.6f))), Graph.Scalar(0.8f));
		// A small map's lawn is half dry all over, drier where it is lightly worn (verges, wall feet, yards) and in the 8 m
		// patches: the khaki the island gets from its straw patches and blended wear (slice review 5, 2026-12-22: once the
		// wear was thresholded, the lawn fell back to the raw green).
		// Mottled by an 18 m and a 3 m read as well, a little lighter and darker in the 3 m one: the photographed lawn is
		// one even green where the drawn one it replaced was blotched (slice review 7, 2026-12-22).
		const FPin MottleA = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(1800.f)), Graph.Scalar(0.53f))).Expression, 1 };
		const FPin MottleB = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(300.f)), Graph.Scalar(0.19f))).Expression, 1 };
		const FPin Mottle = Graph.Add(Graph.Mul(Graph.Sub(MottleA, Graph.Scalar(0.5f)), Graph.Scalar(0.9f)), Graph.Mul(Graph.Sub(MottleB, Graph.Scalar(0.5f)), Graph.Scalar(0.45f)));
		const FPin Dryness = bDetail
			? Graph.Max(Straw, Graph.Saturate(Graph.Add(Graph.Add(Graph.Add(Graph.Scalar(0.4f), Graph.Mul(Wear, Graph.Scalar(1.2f))), Graph.Mul(Graph.Sub(StrawC, Graph.Scalar(0.5f)), Graph.Scalar(0.6f))),
				Mottle)))
			: Straw;
		// A small map's own data in the second UV channel (FFlatGround::Data): how rough its grass grows (0 a mown yard,
		// 0.35 the common sward, 1 a dry, rank patch) and the far woods' canopy under their cards.
		FPin Rough = Graph.Scalar(0.35f);
		FPin Forest = Graph.Scalar(0.f);
		if (bDetail)
		{
			const FPin Data = Graph.TexCoord(1);
			Rough = Graph.Mask(Data, true, false);
			Forest = Graph.Mask(Data, false, true);
		}
		// Mown yards stay green (slice review 11, 2026-12-22: every lawn one olive-yellow, yards and verges alike).
		const FPin Mown = Graph.Saturate(Graph.Div(Graph.Sub(Graph.Scalar(0.25f), Rough), Graph.Scalar(0.25f)));
		Grass = Graph.Lerp(Grass, Graph.Mul(Grass, Graph.Color(TerrainDryGrass)), bDetail ? Graph.Mul(Dryness, Graph.OneMinus(Graph.Mul(Mown, Graph.Scalar(0.6f)))) : Dryness);
		if (bDetail)
		{
			Grass = Graph.Mul(Grass, Graph.Add(Graph.Scalar(0.9f), Graph.Mul(MottleB, Graph.Scalar(0.2f))));
			// The rank patches gone to straw, toward sRGB 140, 115, 64 (slice review 11: no dry grass anywhere). Their edge
			// cut sharply against the 8 m, 3 m and 1.5 m reads, so it frays rather than following the vertices' soft blend
			// (round 12, 2026-12-22: from the air they read as smooth camouflage blobs, soft rectangles on the grid).
			const FPin Fray = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(600.f)), Graph.Scalar(0.47f))).Expression, 1 };
			FPin Edge = Graph.Sub(Rough, Graph.Scalar(0.6f));
			Edge = Graph.Add(Edge, Graph.Mul(Graph.Sub(StrawC, Graph.Scalar(0.5f)), Graph.Scalar(0.4f)));
			Edge = Graph.Add(Edge, Graph.Mul(Graph.Sub(MottleB, Graph.Scalar(0.5f)), Graph.Scalar(0.25f)));
			Edge = Graph.Add(Edge, Graph.Mul(Graph.Sub(Fray, Graph.Scalar(0.5f)), Graph.Scalar(0.2f)));
			const FPin Rank = Graph.Saturate(Graph.Mul(Edge, Graph.Scalar(4.f)));
			// Not one even wash inside either: a little grass left green in the 3 m read.
			const FPin Inside = Graph.Add(Graph.Scalar(0.7f), Graph.Mul(MottleB, Graph.Scalar(0.3f)));
			Grass = Graph.Lerp(Grass, Graph.Mul(Grass, Graph.Color(TerrainRankStraw)), Graph.Mul(Graph.Mul(Rank, Inside), Graph.Scalar(0.85f)));
		}
		// Rock from about 28 degrees, all rock by about 41: the hills' faces and the ridge's sea cliffs; broken by grass and
		// earth in patches a few metres across (the same macro texture read finer), so a face is crags and ledges rather
		// than one sheet of stone.
		const FPin RockPatches = { Graph.Texture(Layers.Macro, Graph.Div(XY, Graph.Scalar(1100.f))).Expression, 1 };
		const FPin RockShare = Graph.Add(Graph.Scalar(0.25f), Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(RockPatches, Graph.Scalar(0.32f)), Graph.Scalar(3.f))), Graph.Scalar(0.75f)));
		const FPin RockFrom = Graph.Add(Graph.Scalar(0.88f), Graph.Mul(Dry, Graph.Scalar(0.08f)));
		const FPin Steep = Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(RockFrom, Graph.Mask(Graph.VertexNormal(), false, false, true)), Graph.Scalar(8.f))), RockShare);
		const FPin Bleach = Graph.Lerp(Graph.Color(FLinearColor::White), Graph.Color(TerrainDryEarth), Dry);

		// The fields: their stubble near by; past about 33 m, where the grain on them starts shrinking away (gone at 55 m),
		// the ground turns the crop's gold, so from a rise or the air the standing crop still shows. The harvested plot keeps
		// its stubble at every distance, so it stands out from the crop as it does close up.
		FPin Field = Graph.Texture(Layers.Field, UV);
		{
			constexpr float NearSquared = 3300.f * 3300.f;
			constexpr float FarSquared = 5500.f * 5500.f;
			const FPin FromCamera = Graph.CameraRelativePosition();
			const FPin Far = Graph.Saturate(Graph.Div(Graph.Sub(Graph.Dot(FromCamera, FromCamera), Graph.Scalar(NearSquared)), Graph.Scalar(FarSquared - NearSquared)));
			const FBox2D Cut = FIronveilMapGeography::GetHarvestedPlot().ExpandBy(0.3);
			const FVector2D CornerA = FIronveilMapGeography::ToWorld2D(Cut.Min);
			const FVector2D CornerB = FIronveilMapGeography::ToWorld2D(Cut.Max);
			const FPin WorldX = Graph.Mask(Graph.WorldPosition(), true, false);
			const FPin WorldY = Graph.Mask(Graph.WorldPosition(), false, true);
			auto Between = [&](const FPin& Value, double A, double B)
			{
				return Graph.Mul(Graph.Step(Graph.Scalar(static_cast<float>(FMath::Min(A, B))), Value), Graph.Step(Value, Graph.Scalar(static_cast<float>(FMath::Max(A, B)))));
			};
			const FPin InCut = Graph.Mul(Between(WorldX, CornerA.X, CornerB.X), Between(WorldY, CornerA.Y, CornerB.Y));
			const FPin Crop = Graph.Mul(Graph.Mul(Far, Graph.OneMinus(InCut)), Graph.Scalar(0.85f));
			Field = Graph.Lerp(Field, Graph.Color(TerrainCropTint), Crop);
		}
		FPin Earth = Graph.Mul(Graph.Mul(Graph.Texture(Layers.Dirt, UV), Graph.Color(TerrainDirtTint)), Bleach);
		FPin LitterMask = Graph.Scalar(0.f);
		FPin Fallen = Graph.Scalar(0.f);
		FPin FallenLook = Graph.Color(FLinearColor::Black);
		if (bDetail && Layers.Litter)
		{
			// A wood's floor: fallen leaves over its earth (slice review 9, 2026-12-22: the floor read as bare brown earth),
			// darker and lighter in 3 m patches and in damp ones about a metre across, so it is never one even carpet. The
			// photo repeats every 2.2 m, out of step with the 3 m and 4 m layers (a little large, so a leaf reads from 2-8 m:
			// slice review 10), and past 15-30 m a second read 5.3 m across and turned 40 degrees takes over, so from the
			// air its tiles never line up into cobbles (vegetation review 10, 2026-12-22).
			const FPin Near = Graph.Texture(Layers.Litter, Graph.Div(XY, Graph.Scalar(220.f)));
			const FPin Turned = Graph.Custom(TEXT("return float2(XY.x * 0.766 - XY.y * 0.643, XY.x * 0.643 + XY.y * 0.766) / 530.0;"),
				{ { TEXT("XY"), XY } }, 2);
			const FPin Away = Graph.Saturate(Graph.Div(Graph.Sub(Graph.Distance(Graph.WorldPosition(), Graph.CameraPosition()), Graph.Scalar(1500.f)), Graph.Scalar(1500.f)));
			const FPin Leaves = Graph.Lerp(Near, Graph.Texture(Layers.Litter, Turned), Away);
			// Thin litter shows whole leaves on the earth, its brightest first, rather than a wash of both (a leaf's
			// luminance here is about 0.1 in the gaps to 0.45).
			const FPin Luminance = Graph.Dot(Leaves, Graph.Color(FLinearColor(0.3f, 0.59f, 0.11f)));
			// Earth showing through in patches half a metre to two across, about a fifth of the floor (slice review 11,
			// 2026-12-22: an unbroken carpet of leaves).
			const FPin Gaps = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(600.f)), Graph.Scalar(0.71f))).Expression, 1 };
			const FPin Thinned = Graph.Sub(LitterWeight, Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(Gaps, Graph.Scalar(0.56f)), Graph.Scalar(5.f))), Graph.Scalar(0.8f)));
			LitterMask = Graph.Saturate(Graph.Mul(Graph.Add(Thinned, Graph.Sub(Graph.Mul(Luminance, Graph.Scalar(2.f)), Graph.Scalar(1.f))), Graph.Scalar(5.f)));
			// Under the trees the earth is dark, damp humus rather than the yards' dust (slice review 11: a pale, grey-flecked
			// patch on the floor).
			Earth = Graph.Lerp(Earth, Graph.Mul(Earth, Graph.Color(TerrainDuffTint)), Graph.Saturate(Graph.Mul(LitterWeight, Graph.Scalar(2.f))));
			const FPin Damp = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(130.f)), Graph.Scalar(0.43f))).Expression, 1 };
			const FPin Shade = Graph.Mul(Graph.Add(Graph.Scalar(0.6f), Graph.Mul(MottleB, Graph.Scalar(0.8f))), Graph.Add(Graph.Scalar(0.7f), Graph.Mul(Damp, Graph.Scalar(0.6f))));
			FallenLook = Graph.Mul(Graph.Mul(Leaves, Graph.Color(TerrainLitterTint)), Shade);
			Earth = Graph.Lerp(Earth, FallenLook, LitterMask);
			// Where the litter thins out past a wood's edge its brightest leaves lie scattered on the grass, so lawn and
			// floor meet over a few metres rather than along a painted line (slice review 10).
			Fallen = Graph.Saturate(Graph.Mul(Graph.Add(LitterWeight, Graph.Sub(Graph.Mul(Luminance, Graph.Scalar(2.f)), Graph.Scalar(1.25f))), Graph.Scalar(5.f)));
		}
		FPin Ground = Grass;
		Ground = Graph.Lerp(Ground, Field, FieldWeight);
		Ground = Graph.Lerp(Ground, Earth, DirtWeight);
		Ground = Graph.Lerp(Ground, FallenLook, Graph.Mul(Fallen, Graph.OneMinus(Graph.Max(DirtWeight, FieldWeight))));
		// A trunk's foot in its own shade and damp (slice review 10, 2026-12-22: trunks stood on an even floor).
		Ground = Graph.Mul(Ground, Lit);
		{
			// Rock faces are seen from the side, so the rock is laid on them from the side: along world X on faces
			// turned toward X, along Y on the others, blended where they meet.
			const FPin World = Graph.WorldPosition();
			const FPin Normal = Graph.VertexNormal();
			const FPin FacesX = Graph.Saturate(Graph.Add(Graph.Mul(Graph.Sub(Graph.Abs(Graph.Mask(Normal, true, false)), Graph.Abs(Graph.Mask(Normal, false, true))), Graph.Scalar(4.f)),
				Graph.Scalar(0.5f)));
			const FPin AlongX = Graph.Texture(Layers.Rock, Graph.Div(Graph.Mask(World, false, true, true), Graph.Scalar(300.f)));
			const FPin AlongY = Graph.Texture(Layers.Rock, Graph.Div(Graph.Mask(World, true, false, true), Graph.Scalar(300.f)));
			const FPin Rock = Graph.Mul(Graph.Mul(Graph.Lerp(AlongY, AlongX, FacesX), Graph.Color(TerrainRockTint)), Bleach);
			Ground = Graph.Lerp(Ground, Rock, Steep);
		}
		if (bDetail)
		{
			// The far woods' floor and the canopy between their painted trees: dark conifer green, mottled, with autumn
			// crowns in patches (slice review 11, 2026-12-22: the hills past the wood an empty olive plain).
			const FPin Fine = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(1300.f)), Graph.Scalar(0.29f))).Expression, 1 };
			const FPin Autumn = { Graph.Texture(Layers.Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(9000.f)), Graph.Scalar(0.83f))).Expression, 1 };
			FPin Canopy = Graph.Mul(Graph.Color(TerrainCanopyTint), Graph.Add(Graph.Scalar(0.75f), Graph.Mul(Fine, Graph.Scalar(0.5f))));
			Canopy = Graph.Lerp(Canopy, Graph.Color(TerrainCanopyAutumn), Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(Autumn, Graph.Scalar(0.58f)), Graph.Scalar(6.f))), Fine));
			Ground = Graph.Lerp(Ground, Canopy, Forest);
		}
		if (!bDetail)
		{
			Ground = Graph.Lerp(Ground, Graph.Texture(Layers.Mud, UV), { Weights.Expression, 3 });
			Ground = Graph.Lerp(Ground, Graph.Texture(Layers.Sand, UV), { Weights.Expression, 2 });
		}
		// Wet ground along the waterline: darker and with a soft sheen from the water's edge to about 20 cm over it (a
		// metre or two up a beach), all wet below it, so land and water meet through a wet band rather than a line.
		const FPin OverWater = Graph.Sub(Graph.Mask(Graph.WorldPosition(), false, false, true), Graph.ScalarParameter(IronveilMapArt::TerrainWaterLevel, 0.f));
		const FPin Wet = Graph.OneMinus(Graph.Saturate(Graph.Div(OverWater, Graph.Scalar(20.f))));
		// Darker still as it goes under, so the sand seen through the shallows sinks into the water's colour.
		const FPin Under = Graph.Saturate(Graph.Div(OverWater, Graph.Scalar(-40.f)));
		Ground = Graph.Mul(Ground, Graph.Mul(Graph.Lerp(Graph.Scalar(1.f), Graph.Scalar(0.7f), Wet), Graph.Lerp(Graph.Scalar(1.f), Graph.Scalar(0.6f), Under)));
		Graph.Output(Graph.Mul(Ground, Variation), MP_BaseColor);

		if (Layers.GrassNormal && Layers.DirtNormal && Layers.RockNormal)
		{
			FPin Normal = Graph.Texture(Layers.GrassNormal, UV, true);
			Normal = Graph.Lerp(Normal, Graph.Texture(Layers.DirtNormal, UV, true), DirtWeight);
			// Leaves lie flatter than the earth's clods, which showed through them (vegetation review 10).
			Normal = Graph.Lerp(Normal, Graph.Color(FLinearColor(0.f, 0.f, 1.f)), Graph.Mul(Graph.Mul(LitterMask, DirtWeight), Graph.Scalar(0.5f)));
			Normal = Graph.Lerp(Normal, Graph.Texture(Layers.RockNormal, Graph.Div(XY, Graph.Scalar(300.f)), true), Steep);
			// Softened: the shapes come from the land itself, the maps only add grain.
			Graph.Output(Graph.Lerp(Normal, Graph.Color(FLinearColor(0.f, 0.f, 1.f)), Graph.Scalar(0.35f)), MP_Normal);
		}
		Graph.Output(Graph.Lerp(Graph.Lerp(Graph.Scalar(0.94f), Graph.Scalar(0.55f), { Weights.Expression, 3 }), Graph.Scalar(0.45f), Wet), MP_Roughness);
		Graph.Output(Graph.Scalar(0.3f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * M_BD_CloudDome: the drawn clouds on the dome, lit by the sun and the sky like any surface (so they follow the scene's
	 * exposure on PC and phones alike), drifting slowly with the wind; a second, much larger read of the same texture
	 * thins and thickens them over kilometres, so the tile never shows repeating; faded out toward the horizon by the
	 * dome's vertex alpha.
	 */
	UMaterial* MakeCloudMaterial(UTexture2D* Clouds)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_CloudDome"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		FGraph Graph(*Material);
		const FPin XY = Graph.Mask(Graph.WorldPosition(), true, true);
		const FPin Near = Graph.Texture(Clouds, Graph.Panner(Graph.Div(XY, Graph.Scalar(600000.f)), 0.0004f, 0.00013f));
		const FPin Far = Graph.Texture(Clouds, Graph.Panner(Graph.Div(XY, Graph.Scalar(1700000.f)), 0.00016f, -0.00006f));
		const FPin Spread = Graph.Saturate(Graph.Add(Graph.Mul({ Far.Expression, 4 }, Graph.Scalar(1.6f)), Graph.Scalar(0.25f)));
		Graph.Output(Near, MP_BaseColor);
		Graph.Output(Graph.Mul(Graph.Mul({ Near.Expression, 4 }, Spread), { Graph.VertexColor().Expression, 4 }), MP_Opacity);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * M_BD_ChainLink: the wire pattern along the mesh's UVs, see-through between the wires and two-sided, so a run of
	 * chain-link stops players but not eyes or shots. Blended, not cut out (gate 1, 2026-12-23): cut out, wire thinner
	 * than a pixel broke into black and white specks from 10 m on. Blended, the texture's smaller levels average it into
	 * the thin grey veil a far mesh fence is, a sixth of what lies behind it. It darkens as the wires stop being seen one by
	 * one, for as bright zinc it hung there as a milky pane (gate 2, 2026-12-24), and by 60 m only posts and rails are left.
	 */
	UMaterial* MakeChainLinkMaterial(UTexture2D* Pattern)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_ChainLink"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		Material->TwoSided = true;
		FGraph Graph(*Material);
		const FPin Wire = Graph.Texture(Pattern, Graph.TexCoord(0));
		const FPin Away = Graph.Distance(Graph.CameraPosition(), Graph.WorldPosition());
		const FPin Far = Graph.Saturate(Graph.Mul(Graph.Sub(Away, Graph.Scalar(350.f)), Graph.Scalar(1.f / 900.f)));
		// Weathered zinc close by; as a veil darker than the grass and the road behind it, whatever the light.
		Graph.Output(Graph.Mul(Wire, Graph.Lerp(Graph.Color(FLinearColor(0.24f, 0.245f, 0.25f)), Graph.Color(FLinearColor(0.055f, 0.058f, 0.06f)), Far)), MP_BaseColor);
		const FPin Left = Graph.Saturate(Graph.Mul(Graph.Sub(Graph.Scalar(6000.f), Away), Graph.Scalar(1.f / 4000.f)));
		Graph.Output(Graph.Saturate(Graph.Mul({ Wire.Expression, 4 }, Graph.Mul(Left, Graph.Lerp(Graph.Scalar(1.f), Graph.Scalar(1.4f), Far)))), MP_Opacity);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.6f), Graph.Scalar(0.95f), Far), MP_Roughness);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.3f), Graph.Scalar(0.f), Far), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * M_BD_Skyline: the far steelwork's picture (SkylinePixel), blended like the chain-link: bars thinner than a pixel stay
	 * a steady grey instead of crawling as real ones that far off would, though a little stronger than their true cover.
	 */
	UMaterial* MakeSkylineMaterial(UTexture2D* Steelwork)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Skyline"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		Material->TwoSided = true;
		FGraph Graph(*Material);
		const FPin Sample = Graph.Texture(Steelwork, Graph.TexCoord(0));
		Graph.Output(Sample, MP_BaseColor);
		Graph.Output(Graph.Saturate(Graph.Mul({ Sample.Expression, 4 }, Graph.Scalar(1.4f))), MP_Opacity);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * SM_BD_CloudDome: a shallow dome 60 km across, 2.6 km over the map's middle and down to the sea's height at its rim,
	 * seen from below (its faces turned down, its normals up toward the sun, so the sun lights the clouds), its vertex alpha
	 * fading them out from about a third of the way out, so low in the sky (where they would crowd into a fine pattern)
	 * they sink into the haze toward the horizon instead of ending at an edge.
	 */
	UStaticMesh* BuildCloudDome(UMaterialInterface* Material)
	{
		constexpr float Radius = 3000000.f;
		constexpr float Height = 260000.f;
		constexpr int32 Rings = 24;
		constexpr int32 Sides = 48;
		FIronveilMeshBuilder Mesh;
		TArray<int32> Grid;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float Share = static_cast<float>(Ring) / Rings;
			const float Z = Height * (1.f - Share * Share);
			const float Alpha = 1.f - FMath::SmoothStep(0.3f, 0.85f, Share);
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const float Angle = 2.f * PI * Side / Sides;
				Grid.Add(Mesh.AddVertex(FVector3f(Radius * Share * FMath::Cos(Angle), Radius * Share * FMath::Sin(Angle), Z), FVector3f::UpVector, FLinearColor(1.f, 1.f, 1.f, Alpha)));
			}
		}
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 Next = (Side + 1) % Sides;
				Mesh.AddQuad(0, Grid[Ring * Sides + Side], Grid[Ring * Sides + Next], Grid[(Ring + 1) * Sides + Next], Grid[(Ring + 1) * Sides + Side], -FVector3f::UpVector);
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / TEXT("SM_BD_CloudDome"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	/**
	 * M_BD_CloudBand: the horizon's side-on cumulus (CloudBandPixel) along the band's UVs, lit like the dome's clouds
	 * (the band's normals point up, so the sun and the sky light every quarter of it alike).
	 */
	UMaterial* MakeCloudBandMaterial(UTexture2D* Clouds)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_CloudBand"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		FGraph Graph(*Material);
		const FPin Sample = Graph.Texture(Clouds, Graph.TexCoord(0));
		Graph.Output(Sample, MP_BaseColor);
		Graph.Output({ Sample.Expression, 4 }, MP_Opacity);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * SM_BD_CloudBand: a ring of sky CloudBandRadius out, from CloudBandBottom to CloudBandTop over the sea, its faces
	 * turned in; each quarter shows one strip of CloudBandPixel, the two strips taking turns, so the same clouds come
	 * round only every half turn.
	 */
	UStaticMesh* BuildCloudBand(UMaterialInterface* Material)
	{
		constexpr int32 Quarters = 4;
		constexpr int32 PerQuarter = 16;
		FIronveilMeshBuilder Mesh;
		for (int32 Quarter = 0; Quarter < Quarters; ++Quarter)
		{
			const float Top = 0.5f * (Quarter % 2);
			for (int32 Step = 0; Step < PerQuarter; ++Step)
			{
				const float Angle0 = 2.f * PI * (Quarter * PerQuarter + Step) / (Quarters * PerQuarter);
				const float Angle1 = 2.f * PI * (Quarter * PerQuarter + Step + 1) / (Quarters * PerQuarter);
				const FVector3f Out0(FMath::Cos(Angle0), FMath::Sin(Angle0), 0.f);
				const FVector3f Out1(FMath::Cos(Angle1), FMath::Sin(Angle1), 0.f);
				const float U0 = static_cast<float>(Step) / PerQuarter;
				const float U1 = static_cast<float>(Step + 1) / PerQuarter;
				const FVector3f Up = FVector3f::UpVector;
				const int32 A = Mesh.AddVertex(Out0 * CloudBandRadius + Up * CloudBandBottom, Up, FLinearColor::White, FVector2f(U0, Top + 0.5f));
				const int32 B = Mesh.AddVertex(Out1 * CloudBandRadius + Up * CloudBandBottom, Up, FLinearColor::White, FVector2f(U1, Top + 0.5f));
				const int32 C = Mesh.AddVertex(Out1 * CloudBandRadius + Up * CloudBandTop, Up, FLinearColor::White, FVector2f(U1, Top));
				const int32 D = Mesh.AddVertex(Out0 * CloudBandRadius + Up * CloudBandTop, Up, FLinearColor::White, FVector2f(U0, Top));
				Mesh.AddQuad(0, A, B, C, D, -(Out0 + Out1));
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / TEXT("SM_BD_CloudBand"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	/**
	 * The photographed clouds (Tools/BuildSkyClouds.py: a CC0 pure-sky panorama's cumulus taken off its blue, the sun and
	 * its glare left out): where they are on this machine, and the share of the way across the image (from its left
	 * edge, turning right) at which the photograph's sun stood, 43 degrees up.
	 */
	const TCHAR* SkyCloudsFile = TEXT("Local/Sources/CC0/PolyHaven/sunflowers_puresky/sky_clouds_8k.png");
	constexpr float SkyCloudsSunU = 217.2f / 360.f;

	/**
	 * How brightly the photographed clouds shine: their sunlit tops (white in the image) come out at about sRGB 240 under
	 * Brackenford's grade, their undersides between 150 and 200.
	 */
	constexpr float SkyCloudsLight = 1.95f;
	/** As wide as the photograph: at half of it the clouds' edges were soft beside the trees in front of them. */
	constexpr int32 SkyCloudsWidth = 8192;

	/**
	 * M_BD_SkyClouds: the photographed clouds over the game's own blue sky and sun, shining with the light the photograph
	 * caught (the sun never moves here, and it is cheaper on a phone than lighting them); still, so the clear sky round the
	 * photograph's sun stays round the game's. No fog on them: 40 km of it turned every cloud blue-grey (gate 1,
	 * 2026-12-23). They sink into the horizon's haze by the dome's vertex alpha instead.
	 */
	UMaterial* MakeSkyCloudMaterial(UTexture2D* Clouds)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_SkyClouds"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->bUseTranslucencyVertexFog = false;
		FGraph Graph(*Material);
		const FPin Sample = Graph.Texture(Clouds, Graph.TexCoord(0));
		Graph.Output(Graph.Mul(Sample, Graph.Scalar(SkyCloudsLight)), MP_EmissiveColor);
		Graph.Output(Graph.Mul({ Sample.Expression, 4 }, { Graph.VertexColor().Expression, 4 }), MP_Opacity);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * SM_BD_SkyDome: a hemisphere 40 km out round the map's middle, its faces turned in, carrying the photographed clouds
	 * from the horizon to the zenith (V down from the zenith, U round with the yaw), turned so the photograph's sun stands
	 * at the map's sun's bearing (SunRotation). Rings close together low down, where the clouds crowd, and the vertex
	 * alpha sinking them into the haze and the far hills over the lowest 14 degrees.
	 */
	UStaticMesh* BuildSkyDome(UMaterialInterface* Material)
	{
		constexpr float Radius = 4000000.f;
		constexpr int32 Sides = 96;
		const float Elevations[] = { 0.f, 1.f, 2.f, 3.f, 5.f, 7.f, 10.f, 14.f, 19.f, 25.f, 32.f, 40.f, 50.f, 60.f, 70.f, 80.f, 90.f };
		constexpr int32 Rings = UE_ARRAY_COUNT(Elevations);
		// The light points away from the sun: the sun stands at the light's yaw turned half round.
		const float SunYaw = IronveilMapArt::SunRotation.Yaw + 180.f;
		FIronveilMeshBuilder Mesh;
		TArray<int32> Grid;
		TArray<FVector3f> Directions;
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			const float Elevation = FMath::DegreesToRadians(Elevations[Ring]);
			const float Alpha = FMath::SmoothStep(0.f, 3.f, Elevations[Ring]) * FMath::Lerp(0.45f, 1.f, FMath::SmoothStep(2.f, 14.f, Elevations[Ring]));
			// One more column than sides: the seam's two columns share a place but not a U.
			for (int32 Side = 0; Side <= Sides; ++Side)
			{
				const float Yaw = 360.f * Side / Sides;
				const float YawRadians = FMath::DegreesToRadians(Yaw);
				const FVector3f Direction(FMath::Cos(Elevation) * FMath::Cos(YawRadians), FMath::Cos(Elevation) * FMath::Sin(YawRadians), FMath::Sin(Elevation));
				const FVector2f UV(SkyCloudsSunU + (Yaw - SunYaw) / 360.f, (90.f - Elevations[Ring]) / 90.f);
				Grid.Add(Mesh.AddVertex(Direction * Radius, FVector3f::UpVector, FLinearColor(1.f, 1.f, 1.f, Alpha), UV));
				Directions.Add(Direction);
			}
		}
		constexpr int32 Row = Sides + 1;
		for (int32 Ring = 0; Ring + 1 < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 A = Ring * Row + Side;
				const int32 B = A + 1;
				const int32 C = B + Row;
				const int32 D = A + Row;
				const FVector3f Inward = -(Directions[A] + Directions[B] + Directions[C] + Directions[D]);
				if (Ring + 2 == Rings)
				{
					// The top ring meets at the zenith: one triangle per side.
					Mesh.AddTriangle(0, Grid[A], Grid[B], Grid[C], Inward);
				}
				else
				{
					Mesh.AddQuad(0, Grid[A], Grid[B], Grid[C], Grid[D], Inward);
				}
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / TEXT("SM_BD_SkyDome"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	/** M_BD_FarHills: the far shore's hills in their vertex colours, fully rough; the atmosphere's haze does the rest. */
	UMaterial* MakeFarHillsMaterial()
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_FarHills"));
		if (!Material)
		{
			return nullptr;
		}
		FGraph Graph(*Material);
		Graph.Output(Graph.Mask(Graph.VertexColor(), true, true, true), MP_BaseColor);
		Graph.Output(Graph.Scalar(1.f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.2f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * SM_BD_FarHills: the far shore round the sea, two ranges one behind the other: rolling wooded hills about 5 km from
	 * the map's middle, 40 to 290 m high, and hills rising to mountains about 9 km out, 60 to 660 m, their feet under the sea (which
	 * reaches past them), so the open sea ends in hazy hills on every side. Darker and greener low down, greyer on the
	 * tops, in patches of wood and open ground, dark as wooded land is, so the haze over them reads blue-grey rather than
	 * white. No collision and no shadow (PlaceSky).
	 */
	UStaticMesh* BuildFarHills(UMaterialInterface* Material)
	{
		struct FRange
		{
			float Ridge;
			float Wander;
			float Low;
			float High;
			float Front;
			float Back;
			int32 Seed;
			FLinearColor Wood;
			FLinearColor Open;
			FLinearColor Tops;
		};
		const FRange Ranges[] = {
			{ 500000.f, 50000.f, 4000.f, 26000.f, 80000.f, 120000.f, 3,
				FLinearColor(0.035f, 0.05f, 0.028f), FLinearColor(0.085f, 0.08f, 0.05f), FLinearColor(0.075f, 0.075f, 0.062f) },
			{ 880000.f, 60000.f, 6000.f, 60000.f, 150000.f, 200000.f, 7,
				FLinearColor(0.045f, 0.058f, 0.042f), FLinearColor(0.08f, 0.078f, 0.058f), FLinearColor(0.1f, 0.1f, 0.09f) },
		};
		constexpr int32 Steps = 720;
		// Across a range from its foot on the sea side, over the ridge, down its back: where (share of Front or Back)
		// and how high (share of the ridge's height; the foot under the sea).
		static constexpr float Across[] = { -1.f, -0.62f, -0.3f, 0.f, 0.45f, 1.f };
		static constexpr float Lift[] = { -0.1f, 0.2f, 0.62f, 1.f, 0.6f, 0.2f };
		static_assert(UE_ARRAY_COUNT(Across) == UE_ARRAY_COUNT(Lift));
		constexpr int32 Rows = static_cast<int32>(UE_ARRAY_COUNT(Across));
		FIronveilMeshBuilder Mesh;
		for (const FRange& Range : Ranges)
		{
			TArray<FVector3f> Points;
			Points.SetNum(Steps * Rows);
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const float Angle = 2.f * PI * Step / Steps;
				// Peaks rising out of lower ground, the ridge line broken finely, and spurs and gullies down the slopes, so
				// the sun picks out their shape through the haze.
				const float Height = (Range.Low + (Range.High - Range.Low) * FMath::Pow(FarRidge(Angle, Range.Seed), 1.9f)) * (0.88f + 0.24f * FarSpurs(Angle, Range.Seed + 3));
				const float Ridge = Range.Ridge + Range.Wander * (2.f * FarRidge(Angle, Range.Seed + 1) - 1.f);
				const float Spur = 2.f * FarSpurs(Angle, Range.Seed + 4) - 1.f;
				for (int32 Row = 0; Row < Rows; ++Row)
				{
					const float Radius = Ridge + Across[Row] * (Across[Row] < 0.f ? Range.Front : Range.Back);
					const float Ribbed = Row == 1 || Row == 2 ? 1.f + 0.35f * Spur : 1.f;
					const float Z = Row == 0 ? -3000.f : Lift[Row] * Height * Ribbed;
					Points[Step * Rows + Row] = FVector3f(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Z);
				}
			}
			auto At = [&](int32 Step, int32 Row) { return Points[((Step + Steps) % Steps) * Rows + FMath::Clamp(Row, 0, Rows - 1)]; };
			TArray<int32> Grid;
			Grid.SetNum(Steps * Rows);
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const float Angle = 2.f * PI * Step / Steps;
				const float Wooded = FMath::SmoothStep(0.4f, 0.6f, FarRidge(Angle * 3.f, Range.Seed + 2));
				for (int32 Row = 0; Row < Rows; ++Row)
				{
					FVector3f Normal = FVector3f::CrossProduct(At(Step + 1, Row) - At(Step - 1, Row), At(Step, Row + 1) - At(Step, Row - 1)).GetSafeNormal();
					if (Normal.Z < 0.f)
					{
						Normal = -Normal;
					}
					const FLinearColor Slope = Mix(Range.Open, Range.Wood, Wooded);
					const FLinearColor Color = Mix(Slope, Range.Tops, FMath::SmoothStep(0.5f, 1.f, Lift[Row]));
					Grid[Step * Rows + Row] = Mesh.AddVertex(At(Step, Row), Normal, Color);
				}
			}
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const int32 Next = (Step + 1) % Steps;
				for (int32 Row = 0; Row + 1 < Rows; ++Row)
				{
					const FVector3f Facing = FVector3f::CrossProduct(At(Next, Row) - At(Step, Row), At(Step, Row + 1) - At(Step, Row));
					const FVector3f Upward = Facing.Z < 0.f ? -Facing : Facing;
					Mesh.AddQuad(0, Grid[Step * Rows + Row], Grid[Next * Rows + Row], Grid[Next * Rows + Row + 1], Grid[Step * Rows + Row + 1], Upward);
				}
			}
		}
		return IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / TEXT("SM_BD_FarHills"), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
	}

	// The asphalt's repeat, on the roads and the asphalt look alike: the CC0 photograph's chippings at their real size.
	constexpr float AsphaltTile = 200.f;

	/**
	 * M_BD_RoadPaved (the highway) and M_BD_RoadLocal: asphalt by world position, tinted (the local roads' older and
	 * greyer); the markings, worn wheel tracks and edges by the road's UVs. The edge and the shoulder beyond it are pale
	 * dusty grey, as on the user's reference road (2026-12-14), not orange earth: the grass verge starts right after.
	 */
	/**
	 * Mending: how much more (or, below 0, less) of the road's repairs show than its stretch of the world alone gives: a
	 * local road is older and mended more than the main road.
	 */
	UMaterial* MakePavedRoadMaterial(const TCHAR* Name, UTexture2D* Asphalt, UTexture2D* AsphaltBumps, UTexture2D* Lines, UTexture2D* Repairs, UTexture2D* Macro,
		const FLinearColor& Tint, float Mending)
	{
		UMaterial* Material = NewMaterial(Name);
		if (!Material)
		{
			return nullptr;
		}
		// The aggregate's relief in the world (2026-12-21 look-and-feel audit 1): the asphalt lies by world X and Y.
		Material->bTangentSpaceNormal = false;
		FGraph Graph(*Material);
		const FPin XY = Graph.Mask(Graph.WorldPosition(), true, true);
		const FPin UV = Graph.Div(XY, Graph.Scalar(AsphaltTile));
		const FPin Marks = Graph.Texture(Lines, Graph.TexCoord(0));
		const FPin Paint = { Marks.Expression, 1 };
		const FPin Wear = { Marks.Expression, 2 };
		const FPin Edge = { Marks.Expression, 3 };
		const FPin Tarmac = Graph.Texture(Asphalt, UV);
		const FPin Grit = Graph.Texture(AsphaltBumps, UV, true);
		const FPin Tilt = Graph.Add(Graph.Mul(Graph.Color(FLinearColor(1.f, 0.f, 0.f)), Graph.Mask(Grit, true, false)), Graph.Mul(Graph.Color(FLinearColor(0.f, 1.f, 0.f)), Graph.Mask(Grit, false, true)));
		Graph.Output(Graph.Normalize(Graph.Add(Graph.VertexNormal(), Tilt)), MP_Normal);
		// The repairs' 36 m along the road; which show is gated by slow light and dark over the world, so a stretch of
		// road may be smooth and the next mended all over, and their repeat never lines up.
		const FPin Repaired = Graph.Texture(Repairs, Graph.Mul(Graph.TexCoord(0), Graph.Append(Graph.Scalar(1.f), Graph.Scalar(0.25f))));
		const FPin PatchRank = { Repaired.Expression, 1 };
		const FPin Crack = { Repaired.Expression, 2 };
		const FPin LeafHue = { Repaired.Expression, 3 };
		const FPin Stretch = { Graph.Texture(Macro, Graph.Div(XY, Graph.Scalar(9000.f))).Expression, 1 };
		const FPin Gate = Graph.Saturate(Graph.Add(Graph.Mul(Graph.Sub(Stretch, Graph.Scalar(0.42f)), Graph.Scalar(3.f)), Graph.Scalar(Mending)));
		// Each patch shows whole or not at all: its rank against the gate, sharpened.
		const FPin Patch = Graph.Saturate(Graph.Mul(Graph.Sub(PatchRank, Graph.Sub(Graph.Scalar(1.05f), Gate)), Graph.Scalar(40.f)));
		const FPin Sealed = Graph.Mul(Crack, Graph.Add(Graph.Scalar(0.5f), Graph.Mul(Gate, Graph.Scalar(0.5f))));
		const FPin LeafDrift = { Graph.Texture(Macro, Graph.Add(Graph.Div(XY, Graph.Scalar(5300.f)), Graph.Scalar(0.37f))).Expression, 1 };
		const FPin Leaf = Graph.Mul(Graph.Saturate(Graph.Mul(LeafHue, Graph.Scalar(4.f))), Graph.Saturate(Graph.Mul(Graph.Sub(LeafDrift, Graph.Scalar(0.3f)), Graph.Scalar(2.5f))));
		FPin Color = Graph.Mul(Graph.Mul(Tarmac, Graph.Color(Tint)), Graph.Sub(Graph.Scalar(1.f), Graph.Mul(Wear, Graph.Scalar(0.3f))));
		Color = Graph.Lerp(Color, Graph.Mul(Tarmac, Graph.Color(FLinearColor(1.75f, 1.68f, 1.5f))), Edge);
		// Relaid tarmac, darker and less worn, older patches less so; it cuts the paint where it crosses a line.
		Color = Graph.Lerp(Color, Graph.Mul(Tarmac, Graph.Add(Graph.Scalar(0.62f), Graph.Mul(PatchRank, Graph.Scalar(0.2f)))), Patch);
		const FPin Painted = Graph.Mul(Paint, Graph.OneMinus(Patch));
		Color = Graph.Lerp(Color, Graph.Color(FLinearColor(0.78f, 0.78f, 0.74f)), Painted);
		Color = Graph.Lerp(Color, Graph.Mul(Color, Graph.Scalar(0.4f)), Sealed);
		const FPin LeafColor = Graph.Lerp(Graph.Color(FLinearColor(0.2f, 0.065f, 0.025f)), Graph.Color(FLinearColor(0.3f, 0.17f, 0.05f)),
			Graph.Saturate(Graph.Mul(Graph.Sub(LeafHue, Graph.Scalar(0.35f)), Graph.Scalar(1.55f))));
		Color = Graph.Lerp(Color, LeafColor, Leaf);
		Graph.Output(Graph.Mul(Color, Graph.MacroVariation(Macro, 0.1f)), MP_BaseColor);
		FPin Roughness = Graph.Lerp(Graph.Lerp(Graph.Scalar(0.9f), Graph.Scalar(0.72f), Wear), Graph.Scalar(0.55f), Painted);
		Roughness = Graph.Lerp(Roughness, Graph.Scalar(0.8f), Graph.Mul(Patch, Graph.Scalar(0.6f)));
		Roughness = Graph.Lerp(Roughness, Graph.Scalar(0.6f), Sealed);
		Roughness = Graph.Lerp(Roughness, Graph.Scalar(0.85f), Leaf);
		Graph.Output(Roughness, MP_Roughness);
		Graph.Output(Graph.Scalar(0.4f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * An earth way, by its mask Track: packed earth, darker in R (M_BD_RoadTrack's ruts, M_BD_Path's trodden line), grass
	 * in G (down a track's middle and along the verges, a path's ragged edges), puddles in B (a track's ruts).
	 */
	UMaterial* MakeTrackMaterial(const TCHAR* Name, UTexture2D* Dirt, UTexture2D* Grass, UTexture2D* Track, UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(Name);
		if (!Material)
		{
			return nullptr;
		}
		FGraph Graph(*Material);
		const FPin XY = Graph.Mask(Graph.WorldPosition(), true, true);
		const FPin UV = Graph.Div(XY, Graph.Scalar(400.f));
		const FPin Mask = Graph.Texture(Track, Graph.TexCoord(0));
		const FPin Rut = { Mask.Expression, 1 };
		const FPin GrassCover = { Mask.Expression, 2 };
		const FPin Puddle = { Mask.Expression, 3 };
		const FPin Earth = Graph.Mul(Graph.Texture(Dirt, UV), Graph.Color(TerrainDirtTint));
		FPin Color = Graph.Lerp(Earth, Graph.Mul(Earth, Graph.Scalar(0.62f)), Rut);
		Color = Graph.Lerp(Color, Graph.Mul(Graph.Texture(Grass, UV), Graph.Color(TerrainGrassTint)), GrassCover);
		Color = Graph.Lerp(Color, Graph.Mul(Color, Graph.Scalar(0.45f)), Puddle);
		Graph.Output(Graph.Mul(Color, Graph.MacroVariation(Macro, 0.12f)), MP_BaseColor);
		// Damp, darker mud in the ruts with a soft sheen, not mirrors: glossy puddles caught the bright sky as hard white
		// crescents at a low angle.
		Graph.Output(Graph.Lerp(Graph.Scalar(0.95f), Graph.Scalar(0.55f), Puddle), MP_Roughness);
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/** M_BD_Foliage: the mesh's vertex colours (stored gamma-encoded, so squared back), two-sided, with macro variation. */
	UMaterial* MakeFoliageMaterial(UTexture2D* Macro)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Foliage"));
		if (!Material)
		{
			return nullptr;
		}
		UseOnInstances(Material);
		Material->TwoSided = true;
		FGraph Graph(*Material);
		const FPin Color = Graph.Power({ Graph.VertexColor().Expression, 0 }, 2.2f);
		Graph.Output(Graph.Mul(Color, Graph.MacroVariation(Macro, 0.15f)), MP_BaseColor);
		Graph.Output(Graph.Scalar(0.8f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.25f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	/**
	 * M_BD_Water: translucent; muddy green-brown in the rivers and blue-green at sea (by the water mask), small waves
	 * from two panning normal maps, more opaque at grazing angles, clear where it is shallow.
	 */
	UMaterial* MakeWaterMaterial(UTexture2D* Normals, UTexture2D* WaterMask, float MapWorldSize, const FVector2D& MapWorldMin)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BD_Water"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		FGraph Graph(*Material);
		const FPin World = Graph.WorldPosition();
		const FPin XY = Graph.Mask(World, true, true);
		// 2026-12-21 look-and-feel audit 1: the water read as still and tiled. The two wave sets now run about three
		// times as fast, a third, slow set 40 m across breaks the repeat toward the horizon, and the waves are flattened
		// less (a third toward straight up instead of over half), so the surface moves and catches the sky.
		const FPin WaveA = Graph.Texture(Normals, Graph.Panner(Graph.Div(XY, Graph.Scalar(900.f)), 0.036f, 0.021f), true);
		const FPin WaveB = Graph.Texture(Normals, Graph.Panner(Graph.Div(XY, Graph.Scalar(1500.f)), -0.024f, 0.033f), true);
		const FPin Swell = Graph.Texture(Normals, Graph.Panner(Graph.Div(XY, Graph.Scalar(4000.f)), 0.004f, -0.003f), true);
		const FPin Waves = Graph.Lerp(Graph.Lerp(WaveA, WaveB, Graph.Scalar(0.5f)), Swell, Graph.Scalar(0.3f));
		Graph.Output(Graph.Lerp(Waves, Graph.Color(FLinearColor(0.f, 0.f, 1.f)), Graph.Scalar(0.35f)), MP_Normal);

		// The mask is the map picture's layout: U east from the west edge, V south from the north edge.
		const FPin MaskU = Graph.Div(Graph.Sub(Graph.Mask(World, false, true), Graph.Scalar(MapWorldMin.Y)), Graph.Scalar(MapWorldSize));
		const FPin MaskV = Graph.Div(Graph.Sub(Graph.Scalar(MapWorldMin.X + MapWorldSize), Graph.Mask(World, true, false)), Graph.Scalar(MapWorldSize));
		const FPin Sea = { Graph.Texture(WaterMask, Graph.Append(MaskU, MaskV)).Expression, 1 };
		const FPin Water = Graph.Lerp(Graph.Color(FLinearColor(0.07f, 0.075f, 0.035f)), Graph.Color(FLinearColor(0.012f, 0.07f, 0.08f)), Sea);
		// Lighter over the shallows, darker over the deep (the depth under the surface, faded over 3 m), and a thin,
		// broken line of foam where the water meets the shore, its breaks from the waves.
		const FPin Depth = Graph.DepthFade(Graph.Scalar(1.f), 300.f);
		const FPin Shallow = Graph.Lerp(Graph.Scalar(1.35f), Graph.Scalar(0.8f), Depth);
		const FPin Break = Graph.Saturate(Graph.Add(Graph.Mul(Graph.Mask(WaveA, true, false), Graph.Scalar(2.f)), Graph.Scalar(0.6f)));
		const FPin Foam = Graph.Mul(Graph.Mul(Graph.OneMinus(Graph.DepthFade(Graph.Scalar(1.f), 40.f)), Break), Graph.Scalar(0.35f));
		Graph.Output(Graph.Lerp(Graph.Mul(Water, Shallow), Graph.Color(FLinearColor(0.62f, 0.65f, 0.62f)), Foam), MP_BaseColor);
		const FPin Opacity = Graph.Add(Graph.Lerp(Graph.Scalar(0.86f), Graph.Scalar(0.74f), Sea), Graph.Mul(Graph.Fresnel(4.f), Graph.Scalar(0.2f)));
		// Clear in the shallows: the water fades out within about a metre of the ground under it, so the sand shows
		// through at the edge and the land runs into the water with no line between them (the user's reference,
		// 2026-12-14).
		Graph.Output(Graph.DepthFade(Graph.Saturate(Opacity), 100.f), MP_Opacity);
		Graph.Output(Graph.Scalar(0.12f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.5f), MP_Specular);
		return FinishMaterial(Material, Graph);
	}

	struct FSurfaceLook
	{
		EMapSurface Look;
		const TCHAR* Name;
		UTexture2D* Pattern;
		FLinearColor Tint;
		float TileSize;
		float Roughness;
		float Metallic;
		/** The pattern's normal map (none on glass and roofs, whose materials take none), how strongly, and how weathered. */
		UTexture2D* Bumps = nullptr;
		float Bump = 1.f;
		float Grime = 0.f;
	};

	/**
	 * How strongly a surface shows its pattern's relief: 1 as drawn, less where paint fills the grain or a fine tile
	 * crowds the photograph's relief together (2026-12-21 look-and-feel audit 1).
	 */
	float SurfaceBump(EMapSurface Look)
	{
		switch (Look)
		{
		case EMapSurface::Trim:
		case EMapSurface::PaintGreen:
		case EMapSurface::PaintBlue:
		case EMapSurface::PaintRed:
		case EMapSurface::Teal:
		case EMapSurface::PaintWhite:
		case EMapSurface::PaintBlack:
		case EMapSurface::CraneYellow:
		case EMapSurface::Galvanised:
			return 0.4f;
		case EMapSurface::CarRed:
		case EMapSurface::CarBlue:
		case EMapSurface::CarSilver:
			return 0.15f;
		case EMapSurface::Sandbag:
		case EMapSurface::CanvasRed:
		case EMapSurface::CanvasBlue:
		case EMapSurface::CanvasYellow:
		case EMapSurface::CanvasCream:
		case EMapSurface::Film:
		case EMapSurface::DadoGreen:
		case EMapSurface::RedOxide:
			return 0.3f;
		default:
			return 1.f;
		}
	}

	/**
	 * How weathered a surface's walls are (the streaks in M_BD_Surface): render, concrete and cladding most, brick and
	 * stone less (their own colour hides it), none on what is indoors, cloth, rust (already streaked) or furniture.
	 */
	float SurfaceGrime(EMapSurface Look)
	{
		switch (Look)
		{
		case EMapSurface::Concrete:
		case EMapSurface::Precast:
		case EMapSurface::Shutter:
			return 1.f;
		case EMapSurface::PlasterOchre:
		case EMapSurface::PlasterPink:
		case EMapSurface::PlasterBlue:
		case EMapSurface::PlasterMint:
		case EMapSurface::PlasterCream:
		case EMapSurface::PlasterWhite:
		case EMapSurface::PlasterTerracotta:
			// Lighter than raw concrete's (slice review 3, 2026-12-22: render smeared from eave to foot read as dirt).
			return 0.55f;
		case EMapSurface::RenderGrey:
		case EMapSurface::CladTeal:
		case EMapSurface::CladBlue:
		case EMapSurface::CladOlive:
		case EMapSurface::ContainerRed:
		case EMapSurface::ContainerBlue:
		case EMapSurface::ContainerGreen:
		case EMapSurface::ContainerOrange:
		case EMapSurface::ContainerGrey:
		case EMapSurface::Galvanised:
		case EMapSurface::PaintAzure:
			return 0.65f;
		case EMapSurface::ConcreteDark:
		case EMapSurface::BrickRed:
		case EMapSurface::BrickOld:
		case EMapSurface::Stone:
		case EMapSurface::MudPlaster:
		case EMapSurface::TinBlue:
		case EMapSurface::TinRed:
		case EMapSurface::TinGreen:
		case EMapSurface::TinRust:
		case EMapSurface::TinGrey:
		case EMapSurface::PaintWhite:
		case EMapSurface::PoolTile:
		case EMapSurface::PoolTileBlue:
			return 0.5f;
		case EMapSurface::BoardGrey:
		case EMapSurface::BoardRed:
		case EMapSurface::BoardNatural:
		case EMapSurface::Wood:
		case EMapSurface::WoodDark:
			return 0.35f;
		default:
			return 0.f;
		}
	}

	UMaterialInterface* MakeSurfaceInstance(UMaterial* Parent, const FSurfaceLook& Look, std::initializer_list<TPair<FName, float>> Scalars = {})
	{
		const FString Name = FString::Printf(TEXT("MI_BD_%s"), Look.Name);
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !Parent)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Pattern")), Look.Pattern);
		Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Tint")), Look.Tint);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("TileSize")), Look.TileSize);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), Look.Roughness);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Metallic")), Look.Metallic);
		if (Look.Bumps)
		{
			Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Bumps")), Look.Bumps);
			Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Bump")), Look.Bump);
			Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Grime")), Look.Grime);
		}
		for (const TPair<FName, float>& Scalar : Scalars)
		{
			Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Scalar.Key), Scalar.Value);
		}
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Meshes.

	FString MeshPath(const TCHAR* Name)
	{
		return IronveilMapArt::ArtRoot / Name;
	}

	UStaticMesh* SaveMesh(const TCHAR* Name, const FIronveilMeshBuilder& LOD0, const FIronveilMeshBuilder* LOD1, UMaterialInterface* Material,
		EIronveilMeshCollision Collision, const FIronveilMeshCollisionShapes& Shapes = FIronveilMeshCollisionShapes(), float LOD1ScreenSize = 0.12f)
	{
		TArray<const FIronveilMeshBuilder*> LODs = { &LOD0 };
		TArray<float> Sizes = { 1.f };
		if (LOD1)
		{
			LODs.Add(LOD1);
			Sizes.Add(LOD1ScreenSize);
		}
		return IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), LODs, Sizes, { Material }, Collision, Shapes);
	}

	/**
	 * The ring round a bar's section: a rectangle HalfY by HalfZ whose corners are rounded to Round in Segments steps,
	 * with the outward normal at each point.
	 */
	void RoundedSection(float HalfY, float HalfZ, float Round, int32 Segments, TArray<FVector2f>& Ring, TArray<FVector2f>& Normals)
	{
		const FVector2f Corners[] = { { 1.f, 1.f }, { -1.f, 1.f }, { -1.f, -1.f }, { 1.f, -1.f } };
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const FVector2f Middle(Corners[Corner].X * (HalfY - Round), Corners[Corner].Y * (HalfZ - Round));
			for (int32 Step = 0; Step <= Segments; ++Step)
			{
				const float Angle = HALF_PI * (Corner + static_cast<float>(Step) / Segments);
				const FVector2f Normal(FMath::Cos(Angle), FMath::Sin(Angle));
				Ring.Add(Middle + Normal * Round);
				Normals.Add(Normal);
			}
		}
	}

	/**
	 * A bar along X from 0 to Length, its section a rectangle HalfY by HalfZ whose corners are rounded to Round in
	 * Segments steps, the normals bending smoothly round them so its edges catch the light as a cast edge does. Its
	 * start is flat, so it can be stretched along X without the rounding changing; its end is flat too, or with HeadSlope
	 * sloped off all round over the last HeadSlope of its length, as a cast post's head is to shed the rain. An end that
	 * always lies hidden inside another piece is left open (bStartCap, bEndCap), so it costs nothing to draw.
	 */
	void AddRoundedBar(FIronveilMeshBuilder& Mesh, float Length, float HalfY, float HalfZ, float Round, int32 Segments, float HeadSlope = 0.f, bool bStartCap = true,
		bool bEndCap = true)
	{
		TArray<FVector2f> Ring;
		TArray<FVector2f> Normals;
		RoundedSection(HalfY, HalfZ, Round, Segments, Ring, Normals);
		const int32 Count = Ring.Num();
		const float SideEnd = Length - HeadSlope;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 Next = (Index + 1) % Count;
			const FVector3f NormalA(0.f, Normals[Index].X, Normals[Index].Y);
			const FVector3f NormalB(0.f, Normals[Next].X, Normals[Next].Y);
			const int32 A = Mesh.AddVertex(FVector3f(0.f, Ring[Index].X, Ring[Index].Y), NormalA);
			const int32 B = Mesh.AddVertex(FVector3f(SideEnd, Ring[Index].X, Ring[Index].Y), NormalA);
			const int32 C = Mesh.AddVertex(FVector3f(SideEnd, Ring[Next].X, Ring[Next].Y), NormalB);
			const int32 D = Mesh.AddVertex(FVector3f(0.f, Ring[Next].X, Ring[Next].Y), NormalB);
			Mesh.AddQuad(0, A, B, C, D, (NormalA + NormalB).GetSafeNormal());
		}
		// The head: the same section drawn in by HeadSlope (its corners keep their rounding), a sloped band up to it.
		TArray<FVector2f> Head;
		TArray<FVector2f> HeadNormals;
		RoundedSection(HalfY - HeadSlope, HalfZ - HeadSlope, Round, Segments, Head, HeadNormals);
		if (HeadSlope > 0.f)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const int32 Next = (Index + 1) % Count;
				const FVector3f NormalA = FVector3f(1.f, Normals[Index].X, Normals[Index].Y).GetSafeNormal();
				const FVector3f NormalB = FVector3f(1.f, Normals[Next].X, Normals[Next].Y).GetSafeNormal();
				const int32 A = Mesh.AddVertex(FVector3f(SideEnd, Ring[Index].X, Ring[Index].Y), NormalA);
				const int32 B = Mesh.AddVertex(FVector3f(Length, Head[Index].X, Head[Index].Y), NormalA);
				const int32 C = Mesh.AddVertex(FVector3f(Length, Head[Next].X, Head[Next].Y), NormalB);
				const int32 D = Mesh.AddVertex(FVector3f(SideEnd, Ring[Next].X, Ring[Next].Y), NormalB);
				Mesh.AddQuad(0, A, B, C, D, (NormalA + NormalB).GetSafeNormal());
			}
		}
		for (const float X : { 0.f, Length })
		{
			if (!(X > 0.f ? bEndCap : bStartCap))
			{
				continue;
			}
			const TArray<FVector2f>& Cap = X > 0.f ? Head : Ring;
			const FVector3f Out(X > 0.f ? 1.f : -1.f, 0.f, 0.f);
			const int32 Middle = Mesh.AddVertex(FVector3f(X, 0.f, 0.f), Out);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const int32 Next = (Index + 1) % Count;
				Mesh.AddTriangle(0, Middle, Mesh.AddVertex(FVector3f(X, Cap[Index].X, Cap[Index].Y), Out), Mesh.AddVertex(FVector3f(X, Cap[Next].X, Cap[Next].Y), Out), Out);
			}
		}
	}

	/**
	 * The concrete railing's post: RailPostWidth square from its foot (the origin) to RailPostHeight, its upright edges
	 * softened as cast concrete's are and its head sloped off all round, cast in one with what it stands on (its foot,
	 * always set into a step or a kerb, is left open). Far off, a plain post.
	 */
	void BuildRailPost(FIronveilMeshBuilder& Near, FIronveilMeshBuilder& Far)
	{
		using IronveilMapArt::RailPostHeight;
		constexpr float PostHalf = IronveilMapArt::RailPostWidth * 0.5f;
		FIronveilMeshBuilder Shaft;
		AddRoundedBar(Shaft, RailPostHeight, PostHalf, PostHalf, 1.2f, 2, 2.f, false);
		// The shaft is built along X; stood up, its X runs up the post.
		Near.Append(Shaft, FTransform3f(FRotator3f(90.f, 0.f, 0.f), FVector3f::ZeroVector));
		Far.AddBox(0, FVector3f(0.f, 0.f, RailPostHeight * 0.5f), FVector3f(PostHalf, PostHalf, RailPostHeight * 0.5f), FQuat4f::Identity, FLinearColor::White);
	}

	/**
	 * The concrete railing's panel: RailPanelWidth along X centred on its foot (the origin), RailPanelDepth across and
	 * RailPanelHeight tall. A top bar the panel's full width, two uprights 13 cm wide under it, and a bottom and a middle
	 * bar between them, framing two openings one over the other; each piece reaches a little into the next, so they read
	 * as one casting, and only the top bar's ends, which show, are closed. Far off, the same pieces as plain boxes; they
	 * are its collision too, so shots pass the openings.
	 */
	void BuildRailPanel(FIronveilMeshBuilder& Near, FIronveilMeshBuilder& Far, FIronveilMeshCollisionShapes& Shapes)
	{
		using namespace IronveilMapArt;
		constexpr float Round = 1.2f;
		constexpr float Upright = 13.f;
		constexpr float BottomBar = 12.f;
		constexpr float Overlap = 2.f;
		const float HalfWidth = RailPanelWidth * 0.5f;
		const float HalfDepth = RailPanelDepth * 0.5f;
		// Each piece as a box (centre and half size), the axis it runs along (X along the panel, Z up it) and whether its
		// ends show: the uprights' run into the top bar and down on to the kerb, the lower bars' into the uprights.
		struct FPiece
		{
			FVector3f Center;
			FVector3f Half;
			bool bUpright;
			bool bCapped;
		};
		const float Inner = HalfWidth - Upright + Overlap;
		const float UprightTop = RailPanelTopBar + Overlap;
		const FPiece Pieces[] = {
			{ FVector3f(0.f, 0.f, (RailPanelTopBar + RailPanelHeight) * 0.5f), FVector3f(HalfWidth, HalfDepth, (RailPanelHeight - RailPanelTopBar) * 0.5f), false, true },
			{ FVector3f(-HalfWidth + Upright * 0.5f, 0.f, UprightTop * 0.5f), FVector3f(Upright * 0.5f, HalfDepth, UprightTop * 0.5f), true, false },
			{ FVector3f(HalfWidth - Upright * 0.5f, 0.f, UprightTop * 0.5f), FVector3f(Upright * 0.5f, HalfDepth, UprightTop * 0.5f), true, false },
			{ FVector3f(0.f, 0.f, BottomBar * 0.5f), FVector3f(Inner, HalfDepth, BottomBar * 0.5f), false, false },
			{ FVector3f(0.f, 0.f, (RailPanelMiddleBar + RailPanelMiddleBarTop) * 0.5f), FVector3f(Inner, HalfDepth, (RailPanelMiddleBarTop - RailPanelMiddleBar) * 0.5f), false,
				false },
		};
		for (const FPiece& Piece : Pieces)
		{
			FIronveilMeshBuilder Bar;
			if (Piece.bUpright)
			{
				// Built along X from its foot, then stood up: its X runs up the panel and its section's Z along it.
				AddRoundedBar(Bar, Piece.Half.Z * 2.f, Piece.Half.Y, Piece.Half.X, Round, 2, 0.f, Piece.bCapped, Piece.bCapped);
				Near.Append(Bar, FTransform3f(FRotator3f(90.f, 0.f, 0.f), Piece.Center - FVector3f(0.f, 0.f, Piece.Half.Z)));
			}
			else
			{
				AddRoundedBar(Bar, Piece.Half.X * 2.f, Piece.Half.Y, Piece.Half.Z, Round, 2, 0.f, Piece.bCapped, Piece.bCapped);
				Near.Append(Bar, FTransform3f(FQuat4f::Identity, Piece.Center - FVector3f(Piece.Half.X, 0.f, 0.f)));
			}
			Far.AddBox(0, Piece.Center, Piece.Half, FQuat4f::Identity, FLinearColor::White);
			Shapes.Boxes.Add(FBox3f(Piece.Center - Piece.Half, Piece.Center + Piece.Half));
		}
	}

	/**
	 * A beached ship's hull, 120 m long (bow toward +X), 20 m wide and 16 m to the deck, keel on Z = 0. Open: a 20 m
	 * section of the port side is cut away down to the bottom, with bulkheads either side, a floor inside and a deck
	 * above, so the inside can be fought through.
	 */
	void BuildHull(FIronveilMeshBuilder& Mesh, bool bOpen)
	{
		constexpr int32 Stations = 24;
		constexpr float Length = 12000.f;
		constexpr float Beam = 2000.f;
		constexpr float Depth = 1600.f;
		constexpr int32 OpenFrom = 10;
		constexpr int32 OpenTo = 14;
		// The section's shape from the keel up the side, as (out, up) fractions of the half-beam and depth.
		const FVector2f Profile[] = { { 0.f, 0.f }, { 0.55f, 0.f }, { 0.85f, 0.05f }, { 0.97f, 0.18f }, { 1.f, 0.4f }, { 1.f, 1.f } };
		constexpr int32 ProfilePoints = UE_ARRAY_COUNT(Profile);
		auto HalfBeam = [&](float U)
		{
			if (U < 0.08f)
			{
				return Beam * 0.5f * (0.78f + 0.22f * U / 0.08f);
			}
			if (U > 0.7f)
			{
				const float T = (U - 0.7f) / 0.3f;
				return Beam * 0.5f * FMath::Sqrt(FMath::Max(1.f - T * T, 0.f)) + 10.f;
			}
			return Beam * 0.5f;
		};
		auto KeelHeight = [&](float U)
		{
			return U > 0.82f ? Depth * 0.45f * FMath::Square((U - 0.82f) / 0.18f) : 0.f;
		};
		auto Point = [&](int32 Station, int32 Index, float Side)
		{
			const float U = static_cast<float>(Station) / Stations;
			const float X = -Length * 0.5f + Length * U;
			const float Keel = KeelHeight(U);
			return FVector3f(X, Side * Profile[Index].X * HalfBeam(U), Keel + Profile[Index].Y * (Depth - Keel));
		};
		const FLinearColor VertexWhite = FLinearColor::White;
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Station = 0; Station < Stations; ++Station)
			{
				const bool bCut = bOpen && Side > 0.f && Station >= OpenFrom && Station < OpenTo;
				for (int32 Index = 0; Index + 1 < ProfilePoints; ++Index)
				{
					if (bCut && Index >= 1)
					{
						continue;
					}
					const FVector3f A = Point(Station, Index, Side);
					const FVector3f B = Point(Station + 1, Index, Side);
					const FVector3f C = Point(Station + 1, Index + 1, Side);
					const FVector3f D = Point(Station, Index + 1, Side);
					FVector3f Out = FVector3f(0.f, Side, 0.f) * (Profile[Index].X + Profile[Index + 1].X) - FVector3f(0.f, 0.f, 1.f) * (Index < 2 ? 1.f : 0.f);
					Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, Side, 0.f));
					const int32 VA = Mesh.AddVertex(A, Out, VertexWhite);
					const int32 VB = Mesh.AddVertex(B, Out, VertexWhite);
					const int32 VC = Mesh.AddVertex(C, Out, VertexWhite);
					const int32 VD = Mesh.AddVertex(D, Out, VertexWhite);
					Mesh.AddQuad(0, VA, VB, VC, VD, Out);
					// The inside of the plating, seen from within the hull.
					const int32 IA = Mesh.AddVertex(A, -Out, VertexWhite);
					const int32 IB = Mesh.AddVertex(B, -Out, VertexWhite);
					const int32 IC = Mesh.AddVertex(C, -Out, VertexWhite);
					const int32 ID = Mesh.AddVertex(D, -Out, VertexWhite);
					Mesh.AddQuad(0, IA, IB, IC, ID, -Out);
				}
			}
		}
		// Deck over the top and the stern's transom.
		for (int32 Station = 0; Station < Stations; ++Station)
		{
			const FVector3f A = Point(Station, ProfilePoints - 1, -1.f);
			const FVector3f B = Point(Station + 1, ProfilePoints - 1, -1.f);
			const FVector3f C = Point(Station + 1, ProfilePoints - 1, 1.f);
			const FVector3f D = Point(Station, ProfilePoints - 1, 1.f);
			for (const float Facing : { 1.f, -1.f })
			{
				const FVector3f Normal(0.f, 0.f, Facing);
				Mesh.AddQuad(0, Mesh.AddVertex(A, Normal, VertexWhite), Mesh.AddVertex(B, Normal, VertexWhite), Mesh.AddVertex(C, Normal, VertexWhite), Mesh.AddVertex(D, Normal, VertexWhite), Normal);
			}
		}
		auto Bulkhead = [&](int32 Station, bool bBothSides)
		{
			for (int32 Index = 0; Index + 1 < ProfilePoints; ++Index)
			{
				const FVector3f A = Point(Station, Index, -1.f);
				const FVector3f B = Point(Station, Index + 1, -1.f);
				const FVector3f C = Point(Station, Index + 1, 1.f);
				const FVector3f D = Point(Station, Index, 1.f);
				for (const float Facing : { 1.f, -1.f })
				{
					if (!bBothSides && Facing > 0.f)
					{
						continue;
					}
					const FVector3f Normal(Facing, 0.f, 0.f);
					Mesh.AddQuad(0, Mesh.AddVertex(A, Normal, VertexWhite), Mesh.AddVertex(B, Normal, VertexWhite), Mesh.AddVertex(C, Normal, VertexWhite), Mesh.AddVertex(D, Normal, VertexWhite), Normal);
				}
			}
		};
		Bulkhead(0, false);
		if (bOpen)
		{
			Bulkhead(OpenFrom, true);
			Bulkhead(OpenTo, true);
			// Inside the cut-open section: a floor over the curved bottom, and a deck halfway up along the far (starboard)
			// side, open over the near side so it can be climbed to (stairs are placed with the hull).
			const float X0 = -Length * 0.5f + Length * OpenFrom / Stations;
			const float X1 = -Length * 0.5f + Length * OpenTo / Stations;
			const float Half = Beam * 0.5f - 30.f;
			auto Floor = [&](float Top, float Y0, float Y1)
			{
				Mesh.AddBox(0, FVector3f((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f, Top - 15.f), FVector3f((X1 - X0) * 0.5f, (Y1 - Y0) * 0.5f, 15.f), FQuat4f::Identity, VertexWhite);
			};
			Floor(60.f, -Half * 0.85f, Half * 0.85f);
			Floor(Depth * 0.5f, -Half, Half * 0.2f);
		}
	}

	/** A flat polygon (convex, its points in order round it) as a fan of triangles from its middle, facing Normal. */
	void AddFan(FIronveilMeshBuilder& Mesh, int32 Section, const TArray<FVector3f>& Outline, const FVector3f& Normal)
	{
		FVector3f Center = FVector3f::ZeroVector;
		for (const FVector3f& Point : Outline)
		{
			Center += Point;
		}
		Center /= static_cast<float>(FMath::Max(Outline.Num(), 1));
		const int32 Middle = Mesh.AddVertex(Center, Normal);
		for (int32 Index = 0; Index < Outline.Num(); ++Index)
		{
			const FVector3f& A = Outline[Index];
			const FVector3f& B = Outline[(Index + 1) % Outline.Num()];
			if (FVector3f::DistSquared(A, B) > 0.01f)
			{
				Mesh.AddTriangle(Section, Middle, Mesh.AddVertex(A, Normal), Mesh.AddVertex(B, Normal), Normal);
			}
		}
	}

	/**
	 * A small boat's hull from its lines (IronveilMapArt::FBoatHull), Stations along it, closer together toward the ends
	 * where it curves most. Section 0 is the shell's outside, 1 the band under the gunwale and the cap along the gunwale,
	 * 2 everything within: between the decks the shell's inside, the floor and a bulkhead under each deck's edge, and
	 * the decks themselves. Hard chines stay sharp and a round bilge is lit round. A transom is closed outside (the band
	 * carried round it) and in, a shell's thickness apart, and capped along its top.
	 */
	void BuildBoatHull(FIronveilMeshBuilder& Mesh, const IronveilMapArt::FBoatHull& Hull, int32 Stations)
	{
		constexpr int32 Outside = 0;
		constexpr int32 Band = 1;
		constexpr int32 Inside = 2;
		const bool bTransom = Hull.Transom > 0.f;
		// The inside lies open from the transom (or the aft deck's edge) to the foredeck's edge.
		const float OpenFrom = bTransom ? 0.f : Hull.AftDeckTo;
		const float OpenTo = Hull.DeckFrom;
		const int32 Points = Hull.Section.Num();

		// The stations, the decks' edges among them; each a ring of the half-section on the +Y side as (Y, Z), outside
		// (the band's lower edge among its points) and inside.
		TArray<float> Us;
		for (int32 Station = 0; Station <= Stations; ++Station)
		{
			Us.Add(0.5f - 0.5f * FMath::Cos(PI * Station / Stations));
		}
		Us.Add(OpenTo);
		if (OpenFrom > 0.f)
		{
			Us.Add(OpenFrom);
		}
		Us.Sort();
		struct FRing
		{
			float U = 0.f;
			float X = 0.f;
			TArray<FVector2f> Out;
			TArray<FVector2f> In;
		};
		TArray<FRing> Rings;
		for (const float U : Us)
		{
			if (Rings.Num() > 0 && U - Rings.Last().U < 0.002f)
			{
				// A station right by a deck's edge: the edge stays, the station goes.
				if (U != OpenTo && U != OpenFrom)
				{
					continue;
				}
				Rings.Pop();
			}
			FRing& Ring = Rings.AddDefaulted_GetRef();
			Ring.U = U;
			Ring.X = Hull.X(U);
			Hull.SectionAt(U, Ring.Out, Ring.In);
			if (Hull.Band > 0.f)
			{
				// The band's lower edge on the section's last segment, Band under the gunwale (less where the hull is shallow).
				const FVector2f Top = Ring.Out[Points - 1];
				const FVector2f Under = Ring.Out[Points - 2];
				const float Share = FMath::Min(Hull.Band / FMath::Max(Top.Y - Under.Y, 1.f), 0.9f);
				Ring.Out.Insert(FMath::Lerp(Top, Under, Share), Points - 1);
			}
		}
		const int32 Count = Rings.Num();
		const int32 Rows = Rings[0].Out.Num();
		const int32 BandRow = Hull.Band > 0.f ? Points - 1 : -1;
		const int32 TopRow = Rows - 1;
		auto RingAt = [&Rings](float U) { return Rings.IndexOfByPredicate([U](const FRing& Ring) { return Ring.U == U; }); };
		auto Outer = [&Rings](int32 Ring, int32 Row) { return FVector3f(Rings[Ring].X, Rings[Ring].Out[Row].X, Rings[Ring].Out[Row].Y); };
		auto Inner = [&Rings](int32 Ring, int32 Row) { return FVector3f(Rings[Ring].X, Rings[Ring].In[Row].X, Rings[Ring].In[Row].Y); };
		auto Mirror = [](const FVector3f& Point, float Side) { return FVector3f(Point.X, Point.Y * Side, Point.Z); };

		// The outside: each strip between two rows lit by its own normal (outward: down under the bottom, out on the side,
		// forward toward the stem), shared with the strip beyond a row where the hull is rounded there.
		TArray<FVector3f> Faces;
		Faces.SetNum(Count * TopRow);
		for (int32 Ring = 0; Ring < Count; ++Ring)
		{
			const int32 Before = FMath::Max(Ring - 1, 0);
			const int32 After = FMath::Min(Ring + 1, Count - 1);
			for (int32 Strip = 0; Strip < TopRow; ++Strip)
			{
				const FVector3f Across = Outer(Ring, Strip + 1) - Outer(Ring, Strip);
				const FVector3f Along = Outer(After, Strip) + Outer(After, Strip + 1) - Outer(Before, Strip) - Outer(Before, Strip + 1);
				Faces[Ring * TopRow + Strip] = FVector3f::CrossProduct(Across, Along).GetSafeNormal(UE_SMALL_NUMBER, FVector3f(0.f, 1.f, 0.f));
			}
		}
		auto IsRounded = [&](int32 Row) { return Row == BandRow || (Row < TopRow && Row >= Hull.SmoothFrom); };
		auto RowNormal = [&](int32 Ring, int32 Strip, int32 Row)
		{
			const FVector3f Own = Faces[Ring * TopRow + Strip];
			if (!IsRounded(Row))
			{
				return Own;
			}
			// The strip on the row's other side; at the keel, this one's mirror across the middle.
			const int32 Other = Row == Strip ? Strip - 1 : Strip + 1;
			const FVector3f Beyond = Other < 0 ? FVector3f(Own.X, -Own.Y, Own.Z) : (Other < TopRow ? Faces[Ring * TopRow + Other] : Own);
			return (Own + Beyond).GetSafeNormal(UE_SMALL_NUMBER, Own);
		};
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Ring = 0; Ring + 1 < Count; ++Ring)
			{
				for (int32 Strip = 0; Strip < TopRow; ++Strip)
				{
					const FVector3f NA = Mirror(RowNormal(Ring, Strip, Strip), Side);
					const FVector3f NB = Mirror(RowNormal(Ring + 1, Strip, Strip), Side);
					const FVector3f NC = Mirror(RowNormal(Ring + 1, Strip, Strip + 1), Side);
					const FVector3f ND = Mirror(RowNormal(Ring, Strip, Strip + 1), Side);
					const int32 A = Mesh.AddVertex(Mirror(Outer(Ring, Strip), Side), NA);
					const int32 B = Mesh.AddVertex(Mirror(Outer(Ring + 1, Strip), Side), NB);
					const int32 C = Mesh.AddVertex(Mirror(Outer(Ring + 1, Strip + 1), Side), NC);
					const int32 D = Mesh.AddVertex(Mirror(Outer(Ring, Strip + 1), Side), ND);
					Mesh.AddQuad(Strip == BandRow ? Band : Outside, A, B, C, D, (NA + NB + NC + ND).GetSafeNormal(UE_SMALL_NUMBER, NA));
				}
			}
		}
		// The stem's narrow face where the sides close in (and a pointed stern's).
		auto EndFace = [&](int32 Ring, const FVector3f& Facing)
		{
			for (int32 Strip = 0; Strip < TopRow; ++Strip)
			{
				const int32 A = Mesh.AddVertex(Mirror(Outer(Ring, Strip), -1.f), Facing);
				const int32 B = Mesh.AddVertex(Outer(Ring, Strip), Facing);
				const int32 C = Mesh.AddVertex(Outer(Ring, Strip + 1), Facing);
				const int32 D = Mesh.AddVertex(Mirror(Outer(Ring, Strip + 1), -1.f), Facing);
				Mesh.AddQuad(Strip == BandRow ? Band : Outside, A, B, C, D, Facing);
			}
		};
		EndFace(Count - 1, FVector3f(1.f, 0.f, 0.f));
		if (!bTransom)
		{
			EndFace(0, FVector3f(-1.f, 0.f, 0.f));
		}

		// Between the decks: the shell's inside (lit facing in, rounded throughout) and the cap along the gunwale over the
		// shell's thickness.
		auto InnerNormal = [&](int32 Ring, int32 Row)
		{
			const TArray<FVector2f>& Section = Rings[Ring].In;
			auto Face = [&Section](int32 Segment)
			{
				const FVector2f Along = Section[Segment + 1] - Section[Segment];
				return FVector2f(-Along.Y, Along.X).GetSafeNormal();
			};
			const FVector2f Above = Face(FMath::Min(Row, Points - 2));
			const FVector2f Below = Row > 0 ? Face(Row - 1) : FVector2f(-Above.X, Above.Y);
			const FVector2f Normal = (Above + Below).GetSafeNormal();
			return FVector3f(0.f, Normal.X, Normal.Y);
		};
		auto IsOpen = [&](int32 Ring) { return Rings[Ring].U >= OpenFrom && Rings[Ring + 1].U <= OpenTo; };
		const FVector3f Up = FVector3f::UpVector;
		for (const float Side : { -1.f, 1.f })
		{
			for (int32 Ring = 0; Ring + 1 < Count; ++Ring)
			{
				if (!IsOpen(Ring))
				{
					continue;
				}
				for (int32 Row = 0; Row + 1 < Points; ++Row)
				{
					const FVector3f NA = Mirror(InnerNormal(Ring, Row), Side);
					const FVector3f NB = Mirror(InnerNormal(Ring + 1, Row), Side);
					const FVector3f NC = Mirror(InnerNormal(Ring + 1, Row + 1), Side);
					const FVector3f ND = Mirror(InnerNormal(Ring, Row + 1), Side);
					const int32 A = Mesh.AddVertex(Mirror(Inner(Ring, Row), Side), NA);
					const int32 B = Mesh.AddVertex(Mirror(Inner(Ring + 1, Row), Side), NB);
					const int32 C = Mesh.AddVertex(Mirror(Inner(Ring + 1, Row + 1), Side), NC);
					const int32 D = Mesh.AddVertex(Mirror(Inner(Ring, Row + 1), Side), ND);
					Mesh.AddQuad(Inside, A, B, C, D, (NA + NB + NC + ND).GetSafeNormal(UE_SMALL_NUMBER, NA));
				}
				const int32 A = Mesh.AddVertex(Mirror(Outer(Ring, TopRow), Side), Up);
				const int32 B = Mesh.AddVertex(Mirror(Outer(Ring + 1, TopRow), Side), Up);
				const int32 C = Mesh.AddVertex(Mirror(Inner(Ring + 1, Points - 1), Side), Up);
				const int32 D = Mesh.AddVertex(Mirror(Inner(Ring, Points - 1), Side), Up);
				Mesh.AddQuad(Band, A, B, C, D, Up);
			}
		}

		// The floor from side to side of the inside at its height, starting a shell's thickness inside a transom, and
		// brought to a point where the bottom rises above it toward a pointed end.
		const float FloorStart = bTransom ? Hull.X(0.f) + Hull.Shell : -TNumericLimits<float>::Max();
		for (int32 Ring = 0; Ring + 1 < Count; ++Ring)
		{
			const float XA = FMath::Max(Rings[Ring].X, FloorStart);
			const float XB = Rings[Ring + 1].X;
			const float HalfA = Hull.InsideHalfWidth(Rings[Ring].U, Hull.FloorHeight);
			const float HalfB = Hull.InsideHalfWidth(Rings[Ring + 1].U, Hull.FloorHeight);
			if (!IsOpen(Ring) || XB <= XA || (HalfA <= 0.f && HalfB <= 0.f))
			{
				continue;
			}
			const float Z = Hull.FloorHeight;
			const int32 A0 = Mesh.AddVertex(FVector3f(XA, -HalfA, Z), Up);
			const int32 A1 = Mesh.AddVertex(FVector3f(XA, HalfA, Z), Up);
			const int32 B0 = Mesh.AddVertex(FVector3f(XB, -HalfB, Z), Up);
			const int32 B1 = Mesh.AddVertex(FVector3f(XB, HalfB, Z), Up);
			if (HalfA <= 0.f)
			{
				Mesh.AddTriangle(Inside, A0, B0, B1, Up);
			}
			else if (HalfB <= 0.f)
			{
				Mesh.AddTriangle(Inside, A0, B0, A1, Up);
			}
			else
			{
				Mesh.AddQuad(Inside, A0, B0, B1, A1, Up);
			}
		}

		// The decks over the bow (and the stern), level with the gunwale at their sides and cambered across.
		constexpr int32 Across = 4;
		auto DeckPoint = [&](int32 Ring, int32 Step)
		{
			const FVector2f Edge = Rings[Ring].Out[TopRow];
			const float Share = 2.f * Step / Across - 1.f;
			return FVector3f(Rings[Ring].X, Edge.X * Share, Edge.Y + Hull.Camber * (1.f - Share * Share));
		};
		auto DeckNormal = [&](int32 Ring, int32 Step)
		{
			const FVector3f Along = DeckPoint(FMath::Min(Ring + 1, Count - 1), Step) - DeckPoint(FMath::Max(Ring - 1, 0), Step);
			const FVector3f Sideways = DeckPoint(Ring, FMath::Min(Step + 1, Across)) - DeckPoint(Ring, FMath::Max(Step - 1, 0));
			return FVector3f::CrossProduct(Along, Sideways).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		};
		for (int32 Ring = 0; Ring + 1 < Count; ++Ring)
		{
			if (Rings[Ring].U < OpenTo && !(OpenFrom > 0.f && Rings[Ring + 1].U <= OpenFrom))
			{
				continue;
			}
			for (int32 Step = 0; Step < Across; ++Step)
			{
				const FVector3f NA = DeckNormal(Ring, Step);
				const FVector3f NB = DeckNormal(Ring + 1, Step);
				const FVector3f NC = DeckNormal(Ring + 1, Step + 1);
				const FVector3f ND = DeckNormal(Ring, Step + 1);
				const int32 A = Mesh.AddVertex(DeckPoint(Ring, Step), NA);
				const int32 B = Mesh.AddVertex(DeckPoint(Ring + 1, Step), NB);
				const int32 C = Mesh.AddVertex(DeckPoint(Ring + 1, Step + 1), NC);
				const int32 D = Mesh.AddVertex(DeckPoint(Ring, Step + 1), ND);
				Mesh.AddQuad(Inside, A, B, C, D, (NA + NB + NC + ND).GetSafeNormal(UE_SMALL_NUMBER, Up));
			}
		}
		// Under each deck's open edge a bulkhead from the keel up to the deck's underside (the deck's own facets, so they
		// meet exactly), from side to side of the inside, facing into the boat.
		auto Bulkhead = [&](int32 Ring, float Facing)
		{
			const FVector3f Edge = DeckPoint(Ring, Across);
			const FVector3f Inward = DeckPoint(Ring, Across - 1);
			const FVector3f InnerTop = Inner(Ring, Points - 1);
			const float Share = (Edge.Y - InnerTop.Y) / FMath::Max(Edge.Y - Inward.Y, 1.f);
			const FVector3f Shoulder(InnerTop.X, InnerTop.Y, FMath::Lerp(Edge.Z, Inward.Z, Share));
			TArray<FVector3f> Outline;
			for (int32 Row = Points - 1; Row >= 0; --Row)
			{
				Outline.Add(Mirror(Inner(Ring, Row), -1.f));
			}
			for (int32 Row = 1; Row < Points; ++Row)
			{
				Outline.Add(Inner(Ring, Row));
			}
			Outline.Add(Shoulder);
			for (int32 Step = Across - 1; Step >= 1; --Step)
			{
				Outline.Add(DeckPoint(Ring, Step));
			}
			Outline.Add(Mirror(Shoulder, -1.f));
			AddFan(Mesh, Inside, Outline, FVector3f(Facing, 0.f, 0.f));
		};
		Bulkhead(RingAt(OpenTo), -1.f);
		if (OpenFrom > 0.f)
		{
			Bulkhead(RingAt(OpenFrom), 1.f);
		}

		if (bTransom)
		{
			// The transom: outside in the hull's colour up to the band and the band across its top, inside a shell's
			// thickness in, and the cap between the gunwale's caps over the gap.
			const FVector3f Aft(-1.f, 0.f, 0.f);
			const int32 Highest = BandRow >= 0 ? BandRow : TopRow;
			TArray<FVector3f> Outline;
			for (int32 Row = Highest; Row >= 0; --Row)
			{
				Outline.Add(Mirror(Outer(0, Row), -1.f));
			}
			for (int32 Row = 1; Row <= Highest; ++Row)
			{
				Outline.Add(Outer(0, Row));
			}
			AddFan(Mesh, Outside, Outline, Aft);
			if (BandRow >= 0)
			{
				const int32 A = Mesh.AddVertex(Mirror(Outer(0, BandRow), -1.f), Aft);
				const int32 B = Mesh.AddVertex(Outer(0, BandRow), Aft);
				const int32 C = Mesh.AddVertex(Outer(0, TopRow), Aft);
				const int32 D = Mesh.AddVertex(Mirror(Outer(0, TopRow), -1.f), Aft);
				Mesh.AddQuad(Band, A, B, C, D, Aft);
			}
			const FVector3f In(Hull.Shell, 0.f, 0.f);
			Outline.Reset();
			for (int32 Row = Points - 1; Row >= 0; --Row)
			{
				Outline.Add(Mirror(Inner(0, Row), -1.f) + In);
			}
			for (int32 Row = 1; Row < Points; ++Row)
			{
				Outline.Add(Inner(0, Row) + In);
			}
			AddFan(Mesh, Inside, Outline, -Aft);
			const FVector3f Edge = Inner(0, Points - 1);
			const int32 A = Mesh.AddVertex(Mirror(Edge, -1.f), Up);
			const int32 B = Mesh.AddVertex(Edge, Up);
			const int32 C = Mesh.AddVertex(Edge + In, Up);
			const int32 D = Mesh.AddVertex(Mirror(Edge, -1.f) + In, Up);
			Mesh.AddQuad(Band, A, B, C, D, Up);
		}
	}
}

float IronveilMapArt::FBoatHull::HalfBeam(float U) const
{
	float Share;
	if (U < WidestAt)
	{
		const float S = (WidestAt - U) / WidestAt;
		// A transom keeps most of the width to the stern; a pointed stern closes as the bow does.
		Share = Transom > 0.f ? 1.f - (1.f - Transom) * FMath::Pow(S, 2.2f) : 1.f - FMath::Pow(S, SternFullness);
	}
	else
	{
		Share = 1.f - FMath::Pow((U - WidestAt) / (1.f - WidestAt), BowFullness);
	}
	// The stem (and a pointed stern's post) keeps a little thickness.
	return FMath::Max(Beam * 0.5f * Share, 2.f);
}

float IronveilMapArt::FBoatHull::Gunwale(float U) const
{
	const float Bow = U > LowestAt ? FMath::Pow((U - LowestAt) / (1.f - LowestAt), 2.2f) : 0.f;
	const float Stern = U < LowestAt ? FMath::Pow((LowestAt - U) / LowestAt, 2.2f) : 0.f;
	return Depth + SheerBow * Bow + SheerStern * Stern;
}

float IronveilMapArt::FBoatHull::Keel(float U) const
{
	// A sweep up over T (0 to 1): with a power a raked curve, else a quarter ellipse, upright at its head.
	auto Sweep = [](float T, float Power) { return Power > 0.f ? FMath::Pow(T, Power) : 1.f - FMath::Sqrt(FMath::Max(1.f - T * T, 0.f)); };
	if (U > ForefootFrom)
	{
		return (Gunwale(1.f) - StemDrop) * Sweep((U - ForefootFrom) / (1.f - ForefootFrom), StemPower);
	}
	if (U < AftfootTo)
	{
		return (Gunwale(0.f) - SternDrop) * Sweep((AftfootTo - U) / AftfootTo, 0.f);
	}
	return 0.f;
}

void IronveilMapArt::FBoatHull::SectionAt(float U, TArray<FVector2f>& Outside, TArray<FVector2f>& Inside) const
{
	const float Half = HalfBeam(U);
	const float Low = Keel(U);
	const float High = Gunwale(U);
	const int32 Count = Section.Num();
	Outside.Reset(Count);
	Inside.Reset(Count);
	for (const FVector2f& Share : Section)
	{
		Outside.Add(FVector2f(Half * Share.X, Low + (High - Low) * Share.Y));
	}
	// The inside a shell's thickness in from each face: each point moved in along the mean of its two faces' normals (at
	// the keel, the first face's and its mirror's), far enough that both faces stay that thick, at most twice it at a
	// sharp chine. The gunwale's inside lies straight in from its outside, so the cap over the shell lies flat.
	auto Normal = [&Outside](int32 Segment)
	{
		const FVector2f Along = Outside[Segment + 1] - Outside[Segment];
		return FVector2f(Along.Y, -Along.X).GetSafeNormal();
	};
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Index == Count - 1)
		{
			Inside.Add(FVector2f(FMath::Max(Outside[Index].X - Shell, 0.f), Outside[Index].Y));
			continue;
		}
		const FVector2f After = Normal(Index);
		const FVector2f Before = Index > 0 ? Normal(Index - 1) : FVector2f(-After.X, After.Y);
		const FVector2f Miter = (Before + After).GetSafeNormal();
		const float Reach = FMath::Min(Shell / FMath::Max(FVector2f::DotProduct(Miter, After), 0.5f), Shell * 2.f);
		const FVector2f Point = Outside[Index] - Miter * Reach;
		Inside.Add(FVector2f(FMath::Max(Point.X, 0.f), Point.Y));
	}
}

float IronveilMapArt::FBoatHull::InsideHalfWidth(float U, float Z) const
{
	TArray<FVector2f> Outside;
	TArray<FVector2f> Inside;
	SectionAt(U, Outside, Inside);
	if (Inside.Num() < 2 || Z < Inside[0].Y)
	{
		return 0.f;
	}
	for (int32 Index = 0; Index + 1 < Inside.Num(); ++Index)
	{
		const FVector2f& A = Inside[Index];
		const FVector2f& B = Inside[Index + 1];
		if (Z <= B.Y)
		{
			return B.Y > A.Y ? FMath::Lerp(A.X, B.X, (Z - A.Y) / (B.Y - A.Y)) : B.X;
		}
	}
	return Inside.Last().X;
}

const IronveilMapArt::FBoatHull& IronveilMapArt::BoatHull(EMapMesh Kind)
{
	// The passenger speedboat of the coast's ghats: a deep vee with hard chines, a raked bow rising a little and a wide
	// transom for its twin outboards; 8 m by 2.3 m.
	static const FBoatHull Speedboat = []
	{
		FBoatHull Hull;
		Hull.Length = 800.f;
		Hull.Beam = 230.f;
		Hull.Depth = 95.f;
		Hull.Draft = 30.f;
		Hull.Transom = 0.86f;
		Hull.WidestAt = 0.42f;
		Hull.BowFullness = 2.2f;
		Hull.LowestAt = 0.4f;
		Hull.SheerBow = 22.f;
		Hull.ForefootFrom = 0.5f;
		Hull.StemDrop = 6.f;
		Hull.StemPower = 2.6f;
		Hull.Section = { { 0.f, 0.f }, { 0.68f, 0.22f }, { 0.82f, 0.27f }, { 0.95f, 0.6f }, { 1.f, 1.f } };
		Hull.SmoothFrom = 3;
		Hull.Band = 16.f;
		Hull.Shell = 4.f;
		Hull.FloorHeight = 40.f;
		Hull.DeckFrom = 0.76f;
		Hull.Camber = 5.f;
		return Hull;
	}();
	// The wooden engine boat that carries passengers and cargo along the coast: a round bilge, a high sweeping bow with
	// an upright stem head, a narrow transom for its rudder; 10 m by 2.6 m.
	static const FBoatHull EngineBoat = []
	{
		FBoatHull Hull;
		Hull.Length = 1000.f;
		Hull.Beam = 260.f;
		Hull.Depth = 115.f;
		Hull.Draft = 40.f;
		Hull.Transom = 0.5f;
		Hull.WidestAt = 0.48f;
		Hull.BowFullness = 2.4f;
		Hull.LowestAt = 0.45f;
		Hull.SheerBow = 75.f;
		Hull.SheerStern = 28.f;
		Hull.ForefootFrom = 0.62f;
		Hull.StemDrop = 30.f;
		Hull.Section = { { 0.f, 0.f }, { 0.36f, 0.03f }, { 0.66f, 0.12f }, { 0.86f, 0.3f }, { 0.96f, 0.58f }, { 1.f, 1.f } };
		Hull.SmoothFrom = 0;
		Hull.Band = 22.f;
		Hull.Shell = 6.f;
		Hull.FloorHeight = 50.f;
		Hull.DeckFrom = 0.82f;
		Hull.Camber = 6.f;
		return Hull;
	}();
	// The country boat of the rivers: long and narrow on a round bilge, both its ends sweeping up high to a point; 9 m
	// by 1.9 m.
	static const FBoatHull CountryBoat = []
	{
		FBoatHull Hull;
		Hull.Length = 900.f;
		Hull.Beam = 190.f;
		Hull.Depth = 75.f;
		Hull.Draft = 22.f;
		Hull.Transom = 0.f;
		Hull.WidestAt = 0.5f;
		Hull.BowFullness = 2.f;
		Hull.SternFullness = 2.f;
		Hull.LowestAt = 0.5f;
		Hull.SheerBow = 95.f;
		Hull.SheerStern = 80.f;
		Hull.ForefootFrom = 0.68f;
		Hull.StemDrop = 8.f;
		Hull.AftfootTo = 0.32f;
		Hull.SternDrop = 8.f;
		Hull.Section = { { 0.f, 0.f }, { 0.42f, 0.04f }, { 0.74f, 0.16f }, { 0.91f, 0.38f }, { 0.98f, 0.66f }, { 1.f, 1.f } };
		Hull.SmoothFrom = 0;
		Hull.Band = 0.f;
		Hull.Shell = 5.f;
		Hull.FloorHeight = 30.f;
		Hull.DeckFrom = 0.86f;
		Hull.AftDeckTo = 0.14f;
		Hull.Camber = 3.f;
		return Hull;
	}();
	switch (Kind)
	{
	case EMapMesh::EngineBoat:
		return EngineBoat;
	case EMapMesh::CountryBoat:
		return CountryBoat;
	default:
		return Speedboat;
	}
}

UTexture2D* IronveilMapArt::SaveTexture(const FString& Name, int32 Size, const TArray<FLinearColor>& Pixels, bool bSRGB, bool bNormalMap, bool bWrap)
{
	UPackage* Package = IronveilEditorAssets::MakeFreshPackage(ArtRoot / Name, FPackageName::GetAssetPackageExtension());
	if (!Package || Pixels.Num() != Size * Size)
	{
		return nullptr;
	}
	TArray<FColor> Bytes;
	Bytes.SetNumUninitialized(Pixels.Num());
	for (int32 Index = 0; Index < Pixels.Num(); ++Index)
	{
		Bytes[Index] = Pixels[Index].ToFColor(bSRGB);
	}
	UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
	Texture->PreEditChange(nullptr);
	Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
	Texture->SRGB = bSRGB;
	Texture->CompressionSettings = bNormalMap ? TC_Normalmap : TC_Default;
	Texture->LODGroup = bNormalMap ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
	Texture->AddressX = bWrap ? TA_Wrap : TA_Clamp;
	Texture->AddressY = bWrap ? TA_Wrap : TA_Clamp;
	Texture->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
}

FIronveilMaterialPin IronveilMapArt::DryHillsideWeight(FIronveilMaterialGraph& Graph, const FIronveilMaterialPin& Noise)
{
	using FPin = FIronveilMaterialPin;
	// World X runs north (the map's Y), world Y east (its X).
	const FVector2D Center = FIronveilMapGeography::MapToWorld2D(IronveilMapLayout::DryHillsideCenter);
	const FVector2D Half = FVector2D(IronveilMapLayout::DryHillsideHalf.Y, IronveilMapLayout::DryHillsideHalf.X) * 100.0;
	auto Pair = [&Graph](double A, double B) { return Graph.Append(Graph.Scalar(static_cast<float>(A)), Graph.Scalar(static_cast<float>(B))); };
	const FPin Offset = Graph.Div(Graph.Sub(Graph.Mask(Graph.WorldPosition(), true, true), Pair(Center.X, Center.Y)), Pair(Half.X, Half.Y));
	const FPin Reach = Graph.Dot(Offset, Offset);
	return Graph.Saturate(Graph.Add(Graph.Mul(Graph.OneMinus(Reach), Graph.Scalar(2.f)), Graph.Mul(Graph.Sub(Noise, Graph.Scalar(0.5f)), Graph.Scalar(0.8f))));
}

UMaterialInterface* IronveilMapArt::MakeGroundDetailInstance(UMaterialInterface* TerrainDetail, UTexture2D* Detail, const FBox2D& Area, const FString& PackageName)
{
	UPackage* Package = TerrainDetail && Detail ? IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension()) : nullptr;
	if (!Package)
	{
		return nullptr;
	}
	const FVector2D Origin = FIronveilMapGeography::MapToWorld2D(Area.Min);
	UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *FPackageName::GetShortName(PackageName), RF_Public | RF_Standalone);
	Instance->SetParentEditorOnly(TerrainDetail);
	Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TerrainGroundDetail), Detail);
	const FString MixName = Detail->GetName() + IronveilMapGround::MixSuffix;
	if (UTexture2D* const Mix = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s%s.%s"), *Detail->GetPackage()->GetName(), IronveilMapGround::MixSuffix, *MixName), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(IronveilMapGround::TerrainGroundMix), Mix);
	}
	if (IronveilMapGround::bPaintedNoise && ArtRoot == SliceArtRoot)
	{
		// Without it the ground would read the empty default, one flat grey: better no map than that one.
		UTexture2D* const Noise = IronveilMapGround::PaintNoise(Area);
		if (!Noise)
		{
			return nullptr;
		}
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(IronveilMapGround::TerrainGroundNoise), Noise);
	}
	Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TerrainDetailOriginX), static_cast<float>(Origin.X));
	Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TerrainDetailOriginY), static_cast<float>(Origin.Y));
	Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TerrainDetailSize), static_cast<float>(Area.GetSize().GetMax() * 100.0));
	Instance->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
}

UMaterialInterface* IronveilMapArt::MakeTerrainInstance(UMaterialInterface* Terrain, const FString& Name, float WaterLevel)
{
	UPackage* Package = Terrain ? IronveilEditorAssets::MakeFreshPackage(ArtRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
	if (!Package)
	{
		return nullptr;
	}
	UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
	Instance->SetParentEditorOnly(Terrain);
	Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TerrainWaterLevel), WaterLevel);
	Instance->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
}

bool IronveilMapArt::Build(UTexture2D* WaterMask, float MapWorldSize, const FVector2D& MapWorldMin, FLibrary& Out)
{
	constexpr int32 Size = 512;
	UTexture2D* Grass = SaveTexture(TEXT("T_BD_Grass"), Size, Draw(Size, GrassPixel), true, false, true);
	UTexture2D* Dirt = SaveTexture(TEXT("T_BD_Dirt"), Size, Draw(Size, DirtPixel), true, false, true);
	UTexture2D* Sand = SaveTexture(TEXT("T_BD_Sand"), Size, Draw(Size, SandPixel), true, false, true);
	UTexture2D* Mud = SaveTexture(TEXT("T_BD_Mud"), Size, Draw(Size, MudPixel), true, false, true);
	UTexture2D* Field = SaveTexture(TEXT("T_BD_Paddy"), Size, Draw(Size, FieldPixel), true, false, true);
	UTexture2D* Brick = SaveTexture(TEXT("T_BD_Brick"), Size, Draw(Size, BrickPixel), true, false, true);
	UTexture2D* Plaster = SaveTexture(TEXT("T_BD_Plaster"), Size, Draw(Size, PlasterPixel), true, false, true);
	UTexture2D* Concrete = SaveTexture(TEXT("T_BD_Concrete"), Size, Draw(Size, ConcretePixel), true, false, true);
	UTexture2D* Granite = SaveTexture(TEXT("T_BD_Granite"), Size, Draw(Size, GranitePixel), true, false, true);
	UTexture2D* Tin = SaveTexture(TEXT("T_BD_Tin"), Size, Draw(Size, TinPixel), true, false, true);
	UTexture2D* Rust = SaveTexture(TEXT("T_BD_Rust"), Size, Draw(Size, RustPixel), true, false, true);
	UTexture2D* DrawnWood = SaveTexture(TEXT("T_BD_Wood"), Size, Draw(Size, WoodPixel), true, false, true);
	UTexture2D* Veneer = SaveTexture(TEXT("T_BD_Veneer"), Size, Draw(Size, VeneerPixel), true, false, true);
	UTexture2D* Asphalt = SaveTexture(TEXT("T_BD_Asphalt"), Size, Draw(Size, AsphaltPixel), true, false, true);
	UTexture2D* Container = SaveTexture(TEXT("T_BD_Container"), Size, Draw(Size, ContainerPixel), true, false, true);
	UTexture2D* Straw = SaveTexture(TEXT("T_BD_Straw"), Size, Draw(Size, StrawPixel), true, false, true);
	UTexture2D* RoofTile = SaveTexture(TEXT("T_BD_RoofTile"), Size, Draw(Size, [](float U, float V) { return RoofTilePixel(U, V, false); }), true, false, true);
	UTexture2D* RoofTileTurned = SaveTexture(TEXT("T_BD_RoofTileTurned"), Size, Draw(Size, [](float U, float V) { return RoofTilePixel(U, V, true); }), true, false, true);
	UTexture2D* Slate = SaveTexture(TEXT("T_BD_Slate"), Size, Draw(Size, [](float U, float V) { return SlatePixel(U, V, false); }), true, false, true);
	UTexture2D* SlateTurned = SaveTexture(TEXT("T_BD_SlateTurned"), Size, Draw(Size, [](float U, float V) { return SlatePixel(U, V, true); }), true, false, true);
	UTexture2D* TileCourse = SaveTexture(TEXT("T_BD_TileCourse"), Size, Draw(Size, TileCoursePixel), true, false, true);
	UTexture2D* SlateCourse = SaveTexture(TEXT("T_BD_SlateCourse"), Size, Draw(Size, SlateCoursePixel), true, false, true);
	UTexture2D* ClayRidge = SaveTexture(TEXT("T_BD_RidgeClay"), Size, Draw(Size, [](float U, float V) { return RidgePixel(U, V, false); }), true, false, true);
	UTexture2D* SlateRidge = SaveTexture(TEXT("T_BD_RidgeSlate"), Size, Draw(Size, [](float U, float V) { return RidgePixel(U, V, true); }), true, false, true);
	UTexture2D* TinSheet = SaveTexture(TEXT("T_BD_TinSheet"), Size, Draw(Size, TinSheetPixel), true, false, true);
	UTexture2D* Boards = SaveTexture(TEXT("T_BD_FloorBoards"), Size, Draw(Size, BoardsPixel), true, false, true);
	UTexture2D* Quarry = SaveTexture(TEXT("T_BD_FloorQuarry"), Size, Draw(Size, TilesPixel), true, false, true);
	UTexture2D* TerrazzoChips = SaveTexture(TEXT("T_BD_Terrazzo"), Size, Draw(Size, TerrazzoPixel), true, false, true);
	UTexture2D* Batten = SaveTexture(TEXT("T_BD_Batten"), Size, Draw(Size, BattenPixel), true, false, true);
	UTexture2D* Weave = SaveTexture(TEXT("T_BD_Weave"), Size, Draw(Size, WeavePixel), true, false, true);
	UTexture2D* MudPlaster = SaveTexture(TEXT("T_BD_MudPlaster"), Size, Draw(Size, MudPlasterPixel), true, false, true);
	UTexture2D* Pavers = SaveTexture(TEXT("T_BD_Pavers"), Size, Draw(Size, PaversPixel), true, false, true);
	UTexture2D* Macro = SaveTexture(TEXT("T_BD_Macro"), 256, Draw(256, MacroPixel), false, false, true);
	UTexture2D* WaterNormals = SaveTexture(TEXT("T_BD_WaterNormal"), 512, DrawWaterNormals(512), false, true, true);
	UTexture2D* RoadLines = SaveTexture(TEXT("T_BD_RoadLines"), 256, Draw(256, RoadLinesPixel), false, false, true);
	UTexture2D* LocalLines = SaveTexture(TEXT("T_BD_RoadLocal"), 256, Draw(256, LocalRoadPixel), false, false, true);
	UTexture2D* RoadRepairs = SaveTexture(TEXT("T_BD_RoadRepairs"), 1024, Draw(1024, RoadRepairPixel), false, false, true);
	UTexture2D* TrackMask = SaveTexture(TEXT("T_BD_TrackMask"), 256, Draw(256, TrackPixel), false, false, true);
	UTexture2D* PathMask = SaveTexture(TEXT("T_BD_PathMask"), 256, Draw(256, PathPixel), false, false, true);
	const bool bTextures = Grass && Dirt && Sand && Mud && Field && Brick && Plaster && Concrete && Tin && Rust && DrawnWood && Veneer && Asphalt && Container && Macro && WaterNormals
		&& RoadLines && LocalLines && RoadRepairs && TrackMask && PathMask && RoofTile && RoofTileTurned && Slate && SlateTurned && Straw && TileCourse && SlateCourse && ClayRidge && SlateRidge && TinSheet
		&& Boards && Quarry && TerrazzoChips && Batten && Weave && MudPlaster;
	if (!bTextures || !WaterMask)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta art: a texture could not be made."));
		return false;
	}

	// Photographs where the project has them (IronveilMapPhotos), each with a drawn texture standing in otherwise.
	auto Photo = [](const TCHAR* Source, const TCHAR* Saved, int32 MaxSize, bool bNormalMap, UTexture2D* StandIn)
	{
		UTexture2D* Texture = IronveilMapPhotos::Import(Source, Saved, MaxSize, bNormalMap);
		return Texture ? Texture : StandIn;
	};
	FTerrainLayers Ground;
	Ground.Grass = Photo(TEXT("T_Ground_Grass_D"), TEXT("T_BD_Photo_Grass"), 1024, false, Grass);
	Ground.GrassNormal = Photo(TEXT("T_Ground_Grass_N"), TEXT("T_BD_Photo_GrassNormal"), 512, true, nullptr);
	Ground.Moss = Photo(TEXT("T_ground_Moss_D"), TEXT("T_BD_Photo_Moss"), 1024, false, Grass);
	Ground.Dirt = Photo(TEXT("T_Ground_Gravel_D"), TEXT("T_BD_Photo_Gravel"), 1024, false, Dirt);
	Ground.DirtNormal = Photo(TEXT("T_Ground_Gravel_N"), TEXT("T_BD_Photo_GravelNormal"), 512, true, nullptr);
	Ground.Rock = Photo(TEXT("T_Rock_Slate_D"), TEXT("T_BD_Photo_Rock"), 1024, false, Concrete);
	Ground.RockNormal = Photo(TEXT("T_Rock_Slate_N"), TEXT("T_BD_Photo_RockNormal"), 512, true, nullptr);
	Ground.Sand = Sand;
	Ground.Mud = Mud;
	Ground.Field = Field;
	Ground.Macro = Macro;
	UTexture2D* PhotoBrick = Photo(TEXT("T_Brick_Clay_Old_D"), TEXT("T_BD_Photo_Brick"), 1024, false, Brick);
	UTexture2D* PhotoConcrete = Photo(TEXT("T_Concrete_Poured_D"), TEXT("T_BD_Photo_Concrete"), 1024, false, Concrete);
	UTexture2D* PhotoGrime = Photo(TEXT("T_Concrete_Grime_D"), TEXT("T_BD_Photo_Grime"), 1024, false, Concrete);
	UTexture2D* PhotoWood = Photo(TEXT("T_Wood_Pine_D"), TEXT("T_BD_Photo_Wood"), 1024, false, DrawnWood);
	UTexture2D* PhotoSteel = Photo(TEXT("T_Metal_Steel_D"), TEXT("T_BD_Photo_Steel"), 512, false, Concrete);
	UTexture2D* PhotoStone = Photo(TEXT("T_Brick_Cut_Stone_D"), TEXT("T_BD_Photo_Stone"), 1024, false, Brick);
	UTexture2D* PhotoCobble = Photo(TEXT("T_CobbleStone_Smooth_D"), TEXT("T_BD_Photo_Cobble"), 1024, false, Concrete);

	// CC0 photographs (ambientCG, kept under Local\Sources\CC0; the slice plan's decision 7, 2026-12-21) over the drawn
	// patterns and the Starter Content's: each scaled to the average of the texture it takes over from, so every look's
	// tint keeps its meaning and the photograph brings real surface detail and its own relief. Where a set is neither on
	// this machine nor saved in the project, the texture it would take over from stays, with its own relief.
	struct FPhotoSet
	{
		UTexture2D* Color = nullptr;
		UTexture2D* Normal = nullptr;
	};
	const FString CC0Folder = FPaths::ProjectDir() / TEXT("Local/Sources/CC0/ambientCG");
	// What is left of a match the import could not make whole (a dark photograph is lifted at most fourfold, so its
	// brightest grains keep their detail): made up in the tint of each look that uses the photograph.
	TMap<UTexture2D*, FLinearColor> TintFix;
	// SharedNormal: a set used twice (two looks from one photograph) imports its relief once.
	auto CC0 = [&CC0Folder, &TintFix](const TCHAR* SetName, const TCHAR* Name, UTexture2D* Replaces, UTexture2D* SharedNormal = nullptr)
	{
		const TOptional<FLinearColor> Mean = IronveilMapPhotos::MeanColor(Replaces);
		const FString Folder = CC0Folder / SetName;
		FPhotoSet Result;
		Result.Color = IronveilMapPhotos::ImportFile(Folder / FString::Printf(TEXT("%s_2K-JPG_Color.jpg"), SetName), *FString::Printf(TEXT("T_BD_CC0_%s"), Name), 1024,
			IronveilMapPhotos::EUse::Color, Mean.IsSet() ? &Mean.GetValue() : nullptr);
		if (!Result.Color)
		{
			return FPhotoSet{ Replaces, nullptr };
		}
		const TOptional<FLinearColor> Got = IronveilMapPhotos::MeanColor(Result.Color);
		if (Mean.IsSet() && Got.IsSet())
		{
			auto Ratio = [](float Want, float Have) { return FMath::Clamp(Want / FMath::Max(Have, 1.e-3f), 0.5f, 3.f); };
			const FLinearColor Fix(Ratio(Mean->R, Got->R), Ratio(Mean->G, Got->G), Ratio(Mean->B, Got->B), 1.f);
			if (FMath::Max3(FMath::Abs(Fix.R - 1.f), FMath::Abs(Fix.G - 1.f), FMath::Abs(Fix.B - 1.f)) > 0.03f)
			{
				TintFix.Add(Result.Color, Fix);
			}
		}
		Result.Normal = SharedNormal ? SharedNormal
			: IronveilMapPhotos::ImportFile(Folder / FString::Printf(TEXT("%s_2K-JPG_NormalDX.jpg"), SetName), *FString::Printf(TEXT("T_BD_CC0_%sNormal"), Name),
				1024, IronveilMapPhotos::EUse::Normal);
		return Result;
	};
	// The ground: lawn, earth, the gravel look (matched to the gravel photograph the earth used to be), rock faces.
	const FPhotoSet GrassPhoto = CC0(TEXT("Grass004"), TEXT("Grass"), Ground.Grass);
	const FPhotoSet GravelPhoto = CC0(TEXT("Gravel022"), TEXT("Gravel"), Ground.Dirt);
	const FPhotoSet EarthPhoto = CC0(TEXT("Ground106"), TEXT("Earth"), Ground.Dirt);
	const FPhotoSet RockFacePhoto = CC0(TEXT("Rock030"), TEXT("RockFace"), Ground.Rock);
	UTexture2D* const GravelNormal = GravelPhoto.Normal ? GravelPhoto.Normal : Ground.DirtNormal;
	Ground.Grass = GrassPhoto.Color;
	Ground.GrassNormal = GrassPhoto.Normal ? GrassPhoto.Normal : Ground.GrassNormal;
	Ground.Dirt = EarthPhoto.Color;
	Ground.DirtNormal = EarthPhoto.Normal ? EarthPhoto.Normal : Ground.DirtNormal;
	Ground.Rock = RockFacePhoto.Color;
	Ground.RockNormal = RockFacePhoto.Normal ? RockFacePhoto.Normal : Ground.RockNormal;
	// The buildings and the things about them. Bricks, both concretes and the render (plaster looks only: canvas, sacks
	// and film keep the drawn plaster's plain weave); corrugated steel for the tin walls and, ribs every 20 cm, the
	// cladding; rust, granite, floor boards, weathered boards, asphalt and leaf litter.
	const FPhotoSet BrickPhoto = CC0(TEXT("Bricks105"), TEXT("Brick"), PhotoBrick);
	const FPhotoSet PouredPhoto = CC0(TEXT("Concrete040"), TEXT("ConcretePoured"), PhotoConcrete);
	const FPhotoSet WeatheredPhoto = CC0(TEXT("Concrete042A"), TEXT("ConcreteWeathered"), PhotoGrime);
	const FPhotoSet RenderPhoto = CC0(TEXT("PaintedPlaster017"), TEXT("Render"), Plaster);
	const FPhotoSet TinPhoto = CC0(TEXT("CorrugatedSteel005"), TEXT("Tin"), Tin);
	const FPhotoSet RustPhoto = CC0(TEXT("Rust009"), TEXT("Rust"), Rust);
	const FPhotoSet GranitePhoto = CC0(TEXT("Rock030"), TEXT("Rock"), Granite, RockFacePhoto.Normal);
	const FPhotoSet FloorPhoto = CC0(TEXT("Planks037A"), TEXT("FloorBoards"), Boards);
	const FPhotoSet AsphaltPhoto = CC0(TEXT("Asphalt031"), TEXT("Asphalt"), Asphalt);
	PhotoBrick = BrickPhoto.Color;
	PhotoConcrete = PouredPhoto.Color;
	PhotoGrime = WeatheredPhoto.Color;
	UTexture2D* const Render = RenderPhoto.Color;
	Tin = TinPhoto.Color;
	Rust = RustPhoto.Color;
	Granite = GranitePhoto.Color;
	Boards = FloorPhoto.Color;
	Asphalt = AsphaltPhoto.Color;

	// A flat normal map, for the surfaces whose pattern has no relief (below).
	TArray<FLinearColor> FlatPixels;
	FlatPixels.Init(FLinearColor(0.5f, 0.5f, 1.f, 1.f), 16);
	UTexture2D* FlatBumps = SaveTexture(TEXT("T_BD_FlatNormal"), 4, FlatPixels, false, true, true);
	if (!FlatBumps)
	{
		return false;
	}
	// Leaf litter, for its surface and for a small map's wood floor.
	UTexture2D* LeafLitter = SaveTexture(TEXT("T_BD_LeafLitter"), Size, Draw(Size, LeafLitterPixel), true, false, true);
	if (!LeafLitter)
	{
		return false;
	}
	const FPhotoSet LitterPhoto = CC0(TEXT("ScatteredLeaves009"), TEXT("LeafLitter"), LeafLitter);
	LeafLitter = LitterPhoto.Color;
	Ground.Litter = LeafLitter;
	UMaterial* Surface = MakeSurfaceMaterial(Plaster, FlatBumps, Macro);
	Out.Terrain = MakeTerrainMaterial(Ground);
	// No wear anywhere: the detail terrain's ground texture until a small map gives its instance its own.
	TArray<FLinearColor> NoWearPixels;
	NoWearPixels.Init(FLinearColor::Black, 16);
	UTexture2D* NoWear = SaveTexture(TEXT("T_BD_NoGroundDetail"), 4, NoWearPixels, false, false, false);
	Out.TerrainDetail = ArtRoot == SliceArtRoot ? IronveilMapGround::BuildTerrainMaterial(Macro, NoWear) : MakeTerrainMaterial(Ground, NoWear);
	Out.Foliage = MakeFoliageMaterial(Macro);
	Out.Water = MakeWaterMaterial(WaterNormals, WaterMask, MapWorldSize, MapWorldMin);
	// The asphalt's aggregate, 3 mm proud (NormalsFromShade), for the roads and the surfaces.
	UTexture2D* AsphaltBumps = AsphaltPhoto.Normal ? AsphaltPhoto.Normal
		: SaveTexture(TEXT("T_BD_AsphaltNormal"), Size, NormalsFromShade(Draw(Size, AsphaltPixel), Size, 400.f, 0.3f), false, true, true);
	if (!AsphaltBumps)
	{
		return false;
	}
	Out.Road = MakePavedRoadMaterial(TEXT("M_BD_RoadPaved"), Asphalt, AsphaltBumps, RoadLines, RoadRepairs, Macro, FLinearColor::White, -0.1f);
	Out.LocalRoad = MakePavedRoadMaterial(TEXT("M_BD_RoadLocal"), Asphalt, AsphaltBumps, LocalLines, RoadRepairs, Macro, FLinearColor(1.12f, 1.1f, 1.06f), 0.15f);
	Out.DirtRoad = MakeTrackMaterial(TEXT("M_BD_RoadTrack"), Ground.Dirt, Ground.Grass, TrackMask, Macro);
	Out.Path = MakeTrackMaterial(TEXT("M_BD_Path"), Ground.Dirt, Ground.Grass, PathMask, Macro);
	if (!Surface || !Out.Terrain || !Out.TerrainDetail || !Out.Foliage || !Out.Water || !Out.Road || !Out.LocalRoad || !Out.DirtRoad || !Out.Path)
	{
		return false;
	}
	// The sky's big white clouds (2026-12-21, the owner's gameplay reference) on a dome, so phones, which draw no
	// volumetric clouds, show the same sky as PC: photographed cumulus (slice reviews 4 to 6, 2026-12-22: the drawn dome
	// read as thin streaks), or drawn ones with a side-on band round the horizon where the project has no panorama.
	UTexture2D* PhotoClouds = IronveilMapPhotos::ImportFile(FPaths::ProjectDir() / SkyCloudsFile, TEXT("T_BD_Photo_SkyClouds"), SkyCloudsWidth, IronveilMapPhotos::EUse::Sky);
	if (UMaterial* SkyClouds = PhotoClouds ? MakeSkyCloudMaterial(PhotoClouds) : nullptr)
	{
		Out.CloudDome = BuildSkyDome(SkyClouds);
	}
	else
	{
		UTexture2D* Clouds = SaveTexture(TEXT("T_BD_Clouds"), 1024, Draw(1024, CloudPixel), true, false, true);
		UMaterial* CloudMaterial = Clouds ? MakeCloudMaterial(Clouds) : nullptr;
		Out.CloudDome = CloudMaterial ? BuildCloudDome(CloudMaterial) : nullptr;
		UTexture2D* CloudBand = SaveTexture(TEXT("T_BD_CloudBand"), 1024, Draw(1024, CloudBandPixel), true, false, true);
		UMaterial* CloudBandMaterial = CloudBand ? MakeCloudBandMaterial(CloudBand) : nullptr;
		Out.CloudBand = CloudBandMaterial ? BuildCloudBand(CloudBandMaterial) : nullptr;
		if (!Out.CloudBand)
		{
			return false;
		}
	}
	// The far shore's hills round the horizon (the reference's hazy hills under big cumulus).
	UMaterial* FarHillsMaterial = MakeFarHillsMaterial();
	Out.FarHills = FarHillsMaterial ? BuildFarHills(FarHillsMaterial) : nullptr;
	if (!Out.CloudDome || !Out.FarHills)
	{
		return false;
	}
	UTexture2D* ChainLinkWire = SaveTexture(TEXT("T_BD_ChainLink"), 256, Draw(256, ChainLinkPixel), true, false, true);
	UMaterial* ChainLink = ChainLinkWire ? MakeChainLinkMaterial(ChainLinkWire) : nullptr;
	Out.ChainLink = ChainLink;
	if (!Out.ChainLink)
	{
		return false;
	}
	UTexture2D* Steelwork = SaveTexture(TEXT("T_BD_Skyline"), 1024, Draw(1024, SkylinePixel), true, false, true);
	Out.Skyline = Steelwork ? MakeSkylineMaterial(Steelwork) : nullptr;
	if (!Out.Skyline)
	{
		return false;
	}
	UTexture2D* Shutter = SaveTexture(TEXT("T_BD_Shutter"), Size, Draw(Size, ShutterPixel), true, false, true);
	UTexture2D* WeatheredWood = SaveTexture(TEXT("T_BD_WeatheredWood"), Size, Draw(Size, WeatheredWoodPixel), true, false, true);
	UTexture2D* Cladding = SaveTexture(TEXT("T_BD_Cladding"), Size, Draw(Size, CladdingPixel), true, false, true);
	UTexture2D* PoolTiles = SaveTexture(TEXT("T_BD_PoolTiles"), Size, Draw(Size, PoolTilesPixel), true, false, true);
	if (!Shutter || !WeatheredWood || !Cladding || !PoolTiles)
	{
		return false;
	}
	const FPhotoSet BoardPhoto = CC0(TEXT("Planks023A"), TEXT("BoardsWeathered"), WeatheredWood);
	const FPhotoSet CladdingPhoto = CC0(TEXT("CorrugatedSteel005"), TEXT("Cladding"), Cladding, TinPhoto.Normal);
	WeatheredWood = BoardPhoto.Color;
	Cladding = CladdingPhoto.Color;

	// Relief for the surfaces (2026-12-21 look-and-feel audit 1): a normal map beside each drawn pattern, from the same
	// painter (NormalsFromShade: TileCm the width it covers, DepthCm its relief), and the Starter Content's own beside
	// each photograph; the flat one where a surface has none.
	auto Relief = [&](const TCHAR* Name, FPixelFunction Pixel, float TileCm, float DepthCm)
	{
		return SaveTexture(Name, Size, NormalsFromShade(Draw(Size, Pixel), Size, TileCm, DepthCm), false, true, true);
	};
	TMap<UTexture2D*, UTexture2D*> BumpsOf;
	// Each photograph's own relief where it has one; else the drawn pattern's.
	auto PhotoBumps = [](const FPhotoSet& Set, TFunctionRef<UTexture2D*()> Drawn) { return Set.Normal ? Set.Normal : Drawn(); };
	UTexture2D* const PlasterBumps = Relief(TEXT("T_BD_PlasterNormal"), PlasterPixel, 200.f, 0.3f);
	BumpsOf.Add(Plaster, PlasterBumps);
	BumpsOf.Add(Render, RenderPhoto.Normal ? RenderPhoto.Normal : PlasterBumps);
	BumpsOf.Add(Concrete, Relief(TEXT("T_BD_ConcreteNormal"), ConcretePixel, 200.f, 0.2f));
	BumpsOf.Add(Granite, PhotoBumps(GranitePhoto, [&] { return Relief(TEXT("T_BD_GraniteNormal"), GranitePixel, 200.f, 0.8f); }));
	// Corrugation about 1.5 cm deep, a container's and a warehouse's ribs about 2 cm.
	BumpsOf.Add(Tin, PhotoBumps(TinPhoto, [&] { return Relief(TEXT("T_BD_TinNormal"), TinPixel, 100.f, 1.5f); }));
	BumpsOf.Add(Shutter, Relief(TEXT("T_BD_ShutterNormal"), ShutterPixel, 100.f, 1.2f));
	BumpsOf.Add(Cladding, PhotoBumps(CladdingPhoto, [&] { return Relief(TEXT("T_BD_CladdingNormal"), CladdingPixel, 100.f, 1.5f); }));
	BumpsOf.Add(Container, Relief(TEXT("T_BD_ContainerNormal"), ContainerPixel, 200.f, 2.f));
	BumpsOf.Add(Rust, PhotoBumps(RustPhoto, [&] { return Relief(TEXT("T_BD_RustNormal"), RustPixel, 400.f, 0.4f); }));
	BumpsOf.Add(RoofTile, Relief(TEXT("T_BD_RoofTileNormal"), [](float U, float V) { return RoofTilePixel(U, V, false); }, 110.f, 1.5f));
	BumpsOf.Add(RoofTileTurned, Relief(TEXT("T_BD_RoofTileTurnedNormal"), [](float U, float V) { return RoofTilePixel(U, V, true); }, 110.f, 1.5f));
	BumpsOf.Add(Slate, Relief(TEXT("T_BD_SlateNormal"), [](float U, float V) { return SlatePixel(U, V, false); }, 120.f, 1.f));
	BumpsOf.Add(SlateTurned, Relief(TEXT("T_BD_SlateTurnedNormal"), [](float U, float V) { return SlatePixel(U, V, true); }, 120.f, 1.f));
	BumpsOf.Add(Straw, Relief(TEXT("T_BD_StrawNormal"), StrawPixel, 160.f, 1.f));
	BumpsOf.Add(Veneer, Relief(TEXT("T_BD_VeneerNormal"), VeneerPixel, 100.f, 0.1f));
	BumpsOf.Add(Boards, PhotoBumps(FloorPhoto, [&] { return Relief(TEXT("T_BD_FloorBoardsNormal"), BoardsPixel, 100.f, 0.4f); }));
	BumpsOf.Add(Quarry, Relief(TEXT("T_BD_FloorQuarryNormal"), TilesPixel, 100.f, 0.4f));
	BumpsOf.Add(TerrazzoChips, Relief(TEXT("T_BD_TerrazzoNormal"), TerrazzoPixel, 100.f, 0.1f));
	BumpsOf.Add(Batten, Relief(TEXT("T_BD_BattenNormal"), BattenPixel, 200.f, 1.5f));
	BumpsOf.Add(Weave, Relief(TEXT("T_BD_WeaveNormal"), WeavePixel, 100.f, 0.8f));
	BumpsOf.Add(MudPlaster, Relief(TEXT("T_BD_MudPlasterNormal"), MudPlasterPixel, 200.f, 0.6f));
	BumpsOf.Add(Pavers, Relief(TEXT("T_BD_PaversNormal"), PaversPixel, 160.f, 0.6f));
	BumpsOf.Add(WeatheredWood, PhotoBumps(BoardPhoto, [&] { return Relief(TEXT("T_BD_WeatheredWoodNormal"), WeatheredWoodPixel, 120.f, 0.4f); }));
	BumpsOf.Add(PoolTiles, Relief(TEXT("T_BD_PoolTilesNormal"), PoolTilesPixel, 100.f, 0.25f));
	BumpsOf.Add(LeafLitter, PhotoBumps(LitterPhoto, [&] { return Relief(TEXT("T_BD_LeafLitterNormal"), LeafLitterPixel, 100.f, 0.6f); }));
	BumpsOf.Add(Asphalt, AsphaltBumps);
	// The weathered concrete photograph has no normal map of its own: the poured one's pores and pits stand in.
	UTexture2D* PouredBumps = Photo(TEXT("T_Concrete_Poured_N"), TEXT("T_BD_Photo_ConcreteNormal"), 512, true, nullptr);
	BumpsOf.Add(PhotoConcrete, PouredPhoto.Normal ? PouredPhoto.Normal : PouredBumps);
	BumpsOf.Add(PhotoGrime, WeatheredPhoto.Normal ? WeatheredPhoto.Normal : PouredBumps);
	BumpsOf.Add(PhotoBrick, BrickPhoto.Normal ? BrickPhoto.Normal : Photo(TEXT("T_Brick_Clay_Old_N"), TEXT("T_BD_Photo_BrickNormal"), 512, true, nullptr));
	BumpsOf.Add(GravelPhoto.Color, GravelNormal);
	BumpsOf.Add(PhotoWood, Photo(TEXT("T_Wood_Pine_N"), TEXT("T_BD_Photo_WoodNormal"), 512, true, nullptr));
	BumpsOf.Add(PhotoSteel, Photo(TEXT("T_Metal_Steel_N"), TEXT("T_BD_Photo_SteelNormal"), 512, true, nullptr));
	BumpsOf.Add(PhotoStone, Photo(TEXT("T_Brick_Cut_Stone_N"), TEXT("T_BD_Photo_StoneNormal"), 512, true, nullptr));
	BumpsOf.Add(PhotoCobble, Photo(TEXT("T_CobbleStone_Smooth_N"), TEXT("T_BD_Photo_CobbleNormal"), 512, true, nullptr));
	BumpsOf.Add(Ground.Dirt, Ground.DirtNormal);
	for (TPair<UTexture2D*, UTexture2D*>& Pair : BumpsOf)
	{
		if (!Pair.Value)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Bengal Delta art: %s has no normal map; it stays flat."), *GetNameSafe(Pair.Key));
			Pair.Value = FlatBumps;
		}
	}

	// 2026-12-21 look-and-feel audit 1: brick and stone lifted out of near-black, painted sheet metal made paint (not
	// metal, which a phone without reflections draws dull and dark; its tint lowered as much as the metal had darkened
	// it), the rocks grey granite, and window glass its own material.
	const FLinearColor MossMean = IronveilMapPhotos::MeanColor(Ground.Moss).Get(FLinearColor(0.16f, 0.17f, 0.08f));
	const FSurfaceLook Looks[] = {
		// A course every 7.5 cm (the photograph's 16 courses to a 120 cm repeat).
		{ EMapSurface::BrickRed, TEXT("BrickRed"), PhotoBrick, FLinearColor(1.6f, 1.22f, 1.04f), 120.f, 0.88f, 0.f },
		{ EMapSurface::BrickOld, TEXT("BrickOld"), PhotoBrick, FLinearColor(1.35f, 1.05f, 0.92f), 120.f, 0.92f, 0.f },
		{ EMapSurface::PlasterOchre, TEXT("PlasterOchre"), Render, FLinearColor(0.74f, 0.55f, 0.28f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterPink, TEXT("PlasterPink"), Render, FLinearColor(0.72f, 0.5f, 0.45f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterBlue, TEXT("PlasterBlue"), Render, FLinearColor(0.5f, 0.62f, 0.7f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterMint, TEXT("PlasterMint"), Render, FLinearColor(0.56f, 0.68f, 0.55f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterCream, TEXT("PlasterCream"), Render, FLinearColor(0.8f, 0.72f, 0.56f), 200.f, 0.9f, 0.f },
		// Whites stay well short of full white: in the low afternoon sun, full on a wall, a brighter one glares.
		{ EMapSurface::PlasterWhite, TEXT("PlasterWhite"), Render, FLinearColor(0.66f, 0.64f, 0.59f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PlasterTerracotta, TEXT("PlasterTerracotta"), Render, FLinearColor(0.8f, 0.58f, 0.4f), 200.f, 0.9f, 0.f },
		// Concrete: the weathered photograph for the walls and the paving, darker than raw so sunlit squares do not glare
		// (2026-12-22 slice review: nothing in the sun brighter than about sRGB 235).
		{ EMapSurface::Concrete, TEXT("Concrete"), PhotoGrime, FLinearColor(0.62f, 0.62f, 0.6f), 400.f, 0.9f, 0.f },
		{ EMapSurface::ConcreteDark, TEXT("ConcreteDark"), PhotoConcrete, FLinearColor(0.42f, 0.42f, 0.41f), 400.f, 0.9f, 0.f },
		// Corrugations 7.5 cm apart (the photograph's 20 to a 150 cm repeat).
		{ EMapSurface::TinBlue, TEXT("TinBlue"), Tin, FLinearColor(0.15f, 0.28f, 0.44f), 150.f, 0.55f, 0.f },
		{ EMapSurface::TinRed, TEXT("TinRed"), Tin, FLinearColor(0.44f, 0.12f, 0.09f), 150.f, 0.55f, 0.f },
		{ EMapSurface::TinGreen, TEXT("TinGreen"), Tin, FLinearColor(0.15f, 0.33f, 0.19f), 150.f, 0.55f, 0.f },
		{ EMapSurface::TinRust, TEXT("TinRust"), Tin, FLinearColor(0.47f, 0.27f, 0.17f), 150.f, 0.65f, 0.f },
		{ EMapSurface::TinGrey, TEXT("TinGrey"), Tin, FLinearColor(0.5f, 0.52f, 0.53f), 150.f, 0.5f, 0.45f },
		{ EMapSurface::Rust, TEXT("Rust"), Rust, FLinearColor(0.92f, 0.92f, 0.92f), 400.f, 0.75f, 0.1f },
		{ EMapSurface::RustDark, TEXT("RustDark"), Rust, FLinearColor(0.55f, 0.53f, 0.51f), 400.f, 0.8f, 0.1f },
		{ EMapSurface::Wood, TEXT("Wood"), PhotoWood, FLinearColor(0.85f, 0.75f, 0.62f), 150.f, 0.82f, 0.f },
		{ EMapSurface::WoodDark, TEXT("WoodDark"), PhotoWood, FLinearColor(0.45f, 0.38f, 0.32f), 150.f, 0.85f, 0.f },
		{ EMapSurface::Bamboo, TEXT("Bamboo"), PhotoWood, FLinearColor(1.15f, 1.05f, 0.55f), 150.f, 0.7f, 0.f },
		{ EMapSurface::ContainerRed, TEXT("ContainerRed"), Container, FLinearColor(0.44f, 0.08f, 0.06f), 200.f, 0.6f, 0.f },
		{ EMapSurface::ContainerBlue, TEXT("ContainerBlue"), Container, FLinearColor(0.06f, 0.16f, 0.36f), 200.f, 0.6f, 0.f },
		{ EMapSurface::ContainerGreen, TEXT("ContainerGreen"), Container, FLinearColor(0.08f, 0.26f, 0.13f), 200.f, 0.6f, 0.f },
		{ EMapSurface::ContainerOrange, TEXT("ContainerOrange"), Container, FLinearColor(0.64f, 0.28f, 0.05f), 200.f, 0.6f, 0.f },
		{ EMapSurface::ContainerGrey, TEXT("ContainerGrey"), Container, FLinearColor(0.36f, 0.38f, 0.4f), 200.f, 0.6f, 0.f },
		{ EMapSurface::Window, TEXT("Window"), Concrete, FLinearColor::White, 200.f, 0.06f, 0.f },
		{ EMapSurface::Metal, TEXT("Metal"), PhotoSteel, FLinearColor(0.6f, 0.62f, 0.66f), 200.f, 0.4f, 0.8f },
		{ EMapSurface::CraneYellow, TEXT("CraneYellow"), Concrete, FLinearColor(0.72f, 0.5f, 0.07f), 200.f, 0.55f, 0.f },
		{ EMapSurface::Sandbag, TEXT("Sandbag"), Plaster, FLinearColor(0.5f, 0.42f, 0.27f), 60.f, 1.f, 0.f },
		{ EMapSurface::Earth, TEXT("Earth"), Ground.Dirt, TerrainDirtTint, 400.f, 0.95f, 0.f },
		{ EMapSurface::Asphalt, TEXT("Asphalt"), Asphalt, FLinearColor::White, AsphaltTile, 0.85f, 0.f },
		{ EMapSurface::CanvasRed, TEXT("CanvasRed"), Plaster, FLinearColor(0.7f, 0.12f, 0.1f), 100.f, 0.9f, 0.f },
		{ EMapSurface::CanvasBlue, TEXT("CanvasBlue"), Plaster, FLinearColor(0.08f, 0.25f, 0.6f), 100.f, 0.9f, 0.f },
		{ EMapSurface::CanvasYellow, TEXT("CanvasYellow"), Plaster, FLinearColor(0.85f, 0.65f, 0.1f), 100.f, 0.9f, 0.f },
		{ EMapSurface::PaintWhite, TEXT("PaintWhite"), Concrete, FLinearColor(0.72f, 0.72f, 0.7f), 200.f, 0.6f, 0.f },
		{ EMapSurface::PaintBlack, TEXT("PaintBlack"), Concrete, FLinearColor(0.05f, 0.05f, 0.05f), 200.f, 0.5f, 0.f },
		// Darker and warmer again (slice reviews 4 to 6, 2026-12-22: boulders in full sun read as near-white blobs against the
		// grass; about sRGB 150, 135, 115 in the sun is the aim).
		{ EMapSurface::Rock, TEXT("Rock"), Granite, FLinearColor(0.2f, 0.17f, 0.14f), 200.f, 0.85f, 0.f },
		{ EMapSurface::RoofTile, TEXT("RoofTile"), RoofTile, FLinearColor(1.05f, 0.95f, 0.9f), 110.f, 0.88f, 0.f },
		{ EMapSurface::RoofTileTurned, TEXT("RoofTileTurned"), RoofTileTurned, FLinearColor(1.05f, 0.95f, 0.9f), 110.f, 0.88f, 0.f },
		{ EMapSurface::RoofSlate, TEXT("RoofSlate"), Slate, FLinearColor(0.8f, 0.82f, 0.86f), 120.f, 0.86f, 0.f },
		{ EMapSurface::RoofSlateTurned, TEXT("RoofSlateTurned"), SlateTurned, FLinearColor(0.8f, 0.82f, 0.86f), 120.f, 0.86f, 0.f },
		{ EMapSurface::Stone, TEXT("Stone"), PhotoStone, FLinearColor(1.3f, 1.24f, 1.12f), 220.f, 0.9f, 0.f },
		{ EMapSurface::Cobble, TEXT("Cobble"), PhotoCobble, FLinearColor(0.7f, 0.68f, 0.64f), 300.f, 0.9f, 0.f },
		{ EMapSurface::PaintGreen, TEXT("PaintGreen"), PhotoWood, FLinearColor(0.16f, 0.3f, 0.2f), 150.f, 0.6f, 0.f },
		{ EMapSurface::PaintBlue, TEXT("PaintBlue"), PhotoWood, FLinearColor(0.16f, 0.24f, 0.36f), 150.f, 0.6f, 0.f },
		// Painted timber at a fine scale, so a narrow frame or sill shows grain instead of a smear of one colour.
		{ EMapSurface::Trim, TEXT("Trim"), PhotoWood, FLinearColor(0.82f, 0.8f, 0.74f), 45.f, 0.55f, 0.f },
		{ EMapSurface::Paving, TEXT("Paving"), PhotoConcrete, FLinearColor(0.5f, 0.5f, 0.48f), 500.f, 0.85f, 0.f },
		// Emulsion over cast concrete: matt, the concrete's pores and pitting showing through the paint, as on the railings
		// of the coast's jetties (a brighter tint than raw, since the photograph is darker than the drawn plaster).
		{ EMapSurface::PaintAzure, TEXT("PaintAzure"), PhotoConcrete, FLinearColor(0.25f, 0.4f, 0.55f), 160.f, 0.86f, 0.f },
		{ EMapSurface::PaintRed, TEXT("PaintRed"), PhotoWood, FLinearColor(0.5f, 0.07f, 0.05f), 150.f, 0.6f, 0.f },
		// The weathered photograph, dark and green: the tides' stain on a jetty's columns.
		{ EMapSurface::ConcreteTidal, TEXT("ConcreteTidal"), PhotoGrime, FLinearColor(0.27f, 0.29f, 0.23f), 300.f, 0.92f, 0.f },
		{ EMapSurface::Straw, TEXT("Straw"), Straw, FLinearColor::White, 160.f, 0.95f, 0.f },
		{ EMapSurface::Veneer, TEXT("Veneer"), Veneer, FLinearColor(1.35f, 1.22f, 1.08f), 100.f, 0.6f, 0.f },
		{ EMapSurface::VeneerDark, TEXT("VeneerDark"), Veneer, FLinearColor(0.62f, 0.55f, 0.5f), 100.f, 0.55f, 0.f },
		// The houses' own finishes (2026-12-14): a grey render socle, red oxide floors, a gloss dado, teal joinery, floors
		// drawn true to size, board-and-batten, woven bamboo and earth plaster.
		{ EMapSurface::RenderGrey, TEXT("RenderGrey"), Render, FLinearColor(0.34f, 0.34f, 0.33f), 200.f, 0.92f, 0.f },
		{ EMapSurface::RedOxide, TEXT("RedOxide"), PhotoConcrete, FLinearColor(0.62f, 0.2f, 0.15f), 300.f, 0.45f, 0.f },
		{ EMapSurface::DadoGreen, TEXT("DadoGreen"), Render, FLinearColor(0.12f, 0.26f, 0.2f), 200.f, 0.45f, 0.f },
		{ EMapSurface::Teal, TEXT("Teal"), PhotoWood, FLinearColor(0.08f, 0.32f, 0.32f), 150.f, 0.6f, 0.f },
		{ EMapSurface::FloorBoards, TEXT("FloorBoards"), Boards, FLinearColor(1.1f, 1.1f, 1.1f), 200.f, 0.6f, 0.f },
		{ EMapSurface::FloorQuarry, TEXT("FloorQuarry"), Quarry, FLinearColor::White, 100.f, 0.7f, 0.f },
		{ EMapSurface::Terrazzo, TEXT("Terrazzo"), TerrazzoChips, FLinearColor::White, 100.f, 0.35f, 0.f },
		{ EMapSurface::BoardRed, TEXT("BoardRed"), Batten, FLinearColor(0.5f, 0.1f, 0.07f), 200.f, 0.8f, 0.f },
		{ EMapSurface::BoardNatural, TEXT("BoardNatural"), Batten, FLinearColor(0.3f, 0.22f, 0.15f), 200.f, 0.85f, 0.f },
		{ EMapSurface::Weave, TEXT("Weave"), Weave, FLinearColor::White, 100.f, 0.85f, 0.f },
		{ EMapSurface::MudPlaster, TEXT("MudPlaster"), MudPlaster, FLinearColor::White, 200.f, 0.95f, 0.f },
		// The town garden's herringbone pavers, drawn in their own reds.
		{ EMapSurface::Pavers, TEXT("Pavers"), Pavers, FLinearColor::White, 160.f, 0.85f, 0.f },
		// The temperate countryside's (2026-12-21): pine boards weathered silver-grey, galvanised steel (lighter and duller
		// than Metal, its zinc gone matt), a greenhouse's milky film (short of full white, as the plasters are) and a roller door's slats.
		{ EMapSurface::BoardGrey, TEXT("BoardGrey"), WeatheredWood, FLinearColor(0.6f, 0.58f, 0.55f), 120.f, 0.9f, 0.f },
		{ EMapSurface::Galvanised, TEXT("Galvanised"), Concrete, FLinearColor(0.255f, 0.262f, 0.272f), 300.f, 0.5f, 0.25f },
		{ EMapSurface::Film, TEXT("Film"), Plaster, FLinearColor(0.5f, 0.525f, 0.475f), 300.f, 0.75f, 0.f },
		// Weathered steel, not white (slice review 4, 2026-12-22: the barn's roller door was the whitest thing in view).
		// A roller door's slats weathered dark, streaked from the box down (slice review 7, 2026-12-22: it read clean white).
		{ EMapSurface::Shutter, TEXT("Shutter"), Shutter, FLinearColor(0.2f, 0.205f, 0.215f), 100.f, 0.5f, 0.2f },
		{ EMapSurface::Precast, TEXT("Precast"), PhotoConcrete, FLinearColor(0.9f, 0.9f, 0.87f), 250.f, 0.85f, 0.f },
		// Ribbed steel sheeting, a rib every 20 cm; the teal a fifth darker (slice review 6, 2026-12-22: the barn read as
		// pastel mint in the sun).
		{ EMapSurface::CladTeal, TEXT("CladTeal"), Cladding, FLinearColor(0.068f, 0.144f, 0.128f), 400.f, 0.6f, 0.f },
		{ EMapSurface::CladBlue, TEXT("CladBlue"), Cladding, FLinearColor(0.1f, 0.145f, 0.23f), 400.f, 0.6f, 0.f },
		{ EMapSurface::CladOlive, TEXT("CladOlive"), Cladding, FLinearColor(0.15f, 0.18f, 0.115f), 400.f, 0.65f, 0.f },
		// Cars' paint: the drawn concrete's faint mottle as the only grain, glossier than the house paints.
		{ EMapSurface::CarRed, TEXT("CarRed"), Concrete, FLinearColor(0.4f, 0.045f, 0.035f), 200.f, 0.35f, 0.f },
		{ EMapSurface::CarBlue, TEXT("CarBlue"), Concrete, FLinearColor(0.06f, 0.13f, 0.3f), 200.f, 0.35f, 0.f },
		{ EMapSurface::CarSilver, TEXT("CarSilver"), Concrete, FLinearColor(0.5f, 0.51f, 0.53f), 200.f, 0.3f, 0.f },
		// Tipped gravel: the ground's gravel photo, washed out toward crushed stone's pale grey.
		{ EMapSurface::Gravel, TEXT("Gravel"), GravelPhoto.Color, FLinearColor(0.72f, 0.7f, 0.66f), 300.f, 0.95f, 0.f },
		// The drained pool's glazed tiles, short of full white as the plasters are, and its drifted leaves.
		{ EMapSurface::PoolTile, TEXT("PoolTile"), PoolTiles, FLinearColor(0.76f, 0.83f, 0.85f), 100.f, 0.3f, 0.f },
		{ EMapSurface::PoolTileBlue, TEXT("PoolTileBlue"), PoolTiles, FLinearColor(0.13f, 0.25f, 0.42f), 100.f, 0.3f, 0.f },
		{ EMapSurface::LeafLitter, TEXT("LeafLitter"), LeafLitter, FLinearColor::White, 150.f, 0.9f, 0.f },
		// Panes with a room behind them (M_BD_Interior): a shop's, and a closed building's.
		{ EMapSurface::ShopWindow, TEXT("ShopWindow"), Concrete, FLinearColor::White, 200.f, 0.06f, 0.f },
		{ EMapSurface::RoomWindow, TEXT("RoomWindow"), Concrete, FLinearColor::White, 200.f, 0.06f, 0.f },
		// The homes' insides, drawn finely on a merged building only (IronveilMapWallArt); anywhere else their colours.
		{ EMapSurface::Linen, TEXT("Linen"), Plaster, FLinearColor(0.64f, 0.59f, 0.48f), 100.f, 0.95f, 0.f },
		{ EMapSurface::PaperSprig, TEXT("PaperSprig"), Plaster, FLinearColor(0.42f, 0.35f, 0.22f), 200.f, 0.9f, 0.f },
		{ EMapSurface::PaperStripe, TEXT("PaperStripe"), Plaster, FLinearColor(0.46f, 0.45f, 0.37f), 200.f, 0.9f, 0.f },
		{ EMapSurface::MatchBoard, TEXT("MatchBoard"), Plaster, FLinearColor(0.4f, 0.46f, 0.45f), 200.f, 0.5f, 0.f },
		{ EMapSurface::BrickPainted, TEXT("BrickPainted"), Plaster, FLinearColor(0.68f, 0.66f, 0.6f), 200.f, 0.8f, 0.f },
		{ EMapSurface::CanvasCream, TEXT("CanvasCream"), Plaster, FLinearColor(0.6f, 0.55f, 0.44f), 100.f, 0.9f, 0.f },
		{ EMapSurface::Moss, TEXT("Moss"), Ground.Moss, FLinearColor(0.1f / MossMean.R, 0.125f / MossMean.G, 0.035f / MossMean.B), 70.f, 1.f, 0.f },
	};
	static_assert(UE_ARRAY_COUNT(Looks) == static_cast<int32>(EMapSurface::Count), "Every surface needs a look.");
	UMaterial* Glass = MakeGlassMaterial();
	UMaterial* Interior = MakeInteriorMaterial();
	if (!Glass || !Interior)
	{
		return false;
	}
	TArray<IronveilMapWallArt::FPlainLook> PlainLooks;
	for (const FSurfaceLook& Look : Looks)
	{
		const bool bShop = Look.Look == EMapSurface::ShopWindow;
		if (bShop || Look.Look == EMapSurface::RoomWindow)
		{
			// The shop's window sits on a 60 cm riser; a closed building's on its windows' sill (IronveilMapKit).
			UMaterialInterface* Room = MakeSurfaceInstance(Interior, Look, { { TEXT("Stock"), bShop ? 1.f : 0.f }, { TEXT("Sill"), bShop ? 60.f : 85.f } });
			if (!Room)
			{
				return false;
			}
			Out.Surfaces[static_cast<int32>(Look.Look)] = Room;
			continue;
		}
		const bool bGlass = Look.Look == EMapSurface::Window;
		FSurfaceLook Dressed = Look;
		if (const FLinearColor* Fix = TintFix.Find(Look.Pattern))
		{
			Dressed.Tint = Look.Tint * *Fix;
		}
		if (Look.Look == EMapSurface::Earth && ArtRoot == SliceArtRoot)
		{
			// Heaps and trodden patches a player lies down on: as large as the terrain's, the picture blurs there.
			Dressed.TileSize = 150.f;
		}
		if (!bGlass)
		{
			UTexture2D* const* Bumps = BumpsOf.Find(Look.Pattern);
			Dressed.Bumps = Bumps ? *Bumps : FlatBumps;
			Dressed.Bump = SurfaceBump(Look.Look);
			Dressed.Grime = SurfaceGrime(Look.Look);
		}
		UMaterialInterface* Instance = MakeSurfaceInstance(bGlass ? Glass : Surface, Dressed);
		if (!Instance)
		{
			return false;
		}
		Out.Surfaces[static_cast<int32>(Look.Look)] = Instance;
		if (!bGlass)
		{
			PlainLooks.Add({ Look.Look, Look.Name, Look.Pattern, Dressed.Bumps, Dressed.Tint, Dressed.TileSize, Look.Roughness, Look.Metallic, Dressed.Grime, Instance });
		}
	}
	// The finishes the merged buildings, walls and fences wear instead (IronveilMapWallArt).
	if (!IronveilMapWallArt::Build(MoveTemp(PlainLooks), FlatBumps, PhotoClouds))
	{
		return false;
	}
	// The roofs' modelled courses and ridges: patterns drawn in their own colours, so the tint stays white.
	UMaterial* Roof = MakeRoofMaterial(TileCourse, Macro);
	if (!Roof)
	{
		return false;
	}
	Out.TileCourses = MakeSurfaceInstance(Roof, { EMapSurface::RoofTile, TEXT("TileCourses"), TileCourse, FLinearColor::White, 200.f, 0.8f, 0.f });
	Out.SlateCourses = MakeSurfaceInstance(Roof, { EMapSurface::RoofSlate, TEXT("SlateCourses"), SlateCourse, FLinearColor::White, 200.f, 0.68f, 0.f });
	Out.ClayRidge = MakeSurfaceInstance(Roof, { EMapSurface::RoofTile, TEXT("ClayRidge"), ClayRidge, FLinearColor::White, 160.f, 0.8f, 0.f });
	Out.SlateRidge = MakeSurfaceInstance(Roof, { EMapSurface::RoofSlate, TEXT("SlateRidge"), SlateRidge, FLinearColor::White, 160.f, 0.7f, 0.f });
	if (!Out.TileCourses || !Out.SlateCourses || !Out.ClayRidge || !Out.SlateRidge)
	{
		return false;
	}
	// A tin roof's sheets in each tin look's paint (the pattern repeating once a sheet).
	for (const FSurfaceLook& Look : Looks)
	{
		if (Look.Pattern == Tin)
		{
			const FString Name = FString::Printf(TEXT("TinSheet%s"), Look.Name + 3);
			UMaterialInterface* Sheet = MakeSurfaceInstance(Roof, { Look.Look, *Name, TinSheet, Look.Tint, IronveilMapProps::TinSheetWidth, Look.Roughness, Look.Metallic });
			if (!Sheet)
			{
				return false;
			}
			Out.TinSheets.Add(Look.Look, Sheet);
		}
	}

	// Building parts: a unit cube and an upright cylinder, centred, placed scaled as instances.
	UMaterialInterface* Plain = Out.Surface(EMapSurface::Concrete);
	{
		FIronveilMeshBuilder Cube;
		Cube.AddBox(0, FVector3f::ZeroVector, FVector3f(50.f), FQuat4f::Identity, FLinearColor::White);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(FBox3f(FVector3f(-50.f), FVector3f(50.f)));
		Out.Meshes[static_cast<int32>(EMapMesh::Cube)] = SaveMesh(TEXT("SM_BD_Cube"), Cube, nullptr, Plain, EIronveilMeshCollision::Simple, Shapes);
	}
	{
		FIronveilMeshBuilder Cylinder;
		Cylinder.AddTube(0, FVector3f(0.f, 0.f, -50.f), FVector3f::UpVector, 100.f, 50.f, 50.f, 12, FLinearColor::White);
		FIronveilMeshBuilder Low;
		Low.AddTube(0, FVector3f(0.f, 0.f, -50.f), FVector3f::UpVector, 100.f, 50.f, 50.f, 6, FLinearColor::White);
		Out.Meshes[static_cast<int32>(EMapMesh::Cylinder)] = SaveMesh(TEXT("SM_BD_Cylinder"), Cylinder, &Low, Plain, EIronveilMeshCollision::Exact, {}, 0.05f);
	}
	{
		// A brick-kiln chimney: 30 m, 3 m across at the foot, 1.8 m at the top, with a lip.
		FIronveilMeshBuilder Chimney;
		Chimney.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 3000.f, 150.f, 90.f, 12, FLinearColor::White);
		Chimney.AddTube(0, FVector3f(0.f, 0.f, 2850.f), FVector3f::UpVector, 150.f, 104.f, 104.f, 12, FLinearColor::White);
		FIronveilMeshBuilder Low;
		Low.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 3000.f, 150.f, 90.f, 6, FLinearColor::White);
		Out.Meshes[static_cast<int32>(EMapMesh::Chimney)] = SaveMesh(TEXT("SM_BD_Chimney"), Chimney, &Low, Out.Surface(EMapSurface::BrickRed), EIronveilMeshCollision::Exact, {}, 0.04f);
	}

	{
		// The concrete railing: panels, posts for its stairs, and a rail to stretch through them (each painted or left bare
		// per use; the jetties' panels and posts are azure).
		FIronveilMeshBuilder Panel;
		FIronveilMeshBuilder PanelFar;
		FIronveilMeshCollisionShapes PanelShape;
		BuildRailPanel(Panel, PanelFar, PanelShape);
		Out.Meshes[static_cast<int32>(EMapMesh::RailPanel)] =
			SaveMesh(TEXT("SM_BD_RailPanel"), Panel, &PanelFar, Out.Surface(EMapSurface::PaintAzure), EIronveilMeshCollision::Simple, PanelShape, 0.05f);
		FIronveilMeshBuilder Post;
		FIronveilMeshBuilder PostFar;
		BuildRailPost(Post, PostFar);
		FIronveilMeshCollisionShapes PostShape;
		const float PostHalf = IronveilMapArt::RailPostWidth * 0.5f;
		PostShape.Boxes.Add(FBox3f(FVector3f(-PostHalf, -PostHalf, 0.f), FVector3f(PostHalf, PostHalf, IronveilMapArt::RailPostHeight)));
		Out.Meshes[static_cast<int32>(EMapMesh::RailPost)] =
			SaveMesh(TEXT("SM_BD_RailPost"), Post, &PostFar, Out.Surface(EMapSurface::PaintAzure), EIronveilMeshCollision::Simple, PostShape, 0.06f);
		const float HalfWidth = IronveilMapArt::RailBarWidth * 0.5f;
		const float HalfDepth = IronveilMapArt::RailBarDepth * 0.5f;
		FIronveilMeshBuilder Bar;
		// Its ends always lie inside a panel, a post or a lamp post, so they are left open.
		AddRoundedBar(Bar, IronveilMapArt::RailBarLength, HalfWidth, HalfDepth, 1.2f, 2, 0.f, false, false);
		FIronveilMeshBuilder BarFar;
		BarFar.AddBox(0, FVector3f(IronveilMapArt::RailBarLength * 0.5f, 0.f, 0.f), FVector3f(IronveilMapArt::RailBarLength * 0.5f, HalfWidth, HalfDepth), FQuat4f::Identity, FLinearColor::White);
		FIronveilMeshCollisionShapes BarShape;
		BarShape.Boxes.Add(FBox3f(FVector3f(0.f, -HalfWidth, -HalfDepth), FVector3f(IronveilMapArt::RailBarLength, HalfWidth, HalfDepth)));
		Out.Meshes[static_cast<int32>(EMapMesh::RailBar)] =
			SaveMesh(TEXT("SM_BD_RailBar"), Bar, &BarFar, Out.Surface(EMapSurface::Paving), EIronveilMeshCollision::Simple, BarShape, 0.02f);
	}

	bool bOk = Out.Mesh(EMapMesh::Cube) && Out.Mesh(EMapMesh::Cylinder) && Out.Mesh(EMapMesh::Chimney) && Out.Mesh(EMapMesh::RailPost) && Out.Mesh(EMapMesh::RailBar) &&
		Out.Mesh(EMapMesh::RailPanel);
	bOk &= IronveilMapFoliage::BuildPlants(Macro, Out);
	// After the broadleaves: it pictures them for the far woods.
	bOk &= IronveilMapConifers::Build(Macro, Out);
	bOk &= IronveilMapFoliage::BuildGroundCover(Macro, Out.GroundCover);
	Out.Macro = Macro;
	{
		// The gable prism: two sloping faces from a 100 cm base up to a ridge 100 cm high, closed at both ends.
		FIronveilMeshBuilder Prism;
		const FVector3f LeftFoot(0.f, -50.f, 0.f);
		const FVector3f RightFoot(0.f, 50.f, 0.f);
		const FVector3f Apex(0.f, 0.f, 100.f);
		const FVector3f Front(-50.f, 0.f, 0.f);
		const FVector3f Back(50.f, 0.f, 0.f);
		const FVector3f LeftNormal = FVector3f(0.f, -1.f, 0.5f).GetSafeNormal();
		const FVector3f RightNormal = FVector3f(0.f, 1.f, 0.5f).GetSafeNormal();
		auto Quad = [&Prism](const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, const FVector3f& Normal)
		{
			const int32 IA = Prism.AddVertex(A, Normal);
			const int32 IB = Prism.AddVertex(B, Normal);
			const int32 IC = Prism.AddVertex(C, Normal);
			const int32 ID = Prism.AddVertex(D, Normal);
			Prism.AddQuad(0, IA, IB, IC, ID, Normal);
		};
		Quad(LeftFoot + Front, LeftFoot + Back, Apex + Back, Apex + Front, LeftNormal);
		Quad(RightFoot + Back, RightFoot + Front, Apex + Front, Apex + Back, RightNormal);
		Quad(LeftFoot + Back, LeftFoot + Front, RightFoot + Front, RightFoot + Back, FVector3f(0.f, 0.f, -1.f));
		for (const FVector3f& End : { Front, Back })
		{
			const FVector3f Normal(End.X < 0.f ? -1.f : 1.f, 0.f, 0.f);
			const int32 IA = Prism.AddVertex(LeftFoot + End, Normal);
			const int32 IB = Prism.AddVertex(RightFoot + End, Normal);
			const int32 IC = Prism.AddVertex(Apex + End, Normal);
			Prism.AddTriangle(0, IA, IB, IC, Normal);
		}
		Out.Meshes[static_cast<int32>(EMapMesh::Prism)] = SaveMesh(TEXT("SM_BD_Prism"), Prism, nullptr, Plain, EIronveilMeshCollision::Exact);
		bOk &= Out.Mesh(EMapMesh::Prism) != nullptr;
	}
	{
		// The wedge: an upright face at Y = -50 a metre tall, a slope down to the floor at Y = +50, closed at both ends.
		FIronveilMeshBuilder Wedge;
		const FVector3f High(0.f, -50.f, 100.f);
		const FVector3f Foot(0.f, -50.f, 0.f);
		const FVector3f Toe(0.f, 50.f, 0.f);
		const FVector3f Front(-50.f, 0.f, 0.f);
		const FVector3f Back(50.f, 0.f, 0.f);
		auto Quad = [&Wedge](const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, const FVector3f& Normal)
		{
			const int32 IA = Wedge.AddVertex(A, Normal);
			const int32 IB = Wedge.AddVertex(B, Normal);
			const int32 IC = Wedge.AddVertex(C, Normal);
			const int32 ID = Wedge.AddVertex(D, Normal);
			Wedge.AddQuad(0, IA, IB, IC, ID, Normal);
		};
		Quad(Foot + Back, Foot + Front, High + Front, High + Back, FVector3f(0.f, -1.f, 0.f));
		Quad(Toe + Front, Toe + Back, High + Back, High + Front, FVector3f(0.f, 1.f, 1.f).GetSafeNormal());
		Quad(Foot + Front, Foot + Back, Toe + Back, Toe + Front, FVector3f(0.f, 0.f, -1.f));
		for (const FVector3f& End : { Front, Back })
		{
			const FVector3f Normal(End.X < 0.f ? -1.f : 1.f, 0.f, 0.f);
			const int32 IA = Wedge.AddVertex(Foot + End, Normal);
			const int32 IB = Wedge.AddVertex(Toe + End, Normal);
			const int32 IC = Wedge.AddVertex(High + End, Normal);
			Wedge.AddTriangle(0, IA, IB, IC, Normal);
		}
		Out.Meshes[static_cast<int32>(EMapMesh::Wedge)] = SaveMesh(TEXT("SM_BD_Wedge"), Wedge, nullptr, Plain, EIronveilMeshCollision::Exact);
		bOk &= Out.Mesh(EMapMesh::Wedge) != nullptr;
	}
	{
		// The arch end: a fan over the segment for each face, and the curved strip round its top.
		FIronveilMeshBuilder Arch;
		constexpr int32 Steps = 16;
		const float Spread = FMath::DegreesToRadians(55.f);
		TArray<FVector2f> Rim;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Angle = -Spread + 2.f * Spread * Step / Steps;
			Rim.Add(FVector2f(50.f * FMath::Sin(Angle), 50.f * FMath::Cos(Angle)));
		}
		const float ChordZ = 50.f * FMath::Cos(Spread);
		for (const float X : { -50.f, 50.f })
		{
			const FVector3f Normal(X < 0.f ? -1.f : 1.f, 0.f, 0.f);
			const int32 Middle = Arch.AddVertex(FVector3f(X, 0.f, ChordZ), Normal);
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const int32 A = Arch.AddVertex(FVector3f(X, Rim[Step].X, Rim[Step].Y), Normal);
				const int32 B = Arch.AddVertex(FVector3f(X, Rim[Step + 1].X, Rim[Step + 1].Y), Normal);
				Arch.AddTriangle(0, Middle, A, B, Normal);
			}
		}
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const FVector3f Outward = FVector3f(0.f, (Rim[Step].X + Rim[Step + 1].X) * 0.5f, (Rim[Step].Y + Rim[Step + 1].Y) * 0.5f).GetSafeNormal();
			const int32 A = Arch.AddVertex(FVector3f(-50.f, Rim[Step].X, Rim[Step].Y), Outward);
			const int32 B = Arch.AddVertex(FVector3f(50.f, Rim[Step].X, Rim[Step].Y), Outward);
			const int32 C = Arch.AddVertex(FVector3f(50.f, Rim[Step + 1].X, Rim[Step + 1].Y), Outward);
			const int32 D = Arch.AddVertex(FVector3f(-50.f, Rim[Step + 1].X, Rim[Step + 1].Y), Outward);
			Arch.AddQuad(0, A, B, C, D, Outward);
		}
		const int32 A = Arch.AddVertex(FVector3f(-50.f, Rim[0].X, ChordZ), FVector3f(0.f, 0.f, -1.f));
		const int32 B = Arch.AddVertex(FVector3f(50.f, Rim[0].X, ChordZ), FVector3f(0.f, 0.f, -1.f));
		const int32 C = Arch.AddVertex(FVector3f(50.f, Rim[Steps].X, ChordZ), FVector3f(0.f, 0.f, -1.f));
		const int32 D = Arch.AddVertex(FVector3f(-50.f, Rim[Steps].X, ChordZ), FVector3f(0.f, 0.f, -1.f));
		Arch.AddQuad(0, A, B, C, D, FVector3f(0.f, 0.f, -1.f));
		Out.Meshes[static_cast<int32>(EMapMesh::ArchEnd)] = SaveMesh(TEXT("SM_BD_ArchEnd"), Arch, nullptr, Plain, EIronveilMeshCollision::Exact);
		bOk &= Out.Mesh(EMapMesh::ArchEnd) != nullptr;
	}
	{
		FIronveilMeshBuilder Sphere;
		Sphere.AddBlob(0, FVector3f::ZeroVector, FVector3f(50.f), 3, 0.f, 91, [](const FVector3f&) { return FLinearColor::White; });
		FIronveilMeshBuilder Low;
		Low.AddBlob(0, FVector3f::ZeroVector, FVector3f(50.f), 2, 0.f, 91, [](const FVector3f&) { return FLinearColor::White; });
		Out.Meshes[static_cast<int32>(EMapMesh::Sphere)] = SaveMesh(TEXT("SM_BD_Sphere"), Sphere, &Low, Plain, EIronveilMeshCollision::Exact, {}, 0.04f);
		bOk &= Out.Mesh(EMapMesh::Sphere) != nullptr;
	}
	for (const bool bOpen : { false, true })
	{
		FIronveilMeshBuilder Hull;
		BuildHull(Hull, bOpen);
		const EMapMesh Kind = bOpen ? EMapMesh::HullOpen : EMapMesh::Hull;
		Out.Meshes[static_cast<int32>(Kind)] = SaveMesh(bOpen ? TEXT("SM_BD_HullOpen") : TEXT("SM_BD_Hull"), Hull, nullptr, Out.Surface(EMapSurface::Rust), EIronveilMeshCollision::Exact);
		bOk &= Out.Mesh(Kind) != nullptr;
	}
	{
		// The small boats, each drawn from its lines and painted per section: outside, the band and the gunwale's cap,
		// everything within. The speedboat white with a blue band (the blue of its canopy), the engine boat tarred under
		// a red band and bare timber inside, the country boat tarred all over.
		struct FBoatLook
		{
			EMapMesh Kind;
			const TCHAR* Name;
			EMapSurface Outside;
			EMapSurface Band;
			EMapSurface Inside;
		};
		const FBoatLook Boats[] = {
			{ EMapMesh::Speedboat, TEXT("SM_BD_Speedboat"), EMapSurface::PaintWhite, EMapSurface::CanvasBlue, EMapSurface::PaintWhite },
			{ EMapMesh::EngineBoat, TEXT("SM_BD_EngineBoat"), EMapSurface::WoodDark, EMapSurface::PaintRed, EMapSurface::Wood },
			{ EMapMesh::CountryBoat, TEXT("SM_BD_CountryBoat"), EMapSurface::WoodDark, EMapSurface::WoodDark, EMapSurface::Wood },
		};
		for (const FBoatLook& Boat : Boats)
		{
			const IronveilMapArt::FBoatHull& Lines = IronveilMapArt::BoatHull(Boat.Kind);
			FIronveilMeshBuilder Near(3);
			BuildBoatHull(Near, Lines, 26);
			FIronveilMeshBuilder Far(3);
			BuildBoatHull(Far, Lines, 10);
			Out.Meshes[static_cast<int32>(Boat.Kind)] = IronveilMeshAssets::SaveStaticMesh(MeshPath(Boat.Name), { &Near, &Far }, { 1.f, 0.15f },
				{ Out.Surface(Boat.Outside), Out.Surface(Boat.Band), Out.Surface(Boat.Inside) }, EIronveilMeshCollision::Exact);
			bOk &= Out.Mesh(Boat.Kind) != nullptr;
		}
	}
	{
		// A beach umbrella: a pole and an eight-panel canopy in alternating colours.
		FIronveilMeshBuilder Umbrella;
		Umbrella.AddTube(0, FVector3f::ZeroVector, FVector3f::UpVector, 230.f, 3.f, 3.f, 4, FLinearColor(0.6f, 0.6f, 0.6f), false);
		for (int32 Panel = 0; Panel < 8; ++Panel)
		{
			const float A0 = 2.f * PI * Panel / 8.f;
			const float A1 = 2.f * PI * (Panel + 1) / 8.f;
			const FLinearColor Color = (Panel % 2) ? FLinearColor(0.85f, 0.85f, 0.82f) : FLinearColor(0.75f, 0.1f, 0.08f);
			const int32 Top = Umbrella.AddVertex(FVector3f(0.f, 0.f, 250.f), FVector3f::UpVector, Color);
			const int32 Edge0 = Umbrella.AddVertex(FVector3f(FMath::Cos(A0) * 130.f, FMath::Sin(A0) * 130.f, 200.f), FVector3f::UpVector, Color);
			const int32 Edge1 = Umbrella.AddVertex(FVector3f(FMath::Cos(A1) * 130.f, FMath::Sin(A1) * 130.f, 200.f), FVector3f::UpVector, Color);
			Umbrella.AddTriangle(0, Top, Edge0, Edge1, FVector3f::UpVector);
		}
		Out.Meshes[static_cast<int32>(EMapMesh::Umbrella)] = SaveMesh(TEXT("SM_BD_Umbrella"), Umbrella, nullptr, Out.Foliage, EIronveilMeshCollision::None);
		bOk &= Out.Mesh(EMapMesh::Umbrella) != nullptr;
	}
	bOk &= IronveilMapProps::Build(Out);
	bOk &= IronveilMapFittings::Build();
	bOk &= IronveilMapHouseParts::Build(Out);
	bOk &= IronveilMapBarriers::Build(Out);
	return bOk;
}
