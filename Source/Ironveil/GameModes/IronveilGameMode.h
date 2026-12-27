#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "GameModes/IronveilGameState.h"
#include "Inventory/InventoryComponent.h"
#include "IronveilGameMode.generated.h"

class AIronveilBotController;
class UHealthComponent;
struct FDamageResult;
struct FDamageSpec;

/**
 * Server-only match rules for an elimination match: last side standing wins and nobody respawns. The sides come
 * from the team mode (co-op against bots, two teams, or free-for-all). This is the battle-royale rule set minus the
 * BR-specific phases: AIronveilBattleRoyaleGameMode begins it with a drop.
 *
 *   WaitingToStart (lobby, pre-match countdown) -> InProgress (spawn, fight, eliminate, spectate) -> WaitingPostMatch (results)
 */
UCLASS()
class IRONVEIL_API AIronveilGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AIronveilGameMode();

	/** Rules gate for UDamagePipeline: no damage outside the match, no friendly fire unless enabled. */
	virtual bool CanDamage(const FDamageSpec& Spec, const AActor* Target) const;

	/**
	 * Battle-royale knock-downs: a blow that would kill Target knocks it down instead while a teammate of its is still
	 * standing (alive and not knocked down). The last one standing of a team is eliminated outright.
	 */
	bool ShouldKnockDown(const AActor* Target) const;

	/** A participant was knocked down: the kill feed shows it. */
	void HandleKnockdown(const FDamageResult& Result, const AActor* Target);

	/** The damage the rules let through: bots hit human players for a share of it (UIronveilSettings::BotPressure). */
	float ScaleDamage(const FDamageSpec& Spec, const AActor* Target) const;

	/**
	 * Reached through AIronveilPlayerController's Server RPC. Standalone: the player restarts. Listen server: only
	 * the host may. Dedicated server: ignored, because it starts the next match on its own.
	 */
	void RequestRestart(AController* Requester);

	/** Server: moves an eliminated player's view to the next (Direction > 0) or previous living participant. */
	void CycleSpectator(APlayerController* Spectator, int32 Direction);

	virtual void Tick(float DeltaSeconds) override;

protected:
	/**
	 * Reads server URL options, e.g. "Template_Default?game=Elimination?Mode=FFA?MatchSize=16?MinPlayers=2".
	 * See ARCHITECTURE.md, "Server URL Options", for the full list.
	 */
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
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

	/** The match's clock starts, if it has one: at once here, or when a subclass's opening is over. */
	virtual void StartTimeLimit();
	/** Team modes only: true once the match's first spawns are done, after which joiners watch until the next match. */
	virtual bool IsLateJoin() const;
	/** Everybody starts at a spawn point of their own, so there are no more bots than those leave room for. */
	virtual bool NeedsSpawnPoints() const { return true; }
	static FItemGrant MakeGrant(TSubclassOf<UItemDefinition> Item, int32 Count);

	/** Items granted on spawn. */
	UPROPERTY(EditDefaultsOnly, Category = "Loadout")
	TArray<FItemGrant> HumanLoadout;

	UPROPERTY(EditDefaultsOnly, Category = "Loadout")
	TArray<FItemGrant> BotLoadout;

private:
	AIronveilGameState* GetIronveilGameState() const;
	bool IsDedicatedServer() const;
	/** Starts the countdown unless a dedicated server is still waiting for MinPlayersToStart humans. */
	void TryStartPreMatchCountdown();
	void HandlePreMatchFinished();
	void HandleServerRestart();
	void LogServerStatus();

	int32 ChooseTeam(bool bHuman);
	FName GetSpawnTag(const AController* Player) const;
	int32 CountSpawnPoints(FName Tag) const;
	int32 CountRegisteredHumans() const;
	/** Bots to add at the start: MatchSize minus the humans, or BotCount, limited by the map's spawn points. */
	int32 CalculateBotCount() const;
	void UpdatePlannedBotCount();
	void SpawnBots();
	void RegisterParticipant(AController* Participant, int32 TeamId);

	void HandleParticipantDeath(const FDamageResult& KillingBlow, TWeakObjectPtr<AController> Victim);
	/** A revive ends a knock-down: the participant's next death is a fresh fight and names whoever lands it. */
	void HandleKnockedDownChanged(UHealthComponent* Health, bool bKnockedDown, TWeakObjectPtr<AIronveilPlayerState> Participant);

	/** Every second: each human gets their teammates' supplies (and nobody else's) for the inspection screen. */
	void SendTeamStatus();
	FTimerHandle TeamStatusTimer;

	/** A team with nobody left standing loses its knocked-down members too. */
	void FinishTeamIfNoneStanding(int32 TeamId);

	/** Leaves what the fallen carried in a loot box where they fell, and empties their inventory. */
	void DropLootBox(AController& Victim);
	void EvaluateMatchEnd();
	void HandleTimeLimitReached();
	/** The side with the most participants alive, then the most eliminations; INDEX_NONE on a tie. */
	int32 FindLeadingTeam() const;
	void FinishMatch();
	void AssignFinalPlacements();

	/** True for a human who has no living pawn of their own during the match. */
	bool CanSpectate(const APlayerController* Player) const;
	/** Points the player's view at a living participant (the server's view target also drives relevancy). */
	void BeginSpectating(APlayerController* Player);
	/** Living participants' pawns, teammates first when any are alive. Current is skipped over by Direction. */
	APawn* FindSpectateTarget(const APlayerController* Spectator, const AActor* Current, int32 Direction) const;
	/** After SpectateDelay: a human victim starts spectating, and anyone watching the victim moves on. */
	void ScheduleSpectatorUpdates(AController* Victim);
	/** Spectators whose view is not on a living participant (any more) move to one. */
	void RefreshWatchers();

	UPROPERTY(EditDefaultsOnly, Category = "Match")
	EIronveilTeamMode TeamMode = EIronveilTeamMode::Coop;

	/** Participants the match is filled to with bots (URL option MatchSize). 0 uses BotCount instead. */
	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0"))
	int32 MatchSize = 0;

	/** Teams and free-for-all: the match ends this long after it starts (URL option TimeLimit). Co-op has none. */
	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0.0", Units = "s"))
	float DefaultTimeLimit = 480.f;

	/** How long an eliminated player sees their own fall before the view moves to a living participant. */
	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0.0", Units = "s"))
	float SpectateDelay = 3.f;

	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0.0", Units = "s"))
	float PreMatchDuration = 3.f;

	/** Pause between the deciding elimination and the results screen, so the moment can be seen. */
	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (ClampMin = "0.0", Units = "s"))
	float ResultsDelay = 2.5f;

	/** Dedicated server: humans needed before the countdown starts (URL option MinPlayers). Elsewhere the host is already here. */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "1"))
	int32 MinPlayersToStart = 1;

	/**
	 * Dedicated server: once enough players are in, the lobby stays open this long (URL option LobbyTime) so others
	 * can still join, before the PreMatchDuration countdown.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "0.0", Units = "s"))
	float LobbyDuration = 15.f;

	/** Dedicated server: the match restarts on its own this long after the results screen appears. 0 disables. */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "0.0", Units = "s"))
	float ServerRestartDelay = 15.f;

	/** Dedicated server: how often a status line is logged. 0 disables. */
	UPROPERTY(EditDefaultsOnly, Category = "Server", meta = (ClampMin = "0.0", Units = "s"))
	float ServerStatusInterval = 30.f;

	/**
	 * Co-op rule: end once no human is left alive, even if several bot teams remain. Teams and free-for-all play on
	 * while eliminated humans spectate; the time limit bounds them.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Match")
	bool bEndMatchWhenAllHumansEliminated = true;

	UPROPERTY(EditDefaultsOnly, Category = "Match")
	bool bFriendlyFire = false;

	/** Upper bound; never more than the map's bot spawn points when the map has any. */
	UPROPERTY(EditDefaultsOnly, Category = "Bots", meta = (ClampMin = "0"))
	int32 BotCount = 5;

	/**
	 * How well bots fight, 0 (weakest) to 1 (fully tuned): AIronveilBotController::SetSkill. URL option ?BotSkill=.
	 * Low while the game is being play-tested.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Bots", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BotSkill = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category = "Bots")
	TSubclassOf<AIronveilBotController> BotControllerClass;

	UPROPERTY(EditDefaultsOnly, Category = "Teams")
	int32 HumanTeamId = 0;

	UPROPERTY(EditDefaultsOnly, Category = "Teams")
	int32 BotTeamId = 1;

	/** PlayerStartTag values the map uses for co-op human and bot spawns. */
	UPROPERTY(EditDefaultsOnly, Category = "Spawning")
	FName HumanSpawnTag = TEXT("Player");

	UPROPERTY(EditDefaultsOnly, Category = "Spawning")
	FName BotSpawnTag = TEXT("Bot");

	/** Teams mode: one PlayerStartTag per team, indexed by team id. */
	UPROPERTY(EditDefaultsOnly, Category = "Spawning")
	TArray<FName> TeamSpawnTags;

	UPROPERTY(EditDefaultsOnly, Category = "Spawning")
	FName FreeForAllSpawnTag = TEXT("FFA");

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> UsedSpawnPoints;

	/**
	 * Each knocked-down participant's knock, so a bleed-out (or the team falling) names the knocker with the weapon and
	 * distance of the blow that put them down, even after the knocker has moved, dropped that weapon or left. Dropped
	 * on a revive, used up on death.
	 */
	UPROPERTY(Transient)
	TMap<TObjectPtr<AIronveilPlayerState>, FEliminationReport> KnockReports;

	TArray<TWeakObjectPtr<AController>> Participants;
	FTimerHandle PreMatchTimer;
	FTimerHandle ResultsTimer;
	FTimerHandle TimeLimitTimer;
	FTimerHandle ServerRestartTimer;
	FTimerHandle ServerStatusTimer;
	float TimeLimit = 0.f;
	int32 PendingWinningTeam = INDEX_NONE;
	/** Free-for-all: every participant gets the next id, so everyone is on a side of one. */
	int32 NextFreeForAllTeamId = 0;
	bool bInitialSpawnsDone = false;
	bool bMatchEndPending = false;

	// Frame times since the last status line (dedicated server only).
	double FrameSecondsSum = 0.0;
	float FrameSecondsMax = 0.f;
	int32 FrameCount = 0;
};
