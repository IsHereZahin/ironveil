#include "Items/ThrowableDefinition.h"

#include "Core/IronveilGameplayTags.h"
#include "Weapons/IronveilGrenade.h"

UThrowableDefinition::UThrowableDefinition()
{
	ItemType = IronveilTags::Item_Type_Throwable;
	MaxStackSize = 4;
	MaxCarried = 4;
	ProjectileClass = AIronveilGrenade::StaticClass();
}
