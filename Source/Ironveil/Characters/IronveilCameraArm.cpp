#include "Characters/IronveilCameraArm.h"

#include "Core/IronveilCollision.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

namespace
{
	/** The room behind the player with which the camera begins to rise over them, and with which it is all the way up (cm). */
	const FVector2f LookOverRooms(110.f, 45.f);
	/** So far up over where it hangs (cm), under a low ceiling as far as that lets it; and so steeply down it then looks (degrees). */
	constexpr float LookOverRise = 80.f;
	constexpr float LookOverPitch = -58.f;
	/** How long it takes up, down again, and down when the player takes the view. */
	constexpr float LookOverSeconds = 0.2f;
	constexpr float LookBackSeconds = 0.25f;
	constexpr float LookBackOwnSeconds = 0.1f;
	/**
	 * How fast the camera goes back to its place once a window's pane lets go of it (cm/s): the whole arm in a quarter of a
	 * second. In one step it was a cut. Where it looks is the player's all the while.
	 */
	constexpr float PaneReleaseSpeed = 1400.f;
}

void UIronveilCameraArm::LookOver(bool bWanted, bool bOwnLook, float DeltaSeconds)
{
	const float Want = bWanted ? FMath::GetMappedRangeValueClamped(LookOverRooms, FVector2f(0.f, 1.f), Room) : 0.f;
	const float Seconds = Want > Over ? LookOverSeconds : bOwnLook ? LookBackOwnSeconds : LookBackSeconds;
	Over = FMath::FInterpConstantTo(Over, Want, DeltaSeconds, 1.f / Seconds);
}

float UIronveilCameraArm::GetTiltDown(float PitchNow) const
{
	return FMath::Min(LookOverPitch - PitchNow, 0.f) * FMath::SmoothStep(0.f, 1.f, Over);
}

FVector UIronveilCameraArm::RiseFrom(const FVector& Place) const
{
	const FVector Top = Place + FVector(0.0, 0.0, LookOverRise * FMath::SmoothStep(0.f, 1.f, Over));
	FHitResult Hit;
	// A hair thinner than the ball that found Place, which touches the wall there.
	const bool bCeiling = GetWorld()->SweepSingleByChannel(Hit, Place, Top, FQuat::Identity, ProbeChannel, FCollisionShape::MakeSphere(ProbeSize * 0.8f),
		FCollisionQueryParams(SCENE_QUERY_STAT(IronveilCameraRise), /*bInTraceComplex*/ false, GetOwner()));
	return bCeiling ? Hit.Location : Top;
}

FVector UIronveilCameraArm::StopAtPane(const FVector& Pivot, const FVector& Place, float DeltaSeconds)
{
	const FVector CameFrom = LastPivot.Get(Pivot);
	LastPivot = Pivot;
	// Every body has an arm; only the one somebody looks along needs the search.
	const APawn* Player = Cast<APawn>(GetOwner());
	if (!Player || !Player->IsLocallyControlled() || !Player->IsPlayerControlled())
	{
		return Place;
	}
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilCameraPane), /*bInTraceComplex*/ false, GetOwner());
	FHitResult Hit;
	const bool bPane = GetWorld()->SweepSingleByChannel(Hit, Pivot, Place, FQuat::Identity, IronveilCollision::CameraPane, FCollisionShape::MakeSphere(ProbeSize), Params);
	bThroughWindow = bPane && (bThroughWindow || Hit.bStartPenetrating || GetWorld()->LineTraceTestByChannel(CameFrom, Pivot, IronveilCollision::CameraPane, Params));
	const float Whole = static_cast<float>(FVector::Dist(Pivot, Place));
	if (bPane && !bThroughWindow)
	{
		PaneRoom = FMath::Min(Hit.Distance, Whole);
		return Hit.Location;
	}
	if (!PaneRoom.IsSet())
	{
		return Place;
	}
	PaneRoom = PaneRoom.GetValue() + PaneReleaseSpeed * DeltaSeconds;
	if (PaneRoom.GetValue() >= Whole)
	{
		PaneRoom.Reset();
		return Place;
	}
	return FMath::Lerp(Pivot, Place, PaneRoom.GetValue() / Whole);
}

FVector UIronveilCameraArm::BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime)
{
	// The engine sweeps a ball along the arm. Where the ball is stopped but the straight line is free and the ball has room at
	// the arm's end, nothing hides the player: pulled in there, the camera jumped close for a few pictures and out again.
	const FVector Pivot = GetComponentLocation() + TargetOffset;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilCameraArm), /*bInTraceComplex*/ false, GetOwner());
	const bool bOnlyBrushed = bHitSomething
		&& !GetWorld()->LineTraceTestByChannel(Pivot, DesiredArmLocation, ProbeChannel, Params)
		&& !GetWorld()->OverlapBlockingTestByChannel(DesiredArmLocation, FQuat::Identity, ProbeChannel, FCollisionShape::MakeSphere(ProbeSize), Params);
	const bool bPushed = bHitSomething && !bOnlyBrushed;
	const FVector Place = StopAtPane(Pivot, Super::BlendLocations(DesiredArmLocation, TraceHitLocation, bPushed, DeltaTime), DeltaTime);
	Room = static_cast<float>(FVector::Dist(Pivot, Place));
	return IsLookingOver() ? RiseFrom(Place) : Place;
}
