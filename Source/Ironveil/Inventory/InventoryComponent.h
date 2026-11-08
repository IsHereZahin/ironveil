#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/ItemDefinition.h"
#include "InventoryComponent.generated.h"

class UBackpackDefinition;
class UInventoryComponent;

/** One stack of an item. Phase 4+: per-instance data (attachments, stored magazine) is added here. */
USTRUCT()
struct IRONVEIL_API FInventoryEntry
{
	GENERATED_BODY()

	UPROPERTY()
	TSubclassOf<UItemDefinition> Item;

	UPROPERTY()
	int32 Count = 0;
};

/** Designer-facing "give N of this item" entry, used for loadouts, pickups placed in a map and (later) loot tables. */
USTRUCT()
struct IRONVEIL_API FItemGrant
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Item")
	TSubclassOf<UItemDefinition> Item;

	UPROPERTY(EditAnywhere, Category = "Item", meta = (ClampMin = "1"))
	int32 Count = 1;

	/** Armour left on the ground: what is left of it (0 for new). */
	UPROPERTY(EditAnywhere, Category = "Item", meta = (ClampMin = "0.0"))
	float Durability = 0.f;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FInventoryChangedEvent, UInventoryComponent* /*Inventory*/);

/**
 * Items a participant carries. Lives on the controller so it replicates to its owner only: other clients never
 * learn what you carry. All mutations are server-only.
 */
UCLASS(ClassGroup = (Inventory), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UInventoryComponent();

	/** Returns how many were added. */
	int32 AddItem(TSubclassOf<UItemDefinition> Item, int32 Count);

	/** Returns how many were removed (may be fewer than requested). */
	int32 RemoveItem(TSubclassOf<UItemDefinition> Item, int32 Count);

	/**
	 * Removes one Old and adds NewCount of New as a single change, so listeners never see the moment in between
	 * (a weapon swap would otherwise draw the other slot's weapon first). Returns false when there is no Old.
	 */
	bool SwapItem(TSubclassOf<UItemDefinition> Old, TSubclassOf<UItemDefinition> New, int32 NewCount);

	int32 GetItemCount(TSubclassOf<UItemDefinition> Item) const;

	/**
	 * The most of Item this participant may hold: its MaxCarried, raised by the backpack worn (rounded up). 0 means no
	 * limit. Pickups respect it; loadouts may grant more.
	 */
	int32 GetCarryLimit(TSubclassOf<UItemDefinition> Item) const;

	/** The backpack worn, if any, and its level (0 without one). */
	TSubclassOf<UBackpackDefinition> GetBag() const { return Bag; }
	int32 GetBagLevel() const;

	/** Server: puts NewBag on when it is a better one than the bag worn; OutOld is the bag taken off. */
	bool WearBag(TSubclassOf<UBackpackDefinition> NewBag, TSubclassOf<UBackpackDefinition>& OutOld);

	void GrantItems(const TArray<FItemGrant>& Grants);
	void Clear();

	const TArray<FInventoryEntry>& GetEntries() const { return Entries; }

	template <typename T>
	TSubclassOf<T> FindFirstItemOfClass() const
	{
		for (const FInventoryEntry& Entry : Entries)
		{
			if (Entry.Count > 0 && Entry.Item && Entry.Item->IsChildOf(T::StaticClass()))
			{
				return TSubclassOf<T>(Entry.Item.Get());
			}
		}
		return nullptr;
	}

	/** Fires on the server and, via replication, on the owning client. */
	FInventoryChangedEvent OnInventoryChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	bool HasOwnerAuthority() const;
	// The changes themselves, without the broadcast.
	int32 AddEntries(TSubclassOf<UItemDefinition> Item, int32 Count);
	int32 RemoveEntries(TSubclassOf<UItemDefinition> Item, int32 Count);

	UFUNCTION()
	void OnRep_Entries();

	// Phase 4+: switch to FFastArraySerializer for per-entry delta replication once inventories grow.
	UPROPERTY(ReplicatedUsing = OnRep_Entries)
	TArray<FInventoryEntry> Entries;

	UPROPERTY(ReplicatedUsing = OnRep_Entries)
	TSubclassOf<UBackpackDefinition> Bag;
};
