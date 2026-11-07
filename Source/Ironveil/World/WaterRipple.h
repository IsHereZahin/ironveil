#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WaterRipple.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;

/**
 * Cosmetic: water a wading body pushes aside. Each one is a ring lying on the surface that spreads and fades; a
 * moving body leaves rings stretched along its path behind it (a wake) and stirs a tight, churning collar round
 * its legs, both stronger, wider and more frequent the faster it goes. Spawned by AIronveilCharacter on every machine
 * that draws it, near the local view only; never on a dedicated server.
 */
UCLASS()
class IRONVEIL_API AWaterRipple : public AActor
{
	GENERATED_BODY()

public:
	AWaterRipple();

	/** The rings for a body at Surface (on the water) moving at Velocity; Pace is its speed from 0 (still) to 1 (running). */
	static void Spawn(UWorld* World, const FVector& Surface, const FVector& Velocity, float Pace);

	virtual void Tick(float DeltaSeconds) override;

private:
	void Start(float InStartRadius, float InEndRadius, float InLifetime, float InStrength, float InStretch);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Ring;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Look;

	float Age = 0.f;
	float Lifetime = 1.f;
	float StartRadius = 30.f;
	float EndRadius = 150.f;
	float Strength = 0.5f;
	/** How much longer than wide the ring is, along the direction the body moved. */
	float Stretch = 1.f;
};
