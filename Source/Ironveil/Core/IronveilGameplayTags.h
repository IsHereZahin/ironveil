#pragma once

#include "NativeGameplayTags.h"

/**
 * Native gameplay tags. Damage types, hit zones and item types are tags rather than enums so new
 * ones can be added (and matched hierarchically, e.g. "HitZone") without touching the systems that use them.
 */
namespace IronveilTags
{
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_Type_Ballistic);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_Type_World);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_Type_Explosive);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_Type_Fire);

	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitZone);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitZone_Head);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitZone_Body);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitZone_Limb);

	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Weapon);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Ammo);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Armor);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Healing);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Throwable);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Backpack);
	IRONVEIL_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Item_Type_Attachment);
}
