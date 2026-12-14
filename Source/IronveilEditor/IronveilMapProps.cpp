#include "IronveilMapProps.h"

#include "Engine/StaticMesh.h"
#include "IronveilMapArt.h"
#include "IronveilMeshBuilder.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names in their anonymous namespaces.
namespace IronveilMapPropsDetail
{
	/** A vertex's shade from where it is on the prop and which way it faces: a multiplier (0..1) on the surface's look. */
	using FShade = TFunctionRef<FLinearColor(const FVector3f& /*Position*/, const FVector3f& /*Normal*/)>;

	FLinearColor Grey(float Value)
	{
		return FLinearColor(Value, Value, Value);
	}

	float Hash3(int32 X, int32 Y, int32 Z, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Z) * 3266489917u + static_cast<uint32>(Seed) * 2246822519u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Smooth value noise 0..1 at P, in cells. */
	float Noise3(const FVector3f& P, int32 Seed)
	{
		const int32 X = FMath::FloorToInt(P.X);
		const int32 Y = FMath::FloorToInt(P.Y);
		const int32 Z = FMath::FloorToInt(P.Z);
		const float FX = FMath::SmoothStep(0.f, 1.f, P.X - X);
		const float FY = FMath::SmoothStep(0.f, 1.f, P.Y - Y);
		const float FZ = FMath::SmoothStep(0.f, 1.f, P.Z - Z);
		auto Plane = [&](int32 CZ)
		{
			return FMath::Lerp(FMath::Lerp(Hash3(X, Y, CZ, Seed), Hash3(X + 1, Y, CZ, Seed), FX), FMath::Lerp(Hash3(X, Y + 1, CZ, Seed), Hash3(X + 1, Y + 1, CZ, Seed), FX), FY);
		};
		return FMath::Lerp(Plane(Z), Plane(Z + 1), FZ);
	}

	/** Fractal noise 0..1: Octaves of Noise3, each twice as fine and half as strong as the one before. */
	float Fbm3(const FVector3f& P, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Weight = 0.5f;
		float Total = 0.f;
		float Scale = 1.f;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += Noise3(P * Scale, Seed + Octave * 17) * Weight;
			Total += Weight;
			Weight *= 0.5f;
			Scale *= 2.f;
		}
		return Sum / Total;
	}

	/**
	 * A shape turned round the Z axis through Base: Profile gives (radius, height) from the foot up, a radius of 0 closing
	 * it there. Radius(Direction, Height, ProfileRadius) gives the radius actually built, so a shape can be roughened (straw,
	 * stone) without a seam: Direction is the unit direction out from the axis. Normals come from the built surface
	 * itself, so a swelling, a lip or a lump catches the light as it should.
	 */
	void AddLathe(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Base, TConstArrayView<FVector2f> Profile, int32 Sides, FShade Shade,
		TFunctionRef<float(const FVector3f& /*Direction*/, float /*Height*/, float /*Radius*/)> Radius)
	{
		const int32 Rings = Profile.Num();
		TArray<FVector3f> Points;
		Points.SetNumUninitialized(Rings * Sides);
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const float Angle = 2.f * PI * Side / Sides;
				const FVector3f Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
				const float Built = Profile[Ring].X > 0.f ? Radius(Direction, Profile[Ring].Y, Profile[Ring].X) : 0.f;
				Points[Ring * Sides + Side] = Base + Direction * Built + FVector3f(0.f, 0.f, Profile[Ring].Y);
			}
		}
		auto At = [&](int32 Ring, int32 Side) { return Points[FMath::Clamp(Ring, 0, Rings - 1) * Sides + (Side + Sides) % Sides]; };
		TArray<int32> Indices;
		TArray<FVector3f> Normals;
		Indices.SetNumUninitialized(Rings * Sides);
		Normals.SetNumUninitialized(Rings * Sides);
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const FVector3f Around = At(Ring, Side + 1) - At(Ring, Side - 1);
				const FVector3f Along = At(Ring + 1, Side) - At(Ring - 1, Side);
				FVector3f Normal = FVector3f::CrossProduct(Around, Along);
				// On the axis (a closed foot or top) the ring has no size: straight down at the foot, up at the top.
				Normal = Normal.SizeSquared() > 1.e-6f ? Normal.GetSafeNormal() : FVector3f(0.f, 0.f, Ring < Rings / 2 ? -1.f : 1.f);
				const FVector3f& Point = Points[Ring * Sides + Side];
				Normals[Ring * Sides + Side] = Normal;
				Indices[Ring * Sides + Side] = Mesh.AddVertex(Point, Normal, Shade(Point, Normal));
			}
		}
		for (int32 Ring = 0; Ring + 1 < Rings; ++Ring)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 Next = (Side + 1) % Sides;
				const int32 A = Ring * Sides + Side;
				const int32 B = Ring * Sides + Next;
				const int32 C = (Ring + 1) * Sides + Next;
				const int32 D = (Ring + 1) * Sides + Side;
				const FVector3f Facing = Normals[A] + Normals[B] + Normals[C] + Normals[D];
				Mesh.AddQuad(Section, Indices[A], Indices[B], Indices[C], Indices[D], Facing);
			}
		}
	}

	/** An outline through Points, each span between two of them split in Steps along a smooth curve through them all. */
	TArray<FVector2f> SmoothOutline(TConstArrayView<FVector2f> Points, int32 Steps)
	{
		TArray<FVector2f> Out;
		const int32 Count = Points.Num();
		for (int32 Index = 0; Index + 1 < Count; ++Index)
		{
			const FVector2f& P0 = Points[FMath::Max(Index - 1, 0)];
			const FVector2f& P1 = Points[Index];
			const FVector2f& P2 = Points[Index + 1];
			const FVector2f& P3 = Points[FMath::Min(Index + 2, Count - 1)];
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const float T = static_cast<float>(Step) / Steps;
				const float T2 = T * T;
				const float T3 = T2 * T;
				Out.Add(0.5f * ((2.f * P1) + (P2 - P0) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T2 + (3.f * P1 - P0 - 3.f * P2 + P3) * T3));
			}
		}
		Out.Add(Points[Count - 1]);
		// A closed end stays on the axis.
		Out[0].X = Points[0].X > 0.f ? FMath::Max(Out[0].X, 0.f) : 0.f;
		Out.Last().X = Points[Count - 1].X > 0.f ? FMath::Max(Out.Last().X, 0.f) : 0.f;
		return Out;
	}

	FString MeshPath(const TCHAR* Name)
	{
		return IronveilMapArt::ArtRoot / Name;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The straw stack.

	/** The straw's hanging strands (-0.5..0.5): ridges and grooves running down the stack's sides, for its shape and its shade. */
	float StrawStrands(const FVector3f& Direction, float Height)
	{
		return Noise3(FVector3f(Direction.X * 6.f, Direction.Y * 6.f, Height / 60.f), 12) - 0.5f;
	}

	/**
	 * Straw built up round a bamboo pole, as it is stacked in the fields after the harvest (the user's reference, 2026-12-14):
	 * a skirt of loose straw at the foot, the belly swelling out a metre up, drawn in over the shoulders to a rounded cap
	 * with a tied knot round the pole, the pole standing out of it. Its sides lumpy where armfuls were laid and ridged
	 * where the straw hangs down, the grooves dark. Dark at the foot and under the belly, greyer on the weathered cap.
	 * Section 0 is the straw, 1 the pole; Sides round and Steps rings between each pair of the outline's points.
	 */
	void BuildStrawStack(FIronveilMeshBuilder& Mesh, int32 Sides, int32 Steps)
	{
		const FVector2f Points[] = { { 0.f, -10.f }, { 138.f, -10.f }, { 146.f, 12.f }, { 150.f, 42.f }, { 153.f, 92.f }, { 150.f, 142.f }, { 141.f, 182.f }, { 123.f, 220.f },
			{ 99.f, 250.f }, { 73.f, 274.f }, { 47.f, 294.f }, { 25.f, 310.f }, { 10.f, 320.f }, { 0.f, 324.f } };
		const TArray<FVector2f> Outline = SmoothOutline(Points, Steps);
		auto Radius = [](const FVector3f& Direction, float Height, float Built)
		{
			const float Lumps = Fbm3(FVector3f(Direction.X * 2.4f, Direction.Y * 2.4f, Height / 80.f), 2, 11) - 0.5f;
			const float Foot = 1.f - FMath::SmoothStep(0.f, 34.f, Height);
			const float Ragged = (Noise3(FVector3f(Direction.X * 9.f, Direction.Y * 9.f, 0.5f), 13) - 0.5f) * Foot;
			// The strands stand out least on the cap, where the straw is laid flatter.
			const float Hanging = 1.f - 0.6f * FMath::SmoothStep(240.f, 310.f, Height);
			return Built * (1.f + 0.13f * Lumps) + 10.f * Hanging * StrawStrands(Direction, Height) + 24.f * Ragged;
		};
		auto Shade = [](const FVector3f& Position, const FVector3f& Normal)
		{
			const FVector3f Direction = FVector3f(Position.X, Position.Y, 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
			const float Foot = FMath::Lerp(0.42f, 1.f, FMath::SmoothStep(-5.f, 45.f, Position.Z));
			const float Under = FMath::Lerp(0.68f, 1.f, FMath::SmoothStep(-0.45f, 0.15f, Normal.Z));
			const float Grooves = FMath::Lerp(0.6f, 1.f, FMath::SmoothStep(-0.35f, 0.2f, StrawStrands(Direction, Position.Z)));
			const float Weathered = FMath::SmoothStep(200.f, 300.f, Position.Z);
			const float Value = Foot * Under * Grooves;
			return FLinearColor(Value * (1.f - 0.08f * Weathered), Value * (1.f - 0.1f * Weathered), Value * (1.f - 0.12f * Weathered));
		};
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Outline, Sides, Shade, Radius);
		// The knot of straw twisted round the pole where it leaves the cap.
		const FVector2f Knot[] = { { 0.f, 312.f }, { 17.f, 314.f }, { 20.f, 326.f }, { 15.f, 340.f }, { 8.f, 348.f }, { 0.f, 350.f } };
		auto Twist = [](const FVector3f& Direction, float Height, float Built)
		{
			const float Angle = FMath::Atan2(Direction.Y, Direction.X);
			return Built * (1.f + 0.14f * FMath::Sin(Angle * 5.f + Height * 0.25f));
		};
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Knot, FMath::Max(Sides / 4, 8), Shade, Twist);
		// The pole: a bamboo stake through the middle, a metre of it standing out of the top.
		Mesh.AddTube(1, FVector3f(0.f, 0.f, 300.f), FVector3f::UpVector, 128.f, 5.5f, 3.6f, Sides >= 24 ? 8 : 5, Grey(0.9f), true);
	}

	bool BuildStrawStacks(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(2);
		BuildStrawStack(Near, 80, 3);
		FIronveilMeshBuilder Middle(2);
		BuildStrawStack(Middle, 28, 1);
		FIronveilMeshBuilder Far(2);
		BuildStrawStack(Far, 12, 1);
		// Solid all round as high as a player stands: cover in the open plot.
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, 160.f), 140.f, 50.f });
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_StrawStack")), { &Near, &Middle, &Far }, { 1.f, 0.3f, 0.08f },
			{ Out.Surface(EMapSurface::Straw), Out.Surface(EMapSurface::WoodDark) }, EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::StrawStack)] = Mesh;
		return Mesh != nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The fields' bunds.

	/**
	 * An earth bund between two plots of a field (EMapMesh::FieldBund): a low ridge about 1.2 m across its foot and 18 cm
	 * high, its flanks running out into the ground and its top rounded and trodden, FieldBundLength along X centred on the
	 * origin. It wavers a little in height, width and line between its ends (which match, so a run of them joins up), and
	 * a skirt under the ground hides its foot where the ground falls away. Darker down its flanks into the furrow at its
	 * foot. Stations along it; bDetailed rounds its top.
	 */
	void BuildFieldBund(FIronveilMeshBuilder& Mesh, int32 Stations, bool bDetailed)
	{
		const TArray<FVector2f> Section = bDetailed
			? TArray<FVector2f>{ { -64.f, -30.f }, { -64.f, -5.f }, { -52.f, 0.5f }, { -38.f, 6.f }, { -24.f, 12.f }, { -11.f, 16.5f }, { 0.f, 17.5f }, { 11.f, 16.5f }, { 24.f, 12.f },
				{ 38.f, 6.f }, { 52.f, 0.5f }, { 64.f, -5.f }, { 64.f, -30.f } }
			: TArray<FVector2f>{ { -64.f, -30.f }, { -64.f, -5.f }, { -38.f, 6.f }, { 0.f, 17.5f }, { 38.f, 6.f }, { 64.f, -5.f }, { 64.f, -30.f } };
		const int32 Across = Section.Num();
		TArray<FVector3f> Points;
		Points.SetNumUninitialized((Stations + 1) * Across);
		for (int32 Station = 0; Station <= Stations; ++Station)
		{
			const float T = static_cast<float>(Station) / Stations;
			const float X = (T - 0.5f) * IronveilMapProps::FieldBundLength;
			const float Free = FMath::Sin(PI * T);
			const float High = 1.f + Free * 0.3f * (Noise3(FVector3f(X / 110.f, 0.3f, 0.7f), 31) - 0.5f);
			const float Wide = 1.f + Free * 0.2f * (Noise3(FVector3f(X / 160.f, 1.3f, 0.2f), 32) - 0.5f);
			const float Line = Free * 7.f * (Noise3(FVector3f(X / 220.f, 2.1f, 0.9f), 33) - 0.5f);
			for (int32 Index = 0; Index < Across; ++Index)
			{
				const FVector2f& Point = Section[Index];
				Points[Station * Across + Index] = FVector3f(X, Line + Point.X * Wide, Point.Y > 0.f ? Point.Y * High : Point.Y);
			}
		}
		auto At = [&](int32 Station, int32 Index) { return Points[FMath::Clamp(Station, 0, Stations) * Across + FMath::Clamp(Index, 0, Across - 1)]; };
		TArray<int32> Indices;
		Indices.SetNumUninitialized(Points.Num());
		for (int32 Station = 0; Station <= Stations; ++Station)
		{
			for (int32 Index = 0; Index < Across; ++Index)
			{
				const FVector3f& Point = At(Station, Index);
				const FVector3f Normal = FVector3f::CrossProduct(At(Station + 1, Index) - At(Station - 1, Index), At(Station, Index + 1) - At(Station, Index - 1)).GetSafeNormal();
				const float Patches = 0.88f + 0.12f * Noise3(FVector3f(Point.X / 40.f, Point.Y / 40.f, 0.5f), 34);
				const float Value = FMath::Lerp(0.72f, 1.f, FMath::SmoothStep(-4.f, 14.f, Point.Z)) * Patches;
				Indices[Station * Across + Index] = Mesh.AddVertex(Point, Normal, Grey(Value));
			}
		}
		for (int32 Station = 0; Station < Stations; ++Station)
		{
			for (int32 Index = 0; Index + 1 < Across; ++Index)
			{
				const FVector3f Facing = FVector3f::CrossProduct(FVector3f::ForwardVector, At(Station, Index + 1) - At(Station, Index));
				Mesh.AddQuad(0, Indices[Station * Across + Index], Indices[(Station + 1) * Across + Index], Indices[(Station + 1) * Across + Index + 1],
					Indices[Station * Across + Index + 1], Facing);
			}
		}
		// Its ends, closed (the last piece of a run shows its end).
		for (const int32 Station : { 0, Stations })
		{
			const FVector3f Out(Station == 0 ? -1.f : 1.f, 0.f, 0.f);
			const int32 Middle = Mesh.AddVertex(FVector3f(At(Station, 0).X, 0.f, 0.f), Out, Grey(0.7f));
			for (int32 Index = 0; Index + 1 < Across; ++Index)
			{
				Mesh.AddTriangle(0, Middle, Mesh.AddVertex(At(Station, Index), Out, Grey(0.7f)), Mesh.AddVertex(At(Station, Index + 1), Out, Grey(0.7f)), Out);
			}
		}
	}

	bool BuildFieldBunds(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near;
		BuildFieldBund(Near, 20, true);
		FIronveilMeshBuilder Far;
		BuildFieldBund(Far, 4, false);
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_FieldBund")), { &Near, &Far }, { 1.f, 0.06f }, { Out.Surface(EMapSurface::Earth) },
			EIronveilMeshCollision::None);
		Out.Meshes[static_cast<int32>(EMapMesh::FieldBund)] = Mesh;
		return Mesh != nullptr;
	}
}

bool IronveilMapProps::Build(IronveilMapArt::FLibrary& Out)
{
	using namespace IronveilMapPropsDetail;
	bool bOk = true;
	bOk &= BuildStrawStacks(Out);
	bOk &= BuildFieldBunds(Out);
	return bOk;
}
