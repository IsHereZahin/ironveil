#include "IronveilMapRuin.h"

#include "IronveilMapArt.h"
#include "IronveilMapBench.h"
#include "IronveilMapScans.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"

namespace IronveilMapRuinDetail
{
	using namespace IronveilMapBench;
	using FGeo = FIronveilMapGeography;

	// Local X runs east along the longer arm and local Y south along the shorter one.
	constexpr float RuinYaw = 90.f;
	constexpr float WallThick = 34.f;
	/** The outer leaf, half a brick; the rest is the inner one. They part as they break. */
	constexpr float OuterLeaf = 11.25f;
	/** Half a brick's length with its joint, and a course's height: the brick pattern's own. */
	constexpr float HalfBrick = 11.25f;
	constexpr float CourseHigh = 7.5f;
	/** The window in the longer arm (half bricks along, courses up) and the timber lintel over it, a half brick borne at each end. */
	constexpr int32 WindowFrom = 10;
	constexpr int32 WindowTo = 20;
	constexpr int32 SillCourse = 10;
	constexpr int32 HeadCourse = 23;
	constexpr int32 OverHead = 25;
	/** From here on the longer arm's last pier has come away over its seventh course and leans out. */
	constexpr int32 PierFrom = 38;
	constexpr int32 PierHinge = 7;
	constexpr float PierLean = 4.5f;
	/** Where the fallen purlin lies on that pier (cm along the arm). */
	constexpr float PurlinAt = 482.f;

	/** How high an arm broke off (cm), by how far from the corner: in runs and sudden drops, never one even slope. */
	float BreakAt(bool bLong, float Along)
	{
		static const FVector2f Longer[] = { { 0.f, 214.f }, { 48.f, 226.f }, { 96.f, 211.f }, { 170.f, 207.f }, { 232.f, 197.f }, { 258.f, 171.f }, { 284.f, 118.f }, { 326.f, 94.f }, { 352.f, 55.f },
			{ 415.f, 41.f }, { 432.f, 92.f }, { 470.f, 121.f }, { 512.f, 104.f }, { 528.f, 63.f }, { 580.f, 33.f }, { 636.f, 45.f }, { 700.f, 14.f } };
		static const FVector2f Shorter[] = { { 0.f, 214.f }, { 52.f, 208.f }, { 88.f, 184.f }, { 122.f, 139.f }, { 168.f, 153.f }, { 196.f, 101.f }, { 246.f, 84.f }, { 296.f, 96.f }, { 326.f, 46.f },
			{ 390.f, 27.f }, { 440.f, 40.f }, { 500.f, 12.f } };
		const TConstArrayView<FVector2f> Falls = bLong ? TConstArrayView<FVector2f>(Longer) : TConstArrayView<FVector2f>(Shorter);
		for (int32 Index = 0; Index + 1 < Falls.Num(); ++Index)
		{
			if (Along <= Falls[Index + 1].X)
			{
				return FMath::Lerp(Falls[Index].Y, Falls[Index + 1].Y, (Along - Falls[Index].X) / (Falls[Index + 1].X - Falls[Index].X));
			}
		}
		return Falls.Last().Y;
	}

	/** A stretch of whole courses, laid as one box. */
	struct FLaid
	{
		int32 Leaves = 3;
		int32 From = 0;
		int32 To = 0;
		int32 Low = 0;
		int32 High = 0;
	};

	/** One arm: how many courses still stand at each half brick along it, in its outer leaf and in its inner one. */
	struct FArm
	{
		bool bLong = true;
		int32 First = 0;
		TArray<int32> Outer;
		TArray<int32> Inner;
		/** Bricks fallen out of the outer leaf's face (half brick, course). */
		TSet<FIntPoint> Lost;

		FArm(bool bInLong, FRandomStream& Random) : bLong(bInLong), First(bInLong ? 0 : 3)
		{
			const int32 Count = bLong ? 62 : 44;
			float Drift = 0.f;
			int32 Behind = 0;
			for (int32 Cell = 0; Cell < Count; ++Cell)
			{
				if (Random.FRand() < 0.34f)
				{
					Drift = Random.FRandRange(-13.f, 11.f);
				}
				if (Random.FRand() < 0.3f)
				{
					Behind = Random.RandRange(-3, 2);
				}
				int32 Stands = FMath::Max(1, FMath::RoundToInt((BreakAt(bLong, (Cell + 0.5f) * HalfBrick) + Drift + Random.FRandRange(-4.f, 4.f)) / CourseHigh));
				int32 Within = FMath::Max(1, Stands + Behind);
				if (bLong && Cell >= WindowFrom - 2 && Cell < WindowTo + 2)
				{
					// What bears on the lintel, and it on.
					Stands = FMath::Max(Stands, OverHead + 1);
					Within = FMath::Max(Within, OverHead);
				}
				if (bLong && Cell >= PierFrom - 5 && Cell < PierFrom)
				{
					Stands = FMath::Min(Stands, PierHinge);
					Within = FMath::Min(Within, PierHinge);
				}
				Outer.Add(Stands);
				Inner.Add(Within);
			}
			for (int32 Hole = 0; Hole < (bLong ? 13 : 9); ++Hole)
			{
				const int32 Cell = Random.RandRange(First + 1, Count - 4);
				const int32 Level = FMath::Max(1, Outer[Cell] - 2 - FMath::FloorToInt(FMath::Square(Random.FRand()) * 9.f));
				const int32 Start = Cell + (Cell + Level) % 2;
				Lost.Add({ Start, Level });
				if (Random.FRand() < 0.7f)
				{
					Lost.Add({ Start + 1, Level });
				}
			}
		}
		/** Brings each half brick down to the height the courses laid there reach: what lies on the wall, coats it or stops a player goes by that. */
		void Settle(const TArray<FLaid>& Laid)
		{
			for (int32& Stands : Outer)
			{
				Stands = 0;
			}
			for (int32& Stands : Inner)
			{
				Stands = 0;
			}
			for (const FLaid& One : Laid)
			{
				for (int32 Cell = One.From; Cell < One.To; ++Cell)
				{
					Outer[Cell] = One.Leaves & 1 ? FMath::Max(Outer[Cell], One.High) : Outer[Cell];
					Inner[Cell] = One.Leaves & 2 ? FMath::Max(Inner[Cell], One.High) : Inner[Cell];
				}
			}
		}
		int32 Num() const { return Outer.Num(); }
		int32 Top(int32 Cell) const { return FMath::Max(Outer[Cell], Inner[Cell]); }
		bool Opened(int32 Cell, int32 Level) const
		{
			const int32 Bearing = Level >= HeadCourse && Level < OverHead ? 1 : 0;
			return bLong && Level >= SillCourse && Level < OverHead && Cell >= WindowFrom - Bearing && Cell < WindowTo + Bearing;
		}
		/** Which leaves stand there: 1 the outer, 2 the inner, 3 both. */
		int32 Leaves(int32 Cell, int32 Level) const
		{
			if (Cell < First || Cell >= Num() || Opened(Cell, Level))
			{
				return 0;
			}
			return (Level < Outer[Cell] && !Lost.Contains({ Cell, Level }) ? 1 : 0) + (Level < Inner[Cell] ? 2 : 0);
		}
		/** A point of the arm in the ruin's frame: how far along it, how far in from its outer face, how high. */
		FVector Place(float Along, float Across, float Z) const { return bLong ? FVector(Along, Across, Z) : FVector(Across, Along, Z); }
		FVector Size(float Along, float Across, float High) const { return bLong ? FVector(Along, Across, High) : FVector(Across, Along, High); }
	};

	/**
	 * The arm's courses. Where one stops short it stops at a joint, and the joints of every other course lie half a brick
	 * along, so a break is toothed as bonded brickwork parts. The window's sides stay plumb. A stretch with less than half
	 * its length borne from under it has fallen, and whatever stood on it.
	 */
	TArray<FLaid> CoursesOf(const FArm& Arm)
	{
		TArray<FLaid> Laid;
		/** The leaves lying at each half brick in the course below, and in this one. */
		TArray<int32> Below;
		TArray<int32> Lies;
		Below.Init(3, Arm.Num());
		int32 Highest = 0;
		for (int32 Cell = Arm.First; Cell < Arm.Num(); ++Cell)
		{
			Highest = FMath::Max(Highest, Arm.Top(Cell));
		}
		for (int32 Level = 0; Level < Highest; ++Level, Below = Lies)
		{
			Lies.Init(0, Arm.Num());
			for (int32 Cell = Arm.First; Cell < Arm.Num();)
			{
				const int32 Leaves = Arm.Leaves(Cell, Level);
				int32 To = Cell + 1;
				while (To < Arm.Num() && Arm.Leaves(To, Level) == Leaves)
				{
					++To;
				}
				int32 From = Cell;
				Cell = To;
				if (Leaves == 0)
				{
					continue;
				}
				auto Broken = [&](int32 Next, int32 Edge) { return Next >= Arm.First && Arm.Leaves(Next, Level) == 0 && !Arm.Opened(Next, Level) && (Edge + Level) % 2 != 0; };
				From += Broken(From - 1, From) ? 1 : 0;
				To -= Broken(To, To) ? 1 : 0;
				int32 Borne = 0;
				for (int32 Each = From; Each < To; ++Each)
				{
					// On the course below, or on the window's lintel.
					Borne += ((Below[Each] & Leaves) != 0 || (Level == OverHead && Arm.Opened(Each, Level - 1))) ? 1 : 0;
				}
				if (To <= From || Borne * 2 < To - From)
				{
					continue;
				}
				for (int32 Each = From; Each < To; ++Each)
				{
					Lies[Each] = Leaves;
				}
				// Never through the leaning pier's hinge, over which it tips.
				const bool bHinge = Arm.bLong && Level == PierHinge;
				FLaid* const Under = bHinge ? nullptr : Laid.FindByPredicate([&](const FLaid& One) { return One.High == Level && One.From == From && One.To == To && One.Leaves == Leaves; });
				if (Under)
				{
					++Under->High;
				}
				else
				{
					Laid.Add({ Leaves, From, To, Level, Level + 1 });
				}
			}
		}
		return Laid;
	}

	/** Where the rubble lies (cm over the ground): under each breach and spilt through it. */
	float RubbleAt(float X, float Y)
	{
		struct FSpill { float X, Y, HalfX, HalfY, High; };
		static const FSpill Spills[] = { { 372.f, 66.f, 118.f, 58.f, 33.f }, { 598.f, 44.f, 108.f, 50.f, 19.f }, { 66.f, 322.f, 52.f, 104.f, 27.f }, { 286.f, -26.f, 96.f, 34.f, 11.f },
			{ -18.f, 430.f, 44.f, 84.f, 14.f }, { 176.f, 78.f, 96.f, 46.f, 7.f } };
		float High = 0.f;
		for (const FSpill& Spill : Spills)
		{
			High += Spill.High * FMath::Exp(-FMath::Square((X - Spill.X) / Spill.HalfX) - FMath::Square((Y - Spill.Y) / Spill.HalfY));
		}
		const float Rough = FMath::PerlinNoise2D(FVector2D(X / 31.0, Y / 31.0)) * 0.3f + FMath::PerlinNoise2D(FVector2D(X / 12.0 + 7.0, Y / 12.0)) * 0.16f;
		return High * (1.f + Rough);
	}

	/** How far inside the render a point of an arm's inner wall lies (cm; under 0 it has fallen off), Z over the first course. */
	float RenderAt(const FArm& Arm, float Along, float Z)
	{
		const float Seed = Arm.bLong ? 3.f : 57.f;
		auto Wander = [&](float Size) { return FMath::PerlinNoise2D(FVector2D(Along / Size + Seed, Z / Size + Seed * 0.37)); };
		const float Torn = 34.f * Wander(52.f) + 15.f * Wander(19.f) + 7.f * Wander(8.f);
		const int32 Cell = FMath::Clamp(FMath::FloorToInt(Along / HalfBrick), Arm.First, Arm.Num() - 1);
		const float Reach = Arm.bLong ? 268.f : 236.f - Z * 0.4f;
		float In = FMath::Min3(BreakAt(Arm.bLong, Along) - 26.f - Z, Reach - Along, Z - 13.f) + Torn;
		// It tears from corner to corner: every hand's breadth of the edge its own way, never one smooth line.
		In += 13.f * (FMath::Frac(FMath::Sin(FMath::RoundToFloat(Along / 7.5f) * 12.9898f + FMath::RoundToFloat(Z / 7.5f) * 78.233f + Seed) * 43758.5453f) - 0.5f);
		// Holes in it where it blew.
		In = FMath::Min(In, (0.27f - FMath::PerlinNoise2D(FVector2D(Along / 39.0 + Seed + 91.0, Z / 31.0 + 13.0))) * 70.f + 0.4f * Torn);
		if (Arm.bLong)
		{
			const float Beside = FMath::Max3(WindowFrom * HalfBrick - 2.f - Along, Along - WindowTo * HalfBrick - 2.f, SillCourse * CourseHigh - 3.f - Z);
			In = FMath::Min(In, Z < OverHead * CourseHigh + 2.f ? Beside + Torn * 0.12f : In);
		}
		return FMath::Min(In, Arm.Inner[Cell] * CourseHigh - 1.5f - Z);
	}

	/** The render's outline cut out of the inner wall on squares of Step cm, with its broken edge turned to the wall where bEdge. */
	void AddRender(FIronveilMeshBuilder& Mesh, const FArm& Arm, float Step, bool bEdge)
	{
		constexpr float Coat = 1.8f;
		// Rain gets in behind it at its edges, and the dirt stays: darkest at the break, gone a hand's breadth in; less on
		// wider squares, where it would run further.
		const float Rim = FMath::Min(0.3f, 2.25f / Step);
		const FVector3f Out(Arm.Place(0.f, 1.f, 0.f));
		const int32 Across = FMath::CeilToInt((Arm.bLong ? 330.f : 300.f) / Step);
		const int32 High = FMath::CeilToInt(222.f / Step);
		auto Vertex = [&](const FVector2f& Point, float Lift, const FVector3f& Normal, float Tone)
		{
			// As IronveilMapWallArt::VertexData stores a tone.
			const float Stored = FMath::Pow(Tone, 2.2f);
			return Mesh.AddVertex(FVector3f(Arm.Place(Point.X, WallThick + Lift, Point.Y)), Normal, FLinearColor(Stored, Stored, Stored));
		};
		for (int32 Row = 0; Row < High; ++Row)
		{
			for (int32 Column = 0; Column < Across; ++Column)
			{
				const FVector2f Low(WallThick + Column * Step, Row * Step);
				const FVector2f Corners[] = { Low, Low + FVector2f(Step, 0.f), Low + FVector2f(Step, Step), Low + FVector2f(0.f, Step) };
				float In[4];
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					In[Corner] = RenderAt(Arm, Corners[Corner].X, Corners[Corner].Y);
				}
				TArray<FVector2f, TInlineAllocator<8>> Outline;
				TArray<int32, TInlineAllocator<2>> Left;
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					const int32 Next = (Corner + 1) % 4;
					if (In[Corner] > 0.f)
					{
						Outline.Add(Corners[Corner]);
					}
					if ((In[Corner] > 0.f) != (In[Next] > 0.f))
					{
						if (In[Corner] > 0.f)
						{
							Left.Add(Outline.Num());
						}
						Outline.Add(FMath::Lerp(Corners[Corner], Corners[Next], In[Corner] / (In[Corner] - In[Next])));
					}
				}
				if (Outline.Num() < 3)
				{
					continue;
				}
				TArray<int32, TInlineAllocator<8>> Points;
				for (const FVector2f& Point : Outline)
				{
					// Years of rain in it.
					const float Soiled = 0.5f + 0.5f * FMath::PerlinNoise2D(FVector2D(Point.X / 47.0 + 29.0, Point.Y / 61.0)) + 0.3f * FMath::PerlinNoise2D(FVector2D(Point.X / 17.0, Point.Y / 23.0 + 5.0));
					Points.Add(Vertex(Point, Coat, Out, FMath::Clamp(0.54f - 0.24f * Soiled - Rim * FMath::Exp(-FMath::Max(RenderAt(Arm, Point.X, Point.Y), 0.f) / 5.f), 0.2f, 0.56f)));
				}
				for (int32 Point = 1; Point + 1 < Points.Num(); ++Point)
				{
					Mesh.AddTriangle(0, Points[0], Points[Point], Points[Point + 1], Out);
				}
				for (int32 From : bEdge ? Left : TArray<int32, TInlineAllocator<2>>())
				{
					const FVector2f A = Outline[From];
					const FVector2f B = Outline[(From + 1) % Outline.Num()];
					FVector2f Away(B.Y - A.Y, A.X - B.X);
					Away = Away.GetSafeNormal();
					// Outward is away from the piece's own middle.
					FVector2f Middle = FVector2f::ZeroVector;
					for (const FVector2f& Point : Outline)
					{
						Middle += Point / static_cast<float>(Outline.Num());
					}
					Away *= FVector2f::DotProduct(Away, (A + B) * 0.5f - Middle) < 0.f ? -1.f : 1.f;
					const FVector3f Normal = (FVector3f(Arm.Place(Away.X, 0.f, Away.Y)) + Out * 0.4f).GetSafeNormal();
					Mesh.AddQuad(0, Vertex(A, Coat, Normal, 0.34f), Vertex(B, Coat, Normal, 0.34f), Vertex(B, 0.f, Normal, 0.2f), Vertex(A, 0.f, Normal, 0.2f), Normal);
				}
			}
		}
	}
}

void IronveilMapRuin::Build(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Corner, const IronveilMapScans::FLibrary& Scans)
{
	using namespace IronveilMapRuinDetail;
	if (!Free(Kit, TEXT("ruined corner"), At(Corner, RuinYaw, 3.3, 2.4), RuinYaw, FVector2D(3.9, 2.9)) || !Kit.Allow(TEXT("Ruined corner")))
	{
		return;
	}
	FRandomStream Random(8131);
	// Its origin at sea level: a part's local Z is then the ground's own height.
	const FBench Bench{ Kit, FMapFrame(FVector(FGeo::ToWorld2D(Corner), 0.0), RuinYaw) };
	auto GroundUnder = [&](float X, float Y) { return Kit.Geography.HeightAt(At(Corner, RuinYaw, X / 100.0, Y / 100.0)); };
	FArm Arms[] = { FArm(true, Random), FArm(false, Random) };
	TArray<FLaid> Standing[UE_ARRAY_COUNT(Arms)];
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Arms); ++Index)
	{
		Standing[Index] = CoursesOf(Arms[Index]);
		Arms[Index].Settle(Standing[Index]);
	}
	float Lowest = MAX_flt;
	for (const FArm& Arm : Arms)
	{
		for (int32 Cell = Arm.First; Cell < Arm.Num(); ++Cell)
		{
			const FVector Spot = Arm.Place((Cell + 0.5f) * HalfBrick, WallThick * 0.5f, 0.f);
			Lowest = FMath::Min(Lowest, GroundUnder(Spot.X, Spot.Y));
		}
	}
	// A merged mesh's brick pattern starts at its lowest part's middle: one buried where whole courses reach the wall's own.
	const float Datum = FMath::FloorToFloat(Lowest) - 60.f;
	const float Base = Datum + FMath::FloorToFloat((GroundUnder(0.f, 0.f) - 4.f - Datum) / CourseHigh) * CourseHigh;
	const float Foot = Lowest - 35.f - Base;
	const FQuat Lean(FVector::ForwardVector, FMath::DegreesToRadians(PierLean));
	const FVector Hinge(0.f, 0.f, Base + PierHinge * CourseHigh);

	Merged(Kit, Root, TEXT("SL_RuinedCorner"), [&]()
	{
		Bench.Box(EMapSurface::BrickOld, FVector(WallThick * 0.5f, WallThick * 0.5f, Datum), FVector(10.f, 10.f, 10.f));
		// A part of an arm, tipped with the pier where it stands on that.
		auto Set = [&](const FArm& Arm, EMapSurface Look, float Along, float Across, float Z, const FVector& Size, const FQuat& Turn)
		{
			FVector Middle = Arm.Place(Along, Across, Base + Z);
			const bool bTipped = Arm.bLong && Along > PierFrom * HalfBrick && Z > PierHinge * CourseHigh;
			Middle = bTipped ? FVector(Middle.X, 0.0, 0.0) + Hinge + Lean.RotateVector(Middle - FVector(Middle.X, 0.0, 0.0) - Hinge) : Middle;
			Bench.Box(Look, Middle, Size, bTipped ? Lean * Turn : Turn);
		};
		for (const FArm& Arm : Arms)
		{
			for (const FLaid& One : Standing[Arm.bLong ? 0 : 1])
			{
				const float Near = One.Leaves == 2 ? OuterLeaf : 0.f;
				const float Deep = One.Leaves == 1 ? OuterLeaf : WallThick;
				const float Low = One.Low == 0 ? Foot : One.Low * CourseHigh;
				const float High = One.High * CourseHigh;
				const float Long = (One.To - One.From) * HalfBrick;
				// The short lengths at the top have been stirred by frost.
				const bool bLoose = One.Low > 3 && One.High - One.Low == 1 && Long < 100.f;
				Set(Arm, EMapSurface::BrickOld, (One.From + One.To) * 0.5f * HalfBrick, (Near + Deep) * 0.5f + (bLoose ? Random.FRandRange(-0.8f, 0.8f) : 0.f), (Low + High) * 0.5f,
					Arm.Size(Long, Deep - Near, High - Low), bLoose ? FQuat(FVector::UpVector, Random.FRandRange(-0.018f, 0.018f)) : FQuat::Identity);
			}
			// The odd brick still bedded on the broken edge: only where a whole one lies on two half bricks of one height, flat
			// and within its leaf, and none in the way of the purlin.
			for (int32 Cell = Arm.First + 1; Cell + 1 < Arm.Num(); ++Cell)
			{
				const bool bOnInner = Arm.Inner[Cell] >= Arm.Outer[Cell];
				const TArray<int32>& Leaf = bOnInner ? Arm.Inner : Arm.Outer;
				const float Along = (Cell + 1) * HalfBrick;
				const bool bBears = Arm.Top(Cell) > 0 && Leaf[Cell + 1] == Arm.Top(Cell) && Arm.Top(Cell + 1) == Arm.Top(Cell);
				if (!bBears || (Arm.bLong && FMath::Abs(Along - PurlinAt) < 28.f) || Random.FRand() > 0.28f)
				{
					continue;
				}
				const bool bHeader = bOnInner && Random.FRand() < 0.4f;
				const float Across = bHeader ? Random.FRandRange(21.6f, 23.f) : (bOnInner ? Random.FRandRange(19.f, 26.f) : Random.FRandRange(5.f, 6.4f));
				const float Turn = Random.FRandRange(-1.f, 1.f) * (bOnInner && !bHeader ? 14.f : 7.f) + (bHeader ? 90.f : 0.f) + (Arm.bLong ? 0.f : 90.f);
				Set(Arm, EMapSurface::BrickOld, Along, Across, Arm.Top(Cell) * CourseHigh + 3.2f, FVector(21.5f * (Random.FRand() < 0.3f ? 0.5f : 1.f), 10.2f, 6.6f),
					FRotator(Random.FRandRange(-2.5f, 2.5f), Turn, Random.FRandRange(-2.f, 2.f)).Quaternion());
			}
			// What stops a player and a shot: each stretch as high as it stands on the whole.
			for (int32 Cell = Arm.First; Cell < Arm.Num();)
			{
				const bool bWindow = Arm.bLong && Cell == WindowFrom;
				const int32 Edge = Arm.bLong && Cell < WindowFrom ? WindowFrom : (bWindow ? WindowTo : Arm.Num());
				const int32 To = FMath::Min(bWindow ? WindowTo : Cell + 4, Edge);
				float High = 0.f;
				for (int32 Each = Cell; Each < To; ++Each)
				{
					High += Arm.Top(Each) * CourseHigh / (To - Cell);
				}
				auto Stop = [&](float Low, float Up)
				{
					Kit.Solid(Bench.Frame, Arm.Place((Cell + To) * 0.5f * HalfBrick, WallThick * 0.5f, Base + (Low + Up) * 0.5f), Arm.Size((To - Cell) * HalfBrick, WallThick, Up - Low));
				};
				Stop(Foot, bWindow ? SillCourse * CourseHigh + 6.f : High);
				if (bWindow)
				{
					Stop(HeadCourse * CourseHigh, High);
				}
				Cell = To;
			}
		}
		const float Opening = (WindowFrom + WindowTo) * 0.5f * HalfBrick;
		const float Wide = (WindowTo - WindowFrom) * HalfBrick;
		Bench.Box(EMapSurface::WoodDark, FVector(Opening, WallThick * 0.5f, Base + (HeadCourse + OverHead) * 0.5f * CourseHigh), FVector(Wide + 2.f * HalfBrick, WallThick - 1.4f, 2.f * CourseHigh - 0.4f));
		Bench.Box(EMapSurface::Concrete, FVector(Opening + 1.f, WallThick * 0.5f - 3.f, Base + SillCourse * CourseHigh + 2.6f), FVector(Wide - 2.f, WallThick + 8.f, 6.4f), FRotator(0.5f, 0.f, -2.f).Quaternion());

		// Pieces of the wall that came down in one, their bricks still bonded.
		auto Chunk = [&](const FVector& Middle, const FQuat& Turn, int32 Halves, int32 Courses)
		{
			for (int32 Level = 0; Level < Courses; ++Level)
			{
				const int32 From = Level % 2 + 2 * Random.RandRange(0, 1);
				const int32 To = Halves - Level % 2 - 2 * Random.RandRange(0, 1);
				const FVector Local((From + To - Halves) * 0.5f * HalfBrick, 0.f, (Level + 0.5f - Courses * 0.5f) * CourseHigh);
				Bench.Box(EMapSurface::BrickOld, Middle + Turn.RotateVector(Local), FVector((To - From) * HalfBrick, 2.f * HalfBrick, CourseHigh), Turn);
			}
		};
		const FVector Breach(392.f, 104.f, GroundUnder(392.f, 104.f) + 22.f);
		const FQuat Tipped = FRotator(8.f, 24.f, 66.f).Quaternion();
		Chunk(Breach, Tipped, 9, 6);
		Kit.Solid(Bench.Frame, Breach - FVector(0.f, 0.f, 8.f), FVector(78.f, 40.f, 28.f), FRotator(0.f, 24.f, 0.f).Quaternion());
		Chunk(FVector(610.f, -34.f, GroundUnder(610.f, -34.f) + 7.f), FRotator(-6.f, 163.f, 82.f).Quaternion(), 7, 4);
		Chunk(FVector(96.f, 372.f, GroundUnder(96.f, 372.f) + 15.f), FRotator(14.f, 71.f, 41.f).Quaternion(), 7, 4);

		// Bricks where they fell, thickest on the heaps, some half in the ground.
		for (int32 Fallen = 0, Tries = 0; Fallen < 118 && Tries < 2400; ++Tries)
		{
			const float X = Random.FRandRange(-90.f, 720.f);
			const float Y = Random.FRandRange(-90.f, 520.f);
			const float Heap = RubbleAt(X, Y);
			const bool bInWall = (Y > -8.f && Y < WallThick + 4.f && X > -8.f && X < 700.f) || (X > -8.f && X < WallThick + 4.f && Y > -8.f && Y < 500.f);
			if (bInWall || Random.FRandRange(0.f, 24.f) > Heap + 0.35f)
			{
				continue;
			}
			// Whole ones and halves first, then the bits.
			const bool bBit = ++Fallen > 58;
			const FVector Size = bBit ? FVector(Random.FRandRange(5.f, 11.f), Random.FRandRange(4.f, 8.f), Random.FRandRange(3.f, 6.f)) : FVector(21.5f * (Random.FRand() < 0.42f ? Random.FRandRange(0.34f, 0.6f) : 1.f), 10.2f, 6.6f);
			Bench.Box(EMapSurface::BrickOld, FVector(X, Y, GroundUnder(X, Y) + FMath::Max(0.f, Heap - 2.5f) + Random.FRandRange(0.4f, bBit ? 1.6f : 2.6f)), Size,
				FRotator(Random.FRandRange(-27.f, 27.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-26.f, 26.f)).Quaternion());
		}
		// A purlin that came down with the roof: one end on the leaning pier, the other in the grass; more of them by it.
		const FVector Rest(PurlinAt, WallThick * 0.5f, Base + 128.f);
		Bench.Beam(EMapSurface::WoodDark, Rest + FVector(14.f, -30.f, 10.f), FVector(318.f, 352.f, GroundUnder(318.f, 352.f) + 5.f), 15.f, 17.f, true);
		Bench.Beam(EMapSurface::WoodDark, FVector(178.f, 262.f, GroundUnder(178.f, 262.f) + 6.f), FVector(462.f, 214.f, GroundUnder(462.f, 214.f) + 9.f), 12.f, 13.f);
		Bench.Beam(EMapSurface::WoodDark, FVector(118.f, 176.f, GroundUnder(118.f, 176.f) + 5.f), FVector(238.f, 236.f, GroundUnder(238.f, 236.f) + 13.f), 9.f, 10.f);
	});

	const FTransform Stand(Bench.Frame.Rotation(), Bench.Frame.World(FVector(0.f, 0.f, Base)));
	{
		FIronveilMeshBuilder Levels[] = { FIronveilMeshBuilder(1), FIronveilMeshBuilder(1), FIronveilMeshBuilder(1) };
		for (int32 LOD = 0; LOD < 3; ++LOD)
		{
			const float Steps[] = { 7.5f, 17.f, 37.f };
			for (const FArm& Arm : Arms)
			{
				FIronveilMeshBuilder Coat(1);
				AddRender(Coat, Arm, Steps[LOD], LOD == 0);
				Levels[LOD].Append(IronveilMapWallArt::Dressed(Coat, 1, [bLong = Arm.bLong](const FIronveilMeshBuilder::FVertex& Vertex)
				{
					const float Along = bLong ? Vertex.Position.X : Vertex.Position.Y;
					IronveilMapWallArt::FPlace Place;
					Place.UV = FVector2f(Along + (bLong ? 0.f : 710.f), -Vertex.Position.Z);
					Place.U = bLong ? FVector3f::ForwardVector : FVector3f::RightVector;
					Place.Below = FMath::Max(2.f, BreakAt(bLong, Along) - Vertex.Position.Z);
					Place.Above = FMath::Max(0.f, Vertex.Position.Z);
					return Place;
				}), FTransform3f::Identity);
			}
		}
		Kit.Clump(IronveilMeshAssets::SaveStaticMesh(Root / TEXT("SM_SL_RuinRender"), { &Levels[0], &Levels[1], &Levels[2] }, { 1.f, 0.3f, 0.1f },
			{ IronveilMapWallArt::Fitted(Kit.Art, EMapSurface::PlasterCream) }, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, false, 0), Stand, EMapCull::Prop, false);
	}
	{
		// Section 0 the heaps of mortar and broken brick, section 1 the moss.
		FIronveilMeshBuilder Levels[] = { FIronveilMeshBuilder(2), FIronveilMeshBuilder(2), FIronveilMeshBuilder(2) };
		for (int32 LOD = 0; LOD < 3; ++LOD)
		{
			const float Steps[] = { 17.f, 30.f, 60.f };
			const float Step = Steps[LOD];
			TMap<FIntPoint, int32> Laid;
			auto HeapAt = [&](float X, float Y) { return GroundUnder(X, Y) + RubbleAt(X, Y) - 2.5f - Base; };
			auto Corner3 = [&](int32 I, int32 J)
			{
				int32& Index = Laid.FindOrAdd({ I, J }, INDEX_NONE);
				if (Index == INDEX_NONE)
				{
					const float X = I * Step;
					const float Y = J * Step;
					const FVector3f Normal = FVector3f(HeapAt(X - 6.f, Y) - HeapAt(X + 6.f, Y), HeapAt(X, Y - 6.f) - HeapAt(X, Y + 6.f), 12.f).GetSafeNormal();
					const float Dust = 0.5f + 0.5f * FMath::PerlinNoise2D(FVector2D(X / 37.0 + 11.0, Y / 37.0));
					Index = Levels[LOD].AddVertex(FVector3f(X, Y, HeapAt(X, Y)), Normal, FMath::Lerp(FLinearColor(0.56f, 0.62f, 0.7f), FLinearColor(0.86f, 0.86f, 0.88f), Dust));
				}
				return Index;
			};
			for (int32 I = FMath::FloorToInt(-130.f / Step); I * Step < 760.f; ++I)
			{
				for (int32 J = FMath::FloorToInt(-130.f / Step); J * Step < 580.f; ++J)
				{
					const float X = I * Step;
					const float Y = J * Step;
					if (FMath::Max(FMath::Max(RubbleAt(X, Y), RubbleAt(X + Step, Y)), FMath::Max(RubbleAt(X, Y + Step), RubbleAt(X + Step, Y + Step))) > 2.2f)
					{
						Levels[LOD].AddQuad(0, Corner3(I, J), Corner3(I + 1, J), Corner3(I + 1, J + 1), Corner3(I, J + 1), FVector3f::UpVector);
					}
				}
			}
			FRandomStream Growth(517);
			// A tuft of small cushions; from further off its first one, as wide as they lie, stands for all of them.
			auto Tuft = [&](const FVector& Middle, const FVector& Along, const FVector& Radii, float Wide, bool bFar)
			{
				const int32 Count = Growth.RandRange(3, 6);
				for (int32 Each = 0; Each < Count; ++Each)
				{
					const float Tone = Growth.FRandRange(0.5f, 0.85f);
					const float Dry = Growth.FRandRange(0.72f, 1.08f);
					const int32 Seed = Growth.RandRange(1, 9999);
					const FVector Off = Along * (Growth.FRandRange(-1.f, 1.f) * Wide);
					const float Big = Growth.FRandRange(0.6f, 1.15f);
					if (LOD == 0 || (Each == 0 && (LOD == 1 || bFar)))
					{
						const FVector Spread = LOD == 0 ? Radii * Big : Radii + Along.GetAbs() * (Wide * 0.8f);
						Levels[LOD].AddBlob(1, FVector3f(LOD == 0 ? Middle + Off : Middle), FVector3f(Spread), 0, 0.26f, Seed,
							[Tone, Dry](const FVector3f& Way) { return FLinearColor(Tone * 1.1f, Tone * Dry, Tone) * (0.66f + 0.34f * FMath::Max(Way.Z, 0.f)); });
					}
				}
			};
			for (const FArm& Arm : Arms)
			{
				// Along the broken tops, most where the wall stands low and stays damp.
				for (int32 Cell = Arm.First + 1; Cell + 1 < Arm.Num(); ++Cell)
				{
					const int32 Top = Arm.Top(Cell);
					const bool bEven = Arm.Top(Cell - 1) == Top && Arm.Top(Cell + 1) == Top;
					if (Growth.FRand() > (Top < 14 ? 0.72f : 0.42f) || Top == 0)
					{
						continue;
					}
					const bool bOnInner = Arm.Inner[Cell] >= Arm.Outer[Cell];
					const float Across = bOnInner ? Growth.FRandRange(18.f, 27.f) : 5.5f;
					Tuft(Arm.Place((Cell + 0.5f) * HalfBrick, Across, Top * CourseHigh + 0.2f), Arm.Place(1.f, 0.f, 0.f), Arm.Size(Growth.FRandRange(3.f, 5.6f), Growth.FRandRange(2.6f, 4.8f), Growth.FRandRange(1.3f, 2.4f)),
						bEven ? 9.f : 4.f, bEven);
				}
				// Up the outer face from its foot, in the joints, where the damp sits.
				for (int32 Patch = 0; Patch < (Arm.bLong ? 26 : 17); ++Patch)
				{
					const float Along = Growth.FRandRange(20.f, Arm.Num() * HalfBrick - 60.f);
					const FVector Spot = Arm.Place(Along, -8.f, 0.f);
					const float Up = GroundUnder(Spot.X, Spot.Y) - Base + 3.f + 36.f * FMath::Square(Growth.FRand());
					const float Joint = FMath::RoundToFloat(Up / CourseHigh) * CourseHigh;
					if (Joint < BreakAt(Arm.bLong, Along) - 12.f)
					{
						Tuft(Arm.Place(Along, 0.2f, Joint), Arm.Place(1.f, 0.f, 0.f), Arm.Size(Growth.FRandRange(2.6f, 5.4f), 0.9f, Growth.FRandRange(1.2f, 2.6f)), Growth.FRandRange(6.f, 13.f), false);
					}
				}
			}
		}
		Kit.Clump(IronveilMeshAssets::SaveStaticMesh(Root / TEXT("SM_SL_RuinRubble"), { &Levels[0], &Levels[1], &Levels[2] }, { 1.f, 0.3f, 0.1f },
			{ Kit.Art.Surface(EMapSurface::Earth), Kit.Art.Surface(EMapSurface::Moss) }, EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, false, 0), Stand, EMapCull::Prop, false);
	}
	// What comes up first through old mortar.
	struct FPlant { EMapScan Kind; float X, Y, Turn, Scale; };
	const FPlant Plants[] = { { EMapScan::Nettles, 72.f, 138.f, 20.f, 0.9f }, { EMapScan::Nettles, 512.f, 92.f, 140.f, 1.f }, { EMapScan::Nettles, 236.f, -40.f, 250.f, 0.85f },
		{ EMapScan::LowBramble, 116.f, 446.f, 75.f, 0.8f }, { EMapScan::LowBramble, 668.f, -44.f, 200.f, 0.75f } };
	for (const FPlant& Plant : Plants)
	{
		if (UStaticMesh* const Grown = Scans.Mesh(Plant.Kind))
		{
			Kit.Prop(Grown, FTransform(Bench.Frame.Rotation(FRotator(0.f, Plant.Turn, 0.f).Quaternion()), Bench.Frame.World(FVector(Plant.X, Plant.Y, GroundUnder(Plant.X, Plant.Y) - 1.f)), FVector(Plant.Scale)),
				EMapCollision::None, EMapCull::Grass);
		}
	}
	Kit.Reserve(At(Corner, RuinYaw, 3.3, 2.2), FVector2D(3.8, 2.7), RuinYaw, 0.3);
}
