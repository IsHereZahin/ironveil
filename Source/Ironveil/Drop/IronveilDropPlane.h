#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilFlight.h"
#include "GameFramework/Actor.h"
#include "IronveilDropPlane.generated.h"

class UAudioComponent;
class UStaticMeshComponent;

/**
 * The plane everyone jumps from, as this machine draws it: it flies the match's flight by the server's clock, so it is
 * never sent. AIronveilGameState makes it. It carries nobody: whoever is aboard rides the same flight themselves.
 */
UCLASS(NotPlaceable, Transient)
class IRONVEIL_API AIronveilDropPlane : public AActor
{
	GENERATED_BODY()

public:
	AIronveilDropPlane();

	void Fly(const FIronveilFlight& InFlight);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> Hull;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TArray<TObjectPtr<UStaticMeshComponent>> Propellers;

	/** The engines, heard over the whole land. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UAudioComponent> Engines;

	FIronveilFlight Flight;
};
