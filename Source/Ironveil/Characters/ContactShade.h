#pragma once

#include "Components/StaticMeshComponent.h"
#include "CoreMinimal.h"
#include "ContactShade.generated.h"

class USkeletalMeshComponent;

/**
 * The soft dark patch on the ground right under a body's feet and trunk. The sun's shadow map leaves nothing in the last
 * few centimetres before the soles, and nothing at all in the shade, and a body without it seems to hover. One square lying
 * on the floor; its material (M_ContactShade) draws the four spots this writes into the square's own data. Never on a
 * dedicated server.
 */
UCLASS(Transient)
class IRONVEIL_API UContactShadeComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	/** Half the square's side (cm): a man lying down reaches no farther with his trunk. */
	static constexpr float HalfSize = 100.f;
	/** Each spot's place on the square (-1 to 1 along its x and y) and how dark it is (0 to 1), one after another. */
	static constexpr int32 SpotCount = 4;
	static constexpr int32 FloatsASpot = 3;

	UContactShadeComponent();

	/** Which body it lies under, from now on. */
	void LieUnder(USkeletalMeshComponent* InBody);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	/** The floor under the body as its movement knows it; false in the air. */
	bool FindFloor(FVector& OutPoint, FVector& OutNormal) const;
	/** In the transport, up its ramp or on a seat. */
	bool IsAboard() const;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Body;
};
