#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "IronveilPlayerCameraManager.generated.h"

/**
 * The player's own view stays the character's first-person camera. When the view target is someone else
 * (spectating after elimination), the camera follows them from behind and above along their aim, pulled in where a
 * wall is in the way. Characters have no third-person camera of their own, and a first-person view from inside
 * another player's placeholder body would clip.
 */
UCLASS()
class IRONVEIL_API AIronveilPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:
	virtual void UpdateCamera(float DeltaTime) override;

protected:
	virtual void UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime) override;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Spectating", meta = (ClampMin = "50.0", Units = "cm"))
	float SpectateDistance = 320.f;

	/** Above the watched player's eyes, so the view looks over their shoulder rather than into their back. */
	UPROPERTY(EditDefaultsOnly, Category = "Spectating", meta = (Units = "cm"))
	float SpectateHeight = 60.f;

	/** How quickly the view follows the watched player's aim, which arrives in replicated steps. */
	UPROPERTY(EditDefaultsOnly, Category = "Spectating", meta = (ClampMin = "0.0"))
	float SpectateRotationSpeed = 8.f;

	TWeakObjectPtr<const AActor> SmoothedTarget;
	FRotator SmoothedRotation = FRotator::ZeroRotator;
};
