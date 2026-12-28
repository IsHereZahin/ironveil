#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"
#include "GameModes/IronveilGameMode.h"
#include "IronveilBattleRoyaleGameMode.generated.h"

class AIronveilCharacter;

/**
 * The elimination match begun from a plane (URL option ?game=BattleRoyale; the other modes are as they were): every
 * participant starts aboard a transport in the air and jumps from it over the map where they like, with a pistol and
 * one magazine and the rest to be found. Where the map has an aircraft bunker the match opens before its gate, with the way
 * aboard and the take-off (?Bunker=0 begins in the air there too). The match state stays InProgress all the while, so the damage rules, the count of the living and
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
	/** Testing (ironveil.DepartAt): puts the opening's clock to this many seconds (IronveilDropClock's times). */
	void DepartAt(double Seconds);

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	/** Nobody is hurt before the flight. */
	virtual bool CanDamage(const FDamageSpec& Spec, const AActor* Target) const override;

protected:
	virtual void HandleMatchIsWaitingToStart() override;
	virtual void HandleMatchHasStarted() override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void StartTimeLimit() override;
	/** As long as everybody waits or is on the way up there is still a seat. */
	virtual bool IsLateJoin() const override;
	/** Nobody stays at one: the match begins before the bunker, or in the plane. */
	virtual bool NeedsSpawnPoints() const override { return false; }

private:
	/** StartTime is the server time at which it comes over the land. */
	void PlanFlight(double StartTime);
	/** Server time now stands so many seconds into the opening; the flight follows it. */
	void SetDepartureClock(double Seconds);
	/** Twenty times a second until the flight: sends everybody aboard, and then into the air over the land. */
	void StepDeparture();
	void SendAboard(TConstArrayView<AIronveilCharacter*> Players);
	void PutBeforeGate(AController& Participant, AIronveilCharacter& Character);
	/** For whoever comes after the others have been given theirs; IronveilDeparture::SeatCount when all are taken. */
	int8 FindFreeSeat() const;
	void Board(AController& Participant, AIronveilCharacter& Character);
	/** Every half second: who is still aboard, and once nobody is in the air any more, the match's clock starts. */
	void CheckEveryoneDown();
	/** Somewhere a bot can be expected to come down well: one of the map's spawn points, each used once before any twice. */
	FVector ChooseBotLandingSpot();

	/** The last of the plane's passengers cannot be in the air longer than this after the door shuts. */
	UPROPERTY(EditDefaultsOnly, Category = "Drop", meta = (ClampMin = "1.0", Units = "s"))
	float LongestDescent = 75.f;

	/** In the order they are given out. */
	TArray<FVector> BotLandingSpots;
	int32 NextBotLandingSpot = 0;
	FTimerHandle EveryoneDownTimer;

	/** Asked for by the URL; and whether the map has a bunker to open at. */
	bool bFromBunker = true;
	/** How many have been put before the gate so far, and whether they have been sent aboard. */
	int32 WaitingCount = 0;
	bool bSentAboard = false;
	FTimerHandle DepartureTimer;
};
