#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "Inventory/InventoryComponent.h"
#include "IronveilGameMode.generated.h"

class AIronveilBotController;
class AIronveilGameState;
struct FDamageResult;
struct FDamageSpec;

/**
 * Server-only match rules for an elimination match: last team standing wins and nobody respawns. This is the
 * battle-royale rule set minus the BR-specific phases (drop, zone), which a subclass adds as extra MatchStates.
 *
 *   WaitingToStart (pre-match countdown) -> InProgress (spawn, fight, eliminate) -> WaitingPostMatch (results)
 */
UCLASS()
class IRONVEIL_API AIronveilGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AIronveilGameMode();

	/** Rules gate for UDamagePipeline: no damage outside the match, no friendly fire unless enabled. */
	bool CanDamage(const FDamageSpec& Spec, const AActor* Target) const;

	/** Reached through AIronveilPlayerController's Server RPC. Any participant may restart; Phase 4 adds host/vote rules. */
	void RequestRestart(AController* Requester);

	virtual void Tick(float DeltaSeconds) override;

protected:
	/** Reads server URL options, e.g. "Template_Default?game=Elimination?Bots=3?MinPlayers=2?FriendlyFire=1". */
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void BeginPlay() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void HandleMatchIsWaitingToStart() override;
	virtual void HandleMatchHasStarted() override;
	virtual void HandleMatchHasEnded() override;
	virtual bool PlayerCanRestart_Implementation(APlayerController* Player) override;
	virtual bool ShouldSpawnAtStartSpot(AController* Player) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void RestartPlayerAtPlayerStart(AController* NewPlayer, AActor* StartSpot) override;

private:
	AIronveilGameState* GetIronveilGameState() const;
	bool IsDedicatedServer() const;
	/** Starts the countdown unless a dedicated server is still waiting for MinPlayersToStart humans. */
	void TryStartPreMatchCountdown();
	void HandlePreMatchFinished();
	void HandleServerRestart();
	void LogServerStatus();
	void SpawnBots();
	int32 CountSpawnPoints(FName Tag) const;
	void RegisterParticipant(AController* Participant, int32 TeamId);
	void HandleParticipantDeath(const FDamageResult& KillingBlow, TWeakObjectPtr<AController> Victim);
	void EvaluateMatchEnd();
	void FinishMatch();

	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0.0", Units = "s"))
	float PreMatchDuration = 3.f;

	/** Pause between the deciding elimination and the results screen, so the moment can be seen. */
	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0.0", Units = "s"))
	float ResultsDelay = 2.5f;

	/** Dedicated server: humans needed before the countdown starts (URL option MinPlayers). Elsewhere the host is already here. */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "1"))
	int32 MinPlayersToStart = 1;

	/** Dedicated server: the match restarts on its own this long after the results screen appears. 0 disables. */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "0.0", Units = "s"))
	float ServerRestartDelay = 15.f;

	/** Dedicated server: how often a status line is logged. 0 disables. */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "0.0", Units = "s"))
	float ServerStatusInterval = 30.f;

	/** Single-player rule: end once no human is left alive, even if several bot teams remain. */
	UPROPERTY(EditDefaultsOnly, Category = "Match")
	bool bEndMatchWhenAllHumansEliminated = true;

	UPROPERTY(EditDefaultsOnly, Category = "Match")
	bool bFriendlyFire = false;

	/** Upper bound; never more than the map's bot spawn points when the map has any. */
	UPROPERTY(EditDefaultsOnly, Category = "Bots", meta = (ClampMin = "0"))
	int32 BotCount = 5;

	UPROPERTY(EditDefaultsOnly, Category = "Bots")
	TSubclassOf<AIronveilBotController> BotControllerClass;

	UPROPERTY(EditDefaultsOnly, Category = "Teams")
	int32 HumanTeamId = 0;

	UPROPERTY(EditDefaultsOnly, Category = "Teams")
	int32 BotTeamId = 1;

	/** PlayerStartTag values the map uses for human and bot spawns. */
	UPROPERTY(EditDefaultsOnly, Category = "Spawning")
	FName HumanSpawnTag = TEXT("Player");

	UPROPERTY(EditDefaultsOnly, Category = "Spawning")
	FName BotSpawnTag = TEXT("Bot");

	/** Items granted on spawn. A battle-royale mode leaves these empty and relies on loot. */
	UPROPERTY(EditDefaultsOnly, Category = "Loadout")
	TArray<FItemGrant> HumanLoadout;

	UPROPERTY(EditDefaultsOnly, Category = "Loadout")
	TArray<FItemGrant> BotLoadout;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> UsedSpawnPoints;

	TArray<TWeakObjectPtr<AController>> Participants;
	FTimerHandle PreMatchTimer;
	FTimerHandle ResultsTimer;
	FTimerHandle ServerRestartTimer;
	FTimerHandle ServerStatusTimer;
	int32 PendingWinningTeam = INDEX_NONE;
	bool bMatchEndPending = false;

	// Frame times since the last status line (dedicated server only).
	double FrameSecondsSum = 0.0;
	float FrameSecondsMax = 0.f;
	int32 FrameCount = 0;
};
