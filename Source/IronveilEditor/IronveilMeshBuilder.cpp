#include "IronveilMeshBuilder.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

namespace
{
	/** Deterministic 0..1 noise for a lattice point. */
	float LatticeHash(int32 X, int32 Y, int32 Z, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 73856093u ^ static_cast<uint32>(Y) * 19349663u ^ static_cast<uint32>(Z) * 83492791u ^ static_cast<uint32>(Seed) * 2654435761u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Smooth 3D value noise, -1..1. */
	float Noise3(const FVector3f& P, int32 Seed)
	{
		const int32 X = FMath::FloorToInt(P.X);
		const int32 Y = FMath::FloorToInt(P.Y);
		const int32 Z = FMath::FloorToInt(P.Z);
		const float FX = FMath::SmoothStep(0.f, 1.f, P.X - X);
		const float FY = FMath::SmoothStep(0.f, 1.f, P.Y - Y);
		const float FZ = FMath::SmoothStep(0.f, 1.f, P.Z - Z);
		auto Corner = [&](int32 DX, int32 DY, int32 DZ) { return LatticeHash(X + DX, Y + DY, Z + DZ, Seed); };
		const float Bottom = FMath::Lerp(FMath::Lerp(Corner(0, 0, 0), Corner(1, 0, 0), FX), FMath::Lerp(Corner(0, 1, 0), Corner(1, 1, 0), FX), FY);
		const float Top = FMath::Lerp(FMath::Lerp(Corner(0, 0, 1), Corner(1, 0, 1), FX), FMath::Lerp(Corner(0, 1, 1), Corner(1, 1, 1), FX), FY);
		return FMath::Lerp(Bottom, Top, FZ) * 2.f - 1.f;
	}
}

FIronveilMeshBuilder::FIronveilMeshBuilder(int32 SectionCount)
{
	SectionIndices.SetNum(FMath::Max(SectionCount, 1));
}

int32 FIronveilMeshBuilder::AddVertex(const FVector3f& Position, const FVector3f& Normal, const FLinearColor& Color, const FVector2f& UV)
{
	FVertex& Vertex = Vertices.AddDefaulted_GetRef();
	Vertex.Position = Position;
	Vertex.Normal = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
	Vertex.Color = Color;
	Vertex.UV = UV;
	return Vertices.Num() - 1;
}

void FIronveilMeshBuilder::SetTangent(int32 Vertex, const FVector3f& Tangent)
{
	Vertices[Vertex].Tangent = Tangent;
}

void FIronveilMeshBuilder::AddTriangle(int32 Section, int32 A, int32 B, int32 C, const FVector3f& Facing)
{
	// The engine takes (C - A) x (B - A) as a triangle's front.
	const FVector3f& PA = Vertices[A].Position;
	const FVector3f Front = FVector3f::CrossProduct(Vertices[C].Position - PA, Vertices[B].Position - PA);
	if (FVector3f::DotProduct(Front, Facing) < 0.f)
	{
		Swap(B, C);
	}
	TArray<int32>& Indices = SectionIndices[FMath::Clamp(Section, 0, SectionIndices.Num() - 1)];
	Indices.Add(A);
	Indices.Add(B);
	Indices.Add(C);
}

void FIronveilMeshBuilder::AddQuad(int32 Section, int32 A, int32 B, int32 C, int32 D, const FVector3f& Facing)
{
	AddTriangle(Section, A, B, C, Facing);
	AddTriangle(Section, A, C, D, Facing);
}

void FIronveilMeshBuilder::AddBox(int32 Section, const FVector3f& Center, const FVector3f& HalfSize, const FQuat4f& Rotation, const FLinearColor& Color)
{
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		for (const float Sign : { -1.f, 1.f })
		{
			FVector3f Normal = FVector3f::ZeroVector;
			Normal[Axis] = Sign;
			const int32 U = (Axis + 1) % 3;
			const int32 V = (Axis + 2) % 3;
			int32 Corners[4];
			int32 Corner = 0;
			for (const float SU : { -1.f, 1.f })
			{
				for (const float SV : { -1.f, 1.f })
				{
					FVector3f Local = FVector3f::ZeroVector;
					Local[Axis] = Sign * HalfSize[Axis];
					// Round the face's edge in order: (-,-) (-,+) (+,+) (+,-).
					Local[U] = SU * HalfSize[U];
					Local[V] = (SU < 0.f ? SV : -SV) * HalfSize[V];
					Corners[Corner++] = AddVertex(Center + Rotation.RotateVector(Local), Rotation.RotateVector(Normal), Color);
				}
			}
			AddQuad(Section, Corners[0], Corners[1], Corners[2], Corners[3], Rotation.RotateVector(Normal));
		}
	}
}

void FIronveilMeshBuilder::AddTube(int32 Section, const FVector3f& Base, const FVector3f& Axis, float Length, float BaseRadius, float TopRadius, int32 Sides,
	const FLinearColor& Color, bool bCaps, const FLinearColor* TopColor)
{
	const FVector3f Up = Axis.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
	FVector3f Side = FMath::Abs(Up.Z) < 0.9f ? FVector3f::CrossProduct(Up, FVector3f::UpVector) : FVector3f::CrossProduct(Up, FVector3f::ForwardVector);
	Side.Normalize();
	const FVector3f Other = FVector3f::CrossProduct(Up, Side);
	const FVector3f Top = Base + Up * Length;
	const float Slope = (BaseRadius - TopRadius) / FMath::Max(Length, 1.f);
	const FLinearColor& UpperColor = TopColor ? *TopColor : Color;

	TArray<int32> Bottom;
	TArray<int32> Upper;
	for (int32 Index = 0; Index <= Sides; ++Index)
	{
		const float Angle = 2.f * PI * Index / Sides;
		const FVector3f Out = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
		const FVector3f Normal = (Out + Up * Slope).GetSafeNormal();
		Bottom.Add(AddVertex(Base + Out * BaseRadius, Normal, Color));
		Upper.Add(AddVertex(Top + Out * TopRadius, Normal, UpperColor));
	}
	for (int32 Index = 0; Index < Sides; ++Index)
	{
		const float Angle = 2.f * PI * (Index + 0.5f) / Sides;
		const FVector3f Out = Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle);
		AddQuad(Section, Bottom[Index], Bottom[Index + 1], Upper[Index + 1], Upper[Index], Out);
	}
	if (!bCaps)
	{
		return;
	}
	for (const bool bTop : { false, true })
	{
		const FVector3f Center = bTop ? Top : Base;
		const float Radius = bTop ? TopRadius : BaseRadius;
		if (Radius <= 0.f)
		{
			continue;
		}
		const FVector3f Normal = bTop ? Up : -Up;
		const FLinearColor& CapColor = bTop ? UpperColor : Color;
		const int32 Middle = AddVertex(Center, Normal, CapColor);
		TArray<int32> Rim;
		for (int32 Index = 0; Index <= Sides; ++Index)
		{
			const float Angle = 2.f * PI * Index / Sides;
			Rim.Add(AddVertex(Center + (Side * FMath::Cos(Angle) + Other * FMath::Sin(Angle)) * Radius, Normal, CapColor));
		}
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			AddTriangle(Section, Middle, Rim[Index], Rim[Index + 1], Normal);
		}
	}
}

void FIronveilMeshBuilder::AddBlob(int32 Section, const FVector3f& Center, const FVector3f& Radii, int32 Detail, float Roughness, int32 Seed,
	TFunctionRef<FLinearColor(const FVector3f&)> ColorAt)
{
	// An octahedron, each triangle split in four Detail times; the corners are pushed onto the noisy surface.
	TArray<FVector3f> Directions = {
		FVector3f(1, 0, 0), FVector3f(-1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, -1, 0), FVector3f(0, 0, 1), FVector3f(0, 0, -1)
	};
	TArray<FIntVector> Faces = {
		FIntVector(4, 0, 2), FIntVector(4, 2, 1), FIntVector(4, 1, 3), FIntVector(4, 3, 0),
		FIntVector(5, 2, 0), FIntVector(5, 1, 2), FIntVector(5, 3, 1), FIntVector(5, 0, 3)
	};
	for (int32 Level = 0; Level < Detail; ++Level)
	{
		TMap<uint64, int32> Midpoints;
		auto Midpoint = [&](int32 A, int32 B)
		{
			const uint64 Key = (static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint64>(FMath::Max(A, B));
			if (const int32* Found = Midpoints.Find(Key))
			{
				return *Found;
			}
			const int32 Index = Directions.Add(((Directions[A] + Directions[B]) * 0.5f).GetSafeNormal());
			Midpoints.Add(Key, Index);
			return Index;
		};
		TArray<FIntVector> Split;
		for (const FIntVector& Face : Faces)
		{
			const int32 AB = Midpoint(Face.X, Face.Y);
			const int32 BC = Midpoint(Face.Y, Face.Z);
			const int32 CA = Midpoint(Face.Z, Face.X);
			Split.Add(FIntVector(Face.X, AB, CA));
			Split.Add(FIntVector(AB, Face.Y, BC));
			Split.Add(FIntVector(CA, BC, Face.Z));
			Split.Add(FIntVector(AB, BC, CA));
		}
		Faces = MoveTemp(Split);
	}

	auto Surface = [&](const FVector3f& Direction)
	{
		const float Bump = 1.f + Roughness * Noise3(Direction * 2.2f + FVector3f(Seed * 1.7f), Seed);
		return Center + Direction * Radii * Bump;
	};
	const int32 First = Vertices.Num();
	for (const FVector3f& Direction : Directions)
	{
		AddVertex(Surface(Direction), Direction, ColorAt(Direction));
	}
	// Normals from the bumpy surface, averaged over the faces round each corner.
	TArray<FVector3f> Normals;
	Normals.Init(FVector3f::ZeroVector, Directions.Num());
	for (const FIntVector& Face : Faces)
	{
		const FVector3f& A = Vertices[First + Face.X].Position;
		const FVector3f& B = Vertices[First + Face.Y].Position;
		const FVector3f& C = Vertices[First + Face.Z].Position;
		FVector3f Normal = FVector3f::CrossProduct(B - A, C - A);
		if (FVector3f::DotProduct(Normal, A - Center) < 0.f)
		{
			Normal = -Normal;
		}
		Normals[Face.X] += Normal;
		Normals[Face.Y] += Normal;
		Normals[Face.Z] += Normal;
	}
	for (int32 Index = 0; Index < Directions.Num(); ++Index)
	{
		Vertices[First + Index].Normal = Normals[Index].GetSafeNormal(UE_SMALL_NUMBER, Directions[Index]);
	}
	for (const FIntVector& Face : Faces)
	{
		const FVector3f Outward = Vertices[First + Face.X].Position + Vertices[First + Face.Y].Position + Vertices[First + Face.Z].Position - Center * 3.f;
		AddTriangle(Section, First + Face.X, First + Face.Y, First + Face.Z, Outward);
	}
}

void FIronveilMeshBuilder::Append(const FIronveilMeshBuilder& Other, const FTransform3f& Transform)
{
	const int32 Offset = Vertices.Num();
	for (const FVertex& Vertex : Other.Vertices)
	{
		FVertex& Copy = Vertices.Add_GetRef(Vertex);
		Copy.Position = Transform.TransformPosition(Vertex.Position);
		Copy.Normal = Transform.TransformVectorNoScale(Vertex.Normal);
		Copy.Tangent = Transform.TransformVectorNoScale(Vertex.Tangent);
	}
	for (int32 Section = 0; Section < Other.SectionIndices.Num(); ++Section)
	{
		if (!SectionIndices.IsValidIndex(Section))
		{
			SectionIndices.SetNum(Section + 1);
		}
		for (const int32 Index : Other.SectionIndices[Section])
		{
			SectionIndices[Section].Add(Index + Offset);
		}
	}
}

int32 FIronveilMeshBuilder::NumTriangles() const
{
	int32 Count = 0;
	for (const TArray<int32>& Indices : SectionIndices)
	{
		Count += Indices.Num() / 3;
	}
	return Count;
}

FBox3f FIronveilMeshBuilder::GetBounds() const
{
	FBox3f Bounds(ForceInit);
	for (const FVertex& Vertex : Vertices)
	{
		Bounds += Vertex.Position;
	}
	return Bounds;
}

void FIronveilMeshBuilder::ToMeshDescription(FMeshDescription& Description) const
{
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
	UVs.SetNumChannels(1);

	Description.ReserveNewVertices(Vertices.Num());
	Description.ReserveNewVertexInstances(Vertices.Num());
	TArray<FVertexInstanceID> Instances;
	Instances.Reserve(Vertices.Num());
	for (const FVertex& Vertex : Vertices)
	{
		const FVertexID VertexID = Description.CreateVertex();
		Positions[VertexID] = Vertex.Position;
		const FVertexInstanceID Instance = Description.CreateVertexInstance(VertexID);
		Normals[Instance] = Vertex.Normal;
		if (!Vertex.Tangent.IsNearlyZero())
		{
			// The given direction made square to the normal; the bitangent follows the texture's V (DirectX-style maps).
			Tangents[Instance] = (Vertex.Tangent - Vertex.Normal * FVector3f::DotProduct(Vertex.Tangent, Vertex.Normal)).GetSafeNormal();
			BinormalSigns[Instance] = -1.f;
		}
		else
		{
			// Any tangent square to the normal, for meshes whose materials use no normal maps.
			const FVector3f Helper = FMath::Abs(Vertex.Normal.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector;
			Tangents[Instance] = FVector3f::CrossProduct(Helper, Vertex.Normal).GetSafeNormal();
			BinormalSigns[Instance] = 1.f;
		}
		Colors[Instance] = FVector4f(Vertex.Color.R, Vertex.Color.G, Vertex.Color.B, Vertex.Color.A);
		UVs.Set(Instance, 0, Vertex.UV);
		Instances.Add(Instance);
	}
	for (int32 Section = 0; Section < SectionIndices.Num(); ++Section)
	{
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		SlotNames[Group] = *FString::Printf(TEXT("Section%d"), Section);
		const TArray<int32>& Indices = SectionIndices[Section];
		for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
		{
			const FVertexInstanceID Corners[3] = { Instances[Indices[Index]], Instances[Indices[Index + 1]], Instances[Indices[Index + 2]] };
			Description.CreateTriangle(Group, Corners);
		}
	}
}

UStaticMesh* IronveilMeshAssets::SaveStaticMesh(const FString& PackageName, const TArray<const FIronveilMeshBuilder*>& LODs, const TArray<float>& ScreenSizes,
	const TArray<UMaterialInterface*>& SectionMaterials, EIronveilMeshCollision Collision, const FIronveilMeshCollisionShapes& Shapes, int32 CollisionSections,
	bool bFullPrecisionUVs)
{
	UPackage* Package = LODs.Num() > 0 ? IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension()) : nullptr;
	if (!Package)
	{
		return nullptr;
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Package, *FPackageName::GetShortName(PackageName), RF_Public | RF_Standalone);
	for (int32 Section = 0; Section < SectionMaterials.Num(); ++Section)
	{
		const FName Slot = *FString::Printf(TEXT("Section%d"), Section);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(SectionMaterials[Section], Slot, Slot));
	}
	Mesh->SetAutoComputeLODScreenSize(false);
	for (int32 LOD = 0; LOD < LODs.Num(); ++LOD)
	{
		FStaticMeshSourceModel& Source = Mesh->AddSourceModel();
		Source.BuildSettings.bRecomputeNormals = false;
		Source.BuildSettings.bRecomputeTangents = false;
		Source.BuildSettings.bGenerateLightmapUVs = false;
		Source.BuildSettings.bRemoveDegenerates = true;
		Source.BuildSettings.bUseFullPrecisionUVs = bFullPrecisionUVs;
		Source.ScreenSize.Default = ScreenSizes.IsValidIndex(LOD) ? ScreenSizes[LOD] : 0.f;
		FMeshDescription* Description = Mesh->CreateMeshDescription(LOD);
		LODs[LOD]->ToMeshDescription(*Description);
		Mesh->CommitMeshDescription(LOD);
	}
	// Each section keeps its own material on every LOD.
	for (int32 LOD = 0; LOD < LODs.Num(); ++LOD)
	{
		for (int32 Section = 0; Section < SectionMaterials.Num(); ++Section)
		{
			FMeshSectionInfo Info = Mesh->GetSectionInfoMap().Get(LOD, Section);
			Info.MaterialIndex = Section;
			Info.bCastShadow = true;
			Info.bEnableCollision = Collision == EIronveilMeshCollision::Exact && (CollisionSections < 0 || Section < CollisionSections);
			Mesh->GetSectionInfoMap().Set(LOD, Section, Info);
		}
	}

	Mesh->CreateBodySetup();
	UBodySetup* Body = Mesh->GetBodySetup();
	Body->AggGeom.EmptyElements();
	switch (Collision)
	{
	case EIronveilMeshCollision::Exact:
		Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
		break;
	case EIronveilMeshCollision::Simple:
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		for (const FBox3f& Box : Shapes.Boxes)
		{
			FKBoxElem Element(Box.GetExtent().X * 2.f, Box.GetExtent().Y * 2.f, Box.GetExtent().Z * 2.f);
			Element.Center = FVector(Box.GetCenter());
			Body->AggGeom.BoxElems.Add(Element);
		}
		for (const FIronveilMeshCollisionShapes::FCapsule& Capsule : Shapes.Capsules)
		{
			FKSphylElem Element(Capsule.Radius, Capsule.Length);
			Element.Center = FVector(Capsule.Center);
			Body->AggGeom.SphylElems.Add(Element);
		}
		break;
	case EIronveilMeshCollision::None:
		// No shapes, and traces use the (empty) simple ones: nothing to hit.
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		break;
	}
	Mesh->Build(/*bInSilent*/ true);
	Mesh->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Mesh) ? Mesh : nullptr;
}
