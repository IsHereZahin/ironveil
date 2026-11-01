#include "Characters/IronveilCharacterMovementComponent.h"

UIronveilCharacterMovementComponent::UIronveilCharacterMovementComponent()
{
	MaxWalkSpeed = 500.f;
	JumpZVelocity = 520.f;
	AirControl = 0.3f;
	BrakingDecelerationWalking = 2000.f;
	GroundFriction = 8.f;
	bOrientRotationToMovement = false;
}

bool UIronveilCharacterMovementComponent::IsSprinting() const
{
	return bWantsToSprint && !bIsAiming && IsMovingOnGround();
}

float UIronveilCharacterMovementComponent::GetMaxSpeed() const
{
	if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking)
	{
		if (IsSprinting())
		{
			return SprintSpeed;
		}
		if (bIsAiming)
		{
			return AimWalkSpeed;
		}
	}
	return Super::GetMaxSpeed();
}
