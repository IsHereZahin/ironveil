#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDepartureSteps.h"
#include "GameFramework/Actor.h"
#include "IronveilDepartureScene.generated.h"

class APlayerController;
class ULevelStreamingDynamic;
class UPrimitiveComponent;

/**
 * The airfield a match opens on (/Game/Maps/L_Airfield), brought in on every machine, the server's too, far beyond the
 * land, and taken out again as the flight comes over it: the match itself never carries any of it. Nor does the airfield
 * carry the match: its land is left out of the picture until then. AIronveilGameState makes one when such a match is
 * planned; it goes by itself.
 */
UCLASS(NotPlaceable, Transient)
class IRONVEIL_API AIronveilDepartureScene : public AActor
{
	GENERATED_BODY()

public:
	AIronveilDepartureScene();

	/** Whether this build has the airfield at all. */
	static bool Exists();

	/** Starts loading it, without holding anything up. */
	void BringIn();
	/** Players are to stand on it now: waits for whatever is still missing. */
	void BeThere();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	/** Leaves the match's land out of this player's picture, or puts it back. */
	void ShowLand(APlayerController& Viewer, bool bShow);

	UPROPERTY(Transient)
	TObjectPtr<ULevelStreamingDynamic> Airfield;

	/** All of the match's map but its sky. */
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Land;
	/** Whose picture is without the land now. */
	TWeakObjectPtr<APlayerController> LandHiddenFrom;
	/** The land's sharp textures under the start of the flight have been asked for. */
	bool bSentForLand = false;

	/** The boots of whoever is on it. */
	UPROPERTY(Transient)
	FIronveilDepartureSteps Steps;
};
