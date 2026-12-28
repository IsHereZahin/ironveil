#include "Drop/IronveilGateView.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDepartureView.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameModes/IronveilGameState.h"

namespace IronveilGateViewDetail
{
	/** The first picture, in the bunker's space (cm): where the lens stands, low over the paving, what it looks at, and its field of view. */
	const FVector StandsAt(6200.0, 2000.0, 170.0);
	const FVector LooksAt(0.0, 0.0, 880.0);
	constexpr float Wide = 60.f;
	/** The view that is led looks at this place of the gate. */
	const FVector Gate(0.0, 0.0, 560.0);
	/** Its way to the own shoulder bends over this place: over the heads of those who stand there. */
	const FVector GoesOver(5000.0, 3300.0, 470.0);
	/** It stands so long, and is there at this time of the clock. Whoever comes later than Latest has their own view from the first. */
	constexpr double Leaves = 0.8;
	constexpr double Arrives = 3.4;
	constexpr double Latest = 1.5;
	/** It looks at the gate for this share of the way before it turns to the player's own view. */
	constexpr double TurnsFrom = 0.25;
	/** After a touch it is there in this time (s). */
	constexpr double HurriesIn = 0.3;

	/** Turned by the server within this time of being here is not a touch (s). */
	constexpr double SettlesIn = 0.5;
	constexpr double TouchedBy = 0.02;

	/** The view that is led: how softly it follows (s), and how far up and down it looks (degrees). */
	constexpr float LeadSeconds = 0.75f;
	constexpr double HighestLook = 5.0;
	constexpr double LowestLook = -4.0;
	/** Of the transport it follows this place (cm ahead of its middle), a little before it is there (s); from the gate to that over this time as it rolls (s). */
	constexpr double Nose = 500.0;
	constexpr double Foresees = 0.5;
	constexpr double FromGateOver = 3.0;
	/** Over its last seconds of rolling all of it comes into the picture, its ramp with it. */
	constexpr double WholeFrom = 6.0;

	/** So far to the right of the own shoulder's lens (cm), the lens longer in the wait and at the stand (degrees). */
	constexpr double Aside = 60.0;
	constexpr double AsideProbe = 14.0;
	constexpr float WideInWait = 80.f;
	constexpr float WideAtStand = 62.f;
	/** It is there in this time; after a touch it is back in HurriesIn (s). */
	constexpr double StepsAsideIn = 2.5;
}

bool FIronveilGateView::Film(APlayerController& Viewer, const AIronveilCharacter& Own, float DeltaSeconds, FIronveilDepartureFrame& Frame)
{
	using namespace IronveilGateViewDetail;

	const AIronveilGameState& State = *Own.GetWorld()->GetGameState<AIronveilGameState>();
	const FIronveilDepartureSite& Site = State.GetDeparture().Site;
	const double Seconds = State.GetDepartureSeconds();
	const bool bBegins = Target.Get() != &Own;
	if (bBegins)
	{
		Begin(Viewer, Own, Seconds);
	}
	HereFor += DeltaSeconds;
	bTouched |= IsTouched(Viewer, Own);
	LastLooking = Viewer.GetControlRotation();

	const double ByClock = FMath::SmoothStep(Leaves, Arrives, Seconds);
	OwnShare = FMath::Clamp(FMath::Max(bTouched ? OwnShare + DeltaSeconds / HurriesIn : OwnShare, ByClock), 0.0, 1.0);
	if (OwnShare < 1.0)
	{
		const FTransform World = Site.GetWorld();
		const FVector From = World.TransformPositionNoScale(StandsAt);
		const FVector Over = World.TransformPositionNoScale(GoesOver);
		Frame.Location = FMath::Lerp(FMath::Lerp(From, Over, OwnShare), FMath::Lerp(Over, Frame.Location, OwnShare), OwnShare);
		const FQuat ToGate = (World.TransformPositionNoScale(LooksAt) - Frame.Location).ToOrientationQuat();
		Frame.Rotation = FQuat::Slerp(ToGate, Frame.Rotation.Quaternion(), FMath::SmoothStep(TurnsFrom, 1.0, OwnShare)).Rotator();
		Frame.FieldOfView = FMath::Lerp(Wide, Frame.FieldOfView, static_cast<float>(OwnShare));
		return bBegins;
	}
	if (!bTouched)
	{
		LeadView(Viewer, Own, Seconds, DeltaSeconds);
	}
	AsideShare = FMath::Clamp(AsideShare + DeltaSeconds / (bTouched ? -HurriesIn : StepsAsideIn), 0.0, 1.0);
	if (AsideShare > 0.0)
	{
		StepAside(Own, Seconds, Frame);
	}
	return false;
}

void FIronveilGateView::Begin(const APlayerController& Viewer, const AIronveilCharacter& Own, double Seconds)
{
	Target = &Own;
	bTouched = false;
	HereFor = 0.0;
	AsideShare = 0.0;
	OwnShare = Seconds < IronveilGateViewDetail::Latest ? 0.0 : 1.0;
	LastLooking = Viewer.GetControlRotation();
	YawRate = 0.0;
	PitchRate = 0.0;
}

bool FIronveilGateView::IsTouched(const APlayerController& Viewer, const AIronveilCharacter& Own) const
{
	using namespace IronveilGateViewDetail;

	const UCharacterMovementComponent* const Movement = Own.GetCharacterMovement();
	const bool bMoves = !Movement->GetCurrentAcceleration().IsNearlyZero() || Own.IsCrouched() || Own.bPressedJump;
	return bMoves || (HereFor > SettlesIn && !Viewer.GetControlRotation().Equals(LastLooking, TouchedBy));
}

void FIronveilGateView::LeadView(APlayerController& Viewer, const AIronveilCharacter& Own, double Seconds, float DeltaSeconds)
{
	using namespace IronveilGateViewDetail;

	const FIronveilDeparture& Departure = Own.GetWorld()->GetGameState<AIronveilGameState>()->GetDeparture();
	const double Ahead = Nose * (1.0 - FMath::SmoothStep(IronveilDropClock::Stands - WholeFrom, IronveilDropClock::Stands, Seconds));
	const FVector Transport = IronveilDeparture::AircraftAt(Departure, Seconds + Foresees).Place.TransformPositionNoScale(FVector(Ahead, 0.0, 0.0));
	const FVector At = FMath::Lerp(Departure.Site.GetWorld().TransformPositionNoScale(Gate), Transport, FMath::SmoothStep(IronveilDropClock::RollsFrom, IronveilDropClock::RollsFrom + FromGateOver, Seconds));
	const FRotator Wanted = (At - Own.GetPawnViewLocation()).Rotation();
	const FRotator Now = Viewer.GetControlRotation().GetNormalized();

	double Yaw = 0.0;
	double Pitch = Now.Pitch;
	FMath::CriticallyDampedSmoothing(Yaw, YawRate, FRotator::NormalizeAxis(Wanted.Yaw - Now.Yaw), 0.0, DeltaSeconds, LeadSeconds);
	FMath::CriticallyDampedSmoothing(Pitch, PitchRate, FMath::Clamp(Wanted.Pitch, LowestLook, HighestLook), 0.0, DeltaSeconds, LeadSeconds);
	Viewer.SetControlRotation(FRotator(Pitch, Now.Yaw + Yaw, 0.0));
	LastLooking = Viewer.GetControlRotation();
}

void FIronveilGateView::StepAside(const AIronveilCharacter& Own, double Seconds, FIronveilDepartureFrame& Frame) const
{
	using namespace IronveilGateViewDetail;

	const double Share = FMath::SmoothStep(0.0, 1.0, AsideShare);
	const FVector There = Frame.Location + Frame.Rotation.RotateVector(FVector::RightVector) * (Aside * Share);
	// A wall or a crate beside the player stops it.
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilGateView), /*bInTraceComplex*/ false, &Own);
	const bool bStopped = Own.GetWorld()->SweepSingleByChannel(Hit, Frame.Location, There, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(AsideProbe), Params);
	Frame.Location = bStopped ? Hit.Location : There;
	const double Stands = FMath::SmoothStep(IronveilDropClock::Stands - WholeFrom, IronveilDropClock::Stands, Seconds);
	Frame.FieldOfView = FMath::Lerp(Frame.FieldOfView, FMath::Lerp(WideInWait, WideAtStand, static_cast<float>(Stands)), static_cast<float>(Share));
}
