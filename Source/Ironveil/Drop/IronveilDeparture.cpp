#include "Drop/IronveilDeparture.h"

namespace IronveilDepartureDetail
{
	using namespace IronveilDropClock;

	/** A value over time through these points, with the slope it has at each. */
	struct FTrackKey
	{
		double Time;
		double Value;
		double Slope;
	};

	/** The value at a time; held at both ends. */
	double Track(TConstArrayView<FTrackKey> Keys, double Time)
	{
		if (Time <= Keys[0].Time)
		{
			return Keys[0].Value;
		}
		for (int32 Index = 1; Index < Keys.Num(); ++Index)
		{
			const FTrackKey& A = Keys[Index - 1];
			const FTrackKey& B = Keys[Index];
			if (Time < B.Time)
			{
				const double Length = B.Time - A.Time;
				return FMath::CubicInterp(A.Value, A.Slope * Length, B.Value, B.Slope * Length, (Time - A.Time) / Length);
			}
		}
		return Keys.Last().Value;
	}

	double Eased(double From, double To, double Time) { return FMath::SmoothStep(From, To, Time); }

	/** A little unsteadiness that never repeats within the scene, -1 to 1. */
	double Waver(double Time, double Seconds, double Phase)
	{
		return 0.6 * FMath::Sin(UE_DOUBLE_TWO_PI * (Time / Seconds + Phase)) + 0.4 * FMath::Sin(UE_DOUBLE_TWO_PI * (Time / (Seconds * 0.43) + Phase * 2.7));
	}

	// -- The way out of the hall, along the middle of the apron.

	/** How far it has rolled (cm), how fast it is (cm/s) and how hard it is pulled (cm/s2). */
	struct FRolling
	{
		double Gone = 0.0;
		double Speed = 0.0;
		double Pull = 0.0;
	};

	/** A heavy aircraft let go gently, up to a slow taxi, and braked before the players: an even pull, softly begun and ended. */
	class FWayOut
	{
	public:
		FWayOut()
		{
			// As fast on the way as it has to be to stand there in time.
			double Low = 300.0;
			double High = 900.0;
			for (int32 Step = 0; Step < 40; ++Step)
			{
				const double Middle = (Low + High) * 0.5;
				Lay(Middle);
				(At(IronveilDropClock::Stands - RollsFrom).Gone < IronveilDeparture::StandX - IronveilDeparture::HallX ? Low : High) = Middle;
			}
			Lay(Low);
		}

		FRolling At(double Since) const
		{
			FRolling Now;
			for (const FPart& Part : Parts)
			{
				const double For = FMath::Clamp(Since, 0.0, Part.Lasts);
				const double Grows = (Part.To - Part.From) / Part.Lasts;
				Now.Gone += Now.Speed * For + Part.From * For * For / 2.0 + Grows * For * For * For / 6.0;
				Now.Speed += Part.From * For + Grows * For * For / 2.0;
				Now.Pull = Part.From + Grows * For;
				if (Since < Part.Lasts)
				{
					return Now;
				}
				Since -= Part.Lasts;
			}
			Now.Speed = 0.0;
			Now.Pull = 0.0;
			return Now;
		}

		/** How hard the brakes still hold as it comes to a stand (cm/s2). */
		static constexpr double HeldAtLast = 50.0;

	private:
		static constexpr double Pulls = 62.0;
		static constexpr double Brakes = 82.0;
		static constexpr double Softly = 1.2;
		static constexpr double LetsGo = 0.9;

		/** So long, pulled so hard at its beginning and at its end. */
		struct FPart
		{
			double Lasts;
			double From;
			double To;
		};

		void Lay(double Top)
		{
			const double Pulled = (Top - Pulls * Softly) / Pulls;
			const double Braked = (Top - Brakes * Softly * 0.5 - (Brakes + HeldAtLast) * 0.5 * LetsGo) / Brakes;
			const double Even = IronveilDropClock::Stands - RollsFrom - Pulled - Braked - 3.0 * Softly - LetsGo;
			Parts[0] = { Softly, 0.0, Pulls };
			Parts[1] = { Pulled, Pulls, Pulls };
			Parts[2] = { Softly, Pulls, 0.0 };
			Parts[3] = { FMath::Max(Even, 0.01), 0.0, 0.0 };
			Parts[4] = { Softly, 0.0, -Brakes };
			Parts[5] = { Braked, -Brakes, -Brakes };
			Parts[6] = { LetsGo, -Brakes, -HeldAtLast };
		}

		FPart Parts[7];
	};

	const FWayOut& GetWayOut()
	{
		static const FWayOut Way;
		return Way;
	}

	/** How far the nose goes up with the pull, and dips with the brakes (degrees for a cm/s2); once it stands, it rocks out. */
	constexpr double NoseGives = 0.012;
	constexpr double RocksEvery = 1.15;
	constexpr double RocksOut = 0.45;
	/** The gate's rails, and the wheels that go over them: where they stand before the aircraft's middle. */
	constexpr double RailsX = -285.0;
	constexpr double NoseWheelX = 812.0;
	constexpr double RailWide = 45.0;

	double Over(double Away) { return FMath::Exp(-FMath::Square(Away / RailWide)); }

	// -- The way up.

	/** Gathering speed evenly once the engines have taken hold. */
	constexpr double RunPull = 485.0;
	constexpr double PullSeconds = 1.6;
	constexpr double AirPull = 190.0;

	/** How far it has run, and how fast it is, so long after the brakes were let go. */
	FVector2D RunAt(double Since)
	{
		constexpr double Off = LiftsOff - RunBegins;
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
		{ RunBegins - 1.8, 0.0, 0.0 }, { RunBegins - 0.1, -0.7, 0.0 }, { RunBegins + 0.9, 0.5, 0.0 }, { RunBegins + 2.2, 0.2, 0.0 },
		{ LiftsOff - 1.9, 0.2, 0.3 }, { LiftsOff, 6.5, 2.2 }, { LiftsOff + 1.8, 9.5, 0.6 }, { LiftsOff + 5.0, 10.5, 0.0 } };
	const FTrackKey ClimbHeight[] = { { LiftsOff, 0.0, 0.0 }, { LiftsOff + 2.0, 420.0, 470.0 }, { LiftsOff + 6.5, 4300.0, 1050.0 } };
	constexpr double ClimbsOn = 1050.0;

	/** Off in the hall with some power, kept rolling with little; then from idling to full power, before the brakes are let go. */
	double ThrottleAt(double Seconds)
	{
		const double Rolls = Eased(RollsFrom - 1.0, RollsFrom + 0.6, Seconds) * FMath::Lerp(0.34, 0.12, Eased(RollsFrom + 4.5, RollsFrom + 8.0, Seconds)) * (1.0 - Eased(IronveilDropClock::Stands - 7.5, IronveilDropClock::Stands - 5.0, Seconds));
		return Rolls + Eased(RunBegins - 2.2, RunBegins + 0.4, Seconds);
	}
	/** Flaps out for the run, while the ramp closes. */
	constexpr double RunFlaps = 0.4;

	/** Seats: so far apart, the first of each side this far forward; the front edge this far from the middle. */
	constexpr double SeatPitch = 58.0;
	constexpr double FirstSeat = 400.0;
	constexpr double SeatEdge = 82.0;
}

double FIronveilDepartureSite::GroundAt(double X) const
{
	const double On = FMath::Max(X - IronveilDeparture::ApronEnd, 0.0);
	return Rise * (On < IronveilDeparture::StripBend ? On * On / (2.0 * IronveilDeparture::StripBend) : On - IronveilDeparture::StripBend * 0.5);
}

double FIronveilDepartureSite::SlopeAt(double X) const
{
	return Rise * FMath::Clamp((X - IronveilDeparture::ApronEnd) / IronveilDeparture::StripBend, 0.0, 1.0);
}

double IronveilDeparture::GetRampFoot()
{
	static const double Foot = RampHinge - RampLength * FMath::Cos(FMath::DegreesToRadians(RampGroundAngle));
	return Foot;
}

double IronveilDeparture::GetAlong(const FVector2D& Place)
{
	/** Nobody in the hold or on the ramp is farther to a side than this. */
	constexpr double Inside = 200.0;
	/** Nothing of the ramp or of the edge over it concerns a body this far before its foot. */
	constexpr double Before = 300.0;
	return FMath::Abs(Place.Y) <= Inside ? Place.X : FMath::Min(Place.X, GetRampFoot() - Before);
}

FIronveilAirPose IronveilDeparture::AircraftAt(const FIronveilDeparture& Departure, double Seconds)
{
	using namespace IronveilDepartureDetail;

	const FIronveilDepartureSite& Site = Departure.Site;
	const FRolling Out = GetWayOut().At(Seconds - RollsFrom);
	const FVector2D Run = RunAt(Seconds - RunBegins);
	const double X = HallX + Out.Gone + Run.X;
	const double InTheAir = Seconds - LiftsOff;

	FIronveilAirPose Pose;
	Pose.bOnGround = InTheAir < 0.0;
	Pose.Speed = static_cast<float>(Out.Speed + Run.Y);
	Pose.Rolled = Out.Gone + FMath::Min(Run.X, RunAt(LiftsOff - RunBegins).X);
	Pose.Throttle = static_cast<float>(ThrottleAt(Seconds));
	Pose.Gear = static_cast<float>(1.0 - Eased(LiftsOff + 1.9, LiftsOff + 5.0, Seconds));
	Pose.Flaps = static_cast<float>(RunFlaps * Eased(Departure.RampCloses, Departure.GetRampShut(), Seconds));
	Pose.Ramp = static_cast<float>(FMath::Lerp(FMath::Lerp(RampShutAngle, RampGroundAngle, Eased(RampOpens, IronveilDropClock::RampDown, Seconds)), RampShutAngle, Eased(Departure.RampCloses, Departure.GetRampShut(), Seconds)));

	// Out of the hall: the nose gives with pull and brakes, wheels go over the gate's rails and the slabs' joints.
	const double Stood = Seconds - IronveilDropClock::Stands;
	const double Rocks = Stood < 0.0 ? Out.Pull : -FWayOut::HeldAtLast * FMath::Exp(-Stood / RocksOut) * FMath::Cos(UE_DOUBLE_TWO_PI * Stood / RocksEvery);
	const double Rolls = FMath::Min(Out.Speed / 460.0, 1.0);
	const double Joints = 0.10 * Rolls * Waver(Seconds, 0.9, 0.4);
	const double NoseOut = NoseGives * Rocks + Joints + 0.25 * Over(X + NoseWheelX - RailsX) - 0.12 * Over(X - RailsX);
	const double HighOut = 1.6 * Over(X - RailsX);

	// Down the strip and off it. In the air it goes on from the strip's own rise, so that nothing bends as it leaves the ground.
	const double OnWheels = Pose.bOnGround ? FMath::Clamp(Run.Y / 3000.0, 0.0, 1.0) : 0.0;
	const double Held = Eased(RunBegins - 1.6, RunBegins - 0.3, Seconds) * (1.0 - Eased(RunBegins, RunBegins + 0.6, Seconds));
	const double Up = Eased(LiftsOff, LiftsOff + 2.0, Seconds);
	const double Climbed = InTheAir > 0.0 ? Track(ClimbHeight, Seconds) + FMath::Max(InTheAir - 6.5, 0.0) * ClimbsOn : 0.0;
	const double Lies = FMath::RadiansToDegrees(FMath::Atan((Site.SlopeAt(X) + Site.SlopeAt(X + NoseWheelX)) * 0.5)) * (1.0 - Up);

	const FRotator Attitude(Lies + NoseOut + Track(TakeOffNose, Seconds) + OnWheels * 0.16 * Waver(Seconds, 0.62, 0.3) + Held * 0.10 * Waver(Seconds, 0.17, 0.0), 0.0,
		Rolls * 0.14 * Waver(Seconds, 1.7, 0.2) + OnWheels * 0.18 * Waver(Seconds, 0.9, 0.7) + Up * 1.8 * Waver(Seconds, 3.9, 0.35));
	const double Height = Site.GroundAt(X) + StandsAt + HighOut + Climbed + OnWheels * 1.6 * Waver(Seconds, 0.45, 0.1) + Held * 0.8 * Waver(Seconds, 0.13, 0.2);
	Pose.Place = FTransform(Attitude, FVector(X, 0.0, Height)) * Site.GetWorld();
	return Pose;
}

FTransform IronveilDeparture::AircraftOnStand(const FIronveilDepartureSite& Site)
{
	return FTransform(FVector(StandX, 0.0, StandsAt)) * Site.GetWorld();
}

FTransform IronveilDeparture::SeatInAircraft(int32 Seat)
{
	using namespace IronveilDepartureDetail;

	const int32 Row = FMath::Clamp(Seat, 0, SeatCount - 1) / 2;
	const double Side = Seat % 2 == 0 ? -1.0 : 1.0;
	return FTransform(FRotator(0.0, -90.0 * Side, 0.0), FVector(FirstSeat - Row * SeatPitch, SeatEdge * Side, FloorHeight));
}

FTransform IronveilDeparture::WaitingPlace(const FIronveilDepartureSite& Site, int32 Index, int32 Count)
{
	// Evenly over the round, as seeds lie in a sunflower, and none quite in line.
	const double Share = (Index + 0.5) / FMath::Max(Count, 1);
	const FVector2D At = Waiting + FVector2D(1.0, 0.0).GetRotated(Index * 137.50776) * (WaitingRadius * 0.82 * FMath::Sqrt(Share));
	// Toward the gate, each a little their own way.
	const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(-At.Y, -At.X)) + 14.0 * FMath::Sin(Index * 2.4);
	return FTransform(FRotator(0.0, Yaw, 0.0), FVector(At, 0.0)) * Site.GetWorld();
}
