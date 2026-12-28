#include "IronveilMapBunker.h"

#include "IronveilBunkerModel.h"
#include "IronveilEditorAssets.h"

// The land an aircraft bunker lies in: its hill joined to it, even ground under apron and strip, and what all of it is made of.
namespace IronveilMapBunkerDetail
{
	using namespace IronveilMapBunker;
	using FGeo = FIronveilMapGeography;

	/** Of a wavering edge, from -1 to 1: Across metres from one bend to the next. */
	double Waver(const FVector2D& P, double Across) { return FMath::PerlinNoise2D(P / Across); }

	double BoxGap(const FVector2D& P, const FBox2D& Box)
	{
		const FVector2D Past = (P - Box.GetCenter()).GetAbs() - Box.GetExtent();
		return FVector2D(FMath::Max(Past.X, 0.0), FMath::Max(Past.Y, 0.0)).Size() + FMath::Min(Past.GetMax(), 0.0);
	}

	double LineGap(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Along = B - A;
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, Along) / FMath::Max(Along.SizeSquared(), UE_DOUBLE_SMALL_NUMBER), 0.0, 1.0);
		return FVector2D::Distance(P, A + Along * T);
	}

	/** Everything the bunker does to the land lies in here (m, the bunker's space). */
	const FBox2D Reach(FVector2D(-75.0, -85.0), FVector2D(450.0, 85.0));

	/** Where the strip ends (m). */
	constexpr double StripEnds = IronveilDeparture::StripEnd / 100.0;

	/**
	 * The edge of what is paved before the hall, once round it: apron, waiting side and strip as Tools/BuildBunker.py lays them
	 * (APRON, WAITING, STRIP_HALF), with the 45 cm under washed-on earth along their rim. The strip's last slabs, 5 m each, have
	 * cracked and lost their corners.
	 */
	const FVector2D Paving[] = { { -2.3, 17.95 }, { 4.85, 18.92 }, { 12.0, 23.7 }, { 14.0, 24.75 }, { 15.55, 24.66 }, { 15.55, 52.45 }, { 45.45, 52.45 }, { 45.45, 20.36 }, { 53.0, 18.25 }, { 66.0, 13.85 },
		{ 75.0, StripHalf }, { StripEnds - 3.8, StripHalf }, { StripEnds - 5.0, 10.3 }, { StripEnds - 5.0, 7.5 }, { StripEnds - 1.2, 7.5 }, { StripEnds, 6.1 }, { StripEnds, 2.5 }, { StripEnds - 2.3, 2.5 }, { StripEnds - 1.4, 0.3 }, { StripEnds - 2.9, -2.5 },
		{ StripEnds, -2.5 }, { StripEnds, -6.8 }, { StripEnds - 0.7, -7.5 }, { StripEnds - 3.2, -7.5 }, { StripEnds - 4.1, -9.9 }, { StripEnds - 7.4, -StripHalf }, { 75.0, -StripHalf }, { 66.0, -13.85 }, { 53.0, -18.25 }, { 43.0, -21.05 },
		{ 30.0, -23.85 }, { 14.0, -24.75 }, { 12.0, -23.7 }, { 4.85, -18.92 }, { -2.3, -17.95 } };

	/** How far a point lies outside the paving (m, below 0 on it). */
	double PavingGap(const FVector2D& At)
	{
		double Nearest = UE_DOUBLE_BIG_NUMBER;
		bool bOn = false;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Paving); ++Index)
		{
			const FVector2D& A = Paving[Index];
			const FVector2D& B = Paving[(Index + 1) % UE_ARRAY_COUNT(Paving)];
			Nearest = FMath::Min(Nearest, LineGap(At, A, B));
			if ((A.Y > At.Y) != (B.Y > At.Y) && At.X < A.X + (At.Y - A.Y) / (B.Y - A.Y) * (B.X - A.X))
			{
				bOn = !bOn;
			}
		}
		return bOn ? -Nearest : Nearest;
	}

	/** The aircraft leaves the strip some way before its end and is over the tallest wood so far past it (m). */
	constexpr double ClimbsTo = 150.0;

	/** Before the cutting that leads to the hall's back way: even ground to step out on. */
	const FBox2D BackYard(FVector2D(-62.0, -6.5), FVector2D(-48.0, -1.5));

	/** The hill's turf as a height over the plan, and its rims. */
	class FHill
	{
	public:
		struct FSpot
		{
			/** Over the bunker's floor (cm). */
			double Height = -UE_DOUBLE_BIG_NUMBER;
			double Dry = 0.0;
			double Earth = 0.0;
			double Stony = 0.0;
		};

		bool Read();
		/** The highest turf over or under a point (m, the bunker's space); false where the hill does not reach. */
		bool Find(const FVector2D& At, FSpot& Out) const;
		/** How far the nearest edge of the turf is: its foot under the land, and the walls and the cutting it lies against. */
		double RimGap(const FVector2D& At) const;
		/** Whether any of it lies within so many metres. */
		bool IsNear(const FVector2D& At, double Metres) const { return BoxGap(At, Bounds) < Metres; }

	private:
		static constexpr double CellSize = 2.0;
		static FIntPoint CellOf(const FVector2D& At) { return FIntPoint(FMath::FloorToInt32(At.X / CellSize), FMath::FloorToInt32(At.Y / CellSize)); }
		FVector2D PlaceOf(int32 Corner) const { return FVector2D(Turf.Corners[Corner].Place.X, Turf.Corners[Corner].Place.Y) / 100.0; }

		IronveilBunkerModel::FTurf Turf;
		/** The first corner of each triangle over a cell. */
		TMap<FIntPoint, TArray<int32>> Cells;
		TArray<TPair<FVector2D, FVector2D>> Rims;
		FBox2D Bounds = FBox2D(ForceInit);
	};

	bool FHill::Read()
	{
		if (!IronveilBunkerModel::ReadTurf(Turf))
		{
			return false;
		}
		// Corners in one place are one, whatever else they carry: only then is an edge of two triangles seen to be shared.
		TMap<FIntVector, int32> Places;
		TArray<int32> Welded;
		for (const IronveilBunkerModel::FTurf::FCorner& Corner : Turf.Corners)
		{
			Welded.Add(Places.FindOrAdd(FIntVector(FMath::RoundToInt32(Corner.Place.X), FMath::RoundToInt32(Corner.Place.Y), FMath::RoundToInt32(Corner.Place.Z)), Places.Num()));
		}
		TMap<FIntPoint, int32> Sides;
		auto SideOf = [&Welded](int32 A, int32 B) { return FIntPoint(FMath::Min(Welded[A], Welded[B]), FMath::Max(Welded[A], Welded[B])); };
		for (int32 First = 0; First < Turf.Triangles.Num(); First += 3)
		{
			FBox2D Over(ForceInit);
			for (int32 Side = 0; Side < 3; ++Side)
			{
				const int32 A = Turf.Triangles[First + Side];
				Over += PlaceOf(A);
				++Sides.FindOrAdd(SideOf(A, Turf.Triangles[First + (Side + 1) % 3]), 0);
			}
			Bounds += Over;
			const FIntPoint Min = CellOf(Over.Min);
			const FIntPoint Max = CellOf(Over.Max);
			for (int32 X = Min.X; X <= Max.X; ++X)
			{
				for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
				{
					Cells.FindOrAdd(FIntPoint(X, Y)).Add(First);
				}
			}
		}
		for (int32 First = 0; First < Turf.Triangles.Num(); First += 3)
		{
			for (int32 Side = 0; Side < 3; ++Side)
			{
				const int32 A = Turf.Triangles[First + Side];
				const int32 B = Turf.Triangles[First + (Side + 1) % 3];
				if (Sides[SideOf(A, B)] == 1)
				{
					Rims.Emplace(PlaceOf(A), PlaceOf(B));
				}
			}
		}
		return true;
	}

	bool FHill::Find(const FVector2D& At, FSpot& Out) const
	{
		bool bFound = false;
		const TArray<int32>* const Here = Cells.Find(CellOf(At));
		for (int32 Index = 0; Here && Index < Here->Num(); ++Index)
		{
			const int32* const Corners = &Turf.Triangles[(*Here)[Index]];
			const FVector2D A = PlaceOf(Corners[0]);
			const FVector2D AB = PlaceOf(Corners[1]) - A;
			const FVector2D AC = PlaceOf(Corners[2]) - A;
			const double Area = FVector2D::CrossProduct(AB, AC);
			if (FMath::Abs(Area) < 1.0e-6)
			{
				continue;
			}
			const double B = FVector2D::CrossProduct(At - A, AC) / Area;
			const double C = FVector2D::CrossProduct(AB, At - A) / Area;
			constexpr double Slack = -1.0e-6;
			if (B < Slack || C < Slack || B + C > 1.0 - Slack)
			{
				continue;
			}
			auto Between = [&](auto Value) { return Value(Turf.Corners[Corners[0]]) * (1.0 - B - C) + Value(Turf.Corners[Corners[1]]) * B + Value(Turf.Corners[Corners[2]]) * C; };
			using FCorner = IronveilBunkerModel::FTurf::FCorner;
			const double Height = Between([](const FCorner& Corner) { return double(Corner.Place.Z); });
			if (Height > Out.Height)
			{
				Out = { Height, Between([](const FCorner& Corner) { return double(Corner.Dry); }), Between([](const FCorner& Corner) { return double(Corner.Earth); }), Between([](const FCorner& Corner) { return double(Corner.Stony); }) };
				bFound = true;
			}
		}
		return bFound;
	}

	double FHill::RimGap(const FVector2D& At) const
	{
		double Nearest = UE_DOUBLE_BIG_NUMBER;
		for (const TPair<FVector2D, FVector2D>& Rim : Rims)
		{
			Nearest = FMath::Min(Nearest, LineGap(At, Rim.Key, Rim.Value));
		}
		return Nearest;
	}

	/** The land and the bunker in it, for the ground's every question about a point (map metres). Asked from many threads at once. */
	class FGroundwork
	{
	public:
		using FHeightAt = TFunction<double(const FVector2D&)>;

		/** What the ground is made of there, and how much of it (Share) is so whatever the map itself has there. */
		struct FLook
		{
			double Share = 0.0;
			double Earth = 0.0;
			double Stony = 0.0;
			/** 0 green to 1 dead dry; and how rough the grass grows (FFlatGround::Data's X). */
			double Dry = 0.5;
			double Rough = 0.15;
			/** How steep it looks to the light (FFlatGround::Gentle). */
			double Gentle = 1.0;
		};

		FGroundwork(const FSite& InSite, FHill&& InHill, FHeightAt&& InLand) : Site(InSite), Start(InSite.InWorld()), Hill(MoveTemp(InHill)), Land(MoveTemp(InLand)) {}

		double LandAt(const FVector2D& P) const;
		bool OverlayAt(const FVector2D& P, FGeo::FOverlay& Out) const;
		FLook LookAt(const FVector2D& P) const;
		/** Says in the log how the place suits the bunker: a warning for everything about it that does not. Ground is the map's own, before anything is laid. */
		void Judge(const FGeo::FFlatGround& Ground, const FBox2D& Players) const;

	private:
		/** How far under the paving's surface the even ground lies (cm): their edges meet to the eye and never fight for the same depth. */
		static constexpr double Flush = 1.5;
		/** The even ground past the paving, and the least width of the bank from it to the land as it was (m): before the hall, and along the strip. */
		static constexpr double ApronBeach = 2.0;
		static constexpr double ApronBank = 6.5;
		static constexpr double StripBeach = 25.0;
		static constexpr double StripBank = 20.0;
		/** From the one to the other between these (m out of the gate). */
		static constexpr double StripFrom = 50.0;
		static constexpr double StripFull = 85.0;
		/** A bank runs out so far for each metre it cuts or fills. */
		static constexpr double BankRun = 3.5;
		/** How far the hill's foot and the land are rounded into one another (cm): no fold shows where earth was heaped on earth. */
		static constexpr double Rounding = 120.0;
		/** How dry the common sward is (FLook::Dry). */
		static constexpr double Sward = 0.63;

		struct FPoint
		{
			FVector2D At;
			/** How far outside the paving it lies (m). */
			double Gap = 0.0;
			/** The land with even ground under apron and strip, without the hill (cm). */
			double Even = 0.0;
			/** The hill's turf there, how high it lies over that (cm), and how far the two are rounded into one another. */
			bool bHill = false;
			FHill::FSpot Turf;
			double Over = 0.0;
			double Round = 0.0;
		};

		/** False past the bunker's reach. */
		bool Survey(const FVector2D& P, FPoint& Out) const;
		/** The land with earth heaped against the hill's foot wherever it lies lower than that: the foot runs out near the floor's height, and stood there on a bank of its own. */
		double Heaped(const FVector2D& At, double Was, bool bHill) const;
		double PavedAt(const FVector2D& At) const { return Site.Level + Start.GroundAt(At.X * 100.0); }
		/** Whether the bunker itself, or what is paved before it, lies within so many metres. */
		bool IsUnderIt(const FVector2D& At, double Metres) const;
		/** The least the aircraft has under it past the strip's end, while it is seen from the ground (cm): over the bare way kept there, and over the wood past that. */
		FVector2D ClearsBy() const;

		const FSite Site;
		const FIronveilDepartureSite Start;
		const FHill Hill;
		const FHeightAt Land;
	};

	double FGroundwork::Heaped(const FVector2D& At, double Was, bool bHill) const
	{
		// The foot's height under the floor (cm); from how far inside the turf's edge the earth is heaped (m), and out to where at the least.
		constexpr double FootUnder = 20.0;
		constexpr double Inside = 4.0;
		constexpr double Least = 12.0;
		constexpr double RunOut = 6.0;
		const double Short = Site.Level - FootUnder - Was;
		const double Out = FMath::Max(Least, RunOut * Short / 100.0);
		if (Short <= 0.0 || !Hill.IsNear(At, Out))
		{
			return Was;
		}
		const double Gap = Hill.RimGap(At);
		return Was + Short * (1.0 - FMath::SmoothStep(-Inside, Out, bHill ? -Gap : Gap));
	}

	bool FGroundwork::Survey(const FVector2D& P, FPoint& Out) const
	{
		Out.At = Site.ToLocal(P);
		if (!Reach.IsInside(Out.At))
		{
			return false;
		}
		Out.Gap = PavingGap(Out.At);
		Out.bHill = Hill.Find(Out.At, Out.Turf);
		const double Was = Heaped(Out.At, Land(P), Out.bHill);
		const double Floor = PavedAt(Out.At) - Flush;
		const double OnStrip = FMath::SmoothStep(StripFrom, StripFull, Out.At.X);
		const double Beach = FMath::Lerp(ApronBeach, StripBeach, OnStrip);
		auto BankFrom = [Was](double To, double Least) { return FMath::Max(Least, BankRun * FMath::Abs(Was - To) / 100.0); };
		Out.Even = FMath::Lerp(Floor, Was, FMath::SmoothStep(Beach, Beach + BankFrom(Floor, FMath::Lerp(ApronBank, StripBank, OnStrip)), Out.Gap));
		const double Yard = Site.Level - Flush;
		Out.Even = FMath::Lerp(Yard, Out.Even, FMath::SmoothStep(0.0, BankFrom(Yard, 4.0), BoxGap(Out.At, BackYard)));

		if (Out.bHill)
		{
			Out.Over = Site.Level + Out.Turf.Height - Out.Even;
			// None against a wall or the paving, which it would bury, nor where the turf runs out by itself before it goes under.
			if (FMath::Abs(Out.Over) < 2.5 * Rounding)
			{
				Out.Round = Rounding * FMath::SmoothStep(3.0, 9.0, FMath::Min(Hill.RimGap(Out.At), Out.Gap));
			}
		}
		return true;
	}

	double FGroundwork::LandAt(const FVector2D& P) const
	{
		FPoint Point;
		if (!Survey(P, Point))
		{
			return Land(P);
		}
		if (!Point.bHill)
		{
			return Point.Even;
		}
		const double Apart = FMath::Abs(Point.Over);
		return Point.Even + FMath::Max(Point.Over, 0.0) + (Apart < Point.Round ? FMath::Square(Point.Round - Apart) / (4.0 * Point.Round) : 0.0);
	}

	bool FGroundwork::OverlayAt(const FVector2D& P, FGeo::FOverlay& Out) const
	{
		// How far the land goes on close under the hill's turf (cm), and then under its foot as if there were no hill; past that it keeps
		// so far under the floor of hall and passage. Without the first the coarser levels of the hill would show gaps at its foot.
		constexpr double Close = 4.0;
		constexpr double Buried = 200.0;
		constexpr double Cellar = 250.0;
		// And under the paving: at the rim, whose neighbours outside stand higher, less than farther in (cm, m).
		constexpr double UnderRim = 6.0;
		constexpr double UnderPaving = 25.0;
		constexpr double RimWide = 2.2;
		FPoint Point;
		if (!Survey(P, Point))
		{
			return false;
		}
		// The rounded land stands clear of the turf up to where it is within 2 cm of it.
		if (Point.bHill && Point.Over > 0.8 * Point.Round)
		{
			const double Past = Point.Over - 1.5 * Point.Round;
			Out.Top = Point.Even + Point.Over;
			Out.Under = Past < 0.0 ? Out.Top - Close : (Past < Buried ? Point.Even - Close : FMath::Min(Site.Level - Cellar, Point.Even - Close));
			Out.bBare = false;
			return true;
		}
		if (Point.Gap > 0.0)
		{
			return false;
		}
		Out.Top = PavedAt(Point.At);
		Out.Under = Out.Top - (Point.Gap > -RimWide ? UnderRim : UnderPaving);
		Out.bBare = true;
		return true;
	}

	FGroundwork::FLook FGroundwork::LookAt(const FVector2D& P) const
	{
		FLook Look;
		FPoint Point;
		if (!Survey(P, Point))
		{
			return Look;
		}
		// Mown round the apron and wide along the strip, no plot, path or ditch left in it.
		const double OnStrip = FMath::SmoothStep(StripFrom, StripFull, Point.At.X);
		Look.Share = 1.0 - FMath::SmoothStep(FMath::Lerp(2.0, 25.0, OnStrip), FMath::Lerp(10.0, 45.0, OnStrip), Point.Gap + 1.5 * Waver(P, 9.0) + 0.6 * Waver(P, 2.7));
		// As dry as the common sward (IronveilMapSlice's Makeup). Greener than that, hill and strip lay among the meadows as a lawn (2026-12-28).
		Look.Dry = Sward + 0.12 * Waver(P, 23.0);
		if (Point.bHill)
		{
			// Out to 1 to 6 m past its foot, in bays and tongues: at one width all round, its edge in the stubble was a drawn line.
			const double Strays = 130.0 * Waver(P, 7.3) + 60.0 * Waver(P, 2.3);
			const double OnHill = FMath::SmoothStep(-260.0, 10.0, Point.Over + Strays);
			const double Broken = FMath::Clamp(0.85 + 0.6 * Waver(P, 1.7) + 0.4 * Waver(P, 0.6), 0.0, 1.3);
			Look.Share = FMath::Max(Look.Share, OnHill);
			Look.Earth = OnHill * FMath::Min(Point.Turf.Earth * Broken, 1.0);
			Look.Stony = Point.Turf.Stony;
			// The turf's own patches, about the sward's dryness.
			constexpr double PatchesMiddle = 0.48;
			constexpr double PatchesShare = 0.4;
			Look.Dry = FMath::Lerp(Look.Dry, Sward + PatchesShare * (Point.Turf.Dry - PatchesMiddle), OnHill);
			Look.Rough = FMath::Lerp(Look.Rough, 0.2 + 0.3 * Point.Turf.Dry, OnHill);
			// Land and turf take the light alike where the one goes under the other.
			Look.Gentle = FMath::Lerp(1.0, static_cast<double>(IronveilBunkerModel::TurfGentle), FMath::SmoothStep(-300.0, -80.0, Point.Over));
		}
		// Along the paving's edge rain and wheels keep the earth open, under its fringe and a step past it (IronveilMapBunker.cpp's LayFringe).
		const double Washed = 1.0 - FMath::SmoothStep(0.2, 1.3, FMath::Abs(Point.Gap + 0.3) + 0.7 * Waver(P, 3.1) + 0.4 * Waver(P, 1.1));
		Look.Earth = FMath::Max(Look.Earth, 0.62 * Washed);
		// Trodden where all who go in and out the back way pass.
		const double Trodden = 1.0 - FMath::SmoothStep(-1.0, 3.5, BoxGap(Point.At, BackYard) + 1.2 * Waver(P, 2.2) + 0.5 * Waver(P, 0.7));
		Look.Share = FMath::Max(Look.Share, Trodden);
		Look.Earth = FMath::Max(Look.Earth, 0.7 * Trodden);
		return Look;
	}
}

namespace IronveilMapBunkerDetail
{
	bool FGroundwork::IsUnderIt(const FVector2D& At, double Metres) const
	{
		if (!Reach.IsInside(At))
		{
			return false;
		}
		if (PavingGap(At) < Metres)
		{
			return true;
		}
		// Of the hill only what stands out of the land: its foot runs on under it.
		constexpr int32 Around = 12;
		for (int32 Side = 0; Side <= Around && Hill.IsNear(At, Metres); ++Side)
		{
			const FVector2D There = Side == Around ? At : At + FVector2D(Metres, 0.0).GetRotated(Side * 360.0 / Around);
			FHill::FSpot Turf;
			if (Hill.Find(There, Turf) && Site.Level + Turf.Height > Land(Site.ToMap(There)))
			{
				return true;
			}
		}
		return false;
	}

	FVector2D FGroundwork::ClearsBy() const
	{
		constexpr double Step = 0.1;
		constexpr double StripEnd = IronveilDeparture::StripEnd / 100.0;
		FIronveilDeparture Departure;
		Departure.Site = Start;
		FVector2D Least(UE_DOUBLE_BIG_NUMBER, UE_DOUBLE_BIG_NUMBER);
		for (double Seconds = IronveilDropClock::LiftsOff; Seconds < IronveilDropClock::Ends; Seconds += Step)
		{
			const FVector Middle = IronveilDeparture::AircraftAt(Departure, Seconds).Place.GetLocation();
			const FVector2D Map = FIronveilMapGeography::MapFromWorld2D(FVector2D(Middle));
			const double Out = Site.ToLocal(Map).X;
			if (Out > StripEnd)
			{
				double& Over = Out < StripEnd + ClimbsTo ? Least.X : Least.Y;
				Over = FMath::Min(Over, Middle.Z - IronveilDeparture::StandsAt - Land(Map));
			}
		}
		return Least;
	}

	void FGroundwork::Judge(const FGeo::FFlatGround& Ground, const FBox2D& Players) const
	{
		// What earthworks still pass for a place chosen for them (cm): under the paving, round the hill, and in the yard behind it.
		constexpr double MostCut = 350.0;
		constexpr double MostFilled = 350.0;
		constexpr double MostHeaped = 300.0;
		constexpr double MostDug = 250.0;
		// How far a road or a building's pad keeps from it (m), and the players' waiting place from the end of their land.
		constexpr double Apart = 3.0;
		constexpr double FromTheEnd = 6.0;
		// What the aircraft has to have under it (cm): over the bare way past the strip, as it does over level land, and over a wood's tallest trees.
		constexpr double OverLand = 300.0;
		constexpr double OverWood = 1900.0;
		int32 Faults = 0;
		auto Fault = [&](const FString& What)
		{
			++Faults;
			UE_LOG(LogIronveilContent, Warning, TEXT("%s: its place does not suit it: %s."), Site.Name, *What);
		};

		double Cut = 0.0;
		double Filled = 0.0;
		double Heap = 0.0;
		constexpr double Step = 2.5;
		for (double X = Reach.Min.X; X < Reach.Max.X; X += Step)
		{
			for (double Y = Reach.Min.Y; Y < Reach.Max.Y; Y += Step)
			{
				const FVector2D At(X, Y);
				const double Was = Land(Site.ToMap(At));
				if (PavingGap(At) < 0.0)
				{
					Cut = FMath::Max(Cut, Was - PavedAt(At));
					Filled = FMath::Max(Filled, PavedAt(At) - Was);
				}
				else if (Hill.IsNear(At, 0.0) && Hill.RimGap(At) < Step)
				{
					Heap = FMath::Max(Heap, Site.Level - Was);
				}
			}
		}
		const double Dug = Land(Site.ToMap(BackYard.GetCenter())) - Site.Level;
		if (Cut > MostCut || Filled > MostFilled)
		{
			Fault(FString::Printf(TEXT("under its paving %.1f m would be cut and %.1f m filled"), Cut / 100.0, Filled / 100.0));
		}
		if (Heap > MostHeaped)
		{
			Fault(FString::Printf(TEXT("the land lies %.1f m under its floor at the hill's foot"), Heap / 100.0));
		}
		if (Dug > MostDug)
		{
			Fault(FString::Printf(TEXT("the yard behind it would lie %.1f m deep in the land"), Dug / 100.0));
		}

		for (const FGeo::FRoad& Road : Ground.Roads)
		{
			for (int32 Index = 1; Index < Road.Points.Num(); ++Index)
			{
				const FVector2D& From = Road.Points[Index - 1];
				const FVector2D& To = Road.Points[Index];
				const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(From, To) / Step));
				for (int32 Along = 0; Along <= Steps; ++Along)
				{
					const FVector2D On = FMath::Lerp(From, To, double(Along) / Steps);
					if (IsUnderIt(Site.ToLocal(On), Road.Width * 0.5 + Apart))
					{
						Fault(FString::Printf(TEXT("a road runs through it at (%.0f, %.0f)"), On.X, On.Y));
						// Once for a stretch is enough.
						break;
					}
				}
			}
		}
		for (const FGeo::FLevelledArea& Pad : Ground.Levelled)
		{
			const FVector2D Half = Pad.HalfSize;
			for (const FVector2D& Corner : { FVector2D(0.0, 0.0), Half, -Half, FVector2D(Half.X, -Half.Y), FVector2D(-Half.X, Half.Y) })
			{
				if (IsUnderIt(Site.ToLocal(Pad.Center + Corner), Apart))
				{
					Fault(FString::Printf(TEXT("a building stands in it at (%.0f, %.0f)"), Pad.Center.X, Pad.Center.Y));
					break;
				}
			}
		}

		const FBox2D& Waits = IronveilDeparture::WaitingBox;
		bool bRoom = Players.IsInside(Site.ToMap(FVector2D(Site.BarrierAt, 0.0)));
		for (const FVector2D& Corner : { Waits.Min, Waits.Max, FVector2D(Waits.Min.X, Waits.Max.Y), FVector2D(Waits.Max.X, Waits.Min.Y), FVector2D(Waits.Max.X, -Waits.Min.Y) })
		{
			bRoom &= Players.ExpandBy(-FromTheEnd).IsInside(Site.ToMap(Corner / 100.0));
		}
		if (!bRoom)
		{
			Fault(TEXT("the players' land has no room for them before it"));
		}

		const FVector2D Clears = ClearsBy();
		if (Clears.X < OverLand || Clears.Y < OverWood)
		{
			Fault(FString::Printf(TEXT("past the strip the aircraft climbs out only %.0f m over the land, and %.0f m where trees may stand"), Clears.X / 100.0, Clears.Y / 100.0));
		}
		if (Faults == 0)
		{
			UE_LOG(LogIronveilContent, Display, TEXT("%s: its place suits it: %.1f m cut and %.1f m filled under the paving, %.1f m heaped at the hill's foot, %.0f m over the land past the strip and %.0f m over it where trees may stand."),
				Site.Name, Cut / 100.0, Filled / 100.0, Heap / 100.0, Clears.X / 100.0, Clears.Y / 100.0);
		}
	}
}

TConstArrayView<FVector2D> IronveilMapBunker::PavingEdge() { return IronveilMapBunkerDetail::Paving; }

FVector2D IronveilMapBunker::FSite::ToLocal(const FVector2D& Map) const
{
	// World X is map north, world Y map east.
	return FVector2D(Map.Y - Mouth.Y, Map.X - Mouth.X).GetRotated(-Yaw);
}

FVector2D IronveilMapBunker::FSite::ToMap(const FVector2D& Local) const
{
	const FVector2D Away = Local.GetRotated(Yaw);
	return Mouth + FVector2D(Away.Y, Away.X);
}

FIronveilDepartureSite IronveilMapBunker::FSite::InWorld() const
{
	FIronveilDepartureSite Site;
	Site.Place = FVector(FIronveilMapGeography::MapToWorld2D(Mouth), Level);
	Site.Yaw = Yaw;
	Site.Rise = StripRise;
	return Site;
}

double IronveilMapBunker::FlightGap(const FSite& Site, const FVector2D& Map)
{
	const FBox2D Way(FVector2D(IronveilDeparture::ApronEnd / 100.0, -StripHalf), FVector2D(IronveilDeparture::StripEnd / 100.0 + IronveilMapBunkerDetail::ClimbsTo, StripHalf));
	return FMath::Max(IronveilMapBunkerDetail::BoxGap(Site.ToLocal(Map), Way), 0.0);
}

void IronveilMapBunker::Lay(FIronveilMapGeography::FFlatGround& Ground, const FSite& Site, const FBox2D& Players)
{
	using namespace IronveilMapBunkerDetail;
	FHill Hill;
	if (!Hill.Read())
	{
		return;
	}
	FGroundwork::FHeightAt Land = MoveTemp(Ground.Relief);
	if (!Land)
	{
		Land = [Height = double(Ground.Height)](const FVector2D&) { return Height; };
	}
	const TSharedRef<const FGroundwork> Work = MakeShared<FGroundwork>(Site, MoveTemp(Hill), MoveTemp(Land));
	Work->Judge(Ground, Players);
	Ground.Relief = [Work](const FVector2D& P) { return Work->LandAt(P); };
	Ground.Overlay = [Work](const FVector2D& P, FGeo::FOverlay& Out) { return Work->OverlayAt(P, Out); };
	Ground.Settled = [Work](const FVector2D& P) { return Work->LookAt(P).Share; };
	Ground.Gentle = [Work](const FVector2D& P) { return Work->LookAt(P).Gentle; };

	// What the map has laid, grown and dug there gives way as far as the bunker's own ground reaches.
	auto Yield = [&Work](TFunction<double(const FVector2D&)>& Field)
	{
		if (Field)
		{
			Field = [Work, Was = MoveTemp(Field)](const FVector2D& P)
			{
				const double Share = Work->LookAt(P).Share;
				return Share < 1.0 ? (1.0 - Share) * Was(P) : 0.0;
			};
		}
	};
	Yield(Ground.Tall);
	Yield(Ground.Litter);
	Yield(Ground.Crop);
	Yield(Ground.Burnt);
	Yield(Ground.Carve);
	auto Blend = [&Work](TFunction<FLinearColor(const FVector2D&)>& Field, FLinearColor (*Own)(const FGroundwork::FLook&), const FLinearColor& Without)
	{
		Field = [Work, Own, Without, Was = MoveTemp(Field)](const FVector2D& P)
		{
			const FGroundwork::FLook Look = Work->LookAt(P);
			const FLinearColor Mine = Look.Share > 0.0 ? Own(Look) : Without;
			return Look.Share < 1.0 ? FMath::Lerp(Was ? Was(P) : Without, Mine, static_cast<float>(Look.Share)) : Mine;
		};
	};
	Blend(Ground.Weights, [](const FGroundwork::FLook& Look) { return FLinearColor(static_cast<float>(Look.Earth), 0.f, 0.f, 0.f); }, FLinearColor(0.f, 0.f, 0.f, 0.f));
	Blend(Ground.Mix, [](const FGroundwork::FLook& Look) { return FLinearColor(static_cast<float>(Look.Stony * Look.Earth), static_cast<float>(Look.Dry), 0.8f, 0.f); }, FLinearColor(0.f, 0.5f, 0.5f, 0.f));
	Ground.Data = [Work, Was = MoveTemp(Ground.Data)](const FVector2D& P)
	{
		const FGroundwork::FLook Look = Work->LookAt(P);
		const FVector2D Mine(Look.Rough, 0.0);
		return Look.Share < 1.0 ? FMath::Lerp(Was ? Was(P) : FVector2D(0.35, 0.0), Mine, Look.Share) : Mine;
	};
}
