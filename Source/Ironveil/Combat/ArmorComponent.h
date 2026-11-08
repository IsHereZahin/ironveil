#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/ArmorDefinition.h"
#include "ArmorComponent.generated.h"

class UArmorComponent;
struct FDamageSpec;

DECLARE_MULTICAST_DELEGATE_OneParam(FArmorChangedEvent, UArmorComponent* /*Armor*/);

/** A piece of armour being worn and what is left of it. */
USTRUCT()
struct IRONVEIL_API FWornArmor
{
	GENERATED_BODY()

	UPROPERTY()
	TSubclassOf<UArmorDefinition> Item;

	UPROPERTY()
	float Durability = 0.f;

	const UArmorDefinition* GetDefinition() const { return Item ? GetDefault<UArmorDefinition>(Item) : nullptr; }
	int32 GetLevel() const;
	float GetMaxDurability() const;
	float GetDurabilityNormalized() const;
};

/**
 * The helmet and vest a character wears. UDamagePipeline asks it at the target-side stage, before health: a head hit
 * goes to the helmet, a hit to the body, a blast or fire to the vest, and limbs are not covered. Each piece takes its
 * level's share of the hit and wears by the full hit until it breaks. Server-authoritative; replicated so the wearer
 * and spectators see it.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UArmorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UArmorComponent();

	const FWornArmor& GetPiece(EArmorSlot Slot) const { return Slot == EArmorSlot::Helmet ? Helmet : Vest; }

	/** The vest's durability: what the HUD's armour bar shows. */
	float GetArmor() const { return Vest.Durability; }
	float GetMaxArmor() const { return Vest.GetMaxDurability(); }
	float GetArmorNormalized() const { return Vest.GetDurabilityNormalized(); }
	bool IsWearingAny() const { return Helmet.Item || Vest.Item; }

	/** Would putting Item on (with Durability left; 0 for new) be an improvement on what is worn in its slot? */
	bool IsBetter(TSubclassOf<UArmorDefinition> Item, float Durability) const;

	/**
	 * Server only: puts Item on when it is an improvement. OutRemoved is the piece taken off to make room (its item is
	 * null when the slot was empty), for the caller to leave on the ground. Returns false when it was not put on.
	 */
	bool Wear(TSubclassOf<UArmorDefinition> Item, float Durability, FWornArmor& OutRemoved);

	/** Server only. Takes the covering piece's share of Amount and wears it down; returns the amount absorbed. */
	float Absorb(const FDamageSpec& Spec, float Amount);

	/** Server only: takes everything off (a death's loot box keeps it). */
	TArray<FWornArmor> RemoveAll();

	/** Fires on the server and, via replication, on clients. */
	FArmorChangedEvent OnArmorChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	bool HasOwnerAuthority() const;
	FWornArmor& GetPieceForEdit(EArmorSlot Slot) { return Slot == EArmorSlot::Helmet ? Helmet : Vest; }

	UFUNCTION()
	void OnRep_Armor();

	UPROPERTY(ReplicatedUsing = OnRep_Armor)
	FWornArmor Helmet;

	UPROPERTY(ReplicatedUsing = OnRep_Armor)
	FWornArmor Vest;
};
