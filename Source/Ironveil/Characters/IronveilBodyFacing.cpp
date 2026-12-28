#include "Characters/IronveilBodyFacing.h"

namespace
{
	/** Turning to where the body runs: right round in less than a tenth of a second, with the velocity (degrees a second). */
	constexpr float TravelTurnRate = 2400.f;
	/** Turning to the view to fight: from any way to the aim within three pictures, so the first shot leaves a gun that points there. */
	constexpr float FightTurnRate = 4800.f;
	/** Lying down with nobody to fight the same turn takes this long, however far (seconds): the first part of the way down. */
	constexpr float LyingTurnSeconds = 0.09f;

	/**
	 * Down on the ground out of the air the feet have to come round first: a turn of more than so much that begins within
	 * so long after it is taken on them, for so long at a quarter and at half of a circle (degrees, seconds).
	 */
	constexpr float LandedTurnFrom = 45.f;
	constexpr float LandedTurnWithin = 0.25f;
	const FVector2f LandedTurns(90.f, 180.f);
	const FVector2f LandedTurnSeconds(0.2f, 0.28f);

	/** Slower than this (cm/s) the body keeps facing the way it did; the run pose starts and ends round it. */
	constexpr float TravelSpeedOn = 90.f;
	constexpr float TravelSpeedOff = 50.f;
	/** Turned right round, a run passes through standing still; steered on for no longer than this it is one run. */
	constexpr float TurnRoundSeconds = 0.1f;
	/** Losing speed faster than this with the stick let go is stopping (cm/s^2). */
	constexpr float StoppingFrom = 1000.f;

	constexpr float RunLean = 9.f;
	constexpr float SprintLean = 14.f;
	/** Into a start or a turn, on top of the run's own. */
	constexpr float PushLean = 17.f;
	/** How much of that goes along the body: more, and the leading foot would go through the ground. */
	constexpr float PushLeanAhead = 8.f;
	/** How quickly the body throws itself over, and how quickly its weight comes round after the velocity (per second). */
	constexpr float LeanInterpSpeed = 24.f;
	constexpr float CarriedInterpSpeed = 9.f;
	/** Led along a way, it comes round to it from where it faced (per second). */
	constexpr float LedInterpSpeed = 9.f;
	/** Smaller changes of speed than this share of a run are part of running. */
	constexpr float PushFrom = 0.25f;
}

float FIronveilBodyFacing::LeanAt(float Speed, float RunSpeed, float SprintSpeed)
{
	return Speed <= RunSpeed ? FMath::GetMappedRangeValueClamped(FVector2f(0.f, RunSpeed), FVector2f(0.f, RunLean), Speed)
		: FMath::GetMappedRangeValueClamped(FVector2f(RunSpeed, SprintSpeed), FVector2f(RunLean, SprintLean), Speed);
}

void FIronveilBodyFacing::TurnToRun(float Way, float DeltaSeconds)
{
	const float Off = static_cast<float>(FMath::FindDeltaAngleDegrees(Yaw, Way));
	if (TurnsIn <= 0.f && DownFor < LandedTurnWithin && FMath::Abs(Off) > LandedTurnFrom)
	{
		TurnSeconds = FMath::GetMappedRangeValueClamped(LandedTurns, LandedTurnSeconds, FMath::Abs(Off));
		TurnsIn = TurnSeconds;
	}
	if (TurnsIn <= 0.f)
	{
		Yaw = FMath::FixedTurn(Yaw, Way, TravelTurnRate * DeltaSeconds);
		return;
	}
	// Slowly, quickly and slowly again, there in time wherever the stick goes meanwhile.
	auto GetLeft = [this](float Seconds) { return FMath::SmoothStep(0.f, TurnSeconds, Seconds); };
	const float Before = GetLeft(TurnsIn);
	TurnsIn = FMath::Max(TurnsIn - DeltaSeconds, 0.f);
	TurnLeft = Off * GetLeft(TurnsIn) / FMath::Max(Before, UE_SMALL_NUMBER);
	Yaw = FRotator::NormalizeAxis(Way - TurnLeft);
}

void FIronveilBodyFacing::TurnToView(const FInput& Input, float DeltaSeconds)
{
	const bool bLiesDown = Input.bLiesAtEase && !bWasAtEase;
	bWasAtEase = Input.bLiesAtEase;
	const float Off = FMath::Abs(static_cast<float>(FMath::FindDeltaAngleDegrees(Yaw, Input.ViewYaw)));
	LyingTurnRate = !Input.bLiesAtEase ? 0.f : bLiesDown ? Off / LyingTurnSeconds : LyingTurnRate;
	const float Rate = LyingTurnRate > 0.f ? LyingTurnRate : FightTurnRate;
	Yaw = FMath::FixedTurn(Yaw, Input.ViewYaw, Rate * DeltaSeconds);
	// Round once, it follows the view as closely as ever.
	LyingTurnRate = Off > Rate * DeltaSeconds ? LyingTurnRate : 0.f;
}

void FIronveilBodyFacing::Update(const FInput& Input, float DeltaSeconds)
{
	const FVector2D Velocity(Input.Velocity);
	const float Speed = static_cast<float>(Velocity.Size());
	if (!bPlaced)
	{
		Yaw = Input.ViewYaw;
		Carried = Velocity;
		LastSpeed = Speed;
		bPlaced = true;
	}
	const FVector2D Steering = FVector2D(Input.Steering).GetSafeNormal();
	const bool bSteered = !Steering.IsZero() || (Input.LedYaw.IsSet() && Speed > TravelSpeedOff);
	bLettingGo = !bSteered && (Speed < TravelSpeedOff || Speed < LastSpeed - StoppingFrom * DeltaSeconds);
	LastSpeed = Speed;
	Carried = FMath::Vector2DInterpTo(Carried, Velocity, DeltaSeconds, CarriedInterpSpeed);

	bFacingView = Input.bFaceView;
	SlowFor = Speed > TravelSpeedOff ? 0.f : SlowFor + DeltaSeconds;
	DownFor = Input.bDropping ? 0.f : DownFor + DeltaSeconds;
	const float TurnedBefore = TurnsIn;
	TurnLeft = 0.f;
	bRunningFree = !Input.bFaceView && (bRunningFree ? SlowFor < (bSteered ? TurnRoundSeconds : UE_SMALL_NUMBER) : Speed > TravelSpeedOn);
	if (Input.bGoingOver)
	{
		bFacingView = false;
		bRunningFree = true;
		bLettingGo = false;
		SlowFor = 0.f;
		Yaw = FMath::FixedTurn(Yaw, Input.OverYaw, TravelTurnRate * DeltaSeconds);
	}
	else if (Input.LedYaw.IsSet())
	{
		LedOff = bLed ? FMath::FInterpTo(LedOff, 0.f, DeltaSeconds, LedInterpSpeed) : FRotator::NormalizeAxis(Yaw - Input.LedYaw.GetValue());
		Yaw = FRotator::NormalizeAxis(Input.LedYaw.GetValue() + LedOff);
	}
	else if (Input.bFaceView)
	{
		TurnToView(Input, DeltaSeconds);
	}
	else if (bRunningFree && !bLettingGo)
	{
		const FVector2D Way = bSteered ? Steering : Velocity;
		TurnToRun(static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X))), DeltaSeconds);
	}
	// To fight, over a wall or with the stick let go it is over at once.
	TurnsIn = TurnsIn < TurnedBefore || TurnedBefore <= 0.f ? TurnsIn : 0.f;

	bLed = Input.LedYaw.IsSet();
	bWasAtEase = bWasAtEase && Input.bFaceView;

	// The body goes over toward where it is being taken before its weight has followed, and straightens as it has.
	const FVector2D Change = ((Velocity - Carried) / FMath::Max(Input.RunSpeed, 1.f)).GetClampedToMaxSize(1.0);
	// In the air it keeps the run's lean: there is nothing to push against.
	const bool bLeans = bRunningFree && !bLettingGo && !Input.bDropping && !Input.bGoingOver;
	const bool bPushes = bLeans && !Input.bInAir;
	Push = bPushes ? FMath::GetMappedRangeValueClamped(FVector2f(PushFrom, 1.f), FVector2f(0.f, 1.f), static_cast<float>(Change.Size())) : 0.f;
	const float Steady = bLeans && !Input.bCrouched ? LeanAt(Speed, Input.RunSpeed, Input.SprintSpeed) : 0.f;
	// Still coming round to the way it runs, it leans that way all the same.
	const float SteadyAhead = Steady * FMath::Cos(FMath::DegreesToRadians(TurnLeft));
	const FVector2D Wanted = Velocity.GetSafeNormal() * Steady + (bPushes ? Change * PushLean : FVector2D::ZeroVector);
	LeanOverGround = FMath::Vector2DInterpTo(LeanOverGround, Wanted, DeltaSeconds, LeanInterpSpeed);
	double Sine = 0.0;
	double Cosine = 1.0;
	FMath::SinCos(&Sine, &Cosine, FMath::DegreesToRadians(static_cast<double>(Yaw)));
	const float Ahead = static_cast<float>(LeanOverGround | FVector2D(Cosine, Sine));
	Lean = bLeans ? FMath::Clamp(Ahead, SteadyAhead - PushLeanAhead, SteadyAhead + PushLeanAhead) : Ahead;
	Bank = static_cast<float>(LeanOverGround | FVector2D(-Sine, Cosine));
}
