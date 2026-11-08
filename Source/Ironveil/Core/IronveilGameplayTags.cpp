#include "Core/IronveilGameplayTags.h"

namespace IronveilTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Damage_Type_Ballistic, "Damage.Type.Ballistic", "Bullets and pellets.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Damage_Type_World, "Damage.Type.World", "Environment, e.g. falling out of the world.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Damage_Type_Explosive, "Damage.Type.Explosive", "Blasts: grenades.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Damage_Type_Fire, "Damage.Type.Fire", "Burning: an incendiary's flames.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(HitZone, "HitZone", "Parent of all hit zones. Put a HitZone.* name in a component's ComponentTags to mark it.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(HitZone_Head, "HitZone.Head", "Head hits.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(HitZone_Body, "HitZone.Body", "Torso hits; the default when no zone is tagged.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(HitZone_Limb, "HitZone.Limb", "Arm and leg hits.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Weapon, "Item.Type.Weapon", "Equippable weapons.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Ammo, "Item.Type.Ammo", "Stackable ammunition.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Armor, "Item.Type.Armor", "Armour, applied to the wearer when picked up rather than carried.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Healing, "Item.Type.Healing", "Consumables that restore health over a use time.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Throwable, "Item.Type.Throwable", "Thrown by hand: grenades.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Backpack, "Item.Type.Backpack", "Worn; raises how much can be carried.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Type_Attachment, "Item.Type.Attachment", "Weapon attachments: sights, muzzles, magazines, grips and stocks.");
}
