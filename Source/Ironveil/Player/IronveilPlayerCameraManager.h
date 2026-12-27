#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "Drop/IronveilDepartureView.h"
#include "IronveilPlayerCameraManager.generated.h"

/**
 * The player's own view stays the character's first-person camera. When the view target is someone else
 * (spectating after elimination), the camera follows them from behind and above along their aim, pulled in where a
 * wall is in the way. Characters have no third-person camera of their own, and a first-person view from inside
 * another player's placeholder body would clip. Whoever goes aboard at the match's opening, the player or someone they
 * watch, is filmed from the call until the flight is over the land (Drop/IronveilDepartureView).
 */
UCLASS()
class IRONVEIL_API AIronveilPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:
	virtual void UpdateCamera(float DeltaTime) override;

protected:
	virtual void UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	/** The view of a match: the own character's camera, or the one that follows somebody else. */
	void FollowViewTarget(FTViewTarget& OutVT, float DeltaTime);
	/** The view of its opening in the place of that. Before: what was seen last. */
	void FilmDeparture(FTViewTarget& OutVT, float DeltaTime, const FIronveilDepartureFrame& Before);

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

	FIronveilDepartureCamera DepartureCamera;
	FIronveilDepartureCloud DepartureCloud;
};
