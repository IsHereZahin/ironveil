#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Inventory/InventoryComponent.h"
#include "ItemPickup.generated.h"

class AIronveilCharacter;
class UInventoryComponent;
class USphereComponent;
class UStaticMeshComponent;
class UWeaponDefinition;

/**
 * An item lying in the world: a weapon, ammo, armour or a healing item. Walking over it takes it when the character
 * can use it; a weapon for a slot that already holds a different weapon waits for Interact, which swaps them and
 * drops the old one here. Pickups placed in a map come back after RespawnSeconds. Every rule runs on the server;
 * clients only draw it and show the swap prompt.
 */
UCLASS()
class IRONVEIL_API AIronveilItemPickup : public AActor
{
	GENERATED_BODY()

public:
	AIronveilItemPickup();

	/** Server: what the pickup gives. Call between SpawnActorDeferred and FinishSpawning. */
	void SetContents(const FItemGrant& InContents, float InRespawnSeconds);

	const FItemGrant& GetContents() const { return Contents; }
	bool IsAvailable() const { return bAvailable; }

	/** Server: gives the contents if the character can use them now. True when they were taken. bAllowSwap: the player asked for it, it is not the automatic pick-up. */
	bool TryGiveTo(AIronveilCharacter* Character, bool bAllowSwap);

	/** A weapon for a slot the character fills with a different weapon, so only Interact takes it. */
	bool NeedsSwapFor(const AIronveilCharacter* Character) const;

	/** Walking over it now would give the character something (no swap needed): what a bot heads for. */
	bool IsUsefulTo(const AIronveilCharacter* Character) const;

	/**
	 * Server: gives Grant to Character by the pickups' rules (armour put on when it is better, a weapon into a free
	 * slot or, with bAllowSwap, in place of the slot's weapon, a better bag worn, the rest up to the carry limit).
	 * Returns how many were taken; a weapon, bag or armour it replaced is added to OutReplaced for the caller to leave
	 * somewhere.
	 */
	static int32 GiveItem(AIronveilCharacter& Character, const FItemGrant& Grant, bool bAllowSwap, TArray<FItemGrant>& OutReplaced);

	/**
	 * Would walking over Grant take it under the player's auto-loot choices (UIronveilUserSettings, sent to the server
	 * as their controller's loot preferences)? Bots take everything useful.
	 */
	static bool IsWantedAutomatically(const AIronveilCharacter& Character, const FItemGrant& Grant);

	/** Can Character use Grant now (a weapon they could swap for counts)? What the HUD's labels mark as useful. */
	static bool IsUsable(const AIronveilCharacter& Character, const FItemGrant& Grant);

	/** The closest available pickup within MaxDistance of Location, or null. */
	static AIronveilItemPickup* FindNearestAvailable(const UWorld* World, const FVector& Location, float MaxDistance);

	/**
	 * Server: an item left on the ground (a swap, the bag's Drop). It never respawns and disappears after a while.
	 * DroppedBy, when given, cannot take it back for a moment, so a drop at the player's feet stays dropped.
	 */
	static AIronveilItemPickup* SpawnDropped(UWorld* World, const FVector& Location, const FItemGrant& InContents,
		const AIronveilCharacter* DroppedBy = nullptr);

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/** Adds up to the item's carry limit; returns how many were added. */
	static int32 GiveCarried(UInventoryComponent& Inventory, TSubclassOf<UItemDefinition> Item, int32 Count);
	void Consume();
	void Respawn();
	void ApplyAppearance();
	/** Shows the item's model lying on the floor below the pickup. */
	void PlaceModel();

	UFUNCTION()
	void OnRep_Available();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> Trigger;

	/** The item's model, lying on the floor under the pickup as it was left. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Visual;

	UPROPERTY(EditAnywhere, Replicated, Category = "Pickup")
	FItemGrant Contents;

	/** Seconds until a taken pickup comes back; 0 means it is gone for good. */
	UPROPERTY(EditAnywhere, Category = "Pickup", meta = (ClampMin = "0.0", Units = "s"))
	float RespawnSeconds = 25.f;

	UPROPERTY(ReplicatedUsing = OnRep_Available)
	bool bAvailable = true;

	FTimerHandle RespawnTimer;

	/** Who dropped it, and until when they do not pick it up again by walking over it. */
	TWeakObjectPtr<const AIronveilCharacter> IgnoredCharacter;
	double IgnoreUntil = 0.0;
};
