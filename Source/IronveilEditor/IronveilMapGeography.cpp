#include "IronveilMapGeography.h"

#include "Async/ParallelFor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapLayout.h"
#include "IronveilMeshBuilder.h"
#include "ImageUtils.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	/** The map picture's contour interval (cm). */
	constexpr float MapContourStep = 500.f;

	float Hash(int32 X, int32 Y, int32 Seed)
	{
		uint32 N = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
		N = (N ^ (N >> 13)) * 1274126177u;
		return static_cast<float>((N ^ (N >> 16)) & 0xFFFF) / 65535.f;
	}

	/** Smooth value noise, 0..1. */
	float ValueNoise(double X, double Y, int32 Seed)
	{
		const int32 IX = FMath::FloorToInt(X);
		const int32 IY = FMath::FloorToInt(Y);
		const double FX = FMath::SmoothStep(0.0, 1.0, X - IX);
		const double FY = FMath::SmoothStep(0.0, 1.0, Y - IY);
		const double Bottom = FMath::Lerp<double>(Hash(IX, IY, Seed), Hash(IX + 1, IY, Seed), FX);
		const double Top = FMath::Lerp<double>(Hash(IX, IY + 1, Seed), Hash(IX + 1, IY + 1, Seed), FX);
		return static_cast<float>(FMath::Lerp(Bottom, Top, FY));
	}

	float Fbm(double X, double Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f;
		float Weight = 0.5f;
		float Total = 0.f;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += ValueNoise(X, Y, Seed + Octave * 17) * Weight;
			Total += Weight;
			Weight *= 0.5f;
			X *= 2.03;
			Y *= 2.03;
		}
		return Sum / Total;
	}

	double SmoothStep(double Edge0, double Edge1, double X)
	{
		if (Edge0 == Edge1)
		{
			return X < Edge0 ? 0.0 : 1.0;
		}
		const double T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	/** The distance from P to segment AB, and how far along it the nearest point is (0..1). */
	double SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B, double& OutT)
	{
		const FVector2D AB = B - A;
		const double LengthSquared = AB.SizeSquared();
		OutT = LengthSquared > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSquared, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * OutT);
	}

	/** Polyline segments bucketed into 50 m cells, for fast "nearest river / road / coast" questions. */
	class FSegmentIndex
	{
	public:
		struct FSegment
		{
			FVector2D A;
			FVector2D B;
			double HalfA;
			double HalfB;
			float HeightA = 0.f;
			float HeightB = 0.f;
			int32 Owner = 0;
		};

		void Reset()
		{
			Segments.Reset();
			Cells.Reset();
		}

		void Add(const FSegment& Segment, double Reach)
		{
			const int32 Index = Segments.Add(Segment);
			const double MinX = FMath::Min(Segment.A.X, Segment.B.X) - Reach;
			const double MaxX = FMath::Max(Segment.A.X, Segment.B.X) + Reach;
			const double MinY = FMath::Min(Segment.A.Y, Segment.B.Y) - Reach;
			const double MaxY = FMath::Max(Segment.A.Y, Segment.B.Y) + Reach;
			for (int32 CX = CellOf(MinX); CX <= CellOf(MaxX); ++CX)
			{
				for (int32 CY = CellOf(MinY); CY <= CellOf(MaxY); ++CY)
				{
					Cells.FindOrAdd(Key(CX, CY)).Add(Index);
				}
			}
		}

		/** The segment whose edge (distance minus half-width) is nearest P, within the reach it was added with. */
		const FSegment* Nearest(const FVector2D& P, double& OutEdgeDistance, double& OutT) const
		{
			const TArray<int32>* Candidates = Cells.Find(Key(CellOf(P.X), CellOf(P.Y)));
			const FSegment* Best = nullptr;
			OutEdgeDistance = TNumericLimits<double>::Max();
			OutT = 0.0;
			if (!Candidates)
			{
				return nullptr;
			}
			for (const int32 Index : *Candidates)
			{
				const FSegment& Segment = Segments[Index];
				double T = 0.0;
				const double Distance = SegmentDistance(P, Segment.A, Segment.B, T) - FMath::Lerp(Segment.HalfA, Segment.HalfB, T);
				if (Distance < OutEdgeDistance)
				{
					OutEdgeDistance = Distance;
					OutT = T;
					Best = &Segment;
				}
			}
			return Best;
		}

		/** Every segment that may reach P (those added within reach of its cell). */
		template <typename FVisit>
		void ForEachNear(const FVector2D& P, FVisit&& Visit) const
		{
			if (const TArray<int32>* const Candidates = Cells.Find(Key(CellOf(P.X), CellOf(P.Y))))
			{
				for (const int32 Index : *Candidates)
				{
					Visit(Segments[Index]);
				}
			}
		}

	private:
		static constexpr double CellSize = 50.0;
		static int32 CellOf(double Value) { return FMath::FloorToInt(Value / CellSize); }
		static uint64 Key(int32 X, int32 Y) { return (static_cast<uint64>(static_cast<uint32>(X)) << 32) | static_cast<uint32>(Y); }

		TArray<FSegment> Segments;
		TMap<uint64, TArray<int32>> Cells;
	};

	// One map is built per run, so its lookups live here rather than in the header (reset when it is built).
	FSegmentIndex WaterIndex;
	FSegmentIndex RoadIndex;
	/** The paths' segments, apart from the roads', so RoadDistance and everything placed by it never see a path. */
	FSegmentIndex PathIndex;
	FSegmentIndex CoastIndex;
	TArray<FLinearColor> WeightGrid;
	/** The coastline, a closed loop round the island counter-clockwise (map metres, about 2 m apart). */
	TArray<FVector2D> CoastLine;
	/** Signed distance to the coast (metres, positive out at sea) on a grid over the heightfield's extent. */
	TArray<float> SeaGrid;
	int32 SeaGridPoints = 0;
	constexpr double SeaGridSpacing = 2.5;
	/** Farther than this from the coast the distance is only known to be at least this. */
	constexpr double SeaReach = 400.0;

	/**
	 * The island's landform (2026-11-13, second pass, after the user found the first one's hills stood on a flat map
	 * like mounds): one connected landmass. Low ground by the river, on the west island and along the south and
	 * north-west shores; long, gentle slopes up to the mid ground over the middle of the island (Signal Hill's crest,
	 * the palace's rise, Old Town's plateau, the Lookout spur); the land rising again east and north-east, across the
	 * main road, to the ridge along the east coast (two summits of about 53 m, the fort on the saddle between them)
	 * and the north-east summit, which fall to the sea in cliffs. Every rise is reached over a broad transition, never
	 * from flat ground straight up a wall.
	 *
	 * It is a thin-plate spline, the smoothest surface through heights given at each place's ground, along the crests
	 * and valley floors and round the coast (BuildMacroRelief), sampled on a grid over the island in metres; the folds,
	 * gullies and knolls are added on it (RawHeight).
	 */
	TArray<float> MacroGrid;
	constexpr double MacroGridSpacing = 5.0;
	constexpr int32 MacroGridPoints = 301;

	/** A Catmull-Rom blend of four samples, T between the middle two. */
	double CubicBlend(double P0, double P1, double P2, double P3, double T)
	{
		return P1 + 0.5 * T * (P2 - P0 + T * (2.0 * P0 - 5.0 * P1 + 4.0 * P2 - P3 + T * (3.0 * (P1 - P2) + P3 - P0)));
	}

	/** The landform's height at P (cm), smooth (bicubic between the grid's samples); its edge values beyond it. */
	double MacroHeight(const FVector2D& P)
	{
		if (MacroGrid.Num() == 0)
		{
			return 0.0;
		}
		const double GX = FMath::Clamp(P.X / MacroGridSpacing, 0.0, MacroGridPoints - 1.0);
		const double GY = FMath::Clamp(P.Y / MacroGridSpacing, 0.0, MacroGridPoints - 1.0);
		const int32 IX = FMath::Min(FMath::FloorToInt(GX), MacroGridPoints - 2);
		const int32 IY = FMath::Min(FMath::FloorToInt(GY), MacroGridPoints - 2);
		auto At = [](int32 X, int32 Y)
		{
			return static_cast<double>(MacroGrid[FMath::Clamp(Y, 0, MacroGridPoints - 1) * MacroGridPoints + FMath::Clamp(X, 0, MacroGridPoints - 1)]);
		};
		double Rows[4];
		for (int32 Row = 0; Row < 4; ++Row)
		{
			const int32 Y = IY - 1 + Row;
			Rows[Row] = CubicBlend(At(IX - 1, Y), At(IX, Y), At(IX + 1, Y), At(IX + 2, Y), GX - IX);
		}
		return CubicBlend(Rows[0], Rows[1], Rows[2], Rows[3], GY - IY);
	}

	/** How steeply the landform falls at P (rise over run), over 10 m. */
	double MacroSlope(const FVector2D& P)
	{
		const double DX = MacroHeight(P + FVector2D(5.0, 0.0)) - MacroHeight(P - FVector2D(5.0, 0.0));
		const double DY = MacroHeight(P + FVector2D(0.0, 5.0)) - MacroHeight(P - FVector2D(0.0, 5.0));
		return FMath::Sqrt(DX * DX + DY * DY) / 1000.0;
	}

	struct FPaddy
	{
		FVector2D Min;
		FVector2D Max;
	};

	/** The fields (map metres): two small fields of ripe grain, each beside the farm that works it, south of the village
	 * and below the tea slopes. */
	const FPaddy PaddyFields[] = {
		{ { 430.0, 935.0 }, { 485.0, 985.0 } },
		{ { 1030.0, 975.0 }, { 1078.0, 1005.0 } },
	};

	/** The plot of the west field already cut (between its bunds, nearest the farms south of it), its straw stacked. */
	const FPaddy HarvestedPlot = { { 430.0, 935.0 }, { 460.0, 965.0 } };

	/** The bunds between a field's plots run every 30 m from its west and south edges, and along its far edges. */
	constexpr double BundSpacing = 30.0;

	/** The shift of the place being built (FIronveilMapGeography::FScopedShift); zero for everything else. */
	FVector2D GMapPlaceShift = FVector2D::ZeroVector;

	/** Where the river meets the sea, at the south and north ends of the west island (map metres north). */
	constexpr double RiverSouthMouth = 470.0;
	constexpr double RiverNorthMouth = 1050.0;

	/** The river that cuts the west island off: it runs from the north coast to the south coast. */
	double RiverCenterX(double Y)
	{
		return 320.0 + 6.0 * FMath::Sin(2.0 * PI * (Y - RiverSouthMouth) / 290.0 + 0.6) + 2.5 * FMath::Sin(Y / 37.0);
	}

	/** Its half-width (metres): about 21 m, opening out toward both mouths. */
	double RiverHalfWidth(double Y)
	{
		const double Mouth = FMath::Min(Y - RiverSouthMouth, RiverNorthMouth - Y);
		return 21.0 + 2.0 * FMath::Sin(Y / 63.0) + 10.0 * (1.0 - SmoothStep(0.0, 90.0, Mouth));
	}

	/**
	 * The Sundarbans' patch of mangrove swamp in the middle of the south coast: the forest on low mud, a bare mudflat
	 * between it and the sea, and the jetty from the land behind them out across both to the water.
	 */
	const FVector2D SwampCenter(795.0, 265.0);
	const FVector2D SwampHalfSize(100.0, 70.0);

	/** The port's quay, where the sea is deep at once (map metres). */
	bool IsQuay(const FVector2D& P)
	{
		return P.X > 1045.0 && P.X < 1210.0 && P.Y < 280.0;
	}

	/** The ship-breaking yard's beach in the south-west: a shelving tidal flat, fading out into the beaches either side. */
	double TidalFlatWeight(const FVector2D& P)
	{
		return SmoothStep(423.0, 458.0, P.X) * (1.0 - SmoothStep(618.0, 653.0, P.X)) * (1.0 - SmoothStep(320.0, 355.0, P.Y));
	}

	/** The mangroves' muddy shore in the middle of the south coast, fading out into the beaches either side. */
	double MangroveCoastWeight(const FVector2D& P)
	{
		return SmoothStep(665.0, 695.0, P.X) * (1.0 - SmoothStep(895.0, 925.0, P.X)) * (1.0 - SmoothStep(325.0, 360.0, P.Y));
	}

	/**
	 * Where high ground meets the sea: rock falling into the water, no beach (the ridge's east face, the north-east
	 * summit's cliffs, the lighthouse's headland). Beaches everywhere the land comes down low to the shore.
	 */
	double RockCoastWeight(const FVector2D& P)
	{
		return SmoothStep(800.0, 1800.0, MacroHeight(P));
	}
}

bool FIronveilMapGeography::IsRockCoast(const FVector2D& Design) const
{
	return !bFlat && RockCoastWeight(Shifted(Design)) > 0.5;
}

namespace
{

	/** A height that means "the land's own height at the area's middle" (for buildings on hills). */
	constexpr float NaturalLevel = -99999.f;
	/**
	 * A height that means "the ground's height at the area's middle as the areas listed before it leave it": a terrace
	 * beside another place's levelled ground, level with the lane in front of it where that ground has moved the land.
	 */
	constexpr float GroundLevel = -99998.f;

	/**
	 * The coast: a closed curve through these points (map metres, counter-clockwise from the south-west), so the island
	 * is roughly round and compact, the ship-breaking beach, the mangroves' mud and the port's quay run along the south, the
	 * upland meets the sea in the east and the west island's beach curves round its west side between the river's
	 * two mouths.
	 */
	const FVector2D CoastPoints[] = {
		{ 450.0, 200.0 }, { 530.0, 178.0 }, { 640.0, 170.0 }, { 760.0, 167.0 }, { 880.0, 168.0 }, { 990.0, 172.0 }, { 1040.0, 177.0 }, { 1130.0, 178.0 },
		{ 1215.0, 178.0 }, { 1290.0, 212.0 }, { 1332.0, 295.0 }, { 1346.0, 420.0 }, { 1352.0, 560.0 }, { 1350.0, 720.0 }, { 1342.0, 880.0 }, { 1322.0, 1020.0 },
		{ 1288.0, 1140.0 }, { 1232.0, 1238.0 }, { 1150.0, 1308.0 }, { 1040.0, 1350.0 }, { 900.0, 1370.0 }, { 760.0, 1370.0 }, { 640.0, 1352.0 }, { 530.0, 1318.0 },
		{ 440.0, 1265.0 }, { 375.0, 1190.0 }, { 335.0, 1110.0 }, { 312.0, 1050.0 }, { 262.0, 1040.0 }, { 205.0, 995.0 }, { 162.0, 920.0 }, { 138.0, 830.0 },
		{ 133.0, 740.0 }, { 142.0, 650.0 }, { 162.0, 565.0 }, { 200.0, 505.0 }, { 255.0, 475.0 }, { 312.0, 468.0 }, { 330.0, 400.0 }, { 355.0, 320.0 },
		{ 395.0, 245.0 },
	};

	/** Builds Coast from CoastPoints (a closed Catmull-Rom curve), then the signed distance grid. */
	void BuildCoast(double Margin)
	{
		CoastLine.Reset();
		const int32 Count = UE_ARRAY_COUNT(CoastPoints);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D& P0 = CoastPoints[(Index + Count - 1) % Count];
			const FVector2D& P1 = CoastPoints[Index];
			const FVector2D& P2 = CoastPoints[(Index + 1) % Count];
			const FVector2D& P3 = CoastPoints[(Index + 2) % Count];
			const int32 Steps = FMath::Max(2, FMath::CeilToInt(FVector2D::Distance(P1, P2) / 2.0));
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const double T = static_cast<double>(Step) / Steps;
				const double T2 = T * T;
				const double T3 = T2 * T;
				CoastLine.Add(0.5 * ((2.0 * P1) + (-P0 + P2) * T + (2.0 * P0 - 5.0 * P1 + 4.0 * P2 - P3) * T2 + (-P0 + 3.0 * P1 - 3.0 * P2 + P3) * T3));
			}
		}
		// A little natural raggedness along it, more on the rocky and mangrove shores than on the sand.
		for (FVector2D& Point : CoastLine)
		{
			const double Ragged = IsQuay(Point) ? 0.0 : (FIronveilMapGeography::IsMangroveCoast(Point) ? 7.0 : 3.5);
			Point += FVector2D((ValueNoise(Point.X / 23.0, Point.Y / 23.0, 401) - 0.5) * Ragged, (ValueNoise(Point.X / 23.0, Point.Y / 23.0, 409) - 0.5) * Ragged);
		}
		CoastIndex.Reset();
		for (int32 Index = 0; Index < CoastLine.Num(); ++Index)
		{
			FSegmentIndex::FSegment Segment;
			Segment.A = CoastLine[Index];
			Segment.B = CoastLine[(Index + 1) % CoastLine.Num()];
			Segment.HalfA = 0.0;
			Segment.HalfB = 0.0;
			CoastIndex.Add(Segment, SeaReach);
		}

		// The land is inside the loop (crossings counted along each grid row), the distance from the nearest segment.
		SeaGridPoints = FMath::RoundToInt((FIronveilMapGeography::MapSize + Margin * 2.0) / SeaGridSpacing) + 1;
		SeaGrid.SetNumUninitialized(SeaGridPoints * SeaGridPoints);
		ParallelFor(SeaGridPoints, [Margin](int32 IY)
		{
			const double Y = -Margin + IY * SeaGridSpacing;
			TArray<double> Crossings;
			for (int32 Index = 0; Index < CoastLine.Num(); ++Index)
			{
				const FVector2D& A = CoastLine[Index];
				const FVector2D& B = CoastLine[(Index + 1) % CoastLine.Num()];
				if ((A.Y <= Y) != (B.Y <= Y))
				{
					Crossings.Add(A.X + (Y - A.Y) / (B.Y - A.Y) * (B.X - A.X));
				}
			}
			Crossings.Sort();
			for (int32 IX = 0; IX < SeaGridPoints; ++IX)
			{
				const FVector2D P(-Margin + IX * SeaGridSpacing, Y);
				int32 Left = 0;
				while (Left < Crossings.Num() && Crossings[Left] < P.X)
				{
					++Left;
				}
				const bool bLand = (Left % 2) == 1;
				double Edge = 0.0;
				double T = 0.0;
				const double Distance = CoastIndex.Nearest(P, Edge, T) ? FMath::Min(Edge, SeaReach) : SeaReach;
				SeaGrid[IY * SeaGridPoints + IX] = static_cast<float>(bLand ? -Distance : Distance);
			}
		});
	}

	/** One of the landform's control heights. */
	struct FMacroPoint
	{
		double X;
		double Y;
		/** Metres over the sea. */
		double Height;
	};

	/**
	 * The landform's height at the shore (m): low where there are beaches, as high as the land behind it where the ridge
	 * and the north-east summit meet the sea in cliffs (the coast's shaping then cuts the cliff), a bluff on the
	 * north-east shore and a low one round the lighthouse's headland.
	 */
	double CoastTopHeight(const FVector2D& P)
	{
		if (P.X > 1225.0 && P.Y > 300.0 && P.Y < 1260.0)
		{
			// North along the east coast: (map metres north, cliff height).
			const FVector2D Cliffs[] = { { 300.0, 3.0 }, { 380.0, 12.0 }, { 460.0, 24.0 }, { 560.0, 36.0 }, { 660.0, 42.0 }, { 760.0, 38.0 }, { 860.0, 33.0 },
				{ 960.0, 38.0 }, { 1060.0, 44.0 }, { 1160.0, 36.0 }, { 1260.0, 20.0 } };
			for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Cliffs); ++Index)
			{
				if (P.Y <= Cliffs[Index + 1].X)
				{
					return FMath::Lerp(Cliffs[Index].Y, Cliffs[Index + 1].Y, (P.Y - Cliffs[Index].X) / (Cliffs[Index + 1].X - Cliffs[Index].X));
				}
			}
		}
		if (P.Y > 1180.0 && P.X > 980.0)
		{
			return 3.0 + 15.0 * FMath::Clamp((P.X - 980.0) / 250.0, 0.0, 1.0);
		}
		if (P.X > 190.0 && P.X < 320.0 && P.Y > 990.0)
		{
			return 13.0;
		}
		return 1.0;
	}

	/** A place's ground in the landform: its middle and corners at its height (Tilt in metres a metre east and north). */
	void AddMacroGround(TArray<FMacroPoint>& Out, const FVector2D& Center, const FVector2D& Half, double Height, const FVector2D& Tilt = FVector2D::ZeroVector)
	{
		for (const FVector2D Corner : { FVector2D(0.0, 0.0), FVector2D(-1.0, -1.0), FVector2D(1.0, -1.0), FVector2D(-1.0, 1.0), FVector2D(1.0, 1.0) })
		{
			const FVector2D Offset = Corner * Half;
			Out.Add({ Center.X + Offset.X, Center.Y + Offset.Y, Height + FVector2D::DotProduct(Tilt, Offset) });
		}
	}

	/** Heights along a crest or a valley floor, its vertices joined by straight runs sampled every 40 m or so. */
	void AddMacroLine(TArray<FMacroPoint>& Out, std::initializer_list<FMacroPoint> Vertices)
	{
		const TArray<FMacroPoint> Line(Vertices);
		for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
		{
			const FMacroPoint& A = Line[Index];
			const FMacroPoint& B = Line[Index + 1];
			const int32 Steps = FMath::Max(1, FMath::RoundToInt(FMath::Sqrt(FMath::Square(B.X - A.X) + FMath::Square(B.Y - A.Y)) / 40.0));
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				const double T = static_cast<double>(Step) / Steps;
				Out.Add({ FMath::Lerp(A.X, B.X, T), FMath::Lerp(A.Y, B.Y, T), FMath::Lerp(A.Height, B.Height, T) });
			}
		}
		Out.Add(Line.Last());
	}

	/**
	 * The landform's control heights. Each place's ground is given at the height it stands at, so it sits on a natural
	 * bench of the land, and places next to each other differ by no more than a gentle slope climbs: the low west (the
	 * river's banks 7 to 10 m, the market, the village's hollow, the brick fields, the shores at the water), the mid
	 * ground in the middle (Signal Hill's crest 32 m falling east to the palace's rise at 25 m, Old Town's plateau 30 m,
	 * the Lookout spur 30.5 m), the high east (the ridge's summits about 52 and 54 m, the fort's saddle 39 m, the quarry
	 * cut into its south flank) and the north-east (the tea gardens about 24 m on the summit's lower slope, the
	 * cantonment's low plateau 12 m below them).
	 */
	void AddMacroControls(TArray<FMacroPoint>& Out)
	{
		using namespace IronveilMapLayout;
		auto Point = [&Out](double X, double Y, double Height) { Out.Add({ X, Y, Height }); };

		// The west island: low ground, the resort behind its beach, the lighthouse on its northern headland.
		AddMacroGround(Out, ResortCenter, { 42.0, 75.0 }, 4.5);
		Point(ResortCenter.X + 5.0, ResortCenter.Y + 95.0, 5.0);
		Point(262.0, 700.0, 6.5);
		Point(265.0, 820.0, 6.5);
		Point(255.0, 640.0, 6.0);
		Point(250.0, 900.0, 7.0);
		Point(239.0, 530.0, 4.5);
		Point(271.0, 962.0, 7.5);
		AddMacroGround(Out, LighthouseCenter, { 14.0, 14.0 }, 12.0);

		// The river's banks, both sides, highest along the middle of its course (the channel is cut in later): (map metres
		// north, the mainland bank, the island's bank).
		const FVector3d Banks[] = { { 520.0, 6.0, 5.0 }, { 600.0, 8.5, 7.0 }, { 680.0, 9.5, 7.0 }, { 840.0, 9.5, 7.0 }, { 905.0, 9.0, 7.5 }, { 980.0, 7.0, 7.5 },
			{ 1030.0, 5.0, 7.0 } };
		for (const FVector3d& Bank : Banks)
		{
			const double Reach = RiverHalfWidth(Bank.X) + 22.0;
			Point(RiverCenterX(Bank.X) + Reach, Bank.X, Bank.Y);
			Point(RiverCenterX(Bank.X) - Reach, Bank.X, Bank.Z);
		}

		// The low west: the launch ghat on the high bank, the market, the relief camp, the village's hollow, the north
		// farmstead, the paddy by the market and the brick fields.
		AddMacroGround(Out, { 388.0, 759.0 }, { 14.0, 12.0 }, 10.0);
		AddMacroGround(Out, { 460.0, 895.0 }, { 34.0, 22.0 }, 9.0);
		AddMacroGround(Out, { 485.0, 820.0 }, { 19.0, 17.0 }, 14.5);
		AddMacroGround(Out, On(Village, { 255.0, 1255.0 }), { 125.0, 95.0 }, 5.5, { 0.006, 0.0 });
		AddMacroGround(Out, { 630.0, 1295.0 }, { 26.0, 24.0 }, 6.0);
		AddMacroGround(Out, { 457.5, 960.0 }, { 27.5, 25.0 }, 8.0);
		AddMacroGround(Out, On(BrickFields, { 520.0, 880.0 }), { 98.0, 68.0 }, 7.5);

		// Signal Hill: the west's high ground, a crest running north-east from over the main road, the relay station at its
		// top, down to the palace's rise; long flanks to the river's bank, the market and the brick fields.
		AddMacroGround(Out, SignalHillCenter, { 23.0, 18.0 }, 32.0);
		AddMacroLine(Out, { { 482.0, 632.0, 18.0 }, { 528.0, 668.0, 27.5 } });
		AddMacroLine(Out, { { 596.0, 728.0, 30.5 }, { 640.0, 752.0, 29.0 }, { 676.0, 768.0, 27.0 } });
		Point(540.0, 800.0, 20.0);
		Point(615.0, 815.0, 23.0);
		Point(575.0, 615.0, 16.0);
		Point(640.0, 660.0, 22.0);
		Point(462.0, 722.0, 16.0);

		// The palace on its broad rise in the middle; the shortcut's slope down to the main road north of it, and the
		// valley south of it down to the brick fields, between Signal Hill and the Lookout spur.
		AddMacroGround(Out, PalaceCenter, { 57.0, 50.0 }, 25.0);
		Point(755.0, 880.0, 21.0);
		Point(762.0, 980.0, 15.5);
		Point(748.0, 650.0, 20.0);
		Point(728.0, 590.0, 15.0);
		Point(700.0, 548.0, 11.0);
		Point(860.0, 740.0, 27.0);
		Point(870.0, 830.0, 26.0);

		// Old Town's plateau, rising gently north, and the police post beside it.
		AddMacroGround(Out, On(OldTown, { 1201.0, 1240.0 }), { 100.0, 90.0 }, 30.0, { 0.0, 0.011 });
		AddMacroGround(Out, { 1140.0, 750.0 }, { 18.0, 15.0 }, 33.0);

		// The Lookout spur: the plateau's south-west end, the gun post on it over the south coast and the valley.
		AddMacroGround(Out, LookoutHillCenter, { 13.0, 11.0 }, 30.5);
		AddMacroLine(Out, { { 900.0, 540.0, 30.0 }, { 960.0, 548.0, 29.5 } });
		Point(780.0, 520.0, 21.0);
		Point(800.0, 470.0, 15.0);
		Point(850.0, 455.0, 18.0);

		// The shores: the ship-breaking yard's apron and beach in the south-west; the Sundarbans just above the water in the
		// middle of the south coast, the land at the head of its jetty behind them; the stranded ship, the port; the
		// fishing hamlet on the beach north of the village.
		AddMacroGround(Out, { 520.0, 345.0 }, { 24.0, 16.0 }, 5.0);
		Point(538.0, 300.0, 2.5);
		Point(725.0, 295.0, 1.5);
		Point(795.0, 300.0, 1.5);
		Point(865.0, 290.0, 1.5);
		AddMacroGround(Out, On(Sundarbans, { 396.0, 595.0 }), { 18.0, 11.0 }, 3.5);
		Point(975.0, 300.0, 2.5);
		Point(900.0, 390.0, 6.5);
		Point(1000.0, 365.0, 6.5);
		AddMacroGround(Out, On(Port, { 1487.0, 296.0 }), { 82.0, 61.0 }, 3.0);
		AddMacroGround(Out, { 488.0, 1253.0 }, { 28.0, 18.0 }, 3.0);

		// Old Town's south slope down to the port, an even ramp along the main road.
		AddMacroLine(Out, { { 1112.0, 600.0, 29.5 }, { 1118.0, 563.0, 27.0 }, { 1127.0, 523.0, 24.0 }, { 1135.0, 483.0, 20.5 }, { 1139.0, 443.0, 17.0 },
			{ 1136.0, 405.0, 13.0 }, { 1124.0, 373.0, 10.0 }, { 1098.0, 356.0, 7.0 } });
		Point(1060.0, 520.0, 25.0);
		Point(1000.0, 470.0, 18.0);

		// The eastern ridge: the quarry in its south flank, the south summit, the fort on the saddle, the north summit and
		// the north-east summit; its west flank down to Old Town and the main road.
		AddMacroGround(Out, QuarryCenter, { 40.0, 35.0 }, 38.0);
		AddMacroLine(Out, { { 1295.0, 380.0, 16.0 }, { 1302.0, 470.0, 32.0 }, { 1306.0, 560.0, 45.0 }, { 1305.0, 640.0, 52.0 }, { 1300.0, 720.0, 49.0 } });
		AddMacroGround(Out, On(Fort, { 1572.0, 1250.0 }), { 80.0, 62.0 }, 39.0);
		AddMacroLine(Out, { { 1285.0, 990.0, 47.5 }, { 1268.0, 1045.0, 53.0 }, { 1250.0, 1090.0, 54.0 }, { 1220.0, 1150.0, 46.0 }, { 1185.0, 1205.0, 37.0 } });
		Point(1200.0, 660.0, 40.0);
		Point(1190.0, 965.0, 42.0);

		// The north-east: the barn farm and its paddy on the main road, the tea gardens on the summit's lower west slope.
		AddMacroGround(Out, { 1100.0, 1010.0 }, { 26.0, 24.0 }, 29.5);
		AddMacroGround(Out, { 1054.0, 990.0 }, { 24.0, 15.0 }, 28.5);
		AddMacroGround(Out, On(TeaGardens, { 1420.0, 1672.0 }), { 42.0, 32.0 }, 23.0);
		AddMacroGround(Out, On(TeaGardens, { 1452.0, 1742.0 }), { 24.0, 28.0 }, 25.0);
		Point(1040.0, 1195.0, 23.5);
		Point(1150.0, 1150.0, 30.0);
		Point(1190.0, 1110.0, 42.0);
		Point(1165.0, 1060.0, 38.0);

		// The north: the cantonment's low plateau, the clinic, the crash site and the valley the main road climbs east.
		AddMacroGround(Out, On(Cantonment, { 450.0, 1373.0 }), { 120.0, 85.0 }, 12.0, { 0.012, 0.0 });
		AddMacroGround(Out, { 924.0, 969.0 }, { 22.0, 18.0 }, 19.0);
		Point(820.0, 1010.0, 15.0);
		AddMacroLine(Out, { { 515.0, 867.0, 9.5 }, { 585.0, 908.0, 9.5 }, { 642.0, 980.0, 9.0 }, { 725.0, 1044.0, 10.5 }, { 840.0, 1062.0, 14.0 }, { 950.0, 1044.0, 19.0 } });

		// Round the coast every 45 m.
		double Run = 0.0;
		for (int32 Index = 0; Index < CoastLine.Num(); ++Index)
		{
			Run += FVector2D::Distance(CoastLine[Index], CoastLine[(Index + 1) % CoastLine.Num()]);
			if (Run >= 45.0)
			{
				Run = 0.0;
				Point(CoastLine[Index].X, CoastLine[Index].Y, CoastTopHeight(CoastLine[Index]));
			}
		}
	}

	/** Builds MacroGrid: the thin-plate spline through the landform's control heights, sampled every 5 m over the island. */
	void BuildMacroRelief()
	{
		TArray<FMacroPoint> Points;
		AddMacroControls(Points);
		// Distances in hundreds of metres keep the system well scaled. A little smoothing lets the surface pass close by,
		// rather than exactly through, heights given close together, so it never ripples between them.
		constexpr double Unit = 100.0;
		constexpr double Smoothing = 0.15;
		auto Kernel = [](double DistanceSquared) { return DistanceSquared > 1.0e-12 ? 0.5 * DistanceSquared * FMath::Loge(DistanceSquared) : 0.0; };
		const int32 Count = Points.Num();
		const int32 Size = Count + 3;
		TArray<double> Matrix;
		Matrix.SetNumZeroed(Size * Size);
		TArray<double> Values;
		Values.SetNumZeroed(Size);
		for (int32 Row = 0; Row < Count; ++Row)
		{
			const FMacroPoint& A = Points[Row];
			for (int32 Column = 0; Column < Count; ++Column)
			{
				const FMacroPoint& B = Points[Column];
				Matrix[Row * Size + Column] = Kernel((FMath::Square(A.X - B.X) + FMath::Square(A.Y - B.Y)) / (Unit * Unit));
			}
			Matrix[Row * Size + Row] += Smoothing;
			// The plane the bends are added to.
			const double Plane[] = { 1.0, A.X / Unit, A.Y / Unit };
			for (int32 Term = 0; Term < 3; ++Term)
			{
				Matrix[Row * Size + Count + Term] = Plane[Term];
				Matrix[(Count + Term) * Size + Row] = Plane[Term];
			}
			Values[Row] = A.Height;
		}
		// Gaussian elimination with partial pivoting, then back substitution.
		for (int32 Column = 0; Column < Size; ++Column)
		{
			int32 Pivot = Column;
			for (int32 Row = Column + 1; Row < Size; ++Row)
			{
				if (FMath::Abs(Matrix[Row * Size + Column]) > FMath::Abs(Matrix[Pivot * Size + Column]))
				{
					Pivot = Row;
				}
			}
			if (Pivot != Column)
			{
				for (int32 K = 0; K < Size; ++K)
				{
					Swap(Matrix[Column * Size + K], Matrix[Pivot * Size + K]);
				}
				Swap(Values[Column], Values[Pivot]);
			}
			const double Diagonal = Matrix[Column * Size + Column];
			check(FMath::Abs(Diagonal) > 1.0e-12);
			for (int32 Row = Column + 1; Row < Size; ++Row)
			{
				const double Factor = Matrix[Row * Size + Column] / Diagonal;
				if (Factor != 0.0)
				{
					for (int32 K = Column; K < Size; ++K)
					{
						Matrix[Row * Size + K] -= Factor * Matrix[Column * Size + K];
					}
					Values[Row] -= Factor * Values[Column];
				}
			}
		}
		TArray<double> Weights;
		Weights.SetNumZeroed(Size);
		for (int32 Row = Size - 1; Row >= 0; --Row)
		{
			double Sum = Values[Row];
			for (int32 K = Row + 1; K < Size; ++K)
			{
				Sum -= Matrix[Row * Size + K] * Weights[K];
			}
			Weights[Row] = Sum / Matrix[Row * Size + Row];
		}

		MacroGrid.SetNumUninitialized(MacroGridPoints * MacroGridPoints);
		ParallelFor(MacroGridPoints, [&Points, &Weights, &Kernel, Count](int32 IY)
		{
			const double Y = IY * MacroGridSpacing;
			for (int32 IX = 0; IX < MacroGridPoints; ++IX)
			{
				const double X = IX * MacroGridSpacing;
				double Height = Weights[Count] + Weights[Count + 1] * X / Unit + Weights[Count + 2] * Y / Unit;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					Height += Weights[Index] * Kernel((FMath::Square(X - Points[Index].X) + FMath::Square(Y - Points[Index].Y)) / (Unit * Unit));
				}
				MacroGrid[IY * MacroGridPoints + IX] = static_cast<float>(Height * 100.0);
			}
		});
		double Miss = 0.0;
		for (const FMacroPoint& Point : Points)
		{
			Miss = FMath::Max(Miss, FMath::Abs(MacroHeight(FVector2D(Point.X, Point.Y)) / 100.0 - Point.Height));
		}
		UE_LOG(LogIronveilContent, Display, TEXT("Landform: %d control heights, the surface within %.1f m of each."), Count, Miss);
	}

	/** The seed of a river bank's own noise, Side -1 west, +1 east. */
	int32 RiverBankSeed(double Side)
	{
		return Side > 0.0 ? 700 : 760;
	}

	/**
	 * The width (m) of the river's sand beach on one Side, Along metres down the river: 4 to 9 m, rising
	 * RiverBeachTop over it from the water to the foot of the bank (the user's reference, 2026-12-14).
	 */
	double RiverBeachWidth(double Along, double Side)
	{
		return 4.0 + 5.0 * static_cast<double>(ValueNoise(Along / 70.0, 0.37, RiverBankSeed(Side) + 1));
	}

	/**
	 * A river bank's height (cm) Edge metres from the water's edge, Along metres down the river, on one Side (-1 west,
	 * +1 east): never one long wall. A beach of pale sand shelving into the water, a lower bank up to a terrace or ledge
	 * (a place to stand and fight from halfway up), then the upper bank to the land; stretches where it all comes down
	 * gently (ways down to the water), and short stretches of bare rock bluff. Every part changes along the river on its
	 * own, each side on its own. Walkable everywhere but the bluffs (under 40 degrees).
	 */
	float RiverBankHeight(double Edge, double Along, double Side, const FVector2D& P)
	{
		const int32 Seed = RiverBankSeed(Side);
		auto Noise = [&](double Scale, int32 Offset) { return static_cast<double>(ValueNoise(Along / Scale, 0.37, Seed + Offset)); };
		constexpr double BeachTop = FIronveilMapGeography::RiverBeachTop;
		const double Margin = RiverBeachWidth(Along, Side);
		// The ground passes through the water level on the beach's own slope, so the waterline is the edge itself: a
		// step at the edge left the terrain's grid drawing it as a staircase.
		const double EdgeSlope = BeachTop / Margin;
		if (Edge < 0.0)
		{
			// The bed shelves from the edge, leaving it at that slope, to about a wader's chest 15 m out (a cubic easing
			// in to the level of the channel).
			const double U = FMath::Min(-Edge / 15.0, 1.0);
			const double Shelf = EdgeSlope * 15.0 * (U * U * U - 2.0 * U * U + U);
			return static_cast<float>(-(Shelf + 135.0 * (3.0 * U * U - 2.0 * U * U * U)));
		}
		const double Access = SmoothStep(0.6, 0.72, Noise(105.0, 2));
		const double Bluff = SmoothStep(0.68, 0.76, Noise(85.0, 3)) * (1.0 - Access);
		const double Lower = FMath::Lerp(FMath::Lerp(0.55, 0.72, Noise(38.0, 4)), 0.3, Access);
		const double LowerGrade = FMath::Lerp(Lower, 1.4, Bluff);
		const double TerraceTop = 250.0 + 330.0 * Noise(60.0, 5);
		const double TerraceWidth = Noise(80.0, 6) > 0.32 ? (3.0 + 12.0 * Noise(47.0, 7)) * (1.0 - 0.6 * Access) : 0.0;
		const double UpperGrade = FMath::Lerp(FMath::Lerp(0.5, 0.7, Noise(44.0, 8)), 0.3, Access);
		double Height;
		if (Edge < Margin)
		{
			Height = EdgeSlope * Edge;
		}
		else
		{
			double Up = Edge - Margin;
			const double LowerRun = TerraceWidth > 0.0 ? (TerraceTop - BeachTop) / (LowerGrade * 100.0) : 1.0e6;
			if (Up < LowerRun)
			{
				Height = BeachTop + Up * LowerGrade * 100.0;
			}
			else
			{
				Up -= LowerRun;
				Height = Up < TerraceWidth ? TerraceTop + 45.0 * Up / FMath::Max(TerraceWidth, 1.0) : TerraceTop + 45.0 + (Up - TerraceWidth) * UpperGrade * 100.0;
			}
		}
		// Hummocks and hollows on the slopes, none at the water's edge.
		Height += 50.0 * (Fbm(P.X / 10.0, P.Y / 10.0, 2, 91) - 0.5) * SmoothStep(Margin, Margin + 4.0, Edge);
		return static_cast<float>(Height);
	}
}

FIronveilMapGeography::FIronveilMapGeography()
{
	WaterIndex.Reset();
	RoadIndex.Reset();
	PathIndex.Reset();
	WeightGrid.Reset();
	BuildCoast(Margin);
	BuildMacroRelief();
	BuildWaterways();
	BuildRoads();
	FinishPaths();
	BuildHeights();
}

FIronveilMapGeography::FIronveilMapGeography(const FFlatGround& Flat) : bFlat(true), FlatHeight(Flat.Height)
{
	WaterIndex.Reset();
	RoadIndex.Reset();
	// The showcase is built after the map in the same run: the map's paths must not linger in the index.
	PathIndex.Reset();
	WeightGrid.Reset();
	Roads = Flat.Roads;
	Paths = Flat.Paths;
	FinishRoads();
	FinishPaths();
	if (Flat.Relief)
	{
		// A small map's own landform: the island's heightfield, roads and pads, shaped by the relief (BuildHeights runs the
		// roads' and paths' profiles itself).
		FlatRelief = Flat.Relief;
		FlatWeights = Flat.Weights;
		FlatCrop = Flat.Crop;
		FlatTall = Flat.Tall;
		FlatLitter = Flat.Litter;
		FlatData = Flat.Data;
		FlatCarve = Flat.Carve;
		FlatKerb = Flat.Kerb;
		FlatMix = Flat.Mix;
		FlatBurnt = Flat.Burnt;
		FlatSettled = Flat.Settled;
		FlatGentle = Flat.Gentle;
		FlatOverlay = Flat.Overlay;
		Levelled = Flat.Levelled;
		BuildHeights();
		return;
	}
	BuildRoadProfiles();
	BuildPathProfiles();
}

FIronveilMapGeography::FScopedShift::FScopedShift(const FVector2D& Shift) : Previous(GMapPlaceShift)
{
	GMapPlaceShift = Shift;
}

FIronveilMapGeography::FScopedShift::~FScopedShift()
{
	GMapPlaceShift = Previous;
}

FVector2D FIronveilMapGeography::Shifted(const FVector2D& Design)
{
	return Design + GMapPlaceShift;
}

FVector2D FIronveilMapGeography::Unshifted(const FVector2D& Map)
{
	return Map - GMapPlaceShift;
}

FVector2D FIronveilMapGeography::MapToWorld2D(const FVector2D& Map)
{
	return FVector2D((Map.Y - MapSize * 0.5) * 100.0, (Map.X - MapSize * 0.5) * 100.0);
}

FVector2D FIronveilMapGeography::MapFromWorld2D(const FVector2D& World)
{
	return FVector2D(World.Y / 100.0 + MapSize * 0.5, World.X / 100.0 + MapSize * 0.5);
}

FVector2D FIronveilMapGeography::ToWorld2D(const FVector2D& Metres)
{
	return MapToWorld2D(Shifted(Metres));
}

FVector2D FIronveilMapGeography::FromWorld2D(const FVector2D& World)
{
	return Unshifted(MapFromWorld2D(World));
}

double FIronveilMapGeography::RectangleWeight(const FVector2D& Metres, const FVector2D& Center, const FVector2D& HalfSize, double Feather)
{
	const double DX = FMath::Abs(Metres.X - Center.X) - HalfSize.X;
	const double DY = FMath::Abs(Metres.Y - Center.Y) - HalfSize.Y;
	const double Outside = FMath::Sqrt(FMath::Square(FMath::Max(DX, 0.0)) + FMath::Square(FMath::Max(DY, 0.0)));
	return 1.0 - SmoothStep(0.0, FMath::Max(Feather, 0.01), Outside);
}

bool FIronveilMapGeography::IsPaddy(const FVector2D& Design)
{
	const FVector2D Metres = Shifted(Design);
	for (const FPaddy& Field : PaddyFields)
	{
		if (Metres.X >= Field.Min.X && Metres.X <= Field.Max.X && Metres.Y >= Field.Min.Y && Metres.Y <= Field.Max.Y)
		{
			return true;
		}
	}
	return false;
}

TArray<FBox2D> FIronveilMapGeography::GetPaddyFields()
{
	TArray<FBox2D> Fields;
	for (const FPaddy& Field : PaddyFields)
	{
		Fields.Add(FBox2D(Field.Min, Field.Max));
	}
	return Fields;
}

FBox2D FIronveilMapGeography::GetHarvestedPlot()
{
	return FBox2D(HarvestedPlot.Min, HarvestedPlot.Max);
}

TArray<double> FIronveilMapGeography::PaddyBundLines(double From, double To)
{
	TArray<double> Lines;
	for (double At = From; At < To - BundSpacing * 0.2; At += BundSpacing)
	{
		Lines.Add(At);
	}
	Lines.Add(To);
	return Lines;
}

double FIronveilMapGeography::PaddyBundGap(const FVector2D& Metres)
{
	double Gap = TNumericLimits<double>::Max();
	for (const FPaddy& Field : PaddyFields)
	{
		if (Metres.X < Field.Min.X || Metres.X > Field.Max.X || Metres.Y < Field.Min.Y || Metres.Y > Field.Max.Y)
		{
			continue;
		}
		for (const double X : PaddyBundLines(Field.Min.X, Field.Max.X))
		{
			Gap = FMath::Min(Gap, FMath::Abs(Metres.X - X));
		}
		for (const double Y : PaddyBundLines(Field.Min.Y, Field.Max.Y))
		{
			Gap = FMath::Min(Gap, FMath::Abs(Metres.Y - Y));
		}
	}
	return Gap;
}

double FIronveilMapGeography::SwampWeight(const FVector2D& Map, double Feather)
{
	// A ragged oval round the swamp's middle: 1 inside, falling to 0 over Feather metres outside.
	const FVector2D Offset = (Map - SwampCenter) / SwampHalfSize;
	const double Reach = Offset.Size() * (0.88 + 0.24 * Fbm(Map.X / 35.0, Map.Y / 35.0, 2, 57));
	return 1.0 - SmoothStep(1.0, 1.0 + Feather / 90.0, Reach);
}

double FIronveilMapGeography::DryHillsideWeight(const FVector2D& Map)
{
	const FVector2D Offset = (Map - IronveilMapLayout::DryHillsideCenter) / IronveilMapLayout::DryHillsideHalf;
	return FMath::Clamp((1.0 - Offset.SizeSquared()) * 2.0, 0.0, 1.0);
}

bool FIronveilMapGeography::IsMangroveCoast(const FVector2D& Map)
{
	return MangroveCoastWeight(Map) > 0.5;
}

double FIronveilMapGeography::SeaDistance(const FVector2D& Design) const
{
	if (bFlat)
	{
		return -1000.0;
	}
	const FVector2D Metres = Shifted(Design);
	const double GX = (Metres.X + Margin) / SeaGridSpacing;
	const double GY = (Metres.Y + Margin) / SeaGridSpacing;
	const int32 IX = FMath::Clamp(FMath::FloorToInt(GX), 0, SeaGridPoints - 2);
	const int32 IY = FMath::Clamp(FMath::FloorToInt(GY), 0, SeaGridPoints - 2);
	const double FX = FMath::Clamp(GX - IX, 0.0, 1.0);
	const double FY = FMath::Clamp(GY - IY, 0.0, 1.0);
	auto At = [](int32 X, int32 Y) { return static_cast<double>(SeaGrid[Y * SeaGridPoints + X]); };
	return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
}

double FIronveilMapGeography::RiverCenter(double Y)
{
	return RiverCenterX(Y);
}

double FIronveilMapGeography::RiverHalf(double Y)
{
	return RiverHalfWidth(Y);
}

void FIronveilMapGeography::BuildWaterways()
{
	auto AddWaterway = [this](TFunctionRef<FVector3d(double)> PointAt, int32 Samples, float BedDepth, double Bank)
	{
		TArray<FVector3d>& Line = Waterways.AddDefaulted_GetRef();
		for (int32 Sample = 0; Sample <= Samples; ++Sample)
		{
			Line.Add(PointAt(static_cast<double>(Sample) / Samples));
		}
		WaterwayBeds.Add(FVector2D(BedDepth, Bank));
	};
	// The river, first (its banks are shaped on their own, RiverBankHeight): in from the sea past the island's north
	// point, down its east side and out to sea again at its south end.
	AddWaterway([](double S)
	{
		const double Y = FMath::Lerp(RiverNorthMouth + 70.0, RiverSouthMouth - 70.0, S);
		return FVector3d(RiverCenterX(Y), Y, RiverHalfWidth(Y));
	}, 180, -135.f, 60.0);
	// The Sundarbans' one creek (a khal), 5 to 12 m wide, winding out of the forest east of the jetty to the sea, about
	// 30 m east of the jetty's landing.
	struct FChannel
	{
		FVector2D Start;
		FVector2D End;
		double Wiggle;
		double Turns;
		double Phase;
		double HalfStart;
		double HalfEnd;
	};
	const FChannel Channels[] = {
		{ { 842.0, 322.0 }, { 828.0, 140.0 }, 9.0, 3.0, 1.2, 2.5, 6.0 },
	};
	for (const FChannel& Channel : Channels)
	{
		AddWaterway([&Channel](double S)
		{
			const FVector2D Along = Channel.End - Channel.Start;
			const FVector2D Side = FVector2D(-Along.Y, Along.X).GetSafeNormal();
			const FVector2D Point = Channel.Start + Along * S + Side * Channel.Wiggle * FMath::Sin(S * Channel.Turns + Channel.Phase) * FMath::Sin(PI * FMath::Min(S * 1.5, 1.0));
			return FVector3d(Point.X, Point.Y, FMath::Lerp(Channel.HalfStart, Channel.HalfEnd, S));
		}, 50, -80.f, 4.0);
	}
	// The map has no ponds (removed 2026-12-12): the only water is the sea, the river and the swamp's creek. The
	// list stays so a pond can be dug again by naming its centre and radius (map metres) here.
	Ponds.Reset();

	for (int32 Way = 0; Way < Waterways.Num(); ++Way)
	{
		const TArray<FVector3d>& Line = Waterways[Way];
		for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
		{
			FSegmentIndex::FSegment Segment;
			Segment.A = FVector2D(Line[Index].X, Line[Index].Y);
			Segment.B = FVector2D(Line[Index + 1].X, Line[Index + 1].Y);
			Segment.HalfA = Line[Index].Z;
			Segment.HalfB = Line[Index + 1].Z;
			Segment.Owner = Way;
			WaterIndex.Add(Segment, FMath::Max(Segment.HalfA, Segment.HalfB) + WaterwayBeds[Way].Y + 15.0);
		}
	}

	// The two bridges over the river between the island and the mainland: each deck spans from bank top to bank top,
	// level with the land, so no ramps are needed.
	Bridges.Reset();
	auto AddBridge = [this](const TCHAR* Name, FBridge::EStyle Style, double Y, double Reach, float Width)
	{
		FBridge& Added = Bridges.AddDefaulted_GetRef();
		Added.Name = Name;
		Added.Style = Style;
		Added.bAlongY = false;
		Added.Cross = Y;
		const double Center = RiverCenterX(Y);
		const double Half = RiverHalfWidth(Y);
		Added.DeckStart = Center - Half - Reach;
		Added.DeckEnd = Center + Half + Reach;
		Added.RampStart = Added.DeckStart;
		Added.RampEnd = Added.DeckEnd;
		Added.Width = Width;
		// The deck stands a little over the land at its two ends (set from the raw land in BuildRoads).
		Added.DeckHeight = 0.f;
	};
	AddBridge(TEXT("Arch Bridge"), FBridge::EStyle::Arch, 905.0, 36.0, 1300.f);
	AddBridge(TEXT("Old Timber Bridge"), FBridge::EStyle::Timber, 600.0, 34.0, 900.f);
}

// Line helpers the roads and the paths share.
namespace
{
	/** Running length (metres) at each point of a line. */
	TArray<double> AlongOf(const TArray<FVector2D>& Points)
	{
		TArray<double> Along;
		Along.Add(0.0);
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Points[Index - 1], Points[Index]));
		}
		return Along;
	}

	/** The point S metres along a line (Along its running length), clamped to its ends. */
	FVector2D PointAlong(const TArray<FVector2D>& Points, const TArray<double>& Along, double S)
	{
		S = FMath::Clamp(S, 0.0, Along.Last());
		int32 Segment = 0;
		while (Segment + 2 < Points.Num() && Along[Segment + 1] < S)
		{
			++Segment;
		}
		const double T = FMath::Clamp((S - Along[Segment]) / FMath::Max(Along[Segment + 1] - Along[Segment], 1.0e-6), 0.0, 1.0);
		return FMath::Lerp(Points[Segment], Points[Segment + 1], T);
	}

	/** How far P is from a line's middle, with the nearest point on it and the line's direction there. */
	double DistanceToLine(const TArray<FVector2D>& Points, const FVector2D& P, FVector2D* OutClosest = nullptr, FVector2D* OutAlong = nullptr)
	{
		double Best = TNumericLimits<double>::Max();
		for (int32 Segment = 0; Segment + 1 < Points.Num(); ++Segment)
		{
			double T = 0.0;
			const double Distance = SegmentDistance(P, Points[Segment], Points[Segment + 1], T);
			if (Distance < Best)
			{
				Best = Distance;
				if (OutClosest)
				{
					*OutClosest = FMath::Lerp(Points[Segment], Points[Segment + 1], T);
				}
				if (OutAlong)
				{
					*OutAlong = (Points[Segment + 1] - Points[Segment]).GetSafeNormal();
				}
			}
		}
		return Best;
	}

	/**
	 * A line through Corners with each corner rounded (a curve of Radius metres, less where the legs are short) and
	 * densified every Spacing metres, so heights and a mesh along it follow the ground closely.
	 */
	TArray<FVector2D> RoundedLine(const TArray<FVector2D>& Corners, double Radius, double Spacing)
	{
		TArray<FVector2D> Line;
		Line.Add(Corners[0]);
		for (int32 Index = 1; Index + 1 < Corners.Num(); ++Index)
		{
			const FVector2D Corner = Corners[Index];
			const FVector2D In = Corner - Corners[Index - 1];
			const FVector2D Out = Corners[Index + 1] - Corner;
			const double Turn = FMath::Acos(FMath::Clamp(FVector2D::DotProduct(In.GetSafeNormal(), Out.GetSafeNormal()), -1.0, 1.0));
			if (Turn < FMath::DegreesToRadians(6.0))
			{
				Line.Add(Corner);
				continue;
			}
			const double Cut = FMath::Min(Radius * FMath::Tan(Turn * 0.5), 0.45 * FMath::Min(In.Size(), Out.Size()));
			const FVector2D From = Corner - In.GetSafeNormal() * Cut;
			const FVector2D To = Corner + Out.GetSafeNormal() * Cut;
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(Cut * Turn / 1.5), 2, 16);
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				const double T = static_cast<double>(Step) / Steps;
				Line.Add(From * FMath::Square(1.0 - T) + Corner * (2.0 * (1.0 - T) * T) + To * FMath::Square(T));
			}
		}
		Line.Add(Corners.Last());
		TArray<FVector2D> Points;
		for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
		{
			const double Length = FVector2D::Distance(Line[Index], Line[Index + 1]);
			if (Length < 0.05)
			{
				continue;
			}
			const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / Spacing));
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				Points.Add(FMath::Lerp(Line[Index], Line[Index + 1], static_cast<double>(Step) / Steps));
			}
		}
		Points.Add(Line.Last());
		return Points;
	}

	/** Heights along a line (Raw at Along metres) smoothed by distance, over a bell Bell metres wide either way. */
	TArray<float> SmoothedAlong(const TArray<float>& Raw, const TArray<double>& Along, double Bell)
	{
		TArray<float> Smoothed;
		Smoothed.SetNum(Raw.Num());
		for (int32 Index = 0; Index < Raw.Num(); ++Index)
		{
			double Sum = 0.0;
			double Weights = 0.0;
			for (int32 Other = 0; Other < Raw.Num(); ++Other)
			{
				const double Gap = (Along[Other] - Along[Index]) / Bell;
				if (FMath::Abs(Gap) < 2.5)
				{
					const double Weight = FMath::Exp(-Gap * Gap);
					Sum += Raw[Other] * Weight;
					Weights += Weight;
				}
			}
			Smoothed[Index] = static_cast<float>(Sum / Weights);
		}
		return Smoothed;
	}

	/**
	 * Fairs a height profile H (cm, at Along metres) to its pins: the difference at each pin spread evenly to the next (a
	 * climb shared by the whole stretch, never piled into a short blend); beyond the outermost ones fading back to the
	 * land over at least BlendLength metres, at most BlendGrade of the difference per metre; then kinks relaxed out and
	 * no grade over MaxGrade where the pins leave room, relaxed again so the limit leaves no corner of its own. Roads
	 * (MatchJunctionHeights) and paths alike.
	 */
	void FairProfile(TArray<float>& H, const TArray<double>& Along, const TArray<bool>& bPinned, const TArray<float>& PinHeight, double MaxGrade, double BlendLength,
		double BlendGrade)
	{
		const int32 Count = H.Num();
		TArray<int32> Pins;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (bPinned[Index])
			{
				Pins.Add(Index);
			}
		}
		if (!Pins.IsEmpty())
		{
			const TArray<float> Land = H;
			auto Offset = [&](int32 Pin) { return static_cast<double>(PinHeight[Pin] - Land[Pin]); };
			int32 Next = 0;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				while (Next < Pins.Num() && Pins[Next] < Index)
				{
					++Next;
				}
				const int32 After = Next < Pins.Num() ? Pins[Next] : INDEX_NONE;
				const int32 Before = Next > 0 ? Pins[Next - 1] : INDEX_NONE;
				double Shift = 0.0;
				if (After == Index)
				{
					Shift = Offset(Index);
				}
				else if (Before != INDEX_NONE && After != INDEX_NONE)
				{
					Shift = FMath::Lerp(Offset(Before), Offset(After), (Along[Index] - Along[Before]) / FMath::Max(Along[After] - Along[Before], 0.01));
				}
				else
				{
					const int32 Pin = Before != INDEX_NONE ? Before : After;
					const double Reach = FMath::Max(BlendLength, FMath::Abs(Offset(Pin)) / 100.0 / BlendGrade);
					Shift = Offset(Pin) * (1.0 - SmoothStep(0.0, Reach, FMath::Abs(Along[Index] - Along[Pin])));
				}
				H[Index] = Land[Index] + static_cast<float>(Shift);
			}
		}
		// Each free point drawn toward the line between its neighbours, the pins held.
		auto Relax = [&](int32 Passes)
		{
			for (int32 Pass = 0; Pass < Passes; ++Pass)
			{
				for (int32 Index = 1; Index + 1 < Count; ++Index)
				{
					if (bPinned[Index])
					{
						continue;
					}
					const double Near = FMath::Max(Along[Index] - Along[Index - 1], 0.01);
					const double Far = FMath::Max(Along[Index + 1] - Along[Index], 0.01);
					const double Line = (H[Index - 1] * Far + H[Index + 1] * Near) / (Near + Far);
					H[Index] += static_cast<float>(0.5 * (Line - H[Index]));
				}
			}
		};
		auto LimitGrade = [&]()
		{
			for (int32 Index = 1; Index < Count; ++Index)
			{
				if (!bPinned[Index])
				{
					const float Rise = static_cast<float>(MaxGrade * 100.0 * (Along[Index] - Along[Index - 1]));
					H[Index] = FMath::Clamp(H[Index], H[Index - 1] - Rise, H[Index - 1] + Rise);
				}
			}
			for (int32 Index = Count - 2; Index >= 0; --Index)
			{
				if (!bPinned[Index])
				{
					const float Rise = static_cast<float>(MaxGrade * 100.0 * (Along[Index + 1] - Along[Index]));
					H[Index] = FMath::Clamp(H[Index], H[Index + 1] - Rise, H[Index + 1] + Rise);
				}
			}
		};
		Relax(12);
		LimitGrade();
		Relax(6);
		LimitGrade();
	}
}

void FIronveilMapGeography::BuildRoads()
{
	// Corners are rounded (a curve of CornerRadius metres, less where the legs are short) and the line densified every
	// 5 m, so heights and the road's mesh follow the ground closely.
	auto AddRoad = [this](std::initializer_list<FVector2D> Points, double Width, FRoad::EKind Kind, double CornerRadius = 0.0) -> FRoad&
	{
		FRoad& Road = Roads.AddDefaulted_GetRef();
		Road.Width = Width;
		Road.Kind = Kind;
		Road.bPaved = Kind != FRoad::EKind::Track;
		const double Radius = CornerRadius > 0.0 ? CornerRadius : Width * (Road.bPaved ? 2.5 : 2.0);
		Road.Points = RoundedLine(TArray<FVector2D>(Points), Radius, 5.0);
		return Road;
	};
	using namespace IronveilMapLayout;
	using EEnd = FRoad::EEnd;
	using EKind = FRoad::EKind;
	FBridge& Arch = Bridges[0];
	FBridge& Timber = Bridges[1];
	// Each bridge's deck stands level with the land at its higher end.
	for (FBridge& Bridge : Bridges)
	{
		Bridge.DeckHeight = FMath::Max(RawHeight(Bridge.At(Bridge.DeckStart)), RawHeight(Bridge.At(Bridge.DeckEnd))) + 25.f;
	}

	// Few roads (2026-11-13), as a battle royale island has them: one main road round the whole map, winding with the
	// land, over both bridges and round the west island; one shortcut through the middle, past the palace; Old Town's
	// streets; and a short road where a place cannot do without one (the port's gate, the cantonment's gate, the timber
	// camp's log track, Redbrick Lane's street). No other road runs to a house, a farm, a ghat or a hilltop: the land between is crossed on foot,
	// under cover. Every road finishes
	// at something (another road, a bridge, a gate or a yard); each meets a bridge square to it, the last stretch straight
	// along the deck; a road that ends on another is narrower than it.
	//
	//   The main road, marked, in two lengths between the bridges. On the west island, from the Old Timber Bridge north
	//   behind the resort to the Arch Bridge:
	AddRoad({ Timber.At(Timber.RampStart), Timber.At(Timber.RampStart - 14.0), { 244.0, 618.0 }, { 251.0, 660.0 }, { 256.0, 715.0 }, { 257.0, 770.0 },
		{ 254.0, 825.0 }, { 245.0, 862.0 }, { 233.0, 888.0 }, Arch.At(Arch.RampStart - 14.0), Arch.At(Arch.RampStart) }, 7.5, EKind::Highway);
	//   On the mainland, from the Arch Bridge past the market, north-east up the valley under the village and the
	//   cantonment, over the shoulder below the tea gardens, south along the ridge's west flank below the fort and down
	//   Old Town's east side, down to the port's gate and along the shore past the Sundarbans, between the Lookout
	//   spur and the brick fields and under Signal Hill back to the Old Timber Bridge.
	AddRoad({ Arch.At(Arch.RampEnd), Arch.At(Arch.RampEnd + 14.0), { 428.0, 890.0 }, { 445.0, 870.0 }, { 475.0, 863.0 }, { 515.0, 867.0 }, { 552.0, 882.0 },
		{ 585.0, 908.0 }, { 612.0, 942.0 }, { 642.0, 980.0 }, { 682.0, 1017.0 }, { 725.0, 1044.0 }, { 780.0, 1059.0 }, { 840.0, 1062.0 }, { 900.0, 1053.0 },
		{ 950.0, 1044.0 }, { 1000.0, 1048.0 }, { 1050.0, 1060.0 }, { 1095.0, 1060.0 }, { 1132.0, 1043.0 }, { 1155.0, 1006.0 }, { 1160.0, 966.0 }, { 1152.0, 920.0 },
		{ 1141.0, 876.0 }, { 1130.0, 836.0 }, { 1119.0, 801.0 }, { 1112.0, 770.0 }, { 1111.0, 700.0 }, { 1111.0, 640.0 }, { 1112.0, 600.0 }, { 1118.0, 563.0 },
		{ 1127.0, 523.0 }, { 1135.0, 483.0 }, { 1139.0, 443.0 }, { 1136.0, 405.0 }, { 1124.0, 373.0 }, { 1098.0, 356.0 }, { 1050.0, 350.0 }, { 1000.0, 356.0 },
		{ 950.0, 368.0 }, { 900.0, 382.0 }, { 850.0, 394.0 }, { 805.0, 404.0 }, { 768.0, 416.0 }, { 740.0, 438.0 }, { 722.0, 471.0 }, { 710.0, 512.0 },
		{ 697.0, 546.0 }, { 668.0, 563.0 }, { 620.0, 569.0 }, { 560.0, 571.0 }, { 500.0, 577.0 }, { 450.0, 586.0 }, { 412.0, 597.0 }, Timber.At(Timber.RampEnd + 12.0),
		Timber.At(Timber.RampEnd) }, 7.5, EKind::Highway);
	//   The shortcut through the middle: off the main road north of the palace, down to its north gate; on from its
	//   south gate down the valley between Signal Hill and the Lookout spur to the main road.
	AddRoad({ { 761.0, 1054.0 }, { 767.0, 1004.0 }, { 761.0, 950.0 }, { 752.0, 905.0 }, { 750.0, 860.0 }, { 750.0, 809.0 } }, 6.0, EKind::Local).End.Kind = EEnd::Pad;
	AddRoad({ { 750.0, 711.0 }, { 750.0, 665.0 }, { 745.0, 622.0 }, { 732.0, 592.0 }, { 714.0, 568.0 }, { 697.0, 547.0 } }, 6.0, EKind::Local).Start.Kind = EEnd::Pad;
	//   Old Town: its street round three sides of its blocks (the main road is its east side), the main street down the
	//   middle and the lanes between the blocks.
	AddRoad({ { 1111.5, 772.0 }, { 1015.0, 770.0 }, { 919.0, 768.0 }, { 919.0, 600.0 }, { 1015.0, 600.0 }, { 1111.5, 600.0 } }, 5.0, EKind::Street, 9.0);
	AddRoad({ { 1015.0, 770.0 }, { 1015.0, 684.0 }, { 1015.0, 600.0 } }, 4.5, EKind::Street);
	AddRoad({ { 919.0, 642.0 }, { 1111.0, 642.0 } }, 4.5, EKind::Street);
	AddRoad({ { 919.0, 726.0 }, { 1111.0, 726.0 } }, 4.5, EKind::Street);
	AddRoad({ { 967.0, 600.0 }, { 967.0, 768.0 } }, 4.0, EKind::Street);
	AddRoad({ { 1063.0, 600.0 }, { 1063.0, 726.0 } }, 4.0, EKind::Street);
	//   The port's gate, off the main road; the cantonment's road from the main road in at its east gate and down its
	//   avenue to the parade ground.
	AddRoad({ { 1085.0, 353.0 }, { 1085.0, 320.0 }, { 1085.0, 289.0 } }, 5.5, EKind::Local).End.Kind = EEnd::Pad;
	//   (It climbs along the foot of the tea gardens' slope, and comes in at the gate straight along the avenue.)
	AddRoad({ { 955.0, 1045.0 }, { 958.0, 1100.0 }, { 960.0, 1160.0 }, { 961.0, 1188.0 }, { 957.0, 1203.0 }, { 946.0, 1205.0 }, { 880.0, 1205.0 }, { 791.0, 1205.0 } },
		5.5, EKind::Local).End.Kind = EEnd::Pad;
	//   The timber camp's log track: earth, off the main road where it turns south over the shoulder, up the slope in
	//   two reaches across it, north-east and then back south-east (straight up, the slope is steeper than a track
	//   climbs), and into the camp's yard by the big log pile, where the lorries load (IronveilMapHilltops). The yard is
	//   a terrace cut into the shoulder (its levelled ground below), so the track ends on it level.
	AddRoad({ { 1143.5, 1024.5 }, { 1165.0, 1036.0 }, { 1190.0, 1047.0 }, { 1207.0, 1030.0 }, { 1225.0, 1039.5 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	//   Redbrick Lane's street: off the main road opposite Old Town (clear of its cross streets), up the ridge's flank
	//   along the slope, past the hamlet's houses (IronveilMapCompounds), to the store's forecourt where it ends.
	AddRoad({ { 1111.0, 694.0 }, { 1132.0, 696.0 }, { 1155.0, 703.0 }, { 1176.0, 716.0 }, { 1192.0, 731.0 }, { 1202.0, 746.0 }, { 1205.0, 758.0 } }, 4.5, EKind::Street,
		16.0).End.Kind = EEnd::Pad;

	FinishRoads();

	// Building ground, levelled (the places in IronveilMapPlaces sit on these), each just big enough for what stands
	// on it; most at the land's own height there, so every place stands a little higher or lower than the next.
	Levelled = {
		{ On(Village, { 255.0, 1255.0 }), { 125.0, 95.0 }, NaturalLevel, 40.0, 0.f, FVector2D(0.6, 0.0) },
		// The base's yard worn to earth and grit by its traffic.
		{ On(Cantonment, { 450.0, 1373.0 }), { 120.0, 85.0 }, NaturalLevel, 35.0, 0.7f },
		{ On(BrickFields, { 520.0, 880.0 }), { 98.0, 68.0 }, NaturalLevel, 30.0 },
		{ On(OldTown, { 1201.0, 1240.0 }), { 100.0, 90.0 }, NaturalLevel, 45.0, 0.f, FVector2D(0.0, 1.1) },
		// The fort's ground reaches out past its gate for the forecourt the road ends on.
		{ On(Fort, { 1572.0, 1250.0 }), { 80.0, 62.0 }, NaturalLevel, 40.0 },
		{ On(Port, { 1487.0, 296.0 }), { 82.0, 61.0 }, 300.f, 30.0 },
		// The factory's terrace on the tea slope, its banks long enough to stay walkable down it.
		{ On(TeaGardens, { 1420.0, 1672.0 }), { 42.0, 32.0 }, NaturalLevel, 45.0 },
		{ On(TeaGardens, { 1452.0, 1742.0 }), { 24.0, 28.0 }, NaturalLevel, 34.0 },
		// The land at the head of the Sundarbans' jetty: the forest office and the forecourt the jetty starts from, just
		// under its deck.
		{ On(Sundarbans, { 396.0, 595.0 }), { 18.0, 11.0 }, 350.f, 14.0, 0.45f },
		// The new places: the palace on its raised ground, the resort behind its beach, the quarry cut into the
		// upland, the lighthouse on the island's point, the resort's garden.
		{ IronveilMapLayout::PalaceCenter, { 57.0, 50.0 }, NaturalLevel, 22.0 },
		{ IronveilMapLayout::ResortCenter, { 42.0, 75.0 }, NaturalLevel, 22.0 },
		// The quarry a pit cut 7 m into the upland's flank, its banks the rock faces.
		{ IronveilMapLayout::QuarryCenter, { 40.0, 35.0 }, NaturalLevel, 9.0, 0.f, FVector2D::ZeroVector, FVector2D::ZeroVector, 700.f },
		{ IronveilMapLayout::LighthouseCenter, { 14.0, 14.0 }, NaturalLevel, 10.0 },
		{ IronveilMapLayout::ResortCenter + FVector2D(5.0, 95.0), { 10.0, 10.0 }, NaturalLevel, 10.0 },
		// The village paras' shared yards, trodden bare where their lanes end.
		{ On(Village, { 168.0, 1293.0 }), { 12.0, 10.0 }, NaturalLevel, 10.0, 0.55f },
		{ On(Village, { 291.0, 1353.0 }), { 12.0, 10.0 }, NaturalLevel, 10.0, 0.55f },
		{ On(Village, { 352.0, 1270.0 }), { 12.0, 10.0 }, NaturalLevel, 10.0, 0.55f },
		// The compounds (IronveilMapCompounds), the farmyards and landings trodden bare.
		{ { 460.0, 895.0 }, { 34.0, 22.0 }, NaturalLevel, 18.0 },
		{ { 630.0, 1295.0 }, { 26.0, 24.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 241.5, 526.0 }, { 30.0, 24.0 }, NaturalLevel, 16.0, 0.45f },
		{ { 1100.0, 1010.0 }, { 26.0, 24.0 }, NaturalLevel, 20.0, 0.5f },
		{ { 488.0, 1253.0 }, { 28.0, 18.0 }, NaturalLevel, 28.0, 0.35f },
		// The hilltops (IronveilMapHilltops): the relay station's yard on Signal Hill, the gun post on Lookout Hill.
		{ IronveilMapLayout::SignalHillCenter, { 23.0, 18.0 }, NaturalLevel, 12.0, 0.25f },
		{ IronveilMapLayout::LookoutHillCenter, { 13.0, 11.0 }, NaturalLevel, 10.0, 0.3f },
		// The timber camp's yard, trodden bare round its log piles: a terrace cut into the shoulder a metre under the land
		// on its west edge, where the log track comes in, so the track climbs to it within a track's grade; and the level
		// pad its shelter stands on, nearly 4 m above the yard's corner beside it, its banks long enough to walk up.
		{ IronveilMapLayout::TimberCampCenter, { 12.0, 9.0 }, NaturalLevel, 10.0, 0.6f, FVector2D::ZeroVector, FVector2D(-12.0, 0.0), 100.f },
		{ IronveilMapLayout::TimberCampShelter, { 4.0, 3.5 }, NaturalLevel, 10.0, 0.3f },
		{ { 924.0, 969.0 }, { 22.0, 18.0 }, NaturalLevel, 14.0 },
		{ { 1140.0, 750.0 }, { 18.0, 15.0 }, NaturalLevel, 12.0 },
		// Redbrick Lane's terraces cut into the ridge's flank (IronveilMapCompounds), their yards trodden: the brick
		// cottage's with its garden, the banded house's, the brick and render house's at the bend, the store's with its
		// forecourt where the lane ends, and the green round the great tree beside it. Each is level with the ground at
		// the lane in front of it (where Old Town's and the police post's ground have moved the land), since the lane
		// levels the land beside it to its own surface: so a house's pad stays flat from its door to its back.
		{ { 1131.0, 686.5 }, { 7.0, 6.5 }, GroundLevel, 8.0, 0.15f, FVector2D::ZeroVector, FVector2D(0.0, 7.0) },
		{ { 1141.0, 710.0 }, { 7.5, 7.0 }, GroundLevel, 9.0, 0.3f, FVector2D::ZeroVector, FVector2D(1.5, -8.0) },
		{ { 1172.5, 701.2 }, { 9.0, 7.7 }, GroundLevel, 9.0, 0.3f, FVector2D::ZeroVector, FVector2D(-4.0, 8.0) },
		{ { 1207.0, 764.0 }, { 8.0, 9.5 }, GroundLevel, 10.0, 0.35f, FVector2D::ZeroVector, FVector2D(-2.0, -6.0) },
		{ { 1191.0, 757.0 }, { 5.0, 5.0 }, GroundLevel, 7.0, 0.4f, FVector2D::ZeroVector, FVector2D(10.0, -4.0) },
		// The half-built house's, between the police post and the green, trodden bare round the builders' stores.
		{ { 1170.5, 741.0 }, { 6.5, 7.0 }, GroundLevel, 8.0, 0.45f },
		{ { 388.0, 759.0 }, { 14.0, 12.0 }, NaturalLevel, 12.0, 0.4f },
		{ { 520.0, 345.0 }, { 24.0, 16.0 }, NaturalLevel, 12.0 },
	};
	// The bridges' abutments, level with their decks.
	for (const FBridge& Bridge : Bridges)
	{
		for (const double Along : { Bridge.DeckStart, Bridge.DeckEnd })
		{
			const double Out = Along < (Bridge.DeckStart + Bridge.DeckEnd) * 0.5 ? -6.0 : 6.0;
			Levelled.Add({ Bridge.At(Along + Out), { 10.0, Bridge.Width / 200.0 + 3.0 }, Bridge.DeckHeight - 14.f, 10.0 });
		}
	}
}

void FIronveilMapGeography::FinishRoads()
{
	using EEnd = FRoad::EEnd;
	// Right of way: paved before tracks, wider before narrower, then the order they were laid out in.
	TArray<int32> Order;
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		Order.Add(Index);
	}
	Order.StableSort([this](int32 A, int32 B)
	{
		if (Roads[A].bPaved != Roads[B].bPaved)
		{
			return Roads[A].bPaved;
		}
		return Roads[A].Width > Roads[B].Width;
	});
	for (int32 Rank = 0; Rank < Order.Num(); ++Rank)
	{
		Roads[Order[Rank]].Rank = Rank;
	}

	for (int32 RoadNumber = 0; RoadNumber < Roads.Num(); ++RoadNumber)
	{
		FRoad& Road = Roads[RoadNumber];
		for (const bool bStart : { true, false })
		{
			FRoad::FEnd& End = bStart ? Road.Start : Road.End;
			if (End.Kind == EEnd::Pad || Road.Points.Num() < 2)
			{
				continue;
			}
			FVector2D& Point = bStart ? Road.Points[0] : Road.Points.Last();
			const FVector2D Inward = ((bStart ? Road.Points[1] : Road.Points[Road.Points.Num() - 2]) - Point).GetSafeNormal();
			for (const FBridge& Bridge : Bridges)
			{
				for (const double Along : { Bridge.RampStart, Bridge.RampEnd })
				{
					if (FVector2D::Distance(Point, Bridge.At(Along)) < 1.5)
					{
						End.Kind = EEnd::Bridge;
						End.BridgeWidth = Bridge.Width / 100.0 - 0.7;
					}
				}
			}
			if (End.Kind == EEnd::Bridge)
			{
				continue;
			}
			// Another road under the end: the one whose middle is nearest, within its half-width and a margin.
			int32 Nearest = INDEX_NONE;
			double NearestDistance = TNumericLimits<double>::Max();
			FVector2D NearestPoint = Point;
			FVector2D NearestDirection = FVector2D::ZeroVector;
			bool bAtItsEnd = false;
			for (int32 OtherNumber = 0; OtherNumber < Roads.Num(); ++OtherNumber)
			{
				if (OtherNumber == RoadNumber)
				{
					continue;
				}
				const FRoad& Other = Roads[OtherNumber];
				for (int32 Segment = 0; Segment + 1 < Other.Points.Num(); ++Segment)
				{
					double T = 0.0;
					const double Distance = SegmentDistance(Point, Other.Points[Segment], Other.Points[Segment + 1], T);
					if (Distance <= Other.Width * 0.5 + 1.5 && Distance < NearestDistance)
					{
						Nearest = OtherNumber;
						NearestDistance = Distance;
						NearestPoint = FMath::Lerp(Other.Points[Segment], Other.Points[Segment + 1], T);
						NearestDirection = (Other.Points[Segment + 1] - Other.Points[Segment]).GetSafeNormal();
						bAtItsEnd = (Segment == 0 && T < 0.02) || (Segment + 2 == Other.Points.Num() && T > 0.98);
					}
				}
			}
			if (Nearest == INDEX_NONE)
			{
				continue;
			}
			const FRoad& Other = Roads[Nearest];
			// The two run on into each other end to end (tarmac becoming a lane) rather than one meeting the other's side.
			const bool bRunsOn = bAtItsEnd && FMath::Abs(FVector2D::DotProduct(Inward, NearestDirection)) > 0.7;
			if (Other.Rank > Road.Rank)
			{
				End.Kind = EEnd::Continue;
				if (!bRunsOn)
				{
					UE_LOG(LogIronveilContent, Warning, TEXT("Road %d ends on the side of road %d, which gives way to it; make the road it ends on wider."), RoadNumber, Nearest);
				}
				continue;
			}
			Point = NearestPoint;
			if (bRunsOn)
			{
				End.Kind = EEnd::Continue;
				continue;
			}
			End.Kind = EEnd::Join;
			End.JoinRoad = Nearest;
			End.JoinHalfWidth = Other.Width * 0.5;
			End.JoinSine = FMath::Max(FMath::Abs(FVector2D::CrossProduct(Inward, NearestDirection)), 0.5);
		}
	}
	int32 Ends[5] = {};
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		for (const bool bStart : { true, false })
		{
			// A track may peter out in the yard it serves; any other road finishes at something.
			if ((bStart ? Roads[Index].Start : Roads[Index].End).Kind == EEnd::Cap && Roads[Index].Kind != FRoad::EKind::Track)
			{
				const FVector2D& At = bStart ? Roads[Index].Points[0] : Roads[Index].Points.Last();
				UE_LOG(LogIronveilContent, Warning, TEXT("Road %d ends in the open at (%.0f, %.0f): give it a junction, a yard or a gate."), Index, At.X, At.Y);
			}
		}
	}
	for (const FRoad& Road : Roads)
	{
		++Ends[static_cast<int32>(Road.Start.Kind)];
		++Ends[static_cast<int32>(Road.End.Kind)];
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Roads: %d, their ends %d at junctions, %d running on, %d at bridges, %d at yards and gates, %d rounded off."), Roads.Num(),
		Ends[static_cast<int32>(EEnd::Join)], Ends[static_cast<int32>(EEnd::Continue)], Ends[static_cast<int32>(EEnd::Bridge)], Ends[static_cast<int32>(EEnd::Pad)],
		Ends[static_cast<int32>(EEnd::Cap)]);
}

FIronveilMapGeography::FRoad FIronveilMapGeography::MakeRoad(FRoad::EKind Kind, double Width, const TArray<FVector2D>& Corners, double Bend)
{
	FRoad Road;
	Road.Kind = Kind;
	Road.Width = Width;
	Road.bPaved = Kind != FRoad::EKind::Track;
	TArray<FVector2D> Line = { Corners[0] };
	for (int32 Index = 1; Index + 1 < Corners.Num(); ++Index)
	{
		const FVector2D A = Corners[Index] - (Corners[Index] - Corners[Index - 1]).GetSafeNormal() * Bend;
		const FVector2D B = Corners[Index] + (Corners[Index + 1] - Corners[Index]).GetSafeNormal() * Bend;
		for (int32 Step = 0; Step <= 8; ++Step)
		{
			const double T = Step / 8.0;
			Line.Add(A * (1.0 - T) * (1.0 - T) + Corners[Index] * (2.0 * (1.0 - T) * T) + B * (T * T));
		}
	}
	Line.Add(Corners.Last());
	for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
	{
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(Line[Index], Line[Index + 1]) / 3.0));
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			Road.Points.Add(FMath::Lerp(Line[Index], Line[Index + 1], static_cast<double>(Step) / Steps));
		}
	}
	Road.Points.Add(Line.Last());
	return Road;
}

FIronveilMapGeography::FPath FIronveilMapGeography::MakePath(const TArray<FVector2D>& Corners, double Width)
{
	FPath Path;
	Path.Width = Width;
	// Bends as tight as people turn (three widths), a point every 2.5 m so the narrow ribbon follows the ground.
	Path.Points = RoundedLine(Corners, Width * 3.0, 2.5);
	return Path;
}

double FIronveilMapGeography::FPath::HalfWidthAt(double Along, double Length) const
{
	// Where it peters out the tread narrows to a trace over its last 6 m, and the worn earth with it.
	constexpr double Fade = 6.0;
	double Narrowing = 1.0;
	if (Start.Kind == FRoad::EEnd::Cap)
	{
		Narrowing *= FMath::Lerp(0.1, 1.0, SmoothStep(0.0, Fade, Along));
	}
	if (End.Kind == FRoad::EEnd::Cap)
	{
		Narrowing *= FMath::Lerp(0.1, 1.0, SmoothStep(0.0, Fade, Length - Along));
	}
	return Width * 0.5 * Narrowing;
}

void FIronveilMapGeography::FinishPaths()
{
	using EEnd = FRoad::EEnd;
	// How far inside a road's tarmac a path's end is laid: its earth runs on under the road's crumbled verge with no strip
	// of grass between, and no paved mouth is laid (a footpath meets a road as a worn gap in its verge).
	constexpr double PathTuck = 0.5;
	int32 Joins = 0;
	int32 Pads = 0;
	int32 Caps = 0;
	double Length = 0.0;
	for (int32 Number = 0; Number < Paths.Num(); ++Number)
	{
		FPath& Path = Paths[Number];
		if (Path.Points.Num() < 2)
		{
			continue;
		}
		for (const bool bStart : { true, false })
		{
			FRoad::FEnd& End = bStart ? Path.Start : Path.End;
			if (End.Kind == EEnd::Pad)
			{
				++Pads;
				continue;
			}
			// The road under the end, if any: the one whose middle is nearest, within its half-width and a margin.
			const FVector2D At = bStart ? Path.Points[0] : Path.Points.Last();
			int32 Nearest = INDEX_NONE;
			double Best = TNumericLimits<double>::Max();
			for (int32 RoadNumber = 0; RoadNumber < Roads.Num(); ++RoadNumber)
			{
				const double Distance = DistanceToLine(Roads[RoadNumber].Points, At);
				if (Distance <= Roads[RoadNumber].Width * 0.5 + 1.5 && Distance < Best)
				{
					Nearest = RoadNumber;
					Best = Distance;
				}
			}
			if (Nearest == INDEX_NONE)
			{
				End.Kind = EEnd::Cap;
				++Caps;
				continue;
			}
			const FRoad& Road = Roads[Nearest];
			const double Tarmac = Road.Width * 0.5;
			// A path laid from the road's middle: the points still on its tarmac dropped, so it leaves from the edge.
			auto Neighbour = [&]() { return bStart ? Path.Points[1] : Path.Points[Path.Points.Num() - 2]; };
			while (Path.Points.Num() > 2 && DistanceToLine(Road.Points, Neighbour()) < Tarmac)
			{
				Path.Points.RemoveAt(bStart ? 1 : Path.Points.Num() - 2);
			}
			FVector2D Closest = At;
			FVector2D Along = FVector2D::ZeroVector;
			DistanceToLine(Road.Points, Neighbour(), &Closest, &Along);
			FVector2D Side(-Along.Y, Along.X);
			if (FVector2D::DotProduct(Side, Neighbour() - Closest) < 0.0)
			{
				Side = -Side;
			}
			(bStart ? Path.Points[0] : Path.Points.Last()) = Closest + Side * (Tarmac - PathTuck);
			End.Kind = EEnd::Join;
			End.JoinRoad = Nearest;
			End.JoinHalfWidth = Tarmac;
			++Joins;
		}
		if (Path.Width < 1.8 || Path.Width > 3.0)
		{
			UE_LOG(LogIronveilContent, Warning, TEXT("Path %d is %.1f m wide; a footpath is 1.8 to 3 m."), Number, Path.Width);
		}
		Length += AlongOf(Path.Points).Last();
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Paths: %d, %.0f m, their ends %d on roads, %d at yards and landings, %d petering out."), Paths.Num(), Length, Joins, Pads, Caps);
}

void FIronveilMapGeography::LogRoadEnds() const
{
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		const FRoad& Road = Roads[Index];
		// Every end, for checking them one by one (pictures of each junction and square end).
		for (const bool bStart : { true, false })
		{
			const FRoad::FEnd& End = bStart ? Road.Start : Road.End;
			const FVector2D& At = bStart ? Road.Points[0] : Road.Points.Last();
			const FVector2D Inward = ((bStart ? Road.Points[1] : Road.Points[Road.Points.Num() - 2]) - At).GetSafeNormal();
			static const TCHAR* const Kinds[] = { TEXT("rounded"), TEXT("join"), TEXT("runs on"), TEXT("bridge"), TEXT("pad") };
			UE_LOG(LogIronveilContent, Display, TEXT("Road end: road %d %s, %s at (%.1f, %.1f) heading (%.3f, %.3f), %.1f m wide, joins %d, height %.0f."), Index,
				bStart ? TEXT("start") : TEXT("end"), Kinds[static_cast<int32>(End.Kind)], At.X, At.Y, Inward.X, Inward.Y, Road.Width, End.JoinRoad,
				Road.Heights.Num() ? (bStart ? Road.Heights[0] : Road.Heights.Last()) : 0.f);
		}
	}
}

float FIronveilMapGeography::JunctionSurface(const FVector2D& P, int32 RoadNumber, float Height) const
{
	if (!Roads.IsValidIndex(RoadNumber))
	{
		return Height;
	}
	const FRoad& Road = Roads[RoadNumber];
	// The same reach as the road meshes' easing.
	const double Reach = Road.bPaved ? 6.0 : 4.0;
	for (const bool bStart : { true, false })
	{
		const FRoad::FEnd& End = bStart ? Road.Start : Road.End;
		if (End.Kind != FRoad::EEnd::Join || !Roads.IsValidIndex(End.JoinRoad) || Road.Points.IsEmpty())
		{
			continue;
		}
		const FVector2D& At = bStart ? Road.Points[0] : Road.Points.Last();
		const FRoad& Other = Roads[End.JoinRoad];
		if (FVector2D::Distance(P, At) > Other.Width * 0.5 / End.JoinSine + Reach + 8.0)
		{
			continue;
		}
		double Outside = TNumericLimits<double>::Max();
		float OtherHeight = Height;
		for (int32 Segment = 0; Segment + 1 < Other.Points.Num(); ++Segment)
		{
			double T = 0.0;
			const double Distance = SegmentDistance(P, Other.Points[Segment], Other.Points[Segment + 1], T) - Other.Width * 0.5;
			if (Distance < Outside)
			{
				Outside = Distance;
				OtherHeight = FMath::Lerp(Other.Heights[Segment], Other.Heights[Segment + 1], static_cast<float>(T));
			}
		}
		const double Weight = 1.0 - SmoothStep(0.0, Reach, FMath::Max(Outside, 0.0));
		return FMath::Lerp(Height, OtherHeight, static_cast<float>(Weight));
	}
	return Height;
}

void FIronveilMapGeography::MatchJunctionHeights()
{
	TArray<int32> ByRank;
	ByRank.SetNum(Roads.Num());
	TArray<FBox2D> Bounds;
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		ByRank[Roads[Index].Rank] = Index;
		// Wide enough to find a road running beside this one within the shared shoulder.
		Bounds.Add(FBox2D(Roads[Index].Points).ExpandBy(Roads[Index].Width + 12.0));
	}
	// Beyond its outermost pin a road's height returns to the land's over at least this far (metres), more for a bigger
	// difference, so its grade never changes suddenly there.
	constexpr double BlendLength = 25.0;
	// Paved roads climb at most 15%, earth tracks 20% (as hill roads and farm tracks do): local roads follow the land's
	// shape, smoothed, rather than being engineered level through it on deep cuttings and high banks.
	constexpr double MaxPavedGrade = 0.15;
	constexpr double MaxTrackGrade = 0.20;
	// A road giving way holds the other's height wherever their edges are this close (metres), so the ground between
	// them (levelled to whichever road is nearer) never steps from one road's height to the other's in the wedge of a
	// junction at a narrow angle; it climbs or falls on its own once clear.
	constexpr double SharedShoulder = 5.0;
	for (int32 Order = 0; Order < ByRank.Num(); ++Order)
	{
		FRoad& Road = Roads[ByRank[Order]];
		const int32 Count = Road.Points.Num();
		if (Count < 2)
		{
			continue;
		}
		const double MaxGrade = Road.bPaved ? MaxPavedGrade : MaxTrackGrade;
		const TArray<double> Along = AlongOf(Road.Points);
		// Pinned heights: every point of this road on a road with right of way over it (that road's height there, final
		// already), and an end on a pad or at a bridge's ramp (the land's own height there, which the place or the ramp
		// was levelled to).
		TArray<bool> bPinned;
		TArray<float> PinHeight;
		bPinned.Init(false, Count);
		PinHeight.Init(0.f, Count);
		for (const bool bStart : { true, false })
		{
			const FRoad::EEnd Kind = (bStart ? Road.Start : Road.End).Kind;
			if (Kind == FRoad::EEnd::Pad || Kind == FRoad::EEnd::Bridge)
			{
				const int32 Index = bStart ? 0 : Count - 1;
				bPinned[Index] = true;
				PinHeight[Index] = HeightAt(Road.Points[Index]);
			}
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector2D& P = Road.Points[Index];
			const FVector2D Heading = (Road.Points[FMath::Min(Index + 1, Count - 1)] - Road.Points[FMath::Max(Index - 1, 0)]).GetSafeNormal();
			double Best = TNumericLimits<double>::Max();
			float Target = 0.f;
			for (int32 Higher = 0; Higher < Order; ++Higher)
			{
				const int32 OtherNumber = ByRank[Higher];
				if (!Bounds[OtherNumber].IsInside(P))
				{
					continue;
				}
				const FRoad& Other = Roads[OtherNumber];
				for (int32 Segment = 0; Segment + 1 < Other.Points.Num(); ++Segment)
				{
					double T = 0.0;
					const double Distance = SegmentDistance(P, Other.Points[Segment], Other.Points[Segment + 1], T);
					// On its tarmac; and, the more nearly the two run side by side, out across the shoulder they share (a
					// road leaving square on shares none, so its climb starts at the other's edge).
					const double Alongside = FMath::Abs(FVector2D::DotProduct(Heading, (Other.Points[Segment + 1] - Other.Points[Segment]).GetSafeNormal()));
					if (Distance <= Other.Width * 0.5 + 0.5 + (Road.Width * 0.5 + SharedShoulder) * Alongside && Distance < Best)
					{
						Best = Distance;
						Target = FMath::Lerp(Other.Heights[Segment], Other.Heights[Segment + 1], static_cast<float>(T));
					}
				}
			}
			if (Best < TNumericLimits<double>::Max())
			{
				bPinned[Index] = true;
				PinHeight[Index] = Target;
			}
		}
		// The difference at each pin spread to the next, beyond the outermost ones fading back to the land, kinks relaxed
		// out and the grade held to MaxGrade.
		FairProfile(Road.Heights, Along, bPinned, PinHeight, MaxGrade, BlendLength, 0.05);
		const TArray<float>& H = Road.Heights;
		// How far the faired road leaves the land it crosses: cut into a rise or carried over a dip (cm).
		float Cut = 0.f;
		float Fill = 0.f;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Land = HeightAt(Road.Points[Index]);
			Cut = FMath::Max(Cut, Land - H[Index]);
			Fill = FMath::Max(Fill, H[Index] - Land);
		}
		if (Cut > 150.f || Fill > 150.f)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Road profile: road %d cut %.1f m into the land at most, carried %.1f m over it at most."), ByRank[Order], Cut / 100.f, Fill / 100.f);
		}

	}
}

double FIronveilMapGeography::ReliefWeight(const FVector2D& P, double PlaceReach) const
{
	// Full in the open country; less on the places' level ground (fading back in close round it), at the river's banks
	// (shaped on their own), at the coast, in the swamp and on the paddy fields, which lie flat as fields do.
	double Weight = 1.0;
	for (const FLevelledArea& Area : Levelled)
	{
		const double DX = FMath::Max(FMath::Abs(P.X - Area.Center.X) - Area.HalfSize.X, 0.0);
		const double DY = FMath::Max(FMath::Abs(P.Y - Area.Center.Y) - Area.HalfSize.Y, 0.0);
		Weight *= SmoothStep(Area.Feather * 0.4, Area.Feather + PlaceReach, FMath::Sqrt(DX * DX + DY * DY));
	}
	const double RiverEdge = FMath::Abs(P.X - RiverCenterX(P.Y)) - RiverHalfWidth(P.Y);
	Weight *= SmoothStep(25.0, 80.0, RiverEdge);
	Weight *= SmoothStep(15.0, 120.0, -SeaDistance(P));
	Weight *= 1.0 - SwampWeight(P, 80.0);
	for (const FPaddy& Field : PaddyFields)
	{
		Weight *= 1.0 - RectangleWeight(P, (Field.Min + Field.Max) * 0.5, (Field.Max - Field.Min) * 0.5, 30.0);
	}
	for (const FVector3d& Pond : Ponds)
	{
		Weight *= SmoothStep(Pond.Z, Pond.Z + 40.0, FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)));
	}
	return Weight;
}

float FIronveilMapGeography::RawHeight(const FVector2D& P) const
{
	if (bFlat)
	{
		return FlatRelief ? static_cast<float>(FlatRelief(P)) : FlatHeight;
	}
	const double X = P.X;
	const double Y = P.Y;
	// The landform (MacroHeight): the low west and shores, the mid ground over the middle, the high east.
	double Height = MacroHeight(P);

	// On it, rolling country: swells and hollows 300-400 m across (a metre or two either way), folds 100-150 m across (a
	// metre or two, enough to hide a player lying down from one standing a field away), smaller rises and a little
	// unevenness underfoot; down the slopes, gullies and the spurs between them; knolls and broken ground on the high
	// ground. All eased round the places so their ground is level, at the river and the coast, and on the paddies.
	const double Relief = ReliefWeight(P, 40.0);
	if (Relief > 0.0)
	{
		double Rolling = 400.0 * (Fbm(X / 360.0, Y / 360.0, 3, 21) - 0.5) + 700.0 * (Fbm(X / 120.0, Y / 120.0, 3, 22) - 0.5)
			+ 320.0 * (Fbm(X / 55.0, Y / 55.0, 2, 25) - 0.5) + 70.0 * (Fbm(X / 30.0, Y / 30.0, 2, 23) - 0.5);
		// Hollows stay shallower than the swells rise.
		if (Rolling < 0.0)
		{
			Rolling *= 0.6;
		}
		// Gullies: sharp-bottomed lines where the noise crosses its middle, broad spurs between, only where the land falls.
		const double Fall = SmoothStep(0.05, 0.16, MacroSlope(P));
		if (Fall > 0.0)
		{
			Rolling += 900.0 * Fall * (FMath::Abs(2.0 * Fbm(X / 85.0, Y / 85.0, 3, 27) - 1.0) - 0.2);
		}
		Rolling += 300.0 * SmoothStep(3400.0, 4800.0, Height) * (Fbm(X / 32.0, Y / 32.0, 2, 29) - 0.5);
		Height += Relief * Rolling;
	}

	// The Sundarbans lie just above the water.
	const double Swamp = SwampWeight(P, 60.0);
	Height = FMath::Lerp(Height, 70.0 + 60.0 * (Fbm(X / 90.0, Y / 90.0, 3, 2) - 0.5), Swamp);

	// Dry land everywhere the river, ponds and sea are not cut in later: no puddles in the hollows.
	return static_cast<float>(FMath::Max(Height, 50.0));
}

float FIronveilMapGeography::NaturalHeight(const FVector2D& P) const
{
	double Height = RawHeight(P);
	for (const FLevelledArea& Area : Levelled)
	{
		const double Weight = RectangleWeight(P, Area.Center, Area.HalfSize, Area.Feather);
		if (Weight > 0.0)
		{
			// A gentle tilt across some places' ground, so even they are not dead level.
			const double Target = Area.Height + FVector2D::DotProduct(Area.Tilt, P - Area.Center);
			Height = FMath::Lerp(Height, Target, Weight);
		}
	}
	return static_cast<float>(Height);
}

void FIronveilMapGeography::BuildRoadProfiles()
{
	for (FRoad& Road : Roads)
	{
		TArray<float> Raw;
		for (const FVector2D& Point : Road.Points)
		{
			Raw.Add(HeightAt(Point));
		}
		// Smoothed by distance (a bell about 15 m wide either way), so a road rides over the land's small bumps.
		Road.Heights = SmoothedAlong(Raw, AlongOf(Road.Points), 15.0);
	}
	MatchJunctionHeights();
	LogRoadEnds();
	for (int32 RoadIndexValue = 0; RoadIndexValue < Roads.Num(); ++RoadIndexValue)
	{
		const FRoad& Road = Roads[RoadIndexValue];
		for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
		{
			FSegmentIndex::FSegment Segment;
			Segment.A = Road.Points[Index];
			Segment.B = Road.Points[Index + 1];
			Segment.HalfA = Road.Width * 0.5;
			Segment.HalfB = Road.Width * 0.5;
			Segment.HeightA = Road.Heights[Index];
			Segment.HeightB = Road.Heights[Index + 1];
			Segment.Owner = RoadIndexValue;
			// Far enough out to reach the foot of the widest bank (a cut or fill of about 10 m).
			RoadIndex.Add(Segment, Road.Width * 0.5 + 30.0);
		}
	}
}

void FIronveilMapGeography::BuildPathProfiles()
{
	// A path rides the land's small rises as a trodden way does: smoothed over a bell 5 m wide either way (a road's is
	// 15 m), climbing at most 35% where its pins leave room, and back on the land within about 8 m of a pin rather than
	// riding a road's long, gentle bank (a path on a 25 m embankment would stand proud of the field it crosses).
	constexpr double PathBell = 5.0;
	constexpr double MaxPathGrade = 0.35;
	constexpr double PathBlendLength = 8.0;
	constexpr double PathBlendGrade = 0.25;
	// Pinned beside a road across the strip the road levels past its tarmac (BuildHeights: 4.5 m, 9 cm under its
	// surface), so it leaves at the road's own ground and climbs only where the road's bank does; and at a pad, at the
	// place's ground.
	constexpr double RoadLevelReach = 4.5;
	constexpr float RoadGroundUnder = 9.f;
	for (int32 Number = 0; Number < Paths.Num(); ++Number)
	{
		FPath& Path = Paths[Number];
		const int32 Count = Path.Points.Num();
		if (Count < 2)
		{
			continue;
		}
		const TArray<double> Along = AlongOf(Path.Points);
		TArray<float> Raw;
		for (const FVector2D& Point : Path.Points)
		{
			Raw.Add(HeightAt(Point));
		}
		Path.Heights = SmoothedAlong(Raw, Along, PathBell);
		TArray<bool> bPinned;
		TArray<float> PinHeight;
		bPinned.Init(false, Count);
		PinHeight.Init(0.f, Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			double Edge = 0.0;
			double T = 0.0;
			const FSegmentIndex::FSegment* Road = RoadIndex.Nearest(Path.Points[Index], Edge, T);
			if (Road && Edge <= RoadLevelReach)
			{
				bPinned[Index] = true;
				PinHeight[Index] = JunctionSurface(Path.Points[Index], Road->Owner, FMath::Lerp(Road->HeightA, Road->HeightB, static_cast<float>(T))) - RoadGroundUnder;
			}
		}
		for (const bool bStart : { true, false })
		{
			if ((bStart ? Path.Start : Path.End).Kind == FRoad::EEnd::Pad)
			{
				const int32 Index = bStart ? 0 : Count - 1;
				bPinned[Index] = true;
				PinHeight[Index] = HeightAt(Path.Points[Index]);
			}
		}
		FairProfile(Path.Heights, Along, bPinned, PinHeight, MaxPathGrade, PathBlendLength, PathBlendGrade);

		// How far it leaves the land, and its steepest climb over 5 m: told only when it cuts or carries more than 1.5 m or
		// climbs past 35%, for laying it round the rise instead.
		float Cut = 0.f;
		float Fill = 0.f;
		double Steepest = 0.0;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Cut = FMath::Max(Cut, Raw[Index] - Path.Heights[Index]);
			Fill = FMath::Max(Fill, Path.Heights[Index] - Raw[Index]);
			if (Index >= 2)
			{
				Steepest = FMath::Max(Steepest, FMath::Abs(Path.Heights[Index] - Path.Heights[Index - 2]) / 100.0 / FMath::Max(Along[Index] - Along[Index - 2], 0.01));
			}
		}
		if (Cut > 150.f || Fill > 150.f || Steepest > MaxPathGrade + 0.01)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("Path profile: path %d cut %.1f m into the land at most, carried %.1f m over it at most, %.0f%% at its steepest."), Number,
				Cut / 100.f, Fill / 100.f, Steepest * 100.0);
		}
		const double Length = Along.Last();
		for (int32 Index = 0; Index + 1 < Count; ++Index)
		{
			FSegmentIndex::FSegment Segment;
			Segment.A = Path.Points[Index];
			Segment.B = Path.Points[Index + 1];
			Segment.HalfA = Path.HalfWidthAt(Along[Index], Length);
			Segment.HalfB = Path.HalfWidthAt(Along[Index + 1], Length);
			Segment.HeightA = Path.Heights[Index];
			Segment.HeightB = Path.Heights[Index + 1];
			Segment.Owner = Number;
			// Out past the foot of the widest bank its levelling lays (a rise of about 5 m).
			PathIndex.Add(Segment, Path.Width * 0.5 + 16.0);
		}
		for (const bool bStart : { true, false })
		{
			const FRoad::FEnd& End = bStart ? Path.Start : Path.End;
			const FVector2D& At = bStart ? Path.Points[0] : Path.Points.Last();
			const FString How = End.Kind == FRoad::EEnd::Join ? FString::Printf(TEXT("on road %d"), End.JoinRoad) : FString(End.Kind == FRoad::EEnd::Pad ? TEXT("pad") : TEXT("peters out"));
			UE_LOG(LogIronveilContent, Display, TEXT("Path end: path %d %s, %s at (%.1f, %.1f), %.1f m wide, height %.0f."), Number, bStart ? TEXT("start") : TEXT("end"), *How,
				At.X, At.Y, Path.Width, bStart ? Path.Heights[0] : Path.Heights.Last());
		}
	}
}

void FIronveilMapGeography::BuildHeights()
{
	// Areas levelled at the land's own height take it from where they stand; at the ground's, from the land as the areas
	// before them have left it.
	for (int32 Index = 0; Index < Levelled.Num(); ++Index)
	{
		FLevelledArea& Area = Levelled[Index];
		const FVector2D At = Area.Center + Area.LevelFrom;
		if (Area.Height == NaturalLevel)
		{
			Area.Height = RawHeight(At) - Area.Sink;
		}
		else if (Area.Height == GroundLevel)
		{
			double Height = RawHeight(At);
			for (int32 Before = 0; Before < Index; ++Before)
			{
				const FLevelledArea& Earlier = Levelled[Before];
				const double Weight = RectangleWeight(At, Earlier.Center, Earlier.HalfSize, Earlier.Feather);
				if (Weight > 0.0)
				{
					Height = FMath::Lerp(Height, static_cast<double>(Earlier.Height) + FVector2D::DotProduct(Earlier.Tilt, At - Earlier.Center), Weight);
				}
			}
			Area.Height = static_cast<float>(Height) - Area.Sink;
		}
	}

	GridPoints = FMath::RoundToInt((MapSize + Margin * 2.0) / GridSpacing) + 1;
	Heights.SetNumUninitialized(GridPoints * GridPoints);
	ParallelFor(GridPoints, [this](int32 IY)
	{
		for (int32 IX = 0; IX < GridPoints; ++IX)
		{
			const FVector2D P(-Margin + IX * GridSpacing, -Margin + IY * GridSpacing);
			Heights[IY * GridPoints + IX] = NaturalHeight(P);
		}
	});

	// Roads: their surface follows the land, smoothed over 45 m, meets the roads it joins or crosses flush, and the land
	// is levelled under and beside them. Then the paths, which meet the roads' levelled ground.
	BuildRoadProfiles();
	BuildPathProfiles();

	// A small map with ground of its own: its land worked out at each point (SmallMapLand), finer over the playable square,
	// and the backdrop's coarse cells laid well under the roads that cross them.
	const bool bSmallMap = bFlat && FlatMix;
	if (bSmallMap)
	{
		ParallelFor(GridPoints, [this](int32 IY)
		{
			for (int32 IX = 0; IX < GridPoints; ++IX)
			{
				const FVector2D P(-Margin + IX * GridSpacing, -Margin + IY * GridSpacing);
				double Edge = 0.0;
				double T = 0.0;
				const double Under = RoadIndex.Nearest(P, Edge, T) ? 30.0 * (1.0 - SmoothStep(8.0, 13.0, Edge)) : 0.0;
				float& Height = Heights[IY * GridPoints + IX];
				Height = SmallMapLand(P) - static_cast<float>(Under);
				FOverlay Overlay;
				if (OverlayAt(P, Overlay))
				{
					Height = FMath::Min(Height, static_cast<float>(Overlay.Under));
				}
			}
		});
		BuildFineLand();
	}

	ParallelFor(bSmallMap ? 0 : GridPoints, [this](int32 IY)
	{
		for (int32 IX = 0; IX < GridPoints; ++IX)
		{
			const FVector2D P(-Margin + IX * GridSpacing, -Margin + IY * GridSpacing);
			float& Height = Heights[IY * GridPoints + IX];

			double EdgeDistance = 0.0;
			double T = 0.0;
			// The road's levelled ground here and how firmly it is held against the cuts below: as far as it is levelled
			// (fully to 5 m beyond the tarmac's edge, released by 11 m).
			float RoadGround = 0.f;
			double RoadHold = 0.0;
			if (const FSegmentIndex::FSegment* Road = RoadIndex.Nearest(P, EdgeDistance, T))
			{
				const float Surface = JunctionSurface(P, Road->Owner, FMath::Lerp(Road->HeightA, Road->HeightB, static_cast<float>(T))) - 9.f;
				// Level to 4.5 m beyond the tarmac's edge, so every terrain triangle under the road or its verges (whose
				// corners can lie a cell's diagonal, 4.4 m, away) is level with it: no ground showing through a road cut
				// into a slope, and no verge left in the air over a falling one. The land returns over a bank as wide as a
				// built one would be (at least 2.5 m out for every metre of cut or fill, 6.5 m at the least), never a cliff.
				const double Rise = FMath::Abs(static_cast<double>(Height) - static_cast<double>(Surface)) / 100.0;
				const double Blend = SmoothStep(4.5, 4.5 + FMath::Max(6.5, 2.5 * Rise), EdgeDistance);
				Height = static_cast<float>(FMath::Lerp(static_cast<double>(Surface), static_cast<double>(Height), Blend));
				RoadGround = Surface;
				RoadHold = 1.0 - SmoothStep(5.0, 11.0, EdgeDistance);
			}

			// A path's trodden ground: the land levelled to it only across it and a step either side (3.5 m from its
			// middle), returning over a bank of max(3 m, 2 m for every metre of rise), so a path follows the slope instead
			// of benching into it; beside a road the road keeps its own levelling (the path's profile meets it there).
			float PathGround = 0.f;
			double PathHold = 0.0;
			double PathEdge = 0.0;
			double PathT = 0.0;
			if (const FSegmentIndex::FSegment* Path = PathIndex.Nearest(P, PathEdge, PathT))
			{
				constexpr double PathLevelReach = 3.5;
				const double FromMiddle = PathEdge + FMath::Lerp(Path->HalfA, Path->HalfB, PathT);
				const double Surface = FMath::Lerp(Path->HeightA, Path->HeightB, static_cast<float>(PathT));
				const double Rise = FMath::Abs(static_cast<double>(Height) - Surface) / 100.0;
				const double Level = (1.0 - SmoothStep(PathLevelReach, PathLevelReach + FMath::Max(3.0, 2.0 * Rise), FromMiddle)) * (1.0 - RoadHold);
				Height = static_cast<float>(FMath::Lerp(static_cast<double>(Height), Surface, Level));
				PathGround = static_cast<float>(Surface);
				PathHold = (1.0 - SmoothStep(PathLevelReach - 1.0, PathLevelReach, FromMiddle)) * (1.0 - RoadHold);
			}

			// The river: its banks (RiverBankHeight), cut below whatever the land was, except under the bridges' abutments,
			// which hold the bank there. The Sundarbans' creek: a flat bed with sloping banks.
			if (const FSegmentIndex::FSegment* Water = WaterIndex.Nearest(P, EdgeDistance, T))
			{
				if (Water->Owner == 0)
				{
					bool bAbutment = false;
					for (const FBridge& Bridge : Bridges)
					{
						for (const double Along : { Bridge.DeckStart, Bridge.DeckEnd })
						{
							const double Out = Along < (Bridge.DeckStart + Bridge.DeckEnd) * 0.5 ? -6.0 : 6.0;
							bAbutment |= RectangleWeight(P, Bridge.At(Along + Out), FVector2D(10.0, Bridge.Width / 200.0 + 3.0), 1.0) > 0.5;
						}
					}
					if (!bAbutment)
					{
						const double Side = P.X > RiverCenterX(P.Y) ? 1.0 : -1.0;
						Height = FMath::Min(Height, RiverBankHeight(EdgeDistance, P.Y, Side, P));
					}
				}
				else
				{
					const FVector2D& Bed = WaterwayBeds[Water->Owner];
					const double Profile = FMath::Lerp(static_cast<double>(Bed.X), static_cast<double>(Height), SmoothStep(0.0, Bed.Y, EdgeDistance));
					Height = FMath::Min(Height, static_cast<float>(Profile));
				}
			}
			for (const FVector3d& Pond : Ponds)
			{
				const double Edge = FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z;
				const double Bank = FMath::Max(10.0, 1.5 * (static_cast<double>(Height) + 90.0) / 55.0);
				if (Edge < Bank)
				{
					Height = FMath::Min(Height, static_cast<float>(FMath::Lerp(-90.0, static_cast<double>(Height), SmoothStep(-1.0, Bank, Edge))));
				}
			}

			// The coast: beaches shelving into knee-deep water for 30 m, then dropping away (the barrier stops players);
			// at the quay deep at once, the ship-breaking beach a long tidal flat, the mangroves low mud, under the
			// upland rock falling into the sea.
			const double Sea = SeaDistance(P);
			const bool bQuay = !bFlat && IsQuay(P);
			const double Flat = bFlat ? 0.0 : TidalFlatWeight(P);
			const double Mangrove = bFlat ? 0.0 : MangroveCoastWeight(P);
			const double Rock = bFlat ? 0.0 : RockCoastWeight(P);
			const double ShoreHeight = FMath::Lerp(FMath::Lerp(35.0, 20.0, Mangrove), 10.0, Flat);
			// The ground crosses the waterline on one even slope, the same just out to sea as just up the shore, so the
			// water's edge is the coastline itself: a step there left the terrain's grid drawing it as a staircase.
			constexpr double WaterlineRamp = 4.0;
			const double WaterlineSlope = ShoreHeight / WaterlineRamp;
			if (Sea > 0.0)
			{
				constexpr double Shelf = 30.0;
				double Bed = Sea < Shelf ? FMath::Lerp(-8.0, -46.0, Sea / Shelf) : (Sea < Shelf + 30.0 ? FMath::Lerp(-46.0, -420.0, (Sea - Shelf) / 30.0) : -420.0 - FMath::Min((Sea - Shelf - 30.0) * 3.0, 380.0));
				Bed = bQuay ? -420.0 : FMath::Max(Bed, -WaterlineSlope * Sea);
				Height = FMath::Min(Height, static_cast<float>(Bed));
			}
			else if (!bQuay)
			{
				const double Reach = FMath::Lerp(FMath::Lerp(FMath::Lerp(70.0, 26.0, Rock), 70.0, Mangrove), 110.0, Flat);
				if (-Sea < Reach)
				{
					double Target = FMath::Lerp(ShoreHeight, static_cast<double>(Height), SmoothStep(0.0, Reach, -Sea));
					// A place's levelled ground near the shore (the resort, a farmyard, the hamlet) keeps its level: the beach
					// falls away from its edge, over half its feather, instead of cutting into it.
					double Pad = 0.0;
					for (const FLevelledArea& Area : Levelled)
					{
						Pad = FMath::Max(Pad, RectangleWeight(P, Area.Center, Area.HalfSize, Area.Feather * 0.5));
					}
					Target = FMath::Lerp(Target, static_cast<double>(Height), Pad) * FMath::Min(-Sea / WaterlineRamp, 1.0);
					Height = FMath::Min(Height, static_cast<float>(Target));
				}
			}
			// A road keeps its ground: where a river bank, a pond's edge or the shore would cut under it or its shoulders,
			// it runs on a low bank of its own instead, its verges never left standing in the air.
			if (RoadHold > 0.0 && Height < RoadGround)
			{
				Height = FMath::Lerp(Height, RoadGround, static_cast<float>(RoadHold));
			}
			// A path's tread likewise: a river bank or the shore does not cut under it.
			if (PathHold > 0.0 && Height < PathGround)
			{
				Height = FMath::Lerp(Height, PathGround, static_cast<float>(PathHold));
			}
		}
	});

	// Ground blend weights on the same grid, for the terrain's vertex colours and the map picture.
	WeightGrid.SetNumUninitialized(GridPoints * GridPoints);
	ParallelFor(GridPoints, [this](int32 IY)
	{
		for (int32 IX = 0; IX < GridPoints; ++IX)
		{
			WeightGrid[IY * GridPoints + IX] = WeightsAt(FVector2D(-Margin + IX * GridSpacing, -Margin + IY * GridSpacing), Heights[IY * GridPoints + IX]);
		}
	});
}

float FIronveilMapGeography::SmallMapLand(const FVector2D& P) const
{
	double Height = NaturalHeight(P);
	double Edge = 0.0;
	double T = 0.0;
	double Clear = 1.0;
	if (const FSegmentIndex::FSegment* const Road = RoadIndex.Nearest(P, Edge, T))
	{
		// Levelled across the road and a step past it, back to the land over a bank at least 2.5 m out for each metre of
		// cut or fill: narrower than the island's, for the shoulders and ditches are drawn by the road's own mesh.
		const bool bPaved = Roads[Road->Owner].bPaved;
		const double Surface = JunctionSurface(P, Road->Owner, FMath::Lerp(Road->HeightA, Road->HeightB, static_cast<float>(T))) - (bPaved ? 2.0 : 0.0);
		const double Level = bPaved ? 1.5 : 0.6;
		const double Rise = FMath::Abs(Height - Surface) / 100.0;
		Height = FMath::Lerp(Surface, Height, SmoothStep(Level, Level + FMath::Max(bPaved ? 5.5 : 3.5, 2.5 * Rise), Edge));
		Clear = bPaved ? SmoothStep(0.9, 1.8, Edge) : SmoothStep(0.2, 1.4, Edge);
	}
	if (FlatCarve && Clear > 0.0)
	{
		double Pads = 0.0;
		for (const FLevelledArea& Area : Levelled)
		{
			Pads = FMath::Max(Pads, RectangleWeight(P, Area.Center, Area.HalfSize, Area.Feather * 0.6));
		}
		Height += FlatCarve(P) * Clear * (1.0 - Pads);
	}
	return static_cast<float>(Height);
}

void FIronveilMapGeography::BuildFineLand()
{
	FineLand.SetNumUninitialized(FinePointsX * FinePointsY);
	FineMesh.SetNumUninitialized(FinePointsX * FinePointsY);
	// Along the playable square's edge the land comes down to the straight 12.5 m sides of the scenery tiles beside it, over
	// 9 m: where it stood higher, the hanging skirt of its tile showed as a strip of stretched turf across the grass
	// (2026-12-24, taken for a row of stubble among the firs). Not by a road, whose own mesh crosses the edge.
	constexpr int32 SceneryStride = 4;
	constexpr int32 Outside = 2;
	auto ToScenery = [this](const FVector2D& P)
	{
		const FVector2D Low = FinePlace(Outside, Outside);
		const FVector2D High = FinePlace(FinePointsX - 1 - Outside, FinePointsY - 1 - Outside);
		const double ToSide[] = { P.X - Low.X, High.X - P.X, P.Y - Low.Y, High.Y - P.Y };
		int32 Side = 0;
		for (int32 Index = 1; Index < 4; ++Index)
		{
			Side = ToSide[Index] < ToSide[Side] ? Index : Side;
		}
		double Edge = 0.0;
		double T = 0.0;
		const double Share = (1.0 - SmoothStep(0.0, 9.0, ToSide[Side])) * (RoadIndex.Nearest(P, Edge, T) ? SmoothStep(13.0, 18.0, Edge) : 1.0);
		if (Share <= 0.0)
		{
			return 0.f;
		}
		FVector2D At(FMath::Clamp(P.X, Low.X, High.X), FMath::Clamp(P.Y, Low.Y, High.Y));
		const int32 Axis = Side / 2;
		At[Axis] = Side % 2 == 0 ? Low[Axis] : High[Axis];
		constexpr double Step = GridSpacing * SceneryStride;
		const double Along = ((Side < 2 ? At.Y : At.X) + Margin) / Step;
		const int32 First = FMath::FloorToInt(Along + 1.0e-6);
		const int32 Across = FMath::RoundToInt(((Side < 2 ? At.X : At.Y) + Margin) / GridSpacing);
		auto Corner = [&](int32 Index) { return Side < 2 ? GridHeight(Across, Index * SceneryStride) : GridHeight(Index * SceneryStride, Across); };
		const float Straight = FMath::Lerp(Corner(First), Corner(First + 1), static_cast<float>(Along - First));
		return static_cast<float>(Share) * (Straight - SmallMapLand(At));
	};
	ParallelFor(FinePointsY, [this, &ToScenery](int32 IY)
	{
		for (int32 IX = 0; IX < FinePointsX; ++IX)
		{
			const FVector2D P = FinePlace(IX, IY);
			const float Land = SmallMapLand(P) + ToScenery(P);
			FineLand[FineIndex(IX, IY)] = Land;
			// Under the roads' own meshes, far enough in from their outer edges that no triangle with a sunk corner reaches
			// past them (a cell's diagonal is 2.2 m).
			FVerge Verge;
			float Sunk = Land;
			if (VergeAt(P, Verge))
			{
				if (Verge.Tarmac < TarmacReach - 2.2)
				{
					Sunk = FMath::Min(Land, Verge.Level) - (Verge.Tarmac < 0.6 ? 25.f : 14.f);
				}
				if (Verge.Track < TrackReach - 2.2)
				{
					Sunk = FMath::Min(Sunk, FMath::Min(Land, Verge.TrackLevel) - 22.f);
				}
			}
			FOverlay Overlay;
			if (OverlayAt(P, Overlay))
			{
				Sunk = FMath::Min(Sunk, static_cast<float>(Overlay.Under));
			}
			FineMesh[FineIndex(IX, IY)] = Sunk;
		}
	});
}

float FIronveilMapGeography::FineMeshHeight(int32 IX, int32 IY) const
{
	return IsOnFineGrid(IX, IY) ? FineMesh[FineIndex(IX, IY)] : FineLandHeight(IX, IY);
}

float FIronveilMapGeography::FineLandHeight(int32 IX, int32 IY) const
{
	return IsOnFineGrid(IX, IY) ? FineLand[FineIndex(IX, IY)] : MapHeightAt(FinePlace(IX, IY));
}

bool FIronveilMapGeography::VergeAt(const FVector2D& P, FVerge& Out) const
{
	double Edge = 0.0;
	double NearT = 0.0;
	if (!FlatMix || !RoadIndex.Nearest(P, Edge, NearT) || Edge > 8.0)
	{
		return false;
	}
	/** How P lies by one road: the nearest point along it, and how far past its last point P lies. */
	struct FNear
	{
		double Distance = 1.0e6;
		double Beyond = 0.0;
		double Beside = 0.0;
		float Height = 0.f;
		const FSegmentIndex::FSegment* Segment = nullptr;
		double T = 0.0;
	};
	TArray<FNear, TInlineAllocator<8>> Near;
	Near.SetNum(Roads.Num());
	RoadIndex.ForEachNear(P, [&](const FSegmentIndex::FSegment& Segment)
	{
		double T = 0.0;
		const double Distance = SegmentDistance(P, Segment.A, Segment.B, T);
		FNear& Best = Near[Segment.Owner];
		if (Distance < Best.Distance)
		{
			Best.Distance = Distance;
			Best.Height = FMath::Lerp(Segment.HeightA, Segment.HeightB, static_cast<float>(T));
			Best.Segment = &Segment;
			Best.T = T;
		}
	});
	// The tarmac's edges: a road's own (square across an end that runs on into a track), and two of them met by a corner
	// 6 m in radius, as a lorry turns.
	constexpr double Corner = 6.0;
	constexpr float CrownRise = 6.f;
	int32 First = INDEX_NONE;
	int32 Second = INDEX_NONE;
	double FirstEdge = 1.0e6;
	double SecondEdge = 1.0e6;
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		const FNear& Road = Near[Index];
		if (!Road.Segment || !Roads[Index].bPaved)
		{
			continue;
		}
		// A side road starts on the middle of the road it joins: behind that point it has no tarmac to round a corner to.
		if (Road.T <= 0.0 && Roads[Index].Start.Kind == FRoad::EEnd::Join && Road.Segment->A == Roads[Index].Points[0])
		{
			continue;
		}
		const double Half = Roads[Index].Width * 0.5;
		double Outside = Road.Distance - Half;
		if (Road.T >= 1.0 && Road.Segment->B == Roads[Index].Points.Last())
		{
			const FVector2D Along = (Road.Segment->B - Road.Segment->A).GetSafeNormal();
			const FVector2D From = P - Road.Segment->B;
			Outside = FMath::Max(FMath::Abs(FVector2D::CrossProduct(Along, From)) - Half, FVector2D::DotProduct(Along, From));
		}
		if (Outside < FirstEdge)
		{
			Second = First;
			SecondEdge = FirstEdge;
			First = Index;
			FirstEdge = Outside;
		}
		else if (Outside < SecondEdge)
		{
			Second = Index;
			SecondEdge = Outside;
		}
	}
	Out = FVerge();
	if (First != INDEX_NONE)
	{
		Out.Tarmac = FirstEdge;
		if (Second != INDEX_NONE && FirstEdge < Corner && SecondEdge < Corner)
		{
			Out.Tarmac = Corner - FMath::Sqrt(FMath::Square(Corner - FirstEdge) + FMath::Square(Corner - SecondEdge));
		}
		// The road with right of way keeps its crown across the mouth; the other's grows from nothing at its edge.
		int32 Owner = First;
		double Grown = 1.0;
		if (Second != INDEX_NONE)
		{
			const bool bFirstLeads = Roads[First].Rank < Roads[Second].Rank;
			const double LeaderEdge = bFirstLeads ? FirstEdge : SecondEdge;
			Owner = LeaderEdge <= 0.0 ? (bFirstLeads ? First : Second) : First;
			if (Roads[Owner].Rank > FMath::Min(Roads[First].Rank, Roads[Second].Rank))
			{
				Grown = SmoothStep(0.0, Corner, LeaderEdge);
			}
		}
		Out.Level = JunctionSurface(P, Owner, Near[Owner].Height) + 3.f;
		const double Across = FMath::Min(Near[Owner].Distance / (Roads[Owner].Width * 0.5), 1.0);
		Out.Crown = static_cast<float>(CrownRise * (1.0 - Across * Across) * Grown);
		Out.Kerb = FlatKerb && Out.Tarmac < 3.0 && Out.Tarmac > -1.0 ? FlatKerb(P) : 0.0;
	}
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		const FNear& Track = Near[Index];
		if (!Track.Segment || Roads[Index].bPaved || Track.Distance >= Out.Track)
		{
			continue;
		}
		const TArray<FVector2D>& Points = Roads[Index].Points;
		double Along = 0.0;
		double Length = 0.0;
		for (int32 Point = 0; Point + 1 < Points.Num(); ++Point)
		{
			const double Step = FVector2D::Distance(Points[Point], Points[Point + 1]);
			if (Points[Point] == Track.Segment->A && Points[Point + 1] == Track.Segment->B)
			{
				Along = Length + Step * Track.T;
			}
			Length += Step;
		}
		Out.Track = Track.Distance;
		Out.Along = Along;
		Out.TrackLevel = JunctionSurface(P, Index, Track.Height);
		// Its far end grown over: the ruts shallow out and the grass closes in over the last 6 m.
		Out.Trace = SmoothStep(0.2, 6.0, Length - Along);
	}
	return Out.Tarmac < 8.0 || Out.Track < 8.0;
}

float FIronveilMapGeography::VergeSurface(const FVector2D& P, const FVerge& Verge, float Outer) const
{
	double Height = Outer;
	double Smooth = TNumericLimits<double>::Max();
	auto Land = [&]()
	{
		if (Smooth == TNumericLimits<double>::Max())
		{
			Smooth = SmallMapLand(P);
		}
		return Smooth;
	};
	const double Edge = Verge.Tarmac;
	if (Edge < TarmacReach)
	{
		constexpr double KerbTop = 13.0;
		const double Tarmac = Verge.Level + Verge.Crown;
		if (Edge <= 0.05)
		{
			Height = Tarmac;
		}
		else
		{
			// Behind a kerb the ground is made up to its top; without one the shoulder falls away from the tarmac.
			const double Kerb = Verge.Kerb;
			const double Made = Verge.Level + KerbTop * Kerb * SmoothStep(0.05, 0.13, Edge) - Kerb * 1.5 * SmoothStep(0.13, 0.2, Edge)
				- (1.0 - Kerb) * 4.0 * FMath::Min(Edge, 1.0);
			Height = Edge < FMath::Lerp(0.7, 1.1, Kerb) ? Made : FMath::Lerp(Made, Land(), SmoothStep(FMath::Lerp(0.7, 1.1, Kerb), FMath::Lerp(2.0, 3.0, Kerb), Edge));
			Height = Edge > TarmacReach - 1.0 ? FMath::Lerp(Height, static_cast<double>(Outer), SmoothStep(TarmacReach - 1.0, TarmacReach, Edge)) : Height;
		}
	}
	if (Verge.Trace > 0.0 && Verge.Track < TrackReach && Edge > 0.05)
	{
		// Two wheel ruts 1.6 m apart, deeper in the soft stretches, the ground between them left standing and a low lip
		// thrown up outside.
		const double D = Verge.Track;
		const double Wander = 0.1 * (ValueNoise(Verge.Along / 6.0, 0.4, 311) - 0.5);
		const double Rut = 1.0 - SmoothStep(0.12, 0.36, FMath::Abs(D - 0.8 - Wander));
		const double Deep = 5.0 + 6.0 * ValueNoise(Verge.Along / 4.5, 0.7, 312);
		const double Tread = Verge.TrackLevel - 3.0 - Rut * Deep + 3.0 * (1.0 - SmoothStep(0.0, 0.5, D)) + 3.0 * (1.0 - SmoothStep(0.0, 0.3, FMath::Abs(D - 1.3)));
		double Own = D < 1.3 ? Tread : FMath::Lerp(Tread, Land(), SmoothStep(1.3, 2.4, D));
		Own = D > TrackReach - 0.9 ? FMath::Lerp(Own, static_cast<double>(Outer), SmoothStep(TrackReach - 0.9, TrackReach, D)) : Own;
		Height = FMath::Lerp(Height, Own, Verge.Trace * SmoothStep(0.1, 1.6, Edge));
	}
	return static_cast<float>(Height);
}

FLinearColor FIronveilMapGeography::FineMix(const FVector2D& P) const
{
	FLinearColor Mix = FlatMix ? FlatMix(P) : FLinearColor(0.f, 0.5f, 0.5f, 0.f);
	FVerge Verge;
	if (!VergeAt(P, Verge))
	{
		return Mix;
	}
	const double Ragged = 0.6 * ValueNoise(P.X / 1.1, P.Y / 1.1, 321) + 0.4 * ValueNoise(P.X / 0.35, P.Y / 0.35, 322) - 0.5;
	double Gravel = Mix.R;
	if (Verge.Tarmac < 6.0)
	{
		// A broken gravel shoulder where there is no kerb, its outer edge ragged; behind a kerb only a little spilled over.
		const double Edge = Verge.Tarmac;
		const double Shoulder = (1.0 - SmoothStep(0.45, 1.5, Edge + 1.3 * Ragged)) * FMath::Lerp(0.75 + 0.25 * SmoothStep(0.3, 0.6, ValueNoise(P.X / 5.0, P.Y / 5.0, 323)), 0.35, Verge.Kerb);
		Gravel = FMath::Max3(Gravel, Shoulder, 1.0 - SmoothStep(0.1, 0.35, Edge));
	}
	if (Verge.Trace > 0.0 && Verge.Track < 4.0)
	{
		// Loose stone dropped at a track's mouth, and some rolled into its ruts.
		const double Mouth = (1.0 - SmoothStep(1.5, 8.0, Verge.Tarmac + 3.0 * Ragged)) * (1.0 - SmoothStep(1.3, 2.6, Verge.Track + 1.2 * Ragged));
		// It comes and goes over several metres, thinning out stone by stone, never as a band laid across the rut.
		const double Stones = (1.0 - SmoothStep(0.2, 0.55, FMath::Abs(Verge.Track - 0.8))) * 0.58 * SmoothStep(0.25, 0.9, 0.7 * ValueNoise(P.X / 7.5, P.Y / 7.5, 324) + 0.3 * ValueNoise(P.X / 2.9, P.Y / 2.9, 326));
		Gravel = FMath::Max3(Gravel, Mouth * Verge.Trace, Stones * Verge.Trace);
		// Rain stands in the ruts longest.
		Mix.A = FMath::Max(Mix.A, static_cast<float>(0.55 * Verge.Trace * (1.0 - SmoothStep(0.1, 0.35, FMath::Abs(Verge.Track - 0.8))) * SmoothStep(0.35, 0.85, ValueNoise(P.X / 6.0, P.Y / 6.0, 325))));
	}
	Mix.R = static_cast<float>(FMath::Clamp(Gravel, 0.0, 1.0));
	return Mix;
}

FLinearColor FIronveilMapGeography::WeightsAt(const FVector2D& P, float Height) const
{
	const float Slope = SlopeAt(P);
	// Bare earth by what wears it (2026-12-21 reference review: round patches spread evenly read as spots): on the
	// steep slopes (the terrain material lays rock on the steepest), and in long winding rills across the
	// moderate ones, where water runs and walkers and animals cross, each a few metres wide and fading out over
	// more than a cell of the grid, so its edge never shows the grid's steps.
	double Dirt = SmoothStep(0.16, 0.36, Slope);
	{
		const double Warp = 1.6 * (Fbm(P.X / 50.0, P.Y / 50.0, 2, 81) - 0.5);
		const double Rill = 1.0 - FMath::Abs(2.0 * Fbm(P.X / 38.0 + Warp, P.Y / 38.0 - Warp, 3, 61) - 1.0);
		Dirt = FMath::Max(Dirt, SmoothStep(0.06, 0.14, Slope) * SmoothStep(0.86, 0.96, Rill) * 0.55);
	}
	// The dry hillside's turf worn through to pale stony earth in patches (the material pales its earth), more of
	// them where the slope steepens; each patch fades out over a few metres, wider than a cell of the grid, so its
	// edge never shows the grid's steps.
	if (const double Dry = bFlat ? 0.0 : DryHillsideWeight(P); Dry > 0.0)
	{
		const double Worn = SmoothStep(0.6, 0.8, Fbm(P.X / 16.0, P.Y / 16.0, 2, 71) + 2.0 * Slope);
		Dirt = FMath::Max(Dirt, Dry * Worn * 0.75);
	}
	double Sand = 0.0;
	double Mud = 0.0;
	double Field = 0.0;

	const double Sea = SeaDistance(P);
	// The island's coast, swamp, paddies and brick fields: none on a small map's own ground (FlatRelief).
	if (!bFlat)
	{
		const double Mangrove = MangroveCoastWeight(P);
		const double Flat = TidalFlatWeight(P);
		// The tidal flat: mud the whole way up the beached hulls (about 110 m), wet sand at the water.
		Mud = FMath::Max3(Mud, Mangrove * SmoothStep(-90.0, -25.0, Sea), Flat * SmoothStep(-130.0, -100.0, Sea));
		Sand = FMath::Max3(Sand, Flat * SmoothStep(-35.0, -5.0, Sea) * 0.6,
			(1.0 - FMath::Max(Mangrove, Flat)) * SmoothStep(-55.0, -22.0, Sea) * (1.0 - RockCoastWeight(P)));
	}

	double RiverEdge = 0.0;
	double T = 0.0;
	if (const FSegmentIndex::FSegment* Water = WaterIndex.Nearest(P, RiverEdge, T))
	{
		if (Water->Owner == 0)
		{
			// The river's beaches (the user's reference, 2026-12-14): pale sand from under the shallows up to the
			// foot of the bank, both sides all the way along; the bed's mud only out in the deep, where the water
			// hides it (the material lays sand over mud).
			// The sand fades out by distance up the foot of the bank, over more than a cell of the terrain's grid: by
			// height, on a steep bank, it went within one cell and the grid drew its edge as long teeth.
			const double Width = RiverBeachWidth(P.Y, P.X > RiverCenterX(P.Y) ? 1.0 : -1.0);
			const double Beach = (1.0 - SmoothStep(Width + 1.0, Width + 4.5, RiverEdge)) * (1.0 - SmoothStep(200.0, 350.0, static_cast<double>(Height)))
				* SmoothStep(-40.0, -15.0, static_cast<double>(Height));
			Sand = FMath::Max(Sand, Beach);
			if (RiverEdge < 55.0)
			{
				Dirt = FMath::Max(Dirt, SmoothStep(0.08, 0.2, static_cast<double>(Slope)) * 0.9);
			}
		}
		else
		{
			Mud = FMath::Max(Mud, 1.0 - SmoothStep(2.0, 8.0, RiverEdge));
		}
	}
	for (const FVector3d& Pond : Ponds)
	{
		Mud = FMath::Max(Mud, 1.0 - SmoothStep(1.0, 5.0, FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z));
	}
	if (Height < -20.f && Sea <= 0.0)
	{
		Mud = 1.0;
	}
	if (!bFlat)
	{
		Mud = FMath::Max(Mud, SwampWeight(P, 30.0) * 0.75);
	}

	if (!bFlat && IsPaddy(P))
	{
		Field = 1.0 - SmoothStep(4.0, 9.0, -RiverEdge);
	}

	// Worn ground where people work and walk: the brick fields' working yard and the compounds' yards.
	using namespace IronveilMapLayout;
	if (!bFlat)
	{
		Dirt = FMath::Max(Dirt, RectangleWeight(P, On(BrickFields, { 495.0, 885.0 }), FVector2D(52.0, 30.0), 12.0) * 0.75);
	}
	double RoadEdge = 0.0;
	const FSegmentIndex::FSegment* Road = RoadIndex.Nearest(P, RoadEdge, T);
	for (const FLevelledArea& Area : Levelled)
	{
		if (Area.Worn > 0.f)
		{
			Dirt = FMath::Max(Dirt, RectangleWeight(P, Area.Center, Area.HalfSize * 0.7, 6.0) * Area.Worn);
		}
		// A place's gateway: where a road or track runs along or into it, the ground beside the road trodden bare
		// in a broken apron, where vehicles pull off and people cross.
		if (Road && RoadEdge < 9.0)
		{
			const double Apron = RectangleWeight(P, Area.Center, Area.HalfSize, 5.0) * (1.0 - SmoothStep(3.0, 9.0, RoadEdge));
			// A small map wears its own gates and paths (its Weights): there the apron laid a brown strip along every yard's whole front.
			Dirt = FMath::Max(Dirt, Apron * SmoothStep(0.35, 0.6, Fbm(P.X / 9.0, P.Y / 9.0, 2, 89)) * (bFlat ? 0.15 : 0.6));
		}
	}
	if (Road)
	{
		// A paved road's grass verge runs up to its shoulder, as on the user's reference road (2026-12-14), only
		// faintly dusty along the edge, fading out over more than a cell of the terrain's grid so its line never
		// shows the grid's teeth (the 3.5 m band of bare earth looked laid on); an earth track fades out into the
		// grass over a metre or two, with no hard edge.
		const bool bTrack = !Roads[Road->Owner].bPaved;
		FVerge Verge;
		if (FlatMix && VergeAt(P, Verge))
		{
			// A small map's ground is drawn fine enough for the ruts themselves: earth in them and broken patches of it
			// between and beside them, where the island's cells can only tint the whole track. Along the tarmac, the dust
			// just past the shoulder, gone by 2.5 m.
			const double Ragged = 0.6 * ValueNoise(P.X / 0.9, P.Y / 0.9, 331) + 0.4 * ValueNoise(P.X / 0.3, P.Y / 0.3, 332) - 0.5;
			const double Rut = 1.0 - SmoothStep(0.24, 0.5, FMath::Abs(Verge.Track - 0.8) + 0.3 * Ragged);
			// Part worn all the way, or from the air a track is no more than two thin lines (drop review 2, 2026-12-27).
			const double Beside = 0.6 * (1.0 - SmoothStep(1.2, 1.9, Verge.Track + 0.8 * Ragged)) * FMath::Lerp(0.6, 1.0, SmoothStep(0.45, 0.65, ValueNoise(P.X / 2.3, P.Y / 2.3, 333)));
			Dirt = FMath::Max(Dirt, FMath::Max(Rut, Beside) * Verge.Trace);
			Dirt = FMath::Max(Dirt, 0.7 * (1.0 - SmoothStep(0.6, 2.3, Verge.Tarmac + 1.6 * Ragged)));
		}
		else
		{
			Dirt = FMath::Max(Dirt, bTrack ? (1.0 - SmoothStep(-0.6, 1.8, RoadEdge)) * 0.55 : (1.0 - SmoothStep(0.0, 4.0, RoadEdge)) * 0.3);
		}
	}
	// A path's worn earth, faint on the ground (its ribbon draws it up close): gone by 1.2 m past its edge, so
	// from afar, where the ribbon is not drawn, the line still reads, and the terrain's cells blur it.
	double PathEdge = 0.0;
	if (PathIndex.Nearest(P, PathEdge, T))
	{
		Dirt = FMath::Max(Dirt, (1.0 - SmoothStep(-0.3, 1.2, PathEdge)) * 0.45);
	}
	if (FlatWeights)
	{
		const FLinearColor Own = FlatWeights(P);
		Dirt = FMath::Max(Dirt, static_cast<double>(Own.R));
		Sand = FMath::Max(Sand, static_cast<double>(Own.G));
		Mud = FMath::Max(Mud, static_cast<double>(Own.B));
		Field = FMath::Max(Field, static_cast<double>(Own.A));
		Dirt = FMath::Lerp(Dirt, static_cast<double>(Own.R), SettledAt(P));
	}
	return FLinearColor(static_cast<float>(Dirt), static_cast<float>(Sand), static_cast<float>(Mud), static_cast<float>(Field));
}

FLinearColor FIronveilMapGeography::FineGroundWeights(const FVector2D& Metres) const
{
	return bFlat && WeightGrid.Num() == 0 ? FLinearColor::Transparent : WeightsAt(Metres, MapHeightAt(Metres));
}

float FIronveilMapGeography::GridHeight(int32 IX, int32 IY) const
{
	IX = FMath::Clamp(IX, 0, GridPoints - 1);
	IY = FMath::Clamp(IY, 0, GridPoints - 1);
	return Heights[IY * GridPoints + IX];
}

float FIronveilMapGeography::HeightAt(const FVector2D& Design) const
{
	return MapHeightAt(Shifted(Design));
}

float FIronveilMapGeography::MapHeightAt(const FVector2D& Metres) const
{
	if (bFlat && Heights.Num() == 0)
	{
		return FlatHeight;
	}
	FOverlay Overlay;
	if (OverlayAt(Metres, Overlay))
	{
		return static_cast<float>(Overlay.Top);
	}
	// Over a small map's playable land its finer grid.
	const double FineX = (Metres.X - FineMinX) / FineSpacing;
	const double FineY = (Metres.Y - FineMinY) / FineSpacing;
	const bool bFine = HasFineLand() && FineX >= 0.0 && FineY >= 0.0 && FineX < FinePointsX - 1 && FineY < FinePointsY - 1;
	const double GX = bFine ? FineX : (Metres.X + Margin) / GridSpacing;
	const double GY = bFine ? FineY : (Metres.Y + Margin) / GridSpacing;
	const int32 IX = FMath::FloorToInt(GX);
	const int32 IY = FMath::FloorToInt(GY);
	const float FX = static_cast<float>(GX - IX);
	const float FY = static_cast<float>(GY - IY);
	// The terrain mesh splits each cell along the same diagonal, so this matches its surface exactly.
	auto At = [&](int32 X, int32 Y) { return bFine ? FineLand[FineIndex(X, Y)] : GridHeight(X, Y); };
	const float H00 = At(IX, IY);
	const float H10 = At(IX + 1, IY);
	const float H01 = At(IX, IY + 1);
	const float H11 = At(IX + 1, IY + 1);
	const float Ground = FX + FY <= 1.f ? H00 + (H10 - H00) * FX + (H01 - H00) * FY : H11 + (H01 - H11) * (1.f - FX) + (H10 - H11) * (1.f - FY);
	// By a small map's roads and tracks, their own meshes' surface.
	FVerge Verge;
	return HasFineLand() && VergeAt(Metres, Verge) ? VergeSurface(Metres, Verge, Ground) : Ground;
}

FVector FIronveilMapGeography::GroundAt(const FVector2D& Design, float Lift) const
{
	const FVector2D Metres = Shifted(Design);
	const FVector2D World = MapToWorld2D(Metres);
	float Ground = MapHeightAt(Metres);
	// On a road's tarmac the ground is its surface, which is walked on (the land is levelled a few centimetres under it).
	double Edge = 0.0;
	double T = 0.0;
	// (A small map's MapHeightAt gives its tarmac's surface already.)
	const FSegmentIndex::FSegment* Road = HasFineLand() ? nullptr : RoadIndex.Nearest(Metres, Edge, T);
	if (Road && Edge <= 0.0 && Roads.IsValidIndex(Road->Owner))
	{
		Ground = FMath::Max(Ground, FMath::Lerp(Road->HeightA, Road->HeightB, static_cast<float>(T)) + RoadLift(Roads[Road->Owner], Roads.Num()));
	}
	return FVector(World.X, World.Y, Ground + Lift);
}

float FIronveilMapGeography::SlopeAt(const FVector2D& Design) const
{
	const FVector2D Metres = Shifted(Design);
	const double Step = GridSpacing;
	const float DX = (MapHeightAt(Metres + FVector2D(Step, 0.0)) - MapHeightAt(Metres - FVector2D(Step, 0.0))) / static_cast<float>(Step * 200.0);
	const float DY = (MapHeightAt(Metres + FVector2D(0.0, Step)) - MapHeightAt(Metres - FVector2D(0.0, Step))) / static_cast<float>(Step * 200.0);
	const FVector3f Normal = FVector3f(-DX, -DY, 1.f).GetSafeNormal();
	return 1.f - Normal.Z;
}

double FIronveilMapGeography::RiverDistance(const FVector2D& Design) const
{
	double Edge = 0.0;
	double T = 0.0;
	return WaterIndex.Nearest(Shifted(Design), Edge, T) ? Edge : 1.0e6;
}

double FIronveilMapGeography::RoadDistance(const FVector2D& Design) const
{
	double Edge = 0.0;
	double T = 0.0;
	return RoadIndex.Nearest(Shifted(Design), Edge, T) ? Edge : 1.0e6;
}

double FIronveilMapGeography::PathDistance(const FVector2D& Design) const
{
	double Edge = 0.0;
	double T = 0.0;
	return PathIndex.Nearest(Shifted(Design), Edge, T) ? Edge : 1.0e6;
}

bool FIronveilMapGeography::RoadSurfaceAt(const FVector2D& Design, double& OutEdge, float& OutSurface) const
{
	double T = 0.0;
	const FSegmentIndex::FSegment* Segment = RoadIndex.Nearest(Shifted(Design), OutEdge, T);
	if (!Segment || !Roads.IsValidIndex(Segment->Owner))
	{
		return false;
	}
	OutSurface = FMath::Lerp(Segment->HeightA, Segment->HeightB, static_cast<float>(T)) + RoadLift(Roads[Segment->Owner], Roads.Num());
	if (HasFineLand())
	{
		// Paving laid to a small map's road dives under its tarmac just short of the edge line, never over it.
		OutSurface = MapHeightAt(Shifted(Design)) - 8.f;
	}
	return true;
}

float FIronveilMapGeography::RoadLift(const FRoad& Road, int32 RoadCount)
{
	const float Class = Road.bPaved ? (Road.Width >= 7.5 ? 8.5f : (Road.Width >= 5.5 ? 7.5f : 6.5f)) : (Road.Width >= 3.5 ? 5.f : 4.5f);
	return Class + 0.4f * (1.f - static_cast<float>(Road.Rank) / FMath::Max(RoadCount, 1));
}

FLinearColor FIronveilMapGeography::GroundWeights(const FVector2D& Design) const
{
	if (bFlat && WeightGrid.Num() == 0)
	{
		return FLinearColor::Transparent;
	}
	const FVector2D Metres = Shifted(Design);
	const double GX = (Metres.X + Margin) / GridSpacing;
	const double GY = (Metres.Y + Margin) / GridSpacing;
	const int32 IX = FMath::Clamp(FMath::FloorToInt(GX), 0, GridPoints - 2);
	const int32 IY = FMath::Clamp(FMath::FloorToInt(GY), 0, GridPoints - 2);
	const float FX = FMath::Clamp(static_cast<float>(GX - IX), 0.f, 1.f);
	const float FY = FMath::Clamp(static_cast<float>(GY - IY), 0.f, 1.f);
	auto At = [this](int32 X, int32 Y) { return WeightGrid[Y * GridPoints + X]; };
	return FMath::Lerp(FMath::Lerp(At(IX, IY), At(IX + 1, IY), FX), FMath::Lerp(At(IX, IY + 1), At(IX + 1, IY + 1), FX), FY);
}

TArray<FVector2D> FIronveilMapGeography::GetShoreline() const
{
	// The closed coast round the island, about every 10 m (the last point meets the first).
	TArray<FVector2D> Shore;
	for (int32 Index = 0; Index < CoastLine.Num(); Index += 5)
	{
		Shore.Add(CoastLine[Index]);
	}
	if (Shore.Num() > 0)
	{
		const FVector2D First = Shore[0];
		Shore.Add(First);
	}
	return Shore;
}

// -------------------------------------------------------------------------------------------------------------------
// Terrain tiles.

namespace
{
	/** A vertex of the land at a map point, Height cm up, its normal from the slope toward east and north; CenterWorld is the tile's middle. */
	int32 AddLandVertex(const FIronveilMapGeography& Geography, FIronveilMeshBuilder& Mesh, const FVector2D& Metres, float Height, float DEast, float DNorth, const FVector2D& CenterWorld)
	{
		const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres) - CenterWorld;
		// UVs and tangent along world X and Y (the material samples by world position), so ground normal maps light the right
		// way; the UVs stay small for precision and only steer the tangents.
		FLinearColor Ground = Geography.GroundWeights(Metres);
		if (Geography.HasFlatData())
		{
			// A small map has no mud: past its square, where the wear texture ends, that channel carries the woods' litter.
			Ground.B = static_cast<float>(Geography.FlatLitterAt(Metres));
		}
		const float Gentle = static_cast<float>(Geography.GentleAt(Metres));
		const int32 Vertex = Mesh.AddVertex(FVector3f(World.X, World.Y, Height), FVector3f(-DNorth * Gentle, -DEast * Gentle, 1.f), Ground,
			FVector2f(static_cast<float>(World.X / 10000.0), static_cast<float>(World.Y / 10000.0)));
		Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
		if (Geography.HasFlatData())
		{
			Mesh.SetData(Vertex, FVector2f(Geography.FlatDataAt(Metres)));
		}
		return Vertex;
	}

	/** A skirt hanging 4 m down from a tile's edge A to B, hiding the cracks where neighbouring tiles show different detail. */
	void AddSkirt(FIronveilMeshBuilder& Mesh, int32 Section, int32 A, int32 B)
	{
		const FIronveilMeshBuilder::FVertex VA = Mesh.GetVertices()[A];
		const FIronveilMeshBuilder::FVertex VB = Mesh.GetVertices()[B];
		FVector3f Out = FVector3f::CrossProduct(VB.Position - VA.Position, FVector3f::UpVector);
		const FVector3f Middle = (VA.Position + VB.Position) * 0.5f;
		if (FVector3f::DotProduct(Out, FVector3f(Middle.X, Middle.Y, 0.f)) < 0.f)
		{
			Out = -Out;
		}
		const int32 LowA = Mesh.AddVertex(VA.Position - FVector3f(0.f, 0.f, 400.f), VA.Normal, VA.Color);
		const int32 LowB = Mesh.AddVertex(VB.Position - FVector3f(0.f, 0.f, 400.f), VB.Normal, VB.Color);
		const int32 TopA = Mesh.AddVertex(VA.Position, VA.Normal, VA.Color);
		const int32 TopB = Mesh.AddVertex(VB.Position, VB.Normal, VB.Color);
		Mesh.AddQuad(Section, TopA, TopB, LowB, LowA, Out);
	}

	/**
	 * A small map's playable tile on its fine grid, with no more triangles than its shape needs: right triangles halved
	 * again and again until the land lies within Tolerance cm of them at every point of the grid, and within RoadTolerance
	 * cm beside the roads and the tracks, and closer still under whatever is laid over it. An even lawn takes a few big
	 * ones where a ditch, a bank or a rut keeps every point, so nothing the eye or a foot meets changes (2026-12-23: the
	 * plain grid drew 8,704 a tile, most of them on level ground). Skirts in section 1, which does not collide.
	 */
	void BuildAdaptiveTile(const FIronveilMapGeography& Geography, int32 GridX, int32 GridY, const FVector2D& CenterMetres, float Tolerance, float RoadTolerance, FIronveilMeshBuilder& Mesh)
	{
		using FGeo = FIronveilMapGeography;
		constexpr int32 Cells = 64;
		constexpr int32 Side = Cells + 1;
		constexpr int32 Triangles = Cells * Cells * 2 - 2;
		auto MetresAt = [&](int32 X, int32 Y) { return FVector2D(FGeo::FineMinX + (GridX + X) * FGeo::FineSpacing, FGeo::FineMinY + (GridY + Y) * FGeo::FineSpacing); };
		auto HeightAt = [&](int32 X, int32 Y) { return Geography.FineMeshHeight(GridX + X, GridY + Y); };

		// How far each point lies off the middle of the side it would halve, in tolerances, its children's errors included;
		// worked out from the smallest triangles up.
		TArray<float> Errors;
		Errors.Init(0.f, Side * Side);
		for (int32 Index = Triangles - 1; Index >= 0; --Index)
		{
			// The triangle's corners, followed down from one of the square's two halves by the bits of its number.
			int32 Id = Index + 2;
			FIntPoint A(0, 0);
			FIntPoint B(0, 0);
			FIntPoint C(0, 0);
			if (Id & 1)
			{
				B = FIntPoint(Cells, Cells);
				C = FIntPoint(Cells, 0);
			}
			else
			{
				A = FIntPoint(Cells, Cells);
				C = FIntPoint(0, Cells);
			}
			while ((Id >>= 1) > 1)
			{
				const FIntPoint Middle((A.X + B.X) / 2, (A.Y + B.Y) / 2);
				if (Id & 1)
				{
					B = A;
					A = C;
				}
				else
				{
					A = B;
					B = C;
				}
				C = Middle;
			}
			const FIntPoint Middle((A.X + B.X) / 2, (A.Y + B.Y) / 2);
			FGeo::FVerge Verge;
			FGeo::FOverlay Overlay;
			const FVector2D Place = MetresAt(Middle.X, Middle.Y);
			// Paving lies no more than 6 cm over the land at its rim, so there no level strays as far as that.
			constexpr float OverlayTolerance = 4.f;
			const float Allowed = Geography.OverlayAt(Place, Overlay) ? FMath::Min(RoadTolerance, OverlayTolerance) : (Geography.VergeAt(Place, Verge) ? RoadTolerance : Tolerance);
			float& Error = Errors[Middle.Y * Side + Middle.X];
			Error = FMath::Max(Error, FMath::Abs((HeightAt(A.X, A.Y) + HeightAt(B.X, B.Y)) * 0.5f - HeightAt(Middle.X, Middle.Y)) / Allowed);
			if (Index < Triangles - Cells * Cells)
			{
				Error = FMath::Max3(Error, Errors[(A.Y + C.Y) / 2 * Side + (A.X + C.X) / 2], Errors[(B.Y + C.Y) / 2 * Side + (B.X + C.X) / 2]);
			}
		}

		const FVector2D CenterWorld = FGeo::ToWorld2D(CenterMetres);
		TArray<int32> Vertices;
		Vertices.Init(INDEX_NONE, Side * Side);
		auto VertexAt = [&](const FIntPoint& P)
		{
			int32& Vertex = Vertices[P.Y * Side + P.X];
			if (Vertex == INDEX_NONE)
			{
				const int32 IX = GridX + P.X;
				const int32 IY = GridY + P.Y;
				constexpr float Run = static_cast<float>(2.0 * FGeo::FineSpacing * 100.0);
				Vertex = AddLandVertex(Geography, Mesh, MetresAt(P.X, P.Y), HeightAt(P.X, P.Y), (Geography.FineLandHeight(IX + 1, IY) - Geography.FineLandHeight(IX - 1, IY)) / Run,
					(Geography.FineLandHeight(IX, IY + 1) - Geography.FineLandHeight(IX, IY - 1)) / Run, CenterWorld);
			}
			return Vertex;
		};
		TArray<TPair<FIntPoint, FIntPoint>> Edges;
		TFunction<void(const FIntPoint&, const FIntPoint&, const FIntPoint&)> Fill = [&](const FIntPoint& A, const FIntPoint& B, const FIntPoint& C)
		{
			const FIntPoint Middle((A.X + B.X) / 2, (A.Y + B.Y) / 2);
			if (FMath::Abs(A.X - C.X) + FMath::Abs(A.Y - C.Y) > 1 && Errors[Middle.Y * Side + Middle.X] > 1.f)
			{
				Fill(C, A, Middle);
				Fill(B, C, Middle);
				return;
			}
			Mesh.AddTriangle(0, VertexAt(A), VertexAt(B), VertexAt(C), FVector3f::UpVector);
			for (const TPair<FIntPoint, FIntPoint>& Edge : { MakeTuple(A, B), MakeTuple(B, C), MakeTuple(C, A) })
			{
				if ((Edge.Key.X == Edge.Value.X && Edge.Key.X % Cells == 0) || (Edge.Key.Y == Edge.Value.Y && Edge.Key.Y % Cells == 0))
				{
					Edges.Add(Edge);
				}
			}
		};
		Fill(FIntPoint(0, 0), FIntPoint(Cells, Cells), FIntPoint(Cells, 0));
		Fill(FIntPoint(Cells, Cells), FIntPoint(0, 0), FIntPoint(0, Cells));
		for (const TPair<FIntPoint, FIntPoint>& Edge : Edges)
		{
			AddSkirt(Mesh, 1, VertexAt(Edge.Key), VertexAt(Edge.Value));
		}
	}

	/** One terrain tile: GridX, GridY its first heightfield point, Quads cells of Stride points each per side; its skirts in SkirtSection. */
	void BuildTileMesh(const FIronveilMapGeography& Geography, int32 GridX, int32 GridY, int32 Quads, int32 Stride, const FVector2D& CenterMetres, int32 SkirtSection, FIronveilMeshBuilder& Mesh)
	{
		const double Spacing = FIronveilMapGeography::GridSpacing;
		const double Origin = Geography.GetGridOrigin();
		auto Land = [&](int32 IX, int32 IY) { return Geography.GridHeight(IX, IY); };
		const FVector2D CenterWorld = FIronveilMapGeography::ToWorld2D(CenterMetres);
		const int32 Side = Quads + 1;
		TArray<int32> Indices;
		Indices.SetNum(Side * Side);
		for (int32 Y = 0; Y < Side; ++Y)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				const int32 IX = GridX + X * Stride;
				const int32 IY = GridY + Y * Stride;
				const FVector2D Metres(Origin + IX * Spacing, Origin + IY * Spacing);
				// The slope from neighbouring points: east along +world Y, north along +world X.
				const float DEast = (Land(IX + Stride, IY) - Land(IX - Stride, IY)) / static_cast<float>(2.0 * Stride * Spacing * 100.0);
				const float DNorth = (Land(IX, IY + Stride) - Land(IX, IY - Stride)) / static_cast<float>(2.0 * Stride * Spacing * 100.0);
				Indices[Y * Side + X] = AddLandVertex(Geography, Mesh, Metres, Land(IX, IY), DEast, DNorth, CenterWorld);
			}
		}
		for (int32 Y = 0; Y < Quads; ++Y)
		{
			for (int32 X = 0; X < Quads; ++X)
			{
				const int32 A = Indices[Y * Side + X];
				const int32 B = Indices[Y * Side + X + 1];
				const int32 C = Indices[(Y + 1) * Side + X + 1];
				const int32 D = Indices[(Y + 1) * Side + X];
				// Split along the same diagonal as FIronveilMapGeography::HeightAt (B to D).
				Mesh.AddTriangle(0, A, B, D, FVector3f::UpVector);
				Mesh.AddTriangle(0, B, C, D, FVector3f::UpVector);
			}
		}
		for (int32 Step = 0; Step < Quads; ++Step)
		{
			AddSkirt(Mesh, SkirtSection, Indices[Step], Indices[Step + 1]);
			AddSkirt(Mesh, SkirtSection, Indices[Quads * Side + Step], Indices[Quads * Side + Step + 1]);
			AddSkirt(Mesh, SkirtSection, Indices[Step * Side], Indices[(Step + 1) * Side]);
			AddSkirt(Mesh, SkirtSection, Indices[Step * Side + Quads], Indices[(Step + 1) * Side + Quads]);
		}
	}
}

bool IronveilMapTerrain::BuildTiles(const FIronveilMapGeography& Geography, UMaterialInterface* Material, TArray<FTile>& OutTiles, const FString& Root,
	const FBox2D* Playable)
{
	constexpr double TileMetres = 100.0;
	constexpr int32 TileQuads = 32;
	const int32 TilesPerSide = FMath::RoundToInt(FIronveilMapGeography::MapSize / TileMetres);
	const int32 MarginPoints = FMath::RoundToInt(FIronveilMapGeography::Margin / FIronveilMapGeography::GridSpacing);
	bool bOk = true;
	int32 WatersideTiles = 0;
	// Scenery round a small map: 12.5 m detail with nothing to stand on, so its skirts need no section, and no draw call, of
	// their own, and nine tiles go into one mesh wherever the playable square is not among them.
	constexpr int32 BlockTiles = 3;
	auto IsScenery = [&](int32 TX, int32 TY) { return Playable && !Playable->IsInside(FVector2D((TX + 0.5) * TileMetres, (TY + 0.5) * TileMetres)); };
	auto IsSceneryBlock = [&](int32 TX, int32 TY)
	{
		bool bAll = true;
		for (int32 Index = 0; Index < BlockTiles * BlockTiles; ++Index)
		{
			bAll &= IsScenery(TX / BlockTiles * BlockTiles + Index % BlockTiles, TY / BlockTiles * BlockTiles + Index / BlockTiles);
		}
		return bAll;
	};
	auto AddScenery = [&](int32 TX, int32 TY, int32 Tiles, const TCHAR* Name)
	{
		const FVector2D Center((TX + Tiles * 0.5) * TileMetres, (TY + Tiles * 0.5) * TileMetres);
		FIronveilMeshBuilder Mesh(1);
		BuildTileMesh(Geography, MarginPoints + TX * TileQuads, MarginPoints + TY * TileQuads, Tiles * TileQuads / 4, 4, Center, 0, Mesh);
		UStaticMesh* const Saved = IronveilMeshAssets::SaveStaticMesh(Root / FString::Printf(TEXT("%s_%02d_%02d"), Name, TX, TY), { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
		bOk &= Saved != nullptr;
		const FVector2D World = FIronveilMapGeography::ToWorld2D(Center);
		OutTiles.Add({ Saved, FVector(World.X, World.Y, 0.0), false });
	};
	for (int32 TY = 0; TY < TilesPerSide; ++TY)
	{
		for (int32 TX = 0; TX < TilesPerSide; ++TX)
		{
			if (IsSceneryBlock(TX, TY))
			{
				if (TX % BlockTiles == 0 && TY % BlockTiles == 0)
				{
					AddScenery(TX, TY, BlockTiles, TEXT("SM_TerrainBlock"));
				}
				continue;
			}
			if (IsScenery(TX, TY))
			{
				AddScenery(TX, TY, 1, TEXT("SM_Terrain"));
				continue;
			}
			const FVector2D Center((TX + 0.5) * TileMetres, (TY + 0.5) * TileMetres);
			TArray<FIronveilMeshBuilder> LODs;
			// How far a small map's tiles stray from the land, level by level (cm): each about a pixel and a half at the least
			// distance it is seen from.
			constexpr float Strays[] = { 1.f, 5.f, 18.f, 50.f };
			constexpr float RoadStrays[] = { 1.f, 3.f, 6.f, 10.f };
			for (int32 Level = 0; Level < 4; ++Level)
			{
				FIronveilMeshBuilder& Mesh = LODs.Emplace_GetRef(2);
				if (Geography.HasFineLand())
				{
					// A small map's playable tiles on its fine grid, twice the island's detail.
					const int32 FineX = FMath::RoundToInt((TX * TileMetres - FIronveilMapGeography::FineMinX) / FIronveilMapGeography::FineSpacing);
					const int32 FineY = FMath::RoundToInt((TY * TileMetres - FIronveilMapGeography::FineMinY) / FIronveilMapGeography::FineSpacing);
					BuildAdaptiveTile(Geography, FineX, FineY, Center, Strays[Level], RoadStrays[Level], Mesh);
					continue;
				}
				BuildTileMesh(Geography, MarginPoints + TX * TileQuads, MarginPoints + TY * TileQuads, TileQuads >> Level, 1 << Level, Center, 1, Mesh);
			}
			if (Geography.HasFineLand())
			{
				UE_LOG(LogIronveilContent, Display, TEXT("Terrain tile %d, %d: %d, %d, %d and %d triangles."), TX, TY, LODs[0].NumTriangles(), LODs[1].NumTriangles(), LODs[2].NumTriangles(), LODs[3].NumTriangles());
			}
			// Along the river and the creek the beaches are narrower than a coarser level's cells, which would draw their
			// edges as teeth, so those tiles keep their detail about two and a half times as far.
			bool bWaterside = false;
			for (double Y = -TileMetres * 0.5; Y <= TileMetres * 0.5 && !bWaterside; Y += 12.5)
			{
				for (double X = -TileMetres * 0.5; X <= TileMetres * 0.5 && !bWaterside; X += 12.5)
				{
					bWaterside = Geography.RiverDistance(Center + FVector2D(X, Y)) < 40.0;
				}
			}
			WatersideTiles += bWaterside ? 1 : 0;
			TArray<float> ScreenSizes = bWaterside ? TArray<float>{ 1.f, 0.2f, 0.1f, 0.05f } : TArray<float>{ 1.f, 0.5f, 0.25f, 0.12f };
			if (Geography.HasFineLand())
			{
				// The levels from about 95, 170 and 320 m off a tile's middle.
				ScreenSizes = { 1.f, 1.33f, 0.74f, 0.39f };
			}
			const FString Name = FString::Printf(TEXT("SM_BD_Terrain_%02d_%02d"), TX, TY);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(Root / Name, { &LODs[0], &LODs[1], &LODs[2], &LODs[3] }, ScreenSizes,
				{ Material, Material }, EIronveilMeshCollision::Exact, FIronveilMeshCollisionShapes(), /*CollisionSections*/ 1);
			bOk &= Mesh != nullptr;
			const FVector2D World = FIronveilMapGeography::ToWorld2D(Center);
			OutTiles.Add({ Mesh, FVector(World.X, World.Y, 0.0), true });
		}
	}

	UE_LOG(LogIronveilContent, Display, TEXT("Terrain: %d of %d tiles by the river or the creek keep their detail further."), WatersideTiles, TilesPerSide * TilesPerSide);

	// The surroundings: 500 m tiles at 15.6 m detail, for the hills and sea beyond the edges.
	constexpr double OuterMetres = 500.0;
	constexpr int32 OuterStride = 5;
	const int32 OuterQuads = FMath::RoundToInt(OuterMetres / (FIronveilMapGeography::GridSpacing * OuterStride));
	const int32 OuterCells = FMath::RoundToInt((FIronveilMapGeography::MapSize + FIronveilMapGeography::Margin * 2.0) / OuterMetres);
	for (int32 CY = 0; CY < OuterCells; ++CY)
	{
		for (int32 CX = 0; CX < OuterCells; ++CX)
		{
			const FVector2D Min(-FIronveilMapGeography::Margin + CX * OuterMetres, -FIronveilMapGeography::Margin + CY * OuterMetres);
			if (Min.X >= 0.0 && Min.X < FIronveilMapGeography::MapSize && Min.Y >= 0.0 && Min.Y < FIronveilMapGeography::MapSize)
			{
				continue;
			}
			const FVector2D Center = Min + FVector2D(OuterMetres * 0.5);
			FIronveilMeshBuilder Mesh(1);
			const int32 GridX = FMath::RoundToInt((Min.X + FIronveilMapGeography::Margin) / FIronveilMapGeography::GridSpacing);
			const int32 GridY = FMath::RoundToInt((Min.Y + FIronveilMapGeography::Margin) / FIronveilMapGeography::GridSpacing);
			BuildTileMesh(Geography, GridX, GridY, OuterQuads, OuterStride, Center, 0, Mesh);
			const FString Name = FString::Printf(TEXT("SM_BD_TerrainOuter_%d_%d"), CX, CY);
			UStaticMesh* Saved = IronveilMeshAssets::SaveStaticMesh(Root / Name, { &Mesh }, { 1.f }, { Material }, EIronveilMeshCollision::None);
			bOk &= Saved != nullptr;
			const FVector2D World = FIronveilMapGeography::ToWorld2D(Center);
			OutTiles.Add({ Saved, FVector(World.X, World.Y, 0.0), false });
		}
	}
	return bOk;
}

UTexture2D* IronveilMapTerrain::BuildWaterMask(const FIronveilMapGeography& Geography)
{
	constexpr int32 Size = 256;
	TArray<float> Sea;
	Sea.SetNumUninitialized(Size * Size);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const FVector2D Metres((X + 0.5) / Size * FIronveilMapGeography::MapSize, FIronveilMapGeography::MapSize - (Y + 0.5) / Size * FIronveilMapGeography::MapSize);
			Sea[Y * Size + X] = Geography.SeaDistance(Metres) > -4.0 ? 1.f : 0.f;
		}
	}
	TArray<FLinearColor> Pixels;
	Pixels.SetNumUninitialized(Size * Size);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			float Sum = 0.f;
			for (int32 DY = -2; DY <= 2; ++DY)
			{
				for (int32 DX = -2; DX <= 2; ++DX)
				{
					Sum += Sea[FMath::Clamp(Y + DY, 0, Size - 1) * Size + FMath::Clamp(X + DX, 0, Size - 1)];
				}
			}
			const float Value = Sum / 25.f;
			Pixels[Y * Size + X] = FLinearColor(Value, Value, Value);
		}
	}
	return IronveilMapArt::SaveTexture(TEXT("T_BD_WaterMask"), Size, Pixels, false, false, false);
}

UTexture2D* IronveilMapTerrain::BuildGroundDetail(const FIronveilMapGeography& Geography, const FBox2D& Area, int32 Size, const FString& PackageName,
	TFunction<FVector2D(const FVector2D&)> UnderTrees)
{
	if (Size <= 0)
	{
		return nullptr;
	}
	// A small map with ground of its own needs its wheel ruts and gravel edges drawn: about 15 cm a texel over its playable square.
	Size = Geography.HasFineLand() ? 2048 : Size;
	const double Side = Area.GetSize().GetMax();
	auto Save = [Size](const TArray<FColor>& Texels, const FString& SavedPackage) -> UTexture2D*
	{
		UPackage* const Package = IronveilEditorAssets::MakeFreshPackage(SavedPackage, FPackageName::GetAssetPackageExtension());
		if (!Package)
		{
			return nullptr;
		}
		// A PNG copy under Saved (not in source control), to look at the wear outside the editor.
		const FString AssetName = FPackageName::GetShortName(SavedPackage);
		FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / (AssetName.RightChop(2) + TEXT(".png"))), FImageView(Texels.GetData(), Size, Size));
		UTexture2D* const Texture = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone);
		Texture->PreEditChange(nullptr);
		Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Texels.GetData()));
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_World;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		// Kept whole in memory: the streamer goes by the terrain's own UVs, one to 100 m, and takes a texture laid over 300 m or more for
		// a third of its size or less, so from the air it held back the very texels that draw ruts and ditches.
		Texture->NeverStream = true;
		Texture->PostEditChange();
		return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
	};
	TArray<FColor> Bytes;
	Bytes.SetNumUninitialized(Size * Size);
	if (Geography.HasFineLand())
	{
		ParallelFor(Size, [&](int32 V)
		{
			for (int32 U = 0; U < Size; ++U)
			{
				Bytes[V * Size + U] = Geography.FineMix(Area.Min + FVector2D((V + 0.5) / Size, (U + 0.5) / Size) * Side).ToFColor(false);
			}
		});
		if (!Save(Bytes, PackageName + TEXT("_Mix")))
		{
			return nullptr;
		}
	}
	// Column U runs along world X (the map's north) and row V along world Y (its east), as the terrain material reads it.
	ParallelFor(Size, [&](int32 V)
	{
		for (int32 U = 0; U < Size; ++U)
		{
			const FVector2D Metres = Area.Min + FVector2D((V + 0.5) / Size, (U + 0.5) / Size) * Side;
			const FLinearColor Weights = Geography.FineGroundWeights(Metres);
			const FVector2D Trees = UnderTrees ? UnderTrees(Metres) : FVector2D(1.0, 0.0);
			// Leaves gather in drifts and the wind bares the ground between them: spread evenly under a tree standing alone they
			// drew a dark disc round it.
			const double Blown = 0.6 * ValueNoise(Metres.X / 1.3, Metres.Y / 1.3, 501) + 0.4 * ValueNoise(Metres.X / 0.45, Metres.Y / 0.45, 502);
			const double Fallen = Trees.Y > 0.02 ? FMath::SmoothStep(0.35, 0.8, Trees.Y + 1.1 * (Blown - 0.5)) : 0.0;
			const float Litter = static_cast<float>(FMath::Clamp(FMath::Max(Geography.FlatLitterAt(Metres), Fallen), 0.0, 1.0));
			// Rank grass shades its own foot: kept in the ground, so a stand reads as one past where its blades are drawn.
			const float Light = static_cast<float>(FMath::Clamp(Trees.X, 0.0, 1.0) * (1.0 - 0.24 * Geography.FlatTallAt(Metres)) * (1.0 - 0.95 * Geography.FlatBurntAt(Metres)));
			Bytes[V * Size + U] = FLinearColor(Weights.R, Weights.A, Litter, Light).ToFColor(false);
		}
	});
	return Save(Bytes, PackageName);
}

// -------------------------------------------------------------------------------------------------------------------
// Path ribbons.

namespace
{
	/** A path's ribbon: rows this far apart (metres), its mask repeating every PathMaskRepeat metres along it. */
	constexpr double PathRowStep = 1.25;
	constexpr double PathMaskRepeat = 6.0;
	/** The grass fringe either side of the tread (metres), its outer edge tucked this far (cm) under the ground. */
	constexpr double PathFringe = 0.3;
	constexpr float PathFringeDip = 4.f;
	/** How far the tread lies over the ground (cm): enough to stay over the levelled strip, too little to see underfoot. */
	constexpr float PathLift = 2.5f;

	/** The ground's normal at a point, as the terrain's own vertices have it (world X north, world Y east). */
	FVector3f GroundNormal(const FIronveilMapGeography& Geography, const FVector2D& Metres)
	{
		const double Step = FIronveilMapGeography::GridSpacing;
		const float DEast = (Geography.HeightAt(Metres + FVector2D(Step, 0.0)) - Geography.HeightAt(Metres - FVector2D(Step, 0.0))) / static_cast<float>(Step * 200.0);
		const float DNorth = (Geography.HeightAt(Metres + FVector2D(0.0, Step)) - Geography.HeightAt(Metres - FVector2D(0.0, Step))) / static_cast<float>(Step * 200.0);
		return FVector3f(-DNorth, -DEast, 1.f).GetSafeNormal();
	}
}

bool IronveilMapTerrain::BuildPathMeshes(const FIronveilMapGeography& Geography, UMaterialInterface* Material, TArray<FTile>& OutMeshes, const FString& PackagePrefix)
{
	bool bOk = true;
	const TArray<FIronveilMapGeography::FPath>& Paths = Geography.GetPaths();
	for (int32 Number = 0; Number < Paths.Num(); ++Number)
	{
		const FIronveilMapGeography::FPath& Path = Paths[Number];
		if (Path.Points.Num() < 2)
		{
			continue;
		}
		const TArray<double> Along = AlongOf(Path.Points);
		const double Length = Along.Last();
		const FVector2D Origin = FIronveilMapGeography::ToWorld2D(Path.Points[0]);
		FIronveilMeshBuilder Mesh;
		TArray<int32> Previous;
		const int32 Rows = FMath::Max(2, FMath::CeilToInt(Length / PathRowStep) + 1);
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const double S = Length * Row / (Rows - 1);
			const FVector2D Point = PointAlong(Path.Points, Along, S);
			const FVector2D Direction = (PointAlong(Path.Points, Along, S + 1.0) - PointAlong(Path.Points, Along, S - 1.0)).GetSafeNormal();
			const FVector2D Across(-Direction.Y, Direction.X);
			const double Half = Path.HalfWidthAt(S, Length);
			const double Offsets[] = { -(Half + PathFringe), -Half, 0.0, Half, Half + PathFringe };
			const float Us[] = { 0.f, 0.2f, 0.5f, 0.8f, 1.f };
			TArray<int32> Vertices;
			for (int32 Column = 0; Column < UE_ARRAY_COUNT(Offsets); ++Column)
			{
				// Laid on the ground itself (HeightAt matches the terrain mesh exactly), the fringe's outer edge just under it.
				const FVector2D Metres = Point + Across * Offsets[Column];
				const bool bFringe = Column == 0 || Column == UE_ARRAY_COUNT(Offsets) - 1;
				const float Height = Geography.HeightAt(Metres) + (bFringe ? -PathFringeDip : PathLift);
				const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres) - Origin;
				Vertices.Add(Mesh.AddVertex(FVector3f(World.X, World.Y, Height), GroundNormal(Geography, Metres), FLinearColor::White,
					FVector2f(Us[Column], static_cast<float>(S / PathMaskRepeat))));
			}
			if (Previous.Num() == Vertices.Num())
			{
				for (int32 Strip = 0; Strip + 1 < Vertices.Num(); ++Strip)
				{
					Mesh.AddQuad(0, Previous[Strip], Previous[Strip + 1], Vertices[Strip + 1], Vertices[Strip], FVector3f::UpVector);
				}
			}
			Previous = Vertices;
		}
		UStaticMesh* Saved = IronveilMeshAssets::SaveStaticMesh(PackagePrefix + FString::Printf(TEXT("%02d"), Number), { &Mesh }, { 1.f }, { Material },
			EIronveilMeshCollision::None, FIronveilMeshCollisionShapes(), -1, /*bFullPrecisionUVs*/ true);
		bOk &= Saved != nullptr;
		OutMeshes.Add({ Saved, FVector(Origin.X, Origin.Y, 0.0), false });
	}
	return bOk;
}

// -------------------------------------------------------------------------------------------------------------------
// The map picture.

UTexture2D* IronveilMapPicture::Build(const FIronveilMapGeography& Geography, const FIronveilMapMarks& Marks, int32 Size, const FBox2D* View, const FString& PackageName,
	const FString& Photo)
{
	FImage Aerial;
	if (!Photo.IsEmpty())
	{
		FImage File;
		if (FPaths::FileExists(Photo) && FImageUtils::LoadImage(*Photo, File) && File.SizeX > 0)
		{
			File.ResizeTo(Aerial, Size, Size, ERawImageFormat::RGBA32F, EGammaSpace::Linear);
		}
		else if (UTexture2D* Saved = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.%s"), *PackageName, *FPackageName::GetShortName(PackageName))))
		{
			return Saved;
		}
	}
	const bool bAerial = Aerial.SizeX == Size;
	const FVector2D ViewMin = View ? View->Min : IronveilMapLayout::ViewMin;
	const double ViewSize = View ? View->GetSize().GetMax() : IronveilMapLayout::ViewSize;
	const double MetresPerPixel = ViewSize / Size;
	auto PixelToMetres = [&](double PX, double PY) { return FVector2D(ViewMin.X + PX * MetresPerPixel, ViewMin.Y + ViewSize - PY * MetresPerPixel); };
	auto PixelX = [&](double MetresX) { return (MetresX - ViewMin.X) / MetresPerPixel; };
	auto PixelY = [&](double MetresY) { return (ViewMin.Y + ViewSize - MetresY) / MetresPerPixel; };
	TArray<FLinearColor> Pixels;
	Pixels.SetNumUninitialized(Size * Size);

	const FVector3f Light = FVector3f(-0.6f, 0.6f, 0.9f).GetSafeNormal();
	ParallelFor(Size, [&](int32 Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const FVector2D P = PixelToMetres(X + 0.5, Y + 0.5);
			if (bAerial)
			{
				// The photograph, lifted and a little less coloured, so that marks and labels stand out on it; the paved
				// roads paler than their tarmac, which reads as a dark gap on a map.
				FLinearColor Seen = Aerial.AsRGBA32F()[static_cast<int64>(Y) * Size + X];
				Seen = FMath::Lerp(FLinearColor(Seen.GetLuminance(), Seen.GetLuminance(), Seen.GetLuminance()), Seen, 0.85f) * 1.25f;
				const float Road = 1.f - FMath::SmoothStep(-0.5f, 0.1f, static_cast<float>(Geography.RoadDistance(P)));
				Seen = FMath::Lerp(Seen, FLinearColor(0.62f, 0.6f, 0.55f), Road * 0.6f);
				Seen.A = 1.f;
				Pixels[Y * Size + X] = Seen;
				continue;
			}
			const float Height = Geography.HeightAt(P);
			FLinearColor Color;
			if (Height < FIronveilMapGeography::WaterLevel - 6.f)
			{
				const float Depth = FMath::Clamp(-Height / 420.f, 0.f, 1.f);
				Color = FMath::Lerp(FLinearColor(0.42f, 0.6f, 0.68f), FLinearColor(0.24f, 0.42f, 0.56f), Depth);
			}
			else
			{
				const FLinearColor W = Geography.GroundWeights(P);
				Color = FLinearColor(0.44f, 0.55f, 0.31f);
				Color = FMath::Lerp(Color, FLinearColor(0.6f, 0.66f, 0.38f), W.A);
				Color = FMath::Lerp(Color, FLinearColor(0.64f, 0.56f, 0.42f), W.R);
				Color = FMath::Lerp(Color, FLinearColor(0.5f, 0.47f, 0.37f), W.B);
				Color = FMath::Lerp(Color, FLinearColor(0.86f, 0.8f, 0.62f), W.G);
				// Relief, lit from the north-west and exaggerated so hills read at a glance.
				const double Step = MetresPerPixel * 1.5;
				const float DX = (Geography.HeightAt(P + FVector2D(Step, 0.0)) - Geography.HeightAt(P - FVector2D(Step, 0.0))) / static_cast<float>(Step * 200.0) * 3.f;
				const float DY = (Geography.HeightAt(P + FVector2D(0.0, Step)) - Geography.HeightAt(P - FVector2D(0.0, Step))) / static_cast<float>(Step * 200.0) * 3.f;
				const FVector3f Normal = FVector3f(-DX, -DY, 1.f).GetSafeNormal();
				const float Shade = FMath::Clamp(0.5f + 0.56f * FVector3f::DotProduct(Normal, Light), 0.5f, 1.18f);
				Color = Color * Shade;
				// Contour lines every 5 m, every fifth one stronger, where the height steps across one between pixels.
				const float East = Geography.HeightAt(P + FVector2D(MetresPerPixel, 0.0));
				const float South = Geography.HeightAt(P - FVector2D(0.0, MetresPerPixel));
				const int32 Band = FMath::FloorToInt(Height / MapContourStep);
				const int32 BandEast = FMath::FloorToInt(East / MapContourStep);
				const int32 BandSouth = FMath::FloorToInt(South / MapContourStep);
				if (BandEast != Band || BandSouth != Band)
				{
					Color = Color * ((FMath::Max3(Band, BandEast, BandSouth) % 5) == 0 ? 0.72f : 0.86f);
				}
				// A dark line along the water's edge.
				if (Height < 25.f)
				{
					Color = Color * 0.8f;
				}
			}
			// Roads, white with a dark edge (paved) or tan (tracks).
			const double RoadEdge = Geography.RoadDistance(P);
			if (RoadEdge < 1.6)
			{
				Color = RoadEdge < -0.4 ? FLinearColor(0.92f, 0.9f, 0.85f) : FLinearColor(0.38f, 0.35f, 0.31f);
			}
			Color.A = 1.f;
			Pixels[Y * Size + X] = Color;
		}
	});
	// Tracks are drawn tan over the white: the road index does not know which is which, so redo them by road.
	for (const FIronveilMapGeography::FRoad& Road : Geography.GetRoads())
	{
		if (Road.bPaved || bAerial)
		{
			continue;
		}
		for (int32 Index = 0; Index + 1 < Road.Points.Num(); ++Index)
		{
			const FVector2D A = Road.Points[Index];
			const FVector2D B = Road.Points[Index + 1];
			const int32 MinX = FMath::FloorToInt(PixelX(FMath::Min(A.X, B.X))) - 6;
			const int32 MaxX = FMath::CeilToInt(PixelX(FMath::Max(A.X, B.X))) + 6;
			const int32 MinY = FMath::FloorToInt(PixelY(FMath::Max(A.Y, B.Y))) - 6;
			const int32 MaxY = FMath::CeilToInt(PixelY(FMath::Min(A.Y, B.Y))) + 6;
			for (int32 Y = FMath::Max(MinY, 0); Y <= FMath::Min(MaxY, Size - 1); ++Y)
			{
				for (int32 X = FMath::Max(MinX, 0); X <= FMath::Min(MaxX, Size - 1); ++X)
				{
					double T = 0.0;
					const double Distance = SegmentDistance(PixelToMetres(X + 0.5, Y + 0.5), A, B, T) - Road.Width * 0.5;
					if (Distance < -0.4)
					{
						Pixels[Y * Size + X] = FLinearColor(0.8f, 0.7f, 0.52f);
					}
				}
			}
		}
	}
	// Paths: a faint dashed line in the tracks' colour (the legend's "Track and path"), 1 to 2 px, 6 m dashes and 4 m gaps
	// from each one's start, so none reads as a road or a track. Each pixel takes its strongest cover once, so the joins
	// between stretches leave no beads; none is drawn over a road's tarmac, where a path's end lies under its edge.
	const FLinearColor PathColor(0.8f, 0.7f, 0.52f);
	constexpr double PathDash = 6.0;
	constexpr double PathDashRepeat = 10.0;
	const double PathLine = MetresPerPixel * 0.8;
	for (const FIronveilMapGeography::FPath& Path : Geography.GetPaths())
	{
		if (bAerial)
		{
			// The photograph shows them as they are, and the buildings and trees.
			break;
		}
		TMap<int32, float> Cover;
		double Start = 0.0;
		for (int32 Index = 0; Index + 1 < Path.Points.Num(); ++Index)
		{
			const FVector2D A = Path.Points[Index];
			const FVector2D B = Path.Points[Index + 1];
			const double Length = FVector2D::Distance(A, B);
			const int32 MinX = FMath::FloorToInt(PixelX(FMath::Min(A.X, B.X))) - 3;
			const int32 MaxX = FMath::CeilToInt(PixelX(FMath::Max(A.X, B.X))) + 3;
			const int32 MinY = FMath::FloorToInt(PixelY(FMath::Max(A.Y, B.Y))) - 3;
			const int32 MaxY = FMath::CeilToInt(PixelY(FMath::Min(A.Y, B.Y))) + 3;
			for (int32 Y = FMath::Max(MinY, 0); Y <= FMath::Min(MaxY, Size - 1); ++Y)
			{
				for (int32 X = FMath::Max(MinX, 0); X <= FMath::Min(MaxX, Size - 1); ++X)
				{
					const FVector2D P = PixelToMetres(X + 0.5, Y + 0.5);
					double T = 0.0;
					const double Distance = SegmentDistance(P, A, B, T);
					if (FMath::Fmod(Start + T * Length, PathDashRepeat) >= PathDash || Geography.RoadDistance(P) < 0.0)
					{
						continue;
					}
					float& Amount = Cover.FindOrAdd(Y * Size + X);
					Amount = FMath::Max(Amount, FMath::Clamp(static_cast<float>((PathLine - Distance) / MetresPerPixel + 0.5), 0.f, 1.f));
				}
			}
			Start += Length;
		}
		for (const TPair<int32, float>& Pixel : Cover)
		{
			Pixels[Pixel.Key] = FMath::Lerp(Pixels[Pixel.Key], PathColor, Pixel.Value * 0.8f);
		}
	}

	// Marks: buildings and other footprints with a dark outline, then tree crowns.
	for (const FIronveilMapMarks::FRect& Rect : Marks.Rects)
	{
		if (bAerial)
		{
			break;
		}
		const double Radius = Rect.HalfSize.Size() + MetresPerPixel * 2.0;
		const int32 MinX = FMath::FloorToInt(PixelX(Rect.Center.X - Radius));
		const int32 MaxX = FMath::CeilToInt(PixelX(Rect.Center.X + Radius));
		const int32 MinY = FMath::FloorToInt(PixelY(Rect.Center.Y + Radius));
		const int32 MaxY = FMath::CeilToInt(PixelY(Rect.Center.Y - Radius));
		const double Cos = FMath::Cos(FMath::DegreesToRadians(Rect.Yaw));
		const double Sin = FMath::Sin(FMath::DegreesToRadians(Rect.Yaw));
		for (int32 Y = FMath::Max(MinY, 0); Y <= FMath::Min(MaxY, Size - 1); ++Y)
		{
			for (int32 X = FMath::Max(MinX, 0); X <= FMath::Min(MaxX, Size - 1); ++X)
			{
				const FVector2D Offset = PixelToMetres(X + 0.5, Y + 0.5) - Rect.Center;
				// Into the rectangle's frame: Yaw turns its x axis from east toward north.
				const double LocalX = Offset.X * Cos + Offset.Y * Sin;
				const double LocalY = -Offset.X * Sin + Offset.Y * Cos;
				const double Outside = FMath::Max(FMath::Abs(LocalX) - Rect.HalfSize.X, FMath::Abs(LocalY) - Rect.HalfSize.Y);
				if (Outside < -MetresPerPixel * 0.9)
				{
					Pixels[Y * Size + X] = Rect.Color;
				}
				else if (Outside < MetresPerPixel * 0.4)
				{
					Pixels[Y * Size + X] = FMath::Lerp(Pixels[Y * Size + X], Rect.Color * 0.45f, 0.85f);
				}
			}
		}
	}
	for (const FIronveilMapMarks::FDot& Dot : Marks.Dots)
	{
		if (bAerial)
		{
			break;
		}
		const int32 CX = FMath::RoundToInt(PixelX(Dot.Center.X));
		const int32 CY = FMath::RoundToInt(PixelY(Dot.Center.Y));
		const int32 Reach = FMath::CeilToInt(Dot.Radius / MetresPerPixel) + 1;
		for (int32 Y = FMath::Max(CY - Reach, 0); Y <= FMath::Min(CY + Reach, Size - 1); ++Y)
		{
			for (int32 X = FMath::Max(CX - Reach, 0); X <= FMath::Min(CX + Reach, Size - 1); ++X)
			{
				const double Distance = FVector2D::Distance(PixelToMetres(X + 0.5, Y + 0.5), Dot.Center);
				const float Cover = FMath::Clamp(static_cast<float>((Dot.Radius - Distance) / MetresPerPixel + 0.5), 0.f, 1.f);
				Pixels[Y * Size + X] = FMath::Lerp(Pixels[Y * Size + X], Dot.Color, Cover * 0.85f);
			}
		}
	}

	UPackage* Package = IronveilEditorAssets::MakeFreshPackage(PackageName, FPackageName::GetAssetPackageExtension());
	if (!Package)
	{
		return nullptr;
	}
	TArray<FColor> Bytes;
	Bytes.SetNumUninitialized(Pixels.Num());
	for (int32 Index = 0; Index < Pixels.Num(); ++Index)
	{
		Bytes[Index] = Pixels[Index].ToFColor(true);
	}
	// A PNG copy under Saved (not in source control) for looking at the picture outside the editor.
	const FString AssetName = FPackageName::GetShortName(PackageName);
	FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / (AssetName.RightChop(2) + TEXT(".png"))), FImageView(Bytes.GetData(), Size, Size));
	UTexture2D* Texture = NewObject<UTexture2D>(Package, *AssetName, RF_Public | RF_Standalone);
	Texture->PreEditChange(nullptr);
	Texture->Source.Init(Size, Size, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Bytes.GetData()));
	Texture->SRGB = true;
	Texture->CompressionSettings = TC_Default;
	Texture->LODGroup = TEXTUREGROUP_UI;
	Texture->MipGenSettings = TMGS_FromTextureGroup;
	Texture->NeverStream = true;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->PostEditChange();
	return IronveilEditorAssets::SaveAsset(Texture) ? Texture : nullptr;
}
