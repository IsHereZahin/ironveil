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

	/** Firing, sprinting, switching weapon or reloading before it ends cancels the use and keeps the item. */
	UPROPERTY(EditDefaultsOnly, Category = "Healing", meta = (ClampMin = "0.1", Units = "s"))
	float UseDuration = 3.f;
};
