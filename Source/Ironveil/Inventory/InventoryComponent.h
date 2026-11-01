#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/ItemDefinition.h"
#include "InventoryComponent.generated.h"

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

/** Designer-facing "give N of this item" entry, used for loadouts and (later) loot tables. */
USTRUCT()
struct IRONVEIL_API FItemGrant
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Item")
	TSubclassOf<UItemDefinition> Item;

	UPROPERTY(EditDefaultsOnly, Category = "Item", meta = (ClampMin = "1"))
	int32 Count = 1;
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

	int32 GetItemCount(TSubclassOf<UItemDefinition> Item) const;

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

	UFUNCTION()
	void OnRep_Entries();

	// Phase 4+: switch to FFastArraySerializer for per-entry delta replication once inventories grow.
	UPROPERTY(ReplicatedUsing = OnRep_Entries)
	TArray<FInventoryEntry> Entries;
};
