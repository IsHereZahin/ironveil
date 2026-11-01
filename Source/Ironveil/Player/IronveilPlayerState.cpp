#include "Player/IronveilPlayerState.h"

#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

void AIronveilPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilPlayerState, TeamId);
	DOREPLIFETIME(AIronveilPlayerState, Kills);
	DOREPLIFETIME(AIronveilPlayerState, Status);
	DOREPLIFETIME(AIronveilPlayerState, Placement);
}

void AIronveilPlayerState::SetTeamId(int32 NewTeamId)
{
	if (HasAuthority() && TeamId != NewTeamId)
	{
		TeamId = NewTeamId;
		BroadcastChanged();
	}
}

void AIronveilPlayerState::SetStatus(EParticipantStatus NewStatus)
{
	if (HasAuthority() && Status != NewStatus)
	{
		Status = NewStatus;
		BroadcastChanged();
	}
}

void AIronveilPlayerState::SetPlacement(int32 NewPlacement)
{
	if (HasAuthority() && Placement != NewPlacement)
	{
		Placement = NewPlacement;
		BroadcastChanged();
	}
}

void AIronveilPlayerState::AddKill()
{
	if (HasAuthority())
	{
		++Kills;
		BroadcastChanged();
	}
}

void AIronveilPlayerState::ResetForMatch()
{
	if (HasAuthority())
	{
		Kills = 0;
		Placement = 0;
		Status = EParticipantStatus::Waiting;
		BroadcastChanged();
	}
}

int32 AIronveilPlayerState::GetTeamIdOf(const AActor* Actor)
{
	const AIronveilPlayerState* PlayerState = nullptr;
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		PlayerState = Pawn->GetPlayerState<AIronveilPlayerState>();
	}
	else if (const AController* Controller = Cast<AController>(Actor))
	{
		PlayerState = Controller->GetPlayerState<AIronveilPlayerState>();
	}
	return PlayerState ? PlayerState->GetTeamId() : INDEX_NONE;
}

bool AIronveilPlayerState::AreHostile(const AActor* A, const AActor* B)
{
	const int32 TeamA = GetTeamIdOf(A);
	const int32 TeamB = GetTeamIdOf(B);
	return TeamA != INDEX_NONE && TeamB != INDEX_NONE && TeamA != TeamB;
}

void AIronveilPlayerState::BroadcastChanged()
{
	OnParticipantChanged.Broadcast(this);
}

void AIronveilPlayerState::OnRep_Participant()
{
	BroadcastChanged();
}
