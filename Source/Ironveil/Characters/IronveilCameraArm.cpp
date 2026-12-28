#include "Characters/IronveilCameraArm.h"

#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"

bool UIronveilCameraArm::IsLookedAlong() const
{
	const APawn* Player = Cast<APawn>(GetOwner());
	if (Player && Player->IsLocallyControlled() && Player->IsPlayerControlled())
	{
		return true;
	}
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	return Viewer && Viewer->IsLocalController() && Viewer->GetViewTarget() == GetOwner();
}

void UIronveilCameraArm::UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime)
{
	// The engine's own search lets the arm in and out in one step, and knows nothing of who is in the picture.
	Super::UpdateDesiredArmLocation(false, bDoLocationLag, bDoRotationLag, DeltaTime);
	if (!bDoTrace || !IsLookedAlong())
	{
		Room.Forget(TargetArmLength - SocketOffset.X);
		return;
	}

	FIronveilCameraRoom::FArm Arm;
	Arm.Pivot = GetComponentLocation() + TargetOffset;
	Arm.View = (GetComponentQuat() * RelativeSocketRotation).GetNormalized();
	Arm.Back = TargetArmLength - SocketOffset.X;
	Arm.Aside = FVector2D(SocketOffset.Y, SocketOffset.Z);
	if (const ACharacter* Player = Cast<ACharacter>(GetOwner()); Player && bKeepsHead)
	{
		Arm.Head = FIronveilCameraRoom::GetHeadMiddle(*Player->GetMesh()) - Arm.Pivot;
	}
	const FVector Place = Room.Find(*GetWorld(), Arm, FCollisionQueryParams(SCENE_QUERY_STAT(IronveilCameraRoom), /*bInTraceComplex*/ false, GetOwner()), DeltaTime);
	bIsCameraFixed = !Place.Equals(UnfixedCameraPosition, 0.1);
	RelativeSocketLocation = GetComponentTransform().InverseTransformPosition(Place);
	UpdateChildTransforms();
}
