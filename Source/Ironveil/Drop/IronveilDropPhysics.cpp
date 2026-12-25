#include "Drop/IronveilDropPhysics.h"

#include "Drop/IronveilDropTuning.h"

namespace
{
	/** Offsets of the stick smaller than this do nothing (the touch stick has its own dead zone before it). */
	constexpr float StickNothing = 0.05f;
	/** This much of the stick toward the border counts as steering out over it. */
	constexpr double StickOutward = 0.25;
	/** The stick this far off the canopy's flight (degrees) or more pulls the brakes instead of turning it. */
	constexpr float BrakeDegrees = 130.f;

	/** Eases toward a wanted value by the share an exponential settles in this time: the same at any frame rate. */
	float SettleShare(float Rate, float DeltaSeconds)
	{
		return 1.f - FMath::Exp(-Rate * DeltaSeconds);
	}

	/** How much of a speed toward an edge is left, this far inside it: all, fading to none, then turned back. */
	double KeepAxis(double Speed, double RoomBelow, double RoomAbove, const UIronveilDropTuning& Tuning)
	{
		const double Room = Speed < 0.0 ? RoomBelow : RoomAbove;
		const double Fade = FMath::Max(static_cast<double>(Tuning.BorderFadeFrom - Tuning.BorderFadeTo), 1.0);
		double Kept = Speed * FMath::Clamp((Room - Tuning.BorderFadeTo) / Fade, 0.0, 1.0);
		// Past the line: back in, harder the farther out.
		const double Outside = Tuning.BorderFadeTo - FMath::Min(RoomBelow, RoomAbove);
		if (Outside > 0.0)
		{
			const double Push = Tuning.BorderPushSpeed * FMath::Min(Outside / FMath::Max<double>(Tuning.BorderFadeTo, 1.0), 1.0);
			Kept = RoomBelow < RoomAbove ? FMath::Max(Kept, Push) : FMath::Min(Kept, -Push);
		}
		return Kept;
	}

	FVector Settle(const FVector& From, const FVector2D& Along, float Down, float SideRate, float DownRate, float DeltaSeconds)
	{
		const float Side = SettleShare(SideRate, DeltaSeconds);
		return FVector(FMath::Lerp(From.X, Along.X, Side), FMath::Lerp(From.Y, Along.Y, Side), FMath::Lerp(From.Z, static_cast<double>(-Down), SettleShare(DownRate, DeltaSeconds)));
	}
}

FVector2D IronveilDropPhysics::KeepInside(const FVector& Location, const FVector2D& Speed, const FBorder& Border)
{
	if (!Border.Land.bIsValid)
	{
		return Speed;
	}
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	return FVector2D(
		KeepAxis(Speed.X, Location.X - Border.Land.Min.X, Border.Land.Max.X - Location.X, Tuning),
		KeepAxis(Speed.Y, Location.Y - Border.Land.Min.Y, Border.Land.Max.Y - Location.Y, Tuning));
}

bool IronveilDropPhysics::IsSteeringOut(const FVector& Location, const FVector2D& Stick, const FBorder& Border)
{
	if (!Border.Land.bIsValid)
	{
		return false;
	}
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	const double Held = FMath::Lerp(static_cast<double>(Tuning.BorderFadeTo), static_cast<double>(Tuning.BorderFadeFrom), 0.4);
	return (Stick.X < -StickOutward && Location.X - Border.Land.Min.X < Held) || (Stick.X > StickOutward && Border.Land.Max.X - Location.X < Held)
		|| (Stick.Y < -StickOutward && Location.Y - Border.Land.Min.Y < Held) || (Stick.Y > StickOutward && Border.Land.Max.Y - Location.Y < Held);
}

FVector IronveilDropPhysics::StepFreeFall(const FInput& Input, const FBorder& Border, float DeltaSeconds)
{
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	const float Push = FMath::Min(static_cast<float>(Input.Stick.Size()), 1.f);
	FVector2D Along = FVector2D::ZeroVector;
	float Down = Tuning.Fall.Down;
	if (Input.bDown)
	{
		Down = Tuning.Dive.Down;
		Along = Push > StickNothing ? Input.Stick / Input.Stick.Size() * Tuning.Dive.Forward * Push : FVector2D::ZeroVector;
	}
	else if (Push > StickNothing)
	{
		Down = FMath::Lerp(Tuning.Fall.Down, Tuning.Track.Down, Push);
		Along = Input.Stick / Input.Stick.Size() * Tuning.Track.Forward * Push;
	}
	return Settle(Input.Velocity, KeepInside(Input.Location, Along, Border), Down, Tuning.FallSteerRate, Tuning.FallDownRate, DeltaSeconds);
}

FVector IronveilDropPhysics::StepCanopy(const FInput& Input, const FBorder& Border, float DeltaSeconds)
{
	const UIronveilDropTuning& Tuning = *GetDefault<UIronveilDropTuning>();
	const float Push = FMath::Min(static_cast<float>(Input.Stick.Size()), 1.f);
	// The canopy flies where it is going: its heading is its speed's, so nothing more has to be stored or sent.
	const float Heading = FMath::RadiansToDegrees(FMath::Atan2(Input.Velocity.Y, Input.Velocity.X));
	float NewHeading = Heading;
	FIronveilDropSpeed Wanted = Tuning.CanopyIdle;
	if (Push > StickNothing)
	{
		const float Off = FMath::FindDeltaAngleDegrees(Heading, FMath::RadiansToDegrees(FMath::Atan2(Input.Stick.Y, Input.Stick.X)));
		const bool bBrake = FMath::Abs(Off) >= BrakeDegrees;
		const FIronveilDropSpeed& Full = bBrake ? Tuning.CanopyBrake : Tuning.CanopyGlide;
		Wanted.Down = FMath::Lerp(Wanted.Down, Full.Down, Push);
		Wanted.Forward = FMath::Lerp(Wanted.Forward, Full.Forward, Push);
		if (!bBrake)
		{
			NewHeading += FMath::Clamp(Off, -Tuning.CanopyTurnRate * DeltaSeconds, Tuning.CanopyTurnRate * DeltaSeconds) * Push;
		}
	}
	if (Input.bDown)
	{
		Wanted = Tuning.CanopyFast;
	}
	const float Radians = FMath::DegreesToRadians(NewHeading);
	const FVector2D Way(FMath::Cos(Radians), FMath::Sin(Radians));
	// The speed it has turns with it; only how fast it goes is eased.
	const FVector Turned(Way.X * Input.Velocity.Size2D(), Way.Y * Input.Velocity.Size2D(), Input.Velocity.Z);
	return Settle(Turned, KeepInside(Input.Location, Way * Wanted.Forward, Border), Wanted.Down, Tuning.CanopyRate, Tuning.CanopyRate, DeltaSeconds);
}
