#include "IronveilDropAircraft.h"

#include "Animation/Skeleton.h"
#include "BoneWeights.h"
#include "Drop/IronveilDropWorks.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilDropBelts.h"
#include "IronveilDropLamps.h"
#include "IronveilDropWakeModel.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Serialization/MemoryReader.h"
#include "SkeletalMeshAttributes.h"
#include "StaticToSkeletalMeshConverter.h"
#include "UObject/Package.h"

namespace IronveilDropAircraftDetail
{
	using FPin = FIronveilMaterialPin;

	const FString ModelsRoot = TEXT("/Game/Items/Models");
	const FString SheetsRoot = TEXT("/Game/Items/Sheets");
	/** The hold's levels by the share of the screen's height; the game says itself which is drawn (AIronveilDropPlane). */
	const TArray<float> HoldSizes = { 1.f, 0.3f, 0.08f };
	constexpr int32 FileVersion = 1;
	constexpr int32 MostBones = 64;
	constexpr int32 MostLevels = 8;
	constexpr int32 NameSize = 32;

	/** A corner as the builder writes it. */
	struct FCorner
	{
		FVector3f Position;
		FVector3f Normal;
		FVector2f UV;
		FVector3f Tangent;
		float Sign;
	};
	static_assert(sizeof(FCorner) == 48);

	struct FLevel
	{
		TArray<FCorner> Corners;
		/** Four plain numbers a corner, 0 to 255. */
		TArray<uint8> Colors;
		TArray<int32> Bones;
		TArray<int32> Triangles;
	};

	struct FParts
	{
		TArray<TPair<FName, FVector3f>> Bones;
		TArray<FLevel> Levels;
	};

	template <typename T>
	void ReadValues(FArchive& File, TArray<T>& Out, int32 Count)
	{
		Out.SetNumUninitialized(Count);
		File.Serialize(Out.GetData(), static_cast<int64>(Count) * sizeof(T));
	}

	/** A model in parts; the layout is written down in Tools/BuildDrop.py (write_parts). */
	bool ReadParts(const FString& Path, FParts& Out)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 16 || FMemory::Memcmp(Bytes.GetData(), "IVPT", 4) != 0)
		{
			return false;
		}
		FMemoryReader File(Bytes);
		File.Seek(4);
		int32 Version = 0;
		int32 Bones = 0;
		int32 Levels = 0;
		File << Version << Bones << Levels;
		if (Version != FileVersion || !FMath::IsWithinInclusive(Bones, 1, MostBones) || !FMath::IsWithinInclusive(Levels, 1, MostLevels))
		{
			return false;
		}
		for (int32 Bone = 0; Bone < Bones; ++Bone)
		{
			ANSICHAR Name[NameSize + 1] = {};
			float Place[3] = {};
			File.Serialize(Name, NameSize);
			File.Serialize(Place, sizeof(Place));
			Out.Bones.Emplace(FName(ANSI_TO_TCHAR(Name)), FVector3f(Place[0], Place[1], Place[2]));
		}
		for (int32 Index = 0; Index < Levels; ++Index)
		{
			int32 Corners = 0;
			int32 Triangles = 0;
			File << Corners << Triangles;
			const int64 Size = Corners * int64(sizeof(FCorner) + 4 + sizeof(int32)) + Triangles * int64(3 * sizeof(int32));
			if (File.IsError() || Corners <= 0 || Triangles <= 0 || Corners > MAX_uint16 || Triangles > MAX_uint16 || File.Tell() + Size > File.TotalSize())
			{
				return false;
			}
			FLevel& Level = Out.Levels.AddDefaulted_GetRef();
			ReadValues(File, Level.Corners, Corners);
			ReadValues(File, Level.Colors, Corners * 4);
			ReadValues(File, Level.Bones, Corners);
			ReadValues(File, Level.Triangles, Triangles * 3);
			auto Outside = [](int32 Count) { return [Count](int32 Value) { return !FMath::IsWithin(Value, 0, Count); }; };
			if (Level.Triangles.ContainsByPredicate(Outside(Corners)) || Level.Bones.ContainsByPredicate(Outside(Bones)))
			{
				return false;
			}
		}
		return !File.IsError() && File.Tell() == File.TotalSize();
	}

	// -- The hold.

	/**
	 * What a round window looks out on, by the way the eye looks through it and with nothing but sums: the sky, two ranges of
	 * hills, the land up to them and trees beside the strip, which go by as it rolls, tilt as its nose comes up and sink as it
	 * climbs. No brighter than about 200 of 255 to the eye the hold is seen with, or it is a white disc again. Over it the
	 * glass: a little of the lit hold in it, two soft streaks that wander with the eye, the dark seal round it. The aircraft's
	 * own pictures have the same sums (through_window in Tools/DropLook.py).
	 * Rise and Past: how far the way of the eye goes up and along the aircraft for every metre it goes out from it.
	 */
	const TCHAR* const WindowCode = TEXT(R"(
if (UV.x > 1.5 && UV.x < 3.5)
{
	float3 Sight = normalize(Away);
	float2 Nose = normalize(Ahead.xy);
	float Side = max(abs(Sight.x * Nose.y - Sight.y * Nose.x), 0.05);
	float Past = dot(Sight.xy, Nose) / Side;
	float Rise = Sight.z / Side;
	float Ridge = 0.046 + 0.016 * sin(Past * 3.1 + 0.6) + 0.009 * sin(Past * 11.0) + 0.003 * sin(Past * 29.0) - High / 2000.0;
	float3 Seen = lerp(float3(0.146, 0.150, 0.146), float3(0.062, 0.094, 0.138), saturate(Rise * 2.2));
	Seen = lerp(Seen, float3(0.096, 0.112, 0.120), smoothstep(0.0, 0.004, Ridge - Rise));
	Ridge = 0.024 + 0.014 * sin(Past * 4.3 + 2.4) + 0.006 * sin(Past * 17.0) + 0.002 * sin(Past * 47.0) - High / 1200.0;
	Seen = lerp(Seen, float3(0.058, 0.070, 0.056), smoothstep(0.0, 0.003, Ridge - Rise));
	float Far = High / max(-Rise, High / 1200.0);
	float Row = (Gone + Past * Far / 64.0) * 6.2832;
	float Tufts = (0.14 * sin(Row * 3.0 + sin(Far * 0.23) * 2.0) + 0.10 * sin(Row * 7.0 + sin(Far * 0.9))) * saturate(1.2 - Far / 90.0);
	float Fields = 0.12 * sin(Far * 0.021 + sin(Past * 5.0) * 2.0) * saturate(Far / 60.0 - 1.0);
	float3 Grass = lerp(float3(0.064, 0.066, 0.030), float3(0.088, 0.092, 0.066), saturate(Far / 400.0)) * (1.0 + Tufts + Fields);
	Seen = lerp(Seen, Grass, smoothstep(0.0, 0.003, -Rise - High / 1200.0));
	float Wood = (Gone + Past * 90.0 / 64.0) * 6.2832;
	float Crowns = 0.35 + 0.65 * sqrt(abs(sin(Wood * 3.0 + 0.5 * sin(Wood * 2.0))));
	float Tops = 1.3 + Crowns * max(4.6 + 3.4 * sin(Wood + 1.0) + 2.6 * sin(Wood * 2.0 + 0.3), 0.0) + 0.5 * sin(Wood * 19.0);
	float Trees = smoothstep(0.0, 0.006, (Tops - High) / 90.0 - Rise) * smoothstep(-0.003, 0.003, Rise + High / 90.0);
	float Lit = saturate((Rise * 90.0 + High) / 9.0) * (0.6 + 0.4 * Crowns);
	Seen = lerp(Seen, lerp(float3(0.016, 0.019, 0.011), float3(0.058, 0.052, 0.022), Lit), Trees);
	float2 At = UV - float2(2.5, 0.5);
	float Band = At.x - At.y * 0.6 + Past * 0.12;
	float Flat = 1.0 - min(Side, 1.0);
	float Glass = 0.004 + 0.05 * Flat * Flat * Flat * Flat + 0.016 * exp(-60.0 * (Band + 0.10) * (Band + 0.10)) + 0.010 * exp(-500.0 * (Band - 0.12) * (Band - 0.12));
	float Out = length(At);
	Seen = (Seen * Day * 0.94 + Glass * Lamps * float3(1.0, 0.94, 0.84)) * saturate(1.15 - 1.6 * Out * Out * Out);
	return lerp(Seen, float3(0.014, 0.016, 0.016), saturate((Out - 0.490) / 0.012)) * saturate(1.0 - 1.35 * Dimmed);
}
)");

	/**
	 * M_DropHold: the lining's colour under the light that lies in the corners' colours (Tools/DropHold.py): red the lamps,
	 * green the day through the ramp (as far as it stands open), blue the day through the windows. What lies past the
	 * texture's square is a pane: nearer a round window's (WindowCode), and from 3.5 on the flight deck's windscreen: grass, a
	 * ridge of hills and the sky, a pale streak across all of it. Both are painted for an eye used to the hold's lamps, which
	 * shows 0.075 as a middle grey and anything from 0.8 on as white: as bright as the day they stood as white holes in the
	 * wall. An eye out in the day (Dimmed) sees next to nothing of them.
	 */
	UMaterial* MakeHoldMaterial(UTexture2D* Lining)
	{
		UMaterial* const Material = Lining ? IronveilMapMaterials::New(SheetsRoot, TEXT("M_DropHold")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->SetShadingModel(MSM_Unlit);
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		Graph.Output(Graph.Custom(*(FString(WindowCode) + TEXT(R"(
if (UV.x > 3.5)
{
	float3 Way = normalize(Away);
	float Ridge = 0.018 + 0.007 * sin(Way.x * 23.0 + Way.y * 19.0) + 0.0015 * sin(Way.x * 131.0 - Way.y * 117.0);
	float3 Sky = lerp(float3(0.060, 0.070, 0.075), float3(0.036, 0.054, 0.072), saturate(Way.z * 8.0));
	float3 Grass = lerp(float3(0.036, 0.041, 0.021), float3(0.020, 0.025, 0.011), saturate(Way.z * -16.0));
	float3 Ahead = lerp(Grass, lerp(float3(0.026, 0.035, 0.038), Sky, smoothstep(Ridge - 0.002, Ridge + 0.002, Way.z)), smoothstep(-0.002, 0.002, Way.z));
	float Streak = 1.0 - smoothstep(0.03, 0.09, abs(UV.x - 4.30 - UV.y * 0.22));
	return (Ahead + 0.006 * Streak) * Day * (1.0 - 0.6 * Dimmed);
}
float3 Falls = pow(Paint, 2.2) * 2.0;
return Color * (Falls.x * float3(1.0, 0.94, 0.84) * Lamps * (1.0 - Dimmed) + (Falls.y * Open + Falls.z) * float3(0.94, 1.0, 1.08) * Day);)")),
			{ { TEXT("UV"), UV }, { TEXT("Away"), Graph.CameraRelativePosition() }, { TEXT("Color"), Graph.Texture(Lining, UV) }, { TEXT("Paint"), Graph.Mask(Graph.VertexColor(), true, true, true) },
				{ TEXT("Open"), Graph.CustomData(TEXT("Open"), IronveilDropData::HoldOpen) }, { TEXT("Dimmed"), Graph.CustomData(TEXT("Dimmed"), IronveilDropData::HoldDimmed) },
				{ TEXT("Gone"), Graph.CustomData(TEXT("Gone"), IronveilDropData::HoldGone) }, { TEXT("High"), Graph.CustomData(TEXT("High"), IronveilDropData::HoldHigh) },
				{ TEXT("Ahead"), Graph.LocalToWorldVector(Graph.Mask(Graph.Color(FLinearColor(1.f, 0.f, 0.f)), true, true, true)) }, { TEXT("Lamps"), Graph.ScalarParameter(TEXT("Lamps"), 1.f) }, { TEXT("Day"), Graph.ScalarParameter(TEXT("Day"), 1.f) } }, 3), MP_EmissiveColor);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	bool SaveHold(const FParts& Hold, UMaterialInterface* Look)
	{
		if (!Look || Hold.Levels.Num() != HoldSizes.Num())
		{
			return false;
		}
		TArray<FIronveilMeshBuilder> Levels;
		for (const FLevel& Level : Hold.Levels)
		{
			FIronveilMeshBuilder& Mesh = Levels.Emplace_GetRef(1);
			for (int32 Index = 0; Index < Level.Corners.Num(); ++Index)
			{
				const FCorner& Corner = Level.Corners[Index];
				const uint8* const Color = &Level.Colors[Index * 4];
				const int32 Vertex = Mesh.AddVertex(Corner.Position, Corner.Normal, FLinearColor(Color[0] / 255.f, Color[1] / 255.f, Color[2] / 255.f), Corner.UV);
				Mesh.SetTangent(Vertex, Corner.Tangent, Corner.Sign);
			}
			for (int32 Index = 0; Index < Level.Triangles.Num(); Index += 3)
			{
				const int32 A = Level.Triangles[Index];
				const int32 B = Level.Triangles[Index + 1];
				const int32 C = Level.Triangles[Index + 2];
				const FVector3f Place = Level.Corners[A].Position;
				Mesh.AddTriangle(0, A, B, C, FVector3f::CrossProduct(Level.Corners[B].Position - Place, Level.Corners[C].Position - Place));
			}
		}
		TArray<const FIronveilMeshBuilder*> Pointers;
		for (const FIronveilMeshBuilder& Level : Levels)
		{
			Pointers.Add(&Level);
		}
		// Shut in by the hull, which casts the shadow for both.
		return IronveilMeshAssets::SaveStaticMesh(ModelsRoot / TEXT("SM_Drop_Hold"), Pointers, HoldSizes, { Look }, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1,
			/*bFullPrecisionUVs*/ true, /*ShadowLODs*/ 0) != nullptr;
	}

	// -- What moves.

	void Describe(const FLevel& Level, FName Slot, FMeshDescription& Out)
	{
		FSkeletalMeshAttributes Attributes(Out);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		UVs.SetNumChannels(1);

		TArray<FVertexInstanceID> Corners;
		Corners.Reserve(Level.Corners.Num());
		for (int32 Index = 0; Index < Level.Corners.Num(); ++Index)
		{
			const FCorner& Corner = Level.Corners[Index];
			const FVertexID Vertex = Out.CreateVertex();
			Positions[Vertex] = Corner.Position;
			// Every part is stiff: one bone carries it whole.
			const UE::AnimationCore::FBoneWeight Whole(static_cast<FBoneIndexType>(Level.Bones[Index]), 1.f);
			Weights.Set(Vertex, UE::AnimationCore::FBoneWeights::Create(MakeArrayView(&Whole, 1)));
			const FVertexInstanceID Instance = Out.CreateVertexInstance(Vertex);
			Normals[Instance] = Corner.Normal;
			Tangents[Instance] = Corner.Tangent;
			Signs[Instance] = Corner.Sign;
			UVs.Set(Instance, 0, Corner.UV);
			Corners.Add(Instance);
		}
		const FPolygonGroupID Group = Out.CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
		for (int32 Index = 0; Index < Level.Triangles.Num(); Index += 3)
		{
			const FVertexInstanceID Triangle[] = { Corners[Level.Triangles[Index]], Corners[Level.Triangles[Index + 1]], Corners[Level.Triangles[Index + 2]] };
			Out.CreateTriangle(Group, Triangle);
		}
	}

	/** SK_Drop_Works on a skeleton of its own, every bone at the place its part turns about, straight under the root. */
	bool SaveWorks(const FParts& Works, UMaterialInterface* Look)
	{
		if (!Look || Works.Levels.Num() != IronveilDropWorks::LevelCount)
		{
			return false;
		}
		const FString MeshName = TEXT("SK_Drop_Works");
		const FString SkeletonName = TEXT("SK_Drop_Works_Skeleton");
		UPackage* const SkeletonPackage = IronveilEditorAssets::MakeFreshPackage(ModelsRoot / SkeletonName, FPackageName::GetAssetPackageExtension());
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(ModelsRoot / MeshName, FPackageName::GetAssetPackageExtension());
		if (!SkeletonPackage || !Package)
		{
			return false;
		}
		FReferenceSkeleton Bones;
		{
			FReferenceSkeletonModifier Modifier(Bones, nullptr);
			for (int32 Index = 0; Index < Works.Bones.Num(); ++Index)
			{
				Modifier.Add(FMeshBoneInfo(Works.Bones[Index].Key, Works.Bones[Index].Key.ToString(), Index == 0 ? INDEX_NONE : 0), FTransform(FVector(Works.Bones[Index].Value)));
			}
		}
		const FName Slot(TEXT("Works"));
		TArray<FMeshDescription> Levels;
		Levels.SetNum(Works.Levels.Num());
		TArray<const FMeshDescription*> Pointers;
		for (int32 Index = 0; Index < Levels.Num(); ++Index)
		{
			Describe(Works.Levels[Index], Slot, Levels[Index]);
			Pointers.Add(&Levels[Index]);
		}

		USkeleton* const Skeleton = NewObject<USkeleton>(SkeletonPackage, *SkeletonName, RF_Public | RF_Standalone);
		USkeletalMesh* const Mesh = NewObject<USkeletalMesh>(Package, *MeshName, RF_Public | RF_Standalone);
		Mesh->SetSkeleton(Skeleton);
		FStaticToSkeletalMeshConverter::FInitializationParams Params;
		const TArray<FSkeletalMaterial> Materials = { FSkeletalMaterial(Look, Slot, Slot) };
		Params.Materials = Materials;
		Params.bRecomputeNormals = false;
		Params.bRecomputeTangents = false;
		if (!FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromMeshDescriptions(Mesh, Pointers, Bones, Params) || !Skeleton->MergeAllBonesToBoneTree(Mesh, /*bShowProgress*/ false))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Aircraft: the engine did not take the works."));
			return false;
		}
		// The game says which level is drawn (IronveilDropWorks): the last one has no wheels and must never come by itself.
		for (int32 Index = 0; Index < Mesh->GetLODNum(); ++Index)
		{
			Mesh->GetLODInfo(Index)->ScreenSize = FMath::Pow(0.5f, static_cast<float>(Index));
		}
		Skeleton->SetPreviewMesh(Mesh);
		Mesh->PostEditChange();
		const FSkeletalMeshRenderData* const Data = Mesh->GetResourceForRendering();
		if (!Data || Data->LODRenderData.Num() != Works.Levels.Num())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Aircraft: the works have lost a level."));
			return false;
		}
		for (int32 Index = 0; Index < Works.Levels.Num(); ++Index)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Aircraft: works, level %d: %d triangles of %d, %d sections."), Index, Data->LODRenderData[Index].GetTotalFaces(), Works.Levels[Index].Triangles.Num() / 3,
				Data->LODRenderData[Index].RenderSections.Num());
		}
		return IronveilEditorAssets::SaveAsset(Skeleton) && IronveilEditorAssets::SaveAsset(Mesh);
	}
}

bool IronveilDropAircraft::Build(const FString& SourceFolder, UMaterialInterface* Works, UTexture2D* Lining)
{
	using namespace IronveilDropAircraftDetail;

	FParts Moving;
	FParts Hold;
	if (!ReadParts(SourceFolder / TEXT("DropWorks.parts"), Moving) || !ReadParts(SourceFolder / TEXT("DropHold.parts"), Hold))
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Aircraft: DropWorks.parts or DropHold.parts cannot be read; run Tools/BuildDrop.py first."));
		return false;
	}
	const bool bWorks = SaveWorks(Moving, Works);
	const bool bHold = SaveHold(Hold, MakeHoldMaterial(Lining));
	const bool bBelts = IronveilDropBelts::Build();
	const bool bLamps = IronveilDropLamps::Build();
	const bool bWake = IronveilDropWakeModel::Build();
	auto Said = [](bool bSaved) { return bSaved ? TEXT("saved") : TEXT("not saved"); };
	UE_LOG(LogIronveilContent, Display, TEXT("Aircraft: the works %s, the hold %s, the belts %s, the lamps %s, the wake and its shade %s."), Said(bWorks), Said(bHold), Said(bBelts), Said(bLamps), Said(bWake));
	return bWorks && bHold && bBelts && bLamps && bWake;
}
