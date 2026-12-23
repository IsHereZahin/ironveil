#include "IronveilMapWallArt.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapWallArtDetail
{
	using namespace IronveilMapWallArt;
	using FPin = FIronveilMaterialPin;

	/** Every scan's average is brought to this grey, so a look's tint alone sets its colour. */
	constexpr float ScanMean = 0.45f;

	/** A scanned finish: its colour (its roughness about the average in the alpha) and its relief. */
	struct FScan
	{
		UTexture2D* Color = nullptr;
		UTexture2D* Normal = nullptr;
	};

	FScan Render;
	FScan Paint;
	FScan Planks;
	FScan Concrete;
	FScan Aggregate;
	FScan Rust;
	FScan Brick;
	FScan Tiles;

	UTexture2D* Flat = nullptr;
	UMaterial* WallMaterial = nullptr;
	UMaterialInterface* PaneMaterial = nullptr;
	TArray<FPlainLook> Plains;
	/** The looks' finishes made so far, by look, the small parts' after the others. */
	TMap<int32, FSkin> Skins;

	UTexture2D* LoadSaved(const FString& Name)
	{
		return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s/Photo/%s.%s"), *IronveilMapArt::ArtRoot, *Name, *Name));
	}

	UTexture2D* SaveBytes(const FString& Name, int32 Width, int32 Height, const TArray<FColor>& Bytes, bool bSRGB, bool bNormal,
		TextureCompressionSettings Kept = TC_Default)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / TEXT("Photo") / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
		Texture->SRGB = bSRGB;
		Texture->CompressionSettings = bNormal ? TC_Normalmap : Kept;
		Texture->LODGroup = bNormal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		Texture->AddressX = TA_Wrap;
		Texture->AddressY = TA_Wrap;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/**
	 * A picture at Width x Height in linear colour. bData reads its stored values as they are (a roughness, a mask, a
	 * normal map): image files say nothing of their use, and the engine takes every 8-bit one for sRGB, which would bend
	 * a normal map's flat half grey to a fifth.
	 */
	bool LoadPicture(const FString& File, int32 Width, int32 Height, bool bData, FImage& Out)
	{
		FImage Image;
		if (!FPaths::FileExists(File) || !FImageUtils::LoadImage(*File, Image) || Image.SizeX <= 0)
		{
			return false;
		}
		if (bData)
		{
			Image.GammaSpace = EGammaSpace::Linear;
		}
		Image.ResizeTo(Out, Width, Height, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
		return true;
	}

	FString ScanFile(const TCHAR* Set, const TCHAR* Channel, const TCHAR* Kind = TEXT("2K-JPG"), const TCHAR* Extension = TEXT("jpg"))
	{
		return FPaths::ProjectDir() / FString::Printf(TEXT("Local/Sources/CC0/ambientCG/%s/%s_%s_%s.%s"), Set, Set, Kind, Channel, Extension);
	}

	/**
	 * A CC0 scan (ambientCG, under Local\Sources\CC0) saved as T_BD_Wall_<Name>, its roughness packed about half in its
	 * alpha; or the copy saved before, where the files are not on this machine. bNeutral takes its colour out, leaving
	 * how it varies (ColorFrom's, where another set's suits better), Contrast how strongly.
	 */
	FScan ImportScan(const TCHAR* Set, const TCHAR* Name, int32 Width, int32 Height, bool bNeutral, float Contrast, const TCHAR* ColorFrom = nullptr)
	{
		const FString ColorName = FString::Printf(TEXT("T_BD_Wall_%s"), Name);
		const FString NormalName = ColorName + TEXT("Normal");
		FScan Scan;
		FImage Color;
		FImage Rough;
		FImage Normal;
		if (!LoadPicture(ScanFile(ColorFrom ? ColorFrom : Set, TEXT("Color")), Width, Height, false, Color)
			|| !LoadPicture(ScanFile(Set, TEXT("Roughness")), Width, Height, true, Rough) || !LoadPicture(ScanFile(Set, TEXT("NormalDX")), Width, Height, true, Normal))
		{
			Scan.Color = LoadSaved(ColorName);
			Scan.Normal = LoadSaved(NormalName);
			return Scan;
		}
		const TArrayView64<FLinearColor> Colors = Color.AsRGBA32F();
		const TArrayView64<FLinearColor> Roughs = Rough.AsRGBA32F();
		const TArrayView64<FLinearColor> Normals = Normal.AsRGBA32F();
		FLinearColor Mean = FLinearColor::Transparent;
		float RoughMean = 0.f;
		for (int64 Index = 0; Index < Colors.Num(); ++Index)
		{
			Mean += Colors[Index];
			RoughMean += Roughs[Index].R;
		}
		Mean /= static_cast<float>(Colors.Num());
		RoughMean /= static_cast<float>(Colors.Num());
		TArray<FColor> Bytes;
		TArray<FColor> Relief;
		Bytes.SetNumUninitialized(Colors.Num());
		Relief.SetNumUninitialized(Colors.Num());
		for (int64 Index = 0; Index < Colors.Num(); ++Index)
		{
			FLinearColor Pixel;
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				const float Whole = FMath::Max(Mean.Component(Channel), 1.e-3f);
				const float Varied = FMath::Max(Whole + (Colors[Index].Component(Channel) - Whole) * Contrast, 0.f);
				Pixel.Component(Channel) = FMath::Min(bNeutral ? Varied / Whole * ScanMean : Varied, 1.f);
			}
			Pixel.A = FMath::Clamp(0.5f + (Roughs[Index].R - RoughMean), 0.f, 1.f);
			Bytes[Index] = Pixel.ToFColor(true);
			Relief[Index] = FLinearColor(Normals[Index].R, Normals[Index].G, Normals[Index].B, 1.f).ToFColor(false);
		}
		Scan.Color = SaveBytes(ColorName, Width, Height, Bytes, true, false);
		Scan.Normal = SaveBytes(NormalName, Width, Height, Relief, false, true);
		return Scan;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Wear.

	uint32 Mix(uint32 N)
	{
		N = (N ^ (N >> 16)) * 0x45d9f3bu;
		N = (N ^ (N >> 16)) * 0x45d9f3bu;
		return N ^ (N >> 16);
	}

	/** Gradient noise repeating every Period cells, about -0.7 to 0.7. */
	float Ripple(float X, float Y, int32 Period, uint32 Seed)
	{
		const int32 CellX = FMath::FloorToInt(X);
		const int32 CellY = FMath::FloorToInt(Y);
		const float FX = X - CellX;
		const float FY = Y - CellY;
		auto Corner = [&](int32 DX, int32 DY)
		{
			const uint32 PX = static_cast<uint32>(((CellX + DX) % Period + Period) % Period);
			const uint32 PY = static_cast<uint32>(((CellY + DY) % Period + Period) % Period);
			const float Angle = (Mix(PX * 7919u + PY * 104729u + Seed * 15485863u) & 0xFFFF) / 65536.f * 2.f * PI;
			return FMath::Cos(Angle) * (FX - DX) + FMath::Sin(Angle) * (FY - DY);
		};
		auto Fade = [](float T) { return T * T * T * (T * (T * 6.f - 15.f) + 10.f); };
		const float U = Fade(FX);
		return FMath::Lerp(FMath::Lerp(Corner(0, 0), Corner(1, 0), U), FMath::Lerp(Corner(0, 1), Corner(1, 1), U), Fade(FY));
	}

	/** Ripples upon ripples over a unit square: the first Period cells across, each octave twice as fine and Gain as strong. */
	float Ripples(float U, float V, int32 Period, int32 Octaves, uint32 Seed, float Gain = 0.5f)
	{
		float Sum = 0.f;
		float Weight = 1.f;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += Weight * Ripple(U * Period, V * Period, Period, Seed + Octave * 31u);
			Weight *= Gain;
			Period *= 2;
		}
		return Sum;
	}

	/**
	 * T_BD_Wall_Tiles: a floor of 15 cm clay tiles over 1.8 m, each with the colour its place in the kiln gave it, worn
	 * paler where feet go and dark with old dirt along its edges, a corner knocked off here and there, in soiled joints.
	 * Drawn, for the scanned tiles are a bath house's: glazed, pale and glowing in their middles under any tint.
	 */
	FScan MakeTiles()
	{
		constexpr int32 Size = 1024;
		constexpr int32 Count = 12;
		const FLinearColor Soil(0.105f, 0.082f, 0.06f);
		TArray<FColor> Bytes;
		TArray<float> Heights;
		Bytes.SetNumUninitialized(Size * Size);
		Heights.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float U = (X + 0.5f) / Size;
				const float V = (Y + 0.5f) / Size;
				// Hand-pressed edges, never quite straight.
				const float AtX = U * Count + 0.018f * Ripples(U, V, 40, 3, 611);
				const float AtY = V * Count + 0.018f * Ripples(U, V, 40, 3, 653);
				const float InX = AtX - FMath::FloorToFloat(AtX);
				const float InY = AtY - FMath::FloorToFloat(AtY);
				const int32 TileX = (FMath::FloorToInt(AtX) + Count) % Count;
				const int32 TileY = (FMath::FloorToInt(AtY) + Count) % Count;
				const uint32 Own = Mix(TileY * Count + TileX + 977u);
				const float Tone = (Own & 0xFF) / 255.f;
				const float Kiln = (Own >> 8 & 0xFF) / 255.f;
				const float Knocked = (Own >> 16 & 0xFF) / 255.f;

				constexpr float Round = 0.05f;
				const float NearX = FMath::Min(InX, 1.f - InX);
				const float NearY = FMath::Min(InY, 1.f - InY);
				float Edge = NearX < Round && NearY < Round ? Round - FVector2f(Round - NearX, Round - NearY).Size() : FMath::Min(NearX, NearY);
				if (Knocked < 0.06f || Knocked > 0.95f)
				{
					const float FromCorner = (Knocked < 0.5f ? InX : 1.f - InX) + InY;
					Edge = FMath::Min(Edge, (FromCorner - 0.22f - 0.15f * Ripples(U, V, 48, 2, 71)) * 0.7f);
				}
				const float Tile = FMath::SmoothStep(0.022f, 0.04f, Edge);
				const float Rim = FMath::SmoothStep(0.03f, 0.17f, Edge);
				const float Grain = Ripples(U, V, 96, 4, 31, 0.65f);
				const float Stain = Ripples(U, V, 9, 5, 127, 0.6f);

				FLinearColor Clay = FMath::Lerp(FLinearColor(0.2f, 0.08f, 0.041f), FLinearColor(0.35f, 0.17f, 0.095f), Tone);
				Clay = FMath::Lerp(Clay, FLinearColor(0.36f, 0.23f, 0.14f), 0.6f * FMath::SmoothStep(0.86f, 1.f, Kiln));
				Clay = FMath::Lerp(Clay, FLinearColor(0.115f, 0.058f, 0.04f), 0.65f * FMath::SmoothStep(0.f, 0.2f, 0.2f - Kiln));
				Clay *= 0.86f + 0.31f * Grain + 0.14f * Rim + 0.3f * Ripples(U, V, 5, 4, 83, 0.55f);
				const float Dirt = FMath::Clamp(0.45f * (1.f - Rim) + 0.6f * FMath::SmoothStep(-0.05f, 0.4f, Stain), 0.f, 1.f);
				Clay = FMath::Lerp(Clay, Soil, 0.62f * Dirt);
				// Pits where grit burnt out of the clay.
				Clay *= 1.f - 0.45f * FMath::SmoothStep(0.42f, 0.52f, Ripples(U, V, 170, 2, 211));
				const FLinearColor Joint = Soil * (0.75f + 0.6f * Ripples(U, V, 150, 3, 17, 0.7f));
				FLinearColor Pixel = FMath::Lerp(Joint, Clay, Tile);
				// Dirt and joints are dull; what feet have polished shines a little.
				Pixel.A = FMath::Clamp(0.5f + FMath::Lerp(0.3f, 0.32f * Dirt - 0.14f + 0.12f * Grain, Tile), 0.f, 1.f);
				Bytes[Y * Size + X] = Pixel.GetClamped().ToFColor(true);
				// Each tile lies a hair out of level with the next, so a low light finds the floor's pattern.
				Heights[Y * Size + X] = Tile + 0.35f * Rim + 0.16f * Grain + 0.5f * (Tone - 0.5f) * (InX - 0.5f) + 0.5f * (Kiln - 0.5f) * (InY - 0.5f);
			}
		}
		TArray<FColor> Relief;
		Relief.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				auto At = [&Heights](int32 AcrossX, int32 AcrossY) { return Heights[(AcrossY + Size) % Size * Size + (AcrossX + Size) % Size]; };
				const FVector3f Normal = FVector3f(At(X - 1, Y) - At(X + 1, Y), At(X, Y - 1) - At(X, Y + 1), 1.2f).GetSafeNormal();
				Relief[Y * Size + X] = FLinearColor(0.5f + 0.5f * Normal.X, 0.5f + 0.5f * Normal.Y, 0.5f + 0.5f * Normal.Z, 1.f).ToFColor(false);
			}
		}
		FScan Scan;
		Scan.Color = SaveBytes(TEXT("T_BD_Wall_Tiles"), Size, Size, Bytes, true, false);
		Scan.Normal = SaveBytes(TEXT("T_BD_Wall_TilesNormal"), Size, Size, Relief, false, true);
		return Scan;
	}

	/** Replaces each value by the share of all of them below it, so a threshold on it is the share of the area it takes. */
	void Rank(TArray<float>& Values)
	{
		TArray<int32> Order;
		Order.SetNumUninitialized(Values.Num());
		for (int32 Index = 0; Index < Order.Num(); ++Index)
		{
			Order[Index] = Index;
		}
		Order.Sort([&Values](int32 A, int32 B) { return Values[A] < Values[B]; });
		for (int32 Place = 0; Place < Order.Num(); ++Place)
		{
			Values[Order[Place]] = static_cast<float>(Place) / Order.Num();
		}
	}

	/** Averages over a square of Radius texels each way, wrapping round. */
	void Soften(TArray<float>& Values, int32 Size, int32 Radius)
	{
		TArray<float> Row;
		Row.SetNumUninitialized(Size);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 Line = 0; Line < Size; ++Line)
			{
				auto At = [&](int32 Along) -> float& { return Pass == 0 ? Values[Line * Size + Along] : Values[Along * Size + Line]; };
				for (int32 Along = 0; Along < Size; ++Along)
				{
					float Sum = 0.f;
					for (int32 Step = -Radius; Step <= Radius; ++Step)
					{
						Sum += At((Along + Step + Size) % Size);
					}
					Row[Along] = Sum / (2 * Radius + 1);
				}
				for (int32 Along = 0; Along < Size; ++Along)
				{
					At(Along) = Row[Along];
				}
			}
		}
	}

	/**
	 * T_BD_WallWear: where a finish comes away, one tiling texture read at several sizes. Red: ragged fields, ranked and
	 * raised to the sixth, for large losses: only their top hundredths are ever used, and read from a plain rank those would
	 * be a handful of the texture's steps, a loss's edge a staircase; green: hairline cracks; blue: chips and scrapes, ranked (the scanned scratches of PaintedMetal004 in
	 * their middles); alpha: run-off hanging from a ledge at the top edge, fading out by the foot (Leaking001).
	 */
	UTexture2D* MakeWear()
	{
		const FString Name = TEXT("T_BD_WallWear");
		constexpr int32 Size = 1024;
		FImage Scratches;
		FImage Leaks;
		if (!LoadPicture(ScanFile(TEXT("PaintedMetal004"), TEXT("Opacity")), Size, Size, true, Scratches)
			|| !LoadPicture(ScanFile(TEXT("Leaking001"), TEXT("Opacity"), TEXT("2K-PNG"), TEXT("png")), Size, Size, true, Leaks))
		{
			return LoadSaved(Name);
		}
		TArray<float> Fields;
		TArray<float> Chips;
		TArray<float> Soft;
		TArray<float> Cracks;
		Fields.SetNumUninitialized(Size * Size);
		Chips.SetNumUninitialized(Size * Size);
		Soft.SetNumUninitialized(Size * Size);
		Cracks.SetNumZeroed(Size * Size);
		const TArrayView64<FLinearColor> Scraped = Scratches.AsRGBA32F();
		for (int32 Index = 0; Index < Size * Size; ++Index)
		{
			Soft[Index] = Scraped[Index].R;
		}
		Soften(Soft, Size, 4);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const int32 Index = Y * Size + X;
				const float U = (X + 0.5f) / Size;
				const float V = (Y + 0.5f) / Size;
				const float WarpU = U + 0.03f * Ripples(U, V, 6, 4, 901);
				const float WarpV = V + 0.03f * Ripples(U, V, 6, 4, 977);
				Fields[Index] = Ripples(WarpU, WarpV, 4, 7, 11, 0.55f);
				Chips[Index] = 1.6f * Soft[Index] + 0.5f * Scraped[Index].R + 0.55f * Ripples(U, V, 14, 5, 53, 0.6f);
				// A crack runs where a slow field crosses nothing: its distance in texels is the field over its slope.
				for (int32 Web = 0; Web < 3; ++Web)
				{
					const int32 Period = 2 + Web * 2;
					const uint32 Seed = 301 + Web * 97;
					const float BentU = U + 0.02f * Ripples(U, V, 9, 5, Seed + 5, 0.6f);
					const float BentV = V + 0.02f * Ripples(U, V, 9, 5, Seed + 9, 0.6f);
					auto Slow = [&](float DU, float DV) { return Ripple((BentU + DU) * Period, (BentV + DV) * Period, Period, Seed); };
					const float Here = Slow(0.f, 0.f);
					constexpr float Texel = 1.f / Size;
					const float Slope = FVector2f(Slow(Texel, 0.f) - Here, Slow(0.f, Texel) - Here).Size();
					const float Away = FMath::Abs(Here) / FMath::Max(Slope, 1.e-5f);
					// Broken into lengths, thinner in the finer webs.
					const float Shows = FMath::SmoothStep(-0.05f, 0.12f, Ripples(U, V, 5, 3, Seed + 21));
					Cracks[Index] = FMath::Max(Cracks[Index], Shows * FMath::Clamp((Web == 0 ? 1.7f : 1.3f) - Away, 0.f, 1.f) * (1.f - 0.25f * Web));
				}
			}
		}
		Rank(Fields);
		Rank(Chips);
		const TArrayView64<FLinearColor> Leaking = Leaks.AsRGBA32F();
		TArray<FColor> Bytes;
		Bytes.SetNumUninitialized(Size * Size);
		for (int32 Index = 0; Index < Size * Size; ++Index)
		{
			Bytes[Index] = FLinearColor(FMath::Pow(Fields[Index], 6.f), Cracks[Index], Chips[Index], FMath::Min(Leaking[Index].R * 1.15f, 1.f)).ToFColor(false);
		}
		return SaveBytes(Name, Size, Size, Bytes, false, false, TC_BC7);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// M_BD_Wall.

	/**
	 * What has come away and how: (bare, the ring round a loss, a crack, 1 outdoors). Indoors nothing large does. Of a
	 * sheet most goes at its laps, its ends and its screws, where water stands; Rusted is (how deep in the loss, what has
	 * run down from one above). Where a wall loses render it loses much, and beside that little: Big, by the place. Render
	 * and concrete go at the foot, under a ledge and at the corners, from fields of two sizes taken by turns, so that no
	 * patch comes round again in step; and each wall has its own luck (Own, below zero for what is no wall), some none.
	 */
	const TCHAR* const WearCode = TEXT(R"(
float outside = D.x < 10000.0 ? 1.0 : 0.0;
float low = saturate(1.0 - D.y / 65.0) * outside;
float spots = (sqrt(Near.r) - 0.3) * 0.5;
float field = Far.r + spots;
float extra = 0.0;
if (Cracks > 0.01 && Rusting < 0.5)
{
	float pick = smoothstep(0.3, 0.7, 0.5 + 0.5 * sin(UV.x / 163.0 + 2.1 * sin(UV.y / 119.0) + Own * 40.0));
	field = lerp(Far.r, Over.r, pick) + spots;
	extra = 0.13 * exp(-D.y / 110.0) + 0.1 * exp(-D.x / 38.0) + 0.1 * Edge;
}
float big = 0.5 + 0.5 * sin(UV.x / 290.0 + 1.7 * sin(UV.y / 170.0 + 0.6)) * sin(UV.y / 215.0 + 1.2 * sin(UV.x / 410.0) + 1.1);
float where = 0.12 + 1.9 * big * big;
if (Sheet > 0.5)
{
	float su = abs(frac((UV.x - 4.4) / 100.0 + 0.5) - 0.5) * 100.0;
	float sv = abs(frac((UV.y - 7.0) / 280.0 + 0.5) - 0.5) * 280.0;
	float2 sc = float2(frac(UV.x / 20.0 + 0.5) - 0.5, frac(UV.y / 140.0 + 0.5) - 0.5) * float2(20.0, 140.0);
	where = 0.1 + 2.6 * max(max(exp(-su / 6.0), exp(-sv / 8.0)), exp(-dot(sc, sc) / 26.0));
}
float share = Patches * outside * (Own < 0.0 ? 0.05 + 0.2 * low * low : (0.012 + 0.16 * low * low + extra) * smoothstep(0.2, 0.95, Own) * 1.7) * where;
float cut = pow(1.0 - share, 6.0);
float on = saturate(share * 400.0);
float loss = on * smoothstep(cut, cut + 0.03, field);
float ring = on * smoothstep(cut - 0.24, cut, field) * (1.0 - loss);
float gate = smoothstep(0.55, 0.95, Far.b);
float few = Chips * (0.008 + 0.05 * gate + 0.04 * low + 0.3 * Edge);
float chip = saturate(few * 400.0) * smoothstep(1.0 - few, 1.02 - few, Near.b);
float crack = Near.g * Cracks * lerp(0.75 * smoothstep(0.06, 0.4, Far.r), smoothstep(0.0, 0.2, Far.r), outside);
float lane = UV.x / 1.7 + 3.0 * sin(UV.y / 60.0) * 0.1;
float wisp = lerp(frac(sin(floor(lane) * 12.9898) * 43758.5453), frac(sin((floor(lane) + 1.0) * 12.9898) * 43758.5453), smoothstep(0.0, 1.0, frac(lane)));
Rusted = float2(smoothstep(cut + 0.01, cut + 0.16, field), on * smoothstep(cut - 0.1, cut + 0.12, Over.r + spots * 0.6) * (0.25 + 0.75 * wisp) * (1.0 - loss)) * Rusting;
return float4(max(loss, chip), ring, crack * (1.0 - loss), outside);
)");

	/** Sheeting's own: (a screw's head, the rust run from it, a lap's shadow, the sheet's tone). */
	const TCHAR* const SheetCode = TEXT(R"(
if (Sheet < 0.5) return float4(0.0, 0.0, 0.0, 1.0);
float px = max(abs(ddx(UV.x)) + abs(ddy(UV.x)), abs(ddx(UV.y)) + abs(ddy(UV.y)));
float near = saturate(2.4 - px * 1.6);
float rib = floor(UV.x / 20.0 + 0.5);
float su = UV.x - rib * 20.0;
float row = floor(UV.y / 140.0 + 0.5);
float sv = UV.y - row * 140.0;
float r = sqrt(su * su + sv * sv);
float head = (1.0 - smoothstep(0.75, 0.75 + max(px, 0.12), r)) * near;
float washer = (1.0 - smoothstep(1.25, 1.25 + max(px, 0.12), r)) * near * 0.45;
float above = floor(UV.y / 140.0);
float dv = UV.y - above * 140.0;
float chance = frac(sin(dot(float2(rib, above), float2(12.9898, 78.233))) * 43758.5453);
float reach = 6.0 + 95.0 * chance * chance * chance;
float width = 0.7 + 0.9 * frac(chance * 7.3) + dv * 0.006;
float run = saturate(1.0 - dv / reach) * (1.0 - smoothstep(width * 0.3, width + px * 0.6, abs(su))) * step(0.45, chance);
float sheet = floor(UV.x / 100.0);
float lu = UV.x - sheet * 100.0;
float lap = (1.0 - smoothstep(0.2, 0.3 + px, abs(lu - 4.4))) * saturate(1.6 / (1.0 + px));
float ev = UV.y - floor(UV.y / 280.0) * 280.0;
lap = max(lap, (1.0 - smoothstep(0.2, 0.3 + px, abs(ev - 7.0))) * saturate(1.6 / (1.0 + px)) * 0.8);
float tone = 0.93 + 0.13 * frac(sin(sheet * 12.9898 + floor(UV.y / 280.0) * 4.1) * 43758.5453);
return float4(max(head, washer), run, lap, tone);
)");

	/** How much earth lies on the foot of a wall outdoors, splashed up by the rain, and how damp it stands: (earth, damp). */
	const TCHAR* const FootCode = TEXT(R"(
float edge = (Far.b - 0.5) * 34.0 + (sqrt(Near.r) - 0.3) * 26.0;
float splash = saturate((24.0 + edge - D.y) / 12.0) * lerp(0.3, 0.78, saturate((22.0 - D.y) / 22.0));
float damp = saturate((52.0 + edge * 1.4 - D.y) / 16.0);
return float2(splash, damp) * Outside;
)");

	const TCHAR* const ColorCode = TEXT(R"(
float3 base = Finish * Tint * Tone * Sheet.w * lerp(float3(1.0, 1.0, 1.0), Halo, Wear.y);
base *= lerp(float3(1.0, 1.0, 1.0), RunTint, Rusted.y * 0.85);
float3 c = lerp(base, Beneath * UnderTint * lerp(float3(1.0, 1.0, 1.0), float3(0.4, 0.33, 0.3), Rusted.x), Wear.x);
c *= 1.0 - 0.62 * Wear.z;
c = lerp(c, c * float3(0.62, 0.36, 0.22), Sheet.y * 0.8);
c = lerp(c, float3(0.2, 0.19, 0.18), Sheet.x * 0.85);
c *= 1.0 - 0.6 * Sheet.z;
float started = saturate(D.x / 3.0);
float run = saturate(Leak * 1.25) * started;
c *= lerp(float3(1.0, 1.0, 1.0), RunTint, run * Grime * Wear.w);
float stain = smoothstep(0.66, 0.97, FarChips) * 0.2 * Wear.w;
c *= 1.0 - stain * float3(0.9, 1.0, 1.12);
c *= 1.0 - 0.24 * saturate(1.0 - D.x / 55.0) * Wear.w;
c *= 1.0 - Foot.y * float3(0.2, 0.22, 0.25);
c *= 1.0 - 0.3 * saturate(1.0 - D.y / 18.0) * Wear.w;
float light = dot(c, float3(0.3, 0.59, 0.11));
float3 earth = lerp(float3(0.15, 0.122, 0.092), float3(0.09, 0.07, 0.05), saturate((light - 0.06) / 0.15));
c = lerp(c, earth, Foot.x);
return c * lerp(0.3, 1.0, Open);
)");

	const TCHAR* const RoughCode = TEXT(R"(
float r = Rough + (Varied - 0.5) * RoughVary;
r = lerp(r, UnderRough, Wear.x);
r = lerp(r, 0.92, max(Foot.x, Sheet.y * 0.6));
r -= Foot.y * (1.0 - Foot.x) * 0.12;
return clamp(r + Wear.z * 0.1, 0.12, 1.0);
)");

	/**
	 * The relief: the finish's own, giving way to what lies beneath it, and the step down round every loss, crack and
	 * screw, from how the height (cm) changes across the screen turned into the surface's own U and V.
	 */
	const TCHAR* const NormalCode = TEXT(R"(
float2 n = lerp(Bumps.xy * Bump, UnderBumps.xy, Wear.x);
float h = -Wear.x * Depth - Wear.z * 0.18 + Sheet.x * 0.45 + Sheet.z * -0.25;
float2 ux = ddx(UV);
float2 uy = ddy(UV);
float hx = ddx(h);
float hy = ddy(h);
float det = ux.x * uy.y - ux.y * uy.x;
float2 slope = abs(det) > 1e-6 ? float2(hx * uy.y - hy * ux.y, hy * ux.x - hx * uy.x) / det : float2(0.0, 0.0);
slope = clamp(slope, -1.1, 1.1);
return normalize(float3(n - slope, 1.0));
)");

	UMaterial* MakeWall(UTexture2D* Wear)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Wall"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		auto Alpha = [](const FPin& Sample) { return FPin{ Sample.Expression, 4 }; };
		const FPin UV = Graph.TexCoord(0);
		const FPin Data = Graph.TexCoord(1);
		const FPin Vertex = Graph.VertexColor();
		const FPin World = Graph.WorldPosition();
		const FPin Tile = Graph.Append(Graph.ScalarParameter(TEXT("TileU"), 200.f), Graph.ScalarParameter(TEXT("TileV"), 200.f));
		const FPin UnderTile = Graph.Append(Graph.ScalarParameter(TEXT("UnderTileU"), 200.f), Graph.ScalarParameter(TEXT("UnderTileV"), 200.f));
		const FPin FinishUV = Graph.Div(UV, Tile);
		const FPin UnderUV = Graph.Div(UV, UnderTile);
		const FPin Finish = Graph.TextureParameter(TEXT("Finish"), Render.Color, FinishUV);
		const FPin Bumps = Graph.TextureParameter(TEXT("Bumps"), Render.Normal, FinishUV, true);
		const FPin Beneath = Graph.TextureParameter(TEXT("Beneath"), Brick.Color, UnderUV);
		const FPin UnderBumps = Graph.TextureParameter(TEXT("UnderBumps"), Brick.Normal, UnderUV, true);
		// The wear at two sizes, the large one's fields 6.4 m a repeat, the near one's chips and cracks 1.7 m.
		const FPin Far = Graph.Texture(Wear, Graph.Div(UV, Graph.Scalar(640.f)));
		const FPin Near = Graph.Texture(Wear, Graph.Add(Graph.Div(UV, Graph.Scalar(170.f)), Graph.Scalar(0.37f)));
		// The run-off hangs from the ledge itself, along the wall wherever its boards or ribs run.
		const FPin Across = Graph.Custom(TEXT("return abs(N.x) > abs(N.y) ? P.y : P.x;"), { { TEXT("N"), Graph.VertexNormal() }, { TEXT("P"), World } }, 1);
		const FPin LeakUV = Graph.Append(Graph.Div(Across, Graph.Scalar(290.f)), Graph.Custom(TEXT("return min(D.x / 230.0, 0.93);"), { { TEXT("D"), Data } }, 1));
		const FPin Leak = Alpha(Graph.Texture(Wear, LeakUV));

		const FPin Edge = Graph.OneMinus(Alpha(Vertex));
		// The same fields a hand's breadth higher up: what rusts there runs down to here.
		// Where nothing rusts, the fields again half as large once more and turned.
		const FPin Rusting = Graph.ScalarParameter(TEXT("Rusting"), 0.f);
		const FPin Over = Graph.Texture(Wear, Graph.Custom(TEXT("return Rusting > 0.5 ? (UV - float2(0.0, 17.0)) / 640.0 : float2(UV.y, -UV.x) / 970.0 + 0.31;"), { { TEXT("UV"), UV }, { TEXT("Rusting"), Rusting } }, 2));
		const FPin Cracked = Graph.ScalarParameter(TEXT("Cracks"), 0.f);
		const FPin Own = Graph.Custom(TEXT("if (Cracks < 0.01 || Rusting > 0.5) return -1.0;\nfloat wall = floor(dot(N.xy, P.xy) / 170.0 + 0.37) + floor(N.x * 2.0 + 0.5) * 3.0 + floor(N.y * 2.0 + 0.5) * 7.0;\n"
			"return frac(sin(wall * 12.9898) * 43758.5453);"), { { TEXT("N"), Graph.VertexNormal() }, { TEXT("P"), World }, { TEXT("Cracks"), Cracked }, { TEXT("Rusting"), Rusting } }, 1);
		const FPin Sheeted = Graph.ScalarParameter(TEXT("Sheet"), 0.f);
		const FPin Worn = Graph.Custom(WearCode, { { TEXT("D"), Data }, { TEXT("UV"), UV }, { TEXT("Far"), Far }, { TEXT("Near"), Near }, { TEXT("Over"), Over }, { TEXT("Edge"), Edge },
			{ TEXT("Sheet"), Sheeted }, { TEXT("Rusting"), Rusting }, { TEXT("Own"), Own }, { TEXT("Patches"), Graph.ScalarParameter(TEXT("Patches"), 0.f) },
			{ TEXT("Chips"), Graph.ScalarParameter(TEXT("Chips"), 0.f) }, { TEXT("Cracks"), Cracked } }, 4, { { TEXT("Rusted"), 2 } });
		const FPin Rusted{ Worn.Expression, 1 };
		const FPin Sheet = Graph.Custom(SheetCode, { { TEXT("UV"), UV }, { TEXT("Sheet"), Sheeted } }, 4);
		const FPin Foot = Graph.Custom(FootCode, { { TEXT("D"), Data }, { TEXT("Far"), Far }, { TEXT("Near"), Near },
			{ TEXT("Outside"), Graph.Mask(Worn, false, false, false, true) } }, 2);
		const FPin Color = Graph.Custom(ColorCode, { { TEXT("Finish"), Finish }, { TEXT("Tint"), Graph.Mask(Graph.ColorParameter(TEXT("Tint"), FLinearColor::White), true, true, true) },
			{ TEXT("Tone"), FPin{ Vertex.Expression, 1 } }, { TEXT("Open"), FPin{ Vertex.Expression, 2 } }, { TEXT("Beneath"), Beneath },
			{ TEXT("UnderTint"), Graph.Mask(Graph.ColorParameter(TEXT("UnderTint"), FLinearColor::White), true, true, true) },
			{ TEXT("Halo"), Graph.Mask(Graph.ColorParameter(TEXT("Halo"), FLinearColor::White), true, true, true) },
			{ TEXT("RunTint"), Graph.Mask(Graph.ColorParameter(TEXT("RunTint"), FLinearColor(0.45f, 0.42f, 0.38f)), true, true, true) },
			{ TEXT("Grime"), Graph.ScalarParameter(TEXT("Grime"), 0.f) }, { TEXT("Wear"), Worn }, { TEXT("Rusted"), Rusted }, { TEXT("Sheet"), Sheet }, { TEXT("Foot"), Foot }, { TEXT("D"), Data },
			{ TEXT("Leak"), Leak }, { TEXT("FarChips"), FPin{ Far.Expression, 3 } } }, 3);
		Graph.Output(Color, MP_BaseColor);
		// A room's walls, floor and ceiling throw the day back at each other, warmed by the lamps: nothing bounces light on
		// the phone's renderer, and without it a furnished room reads as a grey box.
		Graph.Output(Graph.Mul(Graph.Mul(Color, Graph.OneMinus(Graph.Mask(Worn, false, false, false, true))), Graph.Color(FLinearColor(0.13f, 0.108f, 0.078f))), MP_EmissiveColor);
		Graph.Output(Graph.Custom(RoughCode, { { TEXT("Rough"), Graph.ScalarParameter(TEXT("Roughness"), 0.85f) }, { TEXT("Varied"), Alpha(Finish) },
			{ TEXT("RoughVary"), Graph.ScalarParameter(TEXT("RoughVary"), 0.f) }, { TEXT("UnderRough"), Graph.ScalarParameter(TEXT("UnderRough"), 0.9f) },
			{ TEXT("Wear"), Worn }, { TEXT("Foot"), Foot }, { TEXT("Sheet"), Sheet } }, 1), MP_Roughness);
		Graph.Output(Graph.Mul(Graph.ScalarParameter(TEXT("Metallic"), 0.f), Graph.OneMinus(Graph.Mask(Worn, true, false))), MP_Metallic);
		Graph.Output(Graph.Custom(NormalCode, { { TEXT("UV"), UV }, { TEXT("Bumps"), Bumps }, { TEXT("Bump"), Graph.ScalarParameter(TEXT("Bump"), 1.f) },
			{ TEXT("UnderBumps"), UnderBumps }, { TEXT("Wear"), Worn }, { TEXT("Sheet"), Sheet }, { TEXT("Depth"), Graph.ScalarParameter(TEXT("Depth"), 0.3f) } }, 3), MP_Normal);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The looks.

	/** How a look is finished; unset scans leave the plain look's own pattern on it. */
	struct FRecipe
	{
		const FScan* Finish = nullptr;
		FVector2f Tile = FVector2f(200.f, 200.f);
		const FScan* Under = nullptr;
		FVector2f UnderTile = FVector2f(200.f, 200.f);
		FLinearColor UnderTint = FLinearColor::White;
		/** On the look's own colour: weather and dust, where the plain look was painted for a softer light. */
		FLinearColor Shade = FLinearColor::White;
		FLinearColor Halo = FLinearColor::White;
		FLinearColor RunTint = FLinearColor(0.45f, 0.42f, 0.38f);
		float Patches = 0.f;
		float Chips = 0.f;
		float Cracks = 0.f;
		float RoughVary = 0.f;
		float Bump = 1.f;
		/** How deep a loss lies under the finish (cm). */
		float Depth = 0.3f;
		float Grime = -1.f;
		float Roughness = -1.f;
		bool bSheet = false;
		/** The finish is drawn in its true colours; the plain look's average is not laid on it. */
		bool bOwnColour = false;
		/** What lies beneath is rust: dark in its middle, and running down from it. */
		bool bRusts = false;
		EGrain Grain = EGrain::Wall;
		EProfile Profile = EProfile::Flat;
	};

	FLinearColor Neutral(float R, float G, float B)
	{
		return FLinearColor(R, G, B) * (1.f / ScanMean);
	}

	FRecipe Metal(float Rougher)
	{
		FRecipe R;
		R.Finish = &Paint;
		R.Tile = FVector2f(150.f, 150.f);
		R.Under = &Rust;
		// Old rust, brown; the scan's own is the bright orange of a week's.
		R.UnderTint = FLinearColor(0.46f, 0.68f, 1.f);
		R.Halo = FLinearColor(0.78f, 0.6f, 0.47f);
		R.bRusts = true;
		R.RunTint = FLinearColor(0.55f, 0.36f, 0.24f);
		R.Patches = 0.07f;
		R.Chips = 0.5f;
		R.RoughVary = 0.9f;
		R.Bump = 0.7f;
		R.Depth = 0.06f;
		R.Roughness = Rougher;
		return R;
	}

	FRecipe Timber(EProfile Profile)
	{
		FRecipe R;
		R.Finish = &Planks;
		R.Tile = FVector2f(PlankRow * PlankRows, PlankRow * PlankRows);
		R.RunTint = FLinearColor(0.42f, 0.4f, 0.38f);
		R.RoughVary = 1.f;
		R.Bump = 1.2f;
		R.Grain = EGrain::Along;
		R.Profile = Profile;
		return R;
	}

	FRecipe PaintedTimber()
	{
		FRecipe R;
		R.Finish = &Paint;
		R.Tile = FVector2f(110.f, 110.f);
		R.Under = &Planks;
		R.UnderTile = FVector2f(PlankRow * PlankRows, PlankRow * PlankRows);
		R.UnderTint = Neutral(0.3f, 0.25f, 0.2f);
		R.Halo = FLinearColor(0.86f, 0.82f, 0.74f);
		R.Patches = 0.12f;
		R.Chips = 0.55f;
		R.RoughVary = 0.7f;
		R.Bump = 0.5f;
		R.Depth = 0.08f;
		R.Grain = EGrain::Along;
		return R;
	}

	FRecipe Poured(const FLinearColor& Shade)
	{
		FRecipe R;
		R.Shade = Shade;
		R.Finish = &Concrete;
		R.Tile = FVector2f(260.f, 260.f);
		R.Under = &Aggregate;
		R.UnderTile = FVector2f(110.f, 110.f);
		R.UnderTint = Neutral(0.2f, 0.19f, 0.17f);
		R.Halo = FLinearColor(0.88f, 0.87f, 0.85f);
		R.Patches = 0.16f;
		R.Chips = 0.4f;
		R.Cracks = 0.6f;
		R.RoughVary = 1.f;
		R.Bump = 1.1f;
		R.Depth = 0.5f;
		return R;
	}

	FRecipe Rendered()
	{
		FRecipe R;
		R.Finish = &Render;
		R.Tile = FVector2f(240.f, 120.f);
		R.Under = &Brick;
		R.UnderTile = FVector2f(240.f, 120.f);
		R.UnderTint = FLinearColor(0.56f, 0.5f, 0.56f);
		R.Halo = FLinearColor(0.86f, 0.83f, 0.78f);
		R.Patches = 0.22f;
		R.Chips = 0.16f;
		R.Cracks = 0.9f;
		R.RoughVary = 1.2f;
		R.Bump = 1.1f;
		R.Depth = 1.2f;
		return R;
	}

	FRecipe RecipeOf(EMapSurface Look, bool bSmall)
	{
		switch (Look)
		{
		case EMapSurface::PlasterWhite:
		case EMapSurface::PlasterCream:
		case EMapSurface::PlasterOchre:
		case EMapSurface::PlasterPink:
		case EMapSurface::PlasterBlue:
		case EMapSurface::PlasterMint:
		case EMapSurface::PlasterTerracotta:
		case EMapSurface::RenderGrey:
		case EMapSurface::DadoGreen:
		{
			FRecipe R = Rendered();
			if (Look == EMapSurface::DadoGreen)
			{
				// Rooms' colours, faded: at full strength they were the loudest thing in the house.
				R.Shade = FLinearColor(0.8f, 0.55f, 0.5f);
			}
			else if (Look == EMapSurface::PlasterBlue)
			{
				R.Shade = FLinearColor(0.7f, 0.62f, 0.55f);
			}
			if (bSmall)
			{
				// A moulding, a stripe of an awning, a blind: too thin for brick to show through.
				R.Patches = 0.f;
				R.Chips = 0.f;
				R.Cracks = 0.f;
				R.Bump = 0.3f;
			}
			return R;
		}
		case EMapSurface::Concrete:
		case EMapSurface::Precast:
			return Poured(FLinearColor(0.5f, 0.48f, 0.445f));
		case EMapSurface::Paving:
			return Poured(FLinearColor(0.74f, 0.71f, 0.65f));
		case EMapSurface::ConcreteDark:
			return Poured(FLinearColor(0.9f, 0.87f, 0.82f));
		case EMapSurface::RedOxide:
			return Poured(FLinearColor(0.68f, 0.76f, 0.78f));
		case EMapSurface::CladTeal:
		case EMapSurface::CladBlue:
		case EMapSurface::CladOlive:
		{
			FRecipe R = Metal(0.55f);
			R.Patches = 0.09f;
			R.bSheet = !bSmall;
			R.Profile = bSmall ? EProfile::Flat : EProfile::Ribs;
			return R;
		}
		case EMapSurface::Shutter:
		{
			FRecipe R = Metal(0.5f);
			R.Profile = EProfile::Slats;
			return R;
		}
		case EMapSurface::TinGrey:
		case EMapSurface::TinBlue:
		case EMapSurface::TinRed:
		case EMapSurface::TinGreen:
		case EMapSurface::TinRust:
			if (!bSmall)
			{
				// A whole sheet keeps its scanned corrugation, and rusts through it.
				FRecipe R = Metal(0.55f);
				R.Finish = nullptr;
				R.Patches = 0.3f;
				R.RoughVary = 0.f;
				R.Bump = 1.f;
				return R;
			}
			return Metal(0.5f);
		case EMapSurface::Galvanised:
		{
			// Zinc gone dull and streaked, rust coming at its joints; new it was the whitest thing in the valley.
			FRecipe R = Metal(0.6f);
			R.Shade = FLinearColor(0.56f, 0.56f, 0.54f);
			R.Grime = 0.9f;
			R.Patches = 0.16f;
			R.Chips = 0.7f;
			return R;
		}
		case EMapSurface::Metal:
		case EMapSurface::PaintBlack:
		case EMapSurface::CraneYellow:
			return Metal(0.48f);
		case EMapSurface::Trim:
		case EMapSurface::PaintWhite:
		{
			// Years of hands and weather on a farm's white gloss: fresh paint glared in the sun.
			FRecipe R = PaintedTimber();
			R.Shade = FLinearColor(0.76f, 0.735f, 0.68f);
			R.Grime = 0.75f;
			R.Chips = 0.75f;
			R.RoughVary = 1.1f;
			return R;
		}
		case EMapSurface::PaintGreen:
		case EMapSurface::PaintBlue:
		case EMapSurface::PaintRed:
		case EMapSurface::Teal:
			return PaintedTimber();
		case EMapSurface::Wood:
		case EMapSurface::WoodDark:
			return Timber(EProfile::Flat);
		case EMapSurface::BoardGrey:
		case EMapSurface::BoardRed:
		case EMapSurface::BoardNatural:
			return Timber(bSmall ? EProfile::Flat : EProfile::Boards);
		case EMapSurface::FloorBoards:
		{
			// Laid boards run on through the room, one floor.
			FRecipe R = Timber(EProfile::Flat);
			R.Grain = EGrain::Wall;
			R.Bump = 0.7f;
			// Waxed and trodden for a lifetime: as light as new timber the floor outshone the furniture on it.
			R.Shade = FLinearColor(0.7f, 0.66f, 0.64f);
			return R;
		}
		case EMapSurface::FloorQuarry:
		{
			// 15 cm clay tiles, their joints full of dirt: the plain look's 25 cm ones were as clean as a kitchen's.
			FRecipe R;
			R.Finish = &Tiles;
			R.bOwnColour = true;
			R.Tile = FVector2f(180.f, 180.f);
			R.RoughVary = 1.f;
			R.Roughness = 0.66f;
			R.Bump = 0.9f;
			return R;
		}
		case EMapSurface::BrickRed:
		case EMapSurface::BrickOld:
		{
			FRecipe R;
			R.Finish = &Brick;
			R.Tile = FVector2f(240.f, 120.f);
			R.RoughVary = 0.5f;
			R.Bump = 1.2f;
			return R;
		}
		case EMapSurface::Rust:
		case EMapSurface::RustDark:
		{
			FRecipe R;
			R.Finish = &Rust;
			R.RoughVary = 0.8f;
			return R;
		}
		default:
			return FRecipe();
		}
	}

	const FSkin* MakeSkin(const FPlainLook& Plain, bool bSmall, bool bSheeting = false)
	{
		const int32 Key = static_cast<int32>(Plain.Look) + (bSheeting ? 2000 : (bSmall ? 1000 : 0));
		if (const FSkin* Made = Skins.Find(Key))
		{
			return Made;
		}
		FRecipe Recipe = RecipeOf(Plain.Look, bSmall || bSheeting);
		Recipe.bSheet |= bSheeting;
		const bool bScanned = Recipe.Finish && Recipe.Finish->Color && Recipe.Finish->Normal;
		const bool bUnder = Recipe.Under && Recipe.Under->Color && Recipe.Under->Normal;
		const FString Name = FString::Printf(TEXT("MI_BD_Wall_%s%s"), *Plain.Name, bSheeting ? TEXT("Sheet") : (bSmall ? TEXT("Small") : TEXT("")));
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package || !WallMaterial)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(WallMaterial);
		auto Scalar = [Instance](const TCHAR* Parameter, float Value) { Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Parameter), Value); };
		auto Vector = [Instance](const TCHAR* Parameter, const FLinearColor& Value) { Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Parameter), Value); };
		auto Texture = [Instance](const TCHAR* Parameter, UTexture2D* Value) { Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Parameter), Value); };
		FLinearColor Tint = Recipe.bOwnColour ? Recipe.Shade : Plain.Tint * Recipe.Shade;
		if (bScanned && !Recipe.bOwnColour)
		{
			// The colour the look had on average, laid on a scan whose own average is known.
			const FLinearColor Had = IronveilMapPhotos::MeanColor(Plain.Pattern).Get(FLinearColor::White);
			const FLinearColor Has = IronveilMapPhotos::MeanColor(Recipe.Finish->Color).Get(FLinearColor(ScanMean, ScanMean, ScanMean));
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				Tint.Component(Channel) = Plain.Tint.Component(Channel) * Recipe.Shade.Component(Channel) * Had.Component(Channel) / FMath::Max(Has.Component(Channel), 0.02f);
			}
		}
		Texture(TEXT("Finish"), bScanned ? Recipe.Finish->Color : Plain.Pattern);
		Texture(TEXT("Bumps"), bScanned ? Recipe.Finish->Normal : (Plain.Bumps ? Plain.Bumps : Flat));
		Texture(TEXT("Beneath"), bUnder ? Recipe.Under->Color : Rust.Color);
		Texture(TEXT("UnderBumps"), bUnder ? Recipe.Under->Normal : Flat);
		Vector(TEXT("Tint"), Tint);
		Vector(TEXT("UnderTint"), Recipe.UnderTint);
		Vector(TEXT("Halo"), Recipe.Halo);
		Vector(TEXT("RunTint"), Recipe.RunTint);
		Scalar(TEXT("TileU"), bScanned ? Recipe.Tile.X : Plain.TileSize);
		Scalar(TEXT("TileV"), bScanned ? Recipe.Tile.Y : Plain.TileSize);
		Scalar(TEXT("UnderTileU"), Recipe.UnderTile.X);
		Scalar(TEXT("UnderTileV"), Recipe.UnderTile.Y);
		Scalar(TEXT("Patches"), bUnder ? Recipe.Patches : 0.f);
		Scalar(TEXT("Chips"), bUnder ? Recipe.Chips : 0.f);
		Scalar(TEXT("Cracks"), Recipe.Cracks);
		Scalar(TEXT("Sheet"), Recipe.bSheet ? 1.f : 0.f);
		Scalar(TEXT("Rusting"), Recipe.bRusts ? 1.f : 0.f);
		Scalar(TEXT("Grime"), Recipe.Grime >= 0.f ? Recipe.Grime : FMath::Min(Plain.Grime * 1.1f, 1.f));
		Scalar(TEXT("Roughness"), Recipe.Roughness >= 0.f ? Recipe.Roughness : Plain.Roughness);
		Scalar(TEXT("RoughVary"), bScanned ? Recipe.RoughVary : 0.f);
		Scalar(TEXT("UnderRough"), 0.9f);
		Scalar(TEXT("Metallic"), FMath::Min(Plain.Metallic, 0.35f));
		Scalar(TEXT("Bump"), Recipe.Bump);
		Scalar(TEXT("Depth"), Recipe.Depth);
		Instance->PostEditChange();
		if (!IronveilEditorAssets::SaveAsset(Instance))
		{
			return nullptr;
		}
		return &Skins.Add(Key, { Instance, Recipe.Grain, Recipe.Profile });
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Glass.

	/**
	 * What a pane reflects: the ground, a soft uneven line of trees a little over the horizon, and above it the sky the
	 * map really has, its photographed clouds where they stand (IronveilMapArt's dome). Out: the colour, and in alpha how
	 * much of it there is, more at a glancing view, with a haze of dust over the pane.
	 */
	const TCHAR* const PaneCode = TEXT(R"(
float3 V = normalize(Rel);
float3 R = V - 2.0 * dot(N, V) * N;
float az = atan2(R.y, R.x);
float top = 0.05 + 0.022 * sin(az * 7.0) + 0.014 * sin(az * 17.0 + 1.3) + 0.01 * sin(az * 41.0 + 0.4) + 0.006 * sin(az * 97.0 + 2.1);
float3 ground = float3(0.12, 0.115, 0.08);
float3 trees = float3(0.045, 0.06, 0.04);
float3 sky = lerp(float3(0.5, 0.58, 0.68), float3(0.16, 0.3, 0.62), saturate((R.z - top) / 0.55));
sky = lerp(sky, Clouds, Cover * saturate(R.z * 12.0));
float3 low = lerp(ground, trees, smoothstep(-0.12, -0.02, R.z));
float3 seen = lerp(low, sky, smoothstep(top - 0.018, top + 0.018, R.z));
float glance = pow(1.0 - saturate(abs(dot(N, V))), 4.0);
float much = lerp(0.2, 0.9, glance);
float dust = 0.1 + 0.1 * Smear;
float3 dusty = float3(0.42, 0.4, 0.36);
float opacity = saturate(much + dust);
return float4((seen * much + dusty * dust * 0.8) / max(opacity, 0.01) * Light, opacity);
)");

	const TCHAR* const PaneSkyCode = TEXT(R"(
float3 V = normalize(Rel);
float3 R = V - 2.0 * dot(N, V) * N;
float yaw = atan2(R.y, R.x) / 6.2831853;
float up = asin(clamp(R.z, 0.0, 1.0)) / 1.5707963;
return float2(Turn + yaw, clamp(1.0 - up, 0.01, 0.97));
)");

	UMaterialInterface* MakePane(UTexture2D* Wear, UTexture2D* SkyClouds)
	{
		UMaterial* Material = IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_BD_Pane"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		FIronveilMaterialGraph Graph(*Material);
		const FPin Relative = Graph.CameraRelativePosition();
		const FPin Facing = Graph.VertexNormal();
		// The dome lays the photograph with its sun at the map's (IronveilMapArt, SkyCloudsSunU).
		const float Turn = 217.2f / 360.f - (IronveilMapArt::SunRotation.Yaw + 180.f) / 360.f;
		FPin Clouds = Graph.Color(FLinearColor(0.7f, 0.74f, 0.8f));
		FPin Cover = Graph.Scalar(0.f);
		if (SkyClouds)
		{
			const FPin Sample = Graph.Texture(SkyClouds, Graph.Custom(PaneSkyCode, { { TEXT("Rel"), Relative }, { TEXT("N"), Facing }, { TEXT("Turn"), Graph.Scalar(Turn) } }, 2));
			Clouds = Sample;
			Cover = { Sample.Expression, 4 };
		}
		const FPin World = Graph.WorldPosition();
		const FPin SmearUV = Graph.Custom(TEXT("return float2((P.x + P.y) / 210.0, -P.z / 160.0);"), { { TEXT("P"), World } }, 2);
		const FPin Smear = { Graph.Texture(Wear, SmearUV).Expression, 1 };
		const FPin Seen = Graph.Custom(PaneCode, { { TEXT("Rel"), Relative }, { TEXT("N"), Facing }, { TEXT("Clouds"), Clouds }, { TEXT("Cover"), Cover },
			{ TEXT("Smear"), Smear }, { TEXT("Light"), Graph.ScalarParameter(TEXT("Light"), 0.8f) } }, 4);
		Graph.Output(Graph.Mask(Seen, true, true, true), MP_EmissiveColor);
		Graph.Output(Graph.Mask(Seen, false, false, false, true), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}
}

bool IronveilMapWallArt::Build(TArray<FPlainLook> Looks, UTexture2D* FlatBumps, UTexture2D* SkyClouds)
{
	using namespace IronveilMapWallArtDetail;
	Plains = MoveTemp(Looks);
	Skins.Reset();
	Flat = FlatBumps;
	Render = ImportScan(TEXT("PaintedPlaster017"), TEXT("Render"), 2048, 1024, true, 2.2f);
	// PaintedMetal004's own colour is a flat red; the weathered concrete's soft blotches stand in for sun-faded paint.
	Paint = ImportScan(TEXT("PaintedMetal004"), TEXT("Paint"), 1024, 1024, true, 0.8f, TEXT("Concrete042A"));
	Planks = ImportScan(TEXT("Planks023A"), TEXT("Planks"), 1024, 1024, true, 1.7f);
	Concrete = ImportScan(TEXT("Concrete042A"), TEXT("Concrete"), 1024, 1024, true, 0.95f);
	Aggregate = ImportScan(TEXT("Concrete040"), TEXT("Aggregate"), 512, 512, true, 1.f);
	Rust = ImportScan(TEXT("Rust009"), TEXT("Rust"), 1024, 1024, false, 1.f);
	Brick = ImportScan(TEXT("Bricks105"), TEXT("Brick"), 2048, 1024, false, 1.15f);
	Tiles = MakeTiles();
	UTexture2D* const Wear = MakeWear();
	if (!Render.Color || !Render.Normal || !Brick.Color || !Brick.Normal || !Rust.Color || !Wear || !Flat)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Wall art: neither the scans under Local/Sources/CC0/ambientCG nor their saved copies are here."));
		return false;
	}
	WallMaterial = MakeWall(Wear);
	PaneMaterial = MakePane(Wear, SkyClouds);
	return WallMaterial && PaneMaterial;
}

const IronveilMapWallArt::FSkin* IronveilMapWallArt::SkinOf(const UMaterialInterface* Plain, bool bSmall)
{
	using namespace IronveilMapWallArtDetail;
	const FPlainLook* Look = Plain ? Plains.FindByPredicate([Plain](const FPlainLook& Each) { return Each.Plain == Plain; }) : nullptr;
	return Look ? MakeSkin(*Look, bSmall) : nullptr;
}

UMaterialInterface* IronveilMapWallArt::Material(EMapSurface Look, bool bSmall)
{
	using namespace IronveilMapWallArtDetail;
	const FPlainLook* Plain = Plains.FindByPredicate([Look](const FPlainLook& Each) { return Each.Look == Look; });
	const FSkin* Skin = Plain ? MakeSkin(*Plain, bSmall) : nullptr;
	return Skin ? Skin->Material : nullptr;
}

UMaterialInterface* IronveilMapWallArt::Fitted(const IronveilMapArt::FLibrary& Art, EMapSurface Look)
{
	UMaterialInterface* const Finished = Material(Look, true);
	return Finished ? Finished : Art.Surface(Look);
}

UMaterialInterface* IronveilMapWallArt::Sheeting(EMapSurface Look)
{
	using namespace IronveilMapWallArtDetail;
	const FPlainLook* Plain = Plains.FindByPredicate([Look](const FPlainLook& Each) { return Each.Look == Look; });
	const FSkin* Skin = Plain ? MakeSkin(*Plain, false, true) : nullptr;
	return Skin ? Skin->Material : nullptr;
}

FIronveilMeshBuilder IronveilMapWallArt::Dressed(const FIronveilMeshBuilder& Plain, int32 Sections, TFunctionRef<FPlace(const FIronveilMeshBuilder::FVertex&)> PlaceOf)
{
	FIronveilMeshBuilder Out(Sections);
	const TArray<FIronveilMeshBuilder::FVertex>& Vertices = Plain.GetVertices();
	for (const FIronveilMeshBuilder::FVertex& Vertex : Vertices)
	{
		const FPlace Place = PlaceOf(Vertex);
		// A part's own chance from where its texture row lies, so neighbouring boards differ.
		const float Chance = FMath::Frac(FMath::Sin(FMath::FloorToFloat(Place.UV.Y / 13.f) * 12.9898f) * 43758.547f);
		// The shade is stored encoded, as VertexData's values are: it is a tone already.
		const FLinearColor Color(Vertex.Color.R, 1.f, FMath::Pow(FMath::Abs(Chance), 2.2f), 1.f);
		const int32 Index = Out.AddVertex(Vertex.Position, Vertex.Normal, Color, Place.UV);
		Out.SetTangent(Index, Place.U, FVector3f::DotProduct(FVector3f::CrossProduct(Place.U, Vertex.Normal), Place.V) >= 0.f ? -1.f : 1.f);
		Out.SetData(Index, FVector2f(Place.Below, Place.Above));
	}
	for (int32 Section = 0; Section < Sections; ++Section)
	{
		const TArray<int32>& Indices = Plain.GetSectionIndices(Section);
		for (int32 Corner = 0; Corner + 2 < Indices.Num(); Corner += 3)
		{
			// AddTriangle winds each to face its normals, and these already do.
			const FVector3f Facing = Vertices[Indices[Corner]].Normal + Vertices[Indices[Corner + 1]].Normal + Vertices[Indices[Corner + 2]].Normal;
			const FVector3f A = Vertices[Indices[Corner]].Position;
			const FVector3f Wound = FVector3f::CrossProduct(Vertices[Indices[Corner + 2]].Position - A, Vertices[Indices[Corner + 1]].Position - A);
			Out.AddTriangle(Section, Indices[Corner], Indices[Corner + 1], Indices[Corner + 2], Wound.SquaredLength() > 1.e-8f ? Wound : Facing);
		}
	}
	return Out;
}

IronveilMapWallArt::FPlace IronveilMapWallArt::Joinery(const FIronveilMeshBuilder::FVertex& Vertex, float Lift)
{
	const FVector3f& P = Vertex.Position;
	const FVector3f N = Vertex.Normal.GetAbs();
	FPlace Place;
	if (N.Z > 0.7f)
	{
		Place.UV = FVector2f(P.X, P.Y);
		Place.U = FVector3f::ForwardVector;
		Place.V = FVector3f::RightVector;
	}
	else
	{
		const bool bSide = N.X > N.Y;
		Place.UV = FVector2f(-P.Z, bSide ? P.Y : P.X);
		Place.U = FVector3f(0.f, 0.f, -1.f);
		Place.V = bSide ? FVector3f::RightVector : FVector3f::ForwardVector;
	}
	Place.Above = P.Z + Lift;
	return Place;
}

UMaterialInterface* IronveilMapWallArt::Pane()
{
	return IronveilMapWallArtDetail::PaneMaterial;
}

FLinearColor IronveilMapWallArt::VertexData(float Tone, float Open, float Chance, bool bEdge)
{
	// The mesh stores vertex colours sRGB-encoded in 8 bits and the material reads the stored value as it is.
	auto Stored = [](float Value) { return FMath::Pow(FMath::Clamp(Value, 0.f, 1.f), 2.2f); };
	return FLinearColor(Stored(Tone), Stored(Open), Stored(Chance), bEdge ? 0.f : 1.f);
}
