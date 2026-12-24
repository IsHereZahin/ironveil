#include "IronveilWeaponEffectsContent.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "MaterialDomain.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionDecalLifetimeOpacity.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace
{
	const FString EffectsRoot = TEXT("/Game/Weapons/Effects");
	constexpr int32 TextureSize = 128;

	/** A small deterministic noise in 0..1, so the drawn textures look the same on every run. */
	float Hash(int32 X, int32 Y)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Value noise smoothed over Cell pixels. */
	float SmoothNoise(float X, float Y, float Cell)
	{
		const float CX = X / Cell;
		const float CY = Y / Cell;
		const int32 IX = FMath::FloorToInt(CX);
		const int32 IY = FMath::FloorToInt(CY);
		const float FX = FMath::SmoothStep(0.f, 1.f, CX - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, CY - IY);
		const float Top = FMath::Lerp(Hash(IX, IY), Hash(IX + 1, IY), FX);
		const float Bottom = FMath::Lerp(Hash(IX, IY + 1), Hash(IX + 1, IY + 1), FX);
		return FMath::Lerp(Top, Bottom, FY);
	}

	/** The same in space, one unit to a cell. */
	float SpaceNoise(const FVector3f& At)
	{
		const FIntVector Cell(FMath::FloorToInt(At.X), FMath::FloorToInt(At.Y), FMath::FloorToInt(At.Z));
		const float FX = FMath::SmoothStep(0.f, 1.f, At.X - Cell.X);
		const float FY = FMath::SmoothStep(0.f, 1.f, At.Y - Cell.Y);
		const float FZ = FMath::SmoothStep(0.f, 1.f, At.Z - Cell.Z);
		// Layers far apart in the flat hash, so that no two repeat each other.
		auto Layer = [&Cell, FX, FY](int32 Z)
		{
			const int32 Aside = Z * 7919;
			const float Top = FMath::Lerp(Hash(Cell.X + Aside, Cell.Y - Aside), Hash(Cell.X + 1 + Aside, Cell.Y - Aside), FX);
			const float Bottom = FMath::Lerp(Hash(Cell.X + Aside, Cell.Y + 1 - Aside), Hash(Cell.X + 1 + Aside, Cell.Y + 1 - Aside), FX);
			return FMath::Lerp(Top, Bottom, FY);
		};
		return FMath::Lerp(Layer(Cell.Z), Layer(Cell.Z + 1), FZ);
	}

	/** A texture of Size pixels drawn by Pixel(x, y, pixel x, pixel y), with x and y from -1 to 1 across it. */
	UTexture2D* MakeTexture(const FString& Name, TFunctionRef<FLinearColor(float, float, int32, int32)> Pixel, const FIntPoint& Size = FIntPoint(TextureSize))
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(EffectsRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Size.X * Size.Y);
		for (int32 Y = 0; Y < Size.Y; ++Y)
		{
			for (int32 X = 0; X < Size.X; ++X)
			{
				const float U = (X + 0.5f) / Size.X * 2.f - 1.f;
				const float V = (Y + 0.5f) / Size.Y * 2.f - 1.f;
				Pixels[Y * Size.X + X] = Pixel(U, V, X, Y).ToFColor(/*bSRGB*/ true);
			}
		}

		UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Size.X, Size.Y, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_Effects;
		// An effect is over before streaming has brought its full picture: the first burst of a match was drawn as blurred
		// rectangles, from the sheet's smallest copies.
		Texture->NeverStream = true;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/** Six soft rays round a white-hot core, orange at the tips: the flash seen side-on and head-on. */
	UTexture2D* MakeFlashTexture()
	{
		return MakeTexture(TEXT("T_MuzzleFlash"), [](float U, float V, int32, int32)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Angle = FMath::Atan2(V, U);
			const float Rays = FMath::Pow(FMath::Abs(FMath::Cos(Angle * 3.f)), 10.f) * FMath::Exp(-Radius * 3.f) * FMath::Max(1.f - Radius, 0.f);
			const float Core = FMath::Exp(-Radius * Radius * 22.f);
			const float Glow = FMath::Exp(-Radius * Radius * 5.f) * 0.35f;
			const float Strength = FMath::Clamp(Core + Rays * 0.9f + Glow, 0.f, 1.f);
			const FLinearColor Hot(1.f, 0.97f, 0.85f);
			const FLinearColor Edge(1.f, 0.55f, 0.15f);
			FLinearColor Color = FMath::Lerp(Edge, Hot, FMath::Clamp(Core * 1.5f, 0.f, 1.f)) * Strength;
			Color.A = Strength;
			return Color;
		});
	}

	/** A soft round cloud with a broken edge: dust, smoke and blood puffs, tinted by the material. */
	UTexture2D* MakePuffTexture()
	{
		return MakeTexture(TEXT("T_ImpactPuff"), [](float U, float V, int32 X, int32 Y)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Noise = SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 14.f) * 0.6f + SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 5.f) * 0.4f;
			const float Edge = FMath::Clamp(1.f - Radius * (0.85f + 0.4f * Noise), 0.f, 1.f);
			const float Alpha = FMath::Pow(Edge, 1.4f) * (0.7f + 0.3f * Noise);
			const float Shade = 0.8f + 0.2f * Noise;
			return FLinearColor(Shade, Shade, Shade, Alpha);
		});
	}

	/**
	 * A ripple on water: a thin bright crest with a darker trough just inside it and broken, uneven edges, white so the
	 * material tints it; seen from above it reads as water pushed up and spreading.
	 */
	UTexture2D* MakeRippleTexture()
	{
		return MakeTexture(TEXT("T_WaterRipple"), [](float U, float V, int32 X, int32 Y)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Noise = SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 9.f) * 0.6f + SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 3.f) * 0.4f;
			const float Crest = FMath::Exp(-FMath::Square((Radius - 0.86f) / 0.045f));
			const float Trough = FMath::Exp(-FMath::Square((Radius - 0.74f) / 0.06f)) * 0.35f;
			const float Inner = FMath::Exp(-FMath::Square((Radius - 0.5f) / 0.08f)) * 0.18f;
			const float Alpha = FMath::Clamp((Crest + Trough + Inner) * (0.65f + 0.35f * Noise), 0.f, 1.f) * (Radius < 1.f ? 1.f : 0.f);
			const float Shade = FMath::Clamp(0.75f + 0.25f * Crest, 0.f, 1.f);
			return FLinearColor(Shade, Shade, Shade, Alpha);
		});
	}

	/** A dark hole with a scorched, uneven ring that fades into the surface. */
	UTexture2D* MakeBulletHoleTexture()
	{
		return MakeTexture(TEXT("T_BulletHole"), [](float U, float V, int32 X, int32 Y)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const float Noise = SmoothNoise(static_cast<float>(X), static_cast<float>(Y), 6.f);
			const float Hole = 1.f - FMath::SmoothStep(0.22f, 0.3f, Radius);
			const float Ring = (1.f - FMath::SmoothStep(0.3f, 0.7f + 0.2f * Noise, Radius)) * 0.85f;
			const float Alpha = FMath::Max(Hole, Ring);
			const float Shade = FMath::Lerp(0.07f, 0.005f, Hole);
			return FLinearColor(Shade, Shade * 0.95f, Shade * 0.9f, Alpha);
		});
	}

	// The burst's sheet: four billows of smoke or dust, two of fire, two sprays of earth (AIronveilExplosionEffect).
	constexpr int32 BlastPicture = 256;
	constexpr int32 BlastColumns = 4;
	constexpr int32 BlastRows = 2;

	/**
	 * Rounded lumps with sharp creases between them, as smoke boils: near 0 in a crease, more on the lumps. Turned at
	 * every octave, or the lumps line up with the noise's cells.
	 */
	float Lumps(FVector3f At)
	{
		float Total = 0.f;
		float Weight = 0.5f;
		for (int32 Octave = 0; Octave < 4; ++Octave)
		{
			Total += Weight * FMath::Abs(SpaceNoise(At) * 2.f - 1.f);
			At = FVector3f(At.X * 0.36f + At.Y * 0.48f - At.Z * 0.8f, At.X * -0.8f + At.Y * 0.6f, At.X * 0.48f + At.Y * 0.64f + At.Z * 0.6f) * 2.1f + FVector3f(17.3f);
			Weight *= 0.5f;
		}
		return Total;
	}

	struct FBillow
	{
		float Seed = 1.f;
		float Radius = 0.68f;
		/** How far its lumps stand out, how many there are, and how hard its edge is. */
		float Rough = 0.55f;
		float Fineness = 2.3f;
		float Hardness = 9.f;
		/** How much its heat gathers in the middle, and how much hotter the creases are than the lumps (dark patches in a fire). */
		float CoreHeat = 2.6f;
		float CreaseHeat = 2.2f;
	};

	/**
	 * A billow, drawn by looking through a ball of lumpy smoke lit from the upper right: R its light and shade, G how
	 * hot it is inside (the deep creases; the lumps outside are soot already), A how much it hides.
	 */
	void DrawBillow(const FBillow& Billow, TArray<FLinearColor>& OutPixels)
	{
		constexpr int32 Cells = 96;
		constexpr float Step = 2.f / Cells;
		auto At = [](int32 Index) { return (Index + 0.5f) * Step - 1.f; };
		auto Slot = [](int32 X, int32 Y, int32 Z) { return (Z * Cells + Y) * Cells + X; };
		TArray<float> Density;
		TArray<float> Heat;
		Density.SetNumUninitialized(Cells * Cells * Cells);
		Heat.SetNumUninitialized(Cells * Cells * Cells);
		// X to the right, Y up, Z toward the viewer.
		ParallelFor(Cells, [&](int32 Z)
		{
			for (int32 Y = 0; Y < Cells; ++Y)
			{
				for (int32 X = 0; X < Cells; ++X)
				{
					const FVector3f Spot(At(X), At(Y), At(Z));
					const float Lump = Lumps(Spot * Billow.Fineness + FVector3f(Billow.Seed * 31.7f));
					const float Out = Spot.Size();
					const float Inside = FMath::Clamp((Billow.Radius + Billow.Rough * (Lump - 0.3f) - Out) * Billow.Hardness, 0.f, 1.f);
					// Nothing reaches the picture's border, where its neighbour on the sheet begins.
					const float Border = FMath::Clamp((1.f - FMath::Max(FMath::Abs(Spot.X), FMath::Abs(Spot.Y))) * 9.f, 0.f, 1.f);
					Density[Slot(X, Y, Z)] = Inside * Border;
					Heat[Slot(X, Y, Z)] = FMath::Clamp((Billow.Radius * 1.02f - Out) * Billow.CoreHeat + (0.3f - Lump) * Billow.CreaseHeat, 0.f, 1.f);
				}
			}
		});

		const FVector3f ToLight = FVector3f(0.45f, 0.75f, 0.48f).GetSafeNormal() * 1.7f;
		TArray<FLinearColor> Seen;
		Seen.SetNumUninitialized(Cells * Cells);
		ParallelFor(Cells, [&](int32 Y)
		{
			for (int32 X = 0; X < Cells; ++X)
			{
				float Through = 1.f;
				float Light = 0.f;
				float Hot = 0.f;
				for (int32 Z = Cells - 1; Z >= 0 && Through > 0.01f; --Z)
				{
					const float Thick = Density[Slot(X, Y, Z)];
					if (Thick <= 0.f)
					{
						continue;
					}
					float Shadow = 0.f;
					for (int32 Ahead = 1; Ahead < 19; ++Ahead)
					{
						const int32 LX = FMath::RoundToInt(X + ToLight.X * Ahead);
						const int32 LY = FMath::RoundToInt(Y + ToLight.Y * Ahead);
						const int32 LZ = FMath::RoundToInt(Z + ToLight.Z * Ahead);
						if (LX < 0 || LY < 0 || LZ < 0 || LX >= Cells || LY >= Cells || LZ >= Cells)
						{
							break;
						}
						Shadow += Density[Slot(LX, LY, LZ)];
					}
					const float Sky = 0.5f + 0.3f * FMath::Clamp(At(Y) + 0.3f, -1.f, 1.f);
					const float Lit = 0.3f * Sky + 0.75f * FMath::Exp(-Shadow * 0.225f);
					const float Hides = Through * (1.f - FMath::Exp(-Thick * Step * 11.f));
					Light += Hides * Lit;
					Hot += Hides * Heat[Slot(X, Y, Z)];
					Through -= Hides;
				}
				const float Alpha = 1.f - Through;
				Seen[Y * Cells + X] = Alpha > 0.004f ? FLinearColor(Light / Alpha, Hot / Alpha, 0.f, Alpha) : FLinearColor(0.6f, 0.f, 0.f, 0.f);
			}
		});

		// Enlarged to the sheet's size, smoothly.
		OutPixels.SetNumUninitialized(BlastPicture * BlastPicture);
		for (int32 Y = 0; Y < BlastPicture; ++Y)
		{
			for (int32 X = 0; X < BlastPicture; ++X)
			{
				const float CX = FMath::Clamp((X + 0.5f) / BlastPicture * Cells - 0.5f, 0.f, Cells - 1.001f);
				const float CY = FMath::Clamp((BlastPicture - Y - 0.5f) / BlastPicture * Cells - 0.5f, 0.f, Cells - 1.001f);
				const int32 IX = FMath::FloorToInt(CX);
				const int32 IY = FMath::FloorToInt(CY);
				const FLinearColor Low = FMath::Lerp(Seen[IY * Cells + IX], Seen[IY * Cells + IX + 1], CX - IX);
				const FLinearColor High = FMath::Lerp(Seen[(IY + 1) * Cells + IX], Seen[(IY + 1) * Cells + IX + 1], CX - IX);
				OutPixels[Y * BlastPicture + X] = FMath::Lerp(Low, High, CY - IY);
			}
		}
	}

	/** Earth thrown up from the middle of the picture's lower edge: a fan of streaks, clods round their tips, dust at their foot. */
	void DrawEarth(int32 Seed, TArray<FLinearColor>& OutPixels)
	{
		struct FStreak
		{
			FVector2f Along;
			float Reach;
			float Width;
			float Tone;
		};
		struct FClod
		{
			FVector2f Middle;
			float Flatness;
			float Size;
			float Tone;
		};
		FRandomStream Random(Seed);
		// Most go nearly straight up: the sum of three throws of the dice, not one.
		auto Lean = [&Random](float Most) { return (Random.FRand() + Random.FRand() + Random.FRand() - 1.5f) / 1.5f * Most; };
		TArray<FStreak> Streaks;
		for (int32 Index = 0; Index < 46; ++Index)
		{
			const float Angle = Lean(1.35f);
			FStreak& Streak = Streaks.AddDefaulted_GetRef();
			Streak.Along = FVector2f(FMath::Sin(Angle), FMath::Cos(Angle));
			Streak.Reach = Random.FRandRange(0.35f, 0.97f) * (0.45f + 0.55f * FMath::Cos(Angle));
			Streak.Width = Random.FRandRange(0.006f, 0.026f);
			Streak.Tone = Random.FRandRange(0.35f, 0.9f);
		}
		TArray<FClod> Clods;
		for (int32 Index = 0; Index < 70; ++Index)
		{
			const float Angle = Lean(1.4f);
			const float Out = Random.FRandRange(0.3f, 0.94f) * (0.5f + 0.5f * FMath::Cos(Angle));
			FClod& Clod = Clods.AddDefaulted_GetRef();
			Clod.Middle = FVector2f(FMath::Sin(Angle), FMath::Cos(Angle)) * Out;
			Clod.Flatness = Random.FRandRange(0.6f, 1.f);
			Clod.Size = Random.FRandRange(0.006f, 0.02f);
			Clod.Tone = Random.FRandRange(0.3f, 0.7f);
		}

		OutPixels.SetNumUninitialized(BlastPicture * BlastPicture);
		ParallelFor(BlastPicture, [&](int32 PixelY)
		{
			for (int32 PixelX = 0; PixelX < BlastPicture; ++PixelX)
			{
				// 0 at the foot, 1 at the top; -1 to 1 across.
				const FVector2f Spot((PixelX + 0.5f) / BlastPicture * 2.f - 1.f, 1.f - (PixelY + 0.5f) / BlastPicture);
				float Alpha = 0.f;
				float Tone = 0.6f;
				auto Cover = [&Alpha, &Tone](float NewAlpha, float NewTone)
				{
					if (NewAlpha > Alpha)
					{
						Alpha = NewAlpha;
						Tone = NewTone;
					}
				};
				for (int32 Index = 0; Index < Streaks.Num(); ++Index)
				{
					const FStreak& Streak = Streaks[Index];
					const float Along = FVector2f::DotProduct(Spot, Streak.Along);
					if (Along <= 0.f || Along >= Streak.Reach)
					{
						continue;
					}
					// Falling over a little toward the tip.
					const float Across = FMath::Abs(Spot.X * Streak.Along.Y - Spot.Y * Streak.Along.X + 0.1f * Streak.Along.X * Along * Along);
					const float Share = Along / Streak.Reach;
					const float Width = Streak.Width * (0.5f + 1.6f * Share) * (0.7f + 0.6f * SpaceNoise(FVector3f(Along * 14.f, Index * 3.1f, Seed)));
					Cover(FMath::Clamp(1.4f - Across / Width, 0.f, 1.f) * FMath::Clamp((Streak.Reach - Along) * 14.f, 0.f, 1.f) * FMath::Clamp(1.15f - Share * 0.75f, 0.f, 1.f), Streak.Tone);
				}
				for (const FClod& Clod : Clods)
				{
					const FVector2f Off = Spot - Clod.Middle;
					Cover(FMath::Clamp((Clod.Size - FVector2f(Off.X, Off.Y * Clod.Flatness).Size()) / 0.006f + 0.5f, 0.f, 1.f), Clod.Tone);
				}
				const float Noise = SpaceNoise(FVector3f(Spot.X * 5.f, Spot.Y * 5.f, Seed * 7.f)) * 0.6f + SpaceNoise(FVector3f(Spot.X * 12.f, Spot.Y * 12.f, Seed * 3.f)) * 0.4f;
				Cover(FMath::Clamp(1.15f - FVector2f(Spot.X / 0.42f, (Spot.Y - 0.12f) / 0.42f).Size() - (1.f - Noise) * 0.7f, 0.f, 1.f) * 1.3f, 0.7f + 0.3f * Noise);
				const float Border = FMath::Clamp(Spot.Y / 0.04f, 0.f, 1.f) * FMath::Clamp((1.f - FMath::Abs(Spot.X)) * 12.f, 0.f, 1.f) * FMath::Clamp((1.f - Spot.Y) * 30.f, 0.f, 1.f);
				OutPixels[PixelY * BlastPicture + PixelX] = FLinearColor(Tone, 0.f, 0.f, FMath::Min(Alpha, 1.f) * Border);
			}
		});
	}

	UTexture2D* MakeBlastTexture()
	{
		TArray<FLinearColor> Pictures[BlastColumns * BlastRows];
		DrawBillow({ 1.f }, Pictures[0]);
		DrawBillow({ 2.f, 0.64f, 0.7f }, Pictures[1]);
		DrawBillow({ 3.f, 0.66f, 0.6f, 2.8f }, Pictures[2]);
		DrawBillow({ 4.f, 0.6f, 0.8f, 1.9f, 3.f }, Pictures[3]);
		// Fire is soft at the edge and glows through its lumps, so that three of them melt into one ball.
		DrawBillow({ 5.f, 0.66f, 0.6f, 2.6f, 3.2f, 1.5f, 0.9f }, Pictures[4]);
		DrawBillow({ 6.f, 0.62f, 0.7f, 2.4f, 3.2f, 1.5f, 0.9f }, Pictures[5]);
		DrawEarth(1, Pictures[6]);
		DrawEarth(2, Pictures[7]);
		return MakeTexture(TEXT("T_Blast"), [&Pictures](float, float, int32 X, int32 Y)
		{
			const TArray<FLinearColor>& Picture = Pictures[Y / BlastPicture * BlastColumns + X / BlastPicture];
			return Picture[Y % BlastPicture * BlastPicture + X % BlastPicture];
		}, FIntPoint(BlastPicture * BlastColumns, BlastPicture * BlastRows));
	}

	/** Burnt ground: a dark, patchy middle and soot driven outward in uneven tongues. */
	UTexture2D* MakeScorchTexture()
	{
		return MakeTexture(TEXT("T_Scorch"), [](float U, float V, int32, int32)
		{
			const float Radius = FMath::Sqrt(U * U + V * V);
			const FVector2f Way = Radius > 0.f ? FVector2f(U, V) / Radius : FVector2f(1.f, 0.f);
			const float Patches = SpaceNoise(FVector3f(U * 6.f, V * 6.f, 3.f)) * 0.5f + SpaceNoise(FVector3f(U * 17.f, V * 17.f, 9.f)) * 0.5f;
			// The tongues begin some way out: in the middle they would all meet in a point.
			const float Tongues = FMath::Lerp(0.5f, SpaceNoise(FVector3f(Way.X * 5.5f, Way.Y * 5.5f, Radius * 1.3f)) * 0.6f + SpaceNoise(FVector3f(Way.X * 15.f, Way.Y * 15.f, Radius * 2.5f)) * 0.4f,
				FMath::SmoothStep(0.12f, 0.4f, Radius));
			const float Burnt = FMath::Clamp((0.55f + 0.55f * (Tongues - 0.5f) - Radius) * 2.6f + (Patches - 0.5f) * 1.1f, 0.f, 1.f) * FMath::Clamp((1.f - Radius) * 4.f, 0.f, 1.f);
			const float Tone = 0.045f + 0.1f * Patches * FMath::Min(Radius * 1.6f, 1.f);
			return FLinearColor(Tone * 1.05f, Tone * 0.92f, Tone * 0.8f, Burnt * 0.92f);
		}, FIntPoint(BlastPicture));
	}

	UMaterial* NewMaterial(const FString& Name)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(EffectsRoot / Name, FPackageName::GetAssetPackageExtension());
		return Package ? NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone) : nullptr;
	}

	UMaterialExpressionTextureSampleParameter2D* AddTexture(UMaterial& Material, UTexture2D* Texture, int32 X, int32 Y)
	{
		auto* Sample = Cast<UMaterialExpressionTextureSampleParameter2D>(
			UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionTextureSampleParameter2D::StaticClass(), X, Y));
		Sample->ParameterName = TEXT("Texture");
		Sample->Texture = Texture;
		Sample->SamplerType = SAMPLERTYPE_Color;
		return Sample;
	}

	UMaterialExpressionVectorParameter* AddColor(UMaterial& Material, FName Name, const FLinearColor& Default, int32 X, int32 Y)
	{
		auto* Parameter = Cast<UMaterialExpressionVectorParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionVectorParameter::StaticClass(), X, Y));
		Parameter->ParameterName = Name;
		Parameter->DefaultValue = Default;
		return Parameter;
	}

	UMaterialExpressionScalarParameter* AddScalar(UMaterial& Material, FName Name, float Default, int32 X, int32 Y)
	{
		auto* Parameter = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		Parameter->ParameterName = Name;
		Parameter->DefaultValue = Default;
		return Parameter;
	}

	UMaterialExpression* Multiply(UMaterial& Material, UMaterialExpression* A, const FString& AOutput, UMaterialExpression* B, const FString& BOutput, int32 X, int32 Y, bool& bOk)
	{
		UMaterialExpression* Product = UMaterialEditingLibrary::CreateMaterialExpression(&Material, UMaterialExpressionMultiply::StaticClass(), X, Y);
		bOk &= UMaterialEditingLibrary::ConnectMaterialExpressions(A, AOutput, Product, TEXT("A"));
		bOk &= UMaterialEditingLibrary::ConnectMaterialExpressions(B, BOutput, Product, TEXT("B"));
		return Product;
	}

	bool Finish(UMaterial& Material, bool bConnected)
	{
		if (!bConnected)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("%s: a material connection failed."), *Material.GetName());
			return false;
		}
		UMaterialEditingLibrary::RecompileMaterial(&Material);
		return IronveilEditorAssets::SaveAsset(&Material);
	}

	/** Additive and unlit: the flash's texture times Color times Intensity, seen from both sides. */
	bool MakeFlashMaterial(UTexture2D* Texture)
	{
		UMaterial* Material = NewMaterial(TEXT("M_MuzzleFlash"));
		if (!Material || !Texture)
		{
			return false;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		bool bOk = true;
		UMaterialExpression* Sample = AddTexture(*Material, Texture, -700, 0);
		UMaterialExpression* Tinted = Multiply(*Material, Sample, TEXT("RGB"), AddColor(*Material, TEXT("Color"), FLinearColor(1.f, 0.8f, 0.5f), -700, 250), TEXT(""), -400, 0, bOk);
		UMaterialExpression* Bright = Multiply(*Material, Tinted, TEXT(""), AddScalar(*Material, TEXT("Intensity"), 8.f, -400, 250), TEXT(""), -200, 0, bOk);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Bright, TEXT(""), MP_EmissiveColor);
		return Finish(*Material, bOk);
	}

	/** Translucent and unlit: a puff of Color, its texture's alpha times Opacity (faded out over its life). */
	bool MakePuffMaterial(UTexture2D* Texture, const TCHAR* Name = TEXT("M_ImpactPuff"))
	{
		UMaterial* Material = NewMaterial(Name);
		if (!Material || !Texture)
		{
			return false;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		bool bOk = true;
		UMaterialExpression* Sample = AddTexture(*Material, Texture, -700, 0);
		UMaterialExpression* Tinted = Multiply(*Material, Sample, TEXT("RGB"), AddColor(*Material, TEXT("Color"), FLinearColor(0.5f, 0.48f, 0.45f), -700, 250), TEXT(""), -400, 0, bOk);
		UMaterialExpression* Faded = Multiply(*Material, Sample, TEXT("A"), AddScalar(*Material, TEXT("Opacity"), 1.f, -700, 400), TEXT(""), -400, 300, bOk);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Tinted, TEXT(""), MP_EmissiveColor);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Faded, TEXT(""), MP_Opacity);
		return Finish(*Material, bOk);
	}

	/** A deferred decal: the mark's colour, its alpha times Opacity, faded out by the decal component at the end of its life. */
	bool MakeMarkMaterial(UTexture2D* Texture, const TCHAR* Name)
	{
		UMaterial* Material = NewMaterial(Name);
		if (!Material || !Texture)
		{
			return false;
		}
		Material->MaterialDomain = MD_DeferredDecal;
		Material->BlendMode = BLEND_Translucent;
		bool bOk = true;
		UMaterialExpression* Sample = AddTexture(*Material, Texture, -700, 0);
		UMaterialExpression* Opaque = Multiply(*Material, Sample, TEXT("A"), AddScalar(*Material, TEXT("Opacity"), 1.f, -700, 300), TEXT(""), -400, 300, bOk);
		UMaterialExpression* Lifetime = UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionDecalLifetimeOpacity::StaticClass(), -700, 450);
		UMaterialExpression* Faded = Multiply(*Material, Opaque, TEXT(""), Lifetime, TEXT(""), -200, 300, bOk);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Sample, TEXT("RGB"), MP_BaseColor);
		bOk &= UMaterialEditingLibrary::ConnectMaterialProperty(Faded, TEXT(""), MP_Opacity);
		return Finish(*Material, bOk);
	}

	/** M_BlastFlash: the muzzle's star, large, on a square that fades out where the ground cuts it (see M_Blast's Foot). */
	bool MakeBlastFlashMaterial(UTexture2D* Texture)
	{
		UMaterial* Material = NewMaterial(TEXT("M_BlastFlash"));
		if (!Material || !Texture)
		{
			return false;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin Square = Graph.TexCoord(0);
		Graph.Output(Graph.Custom(TEXT("return Star * float3(8.0, 6.4, 4.0) * saturate((Foot - Down) * 4.0);"),
			{ { TEXT("Star"), Graph.TextureParameter(TEXT("Texture"), Texture, Square) }, { TEXT("Foot"), Graph.CustomData(TEXT("Foot"), 6) },
				{ TEXT("Down"), Graph.Mask(Square, false, true) } }, 3), MP_EmissiveColor);
		return Finish(*Material, Graph.bOk);
	}

	/**
	 * M_Blast: one picture of the burst's sheet on a square, unlit (its light and shade are drawn). Which picture, its
	 * colour, strength, heat and turn, and where the ground cuts it, come from the square itself (AIronveilExplosionEffect
	 * sets them), so every square shares the one material.
	 */
	bool MakeBlastMaterial(UTexture2D* Texture)
	{
		UMaterial* Material = NewMaterial(TEXT("M_Blast"));
		if (!Material || !Texture)
		{
			return false;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		FIronveilMaterialGraph Graph(*Material);
		using FPin = FIronveilMaterialPin;
		const FPin Square = Graph.TexCoord(0);
		const FPin OnSheet = Graph.Custom(TEXT(
			"float2 Off = At - 0.5;\n"
			"float S, C; sincos(Turn, S, C);\n"
			"Off = float2(Off.x * C - Off.y * S, Off.x * S + Off.y * C);\n"
			"Within = max(abs(Off.x), abs(Off.y)) < 0.495 ? 1.0 : 0.0;\n"
			"float Number = floor(Picture + 0.5);\n"
			"return (float2(fmod(Number, 4.0), floor(Number * 0.25)) + Off + 0.5) * float2(0.25, 0.5);"),
			{ { TEXT("At"), Square }, { TEXT("Turn"), Graph.CustomData(TEXT("Turn"), 7) }, { TEXT("Picture"), Graph.CustomData(TEXT("Picture"), 4) } }, 2, { { TEXT("Within"), 1 } });
		const FPin Sample = Graph.TextureParameter(TEXT("Texture"), Texture, FPin{ OnSheet.Expression, 0 });
		const FPin Tint = Graph.Append(Graph.Append(Graph.CustomData(TEXT("Red"), 0), Graph.CustomData(TEXT("Green"), 1)), Graph.CustomData(TEXT("Blue"), 2));
		// White-hot to yellow, orange and dull red as it cools; what burns hides its own soot.
		Graph.Output(Graph.Custom(TEXT(
			"float Hot = Glow * Heat;\n"
			"float3 Fire = float3(1.7 * Hot, 0.72 * Hot * Hot, 0.17 * Hot * Hot * Hot * Hot) * FireStrength;\n"
			"return Tint * Shade * Daylight * saturate(1.0 - Hot * 0.7) + Fire;"),
			{ { TEXT("Tint"), Tint }, { TEXT("Shade"), FPin{ Sample.Expression, 1 } }, { TEXT("Glow"), FPin{ Sample.Expression, 2 } }, { TEXT("Heat"), Graph.CustomData(TEXT("Heat"), 5) },
				{ TEXT("Daylight"), Graph.ScalarParameter(TEXT("Daylight"), 0.8f) }, { TEXT("FireStrength"), Graph.ScalarParameter(TEXT("FireStrength"), 2.f) } }, 3), MP_EmissiveColor);
		Graph.Output(Graph.Custom(TEXT("return saturate(Alpha * Strength * Within * saturate((Foot - Down) * 5.0));"),
			{ { TEXT("Alpha"), FPin{ Sample.Expression, 4 } }, { TEXT("Strength"), Graph.CustomData(TEXT("Strength"), 3) }, { TEXT("Within"), FPin{ OnSheet.Expression, 1 } },
				{ TEXT("Foot"), Graph.CustomData(TEXT("Foot"), 6) }, { TEXT("Down"), Graph.Mask(Square, false, true) } }, 1), MP_Opacity);
		return Finish(*Material, Graph.bOk);
	}
}

bool IronveilWeaponEffectsContent::Build()
{
	bool bOk = true;
	UTexture2D* const Star = MakeFlashTexture();
	bOk &= MakeFlashMaterial(Star);
	bOk &= MakeBlastFlashMaterial(Star);
	bOk &= MakePuffMaterial(MakePuffTexture());
	// Water ripples use the puff's material on their ring texture, tinted at run time.
	bOk &= MakePuffMaterial(MakeRippleTexture(), TEXT("M_WaterRipple"));
	bOk &= MakeMarkMaterial(MakeBulletHoleTexture(), TEXT("M_BulletHole"));
	bOk &= MakeMarkMaterial(MakeScorchTexture(), TEXT("M_Scorch"));
	bOk &= MakeBlastMaterial(MakeBlastTexture());
	return bOk;
}
