#include "Characters/IronveilAnimInstance.h"

#include "Animation/AnimMontage.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IronveilLog.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/ThrowComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponCarryComponent.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	constexpr float MovingSpeedThreshold = 5.f;

	/**
	 * The sprint pose comes on halfway from run to sprint speed and goes off only a quarter of the way, so a speed
	 * hovering near one line never flickers it. The speed is what every machine knows for sure.
	 */
	constexpr float SprintPoseOnShare = 0.5f;
	constexpr float SprintPoseOffShare = 0.25f;

	float GetSprintPoseSpeed(const UIronveilCharacterMovementComponent& Movement, bool bInSprintPose)
	{
		const float Run = Movement.MaxWalkSpeed;
		return Run + (Movement.SprintSpeed - Run) * (bInSprintPose ? SprintPoseOffShare : SprintPoseOnShare);
	}
}

const FName UIronveilAnimInstance::UnarmedHoldStyle = TEXT("Unarmed");

void UIronveilAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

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
	const FVector Velocity = Character->GetVelocity();
	Speed = Velocity.Size2D();
	if (Speed > MovingSpeedThreshold)
	{
		const FVector LocalVelocity = Character->GetActorRotation().UnrotateVector(Velocity);
		Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
	MovePlayRate = FMath::Clamp(Speed / NaturalJogSpeed, 1.f, MaxMovePlayRate);

	const UIronveilCharacterMovementComponent* Movement = Character->GetIronveilMovement();
	bIsInAir = Movement && Movement->IsFalling();
	bIsCrouched = Character->bIsCrouched;
	bIsProne = Character->IsProne();
	const bool bWasSprinting = bIsSprinting;
	bIsSprinting = Movement && !bIsInAir && !bIsCrouched && Speed > GetSprintPoseSpeed(*Movement, bWasSprinting);
#if !UE_BUILD_SHIPPING
	if (bIsSprinting != bWasSprinting && Character->IsLocallyControlled() && Character->IsPlayerControlled() && UIronveilCharacterMovementComponent::IsMoveLogOn())
	{
		UE_LOG(LogIronveil, Log, TEXT("MoveLog|pose|%llu|sprint|%d"), static_cast<uint64>(GFrameCounter), bIsSprinting ? 1 : 0);
	}
#endif
	UpperBodyWeight = FMath::FInterpTo(UpperBodyWeight, bIsProne ? 0.f : 1.f, DeltaSeconds, ProneBlendSpeed);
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
	// Nothing in hand once a change is over: every weapon was put away.
	const UWeaponDefinition* Definition = Held ? Held->GetDefinition() : nullptr;
	const FName StyleName = Definition ? Definition->Presentation.HoldStyle : (bChangingWeapon ? NAME_None : UnarmedHoldStyle);
	const int32 Style = HoldStyles.IndexOfByKey(StyleName);
	HoldStyleIndex = Style != INDEX_NONE ? Style : HoldStyleIndex;

	const bool bWasOnGrip = LeftHandIKAlpha > UE_KINDA_SMALL_NUMBER;
	// A grenade throw takes the left hand off the weapon (the throw montage moves it).
	const UThrowComponent* Throw = Character.GetThrow();
	const bool bThrowing = Throw && Throw->IsThrowPoseActive();
	LeftHandIKAlpha = FMath::FInterpTo(LeftHandIKAlpha, (bThrowing || AreHandsBusy(Held, bChangingWeapon)) ? 0.f : 1.f, DeltaSeconds,
		bThrowing ? LeftHandIKInterpSpeed * 2.f : LeftHandIKInterpSpeed);
	LeftArmWeaponWeight = FMath::FInterpTo(LeftArmWeaponWeight, bChangingWeapon ? 0.f : 1.f, DeltaSeconds, LeftHandIKInterpSpeed);
	LeftArmLayerWeight = LeftArmWeaponWeight * UpperBodyWeight;
	const USkeletalMeshComponent* Body = GetSkelMeshComponent();
	// With no weapon in hand the last grip stays, so the hand leaves it from where it was.
	if (Held && Body && HoldStyleLeftHandGrips.IsValidIndex(HoldStyleIndex))
	{
		// Off the grip, the hand can take the new weapon's grip at once; on it, it slides there.
		const FVector Grip = HoldStyleLeftHandGrips[HoldStyleIndex] + Held->GetLeftHandShift(*Body);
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
	if (bChangingWeapon || !Held)
	{
		return true;
	}
	const UWeaponDefinition* Definition = Held ? Held->GetDefinition() : nullptr;
	const UAnimMontage* Playing = GetCurrentActiveMontage();
	return Playing && Definition && Playing == Definition->Presentation.ReloadMontage.Get();
}
