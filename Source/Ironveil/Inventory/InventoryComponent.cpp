#include "Inventory/InventoryComponent.h"

#include "GameFramework/Actor.h"
#include "Items/BackpackDefinition.h"
#include "Net/UnrealNetwork.h"

UInventoryComponent::UInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// Explicit even though controllers only replicate to their owner, so moving the component cannot leak it.
	DOREPLIFETIME_CONDITION(UInventoryComponent, Entries, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UInventoryComponent, Bag, COND_OwnerOnly);
}

int32 UInventoryComponent::AddItem(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	if (!HasOwnerAuthority() || !Item || Count <= 0)
	{
		return 0;
	}

	const int32 Added = AddEntries(Item, Count);
	OnInventoryChanged.Broadcast(this);
	return Added;
}

int32 UInventoryComponent::RemoveItem(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	if (!HasOwnerAuthority() || !Item || Count <= 0)
	{
		return 0;
	}

	const int32 Removed = RemoveEntries(Item, Count);
	if (Removed > 0)
	{
		OnInventoryChanged.Broadcast(this);
	}
	return Removed;
}

bool UInventoryComponent::SwapItem(TSubclassOf<UItemDefinition> Old, TSubclassOf<UItemDefinition> New, int32 NewCount)
{
	if (!HasOwnerAuthority() || !Old || !New || NewCount <= 0 || RemoveEntries(Old, 1) == 0)
	{
		return false;
	}

	AddEntries(New, NewCount);
	OnInventoryChanged.Broadcast(this);
	return true;
}

int32 UInventoryComponent::AddEntries(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	const int32 MaxStack = FMath::Max(GetDefault<UItemDefinition>(Item)->MaxStackSize, 1);
	int32 Remaining = Count;

	// Top up existing stacks before opening new ones.
	for (FInventoryEntry& Entry : Entries)
	{
		if (Remaining == 0)
		{
			break;
		}
		if (Entry.Item == Item && Entry.Count < MaxStack)
		{
			const int32 Added = FMath::Min(MaxStack - Entry.Count, Remaining);
			Entry.Count += Added;
			Remaining -= Added;
		}
	}

	while (Remaining > 0)
	{
		FInventoryEntry& NewEntry = Entries.AddDefaulted_GetRef();
		NewEntry.Item = Item;
		NewEntry.Count = FMath::Min(MaxStack, Remaining);
		Remaining -= NewEntry.Count;
	}
	return Count;
}

int32 UInventoryComponent::RemoveEntries(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	int32 Removed = 0;
	// Drain the newest stacks first so partially used stacks stay together.
	for (int32 Index = Entries.Num() - 1; Index >= 0 && Removed < Count; --Index)
	{
		FInventoryEntry& Entry = Entries[Index];
		if (Entry.Item != Item)
		{
			continue;
		}

		const int32 Taken = FMath::Min(Entry.Count, Count - Removed);
		Entry.Count -= Taken;
		Removed += Taken;
		if (Entry.Count <= 0)
		{
			Entries.RemoveAt(Index);
		}
	}
	return Removed;
}

int32 UInventoryComponent::GetItemCount(TSubclassOf<UItemDefinition> Item) const
{
	int32 Total = 0;
	for (const FInventoryEntry& Entry : Entries)
	{
		if (Entry.Item == Item)
		{
			Total += Entry.Count;
		}
	}
	return Total;
}

void UInventoryComponent::GrantItems(const TArray<FItemGrant>& Grants)
{
	for (const FItemGrant& Grant : Grants)
	{
		AddItem(Grant.Item, Grant.Count);
	}
}

void UInventoryComponent::Clear()
{
	if (!HasOwnerAuthority() || (Entries.IsEmpty() && !Bag))
	{
		return;
	}

	Entries.Reset();
	Bag = nullptr;
	OnInventoryChanged.Broadcast(this);
}

int32 UInventoryComponent::GetCarryLimit(TSubclassOf<UItemDefinition> Item) const
{
	const int32 BaseLimit = Item ? GetDefault<UItemDefinition>(Item)->MaxCarried : 0;
	// Only stacks grow with a backpack: one weapon per slot and one bag stay one.
	if (BaseLimit <= 0 || !Bag || GetDefault<UItemDefinition>(Item)->MaxStackSize <= 1)
	{
		return BaseLimit;
	}
	return FMath::CeilToInt(BaseLimit * GetDefault<UBackpackDefinition>(Bag)->CapacityMultiplier);
}

int32 UInventoryComponent::GetBagLevel() const
{
	return Bag ? GetDefault<UBackpackDefinition>(Bag)->Level : 0;
}

bool UInventoryComponent::WearBag(TSubclassOf<UBackpackDefinition> NewBag, TSubclassOf<UBackpackDefinition>& OutOld)
{
	if (!HasOwnerAuthority() || !NewBag || GetDefault<UBackpackDefinition>(NewBag)->Level <= GetBagLevel())
	{
		return false;
	}
	OutOld = Bag;
	Bag = NewBag;
	OnInventoryChanged.Broadcast(this);
	return true;
}

bool UInventoryComponent::HasOwnerAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

void UInventoryComponent::OnRep_Entries()
{
	OnInventoryChanged.Broadcast(this);
}
