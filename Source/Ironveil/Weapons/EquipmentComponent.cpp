#include "Weapons/EquipmentComponent.h"

#include "Characters/IronveilCharacter.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Net/UnrealNetwork.h"
#include "Weapons/IronveilWeapon.h"

namespace
{
	constexpr int32 WeaponSlotCount = static_cast<int32>(EWeaponSlot::Count);

	EWeaponSlot GetSlotOf(const AIronveilWeapon* Weapon)
	{
		const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
		return Definition ? Definition->Slot : EWeaponSlot::Primary;
	}
}

UEquipmentComponent::UEquipmentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	SlotWeapons.SetNum(WeaponSlotCount);
}

void UEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UEquipmentComponent, SlotWeapons);
	DOREPLIFETIME(UEquipmentComponent, ActiveWeapon);
}

void UEquipmentComponent::InitializeForController(AController* Controller)
{
	if (!HasOwnerAuthority())
	{
		return;
	}

	if (UInventoryComponent* PreviousInventory = Inventory.Get())
	{
		PreviousInventory->OnInventoryChanged.Remove(InventoryChangedHandle);
	}

	Inventory = Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
	if (UInventoryComponent* NewInventory = Inventory.Get())
	{
		InventoryChangedHandle = NewInventory->OnInventoryChanged.AddUObject(this, &ThisClass::HandleInventoryChanged);
		HandleInventoryChanged(NewInventory);
	}
}

void UEquipmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UInventoryComponent* BoundInventory = Inventory.Get())
	{
		BoundInventory->OnInventoryChanged.Remove(InventoryChangedHandle);
	}

	if (HasOwnerAuthority())
	{
		DestroyAllWeapons();
	}

	Super::EndPlay(EndPlayReason);
}

AIronveilWeapon* UEquipmentComponent::GetWeaponInSlot(EWeaponSlot Slot) const
{
	const int32 Index = static_cast<int32>(Slot);
	return SlotWeapons.IsValidIndex(Index) ? SlotWeapons[Index].Get() : nullptr;
}

void UEquipmentComponent::StartFire()
{
	if (ActiveWeapon)
	{
		ActiveWeapon->StartFire();
	}
}

void UEquipmentComponent::StopFire()
{
	if (ActiveWeapon)
	{
		ActiveWeapon->StopFire();
	}
}

void UEquipmentComponent::Reload()
{
	if (ActiveWeapon)
	{
		ActiveWeapon->StartReload();
	}
}

void UEquipmentComponent::EquipSlot(EWeaponSlot Slot)
{
	const AIronveilCharacter* Character = GetOwningCharacter();
	AIronveilWeapon* Target = GetWeaponInSlot(Slot);
	if (!Character || !Character->IsAlive() || !Target || Target == ShownWeapon.Get())
	{
		return;
	}

	ApplyActiveWeapon(Target);
	if (!HasOwnerAuthority())
	{
		ServerEquipSlot(Slot);
	}
}

void UEquipmentComponent::EquipNextWeapon()
{
	const int32 Current = static_cast<int32>(GetSlotOf(ShownWeapon.Get()));
	for (int32 Step = 1; Step < WeaponSlotCount; ++Step)
	{
		const EWeaponSlot Candidate = static_cast<EWeaponSlot>((Current + Step) % WeaponSlotCount);
		if (GetWeaponInSlot(Candidate))
		{
			EquipSlot(Candidate);
			return;
		}
	}
}

void UEquipmentComponent::ServerEquipSlot_Implementation(EWeaponSlot Slot)
{
	if (static_cast<int32>(Slot) < WeaponSlotCount)
	{
		EquipSlot(Slot);
	}
}

void UEquipmentComponent::HandleOwnerDeath()
{
	if (AIronveilWeapon* Weapon = ShownWeapon.Get())
	{
		Weapon->StopFire();
		Weapon->OnUnequipped();
	}
}

int32 UEquipmentComponent::GetReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType) const
{
	const UInventoryComponent* SourceInventory = GetInventory();
	return (SourceInventory && AmmoType) ? SourceInventory->GetItemCount(AmmoType) : 0;
}

int32 UEquipmentComponent::ConsumeReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType, int32 Requested)
{
	UInventoryComponent* SourceInventory = GetInventory();
	if (!HasOwnerAuthority() || !SourceInventory || !AmmoType || Requested <= 0)
	{
		return 0;
	}
	return SourceInventory->RemoveItem(AmmoType, Requested);
}

AIronveilCharacter* UEquipmentComponent::GetOwningCharacter() const
{
	return Cast<AIronveilCharacter>(GetOwner());
}

UInventoryComponent* UEquipmentComponent::GetInventory() const
{
	if (UInventoryComponent* BoundInventory = Inventory.Get())
	{
		return BoundInventory;
	}

	// Clients never get InitializeForController; the owning client can still reach its controller's inventory.
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const AController* Controller = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	return Controller ? Controller->FindComponentByClass<UInventoryComponent>() : nullptr;
}

bool UEquipmentComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

void UEquipmentComponent::HandleInventoryChanged(UInventoryComponent* ChangedInventory)
{
	// A loadout grant, a pickup or a swap: the weapon actors follow the weapon items.
	const AIronveilCharacter* Character = GetOwningCharacter();
	if (!ChangedInventory || !Character || !Character->IsAlive())
	{
		return;
	}

	SyncWeaponsToInventory(*ChangedInventory);
	if (!ActiveWeapon)
	{
		EquipPreferredWeapon();
	}
}

void UEquipmentComponent::SyncWeaponsToInventory(const UInventoryComponent& SourceInventory)
{
	TSubclassOf<UWeaponDefinition> Carried[WeaponSlotCount];
	for (const FInventoryEntry& Entry : SourceInventory.GetEntries())
	{
		if (Entry.Count <= 0 || !Entry.Item || !Entry.Item->IsChildOf(UWeaponDefinition::StaticClass()))
		{
			continue;
		}
		const TSubclassOf<UWeaponDefinition> Definition(Entry.Item.Get());
		const int32 SlotIndex = static_cast<int32>(GetDefault<UWeaponDefinition>(Definition)->Slot);
		if (SlotIndex < WeaponSlotCount && !Carried[SlotIndex])
		{
			Carried[SlotIndex] = Definition;
		}
	}

	for (int32 SlotIndex = 0; SlotIndex < WeaponSlotCount; ++SlotIndex)
	{
		AIronveilWeapon* Current = SlotWeapons[SlotIndex];
		if ((Current ? Current->GetDefinitionClass() : nullptr) == Carried[SlotIndex])
		{
			continue;
		}

		if (Current)
		{
			// The weapon in hand went (a swap): whatever replaces it in this slot is drawn instead.
			if (Current == ActiveWeapon)
			{
				PreferredSlot = static_cast<EWeaponSlot>(SlotIndex);
				ActiveWeapon = nullptr;
				ShownWeapon.Reset();
			}
			Current->StopFire();
			Current->OnUnequipped();
			Current->Destroy();
			SlotWeapons[SlotIndex] = nullptr;
		}
		if (Carried[SlotIndex])
		{
			SlotWeapons[SlotIndex] = SpawnHolstered(Carried[SlotIndex]);
		}
	}
}

AIronveilWeapon* UEquipmentComponent::SpawnHolstered(TSubclassOf<UWeaponDefinition> Definition)
{
	AIronveilCharacter* Character = GetOwningCharacter();
	const UWeaponDefinition* DefinitionData = Definition ? GetDefault<UWeaponDefinition>(Definition) : nullptr;
	if (!Character || !DefinitionData || !DefinitionData->WeaponClass)
	{
		UE_LOG(LogIronveil, Warning, TEXT("Cannot carry %s: the definition has no WeaponClass."), *GetNameSafe(Definition.Get()));
		return nullptr;
	}

	const FTransform SpawnTransform = Character->GetActorTransform();
	AIronveilWeapon* Weapon = GetWorld()->SpawnActorDeferred<AIronveilWeapon>(
		DefinitionData->WeaponClass, SpawnTransform, Character, Character, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Weapon)
	{
		return nullptr;
	}

	Weapon->InitializeFromDefinition(Definition);
	Weapon->FinishSpawning(SpawnTransform);
	Weapon->OnHolstered(Character);
	return Weapon;
}

void UEquipmentComponent::EquipPreferredWeapon()
{
	AIronveilWeapon* Weapon = GetWeaponInSlot(PreferredSlot);
	for (int32 SlotIndex = 0; !Weapon && SlotIndex < WeaponSlotCount; ++SlotIndex)
	{
		Weapon = SlotWeapons[SlotIndex];
	}
	if (Weapon)
	{
		ApplyActiveWeapon(Weapon);
	}
}

void UEquipmentComponent::ApplyActiveWeapon(AIronveilWeapon* NewWeapon)
{
	AIronveilCharacter* Character = GetOwningCharacter();
	AIronveilWeapon* Previous = ShownWeapon.Get();
	if (Previous && Previous != NewWeapon)
	{
		Previous->StopFire();
		Previous->OnUnequipped();
	}

	ActiveWeapon = NewWeapon;
	ShownWeapon = NewWeapon;
	if (NewWeapon && NewWeapon != Previous)
	{
		NewWeapon->OnEquipped(Character);
		PreferredSlot = GetSlotOf(NewWeapon);
	}

	// Changing weapon is one of the actions that interrupt healing (on the server, which decides it, and predicted).
	if (Previous && Previous != NewWeapon && Character)
	{
		Character->InterruptHealing();
	}
	OnActiveWeaponChanged.Broadcast(ActiveWeapon);
}

void UEquipmentComponent::DestroyAllWeapons()
{
	for (TObjectPtr<AIronveilWeapon>& Weapon : SlotWeapons)
	{
		if (Weapon)
		{
			Weapon->OnUnequipped();
			Weapon->Destroy();
			Weapon = nullptr;
		}
	}
	if (ActiveWeapon)
	{
		ActiveWeapon = nullptr;
		ShownWeapon.Reset();
		OnActiveWeaponChanged.Broadcast(nullptr);
	}
}

void UEquipmentComponent::OnRep_SlotWeapons()
{
	// Carried weapons ride along holstered; only the one in hand is shown.
	AIronveilCharacter* Character = GetOwningCharacter();
	for (AIronveilWeapon* Weapon : SlotWeapons)
	{
		if (Weapon && Weapon != ShownWeapon.Get())
		{
			Weapon->OnHolstered(Character);
		}
	}
}

void UEquipmentComponent::OnRep_ActiveWeapon()
{
	// The owner already drew this weapon when it predicted the switch.
	if (ActiveWeapon == ShownWeapon.Get())
	{
		return;
	}

	AIronveilCharacter* Character = GetOwningCharacter();
	if (AIronveilWeapon* Previous = ShownWeapon.Get())
	{
		Previous->StopFire();
		Previous->OnUnequipped();
	}
	ShownWeapon = ActiveWeapon;
	UE_LOG(LogIronveil, VeryVerbose, TEXT("Equipment: %s draws %s."), *GetNameSafe(Character),
		ActiveWeapon ? *GetNameSafe(ActiveWeapon->GetDefinitionClass().Get()) : TEXT("nothing"));
	if (ActiveWeapon)
	{
		// OnEquipped attaches the weapon here too and, on the owning client, starts the predicted equip time.
		ActiveWeapon->OnEquipped(Character);

		// A weapon that arrives after its owner died (late join, slow packets) must stay hidden.
		if (Character && !Character->IsAlive())
		{
			ActiveWeapon->OnUnequipped();
		}
	}
	OnActiveWeaponChanged.Broadcast(ActiveWeapon);
}
