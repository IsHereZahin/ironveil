#include "Drop/IronveilDeparture.h"

#include "Characters/IronveilMovementTuning.h"
#include "Math/RandomStream.h"

namespace
{
	/** A value over time through these points, with the slope it has at each. */
	struct FTrackKey
	{
		double Time;
		double Value;
		double Slope;
	};

	/** Value and slope at a time; held at both ends. */
	FVector2D Track(TConstArrayView<FTrackKey> Keys, double Time)
	{
		if (Time <= Keys[0].Time)
		{
			return FVector2D(Keys[0].Value, 0.0);
		}
		for (int32 Index = 1; Index < Keys.Num(); ++Index)
		{
			const FTrackKey& A = Keys[Index - 1];
			const FTrackKey& B = Keys[Index];
			if (Time < B.Time)
			{
				const double Length = B.Time - A.Time;
				const double T = (Time - A.Time) / Length;
				const double Value = FMath::CubicInterp(A.Value, A.Slope * Length, B.Value, B.Slope * Length, T);
				const double Slope = FMath::CubicInterpDerivative(A.Value, A.Slope * Length, B.Value, B.Slope * Length, T) / Length;
				return FVector2D(Value, Slope);
			}
		}
		return FVector2D(Keys.Last().Value, 0.0);
	}

	double Eased(double From, double To, double Time) { return FMath::SmoothStep(From, To, Time); }

	/** A stretch of the way over the ground: straight on, or round a turn to the right (degrees above 0) or the left. */
	struct FStretch
	{
		double Length;
		double Turn = 0.0;
	};

	struct FSpot
	{
		FVector2D At;
		double Yaw;
	};

	FVector2D Heading(double Yaw)
	{
		const double Radians = FMath::DegreesToRadians(Yaw);
		return FVector2D(FMath::Cos(Radians), FMath::Sin(Radians));
	}

	/** On from a spot along a stretch, or back along it (Along below 0). */
	FSpot Go(const FSpot& From, const FStretch& Stretch, double Along)
	{
		if (Stretch.Turn == 0.0)
		{
			return { From.At + Heading(From.Yaw) * Along, From.Yaw };
		}
		const double Radius = Stretch.Length / FMath::DegreesToRadians(FMath::Abs(Stretch.Turn));
		const double Side = FMath::Sign(Stretch.Turn);
		const FVector2D Centre = From.At + Heading(From.Yaw + 90.0 * Side) * Radius;
		const double Yaw = From.Yaw + Stretch.Turn * Along / Stretch.Length;
		return { Centre - Heading(Yaw + 90.0 * Side) * Radius, Yaw };
	}

	double ArcLength(double Radius, double Degrees) { return Radius * FMath::DegreesToRadians(Degrees); }

	// -- The way down: out of a turn on to the runway's line, along it, off it to the left, down to the stand and round on it.

	constexpr double TurnInRadius = 60000.0;
	constexpr double TurnInDegrees = 60.0;
	constexpr double TurnOffRadius = 2500.0;
	constexpr double SwingRadius = 800.0;
	constexpr double LastStraight = 300.0;

	/** Its way down takes this long; the players' first sight of it falls a few seconds into it. */
	constexpr double ApproachSeconds = 26.0;
	constexpr double ApproachFrom = IronveilDeparture::TouchesDown - ApproachSeconds;
	/** The ramp comes down once it stands. */
	constexpr double RampOpeningSeconds = 3.5;
	constexpr double ApproachSpeed = 5400.0;
	constexpr double TouchSpeed = 5000.0;
	constexpr double TurnOffSpeed = 900.0;
	constexpr double TaxiSpeed = 850.0;
	constexpr double SwingSpeed = 460.0;
	/** From the touch until it is slow enough to turn off. */
	constexpr double BrakingSeconds = 7.4;

	struct FArrival
	{
		TArray<FStretch> Stretches;
		/** Where each stretch begins, and how far along the whole way. */
		TArray<FSpot> Begins;
		TArray<double> Along;
		/** The way gone (cm) over time. */
		TArray<FTrackKey> Gone;
		double StopsAt = 0.0;

		FArrival()
		{
			const FSpot Stop{ IronveilDeparture::Stand, IronveilDeparture::StandYaw };
			const double SwingDegrees = 180.0 - IronveilDeparture::StandYaw;
			// Back from the stand: the last straight, the swing, then the taxiway, as long as the runway is far.
			const FStretch Last{ LastStraight };
			const FStretch Swing{ ArcLength(SwingRadius, SwingDegrees), -SwingDegrees };
			const FSpot SwingEnd{ Stop.At - Heading(Stop.Yaw) * LastStraight, Stop.Yaw };
			const FSpot SwingStart = Go(SwingEnd, Swing, -Swing.Length);
			const FStretch Taxi{ IronveilDeparture::RunwayX - TurnOffRadius - SwingStart.At.X };
			const FSpot TaxiStart{ FVector2D(SwingStart.At.X + Taxi.Length, SwingStart.At.Y), 180.0 };
			const FStretch TurnOff{ ArcLength(TurnOffRadius, 90.0), -90.0 };
			const FSpot TurnOffStart = Go({ TaxiStart.At, 180.0 }, TurnOff, -TurnOff.Length);
			// The touch: far enough back to brake; and the final before it.
			const double Braking = (TouchSpeed + TurnOffSpeed) * 0.5 * BrakingSeconds;
			const FStretch TurnIn{ ArcLength(TurnInRadius, TurnInDegrees), TurnInDegrees };
			const double TurnInSeconds = TurnIn.Length / ApproachSpeed;
			const double Final = (ApproachSeconds - TurnInSeconds) * ApproachSpeed;
			const FStretch Line{ Final + Braking };
			const FSpot LineStart{ TurnOffStart.At - Heading(TurnOffStart.Yaw) * Line.Length, TurnOffStart.Yaw };
			const FSpot First = Go(LineStart, TurnIn, -TurnIn.Length);

			Stretches = { TurnIn, Line, TurnOff, Taxi, Swing, Last };
			Begins = { First, LineStart, TurnOffStart, TaxiStart, SwingStart, SwingEnd };
			double Sum = 0.0;
			for (const FStretch& Stretch : Stretches)
			{
				Along.Add(Sum);
				Sum += Stretch.Length;
			}
			auto Seconds = [](double Length, double SpeedA, double SpeedB) { return Length * 2.0 / (SpeedA + SpeedB); };
			const double Touch = IronveilDeparture::TouchesDown;
			double Time = Touch + BrakingSeconds;
			Gone.Add({ ApproachFrom, Along[0], ApproachSpeed });
			Gone.Add({ Touch - 2.5, Along[1] + Final - (ApproachSpeed + TouchSpeed) * 0.5 * 2.5, ApproachSpeed });
			Gone.Add({ Touch, Along[1] + Final, TouchSpeed });
			Gone.Add({ Time, Along[2], TurnOffSpeed });
			Gone.Add({ Time += Seconds(TurnOff.Length, TurnOffSpeed, TaxiSpeed), Along[3], TaxiSpeed });
			Gone.Add({ Time += Seconds(Taxi.Length, TaxiSpeed, SwingSpeed), Along[4], SwingSpeed });
			Gone.Add({ Time += Seconds(Swing.Length, SwingSpeed, SwingSpeed * 0.8), Along[5], SwingSpeed * 0.8 });
			Gone.Add({ Time += Seconds(Last.Length, SwingSpeed * 0.8, 0.0), Sum, 0.0 });
			StopsAt = Time;
		}

		FSpot At(double Distance) const
		{
			int32 Index = Stretches.Num() - 1;
			while (Index > 0 && Distance < Along[Index])
			{
				--Index;
			}
			return Go(Begins[Index], Stretches[Index], Distance - Along[Index]);
		}
	};

	const FArrival& Arrival()
	{
		static const FArrival Way;
		return Way;
	}

	/** The way its nose points: it comes round into a turn and out of it over this long, not in the instant the way bends. */
	constexpr double SteersOver = 1.0;
	double NoseAt(const FArrival& Way, double Seconds)
	{
		const auto YawAt = [&Way](double Time) { return Way.At(Track(Way.Gone, Time).X).Yaw; };
		const double Before = YawAt(Seconds - SteersOver * 0.5);
		const double After = YawAt(Seconds + SteersOver * 0.5);
		if (FMath::IsNearlyEqual(Before, After, 1e-6))
		{
			return Before;
		}
		constexpr int32 Steps = 12;
		double Sum = (Before + After) * 0.5;
		for (int32 Step = 1; Step < Steps; ++Step)
		{
			Sum += YawAt(Seconds + SteersOver * (static_cast<double>(Step) / Steps - 0.5));
		}
		return Sum / Steps;
	}

	/** The height of the wheels over the runway: down steeply out of the sky, then the slope, then held off before the touch. */
	const FTrackKey ApproachHeight[] = {
		{ ApproachFrom, 15500.0, -900.0 }, { ApproachFrom + 10.0, 7000.0, -560.0 }, { ApproachFrom + 17.0, 2900.0, -400.0 }, { IronveilDeparture::TouchesDown - 2.5, 440.0, -320.0 }, { IronveilDeparture::TouchesDown, 0.0, -45.0 } };
	/** Its nose over level (degrees): down in the descent, held up for the touch, let down on the wheel, and a nod when it brakes. */
	const FTrackKey ApproachNose[] = {
		{ ApproachFrom, -4.5, 0.0 }, { ApproachFrom + 10.0, -2.5, 0.2 }, { ApproachFrom + 20.0, 0.0, 0.2 }, { IronveilDeparture::TouchesDown - 2.5, 1.0, 0.8 }, { IronveilDeparture::TouchesDown - 0.4, 5.5, 0.6 }, { IronveilDeparture::TouchesDown + 0.3, 5.2, -1.2 },
		{ IronveilDeparture::TouchesDown + 1.9, -0.6, -0.6 }, { IronveilDeparture::TouchesDown + 2.6, -0.7, 0.2 }, { IronveilDeparture::TouchesDown + 7.0, -0.5, 0.1 }, { IronveilDeparture::TouchesDown + 8.4, 0.0, 0.0 } };

	// -- The way up.

	/** Its brakes let go this far east of the runway's middle; gathering speed evenly once the engines have taken hold. */
	constexpr double RunFromY = 17500.0;
	constexpr double RunPull = 485.0;
	constexpr double PullSeconds = 1.6;
	constexpr double AirPull = 190.0;

	/** How far it has run, and how fast it is, so long after the brakes were let go. */
	FVector2D RunAt(double Since)
	{
		const double Off = IronveilDeparture::LiftsOff - IronveilDeparture::RunBegins;
		if (Since <= 0.0)
		{
			return FVector2D::ZeroVector;
		}
		if (Since < PullSeconds)
		{
			// The pull itself grows from nothing.
			return FVector2D(RunPull * FMath::Cube(Since) / (6.0 * PullSeconds), RunPull * FMath::Square(Since) / (2.0 * PullSeconds));
		}
		const FVector2D Held(RunPull * FMath::Square(PullSeconds) / 6.0, RunPull * PullSeconds * 0.5);
		const double Even = FMath::Min(Since, Off) - PullSeconds;
		FVector2D Now(Held.X + Held.Y * Even + 0.5 * RunPull * Even * Even, Held.Y + RunPull * Even);
		if (Since > Off)
		{
			const double Up = Since - Off;
			Now = FVector2D(Now.X + Now.Y * Up + 0.5 * AirPull * Up * Up, Now.Y + AirPull * Up);
		}
		return Now;
	}

	const FTrackKey TakeOffNose[] = {
		{ IronveilDeparture::RunBegins - 1.8, 0.0, 0.0 }, { IronveilDeparture::RunBegins - 0.1, -0.7, 0.0 }, { IronveilDeparture::RunBegins + 0.9, 0.5, 0.0 }, { IronveilDeparture::RunBegins + 2.2, 0.2, 0.0 },
		{ IronveilDeparture::LiftsOff - 1.9, 0.2, 0.3 }, { IronveilDeparture::LiftsOff, 6.5, 2.2 }, { IronveilDeparture::LiftsOff + 1.8, 9.5, 0.6 }, { IronveilDeparture::LiftsOff + 5.0, 10.5, 0.0 } };
	const FTrackKey ClimbHeight[] = { { IronveilDeparture::LiftsOff, 0.0, 0.0 }, { IronveilDeparture::LiftsOff + 2.0, 420.0, 470.0 }, { IronveilDeparture::LiftsOff + 6.5, 4300.0, 1050.0 } };

	/** The engines from idling to full power, before the brakes are let go. */
	double SpoolUp(double Seconds) { return Eased(IronveilDeparture::RunBegins - 2.2, IronveilDeparture::RunBegins + 0.4, Seconds); }
	/** Flaps out for the run, while the ramp closes. */
	constexpr double RunFlaps = 0.4;

	/** A little unsteadiness that never repeats within the scene, -1 to 1. */
	double Waver(double Time, double Seconds, double Phase)
	{
		return 0.6 * FMath::Sin(UE_DOUBLE_TWO_PI * (Time / Seconds + Phase)) + 0.4 * FMath::Sin(UE_DOUBLE_TWO_PI * (Time / (Seconds * 0.43) + Phase * 2.7));
	}

	// -- Going aboard.

	/** In front of the ramp's foot the two files are formed. */
	constexpr double FileAt = 55.0;
	constexpr double QueueBefore = 260.0;
	/** At a run as soon as they can be there; whoever has to wait for room on the ramp stands till then, and runs as well. */
	constexpr double RunSpeed = 760.0;
	constexpr double WaitsThenRuns = 720.0;
	constexpr double SetsOffOver = 0.36;
	constexpr double TurnsIntoRunOver = 0.3;
	constexpr double QueueSpeed = 560.0;
	/** Slower and slower up the ramp, and at a walk along the hold, the last stretch down to a step. */
	constexpr double RampSpeed = 380.0;
	constexpr double HingeSpeed = 250.0;
	constexpr double WalkSpeed = 200.0;
	constexpr double WalkFrom = 50.0;
	constexpr double SlowsOver = 100.0;
	constexpr double TurnSpeed = 90.0;
	/** Turned with the back to the seat, from this far behind it and this far before its edge, then down on to it. */
	constexpr double TurnSeconds = 0.55;
	constexpr double SitSeconds = 0.85;
	constexpr double BesideSeat = 30.0;
	constexpr double BeforeSeat = 14.0;
	/** Nobody sets off in the same instant. */
	constexpr double LongestThought = 0.45;
	/** Going faster than this as it began: to a stand first, or, if it is their turn, round into the way to the ramp. */
	constexpr double GoingFrom = 150.0;
	constexpr double StopSeconds = 0.3;
	constexpr double RoundSeconds = 0.45;
	/** One by one: so long between two feet on the ramp, less when many go, so that the last of them is there in time. */
	constexpr double GapOnRamp = 0.27;
	constexpr double LastOnRampAt = 6.2;
	/** Whoever came late has been sitting there for so long. */
	constexpr double SatBefore = 60.0;

	/** Seats: so far apart, the first of each side this far forward; the front edge this far from the middle. */
	constexpr double SeatPitch = 58.0;
	constexpr double FirstSeat = 400.0;
	constexpr double SeatEdge = 82.0;
	/** The two files along the hold, so far from its middle that arms and packs pass each other and the knees of the seated. */
	constexpr double AisleAt = 30.0;
	/** Seated, the run's full pull leans a body this far over (degrees), and a rough runway shakes it this much. */
	constexpr double PullLeans = 6.5;
	constexpr double SeatShakes = 0.8;

	/** The floor someone aboard stands on, in the aircraft's own space, at a place along it: the hold's, the ramp's, the tarmac. */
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

	/** A point someone passes: when, where (in the standing aircraft's own space, height left out) and how fast. */
	struct FPass
	{
		double Time;
		FVector2D At;
		FVector2D Velocity;
	};

	FVector2D Between(const FPass& A, const FPass& B, double Time, FVector2D& OutVelocity)
	{
		const double Length = FMath::Max(B.Time - A.Time, 1e-3);
		const double T = FMath::Clamp((Time - A.Time) / Length, 0.0, 1.0);
		OutVelocity = FMath::CubicInterpDerivative(A.At, A.Velocity * Length, B.At, B.Velocity * Length, T) / Length;
		return FMath::CubicInterp(A.At, A.Velocity * Length, B.At, B.Velocity * Length, T);
	}

	/** The standing aircraft: where everybody boards it. */
	const FTransform& Standing()
	{
		static const FTransform Place(FRotator(0.0, IronveilDeparture::StandYaw, 0.0), IronveilDeparture::ToWorld(IronveilDeparture::Stand, IronveilDeparture::StandsAt));
		return Place;
	}

	double RampFootX()
	{
		return IronveilDeparture::RampHinge - IronveilDeparture::RampLength * FMath::Cos(FMath::DegreesToRadians(IronveilDeparture::RampGroundAngle));
	}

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

	/** Somebody about to set off for the ramp, whatever they were doing: down on the ground, and at a stand. In the standing aircraft's own space. */
	struct FReady
	{
		FJump Jump;
		FVector2D From;
		FVector2D Went;
		/** Where their feet come down, and where and when they stand if they do. */
		FVector2D Down;
		FVector2D Stands;
		double Stops;
		bool bGoing;

		explicit FReady(const FIronveilBoarder& Boarder)
			: Jump(Boarder.From.Z - IronveilDeparture::ToWorld(FVector2D::ZeroVector).Z, Boarder.Speed.Z)
			, From(Standing().InverseTransformPositionNoScale(Boarder.From))
			, Went(Standing().InverseTransformVectorNoScale(FVector(Boarder.Speed.X, Boarder.Speed.Y, 0.0)))
		{
			Down = From + Went * Jump.Lands;
			bGoing = Went.SizeSquared() > FMath::Square(GoingFrom);
			Stops = Jump.Lands + (bGoing ? StopSeconds : 0.0);
			Stands = Down + (bGoing ? Went * (StopSeconds * 0.5) : FVector2D::ZeroVector);
		}
	};

	/** When somebody whose foot is on the ramp at a time is over its hinge, walks, slows down, stands beside their seat and begins to sit. */
	struct FInside
	{
		double Hinge;
		double Walks;
		double Slows;
		double Beside;
		double Sits;

		FInside(double OnFoot, int32 Seat)
		{
			const double Along = IronveilDeparture::SeatInAircraft(Seat).GetLocation().X - BesideSeat - IronveilDeparture::RampHinge;
			Hinge = OnFoot + (IronveilDeparture::RampHinge - RampFootX()) * 2.0 / (RampSpeed + HingeSpeed);
			Walks = Hinge + WalkFrom * 2.0 / (HingeSpeed + WalkSpeed);
			Slows = Walks + FMath::Max(Along - SlowsOver - WalkFrom, 0.0) / WalkSpeed;
			Beside = Slows + SlowsOver * 2.0 / (WalkSpeed + TurnSpeed);
			Sits = Beside + TurnSeconds;
		}
	};
}

FIronveilAirPose IronveilDeparture::AircraftAt(double Seconds)
{
	FIronveilAirPose Pose;
	if (Seconds < RampShut)
	{
		const FArrival& Way = Arrival();
		const FVector2D Gone = Track(Way.Gone, Seconds);
		const FSpot Spot = Way.At(Gone.X);
		const double Height = Track(ApproachHeight, Seconds).X;
		Pose.bOnGround = Seconds >= TouchesDown;
		Pose.Speed = static_cast<float>(Gone.Y);
		Pose.Rolled = FMath::Max(Gone.X - Track(Way.Gone, TouchesDown).X, 0.0);
		const double Air = 1.0 - Eased(TouchesDown - 1.5, TouchesDown + 0.4, Seconds);
		const double Roll = 0.5 * TurnInDegrees * (1.0 - Eased(ApproachFrom + 6.5, ApproachFrom + 13.0, Seconds)) + Air * 1.6 * Waver(Seconds, 3.7, 0.2);
		// On its wheels it nods over the slabs' joints as long as it rolls.
		const double Joints = Pose.bOnGround ? 0.12 * FMath::Min(Gone.Y / TaxiSpeed, 1.0) * Waver(Seconds, 0.9, 0.4) : 0.0;
		Pose.Place = FTransform(FRotator(Track(ApproachNose, Seconds).X + Air * 0.7 * Waver(Seconds, 2.9, 0.6) + Joints, NoseAt(Way, Seconds), Roll),
			ToWorld(Spot.At, StandsAt + Height + Air * 14.0 * Waver(Seconds, 4.3, 0.1)));
		Pose.Flaps = static_cast<float>(1.0 - Eased(Way.StopsAt - 4.0, Way.StopsAt, Seconds) + RunFlaps * Eased(RampCloses, RampShut, Seconds));
		Pose.Gear = static_cast<float>(Eased(1.5, 5.0, Seconds));
		Pose.Ramp = static_cast<float>(FMath::Lerp(FMath::Lerp(RampShutAngle, RampGroundAngle, Eased(RampDown - RampOpeningSeconds, RampDown, Seconds)), RampShutAngle, Eased(RampCloses, RampShut, Seconds)));
		// Power back for the touch, a roar as the propellers brake, and idling until everybody is in; then up for the run.
		const double Braking = Eased(TouchesDown + 0.9, TouchesDown + 1.8, Seconds) * (1.0 - Eased(TouchesDown + 5.0, TouchesDown + 7.0, Seconds));
		Pose.Throttle = static_cast<float>(FMath::Max(0.45 * (1.0 - Eased(TouchesDown - 3.0, TouchesDown - 0.6, Seconds)), 0.75 * Braking) + 0.08 * Eased(Way.StopsAt - 9.0, Way.StopsAt - 7.0, Seconds) * (1.0 - Eased(Way.StopsAt - 3.0, Way.StopsAt, Seconds)) + SpoolUp(Seconds));
		return Pose;
	}
	const double Since = Seconds - RunBegins;
	const FVector2D Run = RunAt(Since);
	const double Height = Seconds > LiftsOff ? Track(ClimbHeight, Seconds).X + FMath::Max(Seconds - LiftsOff - 6.5, 0.0) * 1050.0 : 0.0;
	Pose.bOnGround = Seconds < LiftsOff;
	Pose.Speed = static_cast<float>(Run.Y);
	Pose.Rolled = FMath::Min(Run.X, RunAt(LiftsOff - RunBegins).X);
	const double OnWheels = Pose.bOnGround ? FMath::Clamp(Run.Y / 3000.0, 0.0, 1.0) : 0.0;
	const double Held = Eased(RunBegins - 1.6, RunBegins - 0.3, Seconds) * (1.0 - Eased(RunBegins, RunBegins + 0.6, Seconds));
	const double Up = Eased(LiftsOff, LiftsOff + 2.0, Seconds);
	Pose.Place = FTransform(
		FRotator(Track(TakeOffNose, Seconds).X + OnWheels * 0.16 * Waver(Seconds, 0.62, 0.3) + Held * 0.10 * Waver(Seconds, 0.17, 0.0), -90.0, OnWheels * 0.18 * Waver(Seconds, 0.9, 0.7) + Up * 1.8 * Waver(Seconds, 3.9, 0.35)),
		ToWorld(FVector2D(RunwayX, RunFromY - Run.X), StandsAt + Height + OnWheels * 1.6 * Waver(Seconds, 0.45, 0.1) + Held * 0.8 * Waver(Seconds, 0.13, 0.2)));
	Pose.Flaps = static_cast<float>(RunFlaps);
	Pose.Gear = static_cast<float>(1.0 - Eased(LiftsOff + 1.9, LiftsOff + 5.0, Seconds));
	Pose.Ramp = static_cast<float>(RampShutAngle);
	Pose.Throttle = static_cast<float>(SpoolUp(Seconds));
	return Pose;
}

FTransform IronveilDeparture::SeatInAircraft(int32 Seat)
{
	const int32 Row = FMath::Clamp(Seat, 0, SeatCount - 1) / 2;
	const double Side = Seat % 2 == 0 ? -1.0 : 1.0;
	return FTransform(FRotator(0.0, -90.0 * Side, 0.0), FVector(FirstSeat - Row * SeatPitch, SeatEdge * Side, FloorHeight));
}

FIronveilBoarderPose IronveilDeparture::BoarderAt(const FIronveilBoarder& Boarder, double Seconds)
{
	const double Since = Seconds - BoardingFrom;
	const FTransform Seat = SeatInAircraft(Boarder.Seat);
	const double Side = Boarder.Seat % 2 == 0 ? -1.0 : 1.0;
	const FVector2D SeatAt(Seat.GetLocation());
	const FTransform& Aircraft = Standing();

	// The whole way in the standing aircraft's own space: x ahead, its tail towards the players.
	const bool bLate = Boarder.RampAt < 0.f;
	const double OnFoot = Boarder.RampAt;
	const FInside Inside(OnFoot, Boarder.Seat);
	// With the ramp shut the aircraft goes, and nobody may be left standing where it stood.
	const double Sits = bLate ? -SatBefore : FMath::Min(Inside.Sits, RampShut - BoardingFrom);

	FIronveilBoarderPose Pose;
	Pose.SitsIn = static_cast<float>(Sits - Since);
	Pose.Sitting = static_cast<float>(FMath::SmoothStep(0.0, SitSeconds, Since - Sits));
	Pose.bUnseen = Boarder.Seat >= SeatCount && (bLate || Since >= Inside.Walks);
	if (Since >= Sits)
	{
		// The seat takes them along from here on.
		const FTransform Now = AircraftAt(Seconds).Place;
		Pose.RunDone = 1.f;
		Pose.bAboard = true;
		Pose.Feet = Now.TransformPositionNoScale(FVector(SeatAt + FVector2D(0.0, -BeforeSeat * Side * (1.0 - Pose.Sitting)), FloorHeight));
		Pose.Facing = Now.GetRotation() * Seat.GetRotation();
		Pose.FloorUp = Now.GetRotation().GetUpVector();
		return Pose;
	}

	const FReady Ready(Boarder);
	const double Lands = Ready.Jump.Lands;
	const FVector2D Ahead(1.0, 0.0);
	const FVector2D Queue(RampFootX() - QueueBefore, FileAt * Side);
	const double AtQueue = OnFoot - QueueBefore * 2.0 / (QueueSpeed + RampSpeed);
	TArray<FPass, TInlineAllocator<12>> Passes;
	Passes.Add({ 0.0, Ready.From, Ready.Went });
	Passes.Add({ Lands, Ready.Down, Ready.bGoing ? Ready.Went : FVector2D::ZeroVector });
	double SetsOff = Lands;
	double Pace = 0.0;
	FVector2D Toward;
	const double Far = FVector2D::Distance(Ready.Stands, Queue);
	const double Due = AtQueue - SetsOffOver * 0.5 - Far / WaitsThenRuns;
	if (Ready.bGoing && Due <= Ready.Stops)
	{
		// Their turn already: round into the way to the ramp as they go.
		Pace = FVector2D::Distance(Ready.Down, Queue) / FMath::Max(AtQueue - Lands, 0.2);
		const FVector2D Round = Ready.Down + (Ready.Went + (Queue - Ready.Down).GetSafeNormal() * Pace) * (0.5 * RoundSeconds);
		Pace = FVector2D::Distance(Round, Queue) / FMath::Max(AtQueue - Lands - RoundSeconds, 0.2);
		Toward = (Queue - Round).GetSafeNormal();
		Passes.Add({ Lands + RoundSeconds, Round, Toward * Pace });
	}
	else
	{
		// Off after a moment's thought, later while there is no room on the ramp.
		FRandomStream Random(Boarder.Seat * 7919 + 13);
		// The first draws of seeds in a row are in a row as well.
		Random.GetUnsignedInt();
		const double Thought = Random.FRandRange(0.05f, static_cast<float>(LongestThought));
		SetsOff = FMath::Max3(Lands + Thought, Ready.Stops, Due);
		Pace = Far / FMath::Max(AtQueue - SetsOff - SetsOffOver * 0.5, 0.2);
		Toward = (Queue - Ready.Stands).GetSafeNormal();
		Passes.Add({ Ready.Stops, Ready.Stands, FVector2D::ZeroVector });
		Passes.Add({ SetsOff, Ready.Stands, FVector2D::ZeroVector });
		Passes.Add({ SetsOff + SetsOffOver, Ready.Stands + Toward * FMath::Min(Pace * SetsOffOver * 0.5, Far * 0.5), Toward * Pace });
	}
	const double Foot = RampFootX();
	const double Aisle = AisleAt * Side;
	const double Beside = SeatAt.X - BesideSeat;
	Passes.Add({ AtQueue, Queue, (Toward + Ahead).GetSafeNormal() * FMath::Min(QueueSpeed, Pace) });
	Passes.Add({ OnFoot, FVector2D(Foot, FileAt * Side), Ahead * RampSpeed });
	Passes.Add({ Inside.Hinge, FVector2D(RampHinge, Aisle), Ahead * HingeSpeed });
	Passes.Add({ Inside.Walks, FVector2D(RampHinge + WalkFrom, Aisle), Ahead * WalkSpeed });
	Passes.Add({ Inside.Slows, FVector2D(FMath::Max(Beside - SlowsOver, RampHinge + WalkFrom), Aisle), Ahead * WalkSpeed });
	Passes.Add({ Inside.Beside, FVector2D(Beside, Aisle), Ahead * TurnSpeed });
	Passes.Add({ Sits, SeatAt + FVector2D(0.0, -BeforeSeat * Side), FVector2D(0.0, 20.0 * Side) });

	int32 Next = 1;
	while (Next < Passes.Num() - 1 && Since >= Passes[Next].Time)
	{
		++Next;
	}
	FVector2D Going = FVector2D::ZeroVector;
	const FVector2D At = Between(Passes[Next - 1], Passes[Next], Since, Going);
	const double Ramp = AircraftAt(Seconds).Ramp;
	const double Height = FloorAt(At.X, Ramp);
	const double Rise = At.X < Foot ? 0.0 : (FloorAt(At.X + Going.X * 0.02, Ramp) - Height) / 0.02;
	Pose.RunDone = static_cast<float>(FMath::Clamp((Since - SetsOff) / FMath::Max(AtQueue - SetsOff, 0.1), 0.0, 1.0));
	Pose.bInAir = Since < Lands;
	Pose.Feet = Aircraft.TransformPositionNoScale(FVector(At, Height));
	Pose.Velocity = Aircraft.TransformVectorNoScale(FVector(Going, Rise));
	if (Pose.bInAir)
	{
		const FVector2D Jump = Ready.Jump.At(FMath::Max(Since, 0.0));
		Pose.Feet.Z += Jump.X;
		Pose.Velocity.Z = Jump.Y;
	}
	if (At.X >= Foot && At.X < RampHinge)
	{
		const double Slope = FMath::DegreesToRadians(Ramp);
		Pose.FloorUp = Aircraft.TransformVectorNoScale(FVector(-FMath::Sin(Slope), 0.0, FMath::Cos(Slope)));
	}
	// As they looked until they set off, then along the way they go; beside the seat, round with the back to the wall.
	const FQuat Looked = FRotator(0.0, Boarder.FromYaw, 0.0).Quaternion();
	const FQuat Along = Going.SizeSquared() > 400.0 ? FRotator(0.0, Pose.Velocity.ToOrientationRotator().Yaw, 0.0).Quaternion() : Looked;
	Pose.Facing = Since > Inside.Beside - 0.1
		? FQuat::Slerp(Aircraft.GetRotation(), Aircraft.GetRotation() * Seat.GetRotation(), FMath::SmoothStep(-0.1, TurnSeconds - 0.05, Since - Inside.Beside))
		: FQuat::Slerp(Looked, Along, FMath::SmoothStep(0.0, TurnsIntoRunOver, Since - SetsOff));
	return Pose;
}

FRotator IronveilDeparture::SwayInSeat(int32 Seat, double Seconds)
{
	constexpr double Moment = 0.1;
	const FIronveilAirPose Now = AircraftAt(Seconds);
	const FIronveilAirPose Before = AircraftAt(Seconds - Moment);
	const double Pull = Seconds - Moment > RampShut ? (Now.Speed - Before.Speed) / Moment : 0.0;
	const double Lean = FMath::Clamp(Pull / RunPull, -1.0, 1.0) * PullLeans;
	const double Shaken = (Now.bOnGround ? FMath::Clamp(Now.Speed / 3000.0, 0.0, 1.0) : 0.35) * SeatShakes;
	const double Own = Seat * 0.37;
	// Whoever faces the right wall has the tail to their right.
	const double Side = Seat % 2 == 0 ? 1.0 : -1.0;
	return FRotator(Shaken * Waver(Seconds, 0.7, Own), 0.0, Side * Lean + Shaken * Waver(Seconds, 0.9, Own + 0.5));
}

void IronveilDeparture::PlanBoarding(TArrayView<FIronveilBoarder> Boarders)
{
	const FVector2D Queue(RampFootX() - QueueBefore, 0.0);
	TArray<int32> Order;
	TArray<double> Far;
	for (int32 Index = 0; Index < Boarders.Num(); ++Index)
	{
		Order.Add(Index);
		Far.Add(FVector2D::Distance(FReady(Boarders[Index]).From, Queue));
	}
	Order.Sort([&Far](int32 A, int32 B) { return Far[A] < Far[B]; });
	double Free = 0.0;
	double First = -1.0;
	int32 Seat = 0;
	for (int32 Turn = 0; Turn < Order.Num(); ++Turn)
	{
		FIronveilBoarder& Boarder = Boarders[Order[Turn]];
		// As soon as they can be there at a run, and not before the one ahead has gone up.
		const FReady Ready(Boarder);
		const double Soonest = FMath::Max(Ready.Jump.Lands + LongestThought, Ready.Stops) + 0.2 + FVector2D::Distance(Ready.Stands, Queue) / RunSpeed + QueueBefore * 2.0 / (QueueSpeed + RampSpeed);
		const double Gap = First < 0.0 ? 0.0 : FMath::Min(GapOnRamp, FMath::Max(LastOnRampAt - First, 0.5) / FMath::Max(Order.Num() - 1, 1));
		Free = FMath::Max(Soonest, Free + Gap);
		First = First < 0.0 ? Free : First;
		Boarder.RampAt = static_cast<float>(Free);
		// As far in as they can be in time, as long as there is a seat left for everybody behind them; left and right in turn
		// all the same, so that two of one file are never close behind each other.
		const int32 Latest = SeatCount - (Order.Num() - Turn);
		const int32 InTurn = Seat;
		while (Seat < Latest && FInside(Free, Seat).Sits > RampShut - BoardingFrom)
		{
			++Seat;
		}
		Seat += (Seat - InTurn) % 2 != 0 && Seat < Latest ? 1 : 0;
		Boarder.Seat = static_cast<int8>(Seat < SeatCount ? Seat : SeatCount + Turn % 2);
		++Seat;
	}
}

FTransform IronveilDeparture::WaitingPlace(int32 Index, int32 Count)
{
	// Evenly over the round, as seeds lie in a sunflower, and none quite in line.
	const double Share = (Index + 0.5) / FMath::Max(Count, 1);
	const double Angle = Index * 137.50776;
	const FVector2D At = Waiting + Heading(Angle) * (WaitingRadius * 0.82 * FMath::Sqrt(Share));
	// Toward the end of the runway it comes in over, each a little their own way.
	const double Yaw = 62.0 + 18.0 * FMath::Sin(Index * 2.4);
	return FTransform(FRotator(0.0, Yaw, 0.0), ToWorld(At));
}
