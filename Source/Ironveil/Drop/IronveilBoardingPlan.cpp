#include "Drop/IronveilBoardingPlan.h"

#include "Core/IronveilLog.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilWayAboard.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"

namespace IronveilBoardingPlanDetail
{
	using namespace IronveilWaysAboard;

	/** Setting off early and running slower is allowed down to this share of the full pace, and so little over it for who runs already. */
	constexpr double Slowest = 0.68;
	constexpr double Fastest = 1.03;
	/** Bodies keep this far from each other (cm, middle to middle). A match in which somebody comes closer than Least is worth letting the ramp wait. */
	constexpr double Clear = 75.0;
	constexpr double Least = 62.0;
	/** One by one: so long between two feet on the ramp, less when many go, so that the last of them is there in time. */
	constexpr double GapOnRamp = 0.27;
	constexpr double LeastGap = 0.15;
	constexpr double LastOnRampAt = 10.3;
	/** Nobody sets off in the same instant. */
	const FVector2f Thought(0.05f, 0.45f);
	/** Later on the ramp by one of these, setting off by one of these shares of the time there is, on a way that bows by one of these. */
	constexpr double Waits[] = { 0.0, 0.05, 0.1, 0.15, 0.2, 0.3 };
	/** Last of all: until somebody who is in a jump as it begins has come past and stands. */
	constexpr double LongWaits[] = { 0.45, 0.6, 0.8, 1.0 };
	constexpr double Early[] = { 0.0, 0.35, 0.7, 1.0 };
	const FVector2D Bows(60.0, 170.0);
	/** Where none of that kept clear: finer, and wider. */
	constexpr double EarlyFiner[] = { 0.0, 0.2, 0.5, 0.85, 1.0 };
	constexpr double BowsWider[] = { 0.0, 100.0, -100.0, 230.0, -230.0, 300.0, -300.0 };
	/** A way shorter than this gets a smaller bow, or it would be a jink. */
	constexpr double BowsFrom = 2800.0;
	/** The ramp rises so long after the call, the first of them that serves; the last on it are on its foot so long before. */
	constexpr double RampWaits[] = { IronveilDropClock::RampCloses - IronveilDropClock::BoardingFrom, 12.4, 12.9, 13.2 };
	constexpr double LastBeforeRamp = 1.45;
	/** Whoever ran at somebody this close stops going toward them at once, as their capsules would make them. */
	constexpr double RightInTheWay = 150.0;
	/**
	 * Who is in a jump as it begins cannot stop. If it would take them through somebody it is bent a little to one side
	 * (degrees), or falls shorter, as if they had touched; the least that serves.
	 */
	struct FFlight
	{
		double Turned;
		double Share;
	};
	constexpr FFlight Flights[] = { { 8.0, 1.0 }, { -8.0, 1.0 }, { 16.0, 1.0 }, { -16.0, 1.0 }, { 25.0, 0.9 }, { -25.0, 0.9 }, { 0.0, 0.6 }, { 0.0, 0.3 } };
	constexpr uint8 FlightStops[] = { 3, 1 };

	/** The ways are looked at in steps this long (s), for so long. */
	constexpr double CheckStep = 0.1;
	constexpr int32 CheckCount = 101;
	/** Who has no way yet counts as standing there for so long. */
	constexpr double StandsFor = 1.5;
	/** Another's way counts until so long before they are on the ramp's foot: from there the two files take care of it. */
	constexpr double UntilRamp = 0.7;

	/** Where somebody is over the ground, step by step. */
	using FTrack = TArray<FVector2D, TInlineAllocator<CheckCount>>;

	/** From 0 to 1 for a seat: the first draws of seeds in a row are in a row as well. */
	double GetOwn(int32 Seat, int32 Kind)
	{
		FRandomStream Random(Seat * 7919 + 13 + Kind * 104729);
		Random.GetUnsignedInt();
		Random.GetUnsignedInt();
		return Random.GetFraction();
	}

	double GetThought(int32 Seat)
	{
		FRandomStream Random(Seat * 7919 + 13);
		Random.GetUnsignedInt();
		return Random.FRandRange(Thought.X, Thought.Y);
	}

	/** The nearest two come to each other in the first steps, each going straight from one to the next; no farther than it takes to know that it is Enough or less. */
	double GetNearest(const FTrack& A, const FTrack& B, int32 Steps, double Enough)
	{
		double Nearest = TNumericLimits<double>::Max();
		for (int32 Step = 0; Step < Steps && Nearest > Enough; ++Step)
		{
			const FVector2D Apart = A[Step] - B[Step];
			const FVector2D Moves = A[Step + 1] - B[Step + 1] - Apart;
			const double Share = FMath::Clamp(-(Apart | Moves) / FMath::Max(Moves.SizeSquared(), 1e-9), 0.0, 1.0);
			Nearest = FMath::Min(Nearest, (Apart + Moves * Share).Size());
		}
		return Nearest;
	}

	/** Everybody's plan with the ramp rising at one time. */
	class FPlan
	{
	public:
		FPlan(const FIronveilDeparture& InDeparture, TConstArrayView<FIronveilBoarder> InBoarders, double RampRises);

		FIronveilDeparture Departure;
		TArray<FIronveilBoarder> Boarders;
		/** Everybody is over the ramp's hinge before it rises, and in their seat before it is shut. */
		bool bInTime = true;
		/** The nearest that two come to each other. */
		double Apart = TNumericLimits<double>::Max();

	private:
		FCalled CalledOf(int32 Index) const { return FCalled(Aircraft, Boarders[Index], Departure.Site.Place.Z); }
		void ComeToStands();
		FVector2D HoldBack(int32 Index, const FVector2D& Went) const;
		void GiveSeats();
		void GiveWay(int32 Index, double Soonest, int32 Behind);
		/** The nearest this way comes to all the others. */
		double Check(int32 Index, const FTrack& Mine, double Until, double Enough);
		FTrack Follow(const FIronveilBoarder& Boarder) const;

		FTransform Aircraft;
		double LastOfAll;
		/** What everybody does until they have a way of their own, and their way then. */
		TArray<FTrack> Tracks;
		TArray<double> OnRamp;
		TBitArray<> HasWay;
		/** Who was in the way of the last try. */
		int32 Culprit = INDEX_NONE;
	};

	FPlan::FPlan(const FIronveilDeparture& InDeparture, TConstArrayView<FIronveilBoarder> InBoarders, double RampRises)
		: Departure(InDeparture)
		, Boarders(InBoarders)
		, Aircraft(IronveilDeparture::AircraftOnStand(InDeparture.Site))
		, LastOfAll(RampRises - LastBeforeRamp)
		, HasWay(false, InBoarders.Num())
	{
		Departure.RampCloses = static_cast<float>(IronveilDropClock::BoardingFrom + RampRises);
		OnRamp.SetNumZeroed(Boarders.Num());
		ComeToStands();
		GiveSeats();
		for (const FIronveilBoarder& Boarder : Boarders)
		{
			const double At = Boarder.GetRampSeconds();
			bInTime &= HingeAt(At, Boarder.Seat) <= RampRises && SitsAt(At, Boarder.Seat) <= RampRises + IronveilDropClock::RampShuts + 1e-6;
		}
	}

	/** What is left of somebody's run when somebody stands right in the way. */
	FVector2D FPlan::HoldBack(int32 Index, const FVector2D& Went) const
	{
		const FVector2D From = CalledOf(Index).From;
		FVector2D Left = Went;
		for (int32 Other = 0; Other < Boarders.Num(); ++Other)
		{
			const FVector2D To = CalledOf(Other).From - From;
			const double Far = To.Size();
			const FVector2D Way = To / FMath::Max(Far, 1.0);
			if (Other != Index && Far < RightInTheWay && (Left | Way) > 0.0)
			{
				Left -= Way * (Left | Way);
			}
		}
		return Left;
	}

	/** Who runs at the call comes to a stand, as softly as there is room for. */
	void FPlan::ComeToStands()
	{
		const TArray<FIronveilBoarder> Asked = Boarders;
		auto Take = [this, &Asked](int32 Index, const FVector2D& Went, uint8 Stop)
		{
			// In the steps it is sent in, as everything here: what is checked is what everybody sees.
			const FVector World = Aircraft.TransformVectorNoScale(FVector(Went, 0.0));
			Boarders[Index].Speed = FVector(FMath::RoundToDouble(World.X), FMath::RoundToDouble(World.Y), Asked[Index].Speed.Z);
			Boarders[Index].Stop = Stop;
		};
		auto FindNearest = [this](int32 Index)
		{
			constexpr int32 Moments = 14;
			const FCalled Mine = CalledOf(Index);
			const double Stop = Stops[Boarders[Index].Stop];
			const double Ends = Mine.Lands + Stop;
			double Nearest = TNumericLimits<double>::Max();
			for (int32 Other = 0; Other < Boarders.Num(); ++Other)
			{
				if (Other == Index)
				{
					continue;
				}
				const FCalled Theirs = CalledOf(Other);
				const double TheirStop = Stops[Boarders[Other].Stop];
				for (int32 Moment = 0; Moment <= Moments; ++Moment)
				{
					const double Since = Ends * Moment / Moments;
					Nearest = FMath::Min(Nearest, FVector2D::Distance(Mine.GetAt(Since, Stop), Theirs.GetAt(Since, TheirStop)));
				}
				Nearest = FMath::Min(Nearest, FVector2D::Distance(Mine.GetStand(Stop), Theirs.GetStand(TheirStop)));
			}
			return Nearest;
		};

		// Twice, so that the first of two who ran at each other knows how the second stops as well.
		for (int32 Round = 0; Round < 2; ++Round)
		{
			for (int32 Index = 0; Index < Boarders.Num(); ++Index)
			{
				const FVector2D Went = FCalled(Aircraft, Asked[Index], Departure.Site.Place.Z).Went;
				if (Went.SizeSquared() <= FMath::Square(GoingFrom))
				{
					continue;
				}
				const FVector2D Held = HoldBack(Index, Went);
				FIronveilBoarder Best;
				double BestNearest = -1.0;
				auto Try = [&](const FVector2D& Goes, uint8 Stop)
				{
					Take(Index, Goes, Stop);
					const double Nearest = FindNearest(Index);
					if (BestNearest < 0.0 || Nearest > BestNearest + 1.0)
					{
						BestNearest = Nearest;
						Best = Boarders[Index];
					}
				};
				// The softest stop first, straight on; then with what goes toward somebody taken out of it.
				constexpr int32 Softest = UE_ARRAY_COUNT(Stops) - 1;
				for (int32 Turn = 0; Turn < 2 * Softest - 1 && BestNearest < Clear; ++Turn)
				{
					const bool bHeld = Turn >= Softest;
					Try(bHeld ? Held : Went, static_cast<uint8>(bHeld ? 2 * Softest - 1 - Turn : Softest - Turn));
				}
				const bool bInAir = CalledOf(Index).Lands > 0.0;
				for (int32 Turn = 0; bInAir && Turn < UE_ARRAY_COUNT(Flights) * UE_ARRAY_COUNT(FlightStops) && BestNearest < Clear; ++Turn)
				{
					const FFlight& Flight = Flights[Turn / UE_ARRAY_COUNT(FlightStops)];
					Try(Went.GetRotated(Flight.Turned) * Flight.Share, FlightStops[Turn % UE_ARRAY_COUNT(FlightStops)]);
				}
				Boarders[Index] = Best;
			}
		}

		for (int32 Index = 0; Index < Boarders.Num(); ++Index)
		{
			const FCalled Called = CalledOf(Index);
			FTrack& Track = Tracks.AddDefaulted_GetRef();
			for (int32 Step = 0; Step < CheckCount; ++Step)
			{
				Track.Add(Called.GetAt(Step * CheckStep, Stops[Boarders[Index].Stop]));
			}
		}
	}

	/** Turns on the ramp and seats: the nearer goes first, so that at one pace nobody has to pass another. */
	void FPlan::GiveSeats()
	{
		TArray<int32> Order;
		TArray<double> Far;
		for (int32 Index = 0; Index < Boarders.Num(); ++Index)
		{
			const FCalled Called = CalledOf(Index);
			const FLane Lane(Called.GetStand(Stops[Boarders[Index].Stop]), 1);
			Order.Add(Index);
			Far.Add(Called.Lands + Lane.TimeAt(Run) + Lane.Rest);
		}
		Order.StableSort([&Far](int32 A, int32 B) { return Far[A] < Far[B]; });

		double Free = 0.0;
		int32 Seat = 0;
		for (int32 Turn = 0; Turn < Order.Num(); ++Turn)
		{
			FIronveilBoarder& Boarder = Boarders[Order[Turn]];
			const int32 Behind = Order.Num() - 1 - Turn;
			const FCalled Called = CalledOf(Order[Turn]);
			const double Stop = Stops[Boarder.Stop];
			// As soon as they can be there at a run, and not before the one ahead has gone up.
			const FLane Lane(Called.GetStand(Stop), Seat);
			const double Soonest = Called.Lands + FMath::Max(GetThought(Seat), Stop) + SetsOffOver * 0.5 + Lane.TimeAt(Run) + Lane.Rest;
			const double Gap = Turn == 0 ? 0.0 : FMath::Min(GapOnRamp, FMath::Max((LastOnRampAt - Free) / (Behind + 1), LeastGap));
			Free = FMath::Max(Soonest, Free + Gap);
			// As far in as they can be in time, as long as there is a seat left for everybody behind them; left and right in turn
			// all the same, so that two of one file are never close behind each other.
			const int32 Latest = IronveilDeparture::SeatCount - (Behind + 1);
			const int32 InTurn = Seat;
			while (Seat < Latest && SitsAt(Free, Seat) > Departure.GetRampShut() - IronveilDropClock::BoardingFrom)
			{
				++Seat;
			}
			Seat += (Seat - InTurn) % 2 != 0 && Seat < Latest ? 1 : 0;
			Boarder.Seat = static_cast<int8>(Seat < IronveilDeparture::SeatCount ? Seat : IronveilDeparture::SeatCount + Turn % 2);
			++Seat;
			GiveWay(Order[Turn], Free, Behind);
			Free = OnRamp[Order[Turn]];
		}
	}

	FTrack FPlan::Follow(const FIronveilBoarder& Boarder) const
	{
		const FIronveilWayAboard Way(Departure, Boarder);
		FTrack Track;
		FVector2D Going;
		for (int32 Step = 0; Step < CheckCount; ++Step)
		{
			Track.Add(Way.Follow(Step * CheckStep, Going));
		}
		return Track;
	}

	double FPlan::Check(int32 Index, const FTrack& Mine, double Until, double Enough)
	{
		double Low = TNumericLimits<double>::Max();
		int32 Worst = INDEX_NONE;
		// Who was in the way of the try before is looked at first: most tries that fail then fail at once.
		for (int32 Look = INDEX_NONE; Look < Boarders.Num() && Low > Enough; ++Look)
		{
			const int32 Other = Look == INDEX_NONE ? Culprit : Look;
			if (Other == INDEX_NONE || Other == Index || (Look != INDEX_NONE && Look == Culprit))
			{
				continue;
			}
			const double For = HasWay[Other] ? FMath::Min(Until, OnRamp[Other] - UntilRamp) : StandsFor;
			const double Nearest = GetNearest(Mine, Tracks[Other], FMath::Clamp(FMath::FloorToInt32(For / CheckStep + 1e-6), 0, CheckCount - 1), Enough);
			if (Nearest < Low)
			{
				Low = Nearest;
				Worst = Other;
			}
		}
		Culprit = Low < Clear ? Worst : Culprit;
		return Low;
	}

	/** The first of the ways that keeps clear of all who have theirs, and of all who still stand there; or the one that comes nearest to that. */
	void FPlan::GiveWay(int32 Index, double Soonest, int32 Behind)
	{
		const FCalled Called = CalledOf(Index);
		const FIronveilBoarder& Given = Boarders[Index];
		const double Stop = Stops[Given.Stop];
		const FLane Lane(Called.GetStand(Stop), Given.Seat);
		const double Thinks = Called.Lands + FMath::Max(GetThought(Given.Seat), Stop);
		const double OwnBow = FMath::Lerp(Bows.X, Bows.Y, GetOwn(Given.Seat, 1)) * (GetOwn(Given.Seat, 2) < 0.5 ? 1.0 : -1.0);
		const double BowShare = FMath::Min(Lane.Far / BowsFrom, 1.0);

		FIronveilBoarder Best;
		FTrack BestTrack;
		double BestNearest = -1.0;
		auto Try = [&](double RampAt, uint8 SetsOff, double Bow)
		{
			FIronveilBoarder Asked = Given;
			Asked.RampAt = static_cast<int16>(FMath::RoundToInt32(RampAt * 1000.0));
			Asked.SetsOff = SetsOff;
			Asked.Bow = static_cast<int8>(FMath::RoundToInt32(Bow * BowShare / FIronveilBoarder::BowStep));
			const FTrack Track = Follow(Asked);
			const double Nearest = Check(Index, Track, RampAt - Lane.InLine, BestNearest < 0.0 ? -1.0 : BestNearest + 1.0);
			if (BestNearest < 0.0 || Nearest > BestNearest + 1.0)
			{
				BestNearest = Nearest;
				Best = Asked;
				BestTrack = Track;
			}
			return BestNearest >= Clear;
		};
		auto TryAll = [&](double RampAt, TConstArrayView<double> Shares, bool bWider)
		{
			auto TryBows = [&](uint8 SetsOff, bool bStraightToo)
			{
				if (bWider)
				{
					for (const double Bow : BowsWider)
					{
						if (Try(RampAt, SetsOff, Bow))
						{
							return true;
						}
					}
					return false;
				}
				return Try(RampAt, SetsOff, OwnBow) || Try(RampAt, SetsOff, -OwnBow) || (bStraightToo && Try(RampAt, SetsOff, 0.0));
			};
			if (Called.bGoing)
			{
				const TOptional<FRound> Round = RoundInto(Called, Given.Seat, RampAt);
				if (Round && Round->Pace >= Slowest * Run && Round->Pace <= Fastest * Run && TryBows(FIronveilBoarder::RoundsIn, true))
				{
					return true;
				}
			}
			const double Due = RampAt - Lane.Rest - Lane.TimeAt(Run) - SetsOffOver * 0.5;
			const double AtTheEarliest = RampAt - Lane.Rest - Lane.TimeAt(Slowest * Run) - SetsOffOver * 0.5;
			for (const double Share : Shares)
			{
				const double Wanted = FMath::Max(Thinks + FMath::Max(Due - Thinks, 0.0) * Share, AtTheEarliest);
				const int32 Steps = FMath::Max(FMath::FloorToInt32(Wanted / FIronveilBoarder::SetsOffStep), FMath::CeilToInt32((Called.Lands + Stop) / FIronveilBoarder::SetsOffStep));
				if (TryBows(static_cast<uint8>(FMath::Min(Steps, FIronveilBoarder::RoundsIn - 1)), Share == 0.0 || Share == 1.0))
				{
					return true;
				}
			}
			return false;
		};

		auto TryWaits = [&](TConstArrayView<double> Later)
		{
			for (const double Wait : Later)
			{
				const bool bTimeLeft = Wait == 0.0 || Soonest + Wait + Behind * LeastGap <= LastOfAll;
				if (bTimeLeft && TryAll(FMath::CeilToDouble((Soonest + Wait) * 1000.0 - 1e-3) * 0.001, Early, /*bWider*/ false))
				{
					return true;
				}
			}
			return false;
		};
		// The wider bows without a wait, before anybody waits for long.
		if (!TryWaits(Waits) && !TryAll(FMath::CeilToDouble(Soonest * 1000.0 - 1e-3) * 0.001, EarlyFiner, /*bWider*/ true))
		{
			TryWaits(LongWaits);
		}
		Boarders[Index] = Best;
		Tracks[Index] = BestTrack;
		OnRamp[Index] = Best.GetRampSeconds();
		HasWay[Index] = true;
		Apart = FMath::Min(Apart, BestNearest);
	}
}

void IronveilBoardingPlan::Make(FIronveilDeparture& Departure, TArrayView<FIronveilBoarder> Boarders)
{
	using namespace IronveilBoardingPlanDetail;

	if (Boarders.IsEmpty())
	{
		return;
	}
	const double Ground = Departure.Site.Place.Z;
	for (FIronveilBoarder& Boarder : Boarders)
	{
		// As it is sent: in whole centimetres.
		const FVector From = Boarder.From;
		const FVector Speed = Boarder.Speed;
		Boarder.From = FVector(FMath::RoundToDouble(From.X), FMath::RoundToDouble(From.Y), FMath::RoundToDouble(FMath::Max(From.Z, Ground)));
		Boarder.Speed = FVector(FMath::RoundToDouble(Speed.X), FMath::RoundToDouble(Speed.Y), FMath::RoundToDouble(Speed.Z));
	}
	TOptional<FPlan> Best;
	auto IsBetter = [](const FPlan& Plan, const FPlan& Than)
	{
		// Out of time either way, the ramp that waits longer.
		return Plan.bInTime != Than.bInTime ? Plan.bInTime : !Plan.bInTime || Plan.Apart > Than.Apart;
	};
	for (const double Rises : RampWaits)
	{
		FPlan Plan(Departure, Boarders, Rises);
		if (!Best || IsBetter(Plan, *Best))
		{
			Best.Emplace(MoveTemp(Plan));
		}
		if (Best->bInTime && Best->Apart >= Least)
		{
			break;
		}
	}
	Departure.RampCloses = Best->Departure.RampCloses;
	for (int32 Index = 0; Index < Boarders.Num(); ++Index)
	{
		Boarders[Index] = Best->Boarders[Index];
	}
}

#if !UE_BUILD_SHIPPING
namespace IronveilBoardingPlanDetail
{
	/** What the nearest two of a planned match keep: in the open, on the ramp, and in the hold until both sit. */
	struct FMeasured
	{
		double Open = 1e9;
		double Ramp = 1e9;
		double Hold = 1e9;
		double Fastest = 0.0;
		/** The first sits down, and the last; between one and the next, at the least and at the most. */
		double SitsFirst = 0.0;
		double Seated = 0.0;
		double SitsApart[2] = { 1e9, 0.0 };
		/** The farthest a body's feet are off the paving (cm), run there and not jumping. */
		double Off = 0.0;
		/** Who came nearest in the open, and when. */
		int32 Nearest[2] = { INDEX_NONE, INDEX_NONE };
		double At = 0.0;
	};

	FMeasured Measure(const FIronveilDeparture& Departure, TConstArrayView<FIronveilBoarder> Boarders)
	{
		constexpr double Step = 1.0 / 60.0;
		FMeasured Found;
		TArray<FIronveilWayAboard> Ways;
		TArray<double> Sit;
		for (const FIronveilBoarder& Boarder : Boarders)
		{
			Ways.Emplace(Departure, Boarder);
			Sit.Add(Ways.Last().GetSitsAt() - IronveilDropClock::BoardingFrom);
		}
		Sit.Sort();
		Found.SitsFirst = Sit[0];
		Found.Seated = Sit.Last();
		for (int32 Index = 1; Index < Sit.Num(); ++Index)
		{
			Found.SitsApart[0] = FMath::Min(Found.SitsApart[0], Sit[Index] - Sit[Index - 1]);
			Found.SitsApart[1] = FMath::Max(Found.SitsApart[1], Sit[Index] - Sit[Index - 1]);
		}
		TArray<FVector2D> Places;
		for (double Since = 0.0; Since < Found.Seated; Since += Step)
		{
			Places.Reset();
			for (const FIronveilWayAboard& Way : Ways)
			{
				FVector2D Going;
				Places.Add(Way.Follow(Since, Going));
				Found.Fastest = Since > 0.5 ? FMath::Max(Found.Fastest, Going.Size()) : Found.Fastest;
				const FIronveilBoarderPose Pose = Way.At(IronveilDropClock::BoardingFrom + Since);
				if (!Pose.bInAir && Since < Way.GetBoarder().GetRampSeconds())
				{
					Found.Off = FMath::Max(Found.Off, FMath::Abs(Pose.Feet.Z - Departure.Site.Place.Z));
				}
			}
			for (int32 A = 0; A < Places.Num(); ++A)
			{
				for (int32 B = 0; B < A; ++B)
				{
					const double Apart = FVector2D::Distance(Places[A], Places[B]);
					const double Later = FMath::Max(Boarders[A].GetRampSeconds(), Boarders[B].GetRampSeconds());
					const bool bBothOnRamp = Since >= Later && Since < FMath::Min(HingeAt(Boarders[A].GetRampSeconds(), Boarders[A].Seat), HingeAt(Boarders[B].GetRampSeconds(), Boarders[B].Seat));
					const bool bSeated = FMath::Max(Boarders[A].Seat, Boarders[B].Seat) < IronveilDeparture::SeatCount;
					const double BothSit = FMath::Max(Ways[A].GetSitsAt(), Ways[B].GetSitsAt()) - IronveilDropClock::BoardingFrom;
					double& Kind = Since < Later ? Found.Open : bBothOnRamp ? Found.Ramp : Found.Hold;
					if (Since < Later || bBothOnRamp || (bSeated && Since < BothSit))
					{
						if (Since < Later && Apart < Kind)
						{
							Found.Nearest[0] = A;
							Found.Nearest[1] = B;
							Found.At = Since;
						}
						Kind = FMath::Min(Kind, Apart);
					}
				}
			}
		}
		return Found;
	}

	/** Random matches as the plan's drawing board had them (Local/TestTools/ffmeasure/bunker_ways.py), and the usual one; what the nearest two of each keep. */
	void TestWays(const TArray<FString>& Args)
	{
		const int32 Matches = Args.IsValidIndex(0) ? FMath::Clamp(FCString::Atoi(*Args[0]), 1, 5000) : 200;
		const int32 Count = Args.IsValidIndex(1) ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 40) : 20;
		const bool bJumps = !Args.IsValidIndex(2) || FCString::Atoi(*Args[2]) != 0;
		FIronveilDeparture Departure;
		Departure.bPlanned = true;
		Departure.Site.Yaw = 137.f;
		Departure.Site.Place = FVector(-31234.0, 8567.0, 640.0);
		const FTransform World = Departure.Site.GetWorld();
		FRandomStream Random(Count);
		FMeasured Worst;
		double Longest = 0.0;
		double SittingDown = 0.0;
		int32 Close = 0;
		int32 Waited = 0;
		for (int32 Match = 0; Match <= Matches; ++Match)
		{
			TArray<FIronveilBoarder> Boarders;
			while (Boarders.Num() < Count)
			{
				// The first match is the one everybody stood still in.
				FVector2D At(IronveilDeparture::WaitingPlace(FIronveilDepartureSite(), Boarders.Num(), Count).GetLocation());
				FVector2D Goes = FVector2D::ZeroVector;
				double Up = 0.0;
				double High = 0.0;
				if (Match > 0)
				{
					const FBox2D& Box = IronveilDeparture::WaitingBox;
					At = FVector2D(Random.FRandRange(Box.Min.X + 40.0, Box.Max.X - 40.0), Random.FRandRange(Box.Min.Y + 40.0, Box.Max.Y - 40.0));
					const int32 Kind = Random.RandRange(0, bJumps ? 9 : 8);
					Goes = FVector2D(1.0, 0.0).GetRotated(Random.FRandRange(0.f, 360.f)) * (Kind == 6 ? 200.0 : Kind == 7 ? 600.0 : Kind >= 8 ? 800.0 : 0.0);
					High = Kind == 9 ? Random.FRandRange(5.f, 90.f) : 0.0;
					Up = Kind == 9 ? Random.FRandRange(-300.f, 300.f) : 0.0;
				}
				FIronveilBoarder Boarder;
				Boarder.From = World.TransformPositionNoScale(FVector(At, High));
				Boarder.Speed = World.TransformVectorNoScale(FVector(Goes, Up));
				const bool bRoom = !Boarders.ContainsByPredicate([&Boarder](const FIronveilBoarder& Other) { return FVector::Dist2D(Boarder.From, Other.From) < 70.0; });
				if (bRoom)
				{
					Boarders.Add(Boarder);
				}
			}
			const double Began = FPlatformTime::Seconds();
			FIronveilDeparture Planned = Departure;
			IronveilBoardingPlan::Make(Planned, Boarders);
			Longest = FMath::Max(Longest, FPlatformTime::Seconds() - Began);
			const FMeasured Found = Measure(Planned, Boarders);
			if (Match == 0)
			{
				UE_LOG(LogIronveil, Display, TEXT("Ways aboard: %d standing: open %.0f, ramp %.0f, hold %.0f cm; they sit down from %.2f to %.2f, each %.2f to %.2f after the one before."),
					Count, Found.Open, Found.Ramp, Found.Hold, Found.SitsFirst, Found.Seated, Found.SitsApart[0], Found.SitsApart[1]);
			}
			if (Found.Open < Least)
			{
				const FTransform Aircraft = IronveilDeparture::AircraftOnStand(Planned.Site);
				for (const int32 Index : Found.Nearest)
				{
					const FIronveilBoarder& Boarder = Boarders[Index];
					const FCalled Called(Aircraft, Boarder, Planned.Site.Place.Z);
					UE_LOG(LogIronveil, Verbose, TEXT("Ways aboard: match %d, %.0f cm at %.2f s: from %s going %s, lands %.2f, stop %d, sets off %d, ramp at %.2f, bow %d."),
						Match, Found.Open, Found.At, *Called.From.ToString(), *Called.Went.ToString(), Called.Lands, Boarder.Stop, Boarder.SetsOff, Boarder.GetRampSeconds(), Boarder.Bow);
				}
			}
			Worst.Open = FMath::Min(Worst.Open, Found.Open);
			Worst.Ramp = FMath::Min(Worst.Ramp, Found.Ramp);
			Worst.Hold = FMath::Min(Worst.Hold, Found.Hold);
			Worst.Fastest = FMath::Max(Worst.Fastest, Found.Fastest);
			Worst.Seated = FMath::Max(Worst.Seated, Found.Seated);
			Worst.Off = FMath::Max(Worst.Off, Found.Off);
			SittingDown += (Found.Seated - Found.SitsFirst) / (Matches + 1);
			Close += Found.Open < 60.0 ? 1 : 0;
			Waited += Planned.RampCloses > IronveilDropClock::RampCloses + 0.01 ? 1 : 0;
		}
		UE_LOG(LogIronveil, Display, TEXT("Ways aboard: %d in %d matches: open %.0f (under 60 in %d), ramp %.0f, hold %.0f cm; seated by %.2f at the latest and within %.2f s as a rule, the ramp waited in %d; fastest %.0f cm/s, feet off the paving %.0f cm; the plan took %.1f ms at most."),
			Count, Matches, Worst.Open, Close, Worst.Ramp, Worst.Hold, Worst.Seated, SittingDown, Waited, Worst.Fastest, Worst.Off, Longest * 1000.0);
	}

	FAutoConsoleCommand CmdTestWays(TEXT("ironveil.TestWaysAboard"), TEXT("<matches> <players> [0: nobody jumps]: plans random matches' ways aboard and logs how near the nearest two come."), FConsoleCommandWithArgsDelegate::CreateStatic(&TestWays));
}
#endif
