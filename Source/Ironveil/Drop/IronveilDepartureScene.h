#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDepartureSteps.h"
#include "GameFramework/Actor.h"
#include "IronveilDepartureScene.generated.h"

class APlayerController;
class UPrimitiveComponent;

/**
 * What a match's opening needs of its map on a machine that draws, and only until its flight: the houses, props and
 * undergrowth behind the bunker's hill are left out of the picture while everybody waits before it, and come back a part at a
 * time while the view is in the aircraft's hold; the land under the start of the flight is sent for; the boots of everybody
 * there are heard. AIronveilGameState makes one when such a match is planned; it goes by itself.
 */
UCLASS(NotPlaceable, Transient)
class IRONVEIL_API AIronveilDepartureScene : public AActor
{
	GENERATED_BODY()

public:
	AIronveilDepartureScene();

	/** What the map's generator marks as left out then, wherever it stands behind the hill (a component's tag). */
	static const FName LeftOutTag;

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void FindLeftOut(const FTransform& Bunker);
	/** So many of its parts are back in this player's picture. */
	void ShowParts(APlayerController& Viewer, int32 Back);

	/** Nearest to the bunker first: that comes back first. */
	TArray<TWeakObjectPtr<UPrimitiveComponent>> LeftOut;
	bool bFound = false;
	/** Whose picture is without it now, and how many parts are back in it. */
	TWeakObjectPtr<APlayerController> LeftOutFor;
	int32 PartsBack = 0;
	/** The land's sharp textures under the start of the flight have been asked for. */
	bool bSentForLand = false;

	/** The boots of whoever is there. */
	UPROPERTY(Transient)
	FIronveilDepartureSteps Steps;
};
