#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IronveilCharacterMovementComponent.generated.h"

/**
 * Adds sprint and aim speeds on top of the engine's predicted character movement.
 * Phase 2: bWantsToSprint / bIsAiming become compressed flags in a custom FSavedMove_Character so the server
 * replays them with each move and corrections stay in sync. The speed logic here does not change.
 */
UCLASS()
class IRONVEIL_API UIronveilCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UIronveilCharacterMovementComponent();

	virtual float GetMaxSpeed() const override;

	void SetWantsToSprint(bool bNewWantsToSprint) { bWantsToSprint = bNewWantsToSprint; }
	bool WantsToSprint() const { return bWantsToSprint; }
	bool IsSprinting() const;

	void SetAiming(bool bNewAiming) { bIsAiming = bNewAiming; }

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 850.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float AimWalkSpeed = 300.f;

private:
	bool bWantsToSprint = false;
	bool bIsAiming = false;
};
