#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Combat/CombatFeedback.h"
#include "IronveilBotController.generated.h"

class AIronveilCharacter;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class UInventoryComponent;

/**
 * A bot participant. Possesses the same AIronveilCharacter as humans and drives it through the same intents.
 * Decision logic is a small combat state machine (acquire, react, aim with shrinking error, burst-fire, strafe);
 * Phase 4 moves it to StateTree, whose tasks will call the same intents.
 *
 * Tuning is config-driven: override any value under [/Script/Ironveil.IronveilBotController] in DefaultGame.ini.
 */
UCLASS(config = Game)
class IRONVEIL_API AIronveilBotController : public AAIController, public ICombatFeedbackReceiver
{
	GENERATED_BODY()

public:
	AIronveilBotController();

	UInventoryComponent* GetInventory() const { return Inventory; }

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitPlayerState() override;
	virtual FVector GetFocalPointOnActor(const AActor* Actor) const override;

	// ICombatFeedbackReceiver: being shot makes the bot turn toward the attacker.
	virtual void ReceiveDamageTaken(const FDamageResult& Result) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

private:
	AIronveilCharacter* GetBotCharacter() const;
	bool IsMatchInProgress() const;
	APawn* SelectTarget() const;
	void SetTarget(APawn* NewTarget);
	void UpdateEngagement(AIronveilCharacter* Bot);
	void UpdateIdle(AIronveilCharacter* Bot, float DeltaSeconds);
	void Disengage(AIronveilCharacter* Bot);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAIPerceptionComponent> Perception;

	UPROPERTY()
	TObjectPtr<UAISenseConfig_Sight> SightConfig;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInventoryComponent> Inventory;

	/** Delay between first seeing a target and opening fire. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "s"))
	float ReactionTime = 0.6f;

	/** Aim error radius when a target is first acquired; shrinks to AimErrorMin over AimSettleTime. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "cm"))
	float AimErrorAtAcquire = 160.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.0", Units = "cm"))
	float AimErrorMin = 40.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.01", Units = "s"))
	float AimSettleTime = 3.f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.05", Units = "s"))
	float AimErrorRerollInterval = 0.35f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.05", Units = "s"))
	float BurstDuration = 0.6f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Combat", meta = (ClampMin = "0.05", Units = "s"))
	float BurstPause = 0.7f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.1", Units = "s"))
	float StrafeIntervalMin = 0.8f;

	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.1", Units = "s"))
	float StrafeIntervalMax = 2.f;

	/** Degrees per second the bot sweeps while it sees nobody. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Bot|Movement", meta = (ClampMin = "0.0"))
	float IdleTurnRate = 35.f;

	TWeakObjectPtr<APawn> CurrentTarget;
	double TargetAcquiredTime = 0.0;
	double NextAimRerollTime = 0.0;
	double NextBurstToggleTime = 0.0;
	double NextStrafeChangeTime = 0.0;
	FVector AimErrorOffset = FVector::ZeroVector;
	float StrafeDirection = 0.f;
	bool bBursting = false;

	TOptional<FVector> PendingThreatLocation;
};
