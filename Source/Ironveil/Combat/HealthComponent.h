#pragma once

#include "CoreMinimal.h"
#include "Combat/DamageTypes.h"
#include "Components/ActorComponent.h"
#include "HealthComponent.generated.h"

class UHealthComponent;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FHealthChangedEvent, UHealthComponent* /*HealthComponent*/, float /*OldHealth*/, float /*NewHealth*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FHealthDamagedEvent, const FDamageResult& /*Result*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FHealthDeathEvent, const FDamageResult& /*KillingBlow*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FHealthDeathStateChangedEvent, UHealthComponent* /*HealthComponent*/, bool /*bIsDead*/);

/**
 * Health for anything that can be damaged: characters, bots, training targets, later vehicles or doors.
 * Server-authoritative; health replicates to every client the owner is relevant to.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHealthComponent();

	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }
	float GetHealthNormalized() const { return MaxHealth > 0.f ? Health / MaxHealth : 0.f; }
	bool IsAlive() const { return !bIsDead; }

	/** Server only. Use UDamagePipeline::ApplyDamage instead so game rules and target modifiers run first. */
	FDamageResult ApplyResolvedDamage(const FDamageSpec& Spec, float Amount);

	/** Server only. Returns the amount actually healed. */
	float Heal(float Amount);

	/** Server only. Restores full health and clears the dead state (respawns, training-target resets). */
	void ResetHealth();

	/** Fires on the server and, via replication, on clients. */
	FHealthChangedEvent OnHealthChanged;

	/** Server only. */
	FHealthDamagedEvent OnDamaged;

	/** Server only. Fires once per death. */
	FHealthDeathEvent OnDeath;

	/** Fires on the server and, via replication, on clients, so every machine can present death and recovery. */
	FHealthDeathStateChangedEvent OnDeathStateChanged;

protected:
	virtual void InitializeComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	bool HasOwnerAuthority() const;
	void SetHealth(float NewHealth);

	UFUNCTION()
	void OnRep_Health(float OldHealth);

	UFUNCTION()
	void OnRep_IsDead();

	UPROPERTY(EditDefaultsOnly, Category = "Health", meta = (ClampMin = "1.0"))
	float MaxHealth = 100.f;

	UPROPERTY(ReplicatedUsing = OnRep_Health)
	float Health = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_IsDead)
	bool bIsDead = false;
};
