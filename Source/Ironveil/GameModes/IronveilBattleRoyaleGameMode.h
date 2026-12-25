#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"
#include "GameModes/IronveilGameMode.h"
#include "IronveilBattleRoyaleGameMode.generated.h"

class AIronveilCharacter;

/**
 * The elimination match begun from a plane (URL option ?game=BattleRoyale; the other modes are as they were): every
 * participant starts aboard one flight over the map and jumps where they like, with a pistol and one magazine and the
 * rest to be found. The match state stays InProgress all the while, so the damage rules, the count of the living and
 * spectating work as in any match; only the time limit waits, until everyone is down.
 */
UCLASS()
class IRONVEIL_API AIronveilBattleRoyaleGameMode : public AIronveilGameMode
{
	GENERATED_BODY()

public:
	AIronveilBattleRoyaleGameMode();

	/** Testing (ironveil.FlyAgain): everyone alive goes up in a new plane. */
	void FlyAgain();

protected:
	virtual void HandleMatchHasStarted() override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void StartTimeLimit() override;

private:
	void PlanFlight();
	void Board(AController& Participant, AIronveilCharacter& Character);
	/** Every half second: who is still aboard, and once nobody is in the air any more, the match's clock starts. */
	void CheckEveryoneDown();
	/** Somewhere a bot can be expected to come down well: one of the map's spawn points, each used once before any twice. */
	FVector ChooseBotLandingSpot();

	/** The last of the plane's passengers cannot be in the air longer than this after the door shuts. */
	UPROPERTY(EditDefaultsOnly, Category = "Drop", meta = (ClampMin = "1.0", Units = "s"))
	float LongestDescent = 75.f;

	TArray<FVector> BotLandingSpots;
	FTimerHandle EveryoneDownTimer;
};
