#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ArmorComponent.generated.h"

class UArmorComponent;
struct FDamageSpec;

DECLARE_MULTICAST_DELEGATE_OneParam(FArmorChangedEvent, UArmorComponent* /*Armor*/);

/**
 * Armour on a character: a pool that takes a share of incoming damage until it runs out. UDamagePipeline asks it at
 * the target-side stage, before health. Server-authoritative; replicated so the wearer and spectators see it.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class IRONVEIL_API UArmorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UArmorComponent();

	float GetArmor() const { return Armor; }
	float GetMaxArmor() const { return MaxArmor; }
	float GetArmorNormalized() const { return MaxArmor > 0.f ? Armor / MaxArmor : 0.f; }
	bool IsFull() const { return Armor >= MaxArmor; }

	/** Server only. Returns how much was added. */
	float AddArmor(float Amount);

	/** Server only. Takes AbsorbFraction of Amount out of the armour while it lasts; returns the amount absorbed. */
	float Absorb(const FDamageSpec& Spec, float Amount);

	/** Fires on the server and, via replication, on clients. */
	FArmorChangedEvent OnArmorChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	bool HasOwnerAuthority() const;
	void SetArmor(float NewArmor);

	UFUNCTION()
	void OnRep_Armor();

	UPROPERTY(EditDefaultsOnly, Category = "Armour", meta = (ClampMin = "1.0"))
	float MaxArmor = 100.f;

	/** Share of each hit the armour takes while it lasts; the rest reaches health. */
	UPROPERTY(EditDefaultsOnly, Category = "Armour", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AbsorbFraction = 0.5f;

	UPROPERTY(ReplicatedUsing = OnRep_Armor)
	float Armor = 0.f;
};
