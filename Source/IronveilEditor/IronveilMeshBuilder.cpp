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

void FIronveilMeshBuilder::SetTangent(int32 Vertex, const FVector3f& Tangent, float BinormalSign)
{
	Vertices[Vertex].Tangent = Tangent;
	Vertices[Vertex].BinormalSign = BinormalSign;
}

void FIronveilMeshBuilder::SetData(int32 Vertex, const FVector2f& Data)
{
	Vertices[Vertex].Data = Data;
	bHasData = true;
}

void FIronveilMeshBuilder::SetChannel(int32 Channel, int32 Vertex, const FVector2f& Data)
{
	const int32 Index = Channel - 2;
	check(Index >= 0 && Vertices.IsValidIndex(Vertex));
	if (Index >= MoreChannels.Num())
	{
		MoreChannels.SetNum(Index + 1);
	}
	MoreChannels[Index].SetNumZeroed(Vertices.Num(), EAllowShrinking::No);
	MoreChannels[Index][Vertex] = Data;
}

FVector2f FIronveilMeshBuilder::PackDirection(const FVector3f& Direction)
{
	const FVector3f On = Direction / FMath::Max(FMath::Abs(Direction.X) + FMath::Abs(Direction.Y) + FMath::Abs(Direction.Z), UE_SMALL_NUMBER);
	return On.Z >= 0.f ? FVector2f(On.X, On.Y)
		: FVector2f((1.f - FMath::Abs(On.Y)) * (On.X >= 0.f ? 1.f : -1.f), (1.f - FMath::Abs(On.X)) * (On.Y >= 0.f ? 1.f : -1.f));
}

const TCHAR* const FIronveilMeshBuilder::UnpackDirection = TEXT(R"(
	float3 Way = float3(Packed, 1.0 - abs(Packed.x) - abs(Packed.y));
	if (Way.z < 0.0)
	{
		Way.xy = (1.0 - abs(Packed.yx)) * float2(Packed.x >= 0.0 ? 1.0 : -1.0, Packed.y >= 0.0 ? 1.0 : -1.0);
	}
	return normalize(Way);
)");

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

void FIronveilMeshBuilder::AddBevelledBox(int32 Section, const FVector3f& Center, const FVector3f& HalfSize, const FQuat4f& Rotation, float Bevel, uint32 Edges,
	int32 Segments, const FLinearColor& Color, TFunctionRef<FVector2f(const FVector3f& Position, const FVector3f& Normal)> DataAt)
{
	const float B = FMath::Clamp(Bevel, 0.f, 0.45f * HalfSize.GetMin());
	// How far the edge between the face on axis AxisA (side SignA) and the one on AxisB (side SignB) is cut back.
	auto Cut = [B, Edges](int32 AxisA, float SignA, int32 AxisB, float SignB)
	{
		const bool bAFirst = AxisA < AxisB;
		const int32 Bit = BevelledEdge(3 - AxisA - AxisB, bAFirst ? SignA : SignB, bAFirst ? SignB : SignA);
		return (Edges >> Bit) & 1u ? B : 0.f;
	};
	auto Axis = [](int32 Index, float Sign)
	{
		FVector3f Direction = FVector3f::ZeroVector;
		Direction[Index] = Sign;
		return Direction;
	};
	// A corner of a polygon in box space, with the normal of the face its vertex takes.
	struct FCorner
	{
		FVector3f Local;
		FVector3f Normal;
	};
	// Where the strips along X break: evenly over the middle of the box, between its ends' bevels.
	TArray<float> Breaks;
	const int32 Count = FMath::Max(Segments, 1);
	for (int32 Step = 1; Step < Count; ++Step)
	{
		Breaks.Add(FMath::Lerp(-(HalfSize.X - B), HalfSize.X - B, static_cast<float>(Step) / Count));
	}
	// The part of a convex polygon on one side of the plane X = Limit (Keep: 1 the far side, -1 the near).
	auto ClipX = [](const TArray<FCorner>& Polygon, float Limit, float Keep)
	{
		TArray<FCorner> Kept;
		for (int32 Index = 0; Index < Polygon.Num(); ++Index)
		{
			const FCorner& P = Polygon[Index];
			const FCorner& Q = Polygon[(Index + 1) % Polygon.Num()];
			const float DP = (P.Local.X - Limit) * Keep;
			const float DQ = (Q.Local.X - Limit) * Keep;
			if (DP >= 0.f)
			{
				Kept.Add(P);
			}
			if ((DP >= 0.f) != (DQ >= 0.f))
			{
				const float T = DP / (DP - DQ);
				Kept.Add({ FMath::Lerp(P.Local, Q.Local, T), FMath::Lerp(P.Normal, Q.Normal, T).GetSafeNormal() });
			}
		}
		return Kept;
	};
	// A convex polygon (box space, its corners in order round it) as a fan of triangles facing LocalFacing, cut at the
	// breaks so no strip has a vertex its neighbour lacks.
	auto Polygon = [&](const TArray<FCorner>& Corners, const FVector3f& LocalFacing)
	{
		const FVector3f Facing = Rotation.RotateVector(LocalFacing);
		for (int32 Strip = 0; Strip <= Breaks.Num(); ++Strip)
		{
			TArray<FCorner> Piece = Corners;
			if (Strip > 0)
			{
				Piece = ClipX(Piece, Breaks[Strip - 1], 1.f);
			}
			if (Strip < Breaks.Num())
			{
				Piece = ClipX(Piece, Breaks[Strip], -1.f);
			}
			if (Piece.Num() < 3)
			{
				continue;
			}
			TArray<int32, TInlineAllocator<8>> Indices;
			for (const FCorner& Corner : Piece)
			{
				const FVector3f Position = Center + Rotation.RotateVector(Corner.Local);
				const FVector3f Normal = Rotation.RotateVector(Corner.Normal);
				const int32 Index = AddVertex(Position, Normal, Color);
				SetData(Index, DataAt(Position, Normal));
				Indices.Add(Index);
			}
			for (int32 Fan = 1; Fan + 1 < Indices.Num(); ++Fan)
			{
				const FVector3f& A = Vertices[Indices[0]].Position;
				if (FVector3f::CrossProduct(Vertices[Indices[Fan]].Position - A, Vertices[Indices[Fan + 1]].Position - A).SizeSquared() > 1.e-6f)
				{
					AddTriangle(Section, Indices[0], Indices[Fan], Indices[Fan + 1], Facing);
				}
			}
		}
	};

	// The faces: each a rectangle drawn in from its cut edges; where the edge across a corner is cut and neither of the
	// face's own edges there is, the face's corner is cut off along it.
	for (int32 N = 0; N < 3; ++N)
	{
		const int32 U = N == 0 ? 1 : 0;
		const int32 V = N == 2 ? 1 : 2;
		for (const float SN : { -1.f, 1.f })
		{
			TArray<FCorner> Corners;
			for (const float SU : { -1.f, 1.f })
			{
				for (const float SV : { -1.f, 1.f })
				{
					const float EU = Cut(N, SN, U, SU);
					const float EV = Cut(N, SN, V, SV);
					const float EO = Cut(U, SU, V, SV);
					FVector3f Local = FVector3f::ZeroVector;
					Local[N] = SN * HalfSize[N];
					if (EO > EU + EV)
					{
						Local[U] = SU * HalfSize[U];
						Local[V] = SV * (HalfSize[V] - EO);
						Corners.Add({ Local, Axis(N, SN) });
						Local[U] = SU * (HalfSize[U] - EO);
						Local[V] = SV * HalfSize[V];
						Corners.Add({ Local, Axis(N, SN) });
					}
					else
					{
						Local[U] = SU * (HalfSize[U] - EU);
						Local[V] = SV * (HalfSize[V] - EV);
						Corners.Add({ Local, Axis(N, SN) });
					}
				}
			}
			// In order round the face (it is convex, about its middle).
			Corners.Sort([U, V](const FCorner& A, const FCorner& C) { return FMath::Atan2(A.Local[V], A.Local[U]) < FMath::Atan2(C.Local[V], C.Local[U]); });
			Polygon(Corners, Axis(N, SN));
		}
	}
	if (B <= 0.f)
	{
		return;
	}
	// The bevels: a strip along each cut edge, from one face's drawn-in edge to the other's, its ends where those stop.
	for (int32 Along = 0; Along < 3; ++Along)
	{
		const int32 Low = Along == 0 ? 1 : 0;
		const int32 High = Along == 2 ? 1 : 2;
		for (const float SL : { -1.f, 1.f })
		{
			for (const float SH : { -1.f, 1.f })
			{
				if (Cut(Low, SL, High, SH) <= 0.f)
				{
					continue;
				}
				TArray<FCorner> Corners;
				for (const bool bLowSide : { true, false })
				{
					for (const float End : bLowSide ? TArray<float>{ -1.f, 1.f } : TArray<float>{ 1.f, -1.f })
					{
						FVector3f Local = FVector3f::ZeroVector;
						Local[Low] = SL * (bLowSide ? HalfSize[Low] : HalfSize[Low] - B);
						Local[High] = SH * (bLowSide ? HalfSize[High] - B : HalfSize[High]);
						Local[Along] = End * (HalfSize[Along] - Cut(bLowSide ? Low : High, bLowSide ? SL : SH, Along, End));
						Corners.Add({ Local, bLowSide ? Axis(Low, SL) : Axis(High, SH) });
					}
				}
				Polygon(Corners, Axis(Low, SL) + Axis(High, SH));
			}
		}
	}
	// The corners where three cut edges meet: a triangle. (Where two meet, their bevels close the corner between them.)
	for (const float SX : { -1.f, 1.f })
	{
		for (const float SY : { -1.f, 1.f })
		{
			for (const float SZ : { -1.f, 1.f })
			{
				if (Cut(0, SX, 1, SY) <= 0.f || Cut(0, SX, 2, SZ) <= 0.f || Cut(1, SY, 2, SZ) <= 0.f)
				{
					continue;
				}
				Polygon({ { FVector3f(SX * HalfSize.X, SY * (HalfSize.Y - B), SZ * (HalfSize.Z - B)), Axis(0, SX) },
					{ FVector3f(SX * (HalfSize.X - B), SY * HalfSize.Y, SZ * (HalfSize.Z - B)), Axis(1, SY) },
					{ FVector3f(SX * (HalfSize.X - B), SY * (HalfSize.Y - B), SZ * HalfSize.Z), Axis(2, SZ) } }, FVector3f(SX, SY, SZ));
			}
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
	bHasData |= Other.bHasData;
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
	UVs.SetNumChannels(MoreChannels.Num() > 0 ? 2 + MoreChannels.Num() : bHasData ? 2 : 1);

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
			BinormalSigns[Instance] = Vertex.BinormalSign;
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
		if (bHasData)
		{
			UVs.Set(Instance, 1, Vertex.Data);
		}
		for (int32 Channel = 0; Channel < MoreChannels.Num(); ++Channel)
		{
			const int32 Index = VertexID.GetValue();
			UVs.Set(Instance, 2 + Channel, MoreChannels[Channel].IsValidIndex(Index) ? MoreChannels[Channel][Index] : FVector2f::ZeroVector);
		}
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
	bool bFullPrecisionUVs, int32 ShadowLODs)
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
			Info.bCastShadow = ShadowLODs < 0 || LOD < ShadowLODs;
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
		for (const TArray<FVector3f>& Corners : Shapes.Hulls)
		{
			FKConvexElem& Element = Body->AggGeom.ConvexElems.AddDefaulted_GetRef();
			for (const FVector3f& Corner : Corners)
			{
				Element.VertexData.Add(FVector(Corner));
			}
			Element.UpdateElemBox();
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
