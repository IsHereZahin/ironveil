#include "IronveilMapGeography.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IronveilEditorAssets.h"
#include "IronveilMapArt.h"
#include "IronveilMapLayout.h"
#include "IronveilMeshBuilder.h"
#include "ImageUtils.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	const FString TerrainRoot = TEXT("/Game/Maps/BengalDelta/Terrain");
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

	struct FHill
	{
		FVector2D Center;
		double Radius;
		float Height;
	};

	/** The tea estate's hills in the north-east (map metres): the manor's hill, the tallest, by the north coast. */
	const FHill TeaHills[] = {
		{ { 1095.0, 1245.0 }, 120.0, 2600.f },
		{ { 1150.0, 1118.0 }, 80.0, 1100.f },
		{ { 1040.0, 1095.0 }, 70.0, 900.f },
	};

	/**
	 * Low ground: the village lies in a broad hollow between the river's bluffs and the cantonment's rise, low enough
	 * for its ponds to hold water, as a delta village sits.
	 */
	const FHill Basins[] = {
		{ { 545.0, 1120.0 }, 170.0, 250.f },
	};

	/**
	 * Low rises over the open country, so no field lies flat: between the palace and the village, north of the palace
	 * by the crash site, south of Old Town, the radio mast's hill by the north coast, the island's north, west of the
	 * palace.
	 */
	const FHill CountryHills[] = {
		{ { 640.0, 990.0 }, 70.0, 700.f },
		{ { 850.0, 1060.0 }, 70.0, 800.f },
		{ { 960.0, 450.0 }, 55.0, 600.f },
		{ { 1000.0, 1280.0 }, 70.0, 900.f },
		{ { 205.0, 960.0 }, 45.0, 350.f },
		{ { 560.0, 650.0 }, 50.0, 450.f },
	};

	/**
	 * The eastern upland along the coast: a low ridge of rounded hills from above the port to the north-east, the fort
	 * on the saddle in the middle, so the east of the island stands somewhat higher than the rest without mountains.
	 * Each point: where the ridge runs and how high it rises over the land there (cm), at most about 24 m. The land
	 * falls gently west from it (about 230 m to the foot) and more steeply east, to a rocky shore.
	 */
	struct FRidgePoint
	{
		FVector2D P;
		float Height;
	};
	const FRidgePoint Ridge[] = {
		{ { 1290.0, 515.0 }, 500.f },
		{ { 1302.0, 580.0 }, 1300.f },
		{ { 1308.0, 650.0 }, 2400.f },
		{ { 1296.0, 730.0 }, 1700.f },
		{ { 1288.0, 800.0 }, 1500.f },
		{ { 1280.0, 860.0 }, 1200.f },
		{ { 1286.0, 935.0 }, 1600.f },
		{ { 1278.0, 1000.0 }, 2200.f },
		{ { 1252.0, 1062.0 }, 1300.f },
		{ { 1222.0, 1102.0 }, 500.f },
	};
	/**
	 * How the upland falls west: the upper half of its height over the first 100 m, the rest over long foothills, all of
	 * it walkable; east, more steeply to the shore.
	 */
	constexpr double RidgeUpper = 100.0;
	constexpr double RidgeWest = 230.0;
	constexpr double RidgeEast = 80.0;

	/**
	 * High ground the places' levelling keeps: the palace's raised ground in the middle of the map, a flat top a little
	 * wider than its paved compound with gentle flanks all round.
	 */
	const FVector2D PalaceTopHalf(70.0, 62.0);
	constexpr double PalaceFlank = 45.0;
	constexpr float PalaceRise = 650.f;

	struct FPaddy
	{
		FVector2D Min;
		FVector2D Max;
	};

	/** Paddy fields (map metres): two small fields of rice, each beside the farm that works it, south of the village and
	 * below the tea hills. */
	const FPaddy PaddyFields[] = {
		{ { 430.0, 935.0 }, { 485.0, 985.0 } },
		{ { 1030.0, 975.0 }, { 1078.0, 1005.0 } },
	};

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

	/** The Sundarbans' patch of mangrove swamp on the south-west coast, east of the river's mouth. */
	const FVector2D SwampCenter(460.0, 258.0);
	const FVector2D SwampHalfSize(112.0, 70.0);

	/** The port's quay, where the sea is deep at once (map metres). */
	bool IsQuay(const FVector2D& P)
	{
		return P.X > 1045.0 && P.X < 1210.0 && P.Y < 280.0;
	}

	/** The ship-breaking yard's beach: a shelving tidal flat, fading out into the beaches either side. */
	double TidalFlatWeight(const FVector2D& P)
	{
		return SmoothStep(690.0, 725.0, P.X) * (1.0 - SmoothStep(885.0, 920.0, P.X)) * (1.0 - SmoothStep(310.0, 345.0, P.Y));
	}

	/** The mangroves' muddy shore, fading out into the beaches either side. */
	double MangroveCoastWeight(const FVector2D& P)
	{
		return SmoothStep(325.0, 355.0, P.X) * (1.0 - SmoothStep(565.0, 600.0, P.X)) * (1.0 - SmoothStep(325.0, 360.0, P.Y));
	}

	bool IsMangroveCoast(const FVector2D& P)
	{
		return MangroveCoastWeight(P) > 0.5;
	}

	/** The east coast under the upland: rock falling into the sea, no beach. */
	double RockCoastWeight(const FVector2D& P)
	{
		return SmoothStep(1270.0, 1330.0, P.X) * SmoothStep(430.0, 520.0, P.Y) * (1.0 - SmoothStep(1060.0, 1130.0, P.Y));
	}

	/** A height that means "the land's own height at the area's middle" (for buildings on hills). */
	constexpr float NaturalLevel = -99999.f;

	/**
	 * The coast: a closed curve through these points (map metres, counter-clockwise from the south-west), so the island
	 * is roughly round and compact, the port's quay and the ship-breaking beach run straight along the south, the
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
			const double Ragged = IsQuay(Point) ? 0.0 : (IsMangroveCoast(Point) ? 7.0 : 3.5);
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

	/**
	 * A river bank's height (cm) Edge metres from the water's edge, Along metres down the river, on one Side (-1 west,
	 * +1 east): never one long wall. A strip of mud at the water, a lower bank up to a terrace or ledge (a place to stand
	 * and fight from halfway up), then the upper bank to the land; stretches where it all comes down gently (ways down
	 * to the water), and short stretches of bare rock bluff. Every part changes along the river on its own, each side
	 * on its own. Walkable everywhere but the bluffs (under 40 degrees).
	 */
	float RiverBankHeight(double Edge, double Along, double Side, const FVector2D& P)
	{
		if (Edge < 0.0)
		{
			// The bed shelves from the edge to about a wader's chest in the middle.
			return static_cast<float>(FMath::Lerp(-135.0, -10.0, SmoothStep(-15.0, 0.0, Edge)));
		}
		const int32 Seed = Side > 0.0 ? 700 : 760;
		auto Noise = [&](double Scale, int32 Offset) { return static_cast<double>(ValueNoise(Along / Scale, 0.37, Seed + Offset)); };
		const double Margin = 1.5 + 4.5 * Noise(70.0, 1);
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
			Height = 10.0 + 20.0 * Edge / Margin;
		}
		else
		{
			double Up = Edge - Margin;
			const double LowerRun = TerraceWidth > 0.0 ? (TerraceTop - 30.0) / (LowerGrade * 100.0) : 1.0e6;
			if (Up < LowerRun)
			{
				Height = 30.0 + Up * LowerGrade * 100.0;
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
	WeightGrid.Reset();
	BuildCoast(Margin);
	BuildWaterways();
	BuildRoads();
	BuildHeights();
}

FIronveilMapGeography::FIronveilMapGeography(const FFlatGround& Flat) : bFlat(true), FlatHeight(Flat.Height)
{
	WaterIndex.Reset();
	RoadIndex.Reset();
	WeightGrid.Reset();
	Roads = Flat.Roads;
	FinishRoads();
	BuildRoadProfiles();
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

double FIronveilMapGeography::SwampWeight(const FVector2D& Map, double Feather)
{
	// A ragged oval round the swamp's middle: 1 inside, falling to 0 over Feather metres outside.
	const FVector2D Offset = (Map - SwampCenter) / SwampHalfSize;
	const double Reach = Offset.Size() * (0.88 + 0.24 * Fbm(Map.X / 35.0, Map.Y / 35.0, 2, 57));
	return 1.0 - SmoothStep(1.0, 1.0 + Feather / 90.0, Reach);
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
	// The Sundarbans' winding channels, 5 to 11 m wide, out to the sea, and one across them.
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
		{ { 430.0, 330.0 }, { 380.0, 215.0 }, 10.0, 3.0, 1.0, 2.5, 5.0 },
		{ { 510.0, 316.0 }, { 532.0, 150.0 }, 10.0, 3.0, 2.0, 3.0, 5.5 },
		{ { 362.0, 285.0 }, { 556.0, 256.0 }, 8.0, 4.0, 0.5, 2.5, 3.0 },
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
	// Ponds (map metres): one by each of the village's paras, where the earth for their mounds was dug, one by the north
	// farm, and the brick fields' flooded clay pit.
	Ponds = { FVector3d(440.0, 1082.0, 14.0), FVector3d(522.0, 1198.0, 12.0), FVector3d(638.0, 1056.0, 11.0), FVector3d(588.0, 1300.0, 9.0), FVector3d(640.0, 412.0, 12.0) };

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
	AddBridge(TEXT("Old Timber Bridge"), FBridge::EStyle::Timber, 600.0, 34.0, 520.f);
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
		const TArray<FVector2D> Corners(Points);
		const double Radius = CornerRadius > 0.0 ? CornerRadius : Width * (Road.bPaved ? 2.5 : 2.0);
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
		for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
		{
			const double Length = FVector2D::Distance(Line[Index], Line[Index + 1]);
			if (Length < 0.05)
			{
				continue;
			}
			const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / 5.0));
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				Road.Points.Add(FMath::Lerp(Line[Index], Line[Index + 1], static_cast<double>(Step) / Steps));
			}
		}
		Road.Points.Add(Line.Last());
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

	// One highway, the trunk road the evacuation took: from the Arch Bridge past the market, along the palace's north
	// side and down Old Town's main street to the port. Everything else is as the delta builds it: narrow tarred local
	// roads between the places, narrower streets in Old Town, earth tracks to the farms, ghats and yards. Every place
	// lies on a road, and every road finishes at something: another road, a bridge, a gate or a yard. Each meets a
	// bridge square to it, the last stretch straight along the deck. A road that ends on another is narrower than it.
	AddRoad({ Arch.At(Arch.RampEnd), Arch.At(Arch.RampEnd + 14.0), { 428.0, 890.0 }, { 445.0, 870.0 }, { 475.0, 862.0 }, { 545.0, 868.0 }, { 625.0, 880.0 },
		{ 700.0, 889.0 }, { 750.0, 891.0 }, { 815.0, 887.0 }, { 875.0, 872.0 }, { 930.0, 850.0 }, { 970.0, 830.0 }, { 1005.0, 814.0 }, { 1023.0, 805.0 },
		{ 1015.0, 768.0 }, { 1015.0, 684.0 }, { 1015.0, 600.0 }, { 1022.0, 570.0 }, { 1040.0, 535.0 }, { 1060.0, 500.0 }, { 1075.0, 460.0 }, { 1084.0, 410.0 },
		{ 1085.0, 353.0 }, { 1085.0, 289.0 } }, 8.0, EKind::Highway).End.Kind = EEnd::Pad;
	//   Old Town: its ring street from the main street north of the town round its blocks and back, the lanes between
	//   the blocks, and the cross street east out of the town and up to the fort's gate on the upland's saddle.
	AddRoad({ { 1023.5, 803.0 }, { 1104.0, 797.0 }, { 1111.0, 775.0 }, { 1111.0, 600.0 }, { 919.0, 600.0 }, { 919.0, 768.0 }, { 1015.0, 768.0 } }, 5.0, EKind::Street, 9.0);
	AddRoad({ { 919.0, 642.0 }, { 1111.0, 642.0 } }, 4.5, EKind::Street);
	AddRoad({ { 919.0, 726.0 }, { 1111.0, 726.0 } }, 4.5, EKind::Street);
	AddRoad({ { 967.0, 600.0 }, { 967.0, 768.0 } }, 4.0, EKind::Street);
	AddRoad({ { 1063.0, 600.0 }, { 1063.0, 726.0 } }, 4.0, EKind::Street);
	AddRoad({ { 1111.0, 684.0 }, { 1135.0, 690.0 }, { 1158.0, 712.0 }, { 1172.0, 745.0 }, { 1178.0, 780.0 }, { 1180.0, 820.0 }, { 1179.0, 858.0 } }, 5.0,
		EKind::Local).End.Kind = EEnd::Pad;
	//   The road south over the old timber bridge past the brick fields and the palace's south gate to the highway below
	//   Old Town; the palace's two approaches off it and off the highway.
	AddRoad({ Timber.At(Timber.RampEnd), Timber.At(Timber.RampEnd + 12.0), { 430.0, 596.0 }, { 500.0, 590.0 }, { 580.0, 582.0 }, { 660.0, 585.0 }, { 750.0, 590.0 },
		{ 830.0, 580.0 }, { 900.0, 568.0 }, { 960.0, 563.0 }, { 1022.0, 570.0 } }, 6.0, EKind::Local);
	AddRoad({ { 750.0, 891.0 }, { 750.0, 850.0 }, { 750.0, 809.0 } }, 6.0, EKind::Local).End.Kind = EEnd::Pad;
	AddRoad({ { 750.0, 590.0 }, { 750.0, 650.0 }, { 750.0, 711.0 } }, 6.0, EKind::Local).End.Kind = EEnd::Pad;
	//   The village road north from the highway by the market, in at the village's south lane.
	AddRoad({ { 490.0, 861.0 }, { 492.0, 905.0 }, { 497.0, 950.0 }, { 510.0, 990.0 }, { 540.0, 1012.0 }, { 552.0, 1035.0 } }, 5.5, EKind::Local);
	//   The clinic road: off the highway north past the clinic and up the tea hills, past the factory, to the manor's
	//   forecourt.
	AddRoad({ { 875.0, 872.0 }, { 900.0, 905.0 }, { 912.0, 945.0 }, { 920.0, 985.0 }, { 935.0, 1020.0 }, { 962.0, 1060.0 }, { 995.0, 1098.0 }, { 1030.0, 1130.0 },
		{ 1045.0, 1150.0 }, { 1060.0, 1176.0 }, { 1082.0, 1187.0 }, { 1100.0, 1190.0 }, { 1100.0, 1206.9 } }, 6.0, EKind::Local).End.Kind = EEnd::Pad;
	//   The cantonment's avenue, off the clinic road in at its east gate to the parade ground; the village's road east
	//   to the clinic road, south of the cantonment.
	AddRoad({ { 1030.0, 1130.0 }, { 1005.0, 1165.0 }, { 985.0, 1195.0 }, { 960.0, 1205.0 }, { 947.0, 1205.0 }, { 791.0, 1205.0 } }, 5.5, EKind::Local).End.Kind = EEnd::Pad;
	AddRoad({ { 662.0, 1088.0 }, { 720.0, 1098.0 }, { 800.0, 1102.0 }, { 880.0, 1100.0 }, { 930.0, 1085.0 }, { 962.0, 1060.0 } }, 5.0, EKind::Local);
	//   The west island's road from the Arch Bridge round behind the resort, running on as the track south.
	AddRoad({ Arch.At(Arch.RampStart), Arch.At(Arch.RampStart - 14.0), { 232.0, 888.0 }, { 238.0, 860.0 }, { 252.0, 830.0 } }, 5.0, EKind::Local);
	//   The shipyard's road off the south road down to its loading apron, the quarry's road from the port's east gate.
	AddRoad({ { 800.0, 585.0 }, { 798.0, 520.0 }, { 800.0, 440.0 }, { 800.0, 388.0 } }, 5.0, EKind::Local).End.Kind = EEnd::Pad;
	{
		FRoad& Road = AddRoad({ { 1170.0, 289.0 }, { 1170.0, 353.0 }, { 1180.0, 400.0 }, { 1205.0, 445.0 }, { 1230.0, 482.0 }, { 1240.0, 503.0 } }, 5.0, EKind::Local);
		Road.Start.Kind = EEnd::Pad;
		Road.End.Kind = EEnd::Pad;
	}

	// Earth tracks to the compounds, farms and ghats, each into the yard it serves.
	//   The village's lanes: in from the east past the haat to the west para's yard, south to the village road, up into
	//   the north and east paras' yards.
	AddRoad({ { 662.0, 1088.0 }, { 610.0, 1096.0 }, { 552.0, 1100.0 }, { 495.0, 1112.0 }, { 472.0, 1128.0 }, { 462.0, 1142.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	AddRoad({ { 552.0, 1100.0 }, { 552.0, 1035.0 } }, 3.5, EKind::Track);
	AddRoad({ { 552.0, 1100.0 }, { 560.0, 1150.0 }, { 578.0, 1198.0 } }, 3.0, EKind::Track).End.Kind = EEnd::Pad;
	AddRoad({ { 642.0, 1091.0 }, { 642.0, 1116.0 } }, 3.0, EKind::Track).End.Kind = EEnd::Pad;
	//   The north farm, up past the village's east side from the village's road.
	AddRoad({ { 700.0, 1095.0 }, { 696.0, 1150.0 }, { 682.0, 1210.0 }, { 658.0, 1258.0 }, { 640.0, 1274.0 }, { 632.0, 1282.0 } }, 3.0, EKind::Track).End.Kind = EEnd::Pad;
	//   The farm off the village road.
	AddRoad({ { 503.0, 968.0 }, { 532.0, 970.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	//   The launch ghat on the river below the market, off the highway.
	AddRoad({ { 428.0, 890.0 }, { 412.0, 850.0 }, { 402.0, 800.0 }, { 396.0, 772.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	//   The farm west of the palace and the Sundarbans' forest office, off the south road; the brick fields' yard.
	AddRoad({ { 480.0, 592.0 }, { 470.0, 620.0 }, { 458.0, 647.0 }, { 455.0, 655.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	AddRoad({ { 438.0, 595.0 }, { 442.0, 540.0 }, { 452.0, 470.0 }, { 462.0, 400.0 }, { 468.0, 360.0 }, { 470.0, 346.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	AddRoad({ { 600.0, 583.0 }, { 596.0, 545.0 }, { 590.0, 520.0 }, { 585.0, 505.0 }, { 584.0, 490.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	//   The farm below Old Town's south-west corner, off the south road.
	AddRoad({ { 880.0, 570.0 }, { 880.0, 513.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	//   The farm below the tea hills, off the clinic road, and the fishing hamlet on the north-east shore past the tea
	//   factory.
	AddRoad({ { 935.0, 1020.0 }, { 980.0, 1018.0 }, { 1040.0, 1013.0 }, { 1087.0, 1010.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	AddRoad({ { 1045.0, 1150.0 }, { 1062.0, 1138.0 }, { 1100.0, 1140.0 }, { 1145.0, 1163.0 }, { 1180.0, 1186.0 } }, 3.0, EKind::Track).End.Kind = EEnd::Pad;
	//   The police post's drive off the fort road where that road is level with the post's apron, square on to its
	//   middle.
	AddRoad({ { 1150.5, 704.8 }, { 1144.0, 722.0 }, { 1140.0, 730.0 }, { 1140.0, 737.6 } }, 4.0, EKind::Local).End.Kind = EEnd::Pad;
	//   The west island: north from its road to the lighthouse; south behind the resort to the old timber bridge, and on
	//   from there to the rice mill.
	AddRoad({ { 232.0, 888.0 }, { 230.0, 930.0 }, { 238.0, 970.0 }, { 248.0, 1003.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	AddRoad({ { 252.0, 830.0 }, { 256.0, 760.0 }, { 256.0, 700.0 }, { 252.0, 625.0 }, { Timber.At(Timber.RampStart - 12.0) }, { Timber.At(Timber.RampStart) } }, 3.5, EKind::Track);
	AddRoad({ { 251.0, 613.0 }, { 238.0, 590.0 }, { 233.0, 565.0 }, { 232.0, 551.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;

	FinishRoads();

	// Building ground, levelled (the places in IronveilMapPlaces sit on these), each just big enough for what stands
	// on it; most at the land's own height there, so every place stands a little higher or lower than the next.
	Levelled = {
		{ On(Village, { 255.0, 1255.0 }), { 125.0, 95.0 }, NaturalLevel, 40.0, 0.f, FVector2D(0.6, 0.0) },
		{ On(Cantonment, { 450.0, 1373.0 }), { 120.0, 85.0 }, NaturalLevel, 35.0 },
		{ On(BrickFields, { 520.0, 880.0 }), { 98.0, 68.0 }, NaturalLevel, 30.0 },
		{ On(OldTown, { 1201.0, 1240.0 }), { 100.0, 90.0 }, NaturalLevel, 45.0, 0.f, FVector2D(0.0, 1.1) },
		// The fort's ground reaches out past its gate for the forecourt the road ends on.
		{ On(Fort, { 1572.0, 1250.0 }), { 80.0, 62.0 }, NaturalLevel, 40.0 },
		{ On(Port, { 1487.0, 296.0 }), { 82.0, 61.0 }, 300.f, 30.0 },
		{ On(TeaGardens, { 1420.0, 1672.0 }), { 42.0, 32.0 }, NaturalLevel, 25.0 },
		{ On(TeaGardens, { 1452.0, 1742.0 }), { 24.0, 28.0 }, NaturalLevel, 34.0 },
		{ On(Sundarbans, { 420.0, 560.0 }), { 14.0, 12.0 }, 160.f, 12.0 },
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
		{ { 545.0, 970.0 }, { 26.0, 24.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 455.0, 668.0 }, { 26.0, 24.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 241.5, 526.0 }, { 30.0, 24.0 }, NaturalLevel, 16.0, 0.45f },
		{ { 1100.0, 1010.0 }, { 26.0, 24.0 }, NaturalLevel, 20.0, 0.5f },
		{ { 880.0, 500.0 }, { 26.0, 24.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 1208.0, 1190.0 }, { 28.0, 18.0 }, NaturalLevel, 28.0, 0.35f },
		{ { 924.0, 969.0 }, { 22.0, 18.0 }, NaturalLevel, 14.0 },
		{ { 1140.0, 750.0 }, { 18.0, 15.0 }, NaturalLevel, 12.0 },
		{ { 388.0, 759.0 }, { 14.0, 12.0 }, NaturalLevel, 12.0, 0.4f },
		{ { 800.0, 372.0 }, { 24.0, 16.0 }, NaturalLevel, 12.0 },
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
			if ((bStart ? Roads[Index].Start : Roads[Index].End).Kind == EEnd::Cap)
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
		TArray<double> Along;
		Along.Add(0.0);
		for (int32 Index = 1; Index < Count; ++Index)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Road.Points[Index - 1], Road.Points[Index]));
		}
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
		// The difference at each pin spread evenly to the next (a climb shared by the whole stretch, never piled into a
		// short blend), and beyond the outermost ones fading back to the land.
		TArray<int32> Pins;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (bPinned[Index])
			{
				Pins.Add(Index);
			}
		}
		TArray<float>& H = Road.Heights;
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
					const double Reach = FMath::Max(BlendLength, FMath::Abs(Offset(Pin)) / 100.0 / 0.05);
					Shift = Offset(Pin) * (1.0 - SmoothStep(0.0, Reach, FMath::Abs(Along[Index] - Along[Pin])));
				}
				H[Index] = Land[Index] + static_cast<float>(Shift);
			}
		}
		// Kinks relaxed out (each free point drawn toward the line between its neighbours, the pins held), and no grade
		// over MaxGrade where the pins leave room for it; relaxed again so the limit leaves no corner of its own.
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
	const double X = P.X;
	const double Y = P.Y;
	const double Inland = -SeaDistance(P);
	// The island rises from its shores: low by the sea, about 7 m a few hundred metres inland, never quite level.
	double Height = 60.0 + 640.0 * SmoothStep(-10.0, 200.0, Inland) + 150.0 * (Fbm(X / 300.0, Y / 300.0, 3, 1) - 0.5);

	// Rolling country: broad swells and hollows 300-400 m across (about 4 m either way), smaller rises on them and a
	// little unevenness underfoot, eased round the places so their ground is level, and on the paddies.
	const double Relief = ReliefWeight(P, 40.0);
	if (Relief > 0.0)
	{
		double Rolling = 900.0 * (Fbm(X / 360.0, Y / 360.0, 3, 21) - 0.5) + 380.0 * (Fbm(X / 120.0, Y / 120.0, 3, 22) - 0.5)
			+ 70.0 * (Fbm(X / 30.0, Y / 30.0, 2, 23) - 0.5);
		// Hollows stay shallower than the swells rise.
		if (Rolling < 0.0)
		{
			Rolling *= 0.6;
		}
		Height += Relief * Rolling;
	}
	// Single rises over the open country and the tea estate's hills.
	const double HillWeight = ReliefWeight(P, 25.0);
	for (const FHill& Hill : CountryHills)
	{
		const double Distance = FVector2D::Distance(P, Hill.Center) / Hill.Radius;
		if (Distance < 1.0 && HillWeight > 0.0)
		{
			Height += HillWeight * Hill.Height * (0.5 + 0.5 * FMath::Cos(PI * Distance)) * (0.8 + 0.4 * Fbm(X / 60.0, Y / 60.0, 2, 24));
		}
	}
	for (const FHill& Hill : TeaHills)
	{
		const double Distance = FVector2D::Distance(P, Hill.Center) / Hill.Radius;
		if (Distance < 1.0)
		{
			Height += Hill.Height * (0.5 + 0.5 * FMath::Cos(PI * Distance)) * (0.85 + 0.3 * Fbm(X / 70.0, Y / 70.0, 2, 3));
		}
	}

	// The river's plateau: the land rises toward the river on both sides, so it runs deep between high banks, and
	// falls away again toward its mouths.
	{
		const double RiverEdge = FMath::Abs(X - RiverCenterX(Y)) - RiverHalfWidth(Y);
		const double MouthFade = SmoothStep(15.0, 140.0, FMath::Min(Y - RiverSouthMouth, RiverNorthMouth - Y));
		Height += 650.0 * (1.0 - SmoothStep(30.0, 200.0, RiverEdge)) * MouthFade;
	}

	// The palace's raised ground in the middle of the map: a broad flat top and gentle flanks.
	Height += PalaceRise * RectangleWeight(P, IronveilMapLayout::PalaceCenter, PalaceTopHalf, PalaceFlank);

	// The eastern upland along the coast: the ridge's height, falling gently west and more steeply east, roughened.
	{
		double Mountain = 0.0;
		for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Ridge); ++Index)
		{
			double T = 0.0;
			const double Distance = SegmentDistance(P, Ridge[Index].P, Ridge[Index + 1].P, T);
			const FVector2D OnRidge = FMath::Lerp(Ridge[Index].P, Ridge[Index + 1].P, T);
			const double Peak = FMath::Lerp(static_cast<double>(Ridge[Index].Height), static_cast<double>(Ridge[Index + 1].Height), T);
			// West and east of the ridge blend over 40 m, so beyond its two ends (where the nearest point of the ridge is
			// its end) the land does not step between the gentle west profile and the steep east one.
			const double West = 0.55 * (1.0 - SmoothStep(0.0, RidgeUpper, Distance)) + 0.45 * (1.0 - SmoothStep(0.0, RidgeWest, Distance));
			const double East = 1.0 - SmoothStep(0.0, RidgeEast, Distance);
			const double Profile = FMath::Lerp(West, East, SmoothStep(-20.0, 20.0, P.X - OnRidge.X));
			Mountain = FMath::Max(Mountain, Peak * Profile);
		}
		if (Mountain > 0.0)
		{
			Height += Mountain * (0.92 + 0.16 * Fbm(X / 120.0, Y / 120.0, 3, 31) + 0.2 * (Fbm(X / 45.0, Y / 45.0, 3, 37) - 0.5));
		}
	}
	for (const FHill& Basin : Basins)
	{
		const double Distance = FVector2D::Distance(P, Basin.Center) / Basin.Radius;
		if (Distance < 1.0)
		{
			Height -= Basin.Height * (0.5 + 0.5 * FMath::Cos(PI * Distance));
		}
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
		TArray<double> Along;
		Along.Add(0.0);
		for (int32 Index = 1; Index < Road.Points.Num(); ++Index)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Road.Points[Index - 1], Road.Points[Index]));
		}
		Road.Heights.SetNum(Raw.Num());
		for (int32 Index = 0; Index < Raw.Num(); ++Index)
		{
			double Sum = 0.0;
			double Weights = 0.0;
			for (int32 Other = 0; Other < Raw.Num(); ++Other)
			{
				const double Gap = (Along[Other] - Along[Index]) / 15.0;
				if (FMath::Abs(Gap) < 2.5)
				{
					const double Weight = FMath::Exp(-Gap * Gap);
					Sum += Raw[Other] * Weight;
					Weights += Weight;
				}
			}
			Road.Heights[Index] = static_cast<float>(Sum / Weights);
		}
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

void FIronveilMapGeography::BuildHeights()
{
	// Areas levelled at the land's own height take it from where they stand.
	for (FLevelledArea& Area : Levelled)
	{
		if (Area.Height == NaturalLevel)
		{
			Area.Height = RawHeight(Area.Center + Area.LevelFrom) - Area.Sink;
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
	// is levelled under and beside them.
	BuildRoadProfiles();

	ParallelFor(GridPoints, [this](int32 IY)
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

			// The river: its banks (RiverBankHeight), cut below whatever the land was, except under the bridges' abutments,
			// which hold the bank there. The Sundarbans' channels: a flat bed with sloping banks.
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
			const bool bQuay = IsQuay(P);
			const double Flat = TidalFlatWeight(P);
			const double Mangrove = MangroveCoastWeight(P);
			const double Rock = RockCoastWeight(P);
			if (Sea > 0.0)
			{
				constexpr double Shelf = 30.0;
				double Bed = Sea < Shelf ? FMath::Lerp(-8.0, -46.0, Sea / Shelf) : (Sea < Shelf + 30.0 ? FMath::Lerp(-46.0, -420.0, (Sea - Shelf) / 30.0) : -420.0 - FMath::Min((Sea - Shelf - 30.0) * 3.0, 380.0));
				if (bQuay)
				{
					Bed = -420.0;
				}
				Height = FMath::Min(Height, static_cast<float>(Bed));
			}
			else if (!bQuay)
			{
				const double Reach = FMath::Lerp(FMath::Lerp(FMath::Lerp(70.0, 26.0, Rock), 70.0, Mangrove), 110.0, Flat);
				if (-Sea < Reach)
				{
					const double ShoreHeight = FMath::Lerp(FMath::Lerp(35.0, 20.0, Mangrove), 10.0, Flat);
					const double Target = FMath::Lerp(ShoreHeight, static_cast<double>(Height), SmoothStep(0.0, Reach, -Sea));
					Height = FMath::Min(Height, static_cast<float>(Target));
				}
			}
			// A road keeps its ground: where a river bank, a pond's edge or the shore would cut under it or its shoulders,
			// it runs on a low bank of its own instead, its verges never left standing in the air.
			if (RoadHold > 0.0 && Height < RoadGround)
			{
				Height = FMath::Lerp(Height, RoadGround, static_cast<float>(RoadHold));
			}
		}
	});

	// Ground blend weights on the same grid, for the terrain's vertex colours and the map picture.
	WeightGrid.SetNumUninitialized(GridPoints * GridPoints);
	ParallelFor(GridPoints, [this](int32 IY)
	{
		for (int32 IX = 0; IX < GridPoints; ++IX)
		{
			const FVector2D P(-Margin + IX * GridSpacing, -Margin + IY * GridSpacing);
			const float Height = Heights[IY * GridPoints + IX];
			const float Slope = SlopeAt(P);
			double Dirt = SmoothStep(0.16, 0.36, Slope);
			double Sand = 0.0;
			double Mud = 0.0;
			double Field = 0.0;

			const double Sea = SeaDistance(P);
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
				Mud = FMath::Max(Mud, 1.0 - SmoothStep(2.0, 8.0, RiverEdge));
				if (Water->Owner == 0 && RiverEdge < 55.0)
				{
					Dirt = FMath::Max(Dirt, SmoothStep(0.08, 0.2, static_cast<double>(Slope)) * 0.9);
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
			Mud = FMath::Max(Mud, SwampWeight(P, 30.0) * 0.75);

			if (IsPaddy(P))
			{
				Field = 1.0 - SmoothStep(4.0, 9.0, -RiverEdge);
			}

			// Worn ground where people work and walk: the brick fields' working yard and the compounds' yards.
			using namespace IronveilMapLayout;
			Dirt = FMath::Max(Dirt, RectangleWeight(P, On(BrickFields, { 495.0, 885.0 }), FVector2D(52.0, 30.0), 12.0) * 0.75);
			for (const FLevelledArea& Area : Levelled)
			{
				if (Area.Worn > 0.f)
				{
					Dirt = FMath::Max(Dirt, RectangleWeight(P, Area.Center, Area.HalfSize * 0.7, 6.0) * Area.Worn);
				}
			}
			double RoadEdge = 0.0;
			if (const FSegmentIndex::FSegment* Road = RoadIndex.Nearest(P, RoadEdge, T))
			{
				// Paved roads have a worn verge; an earth track fades out into the grass over a metre or two, with no hard
				// edge.
				const bool bTrack = !Roads[Road->Owner].bPaved;
				Dirt = FMath::Max(Dirt, bTrack ? (1.0 - SmoothStep(-0.6, 1.8, RoadEdge)) * 0.55 : 1.0 - SmoothStep(0.5, 3.5, RoadEdge));
			}
			WeightGrid[IY * GridPoints + IX] = FLinearColor(static_cast<float>(Dirt), static_cast<float>(Sand), static_cast<float>(Mud), static_cast<float>(Field));
		}
	});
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
	if (bFlat)
	{
		return FlatHeight;
	}
	const double GX = (Metres.X + Margin) / GridSpacing;
	const double GY = (Metres.Y + Margin) / GridSpacing;
	const int32 IX = FMath::FloorToInt(GX);
	const int32 IY = FMath::FloorToInt(GY);
	const float FX = static_cast<float>(GX - IX);
	const float FY = static_cast<float>(GY - IY);
	// The terrain mesh splits each cell along the same diagonal, so this matches its surface exactly.
	const float H00 = GridHeight(IX, IY);
	const float H10 = GridHeight(IX + 1, IY);
	const float H01 = GridHeight(IX, IY + 1);
	const float H11 = GridHeight(IX + 1, IY + 1);
	if (FX + FY <= 1.f)
	{
		return H00 + (H10 - H00) * FX + (H01 - H00) * FY;
	}
	return H11 + (H01 - H11) * (1.f - FX) + (H10 - H11) * (1.f - FY);
}

FVector FIronveilMapGeography::GroundAt(const FVector2D& Design, float Lift) const
{
	const FVector2D Metres = Shifted(Design);
	const FVector2D World = MapToWorld2D(Metres);
	float Ground = MapHeightAt(Metres);
	// On a road's tarmac the ground is its surface, which is walked on (the land is levelled a few centimetres under it).
	double Edge = 0.0;
	double T = 0.0;
	const FSegmentIndex::FSegment* Road = RoadIndex.Nearest(Metres, Edge, T);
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

bool FIronveilMapGeography::RoadSurfaceAt(const FVector2D& Design, double& OutEdge, float& OutSurface) const
{
	double T = 0.0;
	const FSegmentIndex::FSegment* Segment = RoadIndex.Nearest(Shifted(Design), OutEdge, T);
	if (!Segment || !Roads.IsValidIndex(Segment->Owner))
	{
		return false;
	}
	OutSurface = FMath::Lerp(Segment->HeightA, Segment->HeightB, static_cast<float>(T)) + RoadLift(Roads[Segment->Owner], Roads.Num());
	return true;
}

float FIronveilMapGeography::RoadLift(const FRoad& Road, int32 RoadCount)
{
	const float Class = Road.bPaved ? (Road.Width >= 7.5 ? 8.5f : (Road.Width >= 5.5 ? 7.5f : 6.5f)) : (Road.Width >= 3.5 ? 5.f : 4.5f);
	return Class + 0.4f * (1.f - static_cast<float>(Road.Rank) / FMath::Max(RoadCount, 1));
}

FLinearColor FIronveilMapGeography::GroundWeights(const FVector2D& Design) const
{
	if (bFlat)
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
	/** One terrain tile: GridX, GridY its first heightfield point, Quads cells of Stride points each per side. */
	void BuildTileMesh(const FIronveilMapGeography& Geography, int32 GridX, int32 GridY, int32 Quads, int32 Stride, const FVector2D& CenterMetres,
		bool bSkirts, FIronveilMeshBuilder& Mesh)
	{
		const double Spacing = FIronveilMapGeography::GridSpacing;
		const double Origin = Geography.GetGridOrigin();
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
				const float Height = Geography.GridHeight(IX, IY);
				// The slope from neighbouring points: east along +world Y, north along +world X.
				const float DEast = (Geography.GridHeight(IX + Stride, IY) - Geography.GridHeight(IX - Stride, IY)) / static_cast<float>(2.0 * Stride * Spacing * 100.0);
				const float DNorth = (Geography.GridHeight(IX, IY + Stride) - Geography.GridHeight(IX, IY - Stride)) / static_cast<float>(2.0 * Stride * Spacing * 100.0);
				const FVector3f Normal(-DNorth, -DEast, 1.f);
				const FVector2D World = FIronveilMapGeography::ToWorld2D(Metres) - CenterWorld;
				// UVs and tangent along world X and Y (the material samples by world position), so ground normal maps
				// light the right way; the UVs stay small for precision and only steer the tangents.
				const int32 Vertex = Mesh.AddVertex(FVector3f(World.X, World.Y, Height), Normal, Geography.GroundWeights(Metres),
					FVector2f(static_cast<float>(World.X / 10000.0), static_cast<float>(World.Y / 10000.0)));
				Mesh.SetTangent(Vertex, FVector3f::ForwardVector);
				Indices[Y * Side + X] = Vertex;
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
		if (!bSkirts)
		{
			return;
		}
		// Skirts hang 4 m down from each edge, hiding the cracks where neighbouring tiles show different detail.
		const TArray<FIronveilMeshBuilder::FVertex> Surface = Mesh.GetVertices();
		auto Skirt = [&](int32 A, int32 B)
		{
			const FIronveilMeshBuilder::FVertex& VA = Surface[A];
			const FIronveilMeshBuilder::FVertex& VB = Surface[B];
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
			Mesh.AddQuad(1, TopA, TopB, LowB, LowA, Out);
		};
		for (int32 Step = 0; Step < Quads; ++Step)
		{
			Skirt(Indices[Step], Indices[Step + 1]);
			Skirt(Indices[Quads * Side + Step], Indices[Quads * Side + Step + 1]);
			Skirt(Indices[Step * Side], Indices[(Step + 1) * Side]);
			Skirt(Indices[Step * Side + Quads], Indices[(Step + 1) * Side + Quads]);
		}
	}
}

bool IronveilMapTerrain::BuildTiles(const FIronveilMapGeography& Geography, UMaterialInterface* Material, TArray<FTile>& OutTiles)
{
	constexpr double TileMetres = 100.0;
	constexpr int32 TileQuads = 32;
	const int32 TilesPerSide = FMath::RoundToInt(FIronveilMapGeography::MapSize / TileMetres);
	const int32 MarginPoints = FMath::RoundToInt(FIronveilMapGeography::Margin / FIronveilMapGeography::GridSpacing);
	bool bOk = true;
	for (int32 TY = 0; TY < TilesPerSide; ++TY)
	{
		for (int32 TX = 0; TX < TilesPerSide; ++TX)
		{
			const FVector2D Center((TX + 0.5) * TileMetres, (TY + 0.5) * TileMetres);
			TArray<FIronveilMeshBuilder> LODs;
			for (const int32 Stride : { 1, 2, 4, 8 })
			{
				FIronveilMeshBuilder& Mesh = LODs.Emplace_GetRef(2);
				BuildTileMesh(Geography, MarginPoints + TX * TileQuads, MarginPoints + TY * TileQuads, TileQuads / Stride, Stride, Center, true, Mesh);
			}
			const FString Name = FString::Printf(TEXT("SM_BD_Terrain_%02d_%02d"), TX, TY);
			UStaticMesh* Mesh = IronveilMeshAssets::SaveStaticMesh(TerrainRoot / Name, { &LODs[0], &LODs[1], &LODs[2], &LODs[3] }, { 1.f, 0.5f, 0.25f, 0.12f },
				{ Material, Material }, EIronveilMeshCollision::Exact, FIronveilMeshCollisionShapes(), /*CollisionSections*/ 1);
			bOk &= Mesh != nullptr;
			const FVector2D World = FIronveilMapGeography::ToWorld2D(Center);
			OutTiles.Add({ Mesh, FVector(World.X, World.Y, 0.0), true });
		}
	}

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
			FIronveilMeshBuilder Mesh(2);
			const int32 GridX = FMath::RoundToInt((Min.X + FIronveilMapGeography::Margin) / FIronveilMapGeography::GridSpacing);
			const int32 GridY = FMath::RoundToInt((Min.Y + FIronveilMapGeography::Margin) / FIronveilMapGeography::GridSpacing);
			BuildTileMesh(Geography, GridX, GridY, OuterQuads, OuterStride, Center, true, Mesh);
			const FString Name = FString::Printf(TEXT("SM_BD_TerrainOuter_%d_%d"), CX, CY);
			UStaticMesh* Saved = IronveilMeshAssets::SaveStaticMesh(TerrainRoot / Name, { &Mesh }, { 1.f }, { Material, Material }, EIronveilMeshCollision::None);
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

// -------------------------------------------------------------------------------------------------------------------
// The map picture.

UTexture2D* IronveilMapPicture::Build(const FIronveilMapGeography& Geography, const FIronveilMapMarks& Marks, int32 Size)
{
	const FVector2D ViewMin = IronveilMapLayout::ViewMin;
	const double ViewSize = IronveilMapLayout::ViewSize;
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
		if (Road.bPaved)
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

	// Marks: buildings and other footprints with a dark outline, then tree crowns.
	for (const FIronveilMapMarks::FRect& Rect : Marks.Rects)
	{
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

	UPackage* Package = IronveilEditorAssets::MakeFreshPackage(TEXT("/Game/Maps/BengalDelta/T_BengalDelta_Map"), FPackageName::GetAssetPackageExtension());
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
	FImageUtils::SaveImageByExtension(*(FPaths::ProjectSavedDir() / TEXT("BengalDelta_Map.png")), FImageView(Bytes.GetData(), Size, Size));
	UTexture2D* Texture = NewObject<UTexture2D>(Package, TEXT("T_BengalDelta_Map"), RF_Public | RF_Standalone);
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
