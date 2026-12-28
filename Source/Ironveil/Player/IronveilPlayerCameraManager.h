#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/IronveilCameraRoom.h"
#include "Drop/IronveilDropView.h"
#include "Drop/IronveilDepartureView.h"
#include "Drop/IronveilGateView.h"
#include "IronveilPlayerCameraManager.generated.h"

class AIronveilCharacter;

/**
 * The player's own view stays the character's first-person camera. When the view target is someone else
 * (spectating after elimination), the camera follows them from behind and above along their aim, beside their head where a
 * wall leaves no more room (FIronveilCameraRoom). Characters have no third-person camera of their own, and a first-person view from inside
 * another player's placeholder body would clip. Whoever goes aboard at the match's opening, the player or someone they
 * watch, is filmed from the call until the flight is over the land (Drop/IronveilDepartureView); before it a player who touches
 * nothing is shown the gate and what comes out of it (Drop/IronveilGateView).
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
	/** The plants give way before somebody else who is watched as they do before the player, whose own body tells them itself (FIronveilDropView::TellLeaves). */
	void ClearLeavesOfWatched(float DeltaTime);
	/**
	 * The one place that leaves a body out of the picture, in the same picture the camera comes too near: the player it looks
	 * along while their head would fill it (FIronveilCameraRoom), and anybody else it goes through, as nobody's body stops it.
	 * Outright: it costs a phone nothing, and no material has to be able to fade.
	 */
	void HideWhoeverHoldsLens();
	/** The camera's search for the body it looks along, if it hangs behind one now. */
	const FIronveilCameraRoom* GetSearchBehind(const AIronveilCharacter& Seen) const;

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
	FIronveilCameraRoom Room;

	FIronveilGateView GateView;
	FIronveilDepartureCamera DepartureCamera;
	FIronveilLensHaze DepartureHaze;
	FIronveilDepartureCloud DepartureCloud;

	/** Hidden by HideWhoeverHoldsLens: whom it goes through, not whom it looks along. */
	TSet<TWeakObjectPtr<const AIronveilCharacter>> HoldLens;

	FIronveilDropView WatchedView;
	/** How much the leaves are thinned for a watched player's landing (0 to 1). */
	float WatchedLands = 0.f;
};
