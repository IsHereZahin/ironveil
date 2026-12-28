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

	TCHAR GetGlyph(const UItemDefinition& Item)
	{
		switch (GetCategory(Item))
		{
		case ECategory::Weapon: return IronveilIcons::ForWeapon(Cast<UWeaponDefinition>(&Item)->Presentation.HudIcon);
		case ECategory::Ammo: return IronveilIcons::Ammo;
		case ECategory::Armor: return Cast<UArmorDefinition>(&Item)->Slot == EArmorSlot::Helmet ? IronveilIcons::Helmet : IronveilIcons::Shield;
		case ECategory::Healing:
		{
			const UHealingDefinition* Healing = Cast<UHealingDefinition>(&Item);
			if (Healing->OverTimeSeconds > 0.f)
			{
				return IronveilIcons::EnergyDrink;
			}
			if (Healing->HealCap >= 100.f)
			{
				return IronveilIcons::Medkit;
			}
			return Healing->UseDuration < 4.f ? IronveilIcons::Bandage : IronveilIcons::FirstAid;
		}
		case ECategory::Throwable:
			switch (Cast<UThrowableDefinition>(&Item)->Effect)
			{
			case EThrowableEffect::Smoke: return IronveilIcons::Smoke;
			case EThrowableEffect::Flash: return IronveilIcons::Flash;
			case EThrowableEffect::Fire: return IronveilIcons::Incendiary;
			default: return IronveilIcons::Grenade;
			}
		case ECategory::Attachment:
		{
			const UAttachmentDefinition* Attachment = Cast<UAttachmentDefinition>(&Item);
			switch (Attachment->Slot)
			{
			case EAttachmentSlot::Sight:
				return (Attachment->ZoomLevels.Num() > 0 && Attachment->ZoomLevels.Last() >= 2.f) ? IronveilIcons::ScopeSight : IronveilIcons::RedDot;
			case EAttachmentSlot::Muzzle: return IronveilIcons::Suppressor;
			case EAttachmentSlot::Magazine: return IronveilIcons::Magazine;
			case EAttachmentSlot::Grip: return IronveilIcons::Grip;
			case EAttachmentSlot::Stock: return IronveilIcons::Stock;
			default: return IronveilIcons::Scope;
			}
		}
		case ECategory::Backpack: return IronveilIcons::Backpack;
		default: return IronveilIcons::PickUp;
		}
	}

	FSoftObjectPath GetPicturePath(const UItemDefinition& Item)
	{
		const UWeaponDefinition* Weapon = Cast<UWeaponDefinition>(&Item);
		FString Name = (Weapon ? Weapon->Presentation.WorldMesh : Item.WorldModel).GetAssetName();
		if (Name.IsEmpty())
		{
			return FSoftObjectPath();
		}
		Name.RemoveFromStart(TEXT("SM_"));
		return FSoftObjectPath(FString::Printf(TEXT("%s/T_%s.T_%s"), UIronveilUIResources::ItemPictureFolder, *Name, *Name));
	}

	int32 GetTier(const UItemDefinition& Item)
	{
		switch (GetCategory(Item))
		{
		case ECategory::Armor: return Cast<UArmorDefinition>(&Item)->Level;
		case ECategory::Backpack: return Cast<UBackpackDefinition>(&Item)->Level;
		case ECategory::Healing:
		{
			const UHealingDefinition* Healing = Cast<UHealingDefinition>(&Item);
			if (Healing->HealCap >= 100.f && Healing->OverTimeSeconds <= 0.f)
			{
				return 3;
			}
			return Healing->UseDuration < 4.f && Healing->OverTimeSeconds <= 0.f ? 1 : 2;
		}
		case ECategory::Attachment:
		{
			const UAttachmentDefinition* Attachment = Cast<UAttachmentDefinition>(&Item);
			if (Attachment->Slot != EAttachmentSlot::Sight)
			{
				return 2;
			}
			const float Zoom = Attachment->ZoomLevels.Num() > 0 ? Attachment->ZoomLevels.Last() : 1.f;
			return Zoom >= 4.f ? 3 : (Zoom >= 2.f ? 2 : 1);
		}
		default: return 0;
		}
	}

	FLinearColor GetLevelColor(int32 Level)
	{
		switch (Level)
		{
		case 1: return IronveilUIStyle::TextColor;
		case 2: return IronveilUIStyle::Level2Color;
		case 3: return IronveilUIStyle::Level3Color;
		default: return IronveilUIStyle::MutedTextColor;
		}
	}

	FLinearColor GetTierColor(const UItemDefinition& Item)
	{
		const int32 Tier = GetTier(Item);
		return Tier > 0 ? GetLevelColor(Tier) : GetAccent(Item);
	}

	bool IsUpgrade(const FItemGrant& Grant, const AIronveilCharacter* Character)
	{
		const UItemDefinition* Item = Grant.Item ? GetDefault<UItemDefinition>(Grant.Item) : nullptr;
		if (!Item || !Character)
		{
			return false;
		}
		if (Item->IsA<UArmorDefinition>())
		{
			const UArmorComponent* Armor = Character->GetArmor();
			return Armor && Armor->IsBetter(TSubclassOf<UArmorDefinition>(Grant.Item.Get()), Grant.Durability);
		}
		if (const UBackpackDefinition* Bag = Cast<UBackpackDefinition>(Item))
		{
			const AController* Controller = Character->GetController();
			const UInventoryComponent* Inventory = Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
			return Inventory && Inventory->GetBagLevel() < Bag->Level;
		}
		return false;
	}

	TOptional<int32> GetRoundsFrom(const FItemGrant& Grant, const AIronveilCharacter* Character)
	{
		const UWeaponDefinition* Weapon = Grant.Item ? Cast<UWeaponDefinition>(GetDefault<UItemDefinition>(Grant.Item)) : nullptr;
		const AController* Controller = Character ? Character->GetController() : nullptr;
		const UInventoryComponent* Inventory = Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
		if (!Weapon || !Inventory || Inventory->GetItemCount(Grant.Item) <= 0)
		{
			return TOptional<int32>();
		}
		if (!Weapon->AmmoType)
		{
			return 0;
		}
		const int32 Limit = Inventory->GetCarryLimit(Weapon->AmmoType);
		const int32 Room = Limit > 0 ? Limit - Inventory->GetItemCount(Weapon->AmmoType) : Weapon->Firing.MagazineSize;
		return FMath::Clamp(Room, 0, Weapon->Firing.MagazineSize);
	}

	bool IsUseful(const FItemGrant& Grant, const AIronveilCharacter& Character)
	{
		if (GetRoundsFrom(Grant, &Character).Get(1) == 0)
		{
			return false;
		}
		if (Grant.Item && Grant.Item->IsChildOf(UBackpackDefinition::StaticClass()))
		{
			return IsUpgrade(Grant, &Character);
		}
		return AIronveilItemPickup::IsUsable(Character, Grant);
	}

	FText GetShortName(const UItemDefinition& Item)
	{
		if (const UThrowableDefinition* Throwable = Cast<UThrowableDefinition>(&Item))
		{
			switch (Throwable->Effect)
			{
			case EThrowableEffect::Smoke: return LOCTEXT("ShortSmoke", "Smoke");
			case EThrowableEffect::Flash: return LOCTEXT("ShortFlash", "Flash");
			case EThrowableEffect::Fire: return LOCTEXT("ShortFire", "Fire");
			default: return LOCTEXT("ShortFrag", "Frag");
			}
		}
		return Item.DisplayName;
	}

	FText GetFireModeName(const UWeaponDefinition& Weapon)
	{
		switch (Weapon.Firing.FireMode)
		{
		case EWeaponFireMode::FullAuto: return LOCTEXT("FireAuto", "Auto");
		case EWeaponFireMode::Burst: return LOCTEXT("FireBurst", "Burst");
		default: return LOCTEXT("FireSingle", "Single");
		}
	}

	FLinearColor GetAccent(const UItemDefinition& Item)
	{
		// An item's shape says what it is; colour is kept for levels, and for ammunition, whose boxes have it in the world too.
		const UAmmoDefinition* Ammo = Cast<UAmmoDefinition>(&Item);
		return Ammo ? Ammo->Color : IronveilUIStyle::TextColor;
	}

	FText GetName(const FItemGrant& Grant)
	{
		const UItemDefinition* Item = Grant.Item ? GetDefault<UItemDefinition>(Grant.Item) : nullptr;
		if (!Item)
		{
			return FText::GetEmpty();
		}
		return Grant.Count > 1 ? FText::Format(LOCTEXT("NameCount", "{0} ×{1}"), Item->DisplayName, Grant.Count) : Item->DisplayName;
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
			if (!Ammo)
			{
				return FText::GetEmpty();
			}
			const TOptional<int32> Rounds = GetRoundsFrom(Grant, Character);
			if (!Rounds.IsSet())
			{
				return FText::Format(LOCTEXT("WeaponDetail", "Uses {0}"), Ammo->DisplayName);
			}
			return Rounds.GetValue() > 0 ? FText::Format(LOCTEXT("WeaponRounds", "{0} rounds for yours"), FText::AsNumber(Rounds.GetValue()))
				: LOCTEXT("WeaponNoRoom", "No room for its rounds");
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
			const UArmorComponent* Armor = Character ? Character->GetArmor() : nullptr;
			if (Armor && !Armor->IsBetter(TSubclassOf<UArmorDefinition>(Grant.Item.Get()), Grant.Durability))
			{
				// Its figures no longer matter then, and the line stays short enough for a list's row.
				return LOCTEXT("ArmorWorse", "Yours is better");
			}
			return FText::Format(LOCTEXT("ArmorState", "{0}/{1}  ·  stops {2}%"), FMath::RoundToInt(Left), FMath::RoundToInt(ArmorItem->MaxDurability),
				FMath::RoundToInt(ArmorItem->DamageReduction * 100.f));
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
			case EThrowableEffect::Flash: return LOCTEXT("Flash", "Blinds anyone facing it");
			case EThrowableEffect::Fire: return LOCTEXT("Fire", "Sets the ground alight");
			default: return LOCTEXT("Frag", "Blast and shrapnel");
			}
		}
		if (const UBackpackDefinition* Bag = Cast<UBackpackDefinition>(Item))
		{
			const AController* Controller = Character ? Character->GetController() : nullptr;
			const UInventoryComponent* Inventory = Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
			if (Inventory && Inventory->GetBagLevel() > Bag->Level)
			{
				return LOCTEXT("BagSmaller", "Yours is bigger");
			}
			if (Inventory && Inventory->GetBagLevel() == Bag->Level)
			{
				return LOCTEXT("BagSame", "Same as yours");
			}
			return FText::Format(LOCTEXT("BagDetail", "Carries ×{0}"), FText::AsNumber(Bag->CapacityMultiplier));
		}
		return FText::GetEmpty();
	}
}

#undef LOCTEXT_NAMESPACE
