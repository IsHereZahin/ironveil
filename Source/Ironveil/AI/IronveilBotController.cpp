#include "AI/IronveilBotController.h"

#include "AI/IronveilBotAttackSlots.h"
#include "Characters/IronveilCharacter.h"
#include "Combat/DamageTypes.h"
#include "Combat/HealthComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Core/IronveilLog.h"
#include "Drop/IronveilDeparture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameState.h"
#include "GameFramework/PlayerState.h"
#include "GameModes/IronveilGameState.h"
#include "Inventory/InventoryComponent.h"
#include "Items/AmmoDefinition.h"
#include "Items/HealingDefinition.h"
#include "Items/ItemPickup.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Player/IronveilPlayerState.h"
#include "StateTree.h"
#include "Weapons/EquipmentComponent.h"
#include "Weapons/IronveilWeapon.h"
#include "Weapons/WeaponDefinition.h"

namespace
{
	const TCHAR* BotBrainTreePath = TEXT("/Game/AI/ST_Bot.ST_Bot");

	constexpr EIronveilBotActivity BotActivitiesByPriority[] = { EIronveilBotActivity::TakeCover, EIronveilBotActivity::Engage,
		EIronveilBotActivity::Heal, EIronveilBotActivity::Loot, EIronveilBotActivity::Roam };

	/** Moving this far counts as progress for the stuck check. */
	constexpr float BotProgressDistance = 100.f;
	constexpr double BotLootTimeout = 15.0;
	constexpr double BotRoamTimeout = 25.0;
	constexpr double BotIgnorePickupSeconds = 12.0;
	constexpr double BotThreatFocusSeconds = 1.5;
	constexpr float BotRoamAcceptance = 100.f;
	constexpr float BotLootAcceptance = 30.f;
	constexpr float BotStrafeAcceptance = 50.f;

	// Cover: candidate spots on rings round the bot, tested from the threat's eyes against where our head would be.
	constexpr double BotCoverSearchInterval = 0.75;
	constexpr double BotCoverTimeout = 8.0;
	constexpr float BotCoverAcceptance = 40.f;
	constexpr float BotStandingHeadHeight = 165.f;
	constexpr float BotCrouchedHeadHeight = 110.f;
	constexpr float BotCoverRings[] = { 350.f, 700.f, 1100.f };
	constexpr int32 BotCoverDirections = 12;

	/** Being shot lets a bot fight back for this long, even when the player already has one attacker. */
	constexpr double BotProvokedSeconds = 6.0;

	/** A bot leaves the plane up to this long before or after it passes the spot, so they do not all jump in a row. */
	constexpr float BotJumpSpreadSeconds = 1.f;

	/** Waiting on the airfield: how near its next place it stops, how long it stands there, how fast it goes and how far out. */
	constexpr double BotStrollAcceptance = 60.0;
	const FVector2f BotStandSeconds(1.5f, 7.f);
	const FVector2f BotStrollPace(0.35f, 1.f);
	constexpr double BotStrollShare = 0.85;
	constexpr double BotLooksAhead = 600.0;
	constexpr float BotHopChance = 0.15f;

	/** Gunfire is heard this far away, through walls. */
	constexpr float BotHearingRange = 5000.f;
	constexpr float BotInvestigateSpread = 400.f;

	FString GetBotLogName(const AController& Bot)
	{
		return Bot.PlayerState ? Bot.PlayerState->GetPlayerName() : Bot.GetName();
	}

	const TCHAR* GetBotActivityName(EIronveilBotActivity Activity)
	{
		switch (Activity)
		{
		case EIronveilBotActivity::TakeCover: return TEXT("take cover");
		case EIronveilBotActivity::Engage: return TEXT("engage");
		case EIronveilBotActivity::Heal:   return TEXT("heal");
		case EIronveilBotActivity::Loot:   return TEXT("loot");
		default:                           return TEXT("roam");
		}
	}
}

AIronveilBotController::AIronveilBotController()
{
	PrimaryActorTick.bCanEverTick = true;
	// Bots are full participants: team, kills and placement live on a PlayerState like a human's.
	bWantsPlayerState = true;

	Perception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("Perception"));
	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = 6000.f;
	SightConfig->LoseSightRadius = 6500.f;
	SightConfig->PeripheralVisionAngleDegrees = 75.f;
	// Teams are resolved from PlayerState (see SelectTarget), so perception reports everyone it can see.
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	SightConfig->SetMaxAge(4.f);
	Perception->ConfigureSense(*SightConfig);
	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	HearingConfig->HearingRange = BotHearingRange;
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = true;
	HearingConfig->SetMaxAge(3.f);
	Perception->ConfigureSense(*HearingConfig);
	Perception->SetDominantSense(SightConfig->GetSenseImplementation());
	SetPerceptionComponent(*Perception);

	Inventory = CreateDefaultSubobject<UInventoryComponent>(TEXT("Inventory"));

	// Started and stopped with the match and the bot's life (UpdateBrain).
	Brain = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("Brain"));
	Brain->SetStartLogicAutomatically(false);
	BrainTree = TSoftObjectPtr<UStateTree>(FSoftObjectPath(BotBrainTreePath));
}

void AIronveilBotController::InitPlayerState()
{
	Super::InitPlayerState();
	if (PlayerState)
	{
		PlayerState->SetIsABot(true);
	}
}

void AIronveilBotController::BeginPlay()
{
	Super::BeginPlay();
	Perception->OnTargetPerceptionUpdated.AddDynamic(this, &ThisClass::HandleTargetPerceptionUpdated);
}

void AIronveilBotController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// Path following keeps bots on the navmesh; while strafing without one they must never walk off a platform.
	if (const AIronveilCharacter* Bot = Cast<AIronveilCharacter>(InPawn))
	{
		Bot->GetCharacterMovement()->bCanWalkOffLedges = false;
		if (UHealthComponent* Health = Bot->GetHealth())
		{
			WatchedHealth = Health;
			PawnDeathHandle = Health->OnDeath.AddUObject(this, &ThisClass::HandlePawnDeath);
		}
	}

	CurrentTarget = nullptr;
	PendingThreatLocation.Reset();
	FallbackActivity.Reset();
	LastEnemyContactTime = GetWorld()->GetTimeSeconds();
	InvestigateLocation.Reset();
	NextTakeCoverTime = 0.0;
	CachedCoverSpot.Reset();
	UStateTree* Tree = BrainTree.LoadSynchronous();
	bHasBrainTree = Tree != nullptr;
	if (bHasBrainTree)
	{
		Brain->SetStateTree(Tree);
	}
	else
	{
		UE_LOG(LogIronveil, Warning, TEXT("%s: no bot StateTree at %s; using the built-in choice of activity."), *GetName(), *BrainTree.ToString());
	}
}

void AIronveilBotController::OnUnPossess()
{
	if (UHealthComponent* Health = WatchedHealth.Get())
	{
		Health->OnDeath.Remove(PawnDeathHandle);
	}
	WatchedHealth = nullptr;
	StopBrain(TEXT("Unpossessed"));
	ClearFocus(EAIFocusPriority::Gameplay);
	Disengage(GetBotCharacter());
	ReleaseAttackSlot();
	Super::OnUnPossess();
}

void AIronveilBotController::HandlePawnDeath(const FDamageResult& KillingBlow)
{
	// Stopped at once: left to tick, the tree would look for an activity a dead bot can start and find none.
	StopBrain(TEXT("Died"));
	ReleaseAttackSlot();
}

bool AIronveilBotController::MayAttack(const APawn& Target) const
{
	const UIronveilBotAttackSlots* Slots = GetWorld()->GetSubsystem<UIronveilBotAttackSlots>();
	const bool bProvoked = ProvokedBy.Get() == &Target && GetWorld()->GetTimeSeconds() < ProvokedUntil;
	return !Slots || Slots->CanAttack(*this, Target, bProvoked);
}

void AIronveilBotController::ReleaseAttackSlot()
{
	if (UIronveilBotAttackSlots* Slots = GetWorld()->GetSubsystem<UIronveilBotAttackSlots>())
	{
		Slots->Release(*this);
	}
	SlotTarget.Reset();
}

void AIronveilBotController::StopBrain(const TCHAR* Reason)
{
	if (bBrainRunning)
	{
		Brain->StopLogic(Reason);
		bBrainRunning = false;
	}
	if (FallbackActivity.IsSet())
	{
		EndActivity(FallbackActivity.GetValue());
		FallbackActivity.Reset();
	}
}

AIronveilCharacter* AIronveilBotController::GetBotCharacter() const
{
	return GetPawn<AIronveilCharacter>();
}

bool AIronveilBotController::IsMatchInProgress() const
{
	const AGameState* GameState = GetWorld()->GetGameState<AGameState>();
	return GameState && GameState->IsMatchInProgress();
}

bool AIronveilBotController::HasNavigation() const
{
	UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	return NavigationSystem && NavigationSystem->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) != nullptr;
}

void AIronveilBotController::SetSkill(float InSkill)
{
	// From this class's tuned values (its defaults and config), so setting the skill twice never compounds.
	const AIronveilBotController* Tuned = GetDefault<AIronveilBotController>(GetClass());
	const float Skill = FMath::Clamp(InSkill, 0.f, 1.f);
	auto Weaker = [Skill](float TunedValue, float AtZeroSkill) { return TunedValue * FMath::Lerp(AtZeroSkill, 1.f, Skill); };
	ReactionTime = Weaker(Tuned->ReactionTime, 2.5f);
	AimErrorAtAcquire = Weaker(Tuned->AimErrorAtAcquire, 1.8f);
	AimErrorMin = Weaker(Tuned->AimErrorMin, 3.f);
	AimSettleTime = Weaker(Tuned->AimSettleTime, 2.f);
	BurstPause = Weaker(Tuned->BurstPause, 2.f);
}

void AIronveilBotController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	AIronveilCharacter* Bot = GetBotCharacter();
	const bool bPlaying = Bot && Bot->IsAlive() && IsMatchInProgress();
	if (bPlaying && bDropping)
	{
		UpdateDrop(*Bot);
		return;
	}
	if (bPlaying && (Bot->GetDropStage() == EIronveilDropStage::Boarding || Bot->GetDropStage() == EIronveilDropStage::Aboard))
	{
		// Led to their seat, until the game mode has them over the land (PlanDrop).
		return;
	}
	if (bPlaying && Bot->IsOffDuty())
	{
		UpdateWaiting(*Bot);
		return;
	}
	SetTarget(bPlaying ? SelectTarget() : nullptr);
	const double Now = GetWorld()->GetTimeSeconds();
	if (CurrentTarget.IsValid())
	{
		LastEnemyContactTime = Now;
	}
	else if (SlotTarget.IsValid() && Now >= SlotHeldUntil)
	{
		// Went to look where the player was last seen and did not find them: someone else may try.
		ReleaseAttackSlot();
	}
	UpdateBrain(DeltaSeconds);

	// Turn toward whoever just shot us (or a shot we heard), so sight can pick them up.
	if (bPlaying && !CurrentTarget.IsValid() && PendingThreatLocation.IsSet())
	{
		SetFocalPoint(PendingThreatLocation.GetValue(), EAIFocusPriority::Gameplay);
		ThreatFocusUntil = Now + BotThreatFocusSeconds;
		PendingThreatLocation.Reset();
	}
	else if (ThreatFocusUntil > 0.0 && Now >= ThreatFocusUntil && !CurrentTarget.IsValid())
	{
		ClearFocus(EAIFocusPriority::Gameplay);
		ThreatFocusUntil = 0.0;
	}
}

void AIronveilBotController::UpdateWaiting(AIronveilCharacter& Bot)
{
	StopBrain(TEXT("Waiting for the plane"));
	const double Now = GetWorld()->GetTimeSeconds();
	const FVector Location = Bot.GetActorLocation();
	const FVector ToGo = FVector(StrollTo - Location) * FVector(1.0, 1.0, 0.0);
	if (Now < StandsUntil)
	{
		return;
	}
	if (StrollPace > 0.f && ToGo.SizeSquared() > FMath::Square(BotStrollAcceptance))
	{
		// Straight there: the apron they wait on is bare, and has no navigation of its own.
		SetFocalPoint(Location + ToGo.GetSafeNormal() * BotLooksAhead, EAIFocusPriority::Gameplay);
		Bot.AddMovementInput(ToGo.GetSafeNormal(), StrollPace);
		return;
	}
	if (StrollPace > 0.f)
	{
		// There: a while of standing, looking at whoever or whatever is about.
		StrollPace = 0.f;
		StandsUntil = Now + FMath::FRandRange(BotStandSeconds.X, BotStandSeconds.Y);
		SetFocalPoint(Location + FRotator(0.0, FMath::FRandRange(-180.0, 180.0), 0.0).Vector() * BotLooksAhead, EAIFocusPriority::Gameplay);
		if (FMath::FRand() < BotHopChance)
		{
			Bot.Jump();
		}
		return;
	}
	const FVector2D Aside = FMath::RandPointInCircle(IronveilDeparture::WaitingRadius * BotStrollShare);
	StrollTo = IronveilDeparture::ToWorld(IronveilDeparture::Waiting + Aside);
	StrollPace = FMath::FRandRange(BotStrollPace.X, BotStrollPace.Y);
}

void AIronveilBotController::PlanDrop(const FVector& Spot)
{
	StopBrain(TEXT("In the plane"));
	// Whoever they saw on the airfield and whatever they looked at there: a target would be sought where it lands, and a
	// point behind them would hold their eyes for the rest of the match.
	SetTarget(nullptr);
	ReleaseAttackSlot();
	InvestigateLocation.Reset();
	PendingThreatLocation.Reset();
	ClearFocus(EAIFocusPriority::Gameplay);
	StrollPace = 0.f;
	DropPilot.Plan(Spot, FMath::FRandRange(-BotJumpSpreadSeconds, BotJumpSpreadSeconds));
	bDropping = true;
}

void AIronveilBotController::UpdateDrop(AIronveilCharacter& Bot)
{
	const AIronveilGameState* State = GetWorld()->GetGameState<AIronveilGameState>();
	if (State && Bot.GetDropStage() != EIronveilDropStage::None)
	{
		DropPilot.Tick(Bot, State->GetFlight(), State->GetServerWorldTimeSeconds());
		return;
	}
	bDropping = false;
	LastEnemyContactTime = GetWorld()->GetTimeSeconds();
	UE_LOG(LogIronveil, Log, TEXT("Drop|landed|%s|%s|%.0f"), *GetName(), *Bot.GetActorLocation().ToCompactString(), FVector::Dist2D(Bot.GetActorLocation(), DropPilot.GetSpot()));
}

void AIronveilBotController::UpdateBrain(float DeltaSeconds)
{
	AIronveilCharacter* Bot = GetBotCharacter();
	const bool bShouldThink = Bot && Bot->IsAlive() && IsMatchInProgress();
	if (!bShouldThink)
	{
		StopBrain(TEXT("Not playing"));
		return;
	}

	if (bHasBrainTree)
	{
		// Also restarts a tree that stopped itself, so a bot never stands idle.
		if (!bBrainRunning || !Brain->IsRunning())
		{
			Brain->StartLogic();
			bBrainRunning = true;
		}
		return;
	}
	RunFallbackBrain(DeltaSeconds);
}

void AIronveilBotController::RunFallbackBrain(float DeltaSeconds)
{
	// The same choice ST_Bot makes: the first activity, in priority order, that can start.
	if (FallbackActivity.IsSet() && TickActivity(FallbackActivity.GetValue(), DeltaSeconds))
	{
		return;
	}
	if (FallbackActivity.IsSet())
	{
		EndActivity(FallbackActivity.GetValue());
		FallbackActivity.Reset();
	}
	for (const EIronveilBotActivity Activity : BotActivitiesByPriority)
	{
		if (CanStartActivity(Activity) && BeginActivity(Activity))
		{
			FallbackActivity = Activity;
			return;
		}
	}
}

bool AIronveilBotController::IsHigherPriorityAvailable(EIronveilBotActivity Activity) const
{
	for (const EIronveilBotActivity Candidate : BotActivitiesByPriority)
	{
		if (Candidate == Activity)
		{
			return false;
		}
		if (CanStartActivity(Candidate))
		{
			return true;
		}
	}
	return false;
}

bool AIronveilBotController::CanStartActivity(EIronveilBotActivity Activity) const
{
	const AIronveilCharacter* Bot = GetBotCharacter();
	if (!Bot || !Bot->IsAlive())
	{
		return false;
	}

	switch (Activity)
	{
	case EIronveilBotActivity::TakeCover:
		// Cheapest checks first: the cover search runs only for a bot that needs it.
		return CurrentTarget.IsValid() && GetWorld()->GetTimeSeconds() >= NextTakeCoverTime && HasNavigation()
			&& NeedsCover(*Bot) && HasCoverSpot();

	case EIronveilBotActivity::Engage:
		return CurrentTarget.IsValid();

	case EIronveilBotActivity::Heal:
	{
		const UHealthComponent* Health = Bot->GetHealth();
		const double Now = GetWorld()->GetTimeSeconds();
		return !CurrentTarget.IsValid() && !Bot->IsHealing() && Now - TargetLostTime >= HealCalmTime
			&& Health && Health->GetHealthNormalized() < HealBelowHealth
			&& Inventory->FindFirstItemOfClass<UHealingDefinition>() != nullptr;
	}

	case EIronveilBotActivity::Loot:
		// Gunfire nearby matters more than a pickup: Roam goes to look first.
		return !CurrentTarget.IsValid() && !HasLead() && HasNavigation() && FindPickupGoal() != nullptr;

	default:
		return true;
	}
}

bool AIronveilBotController::BeginActivity(EIronveilBotActivity Activity)
{
	AIronveilCharacter* Bot = GetBotCharacter();
	if (!Bot || !Bot->IsAlive())
	{
		return false;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	ActivityStartTime = Now;
	ActivityPauseUntil = 0.0;
	LastProgressTime = Now;
	LastProgressLocation = Bot->GetActorLocation();

	// Only cover and healing are done crouched.
	if (Activity != EIronveilBotActivity::TakeCover && Activity != EIronveilBotActivity::Heal)
	{
		Bot->UnCrouch();
	}

	bool bStarted = false;
	const TCHAR* LogName = GetBotActivityName(Activity);
	switch (Activity)
	{
	case EIronveilBotActivity::TakeCover:
		// The move keeps the target in focus (bCanStrafe), so the bot shoots back while it withdraws.
		bCrouchInCover = bCachedCoverCrouch;
		bStarted = CachedCoverSpot.IsSet() && MoveToLocation(CachedCoverSpot.GetValue(), BotCoverAcceptance, /*bStopOnOverlap*/ true,
			/*bUsePathfinding*/ true, /*bProjectDestinationToNavigation*/ false, /*bCanStrafe*/ true) != EPathFollowingRequestResult::Failed;
		break;

	case EIronveilBotActivity::Engage:
		NextStrafeChangeTime = Now;
		bStarted = CurrentTarget.IsValid();
		break;

	case EIronveilBotActivity::Heal:
		StopMovement();
		// Bots run on the server, so the heal starts (or is refused) right here.
		Bot->StartHealing();
		bStarted = Bot->IsHealing();
		break;

	case EIronveilBotActivity::Loot:
	{
		AIronveilItemPickup* Goal = FindPickupGoal();
		LootGoal = Goal;
		bStarted = Goal && MoveToActor(Goal, BotLootAcceptance, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true, /*bCanStrafe*/ false) != EPathFollowingRequestResult::Failed;
		if (Goal && !bStarted)
		{
			IgnoredPickups.Add(Goal, Now + BotIgnorePickupSeconds);
		}
		break;
	}

	default:
		// Without a navmesh the bot holds its ground and sweeps its view.
		bStarted = !HasNavigation() || StartRoamMove(*Bot, LogName);
		break;
	}

	if (bStarted)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Bot %s: %s."), *GetBotLogName(*this), LogName);
	}
	return bStarted;
}

bool AIronveilBotController::TickActivity(EIronveilBotActivity Activity, float DeltaSeconds)
{
	AIronveilCharacter* Bot = GetBotCharacter();
	if (!Bot || !Bot->IsAlive() || IsHigherPriorityAvailable(Activity))
	{
		return false;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	const FVector Location = Bot->GetActorLocation();
	if (FVector::DistSquared(Location, LastProgressLocation) > FMath::Square(BotProgressDistance))
	{
		LastProgressLocation = Location;
		LastProgressTime = Now;
	}
	const bool bStuck = IsMoving() && Now - LastProgressTime > StuckTime;
	if (bStuck && Activity != EIronveilBotActivity::Engage)
	{
		UE_LOG(LogIronveil, Verbose, TEXT("Bot %s: stuck at %s while trying to %s; picking something else."), *GetBotLogName(*this),
			*Location.ToCompactString(), GetBotActivityName(Activity));
	}

	switch (Activity)
	{
	case EIronveilBotActivity::TakeCover:
		if (CurrentTarget.IsValid())
		{
			UpdateAimAndFire(Bot);
		}
		if (CanStartActivity(EIronveilBotActivity::Heal))
		{
			// Out of sight long enough: heal here.
			return false;
		}
		if (IsMoving())
		{
			return !bStuck && Now - ActivityStartTime <= BotCoverTimeout;
		}
		if (ActivityPauseUntil <= 0.0)
		{
			ActivityPauseUntil = Now + CoverHoldTime;
			if (bCrouchInCover)
			{
				Bot->Crouch();
			}
		}
		return Now < ActivityPauseUntil;

	case EIronveilBotActivity::Engage:
		if (!CurrentTarget.IsValid())
		{
			return false;
		}
		UpdateAimAndFire(Bot);
		UpdateEngageMovement(Bot);
		return true;

	case EIronveilBotActivity::Heal:
		return Bot->IsHealing();

	case EIronveilBotActivity::Loot:
	{
		AIronveilItemPickup* Goal = LootGoal.Get();
		if (!Goal || !IsWorthLooting(*Goal, *Bot))
		{
			// Taken (by us, walking onto it, or by someone else).
			return false;
		}
		if (!IsMoving() || bStuck || Now - ActivityStartTime > BotLootTimeout)
		{
			// Arrived without getting it, or cannot get there: leave it alone for a while.
			IgnoredPickups.Add(Goal, Now + BotIgnorePickupSeconds);
			return false;
		}
		return true;
	}

	default:
		if (!HasNavigation())
		{
			UpdateIdleTurn(Bot, DeltaSeconds);
			return true;
		}
		if (ActivityPauseUntil > 0.0)
		{
			// A short look around at each stop.
			return Now < ActivityPauseUntil;
		}
		if (const APawn* Prey = HuntPrey.Get(); Prey && !MayAttack(*Prey))
		{
			// Someone else is fighting that player now: go elsewhere rather than crowd them.
			HuntPrey.Reset();
			StopMovement();
			return false;
		}
		if (!IsMoving())
		{
			if (bRoamingToLead)
			{
				// Looked where the shots came from; whatever is there is in sight now, or gone.
				InvestigateLocation.Reset();
				bRoamingToLead = false;
			}
			ActivityPauseUntil = Now + FMath::FRandRange(0.5f, 1.5f);
			return true;
		}
		return !bStuck && Now - ActivityStartTime <= BotRoamTimeout;
	}
}

void AIronveilBotController::EndActivity(EIronveilBotActivity Activity)
{
	AIronveilCharacter* Bot = GetBotCharacter();
	switch (Activity)
	{
	case EIronveilBotActivity::TakeCover:
		NextTakeCoverTime = GetWorld()->GetTimeSeconds() + CoverCooldown;
		StopMovement();
		// Stops firing, which would interrupt a heal; staying down only for that heal.
		Disengage(Bot);
		if (Bot && !CanStartActivity(EIronveilBotActivity::Heal))
		{
			Bot->UnCrouch();
		}
		break;
	case EIronveilBotActivity::Engage:
		Disengage(Bot);
		StopMovement();
		break;
	case EIronveilBotActivity::Heal:
		// Cut short by a fight: the medkit is kept for later.
		if (Bot && Bot->IsHealing())
		{
			Bot->InterruptHealing();
		}
		if (Bot)
		{
			Bot->UnCrouch();
		}
		break;
	case EIronveilBotActivity::Loot:
		LootGoal = nullptr;
		StopMovement();
		break;
	case EIronveilBotActivity::Roam:
		bRoamingToLead = false;
		StopMovement();
		break;
	default:
		break;
	}
}

AIronveilItemPickup* AIronveilBotController::FindPickupGoal() const
{
	const AIronveilCharacter* Bot = GetBotCharacter();
	if (!Bot)
	{
		return nullptr;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const FVector Location = Bot->GetActorLocation();
	AIronveilItemPickup* Best = nullptr;
	double BestDistanceSquared = FMath::Square(static_cast<double>(LootRadius));
	for (TActorIterator<AIronveilItemPickup> It(GetWorld()); It; ++It)
	{
		AIronveilItemPickup* Pickup = *It;
		const double* IgnoredUntil = IgnoredPickups.Find(Pickup);
		const double DistanceSquared = FVector::DistSquared(Pickup->GetActorLocation(), Location);
		if (DistanceSquared < BestDistanceSquared && (!IgnoredUntil || *IgnoredUntil <= Now) && IsWorthLooting(*Pickup, *Bot))
		{
			Best = Pickup;
			BestDistanceSquared = DistanceSquared;
		}
	}
	return Best;
}

bool AIronveilBotController::IsWorthLooting(const AIronveilItemPickup& Pickup, const AIronveilCharacter& Bot) const
{
	if (!Pickup.IsUsefulTo(&Bot))
	{
		return false;
	}

	// What ammo the pickup would really give: an ammo box, or the same weapon again (worth a magazine).
	const UClass* Item = Pickup.GetContents().Item.Get();
	const UClass* Ammo = nullptr;
	if (Item->IsChildOf(UAmmoDefinition::StaticClass()))
	{
		Ammo = Item;
	}
	else if (Item->IsChildOf(UWeaponDefinition::StaticClass()) && Inventory->GetItemCount(Pickup.GetContents().Item) > 0)
	{
		Ammo = GetDefault<UWeaponDefinition>(Item)->AmmoType.Get();
	}
	if (!Ammo)
	{
		// Armour, medkits, or a weapon for an empty slot.
		return true;
	}

	// Ammo carries no small limit, so without this a bot would keep walking from box to box instead of fighting.
	const UEquipmentComponent* Equipment = Bot.GetEquipment();
	for (int32 Slot = 0; Equipment && Slot < static_cast<int32>(EWeaponSlot::Count); ++Slot)
	{
		const AIronveilWeapon* Weapon = Equipment->GetWeaponInSlot(static_cast<EWeaponSlot>(Slot));
		const UWeaponDefinition* Definition = Weapon ? Weapon->GetDefinition() : nullptr;
		if (Definition && Definition->AmmoType.Get() == Ammo)
		{
			return Inventory->GetItemCount(Definition->AmmoType) < Definition->Firing.MagazineSize * LootAmmoMagazines;
		}
	}
	return false;
}

bool AIronveilBotController::NeedsCover(const AIronveilCharacter& Bot) const
{
	const UHealthComponent* Health = Bot.GetHealth();
	const UEquipmentComponent* Equipment = Bot.GetEquipment();
	const AIronveilWeapon* Weapon = Equipment ? Equipment->GetActiveWeapon() : nullptr;
	return (Health && Health->GetHealthNormalized() < TakeCoverBelowHealth)
		|| (Weapon && Weapon->GetWeaponState() == EWeaponState::Reloading);
}

bool AIronveilBotController::HasCoverSpot() const
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextCoverSearchTime)
	{
		NextCoverSearchTime = Now + BotCoverSearchInterval;
		FVector Spot;
		bool bCrouch = false;
		const APawn* Threat = CurrentTarget.Get();
		if (Threat && FindCover(*Threat, Spot, bCrouch))
		{
			CachedCoverSpot = Spot;
			bCachedCoverCrouch = bCrouch;
		}
		else
		{
			CachedCoverSpot.Reset();
		}
	}
	return CachedCoverSpot.IsSet();
}

bool AIronveilBotController::FindCover(const APawn& Threat, FVector& OutSpot, bool& bOutCrouch) const
{
	const APawn* Self = GetPawn();
	const UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Self || !NavigationSystem)
	{
		return false;
	}

	const FVector Location = Self->GetActorLocation();
	const FVector ThreatLocation = Threat.GetActorLocation();
	const FVector ThreatEyes = Threat.GetPawnViewLocation();
	const double ThreatDistance = FVector::Dist2D(Location, ThreatLocation);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(IronveilBotCover), /*bTraceComplex*/ false, Self);
	Query.AddIgnoredActor(&Threat);
	auto IsHiddenAt = [&](const FVector& Floor, float HeadHeight)
	{
		// A blocked line from the threat's eyes to our head: it cannot see us there.
		return GetWorld()->LineTraceTestByChannel(ThreatEyes, Floor + FVector(0.f, 0.f, HeadHeight), ECC_Visibility, Query);
	};

	double BestDistanceSquared = TNumericLimits<double>::Max();
	bool bFound = false;
	for (const float Radius : BotCoverRings)
	{
		for (int32 Step = 0; Step < BotCoverDirections; ++Step)
		{
			const FVector Candidate = Location + FRotator(0.f, Step * 360.f / BotCoverDirections, 0.f).Vector() * Radius;
			FNavLocation Floor;
			if (!NavigationSystem->ProjectPointToNavigation(Candidate, Floor, FVector(150.f, 150.f, 250.f)))
			{
				continue;
			}
			// Never toward the threat.
			if (FVector::Dist2D(Floor.Location, ThreatLocation) < ThreatDistance)
			{
				continue;
			}
			const double DistanceSquared = FVector::DistSquared(Location, Floor.Location);
			if (DistanceSquared >= BestDistanceSquared)
			{
				continue;
			}
			const bool bHiddenStanding = IsHiddenAt(Floor.Location, BotStandingHeadHeight);
			if (bHiddenStanding || IsHiddenAt(Floor.Location, BotCrouchedHeadHeight))
			{
				OutSpot = Floor.Location;
				bOutCrouch = !bHiddenStanding;
				BestDistanceSquared = DistanceSquared;
				bFound = true;
			}
		}
		if (bFound)
		{
			// The nearest ring with any cover wins; farther rings only cost time under fire.
			break;
		}
	}
	return bFound;
}

APawn* AIronveilBotController::FindHuntTarget() const
{
	const APawn* Self = GetPawn();
	APawn* Best = nullptr;
	double BestDistanceSquared = TNumericLimits<double>::Max();
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		AIronveilCharacter* Candidate = *It;
		// A player who already has their attackers is left to them: bots never converge on one person.
		if (Candidate == Self || !Candidate->IsAlive() || !AIronveilPlayerState::AreHostile(this, Candidate) || !MayAttack(*Candidate))
		{
			continue;
		}
		const double DistanceSquared = FVector::DistSquared(Self->GetActorLocation(), Candidate->GetActorLocation());
		if (DistanceSquared < BestDistanceSquared)
		{
			Best = Candidate;
			BestDistanceSquared = DistanceSquared;
		}
	}
	return Best;
}

bool AIronveilBotController::HasLead() const
{
	return InvestigateLocation.IsSet() && GetWorld()->GetTimeSeconds() < InvestigateUntil;
}

bool AIronveilBotController::StartRoamMove(const AIronveilCharacter& Bot, const TCHAR*& OutKind)
{
	UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const double Now = GetWorld()->GetTimeSeconds();
	FNavLocation Destination;
	bRoamingToLead = false;
	HuntPrey.Reset();

	// 1. Where the shots came from.
	if (HasLead() && NavigationSystem->GetRandomReachablePointInRadius(InvestigateLocation.GetValue(), BotInvestigateSpread, Destination))
	{
		OutKind = TEXT("investigate");
		bRoamingToLead = MoveToLocation(Destination.Location, BotRoamAcceptance) != EPathFollowingRequestResult::Failed;
		return bRoamingToLead;
	}

	// 2. Quiet for too long: the area of the nearest enemy, so the last few always meet.
	const APawn* Prey = Now - LastEnemyContactTime >= HuntAfterSeconds ? FindHuntTarget() : nullptr;
	if (Prey && NavigationSystem->GetRandomReachablePointInRadius(Prey->GetActorLocation(), HuntSpread, Destination))
	{
		OutKind = TEXT("hunt");
		HuntPrey = Prey;
		return MoveToLocation(Destination.Location, BotRoamAcceptance) != EPathFollowingRequestResult::Failed;
	}

	// 3. Anywhere reachable, pulled toward the middle of the map so bots meet.
	OutKind = TEXT("roam");
	const FVector Location = Bot.GetActorLocation();
	const FVector Origin = FMath::Lerp(Location, FVector(0.f, 0.f, Location.Z), RoamCentrePull);
	return NavigationSystem->GetRandomReachablePointInRadius(Origin, RoamRadius, Destination)
		&& MoveToLocation(Destination.Location, BotRoamAcceptance) != EPathFollowingRequestResult::Failed;
}

void AIronveilBotController::HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (Stimulus.Type != UAISense::GetSenseID<UAISense_Hearing>() || !Stimulus.WasSuccessfullySensed())
	{
		return;
	}
	// Weapons report their shooter as the noise's instigator (AIronveilWeapon::ResolveShot).
	const APawn* Shooter = Cast<APawn>(Actor);
	if (!Shooter || Shooter == GetPawn() || !AIronveilPlayerState::AreHostile(this, Shooter) || !MayAttack(*Shooter))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	InvestigateLocation = Stimulus.StimulusLocation;
	InvestigateUntil = Now + InvestigateTime;
	LastEnemyContactTime = Now;
	if (!CurrentTarget.IsValid())
	{
		PendingThreatLocation = Stimulus.StimulusLocation;
	}
}

bool AIronveilBotController::ProjectToNavigation(const FVector& Desired, FVector& OutLocation) const
{
	const UNavigationSystemV1* NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation Projected;
	if (NavigationSystem && NavigationSystem->ProjectPointToNavigation(Desired, Projected, FVector(200.f, 200.f, 300.f)))
	{
		OutLocation = Projected.Location;
		return true;
	}
	return false;
}

bool AIronveilBotController::IsMoving() const
{
	return GetMoveStatus() == EPathFollowingStatus::Moving;
}

APawn* AIronveilBotController::SelectTarget() const
{
	TArray<AActor*> SeenActors;
	Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SeenActors);

	const APawn* Self = GetPawn();
	APawn* BestTarget = nullptr;
	double BestDistanceSquared = TNumericLimits<double>::Max();

	for (AActor* SeenActor : SeenActors)
	{
		AIronveilCharacter* Candidate = Cast<AIronveilCharacter>(SeenActor);
		if (!Candidate || Candidate == Self || !Candidate->IsAlive() || !AIronveilPlayerState::AreHostile(this, Candidate)
			|| !MayAttack(*Candidate))
		{
			continue;
		}

		const double DistanceSquared = FVector::DistSquared(Self->GetActorLocation(), Candidate->GetActorLocation());
		if (DistanceSquared < BestDistanceSquared)
		{
			BestDistanceSquared = DistanceSquared;
			BestTarget = Candidate;
		}
	}
	return BestTarget;
}

void AIronveilBotController::SetTarget(APawn* NewTarget)
{
	if (CurrentTarget.Get() == NewTarget)
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (const AIronveilCharacter* Lost = Cast<AIronveilCharacter>(CurrentTarget.Get()))
	{
		TargetLostTime = Now;
		// Out of sight but alive (behind cover, or we withdrew): go back to where it was last seen.
		if (Lost->IsAlive())
		{
			InvestigateLocation = Lost->GetActorLocation();
			InvestigateUntil = Now + InvestigateTime;
		}
	}
	if (!NewTarget)
	{
		CurrentTarget = nullptr;
		// A player lost from sight keeps this bot as their attacker while it goes to look (the investigation).
		const AIronveilCharacter* Holding = Cast<AIronveilCharacter>(SlotTarget.Get());
		if (Holding && Holding->IsAlive())
		{
			SlotHeldUntil = Now + InvestigateTime;
		}
		else
		{
			ReleaseAttackSlot();
		}
		ClearFocus(EAIFocusPriority::Gameplay);
		Disengage(GetBotCharacter());
		return;
	}

	UIronveilBotAttackSlots* Slots = GetWorld()->GetSubsystem<UIronveilBotAttackSlots>();
	const bool bProvoked = ProvokedBy.Get() == NewTarget && Now < ProvokedUntil;
	if (Slots && !Slots->Claim(*this, *NewTarget, bProvoked))
	{
		// SelectTarget checked the slots this frame, so this only happens if they just changed: try again next tick.
		SetTarget(nullptr);
		return;
	}
	SlotTarget = NewTarget->IsPlayerControlled() ? NewTarget : nullptr;
	SlotHeldUntil = TNumericLimits<double>::Max();
	CurrentTarget = NewTarget;

	TargetAcquiredTime = Now;
	NextAimRerollTime = Now;
	NextBurstToggleTime = Now + ReactionTime;
	bBursting = false;
	PendingThreatLocation.Reset();
	ThreatFocusUntil = 0.0;

	// Focusing the actor (not a point) lets the engine pitch the aim; GetFocalPointOnActor adds the error.
	SetFocus(NewTarget);
}

void AIronveilBotController::UpdateAimAndFire(AIronveilCharacter* Bot)
{
	const double Now = GetWorld()->GetTimeSeconds();

	if (Now >= NextAimRerollTime)
	{
		const float TrackingAlpha = FMath::Clamp(static_cast<float>((Now - TargetAcquiredTime) / AimSettleTime), 0.f, 1.f);
		const float ErrorRadius = FMath::Lerp(AimErrorAtAcquire, AimErrorMin, TrackingAlpha);
		AimErrorOffset = FMath::VRand() * FMath::FRandRange(0.f, ErrorRadius);
		NextAimRerollTime = Now + AimErrorRerollInterval;
	}

	if (!Bot->IsAiming())
	{
		Bot->StartAim();
	}

	// A flashbang blinded it: it holds its fire until it can see again.
	if (Bot->IsFlashed())
	{
		Bot->StopFire();
		bBursting = false;
		return;
	}
	if (Now >= NextBurstToggleTime)
	{
		bBursting = !bBursting;
		NextBurstToggleTime = Now + (bBursting ? BurstDuration : BurstPause) * FMath::FRandRange(0.7f, 1.3f);
		if (bBursting)
		{
			Bot->StartFire();
		}
		else
		{
			Bot->StopFire();
		}
	}
}

void AIronveilBotController::UpdateEngageMovement(AIronveilCharacter* Bot)
{
	const double Now = GetWorld()->GetTimeSeconds();
	APawn* Target = CurrentTarget.Get();
	if (!Target)
	{
		return;
	}

	if (!HasNavigation())
	{
		// No navmesh: side-steps by input, the bot never walking off a ledge (bCanWalkOffLedges is off).
		if (Now >= NextStrafeChangeTime)
		{
			StrafeDirection = static_cast<float>(FMath::RandRange(-1, 1));
			NextStrafeChangeTime = Now + FMath::FRandRange(StrafeIntervalMin, StrafeIntervalMax);
		}
		if (StrafeDirection != 0.f)
		{
			Bot->MoveInput(FVector2D(StrafeDirection, 0.f));
		}
		return;
	}

	if (Now < NextStrafeChangeTime)
	{
		return;
	}
	NextStrafeChangeTime = Now + FMath::FRandRange(StrafeIntervalMin, StrafeIntervalMax);

	// Keep a fighting range: close in from far, back off from close, otherwise step sideways. Every move keeps the
	// target in focus (bCanStrafe), so the bot fires the whole time.
	const FVector Location = Bot->GetActorLocation();
	const FVector ToTarget = (Target->GetActorLocation() - Location) * FVector(1.f, 1.f, 0.f);
	const float Distance = ToTarget.Size();
	if (Distance > EngageApproachDistance)
	{
		MoveToActor(Target, EngageApproachDistance * 0.7f, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true, /*bCanStrafe*/ true);
		return;
	}
	const FVector Forward = ToTarget.GetSafeNormal();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector Desired = Distance < EngageRetreatDistance
		? Location - Forward * StrafeStepDistance
		: Location + Right * (FMath::RandBool() ? 1.f : -1.f) * StrafeStepDistance * FMath::FRandRange(0.6f, 1.f);
	FVector Destination;
	if (ProjectToNavigation(Desired, Destination))
	{
		MoveToLocation(Destination, BotStrafeAcceptance, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true, /*bProjectDestinationToNavigation*/ false, /*bCanStrafe*/ true);
	}
}

void AIronveilBotController::UpdateIdleTurn(AIronveilCharacter* Bot, float DeltaSeconds)
{
	// Rotating the pawn (not the control rotation): with no focus the AI controller follows the pawn's facing.
	if (ThreatFocusUntil <= 0.0)
	{
		Bot->AddActorWorldRotation(FRotator(0.f, IdleTurnRate * DeltaSeconds, 0.f));
	}
}

void AIronveilBotController::Disengage(AIronveilCharacter* Bot)
{
	// Leaves the focus alone: it follows the target (SetTarget), which may outlive this activity.
	bBursting = false;
	StrafeDirection = 0.f;
	if (Bot)
	{
		Bot->StopFire();
		Bot->StopAim();
	}
}

FVector AIronveilBotController::GetFocalPointOnActor(const AActor* Actor) const
{
	const FVector FocalPoint = Super::GetFocalPointOnActor(Actor);
	return (Actor && Actor == CurrentTarget.Get()) ? FocalPoint + AimErrorOffset : FocalPoint;
}

void AIronveilBotController::ReceiveDamageTaken(const FDamageResult& Result)
{
	const AController* Attacker = Result.Spec.Instigator.Get();
	if (const APawn* AttackerPawn = Attacker ? Attacker->GetPawn() : nullptr)
	{
		// The player chose to fight this bot, so it may answer even if the player already has an attacker.
		ProvokedBy = AttackerPawn;
		ProvokedUntil = GetWorld()->GetTimeSeconds() + BotProvokedSeconds;
		if (MayAttack(*AttackerPawn))
		{
			PendingThreatLocation = AttackerPawn->GetActorLocation();
			LastEnemyContactTime = GetWorld()->GetTimeSeconds();
		}
	}
}
