#include "Characters/IronveilCameraArm.h"

#include "Engine/World.h"

FVector UIronveilCameraArm::BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime)
{
	// The engine sweeps a ball along the arm. Where the ball is stopped but the straight line is free and the ball has room at
	// the arm's end, nothing hides the player: pulled in there, the camera jumped close for a few pictures and out again.
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilCameraArm), /*bInTraceComplex*/ false, GetOwner());
	const bool bOnlyBrushed = bHitSomething
		&& !GetWorld()->LineTraceTestByChannel(GetComponentLocation() + TargetOffset, DesiredArmLocation, ProbeChannel, Params)
		&& !GetWorld()->OverlapBlockingTestByChannel(DesiredArmLocation, FQuat::Identity, ProbeChannel, FCollisionShape::MakeSphere(ProbeSize), Params);
	return Super::BlendLocations(DesiredArmLocation, TraceHitLocation, bHitSomething && !bOnlyBrushed, DeltaTime);
}
