#include "Characters/IronveilBodyFacing.h"

namespace
{
	/** Turning to where the body runs: right round in less than a tenth of a second, with the velocity (degrees a second). */
	constexpr float TravelTurnRate = 2400.f;
	/** Turning to the view to fight: from any way to the aim within three pictures, so the first shot leaves a gun that points there. */
	constexpr float FightTurnRate = 4800.f;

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
	/** Smaller changes of speed than this share of a run are part of running. */
	constexpr float PushFrom = 0.25f;
}

float FIronveilBodyFacing::LeanAt(float Speed, float RunSpeed, float SprintSpeed)
{
	return Speed <= RunSpeed ? FMath::GetMappedRangeValueClamped(FVector2f(0.f, RunSpeed), FVector2f(0.f, RunLean), Speed)
		: FMath::GetMappedRangeValueClamped(FVector2f(RunSpeed, SprintSpeed), FVector2f(RunLean, SprintLean), Speed);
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
	const bool bSteered = !Steering.IsZero();
	bLettingGo = !bSteered && (Speed < TravelSpeedOff || Speed < LastSpeed - StoppingFrom * DeltaSeconds);
	LastSpeed = Speed;
	Carried = FMath::Vector2DInterpTo(Carried, Velocity, DeltaSeconds, CarriedInterpSpeed);

	bFacingView = Input.bFaceView;
	SlowFor = Speed > TravelSpeedOff ? 0.f : SlowFor + DeltaSeconds;
	bRunningFree = !Input.bFaceView && (bRunningFree ? SlowFor < (bSteered ? TurnRoundSeconds : UE_SMALL_NUMBER) : Speed > TravelSpeedOn);
	if (Input.bGoingOver)
	{
		bFacingView = false;
		bRunningFree = true;
		bLettingGo = false;
		SlowFor = 0.f;
		Yaw = FMath::FixedTurn(Yaw, Input.OverYaw, TravelTurnRate * DeltaSeconds);
	}
	else if (Input.bFaceView)
	{
		Yaw = FMath::FixedTurn(Yaw, Input.ViewYaw, FightTurnRate * DeltaSeconds);
	}
	else if (bRunningFree && !bLettingGo)
	{
		const FVector2D Way = bSteered ? Steering : Velocity;
		Yaw = FMath::FixedTurn(Yaw, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X))), TravelTurnRate * DeltaSeconds);
	}

	// The body goes over toward where it is being taken before its weight has followed, and straightens as it has.
	const FVector2D Change = ((Velocity - Carried) / FMath::Max(Input.RunSpeed, 1.f)).GetClampedToMaxSize(1.0);
	// In the air it keeps the run's lean: there is nothing to push against.
	const bool bLeans = bRunningFree && !bLettingGo && !Input.bDropping && !Input.bGoingOver;
	const bool bPushes = bLeans && !Input.bInAir;
	Push = bPushes ? FMath::GetMappedRangeValueClamped(FVector2f(PushFrom, 1.f), FVector2f(0.f, 1.f), static_cast<float>(Change.Size())) : 0.f;
	const float Steady = bLeans ? LeanAt(Speed, Input.RunSpeed, Input.SprintSpeed) : 0.f;
	const FVector2D Wanted = Velocity.GetSafeNormal() * Steady + (bPushes ? Change * PushLean : FVector2D::ZeroVector);
	LeanOverGround = FMath::Vector2DInterpTo(LeanOverGround, Wanted, DeltaSeconds, LeanInterpSpeed);
	double Sine = 0.0;
	double Cosine = 1.0;
	FMath::SinCos(&Sine, &Cosine, FMath::DegreesToRadians(static_cast<double>(Yaw)));
	const float Ahead = static_cast<float>(LeanOverGround | FVector2D(Cosine, Sine));
	Lean = bLeans ? FMath::Clamp(Ahead, Steady - PushLeanAhead, Steady + PushLeanAhead) : Ahead;
	Bank = static_cast<float>(LeanOverGround | FVector2D(-Sine, Cosine));
}
