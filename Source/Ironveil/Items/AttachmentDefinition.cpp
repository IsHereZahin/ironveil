#include "Items/AttachmentDefinition.h"

#include "Core/IronveilGameplayTags.h"

UAttachmentDefinition::UAttachmentDefinition()
{
	ItemType = IronveilTags::Item_Type_Attachment;
	MaxStackSize = 1;
	MaxCarried = 3;
}
