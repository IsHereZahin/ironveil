#include "Characters/IronveilCharacterMovementComponent.h"

#include "Characters/IronveilCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/IronveilLog.h"
#include "World/IronveilMapInfo.h"

namespace
{
	constexpr uint8 FlagWantsToSprint = FSavedMove_Character::FLAG_Custom_0;
	constexpr uint8 FlagAiming = FSavedMove_Character::FLAG_Custom_1;
	constexpr uint8 FlagWantsToProne = FSavedMove_Character::FLAG_Custom_2;

	/** A saved move that also records sprint and aim, so replays and the server use the same speed rules. */
	class FSavedMove_Ironveil : public FSavedMove_Character
	{
		using Super = FSavedMove_Character;

	public:
		virtual void Clear() override
		{
			Super::Clear();
			bSavedWantsToSprint = false;
			bSavedAiming = false;
			bSavedWantsToProne = false;
		}

		virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
		{
			Super::SetMoveFor(Character, InDeltaTime, NewAccel, ClientData);
			if (const UIronveilCharacterMovementComponent* Movement = Cast<UIronveilCharacterMovementComponent>(Character->GetCharacterMovement()))
			{
				bSavedWantsToSprint = Movement->WantsToSprint();
				bSavedAiming = Movement->IsAiming();
				bSavedWantsToProne = Movement->WantsToProne();
			}
		}

		virtual void PrepMoveFor(ACharacter* Character) override
		{
			Super::PrepMoveFor(Character);
			if (UIronveilCharacterMovementComponent* Movement = Cast<UIronveilCharacterMovementComponent>(Character->GetCharacterMovement()))
			{
				Movement->SetWantsToSprint(bSavedWantsToSprint);
				Movement->SetAiming(bSavedAiming);
				Movement->SetWantsToProne(bSavedWantsToProne);
			}
		}

		virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
		{
			const FSavedMove_Ironveil* Other = static_cast<const FSavedMove_Ironveil*>(NewMove.Get());
			if (bSavedWantsToSprint != Other->bSavedWantsToSprint || bSavedAiming != Other->bSavedAiming || bSavedWantsToProne != Other->bSavedWantsToProne)
			{
				return false;
			}
			return Super::CanCombineWith(NewMove, Character, MaxDelta);
		}

		virtual uint8 GetCompressedFlags() const override
		{
			uint8 Flags = Super::GetCompressedFlags();
			if (bSavedWantsToSprint)
			{
				Flags |= FlagWantsToSprint;
			}
			if (bSavedAiming)
			{
				Flags |= FlagAiming;
			}
			if (bSavedWantsToProne)
			{
				Flags |= FlagWantsToProne;
			}
			return Flags;
		}

	private:
		bool bSavedWantsToSprint = false;
		bool bSavedAiming = false;
		bool bSavedWantsToProne = false;
	};

	class FNetworkPredictionData_Client_Ironveil : public FNetworkPredictionData_Client_Character
	{
	public:
		explicit FNetworkPredictionData_Client_Ironveil(const UCharacterMovementComponent& ClientMovement)
			: FNetworkPredictionData_Client_Character(ClientMovement)
		{
		}

		virtual FSavedMovePtr AllocateNewMove() override
		{
			return FSavedMovePtr(new FSavedMove_Ironveil());
		}
	};
}

UIronveilCharacterMovementComponent::UIronveilCharacterMovementComponent()
{
	MaxWalkSpeed = 500.f;
	JumpZVelocity = 520.f;
	AirControl = 0.3f;
	BrakingDecelerationWalking = 2000.f;
	GroundFriction = 8.f;
	bOrientRotationToMovement = false;

	// Crouch is the engine's own: predicted on the owner and carried to the server in every saved move.
	GetNavAgentPropertiesRef().bCanCrouch = true;
	SetCrouchedHalfHeight(60.f);
	MaxWalkSpeedCrouched = 250.f;
	bCanWalkOffLedgesWhenCrouching = true;
}

bool UIronveilCharacterMovementComponent::IsSprinting() const
{
	return bWantsToSprint && !bIsAiming && !IsCrouching() && IsMovingOnGround() && !IsWading();
}

bool UIronveilCharacterMovementComponent::IsWading() const
{
	// Looked up once the level is playing (movement asks for its speed while the character is still being set up).
	const UWorld* World = GetWorld();
	if (!bMapInfoLookedUp && World && World->HasBegunPlay())
	{
		bMapInfoLookedUp = true;
		MapInfo = AIronveilMapInfo::Find(World);
		UE_LOG(LogIronveil, Verbose, TEXT("%s: map water %s."), *GetNameSafe(CharacterOwner), MapInfo.IsValid() && MapInfo->bHasWater ? *FString::Printf(TEXT("at %.0f cm"), MapInfo->WaterHeight) : TEXT("none"));
	}
	const AIronveilMapInfo* Info = MapInfo.Get();
	if (!Info || !Info->bHasWater || !UpdatedComponent || !CharacterOwner || !IsMovingOnGround())
	{
		return false;
	}
	const float FeetZ = UpdatedComponent->GetComponentLocation().Z - CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	return FeetZ < Info->WaterHeight - WadingDepth;
}

void UIronveilCharacterMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	// Nobody lies down in waist-deep water: wading in gets the character up onto the knees. Both the owner and the
	// server run this from the same move, so it needs no message of its own.
	if (bWantsToProne && IsWading())
	{
		bWantsToProne = false;
	}
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
}

float UIronveilCharacterMovementComponent::GetMaxSpeed() const
{
	const float Speed = GetStanceSpeed();
	return IsWading() ? Speed * WadingSpeedScale : Speed;
}

float UIronveilCharacterMovementComponent::GetStanceSpeed() const
{
	if (MovementMode == MOVE_Walking || MovementMode == MOVE_NavWalking)
	{
		if (IsSprinting())
		{
			return SprintSpeed;
		}
		if (IsProne())
		{
			return ProneSpeed;
		}
		// Crouched (the engine's crouch speed) is the slowest stance, whether aiming or not.
		if (bIsAiming && !IsCrouching())
		{
			return AimWalkSpeed;
		}
	}
	return Super::GetMaxSpeed();
}

FNetworkPredictionData_Client* UIronveilCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		UIronveilCharacterMovementComponent* MutableThis = const_cast<UIronveilCharacterMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FNetworkPredictionData_Client_Ironveil(*this);
	}
	return ClientPredictionData;
}

void UIronveilCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);

	bWantsToSprint = (Flags & FlagWantsToSprint) != 0;
	bIsAiming = (Flags & FlagAiming) != 0;
	bWantsToProne = (Flags & FlagWantsToProne) != 0;

	// The server learns a remote player's aim only from their moves; mirror it so spread and other clients agree.
	if (CharacterOwner && CharacterOwner->GetLocalRole() == ROLE_Authority)
	{
		if (AIronveilCharacter* IronveilCharacter = Cast<AIronveilCharacter>(CharacterOwner))
		{
			IronveilCharacter->SetAimingFromMovement(bIsAiming);
		}
	}
}

bool UIronveilCharacterMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	// Replaying saved moves rewrites these flags; keep the player's current input, as the engine does for crouch.
	const bool bRealWantsToSprint = bWantsToSprint;
	const bool bRealAiming = bIsAiming;
	const bool bRealWantsToProne = bWantsToProne;

	const bool bResult = Super::ClientUpdatePositionAfterServerUpdate();

	bWantsToSprint = bRealWantsToSprint;
	bIsAiming = bRealAiming;
	bWantsToProne = bRealWantsToProne;
	return bResult;
}
