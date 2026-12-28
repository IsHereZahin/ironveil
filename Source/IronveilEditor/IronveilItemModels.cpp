#include "IronveilItemModels.h"

#include "Drop/IronveilDropWorks.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilDropAircraft.h"
#include "IronveilDropCloudModel.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "UObject/Package.h"

namespace IronveilItemModelsDetail
{
	using FPin = FIronveilMaterialPin;

	const FString ModelsRoot = TEXT("/Game/Items/Models");
	const FString SheetsRoot = TEXT("/Game/Items/Sheets");

	/** The share of a model's triangles each level keeps, and the share of the screen's height it is shown from. */
	constexpr float Keep[] = { 1.f, 0.4f, 0.14f };
	constexpr float ScreenSizes[] = { 1.f, 0.24f, 0.08f };
	/** The side of the grain's tile, in centimetres. */
	constexpr float GrainTile = 1.6f;

	enum class ESheetMap : uint8
	{
		Color,
		Normal,
		/** Plain numbers in every channel. */
		Data
	};

	FString SourceFolder() { return FPaths::ProjectDir() / TEXT("Local/Sources/Made/Items"); }

	/** bAlwaysWhole: for what no mesh wears; the streamer learns of its use from nobody and could leave it at its small mips. */
	UTexture2D* SaveTexture(const FString& File, const FString& Name, ESheetMap Map, bool bAlwaysWhole = false)
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*(SourceFolder() / File), Image) || Image.SizeX <= 0)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Items: %s cannot be read."), *File);
			return nullptr;
		}
		// The bytes as they stand: a colour's are sRGB already, the other maps hold plain numbers.
		Image.GammaSpace = Map == ESheetMap::Color ? EGammaSpace::sRGB : EGammaSpace::Linear;
		FImage Bytes;
		Image.CopyTo(Bytes, ERawImageFormat::BGRA8, Image.GammaSpace);
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(SheetsRoot / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Bytes.SizeX, Bytes.SizeY, 1, 1, TSF_BGRA8, Bytes.RawData.GetData());
		Texture->SRGB = Map == ESheetMap::Color;
		Texture->CompressionSettings = Map == ESheetMap::Normal ? TC_Normalmap : TC_Default;
		Texture->LODGroup = Map == ESheetMap::Normal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		Texture->NeverStream = bAlwaysWhole;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	struct FSheet
	{
		FString Name;
		/** Its side in centimetres on a model. */
		float Side = 1.f;
		TArray<FString> Models;
		UTexture2D* Color = nullptr;
		UTexture2D* Normal = nullptr;
		UTexture2D* Mask = nullptr;
	};

	/**
	 * M_ItemSheet: a sheet's colour with its roughness in the alpha, the sky each spot sees and its metal from the mask,
	 * and a fine tiled grain over it all, which keeps a gun held to the eye from going soft. M_DropWorks is the same, OnBones.
	 */
	UMaterial* MakeSheetMaterial(const TCHAR* Name, const FSheet& Any, UTexture2D* Grain, bool bOnBones = false)
	{
		UMaterial* const Material = Any.Color && Any.Normal && Any.Mask && Grain ? IronveilMapMaterials::New(SheetsRoot, Name) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Painted = Graph.TextureParameter(TEXT("Color"), Any.Color, UV);
		const FPin Mask = Graph.TextureParameter(TEXT("Mask"), Any.Mask, UV);
		const FPin Normal = Graph.TextureParameter(TEXT("Normal"), Any.Normal, UV, /*bNormalMap*/ true);
		const FPin Fine = Graph.Texture(Grain, Graph.Mul(UV, Graph.ScalarParameter(TEXT("GrainTiles"), 40.f)));
		const FPin Uneven = Graph.Sub(FPin{ Fine.Expression, 3 }, Graph.Scalar(0.5f));
		const FPin Paint = Graph.Mask(Painted, true, true, true);
		// The shadow of the hall it stands in, which nothing else tells it: the sky's light and its mirror image reach through every roof.
		const FPin Day = Graph.Sub(Graph.Scalar(1.f), Graph.CustomData(TEXT("InDark"), IronveilDropData::SheetInDark));
		Graph.Output(Graph.Mul(Graph.Mul(Paint, Day), Graph.Mul(Graph.ScalarParameter(TEXT("Shade"), 1.f), Graph.Add(Graph.Scalar(1.f), Graph.Mul(Uneven, Graph.Scalar(0.35f))))), MP_BaseColor);
		Graph.Output(FPin{ Mask.Expression, 2 }, MP_Metallic);
		// Never quite polished: below this the grain breaks a light close by into a sprinkle of white dots.
		Graph.Output(Graph.Saturate(Graph.Max(Graph.Add(FPin{ Painted.Expression, 4 }, Graph.Mul(Uneven, Graph.Scalar(0.2f))), Graph.Scalar(0.32f))), MP_Roughness);
		Graph.Output(FPin{ Mask.Expression, 1 }, MP_AmbientOcclusion);
		// Polymer and cloth are duller than the default, or black parts in the shade turn sky blue.
		Graph.Output(Graph.Mul(Graph.Scalar(0.35f), Day), MP_Specular);
		Graph.Output(Graph.Custom(TEXT("return normalize(float3(Broad.xy + (Fine.xy * 2.0 - 1.0) * Much, Broad.z));"),
			{ { TEXT("Broad"), Normal }, { TEXT("Fine"), Graph.Mask(Fine, true, true) }, { TEXT("Much"), Graph.ScalarParameter(TEXT("GrainDepth"), 0.35f) } }, 3), MP_Normal);
		if (bOnBones)
		{
			Material->SetMaterialUsage(MATUSAGE_SkeletalMesh);
		}
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** M_ItemGlass: a scope's lens, near black with its coating's violet and green at a slant. */
	UMaterial* MakeGlassMaterial()
	{
		UMaterial* const Material = IronveilMapMaterials::New(SheetsRoot, TEXT("M_ItemGlass"));
		if (!Material)
		{
			return nullptr;
		}
		FIronveilMaterialGraph Graph(*Material);
		const FPin Slant = Graph.Fresnel(2.f);
		Graph.Output(Graph.Lerp(Graph.Color(FLinearColor(0.012f, 0.02f, 0.06f)), Graph.Color(FLinearColor(0.10f, 0.05f, 0.16f)), Slant), MP_BaseColor);
		Graph.Output(Graph.Scalar(0.6f), MP_Metallic);
		Graph.Output(Graph.Scalar(0.07f), MP_Roughness);
		Graph.Output(Graph.Scalar(1.f), MP_Specular);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * M_DropBlur: the plane's clear parts, by which square of the texture's plane they lie on (Tools/BuildDrop.py). 0: what
	 * the eye makes of the turning propellers, a pale disc with five dark blades smeared round in it and a ring of their painted
	 * tips; which of the four is told by the whole turns of the texture's other axis. Looked at along it the eye goes through
	 * more of it, so it thickens. 4: the slab the blades sweep, seen only from beside. 2: the trail a wing tip leaves,
	 * thinning out behind it: short and thin in the climb, where the eye is near; over the land, before the day's bright
	 * ground, longer and broader, but gone within the aircraft's own length, or it reads as a rope that it tows. The game
	 * says how much there is to see of each, how far each propeller has turned, and whether it flies over the land.
	 */
	UMaterial* MakeBlurMaterial()
	{
		UMaterial* const Material = IronveilMapMaterials::New(SheetsRoot, TEXT("M_DropBlur"));
		if (!Material)
		{
			return nullptr;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		FIronveilMaterialGraph Graph(*Material);
		auto Seen = [&Graph](int32 Which) { return Graph.CustomData(*FString::Printf(TEXT("Seen%d"), Which + 1), IronveilDropData::BlurStrength + Which); };
		auto Turned = [&Graph](int32 Which) { return Graph.CustomData(*FString::Printf(TEXT("Turned%d"), Which + 1), IronveilDropData::BlurTurn + Which); };
		const FPin Look = Graph.Custom(TEXT(R"(
float Which = floor(UV.y);
if (UV.x < 1.5 || UV.x > 3.5)
{
	float3 Way = normalize(Ray);
	float Facing = abs(dot(Way, normalize(Shaft)));
	float Seen = Which < 0.5 ? Seen1 : Which < 1.5 ? Seen2 : Which < 2.5 ? Seen3 : Seen4;
	float Turned = Which < 0.5 ? Turned1 : Which < 1.5 ? Turned2 : Which < 2.5 ? Turned3 : Turned4;
	if (UV.x > 3.5)
	{
		float Reach = abs(UV.y - Which - 0.5) * 2.0 * 212.0 / 204.0;
		float Tip = smoothstep(0.88, 0.91, Reach) * (1.0 - smoothstep(0.96, 0.99, Reach));
		float Slab = (1.0 - smoothstep(0.35, 1.0, abs(UV.x - 4.5) * 2.0)) * smoothstep(0.10, 0.24, Reach) * (1.0 - smoothstep(0.96, 1.0, Reach));
		float Beside = (1.0 - smoothstep(0.10, 0.35, Facing)) * smoothstep(0.1, 0.5, abs(dot(Way, normalize(Face))));
		return float4(lerp(float3(0.060, 0.064, 0.070), float3(0.60, 0.34, 0.05), Tip * 0.8), Seen * 0.55 * Slab * Beside);
	}
	// To the right and up from the hub, 1 at the blades' tips.
	float2 At = float2(0.5 - (UV.y - Which), UV.x - 0.5) * 2.0 * 212.0 / 204.0;
	float Out = length(At);
	// 0 at a blade, 1 where the next one comes: the picture of a blade fades out behind it.
	float Behind = frac((Turned - atan2(At.x, At.y) / 6.2831853) * 5.0);
	float Smear = max((1.0 - Behind) * (1.0 - Behind), smoothstep(0.90, 1.0, Behind));
	float Tips = smoothstep(0.88, 0.91, Out) * (1.0 - smoothstep(0.96, 0.99, Out));
	float3 Paint = lerp(lerp(float3(0.27, 0.28, 0.29), float3(0.035, 0.038, 0.042), Smear), float3(0.60, 0.34, 0.05), Tips * (0.35 + 0.50 * Smear));
	float Thin = (0.15 + 0.50 * Smear + 0.10 * Tips) * smoothstep(0.10, 0.24, Out) * (1.0 - smoothstep(0.96, 1.0, Out));
	return float4(Paint, Seen * (1.0 - pow(1.0 - Thin, clamp(1.0 / max(Facing, 0.05), 1.0, 3.0))));
}
// In a strip of 2500 by 100 cm: 9 m of trail in the climb, 25 m and four times as broad over the land.
float Behind = (UV.x - 2.0) * 2500.0;
float Along = saturate(Behind / lerp(900.0, 2500.0, Seen2));
float Half = lerp(1.5, 12.5, Along) * lerp(1.0, 4.0, Seen2);
return float4(0.86, 0.91, 0.96, Seen1 * lerp(0.12, 0.17, Seen2) * smoothstep(0.0, 72.0, Behind) * pow(1.0 - Along, 1.5) * (1.0 - smoothstep(0.0, 1.0, abs(UV.y - 0.5) * 100.0 / Half)));)"),
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Seen1"), Seen(0) }, { TEXT("Seen2"), Seen(1) }, { TEXT("Seen3"), Seen(2) }, { TEXT("Seen4"), Seen(3) },
				{ TEXT("Turned1"), Turned(0) }, { TEXT("Turned2"), Turned(1) }, { TEXT("Turned3"), Turned(2) }, { TEXT("Turned4"), Turned(3) },
				{ TEXT("Ray"), Graph.CameraRelativePosition() }, { TEXT("Shaft"), Graph.LocalToWorldVector(Graph.Mask(Graph.Color(FLinearColor(1.f, 0.f, 0.f)), true, true, true)) }, { TEXT("Face"), Graph.VertexNormal() } }, 4);
		Graph.Output(Graph.Mask(Look, true, true, true), MP_EmissiveColor);
		Graph.Output(Graph.Mask(Look, false, false, false, true), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * M_DepartureCloud: the cloud the opening of a match flies into, and the land comes out of again. It covers the whole
	 * screen, under the HUD. Cover is how much of the picture it takes (0 to 1, about as much as it says): it grows out of its
	 * thickest puffs, from the edges inward, and is torn open the same way, so it never fades like a curtain; its rim thins out
	 * over most of the puffs' depth, or it looks cut out of paper. Only the last thin places close evenly, over the last of
	 * Cover: shut by its puffs alone it was wholly white from three quarters on, for more than a second. Distance is how far
	 * off it is: as that falls, the puffs grow past the eye. The first of it, the farthest off, are only large, thin veils, and the
	 * puffs gather in them: drawn as fine as they are at that distance they were white blots on a lens. Shut, it has the light
	 * and shade of a cloud's inside, or nothing could be seen moving in it. Everything is worked out in one piece, where the
	 * texture's coordinates keep their full precision on phones.
	 */
	UMaterial* MakeDepartureCloudMaterial(UTexture2D* Puffs)
	{
		UMaterial* const Material = Puffs ? IronveilMapMaterials::New(SheetsRoot, TEXT("M_DepartureCloud")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->MaterialDomain = MD_UI;
		Material->BlendMode = BLEND_Translucent;
		FIronveilMaterialGraph Graph(*Material);
		const FPin Look = Graph.Custom(TEXT(R"(
float2 At = float2((UV.x - 0.5) * 2.2, UV.y - 0.5);
float Off = max(Distance, 0.01);
float First = saturate((Off - 1.6) / 1.3);
float Near = Puffs.SampleBias(PuffsSampler, float2(At.x * 0.88 - At.y * 0.48, At.x * 0.48 + At.y * 0.88) * 0.50 * Off + float2(0.13, 0.41), 3.0 * First).r;
float Far = Puffs.SampleBias(PuffsSampler, float2(At.x * 0.61 + At.y * 0.79, At.y * 0.61 - At.x * 0.79) * 1.25 * pow(Off, 0.7) + float2(0.41, 0.7), 3.0 * First).g;
float Shreds = Puffs.SampleBias(PuffsSampler, float2(At.x * 0.31 - At.y * 0.95, At.x * 0.95 + At.y * 0.31) * 4.0 * pow(Off, 0.85) + float2(0.3, 0.13), 5.0 * First).r;
float Thick = Near * 0.52 + Far * 0.36 + Shreds * 0.20 + (length(At) - 0.5) * 0.62;
float From = lerp(0.87 - 0.18 * First, -0.46, Cover);
float Clear = (1.0 - smoothstep(From, From + 0.80 + 0.50 * First, Thick)) * (1.0 - smoothstep(0.92, 1.0, Cover));
float Light = saturate(1.35 * (Near * 0.50 + Far * 0.35 + Shreds * 0.15));
return float4(lerp(float3(0.470, 0.540, 0.620), float3(0.950, 0.972, 0.985), Light), (1.0 - Clear) * saturate(Cover * 12.0) * (1.0 - 0.5 * First));)"),
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Puffs"), Graph.TextureObject(Puffs) }, { TEXT("Cover"), Graph.ScalarParameter(TEXT("Cover"), 0.f) },
				{ TEXT("Distance"), Graph.ScalarParameter(TEXT("Distance"), 1.f) } }, 4);
		Graph.Output(Graph.Mask(Look, true, true, true), MP_EmissiveColor);
		Graph.Output(Graph.Mask(Look, false, false, false, true), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeLook(const FSheet& Sheet, UMaterial* Master)
	{
		const FString Name = TEXT("MI_Items_") + Sheet.Name;
		UPackage* const Package = Master ? IronveilEditorAssets::MakeFreshPackage(SheetsRoot / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* const Look = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Look->SetParentEditorOnly(Master);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Color")), Sheet.Color);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Normal")), Sheet.Normal);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Mask")), Sheet.Mask);
		Look->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("GrainTiles")), FMath::RoundToFloat(Sheet.Side / GrainTile));
		Look->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Look) ? Look : nullptr;
	}

	struct FModel
	{
		FIronveilMeshBuilder Mesh = FIronveilMeshBuilder(2);
		int32 GlassTriangles = 0;
		/** Nothing of it is solid: it wears the clear material alone, and is too plain for farther levels. */
		bool bAllClear = false;
		TArray<TPair<FName, FVector3f>> Sockets;
	};

	/** A model as the modeller wrote it: see the head of Tools/ItemModeller.py for the layout. */
	bool ReadModel(const FString& File, FModel& Out)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *File) || Bytes.Num() < 24 || FMemory::Memcmp(Bytes.GetData(), "IVIM", 4) != 0)
		{
			return false;
		}
		FMemoryReader Reader(Bytes);
		Reader.Seek(4);
		int32 Version = 0;
		int32 Corners = 0;
		int32 Triangles = 0;
		int32 Glass = 0;
		int32 Sockets = 0;
		Reader << Version << Corners << Triangles << Glass << Sockets;
		constexpr int64 CornerSize = 12 * sizeof(float);
		constexpr int64 TriangleSize = 3 * sizeof(int32);
		constexpr int64 NameSize = 32;
		if (Version != 1 || Corners <= 0 || Triangles <= 0 || Glass < 0 || Glass > Triangles || Sockets < 0
			|| Reader.Tell() + Corners * CornerSize + Triangles * TriangleSize + Sockets * (NameSize + 3 * int64(sizeof(float))) != Reader.TotalSize())
		{
			return false;
		}
		Out.GlassTriangles = Glass;
		Out.bAllClear = Glass == Triangles;
		TArray<FVector3f> Places;
		Places.Reserve(Corners);
		for (int32 Corner = 0; Corner < Corners; ++Corner)
		{
			float Values[12];
			Reader.Serialize(Values, sizeof(Values));
			Places.Add(FVector3f(Values[0], Values[1], Values[2]));
			const int32 Vertex = Out.Mesh.AddVertex(Places.Last(), FVector3f(Values[3], Values[4], Values[5]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector), FLinearColor::White, FVector2f(Values[6], Values[7]));
			Out.Mesh.SetTangent(Vertex, FVector3f(Values[8], Values[9], Values[10]), Values[11]);
		}
		for (int32 Triangle = 0; Triangle < Triangles; ++Triangle)
		{
			int32 Corner[3];
			Reader.Serialize(Corner, sizeof(Corner));
			if (!Places.IsValidIndex(Corner[0]) || !Places.IsValidIndex(Corner[1]) || !Places.IsValidIndex(Corner[2]))
			{
				return false;
			}
			const FVector3f Facing = FVector3f::CrossProduct(Places[Corner[1]] - Places[Corner[0]], Places[Corner[2]] - Places[Corner[0]]);
			Out.Mesh.AddTriangle(Out.bAllClear || Triangle < Triangles - Glass ? 0 : 1, Corner[0], Corner[1], Corner[2], Facing);
		}
		for (int32 Socket = 0; Socket < Sockets; ++Socket)
		{
			ANSICHAR Name[NameSize + 1] = {};
			float Place[3];
			Reader.Serialize(Name, NameSize);
			Reader.Serialize(Place, sizeof(Place));
			Out.Sockets.Emplace(FName(ANSI_TO_TCHAR(Name)), FVector3f(Place[0], Place[1], Place[2]));
		}
		return !Reader.IsError();
	}

	bool SaveModel(const FString& Name, UMaterialInterface* Look, UMaterialInterface* Glass)
	{
		FModel Model;
		if (!ReadModel(SourceFolder() / Name + TEXT(".mesh"), Model))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Items: %s cannot be read."), *Name);
			return false;
		}
		TArray<UMaterialInterface*> Materials = { Model.bAllClear ? Glass : Look };
		if (Model.GlassTriangles > 0 && !Model.bAllClear)
		{
			Materials.Add(Glass);
		}
		UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(ModelsRoot / Name, { &Model.Mesh }, { ScreenSizes[0] }, Materials, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
		if (!Mesh)
		{
			return false;
		}
		for (const TPair<FName, FVector3f>& Place : Model.Sockets)
		{
			UStaticMeshSocket* const Socket = NewObject<UStaticMeshSocket>(Mesh);
			Socket->SocketName = Place.Key;
			Socket->RelativeLocation = FVector(Place.Value);
			Mesh->AddSocket(Socket);
		}
		// The engine's own reduction makes the farther levels.
		const int32 LevelCount = Model.bAllClear ? 1 : static_cast<int32>(UE_ARRAY_COUNT(Keep));
		Mesh->SetNumSourceModels(LevelCount);
		for (int32 LOD = 1; LOD < LevelCount; ++LOD)
		{
			FStaticMeshSourceModel& Source = Mesh->GetSourceModel(LOD);
			Source.BuildSettings = Mesh->GetSourceModel(0).BuildSettings;
			Source.ReductionSettings.TerminationCriterion = EStaticMeshReductionTerimationCriterion::Triangles;
			Source.ReductionSettings.PercentTriangles = Keep[LOD];
			Source.ScreenSize.Default = ScreenSizes[LOD];
		}
		Mesh->Build(/*bInSilent*/ true);
		Mesh->PostEditChange();
		const FBox3f Bounds = Model.Mesh.GetBounds();
		const FVector3f Size = Bounds.GetSize();
		UE_LOG(LogIronveilContent, Display, TEXT("Items|%s|%d, %d and %d triangles|%.1f x %.1f x %.1f cm|%d sockets"), *Name, Mesh->GetNumTriangles(0), Mesh->GetNumTriangles(1), Mesh->GetNumTriangles(2),
			Size.X, Size.Y, Size.Z, Mesh->Sockets.Num());
		return IronveilEditorAssets::SaveAsset(Mesh);
	}

	/** The drop's transport beyond its still models: what moves on it wears the same sheet, its inside has one of its own. */
	bool SaveAircraft(const FSheet& Sheet, UTexture2D* Grain)
	{
		FSheet Works = Sheet;
		Works.Name = TEXT("DropWorks");
		UMaterialInterface* const Look = MakeLook(Works, MakeSheetMaterial(TEXT("M_DropWorks"), Sheet, Grain, /*bOnBones*/ true));
		return IronveilDropAircraft::Build(SourceFolder(), Look, SaveTexture(TEXT("DropHold_color.png"), TEXT("T_Items_DropHold"), ESheetMap::Color));
	}

	/** <Sheet>.txt: the sheet's side in centimetres, then the models that wear it, a line each. */
	bool ReadSheets(TArray<FSheet>& Out)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(SourceFolder() / TEXT("*.txt")), true, false);
		Files.Sort();
		for (const FString& File : Files)
		{
			TArray<FString> Lines;
			if (!FFileHelper::LoadFileToStringArray(Lines, *(SourceFolder() / File)) || Lines.Num() < 2 || FCString::Atof(*Lines[0]) <= 0.f)
			{
				UE_LOG(LogIronveilContent, Error, TEXT("Items: %s cannot be read."), *File);
				return false;
			}
			FSheet& Sheet = Out.AddDefaulted_GetRef();
			Sheet.Name = FPaths::GetBaseFilename(File);
			Sheet.Side = FCString::Atof(*Lines[0]);
			for (int32 Line = 1; Line < Lines.Num(); ++Line)
			{
				if (!Lines[Line].IsEmpty())
				{
					Sheet.Models.Add(Lines[Line]);
				}
			}
		}
		return true;
	}
}

bool IronveilItemModels::Build(const FString& OnlySheet)
{
	using namespace IronveilItemModelsDetail;

	TArray<FSheet> Sheets;
	if (!ReadSheets(Sheets))
	{
		return false;
	}
	if (!OnlySheet.IsEmpty())
	{
		Sheets.RemoveAll([&OnlySheet](const FSheet& Sheet) { return Sheet.Name != OnlySheet; });
	}
	if (Sheets.Num() == 0)
	{
		UE_LOG(LogIronveilContent, Display, TEXT("Items: no sources in %s, the saved models stay."), *SourceFolder());
		return true;
	}
	for (FSheet& Sheet : Sheets)
	{
		Sheet.Color = SaveTexture(Sheet.Name + TEXT("_color.png"), TEXT("T_Items_") + Sheet.Name, ESheetMap::Color);
		Sheet.Normal = SaveTexture(Sheet.Name + TEXT("_normal.png"), TEXT("T_Items_") + Sheet.Name + TEXT("_N"), ESheetMap::Normal);
		Sheet.Mask = SaveTexture(Sheet.Name + TEXT("_mask.png"), TEXT("T_Items_") + Sheet.Name + TEXT("_M"), ESheetMap::Data);
	}
	UMaterial* Master = nullptr;
	UMaterial* Glass = nullptr;
	UTexture2D* Grain = nullptr;
	if (OnlySheet.IsEmpty())
	{
		Grain = SaveTexture(TEXT("Grain.png"), TEXT("T_Items_Grain"), ESheetMap::Data);
		Master = MakeSheetMaterial(TEXT("M_ItemSheet"), Sheets[0], Grain);
		Glass = MakeGlassMaterial();
	}
	else
	{
		Grain = LoadObject<UTexture2D>(nullptr, *(SheetsRoot / TEXT("T_Items_Grain.T_Items_Grain")));
		Master = LoadObject<UMaterial>(nullptr, *(SheetsRoot / TEXT("M_ItemSheet.M_ItemSheet")));
		Glass = LoadObject<UMaterial>(nullptr, *(SheetsRoot / TEXT("M_ItemGlass.M_ItemGlass")));
	}
	int32 Wanted = 0;
	int32 Saved = 0;
	for (const FSheet& Sheet : Sheets)
	{
		Wanted += Sheet.Models.Num();
		UMaterialInterface* const Look = Sheet.Color && Sheet.Normal && Sheet.Mask ? MakeLook(Sheet, Master) : nullptr;
		const bool bDrop = Sheet.Name == TEXT("Drop");
		UMaterial* const Clear = bDrop ? MakeBlurMaterial() : Glass;
		if (bDrop && !(MakeDepartureCloudMaterial(SaveTexture(TEXT("DropCloud.png"), TEXT("T_DropCloud"), ESheetMap::Data, /*bAlwaysWhole*/ true))
			&& IronveilDropCloudModel::Build(SaveTexture(TEXT("DropPuffs.png"), TEXT("T_DropPuffs"), ESheetMap::Data))))
		{
			return false;
		}
		for (const FString& Model : Sheet.Models)
		{
			Saved += Look && Clear && SaveModel(Model, Look, Clear) ? 1 : 0;
		}
		if (bDrop && !SaveAircraft(Sheet, Grain))
		{
			return false;
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Items: %d of %d models saved."), Saved, Wanted);
	return Saved == Wanted;
}
