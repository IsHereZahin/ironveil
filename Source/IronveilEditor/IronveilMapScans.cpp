#include "IronveilMapScans.h"

#include "Dom/JsonObject.h"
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
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "OverlappingCorners.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "UObject/Package.h"

// A named namespace: the editor module builds in unity mode, where other files keep helpers of the same names.
namespace IronveilMapScansDetail
{
	/** Raised when how every scan is made changes, so each is made again. */
	constexpr int32 RecipeVersion = 1;

	/** The scans' folder: always the slice's own art, whichever map is being made. */
	const TCHAR* const ScanRoot = TEXT("/Game/Maps/Slice/Art/Scans");

	FString SourceFolder() { return FPaths::ProjectDir() / TEXT("Local/Sources/CC0/PolyHaven"); }

	/** What Tools/BuildVehicles.py writes, in the same shape as a downloaded scan. */
	FString MadeFolder() { return FPaths::ProjectDir() / TEXT("Local/Sources/Made"); }

	FString PackageOf(const FString& Name) { return FString(ScanRoot) / Name; }

	template <typename T>
	T* LoadScanAsset(const FString& Name)
	{
		return FPackageName::DoesPackageExist(PackageOf(Name)) ? LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), *PackageOf(Name), *Name)) : nullptr;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// What each asset was last made from.

	/** Beside the sources and not in Intermediate, so clearing the build's caches does not cost four minutes of importing. */
	FString KeyFile(const FString& Name) { return FPaths::ProjectDir() / TEXT("Local/Sources/Imported") / Name + TEXT(".txt"); }

	/** -FreshScans: every scan made again, whatever is saved. */
	bool WantsFresh()
	{
		static const bool bFresh = FParse::Param(FCommandLine::Get(), TEXT("FreshScans"));
		return bFresh;
	}

	/** Whether the assets Name stands for were made to this very recipe, are all still there and are newer than every file in Source. */
	bool IsCurrent(const FString& Name, const FString& Recipe, TConstArrayView<FString> Assets, const FString& Source = FString())
	{
		FString Last;
		if (WantsFresh() || !FFileHelper::LoadFileToString(Last, *KeyFile(Name)) || Last != Recipe)
		{
			return false;
		}
		FDateTime Oldest = FDateTime::MaxValue();
		for (const FString& Asset : Assets)
		{
			FString File;
			if (!FPackageName::DoesPackageExist(PackageOf(Asset), &File))
			{
				return false;
			}
			Oldest = FMath::Min(Oldest, IFileManager::Get().GetTimeStamp(*File));
		}
		TArray<FString> Sources;
		if (!Source.IsEmpty())
		{
			IFileManager::Get().FindFilesRecursive(Sources, *Source, TEXT("*.*"), true, false);
		}
		for (const FString& File : Sources)
		{
			if (IFileManager::Get().GetTimeStamp(*File) > Oldest)
			{
				return false;
			}
		}
		return true;
	}

	void RememberRecipe(const FString& Name, const FString& Recipe)
	{
		FFileHelper::SaveStringToFile(Recipe, *KeyFile(Name));
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Triangles in the engine's axes (cm).

	struct FSoup
	{
		TArray<FVector3f> Positions;
		TArray<FVector3f> Normals;
		TArray<FVector2f> UVs;
		/** Filled by ComputeTangents. */
		TArray<FVector3f> Tangents;
		TArray<float> Signs;
		TArray<int32> Indices;
		/** One per triangle: the glTF material's index. */
		TArray<int32> Materials;

		int32 NumTriangles() const { return Indices.Num() / 3; }

		FBox3f Bounds() const
		{
			FBox3f Box(ForceInit);
			for (const FVector3f& Position : Positions)
			{
				Box += Position;
			}
			return Box;
		}
	};

	/** The unit cross of a triangle's edges; zero for a degenerate one. */
	FVector3f FaceCross(const FSoup& Mesh, int32 Triangle)
	{
		const FVector3f& A = Mesh.Positions[Mesh.Indices[Triangle * 3]];
		const FVector3f& B = Mesh.Positions[Mesh.Indices[Triangle * 3 + 1]];
		const FVector3f& C = Mesh.Positions[Mesh.Indices[Triangle * 3 + 2]];
		return FVector3f::CrossProduct(C - A, B - A).GetSafeNormal();
	}

	// -------------------------------------------------------------------------------------------------------------------
	// glTF: only what the downloaded models use (one .bin beside the .gltf, float attributes, plain triangles), every read
	// checked against the file's length.

	class FGltf
	{
	public:
		bool Load(const FString& Folder)
		{
			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *(Folder / TEXT("*.gltf")), true, false);
			// A model may lie there at two sizes; the larger (_2k after _1k) is the one these looks are made from.
			Files.Sort();
			FString Text;
			if (Files.Num() == 0 || !FFileHelper::LoadFileToString(Text, *(Folder / Files.Last())))
			{
				return false;
			}
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				return false;
			}
			const TSharedPtr<FJsonObject> BufferInfo = Item(TEXT("buffers"), 0);
			FString Uri;
			if (!BufferInfo || !BufferInfo->TryGetStringField(TEXT("uri"), Uri) || Uri.Contains(TEXT("..")) || Uri.Contains(TEXT(":")) || Uri.StartsWith(TEXT("/"))
				|| !FFileHelper::LoadFileToArray(Buffer, *(Folder / Uri)))
			{
				return false;
			}
			const TSharedPtr<FJsonObject> Scene = Item(TEXT("scenes"), Integer(Root, TEXT("scene"), 0));
			const TArray<TSharedPtr<FJsonValue>>* Roots = nullptr;
			if (!Scene || !Scene->TryGetArrayField(TEXT("nodes"), Roots))
			{
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Roots)
			{
				Walk(static_cast<int32>(Value->AsNumber()), FPlace(), 0);
			}
			return Parts.Num() > 0;
		}

		/** Adds the parts whose names hold Name (all of them when it is empty) to Out; false when there is none. */
		bool Append(const FString& Name, FSoup& Out) const
		{
			bool bAny = false;
			for (const FPart& Part : Parts)
			{
				if (Name.IsEmpty() || Part.Name.EndsWith(Name) || Part.Name.EndsWith(Name + TEXT("_LOD0")))
				{
					bAny |= AppendMesh(Part, Out);
				}
			}
			return bAny;
		}

	private:
		/** A node's placement: where its axes and its origin go. */
		struct FPlace
		{
			FVector3d X = FVector3d(1.0, 0.0, 0.0);
			FVector3d Y = FVector3d(0.0, 1.0, 0.0);
			FVector3d Z = FVector3d(0.0, 0.0, 1.0);
			FVector3d Origin = FVector3d::ZeroVector;

			FVector3d Turn(const FVector3d& V) const { return X * V.X + Y * V.Y + Z * V.Z; }
			FPlace Child(const FPlace& Local) const { return { Turn(Local.X), Turn(Local.Y), Turn(Local.Z), Turn(Local.Origin) + Origin }; }
		};

		struct FPart
		{
			FString Name;
			int32 Mesh = INDEX_NONE;
			FPlace Place;
		};

		static int32 Integer(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, int32 Default)
		{
			double Value = Default;
			Object->TryGetNumberField(Field, Value);
			return static_cast<int32>(Value);
		}

		TSharedPtr<FJsonObject> Item(const TCHAR* Array, int32 Index) const
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			const TSharedPtr<FJsonObject>* Object = nullptr;
			return Root->TryGetArrayField(Array, Values) && Values->IsValidIndex(Index) && (*Values)[Index]->TryGetObject(Object) ? *Object : TSharedPtr<FJsonObject>();
		}

		static TArray<double> Numbers(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
		{
			TArray<double> Out;
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (Object->TryGetArrayField(Field, Values))
			{
				for (const TSharedPtr<FJsonValue>& Value : *Values)
				{
					Out.Add(Value->AsNumber());
				}
			}
			return Out;
		}

		void Walk(int32 Index, const FPlace& Parent, int32 Depth)
		{
			const TSharedPtr<FJsonObject> Node = Item(TEXT("nodes"), Index);
			if (!Node || Depth > 16)
			{
				return;
			}
			FPlace Local;
			if (const TArray<double> M = Numbers(Node, TEXT("matrix")); M.Num() == 16)
			{
				Local = { FVector3d(M[0], M[1], M[2]), FVector3d(M[4], M[5], M[6]), FVector3d(M[8], M[9], M[10]), FVector3d(M[12], M[13], M[14]) };
			}
			else
			{
				if (const TArray<double> Q = Numbers(Node, TEXT("rotation")); Q.Num() == 4)
				{
					const double X = Q[0], Y = Q[1], Z = Q[2], W = Q[3];
					Local.X = FVector3d(1.0 - 2.0 * (Y * Y + Z * Z), 2.0 * (X * Y + Z * W), 2.0 * (X * Z - Y * W));
					Local.Y = FVector3d(2.0 * (X * Y - Z * W), 1.0 - 2.0 * (X * X + Z * Z), 2.0 * (Y * Z + X * W));
					Local.Z = FVector3d(2.0 * (X * Z + Y * W), 2.0 * (Y * Z - X * W), 1.0 - 2.0 * (X * X + Y * Y));
				}
				if (const TArray<double> S = Numbers(Node, TEXT("scale")); S.Num() == 3)
				{
					Local.X *= S[0];
					Local.Y *= S[1];
					Local.Z *= S[2];
				}
				if (const TArray<double> T = Numbers(Node, TEXT("translation")); T.Num() == 3)
				{
					Local.Origin = FVector3d(T[0], T[1], T[2]);
				}
			}
			const FPlace Place = Parent.Child(Local);
			if (const int32 Mesh = Integer(Node, TEXT("mesh"), INDEX_NONE); Mesh != INDEX_NONE)
			{
				FString Name;
				Node->TryGetStringField(TEXT("name"), Name);
				Parts.Add({ Name, Mesh, Place });
			}
			for (const double Child : Numbers(Node, TEXT("children")))
			{
				Walk(static_cast<int32>(Child), Place, Depth + 1);
			}
		}

		/** An accessor's bytes: where they start, how far apart they are and how many there are; false when out of the file. */
		bool Locate(int32 Accessor, int32 ElementSize, int64& OutStart, int64& OutStride, int32& OutCount) const
		{
			const TSharedPtr<FJsonObject> Info = Item(TEXT("accessors"), Accessor);
			const TSharedPtr<FJsonObject> View = Info ? Item(TEXT("bufferViews"), Integer(Info, TEXT("bufferView"), INDEX_NONE)) : nullptr;
			if (!View)
			{
				return false;
			}
			OutStart = static_cast<int64>(Integer(View, TEXT("byteOffset"), 0)) + Integer(Info, TEXT("byteOffset"), 0);
			OutStride = Integer(View, TEXT("byteStride"), ElementSize);
			OutCount = Integer(Info, TEXT("count"), 0);
			return OutCount > 0 && OutStart >= 0 && OutStride >= ElementSize && OutStart + OutStride * (OutCount - 1) + ElementSize <= Buffer.Num();
		}

		bool ReadFloats(int32 Accessor, int32 Components, TArray<float>& Out) const
		{
			constexpr int32 FloatType = 5126;
			const TSharedPtr<FJsonObject> Info = Item(TEXT("accessors"), Accessor);
			int64 Start = 0;
			int64 Stride = 0;
			int32 Count = 0;
			if (!Info || Integer(Info, TEXT("componentType"), 0) != FloatType || !Locate(Accessor, Components * sizeof(float), Start, Stride, Count))
			{
				return false;
			}
			Out.SetNumUninitialized(Count * Components);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				FMemory::Memcpy(&Out[Index * Components], Buffer.GetData() + Start + Stride * Index, Components * sizeof(float));
			}
			return true;
		}

		bool ReadIndices(int32 Accessor, TArray<int32>& Out) const
		{
			const TSharedPtr<FJsonObject> Info = Item(TEXT("accessors"), Accessor);
			const int32 Type = Info ? Integer(Info, TEXT("componentType"), 0) : 0;
			const int32 Size = Type == 5125 ? 4 : Type == 5123 ? 2 : Type == 5121 ? 1 : 0;
			int64 Start = 0;
			int64 Stride = 0;
			int32 Count = 0;
			if (Size == 0 || !Locate(Accessor, Size, Start, Stride, Count))
			{
				return false;
			}
			Out.SetNumUninitialized(Count);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				uint32 Value = 0;
				FMemory::Memcpy(&Value, Buffer.GetData() + Start + Stride * Index, Size);
				Out[Index] = static_cast<int32>(Value);
			}
			return true;
		}

		bool AppendMesh(const FPart& Part, FSoup& Out) const
		{
			const TSharedPtr<FJsonObject> Mesh = Item(TEXT("meshes"), Part.Mesh);
			const TArray<TSharedPtr<FJsonValue>>* Primitives = nullptr;
			if (!Mesh || !Mesh->TryGetArrayField(TEXT("primitives"), Primitives))
			{
				return false;
			}
			// glTF is right-handed with Y up and in metres; swapping Y and Z makes it the engine's left-handed Z up, unmirrored.
			auto ToEngine = [](const FVector3d& V) { return FVector3f(static_cast<float>(V.X), static_cast<float>(V.Z), static_cast<float>(V.Y)); };
			for (const TSharedPtr<FJsonValue>& Value : *Primitives)
			{
				const TSharedPtr<FJsonObject>* Primitive = nullptr;
				const TSharedPtr<FJsonObject>* Attributes = nullptr;
				TArray<float> Positions;
				TArray<float> Normals;
				TArray<float> UVs;
				TArray<int32> Indices;
				if (!Value->TryGetObject(Primitive) || !(*Primitive)->TryGetObjectField(TEXT("attributes"), Attributes) || Integer(*Primitive, TEXT("mode"), 4) != 4
					|| !ReadFloats(Integer(*Attributes, TEXT("POSITION"), INDEX_NONE), 3, Positions) || !ReadFloats(Integer(*Attributes, TEXT("NORMAL"), INDEX_NONE), 3, Normals)
					|| !ReadFloats(Integer(*Attributes, TEXT("TEXCOORD_0"), INDEX_NONE), 2, UVs) || !ReadIndices(Integer(*Primitive, TEXT("indices"), INDEX_NONE), Indices))
				{
					return false;
				}
				const int32 Count = Positions.Num() / 3;
				if (Normals.Num() / 3 != Count || UVs.Num() / 2 != Count)
				{
					return false;
				}
				const int32 First = Out.Positions.Num();
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const FVector3d P(Positions[Index * 3], Positions[Index * 3 + 1], Positions[Index * 3 + 2]);
					const FVector3d N(Normals[Index * 3], Normals[Index * 3 + 1], Normals[Index * 3 + 2]);
					Out.Positions.Add(ToEngine((Part.Place.Turn(P) + Part.Place.Origin) * 100.0));
					Out.Normals.Add(ToEngine(Part.Place.Turn(N)).GetSafeNormal());
					Out.UVs.Add(FVector2f(UVs[Index * 2], UVs[Index * 2 + 1]));
				}
				const int32 Material = Integer(*Primitive, TEXT("material"), 0);
				for (int32 Corner = 0; Corner + 2 < Indices.Num(); Corner += 3)
				{
					const int32 A = Indices[Corner];
					const int32 B = Indices[Corner + 1];
					const int32 C = Indices[Corner + 2];
					if (FMath::Min3(A, B, C) < 0 || FMath::Max3(A, B, C) >= Count)
					{
						return false;
					}
					Out.Indices.Append({ First + A, First + B, First + C });
					Out.Materials.Add(Material);
				}
			}
			return true;
		}

		TSharedPtr<FJsonObject> Root;
		TArray<uint8> Buffer;
		TArray<FPart> Parts;
	};

	// -------------------------------------------------------------------------------------------------------------------
	// Vertices joined, normals and tangents.

	/** What makes two corners one vertex: the place, the texture's place, which way the texture runs and (if kept) the normal. */
	struct FWeldKey
	{
		FVector3f Position;
		FVector2f UV;
		FIntVector Normal;
		int32 Way = 0;

		bool operator==(const FWeldKey& Other) const { return Position == Other.Position && UV == Other.UV && Normal == Other.Normal && Way == Other.Way; }

		friend uint32 GetTypeHash(const FWeldKey& Key)
		{
			return HashCombineFast(HashCombineFast(GetTypeHash(Key.Position), GetTypeHash(Key.UV)), HashCombineFast(GetTypeHash(Key.Normal), static_cast<uint32>(Key.Way)));
		}
	};

	/** Which way round a triangle lies in the texture against how it lies in the world: 1 or -1 (a mirrored half of a model). */
	int32 TextureWay(const FSoup& Mesh, int32 Triangle)
	{
		const int32 A = Mesh.Indices[Triangle * 3];
		const int32 B = Mesh.Indices[Triangle * 3 + 1];
		const int32 C = Mesh.Indices[Triangle * 3 + 2];
		const float Area = FVector2f::CrossProduct(Mesh.UVs[B] - Mesh.UVs[A], Mesh.UVs[C] - Mesh.UVs[A]);
		const FVector3f Normal = Mesh.Normals[A] + Mesh.Normals[B] + Mesh.Normals[C];
		return Area * FVector3f::DotProduct(FaceCross(Mesh, Triangle), Normal) < 0.f ? -1 : 1;
	}

	/** Joins corners alike into one vertex and drops empty triangles. */
	void Weld(FSoup& Mesh, bool bKeepNormals)
	{
		FSoup Out;
		TMap<FWeldKey, int32> Known;
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32 Way = TextureWay(Mesh, Triangle);
			int32 Corners[3];
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 Index = Mesh.Indices[Triangle * 3 + Corner];
				const FVector3f Normal = bKeepNormals ? Mesh.Normals[Index] * 100.f : FVector3f::ZeroVector;
				const FWeldKey Key{ Mesh.Positions[Index], Mesh.UVs[Index], FIntVector(FMath::RoundToInt(Normal.X), FMath::RoundToInt(Normal.Y), FMath::RoundToInt(Normal.Z)), Way };
				int32& Vertex = Known.FindOrAdd(Key, INDEX_NONE);
				if (Vertex == INDEX_NONE)
				{
					Vertex = Out.Positions.Add(Mesh.Positions[Index]);
					Out.Normals.Add(Mesh.Normals[Index]);
					Out.UVs.Add(Mesh.UVs[Index]);
				}
				Corners[Corner] = Vertex;
			}
			if (Corners[0] != Corners[1] && Corners[1] != Corners[2] && Corners[2] != Corners[0])
			{
				Out.Indices.Append({ Corners[0], Corners[1], Corners[2] });
				Out.Materials.Add(Mesh.Materials[Triangle]);
			}
		}
		Mesh = MoveTemp(Out);
	}

	/** Smooth normals from the faces round each place, each weighted by its corner's angle: for shapes with no hard edges. */
	void SmoothNormals(FSoup& Mesh)
	{
		TMap<FVector3f, FVector3f> Sums;
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32* Corner = &Mesh.Indices[Triangle * 3];
			FVector3f Face = FaceCross(Mesh, Triangle);
			if (FVector3f::DotProduct(Face, Mesh.Normals[Corner[0]] + Mesh.Normals[Corner[1]] + Mesh.Normals[Corner[2]]) < 0.f)
			{
				Face = -Face;
			}
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const FVector3f& P = Mesh.Positions[Corner[Index]];
				const FVector3f To = (Mesh.Positions[Corner[(Index + 1) % 3]] - P).GetSafeNormal();
				const FVector3f From = (Mesh.Positions[Corner[(Index + 2) % 3]] - P).GetSafeNormal();
				Sums.FindOrAdd(P, FVector3f::ZeroVector) += Face * FMath::Acos(FMath::Clamp(FVector3f::DotProduct(To, From), -1.f, 1.f));
			}
		}
		for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
		{
			if (const FVector3f* Sum = Sums.Find(Mesh.Positions[Index]))
			{
				Mesh.Normals[Index] = Sum->GetSafeNormal(UE_SMALL_NUMBER, Mesh.Normals[Index]);
			}
		}
	}

	/** Each vertex's tangent (the way U runs) and the sign that turns cross(normal, tangent) the way V runs. Welded meshes only. */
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
			// Weighted by the triangle's size in the world.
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
			TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();
			TMap<FVector3f, FVertexID> Places;
			TArray<FVertexInstanceID> Instances;
			for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
			{
				FVertexID& Place = Places.FindOrAdd(Mesh.Positions[Index], FVertexID(INDEX_NONE));
				if (Place == INDEX_NONE)
				{
					Place = Full.CreateVertex();
					Positions[Place] = Mesh.Positions[Index];
				}
				const FVertexInstanceID Instance = Full.CreateVertexInstance(Place);
				Normals[Instance] = Mesh.Normals[Index];
				Colors[Instance] = FVector4f(1.f, 1.f, 1.f, 1.f);
				UVs.Set(Instance, 0, Mesh.UVs[Index]);
				Instances.Add(Instance);
			}
			TMap<int32, FPolygonGroupID> Groups;
			for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
			{
				FPolygonGroupID& Group = Groups.FindOrAdd(Mesh.Materials[Triangle], FPolygonGroupID(INDEX_NONE));
				if (Group == INDEX_NONE)
				{
					Group = Full.CreatePolygonGroup();
					Slots[Group] = *FString::FromInt(Mesh.Materials[Triangle]);
				}
				const FVertexInstanceID Corners[3] = { Instances[Mesh.Indices[Triangle * 3]], Instances[Mesh.Indices[Triangle * 3 + 1]], Instances[Mesh.Indices[Triangle * 3 + 2]] };
				if (Full.GetVertexInstanceVertex(Corners[0]) != Full.GetVertexInstanceVertex(Corners[1]) && Full.GetVertexInstanceVertex(Corners[1]) != Full.GetVertexInstanceVertex(Corners[2])
					&& Full.GetVertexInstanceVertex(Corners[2]) != Full.GetVertexInstanceVertex(Corners[0]))
				{
					Full.CreateTriangle(Group, Corners);
				}
			}
		}
		FMeshDescription Small;
		FStaticMeshAttributes SmallAttributes(Small);
		SmallAttributes.Register();
		FOverlappingCorners Corners;
		FStaticMeshOperations::FindOverlappingCorners(Corners, Full, UE_THRESH_POINTS_ARE_SAME);
		FMeshReductionSettings Settings;
		Settings.PercentTriangles = static_cast<float>(Target) / Mesh.NumTriangles();
		Settings.TerminationCriterion = EStaticMeshReductionTerimationCriterion::Triangles;
		float Deviation = 0.f;
		Reducer->ReduceMeshDescription(Small, Deviation, Full, Corners, Settings);
		FSoup Out;
		TVertexAttributesConstRef<FVector3f> Positions = SmallAttributes.GetVertexPositions();
		TVertexInstanceAttributesConstRef<FVector3f> Normals = SmallAttributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesConstRef<FVector2f> UVs = SmallAttributes.GetVertexInstanceUVs();
		TPolygonGroupAttributesConstRef<FName> Slots = SmallAttributes.GetPolygonGroupMaterialSlotNames();
		TMap<FVertexInstanceID, int32> Known;
		for (const FTriangleID Triangle : Small.Triangles().GetElementIDs())
		{
			for (const FVertexInstanceID Instance : Small.GetTriangleVertexInstances(Triangle))
			{
				int32& Index = Known.FindOrAdd(Instance, INDEX_NONE);
				if (Index == INDEX_NONE)
				{
					Index = Out.Positions.Add(Positions[Small.GetVertexInstanceVertex(Instance)]);
					Out.Normals.Add(Normals[Instance].GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector));
					Out.UVs.Add(UVs.Get(Instance, 0));
				}
				Out.Indices.Add(Index);
			}
			Out.Materials.Add(FCString::Atoi(*Slots[Small.GetTrianglePolygonGroup(Triangle)].ToString()));
		}
		return Out;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Textures.

	/** A maker's mark painted out: what fills To is copied from Offset away on the same sheet (UV), its edge feathered in. */
	struct FPaintOut
	{
		FBox2f To;
		FVector2f Offset;
	};

	FPaintOut PaintOut(float U0, float V0, float U1, float V1, float DU, float DV)
	{
		return { FBox2f(FVector2f(U0, V0), FVector2f(U1, V1)), FVector2f(DU, DV) };
	}

	/** How a scan's colour is turned toward the map's light and palette. */
	struct FGrade
	{
		/** Its own average moved toward this (as seen, sRGB 0..1), by Match. */
		FLinearColor Mean = FLinearColor::Black;
		float Match = 0.f;
		float Desaturate = 0.f;
		/** How much of the scan's own ambient occlusion is painted into the colour. */
		float Shade = 0.6f;
		float LeastRoughness = 0.45f;
	};

	/** A source image, Size square, as linear floats: a colour one from sRGB, a data one as it stands. */
	bool LoadSquare(const FString& File, int32 Size, bool bColor, TConstArrayView<FPaintOut> PaintOuts, TArray<FLinearColor>& Out)
	{
		FImage Image;
		if (!FPaths::FileExists(File) || !FImageUtils::LoadImage(*File, Image) || Image.SizeX <= 0 || Image.SizeY <= 0)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Scans: %s cannot be read."), *File);
			return false;
		}
		Image.GammaSpace = bColor ? EGammaSpace::sRGB : EGammaSpace::Linear;
		FImage Bytes;
		Image.CopyTo(Bytes, ERawImageFormat::BGRA8, Image.GammaSpace);
		if (PaintOuts.Num() > 0)
		{
			const TArrayView64<FColor> Pixels = Bytes.AsBGRA8();
			const TArray64<FColor> Before(Pixels.GetData(), Pixels.Num());
			const int32 W = Bytes.SizeX;
			const int32 H = Bytes.SizeY;
			for (const FPaintOut& Mark : PaintOuts)
			{
				const FIntPoint Min(FMath::FloorToInt(Mark.To.Min.X * W), FMath::FloorToInt(Mark.To.Min.Y * H));
				const FIntPoint Max(FMath::CeilToInt(Mark.To.Max.X * W), FMath::CeilToInt(Mark.To.Max.Y * H));
				const FIntPoint Shift(FMath::RoundToInt(Mark.Offset.X * W), FMath::RoundToInt(Mark.Offset.Y * H));
				const float Feather = 0.12f * FMath::Min(Max.X - Min.X, Max.Y - Min.Y);
				for (int32 Y = FMath::Max(Min.Y, 0); Y < FMath::Min(Max.Y, H); ++Y)
				{
					for (int32 X = FMath::Max(Min.X, 0); X < FMath::Min(Max.X, W); ++X)
					{
						const float Edge = static_cast<float>(FMath::Min(FMath::Min(X - Min.X, Max.X - 1 - X), FMath::Min(Y - Min.Y, Max.Y - 1 - Y))) + 0.5f;
						const float Blend = FMath::SmoothStep(0.f, FMath::Max(Feather, 1.f), Edge);
						const FColor& From = Before[static_cast<int64>(FMath::Clamp(Y + Shift.Y, 0, H - 1)) * W + FMath::Clamp(X + Shift.X, 0, W - 1)];
						FColor& To = Pixels[static_cast<int64>(Y) * W + X];
						auto Mix = [Blend](uint8 A, uint8 B) { return static_cast<uint8>(FMath::RoundToInt(FMath::Lerp(static_cast<float>(A), static_cast<float>(B), Blend))); };
						To = FColor(Mix(To.R, From.R), Mix(To.G, From.G), Mix(To.B, From.B), To.A);
					}
				}
			}
		}
		FImage Square;
		Bytes.ResizeTo(Square, Size, Size, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
		Out = TArray<FLinearColor>(Square.AsRGBA32F().GetData(), Size * Size);
		return true;
	}

	/** A saved texture from linear pixels: a colour one with its alpha (cut-out where bCutOut), or a normal map. */
	UTexture2D* SaveTexture(const FString& Name, int32 Size, TConstArrayView<FLinearColor> Pixels, bool bNormal, bool bCutOut)
	{
		UPackage* Package = IronveilEditorAssets::MakeFreshPackage(PackageOf(Name), FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		TArray<FColor> Bytes;
		Bytes.SetNumUninitialized(Pixels.Num());
		for (int32 Index = 0; Index < Pixels.Num(); ++Index)
		{
			Bytes[Index] = Pixels[Index].ToFColor(/*bSRGB*/ !bNormal);
		}
		UTexture2D* Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
		Texture->SRGB = !bNormal;
		Texture->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
		Texture->LODGroup = bNormal ? TEXTUREGROUP_WorldNormalMap : TEXTUREGROUP_World;
		if (bCutOut)
		{
			// The mips keep the leaves' coverage, so far plants do not thin out (the material clips at 0.42).
			Texture->bDoScaleMipsForAlphaCoverage = true;
			Texture->AlphaCoverageThresholds = FVector4(0.f, 0.f, 0.f, 0.42f);
		}
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/** Colour with the scan's occlusion laid into it and its roughness in alpha, graded. */
	bool PackColor(const FString& Folder, const FString& Stem, int32 Size, const FGrade& Grade, TConstArrayView<FPaintOut> PaintOuts, TArray<FLinearColor>& Out)
	{
		if (!LoadSquare(Folder / Stem + TEXT("_diff_2k.jpg"), Size, true, PaintOuts, Out))
		{
			return false;
		}
		// Occlusion, roughness and metal in one image; two sets carry the roughness alone.
		TArray<FLinearColor> Data;
		const FString Packed = Folder / Stem + TEXT("_arm_2k.jpg");
		const bool bPacked = FPaths::FileExists(Packed);
		if (!LoadSquare(bPacked ? Packed : Folder / Stem + TEXT("_rough_2k.jpg"), Size, false, PaintOuts, Data))
		{
			return false;
		}
		FLinearColor Sum = FLinearColor::Transparent;
		for (int32 Index = 0; Index < Out.Num(); ++Index)
		{
			const float Occlusion = bPacked ? FMath::Lerp(1.f, Data[Index].R, Grade.Shade) : 1.f;
			const float Rough = bPacked ? Data[Index].G : Data[Index].R;
			const float Grey = FMath::Lerp(Out[Index].G, (Out[Index].R + Out[Index].B) * 0.5f, 0.4f);
			Out[Index] = FMath::Lerp(Out[Index], FLinearColor(Grey, Grey, Grey), Grade.Desaturate) * Occlusion;
			Out[Index].A = FMath::Clamp(Rough, Grade.LeastRoughness, 1.f);
			Sum += Out[Index];
		}
		if (Grade.Match > 0.f)
		{
			const FLinearColor Have = Sum / static_cast<float>(Out.Num());
			auto Scale = [&Grade](float Target, float Has) { return FMath::Lerp(1.f, FMath::Clamp(FMath::Pow(Target, 2.2f) / FMath::Max(Has, 1.e-4f), 0.3f, 3.f), Grade.Match); };
			const FLinearColor By(Scale(Grade.Mean.R, Have.R), Scale(Grade.Mean.G, Have.G), Scale(Grade.Mean.B, Have.B), 1.f);
			for (FLinearColor& Pixel : Out)
			{
				Pixel = FLinearColor(FMath::Min(Pixel.R * By.R, 0.85f), FMath::Min(Pixel.G * By.G, 0.85f), FMath::Min(Pixel.B * By.B, 0.85f), Pixel.A);
			}
		}
		return true;
	}

	/** The scan's own normal map as unit vectors, its green turned from OpenGL's (up the image) to DirectX's (down it). */
	bool LoadNormals(const FString& File, int32 Size, TConstArrayView<FPaintOut> PaintOuts, TArray<FVector3f>& Out)
	{
		TArray<FLinearColor> Pixels;
		if (!LoadSquare(File, Size, false, PaintOuts, Pixels))
		{
			return false;
		}
		Out.SetNumUninitialized(Pixels.Num());
		for (int32 Index = 0; Index < Pixels.Num(); ++Index)
		{
			const FLinearColor& Pixel = Pixels[Index];
			Out[Index] = FVector3f(Pixel.R * 2.f - 1.f, 1.f - Pixel.G * 2.f, FMath::Max(Pixel.B * 2.f - 1.f, 0.02f)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		}
		return true;
	}

	TArray<FLinearColor> EncodeNormals(TConstArrayView<FVector3f> Normals)
	{
		TArray<FLinearColor> Out;
		Out.SetNumUninitialized(Normals.Num());
		for (int32 Index = 0; Index < Normals.Num(); ++Index)
		{
			Out[Index] = FLinearColor(Normals[Index].X * 0.5f + 0.5f, Normals[Index].Y * 0.5f + 0.5f, Normals[Index].Z * 0.5f + 0.5f, 1.f);
		}
		return Out;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// What a rock loses in the reduction, baked into its normal map: the high mesh's surface (its own shape and its scanned
	// normal map) read in the reduced mesh's tangent space, texel by texel, since both share one unwrap.

	/** Calls Paint for every texel a triangle covers in the texture (and those within Slack texels of its edges). */
	void ForTexels(const FSoup& Mesh, int32 Size, float Slack, TFunctionRef<void(int32 Texel, const int32* Corners, const FVector3f& Weights)> Paint)
	{
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32* Corners = &Mesh.Indices[Triangle * 3];
			FVector2f P[3];
			for (int32 Index = 0; Index < 3; ++Index)
			{
				P[Index] = Mesh.UVs[Corners[Index]] * static_cast<float>(Size) - FVector2f(0.5f, 0.5f);
			}
			const float Area = FVector2f::CrossProduct(P[1] - P[0], P[2] - P[0]);
			const FVector2f Low = FVector2f::Min(FVector2f::Min(P[0], P[1]), P[2]) - FVector2f(Slack, Slack);
			const FVector2f High = FVector2f::Max(FVector2f::Max(P[0], P[1]), P[2]) + FVector2f(Slack, Slack);
			if (FMath::Abs(Area) < 1.e-6f || High.X - Low.X > Size || High.Y - Low.Y > Size)
			{
				continue;
			}
			// A corner's weight falls by one over its height; Slack texels past the edge opposite it is this much below 0.
			const FVector3f Least(-Slack * (P[2] - P[1]).Size() / FMath::Abs(Area), -Slack * (P[0] - P[2]).Size() / FMath::Abs(Area), -Slack * (P[1] - P[0]).Size() / FMath::Abs(Area));
			for (int32 Y = FMath::CeilToInt(Low.Y); Y <= FMath::FloorToInt(High.Y); ++Y)
			{
				for (int32 X = FMath::CeilToInt(Low.X); X <= FMath::FloorToInt(High.X); ++X)
				{
					const FVector2f At(static_cast<float>(X), static_cast<float>(Y));
					const FVector3f Weights(FVector2f::CrossProduct(P[1] - At, P[2] - At) / Area, FVector2f::CrossProduct(P[2] - At, P[0] - At) / Area,
						FVector2f::CrossProduct(P[0] - At, P[1] - At) / Area);
					if (Weights.X >= Least.X - 1.e-4f && Weights.Y >= Least.Y - 1.e-4f && Weights.Z >= Least.Z - 1.e-4f)
					{
						Paint(((Y % Size + Size) % Size) * Size + (X % Size + Size) % Size, Corners, Weights);
					}
				}
			}
		}
	}

	/** Normals (tangent space, in and out) of Low as High wears them; both welded, with tangents. */
	void BakeNormals(TConstArrayView<FSoup> High, TConstArrayView<FSoup> Low, int32 Size, TArray<FVector3f>& Normals)
	{
		auto At = [](const TArray<FVector3f>& Values, const int32* Corners, const FVector3f& W) { return Values[Corners[0]] * W.X + Values[Corners[1]] * W.Y + Values[Corners[2]] * W.Z; };
		TArray<FVector3f> Surface;
		TArray<uint8> Known;
		Surface.Init(FVector3f::ZeroVector, Size * Size);
		Known.Init(0, Size * Size);
		// The slack ring first, then the texels truly covered over it, so one chart's ring never eats into another.
		for (const float Slack : { 1.5f, 0.f })
		{
			for (const FSoup& Mesh : High)
			{
				ForTexels(Mesh, Size, Slack, [&](int32 Texel, const int32* Corners, const FVector3f& W)
				{
					const FVector3f N = At(Mesh.Normals, Corners, W);
					const FVector3f T = At(Mesh.Tangents, Corners, W);
					const FVector3f B = FVector3f::CrossProduct(N, T) * Mesh.Signs[Corners[0]];
					const FVector3f& Scanned = Normals[Texel];
					Surface[Texel] = (T * Scanned.X + B * Scanned.Y + N * Scanned.Z).GetSafeNormal(UE_SMALL_NUMBER, N);
					Known[Texel] = 1;
				});
			}
		}
		TArray<FVector3f> Out;
		TArray<uint8> Written;
		Out.Init(FVector3f::UpVector, Size * Size);
		Written.Init(0, Size * Size);
		for (const float Slack : { 1.5f, 0.f })
		{
			for (const FSoup& Mesh : Low)
			{
				ForTexels(Mesh, Size, Slack, [&](int32 Texel, const int32* Corners, const FVector3f& W)
				{
					if (!Known[Texel])
					{
						return;
					}
					// The engine lights with X * T + Y * B + Z * N, none of them made unit length again: solved for X, Y, Z.
					const FVector3f N = At(Mesh.Normals, Corners, W);
					const FVector3f T = At(Mesh.Tangents, Corners, W);
					const FVector3f B = FVector3f::CrossProduct(N, T) * Mesh.Signs[Corners[0]];
					const float Volume = FVector3f::DotProduct(T, FVector3f::CrossProduct(B, N));
					if (FMath::Abs(Volume) < 1.e-4f)
					{
						return;
					}
					const FVector3f& Wanted = Surface[Texel];
					const FVector3f Local = FVector3f(FVector3f::DotProduct(Wanted, FVector3f::CrossProduct(B, N)), FVector3f::DotProduct(Wanted, FVector3f::CrossProduct(N, T)),
						FVector3f::DotProduct(Wanted, FVector3f::CrossProduct(T, B))) / Volume;
					Out[Texel] = FVector3f(Local.X, Local.Y, FMath::Max(Local.Z, 0.1f)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
					Written[Texel] = 1;
				});
			}
		}
		// Spread past the charts' edges, so the mips never blend in the flat ground between them.
		for (int32 Step = 0; Step < 6; ++Step)
		{
			const TArray<FVector3f> Before = Out;
			const TArray<uint8> Had = Written;
			for (int32 Y = 0; Y < Size; ++Y)
			{
				for (int32 X = 0; X < Size; ++X)
				{
					const int32 Texel = Y * Size + X;
					if (Had[Texel])
					{
						continue;
					}
					FVector3f Sum = FVector3f::ZeroVector;
					for (const FIntPoint Side : { FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1) })
					{
						const int32 Next = ((Y + Side.Y + Size) % Size) * Size + (X + Side.X + Size) % Size;
						Sum += Had[Next] ? Before[Next] : FVector3f::ZeroVector;
					}
					if (!Sum.IsZero())
					{
						Out[Texel] = Sum.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
						Written[Texel] = 1;
					}
				}
			}
		}
		Normals = MoveTemp(Out);
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Materials.

	/**
	 * M_SC_Scan: every opaque scan's master: its colour (roughness in alpha) and normal map, times the vertices' shade (its
	 * foot dark with earth) and a lightness of its own per piece, so a row of one drum is not one drum copied.
	 */
	UMaterial* ScanMaster()
	{
		const FString Name = TEXT("M_SC_Scan");
		const FString Recipe = FString::Printf(TEXT("%s|1"), *Name);
		if (IsCurrent(Name, Recipe, { Name }))
		{
			return LoadScanAsset<UMaterial>(Name);
		}
		UTexture2D* const White = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
		UTexture2D* const Flat = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineMaterials/DefaultNormal.DefaultNormal"));
		UMaterial* Material = White && Flat ? IronveilMapMaterials::New(ScanRoot, Name) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin UV = Graph.TexCoord(0);
		const FIronveilMaterialPin Color = Graph.TextureParameter(TEXT("Color"), White, UV);
		const FIronveilMaterialPin Normal = Graph.TextureParameter(TEXT("Normal"), Flat, UV, /*bNormalMap*/ true);
		const FIronveilMaterialPin Vertex = Graph.VertexColor();
		const FIronveilMaterialPin Shade = Graph.Power({ Vertex.Expression, 0 }, 2.2f);
		const FIronveilMaterialPin Light = Graph.Lerp(Graph.Scalar(0.88f), Graph.Scalar(1.08f), Graph.PerInstanceRandom());
		Graph.Output(Graph.Mul(Graph.Mul({ Color.Expression, 0 }, Shade), Light), MP_BaseColor);
		Graph.Output({ Color.Expression, 4 }, MP_Roughness);
		Graph.Output(Graph.Scalar(0.4f), MP_Specular);
		Graph.Output({ Normal.Expression, 0 }, MP_Normal);
		Material = IronveilMapMaterials::Finish(Material, Graph);
		if (Material)
		{
			RememberRecipe(Name, Recipe);
		}
		return Material;
	}

	UMaterialInterface* SaveInstance(UMaterialInterface* Parent, const FString& Name, const TCHAR* ColorName, UTexture2D* Color, const TCHAR* NormalName, UTexture2D* Normal)
	{
		UPackage* Package = Parent && Color && Normal ? IronveilEditorAssets::MakeFreshPackage(PackageOf(Name), FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Instance->SetParentEditorOnly(Parent);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(ColorName), Color);
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(NormalName), Normal);
		Instance->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Instance) ? Instance : nullptr;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Rocks, dead wood and yard things.

	/** Where a piece's origin stands on its scan. */
	enum class EStand : uint8
	{
		/** Under its lowest point. */
		Foot,
		/** A quarter of its height up: the ground's line on a rock. */
		Sunk,
		/** Where the scan's own ground was (its Y = 0). */
		AsScanned,
		/** Left where it was in the scan, only turned and moved by Shift. */
		Mounted
	};

	struct FPiece
	{
		EMapScan Kind;
		const TCHAR* Name;
		/** The glTF nodes it is made of (ends of their names); empty for the whole model. */
		TArray<FString> Nodes;
		TArray<int32> Triangles;
		EStand Stand = EStand::Foot;
		float Yaw = 0.f;
		/** Made to stand in this box (cm), where a drawn prop's place expects its size; zero keeps the scan's. */
		FVector3f Fit = FVector3f::ZeroVector;
		EIronveilMeshCollision Collision = EIronveilMeshCollision::Simple;
		FVector3f Shift = FVector3f::ZeroVector;
		/** Parts wearing this glTF material are left out (a grille cut out by an alpha the opaque master has no use for). */
		int32 WithoutMaterial = INDEX_NONE;
		/** Tipped over from standing on its edge (a tyre scanned on its tread) to lying flat. */
		bool bLaid = false;
		/** The node with its window panes, drawn in M_SC_Glass and never solid; null where it has none. */
		const TCHAR* Panes = nullptr;
		/** What a Simple collision is made of (cm, on its origin); empty for the box round the whole piece. */
		TArray<FBox3f> Solids;
	};

	struct FModel
	{
		const TCHAR* Folder;
		const TCHAR* Name;
		/** Its textures' shared name; empty where it is the folder's. */
		FString Stem;
		int32 TextureSize = 1024;
		FGrade Grade;
		TArray<FPiece> Pieces;
		TArray<FPaintOut> PaintOuts;
		/** The reduced pieces' normal map baked from the full ones; only where no two parts share a place on the texture. */
		bool bBake = false;
		/** One of our own (Tools/BuildVehicles.py, VehicleModels.py, ChurnModel.py), not a download. */
		bool bMade = false;

		FString Source() const { return (bMade ? MadeFolder() : SourceFolder()) / Folder; }
	};

	TArray<FModel> Models()
	{
		using ECollide = EIronveilMeshCollision;
		TArray<FModel> Out;
		// Grey granite (the reference's boulders are about sRGB 150, 146, 138 in the sun): the scans are ochre and rust. The
		// map's strong sun lifts a stone by half again, so its own colour lies well below that (at 0.57 it stood white, at
		// 0.39 it still drew the eye across a meadow before anything else did).
		FGrade Granite;
		Granite.Mean = FLinearColor(0.32f, 0.305f, 0.27f);
		Granite.Match = 1.f;
		Granite.Desaturate = 0.72f;
		Granite.LeastRoughness = 0.7f;
		const TArray<int32> Boulder = { 2400, 800, 260, 90 };
		Out.Add({ TEXT("boulder_01"), TEXT("BoulderA"), FString(), 1024, Granite, { { EMapScan::BoulderA, TEXT("BoulderA"), {}, Boulder, EStand::Sunk, 90.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		Out.Add({ TEXT("namaqualand_boulder_03"), TEXT("BoulderB"), FString(), 1024, Granite, { { EMapScan::BoulderB, TEXT("BoulderB"), {}, Boulder, EStand::Sunk, 90.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		Out.Add({ TEXT("namaqualand_boulder_04"), TEXT("BoulderC"), FString(), 1024, Granite, { { EMapScan::BoulderC, TEXT("BoulderC"), {}, Boulder, EStand::Sunk, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		{
			FGrade Mossy;
			Mossy.Mean = FLinearColor(0.35f, 0.345f, 0.27f);
			Mossy.Match = 0.8f;
			Mossy.Desaturate = 0.3f;
			Mossy.LeastRoughness = 0.75f;
			FModel Set{ TEXT("rock_moss_set_01"), TEXT("MossRock"), FString(), 2048, Mossy, {}, {}, true };
			const TCHAR* const Names[] = { TEXT("MossRockA"), TEXT("MossRockB"), TEXT("MossRockC"), TEXT("MossRockD"), TEXT("MossRockE"), TEXT("MossRockF") };
			for (int32 Index = 0; Index < 6; ++Index)
			{
				Set.Pieces.Add({ static_cast<EMapScan>(static_cast<int32>(EMapScan::MossRockA) + Index), Names[Index], { FString::Printf(TEXT("rock%02d"), Index + 1) }, { 1500, 500, 170, 70 },
					EStand::Sunk, 0.f, FVector3f::ZeroVector, ECollide::Exact });
			}
			Out.Add(MoveTemp(Set));
		}
		{
			FGrade Lichened;
			// As scanned they flash white in the sun between dark trunks.
			Lichened.Mean = FLinearColor(0.35f, 0.34f, 0.3f);
			Lichened.Match = 0.95f;
			Lichened.Desaturate = 0.1f;
			Lichened.LeastRoughness = 0.75f;
			FModel Set{ TEXT("rock_moss_set_02"), TEXT("Stone"), FString(), 2048, Lichened, {}, {}, true };
			const TCHAR* const Names[] = { TEXT("StoneA"), TEXT("StoneB"), TEXT("StoneC"), TEXT("StoneD"), TEXT("StoneE"), TEXT("StoneF"), TEXT("StoneG") };
			for (int32 Index = 0; Index < 7; ++Index)
			{
				Set.Pieces.Add({ static_cast<EMapScan>(static_cast<int32>(EMapScan::StoneA) + Index), Names[Index], { FString::Printf(TEXT("rock%02d"), Index + 7) }, { 1000, 350, 120 },
					EStand::Sunk, 0.f, FVector3f::ZeroVector, ECollide::Exact });
			}
			Out.Add(MoveTemp(Set));
		}
		FGrade Wood;
		Wood.LeastRoughness = 0.7f;
		Out.Add({ TEXT("tree_stump_01"), TEXT("StumpA"), FString(), 1024, Wood, { { EMapScan::StumpA, TEXT("StumpA"), {}, { 2200, 750, 240 }, EStand::AsScanned, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		Out.Add({ TEXT("tree_stump_02"), TEXT("StumpB"), FString(), 1024, Wood, { { EMapScan::StumpB, TEXT("StumpB"), {}, { 2200, 750, 240 }, EStand::AsScanned, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		Out.Add({ TEXT("dead_tree_trunk"), TEXT("TrunkA"), FString(), 1024, Wood, { { EMapScan::TrunkA, TEXT("TrunkA"), {}, { 1600, 550, 180 }, EStand::AsScanned, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		Out.Add({ TEXT("dead_tree_trunk_02"), TEXT("TrunkB"), FString(), 1024, Wood, { { EMapScan::TrunkB, TEXT("TrunkB"), {}, { 2600, 900, 280 }, EStand::AsScanned, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		// The bank was scanned in red clay; the slice's soil is brown.
		FGrade Soil = Wood;
		Soil.Desaturate = 0.3f;
		Soil.Mean = FLinearColor(0.32f, 0.265f, 0.205f);
		Soil.Match = 0.9f;
		Out.Add({ TEXT("root_cluster_01"), TEXT("RootBank"), FString(), 2048, Soil, { { EMapScan::RootBank, TEXT("RootBank"), {}, { 5200, 1700, 450 }, EStand::AsScanned, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, true });
		Out.Add({ TEXT("dry_branches_medium_01"), TEXT("Branches"), FString(), 512, Wood,
			{ { EMapScan::BranchA, TEXT("BranchA"), { TEXT("_a") }, { 520, 160 }, EStand::Foot, 0.f, FVector3f::ZeroVector, ECollide::None },
				{ EMapScan::BranchB, TEXT("BranchB"), { TEXT("_b") }, { 360, 110 }, EStand::Foot, 0.f, FVector3f::ZeroVector, ECollide::None },
				{ EMapScan::BranchC, TEXT("BranchC"), { TEXT("_c") }, { 360, 110 }, EStand::Foot, 0.f, FVector3f::ZeroVector, ECollide::None } }, {}, true });

		const FGrade Plain;
		// The drums stand in the drawn drum's box (58 cm across, 88 high), so either can take the other's place.
		const FVector3f DrumBox(59.f, 59.f, 88.f);
		// The red one's warning signs painted out: they would promise a drum that explodes when it is shot.
		Out.Add({ TEXT("Barrel_01"), TEXT("DrumRed"), TEXT("Barrel_01_explosive"), 1024, Plain, { { EMapScan::DrumRed, TEXT("DrumRed"), {}, { 1300, 450, 130 }, EStand::Foot, 0.f, DrumBox } },
			{ PaintOut(0.175f, 0.055f, 0.325f, 0.205f, 0.f, 0.22f), PaintOut(0.175f, 0.515f, 0.325f, 0.665f, 0.f, 0.2f) } });
		Out.Add({ TEXT("Barrel_02"), TEXT("DrumPlastic"), FString(), 1024, Plain, { { EMapScan::DrumPlastic, TEXT("DrumPlastic"), {}, { 1300, 450, 130 }, EStand::Foot, 0.f, DrumBox } } });
		Out.Add({ TEXT("barrel_03"), TEXT("DrumSteel"), FString(), 1024, Plain, { { EMapScan::DrumSteel, TEXT("DrumSteel"), {}, { 1473, 450, 130 }, EStand::Foot, 0.f, DrumBox } } });
		Out.Add({ TEXT("concrete_road_barrier"), TEXT("BarrierA"), FString(), 1024, Plain, { { EMapScan::BarrierA, TEXT("BarrierA"), {}, { 1800, 550, 160 }, EStand::Foot, 0.f, FVector3f::ZeroVector, ECollide::Exact } } });
		Out.Add({ TEXT("concrete_road_barrier_02"), TEXT("BarrierB"), FString(), 1024, Plain, { { EMapScan::BarrierB, TEXT("BarrierB"), {}, { 1800, 550, 160 }, EStand::Foot, 0.f, FVector3f::ZeroVector, ECollide::Exact } } });
		Out.Add({ TEXT("old_tyre"), TEXT("Tyre"), FString(), 512, Plain, { { EMapScan::Tyre, TEXT("Tyre"), {}, { 900, 520, 160 }, EStand::Foot, 0.f, FVector3f(66.f, 66.f, 19.f), ECollide::Simple, FVector3f::ZeroVector, INDEX_NONE, true } } });
		Out.Add({ TEXT("propane_tank"), TEXT("GasTank"), FString(), 512, Plain, { { EMapScan::GasTank, TEXT("GasTank"), {}, { 1400, 450, 130 } } },
			{ PaintOut(0.275f, 0.495f, 0.385f, 0.59f, 0.f, 0.15f), PaintOut(0.42f, 0.49f, 0.465f, 0.59f, 0.f, 0.15f) } });
		Out.Add({ TEXT("utility_box_01"), TEXT("UtilityBoxA"), FString(), 1024, Plain, { { EMapScan::UtilityBoxA, TEXT("UtilityBoxA"), {}, { 1500, 480, 130 }, EStand::Foot, 180.f } } });
		Out.Add({ TEXT("utility_box_02"), TEXT("UtilityBoxB"), FString(), 1024, Plain, { { EMapScan::UtilityBoxB, TEXT("UtilityBoxB"), {}, { 1900, 600, 160 }, EStand::Foot, 180.f } } });
		// The crate stands in the drawn crate's box (108 x 56 x 55), which stacks of three count on; its maker's brand gone.
		Out.Add({ TEXT("wooden_crate_02"), TEXT("Crate"), FString(), 1024, Plain, { { EMapScan::Crate, TEXT("Crate"), {}, { 1900, 600, 160 }, EStand::Foot, 90.f, FVector3f(108.f, 56.f, 55.f) } },
			{ PaintOut(0.012f, 0.725f, 0.148f, 0.852f, 0.f, 0.123f), PaintOut(0.235f, 0.725f, 0.368f, 0.852f, 0.f, 0.123f) } });
		Out.Add({ TEXT("wooden_military_crate"), TEXT("ArmyCrate"), FString(), 1024, Plain, { { EMapScan::ArmyCrate, TEXT("ArmyCrate"), {}, { 3000, 900, 220 }, EStand::Foot, 180.f } } });
		Out.Add({ TEXT("exterior_aircon_unit"), TEXT("AirCon"), TEXT("exterior_aircon_unit_rusted_01"), 1024, Plain,
			{ { EMapScan::AirCon, TEXT("AirCon"), { TEXT("rusted") }, { 2600, 800, 200 }, EStand::Mounted, 180.f, FVector3f::ZeroVector, ECollide::None, FVector3f(50.f, -5.f, 0.f), 3 } } });
		{
			// Solid as far up as it is full: in a box up to its knot whoever landed beside a heap stood on air (drop gate 6).
			FPiece Bag{ EMapScan::TrashBag, TEXT("TrashBag"), {}, { 900, 320, 100 } };
			Bag.Solids = { FBox3f(FVector3f(-22.f, -19.f, 0.f), FVector3f(22.f, 19.f, 26.f)) };
			Out.Add({ TEXT("trashbag"), TEXT("TrashBag"), FString(), 512, Plain, { Bag } });
		}
		{
			// The bag's bright red and buff dusted down; the maker's name and mark painted out.
			FGrade Dusty;
			Dusty.Desaturate = 0.45f;
			Dusty.Mean = FLinearColor(0.56f, 0.5f, 0.42f);
			Dusty.Match = 0.5f;
			Out.Add({ TEXT("cement_bag"), TEXT("CementBag"), FString(), 512, Dusty, { { EMapScan::CementBag, TEXT("CementBag"), {}, { 844, 300, 90 }, EStand::Foot, 90.f } },
				{ PaintOut(0.69f, 0.435f, 0.755f, 0.508f, -0.5f, 0.065f), PaintOut(0.69f, 0.5f, 0.755f, 0.58f, -0.5f, 0.f), PaintOut(0.812f, 0.76f, 0.888f, 0.832f, -0.6f, -0.258f),
					PaintOut(0.812f, 0.822f, 0.888f, 0.905f, -0.6f, -0.32f) } });
		}
		// The generator's model name, its maker's plates and the starter's badge painted out.
		Out.Add({ TEXT("portable_generator"), TEXT("Generator"), FString(), 1024, Plain, { { EMapScan::Generator, TEXT("Generator"), {}, { 6000, 1900, 500, 160 }, EStand::Foot, 180.f } },
			{ PaintOut(0.373f, 0.961f, 0.456f, 0.997f, -0.078f, 0.f), PaintOut(0.448f, 0.961f, 0.53f, 0.997f, -0.153f, 0.f), PaintOut(0.302f, 0.858f, 0.345f, 0.881f, 0.07f, 0.f),
				PaintOut(0.703f, 0.541f, 0.744f, 0.581f, 0.0715f, -0.002f), PaintOut(0.728f, 0.717f, 0.818f, 0.747f, -0.083f, 0.f) } });
		Out.Add({ TEXT("metal_jerrycan"), TEXT("JerryCan"), FString(), 512, Plain, { { EMapScan::JerryCan, TEXT("JerryCan"), {}, { 1100, 350, 110 } } } });
		Out.Add({ TEXT("wooden_ladder"), TEXT("Ladder"), FString(), 512, Plain, { { EMapScan::Ladder, TEXT("Ladder"), {}, { 1300, 420, 130 }, EStand::Foot, 0.f, FVector3f::ZeroVector, ECollide::Exact } } });
		Out.Add({ TEXT("covered_car"), TEXT("CoveredCar"), FString(), 1024, Plain, { { EMapScan::CoveredCar, TEXT("CoveredCar"), {}, { 6500, 2200, 650, 200 }, EStand::Foot, -90.f, FVector3f::ZeroVector, ECollide::Exact } } });
		{
			// The vehicles as modelled, each on a sheet of its own (their full mesh is the near LOD, so nothing is baked).
			// Enamel and chrome are smoother than any scan.
			FGrade Enamel;
			Enamel.LeastRoughness = 0.26f;
			auto Vehicle = [&](EMapScan Kind, const TCHAR* Folder, const TCHAR* Name, const TCHAR* Panes, const TArray<int32>& Triangles, TArray<FBox3f> Solids)
			{
				FModel Model{ Folder, Name, FString(), 1024, Enamel, {}, {}, false, true };
				FPiece Piece{ Kind, Name, { Folder }, Triangles, EStand::Mounted };
				Piece.Panes = Panes;
				Piece.Solids = MoveTemp(Solids);
				Model.Pieces.Add(MoveTemp(Piece));
				Out.Add(MoveTemp(Model));
			};
			auto Solid = [](float X0, float Y0, float Z0, float X1, float Y1, float Z1) { return FBox3f(FVector3f(X0, Y0, Z0), FVector3f(X1, Y1, Z1)); };
			auto Both = [](TArray<FBox3f> Boxes, const TArray<FBox3f>& Sides)
			{
				for (const FBox3f& Side : Sides)
				{
					Boxes.Add(Side);
					Boxes.Add(FBox3f(FVector3f(Side.Min.X, -Side.Max.Y, Side.Min.Z), FVector3f(Side.Max.X, -Side.Min.Y, Side.Max.Z)));
				}
				return Boxes;
			};
			// The cabs are solid, glass and all: cover is cover. The beds are open boxes, to be climbed into.
			Vehicle(EMapScan::Pickup, TEXT("pickup"), TEXT("Pickup"), TEXT("pickup_glass"), { 12400, 4200, 1300, 380 },
				Both({ Solid(-83.f, -96.f, 34.f, 246.f, 96.f, 107.f), Solid(-81.f, -80.f, 107.f, 26.f, 80.f, 176.f), Solid(26.f, -84.f, 107.f, 52.f, 84.f, 138.f), Solid(-266.f, -95.f, 38.f, -83.f, 95.f, 66.f),
					Solid(-253.f, -95.f, 66.f, -245.f, 95.f, 106.f) }, { Solid(-253.f, 84.f, 66.f, -83.f, 96.f, 106.f) }));
			Vehicle(EMapScan::Lorry, TEXT("lorry"), TEXT("Lorry"), TEXT("lorry_glass"), { 13000, 4400, 1350, 390 },
				Both({ Solid(104.f, -98.f, 46.f, 276.f, 98.f, 127.f), Solid(105.f, -91.f, 127.f, 245.f, 91.f, 212.f), Solid(-291.f, -105.f, 86.f, 93.f, 105.f, 100.f), Solid(-290.f, -46.f, 62.f, 104.f, 46.f, 86.f),
					Solid(-293.f, -104.f, 100.f, -286.f, 104.f, 145.f), Solid(87.f, -104.f, 100.f, 96.f, 104.f, 194.f), Solid(-9.f, -94.f, 47.f, 57.f, 96.f, 86.f) },
					{ Solid(-291.f, 100.f, 100.f, 93.f, 107.f, 145.f) }));
			// Its cab is open at the sides: only its posts and roof stop a shot.
			Vehicle(EMapScan::Tractor, TEXT("tractor"), TEXT("Tractor"), TEXT("tractor_glass"), { 15200, 5000, 1550, 440 },
				Both({ Solid(12.f, -30.f, 56.f, 184.f, 30.f, 142.f), Solid(184.f, -23.f, 50.f, 208.f, 23.f, 77.f), Solid(-125.f, -52.f, 56.f, 12.f, 52.f, 101.f), Solid(-96.f, -23.f, 101.f, -46.f, 23.f, 146.f),
					Solid(0.f, -49.f, 96.f, 13.f, 49.f, 143.f), Solid(-115.f, -57.f, 236.f, 28.f, 57.f, 253.f) },
					{ Solid(76.f, 51.f, 0.f, 168.f, 77.f, 92.f), Solid(-175.f, 53.f, 0.f, -15.f, 99.f, 166.f), Solid(-106.f, 44.f, 118.f, -94.f, 53.f, 238.f), Solid(0.f, 43.f, 143.f, 12.f, 52.f, 238.f) }));
			// Nothing in its windows; its bonnet stands open in three steps and its right door hangs out, a run of boxes along it.
			Vehicle(EMapScan::Wreck, TEXT("wreck"), TEXT("Wreck"), nullptr, { 10700, 3600, 1100, 320 },
				Both({ Solid(-224.f, -80.f, 11.f, 214.f, 80.f, 75.f), Solid(-88.f, -60.f, 107.f, 26.f, 60.f, 123.f), Solid(76.f, -66.f, 75.f, 108.f, 66.f, 128.f), Solid(102.f, -65.f, 124.f, 134.f, 65.f, 156.f),
					Solid(128.f, -64.f, 146.f, 158.f, 64.f, 174.f), Solid(38.f, 78.f, 19.f, 60.f, 100.f, 77.f), Solid(22.f, 100.f, 19.f, 44.f, 124.f, 77.f), Solid(4.f, 124.f, 19.f, 26.f, 150.f, 77.f) },
					{ Solid(38.f, 58.f, 75.f, 62.f, 74.f, 97.f), Solid(16.f, 54.f, 95.f, 40.f, 68.f, 111.f), Solid(-110.f, 54.f, 75.f, -84.f, 74.f, 111.f) }));
			FModel Wheels{ TEXT("wheel"), TEXT("Wheel"), FString(), 1024, Plain, {}, {}, false, true };
			Wheels.Pieces.Add({ EMapScan::Wheel, TEXT("Wheel"), {}, { 1900, 850, 300, 100 }, EStand::Mounted });
			Wheels.Pieces.Add({ EMapScan::Rim, TEXT("Rim"), { TEXT("wheel_rim") }, { 1600, 800, 260, 80 }, EStand::Mounted });
			Out.Add(MoveTemp(Wheels));
			// Solid where it is placed: a row of them is one box.
			FModel Churns{ TEXT("churn"), TEXT("Churn"), FString(), 1024, Plain, {}, {}, false, true };
			Churns.Pieces.Add({ EMapScan::Churn, TEXT("Churn"), { TEXT("can"), TEXT("lid") }, { 900, 320, 90 }, EStand::Mounted, 0.f, FVector3f::ZeroVector, ECollide::None });
			Churns.Pieces.Add({ EMapScan::ChurnOpen, TEXT("ChurnOpen"), { TEXT("can"), TEXT("mouth"), TEXT("lid_off") }, { 1040, 380, 110 }, EStand::Mounted, 0.f, FVector3f::ZeroVector, ECollide::None });
			Out.Add(MoveTemp(Churns));
			FModel Yard{ TEXT("yard"), TEXT("Yard"), FString(), 2048, Plain, {}, {}, false, true };
			// No third level for the stacks: with a dozen triangles a log they came apart into loose shards (2026-12-25).
			Yard.Pieces.Add({ EMapScan::Cordwood, TEXT("Cordwood"), { TEXT("cordwood") }, { 1200, 620 }, EStand::Mounted });
			Yard.Pieces.Add({ EMapScan::Firewood, TEXT("Firewood"), { TEXT("firewood") }, { 1200, 560 }, EStand::Mounted });
			Yard.Pieces.Add({ EMapScan::Skip, TEXT("Skip"), { TEXT("skip") }, { 2700, 900, 260 }, EStand::Mounted });
			Yard.Pieces.Add({ EMapScan::GravelHeap, TEXT("GravelHeap"), { TEXT("heap") }, { 1200, 420, 130 }, EStand::Mounted, 0.f, FVector3f::ZeroVector, ECollide::Exact });
			Yard.Pieces.Add({ EMapScan::LeaningLadder, TEXT("LeaningLadder"), { TEXT("ladder") }, { 700, 240, 60 }, EStand::Mounted, 0.f, FVector3f::ZeroVector, ECollide::Exact });
			Yard.Pieces.Add({ EMapScan::Trailer, TEXT("Trailer"), { TEXT("trailer") }, { 5000, 1700, 520, 150 }, EStand::Mounted, 0.f, FVector3f::ZeroVector, ECollide::Exact });
			Yard.Pieces.Add({ EMapScan::Pallet, TEXT("Pallet"), { TEXT("pallet") }, { 400, 200, 60 }, EStand::Mounted });
			Yard.Pieces.Add({ EMapScan::PalletStack, TEXT("PalletStack"), { TEXT("stack") }, { 2200, 1100, 760 }, EStand::Mounted });
			Out.Add(MoveTemp(Yard));
			Out.Add({ TEXT("bale"), TEXT("Bale"), FString(), 1024, Plain, { { EMapScan::Bale, TEXT("Bale"), {}, { 720, 360, 120 }, EStand::Mounted, 0.f, FVector3f::ZeroVector, ECollide::Exact } }, {}, false, true });
		}
		return Out;
	}

	/** Turned, stood on its origin and sized as the piece asks. */
	void Settle(FSoup& Mesh, const FPiece& Piece)
	{
		const FQuat4f Turn = FQuat4f(FVector3f::UpVector, FMath::DegreesToRadians(Piece.Yaw)) * FQuat4f(FVector3f::ForwardVector, Piece.bLaid ? UE_HALF_PI : 0.f);
		for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
		{
			Mesh.Positions[Index] = Turn.RotateVector(Mesh.Positions[Index]);
			Mesh.Normals[Index] = Turn.RotateVector(Mesh.Normals[Index]);
		}
		const FBox3f Box = Mesh.Bounds();
		const FVector3f Size = Box.GetSize();
		const FVector3f Scale = Piece.Fit.IsZero() ? FVector3f::OneVector : FVector3f(Piece.Fit.X / Size.X, Piece.Fit.Y / Size.Y, Piece.Fit.Z / Size.Z);
		FVector3f Origin(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
		switch (Piece.Stand)
		{
		case EStand::Sunk:
			Origin.Z = FMath::Lerp(Box.Min.Z, Box.Max.Z, 0.25f);
			break;
		case EStand::AsScanned:
			Origin.Z = 0.f;
			break;
		case EStand::Mounted:
			Origin = FVector3f::ZeroVector;
			break;
		default:
			break;
		}
		for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
		{
			Mesh.Positions[Index] = (Mesh.Positions[Index] - Origin) * Scale + Piece.Shift;
			Mesh.Normals[Index] = (Mesh.Normals[Index] / Scale).GetSafeNormal();
		}
	}

	/** Its triangles as one section, each vertex shaded: dark at its foot and underneath, where earth and shadow lie. */
	void ToBuilder(const FSoup& Mesh, const FPiece& Piece, FIronveilMeshBuilder& Out, int32 Section = 0)
	{
		const int32 First = Out.NumVertices();
		const bool bGrounded = Piece.Stand != EStand::Mounted;
		for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
		{
			const FVector3f& P = Mesh.Positions[Index];
			const FVector3f& N = Mesh.Normals[Index];
			const float Foot = bGrounded ? FMath::Lerp(0.72f, 1.f, FMath::SmoothStep(0.f, 26.f, P.Z)) : 1.f;
			const float Under = FMath::Lerp(1.f, 0.8f, FMath::Clamp(-N.Z, 0.f, 1.f));
			const float Shade = Foot * Under;
			// The foot's shade browner than it is dark: splashed earth.
			const FLinearColor Color(FMath::Pow(Shade, 0.85f), FMath::Pow(Shade, 0.95f), FMath::Pow(Shade, 1.1f), 1.f);
			const int32 Vertex = Out.AddVertex(P, N, Color, Mesh.UVs[Index]);
			Out.SetTangent(Vertex, Mesh.Tangents[Index], Mesh.Signs[Index]);
		}
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32 A = Mesh.Indices[Triangle * 3];
			const int32 B = Mesh.Indices[Triangle * 3 + 1];
			const int32 C = Mesh.Indices[Triangle * 3 + 2];
			Out.AddTriangle(Section, First + A, First + B, First + C, Mesh.Normals[A] + Mesh.Normals[B] + Mesh.Normals[C]);
		}
	}

	/** From how large on the screen each LOD is drawn: a metre-wide thing keeps its full mesh to about 5 m, a boulder to 9 m. */
	TArray<float> ScreenSizesFor(int32 Count)
	{
		const TArray<float> Sizes = { 1.f, 0.22f, 0.07f, 0.028f };
		return TArray<float>(Sizes.GetData(), FMath::Min(Count, Sizes.Num()));
	}

	FString MeshName(const TCHAR* Name) { return FString(TEXT("SM_SC_")) + Name; }

	void LogMade(const TCHAR* Name, TConstArrayView<FIronveilMeshBuilder> LODs)
	{
		FString Counts;
		for (const FIronveilMeshBuilder& LOD : LODs)
		{
			Counts += FString::Printf(TEXT("%s%d"), Counts.IsEmpty() ? TEXT("") : TEXT("/"), LOD.NumTriangles());
		}
		const FBox3f Box = LODs[0].GetBounds();
		UE_LOG(LogIronveilContent, Display, TEXT("Scan|%s|%s tris|%.0f x %.0f x %.0f cm|from %.0f up"), Name, *Counts, Box.GetSize().X, Box.GetSize().Y, Box.GetSize().Z, Box.Min.Z);
	}

	UStaticMesh* SavePiece(const TCHAR* Name, const TArray<FIronveilMeshBuilder>& LODs, const TArray<UMaterialInterface*>& Materials, EIronveilMeshCollision Collision, int32 CollisionSections = -1,
		int32 ShadowLODs = -1, const TArray<FBox3f>& Solids = {})
	{
		TArray<const FIronveilMeshBuilder*> Pointers;
		for (const FIronveilMeshBuilder& LOD : LODs)
		{
			Pointers.Add(&LOD);
		}
		FIronveilMeshCollisionShapes Shapes;
		if (Collision == EIronveilMeshCollision::Simple)
		{
			Shapes.Boxes = Solids.IsEmpty() ? TArray<FBox3f>{ LODs[0].GetBounds() } : Solids;
		}
		LogMade(Name, LODs);
		return IronveilMeshAssets::SaveStaticMesh(PackageOf(MeshName(Name)), Pointers, ScreenSizesFor(LODs.Num()), Materials, Collision, Shapes, CollisionSections, /*bFullPrecisionUVs*/ true, ShadowLODs);
	}

	/** One line that changes when anything a model is made from does. */
	FString RecipeOf(const FModel& Model)
	{
		FString Out = FString::Printf(TEXT("v%d|%s|%s|%d|%d|%s %.3f %.3f %.3f %.3f"), RecipeVersion, Model.Folder, *Model.Stem, Model.TextureSize, Model.bBake, *Model.Grade.Mean.ToString(),
			Model.Grade.Match, Model.Grade.Desaturate, Model.Grade.Shade, Model.Grade.LeastRoughness);
		for (const FPiece& Piece : Model.Pieces)
		{
			Out += FString::Printf(TEXT("|%s %s %d %.1f %s %d %s %d %d"), Piece.Name, *FString::Join(Piece.Nodes, TEXT("+")), static_cast<int32>(Piece.Stand), Piece.Yaw, *Piece.Fit.ToString(),
				static_cast<int32>(Piece.Collision), *Piece.Shift.ToString(), Piece.WithoutMaterial, Piece.bLaid);
			for (const int32 Count : Piece.Triangles)
			{
				Out += FString::Printf(TEXT(" %d"), Count);
			}
			Out += Piece.Panes ? TEXT(" panes") : TEXT("");
			for (const FBox3f& Box : Piece.Solids)
			{
				Out += FString::Printf(TEXT(" [%s %s]"), *Box.Min.ToCompactString(), *Box.Max.ToCompactString());
			}
		}
		for (const FPaintOut& Mark : Model.PaintOuts)
		{
			Out += FString::Printf(TEXT("|%s %s %s"), *Mark.To.Min.ToString(), *Mark.To.Max.ToString(), *Mark.Offset.ToString());
		}
		return Out;
	}

	/**
	 * M_SC_Glass: the vehicles' panes, one look for all (Tools/VehicleModels.py paints its dust, the amount in alpha):
	 * dark glass over a dark cab, about two thirds closed, which lets the seats and the wheel show and still reads as
	 * glass from across the yard; it closes up toward the sky's grey where one looks along it. One texture, one layer.
	 */
	UMaterialInterface* PaneLook()
	{
		const FString Folder = MadeFolder() / TEXT("glass");
		const FString Name = TEXT("M_SC_Glass");
		const FString Recipe = Name + TEXT("|2");
		if (IsCurrent(Name, Recipe, { Name, TEXT("T_SC_Glass") }, Folder))
		{
			return LoadScanAsset<UMaterial>(Name);
		}
		TArray<FLinearColor> Dust;
		constexpr int32 Size = 512;
		UTexture2D* const Sheet = LoadSquare(Folder / TEXT("textures/glass.png"), Size, true, {}, Dust) ? SaveTexture(TEXT("T_SC_Glass"), Size, Dust, false, false) : nullptr;
		UMaterial* Material = Sheet ? IronveilMapMaterials::New(ScanRoot, Name) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		IronveilMapMaterials::UseOnInstances(Material);
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		FIronveilMaterialGraph Graph(*Material);
		const FIronveilMaterialPin Sample = Graph.Texture(Sheet, Graph.TexCoord(0));
		const FIronveilMaterialPin Amount = { Sample.Expression, 4 };
		const FIronveilMaterialPin Along = Graph.Fresnel(4.f);
		const FIronveilMaterialPin Tint = Graph.Lerp(Graph.Color(FLinearColor(0.012f, 0.016f, 0.017f)), Graph.Color(FLinearColor(0.20f, 0.24f, 0.27f)), Along);
		Graph.Output(Graph.Lerp(Tint, Sample, Amount), MP_BaseColor);
		Graph.Output(Graph.Saturate(Graph.Add(Graph.Scalar(0.60f), Graph.Add(Graph.Mul(Amount, Graph.Scalar(0.35f)), Graph.Mul(Along, Graph.Scalar(0.35f))))), MP_Opacity);
		Graph.Output(Graph.Lerp(Graph.Scalar(0.07f), Graph.Scalar(0.75f), Amount), MP_Roughness);
		Graph.Output(Graph.Scalar(0.6f), MP_Specular);
		Material = IronveilMapMaterials::Finish(Material, Graph);
		if (Material)
		{
			RememberRecipe(Name, Recipe);
		}
		return Material;
	}

	bool MakeModel(const FModel& Model, UMaterial* Master, const FString& Recipe, IronveilMapScans::FLibrary& Library)
	{
		const FString Folder = Model.Source();
		const FString Textures = Folder / TEXT("textures");
		const FString Stem = Model.Stem.IsEmpty() ? FString(Model.Folder) : Model.Stem;
		FGltf File;
		if (!File.Load(Folder))
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Scans: the glTF in %s cannot be read."), *Folder);
			return false;
		}
		TArray<FSoup> Full;
		TArray<TArray<FSoup>> Reduced;
		TArray<FSoup> Near;
		for (const FPiece& Piece : Model.Pieces)
		{
			FSoup& Mesh = Full.Emplace_GetRef();
			bool bRead = Piece.Nodes.Num() == 0 && File.Append(FString(), Mesh);
			for (const FString& Node : Piece.Nodes)
			{
				bRead |= File.Append(Node, Mesh);
			}
			if (!bRead || Mesh.NumTriangles() == 0)
			{
				UE_LOG(LogIronveilContent, Warning, TEXT("Scans: %s has nothing for %s."), Model.Folder, Piece.Name);
				return false;
			}
			if (Piece.WithoutMaterial != INDEX_NONE)
			{
				FSoup Kept = Mesh;
				Kept.Indices.Reset();
				Kept.Materials.Reset();
				for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
				{
					if (Mesh.Materials[Triangle] != Piece.WithoutMaterial)
					{
						Kept.Indices.Append(&Mesh.Indices[Triangle * 3], 3);
						Kept.Materials.Add(Mesh.Materials[Triangle]);
					}
				}
				Mesh = MoveTemp(Kept);
			}
			Settle(Mesh, Piece);
			// One look on the whole piece.
			Mesh.Materials.Init(0, Mesh.NumTriangles());
			Weld(Mesh, true);
			TArray<FSoup>& LODs = Reduced.Emplace_GetRef();
			for (const int32 Target : Piece.Triangles)
			{
				FSoup LOD = Reduce(Mesh, Target);
				Weld(LOD, !Model.bBake);
				if (Model.bBake)
				{
					SmoothNormals(LOD);
				}
				ComputeTangents(LOD);
				LODs.Add(MoveTemp(LOD));
			}
			if (Model.bBake)
			{
				ComputeTangents(Mesh);
				Near.Add(LODs[0]);
			}
		}
		TArray<FLinearColor> Color;
		TArray<FVector3f> Normals;
		if (!PackColor(Textures, Stem, Model.TextureSize, Model.Grade, Model.PaintOuts, Color)
			|| !LoadNormals(Textures / Stem + TEXT("_nor_gl_2k.jpg"), Model.TextureSize, Model.PaintOuts, Normals))
		{
			return false;
		}
		if (Model.bBake)
		{
			BakeNormals(Full, Near, Model.TextureSize, Normals);
		}
		UTexture2D* const ColorMap = SaveTexture(FString(TEXT("T_SC_")) + Model.Name, Model.TextureSize, Color, false, false);
		UTexture2D* const NormalMap = SaveTexture(FString(TEXT("T_SC_")) + Model.Name + TEXT("_N"), Model.TextureSize, EncodeNormals(Normals), true, false);
		UMaterialInterface* const Look = SaveInstance(Master, FString(TEXT("MI_SC_")) + Model.Name, TEXT("Color"), ColorMap, TEXT("Normal"), NormalMap);
		if (!Look)
		{
			return false;
		}
		bool bOk = true;
		for (int32 Index = 0; Index < Model.Pieces.Num(); ++Index)
		{
			const FPiece& Piece = Model.Pieces[Index];
			FSoup Panes;
			TArray<UMaterialInterface*> Looks = { Look };
			if (Piece.Panes && File.Append(Piece.Panes, Panes))
			{
				if (UMaterialInterface* const PanesLook = PaneLook())
				{
					Settle(Panes, Piece);
					ComputeTangents(Panes);
					Looks.Add(PanesLook);
				}
			}
			TArray<FIronveilMeshBuilder> LODs;
			LODs.Reserve(Reduced[Index].Num());
			for (const FSoup& LOD : Reduced[Index])
			{
				FIronveilMeshBuilder& Into = LODs.Emplace_GetRef(Looks.Num());
				ToBuilder(LOD, Piece, Into);
				if (Looks.Num() > 1)
				{
					ToBuilder(Panes, Piece, Into, 1);
				}
			}
			UStaticMesh* const Mesh = SavePiece(Piece.Name, LODs, Looks, Piece.Collision, 1, -1, Piece.Solids);
			Library.Meshes[static_cast<int32>(Piece.Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		}
		if (bOk)
		{
			RememberRecipe(Model.Name, Recipe);
		}
		return bOk;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Scanned plants. Each leaf of a scan is a dense patch of its own over a cut-out photo: it is laid again as a strip of a
	// few quads down its length, the photo's cut keeping its edge; the stems go through the reducer.

	/** One scanned plant in a mesh: which, where its foot stands (cm), how it is turned and how big. */
	struct FSprig
	{
		const TCHAR* Node;
		FVector2f At = FVector2f::ZeroVector;
		float Yaw = 0.f;
		float Scale = 1.f;
	};

	struct FPlant
	{
		EMapScan Kind;
		const TCHAR* Name;
		TArray<FSprig> Sprigs;
		/** Its leaves' tint, as seen (white keeps the scan's). */
		FLinearColor Tint = FLinearColor::White;
		/** A leaf's strip has one row of vertices every so many centimetres (three to seven rows). */
		float RowEvery = 7.f;
		int32 StemTriangles = 120;
		/** How far its tips sway against a tree's (16 cm). */
		float Sway = 0.25f;
		/**
		 * The colours its leaves have turned, one or another taken leaf by leaf (some listed more than once, to weigh them), in
		 * Tint's place; none for a green one. A tint can only darken the scan's green, so these leaves wear their sheet bleached
		 * (M_BD_TurnedLeaves).
		 */
		TArray<FLinearColor> Turned;
	};

	struct FPlantSheet
	{
		const TCHAR* Folder;
		const TCHAR* Name;
		int32 TextureSize = 1024;
		FGrade Grade;
		TArray<FPlant> Plants;
		/** The leaves' colour times this, where the scan is darker than its plant. */
		float Lift = 1.f;
	};

	TArray<FPlantSheet> PlantSheets()
	{
		TArray<FPlantSheet> Out;
		FGrade Green;
		Green.Shade = 0.35f;
		Green.Desaturate = 0.12f;
		// Bracken as it goes over in October, frond by frond: a last olive, gold, straw, russet, dead brown. Any paler and
		// the plants on a sunlit wood floor looked like white birds from 15 m off (round 14).
		const FLinearColor Olive(0.62f, 0.6f, 0.22f);
		// The last still green, dulled: by the scan's own green they stood out of the brown floor as the one vivid thing on it.
		const FLinearColor Dull(0.42f, 0.47f, 0.2f);
		const FLinearColor Gold(0.95f, 0.62f, 0.2f);
		const FLinearColor Straw(0.74f, 0.49f, 0.21f);
		const FLinearColor Russet(0.78f, 0.36f, 0.14f);
		const FLinearColor Brown(0.52f, 0.31f, 0.17f);
		Out.Add({ TEXT("fern_02"), TEXT("Fern"), 1024, Green,
			{ { EMapScan::FernA, TEXT("FernA"), { { TEXT("_b"), FVector2f::ZeroVector, 0.f, 1.3f }, { TEXT("_d"), FVector2f(6.f, -4.f), 65.f, 1.15f } }, FLinearColor::White, 11.f, 120, 0.25f,
					{ Dull, Olive, Dull, Olive } },
				{ EMapScan::FernB, TEXT("FernB"), { { TEXT("_c"), FVector2f(-14.f, 0.f), 40.f, 1.25f }, { TEXT("_b"), FVector2f(44.f, 26.f), 200.f, 1.f } }, FLinearColor::White, 11.f, 120, 0.25f,
					{ Gold, Gold, Straw, Olive, Russet } },
				{ EMapScan::FernBronze, TEXT("FernBronze"), { { TEXT("_c"), FVector2f::ZeroVector, 120.f, 1.3f }, { TEXT("_d"), FVector2f(-5.f, 5.f), 10.f, 1.2f } }, FLinearColor::White, 11.f, 120, 0.25f,
					{ Russet, Brown, Russet, Straw, Brown } } } });
		FGrade Nettle = Green;
		Nettle.Desaturate = 0.2f;
		Out.Add({ TEXT("nettle_plant"), TEXT("Nettles"), 1024, Nettle,
			{ { EMapScan::Nettles, TEXT("Nettles"),
				{ { TEXT("tall_a"), FVector2f(0.f, 0.f), 0.f, 3.4f }, { TEXT("tall_b"), FVector2f(24.f, 12.f), 90.f, 3.1f }, { TEXT("medium_a"), FVector2f(-20.f, 18.f), 200.f, 3.8f },
					{ TEXT("tall_b"), FVector2f(-14.f, -24.f), 250.f, 2.8f }, { TEXT("medium_b"), FVector2f(18.f, -20.f), 140.f, 4.2f } },
				FLinearColor(0.96f, 0.9f, 0.7f), 12.f, 70 } }, 1.4f });
		Out.Add({ TEXT("shrub_03"), TEXT("SeedHeads"), 1024, Nettle,
			{ { EMapScan::SeedHeads, TEXT("SeedHeads"),
				{ { TEXT("_a"), FVector2f(0.f, 0.f), 0.f, 1.7f }, { TEXT("_b"), FVector2f(20.f, 10.f), 70.f, 1.6f }, { TEXT("_c"), FVector2f(-18.f, 14.f), 160.f, 1.8f },
					{ TEXT("_a"), FVector2f(-6.f, -22.f), 230.f, 1.5f }, { TEXT("_d"), FVector2f(16.f, -16.f), 300.f, 1.7f } },
				// Going over with the grass round them: as scanned they stood in it as bright lime discs.
				FLinearColor(0.68f, 0.55f, 0.36f), 9.f, 60 } } });
		Out.Add({ TEXT("shrub_02"), TEXT("Willow"), 1024, Nettle,
			{ { EMapScan::WillowA, TEXT("WillowA"), { { TEXT("_b"), FVector2f::ZeroVector, 0.f, 0.75f } }, FLinearColor(0.95f, 0.84f, 0.62f), 14.f, 420 },
				{ EMapScan::WillowB, TEXT("WillowB"), { { TEXT("_d"), FVector2f::ZeroVector, 0.f, 0.8f } }, FLinearColor(1.f, 0.8f, 0.52f), 14.f, 420 } } });
		return Out;
	}

	/** The triangles that share corners (place and texture alike), leaf by leaf and stem by stem. */
	TArray<TArray<int32>> SplitPatches(const FSoup& Mesh)
	{
		TArray<int32> Parent;
		Parent.SetNumUninitialized(Mesh.Positions.Num());
		for (int32 Index = 0; Index < Parent.Num(); ++Index)
		{
			Parent[Index] = Index;
		}
		auto Root = [&Parent](int32 Index)
		{
			while (Parent[Index] != Index)
			{
				Parent[Index] = Parent[Parent[Index]];
				Index = Parent[Index];
			}
			return Index;
		};
		for (int32 Corner = 0; Corner + 2 < Mesh.Indices.Num(); Corner += 3)
		{
			const int32 A = Root(Mesh.Indices[Corner]);
			Parent[Root(Mesh.Indices[Corner + 1])] = A;
			Parent[Root(Mesh.Indices[Corner + 2])] = A;
		}
		TMap<int32, int32> Known;
		TArray<TArray<int32>> Out;
		for (int32 Triangle = 0; Triangle < Mesh.NumTriangles(); ++Triangle)
		{
			const int32 Key = Root(Mesh.Indices[Triangle * 3]);
			int32& Patch = Known.FindOrAdd(Key, INDEX_NONE);
			if (Patch == INDEX_NONE)
			{
				Patch = Out.AddDefaulted();
			}
			Out[Patch].Add(Triangle);
		}
		return Out;
	}

	struct FLeafRow
	{
		FVector3f Position[3];
		FVector2f UV[3];
	};

	/** A leaf's strip: rows across it down its length, each at the patch's two edges and its middle. */
	struct FLeafStrip
	{
		TArray<FLeafRow> Rows;
		/** Which way the scan faces, for the strip's normals. */
		FVector3f Facing = FVector3f::UpVector;
		FVector3f Middle = FVector3f::ZeroVector;
		float Length = 0.f;
	};

	/**
	 * A row as wide as the widest of the rows From to To, its middle kept. Cut to its own width alone a round leaf of three
	 * rows, two of them at its very ends, came out a dark kite (round 14).
	 */
	FLeafRow WidestRow(TConstArrayView<FLeafRow> Rows, int32 Row, int32 From, int32 To)
	{
		FLeafRow Out = Rows[Row];
		for (int32 Other = FMath::Max(From, 0); Other <= FMath::Min(To, Rows.Num() - 1); ++Other)
		{
			const FLeafRow& Beside = Rows[Other];
			for (const int32 Edge : { 0, 2 })
			{
				const FVector2f Reach = Beside.UV[Edge] - Beside.UV[1];
				if (Reach.SizeSquared() > (Out.UV[Edge] - Out.UV[1]).SizeSquared())
				{
					Out.UV[Edge] = Out.UV[1] + Reach;
					Out.Position[Edge] = Out.Position[1] + (Beside.Position[Edge] - Beside.Position[1]);
				}
			}
		}
		return Out;
	}

	/** The patch cut into strips; false for one that closes on itself (a stem's tube) or is too small to be a leaf. */
	bool CutStrip(const FSoup& Mesh, TConstArrayView<int32> Patch, float RowEvery, FLeafStrip& Out)
	{
		// Its long way in the texture: the first principal axis of its corners there.
		FVector2f Mean = FVector2f::ZeroVector;
		FBox3f Box(ForceInit);
		for (const int32 Triangle : Patch)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				Mean += Mesh.UVs[Mesh.Indices[Triangle * 3 + Corner]];
				Box += Mesh.Positions[Mesh.Indices[Triangle * 3 + Corner]];
				Out.Facing += Mesh.Normals[Mesh.Indices[Triangle * 3 + Corner]];
			}
		}
		Mean /= static_cast<float>(Patch.Num() * 3);
		Out.Facing = Out.Facing.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		Out.Middle = Box.GetCenter();
		double XX = 0.0;
		double XY = 0.0;
		double YY = 0.0;
		for (const int32 Triangle : Patch)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const FVector2f D = Mesh.UVs[Mesh.Indices[Triangle * 3 + Corner]] - Mean;
				XX += D.X * D.X;
				XY += D.X * D.Y;
				YY += D.Y * D.Y;
			}
		}
		const float Angle = static_cast<float>(0.5 * FMath::Atan2(2.0 * XY, XX - YY));
		const FVector2f Along(FMath::Cos(Angle), FMath::Sin(Angle));
		const FVector2f Across(-Along.Y, Along.X);
		float Low = UE_BIG_NUMBER;
		float High = -UE_BIG_NUMBER;
		for (const int32 Triangle : Patch)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const float S = FVector2f::DotProduct(Mesh.UVs[Mesh.Indices[Triangle * 3 + Corner]] - Mean, Along);
				Low = FMath::Min(Low, S);
				High = FMath::Max(High, S);
			}
		}
		if (High - Low < 1.e-4f)
		{
			return false;
		}
		struct FCross
		{
			float T;
			FVector3f Position;
		};
		// Where the line across the patch at S meets its triangles' edges, side to side.
		auto CrossAt = [&](float S)
		{
			TArray<FCross> Crossings;
			for (const int32 Triangle : Patch)
			{
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 A = Mesh.Indices[Triangle * 3 + Corner];
					const int32 B = Mesh.Indices[Triangle * 3 + (Corner + 1) % 3];
					const float SA = FVector2f::DotProduct(Mesh.UVs[A] - Mean, Along) - S;
					const float SB = FVector2f::DotProduct(Mesh.UVs[B] - Mean, Along) - S;
					if ((SA < 0.f) == (SB < 0.f))
					{
						continue;
					}
					const float Share = SA / (SA - SB);
					Crossings.Add({ FVector2f::DotProduct(FMath::Lerp(Mesh.UVs[A], Mesh.UVs[B], Share) - Mean, Across), FMath::Lerp(Mesh.Positions[A], Mesh.Positions[B], Share) });
				}
			}
			Crossings.Sort([](const FCross& A, const FCross& B) { return A.T < B.T; });
			return Crossings;
		};
		// A stem's tube, unrolled in the texture, comes back to where it started: its two edges far nearer than the way round.
		const TArray<FCross> Waist = CrossAt(FMath::Lerp(Low, High, 0.5f));
		if (Waist.Num() < 2)
		{
			return false;
		}
		float Way = 0.f;
		for (int32 Index = 1; Index < Waist.Num(); ++Index)
		{
			Way += FVector3f::Distance(Waist[Index - 1].Position, Waist[Index].Position);
		}
		if (FVector3f::Distance(Waist[0].Position, Waist.Last().Position) < 0.45f * Way)
		{
			return false;
		}
		// Its length in the world, along its middle.
		TArray<TArray<FCross>> Cuts;
		constexpr int32 Samples = 9;
		FVector3f Last = FVector3f::ZeroVector;
		for (int32 Index = 0; Index < Samples; ++Index)
		{
			const TArray<FCross> Cut = CrossAt(FMath::Lerp(Low, High, FMath::Lerp(0.03f, 0.97f, static_cast<float>(Index) / (Samples - 1))));
			if (Cut.Num() < 2)
			{
				continue;
			}
			const FVector3f Here = (Cut[0].Position + Cut.Last().Position) * 0.5f;
			Out.Length += Last.IsZero() ? 0.f : FVector3f::Distance(Last, Here);
			Last = Here;
		}
		// Cut four times as finely as it is laid, so each row laid is as wide as the leaf anywhere near it.
		const int32 Rows = FMath::Clamp(1 + FMath::RoundToInt(Out.Length / RowEvery), 3, 7);
		constexpr int32 Finer = 4;
		const int32 FineRows = (Rows - 1) * Finer + 1;
		TArray<FLeafRow> Fine;
		for (int32 Row = 0; Row < FineRows; ++Row)
		{
			const float S = FMath::Lerp(Low, High, FMath::Lerp(0.015f, 0.985f, static_cast<float>(Row) / (FineRows - 1)));
			const TArray<FCross> Cut = CrossAt(S);
			if (Cut.Num() < 2)
			{
				continue;
			}
			FLeafRow& Strip = Fine.AddDefaulted_GetRef();
			for (int32 Column = 0; Column < 3; ++Column)
			{
				const float T = FMath::Lerp(Cut[0].T, Cut.Last().T, Column * 0.5f);
				int32 Next = 1;
				while (Next + 1 < Cut.Num() && Cut[Next].T < T)
				{
					++Next;
				}
				const float Span = Cut[Next].T - Cut[Next - 1].T;
				const float Share = Span > 1.e-7f ? FMath::Clamp((T - Cut[Next - 1].T) / Span, 0.f, 1.f) : 0.f;
				Strip.Position[Column] = FMath::Lerp(Cut[Next - 1].Position, Cut[Next].Position, Share);
				Strip.UV[Column] = Mean + Along * S + Across * T;
			}
		}
		if (Fine.Num() < Finer)
		{
			return false;
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const int32 At = Row * (Fine.Num() - 1) / (Rows - 1);
			Out.Rows.Add(WidestRow(Fine, At, At - Finer / 2, At + Finer / 2));
		}
		return true;
	}

	/** A plant's leaf or stem vertex: lit half by its own facing and half by the plant's rounded mass, swaying with its height. */
	struct FPlantLight
	{
		float Height = 60.f;
		float Radius = 40.f;
		FLinearColor Tint = FLinearColor::White;
		float Sway = 0.25f;

		FVector3f Normal(const FVector3f& P, FVector3f Own) const
		{
			const FVector3f Mass = (FVector3f(P.X / Radius, P.Y / Radius, 0.f) * 0.8f + FVector3f(0.f, 0.f, 0.75f)).GetSafeNormal();
			Own = FVector3f::DotProduct(Own, Mass) < 0.f ? -Own : Own;
			return (Own * 0.55f + Mass * 0.6f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
		}

		FLinearColor Color(const FVector3f& P) const
		{
			const float Up = FMath::Clamp(P.Z / Height, 0.f, 1.f);
			// Dark at its foot and in its middle, where its own leaves keep the light out.
			const float Out = FMath::Clamp(FVector2f(P.X, P.Y).Size() / Radius, 0.f, 1.f);
			const float Shade = FMath::Lerp(0.6f, 1.f, FMath::Clamp(0.65f * Up + 0.5f * Out, 0.f, 1.f));
			return FLinearColor(Tint.R * Shade, Tint.G * Shade, Tint.B * Shade, FMath::Pow(Up, 1.5f) * Sway);
		}
	};

	/**
	 * The strip in a mesh, Grow times its size about its middle; when bFar three of its rows, as wide as those left out, and
	 * no middle.
	 */
	void AddStrip(FIronveilMeshBuilder& Mesh, const FLeafStrip& Strip, const FPlantLight& Light, float Grow, bool bFar)
	{
		TArray<FLeafRow> Rows;
		const int32 Final = Strip.Rows.Num() - 1;
		if (bFar && Final > 1)
		{
			const int32 Half = Strip.Rows.Num() / 2;
			Rows = { WidestRow(Strip.Rows, 0, 0, Half - 1), WidestRow(Strip.Rows, Half, 1, Final - 1), WidestRow(Strip.Rows, Final, Half + 1, Final) };
		}
		else
		{
			Rows = Strip.Rows;
		}
		const TArray<int32> Columns = bFar ? TArray<int32>{ 0, 2 } : TArray<int32>{ 0, 1, 2 };
		TArray<int32> Before;
		for (int32 Row = 0; Row < Rows.Num(); ++Row)
		{
			const FLeafRow& Here = Rows[Row];
			const FLeafRow& Next = Rows[FMath::Min(Row + 1, Rows.Num() - 1)];
			const FLeafRow& Last = Rows[FMath::Max(Row - 1, 0)];
			const FVector3f Down = Next.Position[1] - Last.Position[1];
			TArray<int32> Now;
			for (const int32 Column : Columns)
			{
				const FVector3f Side = Column == 0 ? Here.Position[1] - Here.Position[0] : Column == 2 ? Here.Position[2] - Here.Position[1] : Here.Position[2] - Here.Position[0];
				FVector3f Own = FVector3f::CrossProduct(Down, Side).GetSafeNormal(UE_SMALL_NUMBER, Strip.Facing);
				Own = FVector3f::DotProduct(Own, Strip.Facing) < 0.f ? -Own : Own;
				const FVector3f P = Strip.Middle + (Here.Position[Column] - Strip.Middle) * Grow;
				const int32 Vertex = Mesh.AddVertex(P, Light.Normal(P, Own), Light.Color(P), Here.UV[Column]);
				// The way U and V run over the leaf, from its two directions across and down.
				const FVector2f DU = Here.UV[2] - Here.UV[0];
				const FVector2f DV = Next.UV[1] - Last.UV[1];
				const FVector3f Wide = Here.Position[2] - Here.Position[0];
				const float Area = FVector2f::CrossProduct(DU, DV);
				if (FMath::Abs(Area) > 1.e-10f)
				{
					const FVector3f AlongU = (Wide * DV.Y - Down * DU.Y) / Area;
					const FVector3f AlongV = (Down * DU.X - Wide * DV.X) / Area;
					const FVector3f& N = Mesh.GetVertices()[Vertex].Normal;
					const FVector3f Tangent = (AlongU - N * FVector3f::DotProduct(AlongU, N)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
					Mesh.SetTangent(Vertex, Tangent, FVector3f::DotProduct(FVector3f::CrossProduct(N, Tangent), AlongV) < 0.f ? -1.f : 1.f);
				}
				Now.Add(Vertex);
			}
			for (int32 Column = 1; Column < Now.Num() && Row > 0; ++Column)
			{
				Mesh.AddQuad(0, Before[Column - 1], Before[Column], Now[Column], Now[Column - 1], Strip.Facing);
			}
			Before = Now;
		}
	}

	bool MakePlant(const FGltf& File, const FPlant& Plant, UMaterialInterface* Look, IronveilMapScans::FLibrary& Library)
	{
		TArray<FLeafStrip> Leaves;
		FSoup Stems;
		FBox3f Box(ForceInit);
		for (const FSprig& Sprig : Plant.Sprigs)
		{
			FSoup Mesh;
			if (!File.Append(Sprig.Node, Mesh) || Mesh.NumTriangles() == 0)
			{
				UE_LOG(LogIronveilContent, Warning, TEXT("Scans: no plant %s for %s."), Sprig.Node, Plant.Name);
				return false;
			}
			// Its foot (the middle of what stands in the lowest tenth) set down at its place.
			const FBox3f Own = Mesh.Bounds();
			FVector3f Foot = FVector3f::ZeroVector;
			int32 Count = 0;
			for (const FVector3f& Position : Mesh.Positions)
			{
				if (Position.Z < FMath::Lerp(Own.Min.Z, Own.Max.Z, 0.1f))
				{
					Foot += Position;
					++Count;
				}
			}
			Foot = Count > 0 ? Foot / static_cast<float>(Count) : Own.GetCenter();
			Foot.Z = 0.f;
			const FQuat4f Turn(FVector3f::UpVector, FMath::DegreesToRadians(Sprig.Yaw));
			for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
			{
				Mesh.Positions[Index] = Turn.RotateVector(Mesh.Positions[Index] - Foot) * Sprig.Scale + FVector3f(Sprig.At.X, Sprig.At.Y, 0.f);
				Mesh.Normals[Index] = Turn.RotateVector(Mesh.Normals[Index]);
				Box += Mesh.Positions[Index];
			}
			Mesh.Materials.Init(0, Mesh.NumTriangles());
			Weld(Mesh, false);
			for (const TArray<int32>& Patch : SplitPatches(Mesh))
			{
				FLeafStrip Strip;
				if (CutStrip(Mesh, Patch, Plant.RowEvery, Strip))
				{
					Leaves.Add(MoveTemp(Strip));
					continue;
				}
				for (const int32 Triangle : Patch)
				{
					for (int32 Corner = 0; Corner < 3; ++Corner)
					{
						const int32 Index = Mesh.Indices[Triangle * 3 + Corner];
						Stems.Indices.Add(Stems.Positions.Add(Mesh.Positions[Index]));
						Stems.Normals.Add(Mesh.Normals[Index]);
						Stems.UVs.Add(Mesh.UVs[Index]);
					}
					Stems.Materials.Add(0);
				}
			}
		}
		if (Leaves.Num() == 0)
		{
			return false;
		}
		FPlantLight Light;
		Light.Height = FMath::Max(Box.Max.Z, 10.f);
		Light.Radius = FMath::Max(FMath::Max(Box.GetSize().X, Box.GetSize().Y) * 0.5f, 10.f);
		// Its stems straw where its leaves have turned.
		Light.Tint = Plant.Turned.Num() > 0 ? FLinearColor(0.55f, 0.38f, 0.2f) : Plant.Tint;
		Light.Sway = Plant.Sway;
		Weld(Stems, false);
		// Every leaf close by; farther off a half, then a fifth of them, each grown to cover for those left out.
		const float Shares[] = { 1.f, 0.55f, 0.26f };
		const float Grows[] = { 1.f, 1.26f, 1.65f };
		TArray<FIronveilMeshBuilder> LODs;
		LODs.Reserve(UE_ARRAY_COUNT(Shares));
		for (int32 LOD = 0; LOD < UE_ARRAY_COUNT(Shares); ++LOD)
		{
			FIronveilMeshBuilder& Mesh = LODs.Emplace_GetRef(1);
			for (int32 Index = 0; Index < Leaves.Num(); ++Index)
			{
				// Spread evenly through the plant whatever order the scan lists its leaves in.
				if (FMath::Frac(Index * 0.618034f) < Shares[LOD])
				{
					FPlantLight Leaf = Light;
					if (Plant.Turned.Num() > 0)
					{
						Leaf.Tint = Plant.Turned[FMath::FloorToInt(FMath::Frac(Index * 0.754878f + 0.31f) * Plant.Turned.Num()) % Plant.Turned.Num()];
					}
					AddStrip(Mesh, Leaves[Index], Leaf, Grows[LOD], LOD > 0);
				}
			}
			if (Stems.NumTriangles() == 0)
			{
				continue;
			}
			// At every LOD: the last one shows from some 5 m on, where leaves without a stem still hung in the air.
			FSoup Stem = Reduce(Stems, FMath::Max(Plant.StemTriangles >> LOD, 66));
			Weld(Stem, false);
			SmoothNormals(Stem);
			ComputeTangents(Stem);
			const int32 First = Mesh.NumVertices();
			for (int32 Index = 0; Index < Stem.Positions.Num(); ++Index)
			{
				const int32 Vertex = Mesh.AddVertex(Stem.Positions[Index], Stem.Normals[Index], Light.Color(Stem.Positions[Index]), Stem.UVs[Index]);
				Mesh.SetTangent(Vertex, Stem.Tangents[Index], Stem.Signs[Index]);
			}
			for (int32 Triangle = 0; Triangle < Stem.NumTriangles(); ++Triangle)
			{
				const int32* Corner = &Stem.Indices[Triangle * 3];
				Mesh.AddTriangle(0, First + Corner[0], First + Corner[1], First + Corner[2], Stem.Normals[Corner[0]] + Stem.Normals[Corner[1]] + Stem.Normals[Corner[2]]);
			}
		}
		UStaticMesh* const Mesh = SavePiece(Plant.Name, LODs, { Look }, EIronveilMeshCollision::None, -1, 2);
		Library.Meshes[static_cast<int32>(Plant.Kind)] = Mesh;
		return Mesh != nullptr;
	}

	FString RecipeOf(const FPlantSheet& Sheet)
	{
		FString Out = FString::Printf(TEXT("v%d|4|%s|%d|%.3f %.3f %.3f %.2f"), RecipeVersion, Sheet.Folder, Sheet.TextureSize, Sheet.Grade.Desaturate, Sheet.Grade.Match, Sheet.Grade.Shade, Sheet.Lift);
		for (const FPlant& Plant : Sheet.Plants)
		{
			Out += FString::Printf(TEXT("|%s %s %.1f %d %.2f"), Plant.Name, *Plant.Tint.ToString(), Plant.RowEvery, Plant.StemTriangles, Plant.Sway);
			for (const FLinearColor& Turned : Plant.Turned)
			{
				Out += TEXT(" ") + Turned.ToString();
			}
			for (const FSprig& Sprig : Plant.Sprigs)
			{
				Out += FString::Printf(TEXT(" %s %s %.0f %.2f"), Sprig.Node, *Sprig.At.ToString(), Sprig.Yaw, Sprig.Scale);
			}
		}
		return Out;
	}

	/** The trees' leaf master, in the art being made or the slice's own. */
	template <typename T>
	T* TreeArt(const TCHAR* Name)
	{
		for (const FString& Root : { IronveilMapArt::ArtRoot, FString(IronveilMapArt::SliceArtRoot) })
		{
			if (FPackageName::DoesPackageExist(Root / Name))
			{
				return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), *(Root / Name), Name));
			}
		}
		return nullptr;
	}

	/**
	 * A plant sheet's cut (in Color's alpha) kept to what the scan's own leaves and stems cover, and their colour spread past
	 * their edges. The photos' cut-outs run on into streaks and black wedges between the leaves, which a strip laid wider than
	 * its leaf picked up: nettles stood in the grass as black kites on stems (round 14).
	 */
	void CutToLeaves(const FGltf& File, const FPlantSheet& Sheet, TArray<FLinearColor>& Color)
	{
		const int32 Size = Sheet.TextureSize;
		TArray<uint8> Covered;
		Covered.Init(0, Color.Num());
		TSet<FString> Seen;
		for (const FPlant& Plant : Sheet.Plants)
		{
			for (const FSprig& Sprig : Plant.Sprigs)
			{
				bool bSeen = false;
				Seen.Add(Sprig.Node, &bSeen);
				FSoup Mesh;
				if (!bSeen && File.Append(Sprig.Node, Mesh))
				{
					ForTexels(Mesh, Size, 0.6f, [&Covered](int32 Texel, const int32*, const FVector3f&) { Covered[Texel] = 1; });
				}
			}
		}
		// The photo's rim, near black, takes the leaf's colour too.
		constexpr float Black = 0.009f;
		FLinearColor Sum = FLinearColor::Transparent;
		int32 Count = 0;
		TArray<uint8> Known;
		Known.Init(0, Color.Num());
		for (int32 Texel = 0; Texel < Color.Num(); ++Texel)
		{
			FLinearColor& Pixel = Color[Texel];
			Pixel.A = Covered[Texel] ? Pixel.A : 0.f;
			if (Pixel.A > 0.42f && FMath::Max3(Pixel.R, Pixel.G, Pixel.B) > Black)
			{
				Pixel = FLinearColor(Pixel.R * Sheet.Lift, Pixel.G * Sheet.Lift, Pixel.B * Sheet.Lift, Pixel.A);
				Known[Texel] = 1;
				Sum += Pixel;
				++Count;
			}
		}
		if (Count == 0)
		{
			return;
		}
		auto Wear = [&Color](int32 Texel, const FLinearColor& Worn) { Color[Texel] = FLinearColor(Worn.R, Worn.G, Worn.B, Color[Texel].A); };
		for (int32 Step = 0; Step < 10; ++Step)
		{
			const TArray<uint8> Had = Known;
			for (int32 Texel = 0; Texel < Color.Num(); ++Texel)
			{
				if (Had[Texel])
				{
					continue;
				}
				const int32 X = Texel % Size;
				const int32 Y = Texel / Size;
				FLinearColor Near = FLinearColor::Transparent;
				int32 Sides = 0;
				for (const FIntPoint Side : { FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1) })
				{
					const int32 Next = ((Y + Side.Y + Size) % Size) * Size + (X + Side.X + Size) % Size;
					if (Had[Next])
					{
						Near += Color[Next];
						++Sides;
					}
				}
				if (Sides > 0)
				{
					Wear(Texel, Near / static_cast<float>(Sides));
					Known[Texel] = 1;
				}
			}
		}
		for (int32 Texel = 0; Texel < Color.Num(); ++Texel)
		{
			if (!Known[Texel])
			{
				Wear(Texel, Sum / static_cast<float>(Count));
			}
		}
	}

	bool MakePlants(const FPlantSheet& Sheet, const FString& Recipe, IronveilMapScans::FLibrary& Library)
	{
		const FString Folder = SourceFolder() / Sheet.Folder;
		const FString Textures = Folder / TEXT("textures");
		FGltf File;
		TArray<FLinearColor> Color;
		TArray<FLinearColor> Cut;
		TArray<FVector3f> Normals;
		if (!File.Load(Folder) || !PackColor(Textures, Sheet.Folder, Sheet.TextureSize, Sheet.Grade, {}, Color)
			|| !LoadSquare(Textures / Sheet.Folder + TEXT("_alpha_2k.png"), Sheet.TextureSize, false, {}, Cut)
			|| !LoadNormals(Textures / Sheet.Folder + TEXT("_nor_gl_2k.jpg"), Sheet.TextureSize, {}, Normals))
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Scans: the plants in %s cannot be read."), *Folder);
			return false;
		}
		for (int32 Index = 0; Index < Color.Num(); ++Index)
		{
			Color[Index].A = Cut[Index].R;
		}
		CutToLeaves(File, Sheet, Color);
		UTexture2D* const ColorMap = SaveTexture(FString(TEXT("T_SC_")) + Sheet.Name, Sheet.TextureSize, Color, false, true);
		UTexture2D* const NormalMap = SaveTexture(FString(TEXT("T_SC_")) + Sheet.Name + TEXT("_N"), Sheet.TextureSize, EncodeNormals(Normals), true, false);
		UMaterialInterface* const Look = SaveInstance(TreeArt<UMaterial>(TEXT("M_BD_ScanLeaves")), FString(TEXT("MI_SC_")) + Sheet.Name, TEXT("Leaves"), ColorMap, TEXT("LeavesNormal"), NormalMap);
		UMaterialInterface* TurnedLook = nullptr;
		if (Sheet.Plants.ContainsByPredicate([](const FPlant& Plant) { return Plant.Turned.Num() > 0; }))
		{
			TurnedLook = SaveInstance(TreeArt<UMaterial>(TEXT("M_BD_TurnedLeaves")), FString(TEXT("MI_SC_")) + Sheet.Name + TEXT("Turned"), TEXT("Leaves"), ColorMap, TEXT("LeavesNormal"), NormalMap);
		}
		bool bOk = Look != nullptr;
		for (const FPlant& Plant : Sheet.Plants)
		{
			UMaterialInterface* const Worn = Plant.Turned.Num() > 0 ? TurnedLook : Look;
			bOk = bOk && Worn && MakePlant(File, Plant, Worn, Library);
		}
		if (bOk)
		{
			RememberRecipe(Sheet.Name, Recipe);
		}
		return bOk;
	}

	// -------------------------------------------------------------------------------------------------------------------
	// Shrubs and young firs, laid from the trees' own scanned branchlets (T_BD_Leaves_Shrub and _Fir, IronveilMapTrees), so
	// the undergrowth wears the same leaves in the same light as the crowns over it and loads no texture of its own.

	/** A branchlet's picture on its sheet: its box in UV, its foot at the bottom middle. */
	struct FBranchlet
	{
		FBox2f Box;

		FVector2f UV(float Across, float Out) const { return FVector2f(FMath::Lerp(Box.Min.X, Box.Max.X, Across + 0.5f), FMath::Lerp(Box.Max.Y, Box.Min.Y, Out)); }
	};

	/** The sheets' cells, as Tools/BuildScannedPlants.py lays them: the shrub's olive pair over its rust pair; a fir's two branchlets. */
	FBranchlet ShrubCell(bool bRust, int32 Index)
	{
		const FVector2f Min(Index % 2 ? 0.5f : 0.f, bRust ? 0.5f : 0.f);
		return { FBox2f(Min + FVector2f(0.004f, 0.004f), Min + FVector2f(0.496f, 0.496f)) };
	}

	FBranchlet FirCell(int32 Index)
	{
		const float X = Index % 2 ? 1.f / 3.f : 0.f;
		return { FBox2f(FVector2f(X + 0.004f, 0.629f), FVector2f(X + 1.f / 3.f - 0.004f, 0.996f)) };
	}

	struct FSpray
	{
		FVector3f Foot;
		/** The way it grows, the way it faces (square to it), and which way its mass is lit from. */
		FVector3f Out;
		FVector3f Face;
		FVector3f Light;
		float Length = 50.f;
		float Shade = 1.f;
		FLinearColor Tint = FLinearColor::White;
		FBranchlet Picture;
	};

	/**
	 * A spray's card: cut to the branchlet's outline (narrow at its foot, wide past its middle), bent down toward its tip,
	 * its two sides folded back a little; Rows strips of quads.
	 */
	void AddSpray(FIronveilMeshBuilder& Mesh, const FSpray& Spray, float WidthShare, int32 Rows, float Droop, float Fold, float SwayFoot, float SwayTip)
	{
		const FVector3f Side = FVector3f::CrossProduct(Spray.Out, Spray.Face).GetSafeNormal();
		const bool bFolded = Fold > 0.f;
		const TArray<float> Columns = bFolded ? TArray<float>{ -1.f, 0.f, 1.f } : TArray<float>{ -1.f, 1.f };
		TArray<int32> Before;
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			const float T = static_cast<float>(Row) / Rows;
			// The outline's half width over the card's: 0.18 at the foot, full from four to eight tenths out, 0.45 at the tip.
			const float Half = 0.5f * (T < 0.4f ? FMath::Lerp(0.18f, 1.f, T / 0.4f) : FMath::Lerp(1.f, 0.45f, FMath::SmoothStep(0.75f, 1.f, T)));
			const FVector3f Middle = Spray.Foot + Spray.Out * (T * Spray.Length) - FVector3f(0.f, 0.f, Droop * Spray.Length * T * T);
			TArray<int32> Now;
			for (const float Column : Columns)
			{
				const FVector3f P = Middle + Side * (Column * Half * WidthShare * Spray.Length) - Spray.Face * (FMath::Abs(Column) * Half * Fold * Spray.Length);
				const FVector3f Normal = (Spray.Light + Spray.Face * 0.3f + Side * (Column * (bFolded ? 0.25f : 0.f))).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
				const float Shade = Spray.Shade * FMath::Lerp(0.82f, 1.f, T);
				const int32 Vertex = Mesh.AddVertex(P, Normal, FLinearColor(Spray.Tint.R * Shade, Spray.Tint.G * Shade, Spray.Tint.B * Shade, FMath::Lerp(SwayFoot, SwayTip, T)),
					Spray.Picture.UV(Column * Half, T));
				// U runs along Side, V back toward the foot.
				const FVector3f Tangent = (Side - Normal * FVector3f::DotProduct(Side, Normal)).GetSafeNormal(UE_SMALL_NUMBER, Side);
				Mesh.SetTangent(Vertex, Tangent, FVector3f::DotProduct(FVector3f::CrossProduct(Normal, Tangent), Spray.Out) > 0.f ? -1.f : 1.f);
				Now.Add(Vertex);
			}
			for (int32 Column = 1; Column < Now.Num() && Row > 0; ++Column)
			{
				Mesh.AddQuad(0, Before[Column - 1], Before[Column], Now[Column], Now[Column - 1], Spray.Face);
			}
			Before = Now;
		}
	}

	struct FShrub
	{
		EMapScan Kind;
		const TCHAR* Name;
		bool bRust = false;
		int32 Seed = 1;
		float Height = 110.f;
		float Radius = 70.f;
		int32 Sprays = 44;
		float SprayLength = 48.f;
		/** The rounded masses it is made of. */
		int32 Lobes = 4;
		FLinearColor Tint = FLinearColor::White;
	};

	TArray<FShrub> Shrubs()
	{
		const FLinearColor Olive(0.98f, 0.94f, 0.82f);
		const FLinearColor Rust(0.96f, 0.86f, 0.74f);
		return { { EMapScan::ShrubOliveSmall, TEXT("ShrubOliveSmall"), false, 611, 62.f, 46.f, 20, 38.f, 2, Olive }, { EMapScan::ShrubOlive, TEXT("ShrubOlive"), false, 612, 112.f, 74.f, 50, 48.f, 4, Olive },
			{ EMapScan::ShrubOliveTall, TEXT("ShrubOliveTall"), false, 613, 182.f, 98.f, 96, 58.f, 6, Olive }, { EMapScan::ShrubRustSmall, TEXT("ShrubRustSmall"), true, 621, 58.f, 50.f, 20, 38.f, 2, Rust },
			{ EMapScan::ShrubRust, TEXT("ShrubRust"), true, 622, 108.f, 80.f, 50, 48.f, 4, Rust }, { EMapScan::ShrubRustTall, TEXT("ShrubRustTall"), true, 623, 176.f, 92.f, 92, 58.f, 6, Rust } };
	}

	/**
	 * A shrub: stems from the ground into a few rounded masses, each wearing leafy branchlets that climb over it and lean
	 * out of it, the ones within and low down darker. No leaf touches the ground.
	 */
	void BuildShrub(FIronveilMeshBuilder& Mesh, const FShrub& Shrub, int32 LOD)
	{
		const float Shares[] = { 1.f, 0.6f, 0.3f };
		const float Grows[] = { 1.f, 1.24f, 1.7f };
		const int32 Rows[] = { 3, 2, 1 };
		FRandomStream Random(Shrub.Seed);
		struct FLobe
		{
			FVector3f Center;
			FVector3f Half;
		};
		TArray<FLobe> Lobes;
		for (int32 Index = 0; Index < Shrub.Lobes; ++Index)
		{
			const float Angle = 2.f * PI * (Index + Random.FRandRange(-0.25f, 0.25f)) / Shrub.Lobes;
			// The first is the crown over the middle, the rest shoulder it at their own heights.
			const float Off = Index == 0 ? 0.16f : Random.FRandRange(0.38f, 0.66f);
			const float Wide = Shrub.Radius * (Index == 0 ? 0.55f : Random.FRandRange(0.34f, 0.58f));
			const float Tall = Shrub.Height * (Index == 0 ? 0.36f : Random.FRandRange(0.2f, 0.36f));
			const float Drawn = Random.FRandRange(0.34f, 0.6f);
			// The last two hang low, so its foot closes with leaves on a side or two and it does not stand on bare legs.
			const bool bLow = Index > 0 && Index >= Shrub.Lobes - 2;
			const float Middle = Index == 0 ? Shrub.Height - Tall * 1.02f : FMath::Max(bLow ? 0.f : Shrub.Height * Drawn, Tall * 0.75f + 8.f);
			Lobes.Add({ FVector3f(FMath::Cos(Angle) * Shrub.Radius * Off, FMath::Sin(Angle) * Shrub.Radius * Off, Middle), FVector3f(Wide, Wide, Tall) });
		}
		const FVector3f Heart(0.f, 0.f, Shrub.Height * 0.35f);
		for (int32 Index = 0; Index < Shrub.Sprays; ++Index)
		{
			// Every draw made whether or not this LOD keeps the spray, so the shape is one through all of them.
			const FLobe& Lobe = Lobes[Index % Lobes.Num()];
			// One in five is a leading shoot, up and out past the mass it grows from: without them a shrub's outline is a ball.
			const bool bShoot = Index % 5 == 3;
			const float Drawn = Random.FRandRange(-0.42f, 0.98f);
			const float Rise = bShoot ? 0.4f + 0.55f * FMath::Abs(Drawn) : Drawn;
			const float Angle = Random.FRandRange(0.f, 2.f * PI);
			const float Depth = FMath::Sqrt(Random.FRandRange(0.25f, 1.f));
			const float Deep = bShoot ? 1.02f + 0.36f * Depth : Depth;
			const float Roll = Random.FRandRange(-0.9f, 0.9f);
			const FVector3f Stray(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), Random.FRandRange(-0.6f, 0.8f));
			const float Size = Random.FRandRange(0.82f, 1.2f);
			const int32 Cell = Random.RandRange(0, 1);
			const float Light = Random.FRandRange(0.88f, 1.f);
			if (FMath::Frac(Index * 0.618034f) >= Shares[LOD])
			{
				continue;
			}
			const float Flat = FMath::Sqrt(FMath::Max(1.f - Rise * Rise, 0.f));
			const FVector3f Outward(FMath::Cos(Angle) * Flat, FMath::Sin(Angle) * Flat, Rise);
			const FVector3f Place = Lobe.Center + Outward * Lobe.Half * Deep;
			// It climbs over the mass and leans out of it, so from the side the branchlets are seen full on.
			const FVector3f Climb = (FVector3f::UpVector - Outward * Rise).GetSafeNormal(UE_SMALL_NUMBER, FVector3f(FMath::Cos(Angle * 3.f), FMath::Sin(Angle * 3.f), 0.f));
			FSpray Spray;
			Spray.Length = Shrub.SprayLength * Size * Grows[LOD];
			Spray.Out = (bShoot ? FVector3f::UpVector * 0.55f + Outward * 0.6f + Stray * 0.35f : Climb * 0.75f + Outward * 0.5f + Stray * 0.32f).GetSafeNormal();
			const FVector3f Faced = (Outward - Spray.Out * FVector3f::DotProduct(Outward, Spray.Out)).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::CrossProduct(Spray.Out, FVector3f::ForwardVector).GetSafeNormal());
			Spray.Face = FQuat4f(Spray.Out, Roll).RotateVector(Faced);
			Spray.Foot = Place - Spray.Out * (Spray.Length * 0.55f);
			Spray.Foot.Z = FMath::Max(Spray.Foot.Z, 5.f);
			// Its tip and its drooping middle clear of the ground too.
			const float Tip = Spray.Foot.Z + Spray.Out.Z * Spray.Length;
			Spray.Foot.Z += FMath::Max(9.f - Tip, 0.f);
			Spray.Light = ((Place - Heart) / FVector3f(Shrub.Radius, Shrub.Radius, Shrub.Height * 0.6f)).GetSafeNormal() + FVector3f(0.f, 0.f, 0.35f);
			const FVector3f From = (Place - Heart) / FVector3f(Shrub.Radius, Shrub.Radius, Shrub.Height * 0.62f);
			Spray.Shade = FMath::Lerp(0.55f, 1.f, FMath::SmoothStep(0.25f, 0.95f, From.Size())) * FMath::Lerp(0.78f, 1.f, FMath::Clamp(Place.Z / (Shrub.Height * 0.6f), 0.f, 1.f)) * Light;
			Spray.Tint = Shrub.Tint;
			Spray.Picture = ShrubCell(Shrub.bRust, Cell);
			const float Sway = 0.12f * FMath::Clamp(Place.Z / 180.f, 0.f, 1.f);
			AddSpray(Mesh, Spray, 1.f, Rows[LOD], 0.1f, 0.f, Sway, Sway + 0.05f);
		}
		// Its stems, from a hand's breadth round its foot up into each mass; fewer and thicker further off, but never none
		// (a shrub without them hangs over the grass from 10 m on).
		const int32 Stems = LOD == 0 ? Lobes.Num() + 2 : FMath::Min(Lobes.Num(), LOD == 1 ? 4 : 2);
		for (int32 Index = 0; Index < Stems; ++Index)
		{
			const FLobe& Lobe = Lobes[Index % Lobes.Num()];
			const FVector3f Base(Random.FRandRange(-7.f, 7.f), Random.FRandRange(-7.f, 7.f), -6.f);
			const FVector3f Tip = Lobe.Center + FVector3f(Random.FRandRange(-0.3f, 0.3f), Random.FRandRange(-0.3f, 0.3f), 0.2f) * Lobe.Half;
			const FVector3f Knee = FMath::Lerp(Base, Tip, 0.45f) + FVector3f(-Lobe.Center.X * 0.12f, -Lobe.Center.Y * 0.12f, Shrub.Height * 0.05f);
			const float Thick = (0.7f + Shrub.Height * 0.008f) * (1.f + 0.4f * LOD);
			if (LOD > 0)
			{
				Mesh.AddTube(1, Base, Tip - Base, (Tip - Base).Size(), Thick, Thick * 0.5f, 3, FLinearColor(0.52f, 0.47f, 0.42f, 0.f), false);
				continue;
			}
			Mesh.AddTube(1, Base, Knee - Base, (Knee - Base).Size(), Thick, Thick * 0.75f, 4, FLinearColor(0.5f, 0.45f, 0.4f, 0.f), false);
			Mesh.AddTube(1, Knee, Tip - Knee, (Tip - Knee).Size(), Thick * 0.75f, Thick * 0.35f, 4, FLinearColor(0.55f, 0.5f, 0.44f, 0.f), false);
		}
	}

	struct FYoungFir
	{
		EMapScan Kind;
		const TCHAR* Name;
		int32 Seed = 1;
		float Height = 150.f;
		int32 Tiers = 9;
	};

	TArray<FYoungFir> YoungFirs()
	{
		return { { EMapScan::FirSmall, TEXT("FirSmall"), 631, 90.f, 6 }, { EMapScan::Fir, TEXT("Fir"), 632, 150.f, 8 }, { EMapScan::FirTall, TEXT("FirTall"), 633, 235.f, 11 } };
	}

	/** A young fir: whorls of branchlets up a thin stem, the low ones long and level, the high ones short and climbing, one upright leader. */
	void BuildYoungFir(FIronveilMeshBuilder& Mesh, const FYoungFir& Tree, int32 LOD)
	{
		const float Shares[] = { 1.f, 0.62f, 0.34f };
		const float Grows[] = { 1.f, 1.2f, 1.55f };
		FRandomStream Random(Tree.Seed);
		const float Low = FMath::Max(Tree.Height * 0.1f, 11.f);
		int32 Bough = 0;
		for (int32 Tier = 0; Tier < Tree.Tiers; ++Tier)
		{
			const float Up = static_cast<float>(Tier) / Tree.Tiers;
			const float Z = FMath::Lerp(Low, Tree.Height * 0.93f, Up);
			const float Reach = (0.4f * Tree.Height * FMath::Pow(1.f - Up, 0.85f) + 10.f);
			const int32 Count = Tier + 2 >= Tree.Tiers ? 4 : 6;
			const float Turn = Random.FRandRange(0.f, 2.f * PI);
			for (int32 Index = 0; Index < Count; ++Index, ++Bough)
			{
				const float Angle = Turn + 2.f * PI * (Index + Random.FRandRange(-0.28f, 0.28f)) / Count;
				const float Size = Random.FRandRange(0.72f, 1.12f);
				const float Rise = FMath::Lerp(0.12f, 0.75f, Up) + Random.FRandRange(-0.1f, 0.14f);
				const float Lift = Random.FRandRange(-0.4f, 0.4f) * Tree.Height / Tree.Tiers;
				const float Roll = Random.FRandRange(-0.45f, 0.45f);
				const float Light = Random.FRandRange(0.86f, 1.f);
				const int32 Cell = Random.RandRange(0, 1);
				if (FMath::Frac(Bough * 0.618034f) >= Shares[LOD])
				{
					continue;
				}
				const FVector3f Flat(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
				FSpray Spray;
				Spray.Foot = FVector3f(0.f, 0.f, FMath::Max(Z + Lift, Low));
				Spray.Out = (Flat + FVector3f(0.f, 0.f, Rise)).GetSafeNormal();
				Spray.Length = Reach * Size * Grows[LOD];
				const FVector3f Top = (FVector3f::UpVector - Spray.Out * Spray.Out.Z).GetSafeNormal();
				Spray.Face = FQuat4f(Spray.Out, Roll).RotateVector(Top);
				Spray.Light = Flat * 0.7f + FVector3f(0.f, 0.f, 0.7f);
				Spray.Shade = FMath::Lerp(0.72f, 1.f, Up) * Light;
				Spray.Tint = FLinearColor(0.96f, 0.96f, 0.86f);
				Spray.Picture = FirCell(Cell);
				const float Sway = 0.1f * Up;
				AddSpray(Mesh, Spray, 0.89f, LOD == 0 ? 2 : 1, 0.12f, LOD == 0 ? 0.3f : 0.f, Sway, Sway + 0.06f);
			}
		}
		// The leader: two cards crossed.
		for (const float Angle : { 0.4f, 0.4f + UE_HALF_PI })
		{
			FSpray Spray;
			Spray.Foot = FVector3f(0.f, 0.f, Tree.Height * 0.76f);
			Spray.Out = FVector3f::UpVector;
			Spray.Face = FVector3f(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			Spray.Length = Tree.Height * 0.26f;
			Spray.Light = FVector3f(0.f, 0.f, 0.8f) + Spray.Face * 0.3f;
			Spray.Tint = FLinearColor(0.98f, 0.98f, 0.88f);
			Spray.Picture = FirCell(1);
			AddSpray(Mesh, Spray, 0.62f, 1, 0.f, 0.f, 0.1f, 0.16f);
		}
		if (LOD < 2)
		{
			Mesh.AddTube(1, FVector3f(0.f, 0.f, -8.f), FVector3f::UpVector, Tree.Height * 0.86f, 0.8f + Tree.Height * 0.009f, 0.5f, 5, FLinearColor(0.6f, 0.55f, 0.5f, 0.f), false);
		}
	}

	/** A solid place on a leaf sheet, and the colour it has there (linear). */
	struct FTwig
	{
		FVector2f UV = FVector2f::ZeroVector;
		FLinearColor Color = FLinearColor::White;
	};

	/** The place on a leaf look's sheet nearest to bark's colour with nothing cut out round it; unset when the sheet has none to read. */
	TOptional<FTwig> TwigOf(const UMaterialInterface* Leaves)
	{
		UTexture* Sheet = nullptr;
		FImage Picture;
		if (!Leaves->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Leaves")), Sheet) || !Sheet || !Sheet->Source.IsValid() || !Sheet->Source.GetMipImage(Picture, 0))
		{
			return {};
		}
		Picture.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		const TArrayView64<const FColor> Texels = Picture.AsBGRA8();
		const FVector3f Bark = FVector3f(0.16f, 0.125f, 0.09f).GetUnsafeNormal();
		TOptional<FTwig> Best;
		float BestMatch = -1.f;
		constexpr int32 Clear = 3;
		for (int32 Y = Clear; Y + Clear < Picture.SizeY; Y += 2)
		{
			for (int32 X = Clear; X + Clear < Picture.SizeX; X += 2)
			{
				const auto At = [&](int32 DX, int32 DY) { return Texels[static_cast<int64>(Y + DY) * Picture.SizeX + X + DX]; };
				bool bSolid = At(0, 0).A > 250;
				for (int32 Around = 0; bSolid && Around < 8; ++Around)
				{
					static constexpr int32 Ways[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
					bSolid = At(Ways[Around][0] * Clear, Ways[Around][1] * Clear).A > 250;
				}
				if (!bSolid)
				{
					continue;
				}
				const FLinearColor Color = FLinearColor(At(0, 0));
				const FVector3f Hue(Color.R, Color.G, Color.B);
				// Near black any hue matches by chance.
				const float Match = Hue.Size() < 0.05f ? -1.f : FVector3f::DotProduct(Hue.GetUnsafeNormal(), Bark);
				if (Match > BestMatch)
				{
					BestMatch = Match;
					Best = FTwig{ FVector2f((X + 0.5f) / Picture.SizeX, (Y + 0.5f) / Picture.SizeY), Color };
				}
			}
		}
		return Best;
	}

	/**
	 * A far LOD's stems drawn in the leaves' own finish, every corner of theirs on one bark-coloured place of the sheet: a
	 * shrub is then one draw call a pass instead of two, and there are a dozen of them in a view.
	 */
	void WearLeaves(FIronveilMeshBuilder& Mesh, const FTwig& Twig)
	{
		FIronveilMeshBuilder Out(2);
		const FLinearColor Bark(0.16f, 0.125f, 0.09f);
		// The mesh stores the root of what it is given and the material reads that as it is.
		const auto Share = [](float Wanted, float Has) { return FMath::Pow(FMath::Clamp(Wanted / FMath::Max(Has, 0.01f), 0.f, 1.f), 2.2f); };
		const FLinearColor Stem(Share(Bark.R, Twig.Color.R), Share(Bark.G, Twig.Color.G), Share(Bark.B, Twig.Color.B), 0.f);
		for (int32 Section = 0; Section < 2; ++Section)
		{
			TMap<int32, int32> Written;
			const auto Place = [&](int32 Index)
			{
				if (const int32* Before = Written.Find(Index))
				{
					return *Before;
				}
				const FIronveilMeshBuilder::FVertex& Vertex = Mesh.GetVertices()[Index];
				const int32 Copy = Out.AddVertex(Vertex.Position, Vertex.Normal, Section == 0 ? Vertex.Color : Stem, Section == 0 ? Vertex.UV : Twig.UV);
				Out.SetTangent(Copy, Vertex.Tangent, Vertex.BinormalSign);
				return Written.Add(Index, Copy);
			};
			const TArray<int32>& Indices = Mesh.GetSectionIndices(Section);
			for (int32 First = 0; First + 2 < Indices.Num(); First += 3)
			{
				const FVector3f& A = Mesh.GetVertices()[Indices[First]].Position;
				const FVector3f Front = FVector3f::CrossProduct(Mesh.GetVertices()[Indices[First + 2]].Position - A, Mesh.GetVertices()[Indices[First + 1]].Position - A);
				const int32 Corners[3] = { Place(Indices[First]), Place(Indices[First + 1]), Place(Indices[First + 2]) };
				Out.AddTriangle(0, Corners[0], Corners[1], Corners[2], Front);
			}
		}
		Mesh = MoveTemp(Out);
	}

	template <typename FDesign, typename FBuild>
	bool MakeLaid(const FDesign& Design, const FString& Recipe, const TCHAR* Leaves, const TCHAR* Bark, FBuild&& BuildIt, IronveilMapScans::FLibrary& Library)
	{
		UStaticMesh*& Place = Library.Meshes[static_cast<int32>(Design.Kind)];
		if (IsCurrent(Design.Name, Recipe, { MeshName(Design.Name) }))
		{
			Place = LoadScanAsset<UStaticMesh>(MeshName(Design.Name));
			return Place != nullptr;
		}
		UMaterialInterface* const LeafLook = TreeArt<UMaterialInterface>(Leaves);
		UMaterialInterface* const BarkLook = TreeArt<UMaterialInterface>(Bark);
		if (!LeafLook || !BarkLook)
		{
			return false;
		}
		const TOptional<FTwig> Twig = TwigOf(LeafLook);
		TArray<FIronveilMeshBuilder> LODs;
		LODs.Reserve(3);
		for (int32 LOD = 0; LOD < 3; ++LOD)
		{
			BuildIt(LODs.Emplace_GetRef(2), Design, LOD);
			if (LOD > 0 && Twig)
			{
				WearLeaves(LODs[LOD], Twig.GetValue());
			}
		}
		// A knee-high one's shadow is a smudge in the grass from 15 m on.
		Place = SavePiece(Design.Name, LODs, { LeafLook, BarkLook }, EIronveilMeshCollision::None, -1, Design.Height < 70.f ? 2 : -1);
		if (Place)
		{
			RememberRecipe(Design.Name, Recipe);
		}
		return Place != nullptr;
	}

	/** The saved meshes of pieces that need not, or cannot, be made again. */
	template <typename FParts>
	bool LoadSaved(const FParts& Parts, IronveilMapScans::FLibrary& Library)
	{
		bool bOk = true;
		for (const auto& Part : Parts)
		{
			UStaticMesh* const Mesh = LoadScanAsset<UStaticMesh>(MeshName(Part.Name));
			Library.Meshes[static_cast<int32>(Part.Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		}
		return bOk;
	}

	template <typename FParts>
	TArray<FString> AssetsOf(const TCHAR* Name, const FParts& Parts)
	{
		TArray<FString> Out = { FString(TEXT("T_SC_")) + Name, FString(TEXT("T_SC_")) + Name + TEXT("_N"), FString(TEXT("MI_SC_")) + Name };
		for (const auto& Part : Parts)
		{
			Out.Add(MeshName(Part.Name));
		}
		return Out;
	}
}

bool IronveilMapScans::Build(FLibrary& Out)
{
	using namespace IronveilMapScansDetail;
	const double Start = FPlatformTime::Seconds();
	int32 Made = 0;
	int32 Missing = 0;
	UMaterial* const Master = ScanMaster();
	for (const FModel& Model : Models())
	{
		const FString Recipe = RecipeOf(Model);
		// Nothing to make it from: the assets made before stand as they are, whatever they were made to.
		const bool bSource = FPaths::DirectoryExists(Model.Source());
		bool bOk = false;
		if (!bSource || IsCurrent(Model.Name, Recipe, AssetsOf(Model.Name, Model.Pieces), Model.Source()))
		{
			bOk = LoadSaved(Model.Pieces, Out);
		}
		else if (Master)
		{
			// A source that cannot be read leaves what was made from it before.
			bOk = MakeModel(Model, Master, Recipe, Out) || LoadSaved(Model.Pieces, Out);
			++Made;
		}
		Missing += bOk ? 0 : 1;
		UE_CLOG(!bOk, LogIronveilContent, Warning, TEXT("Scans: %s is missing or unfinished."), Model.Name);
	}
	for (const FPlantSheet& Sheet : PlantSheets())
	{
		const FString Recipe = RecipeOf(Sheet);
		const bool bSource = FPaths::DirectoryExists(SourceFolder() / Sheet.Folder);
		bool bOk = false;
		if (!bSource || IsCurrent(Sheet.Name, Recipe, AssetsOf(Sheet.Name, Sheet.Plants), SourceFolder() / Sheet.Folder))
		{
			bOk = LoadSaved(Sheet.Plants, Out);
		}
		else
		{
			bOk = MakePlants(Sheet, Recipe, Out) || LoadSaved(Sheet.Plants, Out);
			++Made;
		}
		Missing += bOk ? 0 : 1;
		UE_CLOG(!bOk, LogIronveilContent, Warning, TEXT("Scans: %s is missing or unfinished."), Sheet.Name);
	}
	for (const FShrub& Shrub : Shrubs())
	{
		const FString Recipe = FString::Printf(TEXT("shrub5|%s|%d|%d|%.0f|%.0f|%d|%.0f|%d|%s"), Shrub.Name, Shrub.bRust, Shrub.Seed, Shrub.Height, Shrub.Radius, Shrub.Sprays, Shrub.SprayLength, Shrub.Lobes,
			*Shrub.Tint.ToString());
		Missing += MakeLaid(Shrub, Recipe, TEXT("MI_BD_Leaves_Shrub"), TEXT("MI_BD_Bark_Smooth"), &BuildShrub, Out) ? 0 : 1;
	}
	for (const FYoungFir& Tree : YoungFirs())
	{
		const FString Recipe = FString::Printf(TEXT("fir1|%s|%d|%.0f|%d"), Tree.Name, Tree.Seed, Tree.Height, Tree.Tiers);
		Missing += MakeLaid(Tree, Recipe, TEXT("MI_BD_Leaves_Fir"), TEXT("MI_BD_Bark_Fir"), &BuildYoungFir, Out) ? 0 : 1;
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Scans: %d models made, %d missing (%.1f s)."), Made, Missing, FPlatformTime::Seconds() - Start);
	return Missing == 0;
}
