#include "Characters/IronveilDeathView.h"

#include "Engine/HitResult.h"
#include "Engine/World.h"

namespace
{
	constexpr float DrawsBackSeconds = 0.9f;
	/** From a pivot this far over the hips: near enough to hold all of a body lying any way across a phone's wide picture, far enough to be a look at him and not into him. */
	constexpr double DeathArmLength = 400.0;
	constexpr double PivotRise = 20.0;
	/** Steep enough to see it among standing grain; and against the ground it lies on, never flatter than so (degrees). */
	constexpr double SteepEnough = 48.0;
	constexpr double OverGround = 34.0;
	constexpr double Steepest = 80.0;
	/** The one who was running carries the camera on for a moment: at his death it stood still from one picture to the next. */
	constexpr double CarriedSeconds = 0.15;

	/** The ways there are to look at him: turned from the player's own by one of these, steeper by one of those. */
	constexpr double TurnedBy[] = { 0.0, 35.0, -35.0, 70.0, -70.0, 110.0, -110.0, 150.0, -150.0 };
	constexpr double SteeperBy[] = { 0.0, 15.0, 30.0 };
	// What is worth what: a right angle's turn, 30 degrees steeper, a metre nearer than what is near enough, and each of the rest.
	constexpr double TurnWeighs = 1.0;
	constexpr double SteeperWeighs = 0.3;
	constexpr double NearWeighs = 1.0;
	constexpr double NearEnough = 330.0;
	constexpr double HiddenWeighs = 0.5;
	constexpr double BlockedWeighs = 0.3;
	/** Another way is taken only if it is so much better than the one there is; it is asked so often whether one is needed, and less often once all have been weighed (seconds). */
	constexpr double BetterBy = 0.3;
	constexpr float ChooseEvery = 0.2f;
	constexpr float ChooseAgain = 1.f;
	/** From one way to another in about this long (seconds). */
	constexpr float ChangesWithin = 0.4f;

	constexpr float EyeBall = 14.f;
	/** What a view turned round the body will have before it in so long (seconds), or at most so many degrees further round. */
	constexpr double SoonSeconds = 0.25;
	constexpr double SoonMost = 40.0;
	/** In no faster than this before that arrives (cm/s), and at once only from what is already there. */
	constexpr double InSpeed = 1500.0;
	/** Out again only once it has been free for a moment, no faster than this (cm/s) and slowing down before its place (share of the rest per second), as the living's camera does. */
	constexpr double OutMost = 300.0;
	constexpr double OutEases = 6.0;
	constexpr double Suddenly = 30.0;
	constexpr float StaysInSeconds = 0.3f;

	double GetTurnWeight(double Turn)
	{
		return FMath::Abs(Turn) / 90.0 * TurnWeighs;
	}

	FCollisionShape GetEyeBall()
	{
		return FCollisionShape::MakeSphere(EyeBall);
	}

	/** How far the eye gets from a clear place toward another. */
	double FindRoom(const UWorld& World, const FCollisionQueryParams& Params, const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		return World.SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Camera, GetEyeBall(), Params) ? Hit.Distance : FVector::Dist(From, To);
	}
}

void FIronveilDeathView::Begin(const FStart& Start)
{
	From = Start;
	Eye = Start.Eye;
	Look = Start.Look;
	Clear = Start.Pivot;
	FromPivot = Start.Look.UnrotateVector(Start.Eye - Start.Pivot);
	Room = FromPivot.Size();
	Age = -Start.Waits;
	bBegun = true;
}

FVector FIronveilDeathView::OverHips(const FVector& Hips)
{
	return Hips + FVector(0.0, 0.0, PivotRise);
}

FRotator FIronveilDeathView::LookAlong(const FWay& Way, const FRotator& Aim, const FVector& Up)
{
	const double Yaw = Aim.Yaw + Way.Turn;
	// How the ground climbs toward the camera is so much more to look down.
	const FVector Behind = -FRotator(0.0, Yaw, 0.0).Vector();
	const double Climbs = FMath::RadiansToDegrees(FMath::Atan2(-(Behind | Up), Up.Z));
	const double Down = FMath::Max3(SteepEnough, -static_cast<double>(Aim.Pitch), OverGround + Climbs) + Way.Steeper;
	return FRotator(-FMath::Min(Down, FMath::Max(Steepest, -static_cast<double>(Aim.Pitch))), Yaw, 0.0);
}

FVector FIronveilDeathView::FindClear(const UWorld& World, const FCollisionQueryParams& Params, const FVector& At, const FVector& Else)
{
	if (!World.OverlapBlockingTestByChannel(At, FQuat::Identity, ECC_Camera, GetEyeBall(), Params))
	{
		return At;
	}
	const FVector Above = At + FVector(0.0, 0.0, 60.0);
	FHitResult Hit;
	if (World.SweepSingleByChannel(Hit, Above, At, FQuat::Identity, ECC_Camera, GetEyeBall(), Params) && Hit.Distance > 1.f)
	{
		// Touching is already in the way of the next search.
		return Above - FVector(0.0, 0.0, Hit.Distance - 1.0);
	}
	return Else;
}

double FIronveilDeathView::Weigh(const UWorld& World, const FCollisionQueryParams& Params, const FVector& Pivot, const FLying& Lying, const FRotator& Aim, const FWay& Way) const
{
	const FVector Back = -LookAlong(Way, Aim, Lying.Up).Vector();
	const double Free = FindRoom(World, Params, Pivot, Pivot + Back * DeathArmLength);
	const FVector There = Pivot + Back * Free;

	double Wrong = GetTurnWeight(Way.Turn) + Way.Steeper / 30.0 * SteeperWeighs + FMath::Max(NearEnough - Free, 0.0) / 100.0 * NearWeighs;
	for (const FVector& Part : { Lying.Head, Lying.Feet })
	{
		Wrong += World.LineTraceTestByChannel(There, Part + Lying.Up * PivotRise, ECC_Camera, Params) ? HiddenWeighs : 0.0;
	}
	// Round the body from the picture now: a post or a corner there would throw the camera in and let it out again.
	const FVector Now = Eye - Pivot;
	const FQuat Round = FQuat::FindBetweenVectors(Now, Back);
	for (const double Share : { 0.35, 0.7 })
	{
		const double Far = FMath::Lerp(Now.Size(), Free, Share);
		const FVector Halfway = FQuat::Slerp(FQuat::Identity, Round, Share).RotateVector(Now.GetSafeNormal()) * Far;
		Wrong += FindRoom(World, Params, Pivot, Pivot + Halfway) < Far - Suddenly ? BlockedWeighs : 0.0;
	}
	return Wrong;
}

bool FIronveilDeathView::Choose(const UWorld& World, const FCollisionQueryParams& Params, const FLying& Lying, const FRotator& Aim)
{
	const FVector Pivot = FindClear(World, Params, OverHips(Lying.Hips), Clear);
	double Least = Weigh(World, Params, Pivot, Lying, Aim, Chosen) - BetterBy;
	if (Least <= GetTurnWeight(Chosen.Turn))
	{
		return false;
	}
	for (const double Turn : TurnedBy)
	{
		for (const double Steeper : SteeperBy)
		{
			const FWay Way{ Turn, Steeper };
			// Turned so far it cannot be better, whatever else is right with it.
			const double Wrong = GetTurnWeight(Turn) < Least ? Weigh(World, Params, Pivot, Lying, Aim, Way) : Least;
			if (Wrong < Least)
			{
				Least = Wrong;
				Chosen = Way;
			}
		}
	}
	return true;
}

void FIronveilDeathView::Update(const UWorld& World, const FCollisionQueryParams& Params, const FVector& Hips, const FLying& Lying, const FRotator& Aim, float DeltaSeconds)
{
	const double YawBefore = Look.Yaw;
	const FRotator Own(FRotator::NormalizeAxis(Aim.Pitch), Aim.Yaw, 0.0);
	ChooseIn -= DeltaSeconds;
	if (ChooseIn <= 0.f)
	{
		ChooseIn = Choose(World, Params, Lying, Own) ? ChooseAgain : ChooseEvery;
	}
	if (bFirst)
	{
		// It has not set out yet.
		Shown = Chosen;
		bFirst = false;
	}
	FMath::CriticallyDampedSmoothing(Shown.Turn, ShownSpeed.Turn, Chosen.Turn, 0.0, DeltaSeconds, ChangesWithin);
	FMath::CriticallyDampedSmoothing(Shown.Steeper, ShownSpeed.Steeper, Chosen.Steeper, 0.0, DeltaSeconds, ChangesWithin);

	Age += DeltaSeconds;
	const double Share = FMath::InterpEaseInOut(0.0, 1.0, FMath::Clamp(static_cast<double>(Age / DrawsBackSeconds), 0.0, 1.0), 2.0);
	Look = FRotator(FMath::Lerp(Own.Pitch, LookAlong(Shown, Own, Lying.Up).Pitch, Share), Own.Yaw + Shown.Turn * Share, 0.0);
	const FVector Pivot = From.FallingHips.IsSet() ? Hips + From.Pivot - From.FallingHips.GetValue()
		: From.Pivot + From.Going * (CarriedSeconds * (1.0 - FMath::Exp(-Age / CarriedSeconds)));
	const FVector Now = FMath::Lerp(Pivot, OverHips(Hips), Share);
	const FVector OnArm = FMath::Lerp(FromPivot, FVector(-DeathArmLength, 0.0, 0.0), Share);
	const FVector Wished = Now + Look.RotateVector(OnArm);
	Clear = FindClear(World, Params, Now, Clear);
	KeepRoom(World, Params, Wished, Now + GetSoon(YawBefore, DeltaSeconds).RotateVector(OnArm), DeltaSeconds);
	Eye = Clear + (Wished - Clear).GetSafeNormal() * Room;
}

FRotator FIronveilDeathView::GetSoon(double YawBefore, float DeltaSeconds) const
{
	const double Speed = DeltaSeconds > UE_KINDA_SMALL_NUMBER ? FRotator::NormalizeAxis(Look.Yaw - YawBefore) / DeltaSeconds : 0.0;
	return FRotator(Look.Pitch, Look.Yaw + FMath::Clamp(Speed * SoonSeconds, -SoonMost, SoonMost), 0.0);
}

void FIronveilDeathView::KeepRoom(const UWorld& World, const FCollisionQueryParams& Params, const FVector& Wished, const FVector& Soon, float DeltaSeconds)
{
	const double Full = FVector::Dist(Clear, Wished);
	const double Free = FindRoom(World, Params, Clear, Wished);
	const double RoomSoon = FindRoom(World, Params, Clear, Soon);
	const double FreeSoon = RoomSoon < FVector::Dist(Clear, Soon) - 1.0 ? FMath::Min(Free, RoomSoon) : Free;
	StaysIn -= DeltaSeconds;
	if (FreeSoon < Coming - 1.0 || StaysIn <= 0.f)
	{
		StaysIn = FreeSoon < Coming - Suddenly ? StaysInSeconds : StaysIn;
		Coming = FreeSoon;
	}
	if (Coming < Room)
	{
		Room = FMath::Max(Coming, Room - InSpeed * DeltaSeconds);
	}
	else if (bHeldIn)
	{
		Room += FMath::Min(OutMost * DeltaSeconds, (Coming - Room) * FMath::Min(OutEases * DeltaSeconds, 1.0));
	}
	else
	{
		Room = FMath::Min(Full, Coming);
	}
	Room = FMath::Min(Room, Free);
	bHeldIn = Room < Full - 1.0;
}
