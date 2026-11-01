#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "ArmorDefinition.generated.h"

/** Armour that is put on when picked up (UArmorComponent) rather than carried in the inventory. */
UCLASS(Abstract)
class IRONVEIL_API UArmorDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UArmorDefinition();

	/** Armour points added, up to the wearer's maximum. */
	UPROPERTY(EditDefaultsOnly, Category = "Armour", meta = (ClampMin = "1.0"))
	float ArmorAmount = 50.f;
};
