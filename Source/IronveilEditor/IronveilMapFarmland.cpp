#include "IronveilMapFarmland.h"

#include "IronveilMapArt.h"
#include "IronveilMapBarriers.h"
#include "IronveilMapBench.h"
#include "IronveilMapScans.h"
#include "IronveilMapWallArt.h"
#include "IronveilMeshBuilder.h"

// Helpers in a named namespace: the editor module builds in unity mode, where the map's other files keep helpers of
// the same names.
namespace IronveilMapFarmlandDetail
{
	using namespace IronveilMapBuild;
	using namespace IronveilMapBench;
	using FGeo = FIronveilMapGeography;

	/**
	 * A frame over sloping ground: its origin at sea level, so a part's local Z is the ground's own height (Under) and a
	 * fence or a trough stands on whatever lies beneath each of its feet.
	 */
	struct FField
	{
		FIronveilMapKit& Kit;
		FVector2D Center;
		float Yaw;
		FBench Bench;

		FField(FIronveilMapKit& InKit, const FVector2D& InCenter, float InYaw)
			: Kit(InKit), Center(InCenter), Yaw(InYaw), Bench{ InKit, FMapFrame(FVector(FGeo::ToWorld2D(InCenter), 0.0), InYaw) }
		{
		}
		FVector2D Map(float X, float Y) const { return At(Center, Yaw, X / 100.0, Y / 100.0); }
		float Under(float X, float Y) const { return Kit.Geography.HeightAt(Map(X, Y)); }
		/** A point Lift over the ground at local X, Y (cm). */
		FVector On(float X, float Y, float Lift = 0.f) const { return FVector(X, Y, Under(X, Y) + Lift); }
	};

	FQuat Turned(float Pitch, float YawDegrees, float Roll)
	{
		return FRotator(Pitch, YawDegrees, Roll).Quaternion();
	}

	/** Water in a trough: dark, the sky on it. */
	void Water(const FBench& Bench, const FVector& Middle, const FVector2D& Size)
	{
		Bench.Box(EMapSurface::PaintBlack, Middle - FVector(0.f, 0.f, 1.4f), FVector(Size.X, Size.Y, 1.f));
		Bench.Kit.Mesh(EMapMesh::Cube, FTransform(Bench.Frame.Rotation(), Bench.Frame.World(Middle), FVector(Size.X, Size.Y, 0.8) / 100.0), EMapCollision::None, EMapCull::Prop,
			IronveilMapWallArt::Pane(), false);
	}

	/** What keeps players, and not eyes or shots, on one side of a stretch of rails from A to B (local points on the ground). */
	void Stop(const FField& Field, const FVector& A, const FVector& B, float Height)
	{
		const FVector Way = B - A;
		Field.Kit.Box(Field.Bench.Frame, EMapSurface::Metal, (A + B) * 0.5f + FVector(0.f, 0.f, Height * 0.5f), FVector(Way.Size(), 7.f, Height), FRotationMatrix::MakeFromX(Way).ToQuat(),
			EMapCollision::Railing, EMapCull::Prop);
	}

	/** A slack wire between two points, hung in four lengths. */
	void Wire(const FBench& Bench, const FVector& A, const FVector& B, float Sag, float Thick = 0.7f)
	{
		constexpr int32 Lengths = 4;
		auto Hang = [&](int32 Index)
		{
			const float T = static_cast<float>(Index) / Lengths;
			return FMath::Lerp(A, B, T) - FVector(0.f, 0.f, 4.f * Sag * T * (1.f - T));
		};
		for (int32 Index = 0; Index < Lengths; ++Index)
		{
			Bench.Beam(EMapSurface::RustDark, Hang(Index), Hang(Index + 1), Thick, Thick);
		}
	}

	// -----------------------------------------------------------------------------------------------------------------

	/**
	 * A stock pen of split rails between sleeper posts, its gate standing open to the east (local -Y), one rail down; in it
	 * a galvanised trough under a ballcock and a rack of hay.
	 */
	void StockPen(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(1.0, 0.0));
		constexpr float W = 600.f;
		constexpr float D = 700.f;
		constexpr float High = 122.f;
		if (!Free(Kit, TEXT("stock pen"), Center, Yaw, FVector2D(W, D) / 200.0) || !Kit.Allow(TEXT("Stock pen")))
		{
			return;
		}
		const FField Field(Kit, Center, Yaw);
		const FBench& Bench = Field.Bench;
		constexpr float GateFrom = -40.f;
		constexpr float GateWidth = 240.f;
		Merged(Kit, Root, TEXT("SL_StockPen"), [&]()
		{
			struct FRow
			{
				FVector2D From;
				FVector2D To;
				int32 Bays;
				bool bEndPost;
			};
			const float X = W * 0.5f;
			const float Y = D * 0.5f;
			// Round the pen from the gate's north post to its south one.
			const FRow Rows[] = { { { GateFrom, -Y }, { -X, -Y }, 1, false }, { { -X, -Y }, { -X, Y }, 3, false }, { { -X, Y }, { X, Y }, 3, false }, { { X, Y }, { X, -Y }, 3, false },
				{ { X, -Y }, { GateFrom + GateWidth, -Y }, 1, true } };
			auto Post = [&](const FVector2D& Spot, float Height)
			{
				const FVector Foot = Field.On(Spot.X, Spot.Y);
				const FVector Lean(Random.FRandRange(-4.f, 4.f), Random.FRandRange(-4.f, 4.f), Height);
				Bench.Beam(EMapSurface::BoardGrey, Foot - FVector(0.f, 0.f, 40.f), Foot + Lean, Random.FRandRange(19.f, 23.f), Random.FRandRange(12.f, 14.f), true);
				return Foot;
			};
			int32 Bay = 0;
			for (const FRow& Row : Rows)
			{
				for (int32 Index = 0; Index < Row.Bays; ++Index, ++Bay)
				{
					const FVector2D A2 = FMath::Lerp(Row.From, Row.To, static_cast<double>(Index) / Row.Bays);
					const FVector2D B2 = FMath::Lerp(Row.From, Row.To, static_cast<double>(Index + 1) / Row.Bays);
					const FVector A = Post(A2, High + Random.FRandRange(8.f, 26.f));
					const FVector B = Field.On(B2.X, B2.Y);
					if (Row.bEndPost && Index + 1 == Row.Bays)
					{
						Post(B2, High + 30.f);
					}
					// Four split rails, none straight or quite level; one of them off its nails with its end on the ground.
					const float Heights[] = { 26.f, 58.f, 90.f, High - 4.f };
					for (int32 Rail = 0; Rail < UE_ARRAY_COUNT(Heights); ++Rail)
					{
						const bool bDown = Bay == 4 && Rail == 2;
						const FVector Out = FVector(B - A).GetSafeNormal() * Random.FRandRange(4.f, 14.f);
						const FVector From = A - Out + FVector(0.f, 0.f, Heights[Rail] + Random.FRandRange(-3.f, 3.f));
						const FVector To = B + Out + FVector(0.f, 0.f, bDown ? 6.f : Heights[Rail] + Random.FRandRange(-3.f, 3.f));
						const FVector Bend = (From + To) * 0.5f + FVector(0.f, 0.f, Random.FRandRange(-4.f, 2.f));
						const float Thick = Random.FRandRange(6.5f, 9.5f);
						Bench.Tube(EMapSurface::BoardGrey, From, Bend, Thick);
						Bench.Tube(EMapSurface::BoardGrey, Bend - (To - Bend).GetSafeNormal() * 0.8f, To, Thick * 0.94f);
					}
					Stop(Field, A, B, High);
				}
			}
			// The trough on two blocks, a water pipe up beside it to the box that hides its ballcock.
			const FVector2D TroughAt(W * 0.5f - 62.f, 60.f);
			const float TroughZ = Field.Under(TroughAt.X, TroughAt.Y);
			const FBench Trough{ Kit, Bench.Frame.Child(FVector(TroughAt.X, TroughAt.Y, TroughZ + 12.f), 2.f) };
			constexpr float TroughLength = 214.f;
			for (const float End : { -1.f, 1.f })
			{
				Trough.Box(EMapSurface::Concrete, FVector(0.f, End * 72.f, -8.f), FVector(58.f, 20.f, 24.f));
				Trough.Box(EMapSurface::Galvanised, FVector(0.f, End * (TroughLength * 0.5f - 1.f), 25.f), FVector(58.f, 2.f, 44.f));
				Trough.Box(EMapSurface::Galvanised, FVector(End * 28.f, 0.f, 25.f), FVector(2.f, TroughLength, 44.f));
				Trough.Box(EMapSurface::Galvanised, FVector(End * 29.f, 0.f, 47.f), FVector(6.f, TroughLength + 6.f, 3.f));
				Trough.Box(EMapSurface::Galvanised, FVector(0.f, End * (TroughLength * 0.5f), 47.f), FVector(58.f, 6.f, 3.f));
				for (const float Rib : { -36.f, 36.f })
				{
					Trough.Box(EMapSurface::Galvanised, FVector(End * 30.4f, Rib, 24.f), FVector(3.f, 5.f, 42.f));
				}
			}
			Trough.Box(EMapSurface::Galvanised, FVector(0.f, 0.f, 4.f), FVector(56.f, TroughLength - 2.f, 2.f));
			Water(Trough, FVector(0.f, 0.f, 38.f), FVector2D(54.f, TroughLength - 4.f));
			Trough.Box(EMapSurface::Galvanised, FVector(0.f, TroughLength * 0.5f - 18.f, 50.f), FVector(60.f, 34.f, 3.f));
			Trough.Tube(EMapSurface::Galvanised, FVector(12.f, TroughLength * 0.5f + 9.f, -30.f), FVector(12.f, TroughLength * 0.5f + 9.f, 56.f), 3.4f);
			Trough.Tube(EMapSurface::Galvanised, FVector(12.f, TroughLength * 0.5f + 10.f, 55.f), FVector(12.f, TroughLength * 0.5f - 12.f, 55.f), 3.4f);
			Kit.Solid(Trough.Frame, FVector(0.f, 0.f, 20.f), FVector(62.f, TroughLength + 4.f, 58.f));
			// The hay rack against the back rails: two slatted sides leaning apart on crossed legs, what is left of the hay in it.
			const FVector RackAt = Field.On(-110.f, D * 0.5f - 78.f);
			const FBench Rack{ Kit, Bench.Frame.Child(RackAt, -3.f) };
			constexpr float RackLength = 230.f;
			for (const float End : { -1.f, 1.f })
			{
				for (const float Side : { -1.f, 1.f })
				{
					Rack.Beam(EMapSurface::WoodDark, FVector(End * (RackLength * 0.5f - 8.f), Side * 34.f, -12.f), FVector(End * (RackLength * 0.5f - 8.f), -Side * 42.f, 128.f), 7.f, 9.f);
				}
			}
			for (const float Side : { -1.f, 1.f })
			{
				Rack.Beam(EMapSurface::Wood, FVector(-RackLength * 0.5f, Side * 43.f, 126.f), FVector(RackLength * 0.5f, Side * 43.f, 126.f), 6.f, 8.f);
				Rack.Beam(EMapSurface::Wood, FVector(-RackLength * 0.5f, Side * 9.f, 58.f), FVector(RackLength * 0.5f, Side * 9.f, 58.f), 6.f, 8.f);
				for (int32 Slat = 0; Slat < 11; ++Slat)
				{
					const float Along = FMath::Lerp(-RackLength * 0.5f + 18.f, RackLength * 0.5f - 18.f, Slat / 10.f);
					Rack.Beam(EMapSurface::Wood, FVector(Along, Side * 8.f, 55.f), FVector(Along + Random.FRandRange(-1.f, 1.f), Side * 45.f, 131.f), 4.f, 2.4f);
				}
			}
			for (int32 Wad = 0; Wad < 6; ++Wad)
			{
				Rack.Box(EMapSurface::Straw, FVector(-84.f + Wad * 33.f, Random.FRandRange(-4.f, 4.f), 88.f + Random.FRandRange(-6.f, 10.f)), FVector(46.f, 34.f, 46.f),
					Turned(Random.FRandRange(-14.f, 14.f), Random.FRandRange(-20.f, 20.f), Random.FRandRange(-8.f, 8.f)));
			}
			Kit.Solid(Rack.Frame, FVector(0.f, 0.f, 66.f), FVector(RackLength, 82.f, 132.f));
			for (int32 Wisp = 0; Wisp < 7; ++Wisp)
			{
				const float WX = -110.f + Random.FRandRange(-120.f, 120.f);
				const float WY = D * 0.5f - 140.f - Random.FRandRange(0.f, 90.f);
				Bench.Box(EMapSurface::Straw, Field.On(WX, WY, 0.6f), FVector(Random.FRandRange(50.f, 110.f), Random.FRandRange(40.f, 80.f), 2.6f), Turned(0.f, Random.FRandRange(0.f, 180.f), 0.f));
			}
			// Hung on the post at the south of the gap, thrown open outward.
			IronveilMapBarriers::FieldGate(Kit, Field.Map(GateFrom + GateWidth - 14.f, -D * 0.5f - 4.f), Yaw - 68.f, GateWidth - 14.f);
		});
		Kit.Route(TEXT("Stock pen: in at the gate"), { Ground(Kit, Field.Map(GateFrom + GateWidth * 0.4f, -D * 0.5f - 260.f)), Ground(Kit, Field.Map(GateFrom + GateWidth * 0.4f, -D * 0.5f + 40.f)),
			Ground(Kit, Field.Map(20.f, 40.f)) });
		Kit.Reserve(Center, FVector2D(W, D) / 200.0 + FVector2D(0.2, 0.2), Yaw, 0.3);
	}

	// -----------------------------------------------------------------------------------------------------------------

	/**
	 * What is left of a brick building at the corner of the rough meadow: two arms of a wall a brick and a half thick, broken
	 * down in steps from 1.8 m at the corner, a window's reveals in the longer one, its bricks fallen inside and a beam of
	 * its roof lying across them.
	 */
	void RuinedCorner(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Corner, FRandomStream& Random)
	{
		// Local X runs east along the longer arm and local Y south along the shorter one.
		constexpr float Yaw = 90.f;
		constexpr float Thick = 34.f;
		constexpr float Brick = 22.5f;
		// Two courses at a time: their joints then fall on the brickwork's own.
		constexpr float Lift = 15.f;
		constexpr float SillAt = 75.f;
		constexpr float LongArm = 700.f;
		constexpr float ShortArm = 500.f;
		if (!Free(Kit, TEXT("ruined corner"), At(Corner, Yaw, 3.3, 2.4), Yaw, FVector2D(3.9, 2.9)) || !Kit.Allow(TEXT("Ruined corner")))
		{
			return;
		}
		const FField Field(Kit, Corner, Yaw);
		const FBench& Bench = Field.Bench;
		// How high it still stands, by how far from the corner.
		auto Standing = [&](float Along, bool bLong)
		{
			const FVector2D Falls[] = { { 0.0, 182.0 }, { 120.0, 176.0 }, { 230.0, 168.0 }, { 300.0, 118.0 }, { 400.0, 128.0 }, { 520.0, 74.0 }, { 700.0, 40.0 } };
			const float Reach = Along * (bLong ? 1.f : 1.35f);
			for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Falls); ++Index)
			{
				if (Reach <= Falls[Index + 1].X)
				{
					return static_cast<float>(FMath::Lerp(Falls[Index].Y, Falls[Index + 1].Y, (Reach - Falls[Index].X) / (Falls[Index + 1].X - Falls[Index].X)));
				}
			}
			return 30.f;
		};
		Merged(Kit, Root, TEXT("SL_RuinedCorner"), [&]()
		{
			for (const bool bLong : { true, false })
			{
				const float Length = bLong ? LongArm : ShortArm;
				// Level courses, stepping down with the ground no more than a building's would: from the corner's own footing.
				const float Base = Field.Under(0.f, 0.f) - 4.f;
				const int32 Columns = FMath::FloorToInt(Length / Brick);
				auto Lay = [&](EMapSurface Look, float From, float To, float Low, float High, bool bSolid)
				{
					const float Middle = (From + To) * 0.5f;
					Bench.Box(Look, bLong ? FVector(Middle, Thick * 0.5f, Base + (Low + High) * 0.5f) : FVector(Thick * 0.5f, Middle, Base + (Low + High) * 0.5f),
						bLong ? FVector(To - From, Thick, High - Low) : FVector(Thick, To - From, High - Low), FQuat::Identity, bSolid);
				};
				// How many lifts still stand at each brick along the wall: none over the sill where the window was.
				TArray<int32> Lifts;
				float Foot = 0.f;
				int32 Least = MAX_int32;
				for (int32 Column = 0; Column < Columns; ++Column)
				{
					const float Along = (Column + 0.5f) * Brick;
					const bool bWindow = bLong && Along > 118.f && Along < 222.f;
					Lifts.Add(FMath::RoundToInt((bWindow ? SillAt : Standing(Along, bLong) + Random.FRandRange(-9.f, 9.f)) / Lift));
					Least = FMath::Min(Least, Lifts.Last());
					Foot = FMath::Min(Foot, (bLong ? Field.Under(Along, Thick * 0.5f) : Field.Under(Thick * 0.5f, Along)) - 35.f - Base);
				}
				const float Near = bLong ? 0.f : Thick;
				Lay(EMapSurface::BrickOld, Near, Columns * Brick, Foot, Least * Lift, true);
				for (int32 Level = Least; Level < FMath::Max(Lifts); ++Level)
				{
					for (int32 Column = 0; Column < Columns; ++Column)
					{
						if (Lifts[Column] <= Level)
						{
							continue;
						}
						const int32 First = Column;
						while (Column + 1 < Columns && Lifts[Column + 1] > Level)
						{
							++Column;
						}
						// Broken back by half a brick in every other lift, as bonded brickwork parts; a window's jambs stay plumb.
						auto Tooth = [&](int32 Next) { return Next < 0 || Next >= Columns || Level % 2 == 0 || (bLong && Next >= 5 && Next <= 9) ? 0.f : Brick * 0.5f; };
						const float From = FMath::Max(First * Brick + Tooth(First - 1), Near);
						const float To = (Column + 1) * Brick - Tooth(Column + 1);
						if (To - From > 8.f)
						{
							Lay(EMapSurface::BrickOld, From, To, Level * Lift, (Level + 1) * Lift, true);
						}
					}
				}
				for (int32 Column = 0; Column < Columns; ++Column)
				{
					const float Along = (Column + 0.5f) * Brick;
					// The odd brick still bedded on the broken edge, half off it.
					if (Along > Near && !(bLong && Along > 118.f && Along < 222.f) && Random.FRand() < 0.42f)
					{
						const float Aside = Thick * 0.5f + Random.FRandRange(-10.f, 10.f);
						Bench.Box(EMapSurface::BrickOld, FVector(bLong ? Along : Aside, bLong ? Aside : Along, Base + Lifts[Column] * Lift + 3.4f),
							FVector(21.5f * Random.FRandRange(0.5f, 1.f), 10.f, 6.6f), Turned(Random.FRandRange(-3.f, 3.f), Random.FRandRange(-40.f, 40.f) + (bLong ? 0.f : 90.f), 0.f));
					}
				}
				// Lime render still on the inside near the corner, broken off in steps toward its edge, none over the window.
				for (int32 Row = 0; Row < 6; ++Row)
				{
					const float Low = 12.f + Row * 22.f;
					const float Reach = Thick + (Row < 3 ? 205.f - Row * 12.f : 150.f - Row * 14.f) + Random.FRandRange(-34.f, 34.f);
					const float To = bLong && Low + 22.f > SillAt ? FMath::Min(Reach, 110.f) : Reach;
					const float Middle = (Thick + To) * 0.5f;
					Bench.Box(EMapSurface::PlasterWhite, FVector(bLong ? Middle : Thick + 0.6f, bLong ? Thick + 0.6f : Middle, Base + Low + 11.f), bLong ? FVector(To - Thick, 1.6f, 22.f) : FVector(1.6f, To - Thick, 22.f));
				}
			}
			const float Sill = Field.Under(0.f, 0.f) - 4.f + SillAt;
			Bench.Box(EMapSurface::Concrete, FVector(170.f, Thick * 0.5f - 2.f, Sill + 3.f), FVector(112.f, Thick + 9.f, 7.f), Turned(0.7f, 0.f, -2.f));
			// Bricks where they fell, thickest under the breaks, some half in the ground.
			for (int32 Fallen = 0; Fallen < 74; ++Fallen)
			{
				const bool bLong = Fallen % 5 < 3;
				const float Along = bLong ? Random.FRandRange(210.f, 690.f) : Random.FRandRange(150.f, 500.f);
				const float Out = FMath::Square(Random.FRand()) * 130.f;
				const bool bInside = Random.FRand() < 0.68f;
				const float Across = bInside ? Thick + 7.f + Out : -7.f - Out * 0.7f;
				const FVector2D Spot = bLong ? FVector2D(Along, Across) : FVector2D(Across, Along);
				const float Heap = bInside ? 15.f * FMath::Max(0.f, 1.f - Out / 52.f) * Random.FRand() : 0.f;
				Bench.Box(EMapSurface::BrickOld, Field.On(Spot.X, Spot.Y, 1.6f + Heap), FVector(21.5f * (Random.FRand() < 0.4f ? 0.5f : 1.f), 10.2f, 6.6f),
					Turned(Random.FRandRange(-24.f, 24.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-22.f, 22.f)));
			}
			// A purlin that came down with the roof: one end on the wall, the other in the grass; another lying by it.
			const FVector Rest(395.f, Thick * 0.5f + 6.f, Field.Under(0.f, 0.f) - 4.f + Standing(395.f, true) + 15.f);
			Bench.Beam(EMapSurface::WoodDark, Rest + FVector(16.f, -28.f, 9.f), Field.On(286.f, 342.f, 5.f), 15.f, 17.f, true);
			Bench.Beam(EMapSurface::WoodDark, Field.On(170.f, 250.f, 6.f), Field.On(455.f, 208.f, 8.f), 12.f, 13.f);
			Bench.Beam(EMapSurface::WoodDark, Field.On(120.f, 168.f, 5.f), Field.On(236.f, 232.f, 12.f), 9.f, 10.f);
		});
		Kit.Reserve(At(Corner, Yaw, 3.3, 2.2), FVector2D(3.8, 2.7), Yaw, 0.3);
	}

	// -----------------------------------------------------------------------------------------------------------------

	/** How high the silage's sheet lies at a point of the clamp: X across it, Back from the cut face (0) to the end wall (1). */
	float SheetHeight(float X, float Back, float HalfWidth)
	{
		const float Side = FMath::Clamp(FMath::Abs(X) / HalfWidth, 0.f, 1.f);
		const float Crown = 121.f + 26.f * (1.f - Side * Side) - 34.f * FMath::Square(FMath::Max(0.f, 1.f - Back * 5.f)) - 16.f * FMath::Pow(Back, 4.f);
		// Drawn tight over the crop's lumps between the tyres, creased where it was pulled.
		const float Lumps = 3.6f * FMath::Sin(X * 0.043f + Back * 9.f) * FMath::Sin(Back * 17.f + X * 0.012f) + 1.7f * FMath::Sin(X * 0.11f - Back * 31.f) + 1.1f * FMath::Sin(X * 0.19f + Back * 44.f);
		return Crown + Lumps;
	}

	/** The black sheet over what is left of the silage (section 0) and the crop's cut face under its edge (section 1). */
	void BuildClampSheet(FIronveilMeshBuilder& Mesh, float HalfWidth, float Depth, int32 Across, int32 Deep)
	{
		auto PointAt = [&](int32 I, int32 J)
		{
			const float X = FMath::Lerp(-HalfWidth, HalfWidth, static_cast<float>(I) / Across);
			const float Back = static_cast<float>(J) / Deep;
			return FVector3f(X, Back * Depth, SheetHeight(X, Back, HalfWidth));
		};
		TArray<int32> Grid;
		for (int32 J = 0; J <= Deep; ++J)
		{
			for (int32 I = 0; I <= Across; ++I)
			{
				const FVector3f Point = PointAt(I, J);
				const float Reach = 6.f;
				const float SlopeX = (SheetHeight(Point.X + Reach, static_cast<float>(J) / Deep, HalfWidth) - SheetHeight(Point.X - Reach, static_cast<float>(J) / Deep, HalfWidth)) / (2.f * Reach);
				const float SlopeY = (SheetHeight(Point.X, (Point.Y + Reach) / Depth, HalfWidth) - SheetHeight(Point.X, (Point.Y - Reach) / Depth, HalfWidth)) / (2.f * Reach);
				// Dust and dead leaves in its hollows, worn grey on its crown.
				const float Tone = FMath::Clamp(0.8f + (Point.Z - 124.f) * 0.012f, 0.55f, 1.f);
				Grid.Add(Mesh.AddVertex(Point, FVector3f(-SlopeX, -SlopeY, 1.f).GetSafeNormal(), FLinearColor(Tone, Tone, Tone)));
			}
		}
		for (int32 J = 0; J < Deep; ++J)
		{
			for (int32 I = 0; I < Across; ++I)
			{
				const int32 Row = J * (Across + 1) + I;
				Mesh.AddQuad(0, Grid[Row], Grid[Row + 1], Grid[Row + Across + 2], Grid[Row + Across + 1], FVector3f::UpVector);
			}
		}
		// The sheet's edge turned down over the face; under it the face as the grab left it, in uneven bites.
		for (int32 I = 0; I < Across; ++I)
		{
			auto Bite = [](float X) { return 7.f * FMath::Sin(X * 0.047f) + 9.f * FMath::Sin(X * 0.018f + 2.f); };
			auto Turn = [](float X) { return 0.33f * FMath::Cos(X * 0.047f) + 0.16f * FMath::Cos(X * 0.018f + 2.f); };
			const FVector3f A = PointAt(I, 0);
			const FVector3f B = PointAt(I + 1, 0);
			const FVector3f HemA = A + FVector3f(0.f, -7.f, -15.f - 5.f * FMath::Sin(I * 1.3f));
			const FVector3f HemB = B + FVector3f(0.f, -7.f, -15.f - 5.f * FMath::Sin((I + 1) * 1.3f));
			const FVector3f HemNormal = FVector3f(0.f, -0.9f, 0.45f).GetSafeNormal();
			const FLinearColor Hem(0.7f, 0.7f, 0.7f);
			Mesh.AddQuad(0, Mesh.AddVertex(A, HemNormal, Hem), Mesh.AddVertex(B, HemNormal, Hem), Mesh.AddVertex(HemB, HemNormal, Hem), Mesh.AddVertex(HemA, HemNormal, Hem), HemNormal);
			const float Levels[] = { 0.f, 0.22f, 0.5f, 0.78f, 1.f };
			for (int32 Level = 0; Level + 1 < UE_ARRAY_COUNT(Levels); ++Level)
			{
				auto Cut = [&](const FVector3f& Edge, float Down)
				{
					const float Out = Down > 0.f ? 1.f : 0.3f;
					const FVector3f Place(Edge.X, 12.f + Bite(Edge.X) * Out - Down * 16.f, FMath::Lerp(Edge.Z + 6.f, -6.f, Down));
					// Dark and wet at its foot and in the grab's bites, olive-brown under the sheet, in the layers it was rolled in.
					const float Layer = 0.9f + 0.1f * FMath::Sin(Down * 21.f + Edge.X * 0.013f);
					const float Shade = FMath::Lerp(0.3f, 0.09f, Down) * Layer * (1.f - 0.014f * FMath::Max(Bite(Edge.X), 0.f));
					return Mesh.AddVertex(Place, FVector3f(Turn(Edge.X) * Out, -1.f, 0.14f).GetSafeNormal(), FLinearColor(Shade, Shade * 0.86f, Shade * 0.62f));
				};
				Mesh.AddQuad(1, Cut(HemA, Levels[Level]), Cut(HemB, Levels[Level]), Cut(HemB, Levels[Level + 1]), Cut(HemA, Levels[Level + 1]), FVector3f(0.f, -1.f, 0.f));
			}
		}
	}

	/**
	 * A silage clamp: three walls of precast panels on a stained concrete floor, open to the south, the end of last year's
	 * silage under a black sheet held down with old tyres.
	 */
	void SilageClamp(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, const IronveilMapScans::FLibrary& Scans, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, -1.0));
		constexpr float W = 600.f;
		constexpr float D = 900.f;
		constexpr float Panel = 150.f;
		constexpr float Thick = 15.f;
		constexpr float High = 152.f;
		if (!Free(Kit, TEXT("silage clamp"), Center, Yaw, FVector2D(W, D) / 200.0) || !Kit.Allow(TEXT("Silage clamp")))
		{
			return;
		}
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, W, D, Lowest);
		// Over the highest ground under it, so none comes up through its floor.
		const FBench Bench{ Kit, FMapFrame(FVector(FGeo::ToWorld2D(Center), Highest + 3.f), Yaw) };
		const float Down = Highest - Lowest + 40.f;
		Kit.Footprint(Center, FVector2D(W, D) / 200.0, Yaw, FLinearColor(0.68f, 0.67f, 0.64f));
		Merged(Kit, Root, TEXT("SL_SilageClamp"), [&]()
		{
			// The floor in four bays, and the lip it was cast with toward the lane, feathered into the ground.
			for (int32 Bay = 0; Bay < 4; ++Bay)
			{
				const float BayY = -D * 0.5f + (Bay + 0.5f) * D / 4.f;
				Bench.Box(EMapSurface::ConcreteDark, FVector(0.f, BayY, -Down * 0.5f), FVector(W - 4.f, D / 4.f - 1.6f, Down), FQuat::Identity, true);
			}
			{
				const float Fall = Highest + 3.f - Kit.Geography.HeightAt(At(Center, Yaw, 0.0, -D / 200.0 - 1.6)) + 5.f;
				const float Reach = FMath::Max(130.f, Fall * 5.f);
				const FVector Top(0.f, -D * 0.5f + 8.f, -1.2f);
				const FVector Foot(0.f, -D * 0.5f - Reach, -Fall);
				const FVector Fallen = (Foot - Top).GetSafeNormal();
				Bench.Box(EMapSurface::ConcreteDark, (Top + Foot) * 0.5f + FVector(0.f, Fallen.Z, -Fallen.Y) * -15.f, FVector(W - 40.f, (Foot - Top).Size(), 30.f), FRotationMatrix::MakeFromXY(FVector::ForwardVector, -Fallen).ToQuat(), true);
			}
			// The panels: each an L cast in a mould, stood on edge a finger out of line, ribs up its outside and a lifting eye.
			auto Row = [&](const FVector2D& From, const FVector2D& To, const FVector2D& Outward)
			{
				const int32 Count = FMath::RoundToInt(FVector2D::Distance(From, To) / Panel);
				const FVector2D Way = (To - From).GetSafeNormal();
				const float Turn = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)));
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const FVector2D Middle = From + Way * (Index + 0.5f) * Panel;
					const float Rise = Random.FRandRange(-3.f, 3.f);
					const FQuat Set = Turned(0.f, Turn + Random.FRandRange(-0.5f, 0.5f), 0.f);
					const FVector Out3(Outward, 0.0);
					const FVector Face(Middle.X, Middle.Y, (High + Rise - Down) * 0.5f);
					Bench.Box(EMapSurface::Precast, Face, FVector(Panel - 2.4f, Thick, High + Rise + Down), Set, true);
					for (const float Side : { -1.f, 1.f })
					{
						const FVector Rib = Face + FVector(Way, 0.0) * (Side * 46.f) + Out3 * (Thick * 0.5f + 5.f);
						Bench.Box(EMapSurface::Precast, Rib - FVector(0.f, 0.f, 12.f), FVector(13.f, 12.f, High + Rise + Down - 24.f), Set);
					}
					Bench.Tube(EMapSurface::Rust, FVector(Middle.X, Middle.Y, High + Rise - 3.f) - FVector(Way, 0.0) * 4.f, FVector(Middle.X, Middle.Y, High + Rise + 4.f), 1.8f);
					Bench.Tube(EMapSurface::Rust, FVector(Middle.X, Middle.Y, High + Rise + 4.f), FVector(Middle.X, Middle.Y, High + Rise - 3.f) + FVector(Way, 0.0) * 4.f, 1.8f);
				}
			};
			const float X = W * 0.5f - Thick * 0.5f;
			const float Y = D * 0.5f - Thick * 0.5f;
			Row(FVector2D(-X, -Y), FVector2D(-X, Y), FVector2D(-1.0, 0.0));
			Row(FVector2D(X, -Y), FVector2D(X, Y), FVector2D(1.0, 0.0));
			Row(FVector2D(-X, Y), FVector2D(X, Y), FVector2D(0.0, 1.0));
			// The silage: solid under its sheet, a step lower where the grab has been at it.
			constexpr float Left = 400.f;
			Kit.Solid(Bench.Frame, FVector(0.f, D * 0.5f - Thick - Left * 0.5f, 54.f), FVector(W - 2.f * Thick, Left - 8.f, 116.f));
			Kit.Solid(Bench.Frame, FVector(0.f, D * 0.5f - Thick - Left * 0.44f, 62.f), FVector(W - 2.f * Thick - 130.f, Left * 0.78f, 144.f));
			// What the grab dropped on the floor, and rolled sheet left along the wall with a tyre on it.
			for (int32 Spill = 0; Spill < 11; ++Spill)
			{
				const float SX = Random.FRandRange(-210.f, 210.f);
				const float SY = D * 0.5f - Left - 30.f - FMath::Square(Random.FRand()) * 240.f;
				Bench.Box(EMapSurface::Straw, FVector(SX, SY, 1.4f), FVector(Random.FRandRange(36.f, 96.f), Random.FRandRange(26.f, 66.f), Random.FRandRange(3.f, 9.f)),
					Turned(Random.FRandRange(-3.f, 3.f), Random.FRandRange(0.f, 180.f), Random.FRandRange(-3.f, 3.f)));
			}
			Bench.Tube(EMapSurface::PaintBlack, FVector(-W * 0.5f + 44.f, -210.f, 11.f), FVector(-W * 0.5f + 39.f, 26.f, 11.f), 23.f, true);
		});
		constexpr float SheetDepth = 392.f;
		constexpr float HalfWidth = W * 0.5f - Thick - 1.f;
		FIronveilMeshBuilder Near(2);
		FIronveilMeshBuilder Middle(2);
		FIronveilMeshBuilder Far(2);
		BuildClampSheet(Near, HalfWidth, SheetDepth, 30, 22);
		BuildClampSheet(Middle, HalfWidth, SheetDepth, 14, 9);
		BuildClampSheet(Far, HalfWidth, SheetDepth, 5, 3);
		UStaticMesh* const Sheet = IronveilMeshAssets::SaveStaticMesh(Root / TEXT("SM_SL_ClampSheet"), { &Near, &Middle, &Far }, { 1.f, 0.3f, 0.1f },
			{ Kit.Art.Surface(EMapSurface::PaintBlack), Kit.Art.Surface(EMapSurface::Straw) }, EIronveilMeshCollision::None);
		const float Start = D * 0.5f - Thick - SheetDepth;
		Kit.Clump(Sheet, FTransform(Bench.Frame.Rotation(), Bench.Frame.World(FVector(0.f, Start, 0.f))), EMapCull::Prop, true);
		// Tyres in rough rows across it, thick along its edge, and two that have rolled off.
		UStaticMesh* const Tyre = Scans.Mesh(EMapScan::Tyre);
		if (Tyre)
		{
			auto Lay = [&](float X, float Back)
			{
				const float Z = SheetHeight(X, Back, HalfWidth);
				const float Ahead = SheetHeight(X, FMath::Min(Back + 0.06f, 1.f), HalfWidth) - SheetHeight(X, FMath::Max(Back - 0.06f, 0.f), HalfWidth);
				const float Beside = SheetHeight(X + 25.f, Back, HalfWidth) - SheetHeight(X - 25.f, Back, HalfWidth);
				const FVector Up = FVector(-Beside / 50.f, -Ahead / (0.12f * SheetDepth), 1.f).GetSafeNormal();
				Kit.Prop(Tyre, FTransform(Bench.Frame.Rotation(FQuat::FindBetweenNormals(FVector::UpVector, Up) * FQuat(FVector::UpVector, Random.FRandRange(0.f, 6.28f))),
					Bench.Frame.World(FVector(X, Start + Back * SheetDepth, Z - 1.f))), EMapCollision::None, EMapCull::Prop);
			};
			for (const float X : { -236.f, -158.f, -70.f, 34.f, 118.f, 214.f })
			{
				Lay(X + Random.FRandRange(-12.f, 12.f), 0.11f + Random.FRandRange(-0.03f, 0.03f));
			}
			for (const float X : { -196.f, -40.f, 92.f, 226.f })
			{
				Lay(X + Random.FRandRange(-20.f, 20.f), 0.46f + Random.FRandRange(-0.08f, 0.08f));
			}
			for (const float X : { -120.f, 60.f, 190.f })
			{
				Lay(X + Random.FRandRange(-20.f, 20.f), 0.82f + Random.FRandRange(-0.05f, 0.05f));
			}
			Kit.Prop(Tyre, FTransform(Bench.Frame.Rotation(), Bench.Frame.World(FVector(178.f, Start - 96.f, 0.f))), EMapCollision::Block, EMapCull::Prop);
			Kit.Prop(Tyre, FTransform(Bench.Frame.Rotation(Turned(4.f, 70.f, 0.f)), Bench.Frame.World(FVector(204.f, Start - 78.f, 18.f))), EMapCollision::Block, EMapCull::Prop);
		}
		Kit.Loot(Bench.Frame.World(FVector(-110.f, Start - 170.f, 2.f)), ELootTier::Basic, Random, ELootTheme::Industrial);
		Kit.Route(TEXT("Silage clamp: in from the lane"), { Ground(Kit, At(Center, Yaw, 0.0, -D / 200.0 - 2.2)), Bench.Frame.World(FVector(0.f, -D * 0.5f + 60.f, 2.f)), Bench.Frame.World(FVector(0.f, Start - 110.f, 2.f)) });
		Kit.Reserve(Center - FVector2D(0.0, 0.5), FVector2D(W / 200.0 + 0.3, D / 200.0 + 0.9), Yaw, 0.3);
	}

	// -----------------------------------------------------------------------------------------------------------------

	/**
	 * A goods van lifted off its wheels and set down on sleepers for the beasts to shelter in: planked sides between iron
	 * uprights, a felted roof in a shallow arch, its south door slid back and its north one shut.
	 */
	void GroundedVan(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(0.0, -1.0)) + 4.f;
		constexpr float L = 520.f;
		constexpr float D = 252.f;
		constexpr float Floor = 33.f;
		constexpr float Eave = Floor + 224.f;
		constexpr float Rise = 32.f;
		constexpr float Door = 176.f;
		constexpr float DoorTop = Floor + 212.f;
		constexpr EMapSurface Planks = EMapSurface::PaintGreen;
		if (!Free(Kit, TEXT("goods van"), Center, Yaw, FVector2D(L * 0.5f + 20.f, D * 0.5f + 30.f) / 100.0) || !Kit.Allow(TEXT("Goods van")))
		{
			return;
		}
		float Lowest = 0.f;
		const float Highest = GroundUnder(Kit, Center, Yaw, L, D, Lowest);
		const FBench Bench{ Kit, FMapFrame(FVector(FGeo::ToWorld2D(Center), Highest - 4.f), Yaw) };
		const float Down = Highest - Lowest + 20.f;
		// The roof's arch: how high it stands at a distance from the middle.
		const float ArchHalf = D * 0.5f + 9.f;
		const float Radius = (ArchHalf * ArchHalf + Rise * Rise) / (2.f * Rise);
		auto RoofAt = [&](float Y) { return Eave + Rise - Radius + FMath::Sqrt(FMath::Max(0.f, Radius * Radius - Y * Y)); };
		Kit.Footprint(Center, FVector2D(L, D) / 200.0, Yaw, FLinearColor(0.46f, 0.52f, 0.44f));
		Merged(Kit, Root, TEXT("SL_GoodsVan"), [&]()
		{
			Kit.InsideRoom(Bench.Frame, FBox(FVector(-L * 0.5f + 5.f, -D * 0.5f + 5.f, Floor), FVector(L * 0.5f - 5.f, D * 0.5f - 5.f, Eave)), true);
			// Sleepers crosswise under the solebars, weeds and earth against them.
			for (const float X : { -212.f, -76.f, 70.f, 214.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(X, Random.FRandRange(-6.f, 6.f), 8.f - Down * 0.5f), FVector(25.f, 292.f, 14.f + Down), Turned(0.f, Random.FRandRange(-2.f, 2.f), 0.f), true);
			}
			for (const float Side : { -1.f, 1.f })
			{
				const float Y = Side * (D * 0.5f - 6.f);
				Bench.Box(EMapSurface::RustDark, FVector(0.f, Y, 22.f), FVector(L, 4.f, 17.f));
				for (const float Z : { 15.f, 29.5f })
				{
					Bench.Box(EMapSurface::RustDark, FVector(0.f, Y + Side * 4.f, Z), FVector(L, 9.f, 2.f));
				}
				// Its buffers went for scrap: the holes' plates are left on the ends' beams.
				Bench.Box(EMapSurface::WoodDark, FVector(Side * (L * 0.5f + 5.f), 0.f, 21.f), FVector(12.f, D - 4.f, 23.f));
				for (const float Buffer : { -84.f, 84.f })
				{
					Bench.Tube(EMapSurface::Rust, FVector(Side * (L * 0.5f + 10.5f), Buffer, 21.f), FVector(Side * (L * 0.5f + 13.f), Buffer, 21.f), 21.f);
				}
			}
			Bench.Box(EMapSurface::WoodDark, FVector(0.f, 0.f, Floor - 3.f), FVector(L - 6.f, D - 6.f, 6.f), FQuat::Identity, true);
			// The sides, planked level: twelve planks up, broken at the south door; the north door's own planks stand proud.
			constexpr int32 Rows = 12;
			const float Plank = (Eave - Floor) / Rows;
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				const float Z = Floor + (Row + 0.5f) * Plank;
				const float Beside = (L - Door) * 0.5f;
				for (const float Side : { -1.f, 1.f })
				{
					// One has sprung off its bolts by the west corner, one lost its lower edge.
					const bool bSprung = Row == 7 && Side > 0.f;
					Bench.Box(Planks, FVector(Side * (Door * 0.5f + Beside * 0.5f), -D * 0.5f + 2.f, Z), FVector(Beside, 4.f, Plank - (Row == 3 && Side < 0.f ? 4.4f : 1.f)), Turned(bSprung ? 1.6f : 0.f, bSprung ? 1.2f : 0.f, 0.f));
					Bench.Box(Planks, FVector(Side * (Door * 0.5f + Beside * 0.5f), D * 0.5f - 2.f, Z), FVector(Beside, 4.f, Plank - 1.f));
				}
				if (Z < DoorTop)
				{
					Bench.Box(Planks, FVector(0.f, D * 0.5f + 5.f, Z), FVector(Door + 14.f, 4.f, Plank - 1.f));
					// The south leaf, run back along its rail to the west.
					Bench.Box(Planks, FVector(Door + 16.f, -D * 0.5f - 8.f, Z), FVector(Door + 12.f, 4.f, Plank - 1.f));
				}
			}
			// Dark behind the planks' gaps, so no line of daylight shows between two of them, and what stops a shot.
			for (const float Side : { -1.f, 1.f })
			{
				const float Beside = (L - Door) * 0.5f;
				for (const float Face : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::WoodDark, FVector(Side * (Door * 0.5f + Beside * 0.5f), Face * (D * 0.5f - 5.4f), (Floor + Eave) * 0.5f), FVector(Beside, 2.6f, Eave - Floor), FQuat::Identity, true);
				}
			}
			Bench.Box(EMapSurface::WoodDark, FVector(0.f, D * 0.5f + 1.6f, (Floor + DoorTop) * 0.5f), FVector(Door + 4.f, 2.6f, DoorTop - Floor), FQuat::Identity, true);
			Kit.Solid(Bench.Frame, FVector(Door + 16.f, -D * 0.5f - 9.f, (Floor + DoorTop) * 0.5f), FVector(Door + 12.f, 8.f, DoorTop - Floor));
			for (const float Face : { -1.f, 1.f })
			{
				// Over each doorway: the head, the rail its leaf hangs from, and the plate the roof bears on.
				Bench.Box(EMapSurface::WoodDark, FVector(0.f, Face * (D * 0.5f - 3.f), (DoorTop + Eave) * 0.5f), FVector(Door + 6.f, 8.f, Eave - DoorTop), FQuat::Identity, true);
				Bench.Box(EMapSurface::RustDark, FVector(Face < 0.f ? Door * 0.5f : 0.f, Face * (D * 0.5f + 7.f), DoorTop + 3.f), FVector(Face < 0.f ? Door * 2.f + 40.f : Door + 40.f, 5.f, 8.f));
				Bench.Box(EMapSurface::RustDark, FVector(Face < 0.f ? Door * 0.5f : 0.f, Face * (D * 0.5f + 5.f), Floor - 1.f), FVector(Face < 0.f ? Door * 2.f + 30.f : Door + 30.f, 4.f, 5.f));
				Bench.Box(EMapSurface::WoodDark, FVector(0.f, Face * (D * 0.5f + 1.f), Eave - 1.f), FVector(L + 6.f, 9.f, 9.f));
				// Iron uprights and the two braces each side.
				for (const float X : { -L * 0.5f + 4.f, -Door * 0.5f - 88.f, -Door * 0.5f - 5.f, Door * 0.5f + 5.f, Door * 0.5f + 88.f, L * 0.5f - 4.f })
				{
					Bench.Box(EMapSurface::RustDark, FVector(X, Face * (D * 0.5f + 1.2f), (Floor + Eave) * 0.5f), FVector(7.f, 2.4f, Eave - Floor));
					Bench.Box(EMapSurface::RustDark, FVector(X, Face * (D * 0.5f + 3.4f), (Floor + Eave) * 0.5f), FVector(2.f, 4.f, Eave - Floor));
				}
				for (const float Side : { -1.f, 1.f })
				{
					if (Face < 0.f && Side > 0.f)
					{
						// Behind the leaf.
						continue;
					}
					Bench.Beam(EMapSurface::RustDark, FVector(Side * (Door * 0.5f + 8.f), Face * (D * 0.5f + 2.f), Eave - 10.f), FVector(Side * (L * 0.5f - 8.f), Face * (D * 0.5f + 2.f), Floor + 8.f), 2.4f, 6.f);
				}
			}
			// The leaves' frames, straps, rollers and handles.
			for (const float Leaf : { -1.f, 1.f })
			{
				const float X = Leaf < 0.f ? Door + 16.f : 0.f;
				const float Y = Leaf * (D * 0.5f + (Leaf < 0.f ? 11.f : 8.f));
				for (const float Side : { -1.f, 1.f })
				{
					Bench.Box(EMapSurface::RustDark, FVector(X + Side * (Door * 0.5f + 1.f), Y, (Floor + DoorTop) * 0.5f), FVector(7.f, 2.6f, DoorTop - Floor - 3.f));
					Bench.Tube(EMapSurface::Metal, FVector(X + Side * 58.f, Y - 1.6f, DoorTop + 4.f), FVector(X + Side * 58.f, Y + 1.6f, DoorTop + 4.f), 11.f);
					Bench.Box(EMapSurface::RustDark, FVector(X + Side * 58.f, Y, DoorTop - 8.f), FVector(6.f, 1.6f, 24.f));
				}
				Bench.Beam(EMapSurface::RustDark, FVector(X - Door * 0.5f, Y, Floor + 8.f), FVector(X + Door * 0.5f, Y, DoorTop - 10.f), 2.f, 6.f);
				Bench.Tube(EMapSurface::Metal, FVector(X - 64.f, Y + Leaf * 4.f, 104.f), FVector(X - 64.f, Y + Leaf * 4.f, 128.f), 2.4f);
			}
			// The ends, planked upright to the roof's arch, two posts and a hooded vent on each.
			constexpr int32 Uprights = 15;
			for (const float End : { -1.f, 1.f })
			{
				const float X = End * (L * 0.5f - 2.f);
				for (int32 Index = 0; Index < Uprights; ++Index)
				{
					const float Wide = (D - 8.f) / Uprights;
					const float Y = -D * 0.5f + 4.f + (Index + 0.5f) * Wide;
					const float Top = RoofAt(FMath::Abs(Y) + Wide * 0.5f) - 1.f;
					Bench.Box(Planks, FVector(X, Y, (Floor - 2.f + Top) * 0.5f), FVector(4.f, Wide - 1.f, Top - Floor + 2.f));
				}
				Bench.Box(EMapSurface::WoodDark, FVector(End * (L * 0.5f - 5.6f), 0.f, (Floor + Eave) * 0.5f), FVector(2.6f, D - 8.f, Eave - Floor + 6.f), FQuat::Identity, true);
				for (const float Y : { -52.f, 52.f })
				{
					Bench.Box(EMapSurface::WoodDark, FVector(End * (L * 0.5f + 4.f), Y, (Floor + Eave) * 0.5f + 6.f), FVector(9.f, 11.f, Eave - Floor + 12.f));
				}
				Bench.Box(EMapSurface::RustDark, FVector(End * (L * 0.5f + 3.f), 0.f, Eave - 12.f), FVector(7.f, 48.f, 24.f), Turned(End * 9.f, 0.f, 0.f));
			}
			// The roof: felt on boards bent over the hoops, lapped every metre or so, a patch nailed over its worst place.
			constexpr int32 Strips = 9;
			for (int32 Strip = 0; Strip < Strips; ++Strip)
			{
				const float Y0 = FMath::Lerp(-ArchHalf, ArchHalf, static_cast<float>(Strip) / Strips);
				const float Y1 = FMath::Lerp(-ArchHalf, ArchHalf, static_cast<float>(Strip + 1) / Strips);
				const FVector A(0.f, Y0, RoofAt(Y0) + 1.5f);
				const FVector B(0.f, Y1, RoofAt(Y1) + 1.5f);
				const float Tilt = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(B.Z - A.Z), Y1 - Y0));
				Kit.Box(Bench.Frame, EMapSurface::ConcreteDark, (A + B) * 0.5f, FVector(L + 20.f, (B - A).Size() + 0.6f, 4.f), Turned(0.f, 0.f, -Tilt), EMapCollision::Block, EMapCull::Prop);
				for (const float Lap : { -168.f, -58.f, 47.f, 159.f })
				{
					Bench.Box(EMapSurface::ConcreteDark, (A + B) * 0.5f + FVector(Lap, 0.f, 2.6f), FVector(13.f, (B - A).Size() + 0.6f, 1.4f), Turned(0.f, 0.f, -Tilt));
				}
			}
			for (const float Hoop : { -L * 0.25f, 0.f, L * 0.25f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(Hoop, 0.f, Eave + Rise - 5.f), FVector(6.f, D * 0.62f, 7.f));
			}
			// Inside: a manger of planks along the shut side, trodden straw, a net of hay half pulled down.
			Bench.Box(EMapSurface::Wood, FVector(-122.f, D * 0.5f - 40.f, Floor + 58.f), FVector(230.f, 4.f, 30.f), FQuat::Identity, true);
			Bench.Box(EMapSurface::Wood, FVector(-122.f, D * 0.5f - 24.f, Floor + 45.f), FVector(230.f, 30.f, 4.f), FQuat::Identity, true);
			for (const float X : { -232.f, -122.f, -12.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(X, D * 0.5f - 37.f, Floor + 36.f), FVector(8.f, 8.f, 74.f));
			}
			Bench.Box(EMapSurface::Straw, FVector(-150.f, D * 0.5f - 25.f, Floor + 56.f), FVector(150.f, 25.f, 22.f), Turned(3.f, 0.f, 0.f));
			for (int32 Wad = 0; Wad < 12; ++Wad)
			{
				Bench.Box(EMapSurface::Straw, FVector(Random.FRandRange(-215.f, 215.f), Random.FRandRange(-92.f, 70.f), Floor + 0.8f), FVector(Random.FRandRange(56.f, 118.f), Random.FRandRange(44.f, 84.f), Random.FRandRange(2.4f, 5.f)),
					Turned(0.f, Random.FRandRange(0.f, 180.f), 0.f));
			}
			// A sleeper for a step.
			Bench.Box(EMapSurface::WoodDark, FVector(4.f, -D * 0.5f - 36.f, 6.f), FVector(168.f, 26.f, 26.f), Turned(0.f, 1.5f, 0.f), true);
		});
		Kit.Loot(Bench.Frame.World(FVector(150.f, 30.f, Floor + 4.f)), ELootTier::Medium, Random, ELootTheme::Industrial);
		const FVector DoorSpot = Bench.Frame.World(FVector(0.f, -D * 0.5f - 80.f, 0.f));
		Kit.KeepClear(TEXT("Goods van's door"), DoorSpot, FVector2D(70.0, 45.0), Yaw, static_cast<float>(DoorSpot.Z) + 25.f, static_cast<float>(DoorSpot.Z) + 200.f);
		Kit.Route(TEXT("Goods van: up the step and in"), { Ground(Kit, At(Center, Yaw, 0.0, -D / 200.0 - 2.4)), Bench.Frame.World(FVector(0.f, -40.f, Floor + 2.f)), Bench.Frame.World(FVector(140.f, -10.f, Floor + 2.f)) });
		Kit.Reserve(Center, FVector2D(L * 0.5f + 25.f, D * 0.5f + 45.f) / 100.0, Yaw, 0.3);
	}

	// -----------------------------------------------------------------------------------------------------------------

	/** A cast trough on two brick piers under a standpipe lashed to its post, a bucket by it. */
	void StandpipeTrough(FIronveilMapKit& Kit, const FString& Root, const FVector2D& Center, FRandomStream& Random)
	{
		const float Yaw = Facing(FVector2D(1.0, 0.0)) + 7.f;
		if (!Free(Kit, TEXT("standpipe trough"), Center, Yaw, FVector2D(1.4, 0.7)) || !Kit.Allow(TEXT("Standpipe trough")))
		{
			return;
		}
		const FField Field(Kit, Center, Yaw);
		constexpr float L = 196.f;
		constexpr float D = 66.f;
		Merged(Kit, Root, TEXT("SL_StandpipeTrough"), [&]()
		{
			const FBench Bench{ Kit, Field.Bench.Frame.Child(FVector(0.f, 0.f, Field.Under(0.f, 0.f)), 0.f) };
			for (const float End : { -1.f, 1.f })
			{
				Bench.Box(EMapSurface::BrickOld, FVector(End * 66.f, 0.f, 3.f), FVector(23.f, D - 6.f, 42.f));
				Bench.Box(EMapSurface::Concrete, FVector(End * (L * 0.5f - 4.5f), 0.f, 44.f), FVector(9.f, D, 42.f));
				Bench.Box(EMapSurface::Concrete, FVector(0.f, End * (D * 0.5f - 4.f), 44.f), FVector(L - 18.f, 8.f, 42.f));
			}
			Bench.Box(EMapSurface::Concrete, FVector(0.f, 0.f, 28.f), FVector(L - 18.f, D - 16.f, 10.f));
			Water(Bench, FVector(0.f, 0.f, 57.f), FVector2D(L - 19.f, D - 17.f));
			Kit.Solid(Bench.Frame, FVector(0.f, 0.f, 32.f), FVector(L, D, 68.f));
			// The post and its pipe, a brass tap over the trough, sacking tied round it against the frost.
			const FVector Foot(L * 0.5f - 26.f, D * 0.5f + 13.f, 0.f);
			Bench.Beam(EMapSurface::WoodDark, Foot - FVector(0.f, 0.f, 40.f), Foot + FVector(2.f, 3.f, 124.f), 12.f, 12.f, true);
			Bench.Tube(EMapSurface::Galvanised, Foot + FVector(0.f, -8.f, -20.f), Foot + FVector(0.f, -8.f, 104.f), 3.6f);
			Bench.Tube(EMapSurface::Galvanised, Foot + FVector(0.f, -8.f, 103.f), Foot + FVector(0.f, -34.f, 103.f), 3.6f);
			Bench.Tube(EMapSurface::CraneYellow, Foot + FVector(0.f, -31.f, 106.f), Foot + FVector(0.f, -31.f, 93.f), 4.2f);
			Bench.Box(EMapSurface::CraneYellow, Foot + FVector(0.f, -31.f, 108.f), FVector(8.f, 1.8f, 1.6f));
			Bench.Tube(EMapSurface::Sandbag, Foot + FVector(0.f, -8.f, 54.f), Foot + FVector(0.f, -8.f, 88.f), 9.f);
			for (const float Z : { 58.f, 71.f, 84.f })
			{
				Bench.Tube(EMapSurface::RustDark, Foot + FVector(0.f, -8.f, Z), Foot + FVector(0.f, -8.f, Z + 1.4f), 9.8f);
			}
			// The bucket, its handle down.
			const FVector Bucket(-58.f, -D * 0.5f - 34.f, Field.Under(-58.f, -D * 0.5f - 34.f) - Field.Under(0.f, 0.f));
			Bench.Tube(EMapSurface::Galvanised, Bucket + FVector(0.f, 0.f, 0.f), Bucket + FVector(0.f, 0.f, 26.f), 27.f);
			Bench.Tube(EMapSurface::PaintBlack, Bucket + FVector(0.f, 0.f, 25.6f), Bucket + FVector(0.f, 0.f, 26.4f), 24.f);
			Bench.Tube(EMapSurface::Galvanised, Bucket + FVector(0.f, 0.f, 24.6f), Bucket + FVector(0.f, 0.f, 26.6f), 28.6f);
			// Stones thrown down where the beasts poached the ground.
			for (int32 Stone = 0; Stone < 9; ++Stone)
			{
				const float X = Random.FRandRange(-120.f, 110.f);
				const float Y = -D * 0.5f - Random.FRandRange(14.f, 96.f);
				const float Size = Random.FRandRange(16.f, 34.f);
				Bench.Box(EMapSurface::Paving, FVector(X, Y, Field.Under(X, Y) - Field.Under(0.f, 0.f) - 2.f), FVector(Size, Size * 0.8f, 9.f), Turned(Random.FRandRange(-6.f, 6.f), Random.FRandRange(0.f, 180.f), Random.FRandRange(-6.f, 6.f)));
			}
		});
		Kit.Reserve(Center, FVector2D(1.3, 0.8), Yaw, 0.3);
	}

	// -----------------------------------------------------------------------------------------------------------------
	// The plots' old fences.

	/** Old posts every 3 m with two slack wires (the root ground's north edge): some leaning, some gone, open from x 672 to 676. */
	void SlackWire(FIronveilMapKit& Kit, const FString& Root, FRandomStream& Random)
	{
		const FField Field(Kit, FVector2D(659.0, 752.5), 90.f);
		const FBench& Bench = Field.Bench;
		Merged(Kit, Root, TEXT("SL_SlackWire"), [&]()
		{
			struct FStake
			{
				FVector Foot;
				FVector Head;
				bool bStands = false;
			};
			TArray<FStake> Stakes;
			for (int32 Index = 0; Index <= 10; ++Index)
			{
				const float X = Index * 310.f + Random.FRandRange(-18.f, 18.f);
				const float Y = Random.FRandRange(-12.f, 12.f);
				FStake Stake;
				Stake.bStands = Index != 5 && Index != 8;
				Stake.Foot = Field.On(X, Y);
				const float Lean = Index % 3 == 1 ? Random.FRandRange(26.f, 48.f) : Random.FRandRange(0.f, 9.f);
				const float Way = Random.FRandRange(0.f, 6.28f);
				Stake.Head = Stake.Foot + FVector(FMath::Cos(Way) * Lean, FMath::Sin(Way) * Lean, Random.FRandRange(106.f, 128.f) - Lean * 0.3f);
				if (Stake.bStands)
				{
					Bench.Tube(EMapSurface::BoardGrey, Stake.Foot + (Stake.Foot - Stake.Head) * 0.3f, Stake.Head, Random.FRandRange(8.5f, 11.5f), true);
				}
				else if (Index == 8)
				{
					// Down in the grass, rotted through at the ground.
					Bench.Tube(EMapSurface::BoardGrey, Field.On(X - 10.f, Y + 8.f, 3.f), Field.On(X + 84.f, Y + 62.f, 4.f), 9.f);
				}
				Stakes.Add(Stake);
			}
			for (int32 Index = 0; Index + 1 < Stakes.Num(); ++Index)
			{
				const FStake& A = Stakes[Index];
				// Over a post that is gone the wire runs on, all but on the ground; not over the way through.
				const int32 Next = Stakes[Index + 1].bStands ? Index + 1 : Index + 2;
				if (!A.bStands || !Stakes.IsValidIndex(Next) || Index == 4)
				{
					continue;
				}
				const FStake& B = Stakes[Next];
				for (const float Share : { 0.42f, 0.86f })
				{
					Wire(Bench, FMath::Lerp(A.Foot, A.Head, Share), FMath::Lerp(B.Foot, B.Head, Share), (Next - Index) * Random.FRandRange(11.f, 24.f));
				}
			}
		});
	}

	/** Post and rail along the pig paddock's west: three runs still standing, one lying where it fell, open between them. */
	void PostAndRail(FIronveilMapKit& Kit, const FString& Root, FRandomStream& Random)
	{
		const FVector2D A(706.5, 775.0);
		const FVector2D B(707.5, 812.0);
		const FVector2D Way = (B - A).GetSafeNormal();
		const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.X, Way.Y)));
		const FField Field(Kit, A, Yaw);
		const FBench& Bench = Field.Bench;
		struct FStretchOfRails
		{
			float From;
			float To;
			bool bDown;
		};
		const FStretchOfRails Runs[] = { { 120.f, 700.f, false }, { 1230.f, 1410.f, true }, { 1980.f, 2560.f, false }, { 2960.f, 3620.f, false } };
		Merged(Kit, Root, TEXT("SL_PostAndRail"), [&]()
		{
			for (const FStretchOfRails& Run : Runs)
			{
				const int32 Bays = FMath::Max(1, FMath::RoundToInt((Run.To - Run.From) / 200.f));
				for (int32 Bay = 0; Bay <= Bays; ++Bay)
				{
					const float X = FMath::Lerp(Run.From, Run.To, static_cast<float>(Bay) / Bays);
					const FVector Foot = Field.On(X, 0.f);
					if (Run.bDown)
					{
						// The posts snapped at the ground, the rails under and over them.
						Bench.Beam(EMapSurface::BoardGrey, Field.On(X, 20.f, 5.f), Field.On(X + Random.FRandRange(-14.f, 14.f), 128.f, 8.f), 12.f, 9.f);
						Bench.Beam(EMapSurface::BoardGrey, Foot - FVector(0.f, 0.f, 20.f), Foot + FVector(2.f, 3.f, 13.f), 12.f, 9.f);
					}
					else
					{
						Bench.Beam(EMapSurface::BoardGrey, Foot - FVector(0.f, 0.f, 40.f), Foot + FVector(Random.FRandRange(-3.f, 3.f), Random.FRandRange(-4.f, 6.f), 124.f), 13.f, 9.f, true);
					}
					if (Bay == Bays)
					{
						continue;
					}
					const float Next = FMath::Lerp(Run.From, Run.To, static_cast<float>(Bay + 1) / Bays);
					const float Heights[] = { 34.f, 68.f, 104.f };
					for (int32 Rail = 0; Rail < 3; ++Rail)
					{
						if (Run.bDown)
						{
							Bench.Beam(EMapSurface::BoardGrey, Field.On(X - 22.f, 46.f + Rail * 32.f, 11.f), Field.On(Next + 18.f, 40.f + Rail * 34.f + Random.FRandRange(-12.f, 12.f), 10.f), 10.f, 3.6f);
							continue;
						}
						// One rail in five hangs by one end.
						const bool bLoose = Random.FRand() < 0.16f;
						const FVector From = Foot + FVector(-9.f, -6.6f, Heights[Rail] + Random.FRandRange(-2.f, 2.f));
						const FVector To = Field.On(Next + 9.f, -6.6f, bLoose ? 5.f : Heights[Rail] + Random.FRandRange(-2.f, 2.f));
						Bench.Beam(EMapSurface::BoardGrey, From, To, 3.6f, 10.5f);
					}
					if (!Run.bDown)
					{
						Stop(Field, Foot, Field.On(Next, 0.f), 108.f);
					}
				}
				Kit.Reserve(Field.Map((Run.From + Run.To) * 0.5f, 0.f), FVector2D((Run.To - Run.From) / 200.0, 0.25), Yaw, 0.2);
			}
		});
	}

	/** Woven stock wire on split posts (the rough ground's west side): three lengths, each sagging between its posts, the last pulled down flat. */
	void StockWire(FIronveilMapKit& Kit, const FString& Root, FRandomStream& Random)
	{
		// Local X runs north from its south end.
		const FField Field(Kit, FVector2D(821.0, 734.0), 0.f);
		const FBench& Bench = Field.Bench;
		struct FLengthOfWire
		{
			float From;
			float To;
			bool bDown;
		};
		const FLengthOfWire Runs[] = { { 0.f, 750.f, false }, { 1240.f, 1510.f, true }, { 1930.f, 2690.f, false } };
		const float Strands[] = { 8.f, 22.f, 38.f, 58.f, 84.f };
		Merged(Kit, Root, TEXT("SL_StockWire"), [&]()
		{
			for (const FLengthOfWire& Run : Runs)
			{
				const int32 Bays = FMath::Max(1, FMath::RoundToInt((Run.To - Run.From) / 260.f));
				FVector LastFoot = FVector::ZeroVector;
				FVector LastHead = FVector::ZeroVector;
				for (int32 Bay = 0; Bay <= Bays; ++Bay)
				{
					const float X = FMath::Lerp(Run.From, Run.To, static_cast<float>(Bay) / Bays);
					const FVector Foot = Field.On(X, Random.FRandRange(-6.f, 6.f));
					const float Lean = Run.bDown ? 96.f : Random.FRandRange(-12.f, 12.f);
					const FVector Head = Foot + FVector(Random.FRandRange(-6.f, 6.f), Lean, Run.bDown ? 34.f : 116.f);
					Bench.Beam(EMapSurface::WoodDark, Foot + (Foot - Head) * 0.3f, Head, Random.FRandRange(8.f, 11.f), Random.FRandRange(7.f, 10.f), !Run.bDown);
					if (Bay > 0)
					{
						const float Sag = Run.bDown ? 14.f : Random.FRandRange(7.f, 17.f);
						auto Knot = [&](float Along, float Up)
						{
							const FVector P = FMath::Lerp(LastFoot, Foot, Along) + (FMath::Lerp(LastHead - LastFoot, Head - Foot, Along)) * (Up / 116.f);
							// Pulled down between its posts, most at the top.
							return P - FVector(0.f, 0.f, 4.f * Sag * Along * (1.f - Along) * (Up / 84.f)) + FVector(0.f, -5.f, 0.f);
						};
						constexpr int32 Stays = 9;
						for (int32 Stay = 0; Stay < Stays; ++Stay)
						{
							const float A = static_cast<float>(Stay) / Stays;
							Bench.Beam(EMapSurface::Galvanised, Knot(A, Strands[0]), Knot(A, Strands[UE_ARRAY_COUNT(Strands) - 1]), 0.6f, 0.6f);
							if (Stay % 3 == 0)
							{
								for (const float Up : Strands)
								{
									Bench.Beam(EMapSurface::Galvanised, Knot(A, Up), Knot(FMath::Min(1.f, A + 3.f / Stays), Up), 0.7f, 0.7f);
								}
							}
						}
						if (!Run.bDown)
						{
							Stop(Field, LastFoot, Foot, 84.f);
						}
					}
					LastFoot = Foot;
					LastHead = Head;
				}
				Kit.Reserve(Field.Map((Run.From + Run.To) * 0.5f, 0.f), FVector2D((Run.To - Run.From) / 200.0, 0.3), 0.f, 0.2);
			}
		});
	}

	// -----------------------------------------------------------------------------------------------------------------

	/**
	 * The yard's back wall, from behind the hut out toward the field, higher than a man: blockwork between concrete posts, its render
	 * coming away, a hole broken in one bay and closed with rusted sheets on rails, the last length sheeted from the start,
	 * barbed wire along its top. Both its ends stand clear, to walk round.
	 */
	void YardWall(FIronveilMapKit& Kit, const FString& Root, const FVector2D& From, const FVector2D& To, FRandomStream& Random)
	{
		const FVector2D Way = (To - From).GetSafeNormal();
		const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.X, Way.Y)));
		const float Length = static_cast<float>(FVector2D::Distance(From, To) * 100.0);
		if (!Free(Kit, TEXT("yard wall"), (From + To) * 0.5, Yaw, FVector2D(Length / 200.0, 0.35)) || !Kit.Allow(TEXT("Yard wall")))
		{
			return;
		}
		const FField Field(Kit, From, Yaw);
		constexpr float High = 226.f;
		constexpr float Thick = 14.f;
		constexpr int32 Bays = 4;
		constexpr int32 Broken = 1;
		const float Bay = Length / Bays;
		float Base = -UE_BIG_NUMBER;
		float Lowest = UE_BIG_NUMBER;
		for (float X = 0.f; X <= Length; X += 50.f)
		{
			Base = FMath::Max(Base, Field.Under(X, 0.f));
			Lowest = FMath::Min(Lowest, Field.Under(X, 0.f));
		}
		const FBench Bench{ Kit, Field.Bench.Frame.Child(FVector(0.f, 0.f, Base), 0.f) };
		const float Down = Base - Lowest + 30.f;
		Merged(Kit, Root, TEXT("SL_YardWall"), [&]()
		{
			for (int32 Post = 0; Post <= Bays; ++Post)
			{
				const float X = Post * Bay;
				const float Top = High + 16.f + Random.FRandRange(-2.f, 2.f);
				Bench.Box(EMapSurface::Precast, FVector(X, 0.f, (Top - Down) * 0.5f), FVector(17.f, 20.f, Top + Down), Turned(0.f, 0.f, Random.FRandRange(-0.7f, 0.7f)), true);
				// The cranked head its wires run through.
				Bench.Beam(EMapSurface::Precast, FVector(X, 0.f, Top - 4.f), FVector(X, 24.f, Top + 26.f), 13.f, 11.f);
			}
			for (int32 Index = 0; Index < Bays; ++Index)
			{
				const float X0 = Index * Bay + 8.f;
				const float X1 = (Index + 1) * Bay - 8.f;
				const float Middle = (X0 + X1) * 0.5f;
				if (Index == Bays - 1)
				{
					// Sheets nailed to three rails, each lapped over the last, one torn at its foot.
					for (const float Z : { 26.f, 118.f, High - 16.f })
					{
						Bench.Box(EMapSurface::WoodDark, FVector(Middle, 5.f, Z), FVector(X1 - X0 + 4.f, 7.f, 10.f));
					}
					const int32 Sheets = 3;
					for (int32 Sheet = 0; Sheet < Sheets; ++Sheet)
					{
						const float Wide = (X1 - X0) / Sheets;
						const float Tall = High + 4.f + Random.FRandRange(-9.f, 7.f);
						Bench.Box(Sheet == 1 ? EMapSurface::TinRust : EMapSurface::Galvanised, FVector(X0 + (Sheet + 0.5f) * Wide, -0.5f - (Sheet % 2) * 2.8f, Tall * 0.5f - 5.f), FVector(Wide + 6.f, 3.f, Tall),
							Turned(Random.FRandRange(-0.8f, 0.8f), 0.f, 0.f));
					}
					Kit.Solid(Bench.Frame, FVector(Middle, 2.f, (High - Down) * 0.5f), FVector(X1 - X0 + 8.f, 12.f, High + Down));
					continue;
				}
				const EMapSurface Render = EMapSurface::ConcreteDark;
				if (Index != Broken)
				{
					Bench.Box(Render, FVector(Middle, 0.f, (High - Down) * 0.5f), FVector(X1 - X0 + 2.f, Thick, High + Down), FQuat::Identity, true);
					Bench.Box(EMapSurface::Concrete, FVector(Middle, 0.f, High + 3.f), FVector(X1 - X0 + 2.f, Thick + 9.f, 7.f), FQuat::Identity, true);
					continue;
				}
				// The broken bay: whole to 80 cm, over that stepped back block by block to the hole.
				constexpr float Block = 45.f;
				constexpr float CourseHigh = 22.5f;
				Bench.Box(Render, FVector(Middle, 0.f, (81.f - Down) * 0.5f), FVector(X1 - X0 + 2.f, Thick, 81.f + Down), FQuat::Identity, true);
				const float Reach[] = { 52.f, 74.f, 52.f, 30.f, 52.f, 74.f, 97.f };
				for (int32 Row = 0; Row < UE_ARRAY_COUNT(Reach) && 81.f + Row * CourseHigh < High - 4.f; ++Row)
				{
					const float Z = 81.f + (Row + 0.5f) * CourseHigh;
					const float LeftReach = Reach[Row];
					const float RightReach = Reach[(Row + 3) % UE_ARRAY_COUNT(Reach)] * 0.7f + Block * 0.3f;
					Bench.Box(EMapSurface::Concrete, FVector(X0 + LeftReach * 0.5f, 0.f, Z), FVector(LeftReach, Thick - 2.4f, CourseHigh - 0.9f));
					Bench.Box(EMapSurface::Concrete, FVector(X1 - RightReach * 0.5f, 0.f, Z), FVector(RightReach, Thick - 2.4f, CourseHigh - 0.9f));
				}
				// The repair, from the yard: two scaffold rails wired across and three odd sheets on them, lapped anyhow.
				for (const float Z : { 104.f, 196.f })
				{
					Bench.Tube(EMapSurface::Galvanised, FVector(X0 - 20.f, -12.f, Z), FVector(X1 + 22.f, -11.f, Z + 3.f), 4.8f);
				}
				const float SheetWide = 88.f;
				const EMapSurface Looks[] = { EMapSurface::TinRust, EMapSurface::TinBlue, EMapSurface::TinRust };
				for (int32 Sheet = 0; Sheet < 3; ++Sheet)
				{
					const float X = Middle + (Sheet - 1) * (SheetWide - 12.f) + Random.FRandRange(-5.f, 5.f);
					const float Tall = Sheet == 1 ? 178.f : 166.f + Random.FRandRange(-8.f, 10.f);
					Bench.Box(Looks[Sheet], FVector(X, -16.4f - (Sheet == 1 ? 3.2f : 0.f), 62.f + Tall * 0.5f + (Sheet == 1 ? -14.f : 4.f)), FVector(SheetWide, 3.f, Tall), Turned(Sheet == 1 ? -3.4f : Random.FRandRange(-1.6f, 1.6f), 0.f, 0.f));
				}
				Kit.Solid(Bench.Frame, FVector(Middle, -4.f, 81.f + (High - 81.f) * 0.5f), FVector(X1 - X0 + 8.f, 22.f, High - 81.f + 10.f));
				// Its blocks where they fell, on the field's side.
				for (int32 Fallen = 0; Fallen < 7; ++Fallen)
				{
					const float X = Middle + Random.FRandRange(-90.f, 90.f);
					const float Y = 26.f + Random.FRandRange(0.f, 74.f);
					Bench.Box(EMapSurface::Concrete, FVector(X, Y, Field.Under(X, Y) - Base + 4.f), FVector(44.f * (Fallen % 3 == 0 ? 0.5f : 1.f), 12.f, 21.f), Turned(Random.FRandRange(-20.f, 20.f), Random.FRandRange(0.f, 180.f), Random.FRandRange(50.f, 96.f)));
				}
			}
			// Three strands along the cranked heads, and a coil hung on the last post and trailing down the sheets.
			for (int32 Index = 0; Index < Bays; ++Index)
			{
				for (int32 Strand = 0; Strand < 3; ++Strand)
				{
					const float Y = 5.f + Strand * 9.f;
					const float Z = High + 19.f + Strand * 11.f;
					if (Index == 0 && Strand == 1)
					{
						// Parted: its end hangs down the wall.
						Wire(Bench, FVector(0.f, Y, Z), FVector(Bay * 0.45f, -12.f, 128.f), 14.f);
						continue;
					}
					Wire(Bench, FVector(Index * Bay, Y, Z), FVector((Index + 1) * Bay, Y, Z), Random.FRandRange(3.f, 9.f));
				}
			}
			const FVector Hung(Length - Bay + 4.f, -15.f, High - 34.f);
			for (int32 Loop = 0; Loop < 4; ++Loop)
			{
				constexpr int32 Around = 12;
				const float Radius = 25.f + Loop * 2.2f;
				for (int32 Part = 0; Part < Around; ++Part)
				{
					auto On = [&](int32 Index)
					{
						const float Angle = UE_TWO_PI * Index / Around + Loop * 0.4f;
						return Hung + FVector(FMath::Cos(Angle) * Radius + Loop * 1.6f, -Loop * 1.7f + FMath::Sin(Angle * 2.f) * 2.f, FMath::Sin(Angle) * Radius - Loop * 2.f);
					};
					Bench.Beam(EMapSurface::RustDark, On(Part), On(Part + 1), 0.8f, 0.8f);
				}
			}
		});
		Kit.Reserve((From + To) * 0.5, FVector2D(Length / 200.0 + 0.1, 0.5), Yaw, 0.3);
	}

	// -----------------------------------------------------------------------------------------------------------------
	// The farmyard.

	/** A two-wheeled farm cart standing on its shafts, spoked wheels, the tailboard down, sacks left in it. */
	void FarmCart(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		constexpr float L = 250.f;
		constexpr float W = 124.f;
		constexpr float Axle = 62.f;
		if (!Free(Kit, TEXT("farm cart"), Center, Yaw, FVector2D(1.4, 0.95)) || !Kit.Allow(TEXT("Farm cart")))
		{
			return;
		}
		const FBench Level{ Kit, FMapFrame(Ground(Kit, Center), Yaw) };
		// Tipped forward on to its shafts about the axle.
		const FBench Bench{ Kit, FMapFrame(FTransform(Turned(-13.f, 0.f, 0.f), FVector(0.f, 0.f, Axle)) * Level.Frame.Transform) };
		for (const float Side : { -1.f, 1.f })
		{
			Bench.Beam(EMapSurface::WoodDark, FVector(-L * 0.5f, Side * 38.f, 12.f), FVector(L * 0.5f + 20.f, Side * 38.f, 12.f), 8.f, 11.f);
			// The shafts, drawn in and bowed toward their ends.
			Bench.Beam(EMapSurface::Wood, FVector(L * 0.5f - 30.f, Side * 40.f, 10.f), FVector(L * 0.5f + 90.f, Side * 35.f, 6.f), 6.f, 8.f);
			Bench.Beam(EMapSurface::Wood, FVector(L * 0.5f + 88.f, Side * 35.f, 6.f), FVector(L * 0.5f + 182.f, Side * 31.f, 2.f), 5.f, 6.4f);
			// The sides: three planks between raves, outraked, faded blue.
			for (int32 Plank = 0; Plank < 3; ++Plank)
			{
				Bench.Box(EMapSurface::PaintBlue, FVector(0.f, Side * (W * 0.5f + 1.f + Plank * 2.f), 30.f + Plank * 14.6f), FVector(L, 2.8f, 13.6f), Turned(0.f, 0.f, Side * -8.f));
			}
			for (const float X : { -L * 0.5f + 5.f, -40.f, 40.f, L * 0.5f - 5.f })
			{
				Bench.Beam(EMapSurface::WoodDark, FVector(X, Side * (W * 0.5f - 1.f), 12.f), FVector(X, Side * (W * 0.5f + 7.6f), 70.f), 6.f, 5.f);
			}
			Bench.Box(EMapSurface::WoodDark, FVector(0.f, Side * (W * 0.5f + 8.f), 72.f), FVector(L + 8.f, 7.f, 5.f));
			// The wheel: hub, twelve spokes and six felloes under an iron tyre.
			constexpr float Radius = 60.f;
			const float Y = Side * (W * 0.5f + 15.f);
			Level.Tube(EMapSurface::WoodDark, FVector(0.f, Y - Side * 9.f, Axle), FVector(0.f, Y + Side * 11.f, Axle), 21.f);
			Level.Tube(EMapSurface::RustDark, FVector(0.f, Y + Side * 9.f, Axle), FVector(0.f, Y + Side * 14.f, Axle), 12.f);
			constexpr int32 Spokes = 12;
			for (int32 Spoke = 0; Spoke < Spokes; ++Spoke)
			{
				const float Angle = UE_TWO_PI * (Spoke + 0.3f) / Spokes;
				const FVector Out(FMath::Cos(Angle), 0.f, FMath::Sin(Angle));
				Level.Beam(EMapSurface::PaintRed, FVector(0.f, Y, Axle) + Out * 9.f, FVector(0.f, Y + Side * 3.f, Axle) + Out * (Radius - 8.f), 4.4f, 4.f);
			}
			constexpr int32 Felloes = 24;
			for (int32 Part = 0; Part < Felloes; ++Part)
			{
				const float A = UE_TWO_PI * Part / Felloes;
				const float B = UE_TWO_PI * (Part + 1) / Felloes;
				auto Rim = [&](float Angle, float Reach) { return FVector(FMath::Cos(Angle) * Reach, Y + Side * 3.f, Axle + FMath::Sin(Angle) * Reach); };
				Level.Beam(EMapSurface::PaintRed, Rim(A, Radius - 6.f), Rim(B, Radius - 6.f), 7.f, 9.f);
				Level.Beam(EMapSurface::RustDark, Rim(A, Radius), Rim(B, Radius), 7.6f, 1.8f);
			}
		}
		Level.Tube(EMapSurface::RustDark, FVector(0.f, -W * 0.5f - 14.f, Axle), FVector(0.f, W * 0.5f + 14.f, Axle), 6.f);
		for (int32 Plank = 0; Plank < 8; ++Plank)
		{
			Bench.Box(EMapSurface::Wood, FVector(0.f, -W * 0.5f + (Plank + 0.5f) * W / 8.f, 20.f + Random.FRandRange(-0.4f, 0.4f)), FVector(L - 2.f, W / 8.f - 0.8f, 4.f));
		}
		// The headboard, and the tailboard hanging from its hooks.
		for (int32 Plank = 0; Plank < 3; ++Plank)
		{
			Bench.Box(EMapSurface::PaintBlue, FVector(L * 0.5f + 1.f, 0.f, 30.f + Plank * 14.6f), FVector(2.8f, W + 4.f, 13.6f));
			Bench.Box(EMapSurface::PaintBlue, FVector(-L * 0.5f - 6.f - Plank * 1.4f, 0.f, 8.f - Plank * 14.6f), FVector(2.8f, W - 6.f, 13.6f), Turned(6.f, 0.f, 0.f));
		}
		for (int32 Sack = 0; Sack < 3; ++Sack)
		{
			Bench.Kit.Mesh(EMapMesh::Sandbag, FTransform(Bench.Frame.Rotation(Turned(Random.FRandRange(-4.f, 4.f), 78.f + Sack * 17.f, 0.f)), Bench.Frame.World(FVector(62.f - Sack * 47.f, -8.f + Sack * 13.f, 35.f)), FVector(0.86f, 0.9f, 0.95f)),
				EMapCollision::None, EMapCull::Prop);
		}
		Kit.Solid(Bench.Frame, FVector(0.f, 0.f, 42.f), FVector(L, W + 14.f, 62.f));
		Kit.Solid(Level.Frame, FVector(0.f, 0.f, Axle), FVector(112.f, W + 46.f, 2.f * Axle));
		Kit.Reserve(Center, FVector2D(1.5, 0.95), Yaw, 0.2);
	}

	/** A saw horse with a trunk across it, sawn half through, the bow saw left in the cut and rounds and dust under it. */
	void SawHorse(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		// Beside the house's woodpile, inside the strip kept clear round the house: Free would refuse it.
		if (!Kit.Allow(TEXT("Saw horse")))
		{
			return;
		}
		const FField Field(Kit, Center, Yaw);
		const FBench Bench{ Kit, FMapFrame(Ground(Kit, Center), Yaw) };
		for (const float X : { -46.f, 46.f })
		{
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Beam(EMapSurface::Wood, FVector(X + Side * 3.4f, Side * 40.f, -4.f), FVector(X + Side * 3.4f, -Side * 27.f, 92.f), 6.f, 7.f);
			}
		}
		for (const float Side : { -1.f, 1.f })
		{
			Bench.Beam(EMapSurface::Wood, FVector(-58.f, Side * 28.f, 22.f), FVector(58.f, Side * 28.f, 22.f), 3.f, 8.f);
		}
		Bench.Tube(EMapSurface::WoodDark, FVector(-96.f, 0.f, 71.f), FVector(14.f, 1.f, 72.f), 21.f);
		Bench.Tube(EMapSurface::WoodDark, FVector(15.2f, 1.f, 72.f), FVector(104.f, 0.f, 70.f), 20.4f);
		// The saw: its blade in the cut, a tube bow over it.
		Bench.Box(EMapSurface::Metal, FVector(14.6f, 2.f, 76.f), FVector(0.5f, 92.f, 3.2f), Turned(0.f, 0.f, 9.f));
		const FVector Bow[] = { FVector(14.6f, -44.f, 69.f), FVector(14.6f, -40.f, 92.f), FVector(14.6f, -14.f, 104.f), FVector(14.6f, 26.f, 110.f), FVector(14.6f, 45.f, 97.f), FVector(14.6f, 48.f, 84.f) };
		for (int32 Part = 0; Part + 1 < UE_ARRAY_COUNT(Bow); ++Part)
		{
			Bench.Tube(EMapSurface::PaintRed, Bow[Part], Bow[Part + 1], 2.4f);
		}
		// Rounds rolled where they dropped, and the dust.
		for (int32 Round = 0; Round < 5; ++Round)
		{
			const float X = 74.f + Random.FRandRange(-20.f, 46.f);
			const float Y = -34.f + Round * 25.f;
			const float Size = Random.FRandRange(17.f, 22.f);
			const float Way = Random.FRandRange(0.f, UE_PI);
			const FVector Foot(X, Y, Field.Under(X, Y) - Field.Under(0.f, 0.f) + Size * 0.46f);
			const FVector Half(FMath::Cos(Way) * 16.f, FMath::Sin(Way) * 16.f, 0.f);
			Bench.Tube(EMapSurface::WoodDark, Foot - Half, Foot + Half, Size);
		}
		for (int32 Dust = 0; Dust < 4; ++Dust)
		{
			const float X = 14.f + Random.FRandRange(-16.f, 16.f);
			const float Y = Random.FRandRange(-34.f, 34.f);
			Bench.Box(EMapSurface::FloorBoards, FVector(X, Y, Field.Under(X, Y) - Field.Under(0.f, 0.f) + 0.3f), FVector(Random.FRandRange(26.f, 44.f), Random.FRandRange(20.f, 34.f), 1.6f), Turned(0.f, Random.FRandRange(0.f, 180.f), 0.f));
		}
		Kit.Solid(Bench.Frame, FVector(4.f, 0.f, 46.f), FVector(200.f, 60.f, 92.f));
		Kit.Reserve(Center, FVector2D(1.05, 0.5), Yaw, 0.2);
	}

	/** Milk churns on a stand of sleepers at lorry height by the yard's gate, one on the ground without its lid. */
	void ChurnStand(FIronveilMapKit& Kit, const FVector2D& Center, float Yaw, FRandomStream& Random)
	{
		// Its back to the garden wall, inside the strip kept clear along it: Free would refuse it.
		if (!Kit.Allow(TEXT("Churn stand")))
		{
			return;
		}
		const FBench Bench{ Kit, FMapFrame(Ground(Kit, Center), Yaw) };
		constexpr float L = 176.f;
		constexpr float D = 84.f;
		constexpr float High = 64.f;
		for (const float X : { -L * 0.5f + 16.f, L * 0.5f - 16.f })
		{
			for (const float Z : { 8.f, 32.f })
			{
				Bench.Box(EMapSurface::WoodDark, FVector(X, 0.f, Z - 8.f), FVector(24.f, D - 6.f, 24.f), Turned(0.f, Random.FRandRange(-2.f, 2.f), 0.f));
			}
		}
		for (int32 Plank = 0; Plank < 4; ++Plank)
		{
			Bench.Box(EMapSurface::Wood, FVector(Random.FRandRange(-3.f, 3.f), -D * 0.5f + (Plank + 0.5f) * D / 4.f, High - 14.f), FVector(L, D / 4.f - 1.4f, 12.f), Turned(0.f, Random.FRandRange(-0.6f, 0.6f), 0.f));
		}
		Kit.Solid(Bench.Frame, FVector(0.f, 0.f, High * 0.5f - 6.f), FVector(L, D, High - 4.f));
		auto Churn = [&](const FVector& Foot, bool bLid)
		{
			const EMapSurface Look = EMapSurface::Metal;
			Bench.Tube(Look, Foot, Foot + FVector(0.f, 0.f, 46.f), 33.f);
			Bench.Tube(Look, Foot + FVector(0.f, 0.f, 46.f), Foot + FVector(0.f, 0.f, 51.f), 28.f);
			Bench.Tube(Look, Foot + FVector(0.f, 0.f, 51.f), Foot + FVector(0.f, 0.f, 64.f), 21.f);
			for (const float Z : { 1.f, 24.f, 45.f })
			{
				Bench.Tube(Look, Foot + FVector(0.f, 0.f, Z), Foot + FVector(0.f, 0.f, Z + 2.f), 34.6f);
			}
			if (bLid)
			{
				Bench.Tube(Look, Foot + FVector(0.f, 0.f, 64.f), Foot + FVector(0.f, 0.f, 68.f), 26.f);
				Bench.Tube(Look, Foot + FVector(0.f, 0.f, 68.f), Foot + FVector(0.f, 0.f, 71.f), 9.f);
			}
			else
			{
				Bench.Tube(EMapSurface::PaintBlack, Foot + FVector(0.f, 0.f, 63.6f), Foot + FVector(0.f, 0.f, 64.4f), 18.f);
			}
			for (const float Side : { -1.f, 1.f })
			{
				Bench.Beam(Look, Foot + FVector(Side * 15.f, 0.f, 42.f), Foot + FVector(Side * 19.f, 0.f, 55.f), 5.f, 1.8f);
				Bench.Beam(Look, Foot + FVector(Side * 19.f, 0.f, 54.f), Foot + FVector(Side * 10.f, 0.f, 60.f), 5.f, 1.8f);
			}
		};
		Churn(FVector(-58.f, 6.f, High - 8.f), true);
		Churn(FVector(-20.f, -8.f, High - 8.f), true);
		Churn(FVector(24.f, 10.f, High - 8.f), true);
		Churn(FVector(L * 0.5f + 26.f, -14.f, 0.f), false);
		Kit.Solid(Bench.Frame, FVector(-17.f, 0.f, High + 24.f), FVector(118.f, 50.f, 66.f));
		Kit.Solid(Bench.Frame, FVector(L * 0.5f + 26.f, -14.f, 32.f), FVector(32.f, 32.f, 64.f));
		Kit.Reserve(Center, FVector2D(1.1, 0.5), Yaw, 0.2);
	}
}

void IronveilMapFarmland::Build(FIronveilMapKit& Kit, const FString& MergeRoot, const IronveilMapScans::FLibrary& Scans)
{
	using namespace IronveilMapFarmlandDetail;
	// Its own stream, so nothing placed after it changes its picks.
	FRandomStream Random(2053);
	StockPen(Kit, MergeRoot, FVector2D(637.0, 741.0), Random);
	RuinedCorner(Kit, MergeRoot, FVector2D(742.0, 813.0), Random);
	SilageClamp(Kit, MergeRoot, FVector2D(741.5, 777.5), Scans, Random);
	GroundedVan(Kit, MergeRoot, FVector2D(672.0, 697.5), Random);
	StandpipeTrough(Kit, MergeRoot, FVector2D(832.0, 741.0), Random);
	SlackWire(Kit, MergeRoot, Random);
	PostAndRail(Kit, MergeRoot, Random);
	StockWire(Kit, MergeRoot, Random);
	Merged(Kit, MergeRoot, TEXT("SL_GrazingFence"), [&]()
	{
		using IronveilMapBarriers::ERun;
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, FVector2D(618.0, 720.0), FVector2D(624.0, 720.2), {}, 331, false, 0.f);
		IronveilMapBarriers::Run(Kit, ERun::BoardFence, FVector2D(636.0, 720.1), FVector2D(642.0, 720.0), {}, 332, false, 0.f);
	});
	// From the barn's side to the hut's, so its repair faces the yard and its barbed wire leans out over the field.
	YardWall(Kit, MergeRoot, FVector2D(780.1, 756.0), FVector2D(780.1, 765.6), Random);
	Merged(Kit, MergeRoot, TEXT("SL_YardWork"), [&]()
	{
		// Between the house's gable and the side road's gate, clear of the way in from it (y 742.7 to 746.3) and the pickup.
		FarmCart(Kit, FVector2D(734.3, 739.0), 12.f, Random);
		SawHorse(Kit, FVector2D(733.1, 743.1), 82.f, Random);
		ChurnStand(Kit, FVector2D(738.95, 740.2), 0.f, Random);
	});
}
