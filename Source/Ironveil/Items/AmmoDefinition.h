#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "AmmoDefinition.generated.h"

/** A stackable ammunition type. Weapons reference one through UWeaponDefinition::AmmoType. */
UCLASS(Abstract)
class IRONVEIL_API UAmmoDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UAmmoDefinition();
};
