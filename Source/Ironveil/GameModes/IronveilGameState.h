#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "IronveilGameState.generated.h"

class AIronveilPlayerState;

USTRUCT()
struct IRONVEIL_API FEliminationReport
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AIronveilPlayerState> Victim = nullptr;

	/** Null for environment kills and self-eliminations. */
	UPROPERTY()
	TObjectPtr<AIronveilPlayerState> Eliminator = nullptr;

	UPROPERTY()
	bool bHeadshot = false;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FMatchStateChangedEvent, FName /*NewMatchState*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FEliminationReportedEvent, const FEliminationReport& /*Report*/);

/**
 * Match state every client sees: the engine's MatchState plus pre-match timing, the result and the elimination feed.
 * Written only by AIronveilGameMode on the server; UI and bots read it and react to changes.
 */
UCLASS()
class IRONVEIL_API AIronveilGameState : public AGameState
{
	GENERATED_BODY()

public:
	float GetPreMatchSecondsRemaining() const;

	/** False while a dedicated server is still waiting for enough players to start the countdown. */
	bool IsPreMatchCountdownRunning() const { return PreMatchEndTime > 0.0; }

	/** INDEX_NONE until the match ends, or when it ends without a winning team. */
	int32 GetWinningTeam() const { return WinningTeam; }

	int32 CountParticipants() const;
	int32 CountAliveParticipants() const;
	int32 CountHumanPlayers() const;

	/** Humans a dedicated server waits for before the countdown, for the "Waiting for Players" screen. */
	int32 GetPlayersNeededToStart() const { return PlayersNeededToStart; }

	// Server only.
	void SetPreMatchEndTime(double ServerTimeSeconds);
	void SetWinningTeam(int32 TeamId);
	void SetPlayersNeededToStart(int32 Count);

	/** Server: announces an elimination on every machine, for the kill feed and "Eliminated by" messages. */
	void ReportElimination(const FEliminationReport& Report);

	FMatchStateChangedEvent OnMatchStateChanged;
	FEliminationReportedEvent OnEliminationReported;

protected:
	virtual void OnRep_MatchState() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	/** Reliable: eliminations are rare, and a dropped one would lose the victim's "Eliminated by" message. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastElimination(const FEliminationReport& Report);

	UPROPERTY(Replicated)
	double PreMatchEndTime = 0.0;

	UPROPERTY(Replicated)
	int32 WinningTeam = INDEX_NONE;

	UPROPERTY(Replicated)
	int32 PlayersNeededToStart = 1;
};
