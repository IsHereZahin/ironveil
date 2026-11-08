#include "IronveilMapFoliage.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapGeography.h"
#include "IronveilMapKit.h"
#include "IronveilMapLayout.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "World/IronveilGroundCover.h"

namespace
{
	// ---------------------------------------------------------------------------------------------------------------
	// The leaf atlas: where each kind of foliage lives in T_BD_LeafAtlas (UV rectangles, V down the image).

	struct FAtlasRegion
	{
		FVector2f Min;
		FVector2f Max;
	};

	const FAtlasRegion AtlasBroad{ { 0.f, 0.f }, { 0.5f, 0.5f } };
	const FAtlasRegion AtlasFine{ { 0.5f, 0.f }, { 1.f, 0.5f } };
	const FAtlasRegion AtlasBamboo{ { 0.f, 0.5f }, { 0.5f, 1.f } };
	// The frond shares a quadrant with the island's blossom and maple sprays, with a wide gap between them, so far-off
	// mips never bleed one into the other (a cut-out leaf turning into a solid flag). The blossom and maple sprays are
	// painted in pale greys, coloured by each tree's own tint.
	const FAtlasRegion AtlasPalm{ { 0.5f, 0.5f }, { 1.f, 0.73f } };
	const FAtlasRegion AtlasBlossom{ { 0.5f, 0.77f }, { 0.745f, 1.f } };
	const FAtlasRegion AtlasMaple{ { 0.755f, 0.77f }, { 1.f, 1.f } };
	/** The frond and banana strips' UVs keep this far inside their regions. */
	constexpr float AtlasInset = 0.012f;
	constexpr int32 LeafAtlasSize = 1024;

	/** Pixels of a canvas, straight alpha, painted leaf over leaf. */
	struct FLeafCanvas
	{
		int32 Size = 0;
		TArray<FLinearColor> Pixels;

		FLeafCanvas(int32 InSize, const FLinearColor& Background) : Size(InSize)
		{
			// Fully transparent, but leaf-coloured, so the mips' edges stay green instead of fringing dark.
			Pixels.Init(FLinearColor(Background.R, Background.G, Background.B, 0.f), Size * Size);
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
			Pixel = FLinearColor(
				(Color.R * Alpha + Pixel.R * Keep) / Out,
				(Color.G * Alpha + Pixel.G * Keep) / Out,
				(Color.B * Alpha + Pixel.B * Keep) / Out,
				Out);
		}
	};

	/** A rectangle of the canvas (pixels) that painting stays inside, with a margin so mips do not bleed. */
	struct FPixelRect
	{
		int32 MinX = 0;
		int32 MinY = 0;
		int32 MaxX = 0;
		int32 MaxY = 0;

		static FPixelRect Of(const FAtlasRegion& Region, int32 Size, int32 Margin)
		{
			return { FMath::RoundToInt(Region.Min.X * Size) + Margin, FMath::RoundToInt(Region.Min.Y * Size) + Margin,
				FMath::RoundToInt(Region.Max.X * Size) - Margin, FMath::RoundToInt(Region.Max.Y * Size) - Margin };
		}

		FVector2f Center() const { return FVector2f((MinX + MaxX) * 0.5f, (MinY + MaxY) * 0.5f); }
		float Width() const { return static_cast<float>(MaxX - MinX); }
		float Height() const { return static_cast<float>(MaxY - MinY); }
	};

	FLinearColor Scaled(const FLinearColor& Color, float Factor)
	{
		return FLinearColor(Color.R * Factor, Color.G * Factor, Color.B * Factor, Color.A);
	}

	/** A tapering line (twigs, ribs, stalks). */
	void PaintLine(FLeafCanvas& Canvas, const FPixelRect& Clip, const FVector2f& A, const FVector2f& B, float WidthA, float WidthB, const FLinearColor& Color)
	{
		const float Reach = FMath::Max(WidthA, WidthB) + 2.f;
		const int32 X0 = FMath::Max(FMath::FloorToInt(FMath::Min(A.X, B.X) - Reach), Clip.MinX);
		const int32 X1 = FMath::Min(FMath::CeilToInt(FMath::Max(A.X, B.X) + Reach), Clip.MaxX - 1);
		const int32 Y0 = FMath::Max(FMath::FloorToInt(FMath::Min(A.Y, B.Y) - Reach), Clip.MinY);
		const int32 Y1 = FMath::Min(FMath::CeilToInt(FMath::Max(A.Y, B.Y) + Reach), Clip.MaxY - 1);
		const FVector2f AB = B - A;
		const float LengthSquared = FMath::Max(AB.SizeSquared(), 0.0001f);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2f P(X + 0.5f, Y + 0.5f);
				const float T = FMath::Clamp(FVector2f::DotProduct(P - A, AB) / LengthSquared, 0.f, 1.f);
				const float Distance = FVector2f::Distance(P, A + AB * T);
				const float Half = FMath::Lerp(WidthA, WidthB, T) * 0.5f;
				Canvas.Paint(X, Y, Color, Half - Distance + 0.5f);
			}
		}
	}

	/** One leaf from its stalk end: pointed at both ends, a lighter midrib, one half catching more light. */
	void PaintLeaf(FLeafCanvas& Canvas, const FPixelRect& Clip, const FVector2f& Base, float Angle, float Length, float Width, const FLinearColor& Color, float Curl)
	{
		const FVector2f Along(FMath::Cos(Angle), FMath::Sin(Angle));
		const FVector2f Across(-Along.Y, Along.X);
		const FVector2f Tip = Base + Along * Length;
		const float Reach = Width + 2.f;
		const int32 X0 = FMath::Max(FMath::FloorToInt(FMath::Min(Base.X, Tip.X) - Reach), Clip.MinX);
		const int32 X1 = FMath::Min(FMath::CeilToInt(FMath::Max(Base.X, Tip.X) + Reach), Clip.MaxX - 1);
		const int32 Y0 = FMath::Max(FMath::FloorToInt(FMath::Min(Base.Y, Tip.Y) - Reach), Clip.MinY);
		const int32 Y1 = FMath::Min(FMath::CeilToInt(FMath::Max(Base.Y, Tip.Y) + Reach), Clip.MaxY - 1);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2f Offset = FVector2f(X + 0.5f, Y + 0.5f) - Base;
				const float S = FVector2f::DotProduct(Offset, Along);
				if (S < 0.f || S > Length)
				{
					continue;
				}
				const float U = S / Length;
				const float T = FVector2f::DotProduct(Offset, Across) - Curl * Width * FMath::Sin(PI * U);
				const float Half = 0.5f * Width * FMath::Pow(FMath::Max(FMath::Sin(PI * U), 0.f), 0.6f);
				const float Coverage = Half - FMath::Abs(T) + 0.5f;
				if (Coverage <= 0.f)
				{
					continue;
				}
				const float Edge = Half > 0.01f ? FMath::Min(FMath::Abs(T) / Half, 1.f) : 1.f;
				// Rounded across, the lit half catching a soft sheen toward the middle of the leaf.
				float Shade = 0.7f + 0.3f * FMath::Sqrt(1.f - Edge) + (T > 0.f ? 0.08f + 0.1f * FMath::Sin(PI * U) * (1.f - Edge) : -0.06f);
				if (FMath::Abs(T) < 0.8f && U < 0.92f)
				{
					Shade *= 1.18f;
				}
				Canvas.Paint(X, Y, Scaled(Color, Shade), Coverage);
			}
		}
	}

	/** Darker leaves underneath, lighter on top: the palette index follows the painting order with some scatter. */
	FLinearColor LeafColor(const TArray<FLinearColor>& Palette, int32 Index, int32 Count, FRandomStream& Random)
	{
		const int32 Base = Index * Palette.Num() / FMath::Max(Count, 1);
		const int32 Pick = FMath::Clamp(Base + Random.RandRange(-1, 1), 0, Palette.Num() - 1);
		return Scaled(Palette[Pick], Random.FRandRange(0.88f, 1.12f));
	}

	/** Twigs radiating from the middle of the rectangle; returns them as (from, to). */
	TArray<TPair<FVector2f, FVector2f>> PaintTwigs(FLeafCanvas& Canvas, const FPixelRect& Rect, int32 Count, float Reach, float Width, FRandomStream& Random)
	{
		const FLinearColor TwigColor(0.07f, 0.045f, 0.025f);
		const FVector2f Center = Rect.Center();
		const float Radius = FMath::Min(Rect.Width(), Rect.Height()) * 0.5f;
		TArray<TPair<FVector2f, FVector2f>> Twigs;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Angle = 2.f * PI * Index / Count + Random.FRandRange(-0.3f, 0.3f);
			const FVector2f Direction(FMath::Cos(Angle), FMath::Sin(Angle));
			const FVector2f From = Center + Direction * Radius * 0.06f;
			const FVector2f To = Center + Direction * Radius * Reach * Random.FRandRange(0.78f, 1.f);
			PaintLine(Canvas, Rect, From, To, Width, Width * 0.3f, TwigColor);
			Twigs.Emplace(From, To);
		}
		return Twigs;
	}

	/** A cluster of broad leaves (mango, jackfruit) on twigs: for most trees and the bushes. */
	void PaintBroadCluster(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(811);
		const TArray<FLinearColor> Palette = { { 0.022f, 0.052f, 0.012f }, { 0.035f, 0.085f, 0.018f }, { 0.055f, 0.12f, 0.024f }, { 0.08f, 0.16f, 0.032f }, { 0.11f, 0.19f, 0.04f } };
		const TArray<TPair<FVector2f, FVector2f>> Twigs = PaintTwigs(Canvas, Rect, 9, 0.9f, 4.f, Random);
		constexpr int32 Leaves = 210;
		for (int32 Leaf = 0; Leaf < Leaves; ++Leaf)
		{
			const TPair<FVector2f, FVector2f>& Twig = Twigs[Random.RandHelper(Twigs.Num())];
			const FVector2f Base = FMath::Lerp(Twig.Key, Twig.Value, Random.FRandRange(0.12f, 1.f));
			const FVector2f Direction = (Twig.Value - Twig.Key).GetSafeNormal();
			const float Angle = FMath::Atan2(Direction.Y, Direction.X) + (Leaf % 2 ? 1.f : -1.f) * Random.FRandRange(0.3f, 1.1f);
			const float Length = Random.FRandRange(30.f, 58.f);
			PaintLeaf(Canvas, Rect, Base, Angle, Length, Length * Random.FRandRange(0.36f, 0.46f), LeafColor(Palette, Leaf, Leaves, Random), Random.FRandRange(-0.25f, 0.25f));
		}
	}

	/** Feathery compound leaves of small leaflets (rain tree, acacia, mangrove). */
	void PaintFineCluster(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(822);
		const TArray<FLinearColor> Palette = { { 0.03f, 0.07f, 0.016f }, { 0.05f, 0.11f, 0.022f }, { 0.075f, 0.15f, 0.03f }, { 0.1f, 0.19f, 0.038f }, { 0.13f, 0.21f, 0.045f } };
		const TArray<TPair<FVector2f, FVector2f>> Twigs = PaintTwigs(Canvas, Rect, 10, 0.75f, 3.f, Random);
		constexpr int32 Fronds = 60;
		for (int32 Frond = 0; Frond < Fronds; ++Frond)
		{
			const TPair<FVector2f, FVector2f>& Twig = Twigs[Random.RandHelper(Twigs.Num())];
			const FVector2f Base = FMath::Lerp(Twig.Key, Twig.Value, Random.FRandRange(0.25f, 1.f));
			const FVector2f TwigDirection = (Twig.Value - Twig.Key).GetSafeNormal();
			const float Angle = FMath::Atan2(TwigDirection.Y, TwigDirection.X) + Random.FRandRange(-0.9f, 0.9f);
			const FVector2f Along(FMath::Cos(Angle), FMath::Sin(Angle));
			const float Length = Random.FRandRange(60.f, 92.f);
			const FLinearColor Color = LeafColor(Palette, Frond, Fronds, Random);
			PaintLine(Canvas, Rect, Base, Base + Along * Length, 1.6f, 0.8f, Scaled(Color, 0.7f));
			const int32 Pairs = Random.RandRange(9, 12);
			for (int32 Pair = 0; Pair < Pairs; ++Pair)
			{
				const FVector2f At = Base + Along * Length * (0.12f + 0.88f * Pair / Pairs);
				for (const float Side : { -1.f, 1.f })
				{
					const float LeafletAngle = Angle + Side * Random.FRandRange(1.0f, 1.35f);
					const float LeafletLength = Random.FRandRange(10.f, 15.f) * (1.f - 0.3f * Pair / Pairs);
					PaintLeaf(Canvas, Rect, At, LeafletAngle, LeafletLength, LeafletLength * 0.45f, Scaled(Color, Random.FRandRange(0.9f, 1.1f)), 0.f);
				}
			}
		}
	}

	/** Sprays of long, narrow bamboo leaves hanging from short twigs. */
	void PaintBambooCluster(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(833);
		const TArray<FLinearColor> Palette = { { 0.045f, 0.1f, 0.02f }, { 0.07f, 0.14f, 0.026f }, { 0.1f, 0.18f, 0.035f }, { 0.14f, 0.22f, 0.05f } };
		constexpr int32 Sprays = 18;
		const FVector2f Center = Rect.Center();
		for (int32 Spray = 0; Spray < Sprays; ++Spray)
		{
			const FVector2f Base = Center + FVector2f(Random.FRandRange(-0.38f, 0.38f) * Rect.Width(), Random.FRandRange(-0.4f, 0.1f) * Rect.Height());
			const FVector2f TwigEnd = Base + FVector2f(Random.FRandRange(-30.f, 30.f), Random.FRandRange(5.f, 25.f));
			PaintLine(Canvas, Rect, Base, TwigEnd, 2.4f, 1.f, FLinearColor(0.09f, 0.08f, 0.03f));
			const int32 Leaves = Random.RandRange(5, 7);
			for (int32 Leaf = 0; Leaf < Leaves; ++Leaf)
			{
				// Fanned out and hanging: around straight down the image (+Y), which is down the card.
				const float Angle = PI * 0.5f + (Leaf - Leaves * 0.5f) * 0.32f + Random.FRandRange(-0.15f, 0.15f);
				const float Length = Random.FRandRange(62.f, 90.f);
				PaintLeaf(Canvas, Rect, FMath::Lerp(Base, TwigEnd, Random.FRandRange(0.4f, 1.f)), Angle, Length, Random.FRandRange(9.f, 12.f),
					LeafColor(Palette, Spray * Leaves + Leaf, Sprays * Leaves, Random), Random.FRandRange(-0.15f, 0.15f));
			}
		}
	}

	/** A coconut palm frond along the region: the rib left to right, leaflets angled toward its tip either side. */
	void PaintPalmFrond(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(844);
		const float MidY = (Rect.MinY + Rect.MaxY) * 0.5f;
		const float Start = static_cast<float>(Rect.MinX);
		const float Span = Rect.Width();
		const float MaxLeaflet = Rect.Height() * 0.48f;
		constexpr int32 Leaflets = 58;
		for (int32 Index = 0; Index < Leaflets; ++Index)
		{
			const float U = 0.04f + 0.94f * Index / Leaflets;
			const FVector2f At(Start + Span * U, MidY);
			const float Envelope = FMath::Pow(FMath::Max(FMath::Sin(PI * FMath::Min(U * 1.05f, 1.f)), 0.f), 0.45f) * (1.f - 0.3f * U);
			for (const float Side : { -1.f, 1.f })
			{
				const float Angle = Side * Random.FRandRange(0.62f, 0.8f);
				const FLinearColor Color = FMath::Lerp(FLinearColor(0.04f, 0.1f, 0.02f), FLinearColor(0.16f, 0.2f, 0.045f), Random.FRand() * 0.6f + U * 0.4f);
				const float Length = MaxLeaflet * Envelope / FMath::Sin(FMath::Abs(Angle)) * Random.FRandRange(0.85f, 1.f) + 8.f;
				PaintLeaf(Canvas, Rect, At, Angle, Length, Random.FRandRange(4.f, 5.5f), Color, Side * 0.12f);
			}
		}
		PaintLine(Canvas, Rect, FVector2f(Start, MidY), FVector2f(Start + Span, MidY), 7.f, 2.f, FLinearColor(0.15f, 0.15f, 0.05f));
	}

	/**
	 * Cherry blossom on twigs: five-petalled flowers crowded along short twigs, painted pale grey so each tree's tint
	 * gives the pink.
	 */
	void PaintBlossomCluster(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(866);
		const TArray<TPair<FVector2f, FVector2f>> Twigs = PaintTwigs(Canvas, Rect, 7, 0.88f, 3.f, Random);
		constexpr int32 Flowers = 150;
		for (int32 Flower = 0; Flower < Flowers; ++Flower)
		{
			const TPair<FVector2f, FVector2f>& Twig = Twigs[Random.RandHelper(Twigs.Num())];
			const FVector2f Along = (Twig.Value - Twig.Key).GetSafeNormal();
			const FVector2f Side(-Along.Y, Along.X);
			const FVector2f Middle = FMath::Lerp(Twig.Key, Twig.Value, Random.FRandRange(0.2f, 1.f)) + Side * Random.FRandRange(-9.f, 9.f);
			const float Petal = Random.FRandRange(6.f, 9.5f);
			const float Shade = Random.FRandRange(0.72f, 0.95f);
			const float Start = Random.FRandRange(0.f, 2.f * PI);
			for (int32 Index = 0; Index < 5; ++Index)
			{
				const float Angle = Start + 2.f * PI * Index / 5.f;
				PaintLeaf(Canvas, Rect, Middle, Angle, Petal, Petal * 0.95f, FLinearColor(Shade, Shade * 0.97f, Shade * 0.98f), 0.f);
			}
			PaintLine(Canvas, Rect, Middle - FVector2f(1.f, 0.f), Middle + FVector2f(1.f, 0.f), 2.5f, 2.5f, FLinearColor(0.55f, 0.42f, 0.25f));
		}
	}

	/** Japanese maple: hand-shaped leaves of five pointed lobes on fine twigs, pale grey for each tree's tint to colour. */
	void PaintMapleCluster(FLeafCanvas& Canvas, const FPixelRect& Rect)
	{
		FRandomStream Random(877);
		const TArray<TPair<FVector2f, FVector2f>> Twigs = PaintTwigs(Canvas, Rect, 8, 0.9f, 2.4f, Random);
		constexpr int32 Leaves = 70;
		for (int32 Leaf = 0; Leaf < Leaves; ++Leaf)
		{
			const TPair<FVector2f, FVector2f>& Twig = Twigs[Random.RandHelper(Twigs.Num())];
			const FVector2f Base = FMath::Lerp(Twig.Key, Twig.Value, Random.FRandRange(0.25f, 1.f));
			const FVector2f Direction = (Twig.Value - Twig.Key).GetSafeNormal();
			const float Heading = FMath::Atan2(Direction.Y, Direction.X) + Random.FRandRange(-0.8f, 0.8f);
			const float Lobe = Random.FRandRange(14.f, 20.f);
			const float Shade = Random.FRandRange(0.55f, 0.92f);
			const FVector2f Heart = Base + FVector2f(FMath::Cos(Heading), FMath::Sin(Heading)) * 5.f;
			for (const float Offset : { -1.3f, -0.65f, 0.f, 0.65f, 1.3f })
			{
				const float Length = Lobe * (1.f - 0.25f * FMath::Abs(Offset));
				PaintLeaf(Canvas, Rect, Heart, Heading + Offset, Length, Length * 0.42f, FLinearColor(Shade, Shade, Shade), 0.f);
			}
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Tiling noise for the bark (wraps every PeriodX by PeriodY cells).

	float PlantHash(int32 X, int32 Y, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	float PlantTileNoise(float X, float Y, int32 PeriodX, int32 PeriodY, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const float FX = FMath::SmoothStep(0.f, 1.f, X - IX);
		const float FY = FMath::SmoothStep(0.f, 1.f, Y - IY);
		auto At = [&](int32 CX, int32 CY) { return PlantHash(((CX % PeriodX) + PeriodX) % PeriodX, ((CY % PeriodY) + PeriodY) % PeriodY, Seed); };
		return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
	}

	/** Bark: ridges running up the trunk (V), broken and mottled, near grey-brown (tinted per tree). */
	TArray<FLinearColor> DrawBark(int32 Size)
	{
		TArray<FLinearColor> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float U = (X + 0.5f) / Size;
				const float V = (Y + 0.5f) / Size;
				const float Warp = PlantTileNoise(U * 8.f, V * 2.f, 8, 2, 901);
				const float Crack = 1.f - FMath::SmoothStep(0.f, 0.14f, FMath::Abs(FMath::Sin((U * 9.f + Warp * 1.6f) * PI)));
				const float Breaks = FMath::SmoothStep(0.35f, 0.6f, PlantTileNoise(U * 18.f, V * 5.f, 18, 5, 902));
				const float Mottle = PlantTileNoise(U * 12.f, V * 12.f, 12, 12, 904);
				const float Fine = PlantTileNoise(U * 128.f, V * 128.f, 128, 128, 903);
				const FLinearColor Bark = FMath::Lerp(FLinearColor(0.15f, 0.13f, 0.11f), FLinearColor(0.24f, 0.22f, 0.19f), Mottle);
				const FLinearColor Color = FMath::Lerp(Bark, FLinearColor(0.06f, 0.05f, 0.04f), Crack * Breaks);
				Pixels[Y * Size + X] = Scaled(Color, 0.88f + 0.24f * Fine);
			}
		}
		return Pixels;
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

	// ---------------------------------------------------------------------------------------------------------------
	// Materials.

	using FPlantPin = FIronveilMaterialPin;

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
		FIronveilMaterialGraph Graph(*Material);
		const FPlantPin Leaves = Graph.Texture(Atlas, Graph.TexCoord(0));
		const FPlantPin Vertex = Graph.VertexColor();
		const FPlantPin Tint = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		const FPlantPin BackShade = Graph.Lerp(Graph.Scalar(0.78f), Graph.Scalar(1.f), Graph.Add(Graph.Mul(Graph.TwoSidedSign(), Graph.Scalar(0.5f)), Graph.Scalar(0.5f)));
		Graph.Output(Graph.Mul(Graph.Mul(Graph.Mul(Leaves, Tint), Graph.MacroVariation(Macro, 0.12f)), BackShade), MP_BaseColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output({ Leaves.Expression, 4 }, MP_OpacityMask);
		// Matte: glossy leaves face-up under the sky (palm fronds most of all) wash out to white.
		Graph.Output(Graph.Scalar(0.8f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.18f), MP_Specular);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, TreeWindAmplitude, TreeWindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterial* MakeBarkMaterial(UTexture2D* Bark, UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Bark"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FPlantPin Vertex = Graph.VertexColor();
		const FPlantPin Tint = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		Graph.Output(Graph.Mul(Graph.Mul(Graph.Texture(Bark, Graph.TexCoord(0)), Tint), Graph.MacroVariation(Macro, 0.1f)), MP_BaseColor);
		Graph.Output(Graph.Scalar(0.92f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.25f), MP_Specular);
		Graph.Output(Graph.Wind({ Vertex.Expression, 4 }, TreeWindAmplitude, TreeWindSpeed, 1.f), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * M_BD_Grass: the clump's vertex colours (alpha is height up the blade), dried toward straw in patches across the
	 * map, swaying, and pressed into the ground over the last stretch before FadeDistance (cm from the camera), so the
	 * edge of the scattered ring never shows. Height is about the clump's tallest blade (cm).
	 */
	UMaterial* MakeGrassMaterial(UTexture2D* Macro)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Grass"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->TwoSided = true;
		FIronveilMaterialGraph Graph(*Material);
		const FPlantPin Vertex = Graph.VertexColor();
		const FPlantPin Up = { Vertex.Expression, 4 };
		const FPlantPin World = Graph.WorldPosition();
		const FPlantPin DryValue = { Graph.Texture(Macro, Graph.Div(Graph.Mask(World, true, true), Graph.Scalar(5200.f))).Expression, 1 };
		const FPlantPin Dry = Graph.Mul(Graph.Saturate(Graph.Mul(Graph.Sub(DryValue, Graph.Scalar(0.5f)), Graph.Scalar(3.5f))), Graph.Scalar(0.75f));
		const FPlantPin Straw = Graph.Lerp(Graph.Color(FLinearColor::White), Graph.Color(FLinearColor(1.5f, 1.22f, 0.55f)), Dry);
		const FPlantPin Color = Graph.Mul(Graph.Mul(Graph.Power({ Vertex.Expression, 0 }, 2.2f), Straw), Graph.MacroVariation(Macro, 0.1f));
		Graph.Output(Color, MP_BaseColor);
		Graph.Output(Graph.BothSidesNormal(), MP_Normal);
		Graph.Output(Graph.Scalar(0.78f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.28f), MP_Specular);

		const FPlantPin FadeDistance = Graph.ScalarParameter(TEXT("FadeDistance"), 4000.f);
		const FPlantPin Distance = Graph.Distance(Graph.CameraPosition(), World);
		const FPlantPin FadeStart = Graph.Mul(FadeDistance, Graph.Scalar(0.72f));
		const FPlantPin Fade = Graph.Saturate(Graph.Div(Graph.Sub(Distance, FadeStart), Graph.Mul(FadeDistance, Graph.Scalar(0.28f))));
		const FPlantPin Sink = Graph.Mul(Graph.Mul(Up, Graph.ScalarParameter(TEXT("Height"), 60.f)), Fade);
		const FPlantPin Sway = Graph.Wind(Graph.Mul(Up, Up), 9.f, 1.9f, 3.f);
		Graph.Output(Graph.Add(Sway, Graph.Mul(Graph.Color(FLinearColor(0.f, 0.f, -1.f)), Sink)), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeGrassInstance(UMaterial* Parent, const TCHAR* Name, float Height)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !Parent)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Height")), Height);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Plant geometry. Section 0 is bark (M_BD_Bark), section 1 leaves (M_BD_Leaves); vertex alpha is the wind weight.

	constexpr int32 BarkSection = 0;
	constexpr int32 LeafSection = 1;

	FLinearColor WithWind(const FLinearColor& Tint, float Wind)
	{
		return FLinearColor(Tint.R, Tint.G, Tint.B, FMath::Clamp(Wind, 0.f, 1.f));
	}

	/** A bark-textured tube from Base to Top (UV: once round, every 1.5 m up). */
	/**
	 * A bark tube from Base to Top. Its ends run on past the joint by Overlap of their radius, into the piece before
	 * and after it, so a trunk or branch that bends shows no wedge of sky at the joint; the top is closed with a low
	 * dome, so a cut-off limb or the trunk's fork never shows an open hole.
	 */
	void AddBarkTube(FIronveilMeshBuilder& Mesh, const FVector3f& InBase, const FVector3f& InTop, float BaseRadius, float TopRadius, int32 Sides,
		const FLinearColor& Tint, float WindBase, float WindTop, float Overlap = 0.45f)
	{
		const FVector3f Axis = (InTop - InBase).GetSafeNormal();
		const FVector3f Base = InBase - Axis * BaseRadius * Overlap;
		const FVector3f Top = InTop + Axis * TopRadius * Overlap;
		const FVector3f Side = (FMath::Abs(Axis.Z) < 0.95f ? FVector3f::CrossProduct(Axis, FVector3f::UpVector) : FVector3f::CrossProduct(Axis, FVector3f::ForwardVector)).GetSafeNormal();
		const FVector3f Other = FVector3f::CrossProduct(Axis, Side);
		const float Length = (Top - Base).Size();
		TArray<int32> Bottom;
		TArray<int32> Upper;
		TArray<FVector3f> Outs;
		for (int32 Index = 0; Index <= Sides; ++Index)
		{
			const float Angle = 2.f * PI * Index / Sides;
			const FVector3f Out = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
			const float U = static_cast<float>(Index) / Sides;
			Bottom.Add(Mesh.AddVertex(Base + Out * BaseRadius, Out, WithWind(Tint, WindBase), FVector2f(U, 0.f)));
			Upper.Add(Mesh.AddVertex(Top + Out * TopRadius, Out, WithWind(Tint, WindTop), FVector2f(U, Length / 150.f)));
			Outs.Add(Out);
		}
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			Mesh.AddQuad(BarkSection, Bottom[Index], Bottom[Index + 1], Upper[Index + 1], Upper[Index], (Outs[Index] + Outs[Index + 1]).GetSafeNormal());
		}
		const int32 Cap = Mesh.AddVertex(Top + Axis * TopRadius * 0.35f, Axis, WithWind(Tint, WindTop), FVector2f(0.5f, Length / 150.f));
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			Mesh.AddTriangle(BarkSection, Upper[Index], Upper[Index + 1], Cap, Axis);
		}
	}

	/** A knot of bark where limbs leave the trunk or branches leave a limb, closing the joint from every side. */
	void AddBarkKnot(FIronveilMeshBuilder& Mesh, const FVector3f& Center, float Radius, const FLinearColor& Tint, float Wind, int32 Seed)
	{
		Mesh.AddBlob(BarkSection, Center, FVector3f(Radius, Radius, Radius * 0.8f), 1, 0.08f, Seed, [&Tint, Wind](const FVector3f&) { return WithWind(Tint, Wind); });
	}

	/**
	 * One leaf card: a square of Size facing Facing (turned by Roll), showing Region. Its normals lean out from the
	 * crown's centre, so the crown is lit like a round mass of leaves rather than flat planes.
	 */
	void AddLeafCard(FIronveilMeshBuilder& Mesh, const FVector3f& Center, const FVector3f& Facing, float Roll, float Size, const FAtlasRegion& Region,
		const FLinearColor& Tint, float Wind, const FVector3f& CrownCenter)
	{
		const FVector3f Normal = Facing.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		const FVector3f Helper = FMath::Abs(Normal.Z) < 0.95f ? FVector3f::UpVector : FVector3f::ForwardVector;
		const FVector3f U0 = FVector3f::CrossProduct(Helper, Normal).GetSafeNormal();
		const FVector3f V0 = FVector3f::CrossProduct(Normal, U0);
		const FVector3f U = U0 * FMath::Cos(Roll) + V0 * FMath::Sin(Roll);
		const FVector3f V = V0 * FMath::Cos(Roll) - U0 * FMath::Sin(Roll);
		const float Half = Size * 0.5f;
		const FVector3f Corners[4] = { Center - U * Half - V * Half, Center + U * Half - V * Half, Center + U * Half + V * Half, Center - U * Half + V * Half };
		const FVector2f UVs[4] = { { Region.Min.X, Region.Max.Y }, { Region.Max.X, Region.Max.Y }, { Region.Max.X, Region.Min.Y }, { Region.Min.X, Region.Min.Y } };
		int32 Indices[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const FVector3f Out = (Corners[Corner] - CrownCenter).GetSafeNormal(UE_SMALL_NUMBER, Normal);
			Indices[Corner] = Mesh.AddVertex(Corners[Corner], FMath::Lerp(Normal, Out, 0.75f).GetSafeNormal(), WithWind(Tint, Wind), UVs[Corner]);
		}
		Mesh.AddQuad(LeafSection, Indices[0], Indices[1], Indices[2], Indices[3], Normal);
	}

	FVector3f RandomDirection(FRandomStream& Random, float MinZ)
	{
		FVector3f Direction = FVector3f(Random.VRand());
		Direction.Z = FMath::Max(Direction.Z, MinZ);
		return Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
	}

	/** Cards filling an ellipsoid crown, mostly near its surface, lighter on top and darker inside and underneath. */
	void AddCrown(FIronveilMeshBuilder& Mesh, const FVector3f& Center, const FVector3f& Radii, int32 Cards, float CardSize, const FAtlasRegion& Region,
		const FLinearColor& Dark, const FLinearColor& Light, FRandomStream& Random, float MinZ = -1.f, float Wind = 1.f)
	{
		for (int32 Card = 0; Card < Cards; ++Card)
		{
			const FVector3f Direction = RandomDirection(Random, MinZ);
			const float Reach = FMath::Pow(Random.FRand(), 0.55f) * 0.85f;
			const FVector3f Position = Center + Direction * Radii * Reach;
			const FVector3f Facing = (Direction + FVector3f(Random.VRand()) * 0.55f).GetSafeNormal(UE_SMALL_NUMBER, Direction);
			const float Lit = FMath::Clamp(0.45f + 0.35f * Direction.Z + 0.25f * Reach + Random.FRandRange(-0.15f, 0.15f), 0.f, 1.f);
			AddLeafCard(Mesh, Position, Facing, Random.FRandRange(0.f, 2.f * PI), CardSize * Random.FRandRange(0.8f, 1.2f), Region, FMath::Lerp(Dark, Light, Lit), Wind, Center);
		}
	}

	struct FTreeShape
	{
		float CrownWidth = 700.f;
		float CrownHeight = 500.f;
		float TrunkHeight = 420.f;
		float TrunkRadius = 30.f;
		int32 Limbs = 4;
		/** Leaf cards at full detail (fewer, larger ones further off). */
		int32 Cards = 160;
		float CardSize = 210.f;
		/** How high in the crown the branch tips reach, in crown half-heights round its middle. */
		FVector2f TipHeight = FVector2f(-0.35f, 0.75f);
		/** Each clump of leaves at a branch tip, as a share of the crown's width. */
		float ClumpSize = 0.21f;
		FAtlasRegion Region = AtlasBroad;
		FLinearColor Dark = FLinearColor(0.42f, 0.5f, 0.4f);
		FLinearColor Light = FLinearColor(1.f, 1.f, 0.92f);
		FLinearColor Bark = FLinearColor(0.8f, 0.75f, 0.7f);
		int32 Seed = 1;
	};

	/**
	 * A tree grown as a broadleaf grows: a flared, slightly bent trunk forking into main limbs that lean out, each
	 * splitting into branches whose tips carry clumps of leaf cards (and one clump inside each limb, one on top). The
	 * cards are lit lighter on top and toward the outside and darker deep inside and underneath, so the crown reads as
	 * masses of leaves with sky between them rather than one ball. LOD 1 keeps the limbs with fewer, larger cards;
	 * LOD 2 is a handful of big cards over the crown.
	 */
	void BuildCardTree(FIronveilMeshBuilder& Mesh, const FTreeShape& Shape, int32 LOD)
	{
		FRandomStream Random(Shape.Seed);
		const int32 Sides = LOD == 0 ? 8 : (LOD == 1 ? 5 : 4);
		const float R = Shape.TrunkRadius;
		const FVector3f Lean(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), 0.f);
		const FVector3f Foot(0.f, 0.f, -40.f);
		const FVector3f Flare(0.f, 0.f, 60.f);
		const FVector3f Bend = Lean * Shape.TrunkHeight * 0.05f + FVector3f(0.f, 0.f, Shape.TrunkHeight * 0.55f);
		const FVector3f Fork = Lean * Shape.TrunkHeight * 0.02f + FVector3f(Random.FRandRange(-20.f, 20.f), Random.FRandRange(-20.f, 20.f), Shape.TrunkHeight);
		AddBarkTube(Mesh, Foot, Flare, R * 1.4f, R, Sides, Shape.Bark * 0.8f, 0.f, 0.f);
		AddBarkTube(Mesh, Flare, Bend, R, R * 0.86f, Sides, Shape.Bark, 0.f, 0.03f);
		AddBarkTube(Mesh, Bend, Fork, R * 0.86f, R * 0.7f, Sides, Shape.Bark, 0.03f, 0.06f);
		if (LOD < 2)
		{
			AddBarkKnot(Mesh, Fork - FVector3f(0.f, 0.f, 10.f), R * 0.82f, Shape.Bark, 0.06f, Shape.Seed + 11);
		}
		const FVector3f CrownCenter(Fork.X, Fork.Y, Shape.TrunkHeight + Shape.CrownHeight * 0.45f);
		const FVector3f Radii(Shape.CrownWidth * 0.5f, Shape.CrownWidth * 0.5f, Shape.CrownHeight * 0.5f);
		const FLinearColor Dark = Shape.Dark;
		const FLinearColor Light = Shape.Light;

		if (LOD == 2)
		{
			AddCrown(Mesh, CrownCenter, Radii * 0.85f, 10, Shape.CardSize * 2.6f, Shape.Region, Dark, Light, Random, -0.4f);
			return;
		}

		struct FClump
		{
			FVector3f Center;
			float Radius;
		};
		TArray<FClump> Clumps;
		const int32 Branches = LOD == 0 ? 3 : 2;
		for (int32 Limb = 0; Limb < Shape.Limbs; ++Limb)
		{
			const float Angle = 2.f * PI * Limb / Shape.Limbs + Random.FRandRange(-0.35f, 0.35f);
			const FVector3f Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector3f LimbEnd = CrownCenter + (Out * Random.FRandRange(0.32f, 0.5f) + FVector3f(0.f, 0.f, Random.FRandRange(-0.2f, 0.3f))) * Radii;
			AddBarkTube(Mesh, Fork - FVector3f(0.f, 0.f, 15.f), LimbEnd, R * 0.58f, R * 0.3f, FMath::Max(Sides - 2, 3), Shape.Bark, 0.05f, 0.4f);
			AddBarkKnot(Mesh, LimbEnd, R * 0.36f, Shape.Bark, 0.4f, Shape.Seed + Limb);
			Clumps.Add({ LimbEnd + FVector3f(0.f, 0.f, Radii.Z * 0.15f), Shape.CrownWidth * Shape.ClumpSize * 0.9f });
			for (int32 Branch = 0; Branch < Branches; ++Branch)
			{
				const float BranchAngle = Angle + Random.FRandRange(-0.85f, 0.85f);
				const FVector3f Toward(FMath::Cos(BranchAngle) * Random.FRandRange(0.62f, 0.92f), FMath::Sin(BranchAngle) * Random.FRandRange(0.62f, 0.92f),
					Random.FRandRange(Shape.TipHeight.X, Shape.TipHeight.Y));
				const FVector3f Tip = CrownCenter + Toward * Radii;
				// The branch stops short of its clump's middle, hidden among the leaves.
				AddBarkTube(Mesh, LimbEnd, FMath::Lerp(LimbEnd, Tip, 0.82f), R * 0.28f, R * 0.08f, 3, Shape.Bark, 0.4f, 0.85f);
				Clumps.Add({ Tip, static_cast<float>(Shape.CrownWidth * Shape.ClumpSize * Random.FRandRange(0.85f, 1.15f)) });
			}
		}
		Clumps.Add({ CrownCenter + FVector3f(0.f, 0.f, Radii.Z * 0.6f), Shape.CrownWidth * Shape.ClumpSize });

		const int32 Cards = LOD == 0 ? Shape.Cards : FMath::Max(Shape.Cards * 2 / 5, 12);
		const float CardSize = LOD == 0 ? Shape.CardSize : Shape.CardSize * 1.35f;
		for (int32 Card = 0; Card < Cards; ++Card)
		{
			const FClump& Clump = Clumps[Card % Clumps.Num()];
			const FVector3f Direction = RandomDirection(Random, -0.5f);
			const FVector3f Position = Clump.Center + Direction * Clump.Radius * FMath::Pow(Random.FRand(), 0.5f);
			const FVector3f InCrown = (Position - CrownCenter) / Radii;
			// Lighter on top and toward the outside of the crown, and on each clump's upper side; darker deep inside.
			const float Lit = FMath::Clamp(0.15f + 0.3f * (InCrown.Z * 0.5f + 0.5f) + 0.3f * FMath::Min(InCrown.Size(), 1.f) + 0.2f * (Direction.Z * 0.5f + 0.5f)
				+ Random.FRandRange(-0.08f, 0.08f), 0.f, 1.f);
			const FVector3f Facing = (Direction + FVector3f(Random.VRand()) * 0.5f).GetSafeNormal(UE_SMALL_NUMBER, Direction);
			AddLeafCard(Mesh, Position, Facing, Random.FRandRange(0.f, 2.f * PI), CardSize * Random.FRandRange(0.75f, 1.2f), Shape.Region, FMath::Lerp(Dark, Light, Lit), 1.f, CrownCenter);
		}
	}

	/**
	 * A mast tree (debdaru): a straight trunk nearly to the top under a tall, narrow column of drooping leaves, widest a
	 * third of the way up and tapering to a point.
	 */
	void BuildColumnTree(FIronveilMeshBuilder& Mesh, float Height, float Width, int32 Seed, int32 LOD)
	{
		FRandomStream Random(Seed);
		const int32 Sides = LOD == 0 ? 7 : (LOD == 1 ? 5 : 4);
		const FLinearColor Bark(0.72f, 0.68f, 0.62f);
		AddBarkTube(Mesh, FVector3f(0.f, 0.f, -40.f), FVector3f(Random.FRandRange(-10.f, 10.f), Random.FRandRange(-10.f, 10.f), Height * 0.86f), Width * 0.075f, Width * 0.02f, Sides, Bark, 0.f,
			0.25f);
		const FLinearColor Dark(0.28f, 0.36f, 0.25f);
		const FLinearColor Light(0.72f, 0.86f, 0.6f);
		auto Profile = [&](float T)
		{
			// The column's half-width at height share T: growing in from the bottom tier, widest at a third, to a point.
			return T < 0.33f ? FMath::Lerp(0.55f, 1.f, T / 0.33f) : FMath::Pow(1.f - (T - 0.33f) / 0.67f, 0.8f);
		};
		if (LOD == 2)
		{
			AddCrown(Mesh, FVector3f(0.f, 0.f, Height * 0.55f), FVector3f(Width * 0.42f, Width * 0.42f, Height * 0.4f), 12, Width * 0.9f, AtlasBroad, Dark, Light, Random, -0.6f, 0.6f);
			return;
		}
		const int32 Tiers = LOD == 0 ? 15 : 8;
		const int32 PerTier = LOD == 0 ? 14 : 7;
		const float CardSize = LOD == 0 ? Width * 0.42f : Width * 0.6f;
		for (int32 Tier = 0; Tier < Tiers; ++Tier)
		{
			const float T = static_cast<float>(Tier) / (Tiers - 1);
			const float Z = Height * (0.14f + 0.84f * T);
			const float Reach = Width * 0.5f * Profile(T);
			if (LOD == 0 && Tier % 2 == 0)
			{
				for (int32 Branch = 0; Branch < 3; ++Branch)
				{
					const float Yaw = Tier * 0.9f + Branch * 2.1f;
					const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
					AddBarkTube(Mesh, FVector3f(0.f, 0.f, Z), FVector3f(0.f, 0.f, Z - 25.f) + Out * Reach * 0.8f, 6.f, 2.f, 3, Bark, 0.3f, 0.6f);
				}
			}
			for (int32 Card = 0; Card < PerTier; ++Card)
			{
				const float Yaw = Random.FRandRange(0.f, 2.f * PI);
				const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
				const float Spread = Reach * Random.FRandRange(0.35f, 1.f);
				const FVector3f Position = Out * Spread + FVector3f(0.f, 0.f, Z - Spread * 0.25f + Random.FRandRange(-30.f, 30.f));
				// Leaves hang: the cards face out and down a little.
				const FVector3f Facing = (Out * 0.75f + FVector3f(0.f, 0.f, -0.35f) + FVector3f(Random.VRand()) * 0.3f).GetSafeNormal();
				const float Lit = FMath::Clamp(0.25f + 0.45f * Spread / FMath::Max(Reach, 1.f) + 0.25f * T + Random.FRandRange(-0.1f, 0.1f), 0.f, 1.f);
				AddLeafCard(Mesh, Position, Facing, Random.FRandRange(0.f, 2.f * PI), CardSize * Random.FRandRange(0.8f, 1.15f), AtlasBroad, FMath::Lerp(Dark, Light, Lit), 0.4f + 0.6f * T,
					FVector3f(0.f, 0.f, Z));
			}
		}
	}

	/**
	 * A Japanese black pine: a leaning, twisting trunk with a few long branches held out level, each ending in a flat
	 * cloud of dark needles, as they grow by the sea in Japanese gardens.
	 */
	void BuildPineTree(FIronveilMeshBuilder& Mesh, float Scale, int32 Seed, int32 LOD)
	{
		FRandomStream Random(Seed);
		const int32 Sides = LOD == 0 ? 7 : (LOD == 1 ? 5 : 4);
		const FLinearColor Bark(0.55f, 0.48f, 0.42f);
		const FVector3f Trunk[] = { FVector3f(0.f, 0.f, -30.f), FVector3f(70.f, 25.f, 240.f) * Scale, FVector3f(160.f, -15.f, 470.f) * Scale, FVector3f(205.f, 45.f, 660.f) * Scale };
		for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Trunk); ++Index)
		{
			const float R0 = 28.f * Scale * (1.f - 0.25f * Index);
			AddBarkTube(Mesh, Trunk[Index], Trunk[Index + 1], R0, R0 * 0.78f, Sides, Bark, Index * 0.15f, (Index + 1) * 0.15f);
		}
		const FLinearColor Dark(0.2f, 0.3f, 0.19f);
		const FLinearColor Light(0.5f, 0.62f, 0.42f);
		const int32 PadCards = LOD == 0 ? 34 : (LOD == 1 ? 13 : 5);
		const float CardSize = (LOD == 0 ? 135.f : (LOD == 1 ? 190.f : 270.f)) * Scale;
		const int32 Branches = 5;
		for (int32 Branch = 0; Branch < Branches; ++Branch)
		{
			const float T = 0.35f + 0.6f * Branch / (Branches - 1);
			const int32 Segment = FMath::Min(FMath::FloorToInt(T * 3.f), 2);
			const FVector3f From = FMath::Lerp(Trunk[Segment], Trunk[Segment + 1], T * 3.f - Segment);
			const float Yaw = Branch * 2.35f + Random.FRandRange(-0.3f, 0.3f);
			const float Length = Random.FRandRange(170.f, 310.f) * Scale * (1.1f - 0.4f * T);
			const FVector3f End = From + FVector3f(FMath::Cos(Yaw) * Length, FMath::Sin(Yaw) * Length, Random.FRandRange(-20.f, 40.f) * Scale);
			if (LOD < 2)
			{
				AddBarkTube(Mesh, From, End, 9.f * Scale, 4.f * Scale, FMath::Max(Sides - 2, 3), Bark, 0.3f, 0.6f);
			}
			const float Pad = Random.FRandRange(170.f, 230.f) * Scale;
			AddCrown(Mesh, End + FVector3f(0.f, 0.f, 25.f * Scale), FVector3f(Pad, Pad * 0.9f, Pad * 0.38f), PadCards, CardSize, AtlasFine, Dark, Light, Random, -0.2f, 0.7f);
		}
		AddCrown(Mesh, Trunk[3] + FVector3f(0.f, 0.f, 40.f * Scale), FVector3f(200.f, 185.f, 75.f) * Scale, PadCards, CardSize, AtlasFine, Dark, Light, Random, -0.2f, 0.8f);
	}

	/** A mangrove on arching prop roots under a low, wide, dark crown. */
	void BuildCardMangrove(FIronveilMeshBuilder& Mesh, int32 LOD)
	{
		FRandomStream Random(41);
		const FLinearColor Bark(0.6f, 0.55f, 0.5f);
		const int32 Sides = LOD == 0 ? 6 : 4;
		AddBarkTube(Mesh, FVector3f(0.f, 0.f, 90.f), FVector3f(0.f, 0.f, 360.f), 20.f, 13.f, Sides, Bark, 0.f, 0.1f);
		const int32 Roots = LOD == 0 ? 8 : (LOD == 1 ? 4 : 0);
		for (int32 Root = 0; Root < Roots; ++Root)
		{
			const float Yaw = 2.f * PI * Root / Roots + Random.FRandRange(-0.3f, 0.3f);
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Top(0.f, 0.f, 120.f + Random.FRandRange(0.f, 40.f));
			const FVector3f Knee = Out * 90.f + FVector3f(0.f, 0.f, 110.f);
			const FVector3f Foot = Out * Random.FRandRange(150.f, 180.f) - FVector3f(0.f, 0.f, 20.f);
			AddBarkTube(Mesh, Top, Knee, 7.f, 6.f, 4, Bark, 0.f, 0.f);
			AddBarkTube(Mesh, Knee, Foot, 6.f, 5.f, 4, Bark, 0.f, 0.f);
		}
		const int32 Cards = LOD == 0 ? 46 : (LOD == 1 ? 18 : 7);
		const float Size = LOD == 0 ? 170.f : (LOD == 1 ? 230.f : 380.f);
		AddCrown(Mesh, FVector3f(0.f, 0.f, 450.f), FVector3f(260.f, 260.f, 130.f), Cards, Size, AtlasFine, FLinearColor(0.4f, 0.45f, 0.4f), FLinearColor(0.75f, 0.8f, 0.7f), Random, -0.3f);
	}

	/**
	 * A bush: a dense, rounded mass of small leaf cards over a few stems, darker deep inside, lighter on top; the wide one
	 * is lower and broader, two masses grown together. Bushes never sway: no wind weight anywhere on them, so they stand
	 * still however a player moves round or through them.
	 */
	void BuildCardBush(FIronveilMeshBuilder& Mesh, int32 LOD, bool bWide = false)
	{
		FRandomStream Random(bWide ? 53 : 52);
		const FLinearColor Stem(0.55f, 0.5f, 0.45f);
		if (LOD == 0)
		{
			for (int32 Index = 0; Index < 5; ++Index)
			{
				const float Yaw = Index * 1.26f + Random.FRandRange(-0.2f, 0.2f);
				AddBarkTube(Mesh, FVector3f(0.f, 0.f, -5.f), FVector3f(FMath::Cos(Yaw) * 45.f, FMath::Sin(Yaw) * 45.f, 75.f), 3.5f, 1.5f, 3, Stem, 0.f, 0.f);
			}
		}
		const FVector3f Radii = bWide ? FVector3f(130.f, 105.f, 58.f) : FVector3f(90.f, 84.f, 76.f);
		const int32 Cards = LOD == 0 ? (bWide ? 52 : 44) : (LOD == 1 ? 18 : 8);
		const float Size = LOD == 0 ? 80.f : (LOD == 1 ? 115.f : 170.f);
		const FLinearColor Dark(0.3f, 0.37f, 0.27f);
		const FLinearColor Light(0.74f, 0.82f, 0.62f);
		AddCrown(Mesh, FVector3f(0.f, 0.f, Radii.Z * 0.95f), Radii, Cards, Size, AtlasBroad, Dark, Light, Random, -0.3f, 0.f);
		if (bWide)
		{
			AddCrown(Mesh, FVector3f(85.f, -55.f, Radii.Z * 0.8f), Radii * 0.68f, Cards / 2, Size, AtlasBroad, Dark, Light, Random, -0.3f, 0.f);
		}
	}

	void BuildCardBamboo(FIronveilMeshBuilder& Mesh, int32 LOD)
	{
		FRandomStream Random(74);
		const int32 Culms = LOD == 0 ? 14 : (LOD == 1 ? 7 : 4);
		const FLinearColor Culm(0.55f, 0.62f, 0.3f);
		for (int32 Index = 0; Index < Culms; ++Index)
		{
			const float Yaw = 2.f * PI * Index / Culms + Random.FRandRange(0.f, 0.6f);
			const float Spread = Random.FRandRange(0.f, 35.f);
			const FVector3f Base(FMath::Cos(Yaw) * Spread, FMath::Sin(Yaw) * Spread, -10.f);
			const FVector3f Lean = FVector3f(FMath::Cos(Yaw) * 0.14f, FMath::Sin(Yaw) * 0.14f, 1.f).GetSafeNormal();
			const float Height = Random.FRandRange(850.f, 1100.f);
			const FVector3f Top = Base + Lean * Height;
			AddBarkTube(Mesh, Base, Top, 5.f, 3.f, LOD == 0 ? 5 : 3, Culm, 0.f, 0.9f);
			const int32 Sprays = LOD == 0 ? 5 : (LOD == 1 ? 2 : 1);
			for (int32 Spray = 0; Spray < Sprays; ++Spray)
			{
				const float T = 0.5f + 0.48f * (Spray + 0.5f) / Sprays;
				const FVector3f Out(FMath::Cos(Yaw + Spray * 1.3f), FMath::Sin(Yaw + Spray * 1.3f), 0.f);
				const FVector3f Center = Base + Lean * Height * T + Out * 70.f;
				AddLeafCard(Mesh, Center, (Out + FVector3f(0.f, 0.f, 0.4f)).GetSafeNormal(), Random.FRandRange(-0.4f, 0.4f), LOD == 2 ? 300.f : 170.f, AtlasBamboo,
					FMath::Lerp(FLinearColor(0.55f, 0.6f, 0.5f), FLinearColor(1.f, 1.f, 0.9f), T), T, Base + Lean * Height * T);
			}
		}
	}

	/** A coconut palm: a leaning, curving trunk with a crown of drooping fronds and a few coconuts. Tall: a taller,
	 * straighter palm with a few fronds fewer. */
	void BuildCardPalm(FIronveilMeshBuilder& Mesh, int32 LOD, bool bTall = false)
	{
		FRandomStream Random(bTall ? 86 : 85);
		const float Height = bTall ? 1150.f : 900.f;
		const float Curve = bTall ? 50.f : 120.f;
		const int32 Segments = LOD == 0 ? 8 : 4;
		auto TrunkAt = [Height, Curve](float T) { return FVector3f(Curve * T * T, 0.f, Height * T); };
		const FLinearColor TrunkColor(0.7f, 0.65f, 0.58f);
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const float T0 = static_cast<float>(Segment) / Segments;
			const float T1 = static_cast<float>(Segment + 1) / Segments;
			AddBarkTube(Mesh, TrunkAt(T0), TrunkAt(T1), FMath::Lerp(22.f, 14.f, T0), FMath::Lerp(22.f, 14.f, T1), LOD == 0 ? 6 : 4, TrunkColor, T0 * 0.3f, T1 * 0.3f);
		}
		const FVector3f Crown = TrunkAt(1.f);
		const int32 Fronds = (LOD == 0 ? 13 : (LOD == 1 ? 8 : 5)) - (bTall ? 1 : 0);
		const int32 Steps = LOD == 0 ? 7 : 3;
		for (int32 Frond = 0; Frond < Fronds; ++Frond)
		{
			const float Yaw = 2.f * PI * (Frond + Random.FRandRange(0.f, 0.3f)) / Fronds;
			const FVector3f Out(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Out.Y, Out.X, 0.f);
			const float Length = Random.FRandRange(400.f, 480.f);
			const float Lift = Random.FRandRange(0.1f, 0.6f);
			const float HalfWidth = 85.f;
			int32 Previous[3] = { INDEX_NONE, INDEX_NONE, INDEX_NONE };
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const FVector3f Rib = Crown + Out * Length * T + FVector3f(0.f, 0.f, Length * (Lift * T - 0.9f * T * T));
				// Leaflets droop either side of the rib, so the frond is a shallow V.
				const FVector3f Droop(0.f, 0.f, -HalfWidth * 0.45f);
				const float U = FMath::Lerp(AtlasPalm.Min.X + AtlasInset, AtlasPalm.Max.X - AtlasInset, T);
				const FLinearColor Tint = WithWind(FMath::Lerp(FLinearColor(0.8f, 0.85f, 0.75f), FLinearColor::White, T), 0.35f + 0.65f * T);
				int32 Row[3];
				Row[0] = Mesh.AddVertex(Rib - Across * HalfWidth + Droop, (FVector3f::UpVector - Across * 0.4f).GetSafeNormal(), Tint, FVector2f(U, AtlasPalm.Min.Y + AtlasInset));
				Row[1] = Mesh.AddVertex(Rib, FVector3f::UpVector, Tint, FVector2f(U, (AtlasPalm.Min.Y + AtlasPalm.Max.Y) * 0.5f));
				Row[2] = Mesh.AddVertex(Rib + Across * HalfWidth + Droop, (FVector3f::UpVector + Across * 0.4f).GetSafeNormal(), Tint, FVector2f(U, AtlasPalm.Max.Y - AtlasInset));
				if (Step > 0)
				{
					Mesh.AddQuad(LeafSection, Previous[0], Row[0], Row[1], Previous[1], FVector3f::UpVector);
					Mesh.AddQuad(LeafSection, Previous[1], Row[1], Row[2], Previous[2], FVector3f::UpVector);
				}
				FMemory::Memcpy(Previous, Row, sizeof(Row));
			}
		}
		if (LOD == 0)
		{
			for (int32 Nut = 0; Nut < 4; ++Nut)
			{
				const float Yaw = Nut * PI * 0.5f + 0.4f;
				const FVector3f Center = Crown + FVector3f(FMath::Cos(Yaw) * 22.f, FMath::Sin(Yaw) * 22.f, -28.f);
				AddBarkTube(Mesh, Center - FVector3f(0.f, 0.f, 12.f), Center + FVector3f(0.f, 0.f, 12.f), 12.f, 10.f, 5, FLinearColor(0.55f, 0.6f, 0.25f), 0.3f, 0.3f);
			}
		}
	}

	/** A banana plant: a short pseudo-stem and broad, arching, torn leaves. */

	FIronveilMeshCollisionShapes TrunkShape(float Radius, float Height)
	{
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, Height * 0.5f), Radius, FMath::Max(Height - Radius * 2.f, 0.f) });
		return Shapes;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Ground cover clumps: blades of geometry (opaque, so no overdraw from cut-out cards), vertex colour from root to tip.

	/** One blade from Base, leaning along Bend as it rises; Segments quads tapering to a point. */
	void AddBlade(FIronveilMeshBuilder& Mesh, const FVector3f& Base, float Yaw, float Height, float Width, float Bend, int32 Segments,
		const FLinearColor& Root, const FLinearColor& Tip)
	{
		const FVector3f Facing(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
		const FVector3f Across(-Facing.Y, Facing.X, 0.f);
		// Lit mostly as if facing the sky, so blades read the same from either side.
		const FVector3f Normal = (FVector3f::UpVector * 0.75f + Facing * 0.25f).GetSafeNormal();
		int32 PreviousLeft = INDEX_NONE;
		int32 PreviousRight = INDEX_NONE;
		for (int32 Step = 0; Step <= Segments; ++Step)
		{
			const float T = static_cast<float>(Step) / Segments;
			const FVector3f Spine = Base + FVector3f(0.f, 0.f, Height * T * (1.f - 0.25f * Bend * T)) + Facing * Bend * Height * T * T;
			FLinearColor Color = FMath::Lerp(Root, Tip, T);
			Color.A = T;
			if (Step == Segments)
			{
				const int32 Point = Mesh.AddVertex(Spine, Normal, Color);
				Mesh.AddTriangle(0, PreviousLeft, PreviousRight, Point, Facing);
				break;
			}
			const float Half = Width * 0.5f * FMath::Pow(1.f - T, 0.8f);
			const int32 Left = Mesh.AddVertex(Spine - Across * Half, Normal, Color);
			const int32 Right = Mesh.AddVertex(Spine + Across * Half, Normal, Color);
			if (Step > 0)
			{
				Mesh.AddQuad(0, PreviousLeft, PreviousRight, Right, Left, Facing);
			}
			PreviousLeft = Left;
			PreviousRight = Right;
		}
	}

	FVector3f ClumpPoint(FRandomStream& Random, float Radius)
	{
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const float Reach = FMath::Sqrt(Random.FRand()) * Radius;
		return FVector3f(FMath::Cos(Angle) * Reach, FMath::Sin(Angle) * Reach, 0.f);
	}

	const FLinearColor GrassRoot(0.035f, 0.07f, 0.014f);
	const FLinearColor GrassTips[] = { { 0.15f, 0.27f, 0.05f }, { 0.19f, 0.3f, 0.06f }, { 0.12f, 0.23f, 0.04f }, { 0.25f, 0.28f, 0.08f } };

	void BuildShortGrass(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(301);
		const int32 Blades = bDetailed ? 26 : 14;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 26.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(20.f, 42.f), Random.FRandRange(2.2f, 3.4f), Random.FRandRange(0.2f, 0.5f),
				bDetailed ? 2 : 1, GrassRoot, GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))]);
		}
	}

	void BuildTallGrass(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(302);
		const int32 Blades = bDetailed ? 30 : 15;
		const FLinearColor TallTips[] = { { 0.17f, 0.27f, 0.05f }, { 0.23f, 0.28f, 0.07f }, { 0.14f, 0.24f, 0.045f }, { 0.31f, 0.28f, 0.1f } };
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			const FVector3f Base = ClumpPoint(Random, 32.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(48.f, 95.f), Random.FRandRange(2.2f, 3.2f), Random.FRandRange(0.25f, 0.6f),
				bDetailed ? 3 : 2, GrassRoot, TallTips[Random.RandHelper(UE_ARRAY_COUNT(TallTips))]);
		}
		// Seed stalks standing over the blades, a straw-coloured head on each.
		const int32 Stalks = bDetailed ? 3 : 1;
		const FLinearColor Straw(0.2f, 0.18f, 0.09f);
		for (int32 Stalk = 0; Stalk < Stalks; ++Stalk)
		{
			const FVector3f Base = ClumpPoint(Random, 20.f);
			const float Yaw = Random.FRandRange(0.f, 2.f * PI);
			const float Height = Random.FRandRange(85.f, 115.f);
			AddBlade(Mesh, Base, Yaw, Height, 0.7f, 0.12f, bDetailed ? 2 : 1, GrassRoot, Straw);
			const FVector3f Head = Base + FVector3f(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * 0.12f * Height + FVector3f(0.f, 0.f, Height * 0.97f);
			for (int32 Side = 0; Side < (bDetailed ? 2 : 1); ++Side)
			{
				AddBlade(Mesh, Head - FVector3f(0.f, 0.f, 12.f), Yaw + Side * PI * 0.5f, 13.f, 1.3f, 0.f, 1, Straw, Scaled(Straw, 1.1f));
			}
		}
	}

	void BuildFlowers(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(303);
		const FLinearColor Petals[] = { { 0.7f, 0.12f, 0.3f }, { 0.78f, 0.78f, 0.72f }, { 0.75f, 0.5f, 0.04f }, { 0.35f, 0.12f, 0.6f }, { 0.8f, 0.3f, 0.45f } };
		for (int32 Blade = 0; Blade < (bDetailed ? 8 : 4); ++Blade)
		{
			AddBlade(Mesh, ClumpPoint(Random, 18.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(14.f, 26.f), 2.f, 0.4f, 1, GrassRoot, GrassTips[Random.RandHelper(UE_ARRAY_COUNT(GrassTips))]);
		}
		const FLinearColor Petal = Petals[Random.RandHelper(UE_ARRAY_COUNT(Petals))];
		const int32 Stems = bDetailed ? 7 : 4;
		for (int32 Stem = 0; Stem < Stems; ++Stem)
		{
			const FVector3f Base = ClumpPoint(Random, 20.f);
			const float Height = Random.FRandRange(22.f, 42.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Height, 0.8f, 0.05f, 1, GrassRoot, FLinearColor(0.06f, 0.12f, 0.02f));
			// The head: five petals round a centre, facing up.
			const FVector3f Head = Base + FVector3f(0.f, 0.f, Height);
			const FLinearColor Color = FLinearColor(Petal.R, Petal.G, Petal.B, 1.f) * Random.FRandRange(0.85f, 1.1f);
			const FLinearColor HeadColor(Color.R, Color.G, Color.B, 1.f);
			const int32 Middle = Mesh.AddVertex(Head + FVector3f(0.f, 0.f, 0.5f), FVector3f::UpVector, FLinearColor(0.6f, 0.45f, 0.05f, 1.f));
			const float Radius = Random.FRandRange(2.4f, 3.6f);
			const int32 PetalCount = bDetailed ? 5 : 3;
			for (int32 Index = 0; Index < PetalCount; ++Index)
			{
				const float A0 = 2.f * PI * Index / PetalCount;
				const float A1 = A0 + 2.f * PI / PetalCount * 0.8f;
				const int32 V0 = Mesh.AddVertex(Head + FVector3f(FMath::Cos(A0), FMath::Sin(A0), 0.15f) * Radius, FVector3f::UpVector, HeadColor);
				const int32 V1 = Mesh.AddVertex(Head + FVector3f(FMath::Cos(A1), FMath::Sin(A1), 0.15f) * Radius, FVector3f::UpVector, HeadColor);
				Mesh.AddTriangle(0, Middle, V0, V1, FVector3f::UpVector);
			}
		}
	}

	void BuildReeds(FIronveilMeshBuilder& Mesh, bool bDetailed)
	{
		FRandomStream Random(304);
		const FLinearColor ReedRoot(0.03f, 0.04f, 0.015f);
		const FLinearColor ReedTips[] = { { 0.11f, 0.16f, 0.04f }, { 0.15f, 0.17f, 0.05f }, { 0.08f, 0.13f, 0.03f } };
		const int32 Blades = bDetailed ? 14 : 7;
		for (int32 Blade = 0; Blade < Blades; ++Blade)
		{
			AddBlade(Mesh, ClumpPoint(Random, 30.f), Random.FRandRange(0.f, 2.f * PI), Random.FRandRange(120.f, 190.f), Random.FRandRange(2.4f, 3.4f),
				Random.FRandRange(0.12f, 0.35f), bDetailed ? 4 : 2, ReedRoot, ReedTips[Random.RandHelper(UE_ARRAY_COUNT(ReedTips))]);
		}
		const FLinearColor Cattail(0.13f, 0.075f, 0.035f);
		for (int32 Head = 0; Head < (bDetailed ? 3 : 1); ++Head)
		{
			const FVector3f Base = ClumpPoint(Random, 16.f);
			const float Height = Random.FRandRange(150.f, 185.f);
			AddBlade(Mesh, Base, Random.FRandRange(0.f, 2.f * PI), Height, 1.f, 0.f, 1, ReedRoot, FLinearColor(0.1f, 0.12f, 0.04f));
			// The brown spike just under the stalk's tip, as a slim four-sided column.
			const FVector3f Bottom = Base + FVector3f(0.f, 0.f, Height - 26.f);
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const float A0 = PI * 0.5f * Side;
				const float A1 = A0 + PI * 0.5f;
				const FVector3f D0(FMath::Cos(A0), FMath::Sin(A0), 0.f);
				const FVector3f D1(FMath::Cos(A1), FMath::Sin(A1), 0.f);
				const FVector3f Out = (D0 + D1).GetSafeNormal();
				const int32 B0 = Mesh.AddVertex(Bottom + D0 * 1.6f, Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.85f));
				const int32 B1 = Mesh.AddVertex(Bottom + D1 * 1.6f, Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.85f));
				const int32 T0 = Mesh.AddVertex(Bottom + D0 * 1.6f + FVector3f(0.f, 0.f, 20.f), Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.95f));
				const int32 T1 = Mesh.AddVertex(Bottom + D1 * 1.6f + FVector3f(0.f, 0.f, 20.f), Out, FLinearColor(Cattail.R, Cattail.G, Cattail.B, 0.95f));
				Mesh.AddQuad(0, B0, B1, T1, T0, Out);
			}
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Where the ground cover grows.

	/** Built-up ground: the towns, the yards and the beach front have little long grass. */
	double TownWeight(const FVector2D& P)
	{
		struct FArea { FVector2D Center; FVector2D HalfSize; };
		using namespace IronveilMapLayout;
		const FArea Areas[] = {
			{ On(OldTown, { 1201.0, 1240.0 }), { 120.0, 110.0 } }, { On(Port, { 1487.0, 327.0 }), { 92.0, 100.0 } }, { On(Cantonment, { 450.0, 1373.0 }), { 130.0, 95.0 } },
			{ On(BrickFields, { 520.0, 880.0 }), { 105.0, 75.0 } }, { On(ShipYard, { 1215.0, 345.0 }), { 130.0, 135.0 } }, { On(Fort, { 1580.0, 1250.0 }), { 75.0, 65.0 } },
		};
		double Weight = 0.0;
		for (const FArea& Area : Areas)
		{
			Weight = FMath::Max(Weight, FIronveilMapGeography::RectangleWeight(P, Area.Center, Area.HalfSize, 25.0));
		}
		return Weight;
	}

	uint8 CoverByte(double Value)
	{
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.0), 0, 255));
	}

	float Noise01(const FVector2D& P, double Scale, double Offset)
	{
		return 0.5f + 0.5f * FMath::PerlinNoise2D(FVector2D(P.X / Scale + Offset, P.Y / Scale - Offset));
	}

	FColor GroundCoverAt(const FIronveilMapKit& Kit, const FVector2D& P, float Height)
	{
		const FIronveilMapGeography& Geography = Kit.Geography;
		const double Road = Geography.RoadDistance(P);
		const double Paved = FMath::Max3(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::OldTown, { 1201.0, 1240.0 }), FVector2D(116.0, 108.0), 1.0),
			FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::On(IronveilMapLayout::Port, { 1487.0, 327.0 }), FVector2D(80.0, 90.0), 1.0),
			FMath::Max(FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::PalaceCenter, FVector2D(76.0, 66.0), 1.0),
				FIronveilMapGeography::RectangleWeight(P, IronveilMapLayout::QuarryCenter, FVector2D(41.0, 36.0), 1.0)));
		if (!Kit.IsFree(P, 0.4) || Road < 0.7 || Paved > 0.5)
		{
			return FColor(0, 0, 0, 0);
		}
		const double River = Geography.RiverDistance(P);
		const double Sea = Geography.SeaDistance(P);
		bool bPondEdge = false;
		for (const FVector3d& Pond : Geography.GetPonds())
		{
			bPondEdge |= FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z < 6.0;
		}
		const float Clumps = Noise01(P, 9.0, 3.1);

		// Reeds in the shallows and on the wet banks of the rivers, channels and ponds (not the salt sea).
		double Reeds = 0.0;
		if (Sea < -6.0 && (River < 8.0 || bPondEdge) && Height > -55.f && Height < 75.f)
		{
			Reeds = 0.9 * FMath::SmoothStep(-55.0, -25.0, static_cast<double>(Height)) * (1.0 - FMath::SmoothStep(35.0, 75.0, static_cast<double>(Height))) * (0.45 + 0.55 * Clumps);
		}
		if (Height < 12.f)
		{
			return FColor(0, 0, 0, CoverByte(Reeds));
		}

		const FLinearColor Ground = Geography.GroundWeights(P);
		const double Grass = (1.0 - Ground.R) * (1.0 - Ground.G) * (1.0 - 0.85 * Ground.B);
		const double Town = TownWeight(P);
		double Short = Grass * (0.45 + 0.55 * Noise01(P, 14.0, 0.7));
		// Young rice in the paddy fields reads as close green cover.
		Short = FMath::Max(Short, 0.85 * Ground.A);
		double Tall = Grass * FMath::SmoothStep(0.35, 0.62, static_cast<double>(Noise01(P, 55.0, 17.0))) * (1.0 - 0.85 * Town) * FMath::SmoothStep(1.5, 8.0, Road) * (1.0 - Ground.A);
		// Dune grass along the back of the beaches.
		Tall = FMath::Max(Tall, Ground.G * FMath::SmoothStep(-90.0, -35.0, Sea) * (1.0 - FMath::SmoothStep(-30.0, -14.0, Sea)) * 0.45 * Clumps);
		const double Flowers = Grass * FMath::SmoothStep(0.55, 0.78, static_cast<double>(Noise01(P, 28.0, 31.0))) * (1.0 - Town) * (1.0 - Ground.A) * 0.8;
		// Clumps of reeds on the mud flats and in the swamp.
		Reeds = FMath::Max(Reeds, Ground.B * FMath::SmoothStep(0.55, 0.75, static_cast<double>(Clumps)) * 0.55 * (Height < 150.f ? 1.0 : 0.0));
		return FColor(CoverByte(Short), CoverByte(Tall), CoverByte(Flowers), CoverByte(Reeds));
	}
}

bool IronveilMapFoliage::BuildPlants(UTexture2D* Macro, IronveilMapArt::FLibrary& Out)
{
	FLeafCanvas Atlas(LeafAtlasSize, FLinearColor(0.05f, 0.11f, 0.02f));
	PaintBroadCluster(Atlas, FPixelRect::Of(AtlasBroad, LeafAtlasSize, 6));
	PaintFineCluster(Atlas, FPixelRect::Of(AtlasFine, LeafAtlasSize, 6));
	PaintBambooCluster(Atlas, FPixelRect::Of(AtlasBamboo, LeafAtlasSize, 6));
	PaintPalmFrond(Atlas, FPixelRect::Of(AtlasPalm, LeafAtlasSize, 8));
	PaintBlossomCluster(Atlas, FPixelRect::Of(AtlasBlossom, LeafAtlasSize, 6));
	PaintMapleCluster(Atlas, FPixelRect::Of(AtlasMaple, LeafAtlasSize, 6));
	UTexture2D* LeafAtlas = SaveLeafTexture(TEXT("T_BD_LeafAtlas"), Atlas);
	UTexture2D* Bark = IronveilMapArt::SaveTexture(TEXT("T_BD_Bark"), 512, DrawBark(512), true, false, true);
	UMaterial* Leaves = LeafAtlas ? MakeLeavesMaterial(LeafAtlas, Macro) : nullptr;
	UMaterial* BarkMaterial = Bark ? MakeBarkMaterial(Bark, Macro) : nullptr;
	if (!Leaves || !BarkMaterial)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Bengal Delta plants: the leaf or bark material could not be made."));
		return false;
	}

	bool bOk = true;
	auto Save = [&](EMapMesh Kind, const TCHAR* Name, TFunctionRef<void(FIronveilMeshBuilder&, int32)> BuildIt, const FIronveilMeshCollisionShapes& Shapes, const TArray<float>& ScreenSizes)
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
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Name, Pointers, ScreenSizes, { BarkMaterial, Leaves }, Collision, Shapes);
		Out.Meshes[static_cast<int32>(Kind)] = Mesh;
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d / %d / %d triangles."), Name, LODs[0].NumTriangles(), LODs.Num() > 1 ? LODs[1].NumTriangles() : 0, LODs.Num() > 2 ? LODs[2].NumTriangles() : 0);
		bOk &= Mesh != nullptr;
	};
	const TArray<float> TreeLODs = { 1.f, 0.25f, 0.07f };
	// Bushes keep their full build until they are small on screen, so they never change shape near a player.
	const TArray<float> BushLODs = { 1.f, 0.05f, 0.02f };

	// The big trees: three designs (a round mango, a wide rain tree, a tall narrow mast tree), each in two sizes, so no
	// two neighbours look alike in shape or in size.

	// The mango: a short trunk under a dense, rounded dome of broad dark leaves, full to the ground; a young one.
	FTreeShape Mango;
	// A grown mango: about 11 m tall and as wide, a short stout trunk under a dense dome.
	Mango.CrownWidth = 1150.f;
	Mango.CrownHeight = 800.f;
	Mango.TrunkHeight = 300.f;
	Mango.TrunkRadius = 40.f;
	Mango.Limbs = 5;
	Mango.Cards = 300;
	Mango.CardSize = 205.f;
	Mango.ClumpSize = 0.24f;
	Mango.TipHeight = FVector2f(-0.55f, 0.75f);
	Mango.Dark = FLinearColor(0.34f, 0.42f, 0.32f);
	Mango.Light = FLinearColor(0.86f, 0.94f, 0.8f);
	Save(EMapMesh::TreeBroad, TEXT("SM_BD_TreeBroad"), [&Mango](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardTree(Mesh, Mango, LOD); }, TrunkShape(42.f, 360.f), TreeLODs);
	// A younger mango, not a sapling: about 8.5 m tall, 8.5 m across.
	FTreeShape YoungMango = Mango;
	YoungMango.CrownWidth = 850.f;
	YoungMango.CrownHeight = 620.f;
	YoungMango.TrunkHeight = 230.f;
	YoungMango.TrunkRadius = 30.f;
	YoungMango.Limbs = 4;
	YoungMango.Cards = 210;
	YoungMango.CardSize = 170.f;
	YoungMango.Seed = 3;
	Save(EMapMesh::TreeBroad2, TEXT("SM_BD_TreeBroad2"), [&YoungMango](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardTree(Mesh, YoungMango, LOD); }, TrunkShape(32.f, 280.f), TreeLODs);

	// The mast tree: tall and narrow as a cypress, drooping leaves; a young one.
	Save(EMapMesh::TreeBroad3, TEXT("SM_BD_TreeBroad3"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildColumnTree(Mesh, 1500.f, 430.f, 5, LOD); }, TrunkShape(30.f, 1300.f), TreeLODs);
	Save(EMapMesh::TreeColumn2, TEXT("SM_BD_TreeColumn2"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildColumnTree(Mesh, 1150.f, 350.f, 7, LOD); }, TrunkShape(24.f, 1000.f), TreeLODs);

	// The rain tree: a tall bare trunk under a wide, flat umbrella of fine leaves; a young one, half the spread.
	FTreeShape Rain;
	// A rain tree: a wide umbrella about 18 m across on a tall trunk, some 13 m up.
	Rain.CrownWidth = 1800.f;
	Rain.CrownHeight = 560.f;
	Rain.TrunkHeight = 720.f;
	Rain.TrunkRadius = 52.f;
	Rain.Limbs = 6;
	Rain.Cards = 320;
	Rain.CardSize = 300.f;
	Rain.TipHeight = FVector2f(-0.1f, 0.4f);
	Rain.ClumpSize = 0.17f;
	Rain.Region = AtlasFine;
	Rain.Dark = FLinearColor(0.48f, 0.53f, 0.43f);
	Rain.Light = FLinearColor(1.f, 1.f, 0.85f);
	Rain.Seed = 2;
	Save(EMapMesh::TreeRain, TEXT("SM_BD_TreeRain"), [&Rain](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardTree(Mesh, Rain, LOD); }, TrunkShape(54.f, 720.f), TreeLODs);
	// A younger rain tree, about 10 m tall and 12.5 m across.
	FTreeShape YoungRain = Rain;
	YoungRain.CrownWidth = 1250.f;
	YoungRain.CrownHeight = 460.f;
	YoungRain.TrunkHeight = 540.f;
	YoungRain.TrunkRadius = 36.f;
	YoungRain.Limbs = 5;
	YoungRain.Cards = 230;
	YoungRain.CardSize = 250.f;
	YoungRain.Seed = 6;
	Save(EMapMesh::TreeRain2, TEXT("SM_BD_TreeRain2"), [&YoungRain](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardTree(Mesh, YoungRain, LOD); }, TrunkShape(38.f, 540.f), TreeLODs);

	// The west island's garden trees: a cherry in blossom, a Japanese maple in red, a Japanese black pine.
	FTreeShape Cherry;
	Cherry.CrownWidth = 1000.f;
	Cherry.CrownHeight = 520.f;
	Cherry.TrunkHeight = 260.f;
	Cherry.TrunkRadius = 26.f;
	Cherry.Limbs = 5;
	Cherry.Cards = 240;
	Cherry.CardSize = 150.f;
	Cherry.ClumpSize = 0.2f;
	Cherry.TipHeight = FVector2f(-0.45f, 0.45f);
	Cherry.Region = AtlasBlossom;
	Cherry.Dark = FLinearColor(0.88f, 0.6f, 0.7f);
	Cherry.Light = FLinearColor(1.f, 0.88f, 0.92f);
	Cherry.Bark = FLinearColor(0.52f, 0.42f, 0.4f);
	Cherry.Seed = 21;
	Save(EMapMesh::Cherry, TEXT("SM_BD_Cherry"), [&Cherry](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardTree(Mesh, Cherry, LOD); }, TrunkShape(27.f, 290.f), TreeLODs);
	FTreeShape Maple;
	Maple.CrownWidth = 800.f;
	Maple.CrownHeight = 600.f;
	Maple.TrunkHeight = 230.f;
	Maple.TrunkRadius = 22.f;
	Maple.Limbs = 5;
	Maple.Cards = 220;
	Maple.CardSize = 140.f;
	Maple.ClumpSize = 0.22f;
	Maple.Region = AtlasMaple;
	Maple.Dark = FLinearColor(0.66f, 0.14f, 0.07f);
	Maple.Light = FLinearColor(1.f, 0.52f, 0.17f);
	Maple.Bark = FLinearColor(0.5f, 0.45f, 0.42f);
	Maple.Seed = 23;
	Save(EMapMesh::Maple, TEXT("SM_BD_Maple"), [&Maple](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardTree(Mesh, Maple, LOD); }, TrunkShape(23.f, 260.f), TreeLODs);
	Save(EMapMesh::Pine, TEXT("SM_BD_Pine"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildPineTree(Mesh, 1.25f, 25, LOD); }, TrunkShape(34.f, 620.f), TreeLODs);

	Save(EMapMesh::Palm, TEXT("SM_BD_Palm"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardPalm(Mesh, LOD); }, TrunkShape(20.f, 450.f), TreeLODs);
	Save(EMapMesh::Palm2, TEXT("SM_BD_Palm2"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardPalm(Mesh, LOD, /*bTall*/ true); }, TrunkShape(20.f, 560.f), TreeLODs);
	Save(EMapMesh::Bamboo, TEXT("SM_BD_Bamboo"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardBamboo(Mesh, LOD); }, TrunkShape(60.f, 500.f), TreeLODs);
	Save(EMapMesh::Mangrove, TEXT("SM_BD_Mangrove"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardMangrove(Mesh, LOD); }, TrunkShape(25.f, 300.f), TreeLODs);
	Save(EMapMesh::Bush, TEXT("SM_BD_Bush"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardBush(Mesh, LOD); }, {}, BushLODs);
	Save(EMapMesh::Bush2, TEXT("SM_BD_Bush2"), [](FIronveilMeshBuilder& Mesh, int32 LOD) { BuildCardBush(Mesh, LOD, /*bWide*/ true); }, {}, BushLODs);
	return bOk;
}

double IronveilMapFoliage::CrownRadius(EMapMesh Kind)
{
	switch (Kind)
	{
	case EMapMesh::TreeBroad: return 5.75;
	case EMapMesh::TreeBroad2: return 4.25;
	case EMapMesh::TreeBroad3: return 2.15;
	case EMapMesh::TreeColumn2: return 1.75;
	case EMapMesh::TreeRain: return 9.0;
	case EMapMesh::TreeRain2: return 6.25;
	case EMapMesh::Cherry: return 5.0;
	case EMapMesh::Maple: return 4.0;
	case EMapMesh::Pine: return 3.8;
	case EMapMesh::Palm:
	case EMapMesh::Palm2: return 3.5;
	case EMapMesh::Bamboo: return 2.0;
	case EMapMesh::Mangrove: return 2.5;
	default: return 1.0;
	}
}

bool IronveilMapFoliage::BuildGroundCover(UTexture2D* Macro, TArray<UStaticMesh*>& OutMeshes)
{
	UMaterial* Grass = MakeGrassMaterial(Macro);
	if (!Grass)
	{
		return false;
	}
	struct FKind
	{
		const TCHAR* Mesh;
		const TCHAR* Material;
		float Height;
		void (*BuildIt)(FIronveilMeshBuilder&, bool);
		float LODScreenSize;
	};
	const FKind Kinds[] = {
		{ TEXT("SM_BD_GrassShort"), TEXT("MI_BD_GrassShort"), 45.f, &BuildShortGrass, 0.04f },
		{ TEXT("SM_BD_GrassTall"), TEXT("MI_BD_GrassTall"), 110.f, &BuildTallGrass, 0.05f },
		{ TEXT("SM_BD_Flowers"), TEXT("MI_BD_Flowers"), 45.f, &BuildFlowers, 0.04f },
		{ TEXT("SM_BD_Reeds"), TEXT("MI_BD_Reeds"), 190.f, &BuildReeds, 0.06f },
	};
	static_assert(UE_ARRAY_COUNT(Kinds) == static_cast<int32>(ECover::Count), "One clump per cover channel.");
	bool bOk = true;
	for (const FKind& Kind : Kinds)
	{
		UMaterialInterface* Material = MakeGrassInstance(Grass, Kind.Material, Kind.Height);
		FIronveilMeshBuilder Detailed;
		Kind.BuildIt(Detailed, true);
		FIronveilMeshBuilder Light;
		Kind.BuildIt(Light, false);
		UStaticMesh* Mesh = Material ? IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Kind.Mesh, { &Detailed, &Light }, { 1.f, Kind.LODScreenSize }, { Material }, EIronveilMeshCollision::None) : nullptr;
		UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d / %d triangles."), Kind.Mesh, Detailed.NumTriangles(), Light.NumTriangles());
		OutMeshes.Add(Mesh);
		bOk &= Mesh != nullptr;
	}
	return bOk;
}

void IronveilMapFoliage::BakeGroundCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover)
{
	const FIronveilMapGeography& Geography = Kit.Geography;
	const double Spacing = FIronveilMapGeography::GridSpacing;
	const int32 Points = FMath::RoundToInt(FIronveilMapGeography::MapSize / Spacing) + 1;
	const int32 MarginPoints = FMath::RoundToInt(FIronveilMapGeography::Margin / Spacing);
	// Row I runs along world X (the map's north), column J along world Y (its east), from the south-west corner.
	Cover.GridOrigin = FIronveilMapGeography::ToWorld2D(FVector2D::ZeroVector);
	Cover.GridSpacing = static_cast<float>(Spacing * 100.0);
	Cover.GridPoints = Points;
	Cover.HeightOffset = -2000.f;
	Cover.Heights.SetNumUninitialized(Points * Points);
	Cover.Cover.SetNumUninitialized(Points * Points);
	ParallelFor(Points, [&](int32 I)
	{
		for (int32 J = 0; J < Points; ++J)
		{
			const FVector2D Metres(J * Spacing, I * Spacing);
			const float Height = Geography.GridHeight(MarginPoints + J, MarginPoints + I);
			Cover.Heights[I * Points + J] = static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(Height - Cover.HeightOffset), 0, 65535));
			Cover.Cover[I * Points + J] = GroundCoverAt(Kit, Metres, Height);
		}
	});

	struct FSpec
	{
		float Density;
		float MinScale;
		float MaxScale;
		float Distance;
	};
	const FSpec Specs[] = {
		{ 1.5f, 0.75f, 1.25f, 3500.f },
		{ 0.55f, 0.8f, 1.3f, 5000.f },
		{ 0.22f, 0.8f, 1.2f, 3000.f },
		{ 0.9f, 0.8f, 1.3f, 5500.f },
	};
	static_assert(UE_ARRAY_COUNT(Specs) == static_cast<int32>(ECover::Count), "One spec per cover channel.");
	Cover.Kinds.Reset();
	for (int32 Index = 0; Index < Meshes.Num() && Index < UE_ARRAY_COUNT(Specs); ++Index)
	{
		FIronveilGroundCoverKind& Kind = Cover.Kinds.AddDefaulted_GetRef();
		Kind.Mesh = Meshes[Index];
		Kind.Density = Specs[Index].Density;
		Kind.MinScale = Specs[Index].MinScale;
		Kind.MaxScale = Specs[Index].MaxScale;
		Kind.Distance = Specs[Index].Distance;
		Kind.Channel = Index;
	}

	int64 Covered[4] = {};
	for (const FColor& Value : Cover.Cover)
	{
		Covered[0] += Value.R > 10;
		Covered[1] += Value.G > 10;
		Covered[2] += Value.B > 10;
		Covered[3] += Value.A > 10;
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Ground cover: %d x %d points; grass %.0f%%, tall grass %.0f%%, flowers %.0f%%, reeds %.0f%% of them."), Points, Points,
		100.0 * Covered[0] / Cover.Cover.Num(), 100.0 * Covered[1] / Cover.Cover.Num(), 100.0 * Covered[2] / Cover.Cover.Num(), 100.0 * Covered[3] / Cover.Cover.Num());
}
