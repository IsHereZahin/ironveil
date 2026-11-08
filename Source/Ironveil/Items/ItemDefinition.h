#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Object.h"
#include "ItemDefinition.generated.h"

class UStaticMesh;

/**
 * Static data describing a kind of item. Definitions are identified by class (TSubclassOf), so new items are
 * data-only Blueprint subclasses; per-instance state (stack count, later attachments) lives in the inventory.
 */
UCLASS(Abstract, Blueprintable, Const)
class IRONVEIL_API UItemDefinition : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item", meta = (Categories = "Item.Type"))
	FGameplayTag ItemType;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item", meta = (ClampMin = "1"))
	int32 MaxStackSize = 1;

	/** The most of this item one participant picks up; 0 for no limit. Loadouts may grant more. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item", meta = (ClampMin = "0"))
	int32 MaxCarried = 0;

	/**
	 * The model a pickup of it shows, lying on the ground as it was left (its pivot on the floor, its length along X).
	 * Soft, so a dedicated server never loads it. Without one, a tinted placeholder shape is shown.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Item")
	TSoftObjectPtr<UStaticMesh> WorldModel;

	UPROPERTY(EditDefaultsOnly, Category = "Item", meta = (ClampMin = "0.1"))
	float WorldModelScale = 1.f;
};
