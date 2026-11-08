#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "HealingDefinition.generated.h"

/** A carried consumable that restores health after a use time (AIronveilCharacter::StartHealing). */
UCLASS(Abstract)
class IRONVEIL_API UHealingDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UHealingDefinition();

	UPROPERTY(EditDefaultsOnly, Category = "Healing", meta = (ClampMin = "1.0"))
	float HealAmount = 50.f;

	/** It heals no one above this much health (a bandage or first aid only patches up; a med kit restores fully). */
	UPROPERTY(EditDefaultsOnly, Category = "Healing", meta = (ClampMin = "1.0"))
	float HealCap = 100.f;

	/** Above 0, HealAmount comes in over this long after use instead of at once (a drink's boost). */
	UPROPERTY(EditDefaultsOnly, Category = "Healing", meta = (ClampMin = "0.0", Units = "s"))
	float OverTimeSeconds = 0.f;

	/** Firing, sprinting, switching weapon or reloading before it ends cancels the use and keeps the item. */
	UPROPERTY(EditDefaultsOnly, Category = "Healing", meta = (ClampMin = "0.1", Units = "s"))
	float UseDuration = 3.f;
};
