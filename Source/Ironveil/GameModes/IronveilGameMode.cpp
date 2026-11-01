#include "GameModes/IronveilGameMode.h"

#include "AI/IronveilBotController.h"
#include "Characters/IronveilCharacter.h"
#include "Combat/DamageTypes.h"
#include "Combat/HealthComponent.h"
#include "Core/IronveilLog.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameModes/IronveilGameState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Player/IronveilPlayerController.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "UI/IronveilHUD.h"

namespace
{
	FItemGrant MakeGrant(TSubclassOf<UItemDefinition> Item, int32 Count)
	{
		FItemGrant Grant;
		Grant.Item = Item;
		Grant.Count = Count;
		return Grant;
	}
}

AIronveilGameMode::AIronveilGameMode()
{
	GameStateClass = AIronveilGameState::StaticClass();
	PlayerStateClass = AIronveilPlayerState::StaticClass();
	PlayerControllerClass = AIronveilPlayerController::StaticClass();
	DefaultPawnClass = AIronveilCharacter::StaticClass();
	HUDClass = AIronveilHUD::StaticClass();
	BotControllerClass = AIronveilBotController::StaticClass();

	// The match starts when the pre-match countdown ends (HandlePreMatchFinished), not as soon as a player joins.
	bDelayedStart = true;

	// Ticks only on a dedicated server, to measure frame times for the status line.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	HumanLoadout.Add(MakeGrant(UWeaponDef_AssaultRifle::StaticClass(), 1));
	HumanLoadout.Add(MakeGrant(UAmmoDef_Rifle::StaticClass(), 120));

	BotLoadout.Add(MakeGrant(UWeaponDef_AssaultRifle::StaticClass(), 1));
	BotLoadout.Add(MakeGrant(UAmmoDef_Rifle::StaticClass(), 600));
}

AIronveilGameState* AIronveilGameMode::GetIronveilGameState() const
{
	return GetGameState<AIronveilGameState>();
}

void AIronveilGameMode::PostLogin(APlayerController* NewPlayer)
{
	// Registered before Super so the participant already has a team when HandleStartingNewPlayer runs.
	RegisterParticipant(NewPlayer, HumanTeamId);
	Super::PostLogin(NewPlayer);

	if (GetNetMode() != NM_Standalone)
	{
		UE_LOG(LogIronveil, Log, TEXT("Player joined: %s (%d connected)."),
			NewPlayer->PlayerState ? *NewPlayer->PlayerState->GetPlayerName() : TEXT("unknown"), GetNumPlayers());
	}
	TryStartPreMatchCountdown();
}

void AIronveilGameMode::Logout(AController* Exiting)
{
	Super::Logout(Exiting);

	if (GetNetMode() != NM_Standalone && Exiting && Exiting->IsPlayerController())
	{
		UE_LOG(LogIronveil, Log, TEXT("Player left: %s."), Exiting->PlayerState ? *Exiting->PlayerState->GetPlayerName() : TEXT("unknown"));
	}

	// Someone leaving mid-match no longer counts as alive, which can decide the match.
	Participants.Remove(TWeakObjectPtr<AController>(Exiting));
	EvaluateMatchEnd();
}

void AIronveilGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	BotCount = FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("Bots"), BotCount), 0);
	MinPlayersToStart = FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("MinPlayers"), MinPlayersToStart), 1);
	if (UGameplayStatics::HasOption(Options, TEXT("FriendlyFire")))
	{
		// "?FriendlyFire" alone turns it on; "?FriendlyFire=0" turns it off.
		bFriendlyFire = UGameplayStatics::GetIntOption(Options, TEXT("FriendlyFire"), 1) != 0;
	}
}

void AIronveilGameMode::BeginPlay()
{
	Super::BeginPlay();

	if (IsDedicatedServer())
	{
		UE_LOG(LogIronveil, Log, TEXT("Dedicated server ready: %d bots, starts with %d player(s), friendly fire %s."),
			BotCount, MinPlayersToStart, bFriendlyFire ? TEXT("on") : TEXT("off"));
		SetActorTickEnabled(true);
		if (ServerStatusInterval > 0.f)
		{
			GetWorldTimerManager().SetTimer(ServerStatusTimer, this, &ThisClass::LogServerStatus, ServerStatusInterval, true);
		}
	}
}

void AIronveilGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Real frame time, not the dilated world delta, so hitches show up as they happened.
	const float FrameSeconds = static_cast<float>(FApp::GetDeltaTime());
	FrameSecondsSum += FrameSeconds;
	FrameSecondsMax = FMath::Max(FrameSecondsMax, FrameSeconds);
	++FrameCount;
}

bool AIronveilGameMode::IsDedicatedServer() const
{
	return GetNetMode() == NM_DedicatedServer;
}

void AIronveilGameMode::HandleMatchIsWaitingToStart()
{
	Super::HandleMatchIsWaitingToStart();
	TryStartPreMatchCountdown();
}

void AIronveilGameMode::TryStartPreMatchCountdown()
{
	if (GetMatchState() != MatchState::WaitingToStart || GetWorldTimerManager().IsTimerActive(PreMatchTimer))
	{
		return;
	}
	AIronveilGameState* IronveilGameState = GetIronveilGameState();

	// An empty dedicated server would otherwise start (and finish) a match with nobody in it.
	if (IsDedicatedServer() && GetNumPlayers() < MinPlayersToStart)
	{
		if (IronveilGameState)
		{
			IronveilGameState->SetPlayersNeededToStart(MinPlayersToStart);
		}
		UE_LOG(LogIronveil, Log, TEXT("Waiting for players: %d of %d connected."), GetNumPlayers(), MinPlayersToStart);
		return;
	}

	if (IronveilGameState)
	{
		IronveilGameState->SetPreMatchEndTime(IronveilGameState->GetServerWorldTimeSeconds() + PreMatchDuration);
	}
	GetWorldTimerManager().SetTimer(PreMatchTimer, this, &ThisClass::HandlePreMatchFinished, FMath::Max(PreMatchDuration, 0.01f), false);
}

void AIronveilGameMode::HandlePreMatchFinished()
{
	StartMatch();
}

void AIronveilGameMode::HandleMatchHasStarted()
{
	UsedSpawnPoints.Reset();

	// Super restarts every human player that PlayerCanRestart allows.
	Super::HandleMatchHasStarted();
	SpawnBots();
}

bool AIronveilGameMode::PlayerCanRestart_Implementation(APlayerController* Player)
{
	if (!Super::PlayerCanRestart_Implementation(Player))
	{
		return false;
	}

	// One life per match. A player who joins mid-match gets theirs then, unless the match is already ending.
	const AIronveilPlayerState* Participant = Player->GetPlayerState<AIronveilPlayerState>();
	return Participant && Participant->GetStatus() == EParticipantStatus::Waiting && !bMatchEndPending;
}

bool AIronveilGameMode::ShouldSpawnAtStartSpot(AController* Player)
{
	// The start spot cached at login predates spawn points created during BeginPlay; always choose fresh.
	return false;
}

AActor* AIronveilGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	const FName Tag = Cast<APlayerController>(Player) ? HumanSpawnTag : BotSpawnTag;

	TArray<APlayerStart*> TaggedStarts;
	TArray<APlayerStart*> FreeStarts;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		APlayerStart* Start = *It;
		if (Start->PlayerStartTag == Tag)
		{
			TaggedStarts.Add(Start);
			if (!UsedSpawnPoints.Contains(Start))
			{
				FreeStarts.Add(Start);
			}
		}
	}

	// Reuse a spawn of the right kind (a player rejoining mid-match) before falling back to any spawn in the map.
	const TArray<APlayerStart*>& Candidates = FreeStarts.Num() > 0 ? FreeStarts : TaggedStarts;
	if (Candidates.Num() > 0)
	{
		return Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	}
	return Super::ChoosePlayerStart_Implementation(Player);
}

void AIronveilGameMode::RestartPlayerAtPlayerStart(AController* NewPlayer, AActor* StartSpot)
{
	// Claimed only on an actual spawn: the engine also asks ChoosePlayerStart at login, which would otherwise use
	// up a mid-match joiner's spawn point before they spawn.
	if (StartSpot)
	{
		UsedSpawnPoints.AddUnique(StartSpot);
	}
	Super::RestartPlayerAtPlayerStart(NewPlayer, StartSpot);
}

int32 AIronveilGameMode::CountSpawnPoints(FName Tag) const
{
	int32 Count = 0;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		if (It->PlayerStartTag == Tag)
		{
			++Count;
		}
	}
	return Count;
}

void AIronveilGameMode::RestartPlayer(AController* NewPlayer)
{
	if (!NewPlayer)
	{
		return;
	}

	// Each life starts from the mode's loadout.
	if (UInventoryComponent* Inventory = NewPlayer->FindComponentByClass<UInventoryComponent>())
	{
		Inventory->Clear();
		Inventory->GrantItems(Cast<APlayerController>(NewPlayer) ? HumanLoadout : BotLoadout);
	}

	Super::RestartPlayer(NewPlayer);

	AIronveilCharacter* Character = NewPlayer->GetPawn<AIronveilCharacter>();
	AIronveilPlayerState* Participant = NewPlayer->GetPlayerState<AIronveilPlayerState>();
	if (!Character || !Participant)
	{
		UE_LOG(LogIronveil, Warning, TEXT("RestartPlayer: %s did not get an Ironveil character and player state."), *GetNameSafe(NewPlayer));
		return;
	}

	Participant->SetStatus(EParticipantStatus::Alive);
	Character->GetHealth()->OnDeath.AddUObject(this, &ThisClass::HandleParticipantDeath, TWeakObjectPtr<AController>(NewPlayer));
}

void AIronveilGameMode::SpawnBots()
{
	if (!BotControllerClass)
	{
		return;
	}

	const int32 AvailableSpawns = CountSpawnPoints(BotSpawnTag);
	const int32 BotsToSpawn = AvailableSpawns > 0 ? FMath::Min(BotCount, AvailableSpawns) : BotCount;

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.ObjectFlags |= RF_Transient;

	for (int32 Index = 0; Index < BotsToSpawn; ++Index)
	{
		AIronveilBotController* Bot = GetWorld()->SpawnActor<AIronveilBotController>(BotControllerClass, SpawnParameters);
		if (!Bot)
		{
			continue;
		}

		if (APlayerState* BotPlayerState = Bot->PlayerState)
		{
			BotPlayerState->SetPlayerName(FString::Printf(TEXT("Bot %d"), Index + 1));
		}
		RegisterParticipant(Bot, BotTeamId);
		RestartPlayer(Bot);
	}
}

void AIronveilGameMode::RegisterParticipant(AController* Participant, int32 TeamId)
{
	if (!Participant)
	{
		return;
	}

	Participants.AddUnique(Participant);
	if (AIronveilPlayerState* ParticipantState = Participant->GetPlayerState<AIronveilPlayerState>())
	{
		ParticipantState->ResetForMatch();
		ParticipantState->SetTeamId(TeamId);
	}
}

bool AIronveilGameMode::CanDamage(const FDamageSpec& Spec, const AActor* Target) const
{
	if (!IsMatchInProgress())
	{
		return false;
	}
	if (bFriendlyFire)
	{
		return true;
	}

	const AController* InstigatorController = Spec.Instigator.Get();
	const APawn* TargetPawn = Cast<APawn>(Target);
	// World damage, self damage and damage to non-participants (training targets) always apply.
	if (!InstigatorController || !TargetPawn || TargetPawn->GetController() == InstigatorController)
	{
		return true;
	}

	const int32 InstigatorTeam = AIronveilPlayerState::GetTeamIdOf(InstigatorController);
	return InstigatorTeam == INDEX_NONE || InstigatorTeam != AIronveilPlayerState::GetTeamIdOf(TargetPawn);
}

void AIronveilGameMode::HandleParticipantDeath(const FDamageResult& KillingBlow, TWeakObjectPtr<AController> Victim)
{
	AController* VictimController = Victim.Get();
	AIronveilPlayerState* VictimState = VictimController ? VictimController->GetPlayerState<AIronveilPlayerState>() : nullptr;
	if (!VictimState || !VictimState->IsAlive())
	{
		return;
	}

	AIronveilGameState* IronveilGameState = GetIronveilGameState();
	const int32 AliveBeforeElimination = IronveilGameState ? IronveilGameState->CountAliveParticipants() : 1;
	VictimState->SetStatus(EParticipantStatus::Eliminated);
	VictimState->SetPlacement(AliveBeforeElimination);

	const AController* EliminatorController = KillingBlow.Spec.Instigator.Get();
	AIronveilPlayerState* EliminatorState = EliminatorController ? EliminatorController->GetPlayerState<AIronveilPlayerState>() : nullptr;
	if (EliminatorState == VictimState)
	{
		EliminatorState = nullptr;
	}
	if (EliminatorState)
	{
		EliminatorState->AddKill();
	}

	if (IronveilGameState)
	{
		FEliminationReport Report;
		Report.Victim = VictimState;
		Report.Eliminator = EliminatorState;
		Report.bHeadshot = KillingBlow.IsHeadshot();
		IronveilGameState->ReportElimination(Report);
	}

	EvaluateMatchEnd();
}

void AIronveilGameMode::EvaluateMatchEnd()
{
	if (!IsMatchInProgress() || bMatchEndPending)
	{
		return;
	}

	TSet<int32> AliveTeams;
	bool bAnyHumanAlive = false;
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		const AIronveilPlayerState* ParticipantState = Controller ? Controller->GetPlayerState<AIronveilPlayerState>() : nullptr;
		if (ParticipantState && ParticipantState->IsAlive())
		{
			AliveTeams.Add(ParticipantState->GetTeamId());
			bAnyHumanAlive |= Controller->IsPlayerController();
		}
	}

	const bool bOneTeamLeft = AliveTeams.Num() <= 1;
	const bool bNoHumansLeft = bEndMatchWhenAllHumansEliminated && !bAnyHumanAlive;
	if (!bOneTeamLeft && !bNoHumansLeft)
	{
		return;
	}

	PendingWinningTeam = INDEX_NONE;
	if (AliveTeams.Num() == 1)
	{
		for (const int32 TeamId : AliveTeams)
		{
			PendingWinningTeam = TeamId;
		}
	}

	bMatchEndPending = true;
	GetWorldTimerManager().SetTimer(ResultsTimer, this, &ThisClass::FinishMatch, FMath::Max(ResultsDelay, 0.01f), false);
}

void AIronveilGameMode::FinishMatch()
{
	if (AIronveilGameState* IronveilGameState = GetIronveilGameState())
	{
		IronveilGameState->SetWinningTeam(PendingWinningTeam);
	}

	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		AIronveilPlayerState* ParticipantState = Controller ? Controller->GetPlayerState<AIronveilPlayerState>() : nullptr;
		if (ParticipantState && ParticipantState->IsAlive() && ParticipantState->GetTeamId() == PendingWinningTeam)
		{
			ParticipantState->SetPlacement(1);
		}
	}

	EndMatch();
}

void AIronveilGameMode::HandleMatchHasEnded()
{
	Super::HandleMatchHasEnded();

	// Nobody on a dedicated server presses Restart, so it starts the next match itself after the results.
	if (IsDedicatedServer() && ServerRestartDelay > 0.f)
	{
		UE_LOG(LogIronveil, Log, TEXT("Match over; restarting in %.0f s."), ServerRestartDelay);
		GetWorldTimerManager().SetTimer(ServerRestartTimer, this, &ThisClass::HandleServerRestart, ServerRestartDelay, false);
	}
}

void AIronveilGameMode::HandleServerRestart()
{
	RestartGame();
}

void AIronveilGameMode::LogServerStatus()
{
	const AIronveilGameState* IronveilGameState = GetIronveilGameState();
	int32 HumansAlive = 0;
	int32 BotsAlive = 0;
	float PingSum = 0.f;
	int32 PingCount = 0;
	if (IronveilGameState)
	{
		for (const APlayerState* PlayerState : IronveilGameState->PlayerArray)
		{
			const AIronveilPlayerState* Participant = Cast<AIronveilPlayerState>(PlayerState);
			if (!Participant)
			{
				continue;
			}
			if (Participant->IsABot())
			{
				BotsAlive += Participant->IsAlive() ? 1 : 0;
				continue;
			}
			HumansAlive += Participant->IsAlive() ? 1 : 0;
			PingSum += Participant->GetPingInMilliseconds();
			++PingCount;
		}
	}

	UE_LOG(LogIronveil, Log, TEXT("Server status: %s, %d connected, %d humans and %d bots alive, frame %.1f ms average / %.1f ms worst, ping %.0f ms average."),
		*GetMatchState().ToString(), GetNumPlayers(), HumansAlive, BotsAlive,
		FrameCount > 0 ? FrameSecondsSum / FrameCount * 1000.0 : 0.0, FrameSecondsMax * 1000.f,
		PingCount > 0 ? PingSum / PingCount : 0.f);

	FrameSecondsSum = 0.0;
	FrameSecondsMax = 0.f;
	FrameCount = 0;
}

void AIronveilGameMode::RequestRestart(AController* Requester)
{
	// Standalone restarts through the local client travel the engine uses for its "RestartLevel" command, which
	// also works in Play-in-Editor. Networked games use the server travel every connected client follows.
	if (GetNetMode() == NM_Standalone)
	{
		if (APlayerController* PlayerController = Cast<APlayerController>(Requester))
		{
			PlayerController->RestartLevel();
			return;
		}
	}
	RestartGame();
}
