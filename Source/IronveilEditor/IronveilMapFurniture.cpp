#include "IronveilMapFurniture.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "IMeshReductionInterfaces.h"
#include "IMeshReductionManagerModule.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshReductionSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "OverlappingCorners.h"
#include "Serialization/MemoryReader.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "UObject/Package.h"

// A named namespace: the editor module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilMapFurnitureDetail
{
	using FPin = FIronveilMaterialPin;

	constexpr int32 SheetCount = 2;
	const TCHAR* const SheetNames[SheetCount] = { TEXT("Home"), TEXT("Work") };
	constexpr int32 LODCount = 3;
	/** The share of a piece's near triangles its middle and far levels keep. */
	constexpr float Keep[LODCount] = { 1.f, 0.36f, 0.12f };
	/** Raise it when the import below changes, so saved pieces are made again. */
	constexpr int32 ImportVersion = 2;

	FString ArtFolder() { return IronveilMapArt::ArtRoot / TEXT("Furniture"); }

	/** Triangles with their corners shared, as the reducer and the tangents want them. */
	struct FSoup
	{
		TArray<FVector3f> Positions;
		TArray<FVector3f> Normals;
		TArray<FVector2f> UVs;
		TArray<FVector3f> Tangents;
		TArray<float> Signs;
		TArray<int32> Indices;

		int32 NumTriangles() const { return Indices.Num() / 3; }
	};

	struct FPiece
	{
		FSoup LODs[LODCount];
		int32 Sheet = 0;
		FBox3f Bounds = FBox3f(ForceInit);
	};

	TMap<FName, FPiece> Pieces;
	UMaterialInterface* SheetLooks[SheetCount] = {};
	UMaterialInterface* FloorLook = nullptr;
	bool bBuilt = false;

	// -------------------------------------------------------------------------------------------------------------------
	// Meshes.

	void ComputeTangents(FSoup& Mesh)
	{
		TArray<FVector3f> AlongV;
		Mesh.Tangents.Init(FVector3f::ZeroVector, Mesh.Positions.Num());
		AlongV.Init(FVector3f::ZeroVector, Mesh.Positions.Num());
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32* Corner = &Mesh.Indices[Triangle * 3];
			const FVector3f E1 = Mesh.Positions[Corner[1]] - Mesh.Positions[Corner[0]];
			const FVector3f E2 = Mesh.Positions[Corner[2]] - Mesh.Positions[Corner[0]];
			const FVector2f D1 = Mesh.UVs[Corner[1]] - Mesh.UVs[Corner[0]];
			const FVector2f D2 = Mesh.UVs[Corner[2]] - Mesh.UVs[Corner[0]];
			const float Area = FVector2f::CrossProduct(D1, D2);
			if (FMath::Abs(Area) < 1.e-12f)
			{
				continue;
			}
			const float Weight = FVector3f::CrossProduct(E1, E2).Size();
			const FVector3f U = ((E1 * D2.Y - E2 * D1.Y) / Area).GetSafeNormal() * Weight;
			const FVector3f V = ((E2 * D1.X - E1 * D2.X) / Area).GetSafeNormal() * Weight;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Mesh.Tangents[Corner[Index]] += U;
				AlongV[Corner[Index]] += V;
			}
		}
		Mesh.Signs.Init(1.f, Mesh.Positions.Num());
		for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
		{
			const FVector3f& Normal = Mesh.Normals[Index];
			const FVector3f Square = Mesh.Tangents[Index] - Normal * FVector3f::DotProduct(Mesh.Tangents[Index], Normal);
			const FVector3f Helper = FMath::Abs(Normal.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector;
			Mesh.Tangents[Index] = Square.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::CrossProduct(Helper, Normal).GetSafeNormal());
			Mesh.Signs[Index] = FVector3f::DotProduct(FVector3f::CrossProduct(Normal, Mesh.Tangents[Index]), AlongV[Index]) < 0.f ? -1.f : 1.f;
		}
	}

	FSoup FromDescription(const FMeshDescription& Description)
	{
		const FStaticMeshConstAttributes Attributes(Description);
		TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesConstRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesConstRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		FSoup Out;
		TMap<FVertexInstanceID, int32> Known;
		for (const FTriangleID Triangle : Description.Triangles().GetElementIDs())
		{
			for (const FVertexInstanceID Instance : Description.GetTriangleVertexInstances(Triangle))
			{
				int32& Index = Known.FindOrAdd(Instance, INDEX_NONE);
				if (Index == INDEX_NONE)
				{
					Index = Out.Positions.Add(Positions[Description.GetVertexInstanceVertex(Instance)]);
					Out.Normals.Add(Normals[Instance].GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector));
					Out.UVs.Add(UVs.Get(Instance, 0));
				}
				Out.Indices.Add(Index);
			}
		}
		return Out;
	}

	/** The mesh at about Target triangles, by the engine's own reducer (the one its automatic LODs use). */
	FSoup Reduce(const FSoup& Mesh, int32 Target)
	{
		IMeshReduction* const Reducer = FModuleManager::Get().LoadModuleChecked<IMeshReductionManagerModule>("MeshReductionInterface").GetStaticMeshReductionInterface();
		if (Mesh.NumTriangles() <= Target || !Reducer || !Reducer->IsSupported())
		{
			return Mesh;
		}
		FMeshDescription Full;
		{
			FStaticMeshAttributes Attributes(Full);
			Attributes.Register();
			TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
			TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			TMap<FVector3f, FVertexID> Places;
			TArray<FVertexInstanceID> Instances;
			for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
			{
				FVertexID& Spot = Places.FindOrAdd(Mesh.Positions[Index], FVertexID(INDEX_NONE));
				if (Spot == INDEX_NONE)
				{
					Spot = Full.CreateVertex();
					Positions[Spot] = Mesh.Positions[Index];
				}
				const FVertexInstanceID Instance = Full.CreateVertexInstance(Spot);
				Normals[Instance] = Mesh.Normals[Index];
				Colors[Instance] = FVector4f(1.f, 1.f, 1.f, 1.f);
				UVs.Set(Instance, 0, Mesh.UVs[Index]);
				Instances.Add(Instance);
			}
			const FPolygonGroupID Group = Full.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Section0");
			for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
			{
				const FVertexInstanceID Corners[3] = { Instances[Mesh.Indices[Triangle * 3]], Instances[Mesh.Indices[Triangle * 3 + 1]], Instances[Mesh.Indices[Triangle * 3 + 2]] };
				const FVertexID A = Full.GetVertexInstanceVertex(Corners[0]);
				const FVertexID B = Full.GetVertexInstanceVertex(Corners[1]);
				const FVertexID C = Full.GetVertexInstanceVertex(Corners[2]);
				if (A != B && B != C && C != A)
				{
					Full.CreateTriangle(Group, Corners);
				}
			}
		}
		FMeshDescription Small;
		FStaticMeshAttributes(Small).Register();
		FOverlappingCorners Corners;
		FStaticMeshOperations::FindOverlappingCorners(Corners, Full, UE_THRESH_POINTS_ARE_SAME);
		FMeshReductionSettings Settings;
		Settings.PercentTriangles = static_cast<float>(Target) / Mesh.NumTriangles();
		Settings.TerminationCriterion = EStaticMeshReductionTerimationCriterion::Triangles;
		float Deviation = 0.f;
		Reducer->ReduceMeshDescription(Small, Deviation, Full, Corners, Settings);
		return FromDescription(Small);
	}

	/** Adds a mesh to a builder, moved by Transform and coloured by ShadeAt(position in the piece, normal in the piece). */
	void Lay(FIronveilMeshBuilder& Out, int32 Section, const FSoup& Mesh, const FTransform3f& Transform, TFunctionRef<FLinearColor(const FVector3f&, const FVector3f&)> ShadeAt)
	{
		const int32 First = Out.NumVertices();
		for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
		{
			const FLinearColor Shade = ShadeAt(Mesh.Positions[Index], Mesh.Normals[Index]);
			// The mesh stores vertex colours sRGB-encoded and the material reads the stored value as it is.
			const FLinearColor Stored(FMath::Pow(FMath::Clamp(Shade.R, 0.f, 1.f), 2.2f), FMath::Pow(FMath::Clamp(Shade.G, 0.f, 1.f), 2.2f), FMath::Pow(FMath::Clamp(Shade.B, 0.f, 1.f), 2.2f), Shade.A);
			const int32 Vertex = Out.AddVertex(Transform.TransformPosition(Mesh.Positions[Index]), Transform.TransformVectorNoScale(Mesh.Normals[Index]), Stored, Mesh.UVs[Index]);
			Out.SetTangent(Vertex, Transform.TransformVectorNoScale(Mesh.Tangents[Index]), Mesh.Signs[Index]);
		}
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32 A = Mesh.Indices[Triangle * 3];
			const int32 B = Mesh.Indices[Triangle * 3 + 1];
			const int32 C = Mesh.Indices[Triangle * 3 + 2];
			Out.AddTriangle(Section, First + A, First + B, First + C, Transform.TransformVectorNoScale(Mesh.Normals[A] + Mesh.Normals[B] + Mesh.Normals[C]));
		}
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Materials.

	UTexture2D* SaveSheet(const FString& File, const FString& Name, bool bNormal)
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*File, Image) || Image.SizeX <= 0)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Furniture: %s cannot be read."), *File);
			return nullptr;
		}
		// The bytes as they stand: a colour's are sRGB already, its alpha and a normal map's are plain numbers.
		Image.GammaSpace = bNormal ? EGammaSpace::Linear : EGammaSpace::sRGB;
		FImage Bytes;
		Image.CopyTo(Bytes, ERawImageFormat::BGRA8, Image.GammaSpace);
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(ArtFolder() / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Bytes.SizeX, Bytes.SizeY, 1, 1, TSF_BGRA8, Bytes.RawData.GetData());
		Texture->SRGB = !bNormal;
		Texture->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
		Texture->LODGroup = bNormal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/**
	 * M_FN_Sheet: a sheet's colour times the vertex's shade, its roughness in the colour's alpha. The rooms' own light is
	 * added as M_BD_Wall adds it to their walls, and a lamp's shade (vertex alpha under 1) glows.
	 */
	UMaterial* MakeSheetMaterial(UTexture2D* Color, UTexture2D* Normal)
	{
		UMaterial* const Material = IronveilMapMaterials::New(ArtFolder(), TEXT("M_FN_Sheet"));
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Painted = Graph.TextureParameter(TEXT("Color"), Color, UV);
		const FPin Vertex = Graph.VertexColor();
		const FPin Shaded = Graph.Mul(Graph.Mask(Painted, true, true, true), Graph.Mask(Vertex, true, true, true));
		Graph.Output(Shaded, MP_BaseColor);
		const FPin Glow = Graph.OneMinus(FPin{ Vertex.Expression, 4 });
		Graph.Output(Graph.Mul(Shaded, Graph.Add(Graph.Color(FLinearColor(0.13f, 0.108f, 0.078f)), Graph.Mul(Glow, Graph.Color(FLinearColor(1.5f, 1.05f, 0.6f))))), MP_EmissiveColor);
		// Kept dull: indoors the only thing a gloss finds to mirror is the open sky, and edges in deep shade shone white.
		Graph.Output(Graph.Max(FPin{ Painted.Expression, 4 }, Graph.Scalar(0.42f)), MP_Roughness);
		Graph.Output(Graph.Scalar(0.26f), MP_Specular);
		Graph.Output(Graph.TextureParameter(TEXT("Normal"), Normal, UV, true), MP_Normal);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	/** M_FN_Floor: darkens the floor it lies on: the shadow under a piece, and dirt broken up by the walls' wear texture. */
	UMaterialInterface* MakeFloorMaterial()
	{
		UTexture2D* const Wear = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s/Photo/T_BD_WallWear.T_BD_WallWear"), *IronveilMapArt::ArtRoot));
		UMaterial* const Material = Wear ? IronveilMapMaterials::New(ArtFolder(), TEXT("M_FN_Floor")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Modulate;
		Material->SetShadingModel(MSM_Unlit);
		FIronveilMaterialGraph Graph(*Material);
		const FPin Vertex = Graph.VertexColor();
		const FPin Blotches = Graph.Texture(Wear, Graph.TexCoord(0));
		const FPin Seen = Graph.Custom(TEXT("float broken = saturate(0.35 + (Chips - 0.35) * 1.3 + (sqrt(Fields) - 0.4) * 0.5);\n"
			"float much = Much * Much * (3.0 - 2.0 * Much) * lerp(1.0, broken, Broken);\n"
			"return lerp(float3(1.0, 1.0, 1.0), Tint, saturate(much));"),
			{ { TEXT("Much"), FPin{ Vertex.Expression, 4 } }, { TEXT("Tint"), Graph.Mask(Vertex, true, true, true) }, { TEXT("Chips"), FPin{ Blotches.Expression, 3 } },
				{ TEXT("Fields"), FPin{ Blotches.Expression, 1 } }, { TEXT("Broken"), Graph.Mask(Graph.TexCoord(1), true, false) } }, 3);
		Graph.Output(Seen, MP_EmissiveColor);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	// -------------------------------------------------------------------------------------------------------------------
	// The pieces.

	FString SourceFile(int32 Sheet, const TCHAR* Ending)
	{
		return FPaths::ProjectDir() / TEXT("Local/Sources/Made/furniture") / FString(SheetNames[Sheet]).ToLower() + Ending;
	}

	/** What a sheet's saved assets were made from, so an unchanged one is not imported again. */
	FString RecipeOf(int32 Sheet)
	{
		FString Out = FString::Printf(TEXT("v%d"), ImportVersion);
		for (const TCHAR* Ending : { TEXT(".bin"), TEXT("_color.png"), TEXT("_normal.png") })
		{
			const FString File = SourceFile(Sheet, Ending);
			Out += FString::Printf(TEXT("|%lld %s"), IFileManager::Get().FileSize(*File), *IFileManager::Get().GetTimeStamp(*File).ToString());
		}
		return Out;
	}

	FString RecipeFile(int32 Sheet) { return FPaths::ProjectDir() / TEXT("Local/Sources/Imported/Furniture_") + SheetNames[Sheet] + TEXT(".txt"); }

	template <typename T>
	T* LoadSaved(const FString& Name)
	{
		return FPackageName::DoesPackageExist(ArtFolder() / Name) ? LoadObject<T>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *ArtFolder(), *Name, *Name)) : nullptr;
	}

	/** A piece as it was made: how many triangles it is worth from close by. */
	struct FSource
	{
		FName Name;
		FSoup Mesh;
		int32 Target = 0;
	};

	/** The pieces Tools/BuildFurniture.py wrote: see its docstring for the layout. */
	bool ReadPieces(const FString& File, TArray<FSource>& Out)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *File) || Bytes.Num() < 12 || FMemory::Memcmp(Bytes.GetData(), "FURN", 4) != 0)
		{
			return false;
		}
		FMemoryReader Reader(Bytes);
		Reader.Seek(4);
		int32 Version = 0;
		int32 Count = 0;
		Reader << Version << Count;
		for (int32 Index = 0; Index < Count && Version == 1 && !Reader.IsError(); ++Index)
		{
			int32 Length = 0;
			Reader << Length;
			if (Length <= 0 || Length > 64)
			{
				return false;
			}
			ANSICHAR Text[65] = {};
			Reader.Serialize(Text, Length);
			int32 Target = 0;
			int32 Vertices = 0;
			int32 Triangles = 0;
			Reader << Target << Vertices << Triangles;
			if (Vertices < 0 || Triangles < 0 || Reader.Tell() + int64(Vertices) * 32 + int64(Triangles) * 12 > Reader.TotalSize())
			{
				return false;
			}
			FSource& Source = Out.AddDefaulted_GetRef();
			Source.Name = FName(ANSI_TO_TCHAR(Text));
			Source.Target = Target;
			FSoup& Mesh = Source.Mesh;
			for (int32 Vertex = 0; Vertex < Vertices; ++Vertex)
			{
				float Values[8];
				Reader.Serialize(Values, sizeof(Values));
				Mesh.Positions.Add(FVector3f(Values[0], Values[1], Values[2]));
				Mesh.Normals.Add(FVector3f(Values[3], Values[4], Values[5]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector));
				Mesh.UVs.Add(FVector2f(Values[6], Values[7]));
			}
			Mesh.Indices.SetNumUninitialized(Triangles * 3);
			Reader.Serialize(Mesh.Indices.GetData(), Mesh.Indices.Num() * sizeof(int32));
			for (const int32 Corner : Mesh.Indices)
			{
				if (!Mesh.Positions.IsValidIndex(Corner))
				{
					return false;
				}
			}
		}
		return Version == 1 && !Reader.IsError() && Out.Num() == Count;
	}

	bool ImportSheet(int32 Sheet, UMaterial*& Master)
	{
		const FString SheetName = SheetNames[Sheet];
		UTexture2D* const Color = SaveSheet(SourceFile(Sheet, TEXT("_color.png")), TEXT("T_FN_") + SheetName, false);
		UTexture2D* const Normal = SaveSheet(SourceFile(Sheet, TEXT("_normal.png")), TEXT("T_FN_") + SheetName + TEXT("Normal"), true);
		TArray<FSource> Read;
		if (!Color || !Normal || !ReadPieces(SourceFile(Sheet, TEXT(".bin")), Read))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Furniture: the %s sheet cannot be imported."), *SheetName);
			return false;
		}
		Master = Master ? Master : MakeSheetMaterial(Color, Normal);
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(ArtFolder() / TEXT("MI_FN_") + SheetName, FPackageName::GetAssetPackageExtension());
		if (!Master || !Package)
		{
			return false;
		}
		UMaterialInstanceConstant* const Look = NewObject<UMaterialInstanceConstant>(Package, *(TEXT("MI_FN_") + SheetName), RF_Public | RF_Standalone);
		Look->SetParentEditorOnly(Master);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Color")), Color);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Normal")), Normal);
		Look->PostEditChange();
		if (!IronveilEditorAssets::SaveAsset(Look))
		{
			return false;
		}
		int32 Triangles = 0;
		for (const FSource& Each : Read)
		{
			TArray<FIronveilMeshBuilder> LODs;
			FSoup Finer = Each.Mesh;
			for (int32 LOD = 0; LOD < LODCount; ++LOD)
			{
				Finer = Reduce(Finer, FMath::Max(FMath::RoundToInt(Each.Target * Keep[LOD]), 12));
				ComputeTangents(Finer);
				Lay(LODs.Emplace_GetRef(1), 0, Finer, FTransform3f::Identity, [](const FVector3f&, const FVector3f&) { return FLinearColor::White; });
			}
			Triangles += LODs[0].NumTriangles();
			if (!IronveilMeshAssets::SaveStaticMesh(ArtFolder() / TEXT("SM_FN_") + Each.Name.ToString(), { &LODs[0], &LODs[1], &LODs[2] }, { 1.f, 0.35f, 0.12f }, { Look }, EIronveilMeshCollision::None,
				FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true))
			{
				return false;
			}
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Furniture|%s sheet|%d pieces|%d triangles near"), *SheetName, Read.Num(), Triangles);
		return FFileHelper::SaveStringToFile(RecipeOf(Sheet), *RecipeFile(Sheet));
	}

	bool Build()
	{
		bBuilt = true;
		bool bCurrent = true;
		bool bSources = true;
		for (int32 Sheet = 0; Sheet < SheetCount; ++Sheet)
		{
			FString Last;
			bSources &= FPaths::FileExists(SourceFile(Sheet, TEXT(".bin")));
			bCurrent &= FFileHelper::LoadFileToString(Last, *RecipeFile(Sheet)) && Last == RecipeOf(Sheet) && FPackageName::DoesPackageExist(ArtFolder() / TEXT("MI_FN_") + SheetNames[Sheet]);
		}
		if (bSources && !bCurrent)
		{
			// Both together: they share the material.
			UMaterial* Master = nullptr;
			for (int32 Sheet = 0; Sheet < SheetCount; ++Sheet)
			{
				if (!ImportSheet(Sheet, Master))
				{
					return false;
				}
			}
		}
		for (int32 Sheet = 0; Sheet < SheetCount; ++Sheet)
		{
			SheetLooks[Sheet] = LoadSaved<UMaterialInterface>(TEXT("MI_FN_") + FString(SheetNames[Sheet]));
		}
		FloorLook = MakeFloorMaterial();
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(FPackageName::LongPackageNameToFilename(ArtFolder()) / TEXT("SM_FN_*") + FPackageName::GetAssetPackageExtension()), true, false);
		for (const FString& File : Files)
		{
			const FString Name = FPaths::GetBaseFilename(File);
			UStaticMesh* const Mesh = LoadSaved<UStaticMesh>(Name);
			if (!Mesh || Mesh->GetNumSourceModels() < LODCount)
			{
				continue;
			}
			FPiece& Piece = Pieces.Add(FName(Name.RightChop(6)));
			Piece.Sheet = Mesh->GetMaterial(0) == SheetLooks[1] ? 1 : 0;
			for (int32 LOD = 0; LOD < LODCount; ++LOD)
			{
				if (const FMeshDescription* const Description = Mesh->GetMeshDescription(LOD))
				{
					Piece.LODs[LOD] = FromDescription(*Description);
					ComputeTangents(Piece.LODs[LOD]);
				}
			}
			for (const FVector3f& Position : Piece.LODs[0].Positions)
			{
				Piece.Bounds += Position;
			}
		}
		if (Pieces.IsEmpty() || !SheetLooks[0] || !SheetLooks[1] || !FloorLook)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Furniture: neither its sources (Tools/BuildFurniture.py) nor its saved pieces are here."));
			return false;
		}
		return true;
	}

	const FPiece* Find(const FString& Name)
	{
		if (!bBuilt)
		{
			Build();
		}
		const FPiece* const Piece = Pieces.Find(FName(Name));
		if (!Piece && !Pieces.IsEmpty())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Furniture: there is no piece called %s."), *Name);
		}
		return Piece;
	}

	/** The floor a box of a piece covers once turned (its corners' box; the turns are mostly quarter ones). */
	FBox2D Footprint(const FBox3f& Box, const FVector2D& At, float Yaw, float Scale)
	{
		FBox2D Out(ForceInit);
		const FTransform Turn(FRotator(0.f, Yaw, 0.f), FVector(At, 0.0), FVector(Scale));
		for (const FVector& Corner : { FVector(Box.Min.X, Box.Min.Y, 0.f), FVector(Box.Max.X, Box.Min.Y, 0.f), FVector(Box.Max.X, Box.Max.Y, 0.f), FVector(Box.Min.X, Box.Max.Y, 0.f) })
		{
			Out += FVector2D(Turn.TransformPosition(Corner));
		}
		return Out;
	}

	/** Cloth and small things: walked over or brushed past, never a wall. */
	bool IsSolid(const FBox3f& Box)
	{
		const FVector3f Size = Box.GetSize();
		return Size.Z >= 40.f && FMath::Min(Size.X, Size.Y) >= 20.f && Size.X * Size.Y >= 1100.f;
	}
}

UStaticMesh* IronveilMapFurniture::PieceMesh(const TCHAR* Piece)
{
	using namespace IronveilMapFurnitureDetail;
	return Find(Piece) ? LoadSaved<UStaticMesh>(FString(TEXT("SM_FN_")) + Piece) : nullptr;
}

UTexture2D* IronveilMapFurniture::SheetTexture(const TCHAR* File, const TCHAR* Asset, bool bNormal)
{
	using namespace IronveilMapFurnitureDetail;
	const FString Source = FPaths::ProjectDir() / TEXT("Local/Sources/Made/furniture") / File;
	return FPaths::FileExists(Source) ? SaveSheet(Source, Asset, bNormal) : LoadSaved<UTexture2D>(Asset);
}

float IronveilMapFurniture::YawTo(EWall Wall)
{
	switch (Wall)
	{
	case EWall::Front: return 180.f;
	case EWall::Left: return 90.f;
	case EWall::Right: return -90.f;
	default: return 0.f;
	}
}

IronveilMapFurniture::FRoomSet::FRoomSet(FIronveilMapKit& InKit, const FRoomSpace& InPlace, const FString& InName)
	: Kit(InKit)
	, Place(InPlace)
	, Name(InName)
{
}

FVector2D IronveilMapFurniture::FRoomSet::OnWall(EWall Wall, double Along, double Out) const
{
	switch (Wall)
	{
	case EWall::Front: return FVector2D(Along, Place.Inner.Min.Y + Out);
	case EWall::Left: return FVector2D(Place.Inner.Min.X + Out, Along);
	case EWall::Right: return FVector2D(Place.Inner.Max.X - Out, Along);
	default: return FVector2D(Along, Place.Inner.Max.Y - Out);
	}
}

bool IronveilMapFurniture::FRoomSet::IsOpen(const FBox2D& Floor, bool bTucked) const
{
	const FBox2D Room = Place.Inner.ExpandBy(1.0);
	if (!Room.IsInside(Floor.Min) || !Room.IsInside(Floor.Max) || !Place.IsClear(Floor))
	{
		return false;
	}
	// Pieces stand edge to edge; a finger's overlap is a moulding's or a turned corner's.
	return bTucked || !Solids.ContainsByPredicate([&Floor](const FBox2D& Other) { return Other.ExpandBy(-3.0).Intersect(Floor.ExpandBy(-3.0)); });
}

IronveilMapFurniture::FSpot IronveilMapFurniture::FRoomSet::Stand(const TCHAR* Piece, double X, double Y, float Yaw, float Scale, const FLinearColor& Tint)
{
	using namespace IronveilMapFurnitureDetail;
	const FPiece* const Found = Find(Piece);
	if (!Found)
	{
		return FSpot();
	}
	const FVector2D Wanted(X, Y);
	if (Found->Bounds.GetSize().Z <= 4.f)
	{
		// A rug: people walk over it, and furniture stands on it.
		return Set(Piece, Wanted, Yaw, Scale, Tint);
	}
	for (int32 Ring = 0; Ring <= 7; ++Ring)
	{
		for (int32 Step = 0; Step < FMath::Max(1, Ring * 8); ++Step)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * Step / FMath::Max(1, Ring * 8);
			const FVector2D At = Wanted + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Ring * 10.0;
			if (IsOpen(Footprint(Found->Bounds, At, Yaw, Scale), false))
			{
				return Set(Piece, At, Yaw, Scale, Tint);
			}
		}
	}
	UE_LOG(LogIronveilContent, Warning, TEXT("Room %s: no clear floor for %s at (%.0f, %.0f)."), *Name, Piece, X, Y);
	return FSpot();
}

IronveilMapFurniture::FSpot IronveilMapFurniture::FRoomSet::Tuck(const FSpot& To, const TCHAR* Piece, const FVector2D& At, float Yaw, float Scale, const FLinearColor& Tint)
{
	using namespace IronveilMapFurnitureDetail;
	const FPiece* const Found = To ? Find(Piece) : nullptr;
	const FVector2D Where(To.On(At.X, At.Y, 0.0));
	if (!Found || !IsOpen(Footprint(Found->Bounds, Where, To.Yaw + Yaw, Scale), true))
	{
		return FSpot();
	}
	return Set(Piece, Where, To.Yaw + Yaw, Scale, Tint);
}

void IronveilMapFurniture::FRoomSet::PutOn(const FSpot& Spot, const TCHAR* Piece, const FVector& Local, float Yaw, float Scale, const FLinearColor& Tint)
{
	if (Spot)
	{
		Put(Piece, Spot.On(Local.X, Local.Y, Local.Z), FRotator(0.f, Spot.Yaw + Yaw, 0.f), Scale, Tint);
	}
}

IronveilMapFurniture::FSpot IronveilMapFurniture::FRoomSet::Set(const TCHAR* Piece, const FVector2D& At, float Yaw, float Scale, const FLinearColor& Tint)
{
	using namespace IronveilMapFurnitureDetail;
	const FPiece* const Found = Find(Piece);
	const double X = At.X;
	const double Y = At.Y;
	const FBox2D Taken = Footprint(Found->Bounds, At, Yaw, Scale);
	const bool bSolid = IsSolid(Found->Bounds.TransformBy(FTransform3f(FQuat4f::Identity, FVector3f::ZeroVector, FVector3f(Scale))));
	const FQuat4f Turn(FVector3f::UpVector, FMath::DegreesToRadians(Yaw));
	Pieces.Add({ FName(Piece), FTransform3f(Turn, FVector3f(X, Y, 0.f), FVector3f(Scale)), Tint, true });
	if (bSolid)
	{
		MakeSolid(Piece, Found->Bounds, FVector2D(X, Y), Yaw, Scale);
		Solids.Add(Taken);
	}
	if (bSolid || Found->Bounds.GetSize().Z > 4.f)
	{
		Place.Taken->Add(Taken);
	}
	return { true, At, Yaw };
}

void IronveilMapFurniture::FRoomSet::MakeSolid(const FString& Piece, const FBox3f& Box, const FVector2D& At, float Yaw, float Scale)
{
	const FMapFrame In = Place.Frame.Child(FVector(At, Place.FloorZ), Yaw);
	const FVector Low = FVector(Box.Min) * Scale;
	const FVector High = FVector(Box.Max) * Scale;
	auto Fill = [&](const FVector& Min, const FVector& Max) { Kit.Solid(In, (Min + Max) * 0.5, Max - Min, FQuat::Identity, EMapCull::Small); };
	if (Piece == TEXT("SewingTable"))
	{
		// Its top and iron stand; the machine on it is too small to stop a shot.
		Fill(FVector(Low.X, Low.Y, 58.0 * Scale), FVector(High.X, High.Y, 75.0 * Scale));
		Fill(FVector(Low.X + 8.0, Low.Y + 4.0, 0.0), FVector(High.X - 8.0, High.Y - 4.0, 58.0 * Scale));
		return;
	}
	if ((Piece.Contains(TEXT("Table")) && !Piece.Contains(TEXT("Round"))) || Piece == TEXT("WorkBench") || Piece == TEXT("ToolCart"))
	{
		// A top to crouch behind and shoot under, and its two ends.
		Fill(FVector(Low.X, Low.Y, High.Z - 14.f), High);
		const double Leg = FMath::Min(16.0, (High.X - Low.X) * 0.2);
		Fill(FVector(Low.X + 6.0, Low.Y + 8.0, 0.0), FVector(Low.X + 6.0 + Leg, High.Y - 8.0, High.Z - 14.0));
		Fill(FVector(High.X - 6.0 - Leg, Low.Y + 8.0, 0.0), FVector(High.X - 6.0, High.Y - 8.0, High.Z - 14.0));
		return;
	}
	if (Piece.StartsWith(TEXT("Chair")) || Piece == TEXT("Sofa") || Piece == TEXT("ArmChair") || Piece == TEXT("Bench") || Piece == TEXT("DayBed") || Piece == TEXT("Rocker"))
	{
		// The seat, and the back along local +Y.
		const double Seat = FMath::Min(46.0, High.Z);
		Fill(FVector(Low.X + 2.0, Low.Y + 3.0, 0.0), FVector(High.X - 2.0, High.Y, Seat));
		Fill(FVector(Low.X + 2.0, FMath::Lerp(Low.Y, High.Y, 0.72), Seat), FVector(High.X - 2.0, High.Y, High.Z - 4.0));
		return;
	}
	if (Piece == TEXT("Bed") || Piece == TEXT("TimberBed") || Piece == TEXT("Divan"))
	{
		Fill(FVector(Low.X, Low.Y, 0.0), FVector(High.X, High.Y, 58.0));
		Fill(FVector(Low.X, High.Y - 12.0, 58.0), High);
		return;
	}
	if (Piece == TEXT("Sink") || Piece == TEXT("Worktop") || Piece == TEXT("Range"))
	{
		// To the worktop: what stands above it is the splashback on the wall.
		Fill(Low, FVector(High.X, High.Y, 89.0));
		return;
	}
	if (Piece == TEXT("Stove"))
	{
		Fill(FVector(Low.X + 24.0, Low.Y + 18.0, 0.0), FVector(High.X - 24.0, High.Y, 92.0));
		return;
	}
	Fill(Low, High);
}

IronveilMapFurniture::FSpot IronveilMapFurniture::FRoomSet::Against(EWall Wall, const TCHAR* Piece, double Along, float Slide, float Gap, float Scale, const FLinearColor& Tint)
{
	using namespace IronveilMapFurnitureDetail;
	const FPiece* const Found = Find(Piece);
	if (!Found)
	{
		return FSpot();
	}
	for (float Off = 0.f; Off <= Slide; Off += 5.f)
	{
		for (const float Side : { 1.f, -1.f })
		{
			const FVector2D At = OnWall(Wall, Along + Off * Side, Gap + Found->Bounds.Max.Y * Scale);
			if (IsOpen(Footprint(Found->Bounds, At, YawTo(Wall), Scale), false))
			{
				return Set(Piece, At, YawTo(Wall), Scale, Tint);
			}
		}
	}
	UE_LOG(LogIronveilContent, Warning, TEXT("Room %s: no clear wall for %s about %.0f of wall %d."), *Name, Piece, Along, static_cast<int32>(Wall));
	return FSpot();
}

void IronveilMapFurniture::FRoomSet::Put(const TCHAR* Piece, const FVector& Local, const FRotator& Turn, float Scale, const FLinearColor& Tint)
{
	if (IronveilMapFurnitureDetail::Find(Piece))
	{
		Pieces.Add({ FName(Piece), FTransform3f(FQuat4f(Turn.Quaternion()), FVector3f(Local), FVector3f(Scale)), Tint, false });
	}
}

void IronveilMapFurniture::FRoomSet::Hang(EWall Wall, const TCHAR* Piece, double Along, float Height, float Scale, const FLinearColor& Tint)
{
	const IronveilMapFurnitureDetail::FPiece* const Found = IronveilMapFurnitureDetail::Find(Piece);
	if (Found)
	{
		// A hair off the wall, whose lining stands two centimetres off the room's edge.
		const FVector2D At = OnWall(Wall, Along, Found->Bounds.Max.Y * Scale + 0.6);
		Put(Piece, FVector(At, Height), FRotator(0.f, YawTo(Wall), 0.f), Scale, Tint);
	}
}

void IronveilMapFurniture::FRoomSet::Block(const FSpot& Spot, const FVector2D& Half, float Height)
{
	if (!Spot)
	{
		return;
	}
	Kit.Solid(Place.Frame.Child(FVector(Spot.At, Place.FloorZ), Spot.Yaw), FVector(0.f, 0.f, Height * 0.5f), FVector(Half.X * 2.0, Half.Y * 2.0, Height), FQuat::Identity, EMapCull::Small);
	const FBox2D Taken = IronveilMapFurnitureDetail::Footprint(FBox3f(FVector3f(-Half.X, -Half.Y, 0.f), FVector3f(Half.X, Half.Y, Height)), Spot.At, Spot.Yaw, 1.f);
	Solids.Add(Taken);
	Place.Taken->Add(Taken);
}

void IronveilMapFurniture::FRoomSet::Goods(UStaticMesh* Mesh, const FVector& Local, float Yaw, float Scale)
{
	Kit.Indoors(Mesh, FTransform(Place.Frame.Rotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw))), Place.Frame.World(Local + FVector(0.0, 0.0, Place.FloorZ)), FVector(Scale)),
		EMapCull::Grass);
}

void IronveilMapFurniture::FRoomSet::Dirt(const FVector2D& Center, const FVector2D& Half, float Much, float Soft, float Yaw)
{
	Patches.Add({ Center, Half, Yaw, Much, Soft, true });
}

void IronveilMapFurniture::FRoomSet::DirtAlongWalls(float Much)
{
	const FBox2D& Room = Place.Inner;
	const FVector2D Middle = Room.GetCenter();
	const FVector2D Half = Room.GetExtent();
	for (const double Side : { -1.0, 1.0 })
	{
		// Darkest in the joint itself, gone half a metre out.
		Dirt(FVector2D(Middle.X, Middle.Y + Side * Half.Y), FVector2D(Half.X, 5.0), Much, 48.f);
		Dirt(FVector2D(Middle.X + Side * Half.X, Middle.Y), FVector2D(5.0, Half.Y), Much, 48.f);
	}
}

void IronveilMapFurniture::FRoomSet::LogUnreachable() const
{
	// The floor on a 10 cm grid, a player's half width kept off every solid piece and wall: how much of it is cut off.
	constexpr double Cell = 10.0;
	constexpr double Reach = 36.0;
	const FVector2D Size = Place.Inner.GetSize();
	const FIntPoint Count(FMath::CeilToInt(Size.X / Cell), FMath::CeilToInt(Size.Y / Cell));
	TArray<int32> Region;
	Region.Init(0, Count.X * Count.Y);
	TArray<FBox2D> Standing = Solids;
	if (Place.Core.bIsValid)
	{
		Standing.Add(Place.Core);
	}
	for (int32 Y = 0; Y < Count.Y; ++Y)
	{
		for (int32 X = 0; X < Count.X; ++X)
		{
			const FVector2D At = Place.Inner.Min + FVector2D(X + 0.5, Y + 0.5) * Cell;
			bool bBlocked = !Place.Inner.ExpandBy(-Reach).IsInside(At);
			for (const FBox2D& Solid : Standing)
			{
				bBlocked |= Solid.ExpandBy(Reach - 4.0).IsInside(At);
			}
			Region[Y * Count.X + X] = bBlocked ? -1 : 0;
		}
	}
	TArray<int32> Sizes;
	TArray<FVector2D> Samples;
	TArray<int32> Open;
	for (int32 Start = 0; Start < Region.Num(); ++Start)
	{
		if (Region[Start] != 0)
		{
			continue;
		}
		const int32 Mark = Sizes.Num() + 1;
		int32 Cells = 0;
		Open = { Start };
		Region[Start] = Mark;
		while (!Open.IsEmpty())
		{
			const int32 At = Open.Pop(EAllowShrinking::No);
			++Cells;
			const int32 X = At % Count.X;
			const int32 Y = At / Count.X;
			for (const FIntPoint& Step : { FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1) })
			{
				const int32 NextX = X + Step.X;
				const int32 NextY = Y + Step.Y;
				const int32 Next = NextY * Count.X + NextX;
				if (NextX >= 0 && NextX < Count.X && NextY >= 0 && NextY < Count.Y && Region[Next] == 0)
				{
					Region[Next] = Mark;
					Open.Add(Next);
				}
			}
		}
		Sizes.Add(Cells);
		Samples.Add(Place.Inner.Min + FVector2D(Start % Count.X, Start / Count.X) * Cell);
	}
	const int32 Largest = Sizes.IsEmpty() ? 0 : FMath::Max(Sizes);
	int32 Total = 0;
	for (int32 Index = 0; Index < Sizes.Num(); ++Index)
	{
		Total += Sizes[Index];
		if (Sizes[Index] != Largest && Sizes[Index] * Cell * Cell > 2500.0)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Room %s: %.1f m2 of floor round (%.0f, %.0f) is cut off by its furniture."), *Name, Sizes[Index] * Cell * Cell / 10000.0, Samples[Index].X, Samples[Index].Y);
		}
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Room %s: %.0f of %.0f m2 free to walk."), *Name, Total * Cell * Cell / 10000.0, Size.X * Size.Y / 10000.0);
}

void IronveilMapFurniture::FRoomSet::Settle()
{
	using namespace IronveilMapFurnitureDetail;
	TArray<FPatch> Rugs;
	const int32 First = Patches.Num();
	for (FPlaced& Placed : Pieces)
	{
		const FPiece& Piece = IronveilMapFurnitureDetail::Pieces[Placed.Piece];
		const FRotator3f Turn = Placed.Transform.Rotator();
		const float Scale = Placed.Transform.GetScale3D().X;
		const float Low = Placed.Transform.GetTranslation().Z + Piece.Bounds.Min.Z * Scale;
		const float Tall = Piece.Bounds.GetSize().Z * Scale;
		if (FMath::Abs(Low) > 3.f || FMath::Abs(Turn.Pitch) > 6.f || FMath::Abs(Turn.Roll) > 6.f)
		{
			continue;
		}
		const FVector2D Half(Piece.Bounds.GetExtent().X * Scale, Piece.Bounds.GetExtent().Y * Scale);
		auto Under = [&](const FVector2f& Local) { return FVector2D(FVector(Placed.Transform.TransformPosition(FVector3f(Local.X, Local.Y, 0.f)))); };
		const FVector2D Middle = Under(FVector2f(Piece.Bounds.GetCenter().X, Piece.Bounds.GetCenter().Y));
		if (Tall <= 4.f)
		{
			if (Half.X > 25.0)
			{
				FPatch& Rug = Rugs.Emplace_GetRef();
				Rug.Lift = Low + Tall;
				Rug.RugAt = Middle;
				Rug.RugHalf = Half * 0.97;
				Rug.RugYaw = Turn.Yaw;
			}
			continue;
		}
		Placed.bStanding = true;
		// The shadow under the whole: fainter under something on legs.
		Patches.Add({ Middle, Half * 0.94, Turn.Yaw, FMath::GetMappedRangeValueClamped(FVector2f(10.f, 60.f), FVector2f(0.56f, 0.68f), Tall), FMath::Clamp(Tall * 0.3f, 7.f, 26.f), false });

		// Its feet: what of it touches the floor, joined where one edge runs from place to place. Without a dark line where
		// each stands, a table's legs hung over the boards (gate 2, 2026-12-24).
		constexpr float Square = 5.f;
		TMap<FIntPoint, FBox2f> Touching;
		const FSoup& Mesh = Piece.LODs[0];
		const float Reach = Piece.Bounds.Min.Z + 3.f / Scale;
		auto Touch = [&](const FVector2f& Point)
		{
			FBox2f& Box = Touching.FindOrAdd(FIntPoint(FMath::FloorToInt(Point.X * Scale / Square), FMath::FloorToInt(Point.Y * Scale / Square)), FBox2f(ForceInit));
			Box += Point;
		};
		for (int32 Index = 0; Index < Mesh.Indices.Num(); ++Index)
		{
			const FVector3f& A = Mesh.Positions[Mesh.Indices[Index]];
			const FVector3f& B = Mesh.Positions[Mesh.Indices[Index % 3 == 2 ? Index - 2 : Index + 1]];
			if (A.Z > Reach || B.Z > Reach)
			{
				continue;
			}
			const FVector2f From(A.X, A.Y);
			const FVector2f To(B.X, B.Y);
			const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector2f::Distance(From, To) * Scale / (Square * 0.8f)));
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				Touch(FMath::Lerp(From, To, static_cast<float>(Step) / Steps));
			}
		}
		TArray<FBox2f> Feet;
		while (!Touching.IsEmpty())
		{
			FBox2f Foot(ForceInit);
			TArray<FIntPoint> Open = { Touching.CreateConstIterator().Key() };
			while (!Open.IsEmpty())
			{
				const FIntPoint Cell = Open.Pop();
				FBox2f Part(ForceInit);
				if (!Touching.RemoveAndCopyValue(Cell, Part))
				{
					continue;
				}
				Foot += Part;
				for (int32 Side = 0; Side < 9; ++Side)
				{
					Open.Add(Cell + FIntPoint(Side % 3 - 1, Side / 3 - 1));
				}
			}
			Feet.Add(Foot);
		}
		if (Feet.Num() > 8)
		{
			// Slats, coils and the like: one shadow for them all.
			FBox2f Whole(ForceInit);
			for (const FBox2f& Foot : Feet)
			{
				Whole += Foot;
			}
			Feet = { Whole };
		}
		for (const FBox2f& Foot : Feet)
		{
			const FVector2D Size = FVector2D(Foot.GetExtent()) * Scale;
			const bool bLarge = Size.GetMax() > 14.0;
			FPatch& Patch = Patches.Add_GetRef({ Under(Foot.GetCenter()), FVector2D(FMath::Max(Size.X, 1.0), FMath::Max(Size.Y, 1.0)), Turn.Yaw, bLarge ? 0.66f : 0.78f, bLarge ? 7.f : 4.5f, false });
			Patch.bNear = true;
		}
	}
	// A rug hides what is laid on the floor beneath it: the same again on its own top.
	for (int32 Index = First, Last = Patches.Num(); Index < Last; ++Index)
	{
		for (const FPatch& Rug : Rugs)
		{
			const FPatch& Floor = Patches[Index];
			const FVector2D Off = (Floor.Center - Rug.RugAt).GetRotated(-Rug.RugYaw).GetAbs();
			const double Round = Floor.Half.Size() + Floor.Soft;
			if (Off.X < Rug.RugHalf.X + Round && Off.Y < Rug.RugHalf.Y + Round)
			{
				FPatch OnRug = Floor;
				OnRug.Lift = Rug.Lift;
				OnRug.RugAt = Rug.RugAt;
				OnRug.RugHalf = Rug.RugHalf;
				OnRug.RugYaw = Rug.RugYaw;
				Patches.Add(OnRug);
			}
		}
	}
}

void IronveilMapFurniture::FRoomSet::Finish()
{
	using namespace IronveilMapFurnitureDetail;
	if (Pieces.IsEmpty() && Patches.IsEmpty())
	{
		return;
	}
	Settle();
	// Only the sheets the room uses become sections.
	int32 SectionOf[SheetCount] = { INDEX_NONE, INDEX_NONE };
	TArray<UMaterialInterface*> Looks;
	for (const FPlaced& Placed : Pieces)
	{
		int32& Section = SectionOf[IronveilMapFurnitureDetail::Pieces[Placed.Piece].Sheet];
		if (Section == INDEX_NONE)
		{
			Section = Looks.Add(SheetLooks[IronveilMapFurnitureDetail::Pieces[Placed.Piece].Sheet]);
		}
	}
	const int32 FloorSection = Patches.IsEmpty() || !FloorLook ? INDEX_NONE : Looks.Add(FloorLook);
	const FVector2D Middle = Place.Inner.GetCenter();
	const FTransform3f ToRoom(FVector3f(-Middle.X, -Middle.Y, 0.f));
	TArray<FIronveilMeshBuilder> LODs;
	for (int32 LOD = 0; LOD < LODCount; ++LOD)
	{
		FIronveilMeshBuilder& Out = LODs.Emplace_GetRef(Looks.Num());
		for (const FPlaced& Placed : Pieces)
		{
			const FPiece& Piece = IronveilMapFurnitureDetail::Pieces[Placed.Piece];
			const float Tall = Piece.Bounds.GetSize().Z;
			const bool bLamp = Placed.Piece == TEXT("TableLamp") || Placed.Piece == TEXT("FloorLamp") || Placed.Piece == TEXT("OilLamp");
			Lay(Out, SectionOf[Piece.Sheet], Piece.LODs[LOD], Placed.Transform * ToRoom, [&](const FVector3f& P, const FVector3f& N)
			{
				const float Up = P.Z - Piece.Bounds.Min.Z;
				// Darker at its foot and underneath, where the room's light does not reach.
				const float Foot = Placed.bStanding ? FMath::Lerp(0.62f, 1.f, FMath::SmoothStep(0.f, 34.f, Up)) : (Tall < 60.f ? FMath::Lerp(0.85f, 1.f, FMath::SmoothStep(0.f, 6.f, Up)) : 1.f);
				const float Under = FMath::Lerp(1.f, 0.6f, FMath::Clamp(-N.Z, 0.f, 1.f));
				FLinearColor Shade = Placed.Tint * (Foot * Under);
				Shade.A = bLamp && Up > Tall * (Placed.Piece == TEXT("FloorLamp") ? 0.74f : 0.42f) ? 0.45f : 1.f;
				return Shade;
			});
		}
		if (FloorSection == INDEX_NONE)
		{
			continue;
		}
		float Height = 0.35f;
		for (const FPatch& Patch : Patches)
		{
			if (Patch.bNear && LOD > 0)
			{
				continue;
			}
			// A soft-edged rectangle: full inside, gone Soft beyond it.
			const FQuat4f Turn(FVector3f::UpVector, FMath::DegreesToRadians(Patch.Yaw));
			const float Xs[] = { -static_cast<float>(Patch.Half.X) - Patch.Soft, -static_cast<float>(Patch.Half.X), static_cast<float>(Patch.Half.X), static_cast<float>(Patch.Half.X) + Patch.Soft };
			const float Ys[] = { -static_cast<float>(Patch.Half.Y) - Patch.Soft, -static_cast<float>(Patch.Half.Y), static_cast<float>(Patch.Half.Y), static_cast<float>(Patch.Half.Y) + Patch.Soft };
			// What the floor is multiplied by where it is darkest (0.36, 0.3, 0.24 and about 0.2 as the material reads them).
			const FLinearColor Tint = Patch.bBroken ? FLinearColor(0.106f, 0.071f, 0.043f) : FLinearColor(0.03f, 0.027f, 0.025f);
			int32 Corners[4][4];
			// Each a hair over the last, so overlapping ones do not flicker.
			Height = Height > 0.9f ? 0.35f : Height + 0.02f;
			for (int32 Row = 0; Row < 4; ++Row)
			{
				for (int32 Column = 0; Column < 4; ++Column)
				{
					const bool bIn = Row > 0 && Row < 3 && Column > 0 && Column < 3;
					FVector3f At = Turn.RotateVector(FVector3f(Xs[Column], Ys[Row], 0.f)) + FVector3f(Patch.Center.X, Patch.Center.Y, Patch.Lift + Height);
					if (Patch.RugHalf.X > 0.0)
					{
						const FVector2D OnRug = (FVector2D(At.X, At.Y) - Patch.RugAt).GetRotated(-Patch.RugYaw);
						const FVector2D Kept = Patch.RugAt + FVector2D(FMath::Clamp(OnRug.X, -Patch.RugHalf.X, Patch.RugHalf.X), FMath::Clamp(OnRug.Y, -Patch.RugHalf.Y, Patch.RugHalf.Y)).GetRotated(Patch.RugYaw);
						At.X = Kept.X;
						At.Y = Kept.Y;
					}
					// Never through a wall into the next room or out of doors.
					At.X = FMath::Clamp(At.X, static_cast<float>(Place.Inner.Min.X) - 1.f, static_cast<float>(Place.Inner.Max.X) + 1.f);
					At.Y = FMath::Clamp(At.Y, static_cast<float>(Place.Inner.Min.Y) - 1.f, static_cast<float>(Place.Inner.Max.Y) + 1.f);
					const int32 Vertex = Out.AddVertex(At - FVector3f(Middle.X, Middle.Y, 0.f), FVector3f::UpVector, FLinearColor(Tint.R, Tint.G, Tint.B, bIn ? Patch.Much : 0.f), FVector2f(At.X, At.Y) / 190.f);
					Out.SetData(Vertex, FVector2f(Patch.bBroken ? 1.f : 0.f, 0.f));
					Corners[Row][Column] = Vertex;
				}
			}
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Column = 0; Column < 3; ++Column)
				{
					// Each corner's cells split from the full corner out, so the fade is round and not a crease.
					const int32 A = Corners[Row][Column];
					const int32 B = Corners[Row][Column + 1];
					const int32 C = Corners[Row + 1][Column + 1];
					const int32 D = Corners[Row + 1][Column];
					if ((Row == 0) == (Column == 0))
					{
						Out.AddTriangle(FloorSection, A, B, C, FVector3f::UpVector);
						Out.AddTriangle(FloorSection, A, C, D, FVector3f::UpVector);
					}
					else
					{
						Out.AddTriangle(FloorSection, A, B, D, FVector3f::UpVector);
						Out.AddTriangle(FloorSection, B, C, D, FVector3f::UpVector);
					}
				}
			}
		}
	}
	// The near level while a player is in the room (14 m to its middle), the far one seen from the yard.
	const float Radius = LODs[0].GetBounds().GetExtent().Size();
	auto ScreenAt = [Radius](float Distance) { return 1.78f * Radius / Distance; };
	UStaticMesh* const Mesh = IronveilMeshAssets::SaveStaticMesh(FString(TEXT("/Game/Maps/Slice/Rooms")) / TEXT("SM_RM_") + Name, { &LODs[0], &LODs[1], &LODs[2] },
		{ ScreenAt(300.f), ScreenAt(1300.f), ScreenAt(2400.f) }, Looks, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
	if (!Mesh)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Room %s: its furniture could not be saved."), *Name);
		return;
	}
	Kit.Indoors(Mesh, FTransform(Place.Frame.Rotation(), Place.Frame.World(FVector(Middle, Place.FloorZ))), EMapCull::Grass);
	UE_LOG(LogIronveilContent, Display, TEXT("Room %s: %d pieces, %d draw calls, %d triangles near, %d in the middle, %d far."), *Name, Pieces.Num(), Looks.Num(), LODs[0].NumTriangles(),
		LODs[1].NumTriangles(), LODs[2].NumTriangles());
	LogUnreachable();
}
