#include "Weapons/EquipmentComponent.h"

#include "Characters/IronveilCharacter.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Net/UnrealNetwork.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

UEquipmentComponent::UEquipmentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UEquipmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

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
		DestroyActiveWeapon();
	}

	Super::EndPlay(EndPlayReason);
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

void UEquipmentComponent::HandleOwnerDeath()
{
	if (ActiveWeapon)
	{
		ActiveWeapon->StopFire();
		ActiveWeapon->OnUnequipped();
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
	// Equip the first weapon whenever empty-handed: after a loadout grant now, after a pickup later.
	const AIronveilCharacter* Character = GetOwningCharacter();
	if (ActiveWeapon || !ChangedInventory || !Character || !Character->IsAlive())
	{
		return;
	}

	if (const TSubclassOf<UWeaponDefinition> WeaponDefinition = ChangedInventory->FindFirstItemOfClass<UWeaponDefinition>())
	{
		EquipWeapon(WeaponDefinition);
	}
}

void UEquipmentComponent::EquipWeapon(TSubclassOf<UWeaponDefinition> Definition)
{
	AIronveilCharacter* Character = GetOwningCharacter();
	const UWeaponDefinition* DefinitionData = Definition ? GetDefault<UWeaponDefinition>(Definition) : nullptr;
	if (!Character || !DefinitionData || !DefinitionData->WeaponClass)
	{
		UE_LOG(LogIronveil, Warning, TEXT("Cannot equip %s: the definition has no WeaponClass."), *GetNameSafe(Definition.Get()));
		return;
	}

	DestroyActiveWeapon();

	const FTransform SpawnTransform = Character->GetActorTransform();
	AIronveilWeapon* Weapon = GetWorld()->SpawnActorDeferred<AIronveilWeapon>(
		DefinitionData->WeaponClass, SpawnTransform, Character, Character, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Weapon)
	{
		return;
	}

	Weapon->InitializeFromDefinition(Definition);
	Weapon->FinishSpawning(SpawnTransform);

	ActiveWeapon = Weapon;
	ActiveWeapon->OnEquipped(Character);
	OnActiveWeaponChanged.Broadcast(ActiveWeapon);
}

void UEquipmentComponent::DestroyActiveWeapon()
{
	if (!ActiveWeapon)
	{
		return;
	}

	ActiveWeapon->OnUnequipped();
	ActiveWeapon->Destroy();
	ActiveWeapon = nullptr;
	OnActiveWeaponChanged.Broadcast(nullptr);
}

void UEquipmentComponent::OnRep_ActiveWeapon()
{
	// OnEquipped attaches the weapon here too and, on the owning client, starts the predicted equip time.
	AIronveilCharacter* Character = GetOwningCharacter();
	if (ActiveWeapon)
	{
		ActiveWeapon->OnEquipped(Character);

		// A weapon that arrives after its owner died (late join, slow packets) must stay hidden.
		if (Character && !Character->IsAlive())
		{
			ActiveWeapon->OnUnequipped();
		}
	}
	OnActiveWeaponChanged.Broadcast(ActiveWeapon);
}
