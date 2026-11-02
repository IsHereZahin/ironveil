#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IronveilCharacterMovementComponent.generated.h"

/**
 * Adds sprint and aim speeds on top of the engine's predicted character movement.
 * bWantsToSprint / bIsAiming travel as compressed flags in FSavedMove_Ironveil, so the server replays them with
 * each move and corrections stay in sync.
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

	/** Simulated proxies: the acceleration the server sent (AIronveilCharacter::ReplicatedAcceleration), kept until the next one. */
	void SetReplicatedAcceleration(const FVector& InAcceleration);

	/**
	 * Where the character is being driven, as the input acceleration animation expects: the player's input, or for a
	 * bot following a path (which moves without input) the direction it was asked to go at full acceleration.
	 */
	FVector GetIntendedAcceleration() const { return Acceleration.IsNearlyZero() ? RequestedMoveIntent : Acceleration; }

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 850.f;

	UPROPERTY(EditDefaultsOnly, Category = "Ironveil Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float AimWalkSpeed = 300.f;

protected:
	virtual void SimulateMovement(float DeltaTime) override;
	virtual bool ApplyRequestedMove(float DeltaTime, float MaxAccel, float MaxSpeed, float Friction, float BrakingDeceleration,
		FVector& OutAcceleration, float& OutRequestedSpeed) override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual bool ClientUpdatePositionAfterServerUpdate() override;

private:
	bool bWantsToSprint = false;
	bool bIsAiming = false;
	bool bHasReplicatedAcceleration = false;
	/** This frame's path-following request as an input acceleration; zero without one. */
	FVector RequestedMoveIntent = FVector::ZeroVector;
};
