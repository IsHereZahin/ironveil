#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EquipmentComponent.generated.h"

class AIronveilCharacter;
class AIronveilWeapon;
class UAmmoDefinition;
class UInventoryComponent;
class UWeaponDefinition;

DECLARE_MULTICAST_DELEGATE_OneParam(FActiveWeaponChangedEvent, AIronveilWeapon* /*NewWeapon*/);

/**
 * What a character holds. Lives on the pawn (everyone who sees you needs to know it) and bridges to the
 * controller's inventory for ammo. Spawns weapon actors from weapon definitions found in the inventory.
 */
UCLASS(ClassGroup = (Weapons), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UEquipmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEquipmentComponent();

	/** Server: binds to the controller's inventory and equips the first weapon in it. */
	void InitializeForController(AController* Controller);

	AIronveilWeapon* GetActiveWeapon() const { return ActiveWeapon; }

	void StartFire();
	void StopFire();
	void Reload();

	/** Stops all weapon activity and hides the weapon. Phase 5: drop it as loot instead. */
	void HandleOwnerDeath();

	/** Reserve ammo available to the active weapon. */
	int32 GetReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType) const;

	/** Server only: moves up to Requested rounds out of the inventory. Returns how many were taken. */
	int32 ConsumeReserveAmmo(TSubclassOf<UAmmoDefinition> AmmoType, int32 Requested);

	FActiveWeaponChangedEvent OnActiveWeaponChanged;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	AIronveilCharacter* GetOwningCharacter() const;
	UInventoryComponent* GetInventory() const;
	bool HasOwnerAuthority() const;

	void HandleInventoryChanged(UInventoryComponent* ChangedInventory);
	void EquipWeapon(TSubclassOf<UWeaponDefinition> Definition);
	void DestroyActiveWeapon();

	UFUNCTION()
	void OnRep_ActiveWeapon();

	UPROPERTY(ReplicatedUsing = OnRep_ActiveWeapon)
	TObjectPtr<AIronveilWeapon> ActiveWeapon;

	TWeakObjectPtr<UInventoryComponent> Inventory;
	FDelegateHandle InventoryChangedHandle;
};
