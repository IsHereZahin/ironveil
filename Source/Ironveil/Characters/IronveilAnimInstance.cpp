#include "Characters/IronveilAnimInstance.h"

#include "Animation/AnimMontage.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilLocomotionDriver.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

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
	const bool bOnGround = Movement && Movement->IsMovingOnGround();
	bIsSprinting = bOnGround && !Character->bIsCrouched && Character->GetVelocity().Size2D() > SprintSpeedThreshold;
	AimPitchNormalized = FMath::Clamp(FRotator::NormalizeAxis(Character->GetBaseAimRotation().Pitch) / 90.f, -1.f, 1.f);

	LeftHandIKAlpha = FMath::FInterpTo(LeftHandIKAlpha, AreHandsBusy() ? 0.f : 1.f, DeltaSeconds, LeftHandIKInterpSpeed);
}

bool UIronveilAnimInstance::AreHandsBusy() const
{
	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(TryGetPawnOwner());
	const UEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr;
	const AIronveilWeapon* Weapon = Equipment ? Equipment->GetActiveWeapon() : nullptr;
	const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
	const UAnimMontage* Playing = GetCurrentActiveMontage();
	return Playing && Definition
		&& (Playing == Definition->Presentation.ReloadMontage.Get() || Playing == Definition->Presentation.EquipMontage.Get());
}
