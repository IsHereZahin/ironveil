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
	void Read(Texture2DArray Col, SamplerState ColS, Texture2DArray Rel, SamplerState RelS, float Slice, float Tile, out float4 OutC, out float4 OutR)
	{
		float2 UV = P / Tile; float2 GX = DX / Tile; float2 GY = DY / Tile;
		float4 A = 0; float4 B = 0;
		[branch] if (Pick < 0.8) { A = Col.SampleGrad(ColS, float3(UV + ShiftA, Slice), GX, GY); }
		[branch] if (Pick > 0.2) { B = Col.SampleGrad(ColS, float3(UV + ShiftB, Slice), GX, GY); }
		float T = smoothstep(0.36, 0.64, Pick + (B.a - A.a) * Pick * (1.0 - Pick));
		OutC = lerp(A, B, T);
		OutR = float4(0.5, 0.5, 0.9, 1.0);
		[branch] if (Near > 0.0)
		{
			float4 RA = OutR; float4 RB = OutR;
			[branch] if (T < 0.99) { RA = Rel.SampleGrad(RelS, float3(UV + ShiftA, Slice), GX, GY); }
			[branch] if (T > 0.01) { RB = Rel.SampleGrad(RelS, float3(UV + ShiftB, Slice), GX, GY); }
			OutR = lerp(RA, RB, T);
		}
	}
	void Over(Texture2DArray Col, SamplerState ColS, Texture2DArray Rel, SamplerState RelS, float Weight, float Slice, float Tile, float3 Tint)
	{
		[branch] if (Weight > 0.02)
		{
			float4 NC; float4 NR;
			Read(Col, ColS, Rel, RelS, Slice, Tile, NC, NR);
			NC.rgb *= Tint;
			float A = saturate((Weight * 2.0 - 1.0 + (NC.a - C.a) * 0.7) * 1.8 + 0.5) * saturate(Weight * 6.0);
			C = lerp(C, NC, A); R = lerp(R, NR, A);
		}
	}
};
)");

		const TCHAR* const TerrainCode = TEXT(R"(
float Range = length(Eye);
float2 P = World.xy;
float M64 = Macro.Sample(MacroSampler, P / 6400.0).r;
// Two reads turned against each other: one alone showed its 18 m repeat as rows of green squares from the air.
float M18 = 0.5 * (Macro.Sample(MacroSampler, P / 1800.0 + 0.53).r + Macro.Sample(MacroSampler, float2(P.x * 0.8 - P.y * 0.6, P.x * 0.6 + P.y * 0.8) / 4700.0 + 0.21).r);
// Gone from the air, where its 3 m repeat shows as a weave.
float M3 = lerp(Macro.Sample(MacroSampler, P / 310.0 + 0.19).r, 0.48, saturate((Range - 3000.0) / 5000.0));
float Fine = Macro.Sample(MacroSampler, P / 1300.0 + 0.29).r;
float Region = Macro.Sample(MacroSampler, P / 3000.0 + 0.11).r * 14.0;
FTiler L;
// Read ever softer with distance, or the tiles' own pattern shows as a weave from the air.
float Soft = 1.0 + 7.0 * saturate((Range - 3500.0) / 9000.0);
L.Start(P, ddx(Eye.xy) * Soft, ddy(Eye.xy) * Soft, Region, saturate((4500.0 - Range) / 1500.0));

// What the ground is made of: from the textures over the playable square, from the vertices past it.
float2 Q = (P - Origin) / Size;
float Inside = saturate(min(min(Q.x, 1.0 - Q.x), min(Q.y, 1.0 - Q.y)) * 100.0);
float3 Weights = pow(max(Vertex, 0.0), 2.2);
float4 Wear = lerp(float4(Weights.r, Field, Weights.b, 1.0), Detail.Sample(DetailSampler, Q), Inside);
float4 More = lerp(float4(Weights.g, 0.35 + 0.6 * Data.x, 0.8, 0.0), Mix.Sample(MixSampler, Q), Inside);

// Turf: green where it is mown or damp, dry where it stands, mottled at 18 m and 3 m.
// In a wood's glades, where a little litter lies (Wear.b), it stays green in the shade.
float Dry = smoothstep(0.25, 0.75, saturate(More.g + (M18 - 0.48) * 2.4 + (M3 - 0.48) * 1.5 - 0.45 * smoothstep(0.02, 0.12, Wear.b)));
float4 DryC = 0; float4 GreenC = 0; float4 TurfR = 0;
// Two thirds of the size they were drawn at: their blades were thicker than those of the grass standing on them (2026-12-24).
[branch] if (Dry > 0.02) { L.Read(Colours, ColoursSampler, Relief, ReliefSampler, 0.0, 132.0, DryC, TurfR); }
[branch] if (Dry < 0.98) { L.Read(Colours, ColoursSampler, Relief, ReliefSampler, 1.0, 132.0, GreenC, TurfR); }
// The turf darker than the bare earth, as standing blades shade one another: as scanned the two were equally bright, and no path
// or worn patch showed past ten metres (2026-12-24).
L.C = lerp(GreenC * float4(0.88, 0.9, 0.88, 1.0), DryC * float4(0.8, 0.84, 0.8, 1.0), Dry);
L.R = TurfR;
// Dry patches bleached by the sun.
L.C.rgb *= 1.0 + 0.06 * smoothstep(0.75, 1.0, Dry) * smoothstep(0.4, 0.6, M3);
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Wear.g, 6.0, 200.0, float3(0.9, 0.93, 0.9));
// Trodden earth dries pale; under the trees and where the plough or the wet keeps it open it stays dark.
float3 Earth = lerp(float3(1.17, 1.13, 1.1), float3(0.8, 0.78, 0.76), saturate(max(More.a * 1.6, Wear.b * 2.5)));
Earth *= 0.88 + 0.2 * smoothstep(0.38, 0.6, 0.5 * M18 + 0.5 * Fine);
// Where turf gives way to it the two run into each other over a metre or two, in crumbs and in tufts a stride wide: at the wear
// map's own texel the edge was a line, from the air a drawn one (2026-12-24).
float Open = lerp(0.5, Wear.r, 0.85) + 4.0 * Wear.r * (1.0 - Wear.r) * (1.7 * (M3 - 0.48) + 1.9 * (Fine - 0.48));
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Open, 2.0, 240.0, Earth);
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, More.r, 3.0, 150.0, float3(0.93, 0.88, 0.81));
// The woods' floor: dark, damp soil wherever the litter leaves it bare, needles and leaves over it, and moss over both in
// patches a metre or three across.
L.C.rgb *= 1.0 - 0.45 * Wear.b;
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Wear.b * smoothstep(0.2, 0.5, More.b), 5.0, 160.0, 1.0);
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, Wear.b * smoothstep(0.2, 0.6, 1.0 - More.b), 4.0, 160.0, 1.0);
// Its edge broken by the litter's own height and at a hand's breadth, or it lies on the leaves like a cut-out.
float Moss = 0.25 * (Macro.Sample(MacroSampler, P / 97.0 + 0.33).r - 0.48) + 0.3 * (M3 - 0.48) + 0.08 * (0.5 - L.C.a) + 0.6 * Macro.Sample(MacroSampler, float2(P.x * 0.7 + P.y * 0.71, P.y * 0.7 - P.x * 0.71) / 1900.0 + 0.61).r + 0.4 * Macro.Sample(MacroSampler, P / 730.0 + 0.47).r;
L.Over(Colours, ColoursSampler, Relief, ReliefSampler, 0.95 * smoothstep(0.35, 0.7, Wear.b) * smoothstep(0.49, 0.59, Moss), 7.0, 200.0, 1.0);
L.C.rgb *= 1.0 + 1.3 * (Fine - 0.48) * Wear.b;

float3 C = L.C.rgb * (0.86 + 0.28 * M64) * (0.92 + 0.16 * M3) * Wear.a;
C *= lerp(1.0, L.R.w, 0.35 * L.Near);
// Water stands in the hollows of damp ground first.
float Damp = saturate(More.a * 1.7 - 0.7 * L.C.a);
C *= lerp(1.0, 0.6, Damp);
// It shines only where the earth lies open: under standing grass the sheen lay over the blades as a grey film against the sun.
Damp *= smoothstep(0.25, 0.6, Wear.r);
// The far woods' canopy between their painted trees.
float Autumn = Macro.Sample(MacroSampler, P / 9000.0 + 0.83).r;
float3 Canopy = lerp(CanopyTint * (0.75 + 0.5 * Fine), CanopyAutumn, saturate((Autumn - 0.58) * 6.0) * Fine);
C = lerp(C, Canopy, Data.y);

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
float Near = saturate((5000.0 - length(Eye)) / 2000.0);
float M64 = Macro.Sample(MacroSampler, P / 6400.0 + 0.37).r;
float M4 = Macro.Sample(MacroSampler, P / 420.0 + 0.71).r;
float Region = Macro.Sample(MacroSampler, P / 2600.0 + 0.11).r * 14.0;
FTiler L;
L.Start(P, ddx(Eye.xy), ddy(Eye.xy), Region, Near);
float2 AUV = P / 230.0; float2 GX = L.DX / 230.0; float2 GY = L.DY / 230.0;
float T = smoothstep(0.3, 0.7, L.Pick);
float3 C = lerp(Asphalt.SampleGrad(AsphaltSampler, AUV + L.ShiftA, GX, GY).rgb, Asphalt.SampleGrad(AsphaltSampler, AUV + L.ShiftB, GX, GY).rgb, T);
float2 N = 0;
[branch] if (Near > 0.0)
{
	N = lerp(AsphaltRelief.SampleGrad(AsphaltReliefSampler, AUV + L.ShiftA, GX, GY).rg, AsphaltRelief.SampleGrad(AsphaltReliefSampler, AUV + L.ShiftB, GX, GY).rg, T) * 2.0 - 1.0;
}

// Where on the road this is: metres from its middle and along it, in from its edge, and from the mouth it meets.
bool bMain = MainKerb.x > 0.5;
float Kerb = MainKerb.y;
float U = Lane.x; float V = Lane.y;
float Edge = -Verge.x;
float Half = bMain ? 3.25 : 2.75;
// Where a track takes over, the tarmac breaks up over its last 3 to 4 m, in tongues with gravel between them.
Edge = min(Edge, MainKerb.z > 0.003 ? 5.0 * (1.0 - MainKerb.z) - 0.25 - 3.9 * smoothstep(0.38, 0.6, Macro.Sample(MacroSampler, P / 1500.0 + 0.27).r) : 9.0);

// Cracks, stains and tyre polish, read at two places along the road so their 13 m repeat never shows.
float2 WUV = float2(U / (2.0 * Half) + 0.5, V / 13.0);
float2 WUV2 = float2(1.0 - WUV.x, V / 11.7 + 0.37);
float Other = smoothstep(0.44, 0.52, Macro.Sample(MacroSampler, float2(V / 61.0, bMain ? 0.31 : 0.67)).r);
float4 W = lerp(Wear.Sample(WearSampler, WUV), Wear.Sample(WearSampler, WUV2), Other);
float Soft = fwidth(U) * 0.75 + 0.004;
float SoftV = fwidth(V) * 0.75 + 0.004;
float Grain = Macro.Sample(MacroSampler, P / 61.0 + 0.41).r - 0.48;
// The stains along the gutters in some lengths only: every few metres on both sides they read as a pattern.
W.b *= 0.25 + 0.75 * smoothstep(0.48, 0.58, Macro.Sample(MacroSampler, float2(V / 83.0, U > 0.0 ? 0.23 : 0.59)).r);

// Repairs, each in one place only and most of the road without: a long trench down a lane, one cut across, an odd patch. Newer
// tarmac, darker or bleached, in a sealed joint with ragged edges.
float Repaired = 0.0;
float Joint = 0.0;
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
	float Rag = Grain * 0.14 + (M4 - 0.48) * 0.1;
	float Aa = max(Soft, 0.012);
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
	float4 GC; float4 GR;
	L.Read(Colours, ColoursSampler, Relief, ReliefSampler, 3.0, 100.0, GC, GR);
	// Where a track takes over, as brown with trodden earth as the ground it runs into: clean, its square end showed.
	GC.rgb *= lerp(1.0, float3(0.7, 0.61, 0.49), smoothstep(0.0, 0.25, MainKerb.z));
	float Gone = 0.62 * smoothstep(0.56, 0.68, Macro.Sample(MacroSampler, float2(V / 57.0, U > 0.0 ? 0.13 : 0.77)).r);
	float Fray = saturate(1.0 - (Edge - Gone + (M4 - 0.48) * 0.8 + Grain * 0.3) / 0.32) * (1.0 - Kerb);
	float A = saturate((Fray * 2.0 - 1.0 + (GC.a - 0.5) * 0.9) * 2.0 + 0.5) * saturate(Fray * 6.0);
	C = lerp(C, GC.rgb, A);
	N = lerp(N, GR.xy * 2.0 - 1.0, A);
}
N *= Near * 0.75;
OutNormal = normalize(float3(VNormal.xy + N * VNormal.z, max(VNormal.z, 0.05)));
OutRough = lerp(0.9 - 0.2 * W.b - 0.12 * Paint, 0.55, Metal);
return C;
)");
		const FPin Main = { Vertex.Expression, 1 };
		const FPin Kerb = { Vertex.Expression, 4 };
		const FPin Crumbling = { Vertex.Expression, 3 };
		const FPin Out = Graph.Custom(*Code, {
			{ TEXT("World"), Graph.WorldPosition() }, { TEXT("Eye"), Graph.CameraRelativePosition() }, { TEXT("VNormal"), Graph.VertexNormal() },
			{ TEXT("Lane"), Graph.TexCoord(0) }, { TEXT("Verge"), Graph.TexCoord(1) }, { TEXT("MainKerb"), Graph.Append(Graph.Append(Main, Kerb), Crumbling) },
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
		constexpr float ShortThinAt = 800.f;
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
			const FPin Place = Graph.Custom(TEXT(R"(
float2 Q = (Root.xy - Origin) / Size;
float4 Wear = Detail.SampleLevel(DetailSampler, Q, 0);
float4 More = Mix.SampleLevel(MixSampler, Q, 0);
float M18 = 0.5 * (Macro.SampleLevel(MacroSampler, Root.xy / 1800.0 + 0.53, 0).r + Macro.SampleLevel(MacroSampler, float2(Root.x * 0.8 - Root.y * 0.6, Root.x * 0.6 + Root.y * 0.8) / 4700.0 + 0.21, 0).r);
float M3 = Macro.SampleLevel(MacroSampler, Root.xy / 310.0 + 0.19, 0).r;
float Rand = frac(Own + Instance * 7.31);
float Bare = max(max(smoothstep(0.3, 0.6, Wear.r), 0.92 * smoothstep(0.3, 0.6, Wear.g)), max(smoothstep(0.25, 0.5, More.r), 0.85 * Wear.b));
float Grows = 1.0 - BareKill * step(frac(Rand * 3.7 + 0.13), Bare);
// As the turf under it, but every clump a little its own way: green ones stand among the straw.
float Dry = smoothstep(0.25, 0.75, saturate(More.g + (M18 - 0.48) * 2.4 + (M3 - 0.48) * 1.5 - 0.45 * smoothstep(0.02, 0.12, Wear.b) + (frac(Rand * 9.7) - 0.5) * 0.5));
return float4(Grows, Dry, Wear.a * (0.86 + 0.28 * Macro.SampleLevel(MacroSampler, Root.xy / 6400.0, 0).r), Rand);
)"), { { TEXT("Root"), Root }, { TEXT("Origin"), Origin }, { TEXT("Size"), Graph.ScalarParameter(IronveilMapArt::TerrainDetailSize, 1.f) },
				{ TEXT("Own"), FPin{ Vertex.Expression, 1 } }, { TEXT("Instance"), Graph.PerInstanceRandom() }, { TEXT("BareKill"), Graph.ScalarParameter(BareKillName, 0.f) },
				{ TEXT("Detail"), TexturePin(Graph, Shared.NoDetail, IronveilMapArt::TerrainGroundDetail) }, { TEXT("Mix"), TexturePin(Graph, Shared.NoMix, IronveilMapGround::TerrainGroundMix) },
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
float3 Turf = lerp(float3(0.099, 0.11, 0.028), float3(0.155, 0.126, 0.043), Look.x);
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

		UMaterialInstanceConstant* GrassInstance(const FString& Package, std::initializer_list<TPair<FName, float>> Scalars, UTexture2D* Detail = nullptr, UTexture2D* Mix = nullptr,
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
			if (Detail && Mix)
			{
				Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(IronveilMapArt::TerrainGroundDetail), Detail);
				Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(IronveilMapGround::TerrainGroundMix), Mix);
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
	FIronveilMaterialGraph Graph(*Material);
	const FIronveilMaterialPin Vertex = Graph.VertexColor();
	const FIronveilMaterialPin Origin = Graph.Append(Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginX, 0.f), Graph.ScalarParameter(IronveilMapArt::TerrainDetailOriginY, 0.f));
	const FString Code = FString(TilerCode) + TerrainCode;
	const FIronveilMaterialPin Out = Graph.Custom(*Code, {
		{ TEXT("World"), Graph.WorldPosition() }, { TEXT("Eye"), Graph.CameraRelativePosition() }, { TEXT("VNormal"), Graph.VertexNormal() },
		{ TEXT("Vertex"), Vertex }, { TEXT("Field"), FIronveilMaterialPin{ Vertex.Expression, 4 } }, { TEXT("Data"), Graph.TexCoord(1) },
		{ TEXT("Origin"), Origin }, { TEXT("Size"), Graph.ScalarParameter(IronveilMapArt::TerrainDetailSize, 1.f) },
		// The far woods from the hamlet: conifers in shade, and autumn crowns in patches (linear).
		{ TEXT("CanopyTint"), Graph.Color(FLinearColor(0.018f, 0.032f, 0.018f)) }, { TEXT("CanopyAutumn"), Graph.Color(FLinearColor(0.16f, 0.055f, 0.012f)) },
		{ TEXT("Colours"), TexturePin(Graph, Shared.Colours) }, { TEXT("Relief"), TexturePin(Graph, Shared.Relief) }, { TEXT("Macro"), TexturePin(Graph, Macro) },
		{ TEXT("Detail"), TexturePin(Graph, NoDetail, IronveilMapArt::TerrainGroundDetail) }, { TEXT("Mix"), TexturePin(Graph, Shared.NoMix, TerrainGroundMix) } },
		3, { { TEXT("OutNormal"), 3 }, { TEXT("OutRough"), 1 } });
	Graph.Output(Out, MP_BaseColor);
	Graph.Output({ Out.Expression, 1 }, MP_Normal);
	Graph.Output({ Out.Expression, 2 }, MP_Roughness);
	// Next to none: blades and crumbs hide their own glints, and toward a low sun a sheen bleached the whole field (2026-12-24).
	Graph.Output(Graph.Scalar(0.05f), MP_Specular);
	return IronveilMapMaterials::Finish(Material, Graph);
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

UStaticMesh* IronveilMapGround::BuildStraw()
{
	using namespace IronveilMapGroundDetail;
	FIronveilMeshBuilder Mesh;
	TallClump(Mesh, 4106, 8, 1.3f, 20.f, true);
	FIronveilMeshBuilder Far;
	TallClump(Far, 4106, 8, 1.3f, 20.f, true, true);
	return SavePlant(TEXT("SM_SL_Straw"), Mesh, GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_Straw"), { { FadeEndName, 4800.f }, { VanishFromName, 0.75f }, { FromCameraName, 1.f }, { ThinAtName, TallThinAt } }), &Far, ScreenSizeAt(Mesh, TallThinAt * LevelAfter));
}

UStaticMesh* IronveilMapGround::BuildWheat()
{
	using namespace IronveilMapGroundDetail;
	FRandomStream Random(4107);
	FIronveilMeshBuilder Near;
	FIronveilMeshBuilder Far;
	// Past 60 m, one card as wide as the two.
	FIronveilMeshBuilder Farthest;
	FTuft Clump;
	Clump.Root = FVector2f::ZeroVector;
	Clump.Random = 0.4f;
	Clump.Sway = 0.8f;
	for (int32 Card = 0; Card < 4; ++Card)
	{
		const float Out = Card * 1.62f + Random.FRandRange(-0.3f, 0.3f);
		const FVector3f Base(FMath::Cos(Out) * 9.f, FMath::Sin(Out) * 9.f, 0.f);
		const float Scale = Random.FRandRange(0.86f, 1.04f);
		const float Lean = Random.FRandRange(1.f, 9.f);
		StandingCard(Near, SheetCell(ERow::Crop, Card % 3 == 2 ? 2 : Card % 2), Clump, Base, Out, Scale, Lean, 9.f, 2, 1.2f);
		if (Card < 2)
		{
			StandingCard(Far, SheetCell(ERow::Crop, Card), Clump, Base, Out, Scale, Lean, 9.f, 1, 1.35f);
		}
		if (Card == 0)
		{
			StandingCard(Farthest, SheetCell(ERow::Crop, Card), Clump, Base * 0.3f, Out + 0.8f, Scale, Lean, 9.f, 1, 2.1f);
		}
	}
	// The ears from above, just under the cards' tips: a field seen from the air is ears, not edges of cards.
	LyingCard(Near, SheetCell(ERow::Flat, 2), Clump, FVector3f(4.f, -3.f, 76.f), 0.7f, 1.15f, 10.f, 0.95f);
	LyingCard(Near, SheetCell(ERow::Flat, 3), Clump, FVector3f(-6.f, 5.f, 86.f), 2.6f, 1.05f, -9.f, 0.95f);
	LyingCard(Far, SheetCell(ERow::Flat, 4), Clump, FVector3f(0.f, 0.f, 80.f), 1.3f, 1.3f, 6.f, 0.95f);
	LyingCard(Farthest, SheetCell(ERow::Flat, 4), Clump, FVector3f(0.f, 0.f, 80.f), 1.3f, 1.3f, 6.f, 0.95f);
	return SavePlant(TEXT("SM_SL_Wheat"), Near, GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_Wheat"), { { FadeEndName, 31800.f }, { VanishFromName, 0.94f }, { FromCameraName, 1.f } }), &Far, 0.08f, &Farthest, ScreenSizeAt(Near, 6000.f));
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
	return SavePlant(TEXT("SM_SL_Greens"), Near, GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_Greens"), { { FadeEndName, 10800.f }, { VanishFromName, 0.8f }, { FromCameraName, 1.f } }, nullptr, nullptr, FLinearColor(0.72f, 1.3f, 0.86f)),
		&Far, ScreenSizeAt(Near, 1200.f), &Farthest, ScreenSizeAt(Near, 3500.f));
}

UStaticMesh* IronveilMapGround::BuildReeds()
{
	using namespace IronveilMapGroundDetail;
	FRandomStream Random(4111);
	FIronveilMeshBuilder Near;
	FIronveilMeshBuilder Far;
	FIronveilMeshBuilder Farthest;
	FTuft Clump;
	Clump.Root = FVector2f::ZeroVector;
	Clump.Random = 0.4f;
	Clump.Sway = 1.f;
	// Seed heads over dead stalks: 1.1 to 1.45 m, thinner and taller than the wheat.
	const FCell Cells[] = { SheetCell(ERow::Tall, 6), SheetCell(ERow::Crop, 4), SheetCell(ERow::Tall, 5), SheetCell(ERow::Tall, 7), SheetCell(ERow::Crop, 5) };
	for (int32 Card = 0; Card < 5; ++Card)
	{
		const float Out = Card * 2.39996f + Random.FRandRange(-0.3f, 0.3f);
		const FVector3f Base(FMath::Cos(Out) * 13.f, FMath::Sin(Out) * 13.f, 0.f);
		const float Scale = Random.FRandRange(1.3f, 1.62f);
		const float Lean = Random.FRandRange(1.f, 8.f);
		const float Curve = Random.FRandRange(6.f, 16.f);
		StandingCard(Near, Cells[Card], Clump, Base, Out, Scale, Lean, Curve, 2, 0.95f);
		if (Card == 0 || Card == 2)
		{
			StandingCard(Far, Cells[Card], Clump, Base * 0.5f, Out, Scale, Lean, Curve, 1, 1.35f);
		}
		if (Card == 0)
		{
			StandingCard(Farthest, Cells[Card], Clump, FVector3f::ZeroVector, Out + 0.8f, Scale, Lean, Curve, 1, 1.9f);
		}
	}
	return SavePlant(TEXT("SM_SL_Reeds"), Near, GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_Reeds"), { { FadeEndName, 31800.f }, { VanishFromName, 0.94f }, { FromCameraName, 1.f } }, nullptr, nullptr, FLinearColor(1.16f, 0.98f, 0.8f)),
		&Far, ScreenSizeAt(Near, 1600.f), &Farthest, ScreenSizeAt(Near, 5500.f));
}

UStaticMesh* IronveilMapGround::BuildStubble()
{
	using namespace IronveilMapGroundDetail;
	FRandomStream Random(4108);
	FIronveilMeshBuilder Mesh;
	FIronveilMeshBuilder Far;
	int32 Number = 0;
	for (int32 Row = 0; Row < 2; ++Row)
	{
		// Three tufts to a row, each its own height and a little out of line, the row slid along so no two patches end together.
		const float Slide = Random.FRandRange(-24.f, 24.f);
		for (int32 Tuft = 0; Tuft < 3; ++Tuft, ++Number)
		{
			FTuft Clump;
			Clump.Root = FVector2f((Tuft - 1) * 36.f + Slide + Random.FRandRange(-9.f, 9.f), (Row - 0.5f) * 32.f + Random.FRandRange(-4.f, 4.f));
			Clump.Random = ((Number * 5) % 6 + 0.5f) / 6.f;
			Clump.Sway = 0.f;
			const FVector3f Base(Clump.Root.X, Clump.Root.Y, -1.f);
			const float Scale = Random.FRandRange(0.6f, 1.05f);
			const float Yaw = UE_HALF_PI + Random.FRandRange(-0.35f, 0.35f);
			const float Lean = Random.FRandRange(-8.f, 8.f);
			const float Cross = Yaw + UE_HALF_PI + Random.FRandRange(-0.5f, 0.5f);
			StandingCard(Mesh, SheetCell(ERow::Stubble, Number), Clump, Base, Yaw, Scale, Lean, 0.f, 1);
			StandingCard(Far, SheetCell(ERow::Stubble, Number), Clump, Base, Yaw, Scale, Lean, 0.f, 1, 1.25f);
			Clump.bNear = true;
			StandingCard(Mesh, SheetCell(ERow::Stubble, (Number + 3) % 8), Clump, Base, Cross, Scale * 0.9f, -Lean, 0.f, 1, 0.75f);
		}
	}
	return SavePlant(TEXT("SM_SL_Stubble"), Mesh, GrassInstance(IronveilMapArt::ArtRoot / TEXT("MI_SL_Stubble"), { { FadeEndName, 3600.f }, { VanishFromName, 0.45f }, { FromCameraName, 1.f }, { ThinAtName, RoughThinAt } }), &Far,
		ScreenSizeAt(Mesh, RoughThinAt * LevelAfter));
}

void IronveilMapGround::BakeCover(const FIronveilMapKit& Kit, const TArray<UStaticMesh*>& Meshes, AIronveilGroundCover& Cover)
{
	using namespace IronveilMapGroundDetail;
	const FIronveilMapGeography& Geography = Kit.Geography;
	// Fine enough for a verge, a wall's foot and the grass between two wheel ruts, over the playable square and 40 m past it.
	constexpr double Spacing = FIronveilMapGeography::FineSpacing * 0.5;
	constexpr int32 Points = 487;
	const FBox2D Playable = IronveilMapSlice::PlayableArea();
	const FVector2D Min = Playable.GetCenter() - FVector2D((Points - 1) * Spacing * 0.5);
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
			// A patch reaches half a metre from its middle: none that would grow over paving, a ramp or a floor.
			if (!Kit.ClearOfStructures(P, 0.5) || (bVerge && Verge.Tarmac < 0.3))
			{
				continue;
			}
			// Generous where the ground is part worn: the material drops the clumps that stand on what is bare at 15 cm.
			const FLinearColor Weights = Geography.FineGroundWeights(P);
			const FLinearColor Mix = Geography.FineMix(P);
			const double Litter = Geography.FlatLitterAt(P);
			const double Rough = Geography.FlatDataAt(P).X;
			const double Turf = (1.0 - Step(0.55, 0.9, Weights.R)) * (1.0 - Step(0.5, 0.8, Weights.A)) * (1.0 - Step(0.6, 0.95, Mix.R));
			double Crown = 0.0;
			EMapMesh Overhead = EMapMesh::Count;
			const double Trunk = Kit.DistanceToTree(P, 12.0, &Crown, &Overhead);
			const double OffTrunk = Step(0.35, 0.8, Trunk);
			const double Wood = Step(2.5, 5.5, static_cast<double>(Kit.TreesWithin(P, 9.0)));
			const double Mown = 1.0 - Step(0.05, 0.3, Rough);
			const double OffRoad = bVerge ? FMath::Min(Step(1.0, 2.0, Verge.Tarmac), Step(1.5, 2.2, Verge.Track + 4.0 * (1.0 - Verge.Trace))) : 1.0;
			const double Broken = Step(0.3, 0.6, 0.65 * Noise(P / 4.3, 401) + 0.35 * Noise(P / 1.7, 402));
			const double Tall = Turf * OffTrunk * (1.0 - Wood) * (1.0 - Litter) * (1.0 - Mown) * OffRoad
				* FMath::Max3(0.85 * Geography.FlatTallAt(P), 0.9 * Step(0.62, 0.9, Rough) * Broken, 0.75 * Step(0.25, 0.5, Mix.A) * Broken);
			const double Short = Turf * OffTrunk * (1.0 - 0.8 * Litter) * (1.0 - 0.55 * Wood) * (0.65 + 0.35 * Step(0.25, 0.55, Noise(P / 3.1, 403))) * (1.0 - 0.55 * Tall) * (1.0 - 0.3 * Mown);
			const double Verges = bVerge ? Step(0.6, 1.1, Verge.Tarmac) * (1.0 - Step(1.8, 3.2, Verge.Tarmac)) : 0.0;
			const double Weeds = Turf * OffTrunk * (1.0 - 0.8 * Mown) * (1.0 - 0.5 * Litter)
				* FMath::Clamp(0.1 + 0.8 * Step(0.55, 0.72, Noise(P / 5.2, 404)) + 0.5 * Geography.FlatTallAt(P) + 0.5 * Verges, 0.0, 1.0);
			// Leaves lie thick under a broadleaf's crown and are blown a few metres past it; a fir and a pine drop none.
			const bool bSheds = Crown > 0.0 && !IronveilMapConifers::IsConifer(Overhead);
			const double UnderCrown = bSheds ? 0.85 * (1.0 - Step(0.4 * Crown, Crown + 5.0, Trunk)) : 0.0;
			const double Leaves = OffTrunk * (1.0 - 0.6 * Mix.B) * FMath::Max3(0.95 * Litter, UnderCrown, 0.3 * Step(0.6, 0.75, Noise(P / 6.0, 405)));
			Out = FColor(Byte(Short), Byte(Tall), Byte(Weeds), Byte(Leaves));
		}
	});

	UTexture2D* const Detail = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Maps/Slice/T_Brackenford_Ground.T_Brackenford_Ground"));
	UTexture2D* const Mix = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Maps/Slice/T_Brackenford_Ground_Mix.T_Brackenford_Ground_Mix"));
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
	const FVector2D Origin = FIronveilMapGeography::MapToWorld2D(Playable.Min);
	Cover.Kinds.Reset();
	for (int32 Index = 0; Index < Meshes.Num() && Index < static_cast<int32>(UE_ARRAY_COUNT(Specs)); ++Index)
	{
		const FSpec& Spec = Specs[Index];
		FIronveilGroundCoverKind& Kind = Cover.Kinds.AddDefaulted_GetRef();
		Kind.Mesh = Meshes[Index];
		Kind.Look = GrassInstance(FString::Printf(TEXT("/Game/Maps/Slice/MI_Brackenford_Grass%s"), Spec.Name),
			{ { FromCameraName, 0.f }, { FadeEndName, Spec.Distance }, { VanishFromName, 0.6f }, { BareKillName, Spec.BareKill }, { BlendName, Spec.Channel == 0 ? 1.f : 0.f }, { RootTintName, Spec.Channel == 3 ? 0.f : (Spec.Channel == 1 ? 0.75f : (Spec.Channel == 2 ? 0.12f : 1.f)) }, { ThinAtName, Spec.ThinAt }, { FName(IronveilMapArt::TerrainDetailOriginX), static_cast<float>(Origin.X) },
				{ FName(IronveilMapArt::TerrainDetailOriginY), static_cast<float>(Origin.Y) }, { FName(IronveilMapArt::TerrainDetailSize), static_cast<float>(Playable.GetSize().GetMax() * 100.0) } }, Detail, Mix);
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
