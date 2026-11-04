#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WeaponTracer.generated.h"

class UStaticMeshComponent;

/**
 * Shot cosmetic: a brief beam from the muzzle to where the shot stopped. Local-only (never replicated). The impact itself
 * is an AWeaponImpact.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponTracer : public AActor
{
	GENERATED_BODY()

public:
	AWeaponTracer();

	void Initialize(const FVector& Start, const FVector& End);

private:
	void HideBeam();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Beam;


	UPROPERTY(EditDefaultsOnly, Category = "Tracer", meta = (ClampMin = "0.0", Units = "s"))
	float BeamDuration = 0.05f;


	FTimerHandle BeamTimer;
};
