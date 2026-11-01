#pragma once

#include "CoreMinimal.h"
#include "Combat/DamageTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DamagePipeline.generated.h"

/**
 * The single entry point for applying damage. Every source (weapons now; explosions, zone, fall damage later)
 * goes through ApplyDamage so rules, target-side modifiers and feedback are applied consistently.
 *
 *   Source builds FDamageSpec -> authority check -> game rules -> target modifiers -> UHealthComponent -> feedback
 */
UCLASS()
class IRONVEIL_API UDamagePipeline : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Server only; returns an unapplied result on clients or when the target cannot be damaged. */
	static FDamageResult ApplyDamage(AActor* Target, const FDamageSpec& Spec);

	/** Hit zone of the struck component, read from a "HitZone.*" entry in its ComponentTags. Defaults to HitZone.Body. */
	static FGameplayTag ResolveHitZone(const FHitResult& Hit);

private:
	static void NotifyFeedback(const FDamageResult& Result, const AActor* Target);
};
