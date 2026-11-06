#pragma once

#include "CoreMinimal.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ThrowableDefinition.h"
#include "Weapons/WeaponDefinition.h"
#include "IronveilStarterDefinitions.generated.h"

/*
 * Native starter content so the project runs from a clean checkout with no binary assets.
 * These are ordinary definitions, not special cases: new items should be data-only Blueprint subclasses of
 * UWeaponDefinition, UAmmoDefinition, UArmorDefinition or UHealingDefinition (or of these classes to tweak them).
 */

UCLASS()
class IRONVEIL_API UAmmoDef_Rifle : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Rifle();
};

/** Used by the pistol and the SMG. */
UCLASS()
class IRONVEIL_API UAmmoDef_Pistol : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Pistol();
};

UCLASS()
class IRONVEIL_API UWeaponDef_AssaultRifle : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_AssaultRifle();
};

/** The sidearm in every human loadout. */
UCLASS()
class IRONVEIL_API UWeaponDef_Pistol : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_Pistol();
};

/** A primary found only as a pickup: fast and close-range. */
UCLASS()
class IRONVEIL_API UWeaponDef_SMG : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_SMG();
};

UCLASS()
class IRONVEIL_API UArmorDef_Plate : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_Plate();
};

UCLASS()
class IRONVEIL_API UHealingDef_Medkit : public UHealingDefinition
{
	GENERATED_BODY()

public:
	UHealingDef_Medkit();
};

UCLASS()
class IRONVEIL_API UThrowableDef_FragGrenade : public UThrowableDefinition
{
	GENERATED_BODY()

public:
	UThrowableDef_FragGrenade();
};

/** Backpacks: level 1 carries half as much again, level 2 twice, level 3 two and a half times. */
UCLASS()
class IRONVEIL_API UBackpackDef_Level1 : public UBackpackDefinition
{
	GENERATED_BODY()

public:
	UBackpackDef_Level1();
};

UCLASS()
class IRONVEIL_API UBackpackDef_Level2 : public UBackpackDefinition
{
	GENERATED_BODY()

public:
	UBackpackDef_Level2();
};

UCLASS()
class IRONVEIL_API UBackpackDef_Level3 : public UBackpackDefinition
{
	GENERATED_BODY()

public:
	UBackpackDef_Level3();
};
