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

	/** Polyline segments bucketed into 50 m cells, for fast "nearest river / road" questions. */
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
	TArray<FLinearColor> WeightGrid;

	struct FHill
	{
		FVector2D Center;
		double Radius;
		float Height;
	};

	using IronveilMapLayout::On;

	/** The tea gardens' rolling hills (up to about 35 m) in the north-east, moved with the gardens. */
	const FHill TeaHills[] = {
		{ On(IronveilMapLayout::TeaGardens, { 1260.0, 1620.0 }), 170.0, 2200.f },
		{ On(IronveilMapLayout::TeaGardens, { 1450.0, 1750.0 }), 210.0, 3500.f },
		{ On(IronveilMapLayout::TeaGardens, { 1700.0, 1620.0 }), 160.0, 2300.f },
		{ On(IronveilMapLayout::TeaGardens, { 1860.0, 1800.0 }), 170.0, 3000.f },
		{ On(IronveilMapLayout::TeaGardens, { 1620.0, 1890.0 }), 150.0, 2400.f },
		{ On(IronveilMapLayout::TeaGardens, { 1290.0, 1880.0 }), 140.0, 1900.f },
		{ On(IronveilMapLayout::TeaGardens, { 1150.0, 1760.0 }), 110.0, 1400.f },
	};

	/**
	 * The eastern ridge between the fort and the coast, up to about 26 m; a low rise above the crash site south of Old
	 * Town and one between the village and the cantonment, so the open fields roll instead of lying flat.
	 */
	const FHill CountryHills[] = {
		{ { 1010.0, 520.0 }, 70.0, 900.f },
		{ { 470.0, 1090.0 }, 75.0, 1000.f },
		{ { 1460.0, 700.0 }, 90.0, 1800.f },
		{ { 1470.0, 840.0 }, 100.0, 2600.f },
		{ { 1455.0, 980.0 }, 95.0, 2200.f },
		{ { 1400.0, 1045.0 }, 70.0, 1200.f },
	};

	/**
	 * High ground the places' levelling does not fade, so what stands on it is up there too: the hill the fort holds,
	 * about 11 m over Old Town and gentle enough for its road to climb. (The cantonment's plateau above the Padma is its
	 * levelled ground, flat for its parade ground and aprons.)
	 */
	const FHill StandingHills[] = {
		{ On(IronveilMapLayout::Fort, { 1575.0, 1250.0 }), 175.0, 1100.f },
	};

	struct FPaddy
	{
		FVector2D Min;
		FVector2D Max;
	};

	/**
	 * Paddy fields (map metres): round the village's homesteads, beside the farms east of Old Town and south of the
	 * Padma, so open ground is farmland with raised paths, not empty grass.
	 */
	const FPaddy PaddyFields[] = {
		{ { 120.0, 1355.0 }, { 255.0, 1455.0 } },
		{ { 60.0, 1120.0 }, { 150.0, 1215.0 } },
		{ { 150.0, 1080.0 }, { 245.0, 1160.0 } },
		{ { 385.0, 1270.0 }, { 535.0, 1365.0 } },
		{ { 1080.0, 1080.0 }, { 1180.0, 1170.0 } },
		{ { 1245.0, 965.0 }, { 1345.0, 1085.0 } },
		{ { 1120.0, 600.0 }, { 1205.0, 700.0 } },
		{ { 380.0, 595.0 }, { 470.0, 665.0 } },
	};

	/** The shift of the place being built (FIronveilMapGeography::FScopedShift); zero for everything else. */
	FVector2D GMapPlaceShift = FVector2D::ZeroVector;

	/** Where the Jamuna and the Padma meet and the lower river begins. */
	constexpr double JunctionX = 635.0;
	constexpr double JunctionY = 705.0;

	/** How far down the lower river a point at Y is, 0 at the junction to 1 near the mouth. */
	double LowerRiverT(double Y)
	{
		return FMath::Clamp((JunctionY - Y) / 625.0, 0.0, 1.05);
	}

	double LowerRiverCenter(double T)
	{
		return JunctionX + 30.0 * T + 12.0 * FMath::Sin(2.0 * PI * T);
	}

	double LowerRiverHalfWidth(double T)
	{
		return 36.0 + 16.0 * T;
	}

	/** The Sundarbans' swamp along the south-west coast. */
	const FVector2D SwampCenter(280.0, 195.0);
	const FVector2D SwampHalfSize(310.0, 115.0);

	/** The port's quay, where the sea is deep at once (map metres). */
	bool IsQuay(const FVector2D& P)
	{
		return P.X > 1080.0 && P.X < 1400.0 && P.Y < 310.0;
	}

	/** A height that means "the land's own height at the area's middle" (for buildings on hills). */
	constexpr float NaturalLevel = -99999.f;
}

FIronveilMapGeography::FIronveilMapGeography()
{
	WaterIndex.Reset();
	RoadIndex.Reset();
	WeightGrid.Reset();
	BuildWaterways();
	BuildRoads();
	BuildHeights();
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

double FIronveilMapGeography::SouthShoreY(double X) const
{
	// Ragged mangrove mud in the west, the river mouth, then the sand of the south-east.
	const double Mangrove = 92.0 + 14.0 * FMath::Sin(X / 37.0) + 22.0 * (ValueNoise(X / 55.0, 0.5, 301) - 0.5);
	const double Sand = 126.0 + 8.0 * FMath::Sin(X / 140.0);
	return FMath::Lerp(Mangrove, Sand, SmoothStep(560.0, 720.0, X));
}

double FIronveilMapGeography::EastShoreX(double Y) const
{
	// The sea wraps round the south-east corner, past the port, and ends a little way up the east edge.
	const double Shore = 1470.0 + 10.0 * FMath::Sin(Y / 120.0);
	return FMath::Lerp(Shore, 2800.0, SmoothStep(560.0, 650.0, Y));
}

double FIronveilMapGeography::SeaDistance(const FVector2D& Design) const
{
	const FVector2D Metres = Shifted(Design);
	return FMath::Max(SouthShoreY(Metres.X) - Metres.Y, Metres.X - EastShoreX(Metres.Y));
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
	// Jamuna: in from the north at x = 635, meandering 25 m either way, 56 m wide, to the junction.
	AddWaterway([](double S)
	{
		const double Y = FMath::Lerp(MapSize + Margin, JunctionY, S);
		const double Inside = FMath::Clamp((MapSize - Y) / (MapSize - JunctionY), 0.0, 1.0);
		return FVector3d(JunctionX + 25.0 * FMath::Sin(2.0 * PI * Inside), Y, 28.0);
	}, 60, -110.f, 9.0);
	// Padma: in from the west, 44 m wide, east to the junction.
	AddWaterway([](double S)
	{
		const double X = FMath::Lerp(-Margin, JunctionX, S);
		const double Inside = FMath::Clamp(X / JunctionX, 0.0, 1.0);
		return FVector3d(X, JunctionY + 15.0 * FMath::Sin(2.0 * PI * Inside), 22.0);
	}, 60, -110.f, 9.0);
	// The lower river: south from the junction to the sea, widening from 72 m to 104 m at the mouth.
	AddWaterway([](double S)
	{
		const double Y = FMath::Lerp(JunctionY, 30.0, S);
		const double T = LowerRiverT(Y);
		return FVector3d(LowerRiverCenter(T), Y, LowerRiverHalfWidth(T));
	}, 70, -110.f, 9.0);
	// The Sundarbans' winding channels, 5 to 13 m wide, out to the sea, and one across them.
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
		{ { 80.0, 300.0 }, { 60.0, 40.0 }, 15.0, 5.0, 0.0, 2.5, 5.5 },
		{ { 215.0, 315.0 }, { 240.0, 40.0 }, 18.0, 4.0, 1.0, 2.5, 6.0 },
		{ { 430.0, 305.0 }, { 470.0, 40.0 }, 16.0, 4.0, 2.0, 3.0, 6.5 },
		{ { -60.0, 185.0 }, { 595.0, 160.0 }, 14.0, 6.0, 0.5, 3.5, 3.5 },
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
	// Ponds (map metres): one by each of the village's homesteads, where the earth for their mounds was dug, and by
	// two of the farms.
	Ponds = { FVector3d(150.0, 1222.0, 14.0), FVector3d(232.0, 1338.0, 12.0), FVector3d(348.0, 1196.0, 11.0), FVector3d(440.0, 1425.0, 9.0),
		FVector3d(1250.0, 1050.0, 10.0) };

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

	// The road bridges: each deck reaches past the banks, its ramps beyond that.
	Bridges.Reset();
	auto AddBridge = [this](const TCHAR* Name, bool bAlongY, double Cross, double RiverCenter, double RiverHalf, double DeckReach, double RampLength, float DeckHeight, float Width, bool bTraffic)
	{
		FBridge& Added = Bridges.AddDefaulted_GetRef();
		Added.Name = Name;
		Added.bAlongY = bAlongY;
		Added.Cross = Cross;
		Added.DeckStart = RiverCenter - RiverHalf - DeckReach;
		Added.DeckEnd = RiverCenter + RiverHalf + DeckReach;
		Added.RampStart = Added.DeckStart - RampLength;
		Added.RampEnd = Added.DeckEnd + RampLength;
		Added.DeckHeight = DeckHeight;
		Added.Width = Width;
		Added.bTraffic = bTraffic;
	};
	// The Big Bridge carries the highway over the lower river, wide and marked.
	{
		constexpr double Y = 560.0;
		const double T = LowerRiverT(Y);
		AddBridge(TEXT("Big Bridge"), false, Y, LowerRiverCenter(T), LowerRiverHalfWidth(T), 15.0, 50.0, 600.f, 1400.f, true);
	}
	// The North Bridge takes the village's local road over the Jamuna to Old Town, a narrow deck.
	{
		constexpr double Y = 1180.0;
		const double Inside = FMath::Clamp((MapSize - Y) / (MapSize - JunctionY), 0.0, 1.0);
		AddBridge(TEXT("North Bridge"), false, Y, JunctionX + 25.0 * FMath::Sin(2.0 * PI * Inside), 28.0, 12.0, 42.0, 560.f, 800.f, false);
	}
	// The Padma Bridge joins the cantonment to the brick fields, running north over the Padma.
	{
		constexpr double X = 330.0;
		const double Inside = FMath::Clamp(X / JunctionX, 0.0, 1.0);
		AddBridge(TEXT("Padma Bridge"), true, X, JunctionY + 15.0 * FMath::Sin(2.0 * PI * Inside), 22.0, 12.0, 42.0, 520.f, 800.f, false);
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
	const FBridge& Big = Bridges[0];
	const FBridge& North = Bridges[1];
	const FBridge& Padma = Bridges[2];

	// One highway, the trunk road the evacuation took: from the Padma Bridge past the brick fields, over the Big Bridge
	// and along the coast to the port. Everything else is as the delta builds it: narrow tarred local roads between the
	// places, narrower streets in Old Town, earth tracks to the farms, ghats and yards. Every place lies on a road, and
	// every road finishes at something: another road, a bridge, a gate or a yard. Each meets a bridge square to it, the
	// last stretch straight along the deck. A road that ends on another is narrower than it, so it gives way there.
	//   The highway, west of the river: the Padma Bridge south past the brick fields to the Big Bridge.
	AddRoad({ Padma.At(Padma.RampStart), { 330.0, 600.0 }, { 360.0, 568.0 }, { 410.0, 553.0 }, { 450.0, 550.0 }, { 500.0, 560.0 }, Big.At(Big.RampStart) }, 8.0, EKind::Highway);
	//   East of it: past the bridge market and the ship-breaking yard's turning, in at the port's west gate.
	AddRoad({ Big.At(Big.RampEnd), Big.At(Big.RampEnd + 16.0), { 800.0, 568.0 }, { 845.0, 580.0 }, { 930.0, 576.0 }, { 1010.0, 562.0 }, { 1090.0, 538.0 }, { 1150.0, 500.0 },
		{ 1180.0, 466.0 }, { 1182.0, 433.0 } }, 8.0, EKind::Highway).End.Kind = EEnd::Pad;
	//   Old Town's main street, square off the highway and through the town, on north past the clinic and the tea
	//   factory's front to the forecourt of the manor on its hill.
	AddRoad({ { 845.0, 580.0 }, { 846.0, 598.0 }, { 872.0, 618.0 }, { 898.0, 642.0 }, { 906.0, 675.0 }, { 906.0, 759.0 }, { 906.0, 843.0 }, { 915.0, 880.0 }, { 945.0, 960.0 },
		{ 975.0, 1050.0 }, { 990.0, 1110.0 }, { 1008.0, 1165.0 }, { 1028.0, 1205.0 }, { 1050.0, 1226.0 }, { 1080.0, 1234.0 }, { 1088.0, 1262.0 }, { 1084.0, 1294.0 } }, 6.0,
		EKind::Local).End.Kind = EEnd::Pad;
	//   Old Town's cross street: from the launch ghat on the river through the town, east past the police post and up
	//   the hill to the fort's gate.
	{
		FRoad& Road = AddRoad({ { 712.0, 759.0 }, { 790.0, 759.0 }, { 858.0, 759.0 }, { 906.0, 759.0 }, { 954.0, 759.0 }, { 1002.0, 759.0 }, { 1060.0, 772.0 }, { 1150.0, 792.0 },
			{ 1250.0, 822.0 }, { 1282.0, 850.0 }, { 1296.0, 865.0 }, { 1312.0, 865.0 } }, 5.5, EKind::Local);
		Road.Start.Kind = EEnd::Pad;
		Road.End.Kind = EEnd::Pad;
	}
	//   From below the fort down the ridge's foot, past the fishing hamlet, to the port's east gate.
	AddRoad({ { 1266.0, 836.0 }, { 1338.0, 780.0 }, { 1358.0, 700.0 }, { 1368.0, 620.0 }, { 1345.0, 540.0 }, { 1320.0, 466.0 }, { 1318.0, 433.0 } }, 5.0, EKind::Local).End.Kind = EEnd::Pad;
	//   The village's road east over the North Bridge to Old Town's main street.
	AddRoad({ { 372.0, 1228.0 }, { 450.0, 1210.0 }, { 520.0, 1192.0 }, North.At(North.RampStart - 15.0), North.At(North.RampStart) }, 5.5, EKind::Local);
	AddRoad({ North.At(North.RampEnd), North.At(North.RampEnd + 15.0), { 790.0, 1172.0 }, { 880.0, 1150.0 }, { 990.0, 1110.0 } }, 5.5, EKind::Local);
	//   The village's road south past the cantonment's gates and round onto the Padma Bridge, where the highway begins.
	AddRoad({ { 262.0, 1175.0 }, { 270.0, 1100.0 }, { 330.0, 1040.0 }, { 455.0, 1000.0 }, { 465.0, 880.0 }, { 455.0, 838.0 }, { 425.0, 812.0 }, { 365.0, 804.0 }, { 330.0, 800.0 },
		Padma.At(Padma.RampEnd) }, 5.5, EKind::Local);
	//   Old Town: a ring street round its blocks, from the main street north of the bazaar and back to it at the
	//   town's north-west, and lanes between the blocks.
	AddRoad({ { 914.5, 878.0 }, { 995.0, 872.0 }, { 1002.0, 850.0 }, { 1002.0, 675.0 }, { 810.0, 675.0 }, { 810.0, 843.0 }, { 906.0, 843.0 } }, 5.0, EKind::Street, 9.0);
	AddRoad({ { 810.0, 717.0 }, { 1002.0, 717.0 } }, 4.5, EKind::Street);
	AddRoad({ { 810.0, 801.0 }, { 1002.0, 801.0 } }, 4.5, EKind::Street);
	AddRoad({ { 858.0, 675.0 }, { 858.0, 843.0 } }, 4.0, EKind::Street);
	AddRoad({ { 954.0, 675.0 }, { 954.0, 801.0 } }, 4.0, EKind::Street);
	//   The ship-breaking yard's road off the highway, to its loading apron.
	AddRoad({ { 900.0, 577.0 }, { 896.0, 480.0 }, { 893.0, 414.0 } }, 5.0, EKind::Local).End.Kind = EEnd::Pad;
	//   The cantonment: its avenue in at the east gate to the parade ground, and the road in at the north gate across
	//   it to the motor pool.
	AddRoad({ { 462.0, 918.0 }, { 405.0, 918.0 }, { 252.0, 918.0 } }, 5.0, EKind::Local).End.Kind = EEnd::Pad;
	AddRoad({ { 360.0, 1030.0 }, { 360.0, 998.0 }, { 360.0, 862.0 } }, 4.5, EKind::Local).End.Kind = EEnd::Pad;

	// Earth tracks to the compounds, farms and ghats, each into the yard it serves.
	//   The village's lanes: in from the North Bridge road past the haat to the west para's yard, south to the road
	//   past the cantonment, and up into the north and east paras' yards.
	AddRoad({ { 372.0, 1228.0 }, { 320.0, 1236.0 }, { 262.0, 1240.0 }, { 205.0, 1252.0 }, { 182.0, 1268.0 }, { 172.0, 1282.0 } }, 3.5, EKind::Track);
	AddRoad({ { 262.0, 1240.0 }, { 262.0, 1175.0 } }, 3.5, EKind::Track);
	AddRoad({ { 262.0, 1240.0 }, { 270.0, 1290.0 }, { 288.0, 1338.0 } }, 3.0, EKind::Track);
	AddRoad({ { 352.0, 1231.0 }, { 352.0, 1256.0 } }, 3.0, EKind::Track);
	//   The north-west farm's yard, and from it to the Jamuna ghat's footbridge; over it, up to the tea gardens.
	AddRoad({ { 480.0, 1203.0 }, { 482.0, 1290.0 }, { 470.0, 1372.0 }, { 470.0, 1386.0 } }, 3.5, EKind::Track);
	AddRoad({ { 476.0, 1330.0 }, { 530.0, 1352.0 }, { 578.0, 1418.0 }, { 613.0, 1424.0 } }, 3.0, EKind::Track);
	AddRoad({ { 685.0, 1424.0 }, { 780.0, 1412.0 }, { 880.0, 1378.0 }, { 980.0, 1318.0 }, { 1036.0, 1213.0 } }, 3.5, EKind::Track);
	//   The west farm's yard off the village's road south; from it past the cantonment to the Padma footbridge, and
	//   from the footbridge's far end to the brick fields' track.
	AddRoad({ { 269.0, 1108.0 }, { 190.0, 1066.0 }, { 152.0, 1043.0 }, { 134.0, 1040.0 } }, 3.5, EKind::Track);
	AddRoad({ { 175.0, 1057.0 }, { 160.0, 1010.0 }, { 150.0, 940.0 }, { 145.0, 860.0 }, { 148.0, 790.0 }, { 150.0, 752.0 } }, 3.0, EKind::Track);
	AddRoad({ { 150.0, 688.0 }, { 160.0, 640.0 }, { 200.0, 590.0 }, { 240.0, 545.0 }, { 262.0, 500.0 } }, 3.0, EKind::Track);
	//   The brick fields down to the Sundarbans' forest office.
	AddRoad({ { 346.0, 583.0 }, { 300.0, 540.0 }, { 262.0, 500.0 }, { 252.0, 420.0 }, { 262.0, 330.0 }, { 264.0, 262.0 }, { 258.0, 244.0 } }, 4.0, EKind::Track);
	//   The farm south of the Padma, in at its yard's gap.
	AddRoad({ { 330.0, 612.0 }, { 400.0, 632.0 }, { 444.0, 642.0 } }, 3.5, EKind::Track);
	//   Past the rice mill's front and its drying yard, on down the bank to the footbridge over the lower river; from
	//   its far end over the flats to the ship-breaking yard's apron.
	AddRoad({ { 500.0, 560.0 }, { 512.0, 470.0 }, { 514.0, 420.0 }, { 522.0, 388.0 }, { 545.0, 366.0 }, { 575.0, 355.0 }, { 588.0, 330.0 }, { 589.0, 303.0 } }, 3.5, EKind::Track);
	AddRoad({ { 697.0, 302.0 }, { 740.0, 330.0 }, { 800.0, 372.0 }, { 871.0, 400.0 } }, 3.5, EKind::Track).End.Kind = EEnd::Pad;
	//   East of Old Town: the farm and the crash site in its fields; past the farm by the south-east paddies, a track
	//   joining the fort road to the highway.
	AddRoad({ { 1150.0, 792.0 }, { 1178.0, 880.0 }, { 1205.0, 960.0 }, { 1214.0, 1030.0 } }, 3.5, EKind::Track);
	AddRoad({ { 1180.0, 801.0 }, { 1205.0, 730.0 }, { 1222.0, 690.0 }, { 1190.0, 650.0 }, { 1140.0, 595.0 }, { 1090.0, 538.0 } }, 3.5, EKind::Track);
	//   Into the fishing hamlet between its huts, and the lighthouse out of the port's east gate.
	AddRoad({ { 1368.0, 620.0 }, { 1384.0, 611.0 } }, 3.0, EKind::Track);
	AddRoad({ { 1400.0, 300.0 }, { 1420.0, 230.0 }, { 1438.0, 190.0 } }, 3.0, EKind::Track).Start.Kind = EEnd::Pad;

	FinishRoads();

	// Building ground, levelled (the places in IronveilMapPlaces sit on these), each just big enough for what stands
	// on it.
	Levelled = {
		{ { 255.0, 1255.0 }, { 125.0, 95.0 }, 370.f, 40.0 },
		{ On(Cantonment, { 450.0, 1373.0 }), { 120.0, 85.0 }, 760.f, 35.0 },
		{ On(BrickFields, { 420.0, 900.0 }), { 190.0, 105.0 }, 370.f, 35.0 },
		{ On(BrickFields, { 680.0, 930.0 }), { 40.0, 30.0 }, 375.f, 20.0 },
		{ On(OldTown, { 1201.0, 1240.0 }), { 100.0, 90.0 }, 400.f, 30.0 },
		// The fort's ground reaches out past its gate for the forecourt the road ends on.
		{ On(Fort, { 1572.0, 1250.0 }), { 80.0, 62.0 }, NaturalLevel, 40.0 },
		{ On(Coast, { 1535.0, 400.0 }), { 150.0, 160.0 }, 300.f, 30.0 },
		{ On(TeaGardens, { 1420.0, 1672.0 }), { 42.0, 32.0 }, NaturalLevel, 25.0 },
		{ On(TeaGardens, { 1452.0, 1742.0 }), { 24.0, 28.0 }, NaturalLevel, 20.0 },
		{ On(Sundarbans, { 420.0, 560.0 }), { 14.0, 12.0 }, 160.f, 12.0 },
		// The compounds (IronveilMapCompounds), the farmyards and landings trodden bare.
		{ { 845.0, 605.0 }, { 34.0, 22.0 }, NaturalLevel, 18.0 },
		{ { 470.0, 1395.0 }, { 26.0, 22.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 122.0, 1040.0 }, { 24.0, 20.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 455.0, 642.0 }, { 24.0, 20.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 548.0, 395.0 }, { 30.0, 24.0 }, NaturalLevel, 16.0, 0.45f },
		{ { 1214.0, 1042.0 }, { 26.0, 22.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 1222.0, 662.0 }, { 24.0, 20.0 }, NaturalLevel, 16.0, 0.5f },
		{ { 1408.0, 612.0 }, { 28.0, 18.0 }, NaturalLevel, 14.0, 0.35f },
		{ { 975.0, 990.0 }, { 22.0, 18.0 }, NaturalLevel, 14.0 },
		{ { 1070.0, 795.0 }, { 18.0, 15.0 }, NaturalLevel, 12.0 },
		{ { 700.0, 759.0 }, { 14.0, 12.0 }, NaturalLevel, 12.0, 0.4f },
		{ { 893.0, 400.0 }, { 24.0, 16.0 }, NaturalLevel, 12.0 },
		{ { 962.0, 628.0 }, { 34.0, 24.0 }, NaturalLevel, 14.0 },
	};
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
			End.JoinHalfWidth = Other.Width * 0.5;
			End.JoinSine = FMath::Max(FMath::Abs(FVector2D::CrossProduct(Inward, NearestDirection)), 0.5);
		}
	}
	int32 Ends[5] = {};
	for (const FRoad& Road : Roads)
	{
		++Ends[static_cast<int32>(Road.Start.Kind)];
		++Ends[static_cast<int32>(Road.End.Kind)];
	}
	UE_LOG(LogIronveilContent, Display, TEXT("Roads: %d, their ends %d at junctions, %d running on, %d at bridges, %d at yards and gates, %d rounded off."), Roads.Num(),
		Ends[static_cast<int32>(EEnd::Join)], Ends[static_cast<int32>(EEnd::Continue)], Ends[static_cast<int32>(EEnd::Bridge)], Ends[static_cast<int32>(EEnd::Pad)],
		Ends[static_cast<int32>(EEnd::Cap)]);
}

void FIronveilMapGeography::MatchJunctionHeights()
{
	TArray<int32> ByRank;
	ByRank.SetNum(Roads.Num());
	TArray<FBox2D> Bounds;
	for (int32 Index = 0; Index < Roads.Num(); ++Index)
	{
		ByRank[Roads[Index].Rank] = Index;
		Bounds.Add(FBox2D(Roads[Index].Points).ExpandBy(Roads[Index].Width));
	}
	constexpr double BlendLength = 25.0;
	struct FContact
	{
		double Along;
		float Height;
	};
	for (int32 Order = 1; Order < ByRank.Num(); ++Order)
	{
		FRoad& Road = Roads[ByRank[Order]];
		TArray<double> Along;
		Along.Add(0.0);
		for (int32 Index = 1; Index < Road.Points.Num(); ++Index)
		{
			Along.Add(Along.Last() + FVector2D::Distance(Road.Points[Index - 1], Road.Points[Index]));
		}
		// Every point of this road on a road of higher rank, and that road's height there.
		TArray<FContact> Contacts;
		for (int32 Index = 0; Index < Road.Points.Num(); ++Index)
		{
			const FVector2D& P = Road.Points[Index];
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
					if (Distance <= Other.Width * 0.5 + 0.5 && Distance < Best)
					{
						Best = Distance;
						Target = FMath::Lerp(Other.Heights[Segment], Other.Heights[Segment + 1], static_cast<float>(T));
					}
				}
			}
			if (Best < TNumericLimits<double>::Max())
			{
				Contacts.Add({ Along[Index], Target });
			}
		}
		if (Contacts.IsEmpty())
		{
			continue;
		}
		for (int32 Index = 0; Index < Road.Points.Num(); ++Index)
		{
			const FContact* Closest = &Contacts[0];
			for (const FContact& Contact : Contacts)
			{
				if (FMath::Abs(Along[Index] - Contact.Along) < FMath::Abs(Along[Index] - Closest->Along))
				{
					Closest = &Contact;
				}
			}
			const double Weight = 1.0 - SmoothStep(0.0, BlendLength, FMath::Abs(Along[Index] - Closest->Along));
			Road.Heights[Index] = FMath::Lerp(Road.Heights[Index], Closest->Height, static_cast<float>(Weight));
		}
	}
}

double FIronveilMapGeography::ReliefWeight(const FVector2D& P, double PlaceReach) const
{
	// Full in the open country; nothing on the places' level ground, the river and channel banks, the coast, the
	// swamp and the paddy fields, which stay flat as the delta is.
	double Weight = 1.0;
	for (const FLevelledArea& Area : Levelled)
	{
		const double DX = FMath::Max(FMath::Abs(P.X - Area.Center.X) - Area.HalfSize.X, 0.0);
		const double DY = FMath::Max(FMath::Abs(P.Y - Area.Center.Y) - Area.HalfSize.Y, 0.0);
		Weight *= SmoothStep(Area.Feather * 0.5, Area.Feather + PlaceReach, FMath::Sqrt(DX * DX + DY * DY));
	}
	Weight *= SmoothStep(20.0, 150.0, RiverDistance(P));
	Weight *= SmoothStep(40.0, 230.0, -SeaDistance(P));
	Weight *= 1.0 - RectangleWeight(P, SwampCenter, SwampHalfSize, 80.0);
	for (const FPaddy& Field : PaddyFields)
	{
		Weight *= 1.0 - RectangleWeight(P, (Field.Min + Field.Max) * 0.5, (Field.Max - Field.Min) * 0.5, 45.0);
	}
	for (const FVector3d& Pond : Ponds)
	{
		Weight *= SmoothStep(Pond.Z, Pond.Z + 45.0, FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)));
	}
	return Weight;
}

float FIronveilMapGeography::RawHeight(const FVector2D& P) const
{
	const double X = P.X;
	const double Y = P.Y;
	double Height = 300.0 + 260.0 * (Fbm(X / 260.0, Y / 260.0, 4, 1) - 0.5) + 120.0 * FMath::Clamp(Y / MapSize, 0.0, 1.0);

	// Rolling country: broad swells and hollows 300-400 m across (about 8 m either way), smaller rises on them and
	// a little unevenness underfoot, faded out round the places and the water.
	const double Relief = ReliefWeight(P, 110.0);
	if (Relief > 0.0)
	{
		double Rolling = 1600.0 * (Fbm(X / 360.0, Y / 360.0, 3, 21) - 0.5) + 420.0 * (Fbm(X / 115.0, Y / 115.0, 3, 22) - 0.5)
			+ 70.0 * (Fbm(X / 30.0, Y / 30.0, 2, 23) - 0.5);
		// Hollows stay shallow (the land under them is low already), the swells keep their full height.
		if (Rolling < 0.0)
		{
			Rolling *= 0.45;
		}
		Height += Relief * Rolling;
	}
	const double HillWeight = ReliefWeight(P, 40.0);
	if (HillWeight > 0.0)
	{
		for (const FHill& Hill : CountryHills)
		{
			const double Distance = FVector2D::Distance(P, Hill.Center) / Hill.Radius;
			if (Distance < 1.0)
			{
				Height += HillWeight * Hill.Height * (0.5 + 0.5 * FMath::Cos(PI * Distance)) * (0.8 + 0.4 * Fbm(X / 60.0, Y / 60.0, 2, 24));
			}
		}
	}

	// The Sundarbans lie just above the water.
	const double Swamp = RectangleWeight(P, SwampCenter, SwampHalfSize, 60.0);
	Height = FMath::Lerp(Height, 70.0 + 60.0 * (Fbm(X / 90.0, Y / 90.0, 3, 2) - 0.5), Swamp);

	for (const FHill& Hill : TeaHills)
	{
		const double Distance = FVector2D::Distance(P, Hill.Center) / Hill.Radius;
		if (Distance < 1.0)
		{
			Height += Hill.Height * (0.5 + 0.5 * FMath::Cos(PI * Distance)) * (0.85 + 0.3 * Fbm(X / 70.0, Y / 70.0, 2, 3));
		}
	}
	for (const FHill& Hill : StandingHills)
	{
		const double Distance = FVector2D::Distance(P, Hill.Center) / Hill.Radius;
		if (Distance < 1.0)
		{
			Height += Hill.Height * (0.5 + 0.5 * FMath::Cos(PI * Distance));
		}
	}

	// Low forested hills along the north, west (north of the Sundarbans) and east (north of the sea) edges, rising
	// further past the playable square.
	const double North = MapSize - Y;
	const double West = X;
	const double East = MapSize - X;
	const double Ridge = FMath::Max3(
		SmoothStep(70.0, -30.0, North),
		SmoothStep(70.0, -30.0, West) * SmoothStep(420.0, 520.0, Y),
		SmoothStep(70.0, -30.0, East) * SmoothStep(640.0, 740.0, Y)) * ReliefWeight(P, 0.0);
	if (Ridge > 0.0)
	{
		const double Beyond = FMath::Max3(-North, -West * SmoothStep(420.0, 520.0, Y), -East * SmoothStep(640.0, 740.0, Y));
		Height += Ridge * (2000.0 + 1800.0 * Fbm(X / 140.0, Y / 140.0, 3, 4)) + FMath::Clamp(Beyond, 0.0, 500.0) * 9.0;
	}

	// Dry land everywhere the rivers, ponds and sea are not cut in later: no puddles in the hollows.
	return static_cast<float>(FMath::Max(Height, 60.0));
}

float FIronveilMapGeography::NaturalHeight(const FVector2D& P) const
{
	double Height = RawHeight(P);
	for (const FLevelledArea& Area : Levelled)
	{
		const double Weight = RectangleWeight(P, Area.Center, Area.HalfSize, Area.Feather);
		if (Weight > 0.0)
		{
			Height = FMath::Lerp(Height, static_cast<double>(Area.Height), Weight);
		}
	}
	return static_cast<float>(Height);
}

void FIronveilMapGeography::BuildHeights()
{
	// Areas levelled at the land's own height take it from where they stand.
	for (FLevelledArea& Area : Levelled)
	{
		if (Area.Height == NaturalLevel)
		{
			Area.Height = RawHeight(Area.Center);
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
	for (FRoad& Road : Roads)
	{
		TArray<float> Raw;
		for (const FVector2D& Point : Road.Points)
		{
			Raw.Add(HeightAt(Point));
		}
		Road.Heights.SetNum(Raw.Num());
		for (int32 Index = 0; Index < Raw.Num(); ++Index)
		{
			float Sum = 0.f;
			int32 Count = 0;
			for (int32 Offset = -4; Offset <= 4; ++Offset)
			{
				if (Raw.IsValidIndex(Index + Offset))
				{
					Sum += Raw[Index + Offset];
					++Count;
				}
			}
			Road.Heights[Index] = Sum / Count;
		}
	}
	MatchJunctionHeights();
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
			RoadIndex.Add(Segment, Road.Width * 0.5 + 12.0);
		}
	}

	ParallelFor(GridPoints, [this](int32 IY)
	{
		for (int32 IX = 0; IX < GridPoints; ++IX)
		{
			const FVector2D P(-Margin + IX * GridSpacing, -Margin + IY * GridSpacing);
			float& Height = Heights[IY * GridPoints + IX];

			double EdgeDistance = 0.0;
			double T = 0.0;
			if (const FSegmentIndex::FSegment* Road = RoadIndex.Nearest(P, EdgeDistance, T))
			{
				const float Surface = FMath::Lerp(Road->HeightA, Road->HeightB, static_cast<float>(T)) - 4.f;
				const double Blend = SmoothStep(2.0, 9.0, EdgeDistance);
				Height = static_cast<float>(FMath::Lerp(static_cast<double>(Surface), static_cast<double>(Height), Blend));
			}

			// Rivers and channels: a flat bed with banks, cut below whatever the land was.
			if (const FSegmentIndex::FSegment* Water = WaterIndex.Nearest(P, EdgeDistance, T))
			{
				const FVector2D& Bed = WaterwayBeds[Water->Owner];
				const double Profile = FMath::Lerp(static_cast<double>(Bed.X), static_cast<double>(Height), SmoothStep(0.0, Bed.Y, EdgeDistance));
				Height = FMath::Min(Height, static_cast<float>(Profile));
			}
			for (const FVector3d& Pond : Ponds)
			{
				const double Edge = FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z;
				if (Edge < 6.0)
				{
					Height = FMath::Min(Height, static_cast<float>(FMath::Lerp(-90.0, static_cast<double>(Height), SmoothStep(-1.0, 6.0, Edge))));
				}
			}

			// The coast: beaches shelving into knee-deep water for 30 m, then dropping away (the barrier stops players).
			const double Sea = SeaDistance(P);
			const bool bQuay = IsQuay(P);
			const bool bTidalFlat = P.X > 700.0 && P.X < 1075.0;
			const bool bMangrove = P.X < 600.0;
			if (Sea > 0.0)
			{
				double Bed = Sea < 30.0 ? FMath::Lerp(-8.0, -46.0, Sea / 30.0) : (Sea < 60.0 ? FMath::Lerp(-46.0, -420.0, (Sea - 30.0) / 30.0) : -420.0 - FMath::Min((Sea - 60.0) * 3.0, 380.0));
				if (bQuay)
				{
					Bed = -420.0;
				}
				Height = FMath::Min(Height, static_cast<float>(Bed));
			}
			else if (!bQuay)
			{
				const double Reach = bTidalFlat ? 160.0 : (bMangrove ? 90.0 : 70.0);
				if (-Sea < Reach)
				{
					const double ShoreHeight = bTidalFlat ? 10.0 : (bMangrove ? 20.0 : 35.0);
					const double Target = FMath::Lerp(ShoreHeight, static_cast<double>(Height), SmoothStep(0.0, Reach, -Sea));
					Height = FMath::Min(Height, static_cast<float>(Target));
				}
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
			double Dirt = SmoothStep(0.18, 0.4, Slope);
			double Sand = 0.0;
			double Mud = 0.0;
			double Field = 0.0;

			const double Sea = SeaDistance(P);
			if (P.X < 600.0)
			{
				Mud = FMath::Max(Mud, SmoothStep(-90.0, -25.0, Sea));
			}
			else if (P.X > 700.0 && P.X < 1075.0)
			{
				Mud = FMath::Max(Mud, SmoothStep(-170.0, -60.0, Sea));
				Sand = FMath::Max(Sand, SmoothStep(-60.0, -10.0, Sea) * 0.6);
			}
			else
			{
				Sand = FMath::Max(Sand, SmoothStep(-55.0, -22.0, Sea));
			}

			double RiverEdge = 0.0;
			double T = 0.0;
			if (WaterIndex.Nearest(P, RiverEdge, T))
			{
				Mud = FMath::Max(Mud, 1.0 - SmoothStep(3.0, 12.0, RiverEdge));
			}
			for (const FVector3d& Pond : Ponds)
			{
				Mud = FMath::Max(Mud, 1.0 - SmoothStep(1.0, 5.0, FVector2D::Distance(P, FVector2D(Pond.X, Pond.Y)) - Pond.Z));
			}
			if (Height < -20.f && Sea <= 0.0)
			{
				Mud = 1.0;
			}
			Mud = FMath::Max(Mud, RectangleWeight(P, SwampCenter, SwampHalfSize - FVector2D(10.0), 40.0) * 0.75);

			if (IsPaddy(P))
			{
				Field = 1.0 - SmoothStep(4.0, 9.0, -RiverEdge);
			}

			// Worn ground where people work and walk: the brick fields' working yard and the compounds' yards. The
			// cantonment and the fort keep their grass.
			using namespace IronveilMapLayout;
			Dirt = FMath::Max(Dirt, RectangleWeight(P, On(BrickFields, { 455.0, 905.0 }), FVector2D(150.0, 72.0), 22.0) * 0.8);
			for (const FLevelledArea& Area : Levelled)
			{
				if (Area.Worn > 0.f)
				{
					Dirt = FMath::Max(Dirt, RectangleWeight(P, Area.Center, Area.HalfSize * 0.7, 6.0) * Area.Worn);
				}
			}
			double RoadEdge = 0.0;
			if (RoadIndex.Nearest(P, RoadEdge, T))
			{
				Dirt = FMath::Max(Dirt, 1.0 - SmoothStep(0.5, 3.5, RoadEdge));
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
	return FVector(World.X, World.Y, MapHeightAt(Metres) + Lift);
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

FLinearColor FIronveilMapGeography::GroundWeights(const FVector2D& Design) const
{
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
	TArray<FVector2D> Shore;
	// Along the south from the west edge to the corner, then up the east side.
	for (double X = -Margin * 0.2; X <= EastShoreX(SouthShoreY(MapSize - 50.0)) + 1.0; X += 10.0)
	{
		Shore.Add(FVector2D(X, SouthShoreY(X)));
	}
	for (double Y = SouthShoreY(MapSize - 50.0) + 10.0; Y <= 660.0; Y += 10.0)
	{
		Shore.Add(FVector2D(EastShoreX(Y), Y));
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
	const double MetresPerPixel = FIronveilMapGeography::MapSize / Size;
	auto PixelToMetres = [&](double PX, double PY) { return FVector2D(PX * MetresPerPixel, FIronveilMapGeography::MapSize - PY * MetresPerPixel); };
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
			const int32 MinX = FMath::FloorToInt(FMath::Min(A.X, B.X) / MetresPerPixel) - 6;
			const int32 MaxX = FMath::CeilToInt(FMath::Max(A.X, B.X) / MetresPerPixel) + 6;
			const int32 MinY = FMath::FloorToInt((FIronveilMapGeography::MapSize - FMath::Max(A.Y, B.Y)) / MetresPerPixel) - 6;
			const int32 MaxY = FMath::CeilToInt((FIronveilMapGeography::MapSize - FMath::Min(A.Y, B.Y)) / MetresPerPixel) + 6;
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
		const int32 MinX = FMath::FloorToInt((Rect.Center.X - Radius) / MetresPerPixel);
		const int32 MaxX = FMath::CeilToInt((Rect.Center.X + Radius) / MetresPerPixel);
		const int32 MinY = FMath::FloorToInt((FIronveilMapGeography::MapSize - Rect.Center.Y - Radius) / MetresPerPixel);
		const int32 MaxY = FMath::CeilToInt((FIronveilMapGeography::MapSize - Rect.Center.Y + Radius) / MetresPerPixel);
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
		const int32 CX = FMath::RoundToInt(Dot.Center.X / MetresPerPixel);
		const int32 CY = FMath::RoundToInt((FIronveilMapGeography::MapSize - Dot.Center.Y) / MetresPerPixel);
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
