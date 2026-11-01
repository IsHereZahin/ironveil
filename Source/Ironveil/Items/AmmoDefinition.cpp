#include "Items/AmmoDefinition.h"

#include "Core/IronveilGameplayTags.h"

UAmmoDefinition::UAmmoDefinition()
{
	ItemType = IronveilTags::Item_Type_Ammo;
	MaxStackSize = 999;
}
