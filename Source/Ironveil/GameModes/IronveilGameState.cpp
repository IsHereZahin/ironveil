#include "GameModes/IronveilGameState.h"

#include "Net/UnrealNetwork.h"
#include "Player/IronveilPlayerState.h"

void AIronveilGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilGameState, PreMatchEndTime);
	DOREPLIFETIME(AIronveilGameState, WinningTeam);
	DOREPLIFETIME(AIronveilGameState, PlayersNeededToStart);
}

void AIronveilGameState::OnRep_MatchState()
{
	// AGameState also calls this on the server when the state is set, so listeners fire on every machine.
	Super::OnRep_MatchState();
	OnMatchStateChanged.Broadcast(MatchState);
}

float AIronveilGameState::GetPreMatchSecondsRemaining() const
{
	return FMath::Max(static_cast<float>(PreMatchEndTime - GetServerWorldTimeSeconds()), 0.f);
}

int32 AIronveilGameState::CountParticipants() const
{
	int32 Count = 0;
	for (const APlayerState* PlayerState : PlayerArray)
	{
		const AIronveilPlayerState* Participant = Cast<AIronveilPlayerState>(PlayerState);
		if (Participant && Participant->GetTeamId() != INDEX_NONE)
		{
			++Count;
		}
	}
	return Count;
}

int32 AIronveilGameState::CountAliveParticipants() const
{
	int32 Count = 0;
	for (const APlayerState* PlayerState : PlayerArray)
	{
		const AIronveilPlayerState* Participant = Cast<AIronveilPlayerState>(PlayerState);
		if (Participant && Participant->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

int32 AIronveilGameState::CountHumanPlayers() const
{
	int32 Count = 0;
	for (const APlayerState* PlayerState : PlayerArray)
	{
		if (PlayerState && !PlayerState->IsABot() && !PlayerState->IsOnlyASpectator())
		{
			++Count;
		}
	}
	return Count;
}

void AIronveilGameState::SetPlayersNeededToStart(int32 Count)
{
	if (HasAuthority())
	{
		PlayersNeededToStart = Count;
	}
}

void AIronveilGameState::SetPreMatchEndTime(double ServerTimeSeconds)
{
	if (HasAuthority())
	{
		PreMatchEndTime = ServerTimeSeconds;
	}
}

void AIronveilGameState::SetWinningTeam(int32 TeamId)
{
	if (HasAuthority())
	{
		WinningTeam = TeamId;
	}
}

void AIronveilGameState::ReportElimination(const FEliminationReport& Report)
{
	if (HasAuthority())
	{
		MulticastElimination(Report);
	}
}

void AIronveilGameState::MulticastElimination_Implementation(const FEliminationReport& Report)
{
	OnEliminationReported.Broadcast(Report);
}
