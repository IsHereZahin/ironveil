#include "Characters/IronveilAnimInstance.h"

#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilLocomotionDriver.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** Faster than any walk, run or aim speed, slower than a sprint; the speed is what every machine knows for sure. */
	constexpr float SprintSpeedThreshold = 650.f;
}

void UIronveilAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(TryGetPawnOwner());
	LocomotionSource = Character ? Character->GetLocomotionDriver() : nullptr;
}

void UIronveilAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	if (!Character)
	{
		return;
	}

	// Velocity, crouch and view pitch all replicate, so simulated proxies and spectators get the same pose as the owner.
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const bool bOnGround = Movement && !Movement->IsFalling();
	bIsSprinting = bOnGround && !Character->bIsCrouched && Character->GetVelocity().Size2D() > SprintSpeedThreshold;
	AimPitchNormalized = FMath::Clamp(FRotator::NormalizeAxis(Character->GetBaseAimRotation().Pitch) / 90.f, -1.f, 1.f);
}
