#include "Player/IronveilPlayerCameraManager.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace
{
	constexpr float SpectateProbeRadius = 12.f;
	/** Keeps the follow view from swinging overhead or under the floor when the watched player looks straight up or down. */
	constexpr float SpectatePitchLimit = 50.f;
}

void AIronveilPlayerCameraManager::UpdateCamera(float DeltaTime)
{
	Super::UpdateCamera(DeltaTime);
#if !UE_BUILD_SHIPPING
	const APlayerController* Player = GetOwningPlayerController();
	const AIronveilCharacter* Seen = Player ? Player->GetPawn<AIronveilCharacter>() : nullptr;
	if (Seen && Player->IsLocalController() && UIronveilCharacterMovementComponent::IsMoveLogOn())
	{
		// What this frame's picture is drawn from, to count the frames between a touch and what the player sees of it.
		// MoveLog|view|frame|time|cameraX|cameraY|cameraZ|pitch|yaw|fov|bodyYaw|head X Y Z|right hand X Y Z|left foot X Y Z
		// (the bones from the capsule's middle, in the world's directions).
		const FVector From = Seen->GetActorLocation();
		const auto Bone = [Seen, &From](const TCHAR* Name)
		{
			const FVector At = Seen->GetMesh()->GetSocketLocation(Name) - From;
			return FString::Printf(TEXT("%.1f %.1f %.1f"), At.X, At.Y, At.Z);
		};
		const FVector At = GetCameraLocation();
		const FRotator Way = GetCameraRotation();
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|view|%llu|%.4f|%.1f|%.1f|%.1f|%.2f|%.2f|%.2f|%.1f|%s|%s|%s"), static_cast<uint64>(GFrameCounter), GetWorld()->GetTimeSeconds(),
			At.X, At.Y, At.Z, Way.Pitch, Way.Yaw, GetFOVAngle(), Seen->GetBodyFacing().GetYaw(), *Bone(TEXT("head")), *Bone(TEXT("hand_r")), *Bone(TEXT("foot_l")));
	}
#endif
}

void AIronveilPlayerCameraManager::EndPlay(const EEndPlayReason::Type Reason)
{
	// The window outlives this world.
	DepartureCloud.Clear();
	Super::EndPlay(Reason);
}

void AIronveilPlayerCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	const FIronveilDepartureFrame Before{ OutVT.POV.Location, OutVT.POV.Rotation, OutVT.POV.FOV };
	FollowViewTarget(OutVT, DeltaTime);
	FilmDeparture(OutVT, DeltaTime, Before);
}

void AIronveilPlayerCameraManager::FilmDeparture(FTViewTarget& OutVT, float DeltaTime, const FIronveilDepartureFrame& Before)
{
	const APlayerController* Viewer = GetOwningPlayerController();
	const AIronveilCharacter* Watched = Cast<AIronveilCharacter>(OutVT.Target);
	const bool bFilming = Viewer && Watched && FIronveilDepartureCamera::CanFilm(*Watched);
	bool bCut = false;
	if (bFilming)
	{
		FIronveilDepartureFrame Frame;
		bCut = DepartureCamera.Film(*Watched, Viewer->GetControlRotation(), DeltaTime, Before, Frame);
		OutVT.POV.Location = Frame.Location;
		OutVT.POV.Rotation = Frame.Rotation;
		OutVT.POV.FOV = Frame.FieldOfView;
		DepartureCamera.AdaptEye(OutVT.POV);
	}
	else
	{
		bCut = DepartureCamera.End();
	}
	if (bCut)
	{
		// Nothing of the last picture may be drawn on into this one.
		SetGameCameraCutThisFrame();
	}
	DepartureCloud.Update(*GetWorld(), bFilming);
}

void AIronveilPlayerCameraManager::FollowViewTarget(FTViewTarget& OutVT, float DeltaTime)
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
