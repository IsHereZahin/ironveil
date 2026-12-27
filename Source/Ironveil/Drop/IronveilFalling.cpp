#include "Drop/IronveilFalling.h"

#include "Math/RandomStream.h"

namespace
{
	/** The stick at its rim takes a falling body this fast over the ground (UIronveilDropTuning::Track); slower than the second it lies still (cm/s). */
	constexpr float TrackSpeed = 2600.f;
	constexpr float StillUnder = 250.f;
	/** A stick nearer to its middle than this asks for nothing. */
	constexpr float StickFrom = 0.12f;
	/** Steered this far round from the view the body falls back, until it is steered less than the second (degrees). */
	const FVector2f FlaresOver(115.f, 95.f);

	/** The body comes round to where it is steered in about twice this long, and to where its canopy flies (seconds). */
	constexpr float ComesRoundSeconds = 0.26f;
	constexpr float FlySeconds = 0.3f;
	/** It leans over by this much of how far it still has to turn, at most so far (degrees), and in about this long: it leans first. */
	constexpr float BankPerDegree = 0.6f;
	constexpr float MostBank = 40.f;
	/** Falling back, a stick held to a side leans it over so far (degrees). */
	constexpr float FlareBank = 24.f;
	constexpr float TrimSeconds = 0.17f;
	constexpr float DiveTrimSeconds = 0.3f;
	/** Nose down gliding, chest up falling back (degrees); the clip of the dive is steep by itself. */
	constexpr float TrackPitch = -24.f;
	constexpr float FlarePitch = 27.f;
	/** Between a fall's speed down (34 m/s) and a dive's (58); seen from outside, it dives from the first of the next two on until it is slower than the second. */
	const FVector2f DiveSpeeds(3700.f, 5200.f);
	const FVector2f DivesOver(4500.f, 4000.f);
	/** Its canopy open, the wind lets go of the limbs within this long (seconds). */
	constexpr float WindEndsWithin = 0.25f;

	/** The wind shakes a forearm or a shin this often a second, and by this much (degrees); hands and feet hang looser, the whole limb is stiffer. */
	const FVector2f ShakesPerSecond(3.f, 6.f);
	constexpr float ForearmShakes = 3.2f;
	constexpr float HandShakes = 5.5f;
	constexpr float ShinShakes = 3.4f;
	constexpr float FootShakes = 4.5f;
	constexpr float LimbShakes = 1.1f;
	/** At a fall's speed, and so much more at a dive's. */
	constexpr float DiveShakesMore = 0.35f;
	/** Slowly, each limb goes its own way to keep the body level (so often a second; cm at the wrist and the ankle), and the body rocks with it (degrees). */
	const FVector2f DriftsPerSecond(0.4f, 0.85f);
	const FVector ArmDrifts(4.0, 9.0, 8.0);
	const FVector LegDrifts(4.0, 9.0, 4.0);
	constexpr float RocksOver = 6.f;
	constexpr float RocksAhead = 4.f;
	constexpr float HeadLooksAbout = 7.f;
	/** One arm is held higher than the other by between these (cm at the wrist: 5 to 8 degrees), one shin so much farther up. */
	const FVector2f UnevenArms(5.f, 7.f);
	const FVector2f UnevenLegs(4.f, 9.f);

	/** Off the ramp the body still tumbles: its limbs are its own from the first of these on, and all of them by the second (seconds). */
	const FVector2f SettlesWithin(0.45f, 1.1f);

	// Where the limbs go, from the shoulder or the hip as the body stands upright: X out, Y the way the belly faces, Z up (cm).
	/** Gliding: swept back like a wing, the legs behind. */
	const FVector TrackHand(37.0, -10.0, -37.0);
	const FVector TrackElbow(42.0, -30.0, -16.0);
	const FVector TrackAnkle(15.0, -9.0, -80.0);
	const FVector TrackKnee(18.0, 60.0, -44.0);
	/** Head down: arms straight along the sides, a little off them, the legs together. */
	const FVector DiveHand(17.0, -13.0, -50.0);
	const FVector DiveElbow(26.0, -36.0, -22.0);
	const FVector DiveAnkle(3.0, -8.0, -83.0);
	const FVector DiveKnee(6.0, 60.0, -42.0);

	// Into a turn: from there, for the side it turns to and for the other.
	const FVector InnerHand(-10.0, 17.0, -13.0);
	const FVector OuterHand(3.0, -10.0, 9.0);
	const FVector InnerAnkle(1.0, 14.0, 5.0);
	const FVector OuterAnkle(5.0, 2.0, -11.0);
	constexpr float ChestIntoTurn = 9.f;
	constexpr float HeadIntoTurn = 20.f;

	float GetWave(double Cycles)
	{
		return static_cast<float>(FMath::Sin(UE_DOUBLE_TWO_PI * FMath::Frac(Cycles)));
	}

	float GetYawOf(const FVector2D& Way)
	{
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X)));
	}
}

void FIronveilFalling::FTrim::Follow(float Target, float Seconds, float DeltaSeconds)
{
	FMath::CriticallyDampedSmoothing(Value, Rate, Target, 0.f, DeltaSeconds, Seconds);
}

void FIronveilFalling::Begin(float FacingYaw, uint32 Own)
{
	*this = FIronveilFalling();
	Yaw = FacingYaw;
	FRandomStream Random(static_cast<int32>(Own * 7919u + 17u));
	// The first draws of seeds in a row are in a row as well.
	Random.GetUnsignedInt();
	for (FGust& Gust : Gusts)
	{
		Gust.ShakeHertz = FVector2f(Random.FRandRange(ShakesPerSecond.X, ShakesPerSecond.Y), Random.FRandRange(ShakesPerSecond.X, ShakesPerSecond.Y));
		Gust.DriftHertz = Random.FRandRange(DriftsPerSecond.X, DriftsPerSecond.Y);
		Gust.Phase = FVector3f(Random.FRand(), Random.FRand(), Random.FRand());
	}
	const float High = Random.FRandRange(UnevenArms.X, UnevenArms.Y);
	const float Bent = Random.FRandRange(UnevenLegs.X, UnevenLegs.Y);
	HighArm = Random.FRand() < 0.5f ? High : -High;
	BentKnee = Random.FRand() < 0.5f ? Bent : -Bent;
}

void FIronveilFalling::Fall(const FInput& Input, float DeltaSeconds)
{
	Age += DeltaSeconds;
	LastFlightYaw.Reset();
	const float Down = static_cast<float>(-Input.Velocity.Z);
	const float Fast = FMath::GetMappedRangeValueClamped(DiveSpeeds, FVector2f(0.f, 1.f), Down);
	bDiving = Input.bDives.IsSet() ? Input.bDives.GetValue() : Down > (bDiving ? DivesOver.Y : DivesOver.X);
	Dives.Follow(Input.bDives.IsSet() ? (bDiving ? 1.f : 0.f) : Fast, DiveTrimSeconds, DeltaSeconds);
	Blown += DeltaSeconds * (1.f + DiveShakesMore * Fast);
	Wind = 1.f;

	const FVector2D Going = FVector2D(Input.Velocity) / TrackSpeed;
	const FVector2D Steered = Input.Stick.IsSet() ? Input.Stick.GetValue() : Going;
	const float Hard = FMath::Min(static_cast<float>(Steered.Size()), 1.f);
	const bool bSteered = Hard > (Input.Stick.IsSet() ? StickFrom : StillUnder / TrackSpeed);
	const float OffView = bSteered ? FRotator::NormalizeAxis(GetYawOf(Steered) - Input.ViewYaw) : 0.f;
	bFlaring = bSteered && FMath::Abs(OffView) > (bFlaring ? FlaresOver.Y : FlaresOver.X);

	const float Wanted = bFlaring ? Input.ViewYaw : bSteered ? GetYawOf(Steered) : Yaw;
	float Left = FRotator::NormalizeAxis(Wanted - Yaw);
	const float Leans = bFlaring ? FlareBank * FMath::Sin(FMath::DegreesToRadians(OffView)) : FMath::Clamp(Left * BankPerDegree, -MostBank, MostBank);
	Bank.Follow(Leans, TrimSeconds, DeltaSeconds);
	Tracks.Follow(bFlaring || !bSteered ? 0.f : Hard, TrimSeconds, DeltaSeconds);
	LeansBack.Follow(bFlaring ? Hard : 0.f, TrimSeconds, DeltaSeconds);

	FMath::CriticallyDampedSmoothing(Left, LeftRate, 0.f, 0.f, DeltaSeconds, ComesRoundSeconds);
	Yaw = FRotator::NormalizeAxis(Wanted - Left);
}

void FIronveilFalling::Fly(float FlightYaw, float DeltaSeconds)
{
	Age += DeltaSeconds;
	Blown += DeltaSeconds;
	Wind = FMath::Max(Wind - DeltaSeconds / WindEndsWithin, 0.f);
	// It goes round with the flight; only what it faced beside it at the opening is made good in its own time.
	float Left = FRotator::NormalizeAxis((LastFlightYaw.IsSet() ? LastFlightYaw.GetValue() : FlightYaw) - Yaw);
	FMath::CriticallyDampedSmoothing(Left, LeftRate, 0.f, 0.f, DeltaSeconds, FlySeconds);
	Yaw = FRotator::NormalizeAxis(FlightYaw - Left);
	LastFlightYaw = FlightYaw;
}

FRotator FIronveilFalling::GetLean() const
{
	const float Pitch = TrackPitch * Tracks.Value * (1.f - Dives.Value * 0.6f) + FlarePitch * LeansBack.Value;
	return FRotator(Pitch + RocksAhead * GetDrift(EPart::Trunk, 0), 0.f, Bank.Value + RocksOver * GetDrift(EPart::Trunk, 1));
}

float FIronveilFalling::GetShake(EPart Part, int32 Number) const
{
	const FGust& Gust = Gusts[static_cast<int32>(Part)];
	const float Swells = 0.7f + 0.3f * GetDrift(Part, 1 - Number);
	const double Hertz = Number == 0 ? Gust.ShakeHertz.X : Gust.ShakeHertz.Y;
	return Swells * GetWave(Blown * Hertz + Gust.Phase[Number]);
}

float FIronveilFalling::GetDrift(EPart Part, int32 Number) const
{
	// Two waves of no common measure: it never comes back to where it was.
	constexpr double Second = 1.618;
	const FGust& Gust = Gusts[static_cast<int32>(Part)];
	const double Cycles = Blown * Gust.DriftHertz * (Number == 0 ? 1.0 : 0.83) + Gust.Phase[Number + 1];
	return 0.62f * GetWave(Cycles) + 0.38f * GetWave(Cycles * Second + Gust.Phase.X);
}

FIronveilBodyTouch::FLimb FIronveilFalling::GetArm(bool bLeft, float Settled) const
{
	const EPart Part = bLeft ? EPart::LeftArm : EPart::RightArm;
	FIronveilBodyTouch::FLimb Arm;
	Arm.bOff = false;
	const float Dive = Dives.Value;
	Arm.Share = Settled * (1.f - (1.f - Tracks.Value) * (1.f - Dive));
	Arm.End = FMath::Lerp(TrackHand, DiveHand, Dive);
	Arm.Joint = FMath::Lerp(TrackElbow, DiveElbow, Dive);

	// The more it is held to its way, the less it feels about for the air.
	const float Free = Settled * (1.f - 0.45f * Tracks.Value) * (1.f - 0.75f * Dive);
	const float Turns = FMath::Clamp(Bank.Value / MostBank, -1.f, 1.f);
	const bool bInner = (Turns < 0.f) == bLeft;
	Arm.Shift = ArmDrifts * FVector(GetDrift(Part, 1), GetDrift(Part, 0), GetDrift(Part, 1)) * Free
		+ FVector(0.0, -0.4, 1.0) * (0.5f * (bLeft ? HighArm : -HighArm) * Free)
		+ (bInner ? InnerHand : OuterHand) * (FMath::Abs(Turns) * Settled);

	const float Shakes = Wind * (1.f + DiveShakesMore * Dive);
	const float First = GetShake(Part, 0) * Shakes;
	const float Next = GetShake(Part, 1) * Shakes;
	Arm.Upper = FVector(0.4f * Next, First, 0.6f * Next) * LimbShakes;
	Arm.Lower = FVector(0.5f * First, Next, 0.7f * First) * ForearmShakes;
	Arm.Tip = FVector(0.4f * Next, First, 0.8f * Next) * HandShakes;
	return Arm;
}

FIronveilBodyTouch::FLimb FIronveilFalling::GetLeg(bool bLeft, float Settled) const
{
	const EPart Part = bLeft ? EPart::LeftLeg : EPart::RightLeg;
	FIronveilBodyTouch::FLimb Leg;
	Leg.bOff = false;
	const float Dive = Dives.Value;
	Leg.Share = Settled * (1.f - (1.f - Tracks.Value) * (1.f - Dive));
	Leg.End = FMath::Lerp(TrackAnkle, DiveAnkle, Dive);
	Leg.Joint = FMath::Lerp(TrackKnee, DiveKnee, Dive);

	const float Free = Settled * (1.f - 0.5f * Tracks.Value) * (1.f - 0.7f * Dive);
	const float Turns = FMath::Clamp(Bank.Value / MostBank, -1.f, 1.f);
	const bool bInner = (Turns < 0.f) == bLeft;
	Leg.Shift = LegDrifts * FVector(GetDrift(Part, 1), GetDrift(Part, 0), GetDrift(Part, 1)) * Free
		+ FVector(0.0, -0.5, 1.0) * (0.5f * (bLeft ? BentKnee : -BentKnee) * Free)
		+ (bInner ? InnerAnkle : OuterAnkle) * (FMath::Abs(Turns) * Settled);

	const float Shakes = Wind * (1.f + DiveShakesMore * Dive);
	const float First = GetShake(Part, 0) * Shakes;
	const float Next = GetShake(Part, 1) * Shakes;
	Leg.Upper = FVector(0.f, First, 0.5f * Next) * LimbShakes;
	Leg.Lower = FVector(0.f, Next, 0.7f * First) * ShinShakes;
	Leg.Tip = FVector(0.5f * First, First, 0.4f * Next) * FootShakes;
	return Leg;
}

FIronveilBodyTouch FIronveilFalling::GetTouch() const
{
	const float Settled = FMath::SmoothStep(SettlesWithin.X, SettlesWithin.Y, Age) * FMath::SmoothStep(0.f, 1.f, Wind);
	const float Turns = FMath::Clamp(Bank.Value / MostBank, -1.f, 1.f) * Settled;
	FIronveilBodyTouch Touch;
	Touch.bOff = !IsBlown();
	Touch.bInAir = true;
	Touch.LeftArm = GetArm(/*bLeft*/ true, Settled);
	Touch.RightArm = GetArm(/*bLeft*/ false, Settled);
	Touch.LeftLeg = GetLeg(/*bLeft*/ true, Settled);
	Touch.RightLeg = GetLeg(/*bLeft*/ false, Settled);
	Touch.Chest = FVector(ChestIntoTurn * Turns, 1.2f * GetShake(EPart::Trunk, 0) * Wind, 0.0);
	Touch.Head = FVector(HeadIntoTurn * Turns + HeadLooksAbout * GetDrift(EPart::Trunk, 0) * Settled, 0.0, 0.0);
	return Touch;
}
