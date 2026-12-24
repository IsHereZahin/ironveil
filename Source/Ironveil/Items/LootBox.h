#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Inventory/InventoryComponent.h"
#include "LootBox.generated.h"

class AIronveilCharacter;
class APlayerState;
class UBoxComponent;
class UStaticMesh;
class UStaticMeshComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FLootBoxChangedEvent, class AIronveilLootBox* /*Box*/);

/**
 * What an eliminated player carried, left in a crate where they fell: weapons, ammunition, healing items, grenades,
 * their backpack. Anyone can open it (Interact) and take what they need item by item, by the same rules as pickups;
 * a weapon or bag a taker replaces goes into the crate in its place. It stays until it is empty. Server-authoritative:
 * clients see its contents and ask the server for each item.
 */
UCLASS()
class IRONVEIL_API AIronveilLootBox : public AActor
{
	GENERATED_BODY()

public:
	AIronveilLootBox();

	/** Server: a crate holding Contents on the ground under BodyLocation, named for whoever fell there. */
	static AIronveilLootBox* SpawnAt(UWorld* World, const FVector& BodyLocation, float Yaw, const TArray<FItemGrant>& Contents, const APlayerState* Fallen);

	/** The nearest crate with something in it within MaxDistance of Location, or null. */
	static AIronveilLootBox* FindNearest(const UWorld* World, const FVector& Location, float MaxDistance);

	const TArray<FItemGrant>& GetContents() const { return Contents; }
	const FString& GetFallenName() const { return FallenName; }

	/** Server: gives entry Index to Character; false when they cannot take it now (no room, a full slot, ...). */
	bool GiveEntry(AIronveilCharacter& Character, int32 Index);

	/** Fires on the server and on clients when the contents change. */
	FLootBoxChangedEvent OnContentsChanged;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UFUNCTION()
	void OnRep_Contents();

	void ContentsChanged();
	void UpdateLook();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UBoxComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Crate;

	/** Loaded when a crate is first shown (a dedicated server never does). */
	UPROPERTY(EditDefaultsOnly, Category = "Look")
	TSoftObjectPtr<UStaticMesh> CrateModel;

	UPROPERTY(ReplicatedUsing = OnRep_Contents)
	TArray<FItemGrant> Contents;

	UPROPERTY(Replicated)
	FString FallenName;
};
