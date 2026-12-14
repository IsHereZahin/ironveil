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
}

bool IronveilMapProps::Build(IronveilMapArt::FLibrary& Out)
{
	using namespace IronveilMapPropsDetail;
	bool bOk = true;
	bOk &= BuildStrawStacks(Out);
	bOk &= BuildFieldBunds(Out);
	bOk &= BuildRocks(Out);
	return bOk;
}
