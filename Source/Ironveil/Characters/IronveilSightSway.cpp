#include "Characters/IronveilSightSway.h"

namespace
{
	/** At this speed over the ground (cm/s, the aimed walk) the steps shake the weapon in full. */
	constexpr double SwayFullSpeed = 380.0;
	/** The end by the eye: so far up and down twice a stride and to the sides once (cm each way), and the roll with it (degrees). */
	constexpr double StepUp = 0.11;
	constexpr double StepAside = 0.08;
	constexpr double StepRoll = 0.25;
	/** Leaning into a step to the side (degrees). */
	constexpr double SideRoll = 1.2;
	/** Hanging back at a start and a stop: along the barrel, and to the side (cm at the end by the eye). */
	constexpr double LagAlong = 0.47;
	constexpr double LagAside = 0.25;
	/** So quickly it catches up (share per second: 95 % in 0.12 s), and the steps take hold and let go. */
	constexpr double SwayCatchesUp = 25.0;
	constexpr double StepsTakeHold = 14.0;
	/** What it turns round is at least so far from the eye (cm). */
	constexpr double LeastPostAhead = 15.0;
}

void FIronveilSightSway::Update(const FVector& Ground, float ViewYaw, float StepPhase, float DeltaSeconds)
{
	const FVector Local = FRotator(0.f, ViewYaw, 0.f).UnrotateVector(Ground) / SwayFullSpeed;
	Goes = FVector2D(Local.X, Local.Y).GetClampedToMaxSize(1.0);
	Follows = bFresh ? Goes : Follows + (Goes - Follows) * (1.0 - FMath::Exp(-SwayCatchesUp * DeltaSeconds));
	bFresh = false;
	Steps = FMath::Lerp(Steps, static_cast<float>(Goes.Size()), static_cast<float>(1.0 - FMath::Exp(-StepsTakeHold * DeltaSeconds)));
	Phase = StepPhase;
}

FTransform FIronveilSightSway::Stir(const FTransform& Sight, double PostAhead) const
{
	// Turning right round it would be twice as far behind.
	const FVector2D Lag = (Follows - Goes).GetClampedToMaxSize(1.0);
	const double Turn = UE_DOUBLE_TWO_PI * Phase;
	// Lowest just after each foot has come down, and over the foot that bears the body.
	const double Up = -StepUp * Steps * FMath::Cos(2.0 * Turn - 0.6);
	const double Aside = -StepAside * Steps * FMath::Cos(Turn - 0.3) + LagAside * Lag.Y;
	const double Roll = SideRoll * Follows.Y - StepRoll * Steps * FMath::Cos(Turn - 0.3);
	const double Reach = FMath::Max(PostAhead, LeastPostAhead);
	const FQuat Tilt = FRotator(FMath::RadiansToDegrees(-Up / Reach), FMath::RadiansToDegrees(-Aside / Reach), Roll).Quaternion();
	const FVector Post(Reach, 0.0, 0.0);
	return FTransform(Tilt * Sight.GetRotation(), Post + Tilt.RotateVector(Sight.GetLocation() - Post) + FVector(LagAlong * Lag.X, 0.0, 0.0));
}
