#pragma once

#include "CoreMinimal.h"
#include "Items/AmmoDefinition.h"
#include "Weapons/WeaponDefinition.h"
#include "IronveilStarterDefinitions.generated.h"

/*
 * Native starter content so the project runs from a clean checkout with no binary assets.
 * These are ordinary definitions, not special cases: new weapons and ammo should be data-only Blueprint
 * subclasses of UWeaponDefinition / UAmmoDefinition (or of these classes to tweak them).
 */

UCLASS()
class IRONVEIL_API UAmmoDef_Rifle : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Rifle();
};

UCLASS()
class IRONVEIL_API UWeaponDef_AssaultRifle : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_AssaultRifle();
};
