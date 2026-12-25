#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpringArmComponent.h"
#include "IronveilCameraArm.generated.h"

/**
 * The arm the camera hangs on behind the player. What only brushes past it (the top of a low wall just vaulted, the corner
 * of a doorway) does not pull the camera in: it is pulled in when something stands between it and the player, or where it
 * would hang itself.
 */
UCLASS()
class IRONVEIL_API UIronveilCameraArm : public USpringArmComponent
{
	GENERATED_BODY()

protected:
	virtual FVector BlendLocations(const FVector& DesiredArmLocation, const FVector& TraceHitLocation, bool bHitSomething, float DeltaTime) override;
};
