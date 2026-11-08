#pragma once

#include "CoreMinimal.h"
#include "Items/ItemDefinition.h"
#include "ArmorDefinition.generated.h"

/** Where a piece of armour is worn: the helmet stops head hits, the vest hits to the body and blasts. */
UENUM()
enum class EArmorSlot : uint8
{
	Helmet,
	Vest
};

/**
 * Armour that is put on when picked up (UArmorComponent) rather than carried in the inventory. It takes a share of
 * every hit it covers and wears down by the damage it meets until it breaks; a better level replaces the one worn.
 */
UCLASS(Abstract)
class IRONVEIL_API UArmorDefinition : public UItemDefinition
{
	GENERATED_BODY()

public:
	UArmorDefinition();

	UPROPERTY(EditDefaultsOnly, Category = "Armour")
	EArmorSlot Slot = EArmorSlot::Vest;

	/** 1 to 3: higher stops more and lasts longer. */
	UPROPERTY(EditDefaultsOnly, Category = "Armour", meta = (ClampMin = "1", ClampMax = "3"))
	int32 Level = 1;

	/** The share of each hit it covers that never reaches health. */
	UPROPERTY(EditDefaultsOnly, Category = "Armour", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float DamageReduction = 0.3f;

	/** Damage it can meet before it breaks; every hit it covers wears it by the hit's full amount. */
	UPROPERTY(EditDefaultsOnly, Category = "Armour", meta = (ClampMin = "1.0"))
	float MaxDurability = 100.f;
};
