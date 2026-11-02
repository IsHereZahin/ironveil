#include "Characters/IronveilAnimInstance.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** Faster than any walk or aim speed, slower than a sprint; the speed is what every machine knows for sure. */
	constexpr float SprintSpeedThreshold = 650.f;
	constexpr float MovingSpeedThreshold = 5.f;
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
	const FVector Velocity = Character->GetVelocity();
	Speed = Velocity.Size2D();
	if (Speed > MovingSpeedThreshold)
	{
		const FVector LocalVelocity = Character->GetActorRotation().UnrotateVector(Velocity);
		Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
	MovePlayRate = FMath::Clamp(Speed / NaturalJogSpeed, 1.f, MaxMovePlayRate);

	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	bIsInAir = Movement && Movement->IsFalling();
	bIsCrouched = Character->bIsCrouched;
	AimPitchNormalized = FMath::Clamp(FRotator::NormalizeAxis(Character->GetBaseAimRotation().Pitch) / 90.f, -1.f, 1.f);

	const float TargetUpperBodyWeight = (Speed > SprintSpeedThreshold && !bIsInAir) ? 0.f : 1.f;
	UpperBodyWeight = FMath::FInterpTo(UpperBodyWeight, TargetUpperBodyWeight, DeltaSeconds, UpperBodyBlendSpeed);
}
