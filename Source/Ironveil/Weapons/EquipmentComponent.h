#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weapons/WeaponDefinition.h"
#include "EquipmentComponent.generated.h"

class AIronveilCharacter;
class AIronveilWeapon;
class UAmmoDefinition;
class UInventoryComponent;
class UWeaponCarryComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FActiveWeaponChangedEvent, AIronveilWeapon* /*NewWeapon*/);

/**
 * What a character carries and holds. Lives on the pawn (everyone who sees you needs to know it) and bridges to the
 * controller's inventory: the server keeps one weapon actor per slot (EWeaponSlot) for the weapon items in the
 * inventory, so each keeps its own magazine. Only the active weapon is shown and can fire.
 *
 * Switching is predicted: the controlling client switches at once and tells the server, which replicates the result.
 * The old weapon's holster time and the new one's equip time pass before the new one can fire; the character's
 * UWeaponCarryComponent shows the hands making the change. Every weapon can also be put away, leaving the hands free
 * (no active weapon) until one is drawn again.
 */
UCLASS(ClassGroup = (Weapons), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UEquipmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEquipmentComponent();

	/** Server: binds to the controller's inventory and equips a weapon from it. */
	void InitializeForController(AController* Controller);

	AIronveilWeapon* GetActiveWeapon() const { return ActiveWeapon; }
	AIronveilWeapon* GetWeaponInSlot(EWeaponSlot Slot) const;

	/** With the hands free, draws the last weapon held instead (the shot waits for the draw). */
	void StartFire();
	void StopFire();
	void Reload();
	/** Ends a reload of the weapon in hand; its rounds stay where they were. */
	void CancelReload();
	/** Server: when the reload that runs was asked for, by the server's clock; less than any time without one. */
	double GetReloadAskedAt() const;

	/** Called on the controlling machine; a remote client predicts the switch and sends it to the server. */
	void EquipSlot(EWeaponSlot Slot);
	/** The slot's weapon, or, when it is already in hand, puts it away (the weapon card and slot key behave so). */
	void ToggleSlot(EWeaponSlot Slot);
	/** Puts the weapon in hand away, leaving the hands free. Predicted like EquipSlot. */
	void HolsterActiveWeapon();
	/** The next occupied slot after the active one; with the hands free, the last weapon held. */
	void EquipNextWeapon();

	/** Stops all weapon activity and hides the carried weapons. Phase 5: drop them as loot instead. */
	void HandleOwnerDeath();

	/** Reserve ammo available to the active weapon. */
	int32 GetReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType) const;

	/** Server only: moves up to Requested rounds out of the inventory. Returns how many were taken. */
	int32 ConsumeReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType, int32 Requested);

	/** Server only: puts rounds back into the inventory (a magazine that got smaller). */
	void ReturnReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType, int32 Count);

	FActiveWeaponChangedEvent OnActiveWeaponChanged;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	AIronveilCharacter* GetOwningCharacter() const;
	UWeaponCarryComponent* GetCarry() const;
	UInventoryComponent* GetInventory() const;
	bool HasOwnerAuthority() const;

	void HandleInventoryChanged(UInventoryComponent* ChangedInventory);
	/** Server: one weapon actor per weapon item in the inventory, spawning and destroying actors to match. */
	void SyncWeaponsToInventory(const UInventoryComponent& SourceInventory);

	/**
	 * Server: mounts the carried attachments on the carried weapons, the primary first: for each of a weapon's slots
	 * the best one it takes (the strongest sight up to its limit) that the other weapon is not already using.
	 */
	void AssignAttachments(const UInventoryComponent& SourceInventory);
	AIronveilWeapon* SpawnHolstered(TSubclassOf<UWeaponDefinition> Definition);
	/** Server: the weapon in PreferredSlot, else any carried weapon. */
	void EquipPreferredWeapon();
	/** Holsters what this machine shows in hand and draws NewWeapon. Runs on the server and, predicted, on the owner. */
	void ApplyActiveWeapon(AIronveilWeapon* NewWeapon);
	/** A carried weapon that is not in hand: attached to the owner and placed at its carry spot. */
	void Holster(AIronveilWeapon& Weapon);
	/** ShownWeapon has just replaced Previous: puts Previous away and draws the new one, with their timings. */
	void DrawShownWeapon(AIronveilWeapon* Previous);
	void DestroyAllWeapons();

	UFUNCTION(Server, Reliable)
	void ServerEquipSlot(EWeaponSlot Slot);

	UFUNCTION(Server, Reliable)
	void ServerHolsterActiveWeapon();

	UFUNCTION()
	void OnRep_SlotWeapons();

	UFUNCTION()
	void OnRep_ActiveWeapon();

	/** Indexed by EWeaponSlot. */
	UPROPERTY(ReplicatedUsing = OnRep_SlotWeapons)
	TArray<TObjectPtr<AIronveilWeapon>> SlotWeapons;

	UPROPERTY(ReplicatedUsing = OnRep_ActiveWeapon)
	TObjectPtr<AIronveilWeapon> ActiveWeapon;

	/** The weapon this machine has drawn. On the owner it leads ActiveWeapon while a predicted switch is on its way. */
	TWeakObjectPtr<AIronveilWeapon> ShownWeapon;

	/**
	 * The slot drawn again after a weapon change, so a swapped-in weapon replaces the one in hand; also the weapon
	 * drawn when the hands are free and the player fires.
	 */
	EWeaponSlot PreferredSlot = EWeaponSlot::Primary;

	/** Server: the player put every weapon away, so picking items up does not draw one. */
	bool bHandsFreeByChoice = false;

	TWeakObjectPtr<UInventoryComponent> Inventory;
	FDelegateHandle InventoryChangedHandle;
};
