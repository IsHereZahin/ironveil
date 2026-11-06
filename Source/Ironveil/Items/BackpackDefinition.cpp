#include "Items/BackpackDefinition.h"

#include "Core/IronveilGameplayTags.h"

UBackpackDefinition::UBackpackDefinition()
{
	ItemType = IronveilTags::Item_Type_Backpack;
	MaxStackSize = 1;
	MaxCarried = 1;
}
