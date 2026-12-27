#include "Weapons/EquipmentComponent.h"

#include "Characters/IronveilCharacter.h"
#include "Core/IronveilLog.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Items/AttachmentDefinition.h"
#include "Net/UnrealNetwork.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponCarryComponent.h"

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
	else if (!ShownWeapon.IsValid())
	{
		EquipNextWeapon();
		if (ActiveWeapon)
		{
			// It is still on its way to the hands: the shot comes with the end of the draw if the trigger is held until then.
			ActiveWeapon->StartFire();
		}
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

void UEquipmentComponent::CancelReload()
{
	if (ActiveWeapon)
	{
		ActiveWeapon->CancelReload();
	}
}

double UEquipmentComponent::GetReloadAskedAt() const
{
	return ActiveWeapon ? ActiveWeapon->GetReloadAskedAt() : TNumericLimits<double>::Lowest();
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

void UEquipmentComponent::ToggleSlot(EWeaponSlot Slot)
{
	const AIronveilWeapon* Target = GetWeaponInSlot(Slot);
	if (Target && Target == ShownWeapon.Get())
	{
		HolsterActiveWeapon();
		return;
	}
	EquipSlot(Slot);
}

void UEquipmentComponent::HolsterActiveWeapon()
{
	const AIronveilCharacter* Character = GetOwningCharacter();
	if (!Character || !Character->IsAlive() || !ShownWeapon.IsValid())
	{
		return;
	}

	ApplyActiveWeapon(nullptr);
	if (HasOwnerAuthority())
	{
		bHandsFreeByChoice = true;
	}
	else
	{
		ServerHolsterActiveWeapon();
	}
}

void UEquipmentComponent::ServerHolsterActiveWeapon_Implementation()
{
	HolsterActiveWeapon();
}

void UEquipmentComponent::EquipNextWeapon()
{
	if (!ShownWeapon.IsValid())
	{
		// Hands free: the last weapon held, else any.
		for (int32 Step = 0; Step < WeaponSlotCount; ++Step)
		{
			const EWeaponSlot Candidate = static_cast<EWeaponSlot>((static_cast<int32>(PreferredSlot) + Step) % WeaponSlotCount);
			if (GetWeaponInSlot(Candidate))
			{
				EquipSlot(Candidate);
				return;
			}
		}
		return;
	}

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
	const AIronveilCharacter* Character = GetOwningCharacter();
	if (static_cast<int32>(Slot) < WeaponSlotCount && Character && Character->MayDraw())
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
	if (UWeaponCarryComponent* Carry = GetCarry())
	{
		Carry->HideAll();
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

void UEquipmentComponent::ReturnReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType, int32 Count)
{
	UInventoryComponent* SourceInventory = GetInventory();
	if (HasOwnerAuthority() && SourceInventory && AmmoType && Count > 0)
	{
		SourceInventory->AddItem(AmmoType, Count);
	}
}

AIronveilCharacter* UEquipmentComponent::GetOwningCharacter() const
{
	return Cast<AIronveilCharacter>(GetOwner());
}

UWeaponCarryComponent* UEquipmentComponent::GetCarry() const
{
	const AIronveilCharacter* Character = GetOwningCharacter();
	return Character ? Character->GetWeaponCarry() : nullptr;
}

void UEquipmentComponent::Holster(AIronveilWeapon& Weapon)
{
	Weapon.OnHolstered(GetOwningCharacter());
	if (UWeaponCarryComponent* Carry = GetCarry())
	{
		Carry->Stow(&Weapon);
	}
}

void UEquipmentComponent::DrawShownWeapon(AIronveilWeapon* Previous)
{
	// The old weapon goes away first: the new one is ready after both its holster time and its own equip time.
	AIronveilWeapon* NewWeapon = ShownWeapon.Get();
	const float PutAwaySeconds = Previous ? Previous->GetHolsterDuration() : 0.f;
	if (Previous)
	{
		Previous->StopFire();
		Previous->OnUnequipped();
	}
	if (NewWeapon)
	{
		NewWeapon->OnEquipped(GetOwningCharacter(), PutAwaySeconds);
	}
	if (UWeaponCarryComponent* Carry = GetCarry())
	{
		Carry->Switch(NewWeapon, PutAwaySeconds, NewWeapon ? NewWeapon->GetEquipDuration() : 0.f);
	}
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
	AssignAttachments(*ChangedInventory);
	if (!ActiveWeapon && !bHandsFreeByChoice)
	{
		EquipPreferredWeapon();
	}
}

void UEquipmentComponent::AssignAttachments(const UInventoryComponent& SourceInventory)
{
	// How many of each attachment are carried and not yet on a weapon.
	TMap<UClass*, int32> Unused;
	for (const FInventoryEntry& Entry : SourceInventory.GetEntries())
	{
		if (Entry.Count > 0 && Entry.Item && Entry.Item->IsChildOf(UAttachmentDefinition::StaticClass()))
		{
			Unused.FindOrAdd(Entry.Item.Get()) += Entry.Count;
		}
	}
	// Slot order puts the primary weapon first, so it gets the pick of them.
	for (int32 SlotIndex = 0; SlotIndex < WeaponSlotCount; ++SlotIndex)
	{
		AIronveilWeapon* Weapon = SlotWeapons[SlotIndex];
		const UWeaponDefinition* WeaponDefinition = Weapon ? Weapon->GetDefinition() : nullptr;
		if (!WeaponDefinition)
		{
			continue;
		}
		TArray<TSubclassOf<UAttachmentDefinition>> Chosen;
		for (int32 AttachmentSlot = 0; AttachmentSlot < static_cast<int32>(EAttachmentSlot::Count); ++AttachmentSlot)
		{
			if (!(WeaponDefinition->AttachmentSlots & IronveilAttachments::Bit(static_cast<EAttachmentSlot>(AttachmentSlot))))
			{
				continue;
			}
			UClass* Best = nullptr;
			float BestRank = -1.f;
			for (const TPair<UClass*, int32>& Carried : Unused)
			{
				const UAttachmentDefinition* Attachment = GetDefault<UAttachmentDefinition>(Carried.Key);
				if (Carried.Value <= 0 || static_cast<int32>(Attachment->Slot) != AttachmentSlot)
				{
					continue;
				}
				// The strongest sight the weapon takes; the other kinds differ in what they do, not in strength.
				const float Zoom = Attachment->ZoomLevels.Num() > 0 ? Attachment->ZoomLevels.Last() : 1.f;
				if (Attachment->Slot == EAttachmentSlot::Sight && Zoom > WeaponDefinition->MaxSightZoom + KINDA_SMALL_NUMBER)
				{
					continue;
				}
				const float Rank = Attachment->Slot == EAttachmentSlot::Sight ? Zoom : 1.f;
				if (Rank > BestRank)
				{
					Best = Carried.Key;
					BestRank = Rank;
				}
			}
			if (Best)
			{
				Chosen.Add(Best);
				--Unused[Best];
			}
		}
		Weapon->SetAttachments(Chosen);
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
	Holster(*Weapon);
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
	ActiveWeapon = NewWeapon;
	ShownWeapon = NewWeapon;
	if (NewWeapon != Previous)
	{
		DrawShownWeapon(Previous);
	}
	if (NewWeapon && NewWeapon != Previous)
	{
		PreferredSlot = GetSlotOf(NewWeapon);
	}
	if (NewWeapon)
	{
		bHandsFreeByChoice = false;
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
	// Carried weapons ride along at their carry spots; only the one in hand can fire.
	for (AIronveilWeapon* Weapon : SlotWeapons)
	{
		if (Weapon && Weapon != ShownWeapon.Get())
		{
			Holster(*Weapon);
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
	AIronveilWeapon* Previous = ShownWeapon.Get();
	ShownWeapon = ActiveWeapon;
	UE_LOG(LogIronveil, VeryVerbose, TEXT("Equipment: %s draws %s."), *GetNameSafe(Character),
		ActiveWeapon ? *GetNameSafe(ActiveWeapon->GetDefinitionClass().Get()) : TEXT("nothing"));
	// OnEquipped attaches the weapon here too and, on the owning client, starts the predicted equip time.
	DrawShownWeapon(Previous);

	// A weapon that arrives after its owner died (late join, slow packets) must stay hidden.
	if (Character && !Character->IsAlive())
	{
		HandleOwnerDeath();
	}
	OnActiveWeaponChanged.Broadcast(ActiveWeapon);
}
