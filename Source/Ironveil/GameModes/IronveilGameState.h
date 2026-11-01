#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "IronveilGameState.generated.h"

class AIronveilPlayerState;

struct FEliminationReport
{
	AIronveilPlayerState* Victim = nullptr;
	/** Null for environment kills and self-eliminations. */
	AIronveilPlayerState* Eliminator = nullptr;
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

	/** INDEX_NONE until the match ends, or when it ends without a winning team. */
	int32 GetWinningTeam() const { return WinningTeam; }

	int32 CountParticipants() const;
	int32 CountAliveParticipants() const;

	// Server only.
	void SetPreMatchEndTime(double ServerTimeSeconds);
	void SetWinningTeam(int32 TeamId);

	/** Server: announces an elimination. Phase 2: NetMulticast (unreliable) so clients can build a kill feed. */
	void ReportElimination(const FEliminationReport& Report);

	FMatchStateChangedEvent OnMatchStateChanged;
	FEliminationReportedEvent OnEliminationReported;

protected:
	virtual void OnRep_MatchState() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UPROPERTY(Replicated)
	double PreMatchEndTime = 0.0;

	UPROPERTY(Replicated)
	int32 WinningTeam = INDEX_NONE;
};
