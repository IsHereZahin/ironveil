#include "Drop/IronveilWayAboard.h"

#include "Characters/IronveilMovementTuning.h"

namespace IronveilWayAboardDetail
{
	/** Before the ramp's foot the two files go so far in line; round one middle before that, the right one inside. */
	constexpr double FileAt = 55.0;
	constexpr double Line = 300.0;
	constexpr double RightRadius = 400.0;
	constexpr double LeftRadius = RightRadius + 2.0 * FileAt;
	/** Both take the same time round it. */
	constexpr double RightSpeed = 392.0;
	constexpr double LeftSpeed = 510.0;
	constexpr double BendEnds = 1.5 * UE_DOUBLE_PI;
	/** The bend as points no farther apart than this (radians). */
	constexpr double BendStep = 0.5;
	/** The run comes down to the bend's speed over this. */
	constexpr double SlowsOver = 250.0;

	constexpr double TurnsIntoRunOver = 0.3;
	/** Round into the way: so long at least, and so much with the largest turn (degrees). */
	constexpr double RoundLeast = 0.45;
	constexpr double RoundMost = 1.15;
	constexpr double TurnsAtMost = 110.0;

	/**
	 * Up the ramp and along the hold. The first to go up sits farthest in: with nobody before them they run right through.
	 * Each one behind is a little slower, and the last come to the ramp and over its hinge like this, and walk to their seats.
	 * All at a walk, twenty of them sat down within two seconds: the first had by far the longest way.
	 */
	constexpr double RunsThrough = 500.0;
	constexpr double RampSpeed = 380.0;
	constexpr double HingeSpeed = 250.0;
	constexpr double WalkSpeed = 200.0;
	/** By as much as whoever sits so many seats farther in. */
	constexpr double SecondIsQuicker = 0.8;
	/** Over the hinge they settle into their pace within so far; so hard they brake it to a walk (cm/s2), and the last stretch of that goes down to a step. */
	constexpr double SettlesWithin = 50.0;
	constexpr double SlowsBy = 420.0;
	constexpr double SlowsBeforeSeat = 100.0;
	constexpr double TurnSpeed = 90.0;
	/** Turned with the back to the seat, from this far behind it and this far before its edge, then down on to it. */
	constexpr double TurnSeconds = 0.55;
	constexpr double SitSeconds = 0.85;
	constexpr double BesideSeat = 30.0;
	constexpr double BeforeSeat = 14.0;
	/** The two files along the hold, so far from its middle that arms and packs pass each other and the knees of the seated. */
	constexpr double AisleAt = 30.0;
	/** Whoever came late has been sitting there for so long. */
	constexpr double SatBefore = 60.0;

	/** A jump as the movement makes it: its pull, stronger on the way down. */
	struct FJump
	{
		static constexpr double Pull = 980.0;
		/** Lower than this over the ground a body stands on it. */
		static constexpr double Stands = 5.0;

		double Down = Pull * GetDefault<UIronveilMovementTuning>()->FallGravityScale;
		/** The time to its top and the height there; how fast it was falling already; when the feet are down. */
		double Rises = 0.0;
		double Top = 0.0;
		double Sinks = 0.0;
		double Lands = 0.0;

		FJump(double Height, double Up)
		{
			if (Height < Stands && Up <= 0.0)
			{
				return;
			}
			Rises = FMath::Max(Up, 0.0) / Pull;
			Top = FMath::Max(Height, 0.0) + 0.5 * Pull * Rises * Rises;
			Sinks = FMath::Max(-Up, 0.0);
			Lands = Rises + (FMath::Sqrt(Sinks * Sinks + 2.0 * Down * Top) - Sinks) / Down;
		}

		/** Height over the ground, and how fast it changes, so long after it began. */
		FVector2D At(double Since) const
		{
			const double Falls = Since - Rises;
			return Falls < 0.0 ? FVector2D(Top - 0.5 * Pull * Falls * Falls, -Pull * Falls)
				: FVector2D(FMath::Max(Top - Sinks * Falls - 0.5 * Down * Falls * Falls, 0.0), -Sinks - Down * Falls);
		}
	};

	/** How fast somebody goes to their seat: on to the ramp, over its hinge and along the hold. */
	struct FPace
	{
		double Foot;
		double Hinge;
		double Hold;

		explicit FPace(int32 Seat)
		{
			// The two of a row go equally far, one after the other: the second is quicker than the first by a little, or they would sit down two and two.
			const int32 Taken = FMath::Clamp(Seat, 0, IronveilDeparture::SeatCount - 1);
			const double Near = (Taken - Taken % 2 + (Taken % 2 == 0 ? SecondIsQuicker : 0.0)) / (IronveilDeparture::SeatCount - 1);
			Foot = FMath::Lerp(RunsThrough, RampSpeed, Near);
			Hinge = FMath::Lerp(RunsThrough, HingeSpeed, Near);
			Hold = FMath::Lerp(RunsThrough, WalkSpeed, Near);
		}
	};

	/** Where somebody whose foot is on the ramp at a time does what on the way to their seat, and when. */
	struct FInside
	{
		FPace Pace;
		/** Along the aircraft: they have settled into it, brake it, are down to a walk, and turn beside the seat. */
		double SettledAt;
		double BrakesAt;
		double WalksAt;
		double TurnsAt;
		/** They are over the hinge, there, there, there and there, and begin to sit. */
		double Hinge;
		double Settled;
		double Brakes;
		double Walks;
		double Beside;
		double Sits;

		FInside(double OnFoot, int32 Seat)
			: Pace(Seat)
		{
			TurnsAt = IronveilDeparture::SeatInAircraft(Seat).GetLocation().X - BesideSeat;
			SettledAt = IronveilDeparture::RampHinge + SettlesWithin;
			WalksAt = FMath::Max(TurnsAt - SlowsBeforeSeat, SettledAt);
			BrakesAt = FMath::Max(WalksAt - (Pace.Hold * Pace.Hold - WalkSpeed * WalkSpeed) / (2.0 * SlowsBy), SettledAt);

			Hinge = OnFoot + (IronveilDeparture::RampHinge - IronveilDeparture::GetRampFoot()) * 2.0 / (Pace.Foot + Pace.Hinge);
			Settled = Hinge + SettlesWithin * 2.0 / (Pace.Hinge + Pace.Hold);
			Brakes = Settled + (BrakesAt - SettledAt) / Pace.Hold;
			Walks = Brakes + (WalksAt - BrakesAt) * 2.0 / (Pace.Hold + WalkSpeed);
			Beside = Walks + SlowsBeforeSeat * 2.0 / (WalkSpeed + TurnSpeed);
			Sits = Beside + TurnSeconds;
		}
	};

	/** The middle both files go round, in the standing aircraft's own space. */
	FVector2D GetBendMiddle() { return FVector2D(IronveilDeparture::GetRampFoot() - Line, FileAt + RightRadius); }

	/** The floor someone aboard stands on, in the aircraft's own space, at a place along it: the hold's, the ramp's, the paving. */
	double FloorAt(double X, double RampDegrees)
	{
		const double Behind = IronveilDeparture::RampHinge - X;
		if (Behind <= 0.0)
		{
			return IronveilDeparture::FloorHeight;
		}
		const double Fall = FMath::DegreesToRadians(RampDegrees);
		const double Sloped = IronveilDeparture::FloorHeight - Behind * FMath::Tan(Fall);
		return Behind < IronveilDeparture::RampLength * FMath::Cos(Fall) ? FMath::Max(Sloped, -IronveilDeparture::StandsAt) : -IronveilDeparture::StandsAt;
	}

	FVector2D Between(const FIronveilWayAboard::FPass& A, const FIronveilWayAboard::FPass& B, double Time, FVector2D& OutVelocity)
	{
		const double Length = FMath::Max(B.Time - A.Time, 1e-3);
		const double T = FMath::Clamp((Time - A.Time) / Length, 0.0, 1.0);
		OutVelocity = FMath::CubicInterpDerivative(A.At, A.Velocity * Length, B.At, B.Velocity * Length, T) / Length;
		return FMath::CubicInterp(A.At, A.Velocity * Length, B.At, B.Velocity * Length, T);
	}
}

IronveilWaysAboard::FCalled::FCalled(const FTransform& Aircraft, const FIronveilBoarder& Boarder, double Ground)
	: From(Aircraft.InverseTransformPositionNoScale(Boarder.From))
	, Went(Aircraft.InverseTransformVectorNoScale(FVector(Boarder.Speed.X, Boarder.Speed.Y, 0.0)))
	, Lands(IronveilWayAboardDetail::FJump(Boarder.From.Z - Ground, Boarder.Speed.Z).Lands)
	, bGoing(Went.SizeSquared() > FMath::Square(GoingFrom))
{
}

FVector2D IronveilWaysAboard::FCalled::GetAt(double Since, double Stop) const
{
	if (Since < Lands)
	{
		return From + Went * Since;
	}
	const double Slowing = Since - Lands;
	return bGoing && Slowing < Stop ? GetDown() + Went * (Slowing - Slowing * Slowing / (2.0 * Stop)) : GetStand(Stop);
}

IronveilWaysAboard::FLane::FLane(const FVector2D& Place, int32 Seat)
	: Radius(Seat % 2 == 0 ? IronveilWayAboardDetail::LeftRadius : IronveilWayAboardDetail::RightRadius)
	, Speed(Seat % 2 == 0 ? IronveilWayAboardDetail::LeftSpeed : IronveilWayAboardDetail::RightSpeed)
	, Until(IronveilWayAboardDetail::BendEnds)
{
	using namespace IronveilWayAboardDetail;

	// The tangent from there to the ring, on the side from which it leads round to the ramp.
	const FVector2D Middle = GetBendMiddle();
	const FVector2D Off = Place - Middle;
	From = FMath::Atan2(Off.Y, Off.X) + FMath::Acos(Radius / FMath::Max(Off.Size(), Radius + 1.0));
	From = Until - FMath::Fmod(FMath::Fmod(Until - From, UE_DOUBLE_TWO_PI) + UE_DOUBLE_TWO_PI, UE_DOUBLE_TWO_PI);
	const FVector2D Out(FMath::Cos(From), FMath::Sin(From));
	Begins = Middle + Out * Radius;
	Way = FVector2D(-Out.Y, Out.X);
	Far = FVector2D::Distance(Begins, Place);
	Slows = FMath::Min(SlowsOver, Far * 0.5);
	InLine = Line * 2.0 / (Speed + FPace(Seat).Foot);
	Rest = Radius * (Until - From) / Speed + InLine;
}

double IronveilWaysAboard::FLane::TimeAt(double Pace) const
{
	return (Far - Slows) / Pace + 2.0 * Slows / (Pace + Speed);
}

double IronveilWaysAboard::FLane::PaceFor(double Seconds) const
{
	double Pace = Far / FMath::Max(Seconds, 0.2);
	for (int32 Round = 0; Round < 4; ++Round)
	{
		Pace = (Far - Slows) / FMath::Max(Seconds - 2.0 * Slows / (Pace + Speed), 0.1);
	}
	return Pace;
}

TOptional<IronveilWaysAboard::FRound> IronveilWaysAboard::RoundInto(const FCalled& Called, int32 Seat, double RampAt)
{
	using namespace IronveilWayAboardDetail;

	const FVector2D Down = Called.GetDown();
	FVector2D Toward = (FLane(Down, Seat).Begins - Down).GetSafeNormal();
	const double Turn = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Called.Went.GetSafeNormal() | Toward, -1.0, 1.0)));
	if (Turn >= TurnsAtMost)
	{
		return {};
	}
	FRound Round;
	Round.Takes = RoundLeast + (RoundMost - RoundLeast) * Turn / TurnsAtMost;
	Round.Pace = Run;
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		Round.Reached = Down + (Called.Went + Toward * Round.Pace) * (0.5 * Round.Takes);
		const FLane Lane(Round.Reached, Seat);
		Toward = (Lane.Begins - Round.Reached).GetSafeNormal();
		Round.Pace = Lane.PaceFor(RampAt - Lane.Rest - Round.Takes - Called.Lands);
	}
	return Round;
}

double IronveilWaysAboard::HingeAt(double RampAt, int32 Seat) { return IronveilWayAboardDetail::FInside(RampAt, Seat).Hinge; }

double IronveilWaysAboard::SitsAt(double RampAt, int32 Seat) { return IronveilWayAboardDetail::FInside(RampAt, Seat).Sits; }

double IronveilWaysAboard::WalksFrom(int32 Seat) { return IronveilWayAboardDetail::FInside(0.0, Seat).WalksAt; }

FIronveilWayAboard::FIronveilWayAboard(const FIronveilDeparture& InDeparture, const FIronveilBoarder& InBoarder)
	: Departure(InDeparture)
	, Boarder(InBoarder)
	, Aircraft(IronveilDeparture::AircraftOnStand(InDeparture.Site))
	, Side(InBoarder.Seat % 2 == 0 ? -1.0 : 1.0)
{
	if (Boarder.IsLate())
	{
		Sits = -IronveilWayAboardDetail::SatBefore;
		return;
	}
	RunAndSit(SetOff());
}

IronveilWaysAboard::FLane FIronveilWayAboard::SetOff()
{
	using namespace IronveilWaysAboard;

	const double Ground = Departure.Site.Place.Z;
	const FCalled Called(Aircraft, Boarder, Ground);
	High = Boarder.From.Z - Ground;
	Up = Boarder.Speed.Z;
	Lands = Called.Lands;
	SetsOff = Lands;
	const FVector2D Going = Called.bGoing ? Called.Went : FVector2D::ZeroVector;
	Passes.Add({ 0.0, Called.From, Lands > 0.0 ? Called.Went : Going });
	if (Lands > 0.0)
	{
		Passes.Add({ Lands, Called.GetDown(), Going });
	}
	if (Boarder.SetsOff == FIronveilBoarder::RoundsIn)
	{
		if (const TOptional<FRound> Round = RoundInto(Called, Boarder.Seat, Boarder.GetRampSeconds()))
		{
			Pace = Round->Pace;
			const FLane Lane(Round->Reached, Boarder.Seat);
			Passes.Add({ Lands + Round->Takes, Round->Reached, (Lane.Begins - Round->Reached).GetSafeNormal() * Pace });
			return Lane;
		}
	}
	const double Stop = Called.bGoing ? Stops[FMath::Min<int32>(Boarder.Stop, UE_ARRAY_COUNT(Stops) - 1)] : 0.0;
	const FVector2D Stands = Called.GetStand(Stop);
	const double Stood = Lands + Stop;
	if (Stop > 0.0)
	{
		Passes.Add({ Stood, Stands, FVector2D::ZeroVector });
	}
	SetsOff = FMath::Max(Boarder.SetsOff * FIronveilBoarder::SetsOffStep, Stood);
	if (SetsOff > Stood + 1e-6)
	{
		Passes.Add({ SetsOff, Stands, FVector2D::ZeroVector });
	}
	const FLane Lane(Stands, Boarder.Seat);
	Pace = Lane.PaceFor(Boarder.GetRampSeconds() - Lane.Rest - SetsOff - SetsOffOver * 0.5);
	const FVector2D Toward = (Lane.Begins - Stands).GetSafeNormal();
	Passes.Add({ SetsOff + SetsOffOver, Stands + Toward * (Pace * SetsOffOver * 0.5), Toward * Pace });
	return Lane;
}

void FIronveilWayAboard::RunAndSit(const IronveilWaysAboard::FLane& Lane)
{
	using namespace IronveilWayAboardDetail;

	const double OnFoot = Boarder.GetRampSeconds();
	const FPass Off = Passes.Last();
	AtBend = OnFoot - Lane.Rest;
	const FVector2D Toward = (Lane.Begins - Off.At).GetSafeNormal();
	const double Slows = AtBend - 2.0 * Lane.Slows / (Pace + Lane.Speed);
	const FVector2D SlowsAt = Lane.Begins - Lane.Way * Lane.Slows;
	// A little to one side half way, so that nobody runs through somebody whose way crosses theirs.
	Passes.Add({ (Off.Time + Slows) * 0.5, (Off.At + SlowsAt) * 0.5 + FVector2D(-Toward.Y, Toward.X) * (Boarder.Bow * FIronveilBoarder::BowStep), Toward * Pace });
	Passes.Add({ Slows, SlowsAt, Lane.Way * Pace });
	const FVector2D Middle = GetBendMiddle();
	const double InLineFrom = OnFoot - Lane.InLine;
	const int32 Steps = FMath::Max(FMath::CeilToInt32((Lane.Until - Lane.From) / BendStep), 2);
	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		const double Share = static_cast<double>(Step) / Steps;
		const double Angle = FMath::Lerp(Lane.From, Lane.Until, Share);
		const FVector2D Out(FMath::Cos(Angle), FMath::Sin(Angle));
		Passes.Add({ FMath::Lerp(AtBend, InLineFrom, Share), Middle + Out * Lane.Radius, FVector2D(-Out.Y, Out.X) * Lane.Speed });
	}

	const FInside Inside(OnFoot, Boarder.Seat);
	IsIn = Inside.Settled;
	Beside = Inside.Beside;
	// With the ramp shut the aircraft goes, and nobody may be left standing where it stood.
	Sits = FMath::Min(Inside.Sits, Departure.GetRampShut() - IronveilDropClock::BoardingFrom);
	const FVector2D SeatAt(GetSeat().GetLocation());
	const FVector2D Ahead(1.0, 0.0);
	const double Aisle = AisleAt * Side;
	Passes.Add({ OnFoot, FVector2D(IronveilDeparture::GetRampFoot(), FileAt * Side), Ahead * Inside.Pace.Foot });
	Passes.Add({ Inside.Hinge, FVector2D(IronveilDeparture::RampHinge, Aisle), Ahead * Inside.Pace.Hinge });
	Passes.Add({ Inside.Settled, FVector2D(Inside.SettledAt, Aisle), Ahead * Inside.Pace.Hold });
	Passes.Add({ Inside.Brakes, FVector2D(Inside.BrakesAt, Aisle), Ahead * Inside.Pace.Hold });
	Passes.Add({ Inside.Walks, FVector2D(Inside.WalksAt, Aisle), Ahead * WalkSpeed });
	Passes.Add({ Inside.Beside, FVector2D(Inside.TurnsAt, Aisle), Ahead * TurnSpeed });
	Passes.Add({ Sits, SeatAt + FVector2D(0.0, -BeforeSeat * Side), FVector2D(0.0, 20.0 * Side) });
}

FVector2D FIronveilWayAboard::Follow(double Since, FVector2D& OutVelocity) const
{
	int32 Next = 1;
	while (Next < Passes.Num() - 1 && Since >= Passes[Next].Time)
	{
		++Next;
	}
	return IronveilWayAboardDetail::Between(Passes[Next - 1], Passes[Next], Since, OutVelocity);
}

FIronveilBoarderPose FIronveilWayAboard::At(double Seconds) const
{
	using namespace IronveilWayAboardDetail;

	const double Since = Seconds - IronveilDropClock::BoardingFrom;
	const FTransform Seat = GetSeat();
	FIronveilBoarderPose Pose;
	Pose.SitsIn = static_cast<float>(Sits - Since);
	Pose.Sitting = static_cast<float>(FMath::SmoothStep(0.0, SitSeconds, Since - Sits));
	Pose.bUnseen = Boarder.Seat >= IronveilDeparture::SeatCount && (Boarder.IsLate() || Since >= IsIn);
	const FIronveilAirPose Transport = IronveilDeparture::AircraftAt(Departure, Seconds);
	if (Since >= Sits)
	{
		// The seat takes them along from here on.
		const FTransform& Now = Transport.Place;
		Pose.RunDone = 1.f;
		Pose.Along = Seat.GetLocation().X;
		Pose.bAboard = true;
		Pose.Feet = Now.TransformPositionNoScale(Seat.GetLocation() + FVector(0.0, -BeforeSeat * Side * (1.0 - Pose.Sitting), 0.0));
		Pose.Facing = Now.GetRotation() * Seat.GetRotation();
		Pose.FloorUp = Now.GetRotation().GetUpVector();
		return Pose;
	}

	FVector2D Going = FVector2D::ZeroVector;
	const FVector2D Over = Follow(Since, Going);
	Pose.Along = IronveilDeparture::GetAlong(Over);
	const double Foot = IronveilDeparture::GetRampFoot();
	const double Height = FloorAt(Pose.Along, Transport.Ramp);
	const double Rise = Pose.Along < Foot ? 0.0 : (FloorAt(Pose.Along + Going.X * 0.02, Transport.Ramp) - Height) / 0.02;
	Pose.RunDone = static_cast<float>(FMath::Clamp((Since - SetsOff) / FMath::Max(AtBend - SetsOff, 0.1), 0.0, 1.0));
	Pose.bInAir = Since < Lands;
	Pose.Feet = Aircraft.TransformPositionNoScale(FVector(Over, Height));
	Pose.Velocity = Aircraft.TransformVectorNoScale(FVector(Going, Rise));
	if (Pose.bInAir)
	{
		const FVector2D Jump = FJump(High, Up).At(FMath::Max(Since, 0.0));
		Pose.Feet.Z += Jump.X;
		Pose.Velocity.Z = Jump.Y;
	}
	if (Pose.Along >= Foot && Pose.Along < IronveilDeparture::RampHinge)
	{
		const double Slope = FMath::DegreesToRadians(Transport.Ramp);
		Pose.FloorUp = Aircraft.TransformVectorNoScale(FVector(-FMath::Sin(Slope), 0.0, FMath::Cos(Slope)));
	}
	// As they looked until they set off, then along the way they go; beside the seat, round with the back to the wall.
	const FQuat Looked = FRotator(0.0, Boarder.FromYaw, 0.0).Quaternion();
	const FQuat Along = Going.SizeSquared() > 400.0 ? FRotator(0.0, Pose.Velocity.ToOrientationRotator().Yaw, 0.0).Quaternion() : Looked;
	Pose.Facing = Since > Beside - 0.1
		? FQuat::Slerp(Aircraft.GetRotation(), Aircraft.GetRotation() * Seat.GetRotation(), FMath::SmoothStep(-0.1, TurnSeconds - 0.05, Since - Beside))
		: FQuat::Slerp(Looked, Along, FMath::SmoothStep(0.0, TurnsIntoRunOver, Since - SetsOff));
	return Pose;
}
