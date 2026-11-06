#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IronveilCharacterMovementComponent.generated.h"

class AIronveilMapInfo;

/**
 * Adds sprint, aim and prone speeds on top of the engine's predicted character movement.
 * bWantsToSprint / bIsAiming / bWantsToProne travel as compressed flags in FSavedMove_Ironveil, so the server replays
 * them with each move and corrections stay in sync. Prone is a deeper crouch: it keeps the crouched capsule and only
 * applies while crouched. In a map's water (AIronveilMapInfo) the character wades: slower, with no sprint and no
 * lying down. The water is part of the map, so the owner and the server agree on it without sending anything.
 */
UCLASS()
class IRONVEIL_API UIronveilCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UIronveilCharacterMovementComponent();

	virtual float GetMaxSpeed() const override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

	void SetWantsToSprint(bool bNewWantsToSprint) { bWantsToSprint = bNewWantsToSprint; }
	bool WantsToSprint() const { return bWantsToSprint; }
	bool IsSprinting() const;

	void SetAiming(bool bNewAiming) { bIsAiming = bNewAiming; }
	bool IsAiming() const { return bIsAiming; }

	void SetWantsToProne(bool bNewWantsToProne) { bWantsToProne = bNewWantsToProne; }
	bool WantsToProne() const { return bWantsToProne; }
	/** Lying down: wanting to, while crouched. */
	bool IsProne() const { return bWantsToProne && IsCrouching(); }

	/** On the ground with the feet under the map's water, deeper than WadingDepth. */
	bool IsWading() const;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 850.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float AimWalkSpeed = 300.f;

	/** Crawling, whether aiming or not. */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float ProneSpeed = 100.f;

	/** Speeds are scaled by this in water (rivers are waist-deep, the beach's shallows knee-deep). */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float WadingSpeedScale = 0.5f;

	/** How far under the water the feet must be before it slows the character (puddle-deep edges do not). */
	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm"))
	float WadingDepth = 30.f;

protected:
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual bool ClientUpdatePositionAfterServerUpdate() override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;

private:
	/** The speed for the stance (sprint, prone, aim, crouch or walk), before water slows it. */
	float GetStanceSpeed() const;

	bool bWantsToSprint = false;
	bool bIsAiming = false;
	bool bWantsToProne = false;

	/** The map's info, looked up once (its water level). */
	mutable TWeakObjectPtr<const AIronveilMapInfo> MapInfo;
	mutable bool bMapInfoLookedUp = false;
};
