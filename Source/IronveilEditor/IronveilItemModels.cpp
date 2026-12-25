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
	 * and a fine tiled grain over it all, which keeps a gun held to the eye from going soft. For the canopy (M_DropCloth)
	 * its cells too, filling from the middle of the wing outward: see UIronveilCanopyComponent::SetPacked.
	 */
	UMaterial* MakeSheetMaterial(const TCHAR* Name, const FSheet& Any, UTexture2D* Grain, bool bCanopy = false)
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
		FPin Paint = Graph.Mask(Painted, true, true, true);
		if (bCanopy)
		{
			// The sheet's mint cells, the only colour on it, dyed for the other teams: amber, coral or chalk (UIronveilCanopyComponent).
			Paint = Graph.Custom(
				TEXT("float High = max(C.r, max(C.g, C.b));")
				TEXT("float Dyed = saturate((High - min(C.r, min(C.g, C.b))) / max(High, 0.01) * 2.4 - 0.45);")
				TEXT("float3 Dye = Livery > 2.5 ? float3(1.0, 0.95, 0.82) : (Livery > 1.5 ? float3(1.0, 0.27, 0.19) : float3(1.0, 0.56, 0.12));")
				TEXT("return Livery < 0.5 ? C : lerp(C, Dye * High, Dyed);"),
				{ { TEXT("C"), Paint }, { TEXT("Livery"), Graph.CustomData(TEXT("Livery"), 1) } }, 3);
		}
		Graph.Output(Graph.Mul(Paint, Graph.Mul(Graph.ScalarParameter(TEXT("Shade"), 1.f), Graph.Add(Graph.Scalar(1.f), Graph.Mul(Uneven, Graph.Scalar(0.35f))))), MP_BaseColor);
		Graph.Output(FPin{ Mask.Expression, 2 }, MP_Metallic);
		// Never quite polished: below this the grain breaks a light close by into a sprinkle of white dots.
		Graph.Output(Graph.Saturate(Graph.Max(Graph.Add(FPin{ Painted.Expression, 4 }, Graph.Mul(Uneven, Graph.Scalar(0.2f))), Graph.Scalar(0.32f))), MP_Roughness);
		Graph.Output(FPin{ Mask.Expression, 1 }, MP_AmbientOcclusion);
		// Polymer and cloth are duller than the default, or black parts in the shade turn sky blue.
		Graph.Output(Graph.Scalar(0.35f), MP_Specular);
		Graph.Output(Graph.Custom(TEXT("return normalize(float3(Broad.xy + (Fine.xy * 2.0 - 1.0) * Much, Broad.z));"),
			{ { TEXT("Broad"), Normal }, { TEXT("Fine"), Graph.Mask(Fine, true, true) }, { TEXT("Much"), Graph.ScalarParameter(TEXT("GrainDepth"), 0.35f) } }, 3), MP_Normal);
		if (bCanopy)
		{
			// Packed, the wing hangs as a bag at the end of its lines, which stay where they are at the shoulders. Its tips
			// are 330 cm out and start to fill when its middle is half full.
			Graph.Output(Graph.LocalToWorldVector(Graph.Custom(
				TEXT("float Out = saturate(abs(P.y) / 330.0);")
				TEXT("float Fill = smoothstep(Out * 0.55, Out * 0.55 + 0.45, 1.0 - Packed);")
				TEXT("float Up = smoothstep(60.0, 200.0, P.z);")
				TEXT("float3 Bag = float3(P.x * lerp(1.0, 0.3, Up), P.y * lerp(1.0, 0.1, Up), lerp(P.z, 300.0 + (P.z - 300.0) * 0.5, Up));")
				TEXT("return (Bag - P) * (1.0 - Fill);"),
				{ { TEXT("P"), Graph.MeshPosition() }, { TEXT("Packed"), Graph.CustomData(TEXT("Packed"), 0) } }, 3)), MP_WorldPositionOffset);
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

	/** M_DropBlur: what the eye makes of a turning propeller, a faint disc with its painted tips as a ring. */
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
		// x: how far out from the hub, 1 at the blades' tips (212 cm of square to 204 cm of blade); y: the tips' ring.
		const FPin Spot = Graph.Custom(TEXT("float Out = length(UV - 0.5) * 2.0 * 212.0 / 204.0; return float2(Out, smoothstep(0.73, 0.76, Out) * (1.0 - smoothstep(0.83, 0.86, Out)));"),
			{ { TEXT("UV"), Graph.TexCoord(0) } }, 2);
		const FPin Tips = Graph.Mask(Spot, false, true);
		Graph.Output(Graph.Lerp(Graph.Color(FLinearColor(0.045f, 0.052f, 0.055f)), Graph.Color(FLinearColor(0.12f, 0.55f, 0.36f)), Tips), MP_EmissiveColor);
		Graph.Output(Graph.Custom(TEXT("return (0.17 + 0.14 * Tips) * smoothstep(0.12, 0.2, Out) * (1.0 - smoothstep(0.96, 1.0, Out));"),
			{ { TEXT("Out"), Graph.Mask(Spot, true, false) }, { TEXT("Tips"), Tips } }, 1), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/**
	 * M_DropCloud: torn wisps of cloud round the screen's edges, for the HUD to lay under itself; the middle, where the
	 * player falls, stays clear. Edge says how thick; Drift slides it as the view turns and the body falls. Three reads of
	 * one small picture at three sizes, drawn out the way they stream and sliding at two speeds, so that it never shows its
	 * tiles (as two broad soft ones it was a smear on the lens: drop review, 2026-12-25).
	 */
	UMaterial* MakeCloudMaterial(UTexture2D* Puffs)
	{
		UMaterial* const Material = Puffs ? IronveilMapMaterials::New(SheetsRoot, TEXT("M_DropCloud")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->MaterialDomain = MD_UI;
		Material->BlendMode = BLEND_Translucent;
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		// Twice as wide as high, like the screen. The layers slide by whole tiles as Drift goes from 0 to 1, so it never jumps.
		const FPin Drift = Graph.Custom(TEXT("return float2(X, Y);"), { { TEXT("X"), Graph.ScalarParameter(TEXT("DriftX"), 0.f) }, { TEXT("Y"), Graph.ScalarParameter(TEXT("DriftY"), 0.f) } }, 2);
		auto Read = [&](const TCHAR* Place) { return Graph.Texture(Puffs, Graph.Custom(Place, { { TEXT("UV"), UV }, { TEXT("Drift"), Drift } }, 2)); };
		const FPin Near = Read(TEXT("return UV * float2(1.1, 0.42) + Drift * 3.0;"));
		const FPin Far = Read(TEXT("return UV * float2(2.7, 0.95) + Drift * 2.0 + 0.37;"));
		const FPin Shreds = Read(TEXT("return UV * float2(5.9, 1.5) + Drift * 3.0 + float2(0.11, 0.6);"));
		Graph.Output(Graph.Color(FLinearColor(0.80f, 0.86f, 0.92f)), MP_EmissiveColor);
		Graph.Output(Graph.Custom(TEXT("float Rim = smoothstep(0.5, 1.15, length((UV - 0.5) * 2.0)); return Edge * Rim * 0.5 * smoothstep(0.22, 0.95, Near * 0.62 + Far * 0.38 + Shreds * 0.3 - 0.08);"),
			{ { TEXT("UV"), UV }, { TEXT("Near"), Graph.Mask(Near, true, false) }, { TEXT("Far"), Graph.Mask(Far, false, true) }, { TEXT("Shreds"), Graph.Mask(Shreds, true, false) },
				{ TEXT("Edge"), Graph.ScalarParameter(TEXT("Edge"), 0.f) } }, 1), MP_Opacity);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeLook(const FSheet& Sheet, UMaterial* Master, const TCHAR* Suffix = TEXT(""))
	{
		const FString Name = TEXT("MI_Items_") + Sheet.Name + Suffix;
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
	if (OnlySheet.IsEmpty())
	{
		Master = MakeSheetMaterial(TEXT("M_ItemSheet"), Sheets[0], SaveTexture(TEXT("Grain.png"), TEXT("T_Items_Grain"), ESheetMap::Data));
		Glass = MakeGlassMaterial();
	}
	else
	{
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
		if (bDrop && !MakeCloudMaterial(SaveTexture(TEXT("DropCloud.png"), TEXT("T_DropCloud"), ESheetMap::Data)))
		{
			return false;
		}
		UMaterialInterface* const Cloth = bDrop ? MakeLook(Sheet, MakeSheetMaterial(TEXT("M_DropCloth"), Sheet, LoadObject<UTexture2D>(nullptr, *(SheetsRoot / TEXT("T_Items_Grain.T_Items_Grain"))), /*bCanopy*/ true), TEXT("_Cloth")) : nullptr;
		for (const FString& Model : Sheet.Models)
		{
			UMaterialInterface* const Worn = Model == TEXT("SM_Drop_Canopy") ? Cloth : Look;
			Saved += Worn && Clear && SaveModel(Model, Worn, Clear) ? 1 : 0;
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Items: %d of %d models saved."), Saved, Wanted);
	return Saved == Wanted;
}
