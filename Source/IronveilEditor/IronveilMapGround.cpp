#include "IronveilMapGround.h"

#include "Async/ParallelFor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapConifers.h"
#include "IronveilMapGroundDetail.h"
#include "IronveilMapKit.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMapPhotos.h"
#include "IronveilMapSlice.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "World/IronveilGroundCover.h"

namespace IronveilMapGroundDetail
{
	double Noise(const FVector2D& P, int32 Seed)
	{
		auto Hash = [Seed](int32 X, int32 Y)
		{
			uint32 H = static_cast<uint32>(X) * 2654435761u + static_cast<uint32>(Y) * 1597334677u + static_cast<uint32>(Seed) * 3812015801u;
			H = (H ^ (H >> 15)) * 2246822519u;
			H = (H ^ (H >> 13)) * 3266489917u;
			return static_cast<double>((H ^ (H >> 16)) & 0xFFFFFFu) / static_cast<double>(0xFFFFFF);
		};
		const int32 X = FMath::FloorToInt(P.X);
		const int32 Y = FMath::FloorToInt(P.Y);
		const double SX = FMath::SmoothStep(0.0, 1.0, P.X - X);
		const double SY = FMath::SmoothStep(0.0, 1.0, P.Y - Y);
		return FMath::Lerp(FMath::Lerp(Hash(X, Y), Hash(X + 1, Y), SX), FMath::Lerp(Hash(X, Y + 1), Hash(X + 1, Y + 1), SX), SY);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Textures. The files' bytes are stored as they are: the relief's are linear numbers, which the image helpers would
	// take for sRGB (as they do every 8-bit file) and bend.

	namespace
	{
		constexpr int32 LayerSize = 1024;
		/** The arrays' slices, in FLayer's order. */
		const TCHAR* const LayerFiles[] = { TEXT("dry"), TEXT("green"), TEXT("earth"), TEXT("gravel"), TEXT("leaves"), TEXT("needles"), TEXT("chaff"), TEXT("moss") };
		constexpr int32 NumLayers = UE_ARRAY_COUNT(LayerFiles);
		/** The painted slow noises (IronveilMapGround::PaintNoise). */
		const TCHAR* const NoiseTexture = TEXT("T_SL_GroundNoise");

		FString SourceFile(const FString& Name)
		{
			return FPaths::ProjectDir() / TEXT("Local/Sources/Ground") / Name;
		}

		/** An image file's pixels as BGRA bytes, unconverted; false when the file is not here. */
		bool ReadBytes(const FString& File, FImage& Out)
		{
			if (!FPaths::FileExists(File) || !FImageUtils::LoadImage(*File, Out) || Out.SizeX <= 0)
			{
				return false;
			}
			if (Out.Format != ERawImageFormat::BGRA8)
			{
				Out.ChangeFormat(ERawImageFormat::BGRA8, Out.GammaSpace);
			}
			return true;
		}

		/** Half the size each way, the plain mean of each four pixels (for linear data). */
		void Halve(FImage& Image)
		{
			FImage Half;
			Half.Init(Image.SizeX / 2, Image.SizeY / 2, ERawImageFormat::BGRA8, Image.GammaSpace);
			const TArrayView64<const FColor> From = Image.AsBGRA8();
			TArrayView64<FColor> To = Half.AsBGRA8();
			for (int64 Y = 0; Y < Half.SizeY; ++Y)
			{
				for (int64 X = 0; X < Half.SizeX; ++X)
				{
					const FColor* const A = &From[Y * 2 * Image.SizeX + X * 2];
					const FColor* const B = A + Image.SizeX;
					auto Mean = [](uint8 P, uint8 Q, uint8 R, uint8 S) { return static_cast<uint8>((P + Q + R + S + 2) / 4); };
					To[Y * Half.SizeX + X] = FColor(Mean(A[0].R, A[1].R, B[0].R, B[1].R), Mean(A[0].G, A[1].G, B[0].G, B[1].G), Mean(A[0].B, A[1].B, B[0].B, B[1].B),
						Mean(A[0].A, A[1].A, B[0].A, B[1].A));
				}
			}
			Image = MoveTemp(Half);
		}

		template <typename T>
		T* LoadSaved(const TCHAR* Name)
		{
			return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *IronveilMapArt::ArtRoot, Name, Name));
		}

		template <typename T>
		T* NewTexture(const TCHAR* Name)
		{
			UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(IronveilMapArt::ArtRoot / Name, FPackageName::GetAssetPackageExtension());
			T* const Texture = Package ? NewObject<T>(Package, Name, RF_Public | RF_Standalone) : nullptr;
			if (Texture)
			{
				Texture->PreEditChange(nullptr);
			}
			return Texture;
		}

		/** The layers' colours (_c, height in alpha) or relief (_n: normal X and Y, roughness, occlusion) as one array. */
		UTexture2DArray* LayerArray(const TCHAR* Name, const TCHAR* Suffix, bool bColour)
		{
			TArray64<uint8> Bytes;
			for (const TCHAR* const Layer : LayerFiles)
			{
				FImage Image;
				if (!ReadBytes(SourceFile(FString::Printf(TEXT("ground_%s_%s.png"), Layer, Suffix)), Image) || Image.SizeX != LayerSize || Image.SizeY != LayerSize)
				{
					return LoadSaved<UTexture2DArray>(Name);
				}
				Bytes.Append(Image.RawData);
			}
			UTexture2DArray* const Texture = NewTexture<UTexture2DArray>(Name);
			if (!Texture)
			{
				return nullptr;
			}
			Texture->Source.Init(LayerSize, LayerSize, NumLayers, 1, TSF_BGRA8, Bytes.GetData());
			Texture->SRGB = bColour;
			// The relief's normal, roughness and occlusion have nothing to do with one another, which only BC7 keeps apart.
			Texture->CompressionSettings = bColour ? TC_Default : TC_BC7;
			Texture->LODGroup = TEXTUREGROUP_World;
			// An array is made without mips unless it is told otherwise: every pixel of ground, however far, then read the full
			// 1024 texels, which was grain all over the land from the air and the most a phone can be made to read (2026-12-25).
			Texture->MipGenSettings = bColour ? TMGS_Sharpen1 : TMGS_SimpleAverage;
			Texture->AddressX = TA_Wrap;
			Texture->AddressY = TA_Wrap;
			Texture->NeverStream = true;
			Texture->PostEditChange();
			return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
		}

		/** One image as a texture; Set gives it its settings. */
		UTexture2D* SingleTexture(const TCHAR* Name, FImage* Image, TFunctionRef<void(UTexture2D&)> Set)
		{
			if (!Image)
			{
				return LoadSaved<UTexture2D>(Name);
			}
			UTexture2D* const Texture = NewTexture<UTexture2D>(Name);
			if (!Texture)
			{
				return nullptr;
			}
			Texture->Source.Init(Image->SizeX, Image->SizeY, 1, 1, TSF_BGRA8, Image->RawData.GetData());
			Texture->LODGroup = TEXTUREGROUP_World;
			Set(*Texture);
			Texture->PostEditChange();
			return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
		}
	}

	const FTextures& Textures()
	{
		static TMap<FString, FTextures> Made;
		if (const FTextures* const Found = Made.Find(IronveilMapArt::ArtRoot))
		{
			return *Found;
		}
		FTextures& Out = Made.Add(IronveilMapArt::ArtRoot);
		Out.Colours = LayerArray(TEXT("T_SL_GroundLayers"), TEXT("c"), true);
		Out.Relief = LayerArray(TEXT("T_SL_GroundRelief"), TEXT("n"), false);
		FImage Image;
		const bool bGrass = ReadBytes(SourceFile(TEXT("grass_sheet.png")), Image);
		Out.Grass = SingleTexture(TEXT("T_SL_GrassSheet"), bGrass ? &Image : nullptr, [](UTexture2D& Texture)
		{
			Texture.SRGB = true;
			Texture.CompressionSettings = TC_Default;
			Texture.AddressX = TA_Clamp;
			Texture.AddressY = TA_Clamp;
			// The blades keep their coverage down the mips, so distant grass does not thin to nothing.
			Texture.bDoScaleMipsForAlphaCoverage = true;
			Texture.AlphaCoverageThresholds = FVector4(0.0, 0.0, 0.0, GrassClip);
		});
		const bool bWear = ReadBytes(SourceFile(TEXT("road_wear.png")), Image);
		Out.RoadWear = SingleTexture(TEXT("T_SL_RoadWear"), bWear ? &Image : nullptr, [](UTexture2D& Texture)
		{
			Texture.SRGB = false;
			Texture.CompressionSettings = TC_BC7;
		});
		const FString CC0 = FPaths::ProjectDir() / TEXT("Local/Sources/CC0/ambientCG");
		const FLinearColor AsphaltMean = FLinearColor::FromSRGBColor(FColor(116, 111, 103));
		Out.Asphalt = IronveilMapPhotos::ImportFile(CC0 / TEXT("Asphalt031/Asphalt031_2K-JPG_Color.jpg"), TEXT("T_SL_Asphalt"), 1024, IronveilMapPhotos::EUse::Color, &AsphaltMean);
		const bool bAsphalt = ReadBytes(CC0 / TEXT("Asphalt031/Asphalt031_2K-JPG_NormalDX.jpg"), Image);
		if (bAsphalt)
		{
			Halve(Image);
		}
		Out.AsphaltRelief = SingleTexture(TEXT("T_SL_AsphaltRelief"), bAsphalt ? &Image : nullptr, [](UTexture2D& Texture)
		{
			Texture.SRGB = false;
			Texture.CompressionSettings = TC_BC7;
		});
		const FLinearColor ConcreteMean = FLinearColor::FromSRGBColor(FColor(142, 137, 125));
		Out.KerbConcrete = IronveilMapPhotos::ImportFile(CC0 / TEXT("Concrete042A/Concrete042A_2K-JPG_Color.jpg"), TEXT("T_SL_KerbConcrete"), 512, IronveilMapPhotos::EUse::Color, &ConcreteMean);
		Out.Macro = LoadSaved<UTexture2D>(TEXT("T_BD_Macro"));
		Out.NoDetail = LoadSaved<UTexture2D>(TEXT("T_BD_NoGroundDetail"));
		TArray<FLinearColor> Plain;
		Plain.Init(FLinearColor(0.f, 0.5f, 0.5f, 0.f), 16);
		Out.NoMix = IronveilMapArt::SaveTexture(TEXT("T_SL_NoGroundMix"), 4, Plain, false, false, false);
		if (!Out.IsComplete())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Ground: a texture is missing; run Tools/BuildGroundTextures.py, or restore the saved ones under %s."), *IronveilMapArt::ArtRoot);
		}
		return Out;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Materials.

	namespace
	{
		using FPin = FIronveilMaterialPin;

		/**
		 * HLSL: a layer read without its repeat showing. The ground is cut into regions a few metres across by a slow noise,
		 * each region laying the same tile at an offset of its own, and neighbours cross over where the tile's own height is
		 * lower, so no seam and no row of one stain shows. Pick (0 to 1) is the place between two regions.
		 */
		const TCHAR* const TilerCode = TEXT(R"(
struct FTiler
{
	float2 P; float2 DX; float2 DY; float2 ShiftA; float2 ShiftB; float Pick; float Near;
	float4 C; float4 R;
	void Start(float2 InP, float2 InDX, float2 InDY, float Region, float InNear)
	{
		P = InP; DX = InDX; DY = InDY; Near = InNear;
		float I = floor(Region);
		Pick = Region - I;
		ShiftA = frac(sin(float2(127.1, 311.7) * I) * 437.585);
		ShiftB = frac(sin(float2(127.1, 311.7) * (I + 1.0)) * 437.585);
		C = 0; R = float4(0.5, 0.5, 0.9, 1.0);
	}
	// A layer's colour, and how far region B's tile covers A's. The nearer region's tile is read first and the other only where it
	// can show at all: a height is at most 1, and under 0.36 the crossing is still nothing.
	float ReadColour(Texture2DArray Col, SamplerState ColS, float Slice, float Tile, out float4 OutC)
	{
		float2 UV = P / Tile; float2 GX = DX / Tile; float2 GY = DY / Tile;
		bool bNearB = Pick > 0.5;
		float K = bNearB ? 1.0 - Pick : Pick;
		float Q = K * (1.0 - K);
		float T = 0.0;
		OutC = Col.SampleGrad(ColS, float3(UV + (bNearB ? ShiftB : ShiftA), Slice), GX, GY);
		[branch] if (K + (1.0 - OutC.a) * Q > 0.36)
		{
			float4 Other = Col.SampleGrad(ColS, float3(UV + (bNearB ? ShiftA : ShiftB), Slice), GX, GY);
			T = smoothstep(0.36, 0.64, K + (Other.a - OutC.a) * Q);
			OutC = lerp(OutC, Other, T);
		}
		return bNearB ? 1.0 - T : T;
	}
	// The same layer's relief, T as ReadColour gave it.
	float4 ReadRelief(Texture2DArray Rel, SamplerState RelS, float Slice, float Tile, float T)
	{
		float4 RA = float4(0.5, 0.5, 0.9, 1.0); float4 RB = RA;
		[branch] if (Near > 0.0)
		{
			float2 UV = P / Tile; float2 GX = DX / Tile; float2 GY = DY / Tile;
			[branch] if (T < 0.99) { RA = Rel.SampleGrad(RelS, float3(UV + ShiftA, Slice), GX, GY); }
			[branch] if (T > 0.01) { RB = Rel.SampleGrad(RelS, float3(UV + ShiftB, Slice), GX, GY); }
		}
		return lerp(RA, RB, T);
	}
	// A layer laid over what is there. Not read where A would come out at nothing whatever the layer's own height, which is at most 1.
	void Over(Texture2DArray Col, SamplerState ColS, Texture2DArray Rel, SamplerState RelS, float Weight, float Slice, float Tile, float3 Tint)
	{
		[branch] if (Weight > max(0.02, 0.0111 + 0.35 * C.a))
		{
			float4 NC;
			float T = ReadColour(Col, ColS, Slice, Tile, NC);
			NC.rgb *= Tint;
			float A = saturate((Weight * 2.0 - 1.0 + (NC.a - C.a) * 0.7) * 1.8 + 0.5) * saturate(Weight * 6.0);
			C = lerp(C, NC, A);
			[branch] if (A > 0.0) { R = lerp(R, ReadRelief(Rel, RelS, Slice, Tile, T), A); }
		}
	}
};
)");

		// The terrain's code, in four parts of which one of the middle two is used (bPaintedNoise). A read whose value may go unused stands
		// behind a branch, which lets the read run only where it counts, and gives its gradients, which a read in a branch must.
		const TCHAR* const TerrainMakeup = TEXT(R"(
float Range = length(Eye);
float2 P = World.xy;
float2 PX = ddx(Eye.xy);
float2 PY = ddy(Eye.xy);

// What the ground is made of: from the textures over the playable square, from their wider, coarser pair over the country round it,
// and from the vertices past that. Only one pair is read at a point, but where the two meet.
float2 Q = (P - Origin) / Size;
float Inside = saturate(min(min(Q.x, 1.0 - Q.x), min(Q.y, 1.0 - Q.y)) * 100.0);
float2 WideQ = (P - WideOrigin) / WideSize;
float Within = saturate(min(min(WideQ.x, 1.0 - WideQ.x), min(WideQ.y, 1.0 - WideQ.y)) * 16.0);
float3 Weights = pow(max(Vertex, 0.0), 2.2);
float4 Wear = float4(Weights.r, Field, Weights.b, 1.0);
// Bare earth with no litter on it, that far out, is under the plough, and as dark there as the textures have it.
float4 More = float4(0.0, 0.35 + 0.6 * Data.x, 0.8, 0.6 * smoothstep(0.5, 0.85, Weights.r) * saturate(1.0 - 2.0 * Weights.b));
[branch] if (Within > 0.0 && Inside < 1.0)
{
	Wear = lerp(Wear, WideDetail.SampleGrad(WideDetailSampler, WideQ, PX / WideSize, PY / WideSize), Within);
	More = lerp(More, WideMix.SampleGrad(WideMixSampler, WideQ, PX / WideSize, PY / WideSize), Within);
}
[branch] if (Inside > 0.0)
{
	Wear = lerp(Wear, Detail.SampleGrad(DetailSampler, Q, PX / Size, PY / Size), Inside);
	More = lerp(More, Mix.SampleGrad(MixSampler, Q, PX / Size, PY / Size), Inside);
}

// The noises that depend on the place alone: the ground's shade at 64 m, its mottling at 18 m (two reads turned against each
// other: one alone showed its 18 m repeat as rows of green squares from the air), its broken edges at 13 m, the tiler's regions.
)");

		/** Over the playable square from one texture (IronveilMapGround::PaintNoise, which must follow the reads here), past it one by one. */
		const TCHAR* const TerrainNoisePainted = TEXT(R"(
float4 Slow = Painted.Sample(PaintedSampler, Q);
[branch] if (min(min(Q.x, 1.0 - Q.x), min(Q.y, 1.0 - Q.y)) <= 0.0)
{
	Slow.r = Macro.SampleGrad(MacroSampler, P / 6400.0, PX / 6400.0, PY / 6400.0).r;
	Slow.g = 0.5 * (Macro.SampleGrad(MacroSampler, P / 1800.0 + 0.53, PX / 1800.0, PY / 1800.0).r
		+ Macro.SampleGrad(MacroSampler, float2(P.x * 0.8 - P.y * 0.6, P.x * 0.6 + P.y * 0.8) / 4700.0 + 0.21,
			float2(PX.x * 0.8 - PX.y * 0.6, PX.x * 0.6 + PX.y * 0.8) / 4700.0, float2(PY.x * 0.8 - PY.y * 0.6, PY.x * 0.6 + PY.y * 0.8) / 4700.0).r);
	Slow.b = Macro.SampleGrad(MacroSampler, P / 1300.0 + 0.29, PX / 1300.0, PY / 1300.0).r;
	Slow.a = Macro.SampleGrad(MacroSampler, P / 3000.0 + 0.11, PX / 3000.0, PY / 3000.0).r;
}
)");

		const TCHAR* const TerrainNoiseRead = TEXT(R"(
float4 Slow = 0.48;
Slow.r = Macro.Sample(MacroSampler, P / 6400.0).r;
Slow.g = 0.5 * (Macro.Sample(MacroSampler, P / 1800.0 + 0.53).r + Macro.Sample(MacroSampler, float2(P.x * 0.8 - P.y * 0.6, P.x * 0.6 + P.y * 0.8) / 4700.0 + 0.21).r);
[branch] if (Range < 9000.0 || max(Wear.r - 0.01, max(Wear.b, Data.y)) > 0.0) { Slow.b = Macro.SampleGrad(MacroSampler, P / 1300.0 + 0.29, PX / 1300.0, PY / 1300.0).r; }
Slow.a = Macro.Sample(MacroSampler, P / 3000.0 + 0.11).r;
)");

		const TCHAR* const TerrainLayers = TEXT(R"(
float M64 = Slow.r;
float M18 = Slow.g;
float Fine = Slow.b;
// Past the textures the fields come from vertices 12.5 m apart, each with its share of the land round it (SharesRound in
// IronveilMapSlice): a field's edge runs where that is a half, found here for every pixel, ragged by a metre or two and never
// finer than a pixel. As the vertices have it, it was a blur in big teeth (opening's review, 2026-12-28). Outside it stands a strip
// nobody mows, and what is worked lies in swaths 7 m wide.
float Past = saturate(2.0 - 2.0 * Within);
float Swath = 0.0;
[branch] if (Past > 0.0 && max(Weights.g, Wear.g) > 0.0)
{
	float2 Share = float2(lerp(Weights.g, Wear.r, Within), Wear.g) / 0.9;
	float Rim = 0.5 + 0.2 * (M18 - 0.48) + 0.14 * (Fine - 0.48);
	float Pixel = length(PX) + length(PY);
	float Edge = 0.03 + Pixel / 5000.0;
	float2 Worked = smoothstep(Rim - Edge, Rim + Edge, Share);
	float2 Beside = smoothstep(Rim - 0.17 - Edge, Rim - 0.13 + Edge, Share) * (1.0 - Worked);
	float Rank = Past * max(Beside.x, Beside.y) * saturate(1.5 - 6.0 * Edge);
	Wear = lerp(Wear, float4(max(Wear.r - Weights.g, 0.9 * Worked.x), 0.9 * Worked.y, Wear.b, Wear.a), Past);
	Wear.a *= 1.0 - 0.26 * Rank;
	More.g += 0.12 * Rank;
	More.a = lerp(More.a, max(More.a, 0.6 * Worked.x), Past);
	Swath = Past * saturate(1.5 - Pixel / 400.0) * cos(6.2832 * (dot(P, float2(-0.242, 0.97)) / 720.0 + 0.5 * M18));
}
// Gone from the air, where its 3 m repeat shows as a weave.
float M3 = 0.48;
[branch] if (Range < 8000.0) { M3 = lerp(Macro.SampleGrad(MacroSampler, P / 310.0 + 0.19, PX / 310.0, PY / 310.0).r, 0.48, saturate((Range - 3000.0) / 5000.0)); }
FTiler L;
// Read a little softer with distance, or the tiles' own pattern shows as a weave from the air.
float Soft = 1.0 + 1.5 * saturate((Range - 3500.0) / 9000.0);
L.Start(P, PX * Soft, PY * Soft, Slow.a * 14.0, saturate((4500.0 - Range) / 1500.0));

// Turf: green where it is mown or damp, dry where it stands, mottled at 18 m and 3 m.
// In a wood's glades, where a little litter lies (Wear.b), it stays green in the shade. The mottling eases off with distance: seen
// flat, its small patches drew out into fine parallel lines (2026-12-25).
// From the air on, from some 25 to 60 m off, it eases further and the hollows with it: at full strength the two lay over every field
// alike, a camouflage that hid what is done on each (drop's world, round 3, 2026-12-27).
float FromAbove = smoothstep(0.22, 0.5, abs(Eye.z) / max(Range, 1.0));
float Calm = FromAbove * saturate((Range - 2500.0) / 3500.0);
float Turn = 2.4 - max(1.3 * saturate((Range - 4000.0) / 9000.0), 1.6 * Calm);
// From a few steps off to where the blades run together the turf lies in patches a stride to a few metres wide: dark where it
// leans over a hollow, bleached where it is laid flat. As one even cover it was a carpet from 10 m to 40 m (2026-12-25).
// Seen from the air they read as camouflage over every meadow (drop review, 2026-12-25): there a third of them is left.
float Lies = smoothstep(400.0, 1100.0, Range) * (1.0 - smoothstep(4500.0, 9000.0, Range)) * (1.0 - 0.67 * FromAbove);
float Blot = 0.6 * Fine + 0.4 * M18;
float Under = smoothstep(0.02, 0.12, Wear.b);
// Hollows 8 to 20 m across that hold the wet: the turf greener and darker in them, and the same at every height, so the land
// keeps its pattern all the way down. Without them the open meadows were one straw yellow from the air (2026-12-27).
float Hollow = (1.0 - smoothstep(0.38, 0.56, 0.6 * M64 + 0.4 * M18)) * (1.0 - 0.45 * Calm);
// Half-worn turf still holds, matted, straw and green mixed; only what is worn harder lies open. As bare as it was worn, whole
// plots read as sand once no tufts stood on them (2026-12-25). Under the trees the litter covers the difference.
float Bare = Wear.r * lerp(sqrt(Wear.r), 1.0, Under);
float Matted = 4.0 * Wear.r * (1.0 - Wear.r) * (1.0 - Under) * (0.12 + 1.05 * (M3 - 0.48));
float Dry = smoothstep(0.25, 0.75, saturate(More.g - 0.25 * Hollow + (M18 - 0.48) * Turn + (M3 - 0.48) * 1.5 + (Blot - 0.48) * 2.2 * Lies + Matted - 0.45 * Under));
float Needles = Wear.b * smoothstep(0.2, 0.5, More.b);
float Leaves = Wear.b * smoothstep(0.2, 0.6, 1.0 - More.b);
// From this weight up a layer hides what is under it whatever the two heights are, and so do the far woods.
float Whole = 0.989;
// The far woods' canopy, painted between their trees. Near by the floor under them shows instead: seen from 200 m the opaque green
// ran out past the last trunks (drop's world, round 3, 2026-12-27).
float Canopy = smoothstep(0.65, 0.95, Data.y) * smoothstep(14000.0, 26000.0, Range);
[branch] if (Canopy < 0.999 && max(More.r, max(Needles, Leaves)) < Whole)
{
	float4 DryC = 0; float4 GreenC = 0; float DryT = 0; float GreenT = 0;
	// Two thirds of the size they were drawn at: their blades were thicker than those of the grass standing on them (2026-12-24).
	[branch] if (Dry > 0.02) { DryT = L.ReadColour(Colours, ColoursSampler, 0.0, 132.0, DryC); }
	[branch] if (Dry < 0.98) { GreenT = L.ReadColour(Colours, ColoursSampler, 1.0, 132.0, GreenC); }
	// The turf darker than the bare earth, as standing blades shade one another: as scanned the two were equally bright, and no
	// path or worn patch showed past ten metres (2026-12-24). The dry one paler in its yellow than it was scanned: a grazed
	// meadow, not a ripe field.
	L.C = lerp(GreenC * float4(0.88, 0.9, 0.88, 1.0), DryC * float4(0.74, 0.82, 0.84, 1.0), Dry);
	L.C.rgb *= 1.0 - 0.16 * Hollow;
	L.R = L.ReadRelief(Relief, ReliefSampler, Dry < 0.98 ? 1.0 : 0.0, 132.0, Dry < 0.98 ? GreenT : DryT);
	// Dry patches bleached by the sun.
	L.C.rgb *= 1.0 + 0.06 * smoothstep(0.75, 1.0, Dry) * smoothstep(0.4, 0.6, M3);
	// About as bright on the whole as before: 0.34 is the turf's mean height.
	L.C.rgb *= 1.0 + Lies * (0.18 * smoothstep(0.5, 0.6, Blot) - 0.32 * (1.0 - smoothstep(0.36, 0.46, Blot)) + 0.5 * (L.C.a - 0.34));
	// Straw a few weeks old and rained on, a seventh darker and less red than it was scanned fresh: the cut fields were the brightest
	// thing on the land (2026-12-27).
	L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Wear.g, 6.0, 200.0, float3(0.74, 0.83, 0.8));
	// The climb looks along the stubble past the textures from a few metres up, and its 2 m tile lay there in rows (opening's review,
	// 2026-12-28): from 12 m on it gives way to its own mean, and light and dark go by 18 m and by the combine's swaths.
	[branch] if (Past * Wear.g > 0.0)
	{
		float Cut = Past * smoothstep(0.35, 0.55, Wear.g);
		L.C.rgb = lerp(L.C.rgb, float3(0.2, 0.15, 0.058), 0.65 * Cut * saturate((Range - 1200.0) / 2500.0));
		L.C.rgb *= 1.0 + Cut * (0.5 * (0.35 * Fine + 0.65 * M18 - 0.48) + 0.08 * Swath);
	}
)") // In two pieces: the compiler takes no literal over 16 KB, two bytes a letter.
			TEXT(R"(	// The cut fields' stubble: drilled rows a hand's breadth apart and nearly straight, pale over brown, wiped out in places and
	// under the loose stalks that lie across them, gone by 25 m or where a row is a pixel or two wide. No tufts stand on the
	// fields, the ground carries them alone; wider, bent and stronger, the rows read as ripples in sand (2026-12-25). Straw
	// strewn elsewhere never lies as thick, and shows none.
	float Drill = 0.5 + 0.5 * cos(6.2832 * (P.x / 19.0 + 2.0 * (M18 - 0.48) + 0.4 * (M3 - 0.48)));
	float Rows = smoothstep(0.76, 0.92, Wear.g) * smoothstep(0.3, 0.56, 0.5 * Fine + 0.5 * M3) * (1.0 - smoothstep(1000.0, 2500.0, Range)) * saturate(1.5 - length(float2(PX.x, PY.x)) / 6.3);
	L.C.rgb *= lerp(1.0, lerp(float3(0.9, 0.83, 0.75), float3(1.1, 1.1, 1.02), Drill), Rows * (1.0 - 0.7 * smoothstep(0.35, 0.75, L.C.a)));
	[branch] if (Wear.r > 0.01)
	{
		// Trodden earth dries a shade paler; under the trees and where the plough or the wet keeps it open it stays dark. Brown
		// soil, never sand, and its marks a third smaller than they were scanned, or they lay about like footprints (2026-12-25).
		// From the air the trodden earth is paler by a sixth, or no path shows there.
		float3 Earth = lerp(float3(0.82, 0.79, 0.78) * (1.0 + 0.16 * FromAbove * smoothstep(1500.0, 4000.0, Range)), float3(0.68, 0.65, 0.64), saturate(max(More.a * 1.6, Wear.b * 2.5)));
		// In the open its light and dark by metres is left out from 40 to 100 m on: over a ploughed field it read as cobbles (2026-12-27).
		Earth *= 0.88 + 0.2 * smoothstep(0.38, 0.6, lerp(0.5 * M18 + 0.5 * Fine, M18, saturate((Range - 4000.0) / 6000.0) * (1.0 - Under)));
		// Turf that is only worn thin shows earth among dead stalks, browner and less red than what feet and wheels have laid open: its
		// spots stood in the meadows tan and pink (2026-12-27).
		Earth *= lerp(float3(0.79, 0.94, 0.7), 1.0, max(smoothstep(0.5, 0.72, Wear.r), Under));
		// Where turf gives way to it the two run into each other over a metre or two, in crumbs and in tufts a stride wide: at the
		// wear map's own texel the edge was a line, from the air a drawn one (2026-12-24).
		float Open = lerp(0.5, Bare, 0.85) + 4.0 * Bare * (1.0 - Bare) * (1.9 * (M3 - 0.48) + 2.1 * (Fine - 0.48));
		L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Open, 2.0, 170.0, Earth * (1.0 + 0.06 * Swath));
	}
}
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, More.r, 3.0, 150.0, float3(0.93, 0.88, 0.81));
// The woods' floor: dark, damp soil wherever the litter leaves it bare, needles and leaves over it, and moss over both in
// patches a metre or three across.
L.C.rgb *= 1.0 - 0.45 * Wear.b;
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Leaves < Whole ? Needles : 0.0, 5.0, 160.0, 1.0);
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Leaves, 4.0, 160.0, 1.0);
[branch] if (Wear.b > 0.35)
{
	// Its edge broken by the litter's own height and at a hand's breadth, or it lies on the leaves like a cut-out.
	float Moss = 0.25 * (Macro.SampleGrad(MacroSampler, P / 97.0 + 0.33, PX / 97.0, PY / 97.0).r - 0.48) + 0.3 * (M3 - 0.48) + 0.08 * (0.5 - L.C.a)
		+ 0.6 * Macro.SampleGrad(MacroSampler, float2(P.x * 0.7 + P.y * 0.71, P.y * 0.7 - P.x * 0.71) / 1900.0 + 0.61,
			float2(PX.x * 0.7 + PX.y * 0.71, PX.y * 0.7 - PX.x * 0.71) / 1900.0, float2(PY.x * 0.7 + PY.y * 0.71, PY.y * 0.7 - PY.x * 0.71) / 1900.0).r
		+ 0.4 * Macro.SampleGrad(MacroSampler, P / 730.0 + 0.47, PX / 730.0, PY / 730.0).r;
	L.Over(Colours, ColoursSampler, Relief, ReliefSampler, 0.95 * smoothstep(0.35, 0.7, Wear.b) * smoothstep(0.49, 0.59, Moss), 7.0, 200.0, 1.0);
}
L.C.rgb *= 1.0 + 1.3 * (Fine - 0.48) * Wear.b;

float3 C = L.C.rgb * (0.74 + 0.52 * M64) * (0.92 + 0.16 * M3) * Wear.a;
C *= lerp(1.0, L.R.w, 0.35 * L.Near);
// The haze lays its blue over what lies far off: brown earth or litter under it turned mauve from the air, and along the ground
// the turf, which has next to no blue itself, turned from yellow to grey-green (drop review and gate 1, 2026-12-25). Beforehand
// that much blue is taken out of them, and out of the turf the light the haze adds; from the air there is far less of it to answer.
// Out of the earth a tenth of the red as well, and from 25 m on: worn spots were pink on the way down (2026-12-27).
float Worn = saturate(max(Wear.r, Wear.b));
C *= lerp(1.0, float3(0.93, 0.9, 0.45), saturate((Range - 7000.0) / 16000.0) * (1.0 - Worn) * (1.0 - FromAbove));
C *= lerp(1.0, float3(0.9, 1.03, 0.7), saturate((Range - 2500.0) / 9000.0) * Worn);
// Water stands in the hollows of damp ground first.
float Damp = saturate(More.a * 1.7 - 0.7 * L.C.a);
C *= lerp(1.0, 0.6, Damp);
// It shines only where the earth lies open: under standing grass the sheen lay over the blades as a grey film against the sun.
Damp *= smoothstep(0.25, 0.6, Bare);
// The far woods' shade, for they cast none: it takes light from the ground and leaves it its own colour, and its edge runs in lobes
// as crowns throw it. Laid over the turf as a blue-green of its own it lay beside every wood like a pool (drop's world, round 3).
// Half as much on the litter, which is dark by itself. The planted woods, up to 284 m from the middle, do cast a shade, and it is
// seen to some 300 m from the eye: only past that is theirs painted, or the two together were a dark hole beside the player. In the
// map's own photograph, from 3 km up, the trees throw theirs again (ironveil.MapSun).
float Throws = 1.0 - smoothstep(28400.0, 30400.0, length(P - Origin - 0.5 * Size));
float Shaded = smoothstep(0.2, 0.42, Data.y * (1.0 + 1.6 * (Fine - 0.48))) * lerp(1.0, smoothstep(22000.0, 36000.0, Range) * saturate(3.0 - Range / 100000.0), Throws);
C *= 1.0 - 0.45 * (1.0 - 0.5 * Wear.b) * Shaded;
[branch] if (Canopy > 0.0)
{
	float Autumn = Macro.SampleGrad(MacroSampler, P / 9000.0 + 0.83, PX / 9000.0, PY / 9000.0).r;
	// Crowns 4 to 7 m wide over the gaps between them, from two reads turned against each other, or their 13 m repeat shows. As one
	// even dark the far woods lay on the land, and on the map, like ponds, for from above their cards are only lines (2026-12-28).
	float Crowns = smoothstep(0.3, 0.7, 0.35 * Fine + 0.65 * Macro.SampleGrad(MacroSampler, float2(P.x * 0.7 + P.y * 0.71, P.y * 0.7 - P.x * 0.71) / 1700.0 + 0.61,
		float2(PX.x * 0.7 + PX.y * 0.71, PX.y * 0.7 - PX.x * 0.71) / 1700.0, float2(PY.x * 0.7 + PY.y * 0.71, PY.y * 0.7 - PY.x * 0.71) / 1700.0).r);
	C = lerp(C, lerp(CanopyTint, CanopyAutumn, saturate((Autumn - 0.58) * 6.0) * 0.6) * lerp(0.5, 1.0, Crowns), Canopy);
}

float2 N = (L.R.xy * 2.0 - 1.0) * L.Near * (1.0 - 0.6 * Damp);
OutNormal = normalize(float3(VNormal.xy + N * VNormal.z, max(VNormal.z, 0.05)));
OutRough = lerp(lerp(0.92, L.R.z, L.Near), 0.5, Damp);
return C;
)");
	}

	FPin TexturePin(FIronveilMaterialGraph& Graph, UTexture* Texture, FName Parameter)
	{
		return Graph.TextureObject(Texture, Parameter);
	}

	UMaterial* RoadMaterial()
	{
		const FTextures& Shared = Textures();
		UMaterial* const Material = Shared.IsComplete() ? IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_SL_Road")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->bTangentSpaceNormal = false;
		FIronveilMaterialGraph Graph(*Material);
		const FPin Vertex = Graph.VertexColor();
		const FString Code = FString(TilerCode) + TEXT(R"(
float2 P = World.xy;
float Range = length(Eye);
float Near = saturate((5000.0 - Range) / 2000.0);
float M64 = Macro.Sample(MacroSampler, P / 6400.0 + 0.37).r;
float M4 = Macro.Sample(MacroSampler, P / 420.0 + 0.71).r;
float Region = Macro.Sample(MacroSampler, P / 2600.0 + 0.11).r * 14.0;
FTiler L;
L.Start(P, ddx(Eye.xy), ddy(Eye.xy), Region, Near);
// Two places on the tile only where the one gives way to the other; here as below a read whose value may go unused stands behind a branch.
float2 AUV = P / 230.0; float2 GX = L.DX / 230.0; float2 GY = L.DY / 230.0;
float T = smoothstep(0.3, 0.7, L.Pick);
float3 C = 0; float2 N = 0;
[branch] if (T < 1.0) { C = Asphalt.SampleGrad(AsphaltSampler, AUV + L.ShiftA, GX, GY).rgb; }
[branch] if (T > 0.0) { C = lerp(C, Asphalt.SampleGrad(AsphaltSampler, AUV + L.ShiftB, GX, GY).rgb, T); }
[branch] if (Near > 0.0)
{
	[branch] if (T < 1.0) { N = AsphaltRelief.SampleGrad(AsphaltReliefSampler, AUV + L.ShiftA, GX, GY).rg; }
	[branch] if (T > 0.0) { N = lerp(N, AsphaltRelief.SampleGrad(AsphaltReliefSampler, AUV + L.ShiftB, GX, GY).rg, T); }
	N = N * 2.0 - 1.0;
}

// Where on the road this is: metres from its middle and along it, in from its edge, and from the mouth it meets.
bool bMain = MainKerb.x > 0.5;
float Kerb = MainKerb.y;
float U = Lane.x; float V = Lane.y;
float Edge = -Verge.x;
float Half = bMain ? 3.25 : 2.75;
// Where a track takes over, the tarmac breaks up over its last 3 to 4 m, in tongues with gravel between them.
[branch] if (MainKerb.z > 0.003)
{
	Edge = min(Edge, 5.0 * (1.0 - MainKerb.z) - 0.25 - 3.9 * smoothstep(0.38, 0.6, Macro.SampleGrad(MacroSampler, P / 1500.0 + 0.27, L.DX / 1500.0, L.DY / 1500.0).r));
}
else { Edge = min(Edge, 9.0); }

// Cracks, stains and tyre polish, read at two places along the road so their 13 m repeat never shows.
float2 WUV = float2(U / (2.0 * Half) + 0.5, V / 13.0);
float2 WUV2 = float2(1.0 - WUV.x, V / 11.7 + 0.37);
float Other = smoothstep(0.44, 0.52, Macro.Sample(MacroSampler, float2(V / 61.0, bMain ? 0.31 : 0.67)).r);
float2 WX = ddx(WUV); float2 WY = ddy(WUV); float2 Turned = float2(-1.0, 13.0 / 11.7);
float4 W = 0;
[branch] if (Other < 1.0) { W = Wear.SampleGrad(WearSampler, WUV, WX, WY); }
[branch] if (Other > 0.0) { W = lerp(W, Wear.SampleGrad(WearSampler, WUV2, WX * Turned, WY * Turned), Other); }
float Soft = fwidth(U) * 0.75 + 0.004;
float SoftV = fwidth(V) * 0.75 + 0.004;
// The stains along the gutters in some lengths only: every few metres on both sides they read as a pattern.
W.b *= 0.25 + 0.75 * smoothstep(0.48, 0.58, Macro.Sample(MacroSampler, float2(V / 83.0, U > 0.0 ? 0.23 : 0.59)).r);

// Repairs, each in one place only and most of the road without: a long trench down a lane, one cut across, an odd patch. Newer
// tarmac, darker or bleached, in a sealed joint with ragged edges.
float Repaired = 0.0;
float Joint = 0.0;
float Grain = 0.0;
{
	float Row = bMain ? 3.0 : 41.0;
	float4 Lie; float3 Roll; float I;
	I = floor(V / 58.0);
	Roll = frac(sin(float3(I * 12.7 + Row, I * 31.1 + Row, I * 7.3 + Row)) * 437.585);
	Lie = float4((Roll.y < 0.5 ? -1.0 : 1.0) * (0.9 + 1.1 * Roll.z), (I + 0.3 + 0.4 * Roll.z) * 58.0, 0.28 + 0.12 * Roll.y, 4.5 + 8.0 * Roll.z);
	float D1 = Roll.x < 0.62 ? max(abs(U - Lie.x) - Lie.z, abs(V - Lie.y) - Lie.w) : 9.0;
	I = floor(V / 47.0);
	Roll = frac(sin(float3(I * 17.9 + Row, I * 5.7 + Row, I * 23.3 + Row)) * 437.585);
	Lie = float4((Roll.y - 0.5) * 3.0, (I + 0.2 + 0.6 * Roll.y) * 47.0, Roll.z < 0.45 ? 9.0 : 1.1 + 0.8 * Roll.z, 0.3 + 0.15 * Roll.z);
	float D2 = Roll.x < 0.5 ? max(abs(U - Lie.x) - Lie.z, abs(V - Lie.y) - Lie.w) : 9.0;
	I = floor(V / 31.0);
	Roll = frac(sin(float3(I * 9.1 + Row, I * 27.7 + Row, I * 14.9 + Row)) * 437.585);
	Lie = float4((Roll.y - 0.5) * 4.6, (I + 0.15 + 0.7 * Roll.z) * 31.0, 0.35 + 0.55 * Roll.z, 0.4 + 1.1 * Roll.y);
	float D3 = Roll.x < 0.42 ? max(abs(U - Lie.x) - Lie.z, abs(V - Lie.y) - Lie.w) : 9.0;
	float Own = Roll.y > 0.6 ? 0.13 : -0.26;
	float Aa = max(Soft, 0.012);
	// The grain of the ragged edges, felt only close to one: a repair's here, or the road's own where it frays.
	[branch] if (min(abs(D1), min(abs(D2), abs(D3))) < 0.16 + 2.0 * Aa || (Edge < 1.1 && Kerb < 0.95))
	{
		Grain = Macro.SampleGrad(MacroSampler, P / 61.0 + 0.41, L.DX / 61.0, L.DY / 61.0).r - 0.48;
	}
	float Rag = Grain * 0.14 + (M4 - 0.48) * 0.1;
	float3 In = saturate(0.5 - (float3(D1, D2, D3) + Rag) / (2.0 * Aa));
	Repaired = lerp(Own * In.z, In.x > In.y ? -0.2 : -0.16, max(In.x, In.y));
	float Near3 = min(min(abs(D1 + Rag), abs(D2 + Rag)), abs(D3 + Rag));
	Joint = saturate(1.0 - Near3 / (0.016 + Soft)) * (0.016 / (0.016 + Soft)) * smoothstep(0.36, 0.5, M4 + 0.1);
}
W.g = max(W.g * (Repaired < -0.05 ? 0.35 : 1.0), Joint);
C *= 1.0 + (W.r - 0.5) * 1.15 + Repaired;
C *= 1.0 - 0.6 * W.g;
C *= 1.0 - 0.34 * W.b;
C *= 0.88 + 0.24 * M64;

// Dust blown to the sides, more where no kerb holds it.
float Dust = saturate(1.0 - (Edge + (M4 - 0.48) * 0.9) / 0.8);
C = lerp(C, float3(0.2, 0.172, 0.118) * (0.7 + 0.6 * M4), Dust * lerp(0.42, 0.25, Kerb));
C *= lerp(1.0, 0.74, Kerb * saturate(1.0 - Edge / 0.3));

)") // In two pieces: the compiler takes no literal over 16 KB.
			+ TEXT(R"(
// Paint: edge lines and a broken centre line on the country road with a crossing at the shop's corner; on the side road a stop
// line at its mouth, the lanes parted and an arrow both ways before it.
float Line = 0.0;
if (bMain)
{
	float EdgeLine = saturate(0.5 - (abs(abs(U) - 2.93) - 0.05) / (2.0 * Soft));
	Line = (U > 0.0 && abs(Verge.y) < 5.2) ? 0.0 : EdgeLine;
	float Dash = saturate((0.17 - abs(frac(V / 9.0) - 0.5)) * 60.0);
	Line = max(Line, Dash * saturate(0.5 - (abs(U) - 0.05) / (2.0 * Soft)) * step(2.4, abs(Verge.y - 13.2)));
	// Bars half a metre wide, the wheels' two tracks in each lane worn nearly through.
	float Across = saturate(0.5 - (abs(Verge.y - 13.2) - 1.35) / (2.0 * SoftV)) * step(0.28, Edge);
	Line = max(Line, Across * saturate(0.5 - (abs(frac(U / 1.02 + 0.5) - 0.5) * 1.02 - 0.26) / (2.0 * Soft)));
}
else
{
	float Stop = saturate(0.5 - (abs(Verge.y - 0.75) - 0.17) / (2.0 * SoftV)) * step(U, -0.12);
	float Parted = saturate(0.5 - (abs(U) - 0.05) / (2.0 * Soft)) * step(0.6, Verge.y) * (Verge.y < 7.0 ? 1.0 : step(abs(frac(V / 4.0) - 0.5), 0.2) * step(Verge.y, 24.0));
	float2 Q = float2(abs(U + 1.4), Verge.y - 4.6);
	float Stem = max(Q.x - 0.075, abs(Q.y - 1.45) - 1.45);
	float Bar = max(Q.x - 0.5, abs(Q.y) - 0.08);
	float Head = max(0.5 - Q.x, abs(Q.y) - 0.3 * saturate((1.02 - Q.x) / 0.52));
	float Arrow = saturate(0.5 - min(min(Stem, Bar), Head) / (Soft + SoftV));
	Line = max(max(Stop, Parted), Arrow) * step(-0.1, Edge);
}
float Wheels = exp(-pow((abs(abs(U) - 0.5 * Half) - 0.78) / 0.3, 2.0));
float Paint = Line * smoothstep(0.3, 0.62, W.a + (M4 - 0.48) * 0.5 - 0.16 * Wheels) * (1.0 - 0.7 * W.g) * (Repaired < -0.05 ? 0.45 : 1.0);
C = lerp(C, float3(0.52, 0.5, 0.43), Paint * 0.82);

// Iron: a gully grate against the kerb every 27 m of the hamlet's gutters, a round cover in the lane every 38 m.
float Metal = 0.0;
[branch] if (Kerb > 0.5 && Near > 0.0)
{
	float Off = V - (floor(V / 27.0) + 0.5) * 27.0;
	float Grate = saturate(0.5 - max(abs(Edge - 0.27) - 0.17, abs(Off) - 0.24) / (2.0 * Soft));
	float Slot = saturate(0.5 - max(abs(Edge - 0.27) - 0.135, abs(frac(Off / 0.068) - 0.5) * 0.068 - 0.015) / (2.0 * SoftV)) * step(abs(Off), 0.205);
	C = lerp(C, lerp(float3(0.075, 0.066, 0.056), float3(0.008, 0.008, 0.008), Slot), Grate);
	Metal = Grate;
}
[branch] if (Near > 0.0 && abs(Verge.y) < 58.0)
{
	float J = floor((Verge.y - 8.0) / 38.0 + 0.5);
	float2 M = float2(U - (frac(J * 0.37 + 0.2) < 0.5 ? 1.15 : -0.7), Verge.y - 8.0 - J * 38.0);
	float R = length(M);
	float Lid = saturate(0.5 - (R - 0.31) / (2.0 * Soft));
	float Ring = saturate(0.5 - (abs(R - 0.36) - 0.045) / (2.0 * Soft));
	float2 K = abs(frac(M / 0.09) - 0.5);
	float Cast = saturate((K.x + K.y - 0.42) * 5.0) * saturate((0.27 - R) * 40.0);
	float Gap = saturate(1.0 - abs(R - 0.305) / (0.008 + Soft));
	C = lerp(C, float3(0.13, 0.125, 0.112), Ring * 0.6);
	C = lerp(C, float3(0.085, 0.072, 0.058) * (0.7 + 0.6 * Cast), Lid);
	C *= 1.0 - 0.75 * Gap;
	Metal = max(Metal, Lid);
}
N *= 1.0 - 0.8 * Metal;

// Without a kerb the tarmac's edge breaks up into the gravel beside it, and in places a length of it has gone, half a metre deep.
[branch] if (Edge < 1.1 && Kerb < 0.95)
{
	float4 GC;
	float GT = L.ReadColour(Colours, ColoursSampler, 3.0, 100.0, GC);
	float4 GR = L.ReadRelief(Relief, ReliefSampler, 3.0, 100.0, GT);
	// Where a track takes over, as brown with trodden earth as the ground it runs into: clean, its square end showed.
	GC.rgb *= lerp(1.0, float3(0.7, 0.61, 0.49), smoothstep(0.0, 0.25, MainKerb.z));
	float Gone = 0.62 * smoothstep(0.56, 0.68, Macro.SampleGrad(MacroSampler, float2(V / 57.0, U > 0.0 ? 0.13 : 0.77), float2(WX.y * 13.0 / 57.0, 0.0), float2(WY.y * 13.0 / 57.0, 0.0)).r);
	float Fray = saturate(1.0 - (Edge - Gone + (M4 - 0.48) * 0.8 + Grain * 0.3) / 0.32) * (1.0 - Kerb);
	float A = saturate((Fray * 2.0 - 1.0 + (GC.a - 0.5) * 0.9) * 2.0 + 0.5) * saturate(Fray * 6.0);
	C = lerp(C, GC.rgb, A);
	N = lerp(N, GR.xy * 2.0 - 1.0, A);
}
// Of far off only its pale stone was left between grass that darkens as its blades run together: 30 to 45 levels over the land
// beside it, it glowed. From 60 to 180 m it comes down to some 15.
C *= lerp(1.0, 0.7, smoothstep(6000.0, 18000.0, Range));
// The far woods' shade, as the ground beside the road has it (TerrainLayers); it shone through them in white pieces. The map's
// middle, round which the planted woods throw their own, is the world's.
float Throws = 1.0 - smoothstep(28400.0, 30400.0, length(P));
C *= 1.0 - 0.45 * smoothstep(0.2, 0.42, Shade) * lerp(1.0, smoothstep(22000.0, 36000.0, Range) * saturate(3.0 - Range / 100000.0), Throws);
N *= Near * 0.75;
OutNormal = normalize(float3(VNormal.xy + N * VNormal.z, max(VNormal.z, 0.05)));
OutRough = lerp(0.9 - 0.2 * W.b - 0.12 * Paint, 0.55, Metal);
return C;
)");
		const FPin Main = { Vertex.Expression, 1 };
		const FPin Shade = { Vertex.Expression, 2 };
		const FPin Kerb = { Vertex.Expression, 4 };
		const FPin Crumbling = { Vertex.Expression, 3 };
		const FPin Out = Graph.Custom(*Code, {
			{ TEXT("World"), Graph.WorldPosition() }, { TEXT("Eye"), Graph.CameraRelativePosition() }, { TEXT("VNormal"), Graph.VertexNormal() },
			{ TEXT("Lane"), Graph.TexCoord(0) }, { TEXT("Verge"), Graph.TexCoord(1) }, { TEXT("MainKerb"), Graph.Append(Graph.Append(Main, Kerb), Crumbling) }, { TEXT("Shade"), Shade },
			{ TEXT("Asphalt"), TexturePin(Graph, Shared.Asphalt) }, { TEXT("AsphaltRelief"), TexturePin(Graph, Shared.AsphaltRelief) }, { TEXT("Wear"), TexturePin(Graph, Shared.RoadWear) },
			{ TEXT("Colours"), TexturePin(Graph, Shared.Colours) }, { TEXT("Relief"), TexturePin(Graph, Shared.Relief) }, { TEXT("Macro"), TexturePin(Graph, Shared.Macro) } },
			3, { { TEXT("OutNormal"), 3 }, { TEXT("OutRough"), 1 } });
		Graph.Output(Out, MP_BaseColor);
		Graph.Output({ Out.Expression, 1 }, MP_Normal);
		Graph.Output({ Out.Expression, 2 }, MP_Roughness);
		Graph.Output(Graph.Scalar(0.25f), MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterial* KerbMaterial()
	{
		const FTextures& Shared = Textures();
		UMaterial* const Material = Shared.IsComplete() ? IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_SL_Kerb")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin Vertex = Graph.VertexColor();
		// Cast stones, each its own shade, streaked with the road's dirt from the foot up.
		const FPin Colour = Graph.Custom(TEXT(R"(
float3 C = Concrete.Sample(ConcreteSampler, UV / 1.1).rgb * (0.78 + 0.4 * Tone);
float M = Macro.Sample(MacroSampler, UV / 2.3 + 0.17).r;
float D = saturate(Dirt * 1.3 + (M - 0.48) * 1.6);
return lerp(C, float3(0.105, 0.09, 0.062), D * 0.72);
)"), { { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Tone"), FPin{ Vertex.Expression, 1 } }, { TEXT("Dirt"), FPin{ Vertex.Expression, 4 } },
			{ TEXT("Concrete"), TexturePin(Graph, Shared.KerbConcrete) }, { TEXT("Macro"), TexturePin(Graph, Shared.Macro) } }, 3);
		Graph.Output(Colour, MP_BaseColor);
		Graph.Output(Graph.Scalar(0.9f), MP_Roughness);
		Graph.Output(Graph.Scalar(0.25f), MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	namespace
	{
		const FName FadeStartName(TEXT("FadeStart"));
		const FName FadeEndName(TEXT("FadeEnd"));
		const FName VanishFromName(TEXT("VanishFrom"));
		const FName FromCameraName(TEXT("FromCamera"));
		const FName BareKillName(TEXT("BareKill"));
		const FName BlendName(TEXT("Blend"));
		const FName ThinAtName(TEXT("ThinAt"));
		const FName RootTintName(TEXT("RootTint"));
		const FName TintName(TEXT("Tint"));

		/**
		 * How far from the camera (cm, at scale 1) the cards of the near level alone have shrunk into their clumps, and how
		 * far the far level takes over: a little later, so the change of level never shows.
		 */
		constexpr float ShortThinAt = 600.f;
		constexpr float RoughThinAt = 1100.f;
		constexpr float TallThinAt = 1500.f;
		constexpr float LevelAfter = 1.12f;

		/** The screen size at which a mesh at scale 1 is Cm away, in a 90 degree view of 16:9 (wider screens switch later). */
		float ScreenSizeAt(const FIronveilMeshBuilder& Mesh, float Cm)
		{
			return 16.f / 9.f * Mesh.GetBounds().GetExtent().Size() / Cm;
		}

		/**
		 * M_SL_Grass: every card plant of the ground cover, cut from the shared sheet. A mesh is a patch of several clumps,
		 * and each clump keeps its own root (the second UV channel) and random number (vertex red), so the clumps of a patch
		 * shrink into the ground one by one between about half the drawing distance and the end of it: the lawn thins out
		 * into the ground's own texture, with no edge to it. Round the player the runtime cover gives the distances and the
		 * focus; a clump set down in the map fades by the camera's distance instead (FromCamera), before it is culled. Where
		 * the ground textures say bare earth, gravel or litter a clump of the runtime cover is dropped (BareKill), so wheel
		 * ruts and paths stay clean at 15 cm rather than at the cover map's 78. The tint follows the turf under it.
		 */
		UMaterial* GrassMaterial()
		{
			static TMap<FString, UMaterial*> Made;
			if (UMaterial** const Found = Made.Find(IronveilMapArt::ArtRoot))
			{
				return *Found;
			}
			const FTextures& Shared = Textures();
			UMaterial* const Material = Shared.IsComplete() ? IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_SL_Grass")) : nullptr;
			if (!Material)
			{
				return nullptr;
			}
			IronveilMapMaterials::UseOnInstances(Material);
			Material->BlendMode = BLEND_Masked;
			Material->TwoSided = true;
			Material->OpacityMaskClipValue = GrassClip;
			Material->NumCustomizedUVs = 2;
			Material->bTangentSpaceNormal = false;
			FIronveilMaterialGraph Graph(*Material);
			const FPin Vertex = Graph.VertexColor();
			const FPin World = Graph.WorldPosition();
			const FPin Root = Graph.Add(Graph.ObjectPosition(), Graph.LocalToWorldVector(Graph.Append(Graph.TexCoord(1), Graph.Scalar(0.f))));
			const FPin Origin = Graph.Append(Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginX, 0.f), Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginY, 0.f));
			// x whether the clump grows here, y how dry its turf is, z the light on it, w its own random number.
			// The ground's shade at 64 m (x) and its mottling at 18 m (y), as the terrain's own code has them.
			const TCHAR* const FromPainting = TEXT(R"(
float2 Q = (Root.xy - Origin) / Size;
[branch] if (min(min(Q.x, 1.0 - Q.x), min(Q.y, 1.0 - Q.y)) > 0.0) { return Painted.SampleLevel(PaintedSampler, Q, 0).rg; }
)");
			const FString SlowCode = FString(IronveilMapGround::bPaintedNoise ? FromPainting : TEXT("")) + TEXT(R"(
return float2(Macro.SampleLevel(MacroSampler, Root.xy / 6400.0, 0).r, 0.5 * (Macro.SampleLevel(MacroSampler, Root.xy / 1800.0 + 0.53, 0).r
	+ Macro.SampleLevel(MacroSampler, float2(Root.x * 0.8 - Root.y * 0.6, Root.x * 0.6 + Root.y * 0.8) / 4700.0 + 0.21, 0).r));
)");
			const FPin Slow = Graph.Custom(*SlowCode, { { TEXT("Root"), Root }, { TEXT("Origin"), Origin }, { TEXT("Size"), Graph.ScalarParameter(IronveilMapArt::TerrainDetailSize, 1.f) },
				{ TEXT("Macro"), TexturePin(Graph, Shared.Macro) },
				{ TEXT("Painted"), IronveilMapGround::bPaintedNoise ? TexturePin(Graph, Shared.NoMix, IronveilMapGround::TerrainGroundNoise) : TexturePin(Graph, Shared.Macro) } }, 2);
			const FPin WideOrigin = Graph.Append(Graph.ScalarParameter(IronveilMapGround::TerrainWideOriginX, 0.f), Graph.ScalarParameter(IronveilMapGround::TerrainWideOriginY, 0.f));
			// The ground's finer pair of textures, and past their square the coarser one, as the terrain has them.
			const FPin Place = Graph.Custom(TEXT(R"(
float2 Q = (Root.xy - Origin) / Size;
float4 Wear;
float4 More;
[branch] if (min(min(Q.x, 1.0 - Q.x), min(Q.y, 1.0 - Q.y)) > 0.0)
{
	Wear = Detail.SampleLevel(DetailSampler, Q, 0);
	More = Mix.SampleLevel(MixSampler, Q, 0);
}
else
{
	Q = (Root.xy - WideOrigin) / WideSize;
	Wear = WideDetail.SampleLevel(WideDetailSampler, Q, 0);
	More = WideMix.SampleLevel(WideMixSampler, Q, 0);
}
float M18 = Slow.y;
float M3 = Macro.SampleLevel(MacroSampler, Root.xy / 310.0 + 0.19, 0).r;
float Rand = frac(Own + Instance * 7.31);
float Bare = max(max(smoothstep(0.45, 0.72, Wear.r), 0.92 * smoothstep(0.3, 0.6, Wear.g)), max(smoothstep(0.25, 0.5, More.r), 0.85 * Wear.b));
float Grows = 1.0 - BareKill * step(frac(Rand * 3.7 + 0.13), Bare);
// As the turf under it, but every clump a little its own way: green ones stand among the straw.
float Hollow = 1.0 - smoothstep(0.38, 0.56, 0.6 * Slow.x + 0.4 * M18);
float Dry = smoothstep(0.25, 0.75, saturate(More.g - 0.25 * Hollow + (M18 - 0.48) * 2.4 + (M3 - 0.48) * 1.5 - 0.45 * smoothstep(0.02, 0.12, Wear.b) + (frac(Rand * 9.7) - 0.5) * 0.5));
return float4(Grows, Dry, Wear.a * (0.74 + 0.52 * Slow.x) * (1.0 - 0.16 * Hollow), Rand);
)"), { { TEXT("Root"), Root }, { TEXT("Slow"), Slow }, { TEXT("Origin"), Origin }, { TEXT("Size"), Graph.ScalarParameter(IronveilMapArt::TerrainDetailSize, 1.f) },
				{ TEXT("Own"), FPin{ Vertex.Expression, 1 } }, { TEXT("Instance"), Graph.PerInstanceRandom() }, { TEXT("BareKill"), Graph.ScalarParameter(BareKillName, 0.f) },
				{ TEXT("Detail"), TexturePin(Graph, Shared.NoDetail, IronveilMapArt::TerrainGroundDetail) }, { TEXT("Mix"), TexturePin(Graph, Shared.NoMix, IronveilMapGround::TerrainGroundMix) },
				{ TEXT("WideOrigin"), WideOrigin }, { TEXT("WideSize"), Graph.ScalarParameter(IronveilMapGround::TerrainWideSize, 1.f) },
				{ TEXT("WideDetail"), TexturePin(Graph, Shared.NoDetail, IronveilMapGround::TerrainGroundWide) }, { TEXT("WideMix"), TexturePin(Graph, Shared.NoMix, IronveilMapGround::TerrainGroundWideMix) },
				{ TEXT("Macro"), TexturePin(Graph, Shared.Macro) } }, 4);

			const FPin Focus = Graph.Lerp(Graph.Mask(Graph.ColorParameter(TEXT("Focus"), FLinearColor::Black), true, true, true), Graph.CameraPosition(), Graph.ScalarParameter(FromCameraName, 1.f));
			const FPin Reach = Graph.Distance(Focus, Root);
			const FPin Since = Graph.CustomData(TEXT("GrowingSince"), 0);
			const FPin Size = Graph.Custom(TEXT(R"(
float End = FadeEnd * lerp(VanishFrom, 1.0, Place.w);
float S = saturate((End - Reach) / (0.25 * End));
S = S * S * (3.0 - 2.0 * S) * Place.x;
// The near level's own cards go before the far level, which has none, takes over (by the camera and the clump's scale, as the level is chosen).
S *= OnlyNear > 0.5 ? saturate((ThinAt - FromEye / max(length(Upright), 0.01)) / (0.4 * ThinAt)) : 1.0;
// Pressed down round the eye: a camera low among standing grain saw nothing but the stalk before it (2026-12-24).
S *= lerp(0.3, 1.0, smoothstep(70.0, 200.0, FromEye));
// A camera this low lies among the stalks, with a crawling player a step before it: those between the two lie flat.
float2 Way = normalize(ResolvedView.ViewForward.xy + 0.00001);
float Along = dot(Off.xy, Way);
float Aside = abs(dot(Off.xy, float2(-Way.y, Way.x)));
float Between = smoothstep(-60.0, 0.0, Along) * (1.0 - smoothstep(330.0, 430.0, Along)) * (1.0 - smoothstep(80.0, 150.0, Aside));
S *= lerp(1.0, 0.22, Between * (1.0 - smoothstep(130.0, 175.0, -Off.z)));
// A tile loaded in sight grows in over half a second (custom data 0; never set, it is grown).
return Since > 0.5 ? S * saturate((Time - Since + 1.0) * 2.0) : S;
)"), { { TEXT("FadeEnd"), Graph.ScalarParameter(FadeEndName, 4800.f) }, { TEXT("VanishFrom"), Graph.ScalarParameter(VanishFromName, 0.6f) }, { TEXT("Place"), Place }, { TEXT("Reach"), Reach },
				{ TEXT("Since"), Since }, { TEXT("Time"), Graph.Time() }, { TEXT("OnlyNear"), FPin{ Vertex.Expression, 2 } }, { TEXT("ThinAt"), Graph.ScalarParameter(ThinAtName, 1.0e6f) },
				{ TEXT("FromEye"), Graph.Distance(Graph.CameraPosition(), Root) }, { TEXT("Off"), Graph.Sub(Root, Graph.CameraPosition()) }, { TEXT("Upright"), Graph.LocalToWorldVector(Graph.Color(FLinearColor(0.f, 0.f, 1.f))) } }, 1);
			const FPin Sway = Graph.Wind(FPin{ Vertex.Expression, 4 }, 9.f, 1.9f, 3.f);
			Graph.Output(Graph.Add(Graph.Mul(Sway, Size), Graph.Mul(Graph.Sub(Root, World), Graph.OneMinus(Size))), MP_WorldPositionOffset);
			Graph.Output(Graph.Custom(TEXT("return float2(Place.y, Place.z * (0.8 + 0.4 * frac(Place.w * 5.3)));"), { { TEXT("Place"), Place } }, 2), MP_CustomizedUVs1);

			const FPin Sheet = Graph.Texture(Shared.Grass, Graph.TexCoord(0));
			// Near by read a size sharper than the screen asks: at its own size a blade two texels wide ran into the next one
			// from two metres on, and a tuft was a soft dab (plant review, 2026-12-24). Eased off by 18 m, where it would sparkle.
			UMaterialExpressionTextureSample* const Sheeted = CastChecked<UMaterialExpressionTextureSample>(Sheet.Expression);
			Sheeted->MipValueMode = TMVM_MipBias;
			const FPin Sharper = Graph.Custom(TEXT("return lerp(-1.2, -0.25, saturate((length(Eye) - 500.0) / 1300.0));"), { { TEXT("Eye"), Graph.CameraRelativePosition() } }, 1);
			Sheeted->MipValue.Connect(Sharper.Output, Sharper.Expression);
			// Tint: the greener turf's blades a little cooler and darker, the dry turf's as they were scanned; the feet of the
			// blades in one another's shade.
			// Blend draws the whole clump toward the turf's own mean colour, so short grass rises out of the ground instead of
			// standing on it as dark spots; RootTint gives the feet the very colour of the ground they stand on, and the blades half of it.
			const FPin Colour = Graph.Custom(TEXT(R"(
float3 Blade = Sheet * Tint * lerp(float3(1.0, 1.2, 0.86), float3(1.42, 1.28, 1.06), Look.x) * lerp(0.62, 1.04, saturate(Up * 1.9));
float3 Turf = lerp(float3(0.099, 0.11, 0.028), float3(0.143, 0.123, 0.045), Look.x);
float3 Grown = Turf * (dot(Sheet, float3(0.21, 0.72, 0.07)) / 0.1) * lerp(0.75, 1.15, saturate(Up * 1.5));
Blade = lerp(Blade, Grown, 0.6 * RootTint);
// Within a few steps blades are seen one by one: whatever hue the turf lends them, each keeps its own light and dark.
float Each = lerp(pow(clamp(dot(Sheet, float3(0.21, 0.72, 0.07)) / 0.1, 0.35, 2.1), 1.25), 1.0, saturate((length(Eye) - 500.0) / 1400.0));
Blade = lerp(Blade, Turf * 0.92 * lerp(1.0, Each, 0.8), RootTint * 0.85 * saturate(1.0 - Up * 2.2));
float Far = Blend * lerp(0.42, 1.0, saturate((length(Eye) - 250.0) / 900.0));
return lerp(Blade, Turf * Each, Far * lerp(0.75, 0.3, saturate(Up * 1.4))) * lerp(Look.y, 0.5 + 0.5 * Look.y, Far);
)"), { { TEXT("Sheet"), Sheet }, { TEXT("Look"), Graph.TexCoord(1) }, { TEXT("Up"), FPin{ Vertex.Expression, 3 } }, { TEXT("Blend"), Graph.ScalarParameter(BlendName, 0.f) },
					{ TEXT("RootTint"), Graph.ScalarParameter(RootTintName, 0.f) }, { TEXT("Tint"), Graph.Mask(Graph.ColorParameter(TintName, FLinearColor::White), true, true, true) }, { TEXT("Eye"), Graph.CameraRelativePosition() } }, 3);
			Graph.Output(Colour, MP_BaseColor);
			Graph.Output({ Sheet.Expression, 4 }, MP_OpacityMask);
			// Lit as the ground it grows from, whichever way a card faces or leans: under a sun this low the cards turned away
			// from it went black (2026-12-23), where real blades let the light through.
			Graph.Output(Graph.Custom(TEXT("return normalize(VNormal * 0.2 + float3(0.0, 0.0, 1.0));"), { { TEXT("VNormal"), Graph.VertexNormal() } }, 3), MP_Normal);
			Graph.Output(Graph.Scalar(0.95f), MP_Roughness);
			Graph.Output(Graph.Scalar(0.05f), MP_Specular);
			return Made.Add(IronveilMapArt::ArtRoot, IronveilMapMaterials::Finish(Material, Graph));
		}

		/** Ground: the textures of the ground it grows on, by their names in the material; none for plants set down one by one. */
		UMaterialInstanceConstant* GrassInstance(const FString& Package, std::initializer_list<TPair<FName, float>> Scalars, std::initializer_list<TPair<FName, UTexture2D*>> Ground = {},
			const FLinearColor& Tint = FLinearColor::White)
		{
			// The match's level and the lobby's lay the same cover: the looks are made for the first and used by both.
			static TMap<FString, TWeakObjectPtr<UMaterialInstanceConstant>> Known;
			if (UMaterialInstanceConstant* const Before = Known.FindRef(Package).Get())
			{
				return Before;
			}
			UMaterial* const Parent = GrassMaterial();
			UPackage* const Outer = Parent ? IronveilEditorAssets::MakeFreshPackage(Package, FPackageName::GetAssetPackageExtension()) : nullptr;
			if (!Outer)
			{
				return nullptr;
			}
			UMaterialInstanceConstant* const Instance = NewObject<UMaterialInstanceConstant>(Outer, *FPackageName::GetShortName(Package), RF_Public | RF_Standalone);
			Instance->SetParentEditorOnly(Parent);
			for (const TPair<FName, float>& Scalar : Scalars)
			{
				Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Scalar.Key), Scalar.Value);
			}
			if (Tint != FLinearColor::White)
			{
				Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TintName), Tint);
			}
			for (const TPair<FName, UTexture2D*>& Painted : Ground)
			{
				if (Painted.Value)
				{
					Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Painted.Key), Painted.Value);
				}
			}
			Instance->PostEditChange();
			if (!IronveilEditorAssets::SaveAsset(Instance))
			{
				return nullptr;
			}
			Known.Add(Package, Instance);
			return Instance;
		}

		// -----------------------------------------------------------------------------------------------------------
		// Card plants. Each clump of a patch is two to five cards from one root.

		/** A cell of the grass sheet (Tools/BuildGroundTextures.py): its corners in the sheet and its size on the ground (cm). */
		struct FCell
		{
			FVector2f Min;
			FVector2f Max;
			float Width;
			float Height;
		};

		/** The sheet's rows. */
		enum class ERow : uint8
		{
			/** Short tufts: 0 to 2 dry, 3 to 5 turning, 6 and 7 green. */
			Short,
			/** 0 and 1 trodden flat, 2 and 3 dock leaves, 4 and 5 sprigs, 6 and 7 tufts with seed heads. */
			Low,
			/** 0 to 2 dry, 3 mixed, 4 greener, 5 to 7 with seed heads. */
			Tall,
			/** 0 to 2 wheat (2 laid over), 3 laid over, 4 and 5 dead stalks, 6 and 7 broken long grass. */
			Crop,
			/** Seen from above: 0 and 1 dock rosettes, 2 to 4 ears of wheat, 5 and 6 fallen leaves, 7 straw. */
			Flat,
			/** Tufts of cut stubble, a hand to a foot across. */
			Stubble,
			/** Thick upright growth, 30 cm across: 0 to 3 dry, 4 to 7 greener. */
			Fringe,
		};

		FCell SheetCell(ERow Row, int32 Column)
		{
			struct FRowSpec
			{
				float Top;
				float Width;
				float Height;
				float Metres;
			};
			static const FRowSpec Rows[] = { { 0.f, 256.f, 160.f, 0.26f }, { 160.f, 256.f, 160.f, 0.26f }, { 320.f, 256.f, 512.f, 0.5f }, { 832.f, 256.f, 512.f, 0.5f },
				{ 1344.f, 256.f, 256.f, 0.45f }, { 1600.f, 256.f, 160.f, 0.4f }, { 1760.f, 256.f, 144.f, 0.3f } };
			const FRowSpec& Spec = Rows[static_cast<int32>(Row)];
			constexpr float Sheet = 2048.f;
			constexpr float Inset = 1.5f;
			const FVector2f Low(Column * Spec.Width + Inset, Spec.Top + Inset);
			const FVector2f High((Column + 1) * Spec.Width - Inset, Spec.Top + Spec.Height - 0.5f);
			return { Low / Sheet, High / Sheet, Spec.Metres * 100.f, Spec.Metres * 100.f * Spec.Height / Spec.Width };
		}

		/** What the vertices of one clump share. */
		struct FTuft
		{
			FVector2f Root;
			/** 0 to 1, stored so the shader reads it back evenly (vertex colours are saved as sRGB). */
			float Random = 0.f;
			/** How far its tips move in the wind, 1 for long grass. */
			float Sway = 1.f;
			/** Whether it is drawn near by only: it shrinks away before the far level, which leaves it out, takes over. */
			bool bNear = false;
		};

		FLinearColor ClumpColour(const FTuft& Clump, float Up)
		{
			return FLinearColor(FMath::Pow(Clump.Random, 2.2f), Clump.bNear ? 1.f : 0.f, FMath::Pow(Up, 2.2f), Clump.Sway * Up * Up);
		}

		/** A card standing at Base facing Yaw, Scale times its cell's size, leaning Lean degrees from upright at its foot and Curve more by its tip. */
		void StandingCard(FIronveilMeshBuilder& Mesh, const FCell& Cell, const FTuft& Clump, const FVector3f& Base, float Yaw, float Scale, float Lean, float Curve, int32 Segments,
			float Stretch = 1.f)
		{
			const FVector3f Facing(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
			const FVector3f Across(-Facing.Y, Facing.X, 0.f);
			const FVector3f Normal = (FVector3f::UpVector * 0.85f + Facing * 0.35f).GetSafeNormal();
			const float Half = Cell.Width * Scale * Stretch * 0.5f;
			FVector3f Spine = Base;
			int32 Left = INDEX_NONE;
			int32 Right = INDEX_NONE;
			for (int32 Step = 0; Step <= Segments; ++Step)
			{
				const float T = static_cast<float>(Step) / Segments;
				const FLinearColor Colour = ClumpColour(Clump, T);
				const float V = FMath::Lerp(Cell.Max.Y, Cell.Min.Y, T);
				const int32 L = Mesh.AddVertex(Spine - Across * Half, Normal, Colour, FVector2f(Cell.Min.X, V));
				const int32 R = Mesh.AddVertex(Spine + Across * Half, Normal, Colour, FVector2f(Cell.Max.X, V));
				Mesh.SetData(L, Clump.Root);
				Mesh.SetData(R, Clump.Root);
				if (Step > 0)
				{
					Mesh.AddQuad(0, Left, Right, R, L, Facing);
				}
				Left = L;
				Right = R;
				const float Angle = FMath::DegreesToRadians(Lean + Curve * (T + 0.5f / Segments));
				Spine += (Facing * FMath::Sin(Angle) + FVector3f::UpVector * FMath::Cos(Angle)) * (Cell.Height * Scale / Segments);
			}
		}

		/** A card lying flat at Height over the ground, Tilt degrees off level toward Yaw. */
		void LyingCard(FIronveilMeshBuilder& Mesh, const FCell& Cell, const FTuft& Clump, const FVector3f& Center, float Yaw, float Scale, float Tilt, float Up)
		{
			const float Half = Cell.Width * Scale * 0.5f;
			const FQuat4f Turn = FQuat4f(FVector3f::UpVector, Yaw) * FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(Tilt));
			int32 Corners[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const float X = Corner == 1 || Corner == 2 ? 1.f : -1.f;
				const float Y = Corner >= 2 ? 1.f : -1.f;
				Corners[Corner] = Mesh.AddVertex(Center + Turn.RotateVector(FVector3f(X * Half, Y * Half, 0.f)), FVector3f::UpVector, ClumpColour(Clump, Up),
					FVector2f(X > 0.f ? Cell.Max.X : Cell.Min.X, Y > 0.f ? Cell.Max.Y : Cell.Min.Y));
				Mesh.SetData(Corners[Corner], Clump.Root);
			}
			Mesh.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f::UpVector);
		}

		/**
		 * Clumps spread evenly over a disc of Radius (cm), as the seeds of a sunflower lie, each pushed about; the first in
		 * the middle.
		 */
		FVector2f Spread(FRandomStream& Random, int32 Index, int32 Count, float Radius)
		{
			const float Angle = Index * 2.39996f + Random.FRandRange(-0.4f, 0.4f);
			const float Reach = Radius * FMath::Sqrt((Index + Random.FRandRange(0.1f, 0.7f)) / Count);
			return FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * Reach;
		}

		/**
		 * Short grass, 4 to 17 cm, in tufts a hand across: cards crossed at one root and standing nearly upright, so that a tuft
		 * seen from above is a star of blades (2026-12-24: a single wide card leaning over lay on the lawn like a comb). As a
		 * drift it is eleven tufts grown into one another over a metre, tallest in the middle and lower toward the edge, so that
		 * neighbouring patches join into one stand; otherwise ten low ones spread through the turf between the drifts. Seed
		 * picks which cells; bGreen leans to the greener ones. The crossing cards and one low tuft in three, a pixel or two high
		 * at that distance, are gone by ShortThinAt (FTuft::bNear), and bFar is the patch without them, its cards wider.
		 */
		void ShortPatch(FIronveilMeshBuilder& Mesh, int32 Seed, bool bDrift, bool bGreen, bool bFar)
		{
			FRandomStream Random(Seed);
			const int32 Clumps = bDrift ? 11 : 10;
			const int32 Crossed = bDrift ? 3 : 2;
			const float Radius = bDrift ? 52.f : 72.f;
			for (int32 Index = 0; Index < Clumps; ++Index)
			{
				FTuft Clump;
				Clump.Root = Spread(Random, Index, Clumps, Radius);
				// A little longer than wide.
				Clump.Root.X *= bDrift ? 1.35f : 1.f;
				Clump.Random = ((Index * 5) % Clumps + 0.5f) / Clumps;
				Clump.Sway = 0.28f;
				const float Out = FMath::Min(Clump.Root.Size() / Radius, 1.f);
				const float Scale = (bDrift ? FMath::Lerp(1.15f, 0.55f, Out) : 0.56f) * Random.FRandRange(0.75f, 1.3f);
				const float Yaw = Random.FRandRange(0.f, UE_TWO_PI);
				const bool bHeads = bDrift && Random.FRand() < 0.2f;
				for (int32 Card = 0; Card < Crossed; ++Card)
				{
					const int32 Heads = Random.RandRange(6, 7);
					const int32 Short = bGreen ? Random.RandRange(1, 6) : Random.RandRange(0, 5);
					// Drawn whether or not the far patch shows the card, so both are the same patch.
					const float X = Random.FRandRange(-1.5f, 1.5f);
					const float Y = Random.FRandRange(-1.5f, 1.5f);
					const float Turn = Yaw + Card * UE_PI / Crossed + Random.FRandRange(-0.25f, 0.25f);
					const float Size = Scale * Random.FRandRange(0.88f, 1.12f);
					const float Lean = Random.FRandRange(-8.f, 8.f);
					const float Wide = Random.FRandRange(0.8f, 1.05f);
					Clump.bNear = Card > 0 || (Index % 3 == 1 && (!bDrift || Out > 0.6f));
					if (bFar && Clump.bNear)
					{
						continue;
					}
					StandingCard(Mesh, bHeads ? SheetCell(ERow::Low, Heads) : SheetCell(ERow::Short, Short), Clump, FVector3f(Clump.Root.X + X, Clump.Root.Y + Y, 3.f), Turn, Size, Lean, 0.f, 1,
						bFar ? Wide * 1.35f : Wide);
				}
			}
		}

		/** Long grass, 55 to 95 cm: seven cards falling open from one crown, two of them broken over; one card in three is gone by TallThinAt, and bFar is the clump without them, with fewer bends. */
		void TallClump(FIronveilMeshBuilder& Mesh, int32 Seed, int32 Cards, float Size, float Spill, bool bStraw, bool bFar = false)
		{
			FRandomStream Random(Seed);
			FTuft Clump;
			Clump.Root = FVector2f::ZeroVector;
			Clump.Random = 0.37f;
			for (int32 Card = 0; Card < Cards; ++Card)
			{
				const float Out = Card * 2.39996f + Random.FRandRange(-0.4f, 0.4f);
				const float Reach = Random.FRandRange(0.15f, 1.f) * Spill;
				const bool bBroken = Card % 3 == 2;
				const int32 Column = bBroken ? Random.RandRange(6, 7) : (bStraw ? (Random.FRand() < 0.5f ? Random.RandRange(0, 2) : Random.RandRange(5, 7)) : Random.RandRange(0, 7));
				const float Turn = Out + Random.FRandRange(-0.5f, 0.5f);
				const float Scale = Size * Random.FRandRange(0.6f, 1.f);
				const float Lean = Random.FRandRange(4.f, 16.f);
				const float Curve = Random.FRandRange(12.f, 42.f);
				const float Wide = Random.FRandRange(1.f, 1.3f);
				Clump.bNear = Card % 3 == 1;
				if (bFar && Clump.bNear)
				{
					continue;
				}
				StandingCard(Mesh, SheetCell(bBroken ? ERow::Crop : ERow::Tall, Column), Clump, FVector3f(FMath::Cos(Out) * Reach, FMath::Sin(Out) * Reach, 0.f), Turn, Scale, Lean, Curve, bFar ? 2 : 3, Clump.bNear ? Wide : Wide * 1.12f);
			}
		}

		/**
		 * Rank grass, 15 to 25 cm, standing thick, with longer blades out of some of its tufts: seven tufts of crossed cards
		 * over a metre, for the stands no mower or hoof keeps short, green and straw side by side. The far patch has one wider
		 * card to a tuft.
		 */
		void RoughPatch(FIronveilMeshBuilder& Mesh, bool bFar)
		{
			FRandomStream Random(4109);
			constexpr int32 Clumps = 7;
			for (int32 Index = 0; Index < Clumps; ++Index)
			{
				FTuft Clump;
				Clump.Root = Spread(Random, Index, Clumps, 56.f);
				Clump.Random = ((Index * 3) % Clumps + 0.5f) / Clumps;
				Clump.Sway = 0.45f;
				const float Yaw = Random.FRandRange(0.f, UE_TWO_PI);
				const float Scale = Random.FRandRange(0.95f, 1.45f);
				// Two thick cards crossed, and in every other tuft a few long blades standing out of them.
				for (int32 Card = 0; Card < (Index % 2 == 0 ? 3 : 2); ++Card)
				{
					const bool bLong = Card == 2;
					// The long ones a narrow slip of the same growth: the tall row's blades, shrunk to this size, closed into pale forks (2026-12-24).
					const int32 Column = (Index % 3 == 0 ? 4 : 0) + Random.RandRange(0, 3);
					const float Turn = Yaw + Card * UE_HALF_PI * (bLong ? 0.55f : 1.f) + Random.FRandRange(-0.3f, 0.3f);
					const float Lean = Random.FRandRange(-9.f, 9.f);
					const float Tall = Random.FRandRange(1.3f, 1.55f);
					Clump.bNear = Card == 1;
					if (!bFar || !Clump.bNear)
					{
						StandingCard(Mesh, SheetCell(ERow::Fringe, Column), Clump, FVector3f(Clump.Root.X, Clump.Root.Y, 2.5f), Turn, bLong ? Tall * Scale : Scale, Lean, bLong ? 12.f : 4.f, 1,
							(bLong ? 0.55f : 1.f) * (bFar ? 1.25f : 1.f));
					}
				}
			}
		}

		/**
		 * What grows among the grass: docks, their leaves standing round one crown (a rosette lying in the turf, blades through it
		 * and the turf's own colour on it, looked half transparent: gate 2, 2026-12-24), sprigs of clover and nettle, and last
		 * year's dead stalks.
		 */
		void WeedPatch(FIronveilMeshBuilder& Mesh)
		{
			FRandomStream Random(4103);
			constexpr int32 Clumps = 6;
			for (int32 Index = 0; Index < Clumps; ++Index)
			{
				FTuft Clump;
				Clump.Root = Spread(Random, Index, Clumps, 60.f);
				Clump.Random = (Index + 0.5f) / Clumps;
				Clump.Sway = 0.3f;
				const FVector3f Base(Clump.Root.X, Clump.Root.Y, 2.f);
				const float Yaw = Random.FRandRange(0.f, UE_TWO_PI);
				if (Index % 3 == 0)
				{
					for (int32 Leaf = 0; Leaf < 5; ++Leaf)
					{
						const float Turn = Yaw + Leaf * 1.2566f + Random.FRandRange(-0.25f, 0.25f);
						// The outer ones fallen open, the inner ones up.
						const bool bOuter = Leaf % 2 == 0;
						StandingCard(Mesh, SheetCell(ERow::Low, 2 + Leaf % 2), Clump, Base + FVector3f(FMath::Cos(Turn), FMath::Sin(Turn), 0.f) * 2.5f, Turn, Random.FRandRange(0.9f, 1.2f), bOuter ? Random.FRandRange(36.f, 52.f) : Random.FRandRange(8.f, 22.f),
							10.f, 1);
					}
				}
				else if (Index % 3 == 1)
				{
					for (int32 Sprig = 0; Sprig < 2; ++Sprig)
					{
						StandingCard(Mesh, SheetCell(ERow::Low, Random.RandRange(4, 5)), Clump, Base, Yaw + Sprig * 1.6f, Random.FRandRange(0.8f, 1.2f), Random.FRandRange(5.f, 20.f), 8.f, 1);
					}
				}
				else
				{
					Clump.Sway = 0.6f;
					for (int32 Stalk = 0; Stalk < 2; ++Stalk)
					{
						StandingCard(Mesh, SheetCell(ERow::Crop, Random.RandRange(4, 5)), Clump, Base, Yaw + Stalk * 1.7f, Random.FRandRange(0.38f, 0.6f), Random.FRandRange(3.f, 14.f), Random.FRandRange(5.f, 20.f), 2);
					}
				}
			}
		}

		/** Fallen leaves and bits of straw lying about, a few centimetres across, over 1.4 m. */
		void LeafPatch(FIronveilMeshBuilder& Mesh)
		{
			FRandomStream Random(4104);
			constexpr int32 Clumps = 6;
			for (int32 Index = 0; Index < Clumps; ++Index)
			{
				FTuft Clump;
				Clump.Root = Spread(Random, Index, Clumps, 65.f);
				Clump.Random = (Index + 0.5f) / Clumps;
				Clump.Sway = 0.f;
				// Over the cover's sink into the ground, and each a little higher than the last, so no two lie in one plane.
				LyingCard(Mesh, SheetCell(ERow::Flat, Index == 5 ? 7 : 5 + Index % 2), Clump, FVector3f(Clump.Root.X, Clump.Root.Y, 6.f + 0.35f * Index), Random.FRandRange(0.f, UE_TWO_PI),
					Random.FRandRange(0.7f, 1.1f), Random.FRandRange(1.f, 5.f), 1.f);
			}
		}

		UStaticMesh* SavePlant(const TCHAR* Name, const FIronveilMeshBuilder& Mesh, UMaterialInterface* Material, const FIronveilMeshBuilder* Farther = nullptr, float Switch = 0.f,
			const FIronveilMeshBuilder* Farthest = nullptr, float LastSwitch = 0.f)
		{
			TArray<const FIronveilMeshBuilder*> LODs = { &Mesh };
			TArray<float> Sizes = { 1.f };
			if (Farther)
			{
				LODs.Add(Farther);
				Sizes.Add(Switch);
			}
			if (Farthest)
			{
				LODs.Add(Farthest);
				Sizes.Add(LastSwitch);
			}
			UE_LOG(LogIronveilContent, Display, TEXT("  %s: %d triangles near, %d far."), Name, Mesh.NumTriangles(), LODs.Last()->NumTriangles());
			return Material ? IronveilMeshAssets::SaveStaticMesh(IronveilMapArt::ArtRoot / Name, LODs, Sizes, { Material }, EIronveilMeshCollision::None) : nullptr;
		}
	}
}

UMaterialInterface* IronveilMapGround::BuildTerrainMaterial(UTexture2D* Macro, UTexture2D* NoDetail)
{
	using namespace IronveilMapGroundDetail;
	const FTextures& Shared = Textures();
	UMaterial* const Material = Macro && NoDetail && Shared.IsComplete() ? IronveilMapMaterials::New(IronveilMapArt::ArtRoot, TEXT("M_SL_Ground")) : nullptr;
	if (!Material)
	{
		return nullptr;
	}
	Material->bTangentSpaceNormal = false;
	// The ground's own data, its woods' shade only where they cast none themselves: past the planted trees, which end 285 m from
	// the hamlet, and past the sun's shadows, which reach 400 m deep into the picture from the air (IronveilCharacterDrop).
	Material->NumCustomizedUVs = 2;
	FIronveilMaterialGraph Graph(*Material);
	Graph.Output(Graph.Custom(TEXT("return float2(Data.x, Data.y * max(smoothstep(28500.0, 31000.0, length(World.xy)), smoothstep(36000.0, 40000.0, dot(Eye, ResolvedView.ViewForward))));"),
		{ { TEXT("Data"), Graph.TexCoord(1) }, { TEXT("World"), Graph.WorldPosition() }, { TEXT("Eye"), Graph.CameraRelativePosition() } }, 2), MP_CustomizedUVs1);
	const FIronveilMaterialPin Vertex = Graph.VertexColor();
	const FIronveilMaterialPin Origin = Graph.Append(Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginX, 0.f), Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginY, 0.f));
	const FIronveilMaterialPin WideOrigin = Graph.Append(Graph.ScalarParameter(TerrainWideOriginX, 0.f), Graph.ScalarParameter(TerrainWideOriginY, 0.f));
	const FString Code = FString(TilerCode) + TerrainMakeup + (bPaintedNoise ? TerrainNoisePainted : TerrainNoiseRead) + TerrainLayers;
	const FIronveilMaterialPin Out = Graph.Custom(*Code, {
		{ TEXT("World"), Graph.WorldPosition() }, { TEXT("Eye"), Graph.CameraRelativePosition() }, { TEXT("VNormal"), Graph.VertexNormal() },
		{ TEXT("Vertex"), Vertex }, { TEXT("Field"), FIronveilMaterialPin{ Vertex.Expression, 4 } }, { TEXT("Data"), Graph.TexCoord(1) },
		{ TEXT("Origin"), Origin }, { TEXT("Size"), Graph.ScalarParameter(IronveilMapArt::TerrainDetailSize, 1.f) },
		// The far woods' crowns in the light: conifers, and autumn ones in patches (linear). As much red as green in the conifers: the
		// slice's grade takes most of the red out of what is dark, and what was a dark green came out the teal of water.
		{ TEXT("CanopyTint"), Graph.Color(FLinearColor(0.05f, 0.054f, 0.021f)) }, { TEXT("CanopyAutumn"), Graph.Color(FLinearColor(0.16f, 0.055f, 0.012f)) },
		{ TEXT("Colours"), TexturePin(Graph, Shared.Colours) }, { TEXT("Relief"), TexturePin(Graph, Shared.Relief) }, { TEXT("Macro"), TexturePin(Graph, Macro) },
		{ TEXT("Detail"), TexturePin(Graph, NoDetail, IronveilMapArt::TerrainGroundDetail) }, { TEXT("Mix"), TexturePin(Graph, Shared.NoMix, TerrainGroundMix) },
		// Until an instance lays them out they cover a centimetre at the world's middle, and nothing reads them.
		{ TEXT("WideOrigin"), WideOrigin }, { TEXT("WideSize"), Graph.ScalarParameter(TerrainWideSize, 1.f) },
		{ TEXT("WideDetail"), TexturePin(Graph, NoDetail, TerrainGroundWide) }, { TEXT("WideMix"), TexturePin(Graph, Shared.NoMix, TerrainGroundWideMix) },
		// Without the painted noise the code reads nothing of it, and the pin only stands for the macro texture again.
		{ TEXT("Painted"), bPaintedNoise ? TexturePin(Graph, Shared.NoMix, TerrainGroundNoise) : TexturePin(Graph, Macro) } },
		3, { { TEXT("OutNormal"), 3 }, { TEXT("OutRough"), 1 } });
	Graph.Output(Out, MP_BaseColor);
	Graph.Output({ Out.Expression, 1 }, MP_Normal);
	Graph.Output({ Out.Expression, 2 }, MP_Roughness);
	// Next to none: blades and crumbs hide their own glints, and toward a low sun a sheen bleached the whole field (2026-12-24).
	Graph.Output(Graph.Scalar(0.05f), MP_Specular);
	return IronveilMapMaterials::Finish(Material, Graph);
}

UTexture2D* IronveilMapGround::PaintNoise(const FBox2D& Area)
{
	using namespace IronveilMapGroundDetail;
	UTexture2D* const Macro = Textures().Macro;
	FImage Tile;
	if (!Macro || !Macro->Source.IsValid() || !Macro->Source.GetMipImage(Tile, 0) || Tile.SizeX <= 0 || Tile.SizeX != Tile.SizeY)
	{
		return nullptr;
	}
	if (Tile.Format != ERawImageFormat::BGRA8)
	{
		Tile.ChangeFormat(ERawImageFormat::BGRA8, Tile.GammaSpace);
	}
	const TArrayView64<const FColor> Texels = Tile.AsBGRA8();
	const int32 Cells = static_cast<int32>(Tile.SizeX);
	// As the graphics card reads the tile: evenly between its texels, and laid over and over.
	auto Read = [&Texels, Cells](const FVector2D& UV)
	{
		const double X = UV.X * Cells - 0.5;
		const double Y = UV.Y * Cells - 0.5;
		const int32 Left = FMath::FloorToInt32(X);
		const int32 Top = FMath::FloorToInt32(Y);
		auto At = [&Texels, Cells](int32 Column, int32 Row)
		{
			return Texels[static_cast<int64>((Row % Cells + Cells) % Cells) * Cells + (Column % Cells + Cells) % Cells].R / 255.0;
		};
		return static_cast<float>(FMath::BiLerp(At(Left, Top), At(Left + 1, Top), At(Left, Top + 1), At(Left + 1, Top + 1), X - Left, Y - Top));
	};
	// As fine as the ground's own two textures, about 15 cm a texel.
	constexpr int32 Size = 2048;
	const FVector2D Origin = FIronveilMapGeography::MapToWorld2D(Area.Min);
	const double Step = Area.GetSize().GetMax() * 100.0 / Size;
	FImage Image;
	Image.Init(Size, Size, ERawImageFormat::BGRA8, EGammaSpace::Linear);
	const TArrayView64<FColor> Out = Image.AsBGRA8();
	// Column U runs along world X and row V along world Y, as in the ground's other textures.
	ParallelFor(Size, [&](int32 V)
	{
		for (int32 U = 0; U < Size; ++U)
		{
			const FVector2D P = Origin + FVector2D(U + 0.5, V + 0.5) * Step;
			const float Mottling = 0.5f * (Read(P / 1800.0 + FVector2D(0.53, 0.53)) + Read(FVector2D(P.X * 0.8 - P.Y * 0.6, P.X * 0.6 + P.Y * 0.8) / 4700.0 + FVector2D(0.21, 0.21)));
			Out[static_cast<int64>(V) * Size + U] = FLinearColor(Read(P / 6400.0), Mottling, Read(P / 1300.0 + FVector2D(0.29, 0.29)), Read(P / 3000.0 + FVector2D(0.11, 0.11))).ToFColor(false);
		}
	});
	return SingleTexture(NoiseTexture, &Image, [](UTexture2D& Texture)
	{
		Texture.SRGB = false;
		// Four numbers with nothing to do with one another, which only BC7 keeps apart.
		Texture.CompressionSettings = TC_BC7;
		Texture.AddressX = TA_Clamp;
		Texture.AddressY = TA_Clamp;
	});
}

bool IronveilMapGround::BuildCover(TArray<UStaticMesh*>& OutMeshes)
{
	using namespace IronveilMapGroundDetail;
	// A clump of these set down in the map (a wall's foot) fades by the camera before its 50 m cull.
	UMaterialInterface* const Material = GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_GrassPlaced"), { { FadeEndName, 4800.f }, { VanishFromName, 0.7f }, { FromCameraName, 1.f }, { ThinAtName, ShortThinAt } });
	// Nine tenths of the ground the short grass covers lies past the far level's switch.
	FIronveilMeshBuilder ShortA;
	ShortPatch(ShortA, 4101, true, false, false);
	FIronveilMeshBuilder ShortAFar;
	ShortPatch(ShortAFar, 4101, true, false, true);
	FIronveilMeshBuilder ShortB;
	ShortPatch(ShortB, 4105, false, true, false);
	FIronveilMeshBuilder ShortBFar;
	ShortPatch(ShortBFar, 4105, false, true, true);
	FIronveilMeshBuilder Tall;
	TallClump(Tall, 4102, 6, 0.95f, 14.f, false);
	FIronveilMeshBuilder TallFar;
	TallClump(TallFar, 4102, 6, 0.95f, 14.f, false, true);
	FIronveilMeshBuilder Weeds;
	WeedPatch(Weeds);
	FIronveilMeshBuilder Leaves;
	LeafPatch(Leaves);
	FIronveilMeshBuilder Rough;
	RoughPatch(Rough, false);
	FIronveilMeshBuilder RoughFar;
	RoughPatch(RoughFar, true);
	OutMeshes = { SavePlant(TEXT("SM_SL_GrassShortA"), ShortA, Material, &ShortAFar, ScreenSizeAt(ShortA, ShortThinAt * LevelAfter)),
		SavePlant(TEXT("SM_SL_GrassTall"), Tall, Material, &TallFar, ScreenSizeAt(Tall, TallThinAt * LevelAfter)),
		SavePlant(TEXT("SM_SL_Weeds"), Weeds, Material), SavePlant(TEXT("SM_SL_FallenLeaves"), Leaves, Material),
		SavePlant(TEXT("SM_SL_GrassShortB"), ShortB, Material, &ShortBFar, ScreenSizeAt(ShortB, ShortThinAt * LevelAfter)),
		SavePlant(TEXT("SM_SL_GrassRough"), Rough, Material, &RoughFar, ScreenSizeAt(Rough, RoughThinAt * LevelAfter)) };
	return !OutMeshes.Contains(nullptr);
}

UStaticMesh* IronveilMapGround::BuildGreens()
{
	using namespace IronveilMapGroundDetail;
	FRandomStream Random(4110);
	FIronveilMeshBuilder Near;
	FIronveilMeshBuilder Far;
	FIronveilMeshBuilder Farthest;
	FTuft Clump;
	Clump.Root = FVector2f::ZeroVector;
	Clump.Random = 0.4f;
	Clump.Sway = 0.25f;
	// Two rings of leaves round the crown, the outer fallen open and the inner standing.
	for (int32 Leaf = 0; Leaf < 7; ++Leaf)
	{
		const bool bOuter = Leaf < 4;
		const float Turn = (bOuter ? Leaf * UE_HALF_PI : 0.6f + (Leaf - 4) * 2.0944f) + Random.FRandRange(-0.2f, 0.2f);
		const FVector3f Base(FMath::Cos(Turn) * 3.f, FMath::Sin(Turn) * 3.f, 0.f);
		const float Scale = bOuter ? Random.FRandRange(1.35f, 1.6f) : Random.FRandRange(1.45f, 1.75f);
		const float Lean = bOuter ? Random.FRandRange(38.f, 54.f) : Random.FRandRange(6.f, 20.f);
		const FCell Cell = SheetCell(ERow::Low, Leaf % 3 == 1 ? 3 : 2);
		StandingCard(Near, Cell, Clump, Base, Turn, Scale, Lean, 14.f, bOuter ? 2 : 1);
		if (Leaf % 2 == 0)
		{
			StandingCard(Far, Cell, Clump, Base, Turn, Scale, Lean, 14.f, 1, 1.2f);
		}
		if (Leaf == 4 || Leaf == 5)
		{
			StandingCard(Farthest, Cell, Clump, FVector3f::ZeroVector, Turn, Scale, 12.f, 0.f, 1, 1.35f);
		}
	}
	return SavePlant(TEXT("SM_SL_Greens"), Near, GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_Greens"), { { FadeEndName, 10800.f }, { VanishFromName, 0.8f }, { FromCameraName, 1.f } }, {},
		// The dull olive of leaves past their picking: greener, a row of them glowed beside the autumn turf (2026-12-25).
		FLinearColor(0.72f, 0.85f, 0.55f)),
		&Far, ScreenSizeAt(Near, 1200.f), &Farthest, ScreenSizeAt(Near, 3500.f));
}

void IronveilMapGround::BakeCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover)
{
	using namespace IronveilMapGroundDetail;
	const FIronveilMapGeography& Geography = Kit.Geography;
	// Fine enough for a verge, a wall's foot and the grass between two wheel ruts, over the players' land and 40 m past it.
	constexpr double Spacing = FIronveilMapGeography::FineSpacing * 0.5;
	constexpr int32 Points = 601;
	const FVector2D Min = IronveilMapSlice::PlayableArea().GetCenter() - FVector2D((Points - 1) * Spacing * 0.5);
	Cover.GridOrigin = FIronveilMapGeography::MapToWorld2D(Min);
	Cover.GridSpacing = static_cast<float>(Spacing * 100.0);
	Cover.GridPoints = Points;
	Cover.HeightOffset = -2000.f;
	Cover.Heights.SetNumUninitialized(Points * Points);
	Cover.Cover.SetNumUninitialized(Points * Points);
	auto Byte = [](double Value) { return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.0), 0, 255)); };
	auto Step = [](double Low, double High, double Value) { return FMath::SmoothStep(Low, High, Value); };
	ParallelFor(Points, [&](int32 I)
	{
		for (int32 J = 0; J < Points; ++J)
		{
			// Row I runs along world X (the map's north), column J along world Y (its east).
			const FVector2D P = Min + FVector2D(J, I) * Spacing;
			Cover.Heights[I * Points + J] = static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(Geography.HeightAt(P) - Cover.HeightOffset), 0, 65535));
			FColor& Out = Cover.Cover[I * Points + J];
			Out = FColor(0, 0, 0, 0);
			FIronveilMapGeography::FVerge Verge;
			const bool bVerge = Geography.VergeAt(P, Verge);
			FIronveilMapGeography::FOverlay Laid;
			// A patch reaches half a metre from its middle: none that would grow over paving, a ramp or a floor.
			if (!Kit.ClearOfStructures(P, 0.5) || (bVerge && Verge.Tarmac < 0.3) || (Geography.OverlayAt(P, Laid) && Laid.bBare))
			{
				continue;
			}
			// Generous where the ground is part worn: the material drops the clumps that stand on what is bare at 15 cm.
			const FLinearColor Weights = Geography.FineGroundWeights(P);
			const FLinearColor Mix = Geography.FineMix(P);
			const double Litter = Geography.FlatLitterAt(P);
			const double Rough = Geography.FlatDataAt(P).X;
			const double Turf = (1.0 - Step(0.55, 0.9, Weights.R)) * (1.0 - Step(0.5, 0.8, Weights.A)) * (1.0 - Step(0.6, 0.95, Mix.R));
			// Leaves lie under a broadleaf's crown and are blown a few metres past it; a fir and a pine drop none. None out on the open
			// grass, where they looked like confetti (gate 3, 2026-12-24). Every tree near drops its own: taken from the nearest alone
			// they ended in ruled lines (vegetation review, round 6, 2026-12-27).
			double Trunk = 12.0;
			double UnderCrown = 0.0;
			Kit.EachTreeNear(P, Trunk, [&](double Away, double Crown, EMapMesh Kind)
			{
				Trunk = FMath::Min(Trunk, Away);
				if (Crown > 0.0 && !IronveilMapConifers::IsConifer(Kind))
				{
					UnderCrown = FMath::Max(UnderCrown, 0.65 * (1.0 - Step(0.4 * Crown, Crown + 5.0, Away)));
				}
			});
			const double OffTrunk = Step(0.35, 0.8, Trunk);
			const double Wood = Step(2.5, 5.5, static_cast<double>(Kit.TreesWithin(P, 9.0)));
			const double Mown = 1.0 - Step(0.05, 0.3, Rough);
			const double OffRoad = bVerge ? FMath::Min(Step(1.0, 2.0, Verge.Tarmac), Step(1.5, 2.2, Verge.Track + 4.0 * (1.0 - Verge.Trace))) : 1.0;
			// Long and rough grass only where the map puts it (FlatTallAt: at the feet of walls, fences and hedges and in the ditches).
			// Dry and damp ground out in the open carried it too and is left to its own colour now: long grass covered a fifth of the
			// land, and only the crops cost a phone more (2026-12-25). The short grass stays as thin there as it was among it.
			const double Open = Turf * OffTrunk * (1.0 - Wood) * (1.0 - Litter) * (1.0 - Mown) * OffRoad;
			const double Broken = Step(0.3, 0.6, 0.65 * Noise(P / 4.3, 401) + 0.35 * Noise(P / 1.7, 402));
			// A stand ends closed: thinned out over its last metre and more it ended in lone tall tufts beside it (vegetation review,
			// round 6, 2026-12-27), and so it did wherever a tree, wear or a road thinned it (round 7): what is left of it after all
			// of them is closed, not the stand alone. Not more of it on the whole: a seventh less.
			const double Tall = 0.85 * Step(0.4, 0.7, Step(0.3, 0.7, Geography.FlatTallAt(P)) * Open);
			const double Rank = Open * Broken * FMath::Max(0.9 * Step(0.62, 0.9, Rough), 0.75 * Step(0.25, 0.5, Mix.A));
			const double Short = Turf * OffTrunk * (1.0 - 0.8 * Litter) * (1.0 - 0.55 * Wood) * (0.65 + 0.35 * Step(0.25, 0.55, Noise(P / 3.1, 403))) * (1.0 - 0.55 * FMath::Max(Tall, Rank)) * (1.0 - 0.3 * Mown);
			// Weeds in clumps with the long grass and at the woods' edges; none out in the open fields, nor by the roads and the
			// paths, where their broad flat leaves lay like cut-outs (gate 3, 2026-12-24).
			const double Weeds = Turf * OffTrunk * (1.0 - 0.8 * Mown) * (1.0 - 0.5 * Litter) * Step(4.0, 7.0, Geography.RoadDistance(P)) * (1.0 - Step(0.05, 0.2, Weights.R))
				* FMath::Clamp(0.35 * Geography.FlatTallAt(P) + Wood * (1.0 - Wood) * Step(0.5, 0.65, Noise(P / 5.2, 404)), 0.0, 1.0);
			const double Leaves = OffTrunk * (1.0 - 0.6 * Mix.B) * FMath::Max(0.48 * Litter, UnderCrown);
			Out = FColor(Byte(Short), Byte(Tall), Byte(Weeds), Byte(Leaves));
		}
	});

	auto Painted = [](const TCHAR* Name) { return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/Maps/Slice/%s.%s"), Name, Name)); };
	UTexture2D* const Detail = Painted(TEXT("T_Brackenford_Ground"));
	UTexture2D* const Mix = Painted(TEXT("T_Brackenford_Ground_Mix"));
	UTexture2D* const Wide = Painted(TEXT("T_Brackenford_GroundWide"));
	UTexture2D* const WideMix = Painted(TEXT("T_Brackenford_GroundWide_Mix"));
	UTexture2D* const Mottle = bPaintedNoise ? LoadSaved<UTexture2D>(NoiseTexture) : nullptr;
	struct FSpec
	{
		const TCHAR* Name;
		int32 Channel;
		float Density;
		float MinScale;
		float MaxScale;
		float Distance;
		float TileSize;
		float Clumping;
		/** How far bare ground keeps the kind off (0 to 1), and whether it lies along the slope. */
		float BareKill;
		bool bOnSlope;
		float ThinAt;
	};
	// Two kinds of short grass, about 30 clumps a square metre on a good lawn: one in drifts a few metres across with gaps
	// between them, one low and spreading through both. The rough grass makes the stands of the open land, 13 tufts a square
	// metre and 15 to 25 cm high, and the long grass stands out of them in drifts, knee high, which hides no one.
	const FSpec Specs[] = {
		{ TEXT("ShortA"), 0, 1.8f, 0.75f, 1.3f, 2500.f, 2000.f, 1.2f, 1.f, true, ShortThinAt },
		{ TEXT("Tall"), 1, 0.8f, 0.55f, 0.95f, 5000.f, 2400.f, 1.2f, 0.9f, false, TallThinAt },
		{ TEXT("Weeds"), 2, 0.34f, 0.85f, 1.3f, 2800.f, 2400.f, 1.f, 0.75f, true, ShortThinAt },
		{ TEXT("Leaves"), 3, 1.1f, 0.7f, 1.2f, 1800.f, 1800.f, 0.f, 0.f, true, ShortThinAt },
		{ TEXT("ShortB"), 0, 1.9f, 0.7f, 1.25f, 2500.f, 2000.f, 0.f, 1.f, true, ShortThinAt },
		{ TEXT("Rough"), 1, 2.3f, 0.75f, 1.2f, 2800.f, 2000.f, 0.4f, 1.f, true, RoughThinAt },
	};
	const FBox2D Square = IronveilMapSlice::PaintedSquare();
	const FBox2D Country = IronveilMapSlice::CountryArea();
	const FVector2D Origin = FIronveilMapGeography::MapToWorld2D(Square.Min);
	const FVector2D WideOrigin = FIronveilMapGeography::MapToWorld2D(Country.Min);
	Cover.Kinds.Reset();
	for (int32 Index = 0; Index < Meshes.Num() && Index < static_cast<int32>(UE_ARRAY_COUNT(Specs)); ++Index)
	{
		const FSpec& Spec = Specs[Index];
		FIronveilGroundCoverKind& Kind = Cover.Kinds.AddDefaulted_GetRef();
		Kind.Mesh = Meshes[Index];
		Kind.Look = GrassInstance(FString::Printf(TEXT("/Game/Maps/Slice/MI_Brackenford_Grass%s"), Spec.Name),
			{ { FromCameraName, 0.f }, { FadeEndName, Spec.Distance }, { VanishFromName, 0.6f }, { BareKillName, Spec.BareKill }, { BlendName, Spec.Channel == 0 ? 1.f : 0.f }, { RootTintName, Spec.Channel == 3 ? 0.f : (Spec.Channel == 1 ? 0.75f : (Spec.Channel == 2 ? 0.12f : 1.f)) }, { ThinAtName, Spec.ThinAt }, { FName(IronveilMapArt::TerrainDetailOriginX), static_cast<float>(Origin.X) },
				{ FName(IronveilMapArt::TerrainDetailOriginY), static_cast<float>(Origin.Y) }, { FName(IronveilMapArt::TerrainDetailSize), static_cast<float>(Square.GetSize().GetMax() * 100.0) },
				{ FName(TerrainWideOriginX), static_cast<float>(WideOrigin.X) }, { FName(TerrainWideOriginY), static_cast<float>(WideOrigin.Y) }, { FName(TerrainWideSize), static_cast<float>(Country.GetSize().GetMax() * 100.0) } },
			{ { FName(IronveilMapArt::TerrainGroundDetail), Detail }, { FName(TerrainGroundMix), Mix }, { FName(TerrainGroundWide), Wide }, { FName(TerrainGroundWideMix), WideMix }, { FName(TerrainGroundNoise), Mottle } },
			// The fallen leaves browner than the sheet's orange.
			Spec.Channel == 3 ? FLinearColor(0.62f, 0.78f, 1.1f) : FLinearColor::White);
		Kind.Density = Spec.Density;
		Kind.MinScale = Spec.MinScale;
		Kind.MaxScale = Spec.MaxScale;
		Kind.Distance = Spec.Distance;
		Kind.TileSize = Spec.TileSize;
		Kind.Channel = Spec.Channel;
		Kind.Clumping = Spec.Clumping;
		Kind.bOnSlope = Spec.bOnSlope;
	}

	double Sum[4] = {};
	for (const FColor& Value : Cover.Cover)
	{
		Sum[0] += Value.R / 255.0;
		Sum[1] += Value.G / 255.0;
		Sum[2] += Value.B / 255.0;
		Sum[3] += Value.A / 255.0;
	}
	const double Share = 100.0 / Cover.Cover.Num();
	UE_LOG(LogIronveilContent, Display, TEXT("Ground cover: %d x %d points of %.2f m; short grass %.0f%% of the ground on average, long %.0f%%, weeds %.0f%%, leaves %.0f%%."), Points, Points, Spacing, Sum[0] * Share,
		Sum[1] * Share, Sum[2] * Share, Sum[3] * Share);
	// A picture of it (Saved, not in source control): R short, G long, B weeds, north up.
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(Points * Points);
	for (int32 I = 0; I < Points; ++I)
	{
		for (int32 J = 0; J < Points; ++J)
		{
			FColor Value = Cover.Cover[I * Points + J];
			Value.A = 255;
			Pixels[(Points - 1 - I) * Points + J] = Value;
		}
	}
	FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / TEXT("Brackenford_GroundCover.png")), FImageView(Pixels.GetData(), Points, Points));
}
