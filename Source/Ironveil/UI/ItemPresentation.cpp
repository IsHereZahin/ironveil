#include "UI/ItemPresentation.h"

#include "Characters/IronveilCharacter.h"
#include "Combat/ArmorComponent.h"
#include "GameFramework/Controller.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Items/ArmorDefinition.h"
#include "Items/AttachmentDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemPickup.h"
#include "Items/ThrowableDefinition.h"
#include "UI/IronveilUIResources.h"
#include "UI/IronveilUIStyle.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

#define LOCTEXT_NAMESPACE "IronveilItemPresentation"

namespace IronveilItemPresentation
{
	namespace
	{
		/** The first carried weapon Test accepts, or null. */
		const UWeaponDefinition* FindCarriedWeapon(const AIronveilCharacter* Character, TFunctionRef<bool(const UWeaponDefinition&)> Test)
		{
			const UEquipmentComponent* Equipment = Character ? Character->GetEquipment() : nullptr;
			for (int32 Slot = 0; Equipment && Slot < static_cast<int32>(EWeaponSlot::Count); ++Slot)
			{
				const AIronveilWeapon* Weapon = Equipment->GetWeaponInSlot(static_cast<EWeaponSlot>(Slot));
				const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
				if (Definition && Test(*Definition))
				{
					return Definition;
				}
			}
			return nullptr;
		}
	}

	ECategory GetCategory(const UItemDefinition& Item)
	{
		if (Item.IsA<UWeaponDefinition>()) return ECategory::Weapon;
		if (Item.IsA<UAmmoDefinition>()) return ECategory::Ammo;
		if (Item.IsA<UArmorDefinition>()) return ECategory::Armor;
		if (Item.IsA<UHealingDefinition>()) return ECategory::Healing;
		if (Item.IsA<UThrowableDefinition>()) return ECategory::Throwable;
		if (Item.IsA<UAttachmentDefinition>()) return ECategory::Attachment;
		if (Item.IsA<UBackpackDefinition>()) return ECategory::Backpack;
		return ECategory::Other;
	}

	FText GetCategoryName(ECategory Category)
	{
		switch (Category)
		{
		case ECategory::Weapon: return LOCTEXT("Weapons", "Weapons");
		case ECategory::Ammo: return LOCTEXT("Ammo", "Ammunition");
		case ECategory::Armor: return LOCTEXT("Armor", "Armour");
		case ECategory::Healing: return LOCTEXT("Healing", "Healing");
		case ECategory::Throwable: return LOCTEXT("Throwables", "Throwables");
		case ECategory::Attachment: return LOCTEXT("Attachments", "Attachments");
		case ECategory::Backpack: return LOCTEXT("Backpacks", "Backpacks");
		default: return LOCTEXT("Other", "Other");
		}
	}

	TCHAR GetGlyph(const UItemDefinition& Item)
	{
		switch (GetCategory(Item))
		{
		case ECategory::Weapon: return IronveilIcons::ForWeapon(Cast<UWeaponDefinition>(&Item)->Presentation.HudIcon);
		case ECategory::Ammo: return IronveilIcons::Fire;
		case ECategory::Armor: return IronveilIcons::Shield;
		case ECategory::Healing: return IronveilIcons::Medkit;
		case ECategory::Throwable: return IronveilIcons::Grenade;
		case ECategory::Attachment: return IronveilIcons::Scope;
		case ECategory::Backpack: return IronveilIcons::Backpack;
		default: return IronveilIcons::PickUp;
		}
	}

	FLinearColor GetAccent(const UItemDefinition& Item)
	{
		switch (GetCategory(Item))
		{
		case ECategory::Weapon: return IronveilUIStyle::AccentColor;
		case ECategory::Ammo: return Cast<UAmmoDefinition>(&Item)->Color;
		case ECategory::Armor: return FLinearColor::FromSRGBColor(FColor(110, 168, 236));
		case ECategory::Healing: return FLinearColor::FromSRGBColor(FColor(112, 206, 128));
		case ECategory::Throwable: return FLinearColor::FromSRGBColor(FColor(228, 132, 64));
		case ECategory::Attachment: return FLinearColor::FromSRGBColor(FColor(178, 146, 236));
		case ECategory::Backpack: return FLinearColor::FromSRGBColor(FColor(200, 164, 112));
		default: return IronveilUIStyle::TextColor;
		}
	}

	FText GetName(const FItemGrant& Grant)
	{
		const UItemDefinition* Item = Grant.Item ? GetDefault<UItemDefinition>(Grant.Item) : nullptr;
		if (!Item)
		{
			return FText::GetEmpty();
		}
		return Grant.Count > 1 ? FText::Format(LOCTEXT("NameCount", "{0} x{1}"), Item->DisplayName, Grant.Count) : Item->DisplayName;
	}

	FText GetDetail(const FItemGrant& Grant, const AIronveilCharacter* Character)
	{
		const UItemDefinition* Item = Grant.Item ? GetDefault<UItemDefinition>(Grant.Item) : nullptr;
		if (!Item)
		{
			return FText::GetEmpty();
		}
		if (const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(Item))
		{
			const UItemDefinition* Ammo = Weapon->AmmoType ? GetDefault<UItemDefinition>(Weapon->AmmoType) : nullptr;
			return Ammo ? FText::Format(LOCTEXT("WeaponDetail", "Takes {0}"), Ammo->DisplayName) : FText::GetEmpty();
		}
		if (Item->IsA<UAmmoDefinition>())
		{
			const UWeaponDefinition* For = FindCarriedWeapon(Character, [&Grant](const UWeaponDefinition& Weapon) { return Weapon.AmmoType == Grant.Item; });
			return For ? FText::Format(LOCTEXT("AmmoFits", "For your {0}"), For->DisplayName) : LOCTEXT("AmmoUnused", "No weapon for it");
		}
		if (const UAttachmentDefinition* Attachment = Cast<UAttachmentDefinition>(Item))
		{
			const float Zoom = Attachment->ZoomLevels.Num() > 0 ? Attachment->ZoomLevels.Last() : 1.f;
			const UWeaponDefinition* For = FindCarriedWeapon(Character, [Attachment, Zoom](const UWeaponDefinition& Weapon)
			{
				const bool bHasSlot = (Weapon.AttachmentSlots & IronveilAttachments::Bit(Attachment->Slot)) != 0;
				return bHasSlot && (Attachment->Slot != EAttachmentSlot::Sight || Zoom <= Weapon.MaxSightZoom + KINDA_SMALL_NUMBER);
			});
			return For ? FText::Format(LOCTEXT("AttachmentFits", "Fits your {0}"), For->DisplayName) : LOCTEXT("AttachmentUnused", "No weapon for it");
		}
		if (const UArmorDefinition* ArmorItem = Cast<UArmorDefinition>(Item))
		{
			const float Left = Grant.Durability > 0.f ? Grant.Durability : ArmorItem->MaxDurability;
			const FText State = FText::Format(LOCTEXT("ArmorState", "{0}/{1}  ·  stops {2}%"), FMath::RoundToInt(Left), FMath::RoundToInt(ArmorItem->MaxDurability),
				FMath::RoundToInt(ArmorItem->DamageReduction * 100.f));
			const UArmorComponent* Armor = Character ? Character->GetArmor() : nullptr;
			if (Armor && !Armor->IsBetter(TSubclassOf<UArmorDefinition>(Grant.Item.Get()), Grant.Durability))
			{
				return FText::Format(LOCTEXT("ArmorWorse", "{0}  ·  yours is better"), State);
			}
			return State;
		}
		if (const UHealingDefinition* Healing = Cast<UHealingDefinition>(Item))
		{
			if (Healing->OverTimeSeconds > 0.f)
			{
				return FText::Format(LOCTEXT("HealOverTime", "+{0} health over {1} s"), FMath::RoundToInt(Healing->HealAmount), FMath::RoundToInt(Healing->OverTimeSeconds));
			}
			return Healing->HealCap < 100.f
				? FText::Format(LOCTEXT("HealCapped", "Heals up to {0}  ·  {1} s"), FMath::RoundToInt(Healing->HealCap), FText::AsNumber(Healing->UseDuration))
				: FText::Format(LOCTEXT("HealFull", "Heals fully  ·  {0} s"), FText::AsNumber(Healing->UseDuration));
		}
		if (const UThrowableDefinition* Throwable = Cast<UThrowableDefinition>(Item))
		{
			switch (Throwable->Effect)
			{
			case EThrowableEffect::Smoke: return LOCTEXT("Smoke", "Smoke cloud");
			case EThrowableEffect::Flash: return LOCTEXT("Flash", "Blinds who sees it");
			case EThrowableEffect::Fire: return LOCTEXT("Fire", "Sets the ground alight");
			default: return LOCTEXT("Frag", "Blast and shrapnel");
			}
		}
		if (const UBackpackDefinition* Bag = Cast<UBackpackDefinition>(Item))
		{
			const AController* Controller = Character ? Character->GetController() : nullptr;
			const UInventoryComponent* Inventory = Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
			if (Inventory && Inventory->GetBagLevel() >= Bag->Level)
			{
				return LOCTEXT("BagWorse", "Yours carries as much");
			}
			return FText::Format(LOCTEXT("BagDetail", "Carries {0}x as much"), FText::AsNumber(Bag->CapacityMultiplier));
		}
		return FText::GetEmpty();
	}
}

#undef LOCTEXT_NAMESPACE
