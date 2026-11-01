#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TestRangeBlockout.generated.h"

class ATrainingTarget;
class UInstancedStaticMeshComponent;
class UItemDefinition;

USTRUCT()
struct FBlockoutBox
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Blockout")
	FVector Center = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Blockout", meta = (Units = "cm"))
	FVector Size = FVector(100.f);

	UPROPERTY(EditAnywhere, Category = "Blockout")
	FRotator Rotation = FRotator::ZeroRotator;
};

USTRUCT()
struct FBlockoutPickup
{
	GENERATED_BODY()

	/** Centre of the pickup, in actor space. */
	UPROPERTY(EditAnywhere, Category = "Blockout", meta = (MakeEditWidget))
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Blockout")
	TSubclassOf<UItemDefinition> Item;

	UPROPERTY(EditAnywhere, Category = "Blockout", meta = (ClampMin = "1"))
	int32 Count = 1;
};

/**
 * Gameplay-test geometry built from instanced boxes: spawn area, cover field, a two-storey building, a ramped
 * platform, an enemy compound with a tower, and a training-target lane. Also places the gameplay markers the
 * rules rely on (PlayerStarts tagged "Player"/"Bot" for co-op, "TeamA"/"TeamB" and "FFA", training targets) and
 * the item pickups.
 *
 * Disposable by design: an authored map replaces it by providing the same markers. The game mode only depends on
 * the markers, never on this actor.
 */
UCLASS()
class IRONVEIL_API ATestRangeBlockout : public AActor
{
	GENERATED_BODY()

public:
	ATestRangeBlockout();

	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	virtual void BeginPlay() override;

private:
	void BuildDefaultLayout();
	void SpawnGameplayMarkers();
	void AddBox(const FVector& Center, const FVector& Size, const FRotator& Rotation = FRotator::ZeroRotator);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> Geometry;

	/** Boxes in actor space. Editable per instance if the actor is placed in a map. */
	UPROPERTY(EditAnywhere, Category = "Blockout")
	TArray<FBlockoutBox> Boxes;

	UPROPERTY(EditAnywhere, Category = "Markers", meta = (MakeEditWidget))
	TArray<FTransform> PlayerSpawns;

	UPROPERTY(EditAnywhere, Category = "Markers", meta = (MakeEditWidget))
	TArray<FTransform> BotSpawns;

	/** Teams mode: the two sides start at opposite ends. */
	UPROPERTY(EditAnywhere, Category = "Markers", meta = (MakeEditWidget))
	TArray<FTransform> TeamASpawns;

	UPROPERTY(EditAnywhere, Category = "Markers", meta = (MakeEditWidget))
	TArray<FTransform> TeamBSpawns;

	/** Free-for-all: spread over the whole range. */
	UPROPERTY(EditAnywhere, Category = "Markers", meta = (MakeEditWidget))
	TArray<FTransform> FreeForAllSpawns;

	UPROPERTY(EditAnywhere, Category = "Markers", meta = (MakeEditWidget))
	TArray<FTransform> TrainingTargetSpawns;

	UPROPERTY(EditAnywhere, Category = "Markers")
	TSubclassOf<ATrainingTarget> TrainingTargetClass;

	UPROPERTY(EditAnywhere, Category = "Markers")
	TArray<FBlockoutPickup> Pickups;
};
