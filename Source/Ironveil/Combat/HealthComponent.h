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
DECLARE_MULTICAST_DELEGATE_TwoParams(FHealthKnockedDownEvent, UHealthComponent* /*HealthComponent*/, bool /*bKnockedDown*/);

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

	/**
	 * Knocked down: alive but out of the fight, crawling and bleeding out of the knock health (KnockHealthMax,
	 * BleedPerSecond) until a teammate revives them or anyone finishes them. Damage then comes off the knock health.
	 */
	bool IsKnockedDown() const { return bKnockedDown; }
	float GetKnockHealth() const { return KnockHealth; }
	float GetKnockHealthMax() const { return KnockHealthMax; }
	float GetKnockHealthNormalized() const { return KnockHealthMax > 0.f ? KnockHealth / KnockHealthMax : 0.f; }
	bool IsBleedPaused() const { return bBleedPaused; }

	/** Server only. Use UDamagePipeline::ApplyDamage instead so game rules and target modifiers run first. */
	FDamageResult ApplyResolvedDamage(const FDamageSpec& Spec, float Amount);

	/**
	 * Server only: the blow Spec would have killed, but the owner is knocked down instead (UDamagePipeline decides
	 * when). Spec's instigator is credited with the elimination should the owner bleed out.
	 */
	FDamageResult ApplyKnockdown(const FDamageSpec& Spec);

	/** Server only: a teammate's revive puts the owner back on their feet with NewHealth. */
	void Revive(float NewHealth);

	/** Server only: the bleeding stops while a teammate is reviving. */
	void SetBleedPaused(bool bPaused);

	/** Server only: ends a knocked-down owner at once (its team has nobody left standing), credited to its knocker. */
	void FinishKnockedDown();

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

	/** Fires on the server and, via replication, on clients when the owner goes down or gets back up. */
	FHealthKnockedDownEvent OnKnockedDownChanged;

protected:
	virtual void InitializeComponent() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	bool HasOwnerAuthority() const;
	void SetHealth(float NewHealth);
	void SetKnockedDown(bool bNewKnockedDown);
	/** Ends the owner: dead, with Spec (and Amount) as the killing blow. */
	FDamageResult Kill(const FDamageSpec& Spec, float Amount);

	UFUNCTION()
	void OnRep_KnockedDown();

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

	/** The knock health a knocked-down owner starts with. */
	UPROPERTY(EditDefaultsOnly, Category = "Health|Knockdown", meta = (ClampMin = "1.0"))
	float KnockHealthMax = 30.f;

	UPROPERTY(EditDefaultsOnly, Category = "Health|Knockdown", meta = (ClampMin = "0.0", Units = "s"))
	float BleedPerSecond = 1.f;

	UPROPERTY(ReplicatedUsing = OnRep_KnockedDown)
	bool bKnockedDown = false;

	UPROPERTY(Replicated)
	float KnockHealth = 0.f;

	UPROPERTY(Replicated)
	bool bBleedPaused = false;

	/** Server: the blow that knocked the owner down, credited if they bleed out or their team falls. */
	FDamageSpec KnockedBy;
};
