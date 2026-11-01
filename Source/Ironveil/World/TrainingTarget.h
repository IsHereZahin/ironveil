#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrainingTarget.generated.h"

class UHealthComponent;
class UStaticMeshComponent;
struct FDamageResult;

/**
 * A static practice dummy. Shows that the damage pipeline and UHealthComponent are not character-specific:
 * it has body and head hit zones, falls when eliminated and stands back up after ResetDelay.
 * It is not a match participant, so it never affects the result.
 */
UCLASS()
class IRONVEIL_API ATrainingTarget : public AActor
{
	GENERATED_BODY()

public:
	ATrainingTarget();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	void HandleDamaged(const FDamageResult& Result);
	void HandleDeath(const FDamageResult& KillingBlow);
	void StandUp();
	void ApplyPose();
	void RestoreColor();

	UFUNCTION()
	void OnRep_KnockedDown();

	/** Rotates the whole dummy around its base when it falls. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PostMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> TorsoMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> HeadMesh;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UHealthComponent> Health;

	UPROPERTY(EditDefaultsOnly, Category = "Training Target", meta = (ClampMin = "0.0", Units = "s"))
	float ResetDelay = 3.f;

	UPROPERTY(ReplicatedUsing = OnRep_KnockedDown)
	bool bKnockedDown = false;

	FTimerHandle ResetTimer;
	FTimerHandle FlashTimer;
};
