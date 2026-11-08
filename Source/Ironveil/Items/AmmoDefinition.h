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

	/** The calibre's colour: the band on its box and its label, so each kind is told apart at a glance. */
	UPROPERTY(EditDefaultsOnly, Category = "Ammo")
	FLinearColor Color = FLinearColor(0.85f, 0.7f, 0.3f);
};
