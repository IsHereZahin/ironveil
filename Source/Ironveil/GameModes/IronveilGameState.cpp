#include "GameModes/IronveilGameState.h"

#include "Characters/IronveilCharacter.h"
#include "Core/IronveilMapPreloader.h"
#include "Drop/IronveilDepartureScene.h"
#include "Drop/IronveilDropPlane.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameMode.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "Player/IronveilPlayerState.h"
#include "World/IronveilAircraftBunker.h"

namespace
{
	/** The server's clock this far from where this machine has it (s) is no matter of a slow packet. */
	constexpr double ClockOff = 0.25;
	/** Behind it so many times in a row (they come ten times a second), it was not the packets that were late. */
	constexpr int32 LateClocksBelieved = 10;
	/** So long after the last landing nothing of the opening is left to see or hear: the packs have sunk into the grass (s). */
	constexpr int32 OpeningKeptFor = 10;
}

bool IronveilTeamMode::TryParse(const FString& Text, EIronveilTeamMode& OutMode)
{
	if (Text.Equals(TEXT("Coop"), ESearchCase::IgnoreCase))
	{
		OutMode = EIronveilTeamMode::Coop;
		return true;
	}
	if (Text.Equals(TEXT("Teams"), ESearchCase::IgnoreCase))
	{
		OutMode = EIronveilTeamMode::Teams;
		return true;
	}
	if (Text.Equals(TEXT("FFA"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("FreeForAll"), ESearchCase::IgnoreCase))
	{
		OutMode = EIronveilTeamMode::FreeForAll;
		return true;
	}
	return false;
}

const TCHAR* IronveilTeamMode::ToString(EIronveilTeamMode Mode)
{
	switch (Mode)
	{
	case EIronveilTeamMode::Teams: return TEXT("Teams");
	case EIronveilTeamMode::FreeForAll: return TEXT("FFA");
	default: return TEXT("Coop");
	}
}

void AIronveilGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AIronveilGameState, TeamMode);
	DOREPLIFETIME(AIronveilGameState, PreMatchEndTime);
	DOREPLIFETIME(AIronveilGameState, LobbyEndTime);
	DOREPLIFETIME(AIronveilGameState, MatchEndTime);
	DOREPLIFETIME(AIronveilGameState, NextMatchTime);
	DOREPLIFETIME(AIronveilGameState, WinningTeam);
	DOREPLIFETIME(AIronveilGameState, bDecided);
	DOREPLIFETIME(AIronveilGameState, PlayersNeededToStart);
	DOREPLIFETIME(AIronveilGameState, PlannedBotCount);
	DOREPLIFETIME(AIronveilGameState, bFriendlyFire);
	DOREPLIFETIME(AIronveilGameState, Departure);
	DOREPLIFETIME(AIronveilGameState, Flight);
	DOREPLIFETIME(AIronveilGameState, AboardCount);
}

void AIronveilGameState::DefaultTimer()
{
	// Once a second, on every machine.
	Super::DefaultTimer();
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	SecondsDown = IsEverybodyDown() ? SecondsDown + 1 : 0;
	if (SecondsDown != OpeningKeptFor)
	{
		return;
	}
	// The aircraft would keep all it is made of for the rest of the match.
	if (DropPlane)
	{
		DropPlane->Destroy();
		DropPlane = nullptr;
	}
	if (UIronveilMapPreloader* const Preloader = UIronveilMapPreloader::Get(this))
	{
		Preloader->ReleaseOpening();
	}
}

bool AIronveilGameState::IsEverybodyDown() const
{
	if (!IsMatchInProgress() || IsBeforeFlight() || (DropPlane && DropPlane->IsActorTickEnabled()))
	{
		return false;
	}
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsAlive() && It->GetDropStage() != EIronveilDropStage::None)
		{
			return false;
		}
	}
	return true;
}

void AIronveilGameState::OnRep_MatchState()
{
	// AGameState also calls this on the server when the state is set, so listeners fire on every machine.
	Super::OnRep_MatchState();
	OnMatchStateChanged.Broadcast(MatchState);
	UIronveilMapPreloader* const Preloader = UIronveilMapPreloader::Get(this);
	if (Preloader && Flight.IsSet() && GetMatchState() == MatchState::WaitingPostMatch)
	{
		// The next match opens the same way: while the result is looked at, what the opening needs is read again.
		Preloader->HoldMatchAssets();
	}
}

void AIronveilGameState::OnRep_ReplicatedWorldTimeSecondsDouble()
{
	// The engine takes the mean of the last 25 seconds. After a call or a look at another app, which a phone's own clock
	// does not count, that is wrong for as long, and the whole opening of the match goes by this clock.
	const double Now = ReplicatedWorldTimeSecondsDouble - GetWorld()->GetTimeSeconds();
	const double Off = Now - ServerWorldTimeSecondsDelta;
	if (NumServerWorldTimeSecondsDeltas == 0 || FMath::Abs(Off) <= ClockOff)
	{
		LateClocks = 0;
		Super::OnRep_ReplicatedWorldTimeSecondsDouble();
		return;
	}
	if (Off < 0.0 && ++LateClocks < LateClocksBelieved)
	{
		return;
	}
	LateClocks = 0;
	SumServerWorldTimeSecondsDelta = Now;
	NumServerWorldTimeSecondsDeltas = 1;
	ServerWorldTimeSecondsDelta = static_cast<float>(Now);
}

int32 AIronveilGameState::GetSecondsPlayed() const
{
	const double Opening = Departure.IsSet() && Flight.IsSet() ? Flight.StartTime - Departure.StartTime : 0.0;
	return FMath::Max(ElapsedTime - FMath::RoundToInt32(Opening), 0);
}

float AIronveilGameState::GetPreMatchSecondsRemaining() const
{
	return FMath::Max(static_cast<float>(PreMatchEndTime - GetServerWorldTimeSeconds()), 0.f);
}

float AIronveilGameState::GetSecondsUntil(double ServerTimeSeconds) const
{
	return ServerTimeSeconds > 0.0 ? FMath::Max(static_cast<float>(ServerTimeSeconds - GetServerWorldTimeSeconds()), 0.f) : -1.f;
}

bool AIronveilGameState::IsLobbyCountdownRunning() const
{
	return GetLobbySecondsRemaining() > 0.f;
}

float AIronveilGameState::GetLobbySecondsRemaining() const
{
	return GetSecondsUntil(LobbyEndTime);
}

float AIronveilGameState::GetMatchSecondsRemaining() const
{
	return GetSecondsUntil(MatchEndTime);
}

float AIronveilGameState::GetNextMatchSecondsRemaining() const
{
	return GetSecondsUntil(NextMatchTime);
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

void AIronveilGameState::SetPlannedBotCount(int32 Count)
{
	if (HasAuthority())
	{
		PlannedBotCount = Count;
	}
}

void AIronveilGameState::SetTeamMode(EIronveilTeamMode NewMode)
{
	if (HasAuthority())
	{
		TeamMode = NewMode;
	}
}

void AIronveilGameState::SetFriendlyFire(bool bOn)
{
	if (HasAuthority())
	{
		bFriendlyFire = bOn;
	}
}

void AIronveilGameState::SetFlight(const FIronveilFlight& NewFlight)
{
	if (HasAuthority())
	{
		Flight = NewFlight;
		OnRep_Flight();
	}
}

void AIronveilGameState::SetAboardCount(int32 Count)
{
	if (HasAuthority())
	{
		AboardCount = Count;
	}
}

void AIronveilGameState::SetDeparture(const FIronveilDeparture& NewDeparture)
{
	if (HasAuthority())
	{
		Departure = NewDeparture;
		OnRep_Departure();
	}
}

AIronveilDropPlane* AIronveilGameState::GetDropPlane()
{
	if (!DropPlane && GetNetMode() != NM_DedicatedServer)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		DropPlane = GetWorld()->SpawnActor<AIronveilDropPlane>(Parameters);
	}
	return DropPlane;
}

void AIronveilGameState::OnRep_Flight()
{
	AIronveilDropPlane* const Plane = Flight.IsSet() ? GetDropPlane() : nullptr;
	if (Plane)
	{
		Plane->Fly(Flight);
	}
}

void AIronveilGameState::OnRep_Departure()
{
	// Whoever comes after the flight has begun still sees the gate shut again; one that was called off leaves it at rest.
	if (AIronveilAircraftBunker* const Bunker = AIronveilAircraftBunker::FindAt(*GetWorld(), Departure.Site))
	{
		Bunker->Follow(Departure);
	}
	if (!IsBeforeFlight())
	{
		return;
	}
	if (!DepartureScene.IsValid() && GetNetMode() != NM_DedicatedServer)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		DepartureScene = GetWorld()->SpawnActor<AIronveilDepartureScene>(Parameters);
	}
	if (AIronveilDropPlane* const Plane = GetDropPlane())
	{
		Plane->Depart(Departure);
	}
}

bool AIronveilGameState::IsShotProtected(const AActor* Shooter, const AActor* Target)
{
	const APawn* TargetPawn = Cast<APawn>(Target);
	if (!Shooter || !TargetPawn || Shooter == Target)
	{
		return false;
	}
	const UWorld* World = Shooter->GetWorld();
	const AIronveilGameState* GameState = World ? World->GetGameState<AIronveilGameState>() : nullptr;
	if (GameState && GameState->IsFriendlyFireOn())
	{
		return false;
	}
	// Training targets and anyone without a team (INDEX_NONE) are never protected.
	const int32 ShooterTeam = AIronveilPlayerState::GetTeamIdOf(Shooter);
	return ShooterTeam != INDEX_NONE && ShooterTeam == AIronveilPlayerState::GetTeamIdOf(TargetPawn);
}

void AIronveilGameState::SetPreMatchEndTime(double ServerTimeSeconds)
{
	if (HasAuthority())
	{
		PreMatchEndTime = ServerTimeSeconds;
	}
}

void AIronveilGameState::SetLobbyEndTime(double ServerTimeSeconds)
{
	if (HasAuthority())
	{
		LobbyEndTime = ServerTimeSeconds;
	}
}

void AIronveilGameState::SetMatchEndTime(double ServerTimeSeconds)
{
	if (HasAuthority())
	{
		MatchEndTime = ServerTimeSeconds;
	}
}

void AIronveilGameState::SetNextMatchTime(double ServerTimeSeconds)
{
	if (HasAuthority())
	{
		NextMatchTime = ServerTimeSeconds;
	}
}

void AIronveilGameState::SetWinningTeam(int32 TeamId)
{
	if (HasAuthority())
	{
		WinningTeam = TeamId;
	}
}

void AIronveilGameState::SetDecided()
{
	if (HasAuthority())
	{
		bDecided = true;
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
