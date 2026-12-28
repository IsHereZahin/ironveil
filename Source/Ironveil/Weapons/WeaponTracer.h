#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WeaponTracer.generated.h"

class UStaticMeshComponent;

/**
 * Shot cosmetic: a short bright bolt that flies from the muzzle to where the shot stopped, so that the eye sees where a round
 * came from and where it went. The shot itself is long decided. Local-only (never replicated). The impact is an AWeaponImpact.
 * Kept and shown again shot after shot by UShotEffectsSubsystem.
 */
UCLASS(NotPlaceable)
class IRONVEIL_API AWeaponTracer : public AActor
{
	GENERATED_BODY()

public:
	AWeaponTracer();

	/** Sends the bolt off, wherever this one was before. */
	void Show(const FVector& Start, const FVector& End);
	/** Still to be seen; otherwise free for the next shot. */
	bool IsShowing() const { return IsActorTickEnabled(); }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	/** The bolt where it is by now, turned about its flight so that its face is to the viewer. */
	void Place();
	void Rest();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Bolt;

	FVector From = FVector::ZeroVector;
	FVector Way = FVector::ForwardVector;
	double Distance = 0.0;
	double Length = 0.0;
	/** Seconds on its way, and until it is there. */
	float Age = 0.f;
	float Flight = 0.f;
	/** The picture it is first seen in, at the muzzle: it flies on from the next. */
	uint64 FirstFrame = 0;
};
