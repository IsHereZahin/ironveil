#include "Characters/IronveilAnimInstance.h"

#include "Animation/AnimMontage.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilLocomotionDriver.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponCarryComponent.h"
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
	// Starts on a real grip, so the left hand never slides in from the right hand on the first frames.
	if (HoldStyleLeftHandGrips.IsValidIndex(HoldStyleIndex))
	{
		LeftHandGrip = HoldStyleLeftHandGrips[HoldStyleIndex];
	}
}

void UIronveilAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(TryGetPawnOwner());
	if (!Character)
	{
		return;
	}

	// Velocity, crouch and view pitch all replicate, so simulated proxies and spectators get the same pose as the owner.
	const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const bool bOnGround = Movement && Movement->IsMovingOnGround();
	bIsSprinting = bOnGround && !Character->bIsCrouched && Character->GetVelocity().Size2D() > SprintSpeedThreshold;
	AimPitchNormalized = FMath::Clamp(FRotator::NormalizeAxis(Character->GetBaseAimRotation().Pitch) / 90.f, -1.f, 1.f);

	UpdateWeaponHold(*Character, DeltaSeconds);
}

void UIronveilAnimInstance::UpdateWeaponHold(const AIronveilCharacter& Character, float DeltaSeconds)
{
	const UWeaponCarryComponent* Carry = Character.GetWeaponCarry();
	const bool bChangingWeapon = Carry && Carry->IsSwitching();

	// The hold follows the weapon in the right hand. Between putting one away and taking the next it keeps the last.
	const AIronveilWeapon* Held = Carry ? Carry->GetWeaponInHand() : nullptr;
	if (!Held && !bChangingWeapon)
	{
		const UEquipmentComponent* Equipment = Character.GetEquipment();
		Held = Equipment ? Equipment->GetActiveWeapon() : nullptr;
	}
	if (const UWeaponDefinition* Definition = Held ? Held->GetDefinition() : nullptr)
	{
		const int32 Style = HoldStyles.IndexOfByKey(Definition->Presentation.HoldStyle);
		HoldStyleIndex = Style != INDEX_NONE ? Style : HoldStyleIndex;
	}

	const bool bWasOnGrip = LeftHandIKAlpha > UE_KINDA_SMALL_NUMBER;
	LeftHandIKAlpha = FMath::FInterpTo(LeftHandIKAlpha, AreHandsBusy(Held, bChangingWeapon) ? 0.f : 1.f, DeltaSeconds, LeftHandIKInterpSpeed);
	LeftArmWeaponWeight = FMath::FInterpTo(LeftArmWeaponWeight, bChangingWeapon ? 0.f : 1.f, DeltaSeconds, LeftHandIKInterpSpeed);
	if (HoldStyleLeftHandGrips.IsValidIndex(HoldStyleIndex))
	{
		// Off the grip, the hand can take the new weapon's grip at once; on it, it slides there.
		const FVector& Grip = HoldStyleLeftHandGrips[HoldStyleIndex];
		LeftHandGrip = bWasOnGrip ? FMath::VInterpTo(LeftHandGrip, Grip, DeltaSeconds, LeftHandIKInterpSpeed) : Grip;
	}

	FTransform Hand;
	FVector Elbow = FVector::ZeroVector;
	RightHandReachAlpha = Carry ? Carry->GetHandReach(Hand, Elbow) : 0.f;
	if (RightHandReachAlpha > 0.f)
	{
		RightHandReachLocation = Hand.GetLocation();
		RightHandReachRotation = Hand.Rotator();
		RightElbowReachHint = Elbow;
	}
}

bool UIronveilAnimInstance::AreHandsBusy(const AIronveilWeapon* Held, bool bChangingWeapon) const
{
	if (bChangingWeapon)
	{
		return true;
	}
	const UWeaponDefinition* Definition = Held ? Held->GetDefinition() : nullptr;
	const UAnimMontage* Playing = GetCurrentActiveMontage();
	return Playing && Definition && Playing == Definition->Presentation.ReloadMontage.Get();
}
