#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WeaponTracer.generated.h"

class UStaticMeshComponent;

/**
 * Placeholder shot cosmetic: a brief beam from muzzle to impact plus a small impact marker.
 * Local-only (never replicated); replace with a Niagara system once VFX exist.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponTracer : public AActor
{
	GENERATED_BODY()

public:
	AWeaponTracer();

	void Initialize(const FVector& Start, const FVector& End, bool bShowImpact);

private:
	void HideBeam();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Beam;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ImpactMarker;

	UPROPERTY(EditDefaultsOnly, Category = "Tracer", meta = (ClampMin = "0.0", Units = "s"))
	float BeamDuration = 0.05f;

	UPROPERTY(EditDefaultsOnly, Category = "Tracer", meta = (ClampMin = "0.0", Units = "s"))
	float ImpactLifetime = 1.5f;

	FTimerHandle BeamTimer;
};
