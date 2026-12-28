#include "GameModes/IronveilGameMode.h"

#include "AI/IronveilBotController.h"
#include "Characters/IronveilCharacter.h"
#include "Combat/ArmorComponent.h"
#include "Combat/DamageTypes.h"
#include "Combat/HealthComponent.h"
#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerStart.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Items/BackpackDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/LootBox.h"
#include "Items/ThrowableDefinition.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilGrenade.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Player/IronveilPlayerController.h"
#include "Player/IronveilPlayerState.h"
#include "TimerManager.h"
#include "UI/IronveilHUD.h"

namespace
{
	/** The camera's move from one inspected player to the next. */
	constexpr float SpectateBlendSeconds = 0.45f;

	/** Teams mode always plays two sides. */
	constexpr int32 TeamCount = 2;

	/** Lets a joining client finish loading before its view is moved onto someone else. */
	constexpr float LateJoinSpectateDelay = 1.f;

	/** What a player starts with, and the most rounds of a kind a dead bot's box holds. */
	constexpr int32 StartingRifleRounds = 120;
	/** So many that a bot, who picks nothing up, never runs dry. */
	constexpr int32 BotRifleRounds = 600;

	/** Server: the weapon, the kind of damage and the distance behind a blow, while its causer and its dealer are still there. */
	void FillEliminationDetail(FEliminationReport& Report, const FDamageResult& Blow)
	{
		Report.DamageType = Blow.Spec.DamageType;
		const AActor* Causer = Blow.Spec.DamageCauser.Get();
		if (const AIronveilWeapon* Gun = Cast<AIronveilWeapon>(Causer))
		{
			Report.Weapon = Gun->GetDefinitionClass();
		}
		else if (const AIronveilGrenade* Grenade = Cast<AIronveilGrenade>(Causer))
		{
			Report.Weapon = Grenade->GetDefinitionClass();
		}

		// From where the dealer stands, not where the blow landed: a grenade's thrower, not its blast.
		const AController* Dealer = Blow.Spec.Instigator.Get();
		const APawn* From = Dealer ? Dealer->GetPawn() : nullptr;
		const AActor* VictimBody = Blow.Target.Get();
		if (From && VictimBody && From != VictimBody)
		{
			const int32 Metres = FMath::RoundToInt(FVector::Dist(From->GetActorLocation(), VictimBody->GetActorLocation()) / 100.0);
			Report.DistanceMetres = static_cast<int16>(FMath::Clamp(Metres, 0, static_cast<int32>(MAX_int16)));
		}
	}

	/** "Kestrel09 by Operator with Assault Rifle at 86 m": the log lines the death card is checked against. */
	FString DescribeEliminationForLog(const FEliminationReport& Report)
	{
		const UItemDefinition* Weapon = Report.Weapon ? Report.Weapon.GetDefaultObject() : nullptr;
		return FString::Printf(TEXT("%s by %s with %s at %d m"),
			Report.Victim ? *Report.Victim->GetPlayerName() : TEXT("?"),
			Report.Eliminator ? *Report.Eliminator->GetPlayerName() : TEXT("nobody"),
			Weapon ? *Weapon->DisplayName.ToString() : *Report.DamageType.ToString(),
			Report.DistanceMetres);
	}

	/**
	 * Bots' callsigns, dealt out in a random order each match: the kill feed and scoreboard read like a lobby of players
	 * rather than "Bot 1" to "Bot 15" (their ping cell shows a dash: they have none to show).
	 */
	const TCHAR* const BotCallsigns[] = {
		TEXT("Kestrel09"), TEXT("IronMoth"), TEXT("QuietRiver"), TEXT("Halcyon7"), TEXT("BrakeLine"),
		TEXT("SableFox"), TEXT("Nightjar"), TEXT("ColdBrew"), TEXT("Static_Ox"), TEXT("Tarmac"),
		TEXT("LowTide"), TEXT("Fennec22"), TEXT("OakAndAsh"), TEXT("Zero_Mile"), TEXT("RustBucket"),
		TEXT("Paper_Crane"), TEXT("Driftwood"), TEXT("MudLark"), TEXT("Sixgill"), TEXT("BlueFuse"),
	};

	/** The callsigns in a fresh random order; a name repeats (with a number) only past the end of the list. */
	TArray<FString> DealBotCallsigns(int32 Count)
	{
		TArray<int32> Order;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(BotCallsigns); ++Index)
		{
			Order.Add(Index);
		}
		for (int32 Index = Order.Num() - 1; Index > 0; --Index)
		{
			Order.Swap(Index, FMath::RandRange(0, Index));
		}
		TArray<FString> Names;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 Round = Index / Order.Num();
			const FString Base = BotCallsigns[Order[Index % Order.Num()]];
			Names.Add(Round == 0 ? Base : FString::Printf(TEXT("%s%d"), *Base, Round + 1));
		}
		return Names;
	}
}

FItemGrant AIronveilGameMode::MakeGrant(TSubclassOf<UItemDefinition> Item, int32 Count)
{
	FItemGrant Grant;
	Grant.Item = Item;
	Grant.Count = Count;
	return Grant;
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

	TeamSpawnTags = { TEXT("TeamA"), TEXT("TeamB") };

	HumanLoadout.Add(MakeGrant(UWeaponDef_AssaultRifle::StaticClass(), 1));
	HumanLoadout.Add(MakeGrant(UAmmoDef_Rifle::StaticClass(), StartingRifleRounds));
	HumanLoadout.Add(MakeGrant(UWeaponDef_Pistol::StaticClass(), 1));
	HumanLoadout.Add(MakeGrant(UAmmoDef_Pistol::StaticClass(), 48));
	HumanLoadout.Add(MakeGrant(UThrowableDef_FragGrenade::StaticClass(), 2));

	// Bots keep to the rifle until they can switch weapons and use items (Phase 4 Part C).
	BotLoadout.Add(MakeGrant(UWeaponDef_AssaultRifle::StaticClass(), 1));
	BotLoadout.Add(MakeGrant(UAmmoDef_Rifle::StaticClass(), BotRifleRounds));
}

AIronveilGameState* AIronveilGameMode::GetIronveilGameState() const
{
	return GetGameState<AIronveilGameState>();
}

void AIronveilGameMode::PostLogin(APlayerController* NewPlayer)
{
	// Registered before Super so the participant already has a team when HandleStartingNewPlayer runs. In the team
	// modes, someone arriving after the first spawns sits this match out and spectates.
	const bool bLateJoin = IsLateJoin();
	if (!bLateJoin)
	{
		RegisterParticipant(NewPlayer, ChooseTeam(/*bHuman*/ true));
	}
	Super::PostLogin(NewPlayer);

	if (GetNetMode() != NM_Standalone)
	{
		UE_LOG(LogIronveil, Log, TEXT("Player joined: %s (%d connected)%s."),
			NewPlayer->PlayerState ? *NewPlayer->PlayerState->GetPlayerName() : TEXT("unknown"), GetNumPlayers(),
			bLateJoin ? TEXT(", spectating until the next match") : TEXT(""));
	}

	if (bLateJoin)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, WeakPlayer = TWeakObjectPtr<APlayerController>(NewPlayer)]()
		{
			if (APlayerController* Player = WeakPlayer.Get())
			{
				BeginSpectating(Player);
			}
		}), LateJoinSpectateDelay, false);
	}

	UpdatePlannedBotCount();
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
	UpdatePlannedBotCount();
	EvaluateMatchEnd();
	// The leaver's pawn is already gone, so anyone watching it needs someone else.
	RefreshWatchers();
}

void AIronveilGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	const FString ModeOption = UGameplayStatics::ParseOption(Options, TEXT("Mode"));
	if (!ModeOption.IsEmpty() && !IronveilTeamMode::TryParse(ModeOption, TeamMode))
	{
		UE_LOG(LogIronveil, Warning, TEXT("Unknown ?Mode=%s (expected Coop, Teams or FFA); playing %s."), *ModeOption, IronveilTeamMode::ToString(TeamMode));
	}

	BotCount = FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("Bots"), BotCount), 0);
	if (UGameplayStatics::HasOption(Options, TEXT("BotSkill")))
	{
		BotSkill = FMath::Clamp(FCString::Atof(*UGameplayStatics::ParseOption(Options, TEXT("BotSkill"))), 0.f, 1.f);
	}
	MatchSize = FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("MatchSize"), MatchSize), 0);
	MinPlayersToStart = FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("MinPlayers"), MinPlayersToStart), 1);
	LobbyDuration = static_cast<float>(FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("LobbyTime"), FMath::RoundToInt(LobbyDuration)), 0));

	TimeLimit = TeamMode == EIronveilTeamMode::Coop ? 0.f : DefaultTimeLimit;
	if (UGameplayStatics::HasOption(Options, TEXT("TimeLimit")))
	{
		TimeLimit = static_cast<float>(FMath::Max(UGameplayStatics::GetIntOption(Options, TEXT("TimeLimit"), 0), 0));
	}

	if (UGameplayStatics::HasOption(Options, TEXT("FriendlyFire")))
	{
		// "?FriendlyFire" alone turns it on; "?FriendlyFire=0" turns it off.
		bFriendlyFire = UGameplayStatics::GetIntOption(Options, TEXT("FriendlyFire"), 1) != 0;
	}

	if (TeamMode != EIronveilTeamMode::Coop)
	{
		bEndMatchWhenAllHumansEliminated = false;
	}
}

void AIronveilGameMode::InitGameState()
{
	Super::InitGameState();

	if (AIronveilGameState* IronveilGameState = GetIronveilGameState())
	{
		IronveilGameState->SetTeamMode(TeamMode);
		IronveilGameState->SetFriendlyFire(bFriendlyFire);
	}
}

void AIronveilGameMode::BeginPlay()
{
	Super::BeginPlay();
	GetWorldTimerManager().SetTimer(TeamStatusTimer, this, &ThisClass::SendTeamStatus, 1.f, true);

	if (IsDedicatedServer())
	{
		UE_LOG(LogIronveil, Log, TEXT("Dedicated server ready: %s, %s (skill %.2f), starts with %d player(s), lobby %.0f s, time limit %.0f s, friendly fire %s."),
			IronveilTeamMode::ToString(TeamMode),
			*(MatchSize > 0 ? FString::Printf(TEXT("bots fill to %d"), MatchSize) : FString::Printf(TEXT("%d bots"), BotCount)),
			BotSkill, MinPlayersToStart, LobbyDuration, TimeLimit, bFriendlyFire ? TEXT("on") : TEXT("off"));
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
	// Super begins play for the map, which places the spawn points the planned bot count depends on.
	Super::HandleMatchIsWaitingToStart();
	UpdatePlannedBotCount();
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

	// A dedicated server keeps its lobby open a while so others can still join; elsewhere the host is the match.
	const float Lobby = IsDedicatedServer() ? LobbyDuration : 0.f;
	if (IronveilGameState)
	{
		const double Now = IronveilGameState->GetServerWorldTimeSeconds();
		IronveilGameState->SetLobbyEndTime(Lobby > 0.f ? Now + Lobby : 0.0);
		IronveilGameState->SetPreMatchEndTime(Now + Lobby + PreMatchDuration);
	}
	if (Lobby > 0.f)
	{
		UE_LOG(LogIronveil, Log, TEXT("Lobby open: the match starts in %.0f s with %d player(s) so far."), Lobby + PreMatchDuration, GetNumPlayers());
	}
	GetWorldTimerManager().SetTimer(PreMatchTimer, this, &ThisClass::HandlePreMatchFinished, FMath::Max(Lobby + PreMatchDuration, 0.01f), false);
}

void AIronveilGameMode::HandlePreMatchFinished()
{
	StartMatch();
}

void AIronveilGameMode::HandleMatchHasStarted()
{
	UsedSpawnPoints.Reset();
	KnockReports.Reset();

	// Super restarts every human player that PlayerCanRestart allows.
	Super::HandleMatchHasStarted();
	SpawnBots();
	bInitialSpawnsDone = true;
	StartTimeLimit();

	if (GetNetMode() != NM_Standalone)
	{
		const int32 Humans = CountRegisteredHumans();
		UE_LOG(LogIronveil, Log, TEXT("Match started: %s, %d participants (%d humans, %d bots)."),
			IronveilTeamMode::ToString(TeamMode), Participants.Num(), Humans, Participants.Num() - Humans);
	}
}

void AIronveilGameMode::StartTimeLimit()
{
	if (TimeLimit <= 0.f)
	{
		return;
	}
	if (AIronveilGameState* IronveilGameState = GetIronveilGameState())
	{
		IronveilGameState->SetMatchEndTime(IronveilGameState->GetServerWorldTimeSeconds() + TimeLimit);
	}
	GetWorldTimerManager().SetTimer(TimeLimitTimer, this, &ThisClass::HandleTimeLimitReached, TimeLimit, false);
}

bool AIronveilGameMode::PlayerCanRestart_Implementation(APlayerController* Player)
{
	if (!Super::PlayerCanRestart_Implementation(Player))
	{
		return false;
	}

	// One life per match. A co-op player who joins mid-match gets theirs then, unless the match is already ending;
	// a team-mode late joiner has no team this match (see PostLogin).
	const AIronveilPlayerState* Participant = Player->GetPlayerState<AIronveilPlayerState>();
	return Participant && Participant->GetStatus() == EParticipantStatus::Waiting && Participant->GetTeamId() != INDEX_NONE && !bMatchEndPending;
}

bool AIronveilGameMode::ShouldSpawnAtStartSpot(AController* Player)
{
	// The start spot cached at login predates spawn points created during BeginPlay; always choose fresh.
	return false;
}

AActor* AIronveilGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	const FName Tag = GetSpawnTag(Player);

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

bool AIronveilGameMode::IsLateJoin() const
{
	return TeamMode != EIronveilTeamMode::Coop && bInitialSpawnsDone;
}

int32 AIronveilGameMode::ChooseTeam(bool bHuman)
{
	switch (TeamMode)
	{
	case EIronveilTeamMode::Teams:
	{
		// Humans are spread first, so players are never all on one side; bots then even out the numbers.
		int32 Humans[TeamCount] = {};
		int32 Members[TeamCount] = {};
		for (const TWeakObjectPtr<AController>& Participant : Participants)
		{
			const AController* Controller = Participant.Get();
			const int32 TeamId = AIronveilPlayerState::GetTeamIdOf(Controller);
			if (Controller && TeamId >= 0 && TeamId < TeamCount)
			{
				++Members[TeamId];
				Humans[TeamId] += Controller->IsPlayerController() ? 1 : 0;
			}
		}

		int32 Best = 0;
		for (int32 TeamId = 1; TeamId < TeamCount; ++TeamId)
		{
			const bool bFewerMembers = Members[TeamId] < Members[Best];
			const bool bBetterForHuman = Humans[TeamId] < Humans[Best] || (Humans[TeamId] == Humans[Best] && bFewerMembers);
			if (bHuman ? bBetterForHuman : bFewerMembers)
			{
				Best = TeamId;
			}
		}
		return Best;
	}
	case EIronveilTeamMode::FreeForAll:
		return NextFreeForAllTeamId++;
	default:
		return bHuman ? HumanTeamId : BotTeamId;
	}
}

FName AIronveilGameMode::GetSpawnTag(const AController* Player) const
{
	switch (TeamMode)
	{
	case EIronveilTeamMode::Teams:
	{
		const int32 TeamId = AIronveilPlayerState::GetTeamIdOf(Player);
		return TeamSpawnTags.IsValidIndex(TeamId) ? TeamSpawnTags[TeamId] : NAME_None;
	}
	case EIronveilTeamMode::FreeForAll:
		return FreeForAllSpawnTag;
	default:
		return Cast<APlayerController>(Player) ? HumanSpawnTag : BotSpawnTag;
	}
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

int32 AIronveilGameMode::CountRegisteredHumans() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		Count += Controller && Controller->IsPlayerController() ? 1 : 0;
	}
	return Count;
}

int32 AIronveilGameMode::CalculateBotCount() const
{
	const int32 Humans = CountRegisteredHumans();
	const int32 Wanted = MatchSize > 0 ? FMath::Max(MatchSize - Humans, 0) : BotCount;
	if (!NeedsSpawnPoints())
	{
		return Wanted;
	}

	// Co-op bots have spawns of their own; in the other modes humans and bots share the mode's spawns.
	int32 Spawns = 0;
	switch (TeamMode)
	{
	case EIronveilTeamMode::Teams:
		for (const FName& Tag : TeamSpawnTags)
		{
			Spawns += CountSpawnPoints(Tag);
		}
		break;
	case EIronveilTeamMode::FreeForAll:
		Spawns = CountSpawnPoints(FreeForAllSpawnTag);
		break;
	default:
		Spawns = CountSpawnPoints(BotSpawnTag);
		break;
	}

	// A map without spawns of the right kind places everyone anywhere (ChoosePlayerStart), so there is no limit.
	if (Spawns <= 0)
	{
		return Wanted;
	}
	const int32 FreeSpawns = TeamMode == EIronveilTeamMode::Coop ? Spawns : FMath::Max(Spawns - Humans, 0);
	return FMath::Min(Wanted, FreeSpawns);
}

void AIronveilGameMode::UpdatePlannedBotCount()
{
	AIronveilGameState* IronveilGameState = GetIronveilGameState();
	if (IronveilGameState && (GetMatchState() == MatchState::EnteringMap || GetMatchState() == MatchState::WaitingToStart))
	{
		IronveilGameState->SetPlannedBotCount(CalculateBotCount());
	}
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
	Character->GetHealth()->OnKnockedDownChanged.AddUObject(this, &ThisClass::HandleKnockedDownChanged, TWeakObjectPtr<AIronveilPlayerState>(Participant));
}

void AIronveilGameMode::SpawnBots()
{
	if (!BotControllerClass)
	{
		return;
	}

	const int32 BotsToSpawn = CalculateBotCount();
	const TArray<FString> BotNames = DealBotCallsigns(BotsToSpawn);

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
			BotPlayerState->SetPlayerName(BotNames[Index]);
			// The engine numbers only people; whatever sets one body apart from the next goes by the number.
			BotPlayerState->SetPlayerId(GameSession->GetNextPlayerID());
		}
		Bot->SetSkill(BotSkill);
		RegisterParticipant(Bot, ChooseTeam(/*bHuman*/ false));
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
	// Explosions and fire hurt everyone in reach, the thrower and their team included; only bullets respect the teams.
	if (bFriendlyFire || Spec.DamageType.MatchesTag(IronveilTags::Damage_Type_Explosive) || Spec.DamageType.MatchesTag(IronveilTags::Damage_Type_Fire))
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
	if (InstigatorTeam == INDEX_NONE || InstigatorTeam != AIronveilPlayerState::GetTeamIdOf(TargetPawn))
	{
		return true;
	}
	UE_LOG(LogIronveil, VeryVerbose, TEXT("Friendly fire blocked: %s hit teammate %s (team %d)."), *GetNameSafe(InstigatorController), *GetNameSafe(TargetPawn), InstigatorTeam);
	return false;
}

float AIronveilGameMode::ScaleDamage(const FDamageSpec& Spec, const AActor* Target) const
{
	const AController* InstigatorController = Spec.Instigator.Get();
	const APawn* TargetPawn = Cast<APawn>(Target);
	const bool bBotHitsHuman = InstigatorController && !InstigatorController->IsPlayerController() && TargetPawn && TargetPawn->IsPlayerControlled();
	return bBotHitsHuman ? Spec.Amount * GetDefault<UIronveilSettings>()->BotPressure.DamageToHumansScale : Spec.Amount;
}

bool AIronveilGameMode::ShouldKnockDown(const AActor* Target) const
{
	const APawn* TargetPawn = Cast<APawn>(Target);
	const int32 TeamId = AIronveilPlayerState::GetTeamIdOf(TargetPawn);
	if (!IsMatchInProgress() || TeamId == INDEX_NONE)
	{
		return false;
	}
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		const AIronveilCharacter* Mate = Controller ? Cast<AIronveilCharacter>(Controller->GetPawn()) : nullptr;
		if (Mate && Mate != TargetPawn && Mate->IsAlive() && !Mate->IsKnockedDown() && AIronveilPlayerState::GetTeamIdOf(Controller) == TeamId)
		{
			return true;
		}
	}
	return false;
}

void AIronveilGameMode::HandleKnockdown(const FDamageResult& Result, const AActor* Target)
{
	const APawn* TargetPawn = Cast<APawn>(Target);
	AIronveilPlayerState* VictimState = TargetPawn ? TargetPawn->GetPlayerState<AIronveilPlayerState>() : nullptr;
	const AController* KnockerController = Result.Spec.Instigator.Get();
	AIronveilPlayerState* KnockerState = KnockerController ? KnockerController->GetPlayerState<AIronveilPlayerState>() : nullptr;
	if (AIronveilGameState* IronveilGameState = GetIronveilGameState(); IronveilGameState && VictimState)
	{
		FEliminationReport Report;
		Report.Victim = VictimState;
		Report.Eliminator = KnockerState != VictimState ? KnockerState : nullptr;
		Report.bHeadshot = Result.IsHeadshot();
		Report.bKnockdown = true;
		FillEliminationDetail(Report, Result);
		KnockReports.Add(VictimState, Report);
		UE_LOG(LogIronveil, Log, TEXT("Knockdown: %s."), *DescribeEliminationForLog(Report));
		IronveilGameState->ReportElimination(Report);
	}
}

void AIronveilGameMode::HandleKnockedDownChanged(UHealthComponent* Health, bool bKnockedDown, TWeakObjectPtr<AIronveilPlayerState> Participant)
{
	// Dying ends the knock-down too, but UHealthComponent::Kill marks the death first, and HandleParticipantDeath still
	// needs the knock then: only a revive drops it here.
	if (!bKnockedDown && Health && Health->IsAlive())
	{
		KnockReports.Remove(Participant.Get());
	}
}

void AIronveilGameMode::SendTeamStatus()
{
	for (const TWeakObjectPtr<AController>& Receiver : Participants)
	{
		AIronveilPlayerController* Human = Cast<AIronveilPlayerController>(Receiver.Get());
		const int32 Team = AIronveilPlayerState::GetTeamIdOf(Human);
		if (!Human || Team == INDEX_NONE)
		{
			continue;
		}
		TArray<FTeammateStatus> Statuses;
		for (const TWeakObjectPtr<AController>& Participant : Participants)
		{
			const AController* Mate = Participant.Get();
			if (!Mate || Mate == Human || AIronveilPlayerState::GetTeamIdOf(Mate) != Team)
			{
				continue;
			}
			FTeammateStatus& Status = Statuses.AddDefaulted_GetRef();
			Status.Member = Mate->PlayerState;
			const UInventoryComponent* Inventory = Mate->FindComponentByClass<UInventoryComponent>();
			const AIronveilCharacter* Body = Cast<AIronveilCharacter>(Mate->GetPawn());
			const AIronveilWeapon* Weapon = Body && Body->GetEquipment() ? Body->GetEquipment()->GetActiveWeapon() : nullptr;
			if (Weapon)
			{
				Status.MagazineAmmo = Weapon->GetMagazineAmmo();
				Status.ReserveAmmo = Body->GetEquipment()->GetReserveAmmo(Weapon->GetDefinition() ? Weapon->GetDefinition()->AmmoType : nullptr);
			}
			if (Inventory)
			{
				Status.BagLevel = Inventory->GetBagLevel();
				for (const FInventoryEntry& Entry : Inventory->GetEntries())
				{
					if (Entry.Item && Entry.Item->IsChildOf(UHealingDefinition::StaticClass()))
					{
						Status.HealingItems += Entry.Count;
					}
					else if (Entry.Item && Entry.Item->IsChildOf(UThrowableDefinition::StaticClass()))
					{
						Status.Throwables += Entry.Count;
					}
				}
			}
		}
		if (Statuses.Num() > 0)
		{
			Human->ClientTeamStatus(Statuses);
		}
	}
}

void AIronveilGameMode::FinishTeamIfNoneStanding(int32 TeamId)
{
	if (TeamId == INDEX_NONE)
	{
		return;
	}
	TArray<AIronveilCharacter*> Knocked;
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		AIronveilCharacter* Member = Controller ? Cast<AIronveilCharacter>(Controller->GetPawn()) : nullptr;
		if (!Member || !Member->IsAlive() || AIronveilPlayerState::GetTeamIdOf(Controller) != TeamId)
		{
			continue;
		}
		if (!Member->IsKnockedDown())
		{
			// Somebody is still standing: the knocked-down ones can still be revived.
			return;
		}
		Knocked.Add(Member);
	}
	for (AIronveilCharacter* Member : Knocked)
	{
		UE_LOG(LogIronveil, Log, TEXT("%s's team has nobody standing: eliminated."), *GetNameSafe(Member));
		Member->GetHealth()->FinishKnockedDown();
	}
}

void AIronveilGameMode::DropLootBox(AController& Victim)
{
	UInventoryComponent* Inventory = Victim.FindComponentByClass<UInventoryComponent>();
	const APawn* Body = Victim.GetPawn();
	if (!Inventory || !Body)
	{
		return;
	}
	TArray<FItemGrant> Contents;
	// The helmet and vest worn go in too, with what is left of them.
	const AIronveilCharacter* Character = Cast<AIronveilCharacter>(Body);
	if (UArmorComponent* Armor = Character ? Character->GetArmor() : nullptr)
	{
		for (const FWornArmor& Piece : Armor->RemoveAll())
		{
			FItemGrant& Grant = Contents.AddDefaulted_GetRef();
			Grant.Item = Piece.Item;
			Grant.Count = 1;
			Grant.Durability = Piece.Durability;
		}
	}
	const bool bBot = !Cast<APlayerController>(&Victim);
	for (const FInventoryEntry& Entry : Inventory->GetEntries())
	{
		if (Entry.Item && Entry.Count > 0)
		{
			FItemGrant& Grant = Contents.AddDefaulted_GetRef();
			Grant.Item = Entry.Item;
			// A bot's endless supply is no loot: its box would fill a bag several times over.
			Grant.Count = bBot && Entry.Item->IsChildOf<UAmmoDefinition>() ? FMath::Min(Entry.Count, StartingRifleRounds) : Entry.Count;
		}
	}
	if (const TSubclassOf<UBackpackDefinition> Bag = Inventory->GetBag())
	{
		FItemGrant& Grant = Contents.AddDefaulted_GetRef();
		Grant.Item = Bag;
		Grant.Count = 1;
	}
	if (Contents.Num() > 0)
	{
		// Beside the way the body falls, which is the one it faced and not the one its player looked.
		const float Faced = Character ? Character->GetBodyFacing().GetYaw() : Body->GetActorRotation().Yaw;
		AIronveilLootBox::SpawnAt(GetWorld(), Body->GetActorLocation(), Faced, Contents, Victim.GetPlayerState<APlayerState>());
		Inventory->Clear();
	}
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
	// Co-op and free-for-all rank people by when they fell; teams are ranked as a whole when the match ends.
	if (TeamMode != EIronveilTeamMode::Teams)
	{
		VictimState->SetPlacement(AliveBeforeElimination);
	}

	const AController* EliminatorController = KillingBlow.Spec.Instigator.Get();
	AIronveilPlayerState* EliminatorState = EliminatorController ? EliminatorController->GetPlayerState<AIronveilPlayerState>() : nullptr;

	FEliminationReport Report;
	Report.Victim = VictimState;
	Report.Eliminator = EliminatorState != VictimState ? EliminatorState : nullptr;
	Report.bHeadshot = KillingBlow.IsHeadshot();
	FillEliminationDetail(Report, KillingBlow);
	// A bleed-out, the team falling, or the knocker finishing the job is the knock's elimination, with its weapon and
	// distance. Anyone else's finishing blow takes the credit, as it always has.
	FEliminationReport Knock;
	if (KnockReports.RemoveAndCopyValue(VictimState, Knock) && (!Report.Eliminator || Report.Eliminator == Knock.Eliminator))
	{
		Knock.bKnockdown = false;
		Report = Knock;
	}
	// The credit follows the name the feed shows.
	if (Report.Eliminator)
	{
		Report.Eliminator->AddKill();
	}
	UE_LOG(LogIronveil, Log, TEXT("Elimination: %s."), *DescribeEliminationForLog(Report));
	if (IronveilGameState)
	{
		IronveilGameState->ReportElimination(Report);
	}

	DropLootBox(*VictimController);
	// The fallen's knocked-down teammates go too if nobody of their team is left standing.
	FinishTeamIfNoneStanding(VictimState->GetTeamId());
	EvaluateMatchEnd();
	ScheduleSpectatorUpdates(VictimController);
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
	if (AIronveilGameState* IronveilGameState = GetIronveilGameState())
	{
		IronveilGameState->SetDecided();
	}
	GetWorldTimerManager().SetTimer(ResultsTimer, this, &ThisClass::FinishMatch, FMath::Max(ResultsDelay, 0.01f), false);
}

void AIronveilGameMode::HandleTimeLimitReached()
{
	if (!IsMatchInProgress() || bMatchEndPending)
	{
		return;
	}

	PendingWinningTeam = FindLeadingTeam();
	bMatchEndPending = true;
	UE_LOG(LogIronveil, Log, TEXT("Time limit reached: %s."),
		PendingWinningTeam == INDEX_NONE ? TEXT("a draw") : *FString::Printf(TEXT("team %d wins"), PendingWinningTeam));

	// The winner is already decided, so the results follow at once: during the usual pause a kill could change it.
	FinishMatch();
}

int32 AIronveilGameMode::FindLeadingTeam() const
{
	struct FSideScore
	{
		int32 Alive = 0;
		int32 Eliminations = 0;
	};
	TMap<int32, FSideScore> Sides;
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		const AIronveilPlayerState* ParticipantState = Controller ? Controller->GetPlayerState<AIronveilPlayerState>() : nullptr;
		if (ParticipantState)
		{
			FSideScore& Side = Sides.FindOrAdd(ParticipantState->GetTeamId());
			Side.Alive += ParticipantState->IsAlive() ? 1 : 0;
			Side.Eliminations += ParticipantState->GetKills();
		}
	}

	int32 Leader = INDEX_NONE;
	FSideScore Best;
	bool bTied = false;
	for (const TPair<int32, FSideScore>& Side : Sides)
	{
		if (Side.Value.Alive == 0)
		{
			continue;
		}
		const int32 Difference = Side.Value.Alive != Best.Alive ? Side.Value.Alive - Best.Alive : Side.Value.Eliminations - Best.Eliminations;
		if (Leader == INDEX_NONE || Difference > 0)
		{
			Leader = Side.Key;
			Best = Side.Value;
			bTied = false;
		}
		else if (Difference == 0)
		{
			bTied = true;
		}
	}
	return bTied ? INDEX_NONE : Leader;
}

void AIronveilGameMode::FinishMatch()
{
	GetWorldTimerManager().ClearTimer(TimeLimitTimer);
	if (AIronveilGameState* IronveilGameState = GetIronveilGameState())
	{
		IronveilGameState->SetWinningTeam(PendingWinningTeam);
	}
	AssignFinalPlacements();
	EndMatch();
}

void AIronveilGameMode::AssignFinalPlacements()
{
	TArray<AIronveilPlayerState*> Survivors;
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		AIronveilPlayerState* ParticipantState = Controller ? Controller->GetPlayerState<AIronveilPlayerState>() : nullptr;
		if (!ParticipantState)
		{
			continue;
		}

		if (TeamMode == EIronveilTeamMode::Teams)
		{
			// Teams are ranked as a whole: the winners first, everyone else second. A draw ranks nobody.
			const bool bWon = ParticipantState->GetTeamId() == PendingWinningTeam;
			ParticipantState->SetPlacement(PendingWinningTeam == INDEX_NONE ? 0 : (bWon ? 1 : 2));
		}
		else if (ParticipantState->IsAlive())
		{
			Survivors.Add(ParticipantState);
		}
	}

	if (TeamMode == EIronveilTeamMode::FreeForAll)
	{
		// The eliminated already hold the place they fell at. Survivors (after a time-limit finish) take the places
		// above them: the winner first, then by eliminations.
		const int32 WinningTeam = PendingWinningTeam;
		Survivors.StableSort([WinningTeam](const AIronveilPlayerState& A, const AIronveilPlayerState& B)
		{
			const bool bAWon = A.GetTeamId() == WinningTeam;
			const bool bBWon = B.GetTeamId() == WinningTeam;
			return bAWon != bBWon ? bAWon : A.GetKills() > B.GetKills();
		});
		for (int32 Index = 0; Index < Survivors.Num(); ++Index)
		{
			Survivors[Index]->SetPlacement(Index + 1);
		}
	}
	else if (TeamMode == EIronveilTeamMode::Coop)
	{
		for (AIronveilPlayerState* Survivor : Survivors)
		{
			if (Survivor->GetTeamId() == PendingWinningTeam)
			{
				Survivor->SetPlacement(1);
			}
		}
	}
}

bool AIronveilGameMode::CanSpectate(const APlayerController* Player) const
{
	if (!Player || !IsMatchInProgress())
	{
		return false;
	}
	const AIronveilCharacter* OwnCharacter = Player->GetPawn<AIronveilCharacter>();
	return !OwnCharacter || !OwnCharacter->IsAlive();
}

void AIronveilGameMode::BeginSpectating(APlayerController* Player)
{
	// The same as pressing "next" while looking at your own body: the first living participant in order.
	CycleSpectator(Player, 1);
}

void AIronveilGameMode::CycleSpectator(APlayerController* Spectator, int32 Direction)
{
	if (!CanSpectate(Spectator))
	{
		return;
	}
	if (APawn* Target = FindSpectateTarget(Spectator, Spectator->GetViewTarget(), Direction >= 0 ? 1 : -1))
	{
		// A short blend carries the camera from one player to the next instead of cutting.
		FViewTargetTransitionParams Blend;
		Blend.BlendTime = SpectateBlendSeconds;
		Blend.BlendFunction = VTBlend_EaseInOut;
		Blend.BlendExp = 2.f;
		Spectator->SetViewTarget(Target, Blend);
		UE_LOG(LogIronveil, Verbose, TEXT("Spectating: %s now watches %s."),
			Spectator->PlayerState ? *Spectator->PlayerState->GetPlayerName() : TEXT("unknown"),
			Target->GetPlayerState() ? *Target->GetPlayerState()->GetPlayerName() : *Target->GetName());
	}
}

APawn* AIronveilGameMode::FindSpectateTarget(const APlayerController* Spectator, const AActor* Current, int32 Direction) const
{
	const int32 SpectatorTeam = AIronveilPlayerState::GetTeamIdOf(Spectator);
	TArray<APawn*> Teammates;
	TArray<APawn*> Everyone;
	for (const TWeakObjectPtr<AController>& Participant : Participants)
	{
		const AController* Controller = Participant.Get();
		if (!Controller || Controller == Spectator)
		{
			continue;
		}
		const AIronveilPlayerState* ParticipantState = Controller->GetPlayerState<AIronveilPlayerState>();
		APawn* Pawn = Controller->GetPawn();
		if (!ParticipantState || !ParticipantState->IsAlive() || !IsValid(Pawn))
		{
			continue;
		}
		Everyone.Add(Pawn);
		if (SpectatorTeam != INDEX_NONE && ParticipantState->GetTeamId() == SpectatorTeam)
		{
			Teammates.Add(Pawn);
		}
	}

	// In player order, which every client can rebuild from the player states, so the HUD's "2 / 4" matches.
	auto ByPlayerId = [](const APawn& A, const APawn& B)
	{
		const APlayerState* StateA = A.GetPlayerState();
		const APlayerState* StateB = B.GetPlayerState();
		return (StateA ? StateA->GetPlayerId() : 0) < (StateB ? StateB->GetPlayerId() : 0);
	};
	Teammates.Sort(ByPlayerId);
	Everyone.Sort(ByPlayerId);
	const TArray<APawn*>& Candidates = Teammates.Num() > 0 ? Teammates : Everyone;
	if (Candidates.Num() == 0)
	{
		return nullptr;
	}
	const int32 CurrentIndex = Candidates.IndexOfByKey(Current);
	if (CurrentIndex == INDEX_NONE)
	{
		return Direction >= 0 ? Candidates[0] : Candidates.Last();
	}
	return Candidates[(CurrentIndex + Direction + Candidates.Num()) % Candidates.Num()];
}

void AIronveilGameMode::ScheduleSpectatorUpdates(AController* Victim)
{
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, WeakVictim = TWeakObjectPtr<APlayerController>(Cast<APlayerController>(Victim))]()
	{
		if (APlayerController* VictimPlayer = WeakVictim.Get())
		{
			BeginSpectating(VictimPlayer);
		}
		RefreshWatchers();
	}), FMath::Max(SpectateDelay, 0.01f), false);
}

void AIronveilGameMode::RefreshWatchers()
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		// A player who is logging out is still iterated while their controller is destroyed.
		APlayerController* Spectator = It->Get();
		if (!Spectator || Spectator->IsActorBeingDestroyed() || !CanSpectate(Spectator))
		{
			continue;
		}

		// Someone still looking at their own body is in their death view; the victim's own timer moves them.
		AActor* ViewTarget = Spectator->GetViewTarget();
		const APawn* OwnPawn = Spectator->GetPawn();
		if (OwnPawn && ViewTarget == OwnPawn)
		{
			continue;
		}
		const AIronveilCharacter* Watched = Cast<AIronveilCharacter>(ViewTarget);
		if (!IsValid(Watched) || !Watched->IsAlive())
		{
			CycleSpectator(Spectator, 1);
		}
	}
}

void AIronveilGameMode::HandleMatchHasEnded()
{
	Super::HandleMatchHasEnded();

	// Nobody on a dedicated server presses Restart, so it starts the next match itself after the results.
	if (IsDedicatedServer() && ServerRestartDelay > 0.f)
	{
		UE_LOG(LogIronveil, Log, TEXT("Match over; restarting in %.0f s."), ServerRestartDelay);
		if (AIronveilGameState* IronveilGameState = GetIronveilGameState())
		{
			IronveilGameState->SetNextMatchTime(IronveilGameState->GetServerWorldTimeSeconds() + ServerRestartDelay);
		}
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
	switch (GetNetMode())
	{
	case NM_Standalone:
		// Through the local client travel the engine uses for its "RestartLevel" command, which also works in
		// Play-in-Editor.
		if (APlayerController* PlayerController = Cast<APlayerController>(Requester))
		{
			PlayerController->RestartLevel();
			return;
		}
		RestartGame();
		return;

	case NM_ListenServer:
		// The host's game is the match, so the host decides; every connected client follows the server travel.
		if (Requester && Requester->IsLocalController())
		{
			RestartGame();
			return;
		}
		break;

	default:
		break;
	}

	UE_LOG(LogIronveil, Log, TEXT("Restart request from %s ignored: %s"), *GetNameSafe(Requester),
		IsDedicatedServer() ? TEXT("the server starts the next match on its own.") : TEXT("only the host restarts the match."));
}
