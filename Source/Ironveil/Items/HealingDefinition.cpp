#include "Items/HealingDefinition.h"

#include "Core/IronveilGameplayTags.h"

UHealingDefinition::UHealingDefinition()
{
	ItemType = IronveilTags::Item_Type_Healing;
	MaxStackSize = 3;
	MaxCarried = 3;
}
