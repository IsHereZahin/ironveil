#pragma once

#include "CoreMinimal.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/AttachmentDefinition.h"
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

// --- Ammunition: one calibre per family of weapons, each with its own colour.

/** 5.56 mm: the assault rifle. */
UCLASS()
class IRONVEIL_API UAmmoDef_Rifle : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Rifle();
};

/** 9 mm: the pistol and the SMG. */
UCLASS()
class IRONVEIL_API UAmmoDef_Pistol : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Pistol();
};

/** 7.62 mm: the DMR. */
UCLASS()
class IRONVEIL_API UAmmoDef_Rifle762 : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Rifle762();
};

/** 12 gauge shells: the shotgun. */
UCLASS()
class IRONVEIL_API UAmmoDef_Shotgun : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Shotgun();
};

/** .338 Magnum: the sniper rifle. */
UCLASS()
class IRONVEIL_API UAmmoDef_Magnum : public UAmmoDefinition
{
	GENERATED_BODY()

public:
	UAmmoDef_Magnum();
};

// --- Weapons.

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

/** A pump shotgun: eight pellets a shell, deadly inside a room and weak beyond it. */
UCLASS()
class IRONVEIL_API UWeaponDef_Shotgun : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_Shotgun();
};

/** A designated marksman rifle: semi-automatic, hard-hitting and accurate at range. */
UCLASS()
class IRONVEIL_API UWeaponDef_DMR : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_DMR();
};

/** A bolt-action sniper rifle: slow, rare and the hardest hit in the game, with no shot assistance. */
UCLASS()
class IRONVEIL_API UWeaponDef_Sniper : public UWeaponDefinition
{
	GENERATED_BODY()

public:
	UWeaponDef_Sniper();
};

// --- Armour: helmets and vests at three levels.

UCLASS()
class IRONVEIL_API UArmorDef_HelmetLevel1 : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_HelmetLevel1();
};

UCLASS()
class IRONVEIL_API UArmorDef_HelmetLevel2 : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_HelmetLevel2();
};

UCLASS()
class IRONVEIL_API UArmorDef_HelmetLevel3 : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_HelmetLevel3();
};

UCLASS()
class IRONVEIL_API UArmorDef_VestLevel1 : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_VestLevel1();
};

UCLASS()
class IRONVEIL_API UArmorDef_VestLevel2 : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_VestLevel2();
};

UCLASS()
class IRONVEIL_API UArmorDef_VestLevel3 : public UArmorDefinition
{
	GENERATED_BODY()

public:
	UArmorDef_VestLevel3();
};

// --- Healing: small and quick to large and slow.

/** A field dressing: a little health, quickly, and only up to 75. */
UCLASS()
class IRONVEIL_API UHealingDef_Bandage : public UHealingDefinition
{
	GENERATED_BODY()

public:
	UHealingDef_Bandage();
};

/** A first aid kit: up to 75 health. */
UCLASS()
class IRONVEIL_API UHealingDef_FirstAid : public UHealingDefinition
{
	GENERATED_BODY()

public:
	UHealingDef_FirstAid();
};

/** A med kit: back to full health, slowly. */
UCLASS()
class IRONVEIL_API UHealingDef_Medkit : public UHealingDefinition
{
	GENERATED_BODY()

public:
	UHealingDef_Medkit();
};

/** An energy drink: a little health that comes in over the next seconds, quick to drink. */
UCLASS()
class IRONVEIL_API UHealingDef_EnergyDrink : public UHealingDefinition
{
	GENERATED_BODY()

public:
	UHealingDef_EnergyDrink();
};

// --- Throwables.

UCLASS()
class IRONVEIL_API UThrowableDef_FragGrenade : public UThrowableDefinition
{
	GENERATED_BODY()

public:
	UThrowableDef_FragGrenade();
};

UCLASS()
class IRONVEIL_API UThrowableDef_Smoke : public UThrowableDefinition
{
	GENERATED_BODY()

public:
	UThrowableDef_Smoke();
};

UCLASS()
class IRONVEIL_API UThrowableDef_Flash : public UThrowableDefinition
{
	GENERATED_BODY()

public:
	UThrowableDef_Flash();
};

/** An incendiary grenade: sets the ground alight where it lands. */
UCLASS()
class IRONVEIL_API UThrowableDef_Incendiary : public UThrowableDefinition
{
	GENERATED_BODY()

public:
	UThrowableDef_Incendiary();
};

// --- Backpacks: level 1 carries half as much again, level 2 twice, level 3 two and a half times.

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

// --- Attachments.

UCLASS()
class IRONVEIL_API UAttachmentDef_RedDot : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_RedDot();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_Holo : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_Holo();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_Scope2x : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_Scope2x();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_Scope4x : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_Scope4x();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_Scope8x : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_Scope8x();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_Suppressor : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_Suppressor();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_ExtendedMag : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_ExtendedMag();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_VerticalGrip : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_VerticalGrip();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_AngledGrip : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_AngledGrip();
};

UCLASS()
class IRONVEIL_API UAttachmentDef_TacticalStock : public UAttachmentDefinition
{
	GENERATED_BODY()

public:
	UAttachmentDef_TacticalStock();
};

namespace IronveilItems
{
	/** Every item the game has, for loot tables, the item catalog and tests. */
	IRONVEIL_API TArray<TSubclassOf<UItemDefinition>> AllItems();
}
