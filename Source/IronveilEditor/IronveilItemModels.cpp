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

	UTexture2D* SaveTexture(const FString& File, const FString& Name, ESheetMap Map)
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
		Graph.Output(Graph.Mul(Paint, Graph.Mul(Graph.ScalarParameter(TEXT("Shade"), 1.f), Graph.Add(Graph.Scalar(1.f), Graph.Mul(Uneven, Graph.Scalar(0.35f))))), MP_BaseColor);
		Graph.Output(FPin{ Mask.Expression, 2 }, MP_Metallic);
		// Never quite polished: below this the grain breaks a light close by into a sprinkle of white dots.
		Graph.Output(Graph.Saturate(Graph.Max(Graph.Add(FPin{ Painted.Expression, 4 }, Graph.Mul(Uneven, Graph.Scalar(0.2f))), Graph.Scalar(0.32f))), MP_Roughness);
		Graph.Output(FPin{ Mask.Expression, 1 }, MP_AmbientOcclusion);
		// Polymer and cloth are duller than the default, or black parts in the shade turn sky blue.
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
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
	 * the eye makes of the turning propellers, a thin disc with five blades smeared round in it and a trace of their painted
	 * tips; which of the four is told by the whole turns of the texture's other axis. 2: the trail a wing tip leaves,
	 * thinning out behind it. The game says how much there is to see of each, and how far each propeller has turned.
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
if (UV.x < 1.5)
{
	float Which = floor(UV.y);
	float Seen = Which < 0.5 ? Seen1 : Which < 1.5 ? Seen2 : Which < 2.5 ? Seen3 : Seen4;
	float Turned = Which < 0.5 ? Turned1 : Which < 1.5 ? Turned2 : Which < 2.5 ? Turned3 : Turned4;
	// To the right and up from the hub, 1 at the blades' tips.
	float2 At = float2(0.5 - (UV.y - Which), UV.x - 0.5) * 2.0 * 212.0 / 204.0;
	float Out = length(At);
	// 0 at a blade, 1 where the next one comes: the picture of a blade fades out behind it.
	float Behind = frac((Turned - atan2(At.x, At.y) / 6.2831853) * 5.0);
	float Smear = max((1.0 - Behind) * (1.0 - Behind), smoothstep(0.90, 1.0, Behind));
	float Tips = smoothstep(0.90, 0.93, Out) * (1.0 - smoothstep(0.96, 0.99, Out));
	float3 Paint = lerp(lerp(float3(0.150, 0.155, 0.160), float3(0.045, 0.049, 0.053), Smear), float3(0.42, 0.26, 0.06), Tips * (0.10 + 0.65 * Smear));
	return float4(Paint, Seen * (0.13 + 0.42 * Smear + 0.02 * Tips) * smoothstep(0.10, 0.24, Out) * (1.0 - smoothstep(0.96, 1.0, Out)));
}
float Along = UV.x - 2.0;
return float4(0.86, 0.91, 0.96, Seen1 * 0.40 * smoothstep(0.0, 0.03, Along) * pow(saturate(1.0 - Along), 1.5) * (1.0 - smoothstep(0.15, 1.0, abs(UV.y - 0.5) * 2.0)));)"),
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Seen1"), Seen(0) }, { TEXT("Seen2"), Seen(1) }, { TEXT("Seen3"), Seen(2) }, { TEXT("Seen4"), Seen(3) },
				{ TEXT("Turned1"), Turned(0) }, { TEXT("Turned2"), Turned(1) }, { TEXT("Turned3"), Turned(2) }, { TEXT("Turned4"), Turned(3) } }, 4);
		Graph.Output(Graph.Mask(Look, true, true, true), MP_EmissiveColor);
		Graph.Output(Graph.Mask(Look, false, false, false, true), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * M_DepartureCloud: the cloud the opening of a match flies into, and the land comes out of again. It covers the whole
	 * screen, under the HUD. Cover is how much of the picture it takes (0 to 1): it grows out of its thickest puffs, from the
	 * edges inward, and is torn open the same way, so it never fades like a curtain. Distance is how far off it is: as that
	 * falls, the puffs grow past the eye. Shut, it still has light and shade in it, and stays alive. Everything is worked out
	 * in one piece, where the texture's coordinates keep their full precision on phones.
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
float Near = Puffs.Sample(PuffsSampler, float2(At.x * 0.88 - At.y * 0.48, At.x * 0.48 + At.y * 0.88) * 0.74 * Off + float2(0.13, 0.41)).r;
float Far = Puffs.Sample(PuffsSampler, float2(At.x * 0.61 + At.y * 0.79, At.y * 0.61 - At.x * 0.79) * 1.7 * pow(Off, 0.7) + float2(0.41, 0.7)).g;
float Shreds = Puffs.Sample(PuffsSampler, float2(At.x * 0.31 - At.y * 0.95, At.x * 0.95 + At.y * 0.31) * 4.6 * pow(Off, 0.85) + float2(0.3, 0.13)).r;
float Thick = Near * 0.52 + Far * 0.36 + Shreds * 0.20 + (length(At) - 0.5) * 0.35;
float From = lerp(1.15, -0.62, Cover);
float Clear = (1.0 - smoothstep(From, From + 0.46, Thick)) * (1.0 - 0.55 * Cover * Cover);
float Light = saturate(0.62 + 0.38 * 1.25 * (Near * 0.5 + Far * 0.3 + Shreds * 0.2));
return float4(lerp(float3(0.604, 0.711, 0.828), float3(0.923, 0.956, 0.977), Light), (1.0 - Clear) * saturate(Cover * 12.0));)"),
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
		if (bDrop && !(MakeDepartureCloudMaterial(SaveTexture(TEXT("DropCloud.png"), TEXT("T_DropCloud"), ESheetMap::Data))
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
