#include "Player/IronveilPlayerCameraManager.h"

#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace
{
	constexpr float SpectateProbeRadius = 12.f;
	/** Keeps the follow view from swinging overhead or under the floor when the watched player looks straight up or down. */
	constexpr float SpectatePitchLimit = 50.f;
}

void AIronveilPlayerCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	const APawn* Watched = Cast<APawn>(OutVT.Target);
	const APlayerController* OwningController = GetOwningPlayerController();
	if (!Watched || !OwningController || Watched == OwningController->GetPawn())
	{
		SmoothedTarget.Reset();
		Super::UpdateViewTarget(OutVT, DeltaTime);
		return;
	}

	// On other machines a pawn's aim is its yaw plus the replicated view pitch.
	FRotator AimRotation = Watched->GetBaseAimRotation();
	AimRotation.Pitch = FMath::ClampAngle(AimRotation.Pitch, -SpectatePitchLimit, SpectatePitchLimit);
	AimRotation.Roll = 0.f;
	if (SmoothedTarget.Get() != Watched)
	{
		SmoothedTarget = Watched;
		SmoothedRotation = AimRotation;
	}
	else
	{
		SmoothedRotation = FMath::RInterpTo(SmoothedRotation, AimRotation, DeltaTime, SpectateRotationSpeed);
	}

	// Rise above the head first (a low ceiling stops the rise), then back away along the aim (a wall stops that). A
	// wall right behind the watched player then leaves the view looking over their head rather than into it.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IronveilSpectateCamera), false, Watched);
	if (const APawn* OwnPawn = OwningController->GetPawn())
	{
		Params.AddIgnoredActor(OwnPawn);
	}
	const FCollisionShape Probe = FCollisionShape::MakeSphere(SpectateProbeRadius);
	auto SweepTo = [this, &Params, &Probe](const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		return GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Camera, Probe, Params) ? Hit.Location : To;
	};
	const FVector Eyes = Watched->GetPawnViewLocation();
	const FVector Pivot = SweepTo(Eyes, Eyes + FVector(0.f, 0.f, SpectateHeight));

	OutVT.POV.Location = SweepTo(Pivot, Pivot - SmoothedRotation.Vector() * SpectateDistance);
	OutVT.POV.Rotation = SmoothedRotation;
	OutVT.POV.FOV = DefaultFOV;
}
