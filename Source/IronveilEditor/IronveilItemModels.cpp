#include "IronveilItemModels.h"

#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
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
	 * and a fine tiled grain over it all, which keeps a gun held to the eye from going soft.
	 */
	UMaterial* MakeSheetMaterial(const FSheet& Any, UTexture2D* Grain)
	{
		UMaterial* const Material = Any.Color && Any.Normal && Any.Mask && Grain ? IronveilMapMaterials::New(SheetsRoot, TEXT("M_ItemSheet")) : nullptr;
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
		Graph.Output(Graph.Mul(Graph.Mask(Painted, true, true, true), Graph.Mul(Graph.ScalarParameter(TEXT("Shade"), 1.f), Graph.Add(Graph.Scalar(1.f), Graph.Mul(Uneven, Graph.Scalar(0.35f))))), MP_BaseColor);
		Graph.Output(FPin{ Mask.Expression, 2 }, MP_Metallic);
		// Never quite polished: below this the grain breaks a light close by into a sprinkle of white dots.
		Graph.Output(Graph.Saturate(Graph.Max(Graph.Add(FPin{ Painted.Expression, 4 }, Graph.Mul(Uneven, Graph.Scalar(0.2f))), Graph.Scalar(0.32f))), MP_Roughness);
		Graph.Output(FPin{ Mask.Expression, 1 }, MP_AmbientOcclusion);
		// Polymer and cloth are duller than the default, or black parts in the shade turn sky blue.
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
		Graph.Output(Graph.Custom(TEXT("return normalize(float3(Broad.xy + (Fine.xy * 2.0 - 1.0) * Much, Broad.z));"),
			{ { TEXT("Broad"), Normal }, { TEXT("Fine"), Graph.Mask(Fine, true, true) }, { TEXT("Much"), Graph.ScalarParameter(TEXT("GrainDepth"), 0.35f) } }, 3), MP_Normal);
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
			Out.Mesh.AddTriangle(Triangle < Triangles - Glass ? 0 : 1, Corner[0], Corner[1], Corner[2], Facing);
		}
		for (int32 Socket = 0; Socket < Sockets; ++Socket)
		{
			ANSICHAR Name[NameSize + 1] = {};
			float Place[3];
			Reader.Serialize(Name, NameSize);
			Reader.Serialize(Place, sizeof(Place));
			Out.Sockets.Emplace(FName(ANSI_TO_TCHAR(Name)), FVector3f(Place[0], Place[1], Place[2]));
		}
		Out.GlassTriangles = Glass;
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
		TArray<UMaterialInterface*> Materials = { Look };
		if (Model.GlassTriangles > 0)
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
		Mesh->SetNumSourceModels(UE_ARRAY_COUNT(Keep));
		for (int32 LOD = 1; LOD < UE_ARRAY_COUNT(Keep); ++LOD)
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

bool IronveilItemModels::Build()
{
	using namespace IronveilItemModelsDetail;

	TArray<FSheet> Sheets;
	if (!ReadSheets(Sheets))
	{
		return false;
	}
	if (Sheets.Num() == 0)
	{
		UE_LOG(LogIronveilContent, Display, TEXT("Items: no sources in %s, the saved models stay."), *SourceFolder());
		return true;
	}
	UTexture2D* const Grain = SaveTexture(TEXT("Grain.png"), TEXT("T_Items_Grain"), ESheetMap::Data);
	for (FSheet& Sheet : Sheets)
	{
		Sheet.Color = SaveTexture(Sheet.Name + TEXT("_color.png"), TEXT("T_Items_") + Sheet.Name, ESheetMap::Color);
		Sheet.Normal = SaveTexture(Sheet.Name + TEXT("_normal.png"), TEXT("T_Items_") + Sheet.Name + TEXT("_N"), ESheetMap::Normal);
		Sheet.Mask = SaveTexture(Sheet.Name + TEXT("_mask.png"), TEXT("T_Items_") + Sheet.Name + TEXT("_M"), ESheetMap::Data);
	}
	UMaterial* const Master = MakeSheetMaterial(Sheets[0], Grain);
	UMaterial* const Glass = MakeGlassMaterial();
	int32 Wanted = 0;
	int32 Saved = 0;
	for (const FSheet& Sheet : Sheets)
	{
		Wanted += Sheet.Models.Num();
		UMaterialInterface* const Look = Sheet.Color && Sheet.Normal && Sheet.Mask ? MakeLook(Sheet, Master) : nullptr;
		for (const FString& Model : Sheet.Models)
		{
			Saved += Look && Glass && SaveModel(Model, Look, Glass) ? 1 : 0;
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Items: %d of %d models saved."), Saved, Wanted);
	return Saved == Wanted;
}
