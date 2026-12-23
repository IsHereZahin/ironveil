#include "IronveilMapProps.h"

#include "Engine/StaticMesh.h"
#include "IronveilEditorAssets.h"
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

	/**
	 * A box with its edges and corners rounded to Round (Steps facets round each quarter of a curve), Half its half size,
	 * centred on Center and turned by Rotation. Puff swells the middle of each face out by that much, as a cushion or a
	 * filled sack swells, FaceSteps rows across each face to carry the swelling (1 for a flat face); where the swelling
	 * meets the rounded edge it leaves a seam, as a cushion's piping does.
	 */
	void AddSoftBox(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Center, const FVector3f& Half, float Round, const FQuat4f& Rotation, FShade Shade,
		float Puff = 0.f, int32 Steps = 2, int32 FaceSteps = 1)
	{
		const float R = FMath::Min(Round, Half.GetMin() * 0.98f);
		const FVector3f Inner = Half - FVector3f(R);
		// The grid along each axis: the round from the far edge in, the flat middle, the round out to the near edge, spaced
		// evenly in angle round the curves.
		auto Coordinates = [&](int32 Axis)
		{
			TArray<float> Out;
			for (int32 Step = Steps; Step >= 1; --Step)
			{
				Out.Add(-(Inner[Axis] + R * FMath::Tan(0.25f * PI * Step / Steps)));
			}
			for (int32 Step = 0; Step <= FaceSteps; ++Step)
			{
				Out.Add(-Inner[Axis] + 2.f * Inner[Axis] * Step / FaceSteps);
			}
			for (int32 Step = 1; Step <= Steps; ++Step)
			{
				Out.Add(Inner[Axis] + R * FMath::Tan(0.25f * PI * Step / Steps));
			}
			return Out;
		};
		const TArray<float> Grid[3] = { Coordinates(0), Coordinates(1), Coordinates(2) };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 U = (Axis + 1) % 3;
			const int32 V = (Axis + 2) % 3;
			for (const float Sign : { -1.f, 1.f })
			{
				FVector3f FaceNormal = FVector3f::ZeroVector;
				FaceNormal[Axis] = Sign;
				const int32 Columns = Grid[U].Num();
				const int32 Rows = Grid[V].Num();
				TArray<int32> Indices;
				Indices.SetNumUninitialized(Columns * Rows);
				for (int32 Row = 0; Row < Rows; ++Row)
				{
					for (int32 Column = 0; Column < Columns; ++Column)
					{
						FVector3f Q;
						Q[Axis] = Sign * Half[Axis];
						Q[U] = Grid[U][Column];
						Q[V] = Grid[V][Row];
						const FVector3f Core(FMath::Clamp(Q.X, -Inner.X, Inner.X), FMath::Clamp(Q.Y, -Inner.Y, Inner.Y), FMath::Clamp(Q.Z, -Inner.Z, Inner.Z));
						FVector3f Normal = (Q - Core).GetSafeNormal(UE_SMALL_NUMBER, FaceNormal);
						FVector3f Position = Core + Normal * R;
						if (Puff > 0.f && Inner[U] > 0.f && Inner[V] > 0.f && FMath::Abs(Q[U]) <= Inner[U] + 0.01f && FMath::Abs(Q[V]) <= Inner[V] + 0.01f)
						{
							const float SU = Q[U] / Inner[U];
							const float SV = Q[V] / Inner[V];
							Position += FaceNormal * Puff * (1.f - SU * SU) * (1.f - SV * SV);
							FVector3f Tilt = FVector3f::ZeroVector;
							Tilt[U] = Puff * 2.f * SU / Inner[U] * (1.f - SV * SV);
							Tilt[V] = Puff * 2.f * SV / Inner[V] * (1.f - SU * SU);
							Normal = (FaceNormal + Tilt).GetSafeNormal();
						}
						const FVector3f World = Center + Rotation.RotateVector(Position);
						const FVector3f WorldNormal = Rotation.RotateVector(Normal);
						Indices[Row * Columns + Column] = Mesh.AddVertex(World, WorldNormal, Shade(World, WorldNormal));
					}
				}
				const FVector3f Facing = Rotation.RotateVector(FaceNormal);
				for (int32 Row = 0; Row + 1 < Rows; ++Row)
				{
					for (int32 Column = 0; Column + 1 < Columns; ++Column)
					{
						Mesh.AddQuad(Section, Indices[Row * Columns + Column], Indices[Row * Columns + Column + 1], Indices[(Row + 1) * Columns + Column + 1],
							Indices[(Row + 1) * Columns + Column], Facing);
					}
				}
			}
		}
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

	// ---------------------------------------------------------------------------------------------------------------
	// The rocks.

	/**
	 * The directions of a sphere's points, evenly spread: an octahedron's corners, each triangle split in four Detail
	 * times (8 * 4^Detail triangles), and the triangles between them.
	 */
	void SphereGrid(int32 Detail, TArray<FVector3f>& Directions, TArray<FIntVector>& Faces)
	{
		Directions = { FVector3f(1, 0, 0), FVector3f(-1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, -1, 0), FVector3f(0, 0, 1), FVector3f(0, 0, -1) };
		Faces = { FIntVector(4, 0, 2), FIntVector(4, 2, 1), FIntVector(4, 1, 3), FIntVector(4, 3, 0), FIntVector(5, 2, 0), FIntVector(5, 1, 2), FIntVector(5, 3, 1),
			FIntVector(5, 0, 3) };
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
			Split.Reserve(Faces.Num() * 4);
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
	}

	/** The smaller of A and B, rounded over K where they come close: a worn edge where two faces meet. */
	float SmoothMin(float A, float B, float K)
	{
		const float Overlap = FMath::Max(K - FMath::Abs(A - B), 0.f) / K;
		return FMath::Min(A, B) - Overlap * Overlap * K * 0.25f;
	}

	/**
	 * A vertex colour as the material sees it. The mesh stores its vertex colours in 8 bits, sRGB-encoded, and the
	 * material reads the stored value as it is, so a shade written as 0.5 would darken only to about 0.73; this undoes
	 * that, so the shades below mean what they say.
	 */
	FLinearColor AsSeen(const FLinearColor& Shade)
	{
		return FLinearColor(FMath::Pow(Shade.R, 2.2f), FMath::Pow(Shade.G, 2.2f), FMath::Pow(Shade.B, 2.2f));
	}

	/** One of the map's rock shapes (see BuildRock). */
	struct FRockDesign
	{
		EMapMesh Kind;
		const TCHAR* Name;
		/** The ellipsoid it is broken from (cm): its middle and radii; below the middle it runs Deep times as far down. */
		FVector3f Center;
		FVector3f Radii;
		float Deep;
		/** The large lumps and hollows of its weathered skin, as a share of its radius. */
		float Swell;
		/** Its fracture faces: how many, how far their faces turn up (the Z of their normals) and how deep they cut (a share of the way in to the middle). */
		int32 Cuts;
		float CutUpMin;
		float CutUpMax;
		float CutDepthMin;
		float CutDepthMax;
		/** Small breaks off its corners and edges, at any angle. */
		int32 Chips;
		/** A flat top worn level, cut at this share of its height above the middle (0 for none), leaning by TopLean (the run of its normal across the rise). */
		float Top;
		float TopLean;
		/** Its bedding: the layers' normal, their thickness, the groove between two of them and how far a layer may stand in or out of the next (cm). */
		FVector3f Bedding;
		float LayerHeight;
		float GrooveDepth;
		float LayerStep;
		/** The fine pitting of its surface, high to low (cm). */
		float Pits;
		int32 Seed;
	};

	struct FRockCut
	{
		FVector3f Normal;
		float Distance;
		/** A fresh fracture rather than a top worn level, which weathers and grows moss as the rest of the skin does. */
		bool bFresh = true;
	};

	/** A point of a rock's surface and what it lies in, for its shade: on a fresh fracture face (0..1), in a bedding groove (0..1), and its pitting (0..1). */
	struct FRockPoint
	{
		FVector3f Position;
		float Fresh = 0.f;
		float Groove = 0.f;
		float Pit = 0.5f;
	};

	/** The rock's fracture faces: spread round it so each side is broken, and a worn flat top if it has one. */
	TArray<FRockCut> RockCuts(const FRockDesign& Design)
	{
		FRandomStream Random(Design.Seed);
		TArray<FRockCut> Cuts;
		for (int32 Cut = 0; Cut < Design.Cuts; ++Cut)
		{
			const float Up = Random.FRandRange(Design.CutUpMin, Design.CutUpMax);
			const float Angle = 2.f * PI * (Cut + Random.FRandRange(-0.45f, 0.45f)) / Design.Cuts;
			const float Flat = FMath::Sqrt(1.f - Up * Up);
			const FVector3f Normal(FMath::Cos(Angle) * Flat, FMath::Sin(Angle) * Flat, Up);
			// How far the ellipsoid reaches along the normal: the cut goes a share of the way in from there.
			const float Reach = FMath::Sqrt(FMath::Square(Design.Radii.X * Normal.X) + FMath::Square(Design.Radii.Y * Normal.Y)
				+ FMath::Square(Design.Radii.Z * (Up < 0.f ? Design.Deep : 1.f) * Normal.Z));
			Cuts.Add({ Normal, Reach * static_cast<float>(Random.FRandRange(Design.CutDepthMin, Design.CutDepthMax)) });
		}
		for (int32 Chip = 0; Chip < Design.Chips; ++Chip)
		{
			const float Up = Random.FRandRange(0.05f, 0.9f);
			const float Angle = Random.FRandRange(0.f, 2.f * PI);
			const float Flat = FMath::Sqrt(1.f - Up * Up);
			const FVector3f Normal(FMath::Cos(Angle) * Flat, FMath::Sin(Angle) * Flat, Up);
			const float Reach = FMath::Sqrt(FMath::Square(Design.Radii.X * Normal.X) + FMath::Square(Design.Radii.Y * Normal.Y) + FMath::Square(Design.Radii.Z * Normal.Z));
			Cuts.Add({ Normal, Reach * static_cast<float>(Random.FRandRange(Design.CutDepthMax - 0.02f, Design.CutDepthMax + 0.1f)) });
		}
		if (Design.Top > 0.f)
		{
			const float Lean = Random.FRandRange(0.f, 2.f * PI);
			Cuts.Add({ FVector3f(Design.TopLean * FMath::Cos(Lean), Design.TopLean * FMath::Sin(Lean), 1.f).GetSafeNormal(), Design.Radii.Z * Design.Top, false });
		}
		return Cuts;
	}

	/**
	 * The rock's surface along Direction from its middle: an ellipsoid with lumps over it, stepped and grooved where its
	 * bedding layers meet on its sides, broken off flat by its fracture faces (their edges worn round over Bevel), and
	 * pitted all over, less on the fresh faces.
	 */
	FRockPoint RockSurface(const FRockDesign& Design, TConstArrayView<FRockCut> Cuts, const FVector3f& Direction, float Bevel)
	{
		const float RadiusZ = Design.Radii.Z * (Direction.Z < 0.f ? Design.Deep : 1.f);
		float Distance = 1.f / FMath::Sqrt(FMath::Square(Direction.X / Design.Radii.X) + FMath::Square(Direction.Y / Design.Radii.Y) + FMath::Square(Direction.Z / RadiusZ));
		Distance *= 1.f + Design.Swell * 2.f * (Fbm3(Direction * 1.7f + FVector3f(Design.Seed * 0.37f), 3, Design.Seed) - 0.5f);

		FRockPoint Point;
		const FVector3f Rough = Direction * Distance;
		// The layers show on the rock's sides; across its top and underside they lie flat in the stone.
		const float Side = 1.f - FMath::Square(FVector3f::DotProduct(Direction, Design.Bedding));
		const float Layer = FVector3f::DotProduct(Rough, Design.Bedding) / Design.LayerHeight + 0.6f * (Noise3(Rough / 70.f, Design.Seed + 3) - 0.5f);
		const float Edge = FMath::Min(FMath::Frac(Layer), 1.f - FMath::Frac(Layer));
		Point.Groove = (1.f - FMath::SmoothStep(0.f, 0.22f, Edge)) * Side;
		const float Step = Hash3(FMath::FloorToInt(Layer), 0, 0, Design.Seed) - 0.5f;
		Distance -= Design.GrooveDepth * Point.Groove + Design.LayerStep * Step * Side;

		for (const FRockCut& Cut : Cuts)
		{
			const float Facing = FVector3f::DotProduct(Direction, Cut.Normal);
			if (Facing > 0.02f)
			{
				const float ToCut = Cut.Distance / Facing;
				if (Cut.bFresh)
				{
					Point.Fresh = FMath::Max(Point.Fresh, 1.f - FMath::SmoothStep(-Bevel, Bevel, ToCut - Distance));
				}
				Distance = SmoothMin(Distance, ToCut, Bevel);
			}
		}

		Point.Pit = Fbm3(Direction * Distance / 22.f, 3, Design.Seed + 7);
		Distance += Design.Pits * (Point.Pit - 0.5f) * (1.f - 0.6f * Point.Fresh);
		Point.Position = Design.Center + Direction * Distance;
		return Point;
	}

	/**
	 * A rock's colour, as a multiplier on its stone: its weathered skin a little darker than its fresh fracture faces,
	 * its worn edges lightest and its hollows dark (Curvature, out from the points round it as a share of the mesh's edge
	 * length: above 0 on an edge, below in a groove), darker underneath and down toward the ground it is sunk in, darkest
	 * in its bedding grooves and pits; warmer and cooler stone in broad patches, pale lichen in spots with a few
	 * rust-orange ones, and moss over the ledges that face the sky, where water stands. None on the fresh faces, which
	 * have not had the time.
	 */
	FLinearColor RockShade(const FRockDesign& Design, const FRockPoint& Point, const FVector3f& Normal, float Curvature)
	{
		const FVector3f& P = Point.Position;
		const float Under = FMath::Lerp(0.62f, 1.f, FMath::SmoothStep(-0.55f, 0.35f, Normal.Z));
		const float Low = FMath::Lerp(0.72f, 1.f, FMath::SmoothStep(Design.Center.Z - 0.5f * Design.Radii.Z, Design.Center.Z + 0.1f * Design.Radii.Z, P.Z));
		const float Groove = FMath::Lerp(1.f, 0.6f, Point.Groove * (1.f - 0.5f * Point.Fresh));
		const float Pit = FMath::Lerp(0.84f, 1.f, FMath::SmoothStep(0.32f, 0.62f, Point.Pit));
		const float Hollow = FMath::Lerp(0.6f, 1.f, FMath::SmoothStep(-0.3f, 0.02f, Curvature));
		const float Worn = FMath::Lerp(0.82f, 1.f, FMath::SmoothStep(0.03f, 0.22f, Curvature));
		const float Skin = FMath::Lerp(0.92f, 1.f, Point.Fresh);
		const float Value = Under * Low * Groove * Pit * Hollow * Worn * Skin;

		const float Tone = Noise3(P / 120.f, Design.Seed + 11);
		FLinearColor Color = FMath::Lerp(FLinearColor(0.92f, 0.95f, 1.f), FLinearColor(1.f, 0.96f, 0.9f), Tone) * Value;

		const float Weathered = 1.f - 0.8f * Point.Fresh;
		const float Open = FMath::SmoothStep(-0.25f, 0.2f, Normal.Z) * Weathered;
		const float Lichen = FMath::SmoothStep(0.64f, 0.7f, Noise3(P / 11.f, Design.Seed + 13)) * Open;
		Color = FMath::Lerp(Color, FLinearColor(0.98f, 1.f, 0.93f), 0.8f * Lichen);
		const float Rust = FMath::SmoothStep(0.74f, 0.79f, Noise3(P / 7.f, Design.Seed + 17)) * Open;
		Color = FMath::Lerp(Color, FLinearColor(1.f, 0.66f, 0.34f) * FMath::Max(Value, 0.8f), 0.7f * Rust);
		const float Moss = FMath::SmoothStep(0.45f, 0.8f, Normal.Z) * FMath::SmoothStep(0.48f, 0.62f, Fbm3(P / 45.f, 2, Design.Seed + 19)) * Weathered;
		Color = FMath::Lerp(Color, FLinearColor(0.6f, 0.74f, 0.38f) * FMath::Max(Value, 0.75f), 0.85f * Moss);
		return AsSeen(Color);
	}

	/**
	 * A rock at Detail (see SphereGrid), its normals from its own faces so every break and groove catches the light, and
	 * its shade from how it curves there: lighter on its edges, dark in its hollows.
	 */
	void BuildRock(FIronveilMeshBuilder& Mesh, const FRockDesign& Design, int32 Detail, float Bevel)
	{
		TArray<FVector3f> Directions;
		TArray<FIntVector> Faces;
		SphereGrid(Detail, Directions, Faces);
		const TArray<FRockCut> Cuts = RockCuts(Design);
		TArray<FRockPoint> Points;
		Points.Reserve(Directions.Num());
		for (const FVector3f& Direction : Directions)
		{
			Points.Add(RockSurface(Design, Cuts, Direction, Bevel));
		}
		// Each face's normal, weighted by its area, summed at its corners; and the points round each corner.
		const int32 Count = Points.Num();
		TArray<FVector3f> Normals;
		Normals.Init(FVector3f::ZeroVector, Count);
		TArray<FVector3f> Around;
		Around.Init(FVector3f::ZeroVector, Count);
		TArray<int32> Links;
		Links.Init(0, Count);
		TArray<FVector3f> Facing;
		Facing.Reserve(Faces.Num());
		double EdgeLength = 0.0;
		for (const FIntVector& Face : Faces)
		{
			const int32 Corners[] = { Face.X, Face.Y, Face.Z };
			const FVector3f& A = Points[Face.X].Position;
			const FVector3f& B = Points[Face.Y].Position;
			const FVector3f& C = Points[Face.Z].Position;
			FVector3f Normal = FVector3f::CrossProduct(B - A, C - A);
			if (FVector3f::DotProduct(Normal, Directions[Face.X] + Directions[Face.Y] + Directions[Face.Z]) < 0.f)
			{
				Normal = -Normal;
			}
			Facing.Add(Normal);
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 Here = Corners[Corner];
				Normals[Here] += Normal;
				Around[Here] += Points[Corners[(Corner + 1) % 3]].Position + Points[Corners[(Corner + 2) % 3]].Position;
				Links[Here] += 2;
			}
			EdgeLength += FVector3f::Dist(A, B) + FVector3f::Dist(B, C) + FVector3f::Dist(C, A);
		}
		const float MeanEdge = static_cast<float>(EdgeLength / (3.0 * Faces.Num()));
		TArray<int32> Indices;
		Indices.SetNumUninitialized(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector3f Normal = Normals[Index].GetSafeNormal(UE_SMALL_NUMBER, Directions[Index]);
			const FVector3f& Position = Points[Index].Position;
			const float Curvature = FVector3f::DotProduct(Position - Around[Index] / static_cast<float>(Links[Index]), Normal) / MeanEdge;
			Indices[Index] = Mesh.AddVertex(Position, Normal, RockShade(Design, Points[Index], Normal, Curvature));
		}
		for (int32 Face = 0; Face < Faces.Num(); ++Face)
		{
			Mesh.AddTriangle(0, Indices[Faces[Face].X], Indices[Faces[Face].Y], Indices[Faces[Face].Z], Facing[Face]);
		}
	}

	/**
	 * The map's three rock shapes (2026-12-14: the user found every object a plain generic shape), each broken from an
	 * ellipsoid as real stone is: flat fracture faces with worn edges, bedding layers stepped and grooved along their
	 * sides, lumps and pits over the weathered skin, moss and lichen on it. Their middles are those of the blobs they
	 * replace and the breaks take them back to about the blobs' size, so every place that sets one down still fits it;
	 * under the middle each runs deeper, so its sides go down into the ground rather than tucking in under it. Exact
	 * collision, so a player stands on the ledges.
	 */
	bool BuildRocks(IronveilMapArt::FLibrary& Out)
	{
		const FRockDesign Designs[] = {
			// A broken boulder, rounded where it weathered and broken off flat on every side.
			{ EMapMesh::Rock, TEXT("SM_BD_Rock"), FVector3f(0.f, 0.f, 40.f), FVector3f(138.f, 104.f, 90.f), 1.4f, 0.14f, 10, -0.05f, 0.8f, 0.56f, 0.76f, 6, 0.f, 0.f,
				FVector3f(0.12f, 0.05f, 1.f).GetSafeNormal(), 42.f, 5.f, 4.f, 3.f, 77 },
			// A slab of bedded stone lying low, its top worn flat, its sides stepped in thin layers.
			{ EMapMesh::RockSlab, TEXT("SM_BD_RockSlab"), FVector3f(0.f, 0.f, 15.f), FVector3f(155.f, 122.f, 80.f), 1.3f, 0.06f, 8, -0.05f, 0.5f, 0.62f, 0.8f, 5, 0.86f, 0.06f,
				FVector3f(0.1f, -0.06f, 1.f).GetSafeNormal(), 20.f, 6.f, 8.f, 2.5f, 131 },
			// A tall block split along steep joints, its top broken off aslant, its layers tipped where it was heaved up.
			{ EMapMesh::RockTall, TEXT("SM_BD_RockTall"), FVector3f(0.f, 0.f, 80.f), FVector3f(112.f, 102.f, 126.f), 1.4f, 0.08f, 8, -0.05f, 0.45f, 0.58f, 0.74f, 6, 0.86f, 0.3f,
				FVector3f(0.4f, 0.15f, 1.f).GetSafeNormal(), 32.f, 5.f, 6.f, 3.f, 173 },
		};
		bool bOk = true;
		for (const FRockDesign& Design : Designs)
		{
			// 8192 triangles within a few metres, where the breaks' edges and the layers' grooves are seen; 128 far off.
			FIronveilMeshBuilder Near;
			BuildRock(Near, Design, 5, 3.f);
			FIronveilMeshBuilder Middle;
			BuildRock(Middle, Design, 4, 5.f);
			FIronveilMeshBuilder Far;
			BuildRock(Far, Design, 3, 8.f);
			FIronveilMeshBuilder Distant;
			BuildRock(Distant, Design, 2, 12.f);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Design.Name), { &Near, &Middle, &Far, &Distant }, { 1.f, 0.3f, 0.1f, 0.04f },
				{ Out.Surface(EMapSurface::Rock) }, EIronveilMeshCollision::Exact);
			Out.Meshes[static_cast<int32>(Design.Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		}
		return bOk;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The furniture.

	/** Furniture's shade: darker toward the floor it stands on and on the faces turned down, as a room's light falls. */
	FLinearColor FurnitureShade(const FVector3f& Position, const FVector3f& Normal, float Tone)
	{
		const float Floor = FMath::Lerp(0.62f, 1.f, FMath::SmoothStep(0.f, 30.f, Position.Z));
		const float Under = FMath::Lerp(0.7f, 1.f, FMath::SmoothStep(-0.7f, 0.1f, Normal.Z));
		return AsSeen(Grey(Floor * Under * Tone));
	}

	/**
	 * One piece of furniture being built into Mesh: near (edges rounded, cushions swollen, small parts) or far (edges
	 * chamfered, the swelling halved). Tone darkens what is built next (a board, the dark inside of a crate).
	 */
	struct FPiece
	{
		FIronveilMeshBuilder& Mesh;
		bool bNear;
		/** The steps round each rounded edge when near; 1 chamfers them (for pieces made of many small parts). */
		int32 RoundSteps = 2;
		float Tone = 1.f;

		/** A block from Min to Max, its edges rounded to Round, Puff swelling its faces as a cushion's do, turned by Rotation round its middle. */
		void Block(int32 Section, const FVector3f& Min, const FVector3f& Max, float Round, float Puff = 0.f, const FQuat4f& Rotation = FQuat4f::Identity) const
		{
			const float Dark = Tone;
			const auto Shade = [Dark](const FVector3f& Position, const FVector3f& Normal) { return FurnitureShade(Position, Normal, Dark); };
			const int32 FaceSteps = Puff > 0.f ? (bNear ? 4 : 2) : 1;
			AddSoftBox(Mesh, Section, (Min + Max) * 0.5f, (Max - Min) * 0.5f, Round, Rotation, Shade, bNear ? Puff : Puff * 0.5f, bNear ? RoundSteps : 1, FaceSteps);
		}

		/** A round leg standing on Base, Height tall, its radius from Bottom at the foot to Top; darker at the foot. */
		void Leg(int32 Section, const FVector3f& Base, float Height, float Bottom, float Top) const
		{
			const FLinearColor Upper = AsSeen(Grey(0.9f * Tone));
			Mesh.AddTube(Section, Base, FVector3f::UpVector, Height, Bottom, Top, bNear ? 10 : 6, AsSeen(Grey(0.62f * Tone)), true, &Upper);
		}
	};

	/**
	 * A three-seat sofa (EMapMesh::Sofa), 2 m wide and 88 cm deep, its back to +Y: a frame on short tapered legs, rolled
	 * arms, two seat cushions and two back cushions leaning back against it, every edge rounded and the cushions
	 * swollen. Section 0 is its cover (the fabric the house chooses), 1 the legs.
	 */
	void BuildSofa(FPiece& P)
	{
		for (const float X : { -90.f, 90.f })
		{
			for (const float Y : { -34.f, 36.f })
			{
				P.Leg(1, FVector3f(X, Y, 0.f), 11.f, 1.6f, 2.4f);
			}
		}
		P.Block(0, FVector3f(-98.f, -40.f, 10.f), FVector3f(98.f, 42.f, 36.f), 4.f);
		P.Block(0, FVector3f(-78.f, 26.f, 30.f), FVector3f(78.f, 45.f, 84.f), 7.f, 1.f);
		for (const float Side : { -1.f, 1.f })
		{
			P.Block(0, FVector3f(Side < 0.f ? -100.f : 77.f, -43.f, 10.f), FVector3f(Side < 0.f ? -77.f : 100.f, 45.f, 62.f), 9.f, 1.5f);
			P.Block(0, FVector3f(Side < 0.f ? -77.f : 0.8f, -41.f, 36.f), FVector3f(Side < 0.f ? -0.8f : 77.f, 27.f, 52.f), 6.f, 2.5f);
			const FVector3f Cushion(Side * 38.9f, 19.f, 70.f);
			P.Block(0, Cushion - FVector3f(38.f, 9.f, 19.f), Cushion + FVector3f(38.f, 9.f, 19.f), 7.f, 3.5f, FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(-10.f)));
		}
	}

	/**
	 * A double bed (EMapMesh::Bed), 1.64 by 2.13 m, its head to +Y: a timber frame on square legs with a low footboard
	 * and a panelled headboard, a mattress with rounded edges, two pillows propped against the headboard, a blanket
	 * over the foot two thirds and the sheet turned down over it. Section 0 is the blanket (the fabric the house
	 * chooses), 1 the linen, 2 the timber.
	 */
	void BuildBed(FPiece& P)
	{
		P.Block(2, FVector3f(-81.f, -105.f, 14.f), FVector3f(-76.f, 98.f, 38.f), 1.5f);
		P.Block(2, FVector3f(76.f, -105.f, 14.f), FVector3f(81.f, 98.f, 38.f), 1.5f);
		P.Block(2, FVector3f(-81.f, -106.f, 14.f), FVector3f(81.f, -100.f, 46.f), 2.f);
		for (const float X : { -78.5f, 78.5f })
		{
			P.Block(2, FVector3f(X - 3.5f, -106.f, 0.f), FVector3f(X + 3.5f, -99.f, 16.f), 1.f);
			P.Block(2, FVector3f(X - 4.f, 97.f, 0.f), FVector3f(X + 4.f, 106.f, 112.f), 2.f);
		}
		P.Block(2, FVector3f(-82.f, 96.f, 100.f), FVector3f(82.f, 107.f, 114.f), 4.f);
		P.Block(2, FVector3f(-75.f, 99.5f, 34.f), FVector3f(75.f, 103.5f, 100.f), 1.f);
		if (P.bNear)
		{
			// The headboard panel's moulded frame, standing proud of it.
			P.Block(2, FVector3f(-75.f, 98.f, 90.f), FVector3f(75.f, 101.f, 96.f), 1.f);
			P.Block(2, FVector3f(-75.f, 98.f, 38.f), FVector3f(75.f, 101.f, 44.f), 1.f);
			for (const float X : { -37.5f, 0.f, 37.5f })
			{
				P.Block(2, FVector3f(X - 3.f, 98.f, 44.f), FVector3f(X + 3.f, 101.f, 90.f), 1.f);
			}
		}
		P.Block(1, FVector3f(-76.f, -100.f, 36.f), FVector3f(76.f, 97.f, 60.f), 7.f, 1.f);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector3f Pillow(Side * 36.f, 82.f, 68.f);
			P.Block(1, Pillow - FVector3f(31.f, 13.f, 7.f), Pillow + FVector3f(31.f, 13.f, 7.f), 6.f, 4.f, FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(-14.f)));
		}
		P.Block(0, FVector3f(-80.f, -99.f, 42.f), FVector3f(80.f, 34.f, 63.f), 5.f, 1.2f);
		P.Block(1, FVector3f(-80.5f, 26.f, 58.f), FVector3f(80.5f, 40.f, 65.f), 3.f, 1.f);
	}

	/**
	 * A two-door wardrobe (EMapMesh::Wardrobe), 1.15 m wide, 52 cm deep and 1.92 m tall, its back to +Y: a carcass on a
	 * recessed plinth under a stepped cornice, two doors with raised panels and a hairline gap between them, slim steel
	 * pulls. Section 0 is the timber, 1 the steel.
	 */
	void BuildWardrobe(FPiece& P)
	{
		P.Block(0, FVector3f(-52.f, -20.f, 0.f), FVector3f(52.f, 24.f, 9.f), 0.5f);
		P.Block(0, FVector3f(-55.f, -23.f, 8.f), FVector3f(55.f, 25.f, 184.f), 1.f);
		P.Block(0, FVector3f(-56.f, -25.f, 181.f), FVector3f(56.f, 25.f, 186.f), 1.5f);
		P.Block(0, FVector3f(-57.5f, -27.f, 185.f), FVector3f(57.5f, 25.f, 192.f), 2.f);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector3f Min(Side < 0.f ? -54.f : 0.4f, -25.f, 10.f);
			const FVector3f Max(Side < 0.f ? -0.4f : 54.f, -23.f, 180.f);
			P.Block(0, Min, Max, 0.8f);
			if (P.bNear)
			{
				P.Block(0, FVector3f(Min.X + 7.f, -26.2f, 24.f), FVector3f(Max.X - 7.f, -24.5f, 92.f), 2.5f);
				P.Block(0, FVector3f(Min.X + 7.f, -26.2f, 100.f), FVector3f(Max.X - 7.f, -24.5f, 168.f), 2.5f);
			}
			P.Block(1, FVector3f(Side * 4.f - 0.8f, -29.f, 104.f), FVector3f(Side * 4.f + 0.8f, -25.f, 126.f), 0.6f);
		}
	}

	/**
	 * A sideboard (EMapMesh::Sideboard), 1.65 m wide, 51 cm deep and 90 cm tall, its back to +Y: a carcass on tapered
	 * legs under a lighter top with a rounded edge, three drawers over three doors, steel pulls. Section 0 is the dark
	 * timber, 1 the top's timber, 2 the steel.
	 */
	void BuildSideboard(FPiece& P)
	{
		for (const float X : { -74.f, 74.f })
		{
			for (const float Y : { -19.f, 19.f })
			{
				P.Leg(0, FVector3f(X, Y, 0.f), 13.f, 2.f, 2.8f);
			}
		}
		P.Block(0, FVector3f(-80.f, -23.f, 12.f), FVector3f(80.f, 24.f, 86.f), 1.f);
		P.Block(1, FVector3f(-82.5f, -26.f, 86.f), FVector3f(82.5f, 25.f, 90.f), 1.5f);
		const FVector2f Columns[] = { { -78.f, -26.6f }, { -25.8f, 25.8f }, { 26.6f, 78.f } };
		for (const FVector2f& Column : Columns)
		{
			P.Block(0, FVector3f(Column.X, -24.6f, 66.f), FVector3f(Column.Y, -22.6f, 83.5f), 0.8f);
			P.Block(0, FVector3f(Column.X, -24.6f, 14.5f), FVector3f(Column.Y, -22.6f, 65.2f), 0.8f);
			const float Middle = (Column.X + Column.Y) * 0.5f;
			P.Block(2, FVector3f(Middle - 5.f, -27.f, 73.8f), FVector3f(Middle + 5.f, -24.6f, 75.8f), 0.6f);
			P.Block(2, FVector3f(Middle - 1.f, -27.f, 52.f), FVector3f(Middle + 1.f, -24.6f, 60.f), 0.6f);
		}
	}

	/**
	 * A steel shelving unit (EMapMesh::ShelfUnit), 1.2 m wide, 45 cm deep and 2 m tall, open both sides: four angle
	 * uprights, five shelves, cartons and jute sacks on the lower four, a gap here and there. Section 0 is the steel, 1
	 * the cartons, 2 the sacks.
	 */
	void BuildShelfUnit(FPiece& P)
	{
		for (const float X : { -58.f, 58.f })
		{
			for (const float Y : { -20.5f, 20.5f })
			{
				P.Block(0, FVector3f(X - 2.f, Y - 2.f, 0.f), FVector3f(X + 2.f, Y + 2.f, 200.f), 0.4f);
			}
		}
		const float Levels[] = { 8.f, 52.f, 96.f, 140.f, 184.f };
		for (const float Z : Levels)
		{
			P.Block(0, FVector3f(-60.f, -22.5f, Z), FVector3f(60.f, 22.5f, Z + 3.f), 0.5f);
		}
		// The same goods near and far: the stream starts over for each.
		FRandomStream Random(415);
		for (int32 Level = 0; Level < 4; ++Level)
		{
			float X = -56.f;
			for (int32 Item = 0;; ++Item)
			{
				const bool bSack = (Level == 0 && Item == 1) || (!(Level == 0 && Item == 0) && Random.FRand() < 0.4f);
				const float Width = bSack ? Random.FRandRange(30.f, 40.f) : Random.FRandRange(22.f, 36.f);
				if (X + Width > 56.f)
				{
					break;
				}
				const float Height = bSack ? Random.FRandRange(26.f, 34.f) : Random.FRandRange(18.f, 36.f);
				const float Depth = bSack ? 36.f : Random.FRandRange(26.f, 38.f);
				const float Base = Levels[Level] + 3.f;
				const bool bGap = Item > 1 && Random.FRand() < 0.15f;
				if (!bGap)
				{
					P.Tone = Random.FRandRange(0.85f, 1.f);
					P.Block(bSack ? 2 : 1, FVector3f(X, -Depth * 0.5f, Base), FVector3f(X + Width, Depth * 0.5f, Base + Height), bSack ? 9.f : 1.f, bSack ? 4.f : 0.f);
				}
				X += Width + Random.FRandRange(1.5f, 6.f);
			}
		}
		P.Tone = 1.f;
	}

	/**
	 * A kitchen base cabinet (EMapMesh::CounterDoors, CounterDrawers), 60 cm wide and deep and 86 cm tall, its back to +Y,
	 * set in a run under a worktop (CounterTop): a recessed plinth, a carcass, and a drawer over a door or three
	 * drawers, each with a steel bar pull. Section 0 is the paint, 1 the steel.
	 */
	void BuildCounterCabinet(FPiece& P, bool bDrawers)
	{
		P.Block(0, FVector3f(-29.5f, -24.f, 0.f), FVector3f(29.5f, 30.f, 10.f), 0.4f);
		P.Block(0, FVector3f(-30.f, -27.f, 9.5f), FVector3f(30.f, 30.f, 86.f), 0.6f);
		auto Front = [&P](float Bottom, float Top)
		{
			P.Block(0, FVector3f(-29.6f, -28.8f, Bottom), FVector3f(29.6f, -27.f, Top), 0.8f);
			const float Z = Top - 5.f;
			P.Block(1, FVector3f(-9.f, -31.2f, Z - 0.8f), FVector3f(9.f, -28.8f, Z + 0.8f), 0.5f);
		};
		if (bDrawers)
		{
			Front(11.f, 35.f);
			Front(35.6f, 60.f);
			Front(60.6f, 85.f);
		}
		else
		{
			Front(11.f, 64.f);
			Front(64.6f, 85.f);
		}
	}

	/** The worktop over a run of kitchen cabinets (EMapMesh::CounterTop): 1 m long (stretched along X to fit the run), 62 cm deep and 4 cm thick, its front edge rounded. */
	void BuildCounterTop(FPiece& P)
	{
		P.Block(0, FVector3f(-50.f, -32.f, 86.f), FVector3f(50.f, 30.f, 90.f), 1.2f);
	}

	/**
	 * A dining table (EMapMesh::DiningTable), 1.6 m by 90 cm and 76 cm high (stretched to the size asked for): a top
	 * with rounded edges over an apron of rails, on square legs. Section 0 is the timber.
	 */
	void BuildDiningTable(FPiece& P)
	{
		P.Block(0, FVector3f(-80.f, -45.f, 72.f), FVector3f(80.f, 45.f, 76.f), 1.5f);
		for (const float Side : { -1.f, 1.f })
		{
			P.Block(0, FVector3f(-70.f, Side * 38.5f - 1.2f, 63.f), FVector3f(70.f, Side * 38.5f + 1.2f, 72.f), 0.5f);
			P.Block(0, FVector3f(Side * 72.5f - 1.2f, -36.f, 63.f), FVector3f(Side * 72.5f + 1.2f, 36.f, 72.f), 0.5f);
		}
		for (const float X : { -72.5f, 72.5f })
		{
			for (const float Y : { -38.5f, 38.5f })
			{
				P.Block(0, FVector3f(X - 3.f, Y - 3.f, 0.f), FVector3f(X + 3.f, Y + 3.f, 72.f), 0.8f);
			}
		}
	}

	/**
	 * A small table (EMapMesh::SmallTable), 1.2 m by 70 cm and 75 cm high (stretched to the size asked for): a thinner
	 * top with softer edges on turned legs, rails under it. Section 0 is the timber.
	 */
	void BuildSmallTable(FPiece& P)
	{
		P.Block(0, FVector3f(-60.f, -35.f, 72.f), FVector3f(60.f, 35.f, 75.f), 2.f);
		for (const float Side : { -1.f, 1.f })
		{
			P.Block(0, FVector3f(-50.f, Side * 29.f - 1.f, 64.f), FVector3f(50.f, Side * 29.f + 1.f, 72.f), 0.5f);
			P.Block(0, FVector3f(Side * 54.f - 1.f, -25.f, 64.f), FVector3f(Side * 54.f + 1.f, 25.f, 72.f), 0.5f);
		}
		const FVector2f Profile[] = { { 0.f, 0.f }, { 1.8f, 0.f }, { 2.3f, 3.f }, { 1.9f, 8.f }, { 1.5f, 20.f }, { 2.2f, 34.f }, { 1.6f, 46.f }, { 1.9f, 56.f },
			{ 2.7f, 60.f }, { 2.7f, 72.f }, { 0.f, 72.f } };
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal) { return FurnitureShade(Position, Normal, 1.f); };
		const auto Round = [](const FVector3f&, float, float Radius) { return Radius; };
		for (const float X : { -54.f, 54.f })
		{
			for (const float Y : { -29.f, 29.f })
			{
				AddLathe(P.Mesh, 0, FVector3f(X, Y, 0.f), Profile, P.bNear ? 10 : 5, Shade, Round);
			}
		}
	}

	/**
	 * A desk (EMapMesh::Desk), 1.4 m by 70 cm and 75 cm high, its back to +Y: a top over a pedestal of three drawers on
	 * the left, a side panel on the right and a modesty panel between them at the back. Section 0 is the top's timber, 1
	 * the dark timber, 2 the steel pulls.
	 */
	void BuildDesk(FPiece& P)
	{
		P.Block(0, FVector3f(-70.f, -35.f, 72.f), FVector3f(70.f, 35.f, 75.f), 1.2f);
		P.Block(1, FVector3f(-68.f, -32.f, 0.f), FVector3f(-28.f, 32.f, 72.f), 0.8f);
		const FVector2f Drawers[] = { { 2.f, 24.f }, { 24.6f, 47.f }, { 47.6f, 70.f } };
		for (const FVector2f& Drawer : Drawers)
		{
			P.Block(1, FVector3f(-67.4f, -33.6f, Drawer.X), FVector3f(-28.6f, -32.f, Drawer.Y), 0.7f);
			P.Block(2, FVector3f(-54.f, -35.8f, Drawer.Y - 6.5f), FVector3f(-42.f, -33.6f, Drawer.Y - 5.f), 0.5f);
		}
		P.Block(1, FVector3f(63.f, -32.f, 0.f), FVector3f(67.f, 32.f, 72.f), 0.8f);
		P.Block(1, FVector3f(-28.f, 27.f, 30.f), FVector3f(63.f, 29.5f, 71.f), 0.5f);
	}

	/**
	 * A slatted timber crate (EMapMesh::Crate), 1.05 m by 52 cm and 55 cm high: boards with gaps between them over a dark
	 * inner box, each board a little lighter or darker than the next, framed by battens round each face's edges with
	 * a brace across each long side. Far off, a plain box with its braces. Section 0 is the timber.
	 */
	void BuildCrate(FPiece& P)
	{
		P.RoundSteps = 1;
		if (!P.bNear)
		{
			P.Tone = 0.85f;
			P.Block(0, FVector3f(-52.5f, -26.f, 0.f), FVector3f(52.5f, 26.f, 55.f), 0.5f);
			P.Tone = 1.f;
		}
		else
		{
			P.Tone = 0.3f;
			P.Block(0, FVector3f(-50.f, -23.5f, 1.f), FVector3f(50.f, 23.5f, 53.f), 0.5f);
			FRandomStream Random(733);
			const FVector2f Rows[] = { { 0.f, 17.f }, { 18.8f, 35.6f }, { 37.4f, 53.f } };
			for (const FVector2f& Row : Rows)
			{
				for (const float Side : { -1.f, 1.f })
				{
					P.Tone = Random.FRandRange(0.8f, 1.f);
					P.Block(0, FVector3f(-50.5f, Side < 0.f ? -26.f : 24.f, Row.X), FVector3f(50.5f, Side < 0.f ? -24.f : 26.f, Row.Y), 0.4f);
					P.Tone = Random.FRandRange(0.8f, 1.f);
					P.Block(0, FVector3f(Side < 0.f ? -52.5f : 50.5f, -24.f, Row.X), FVector3f(Side < 0.f ? -50.5f : 52.5f, 24.f, Row.Y), 0.4f);
				}
			}
			for (int32 Board = 0; Board < 4; ++Board)
			{
				const float Y0 = -26.f + Board * 13.4f;
				P.Tone = Random.FRandRange(0.8f, 1.f);
				P.Block(0, FVector3f(-52.5f, Y0, 53.f), FVector3f(52.5f, Y0 + 12.f, 55.f), 0.4f);
			}
		}
		// The battens round each long side's edges and the brace across it; the battens up each end's edges.
		P.Tone = 0.92f;
		for (const float Side : { -1.f, 1.f })
		{
			const float YMin = Side < 0.f ? -27.8f : 26.f;
			const float YMax = Side < 0.f ? -26.f : 27.8f;
			P.Block(0, FVector3f(-52.5f, YMin, 0.f), FVector3f(-45.5f, YMax, 55.f), 0.4f);
			P.Block(0, FVector3f(45.5f, YMin, 0.f), FVector3f(52.5f, YMax, 55.f), 0.4f);
			P.Block(0, FVector3f(-45.5f, YMin, 0.f), FVector3f(45.5f, YMax, 6.5f), 0.4f);
			P.Block(0, FVector3f(-45.5f, YMin, 48.5f), FVector3f(45.5f, YMax, 55.f), 0.4f);
			const float Rise = FMath::Atan2(42.f, 91.f);
			const float Length = FMath::Sqrt(42.f * 42.f + 91.f * 91.f);
			const FVector3f Middle(0.f, (YMin + YMax) * 0.5f, 27.5f);
			P.Block(0, Middle - FVector3f(Length * 0.5f, 0.9f, 3.2f), Middle + FVector3f(Length * 0.5f, 0.9f, 3.2f), 0.4f, 0.f,
				FQuat4f(FVector3f::RightVector, -Side * Rise));
			const float XMin = Side < 0.f ? -54.3f : 52.5f;
			const float XMax = Side < 0.f ? -52.5f : 54.3f;
			P.Block(0, FVector3f(XMin, -27.8f, 0.f), FVector3f(XMax, -19.f, 55.f), 0.4f);
			P.Block(0, FVector3f(XMin, 19.f, 0.f), FVector3f(XMax, 27.8f, 55.f), 0.4f);
		}
		P.Tone = 1.f;
		P.RoundSteps = 2;
	}

	/**
	 * Builds one piece near and far and saves it as Kind: Looks gives each section's surface, Shapes its collision
	 * (Simple: boxes a player and bullets meet, the gaps under a table left open).
	 */
	bool SaveFurniture(IronveilMapArt::FLibrary& Out, EMapMesh Kind, const TCHAR* Name, TConstArrayView<EMapSurface> Looks, const FIronveilMeshCollisionShapes& Shapes,
		TFunctionRef<void(FPiece&)> Build)
	{
		FIronveilMeshBuilder Near(Looks.Num());
		FPiece NearPiece{ Near, true };
		Build(NearPiece);
		FIronveilMeshBuilder Far(Looks.Num());
		FPiece FarPiece{ Far, false };
		Build(FarPiece);
		TArray<UMaterialInterface*> Materials;
		for (const EMapSurface Look : Looks)
		{
			Materials.Add(Out.Surface(Look));
		}
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), { &Near, &Far }, { 1.f, 0.25f }, Materials, EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(Kind)] = Mesh;
		return Mesh != nullptr;
	}

	FIronveilMeshCollisionShapes BoxShapes(std::initializer_list<FBox3f> Boxes)
	{
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Append(Boxes);
		return Shapes;
	}

	/** The furniture (2026-12-14: the user found every object a plain generic shape; each piece was one to three boxes). */
	bool BuildFurniture(IronveilMapArt::FLibrary& Out)
	{
		using FV = FVector3f;
		bool bOk = true;
		bOk &= SaveFurniture(Out, EMapMesh::Sofa, TEXT("SM_BD_Sofa"), { EMapSurface::CanvasBlue, EMapSurface::VeneerDark },
			BoxShapes({ FBox3f(FV(-100.f, -43.f, 0.f), FV(100.f, 45.f, 52.f)), FBox3f(FV(-100.f, 24.f, 0.f), FV(100.f, 45.f, 86.f)) }), [](FPiece& P) { BuildSofa(P); });
		bOk &= SaveFurniture(Out, EMapMesh::Bed, TEXT("SM_BD_Bed"), { EMapSurface::CanvasBlue, EMapSurface::PaintWhite, EMapSurface::VeneerDark },
			BoxShapes({ FBox3f(FV(-82.f, -106.f, 0.f), FV(82.f, 107.f, 64.f)), FBox3f(FV(-82.f, 96.f, 0.f), FV(82.f, 107.f, 114.f)) }), [](FPiece& P) { BuildBed(P); });
		bOk &= SaveFurniture(Out, EMapMesh::Wardrobe, TEXT("SM_BD_Wardrobe"), { EMapSurface::VeneerDark, EMapSurface::Metal },
			BoxShapes({ FBox3f(FV(-57.5f, -27.f, 0.f), FV(57.5f, 25.f, 192.f)) }), [](FPiece& P) { BuildWardrobe(P); });
		bOk &= SaveFurniture(Out, EMapMesh::Sideboard, TEXT("SM_BD_Sideboard"), { EMapSurface::VeneerDark, EMapSurface::Veneer, EMapSurface::Metal },
			BoxShapes({ FBox3f(FV(-82.5f, -26.f, 0.f), FV(82.5f, 25.f, 90.f)) }), [](FPiece& P) { BuildSideboard(P); });
		bOk &= SaveFurniture(Out, EMapMesh::ShelfUnit, TEXT("SM_BD_ShelfUnit"), { EMapSurface::Metal, EMapSurface::Wood, EMapSurface::Sandbag },
			BoxShapes({ FBox3f(FV(-60.f, -22.5f, 0.f), FV(60.f, 22.5f, 200.f)) }), [](FPiece& P) { BuildShelfUnit(P); });
		bOk &= SaveFurniture(Out, EMapMesh::CounterDoors, TEXT("SM_BD_CounterDoors"), { EMapSurface::PaintWhite, EMapSurface::Metal },
			BoxShapes({ FBox3f(FV(-30.f, -29.f, 0.f), FV(30.f, 30.f, 86.f)) }), [](FPiece& P) { BuildCounterCabinet(P, false); });
		bOk &= SaveFurniture(Out, EMapMesh::CounterDrawers, TEXT("SM_BD_CounterDrawers"), { EMapSurface::PaintWhite, EMapSurface::Metal },
			BoxShapes({ FBox3f(FV(-30.f, -29.f, 0.f), FV(30.f, 30.f, 86.f)) }), [](FPiece& P) { BuildCounterCabinet(P, true); });
		bOk &= SaveFurniture(Out, EMapMesh::CounterTop, TEXT("SM_BD_CounterTop"), { EMapSurface::WoodDark },
			BoxShapes({ FBox3f(FV(-50.f, -32.f, 86.f), FV(50.f, 30.f, 90.f)) }), [](FPiece& P) { BuildCounterTop(P); });
		bOk &= SaveFurniture(Out, EMapMesh::DiningTable, TEXT("SM_BD_DiningTable"), { EMapSurface::Wood },
			BoxShapes({ FBox3f(FV(-80.f, -45.f, 63.f), FV(80.f, 45.f, 76.f)) }), [](FPiece& P) { BuildDiningTable(P); });
		bOk &= SaveFurniture(Out, EMapMesh::SmallTable, TEXT("SM_BD_SmallTable"), { EMapSurface::Veneer },
			BoxShapes({ FBox3f(FV(-60.f, -35.f, 64.f), FV(60.f, 35.f, 75.f)) }), [](FPiece& P) { BuildSmallTable(P); });
		bOk &= SaveFurniture(Out, EMapMesh::Desk, TEXT("SM_BD_Desk"), { EMapSurface::Veneer, EMapSurface::VeneerDark, EMapSurface::Metal },
			BoxShapes({ FBox3f(FV(-70.f, -35.f, 64.f), FV(70.f, 35.f, 75.f)), FBox3f(FV(-68.f, -34.f, 0.f), FV(-28.f, 32.f, 72.f)), FBox3f(FV(63.f, -32.f, 0.f), FV(67.f, 32.f, 72.f)) }),
			[](FPiece& P) { BuildDesk(P); });
		bOk &= SaveFurniture(Out, EMapMesh::Crate, TEXT("SM_BD_Crate"), { EMapSurface::Wood }, BoxShapes({ FBox3f(FV(-54.f, -28.f, 0.f), FV(54.f, 28.f, 55.f)) }),
			[](FPiece& P) { BuildCrate(P); });
		return bOk;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The sandbag and the hand pump.

	/**
	 * A closed surface over a SphereGrid's Faces: one point for each direction, normals from the faces round each
	 * point, Shade(Point, Normal) its colour.
	 */
	void AddGridSurface(FIronveilMeshBuilder& Mesh, int32 Section, TConstArrayView<FVector3f> Directions, TConstArrayView<FIntVector> Faces, TConstArrayView<FVector3f> Points,
		FShade Shade)
	{
		TArray<FVector3f> Normals;
		Normals.Init(FVector3f::ZeroVector, Points.Num());
		TArray<FVector3f> Facing;
		Facing.Reserve(Faces.Num());
		for (const FIntVector& Face : Faces)
		{
			FVector3f Normal = FVector3f::CrossProduct(Points[Face.Y] - Points[Face.X], Points[Face.Z] - Points[Face.X]);
			if (FVector3f::DotProduct(Normal, Directions[Face.X] + Directions[Face.Y] + Directions[Face.Z]) < 0.f)
			{
				Normal = -Normal;
			}
			Facing.Add(Normal);
			Normals[Face.X] += Normal;
			Normals[Face.Y] += Normal;
			Normals[Face.Z] += Normal;
		}
		TArray<int32> Indices;
		Indices.SetNumUninitialized(Points.Num());
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FVector3f Normal = Normals[Index].GetSafeNormal(UE_SMALL_NUMBER, Directions[Index]);
			Indices[Index] = Mesh.AddVertex(Points[Index], Normal, Shade(Points[Index], Normal));
		}
		for (int32 Face = 0; Face < Faces.Num(); ++Face)
		{
			Mesh.AddTriangle(Section, Indices[Faces[Face].X], Indices[Faces[Face].Y], Indices[Faces[Face].Z], Facing[Face]);
		}
	}

	/**
	 * A filled sandbag (EMapMesh::Sandbag), 1 m by 50 cm and 30 cm high centred on the origin, as bags are laid in a
	 * wall: a sack pressed flat by the bags on it and bellied out along its middle, its sewn end (-X) pinched flat with
	 * its corners poking out as ears, its tied end (+X) gathered in, lumpy where the sand settled. Darker underneath
	 * and down its sides, where the next bag presses.
	 */
	void BuildSandbag(FIronveilMeshBuilder& Mesh, int32 Detail)
	{
		TArray<FVector3f> Directions;
		TArray<FIntVector> Faces;
		SphereGrid(Detail, Directions, Faces);
		// A little over half the 30 cm a row takes: each row presses down into the one under it, no daylight between.
		const FVector3f Half(51.f, 25.5f, 16.5f);
		constexpr float Squareness = 4.5f;
		TArray<FVector3f> Points;
		Points.Reserve(Directions.Num());
		for (const FVector3f& Direction : Directions)
		{
			const float Norm = FMath::Pow(FMath::Pow(FMath::Abs(Direction.X), Squareness) + FMath::Pow(FMath::Abs(Direction.Y), Squareness)
				+ FMath::Pow(FMath::Abs(Direction.Z), Squareness), 1.f / Squareness);
			FVector3f Point = Direction / Norm * Half;
			const float Along = Point.X / Half.X;
			const float Belly = 1.f + 0.05f * (1.f - Along * Along);
			const float Tied = 1.f - 0.2f * FMath::SmoothStep(0.7f, 1.f, Along);
			const float Sewn = FMath::SmoothStep(-0.8f, -1.f, Along);
			// Pressed flat on top and underneath by the bags over and under it.
			const float Pressed = 1.f - 0.12f * FMath::Square(Direction.Z);
			Point.Y *= Belly * Tied * (1.f + 0.04f * Sewn);
			Point.Z *= Tied * Pressed * (1.f - 0.25f * Sewn);
			Point += Direction * 2.4f * (Noise3(Point / 9.f, 61) - 0.5f);
			Points.Add(Point);
		}
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal)
		{
			const float Under = FMath::Lerp(0.58f, 1.f, FMath::SmoothStep(-13.f, 7.f, Position.Z));
			const float Patches = 0.88f + 0.12f * Noise3(Position / 22.f, 62);
			return AsSeen(Grey(Under * Patches));
		};
		AddGridSurface(Mesh, 0, Directions, Faces, Points, Shade);
	}

	bool BuildSandbags(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near;
		BuildSandbag(Near, 3);
		FIronveilMeshBuilder Far;
		BuildSandbag(Far, 2);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(FBox3f(FVector3f(-50.f, -25.f, -15.f), FVector3f(50.f, 25.f, 15.f)));
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_Sandbag")), { &Near, &Far }, { 1.f, 0.15f }, { Out.Surface(EMapSurface::Sandbag) },
			EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::Sandbag)] = Mesh;
		return Mesh != nullptr;
	}

	/**
	 * The village's hand pump (EMapMesh::HandPump) on its concrete apron, the apron's top on the origin and the spout to
	 * -Y: a square apron 1.6 m across with a raised rim and a lip where the water runs off, a plinth, the cast column
	 * with its flanged foot and rings, the head with its spout, and the long handle reaching back and up from its
	 * pivot. Section 0 is the paint, 1 the steel, 2 the concrete.
	 */
	void BuildHandPump(FPiece& P)
	{
		P.Block(2, FVector3f(-80.f, -80.f, -12.f), FVector3f(80.f, 80.f, 0.f), 3.f);
		P.Block(2, FVector3f(-80.f, -80.f, -2.f), FVector3f(-12.f, -72.f, 5.f), 2.f);
		P.Block(2, FVector3f(12.f, -80.f, -2.f), FVector3f(80.f, -72.f, 5.f), 2.f);
		P.Block(2, FVector3f(-80.f, 72.f, -2.f), FVector3f(80.f, 80.f, 5.f), 2.f);
		P.Block(2, FVector3f(-80.f, -72.f, -2.f), FVector3f(-72.f, 72.f, 5.f), 2.f);
		P.Block(2, FVector3f(72.f, -72.f, -2.f), FVector3f(80.f, 72.f, 5.f), 2.f);
		P.Block(2, FVector3f(-10.f, -94.f, -8.f), FVector3f(10.f, -72.f, 1.f), 2.f);
		P.Block(2, FVector3f(-20.f, -20.f, -2.f), FVector3f(20.f, 20.f, 22.f), 2.f);
		const FVector2f Column[] = { { 0.f, 22.f }, { 13.f, 22.f }, { 13.f, 26.f }, { 9.f, 28.f }, { 7.5f, 36.f }, { 7.5f, 56.f }, { 9.f, 58.f }, { 9.f, 61.f }, { 7.5f, 63.f },
			{ 7.5f, 80.f }, { 10.5f, 84.f }, { 10.5f, 102.f }, { 8.f, 104.f }, { 6.f, 108.f }, { 0.f, 110.f } };
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal) { return FurnitureShade(Position, Normal, 1.f); };
		const auto Round = [](const FVector3f&, float, float Radius) { return Radius; };
		AddLathe(P.Mesh, 0, FVector3f::ZeroVector, Column, P.bNear ? 16 : 8, Shade, Round);
		const int32 Sides = P.bNear ? 10 : 6;
		const FLinearColor Paint = AsSeen(Grey(0.95f));
		const FLinearColor Steel = AsSeen(Grey(0.85f));
		P.Mesh.AddTube(0, FVector3f(0.f, -6.f, 92.f), FVector3f(0.f, -0.94f, -0.34f).GetSafeNormal(), 24.f, 3.6f, 2.8f, Sides, Paint);
		P.Block(1, FVector3f(-3.f, 6.f, 102.f), FVector3f(3.f, 14.f, 116.f), 0.8f);
		const FVector3f Pivot(0.f, 10.f, 112.f);
		const FVector3f Back = FVector3f(0.f, 0.96f, 0.28f).GetSafeNormal();
		P.Mesh.AddTube(1, Pivot - Back * 14.f, Back, 120.f, 2.4f, 1.9f, Sides, Steel);
		P.Mesh.AddTube(1, Pivot + Back * 88.f, Back, 18.f, 2.9f, 2.9f, Sides, Steel);
		P.Mesh.AddTube(1, FVector3f(0.f, 0.f, 104.f), FVector3f::UpVector, 12.f, 1.2f, 1.2f, Sides, Steel);
	}

	bool BuildHandPumpMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(3);
		FPiece NearPiece{ Near, true };
		BuildHandPump(NearPiece);
		FIronveilMeshBuilder Far(3);
		FPiece FarPiece{ Far, false };
		BuildHandPump(FarPiece);
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_HandPump")), { &Near, &Far }, { 1.f, 0.2f },
			{ Out.Surface(EMapSurface::PaintGreen), Out.Surface(EMapSurface::Metal), Out.Surface(EMapSurface::Paving) }, EIronveilMeshCollision::None);
		Out.Meshes[static_cast<int32>(EMapMesh::HandPump)] = Mesh;
		return Mesh != nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The roofs' and walls' parts (2026-12-14: roofs were flat boxes with tiles painted on, trims plain boxes).

	/** A point of a cross-section (Y across, Z up): V is the texture's V there; a smooth point rounds the surface through it. */
	struct FProfilePoint
	{
		FVector2f At;
		float V = 0.5f;
		bool bSmooth = false;
	};

	/**
	 * A cross-section run straight along X from -50 to 50 (stretched along X to fit a run where it is placed): Profile
	 * goes counter-clockwise round it (Y to the right, Z up), closed back to its first point. Its faces carry U = X / 100
	 * and the points' V, for M_BD_Roof; normals turn smoothly through the smooth points and break at the others.
	 */
	void AddExtrusion(FIronveilMeshBuilder& Mesh, int32 Section, TConstArrayView<FProfilePoint> Profile, FShade Shade)
	{
		const int32 Count = Profile.Num();
		TArray<FVector2f> Normals;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2f Along = Profile[(Index + 1) % Count].At - Profile[Index].At;
			// Going counter-clockwise, the outside is on the right.
			Normals.Add(FVector2f(Along.Y, -Along.X).GetSafeNormal());
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 Next = (Index + 1) % Count;
			const FVector2f Own = Normals[Index];
			const FVector2f AtStart = Profile[Index].bSmooth ? (Normals[(Index + Count - 1) % Count] + Own).GetSafeNormal() : Own;
			const FVector2f AtEnd = Profile[Next].bSmooth ? (Own + Normals[Next]).GetSafeNormal() : Own;
			int32 Corners[4];
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const bool bEnd = Corner == 1 || Corner == 2;
				const float X = Corner < 2 ? -50.f : 50.f;
				const FProfilePoint& Point = Profile[bEnd ? Next : Index];
				const FVector2f N = bEnd ? AtEnd : AtStart;
				const FVector3f Position(X, Point.At.X, Point.At.Y);
				const FVector3f Normal(0.f, N.X, N.Y);
				Corners[Corner] = Mesh.AddVertex(Position, Normal, Shade(Position, Normal), FVector2f(X / 100.f, Point.V));
			}
			Mesh.AddQuad(Section, Corners[0], Corners[1], Corners[2], Corners[3], FVector3f(0.f, Own.X, Own.Y));
		}
	}

	/** The ends of an extrusion at X = -50 and 50: Outline filled as a fan from Center, which must see all of it. */
	void AddExtrusionEnds(FIronveilMeshBuilder& Mesh, int32 Section, TConstArrayView<FVector2f> Outline, const FVector2f& Center, float V, FShade Shade)
	{
		for (const float Sign : { -1.f, 1.f })
		{
			const FVector3f Normal(Sign, 0.f, 0.f);
			auto Vertex = [&](const FVector2f& At)
			{
				const FVector3f Position(Sign * 50.f, At.X, At.Y);
				return Mesh.AddVertex(Position, Normal, Shade(Position, Normal), FVector2f(Sign * 0.5f, V));
			};
			const int32 Middle = Vertex(Center);
			for (int32 Index = 0; Index < Outline.Num(); ++Index)
			{
				Mesh.AddTriangle(Section, Middle, Vertex(Outline[Index]), Vertex(Outline[(Index + 1) % Outline.Num()]), Normal);
			}
		}
	}

	TArray<FVector2f> OutlineOf(TConstArrayView<FProfilePoint> Profile)
	{
		TArray<FVector2f> Out;
		for (const FProfilePoint& Point : Profile)
		{
			Out.Add(Point.At);
		}
		return Out;
	}

	/**
	 * One course of a tiled roof (EMapMesh::RoofCourseTile and RoofCourseSlate): from its upper edge on the origin down
	 * to +Y for Gauge, its top rising from just over the deck to Lip over it at the lower edge, which is rounded over
	 * (near) or chamfered (far) and stands square to the deck. Darker up under the course above and on the lip's face.
	 */
	void BuildRoofCourse(FIronveilMeshBuilder& Mesh, float Gauge, float Lip, bool bNear)
	{
		const float G = Gauge;
		const float L = Lip;
		TArray<FProfilePoint> Profile = { { { 0.f, 0.f }, 0.f }, { { G, 0.f }, 1.f }, { { G, 0.55f * L }, 0.995f, bNear } };
		if (bNear)
		{
			Profile.Append({ { { G - 0.1f * L, 0.86f * L }, 0.985f, true }, { { G - 0.32f * L, L }, 0.97f, true } });
		}
		Profile.Append({ { { G - 0.7f * L, 0.98f * L }, 0.955f, bNear }, { { 0.f, 0.12f * L }, 0.f } });
		const auto Shade = [G, L](const FVector3f& Position, const FVector3f& Normal)
		{
			if (Normal.Z < -0.5f)
			{
				return AsSeen(Grey(0.45f));
			}
			const float Under = FMath::Lerp(0.66f, 1.f, FMath::SmoothStep(0.f, 0.4f * G, Position.Y));
			const float Face = Normal.Y > 0.7f ? 0.8f : 1.f;
			return AsSeen(Grey(Under * Face));
		};
		AddExtrusion(Mesh, 0, Profile, Shade);
		AddExtrusionEnds(Mesh, 0, OutlineOf(Profile), FVector2f(0.5f * G, 0.4f * L), 0.5f, Shade);
	}

	/**
	 * Half-round ridge tiles (EMapMesh::RidgeTile and RidgeSlate), Radius round the ridge line on the origin, their lower
	 * edges on the origin's height and bedded in mortar that runs on down into both pitches (the placing sinks it until
	 * the tiles' edges rest on the courses).
	 */
	void BuildRidge(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Radius = 12.5f;
		constexpr float Bed = 1.5f;
		const int32 Steps = bNear ? 10 : 5;
		TArray<FProfilePoint> Profile = { { { Radius + Bed, -18.f }, 0.f }, { { Radius + Bed, -1.2f }, 0.05f }, { { Radius, 0.f }, 0.1f } };
		for (int32 Step = 1; Step < Steps; ++Step)
		{
			const float Angle = PI * Step / Steps;
			Profile.Add({ { Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle) }, 0.1f + 0.8f * Step / Steps, true });
		}
		Profile.Append({ { { -Radius, 0.f }, 0.9f }, { { -Radius - Bed, -1.2f }, 0.95f }, { { -Radius - Bed, -18.f }, 1.f } });
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal)
		{
			return AsSeen(Grey(Position.Z < 0.f ? 0.85f : FMath::Lerp(0.8f, 1.f, FMath::Max(Normal.Z, 0.f))));
		};
		AddExtrusion(Mesh, 0, Profile, Shade);
		AddExtrusionEnds(Mesh, 0, OutlineOf(Profile), FVector2f(0.f, -6.f), 0.5f, Shade);
	}

	/**
	 * One corrugated tin sheet (EMapMesh::TinSheet): TinSheetWidth across X, 1 m down +Y from its upper end on the origin,
	 * twelve corrugations 1.8 cm deep (troughs at its edges, so sheets side by side run on unbroken), its lower end
	 * lifted TinSheetLift to ride over the top of the sheet below, and that end's wavy edge closed down to the deck.
	 * Darker down in the troughs, and toward its upper end under the sheet above.
	 */
	void BuildTinSheet(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		using IronveilMapProps::TinSheetLift;
		constexpr float Half = IronveilMapProps::TinSheetWidth * 0.5f;
		constexpr int32 Corrugations = 12;
		constexpr float Depth = 1.8f;
		const float Pitch = 2.f * Half / Corrugations;
		// Far off, four points a wave: two (crest and trough) would leave every normal pointing straight up and the
		// sheet shading flat, a step in brightness where the near and far meshes meet on a long roof.
		const int32 Segments = Corrugations * (bNear ? 6 : 4);
		TArray<int32> Upper;
		TArray<int32> Lower;
		TArray<int32> EdgeTop;
		TArray<int32> EdgeFoot;
		for (int32 Step = 0; Step <= Segments; ++Step)
		{
			const float X = -Half + 2.f * Half * Step / Segments;
			const float Phase = 2.f * PI * X / Pitch;
			const float Z = 0.5f * Depth * (1.f - FMath::Cos(Phase));
			const float Rise = 0.5f * Depth * 2.f * PI / Pitch * FMath::Sin(Phase);
			const FVector3f Normal = FVector3f(-Rise, -TinSheetLift / 100.f, 1.f).GetSafeNormal();
			const float Trough = FMath::Lerp(0.8f, 1.f, Z / Depth);
			const FVector2f U(X / 100.f, 0.f);
			Upper.Add(Mesh.AddVertex(FVector3f(X, 0.f, Z), Normal, AsSeen(Grey(Trough * 0.85f)), U));
			Lower.Add(Mesh.AddVertex(FVector3f(X, 100.f, Z + TinSheetLift), Normal, AsSeen(Grey(Trough)), U + FVector2f(0.f, 1.f)));
			if (bNear)
			{
				EdgeTop.Add(Mesh.AddVertex(FVector3f(X, 100.f, Z + TinSheetLift), FVector3f(0.f, 1.f, 0.f), AsSeen(Grey(0.75f)), U + FVector2f(0.f, 1.f)));
				EdgeFoot.Add(Mesh.AddVertex(FVector3f(X, 100.f, 0.f), FVector3f(0.f, 1.f, 0.f), AsSeen(Grey(0.3f)), U + FVector2f(0.f, 1.f)));
			}
		}
		for (int32 Step = 0; Step < Segments; ++Step)
		{
			Mesh.AddQuad(0, Upper[Step], Upper[Step + 1], Lower[Step + 1], Lower[Step], FVector3f::UpVector);
			// The lifted end's thin face only shows close up.
			if (bNear)
			{
				Mesh.AddQuad(0, EdgeFoot[Step], EdgeFoot[Step + 1], EdgeTop[Step + 1], EdgeTop[Step], FVector3f(0.f, 1.f, 0.f));
			}
		}
	}

	/**
	 * The sheet from across the street, where a corrugation is a pixel wide: flat, shaded as its waves are on average (their
	 * slopes turn an eighth of the light away), so a long roof keeps its brightness where the meshes meet.
	 */
	void BuildFlatTinSheet(FIronveilMeshBuilder& Mesh)
	{
		using IronveilMapProps::TinSheetLift;
		constexpr float Half = IronveilMapProps::TinSheetWidth * 0.5f;
		constexpr float Height = 0.9f;
		constexpr float Shade = 0.9f * 0.88f;
		const FVector3f Normal = FVector3f(0.f, -TinSheetLift / 100.f, 1.f).GetSafeNormal();
		const auto Corner = [&](float Side, float Down)
		{
			return Mesh.AddVertex(FVector3f(Side * Half, Down * 100.f, Height + Down * TinSheetLift), Normal, AsSeen(Grey(Shade * FMath::Lerp(0.85f, 1.f, Down))), FVector2f(Side * Half / 100.f, Down));
		};
		Mesh.AddQuad(0, Corner(-1.f, 0.f), Corner(1.f, 0.f), Corner(1.f, 1.f), Corner(-1.f, 1.f), FVector3f::UpVector);
	}

	/** The bent tin flashing over a ridge (EMapMesh::TinRidge): its rounded crest on the origin, a flap falling 20 degrees to either side. */
	void BuildTinRidge(FIronveilMeshBuilder& Mesh, bool)
	{
		const TArray<FProfilePoint> Profile = { { { -16.5f, -6.5f }, 0.f }, { { -3.f, -1.6f }, 0.4f, true }, { { 0.f, -0.5f }, 0.5f, true }, { { 3.f, -1.6f }, 0.6f, true },
			{ { 16.5f, -6.5f }, 1.f }, { { 16.5f, -6.f }, 1.f }, { { 3.f, -1.1f }, 0.6f, true }, { { 0.f, 0.f }, 0.5f, true }, { { -3.f, -1.1f }, 0.4f, true }, { { -16.5f, -6.f }, 0.f } };
		const auto Shade = [](const FVector3f&, const FVector3f& Normal) { return AsSeen(Grey(Normal.Z < 0.f ? 0.5f : 1.f)); };
		AddExtrusion(Mesh, 0, Profile, Shade);
		AddExtrusionEnds(Mesh, 0, OutlineOf(Profile), FVector2f(0.f, -0.25f), 0.5f, Shade);
	}

	/**
	 * A half-round gutter (EMapMesh::Gutter), its rim's top on the origin's height and its back touching Y = -Outer: the
	 * outside, a rolled bead along the front rim, the inside (darker), and a stop end closing each end.
	 */
	void BuildGutter(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Outer = 6.5f;
		constexpr float Inner = 5.9f;
		const int32 Steps = bNear ? 10 : 5;
		TArray<FProfilePoint> Profile;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Angle = PI + PI * Step / Steps;
			Profile.Add({ { Outer * FMath::Cos(Angle), Outer * FMath::Sin(Angle) }, 0.5f, Step > 0 && Step < Steps });
		}
		Profile.Append({ { { Outer + 0.9f, 0.4f }, 0.5f, true }, { { Outer + 0.3f, 1.2f }, 0.5f, true }, { { Inner, 0.3f }, 0.5f } });
		for (int32 Step = Steps; Step >= 0; --Step)
		{
			const float Angle = PI + PI * Step / Steps;
			Profile.Add({ { Inner * FMath::Cos(Angle), Inner * FMath::Sin(Angle) }, 0.5f, Step > 0 && Step < Steps });
		}
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal)
		{
			const float Radius = FVector2f(Position.Y, Position.Z).Size();
			return AsSeen(Grey(Radius < 6.2f && Normal.Z > -0.2f ? 0.5f : FMath::Lerp(0.78f, 1.f, FMath::Max(Normal.Z + 0.6f, 0.f))));
		};
		AddExtrusion(Mesh, 0, Profile, Shade);
		TArray<FVector2f> End;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float Angle = PI + PI * Step / Steps;
			End.Add(FVector2f(Outer * FMath::Cos(Angle), Outer * FMath::Sin(Angle)));
		}
		AddExtrusionEnds(Mesh, 0, End, FVector2f(0.f, -1.5f), 0.5f, Shade);
	}

	/**
	 * A parapet's coping (EMapMesh::Coping): 30 cm across over a 20 cm wall, so it overhangs 5 cm each side, 4.5 cm deep
	 * at its edges and rising to 7 cm along its middle so the rain runs off; its underside where it overhangs in shadow.
	 */
	void BuildCoping(FIronveilMeshBuilder& Mesh)
	{
		const TArray<FProfilePoint> Profile = { { { -15.f, 0.f } }, { { 15.f, 0.f } }, { { 15.f, 4.5f } }, { { 14.2f, 5.3f } }, { { 0.f, 7.f } }, { { -14.2f, 5.3f } },
			{ { -15.f, 4.5f } } };
		const auto Shade = [](const FVector3f&, const FVector3f& Normal) { return AsSeen(Grey(Normal.Z < -0.5f ? 0.55f : (Normal.Z > 0.5f ? 1.f : 0.9f))); };
		AddExtrusion(Mesh, 0, Profile, Shade);
		AddExtrusionEnds(Mesh, 0, OutlineOf(Profile), FVector2f(0.f, 3.f), 0.5f, Shade);
	}

	/**
	 * A moulded band along a wall (EMapMesh::Cornice), 18 cm tall and standing 7 cm out from the wall's face at Y = 0
	 * toward -Y: a sloped top, a square face, and a quarter-round under it back to the wall, in shadow.
	 */
	void BuildCornice(FIronveilMeshBuilder& Mesh)
	{
		const TArray<FProfilePoint> Profile = { { { 0.f, -9.f } }, { { 0.f, 9.f } }, { { -6.f, 7.6f } }, { { -7.f, 6.6f } }, { { -7.f, -2.f } }, { { -6.3f, -4.6f }, 0.5f, true },
			{ { -4.7f, -6.8f }, 0.5f, true }, { { -2.5f, -8.4f }, 0.5f, true } };
		const auto Shade = [](const FVector3f&, const FVector3f& Normal) { return AsSeen(Grey(Normal.Z < -0.3f ? FMath::Lerp(0.72f, 0.55f, -Normal.Z) : (Normal.Z > 0.5f ? 1.f : 0.92f))); };
		AddExtrusion(Mesh, 0, Profile, Shade);
		AddExtrusionEnds(Mesh, 0, OutlineOf(Profile), FVector2f(-3.f, 0.f), 0.5f, Shade);
	}

	/**
	 * The top of a brick chimney 70 cm square (EMapMesh::ChimneyTop), on the stack's top at the origin: a corbelled
	 * course standing out round it below the top, a concrete cap overhanging it, mortar flaunched up round two clay pots
	 * with open, sooty mouths. Section 0 is the brick, 1 the concrete, 2 the clay.
	 */
	void BuildChimneyTop(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const auto Plain = [](const FVector3f&, const FVector3f& Normal) { return AsSeen(Grey(Normal.Z < -0.5f ? 0.6f : (Normal.Z > 0.5f ? 1.f : 0.9f))); };
		const int32 Steps = bNear ? 2 : 1;
		AddSoftBox(Mesh, 0, FVector3f(0.f, 0.f, -12.5f), FVector3f(40.f, 40.f, 4.5f), 1.f, FQuat4f::Identity, Plain, 0.f, Steps);
		AddSoftBox(Mesh, 1, FVector3f(0.f, 0.f, 3.f), FVector3f(44.f, 44.f, 3.f), 1.5f, FQuat4f::Identity, Plain, 0.f, Steps);
		AddSoftBox(Mesh, 1, FVector3f(0.f, 0.f, 6.5f), FVector3f(34.f, 24.f, 2.5f), 2.4f, FQuat4f::Identity, Plain, 0.f, Steps);
		const FVector2f Pot[] = { { 10.f, 0.f }, { 10.f, 3.f }, { 8.5f, 6.f }, { 7.2f, 26.f }, { 8.4f, 28.f }, { 8.4f, 32.f }, { 6.6f, 32.f }, { 6.2f, 27.f }, { 0.f, 27.f } };
		const auto Clay = [](const FVector3f& Position, const FVector3f&)
		{
			const float FromAxis = FVector2f(FMath::Abs(Position.X) - 18.f, Position.Y).Size();
			const bool bMouth = FromAxis < 6.7f && Position.Z > 33.f;
			return AsSeen(Grey(bMouth ? 0.15f : FMath::Lerp(0.78f, 1.f, FMath::SmoothStep(7.f, 30.f, Position.Z))));
		};
		const auto Round = [](const FVector3f&, float, float Radius) { return Radius; };
		for (const float X : { -18.f, 18.f })
		{
			AddLathe(Mesh, 2, FVector3f(X, 0.f, 7.f), Pot, bNear ? 14 : 8, Clay, Round);
		}
	}

	// ---------------------------------------------------------------------------------------------------------------
	// The town garden's pieces: the brick edging of its paths, the generator, the bollard lights, the litter bins and
	// the white plastic table and chairs.

	/** Outdoor kit's shade: darker toward the ground it stands on and on faces turned down, open sky over the rest. */
	FLinearColor OutdoorShade(const FVector3f& Position, const FVector3f& Normal, float Tone)
	{
		const float Ground = FMath::Lerp(0.7f, 1.f, FMath::SmoothStep(0.f, 25.f, Position.Z));
		const float Under = FMath::Lerp(0.66f, 1.f, FMath::SmoothStep(-0.7f, 0.2f, Normal.Z));
		return AsSeen(Grey(Ground * Under * Tone));
	}

	/**
	 * A 4 m run of a path's brick edging (EMapMesh::BrickEdging) along X from 0 to 400: clay bricks stood on end, side by
	 * side, their tops level with the paving (the origin's height) and their outer faces to -Y showing 15 cm above the
	 * lawn, each brick a shade of its own and a millimetre or two proud or sunk, dark joints between them. Only the faces
	 * anyone sees are built: the top, the outer face and the rounded arris between. Far off it is one strip.
	 */
	void BuildBrickEdging(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Run = 400.f;
		constexpr float Deep = 10.f;
		constexpr float Down = 24.f;
		const FLinearColor Joint = AsSeen(Grey(0.34f));
		// The joints' backing: a plane a little behind the bricks' faces and under their tops.
		{
			const int32 A = Mesh.AddVertex(FVector3f(0.f, -Deep * 0.5f + 0.6f, -Down), FVector3f(0.f, -1.f, 0.f), Joint);
			const int32 B = Mesh.AddVertex(FVector3f(Run, -Deep * 0.5f + 0.6f, -Down), FVector3f(0.f, -1.f, 0.f), Joint);
			const int32 C = Mesh.AddVertex(FVector3f(Run, -Deep * 0.5f + 0.6f, -0.6f), FVector3f(0.f, -1.f, 0.f), Joint);
			const int32 D = Mesh.AddVertex(FVector3f(0.f, -Deep * 0.5f + 0.6f, -0.6f), FVector3f(0.f, -1.f, 0.f), Joint);
			Mesh.AddQuad(0, A, B, C, D, FVector3f(0.f, -1.f, 0.f));
			const int32 E = Mesh.AddVertex(FVector3f(0.f, -Deep * 0.5f, -0.6f), FVector3f::UpVector, Joint);
			const int32 F = Mesh.AddVertex(FVector3f(Run, -Deep * 0.5f, -0.6f), FVector3f::UpVector, Joint);
			const int32 G = Mesh.AddVertex(FVector3f(Run, Deep * 0.5f, -0.6f), FVector3f::UpVector, Joint);
			const int32 H = Mesh.AddVertex(FVector3f(0.f, Deep * 0.5f, -0.6f), FVector3f::UpVector, Joint);
			Mesh.AddQuad(0, E, F, G, H, FVector3f::UpVector);
		}
		if (!bNear)
		{
			const FLinearColor Clay = AsSeen(Grey(0.86f));
			const int32 A = Mesh.AddVertex(FVector3f(0.f, -Deep * 0.5f, -Down), FVector3f(0.f, -1.f, 0.f), Clay);
			const int32 B = Mesh.AddVertex(FVector3f(Run, -Deep * 0.5f, -Down), FVector3f(0.f, -1.f, 0.f), Clay);
			const int32 C = Mesh.AddVertex(FVector3f(Run, -Deep * 0.5f, 0.f), FVector3f(0.f, -1.f, 0.f), Clay);
			const int32 D = Mesh.AddVertex(FVector3f(0.f, -Deep * 0.5f, 0.f), FVector3f(0.f, -1.f, 0.f), Clay);
			Mesh.AddQuad(0, A, B, C, D, FVector3f(0.f, -1.f, 0.f));
			const int32 E = Mesh.AddVertex(FVector3f(0.f, -Deep * 0.5f, 0.f), FVector3f::UpVector, Clay);
			const int32 F = Mesh.AddVertex(FVector3f(Run, -Deep * 0.5f, 0.f), FVector3f::UpVector, Clay);
			const int32 G = Mesh.AddVertex(FVector3f(Run, Deep * 0.5f, 0.f), FVector3f::UpVector, Clay);
			const int32 H = Mesh.AddVertex(FVector3f(0.f, Deep * 0.5f, 0.f), FVector3f::UpVector, Clay);
			Mesh.AddQuad(0, E, F, G, H, FVector3f::UpVector);
			return;
		}
		// Bricks 6.5 cm thick with 5 mm joints, as many as fill the run.
		constexpr float Pitch = 7.f;
		const int32 Bricks = FMath::RoundToInt(Run / Pitch);
		const float Step = Run / Bricks;
		constexpr float Arris = 0.8f;
		for (int32 Brick = 0; Brick < Bricks; ++Brick)
		{
			const float X0 = Brick * Step + 0.25f;
			const float X1 = (Brick + 1) * Step - 0.25f;
			const float Proud = (Hash3(Brick, 1, 0, 401) - 0.5f) * 0.4f;
			const float Top = (Hash3(Brick, 2, 0, 402) - 0.5f) * 0.5f;
			const float Tone = FMath::Lerp(0.72f, 1.f, Hash3(Brick, 3, 0, 403)) * (Hash3(Brick, 4, 0, 404) > 0.92f ? 0.7f : 1.f);
			const float Face = -Deep * 0.5f - Proud;
			const FLinearColor Lit = AsSeen(Grey(Tone));
			const FLinearColor Low = AsSeen(Grey(Tone * 0.78f));
			const FVector3f Out(0.f, -1.f, 0.f);
			const FVector3f Edge = FVector3f(0.f, -1.f, 1.f).GetSafeNormal();
			// The outer face, from below the lawn up to the arris.
			const int32 A = Mesh.AddVertex(FVector3f(X0, Face, -Down), Out, Low);
			const int32 B = Mesh.AddVertex(FVector3f(X1, Face, -Down), Out, Low);
			const int32 C = Mesh.AddVertex(FVector3f(X1, Face, Top - Arris), Out, Lit);
			const int32 D = Mesh.AddVertex(FVector3f(X0, Face, Top - Arris), Out, Lit);
			Mesh.AddQuad(0, A, B, C, D, Out);
			// The arris, rounded off between the face and the top.
			const int32 E = Mesh.AddVertex(FVector3f(X0, Face, Top - Arris), Edge, Lit);
			const int32 F = Mesh.AddVertex(FVector3f(X1, Face, Top - Arris), Edge, Lit);
			const int32 G = Mesh.AddVertex(FVector3f(X1, Face + Arris, Top), Edge, Lit);
			const int32 H = Mesh.AddVertex(FVector3f(X0, Face + Arris, Top), Edge, Lit);
			Mesh.AddQuad(0, E, F, G, H, Edge);
			// The top, back to where the paving meets it.
			const int32 I = Mesh.AddVertex(FVector3f(X0, Face + Arris, Top), FVector3f::UpVector, Lit);
			const int32 J = Mesh.AddVertex(FVector3f(X1, Face + Arris, Top), FVector3f::UpVector, Lit);
			const int32 K = Mesh.AddVertex(FVector3f(X1, Deep * 0.5f, Top), FVector3f::UpVector, Lit);
			const int32 L = Mesh.AddVertex(FVector3f(X0, Deep * 0.5f, Top), FVector3f::UpVector, Lit);
			Mesh.AddQuad(0, I, J, K, L, FVector3f::UpVector);
			// The brick's ends, seen in the joints when it stands proud.
			for (const float X : { X0, X1 })
			{
				const FVector3f Side(X == X0 ? -1.f : 1.f, 0.f, 0.f);
				const int32 M = Mesh.AddVertex(FVector3f(X, Face, -Down), Side, Low);
				const int32 N = Mesh.AddVertex(FVector3f(X, Face, Top - Arris), Side, Low);
				const int32 O = Mesh.AddVertex(FVector3f(X, Deep * 0.5f, Top), Side, Low);
				const int32 P = Mesh.AddVertex(FVector3f(X, Deep * 0.5f, -Down), Side, Low);
				Mesh.AddQuad(0, M, N, O, P, Side);
			}
		}
	}

	bool BuildBrickEdgingMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near;
		BuildBrickEdging(Near, true);
		FIronveilMeshBuilder Far;
		BuildBrickEdging(Far, false);
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_BrickEdging")), { &Near, &Far }, { 1.f, 0.12f }, { Out.Surface(EMapSurface::RedOxide) },
			EIronveilMeshCollision::None);
		Out.Meshes[static_cast<int32>(EMapMesh::BrickEdging)] = Mesh;
		return Mesh != nullptr;
	}

	/**
	 * A portable generator on its wheeled frame (EMapMesh::Generator), 1 m long along X, its wheels at +X and its feet at
	 * -X, standing on the origin: a cradle of bent tube round it, the red fuel tank across the top with its cap, the
	 * engine on the -Y side with its finned head and the recoil starter facing -X, the alternator's drum on the +Y side,
	 * the control panel across the +X end (sockets, a red switch, a meter) and two wheels on their axle. Section 0 is
	 * the red paint, 1 the black frame, engine and tyres, 2 bare steel.
	 */
	void BuildGenerator(FPiece& P)
	{
		const int32 Sides = P.bNear ? 10 : 6;
		const FLinearColor Frame = AsSeen(Grey(0.9f));
		const FLinearColor Dark = AsSeen(Grey(0.7f));
		const FLinearColor Steel = AsSeen(Grey(0.85f));
		constexpr float Rail = 1.7f;
		// The cradle: two side loops joined across at each end, top and bottom.
		for (const float Y : { -31.f, 31.f })
		{
			P.Mesh.AddTube(1, FVector3f(-44.f, Y, 10.f), FVector3f::ForwardVector, 84.f, Rail, Rail, Sides, Frame);
			P.Mesh.AddTube(1, FVector3f(-44.f, Y, 66.f), FVector3f::ForwardVector, 84.f, Rail, Rail, Sides, Frame);
			for (const float X : { -44.f, 40.f })
			{
				P.Mesh.AddTube(1, FVector3f(X, Y, 8.5f), FVector3f::UpVector, 59.f, Rail, Rail, Sides, Frame);
			}
		}
		for (const float X : { -44.f, 40.f })
		{
			P.Mesh.AddTube(1, FVector3f(X, -32.5f, 66.f), FVector3f::RightVector, 65.f, Rail, Rail, Sides, Frame);
		}
		P.Mesh.AddTube(1, FVector3f(-44.f, -32.5f, 10.f), FVector3f::RightVector, 65.f, Rail, Rail, Sides, Frame);
		// The base plate the engine and alternator bolt to.
		P.Block(1, FVector3f(-40.f, -28.f, 9.f), FVector3f(36.f, 28.f, 12.f), 0.8f);
		// The fuel tank, its cap and the gauge on it.
		P.Block(0, FVector3f(-40.f, -27.f, 52.f), FVector3f(30.f, 27.f, 64.f), 4.f, 0.4f);
		P.Mesh.AddTube(2, FVector3f(-22.f, 12.f, 63.5f), FVector3f::UpVector, 3.f, 4.2f, 4.f, Sides, Steel);
		P.Block(2, FVector3f(6.f, -8.f, 63.5f), FVector3f(14.f, 0.f, 65.f), 0.5f);
		// The engine: its crankcase, the finned head leaning out under the tank and the recoil starter's housing.
		P.Block(1, FVector3f(-36.f, -26.f, 12.f), FVector3f(0.f, -2.f, 34.f), 2.5f);
		P.Block(1, FVector3f(-30.f, -27.f, 34.f), FVector3f(-6.f, -8.f, 48.f), 2.f);
		if (P.bNear)
		{
			for (int32 Fin = 0; Fin < 5; ++Fin)
			{
				const float Z = 36.f + Fin * 2.6f;
				P.Block(1, FVector3f(-31.f, -28.5f, Z), FVector3f(-5.f, -6.f, Z + 1.f), 0.3f);
			}
		}
		P.Mesh.AddTube(1, FVector3f(-36.f, -14.f, 28.f), -FVector3f::ForwardVector, 6.f, 11.f, 10.f, P.bNear ? 14 : 8, Dark);
		P.Mesh.AddTube(2, FVector3f(-42.f, -14.f, 28.f), -FVector3f::ForwardVector, 2.f, 3.f, 3.f, Sides, Steel);
		// The muffler behind its guard, over the alternator's end.
		P.Mesh.AddTube(2, FVector3f(-34.f, 4.f, 44.f), FVector3f::RightVector, 22.f, 5.5f, 5.5f, Sides, Steel);
		// The alternator's drum and its end bell.
		P.Mesh.AddTube(1, FVector3f(-2.f, 14.f, 30.f), FVector3f::ForwardVector, 30.f, 14.f, 14.f, P.bNear ? 16 : 8, Frame);
		P.Mesh.AddTube(2, FVector3f(28.f, 14.f, 30.f), FVector3f::ForwardVector, 4.f, 13.f, 10.f, P.bNear ? 16 : 8, Steel);
		// The control panel across the wheel end: two sockets, the switch, the meter.
		P.Block(2, FVector3f(34.f, -26.f, 16.f), FVector3f(37.f, 26.f, 48.f), 0.8f);
		for (const float Y : { -15.f, 15.f })
		{
			P.Mesh.AddTube(1, FVector3f(37.f, Y, 27.f), FVector3f::ForwardVector, 1.5f, 4.5f, 4.5f, Sides, Dark);
		}
		P.Block(0, FVector3f(37.f, -4.f, 38.f), FVector3f(39.f, 0.f, 43.f), 0.4f);
		P.Block(1, FVector3f(37.f, 5.f, 37.f), FVector3f(38.5f, 13.f, 44.f), 0.4f);
		// The wheels on their axle at +X, the rubber feet at -X.
		P.Mesh.AddTube(2, FVector3f(30.f, -38.f, 12.f), FVector3f::RightVector, 76.f, 1.4f, 1.4f, Sides, Steel);
		for (const float Y : { -38.f, 32.f })
		{
			P.Mesh.AddTube(1, FVector3f(30.f, Y, 12.f), FVector3f::RightVector, 6.f, 12.f, 12.f, P.bNear ? 18 : 10, Dark);
			P.Mesh.AddTube(2, FVector3f(30.f, Y - 0.4f, 12.f), FVector3f::RightVector, 6.8f, 6.f, 6.f, Sides, Steel);
		}
		for (const float Y : { -31.f, 31.f })
		{
			P.Block(1, FVector3f(-48.f, Y - 4.f, 0.f), FVector3f(-38.f, Y + 4.f, 9.f), 1.5f);
		}
	}

	bool BuildGeneratorMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(3);
		FPiece NearPiece{ Near, true };
		BuildGenerator(NearPiece);
		FIronveilMeshBuilder Far(3);
		FPiece FarPiece{ Far, false, 1 };
		BuildGenerator(FarPiece);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(FBox3f(FVector3f(-48.f, -38.f, 0.f), FVector3f(44.f, 38.f, 68.f)));
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_Generator")), { &Near, &Far }, { 1.f, 0.2f },
			{ Out.Surface(EMapSurface::PaintRed), Out.Surface(EMapSurface::PaintBlack), Out.Surface(EMapSurface::Metal) }, EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::Generator)] = Mesh;
		return Mesh != nullptr;
	}

	/**
	 * A garden's bollard light (EMapMesh::Bollard), 82 cm tall on the origin: a black post on a flanged foot, a band of
	 * frosted lens round its top and a domed cap over it. Section 0 is the post's paint, 1 the lens.
	 */
	void BuildBollard(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Sides = bNear ? 16 : 8;
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal) { return OutdoorShade(Position, Normal, 1.f); };
		const auto Round = [](const FVector3f&, float, float Radius) { return Radius; };
		const FVector2f Post[] = { { 0.f, 0.f }, { 10.5f, 0.f }, { 10.5f, 1.5f }, { 9.f, 3.f }, { 8.6f, 5.f }, { 8.6f, 62.f }, { 9.4f, 63.f }, { 9.4f, 64.5f } };
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Post, Sides, Shade, Round);
		const FVector2f Lens[] = { { 8.f, 64.4f }, { 8.f, 73.6f } };
		AddLathe(Mesh, 1, FVector3f::ZeroVector, Lens, Sides, [](const FVector3f&, const FVector3f&) { return AsSeen(Grey(1.f)); }, Round);
		const FVector2f Cap[] = { { 9.4f, 73.5f }, { 9.6f, 75.f }, { 9.6f, 78.f }, { 8.f, 80.5f }, { 4.f, 82.f }, { 0.f, 82.3f } };
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Cap, Sides, Shade, Round);
	}

	bool BuildBollardMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(2);
		BuildBollard(Near, true);
		FIronveilMeshBuilder Far(2);
		BuildBollard(Far, false);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, 41.f), 10.f, 62.f });
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_Bollard")), { &Near, &Far }, { 1.f, 0.15f },
			{ Out.Surface(EMapSurface::PaintBlack), Out.Surface(EMapSurface::PaintWhite) }, EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::Bollard)] = Mesh;
		return Mesh != nullptr;
	}

	/**
	 * A street litter bin (EMapMesh::LitterBin), 85 cm tall on the origin: a drum 46 cm across in its paint (section 0;
	 * a placement gives it red or blue), rolled at its rim, on a dark plinth ring, under a domed dark lid with its
	 * opening to -Y (section 1).
	 */
	void BuildLitterBin(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Sides = bNear ? 18 : 9;
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal) { return OutdoorShade(Position, Normal, 1.f); };
		const auto Round = [](const FVector3f&, float, float Radius) { return Radius; };
		const FVector2f Plinth[] = { { 0.f, 0.f }, { 20.5f, 0.f }, { 21.5f, 1.f }, { 21.5f, 6.f }, { 20.5f, 7.f } };
		AddLathe(Mesh, 1, FVector3f::ZeroVector, Plinth, Sides, Shade, Round);
		const FVector2f Drum[] = { { 20.5f, 6.5f }, { 21.6f, 8.f }, { 22.f, 20.f }, { 21.6f, 21.f }, { 22.f, 22.f }, { 22.6f, 60.f }, { 22.2f, 61.f }, { 22.6f, 62.f },
			{ 23.f, 72.f }, { 24.2f, 73.f }, { 24.2f, 76.f }, { 23.f, 77.f } };
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Drum, Sides, Shade, Round);
		const FVector2f Lid[] = { { 23.f, 76.5f }, { 24.6f, 77.f }, { 24.6f, 79.f }, { 22.5f, 81.f }, { 15.f, 84.f }, { 6.f, 85.2f }, { 0.f, 85.4f } };
		AddLathe(Mesh, 1, FVector3f::ZeroVector, Lid, Sides, Shade, Round);
		// The lid's opening, dark under its hood.
		const FLinearColor Hollow = AsSeen(Grey(0.25f));
		const FVector3f In(0.f, -1.f, 0.f);
		const int32 A = Mesh.AddVertex(FVector3f(-9.f, -21.3f, 77.6f), In, Hollow);
		const int32 B = Mesh.AddVertex(FVector3f(9.f, -21.3f, 77.6f), In, Hollow);
		const int32 C = Mesh.AddVertex(FVector3f(9.f, -18.2f, 81.8f), In, Hollow);
		const int32 D = Mesh.AddVertex(FVector3f(-9.f, -18.2f, 81.8f), In, Hollow);
		Mesh.AddQuad(1, A, B, C, D, FVector3f(0.f, -0.8f, 0.6f));
	}

	bool BuildLitterBinMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(2);
		BuildLitterBin(Near, true);
		FIronveilMeshBuilder Far(2);
		BuildLitterBin(Far, false);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Capsules.Add({ FVector3f(0.f, 0.f, 43.f), 24.f, 38.f });
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_LitterBin")), { &Near, &Far }, { 1.f, 0.15f },
			{ Out.Surface(EMapSurface::CanvasRed), Out.Surface(EMapSurface::PaintBlack) }, EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::LitterBin)] = Mesh;
		return Mesh != nullptr;
	}

	/**
	 * A white moulded plastic armchair (EMapMesh::PlasticChair) facing +X, standing on the origin: a dished seat 44 cm
	 * up, four legs splayed out to the ground, arms sweeping forward from the back down into the front legs, and a back
	 * of curved slats leaning back under a rolled top rail. All of it the one white plastic (section 0).
	 */
	void BuildPlasticChair(FPiece& P)
	{
		const int32 Sides = P.bNear ? 8 : 5;
		const FLinearColor White = AsSeen(Grey(0.95f));
		const FLinearColor Foot = AsSeen(Grey(0.8f));
		P.Block(0, FVector3f(-20.f, -22.f, 41.f), FVector3f(22.f, 22.f, 44.5f), 1.6f, 0.5f);
		// Legs from under the seat's corners out to the ground.
		for (const FVector2f& Corner : { FVector2f(19.f, 19.f), FVector2f(19.f, -19.f), FVector2f(-17.f, 19.f), FVector2f(-17.f, -19.f) })
		{
			const FVector3f FootAt(Corner.X + FMath::Sign(Corner.X) * 6.f, Corner.Y + FMath::Sign(Corner.Y) * 5.f, 0.f);
			const FVector3f Top(Corner.X, Corner.Y, 42.f);
			P.Mesh.AddTube(0, FootAt, (Top - FootAt).GetSafeNormal(), FVector3f::Distance(Top, FootAt), 1.9f, 2.6f, Sides, Foot, true, &White);
		}
		// The arms, from the back's sides forward and down into the front legs.
		for (const float Side : { -1.f, 1.f })
		{
			P.Block(0, FVector3f(-21.f, Side * 23.f - 2.f, 59.f), FVector3f(17.f, Side * 23.f + 2.f, 62.f), 1.4f, 0.f, FQuat4f(FVector3f::RightVector, FMath::DegreesToRadians(3.f)));
			const FVector3f From(15.f, Side * 23.f, 59.f);
			const FVector3f To(19.f, Side * 19.5f, 43.f);
			P.Mesh.AddTube(0, To, (From - To).GetSafeNormal(), FVector3f::Distance(From, To), 2.f, 1.8f, Sides, White);
		}
		// The back: stiles at its sides and the slats between them, each curved round the sitter in three pieces,
		// leaning back 12 degrees; the rolled top rail over them.
		const FQuat4f Lean(FVector3f::RightVector, FMath::DegreesToRadians(-12.f));
		const FVector3f Pivot(-20.f, 0.f, 44.f);
		auto Back = [&](const FVector3f& Center, const FVector3f& Half, float Wrap)
		{
			const FVector3f Placed = Pivot + Lean.RotateVector(Center - Pivot);
			const FQuat4f Turn = Lean * FQuat4f(FVector3f::UpVector, FMath::DegreesToRadians(Wrap));
			P.Block(0, Placed - Half, Placed + Half, FMath::Min(Half.X, 1.2f), 0.f, Turn);
		};
		for (const float Side : { -1.f, 1.f })
		{
			Back(FVector3f(-19.f, Side * 21.5f, 62.f), FVector3f(1.6f, 1.6f, 18.f), 0.f);
		}
		const int32 Slats = P.bNear ? 4 : 2;
		for (int32 Slat = 0; Slat < Slats; ++Slat)
		{
			const float Z = Slats == 4 ? 51.f + Slat * 6.5f : 54.f + Slat * 12.f;
			const float Tall = Slats == 4 ? 2.4f : 5.f;
			Back(FVector3f(-22.f, 0.f, Z), FVector3f(1.1f, 7.2f, Tall), 0.f);
			Back(FVector3f(-20.6f, -13.6f, Z), FVector3f(1.1f, 6.6f, Tall), 18.f);
			Back(FVector3f(-20.6f, 13.6f, Z), FVector3f(1.1f, 6.6f, Tall), -18.f);
		}
		Back(FVector3f(-22.f, 0.f, 79.f), FVector3f(1.8f, 7.6f, 2.6f), 0.f);
		Back(FVector3f(-20.4f, -14.f, 78.5f), FVector3f(1.8f, 7.f, 2.6f), 18.f);
		Back(FVector3f(-20.4f, 14.f, 78.5f), FVector3f(1.8f, 7.f, 2.6f), -18.f);
	}

	bool BuildPlasticChairMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(1);
		FPiece NearPiece{ Near, true };
		BuildPlasticChair(NearPiece);
		FIronveilMeshBuilder Far(1);
		FPiece FarPiece{ Far, false, 1 };
		BuildPlasticChair(FarPiece);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(FBox3f(FVector3f(-26.f, -26.f, 0.f), FVector3f(26.f, 26.f, 45.f)));
		Shapes.Boxes.Add(FBox3f(FVector3f(-31.f, -25.f, 45.f), FVector3f(-17.f, 25.f, 82.f)));
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_PlasticChair")), { &Near, &Far }, { 1.f, 0.2f }, { Out.Surface(EMapSurface::PaintWhite) },
			EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::PlasticChair)] = Mesh;
		return Mesh != nullptr;
	}

	/**
	 * A white moulded plastic garden table (EMapMesh::PlasticTable), round, 86 cm across and 74 cm high on the origin: a
	 * top with a rolled rim and a skirt under it, four legs splayed out to the ground.
	 */
	void BuildPlasticTable(FPiece& P)
	{
		const int32 Sides = P.bNear ? 28 : 12;
		const auto Shade = [](const FVector3f& Position, const FVector3f& Normal) { return OutdoorShade(Position, Normal, 1.f); };
		const auto Round = [](const FVector3f&, float, float Radius) { return Radius; };
		const FVector2f Top[] = { { 39.f, 66.f }, { 42.f, 66.5f }, { 43.f, 70.f }, { 43.f, 72.8f }, { 42.f, 74.f }, { 39.f, 74.2f }, { 2.f, 74.f }, { 0.f, 74.f } };
		AddLathe(P.Mesh, 0, FVector3f::ZeroVector, Top, Sides, Shade, Round);
		const FVector2f Under[] = { { 0.f, 70.5f }, { 39.f, 70.5f }, { 39.f, 66.f } };
		AddLathe(P.Mesh, 0, FVector3f::ZeroVector, Under, Sides, Shade, Round);
		const int32 LegSides = P.bNear ? 8 : 5;
		const FLinearColor Upper = AsSeen(Grey(0.95f));
		for (int32 Leg = 0; Leg < 4; ++Leg)
		{
			const float Angle = (45.f + Leg * 90.f) * PI / 180.f;
			const FVector3f Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector3f FootAt = Direction * 40.f;
			const FVector3f TopAt = Direction * 30.f + FVector3f(0.f, 0.f, 70.f);
			P.Mesh.AddTube(0, FootAt, (TopAt - FootAt).GetSafeNormal(), FVector3f::Distance(TopAt, FootAt), 2.2f, 3.2f, LegSides, AsSeen(Grey(0.8f)), true, &Upper);
		}
	}

	bool BuildPlasticTableMesh(IronveilMapArt::FLibrary& Out)
	{
		FIronveilMeshBuilder Near(1);
		FPiece NearPiece{ Near, true };
		BuildPlasticTable(NearPiece);
		FIronveilMeshBuilder Far(1);
		FPiece FarPiece{ Far, false };
		BuildPlasticTable(FarPiece);
		FIronveilMeshCollisionShapes Shapes;
		Shapes.Boxes.Add(FBox3f(FVector3f(-36.f, -36.f, 0.f), FVector3f(36.f, 36.f, 74.f)));
		UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_PlasticTable")), { &Near, &Far }, { 1.f, 0.2f }, { Out.Surface(EMapSurface::PaintWhite) },
			EIronveilMeshCollision::Simple, Shapes);
		Out.Meshes[static_cast<int32>(EMapMesh::PlasticTable)] = Mesh;
		return Mesh != nullptr;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Cover clutter (2026-12-21 reference review 1, gap 8): round bales, pallets, a skip and a burnt-out car, the solid
	// cover a player crouches behind in the yards, at the fields' corners and on the verges.

	/** A plain box with flat faces, Half its half size, turned by Rotation about Center, each face shaded by OutdoorShade at its middle. */
	void AddFacedBox(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& Center, const FVector3f& Half, const FQuat4f& Rotation, float Tone)
	{
		static const float Us[4] = { -1.f, 1.f, 1.f, -1.f };
		static const float Vs[4] = { -1.f, -1.f, 1.f, 1.f };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const int32 U = (Axis + 1) % 3;
			const int32 V = (Axis + 2) % 3;
			for (const float Sign : { -1.f, 1.f })
			{
				FVector3f Middle = FVector3f::ZeroVector;
				Middle[Axis] = Sign * Half[Axis];
				FVector3f Normal = FVector3f::ZeroVector;
				Normal[Axis] = Sign;
				const FVector3f Facing = Rotation.RotateVector(Normal);
				const FLinearColor Color = OutdoorShade(Center + Rotation.RotateVector(Middle), Facing, Tone);
				int32 Corners[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					FVector3f Point = Middle;
					Point[U] = Us[Corner] * Half[U];
					Point[V] = Vs[Corner] * Half[V];
					Corners[Corner] = Mesh.AddVertex(Center + Rotation.RotateVector(Point), Facing, Color);
				}
				Mesh.AddQuad(Section, Corners[0], Corners[1], Corners[2], Corners[3], Facing);
			}
		}
	}

	/** A bar from From to To, HalfY by HalfZ thick (its local Y and Z as the turn from X to its direction leaves them). */
	void AddBar(FIronveilMeshBuilder& Mesh, int32 Section, const FVector3f& From, const FVector3f& To, float HalfY, float HalfZ, float Tone)
	{
		const FVector3f Axis = (To - From).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::ForwardVector);
		AddFacedBox(Mesh, Section, (From + To) * 0.5f, FVector3f(FVector3f::Distance(From, To) * 0.5f, HalfY, HalfZ), FQuat4f::FindBetweenNormals(FVector3f::ForwardVector, Axis), Tone);
	}

	/**
	 * A round bale of straw lying on its side (EMapMesh::RoundBale), 1.5 m across and 1.2 m wide along Y, resting on the
	 * origin: its curve net-wrapped, a little fuller round the middle and roughened by the straw; its rolled faces domed a
	 * little and wound in rings to the core; darker underneath, where it has sat in the damp.
	 */
	void BuildRoundBale(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float Radius = 75.f;
		constexpr float HalfWidth = 60.f;
		// Built standing, its axis up Z and its faces at -HalfWidth and +HalfWidth, then laid on its side.
		TArray<FVector2f> Profile = { { 0.f, -HalfWidth - 2.5f } };
		if (bNear)
		{
			Profile.Append({ { 22.f, -HalfWidth - 2.f }, { 44.f, -HalfWidth - 1.f } });
		}
		Profile.Append({ { 64.f, -HalfWidth }, { 72.f, -HalfWidth + 2.5f }, { Radius, -HalfWidth + 9.f } });
		if (bNear)
		{
			Profile.Append({ { Radius + 1.f, -22.f }, { Radius + 1.6f, 0.f }, { Radius + 1.f, 22.f } });
		}
		Profile.Append({ { Radius, HalfWidth - 9.f }, { 72.f, HalfWidth - 2.5f }, { 64.f, HalfWidth } });
		if (bNear)
		{
			Profile.Append({ { 44.f, HalfWidth + 1.f }, { 22.f, HalfWidth + 2.f } });
		}
		Profile.Add({ 0.f, HalfWidth + 2.5f });
		// A quarter turn about X takes the standing bale's Z onto Y.
		const FQuat4f OnItsSide(FVector3f::ForwardVector, -UE_HALF_PI);
		const FVector3f Lift(0.f, 0.f, Radius);
		FIronveilMeshBuilder Standing(1);
		AddLathe(Standing, 0, FVector3f::ZeroVector, Profile, bNear ? 28 : 12,
			[&](const FVector3f& Position, const FVector3f& Normal)
			{
				const FVector3f Placed = OnItsSide.RotateVector(Position) + Lift;
				const FVector3f Facing = OnItsSide.RotateVector(Normal);
				const bool bFace = FMath::Abs(Normal.Z) > 0.75f;
				// The faces wound in rings to the core: a spiral of lighter and darker straw.
				const float Across = FVector2f(Position.X, Position.Y).Size();
				const float Turn = FMath::Atan2(Position.Y, Position.X) / (2.f * PI);
				const float Wound = bFace ? 0.84f + 0.16f * FMath::Sin(2.f * PI * (Across / 7.f + Turn)) : 1.f;
				const float Damp = FMath::Lerp(0.6f, 1.f, FMath::SmoothStep(0.f, 30.f, Placed.Z));
				const float Under = FMath::Lerp(0.68f, 1.f, FMath::SmoothStep(-0.8f, 0.1f, Facing.Z));
				return AsSeen(Grey((bFace ? 0.95f : 1.f) * Wound * Damp * Under));
			},
			[&](const FVector3f& Direction, float Height, float ProfileRadius)
			{
				// The straw's ends roughen the curve and fray the faces' rims.
				const float Rough = Fbm3(Direction * 4.f + FVector3f(0.f, 0.f, Height / 18.f), 3, 611) - 0.5f;
				return ProfileRadius + (ProfileRadius > 60.f ? Rough * (bNear ? 2.4f : 1.2f) : 0.f);
			});
		Mesh.Append(Standing, FTransform3f(OnItsSide, Lift));
	}

	/**
	 * One pallet into Mesh with its foot at Base, turned Yaw degrees: three boards under, nine blocks, three stringer
	 * boards across them and five boards on top, 1.2 m by 1 m and 16 cm high, each board weathered its own shade. Far
	 * off it is one block.
	 */
	void AddPallet(FIronveilMeshBuilder& Mesh, const FVector3f& Base, float Yaw, int32 Seed, bool bNear)
	{
		const FQuat4f Turn(FVector3f::UpVector, FMath::DegreesToRadians(Yaw));
		const float Weather = FMath::Lerp(0.74f, 0.98f, Hash3(Seed, 0, 0, 621));
		int32 Board = 0;
		auto Piece = [&](const FVector3f& Center, const FVector3f& Half, float Tone)
		{
			AddFacedBox(Mesh, 0, Base + Turn.RotateVector(Center), Half, Turn, Tone * Weather * FMath::Lerp(0.86f, 1.f, Hash3(Seed, ++Board, 0, 622)));
		};
		if (!bNear)
		{
			Piece(FVector3f(0.f, 0.f, 8.1f), FVector3f(60.f, 50.f, 8.1f), 0.85f);
			return;
		}
		for (const float Y : { -42.5f, 0.f, 42.5f })
		{
			Piece(FVector3f(0.f, Y, 1.1f), FVector3f(60.f, 7.5f, 1.1f), 0.9f);
		}
		for (const float X : { -52.5f, 0.f, 52.5f })
		{
			for (const float Y : { -42.5f, 0.f, 42.5f })
			{
				Piece(FVector3f(X, Y, 7.f), FVector3f(7.f, 7.5f, 4.8f), 0.8f);
			}
			Piece(FVector3f(X, 0.f, 12.9f), FVector3f(7.5f, 50.f, 1.1f), 0.88f);
		}
		for (const float Y : { -42.5f, -21.f, 0.f, 21.f, 42.5f })
		{
			Piece(FVector3f(0.f, Y, 15.1f), FVector3f(60.f, 7.f, 1.1f), 1.f);
		}
	}

	/** A pallet lying flat (EMapMesh::Pallet). */
	void BuildPallet(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		AddPallet(Mesh, FVector3f::ZeroVector, 0.f, 7, bNear);
	}

	/** Six pallets stacked a little untidily (EMapMesh::PalletStack), 97 cm high: chest-high cover. */
	void BuildPalletStack(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		for (int32 Layer = 0; Layer < 6; ++Layer)
		{
			const FVector3f Shift((Hash3(Layer, 1, 0, 631) - 0.5f) * 7.f, (Hash3(Layer, 2, 0, 631) - 0.5f) * 7.f, Layer * 16.2f);
			AddPallet(Mesh, Shift, (Hash3(Layer, 3, 0, 631) - 0.5f) * 5.f, Layer + 11, bNear);
		}
	}

	/**
	 * A steel skip on castors (EMapMesh::Dumpster), 1.9 m long along X, its back to +Y and its front sloping out to the
	 * top, 1.25 m tall to its lids: a rolled rim, ribs down the back, a lifting pocket and a rib across each end, two
	 * plastic lids hinged at the back. Section 0 is its paint (the look it is placed with), 1 the lids and castors.
	 */
	void BuildDumpster(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float HalfX = 95.f;
		constexpr float Top = 121.f;
		const auto Paint = [](const FVector3f& Position, const FVector3f& Normal) { return OutdoorShade(Position, Normal, 0.9f); };
		// Its section across (Y, Z), counter-clockwise from the front's foot: the back upright, the front leaning out.
		const FProfilePoint Body[] = { { { -46.f, 14.f } }, { { 50.f, 14.f } }, { { 52.f, 16.f } }, { { 52.f, Top - 7.f } }, { { 56.f, Top - 5.f } }, { { 56.f, Top } },
			{ { -62.f, Top } }, { { -62.f, Top - 5.f } }, { { -58.f, Top - 7.f } }, { { -48.f, 16.f } } };
		FIronveilMeshBuilder Shell(2);
		AddExtrusion(Shell, 0, Body, Paint);
		AddExtrusionEnds(Shell, 0, OutlineOf(Body), FVector2f(-3.f, 68.f), 0.5f, Paint);
		Mesh.Append(Shell, FTransform3f(FQuat4f::Identity, FVector3f::ZeroVector, FVector3f(HalfX / 50.f, 1.f, 1.f)));
		// The lids: two, lying on the rim from the hinge at the back, a lip turned down at the front.
		for (const float X : { -HalfX * 0.5f, HalfX * 0.5f })
		{
			AddFacedBox(Mesh, 1, FVector3f(X, -3.f, Top + 2.5f), FVector3f(HalfX * 0.5f - 1.5f, 60.f, 2.5f), FQuat4f(FVector3f::ForwardVector, FMath::DegreesToRadians(1.2f)), 0.8f);
			if (bNear)
			{
				AddFacedBox(Mesh, 1, FVector3f(X, -63.5f, Top - 1.f), FVector3f(HalfX * 0.5f - 3.f, 1.5f, 4.f), FQuat4f::Identity, 0.75f);
			}
		}
		if (!bNear)
		{
			return;
		}
		// Ribs down the back.
		for (const float X : { -60.f, -20.f, 20.f, 60.f })
		{
			AddFacedBox(Mesh, 0, FVector3f(X, 54.f, (16.f + Top - 8.f) * 0.5f), FVector3f(3.f, 2.f, (Top - 24.f) * 0.5f), FQuat4f::Identity, 0.9f);
		}
		for (const float Sign : { -1.f, 1.f })
		{
			// The lifting pocket on each end, and a rib across it lower down.
			AddFacedBox(Mesh, 0, FVector3f(Sign * (HalfX + 4.5f), -2.f, 69.f), FVector3f(4.5f, 30.f, 9.f), FQuat4f::Identity, 0.82f);
			AddFacedBox(Mesh, 0, FVector3f(Sign * (HalfX + 2.f), -2.f, 41.f), FVector3f(2.f, 48.f, 3.f), FQuat4f::Identity, 0.86f);
		}
		// Castors: a swivel plate and fork, a dark wheel under it.
		for (const float X : { -HalfX + 16.f, HalfX - 16.f })
		{
			for (const float Y : { -34.f, 38.f })
			{
				AddFacedBox(Mesh, 1, FVector3f(X, Y, 11.f), FVector3f(6.f, 6.f, 3.f), FQuat4f::Identity, 0.9f);
				Mesh.AddTube(1, FVector3f(X, Y - 2.5f, 5.5f), FVector3f(0.f, 1.f, 0.f), 5.f, 5.5f, 5.5f, 8, AsSeen(Grey(0.6f)));
			}
		}
	}

	/**
	 * A car burnt out and left to rust (EMapMesh::CarWreck), 4.3 m long with its front at +X and 1.68 m wide, its tyres
	 * gone so it sits low on its rims: a saloon's body (bumpers, bonnet, the deck behind the cabin and the boot), the cabin
	 * open with no glass (its pillars and roof only, so a player sees and shoots through it), the seats burnt to their
	 * frames, the wheel wells, lamp holes and door seams dark. Section 0 is the rusted shell (rust streaked with soot),
	 * 1 the burnt inside, wells and rims.
	 */
	constexpr float WreckHalfWidth = 84.f;
	/** The underside of the wreck's roof (cm): its collision box starts just under it. */
	constexpr float WreckRoofLow = 128.f;

	void BuildCarWreck(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float HalfWidth = WreckHalfWidth;
		constexpr float Belt = 91.f;
		constexpr float RoofLow = WreckRoofLow;
		constexpr float CabinFront = 68.f;
		constexpr float CabinBack = -126.f;
		// Rust, sooted in patches and worst over the engine where the fire started.
		const auto Shell = [&](const FVector3f& Position, const FVector3f& Normal, float Length)
		{
			const float Soot = FMath::SmoothStep(0.45f, 0.7f, Fbm3(FVector3f(Length, Position.Z, Position.X) / 55.f, 3, 641));
			const float Engine = FMath::SmoothStep(80.f, 190.f, Length) * 0.35f;
			return OutdoorShade(FVector3f(0.f, 0.f, Position.Z), Normal, FMath::Lerp(0.95f, 0.45f, FMath::Clamp(Soot * 0.7f + Engine, 0.f, 1.f)));
		};
		// The body's side profile (along the car, up), counter-clockwise from the rear's foot, extruded across its width.
		const FProfilePoint Body[] = { { { -206.f, 24.f } }, { { 204.f, 24.f } }, { { 213.f, 34.f }, 0.5f, true }, { { 214.f, 52.f }, 0.5f, true }, { { 208.f, 68.f }, 0.5f, true },
			{ { 190.f, 77.f }, 0.5f, true }, { { 120.f, 86.f }, 0.5f, true }, { { CabinFront, Belt - 1.f } }, { { CabinBack, Belt } }, { { -150.f, Belt + 2.f }, 0.5f, true },
			{ { -200.f, Belt }, 0.5f, true }, { { -214.f, 78.f }, 0.5f, true }, { { -216.f, 52.f }, 0.5f, true }, { { -212.f, 32.f }, 0.5f, true } };
		FIronveilMeshBuilder Side(2);
		const auto BodyShade = [&](const FVector3f& Position, const FVector3f& Normal)
		{
			// The deck inside the cabin, seen through the empty windows, is burnt black.
			const bool bCabinFloor = Normal.Z > 0.9f && Position.Y < CabinFront - 2.f && Position.Y > CabinBack + 2.f;
			return bCabinFloor ? AsSeen(Grey(0.12f)) : Shell(Position, FVector3f(Normal.Y, Normal.X, Normal.Z), Position.Y);
		};
		AddExtrusion(Side, 0, Body, BodyShade);
		AddExtrusionEnds(Side, 0, OutlineOf(Body), FVector2f(0.f, 58.f), 0.5f, BodyShade);
		// The profile runs along the extrusion's Y: turned so it runs along the car's X, the extrusion across its width.
		Mesh.Append(Side, FTransform3f(FQuat4f(FVector3f::UpVector, -UE_HALF_PI), FVector3f::ZeroVector, FVector3f(HalfWidth / 50.f, 1.f, 1.f)));
		// The roof, its edges rounded, and the pillars holding it.
		const auto RoofShade = [&](const FVector3f& Position, const FVector3f& Normal) { return Shell(Position, Normal, Position.X); };
		AddSoftBox(Mesh, 0, FVector3f(-25.f, 0.f, RoofLow + 2.5f), FVector3f(48.f, HalfWidth - 16.f, 2.5f), 2.4f, FQuat4f::Identity, RoofShade, 0.6f, bNear ? 2 : 1);
		for (const float Sign : { -1.f, 1.f })
		{
			AddBar(Mesh, 0, FVector3f(CabinFront, Sign * (HalfWidth - 6.f), Belt - 2.f), FVector3f(22.f, Sign * (HalfWidth - 16.f), RoofLow + 2.f), 3.f, 3.5f, 0.72f);
			AddBar(Mesh, 0, FVector3f(-22.f, Sign * (HalfWidth - 5.f), Belt), FVector3f(-24.f, Sign * (HalfWidth - 15.f), RoofLow + 2.f), 2.5f, 5.f, 0.72f);
			AddBar(Mesh, 0, FVector3f(CabinBack + 10.f, Sign * (HalfWidth - 6.f), Belt), FVector3f(-66.f, Sign * (HalfWidth - 16.f), RoofLow + 2.f), 2.5f, 11.f, 0.74f);
		}
		// The windscreen's lower frame across the scuttle.
		AddFacedBox(Mesh, 0, FVector3f(CabinFront - 2.f, 0.f, Belt + 1.f), FVector3f(3.f, HalfWidth - 8.f, 2.f), FQuat4f::Identity, 0.7f);
		// The wells where the wheels were, dark, and the bare rims sitting on the ground in them, flush with the body's
		// side so they show as rusted steel against the dark, a hub standing out of each.
		const int32 Sides = bNear ? 14 : 8;
		for (const float X : { -128.f, 132.f })
		{
			for (const float Sign : { -1.f, 1.f })
			{
				Mesh.AddTube(1, FVector3f(X, Sign * (HalfWidth - 1.f), 27.f), FVector3f(0.f, Sign, 0.f), 2.2f, 35.f, 35.f, Sides, AsSeen(Grey(0.1f)));
				Mesh.AddTube(0, FVector3f(X, Sign * (HalfWidth - 14.f), 19.f), FVector3f(0.f, Sign, 0.f), 17.f, 19.f, 18.f, Sides, AsSeen(Grey(0.62f)));
				if (bNear)
				{
					Mesh.AddTube(0, FVector3f(X, Sign * (HalfWidth + 2.f), 19.f), FVector3f(0.f, Sign, 0.f), 2.5f, 7.f, 6.f, 10, AsSeen(Grey(0.45f)));
				}
			}
		}
		if (!bNear)
		{
			return;
		}
		// The burnt inside: the seats' backs, the rear bench's back, the dashboard and the wheel.
		const FQuat4f Reclined(FVector3f::RightVector, FMath::DegreesToRadians(-12.f));
		for (const float Sign : { -1.f, 1.f })
		{
			AddFacedBox(Mesh, 1, FVector3f(-4.f, Sign * 38.f, Belt + 16.f), FVector3f(4.f, 20.f, 18.f), Reclined, 0.2f);
		}
		AddFacedBox(Mesh, 1, FVector3f(-100.f, 0.f, Belt + 12.f), FVector3f(4.f, HalfWidth - 18.f, 14.f), Reclined, 0.18f);
		AddFacedBox(Mesh, 1, FVector3f(CabinFront - 14.f, 0.f, Belt + 6.f), FVector3f(10.f, HalfWidth - 12.f, 6.f), FQuat4f::Identity, 0.16f);
		Mesh.AddTube(1, FVector3f(CabinFront - 26.f, 38.f, Belt + 10.f), FVector3f(-0.6f, 0.f, 0.8f).GetSafeNormal(), 2.5f, 17.f, 17.f, 12, AsSeen(Grey(0.14f)));
		// The lamp holes, the grille, the door seams and handles.
		for (const float Sign : { -1.f, 1.f })
		{
			AddFacedBox(Mesh, 1, FVector3f(212.f, Sign * 58.f, 60.f), FVector3f(3.f, 15.f, 7.f), FQuat4f::Identity, 0.1f);
			AddFacedBox(Mesh, 1, FVector3f(-215.f, Sign * 60.f, 66.f), FVector3f(2.f, 14.f, 6.f), FQuat4f::Identity, 0.12f);
			for (const float X : { CabinFront - 2.f, -22.f, CabinBack + 14.f })
			{
				AddFacedBox(Mesh, 1, FVector3f(X, Sign * (HalfWidth + 0.3f), 58.f), FVector3f(0.6f, 0.4f, 31.f), FQuat4f::Identity, 0.2f);
			}
			for (const float X : { CabinFront - 30.f, -60.f })
			{
				AddFacedBox(Mesh, 1, FVector3f(X, Sign * (HalfWidth + 0.8f), Belt - 12.f), FVector3f(8.f, 0.8f, 2.f), FQuat4f::Identity, 0.3f);
			}
		}
		AddFacedBox(Mesh, 1, FVector3f(213.5f, 0.f, 58.f), FVector3f(2.f, 38.f, 8.f), FQuat4f::Identity, 0.12f);
	}

	/** The clutter's meshes, near and far, each with its own simple collision. */
	bool BuildClutterMeshes(IronveilMapArt::FLibrary& Out)
	{
		bool bOk = true;
		auto Save = [&](EMapMesh Kind, const TCHAR* Name, TFunctionRef<void(FIronveilMeshBuilder&, bool)> Build, const TArray<UMaterialInterface*>& Materials, float FarFrom,
			TArray<FBox3f> Solid)
		{
			FIronveilMeshBuilder Near(Materials.Num());
			Build(Near, true);
			FIronveilMeshBuilder Far(Materials.Num());
			Build(Far, false);
			FIronveilMeshCollisionShapes Shapes;
			Shapes.Boxes = MoveTemp(Solid);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), { &Near, &Far }, { 1.f, FarFrom }, Materials, EIronveilMeshCollision::Simple, Shapes);
			UE_LOG(LogIronveilContent, Display, TEXT("Clutter|%s|%d|%d triangles"), Name, Near.NumTriangles(), Far.NumTriangles());
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		};
		Save(EMapMesh::RoundBale, TEXT("SM_BD_RoundBale"), BuildRoundBale, { Out.Surface(EMapSurface::Straw) }, 0.12f,
			{ FBox3f(FVector3f(-74.f, -62.f, 0.f), FVector3f(74.f, 62.f, 150.f)) });
		Save(EMapMesh::Pallet, TEXT("SM_BD_Pallet"), BuildPallet, { Out.Surface(EMapSurface::Wood) }, 0.1f, { FBox3f(FVector3f(-60.f, -50.f, 0.f), FVector3f(60.f, 50.f, 16.f)) });
		Save(EMapMesh::PalletStack, TEXT("SM_BD_PalletStack"), BuildPalletStack, { Out.Surface(EMapSurface::Wood) }, 0.12f,
			{ FBox3f(FVector3f(-62.f, -52.f, 0.f), FVector3f(62.f, 52.f, 97.f)) });
		Save(EMapMesh::Dumpster, TEXT("SM_BD_Dumpster"), BuildDumpster, { Out.Surface(EMapSurface::PaintGreen), Out.Surface(EMapSurface::PaintBlack) }, 0.12f,
			{ FBox3f(FVector3f(-97.f, -62.f, 0.f), FVector3f(97.f, 57.f, 124.f)) });
		// The body and the roof only: between them the empty windows let shots and eyes through.
		Save(EMapMesh::CarWreck, TEXT("SM_BD_CarWreck"), BuildCarWreck, { Out.Surface(EMapSurface::Rust), Out.Surface(EMapSurface::PaintBlack) }, 0.15f,
			{ FBox3f(FVector3f(-216.f, -WreckHalfWidth - 1.f, 0.f), FVector3f(214.f, WreckHalfWidth + 1.f, 92.f)),
			  FBox3f(FVector3f(-74.f, -70.f, WreckRoofLow - 1.f), FVector3f(24.f, 70.f, WreckRoofLow + 6.f)) });
		return bOk;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Vehicles (2026-12-21 look-and-feel audit 1, P0-7): a hatchback, the palace's saloon and a bus, modelled where they
	// had been boxes. Section 0 is the paint (each placement gives its own, through EMapMesh's material override), 1 the
	// dark trim, tyres and wheel arches, 2 the glass, 3 bright metal (rims, lamps, plates, a trim line), 4 the tail lamps.

	/** A car's shape: everything that sets one apart from another. Along the car is X, its front at +X. */
	struct FCarShape
	{
		/** The body's side profile below the windows (along, up), counter-clockwise from the rear's foot. */
		TArray<FProfilePoint> Body;
		/** A point the whole body profile can be seen from, to fill its flat sides from. */
		FVector2f BodyMiddle = FVector2f(0.f, 55.f);
		/**
		 * The glasshouse's side outline (along, up), counter-clockwise: the foot of the rear glass, the foot of the
		 * windscreen, the windscreen's top, the rear glass's top. Convex.
		 */
		TArray<FVector2f> Glass;
		float HalfWidth = 85.f;
		/** How far the glass stands in from the body's sides. */
		float GlassInset = 8.f;
		/** The roof panel over the glass, from Back to Front along the car, its underside at Low. */
		float RoofBack = 0.f;
		float RoofFront = 0.f;
		float RoofLow = 140.f;
		/** The upright pillars between the side windows, and the door seams, along the car. */
		TArray<float> Pillars;
		TArray<float> Seams;
		TArray<float> Axles;
		float WheelRadius = 30.f;
		float WheelWidth = 19.f;
		/** The front and back faces at the lamps' height (along the car), and that height. */
		float Nose = 200.f;
		float Tail = -197.f;
		float LampZ = 62.f;
		/** The front and back faces at the bumpers' height (36 cm). */
		float BumperNose = 200.f;
		float BumperTail = -197.f;
	};

	/** The paint's shade: darker low down and under the sills, as OutdoorShade gives. */
	FLinearColor CarPaintShade(const FVector3f& Position, const FVector3f& Normal)
	{
		return OutdoorShade(FVector3f(0.f, 0.f, Position.Z), Normal, 0.96f);
	}

	FLinearColor ClearShade(const FVector3f& /*Position*/, const FVector3f& /*Normal*/)
	{
		return FLinearColor::White;
	}

	/** A wheel at X on the side Sign: the arch's dark well round it, the tyre standing just proud, its rim and hub. */
	void AddCarWheel(FIronveilMeshBuilder& Mesh, bool bNear, float X, float Sign, float HalfWidth, float Radius, float Width)
	{
		const int32 Sides = bNear ? 18 : 10;
		const FVector3f Out(0.f, Sign, 0.f);
		Mesh.AddTube(1, FVector3f(X, Sign * (HalfWidth - 0.2f), Radius), Out, 0.8f, Radius + 5.f, Radius + 5.f, Sides, AsSeen(Grey(0.12f)));
		Mesh.AddTube(1, FVector3f(X, Sign * (HalfWidth + 2.f - Width), Radius), Out, Width, Radius, Radius, Sides, AsSeen(Grey(0.22f)));
		Mesh.AddTube(3, FVector3f(X, Sign * (HalfWidth + 2.f), Radius), Out, 0.8f, Radius * 0.6f, Radius * 0.56f, Sides, AsSeen(Grey(0.8f)));
		if (bNear)
		{
			Mesh.AddTube(1, FVector3f(X, Sign * (HalfWidth + 2.6f), Radius), Out, 1.2f, Radius * 0.18f, Radius * 0.14f, 10, AsSeen(Grey(0.35f)));
		}
	}

	/**
	 * A car from its shape: the body extruded across its width, the glasshouse a little narrower on it, the roof panel
	 * and pillars over the glass, the wheels, lamps, grille, bumpers and plates; near, the mirrors, door seams and handles.
	 */
	void AddCar(FIronveilMeshBuilder& Mesh, bool bNear, const FCarShape& Car)
	{
		// The profiles run along the extrusion's Y: turned so they run along the car's X, the extrusion across its width.
		const FQuat4f Along(FVector3f::UpVector, -UE_HALF_PI);
		FIronveilMeshBuilder Body(5);
		AddExtrusion(Body, 0, Car.Body, CarPaintShade);
		AddExtrusionEnds(Body, 0, OutlineOf(Car.Body), Car.BodyMiddle, 0.5f, CarPaintShade);
		Mesh.Append(Body, FTransform3f(Along, FVector3f::ZeroVector, FVector3f(Car.HalfWidth / 50.f, 1.f, 1.f)));

		TArray<FProfilePoint> GlassProfile;
		FVector2f GlassMiddle = FVector2f::ZeroVector;
		for (const FVector2f& Point : Car.Glass)
		{
			GlassProfile.Add({ Point });
			GlassMiddle += Point / static_cast<float>(Car.Glass.Num());
		}
		const float GlassHalf = Car.HalfWidth - Car.GlassInset;
		FIronveilMeshBuilder Glass(5);
		AddExtrusion(Glass, 2, GlassProfile, ClearShade);
		AddExtrusionEnds(Glass, 2, Car.Glass, GlassMiddle, 0.5f, ClearShade);
		Mesh.Append(Glass, FTransform3f(Along, FVector3f::ZeroVector, FVector3f(GlassHalf / 50.f, 1.f, 1.f)));

		AddSoftBox(Mesh, 0, FVector3f((Car.RoofBack + Car.RoofFront) * 0.5f, 0.f, Car.RoofLow + 3.f), FVector3f((Car.RoofFront - Car.RoofBack) * 0.5f + 2.f, GlassHalf + 1.f, 3.f),
			2.5f, FQuat4f::Identity, CarPaintShade, 0.6f, bNear ? 2 : 1);
		const float PillarY = GlassHalf + 1.5f;
		const FVector2f& RearFoot = Car.Glass[0];
		const FVector2f& FrontFoot = Car.Glass[1];
		for (const float Sign : { -1.f, 1.f })
		{
			// The windscreen's edge and the rear glass's (the outline's two sloping sides) in the paint, the pillars between
			// the side windows black.
			AddBar(Mesh, 0, FVector3f(FrontFoot.X, Sign * PillarY, FrontFoot.Y), FVector3f(Car.Glass[2].X, Sign * PillarY, Car.Glass[2].Y), 2.f, 4.5f, 0.9f);
			AddBar(Mesh, 0, FVector3f(Car.Glass[3].X, Sign * PillarY, Car.Glass[3].Y), FVector3f(RearFoot.X, Sign * PillarY, RearFoot.Y), 2.f, 9.f, 0.9f);
			for (const float X : Car.Pillars)
			{
				const float Foot = FMath::Lerp(RearFoot.Y, FrontFoot.Y, (X - RearFoot.X) / (FrontFoot.X - RearFoot.X));
				AddFacedBox(Mesh, 1, FVector3f(X, Sign * PillarY, (Foot + Car.RoofLow) * 0.5f), FVector3f(4.5f, 2.f, (Car.RoofLow - Foot) * 0.5f), FQuat4f::Identity, 0.3f);
			}
			for (const float X : Car.Axles)
			{
				AddCarWheel(Mesh, bNear, X, Sign, Car.HalfWidth, Car.WheelRadius, Car.WheelWidth);
			}
			AddFacedBox(Mesh, 3, FVector3f(Car.Nose, Sign * (Car.HalfWidth - 24.f), Car.LampZ), FVector3f(2.5f, 15.f, 6.f), FQuat4f::Identity, 0.95f);
			AddFacedBox(Mesh, 4, FVector3f(Car.Tail, Sign * (Car.HalfWidth - 18.f), Car.LampZ + 6.f), FVector3f(2.5f, 13.f, 7.f), FQuat4f::Identity, 0.9f);
			if (!bNear)
			{
				continue;
			}
			// A mirror at the windscreen's foot, a black seal along the windows' sill, the door seams and handles.
			AddFacedBox(Mesh, 0, FVector3f(FrontFoot.X - 8.f, Sign * (Car.HalfWidth + 5.f), FrontFoot.Y + 9.f), FVector3f(5.f, 7.f, 5.f), FQuat4f::Identity, 0.9f);
			AddBar(Mesh, 1, FVector3f(RearFoot.X, Sign * (GlassHalf + 0.6f), RearFoot.Y + 1.f), FVector3f(FrontFoot.X, Sign * (GlassHalf + 0.6f), FrontFoot.Y + 1.f), 1.f, 1.5f, 0.25f);
			for (const float X : Car.Seams)
			{
				AddFacedBox(Mesh, 1, FVector3f(X, Sign * (Car.HalfWidth + 0.3f), (FrontFoot.Y + 30.f) * 0.5f), FVector3f(0.6f, 0.4f, (FrontFoot.Y - 30.f) * 0.5f), FQuat4f::Identity, 0.2f);
			}
			for (int32 Index = 0; Index + 1 < Car.Seams.Num(); ++Index)
			{
				AddFacedBox(Mesh, 3, FVector3f(Car.Seams[Index] - 18.f, Sign * (Car.HalfWidth + 0.8f), FrontFoot.Y - 12.f), FVector3f(7.f, 0.8f, 1.8f), FQuat4f::Identity, 0.7f);
			}
		}
		// The grille; front and back, a dark rubbing strip along the bumper and a plate over it.
		AddFacedBox(Mesh, 1, FVector3f(Car.Nose, 0.f, Car.LampZ - 2.f), FVector3f(2.5f, Car.HalfWidth - 46.f, 6.f), FQuat4f::Identity, 0.25f);
		for (const float End : { Car.BumperNose, Car.BumperTail })
		{
			AddFacedBox(Mesh, 1, FVector3f(End, 0.f, 36.f), FVector3f(3.f, Car.HalfWidth - 8.f, 5.f), FQuat4f::Identity, 0.3f);
			AddFacedBox(Mesh, 3, FVector3f(End + FMath::Sign(End) * 1.f, 0.f, 49.f), FVector3f(2.5f, 25.f, 6.f), FQuat4f::Identity, 0.9f);
		}
	}

	/** The hatchback's shape: 4 m long, 1.7 m wide and 1.46 m high, a steep tailgate, five doors. */
	FCarShape HatchbackShape()
	{
		FCarShape Car;
		Car.Body = { { { -192.f, 22.f } }, { { 192.f, 22.f } }, { { 199.f, 30.f }, 0.5f, true }, { { 202.f, 48.f }, 0.5f, true }, { { 198.f, 64.f }, 0.5f, true },
			{ { 184.f, 74.f }, 0.5f, true }, { { 130.f, 82.f }, 0.5f, true }, { { 66.f, 88.f } }, { { -182.f, 92.f } }, { { -194.f, 82.f }, 0.5f, true },
			{ { -198.f, 58.f }, 0.5f, true }, { { -197.f, 34.f }, 0.5f, true } };
		Car.Glass = { FVector2f(-182.f, 92.f), FVector2f(66.f, 88.f), FVector2f(6.f, 138.f), FVector2f(-150.f, 140.f) };
		Car.HalfWidth = 85.f;
		Car.RoofBack = -152.f;
		Car.RoofFront = 8.f;
		Car.RoofLow = 140.f;
		Car.Pillars = { -44.f };
		Car.Seams = { 62.f, -44.f, -138.f };
		Car.Axles = { 126.f, -128.f };
		Car.WheelRadius = 30.f;
		Car.WheelWidth = 19.f;
		Car.Nose = 199.f;
		Car.Tail = -196.f;
		Car.LampZ = 64.f;
		Car.BumperNose = 200.f;
		Car.BumperTail = -197.f;
		return Car;
	}

	/** The palace's long saloon: 5.2 m long, a boot behind the cabin, the driver's door left swung open. */
	FCarShape SaloonShape()
	{
		FCarShape Car;
		Car.Body = { { { -252.f, 24.f } }, { { 252.f, 24.f } }, { { 259.f, 34.f }, 0.5f, true }, { { 262.f, 52.f }, 0.5f, true }, { { 257.f, 68.f }, 0.5f, true },
			{ { 240.f, 77.f }, 0.5f, true }, { { 170.f, 84.f }, 0.5f, true }, { { 92.f, 90.f } }, { { -128.f, 92.f } }, { { -170.f, 94.f }, 0.5f, true },
			{ { -236.f, 92.f }, 0.5f, true }, { { -256.f, 82.f }, 0.5f, true }, { { -260.f, 56.f }, 0.5f, true }, { { -257.f, 36.f }, 0.5f, true } };
		Car.Glass = { FVector2f(-128.f, 92.f), FVector2f(92.f, 90.f), FVector2f(28.f, 140.f), FVector2f(-84.f, 141.f) };
		Car.HalfWidth = 93.f;
		Car.RoofBack = -86.f;
		Car.RoofFront = 30.f;
		Car.RoofLow = 141.f;
		Car.Pillars = { -28.f };
		Car.Seams = { 90.f, -28.f, -126.f };
		Car.Axles = { 168.f, -165.f };
		Car.WheelRadius = 33.f;
		Car.WheelWidth = 22.f;
		Car.Nose = 257.f;
		Car.Tail = -257.f;
		Car.LampZ = 66.f;
		Car.BumperNose = 260.f;
		Car.BumperTail = -257.f;
		return Car;
	}

	void BuildHatchback(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		AddCar(Mesh, bNear, HatchbackShape());
	}

	/** The saloon, its driver's door (on +Y, hinged at the front) swung 40 degrees open over a dark doorway. */
	void BuildSaloon(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const FCarShape Car = SaloonShape();
		AddCar(Mesh, bNear, Car);
		const FVector3f Hinge(88.f, Car.HalfWidth, 0.f);
		const float Swing = FMath::DegreesToRadians(40.f);
		const FVector3f Back(-FMath::Cos(Swing), FMath::Sin(Swing), 0.f);
		const FQuat4f Turn(FVector3f::UpVector, UE_PI - Swing);
		AddFacedBox(Mesh, 1, FVector3f(30.f, Car.HalfWidth + 0.5f, 58.f), FVector3f(57.f, 0.5f, 30.f), FQuat4f::Identity, 0.15f);
		AddFacedBox(Mesh, 0, Hinge + Back * 58.f + FVector3f(0.f, 0.f, 58.f), FVector3f(57.f, 2.5f, 33.f), Turn, 0.92f);
		AddFacedBox(Mesh, 2, Hinge + Back * 52.f + FVector3f(0.f, 0.f, 112.f), FVector3f(48.f, 1.2f, 20.f), Turn, 1.f);
		AddFacedBox(Mesh, 0, Hinge + Back * 54.f + FVector3f(0.f, 0.f, 133.f), FVector3f(52.f, 2.f, 2.f), Turn, 0.9f);
	}

	/** The bus's half width and length (cm): 2.5 by 11.2 m, 3 m to the roof. */
	constexpr float BusHalfWidth = 125.f;
	constexpr float BusHalfLength = 557.f;

	/**
	 * A town bus left where it broke down (EMapMesh::Bus): a slab-sided body with rounded corners, a band of side windows
	 * (two of them gone, dark), the door at the front on -Y, a raked windscreen under a destination board, a rear
	 * window, dual rear wheels, bumpers, lamps, a bright trim line along each side and a pod on the roof.
	 */
	void BuildBus(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		constexpr float HalfWidth = BusHalfWidth;
		const FProfilePoint Body[] = { { { -548.f, 30.f } }, { { 548.f, 30.f } }, { { 554.f, 40.f }, 0.5f, true }, { { 557.f, 60.f } }, { { 557.f, 250.f } },
			{ { 553.f, 280.f }, 0.5f, true }, { { 540.f, 296.f }, 0.5f, true }, { { 520.f, 300.f } }, { { -520.f, 300.f } }, { { -542.f, 296.f }, 0.5f, true },
			{ { -554.f, 280.f }, 0.5f, true }, { { -557.f, 250.f } }, { { -557.f, 60.f } }, { { -554.f, 40.f }, 0.5f, true } };
		FIronveilMeshBuilder Side(5);
		AddExtrusion(Side, 0, Body, CarPaintShade);
		AddExtrusionEnds(Side, 0, OutlineOf(Body), FVector2f(0.f, 160.f), 0.5f, CarPaintShade);
		Mesh.Append(Side, FTransform3f(FQuat4f(FVector3f::UpVector, -UE_HALF_PI), FVector3f::ZeroVector, FVector3f(HalfWidth / 50.f, 1.f, 1.f)));

		for (const float Sign : { -1.f, 1.f })
		{
			// Nine panes a side, 94 cm wide, two of them broken out.
			for (int32 Pane = 0; Pane < 9; ++Pane)
			{
				const bool bGone = (Pane == 3 && Sign > 0.f) || (Pane == 6 && Sign < 0.f);
				AddFacedBox(Mesh, bGone ? 1 : 2, FVector3f(-470.f + Pane * 106.f, Sign * (HalfWidth + 0.6f), 217.f), FVector3f(47.f, 0.8f, 45.f), FQuat4f::Identity, bGone ? 0.08f : 1.f);
			}
			AddFacedBox(Mesh, 3, FVector3f(-46.f, Sign * (HalfWidth + 0.4f), 160.f), FVector3f(502.f, 0.5f, 3.f), FQuat4f::Identity, 0.9f);
			AddFacedBox(Mesh, 1, FVector3f(0.f, Sign * (HalfWidth + 0.4f), 40.f), FVector3f(548.f, 0.6f, 9.f), FQuat4f::Identity, 0.25f);
			AddCarWheel(Mesh, bNear, 380.f, Sign, HalfWidth, 50.f, 28.f);
			AddCarWheel(Mesh, bNear, -250.f, Sign, HalfWidth, 50.f, 28.f);
			// The rear axle's inner wheels, just inside the outer ones.
			Mesh.AddTube(1, FVector3f(-250.f, Sign * (HalfWidth - 56.f), 50.f), FVector3f(0.f, Sign, 0.f), 26.f, 49.f, 49.f, bNear ? 18 : 10, AsSeen(Grey(0.2f)));
			AddFacedBox(Mesh, 3, FVector3f(BusHalfLength + 1.f, Sign * 92.f, 82.f), FVector3f(1.5f, 18.f, 10.f), FQuat4f::Identity, 0.95f);
			AddFacedBox(Mesh, 4, FVector3f(-BusHalfLength - 1.f, Sign * 106.f, 100.f), FVector3f(1.5f, 9.f, 22.f), FQuat4f::Identity, 0.9f);
		}
		// The door: a dark leaf with its glass above, at the front of the -Y side.
		AddFacedBox(Mesh, 1, FVector3f(505.f, -(HalfWidth + 0.7f), 150.f), FVector3f(36.f, 0.7f, 114.f), FQuat4f::Identity, 0.2f);
		AddFacedBox(Mesh, 2, FVector3f(505.f, -(HalfWidth + 1.2f), 198.f), FVector3f(28.f, 0.6f, 56.f), FQuat4f::Identity, 1.f);
		// The windscreen and the destination board over it, the rear window, the bumpers.
		AddFacedBox(Mesh, 2, FVector3f(BusHalfLength + 0.6f, 0.f, 200.f), FVector3f(0.8f, 112.f, 56.f), FQuat4f::Identity, 1.f);
		AddFacedBox(Mesh, 1, FVector3f(BusHalfLength - 1.5f, 0.f, 272.f), FVector3f(2.5f, 85.f, 11.f), FQuat4f::Identity, 0.12f);
		AddFacedBox(Mesh, 2, FVector3f(-BusHalfLength - 0.6f, 0.f, 228.f), FVector3f(0.8f, 100.f, 34.f), FQuat4f::Identity, 1.f);
		for (const float End : { BusHalfLength + 2.f, -BusHalfLength - 2.f })
		{
			AddFacedBox(Mesh, 1, FVector3f(End, 0.f, 48.f), FVector3f(5.f, HalfWidth - 2.f, 14.f), FQuat4f::Identity, 0.25f);
		}
		AddFacedBox(Mesh, 0, FVector3f(-60.f, 0.f, 310.f), FVector3f(130.f, 82.f, 10.f), FQuat4f::Identity, 0.9f);
	}

	/** The vehicles' meshes, near and far, each with its own simple collision. */
	bool BuildVehicleMeshes(IronveilMapArt::FLibrary& Out)
	{
		bool bOk = true;
		const TArray<UMaterialInterface*> Materials = { Out.Surface(EMapSurface::CarRed), Out.Surface(EMapSurface::PaintBlack), Out.Surface(EMapSurface::Window),
			Out.Surface(EMapSurface::Metal), Out.Surface(EMapSurface::CanvasRed) };
		auto Save = [&](EMapMesh Kind, const TCHAR* Name, TFunctionRef<void(FIronveilMeshBuilder&, bool)> Build, float FarFrom, TArray<FBox3f> Solid)
		{
			FIronveilMeshBuilder Near(Materials.Num());
			Build(Near, true);
			FIronveilMeshBuilder Far(Materials.Num());
			Build(Far, false);
			FIronveilMeshCollisionShapes Shapes;
			Shapes.Boxes = MoveTemp(Solid);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), { &Near, &Far }, { 1.f, FarFrom }, Materials, EIronveilMeshCollision::Simple, Shapes);
			UE_LOG(LogIronveilContent, Display, TEXT("Vehicle|%s|%d|%d triangles"), Name, Near.NumTriangles(), Far.NumTriangles());
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		};
		// The body to the windows' sill, and the glasshouse over it: solid cover, as glass in this game stops shots.
		const FCarShape Hatch = HatchbackShape();
		Save(EMapMesh::Hatchback, TEXT("SM_BD_Hatchback"), BuildHatchback, 0.15f,
			{ FBox3f(FVector3f(-198.f, -Hatch.HalfWidth - 2.f, 0.f), FVector3f(202.f, Hatch.HalfWidth + 2.f, 90.f)),
			  FBox3f(FVector3f(-180.f, -Hatch.HalfWidth + 8.f, 88.f), FVector3f(60.f, Hatch.HalfWidth - 8.f, 145.f)) });
		const FCarShape Saloon = SaloonShape();
		Save(EMapMesh::Saloon, TEXT("SM_BD_Saloon"), BuildSaloon, 0.15f,
			{ FBox3f(FVector3f(-260.f, -Saloon.HalfWidth - 2.f, 0.f), FVector3f(262.f, Saloon.HalfWidth + 2.f, 92.f)),
			  FBox3f(FVector3f(-126.f, -Saloon.HalfWidth + 8.f, 90.f), FVector3f(86.f, Saloon.HalfWidth - 8.f, 146.f)) });
		Save(EMapMesh::Bus, TEXT("SM_BD_Bus"), BuildBus, 0.12f,
			{ FBox3f(FVector3f(-BusHalfLength - 7.f, -BusHalfWidth - 3.f, 0.f), FVector3f(BusHalfLength + 7.f, BusHalfWidth + 3.f, 320.f)) });
		return bOk;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Quarry and hilltop pieces (2026-12-21 look-and-feel audit 1, P0-7): a gravel heap and a satellite dish, modelled
	// where they had been stacked discs and a squashed sphere.

	/**
	 * A heap of tipped gravel (EMapMesh::GravelHeap), 1 m round its foot and GravelHeapHeight high: its flanks at gravel's angle
	 * of repose (about 33 degrees), a rounded crest, a toe slumping out onto the ground, and lumps and gullies down the
	 * flanks where loads were tipped, so no two sides look alike. Darker at the toe and on the shaded side.
	 */
	void BuildGravelHeap(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const FVector2f Points[] = { { 104.f, -6.f }, { 98.f, 1.f }, { 84.f, 10.f }, { 64.f, 23.f }, { 44.f, 36.f }, { 26.f, 47.f }, { 13.f, 53.f }, { 4.f, 56.f },
			{ 0.f, IronveilMapProps::GravelHeapHeight } };
		const TArray<FVector2f> Profile = SmoothOutline(Points, bNear ? 3 : 1);
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Profile, bNear ? 32 : 12,
			[](const FVector3f& Position, const FVector3f& Normal)
			{
				const float Toe = FMath::Lerp(0.74f, 1.f, FMath::SmoothStep(-6.f, 16.f, Position.Z));
				return AsSeen(Grey(Toe * FMath::Lerp(0.84f, 1.f, FMath::SmoothStep(-0.2f, 0.7f, Normal.Z))));
			},
			[](const FVector3f& Direction, float Height, float Radius)
			{
				const float Lumps = Fbm3(FVector3f(Direction.X * 1.8f + 3.f, Direction.Y * 1.8f + 3.f, Height / 22.f), 3, 711) - 0.5f;
				return FMath::Max(0.f, Radius * (1.f + 0.2f * Lumps));
			});
	}

	/** The dish's radius and depth (cm): 5.6 m across, a paraboloid 0.18 of that deep. */
	constexpr float DishRadius = 280.f;
	constexpr float DishDepth = 100.f;

	/**
	 * A ground station's satellite dish (EMapMesh::Dish), opening up +Z from its vertex at the origin: a paraboloid shell
	 * 4 cm thick with a rolled lip round its rim, three struts holding the feed horn at the focus, twelve ribs and a ring
	 * girder across its back, and a hub behind it reaching 60 cm back down -Z to its mount. Section 0 the white shell, 1
	 * the steel struts, ribs and hub, 2 the dark feed.
	 */
	void BuildDish(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		const int32 Rings = bNear ? 12 : 5;
		const int32 Sides = bNear ? 40 : 16;
		constexpr float Thick = 4.f;
		TArray<FVector2f> Front;
		TArray<FVector2f> Back;
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
		{
			const float R = DishRadius * Ring / Rings;
			const float Z = DishDepth * FMath::Square(R / DishRadius);
			Back.Add(FVector2f(R, Z - Thick));
			Front.Insert(FVector2f(R, Z), 0);
		}
		const auto Shell = [](const FVector3f& /*Position*/, const FVector3f& Normal) { return AsSeen(Grey(FMath::Lerp(0.8f, 0.94f, FMath::SmoothStep(-0.5f, 0.5f, Normal.Z)))); };
		const auto AsDrawn = [](const FVector3f& /*Direction*/, float /*Height*/, float Radius) { return Radius; };
		// The concave face runs from the rim in to the middle, so its faces look up into the bowl; the back runs outward.
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Front, Sides, Shell, AsDrawn);
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Back, Sides, Shell, AsDrawn);
		const FVector2f Lip[] = { { DishRadius, DishDepth - Thick - 1.f }, { DishRadius + 3.f, DishDepth - Thick }, { DishRadius + 3.f, DishDepth + 1.f },
			{ DishRadius - 0.5f, DishDepth + 1.5f } };
		AddLathe(Mesh, 0, FVector3f::ZeroVector, Lip, Sides, Shell, AsDrawn);
		const FVector3f Focus(0.f, 0.f, DishRadius * DishRadius / (4.f * DishDepth));
		for (int32 Arm = 0; Arm < 3; ++Arm)
		{
			const float Angle = 2.f * PI * (Arm + 0.25f) / 3.f;
			const FVector3f Rim(DishRadius * 0.96f * FMath::Cos(Angle), DishRadius * 0.96f * FMath::Sin(Angle), DishDepth * 0.92f);
			AddBar(Mesh, 1, Rim, Focus, 2.5f, 2.5f, 0.75f);
		}
		// The feed horn at the focus, flaring back toward the dish.
		Mesh.AddTube(2, Focus + FVector3f(0.f, 0.f, 15.f), -FVector3f::UpVector, 45.f, 9.f, 14.f, bNear ? 12 : 6, AsSeen(Grey(0.3f)));
		// The hub behind the shell, on which it turns.
		Mesh.AddTube(1, FVector3f(0.f, 0.f, -60.f), FVector3f::UpVector, 58.f, 26.f, 40.f, bNear ? 16 : 8, AsSeen(Grey(0.6f)));
		// Ribs down the back from the hub to the rim and a ring girder between them part way out: what holds a dish's
		// shape, and what shows from behind it (a bare shell from behind reads as an egg).
		constexpr int32 Ribs = 12;
		const int32 Pieces = bNear ? 4 : 2;
		const auto OnBack = [Thick](float Radius, float Angle)
		{
			return FVector3f(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), DishDepth * FMath::Square(Radius / DishRadius) - Thick - 6.f);
		};
		constexpr float RingRadius = DishRadius * 0.6f;
		for (int32 Rib = 0; Rib < Ribs; ++Rib)
		{
			const float Angle = 2.f * PI * Rib / Ribs;
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				const float From = FMath::Lerp(36.f, DishRadius - 6.f, static_cast<float>(Piece) / Pieces);
				const float To = FMath::Lerp(36.f, DishRadius - 6.f, static_cast<float>(Piece + 1) / Pieces);
				AddBar(Mesh, 1, OnBack(From, Angle), OnBack(To, Angle), 3.f, 6.f, 0.7f);
			}
			AddBar(Mesh, 1, OnBack(RingRadius, Angle), OnBack(RingRadius, 2.f * PI * (Rib + 1) / Ribs), 2.5f, 5.f, 0.7f);
		}
	}

	/**
	 * The stone crusher's hopper (EMapMesh::Hopper): a funnel of 8 cm plate, IronveilMapProps::HopperMouth square at its mouth
	 * on the origin and HopperRim at its rim HopperRise up, darker inside; a steel angle round the rim and two stiffeners
	 * down each face outside. Section 0 the plate, 1 the steel.
	 */
	void BuildHopper(FIronveilMeshBuilder& Mesh, bool bNear)
	{
		using IronveilMapProps::HopperMouth;
		using IronveilMapProps::HopperRim;
		using IronveilMapProps::HopperRise;
		constexpr float Thick = 8.f;
		// Across a face's plate: out from the middle (radial), and up; its outer side looks out and down.
		const FVector2f Slope = FVector2f(HopperRim - HopperMouth, HopperRise).GetSafeNormal();
		for (int32 Face = 0; Face < 4; ++Face)
		{
			const float Angle = Face * UE_HALF_PI;
			const FVector3f Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector3f Along(-Out.Y, Out.X, 0.f);
			const FVector3f Normal = Out * Slope.Y - FVector3f::UpVector * Slope.X;
			const auto Corner = [&](float Half, float Z, float Side) { return Out * Half + Along * (Half * Side) + FVector3f(0.f, 0.f, Z); };
			const auto Quad = [&](const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D, const FVector3f& Facing, float Tone)
			{
				const FLinearColor Shade = AsSeen(Grey(Tone));
				Mesh.AddQuad(0, Mesh.AddVertex(A, Facing, Shade), Mesh.AddVertex(B, Facing, Shade), Mesh.AddVertex(C, Facing, Shade), Mesh.AddVertex(D, Facing, Shade), Facing);
			};
			const float InMouth = HopperMouth - Thick;
			const float InRim = HopperRim - Thick;
			Quad(Corner(HopperMouth, 0.f, -1.f), Corner(HopperMouth, 0.f, 1.f), Corner(HopperRim, HopperRise, 1.f), Corner(HopperRim, HopperRise, -1.f), Normal, 0.9f);
			Quad(Corner(InMouth, 0.f, -1.f), Corner(InMouth, 0.f, 1.f), Corner(InRim, HopperRise, 1.f), Corner(InRim, HopperRise, -1.f), -Normal, 0.6f);
			Quad(Corner(HopperRim, HopperRise, -1.f), Corner(HopperRim, HopperRise, 1.f), Corner(InRim, HopperRise, 1.f), Corner(InRim, HopperRise, -1.f), FVector3f::UpVector, 0.85f);
			Quad(Corner(HopperMouth, 0.f, -1.f), Corner(HopperMouth, 0.f, 1.f), Corner(InMouth, 0.f, 1.f), Corner(InMouth, 0.f, -1.f), -FVector3f::UpVector, 0.5f);
			Mesh.AddBox(1, Out * (HopperRim + 5.f) + FVector3f(0.f, 0.f, HopperRise - 8.f), FVector3f(5.f, HopperRim + 10.f, 8.f), FQuat4f(FVector3f::UpVector, Angle),
				AsSeen(Grey(0.7f)));
			if (bNear)
			{
				const float StiffenerTop = HopperMouth + (HopperRim - HopperMouth) * (HopperRise - 16.f) / HopperRise;
				for (const float Side : { -0.45f, 0.45f })
				{
					AddBar(Mesh, 1, Corner(HopperMouth, 0.f, Side) + Normal * 3.f, Corner(StiffenerTop, HopperRise - 16.f, Side) + Normal * 3.f, 4.f, 3.f, 0.7f);
				}
			}
		}
	}

	/** The quarry's and hilltop's pieces, near and far; both are climbed or stood under, so their own triangles collide. */
	bool BuildQuarryAndHilltopMeshes(IronveilMapArt::FLibrary& Out)
	{
		bool bOk = true;
		auto Save = [&](EMapMesh Kind, const TCHAR* Name, TFunctionRef<void(FIronveilMeshBuilder&, bool)> Build, const TArray<UMaterialInterface*>& Materials, float FarFrom)
		{
			FIronveilMeshBuilder Near(Materials.Num());
			Build(Near, true);
			FIronveilMeshBuilder Far(Materials.Num());
			Build(Far, false);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), { &Near, &Far }, { 1.f, FarFrom }, Materials, EIronveilMeshCollision::Exact);
			UE_LOG(LogIronveilContent, Display, TEXT("Quarry and hilltop|%s|%d|%d triangles"), Name, Near.NumTriangles(), Far.NumTriangles());
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		};
		Save(EMapMesh::GravelHeap, TEXT("SM_BD_GravelHeap"), BuildGravelHeap, { Out.Surface(EMapSurface::Gravel) }, 0.1f);
		Save(EMapMesh::Dish, TEXT("SM_BD_Dish"), BuildDish, { Out.Surface(EMapSurface::PaintWhite), Out.Surface(EMapSurface::Metal), Out.Surface(EMapSurface::PaintBlack) }, 0.12f);
		Save(EMapMesh::Hopper, TEXT("SM_BD_Hopper"), BuildHopper, { Out.Surface(EMapSurface::Rust), Out.Surface(EMapSurface::RustDark) }, 0.1f);
		return bOk;
	}

	/** The roofs' and walls' parts, each near and far (the far one plainer), none of them colliding: the deck or wall under each does. */
	bool BuildRoofParts(IronveilMapArt::FLibrary& Out)
	{
		using namespace IronveilMapProps;
		bool bOk = true;
		auto Save = [&](EMapMesh Kind, const TCHAR* Name, TFunctionRef<void(FIronveilMeshBuilder&, bool)> Build, const TArray<UMaterialInterface*>& Materials, float FarFrom)
		{
			FIronveilMeshBuilder Near(Materials.Num());
			Build(Near, true);
			FIronveilMeshBuilder Far(Materials.Num());
			Build(Far, false);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(Name), { &Near, &Far }, { 1.f, FarFrom }, Materials, EIronveilMeshCollision::None);
			Out.Meshes[static_cast<int32>(Kind)] = Mesh;
			bOk &= Mesh != nullptr;
		};
		Save(EMapMesh::RoofCourseTile, TEXT("SM_BD_RoofCourseTile"), [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildRoofCourse(Mesh, TileGauge, TileLip, bNear); }, { Out.TileCourses }, 0.25f);
		Save(EMapMesh::RoofCourseSlate, TEXT("SM_BD_RoofCourseSlate"), [](FIronveilMeshBuilder& Mesh, bool bNear) { BuildRoofCourse(Mesh, SlateGauge, SlateLip, bNear); }, { Out.SlateCourses },
			0.25f);
		Save(EMapMesh::RidgeTile, TEXT("SM_BD_RidgeTile"), BuildRidge, { Out.ClayRidge }, 0.2f);
		Save(EMapMesh::RidgeSlate, TEXT("SM_BD_RidgeSlate"), BuildRidge, { Out.SlateRidge }, 0.2f);
		Save(EMapMesh::Gutter, TEXT("SM_BD_Gutter"), BuildGutter, { Out.Surface(EMapSurface::PaintWhite) }, 0.2f);
		{
			// Three meshes: a hundred and more sheets stand in one view.
			FIronveilMeshBuilder Sheets[] = { FIronveilMeshBuilder(1), FIronveilMeshBuilder(1), FIronveilMeshBuilder(1) };
			BuildTinSheet(Sheets[0], true);
			BuildTinSheet(Sheets[1], false);
			BuildFlatTinSheet(Sheets[2]);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(MeshPath(TEXT("SM_BD_TinSheet")), { &Sheets[0], &Sheets[1], &Sheets[2] }, { 1.f, 0.3f, 0.06f },
				{ Out.TinSheets.FindRef(EMapSurface::TinGrey) }, EIronveilMeshCollision::None);
			Out.Meshes[static_cast<int32>(EMapMesh::TinSheet)] = Mesh;
			bOk &= Mesh != nullptr;
		}
		Save(EMapMesh::TinRidge, TEXT("SM_BD_TinRidge"), BuildTinRidge, { Out.TinSheets.FindRef(EMapSurface::TinGrey) }, 0.2f);
		Save(EMapMesh::Coping, TEXT("SM_BD_Coping"), [](FIronveilMeshBuilder& Mesh, bool) { BuildCoping(Mesh); }, { Out.Surface(EMapSurface::Trim) }, 0.1f);
		Save(EMapMesh::Cornice, TEXT("SM_BD_Cornice"), [](FIronveilMeshBuilder& Mesh, bool) { BuildCornice(Mesh); }, { Out.Surface(EMapSurface::Trim) }, 0.1f);
		Save(EMapMesh::ChimneyTop, TEXT("SM_BD_ChimneyTop"), BuildChimneyTop,
			{ Out.Surface(EMapSurface::BrickRed), Out.Surface(EMapSurface::Concrete), Out.Surface(EMapSurface::PlasterTerracotta) }, 0.15f);
		return bOk;
	}
}

bool IronveilMapProps::Build(IronveilMapArt::FLibrary& Out)
{
	using namespace IronveilMapPropsDetail;
	bool bOk = true;
	bOk &= BuildStrawStacks(Out);
	bOk &= BuildFieldBunds(Out);
	bOk &= BuildRocks(Out);
	bOk &= BuildFurniture(Out);
	bOk &= BuildSandbags(Out);
	bOk &= BuildHandPumpMesh(Out);
	bOk &= BuildRoofParts(Out);
	bOk &= BuildBrickEdgingMesh(Out);
	bOk &= BuildGeneratorMesh(Out);
	bOk &= BuildBollardMesh(Out);
	bOk &= BuildLitterBinMesh(Out);
	bOk &= BuildPlasticChairMesh(Out);
	bOk &= BuildPlasticTableMesh(Out);
	bOk &= BuildClutterMeshes(Out);
	bOk &= BuildVehicleMeshes(Out);
	bOk &= BuildQuarryAndHilltopMeshes(Out);
	return bOk;
}
