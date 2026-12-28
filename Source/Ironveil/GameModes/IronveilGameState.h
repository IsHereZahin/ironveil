#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilFlight.h"
#include "GameFramework/GameState.h"
#include "GameplayTagContainer.h"
#include "IronveilGameState.generated.h"

class AIronveilDepartureScene;
class AIronveilDropPlane;
class AIronveilPlayerState;
class UItemDefinition;

/** How participants are split into sides. Chosen with the server URL option ?Mode=Coop|Teams|FFA. */
UENUM()
enum class EIronveilTeamMode : uint8
{
	/** Humans together against one bot team: single player and co-op. */
	Coop,
	/** Two teams; humans are spread across both and bots fill the rest. */
	Teams,
	/** Everyone for themselves. */
	FreeForAll
};

namespace IronveilTeamMode
{
	/** Accepts Coop, Teams and FFA (or FreeForAll), ignoring case. */
	IRONVEIL_API bool TryParse(const FString& Text, EIronveilTeamMode& OutMode);
	IRONVEIL_API const TCHAR* ToString(EIronveilTeamMode Mode);
}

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

	/** Knocked down, not eliminated: the victim can still be revived. */
	UPROPERTY()
	bool bKnockdown = false;

	/** The weapon or throwable that dealt the blow; null for falls, fire left burning and blows with no source. */
	UPROPERTY()
	TSubclassOf<UItemDefinition> Weapon;

	/** The blow's kind (IronveilTags::Damage_Type_*), so a death with no weapon still says what it was: a fall, fire. */
	UPROPERTY()
	FGameplayTag DamageType;

	/** Whole metres from whoever dealt the blow to the victim; -1 when there was nobody to measure from. */
	UPROPERTY()
	int16 DistanceMetres = -1;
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
	EIronveilTeamMode GetTeamMode() const { return TeamMode; }

	float GetPreMatchSecondsRemaining() const;

	/** False while a dedicated server is still waiting for enough players to start the countdown. */
	bool IsPreMatchCountdownRunning() const { return PreMatchEndTime > 0.0; }

	/** True during a dedicated server's lobby countdown, which runs before the short "Match Starting" countdown. */
	bool IsLobbyCountdownRunning() const;
	float GetLobbySecondsRemaining() const;

	/** Negative when the match has no time limit. */
	float GetMatchSecondsRemaining() const;

	/** Negative unless a dedicated server has scheduled the next match. */
	float GetNextMatchSecondsRemaining() const;

	/** INDEX_NONE until the match ends, or when it ends without a winning team (a draw). */
	int32 GetWinningTeam() const { return WinningTeam; }

	/** The last fight is over: nothing changes the result any more, which is shown a moment later. */
	bool IsDecided() const { return bDecided; }

	int32 CountParticipants() const;
	int32 CountAliveParticipants() const;
	int32 CountHumanPlayers() const;

	/** Humans a dedicated server waits for before the countdown, for the lobby screen. */
	int32 GetPlayersNeededToStart() const { return PlayersNeededToStart; }

	/** Bots the server will add when the match starts, for the lobby's "bots will fill" line. */
	int32 GetPlannedBotCount() const { return PlannedBotCount; }

	/** The plane's way over the map in a match that starts with a drop; not set in the others. */
	const FIronveilFlight& GetFlight() const { return Flight; }
	/** How many are still in it. */
	int32 GetAboardCount() const { return AboardCount; }
	/** How a match that begins at an aircraft bunker opens, before its flight; not planned in the others. */
	const FIronveilDeparture& GetDeparture() const { return Departure; }
	/** Seconds since the players stood before the bunker (IronveilDropClock's times). */
	double GetDepartureSeconds() const { return Departure.GetSeconds(GetServerWorldTimeSeconds()); }
	/** The match opens at a bunker and its flight is not over the land yet. */
	bool IsBeforeFlight() const { return Departure.bPlanned && (!Departure.IsSet() || GetDepartureSeconds() < IronveilDropClock::Ends); }
	/** Whole seconds of the match so far, without the wait at the bunker and the way up, where nobody can be hurt. */
	int32 GetSecondsPlayed() const;

	/** True when the match lets teammates hurt each other (the server URL option ?FriendlyFire). */
	bool IsFriendlyFireOn() const { return bFriendlyFire; }

	/**
	 * True when a shot from Shooter must pass through Target untouched: a teammate while friendly fire is off. Every
	 * machine answers the same (teams and the rule replicate), so the server's trace, which deals the damage, and the
	 * clients' traces, which draw the blood and the impact, skip the same characters.
	 */
	static bool IsShotProtected(const AActor* Shooter, const AActor* Target);

	// Server only.
	void SetTeamMode(EIronveilTeamMode NewMode);
	void SetPreMatchEndTime(double ServerTimeSeconds);
	void SetLobbyEndTime(double ServerTimeSeconds);
	void SetMatchEndTime(double ServerTimeSeconds);
	void SetNextMatchTime(double ServerTimeSeconds);
	void SetWinningTeam(int32 TeamId);
	void SetDecided();
	void SetPlayersNeededToStart(int32 Count);
	void SetPlannedBotCount(int32 Count);
	void SetFriendlyFire(bool bOn);
	void SetFlight(const FIronveilFlight& NewFlight);
	void SetAboardCount(int32 Count);
	void SetDeparture(const FIronveilDeparture& NewDeparture);

	/** Server: announces an elimination on every machine, for the kill feed and "Eliminated by" messages. */
	void ReportElimination(const FEliminationReport& Report);

	FMatchStateChangedEvent OnMatchStateChanged;
	FEliminationReportedEvent OnEliminationReported;

	virtual void DefaultTimer() override;

protected:
	virtual void OnRep_MatchState() override;
	virtual void OnRep_ReplicatedWorldTimeSecondsDouble() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	/** Reliable: eliminations are rare, and a dropped one would lose the victim's "Eliminated by" message. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastElimination(const FEliminationReport& Report);

	/** Every machine that draws: the plane itself, flying by the clock. */
	UFUNCTION()
	void OnRep_Flight();

	/** Every machine: the bunker, and on those that draw the plane that rolls out of it. It comes again as everybody sets off. */
	UFUNCTION()
	void OnRep_Departure();

	/** Made when first asked for; null on a dedicated server, which draws nothing. */
	AIronveilDropPlane* GetDropPlane();

	/** On this machine: the match runs, the plane has left the land and nobody is in the air. */
	bool IsEverybodyDown() const;

	/** Seconds from now until a replicated server time (never below 0), or -1 when that time is unset (0). */
	float GetSecondsUntil(double ServerTimeSeconds) const;

	UPROPERTY(Replicated)
	EIronveilTeamMode TeamMode = EIronveilTeamMode::Coop;

	UPROPERTY(Replicated)
	double PreMatchEndTime = 0.0;

	UPROPERTY(Replicated)
	double LobbyEndTime = 0.0;

	UPROPERTY(Replicated)
	double MatchEndTime = 0.0;

	UPROPERTY(Replicated)
	double NextMatchTime = 0.0;

	UPROPERTY(Replicated)
	int32 WinningTeam = INDEX_NONE;

	UPROPERTY(Replicated)
	bool bDecided = false;

	UPROPERTY(Replicated)
	int32 PlayersNeededToStart = 1;

	UPROPERTY(Replicated)
	int32 PlannedBotCount = 0;

	UPROPERTY(Replicated)
	bool bFriendlyFire = false;

	UPROPERTY(ReplicatedUsing = OnRep_Flight)
	FIronveilFlight Flight;

	UPROPERTY(ReplicatedUsing = OnRep_Departure)
	FIronveilDeparture Departure;

	UPROPERTY(Replicated)
	int32 AboardCount = 0;

	/** Word of the server's clock that came late, one after the other. */
	int32 LateClocks = 0;

	UPROPERTY(Transient)
	TObjectPtr<AIronveilDropPlane> DropPlane;

	TWeakObjectPtr<AIronveilDepartureScene> DepartureScene;

	/** For so long everybody has been down (whole seconds). */
	int32 SecondsDown = 0;
};
