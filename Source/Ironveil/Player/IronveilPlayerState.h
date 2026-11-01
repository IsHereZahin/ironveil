#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "IronveilPlayerState.generated.h"

class AIronveilPlayerState;

UENUM()
enum class EParticipantStatus : uint8
{
	/** Registered for the match but not spawned yet. */
	Waiting,
	Alive,
	Eliminated
};

DECLARE_MULTICAST_DELEGATE_OneParam(FParticipantChangedEvent, AIronveilPlayerState* /*PlayerState*/);

/**
 * A match participant's public record (humans and bots). Always relevant to every client, so it holds only what
 * scoreboards, kill feeds and spectators need. Body state (health) lives on the pawn; private state (inventory)
 * lives on the controller. All setters are server-only.
 */
UCLASS()
class IRONVEIL_API AIronveilPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	int32 GetTeamId() const { return TeamId; }
	int32 GetKills() const { return Kills; }
	EParticipantStatus GetStatus() const { return Status; }
	bool IsAlive() const { return Status == EParticipantStatus::Alive; }

	/** 1 = winner. 0 while still in the match. */
	int32 GetPlacement() const { return Placement; }

	void SetTeamId(int32 NewTeamId);
	void SetStatus(EParticipantStatus NewStatus);
	void SetPlacement(int32 NewPlacement);
	void AddKill();

	/** Clears match results so the record is fresh for a new match. */
	void ResetForMatch();

	/** Team of an actor's participant (pawn or controller), or INDEX_NONE. */
	static int32 GetTeamIdOf(const AActor* Actor);

	/** True when both have teams and the teams differ. Actors without a team are never hostile to anyone. */
	static bool AreHostile(const AActor* A, const AActor* B);

	/** Fires on the server and, via replication, on clients. */
	FParticipantChangedEvent OnParticipantChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	void BroadcastChanged();

	UFUNCTION()
	void OnRep_Participant();

	UPROPERTY(ReplicatedUsing = OnRep_Participant)
	int32 TeamId = INDEX_NONE;

	UPROPERTY(ReplicatedUsing = OnRep_Participant)
	int32 Kills = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Participant)
	EParticipantStatus Status = EParticipantStatus::Waiting;

	UPROPERTY(ReplicatedUsing = OnRep_Participant)
	int32 Placement = 0;
};
