#pragma once

#include "CoreMinimal.h"
#include "Core/IronveilGameplayTags.h"
#include "Engine/HitResult.h"
#include "GameplayTagContainer.h"
#include "DamageTypes.generated.h"

class AController;

/**
 * A request to damage something. Built by the damage source (weapon, world) and resolved by UDamagePipeline.
 * Phase 2: built on the server from a validated shot, so it never trusts client-supplied amounts.
 */
USTRUCT()
struct IRONVEIL_API FDamageSpec
{
	GENERATED_BODY()

	/** Damage after source-side modifiers (falloff, hit zone). Target-side modifiers run in the pipeline. */
	UPROPERTY()
	float Amount = 0.f;

	UPROPERTY()
	FGameplayTag DamageType;

	UPROPERTY()
	FGameplayTag HitZone;

	/** Who gets credit for the damage. */
	UPROPERTY()
	TWeakObjectPtr<AController> Instigator;

	/** What dealt it, e.g. the weapon actor. */
	UPROPERTY()
	TWeakObjectPtr<AActor> DamageCauser;

	UPROPERTY()
	FHitResult Hit;
};

/** What a damage request actually did. */
USTRUCT()
struct IRONVEIL_API FDamageResult
{
	GENERATED_BODY()

	UPROPERTY()
	FDamageSpec Spec;

	UPROPERTY()
	TWeakObjectPtr<AActor> Target;

	UPROPERTY()
	float AppliedAmount = 0.f;

	UPROPERTY()
	float HealthRemaining = 0.f;

	UPROPERTY()
	bool bKilled = false;

	bool WasApplied() const { return AppliedAmount > 0.f; }
	bool IsHeadshot() const { return Spec.HitZone.MatchesTag(IronveilTags::HitZone_Head); }
};
