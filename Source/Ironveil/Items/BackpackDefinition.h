#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "BackpackDefinition.generated.h"

/**
 * A backpack: worn, not carried (UInventoryComponent::GetBag). A better one replaces the one worn, which is dropped.
 * It raises how much of each stackable item (ammo, medkits, grenades) can be carried
 * (UInventoryComponent::GetCarryLimit).
 */
UCLASS(Abstract)
class IRONVEIL_API UBackpackDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UBackpackDefinition();

	/** 1 to 3; a pickup is only taken over a lower level. */
	UPROPERTY(EditDefaultsOnly, Category = "Backpack", meta = (ClampMin = "1", ClampMax = "3"))
	int32 Level = 1;

	/** Carry limits are multiplied by this while it is worn (no backpack: 1). */
	UPROPERTY(EditDefaultsOnly, Category = "Backpack", meta = (ClampMin = "1.0"))
	float CapacityMultiplier = 1.5f;
};
