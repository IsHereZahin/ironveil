#include "IronveilCharacterCommandlet.h"

#include "Animation/Skeleton.h"
#include "BoneWeights.h"
#include "Characters/ContactShade.h"
#include "Characters/OwnLook.h"
#include "Characters/UniformPaint.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapMaterialGraph.h"
#include "IronveilMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Serialization/MemoryReader.h"
#include "SkeletalMeshAttributes.h"
#include "StaticToSkeletalMeshConverter.h"
#include "UObject/Package.h"

namespace IronveilCharacterDetail
{
	using FPin = FIronveilMaterialPin;

	const FString Root = TEXT("/Game/Characters/Rigger");
	const TCHAR* const SkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");
	const TCHAR* const PhysicsPath = TEXT("/Game/Characters/Mannequins/Rigs/PA_Mannequin.PA_Mannequin");
	/** A made mesh: its file, the asset it becomes and its materials, in the order the builder numbers them. */
	struct FKind
	{
		const TCHAR* File;
		const TCHAR* Asset;
		TArray<const TCHAR*> Parts;
		/** The share of the screen's height each of its levels is shown from. */
		TArray<float> ScreenSizes;
	};
	/**
	 * The player's own body, 3.5 m from the camera, takes about 0.7; at 1.0 of these the next levels begin near 8, 22 and
	 * 50 m.
	 */
	const FKind BodyKind{ TEXT("Rigger.body"), TEXT("SKM_Rigger"), { TEXT("Body"), TEXT("Head") }, { 1.f, 0.3f, 0.11f, 0.05f } };
	/** Worn over the body on the same bones, from the plane until the ground: closed, and once the canopy is out. */
	const FKind PackKinds[] = {
		{ TEXT("Pack.body"), TEXT("SKM_Rigger_Pack"), { TEXT("Pack") }, { 1.f, 0.08f } },
		{ TEXT("PackOpen.body"), TEXT("SKM_Rigger_PackOpen"), { TEXT("Pack") }, { 1.f, 0.08f } },
	};
	/** The switch in M_Rigger that only the head's instance turns on: the player's own face, eyes and haircut (FOwnLook). */
	const FName OwnFace = TEXT("Own Face");
	constexpr int32 FileVersion = 1;
	/** As many levels of detail as the engine takes. */
	constexpr int32 MostSteps = 8;
	constexpr int32 BonesAVertex = 4;

	FString SourceFolder() { return FPaths::ProjectDir() / TEXT("Local/Sources/Made/Character"); }

	struct FBone
	{
		FName Name;
		int32 Parent = INDEX_NONE;
		FTransform Local;
	};

	/** A corner of the mesh as the builder writes it. */
	struct FWedge
	{
		FVector3f Position;
		FVector3f Normal;
		FVector3f Tangent;
		float Sign;
		FVector2f UV;
	};
	static_assert(sizeof(FWedge) == 48);

	struct FStep
	{
		TArray<FWedge> Wedges;
		/** BonesAVertex of each for every wedge. */
		TArray<int32> Bones;
		TArray<float> Shares;
		TArray<int32> Corners;
		/** Of each triangle, an index into its kind's parts. */
		TArray<int32> Materials;
	};

	struct FBody
	{
		TArray<FBone> Bones;
		TArray<FStep> Steps;
	};

	template <typename T>
	void ReadArray(FArchive& File, TArray<T>& Out, int32 Count)
	{
		Out.SetNumUninitialized(Count);
		File.Serialize(Out.GetData(), static_cast<int64>(Count) * sizeof(T));
	}

	/** A made mesh; its layout is written down in Tools/BuildCharacter.py (write). */
	bool ReadBody(const TCHAR* Name, FBody& Out)
	{
		const FString Path = SourceFolder() / Name;
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Character: %s is missing; run Tools/BuildCharacter.py and Tools/BuildPack.py first."), *Path);
			return false;
		}
		FMemoryReader File(Bytes);
		char Mark[4] = {};
		File.Serialize(Mark, sizeof(Mark));
		int32 Version = 0;
		int32 BoneCount = 0;
		int32 StepCount = 0;
		File << Version << BoneCount << StepCount;
		if (FMemory::Memcmp(Mark, "IVBD", sizeof(Mark)) != 0 || Version != FileVersion || BoneCount <= 0 || BoneCount > 256 || StepCount <= 0 || StepCount > MostSteps)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Character: %s is not a body this version reads."), *Path);
			return false;
		}
		for (int32 Index = 0; Index < BoneCount && !File.IsError(); ++Index)
		{
			int32 Length = 0;
			File << Length;
			if (Length <= 0 || Length > 64)
			{
				return false;
			}
			TArray<ANSICHAR> Letters;
			Letters.SetNumZeroed(Length + 1);
			File.Serialize(Letters.GetData(), Length);
			FBone& Bone = Out.Bones.AddDefaulted_GetRef();
			Bone.Name = FName(ANSI_TO_TCHAR(Letters.GetData()));
			double Numbers[7] = {};
			File << Bone.Parent;
			File.Serialize(Numbers, sizeof(Numbers));
			Bone.Local = FTransform(FQuat(Numbers[3], Numbers[4], Numbers[5], Numbers[6]).GetNormalized(), FVector(Numbers[0], Numbers[1], Numbers[2]));
			if (Bone.Parent >= Index)
			{
				return false;
			}
		}
		for (int32 Index = 0; Index < StepCount && !File.IsError(); ++Index)
		{
			FStep& Step = Out.Steps.AddDefaulted_GetRef();
			int32 Wedges = 0;
			int32 Triangles = 0;
			File << Wedges << Triangles;
			if (Wedges <= 0 || Triangles <= 0 || Wedges > 200000 || Triangles > 200000)
			{
				return false;
			}
			ReadArray(File, Step.Wedges, Wedges);
			ReadArray(File, Step.Bones, Wedges * BonesAVertex);
			ReadArray(File, Step.Shares, Wedges * BonesAVertex);
			ReadArray(File, Step.Corners, Triangles * 3);
			ReadArray(File, Step.Materials, Triangles);
		}
		return !File.IsError();
	}

	UTexture2D* SaveSheet(const TCHAR* Part, const TCHAR* FileSuffix, const TCHAR* AssetSuffix)
	{
		const FString Path = SourceFolder() / FString::Printf(TEXT("Rigger_%s_%s.png"), Part, FileSuffix);
		const FString Name = FString::Printf(TEXT("T_Rigger_%s_%s"), Part, AssetSuffix);
		const bool bColor = FCString::Strcmp(AssetSuffix, TEXT("Color")) == 0;
		const bool bNormal = FCString::Strcmp(AssetSuffix, TEXT("Normal")) == 0;
		FImage Image;
		if (!FImageUtils::LoadImage(*Path, Image) || Image.SizeX <= 0)
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Character: %s cannot be read."), *Path);
			return nullptr;
		}
		// The bytes as they stand: the colour's are sRGB already, the others hold plain numbers.
		Image.GammaSpace = bColor ? EGammaSpace::sRGB : EGammaSpace::Linear;
		FImage Bytes;
		Image.CopyTo(Bytes, ERawImageFormat::BGRA8, Image.GammaSpace);
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(Root / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Bytes.SizeX, Bytes.SizeY, 1, 1, TSF_BGRA8, Bytes.RawData.GetData());
		Texture->SRGB = bColor;
		Texture->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
		Texture->LODGroup = bNormal ? TEXTUREGROUP_CharacterNormalMap : TEXTUREGROUP_Character;
		// Always whole in memory: every player on the map wears the same six, so it costs a few megabytes once. Streamed, they
		// follow a jump of the camera (the scope, a kill, the lobby) some frames late, eyes and seams a blur till then.
		Texture->NeverStream = true;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	}

	/**
	 * M_Rigger: the painted sheets. The mask's blue says what is dyed: the yoke, the collar and the boots' tabs in the team's
	 * colour, on the head's sheet the hair in the player's own. Where its alpha is empty lies what else is the player's own
	 * (FOwnLook): the trousers, or the skin. The head's vertices are pushed to the shape of the player's face and haircut as
	 * well: that costs a few sums a vertex and no memory, where morphs or more heads would. Nothing on the head is steel, so
	 * the mask's green, which says that on the body, says there where the iris is.
	 */
	UMaterial* MakeMaterial(UTexture2D* Color, UTexture2D* Normal, UTexture2D* Mask)
	{
		UMaterial* const Material = Color && Normal && Mask ? IronveilMapMaterials::New(Root, TEXT("M_Rigger")) : nullptr;
		if (!Material)
		{
			return nullptr;
		}
		Material->SetMaterialUsage(MATUSAGE_SkeletalMesh);
		// Nothing here is worked out from the place in the world, so half precision does.
		Material->FloatPrecisionMode = EMaterialFloatPrecisionMode::MFPM_Default;
		FIronveilMaterialGraph Graph(*Material);
		const FPin UV = Graph.TexCoord(0);
		const FPin Painted = Graph.TextureParameter(TEXT("Color"), Color, UV);
		const FPin Sheet = Graph.TextureParameter(TEXT("Mask"), Mask, UV);
		const FPin EyesAndCut = Graph.ColorParameter(FOwnLook::EyesAndCut, FLinearColor(1.f, 1.f, 1.f, 0.f));
		const FPin Iris = Graph.StaticSwitch(OwnFace, Graph.Lerp(Graph.Color(FLinearColor::White), EyesAndCut, FPin{ Sheet.Expression, 2 }), Graph.Color(FLinearColor::White));
		// The dyed cloth is painted grey about 0.8; the strength (1.25) brings the team's colour back to its own.
		Graph.Output(Graph.Custom(*FString::Printf(TEXT("return Paint * (1.0 - Share + Dye * %.2f * Share) * lerp(Own, 1.0, Plain) * Iris;"), FOwnLook::DyeStrength),
			{ { TEXT("Paint"), Graph.Mask(Painted, true, true, true) }, { TEXT("Share"), FPin{ Sheet.Expression, 3 } },
				{ TEXT("Dye"), Graph.ColorParameter(UniformPaint::Tint, UniformPaint::Neutral) },
				{ TEXT("Plain"), FPin{ Sheet.Expression, 4 } }, { TEXT("Own"), Graph.ColorParameter(FOwnLook::Tint, FLinearColor::White) },
				{ TEXT("Iris"), Iris } }, 3), MP_BaseColor);
		Graph.Output(FPin{ Sheet.Expression, 1 }, MP_Roughness);
		Graph.Output(Graph.StaticSwitch(OwnFace, Graph.Scalar(0.f), FPin{ Sheet.Expression, 2 }), MP_Metallic);
		Graph.Output(FPin{ Painted.Expression, 4 }, MP_AmbientOcclusion);
		// Cloth, skin and hair shine less than half as much as the default: at 0.4 the sky still lay on them as a grey blue
		// film, on the dark parts and in the shade most of all, and took the colour out of the yoke. Hair is the darkest of all
		// and turned navy by it: it has a third of that.
		const FPin HairShare{ Sheet.Expression, 3 };
		Graph.Output(Graph.StaticSwitch(OwnFace, Graph.Lerp(Graph.Scalar(0.22f), Graph.Scalar(0.08f), HairShare), Graph.Scalar(0.22f)), MP_Specular);
		Graph.Output(Graph.TextureParameter(TEXT("Normal"), Normal, UV, /*bNormalMap*/ true), MP_Normal);
		// Where jaw, nose, brow and cheeks lie, in cm (head in Tools/CharacterStations.json; z up from the ground, y ahead); the
		// chin goes with the jaw. The eyes, the ears and the hair's edge stay where they are.
		const FPin Pushed = Graph.Custom(TEXT(
			"float Side = abs(Rest.x);"
			"float4 Up = (Rest.z - float4(153.8, 159.2, 164.7, 158.2)) / float4(2.8, 1.5, 1.0, 1.7);"
			"float3 Out = (Side - float3(0.0, 2.2, 4.9)) / float3(1.7, 2.6, 1.7);"
			"float4 Ahead = smoothstep(float4(-3.0, 7.6, 5.0, 2.0), float4(0.0, 9.2, 7.0, 5.0), Rest.yyyy);"
			"float4 Where = exp(-Up * Up) * float4(smoothstep(3.0, 5.4, Side), exp(-Out * Out)) * Ahead;"
			"float2 Chin = float2(Rest.z - 152.4, Side) / float2(1.5, 2.6);"
			"Where.x += 0.6 * exp(-dot(Chin, Chin)) * smoothstep(4.0, 7.0, Rest.y);"
			// The haircut: the hair lies left of the sheet's edge (HAIR_ASIDE in Tools/BuildCharacter.py). Short, all of it comes
			// down; full, the top rises. Both draw the front back from the forehead.
			"float High = smoothstep(167.0, 172.0, Rest.z);"
			"float Front = smoothstep(5.0, 8.5, Rest.y) * smoothstep(174.0, 170.0, Rest.z);"
			"float Hair = Cut > 0.0 ? lerp(-0.2, 0.9, High) : lerp(-0.5, -1.4, High);"
			"return Normal * (dot(Where, Shape) + (UV.x < 0.0 ? abs(Cut) * (Hair - 1.3 * Front) : 0.0));"),
			{ { TEXT("Rest"), Graph.MeshPosition() }, { TEXT("Normal"), Graph.VertexNormal() }, { TEXT("UV"), UV },
				{ TEXT("Shape"), FPin{ Graph.ColorParameter(FOwnLook::FaceShape, FLinearColor::Transparent).Expression, 5 } },
				{ TEXT("Cut"), FPin{ EyesAndCut.Expression, 4 } } }, 3);
		Graph.Output(Graph.StaticSwitch(OwnFace, Pushed, Graph.Color(FLinearColor::Black)), MP_WorldPositionOffset);
		return IronveilMapMaterials::Finish(Material, Graph);
	}

	UMaterialInterface* MakeLook(const TCHAR* Part, UMaterial* Master, UTexture2D* Color, UTexture2D* Normal, UTexture2D* Mask)
	{
		const FString Name = FString::Printf(TEXT("MI_Rigger_%s"), Part);
		UPackage* const Package = Master && Color && Normal && Mask ? IronveilEditorAssets::MakeFreshPackage(Root / Name, FPackageName::GetAssetPackageExtension()) : nullptr;
		if (!Package)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* const Look = NewObject<UMaterialInstanceConstant>(Package, *Name, RF_Public | RF_Standalone);
		Look->SetParentEditorOnly(Master);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Color")), Color);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Normal")), Normal);
		Look->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Mask")), Mask);
		if (FName(Part) == FOwnLook::HeadSlot)
		{
			// The hair as painted, where nobody gives it a colour of its own.
			Look->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(UniformPaint::Tint), FLinearColor::White / FOwnLook::DyeStrength);
			Look->SetStaticSwitchParameterValueEditorOnly(FMaterialParameterInfo(OwnFace), true);
		}
		Look->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Look) ? Look : nullptr;
	}

	/** SM_ContactShade and its material: the dark patch under a body's feet and trunk (UContactShadeComponent says what is where). */
	bool SaveContactShade()
	{
		UMaterial* const Material = IronveilMapMaterials::New(Root, TEXT("M_ContactShade"));
		if (!Material)
		{
			return false;
		}
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		// Only small numbers on the square itself: half precision does.
		Material->FloatPrecisionMode = EMaterialFloatPrecisionMode::MFPM_Default;
		FIronveilMaterialGraph Graph(*Material);
		FPin Spots[UContactShadeComponent::SpotCount];
		for (int32 Index = 0; Index < UContactShadeComponent::SpotCount; ++Index)
		{
			const int32 First = Index * UContactShadeComponent::FloatsASpot;
			auto Read = [&](const TCHAR* Part, int32 Offset) { return Graph.CustomData(FName(*FString::Printf(TEXT("Spot%d%s"), Index, Part)), First + Offset); };
			Spots[Index] = Graph.Append(Graph.Append(Read(TEXT("X"), 0), Read(TEXT("Y"), 1)), Read(TEXT("Dark"), 2));
		}
		Graph.Output(Graph.Color(FLinearColor(0.012f, 0.013f, 0.016f)), MP_EmissiveColor);
		// A sole is longer than it is wide, and its shade shows only where it reaches past the boot; the trunk's is broad and soft. Each spot takes away from the light the others leave.
		Graph.Output(Graph.Custom(TEXT(R"(
float2 At = UV * 2.0 - 1.0;
float2 A = (At - Left.xy) / float2(0.29, 0.19);
float2 B = (At - Right.xy) / float2(0.29, 0.19);
float2 C = (At - Hips.xy) / float2(0.60, 0.52);
float2 D = (At - Chest.xy) / float2(0.60, 0.52);
float4 Near = saturate(1.0 - float4(dot(A, A), dot(B, B), dot(C, C), dot(D, D)));
float4 Light = 1.0 - Near * sqrt(Near) * float4(Left.z, Right.z, Hips.z, Chest.z);
return 1.0 - Light.x * Light.y * Light.z * Light.w;)"),
			{ { TEXT("UV"), Graph.TexCoord(0) }, { TEXT("Left"), Spots[0] }, { TEXT("Right"), Spots[1] }, { TEXT("Hips"), Spots[2] }, { TEXT("Chest"), Spots[3] } }, 1), MP_Opacity);
		if (!IronveilMapMaterials::Finish(Material, Graph))
		{
			return false;
		}
		constexpr float Half = UContactShadeComponent::HalfSize;
		FIronveilMeshBuilder Square;
		int32 Corners[4];
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FVector2f UV(Index == 1 || Index == 2 ? 1.f : 0.f, Index >= 2 ? 1.f : 0.f);
			Corners[Index] = Square.AddVertex(FVector3f((UV.X * 2.f - 1.f) * Half, (UV.Y * 2.f - 1.f) * Half, 0.f), FVector3f::UpVector, FLinearColor::White, UV);
		}
		Square.AddQuad(0, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f::UpVector);
		return IronveilMeshAssets::SaveStaticMesh(Root / TEXT("SM_ContactShade"), { &Square }, { 1.f }, { Material }, EIronveilMeshCollision::None) != nullptr;
	}

	bool DescribeStep(const FStep& Step, int32 BoneCount, TConstArrayView<const TCHAR*> Parts, FMeshDescription& Out)
	{
		FSkeletalMeshAttributes Attributes(Out);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		TPolygonGroupAttributesRef<FName> Slots = Attributes.GetPolygonGroupMaterialSlotNames();
		UVs.SetNumChannels(1);

		Out.ReserveNewVertices(Step.Wedges.Num());
		Out.ReserveNewVertexInstances(Step.Wedges.Num());
		Out.ReserveNewTriangles(Step.Materials.Num());
		TArray<FVertexInstanceID> Corners;
		Corners.Reserve(Step.Wedges.Num());
		for (int32 Index = 0; Index < Step.Wedges.Num(); ++Index)
		{
			const FWedge& Wedge = Step.Wedges[Index];
			const FVertexID Vertex = Out.CreateVertex();
			Positions[Vertex] = Wedge.Position;
			TArray<UE::AnimationCore::FBoneWeight, TInlineAllocator<BonesAVertex>> Shares;
			for (int32 Slot = Index * BonesAVertex; Slot < (Index + 1) * BonesAVertex; ++Slot)
			{
				if (Step.Shares[Slot] > 0.f)
				{
					if (!FMath::IsWithin(Step.Bones[Slot], 0, BoneCount))
					{
						return false;
					}
					Shares.Emplace(static_cast<FBoneIndexType>(Step.Bones[Slot]), Step.Shares[Slot]);
				}
			}
			Weights.Set(Vertex, UE::AnimationCore::FBoneWeights::Create(MakeArrayView(Shares)));
			const FVertexInstanceID Corner = Out.CreateVertexInstance(Vertex);
			Normals[Corner] = Wedge.Normal;
			Tangents[Corner] = Wedge.Tangent;
			Signs[Corner] = Wedge.Sign;
			UVs.Set(Corner, 0, Wedge.UV);
			Corners.Add(Corner);
		}
		TArray<FPolygonGroupID> Groups;
		for (const TCHAR* Part : Parts)
		{
			const FPolygonGroupID Group = Out.CreatePolygonGroup();
			Slots[Group] = FName(Part);
			Groups.Add(Group);
		}
		for (int32 Index = 0; Index < Step.Materials.Num(); ++Index)
		{
			if (!Groups.IsValidIndex(Step.Materials[Index]))
			{
				return false;
			}
			FVertexInstanceID Triangle[3];
			for (int32 Side = 0; Side < 3; ++Side)
			{
				const int32 Corner = Step.Corners[Index * 3 + Side];
				if (!Corners.IsValidIndex(Corner))
				{
					return false;
				}
				Triangle[Side] = Corners[Corner];
			}
			Out.CreateTriangle(Groups[Step.Materials[Index]], Triangle);
		}
		return true;
	}

	USkeletalMesh* MakeMesh(const FKind& Kind, const FBody& Body, USkeleton* Skeleton, TConstArrayView<UMaterialInterface*> Looks)
	{
		FReferenceSkeleton Bones;
		{
			FReferenceSkeletonModifier Modifier(Bones, Skeleton);
			for (const FBone& Bone : Body.Bones)
			{
				if (Skeleton->GetReferenceSkeleton().FindBoneIndex(Bone.Name) == INDEX_NONE)
				{
					UE_LOG(LogIronveilContent, Error, TEXT("Character: the clips have no bone %s."), *Bone.Name.ToString());
					return nullptr;
				}
				Modifier.Add(FMeshBoneInfo(Bone.Name, Bone.Name.ToString(), Bone.Parent), Bone.Local);
			}
		}

		TArray<FMeshDescription> Steps;
		Steps.SetNum(Body.Steps.Num());
		TArray<const FMeshDescription*> StepPointers;
		for (int32 Index = 0; Index < Steps.Num(); ++Index)
		{
			if (!DescribeStep(Body.Steps[Index], Body.Bones.Num(), Kind.Parts, Steps[Index]))
			{
				UE_LOG(LogIronveilContent, Error, TEXT("Character: level %d of %s is broken."), Index, Kind.Asset);
				return nullptr;
			}
			StepPointers.Add(&Steps[Index]);
		}
		TArray<FSkeletalMaterial> Materials;
		for (int32 Index = 0; Index < Kind.Parts.Num(); ++Index)
		{
			Materials.Emplace(Looks[Index], FName(Kind.Parts[Index]), FName(Kind.Parts[Index]));
		}

		const FString Name = Kind.Asset;
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(Root / Name, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		USkeletalMesh* const Mesh = NewObject<USkeletalMesh>(Package, *Name, RF_Public | RF_Standalone);
		Mesh->SetSkeleton(Skeleton);
		FStaticToSkeletalMeshConverter::FInitializationParams Params;
		Params.Materials = Materials;
		Params.bRecomputeNormals = false;
		Params.bRecomputeTangents = false;
		if (!FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromMeshDescriptions(Mesh, StepPointers, Bones, Params))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Character: the engine did not take the body."));
			return nullptr;
		}
		for (int32 Index = 0; Index < Mesh->GetLODNum(); ++Index)
		{
			Mesh->GetLODInfo(Index)->ScreenSize = Kind.ScreenSizes[Index];
		}
		Mesh->SetPhysicsAsset(LoadObject<UPhysicsAsset>(nullptr, PhysicsPath));
		Mesh->PostEditChange();
		if (!Skeleton->IsCompatibleMesh(Mesh))
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Character: the body does not fit the clips' bones."));
			return nullptr;
		}
		return Mesh;
	}

	/** What came out, against what the builder made. */
	bool Check(const USkeletalMesh& Mesh, const FBody& Body)
	{
		const FSkeletalMeshRenderData* const Data = Mesh.GetResourceForRendering();
		bool bOk = Data && Data->LODRenderData.Num() == Body.Steps.Num();
		for (int32 Index = 0; bOk && Index < Data->LODRenderData.Num(); ++Index)
		{
			const FSkeletalMeshLODRenderData& Level = Data->LODRenderData[Index];
			const int32 Triangles = Level.GetTotalFaces();
			UE_LOG(LogIronveilContent, Display, TEXT("Character: level %d has %d triangles (%d made), %d vertices, %d sections, shown under %.2f."), Index, Triangles, Body.Steps[Index].Materials.Num(),
				Level.GetNumVertices(), Level.RenderSections.Num(), Mesh.GetLODInfo(Index)->ScreenSize.Default);
			bOk &= Triangles >= Body.Steps[Index].Materials.Num() * 0.98;
		}
		const FBoxSphereBounds Bounds = Mesh.GetBounds();
		UE_LOG(LogIronveilContent, Display, TEXT("Character: %s, from %s to %s."), *Mesh.GetName(), *(Bounds.Origin - Bounds.BoxExtent).ToCompactString(), *(Bounds.Origin + Bounds.BoxExtent).ToCompactString());
		return bOk;
	}

	/** What the meshes of one run have in common. */
	struct FShared
	{
		USkeleton* Skeleton = nullptr;
		/** Made from the first part's sheets when there is none yet. */
		UMaterial* Master = nullptr;
		TMap<FString, UMaterialInterface*> Looks;
	};

	/** A made mesh with its sheets, looks and levels. */
	bool Import(const FKind& Kind, FShared& Shared)
	{
		FBody Body;
		if (!ReadBody(Kind.File, Body) || Body.Steps.Num() != Kind.ScreenSizes.Num())
		{
			UE_LOG(LogIronveilContent, Error, TEXT("Character: %s cannot be read."), Kind.File);
			return false;
		}
		TArray<UMaterialInterface*> Looks;
		for (const TCHAR* Part : Kind.Parts)
		{
			// The two packs share a look: made once.
			UMaterialInterface*& Look = Shared.Looks.FindOrAdd(Part);
			if (!Look)
			{
				UTexture2D* const Color = SaveSheet(Part, TEXT("colour"), TEXT("Color"));
				UTexture2D* const Normal = SaveSheet(Part, TEXT("normal"), TEXT("Normal"));
				UTexture2D* const Mask = SaveSheet(Part, TEXT("mask"), TEXT("Mask"));
				if (!Shared.Master)
				{
					Shared.Master = MakeMaterial(Color, Normal, Mask);
				}
				Look = MakeLook(Part, Shared.Master, Color, Normal, Mask);
			}
			if (!Look)
			{
				return false;
			}
			Looks.Add(Look);
		}
		USkeletalMesh* const Mesh = MakeMesh(Kind, Body, Shared.Skeleton, Looks);
		return Mesh && Check(*Mesh, Body) && IronveilEditorAssets::SaveAsset(Mesh);
	}
}

UIronveilCharacterCommandlet::UIronveilCharacterCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UIronveilCharacterCommandlet::Main(const FString& Params)
{
	using namespace IronveilCharacterDetail;

	FShared Shared;
	Shared.Skeleton = LoadObject<USkeleton>(nullptr, SkeletonPath);
	if (!Shared.Skeleton)
	{
		UE_LOG(LogIronveilContent, Error, TEXT("Character: the clips' skeleton cannot be read."));
		return 1;
	}
	FString Only;
	FParse::Value(*Params, TEXT("Only="), Only);
	if (Only != TEXT("Pack"))
	{
		if (!Import(BodyKind, Shared) || !SaveContactShade())
		{
			return 1;
		}
	}
	else
	{
		Shared.Master = LoadObject<UMaterial>(nullptr, *(Root / TEXT("M_Rigger.M_Rigger")));
	}
	for (const FKind& Kind : PackKinds)
	{
		if (!Import(Kind, Shared))
		{
			return 1;
		}
	}
	return 0;
}
