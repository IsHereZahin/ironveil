#include "AI/IronveilBotController.h"

#include "Characters/IronveilCharacter.h"
#include "Combat/DamageTypes.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameState.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/InventoryComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Sight.h"
#include "Player/IronveilPlayerState.h"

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
	Perception->SetDominantSense(SightConfig->GetSenseImplementation());
	SetPerceptionComponent(*Perception);

	Inventory = CreateDefaultSubobject<UInventoryComponent>(TEXT("Inventory"));
}

void AIronveilBotController::InitPlayerState()
{
	Super::InitPlayerState();
	if (PlayerState)
	{
		PlayerState->SetIsABot(true);
	}
}

void AIronveilBotController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// Without navigation, strafing must never carry a bot off a platform.
	if (const AIronveilCharacter* Bot = Cast<AIronveilCharacter>(InPawn))
	{
		Bot->GetCharacterMovement()->bCanWalkOffLedges = false;
	}

	CurrentTarget = nullptr;
	PendingThreatLocation.Reset();
}

void AIronveilBotController::OnUnPossess()
{
	Disengage(GetBotCharacter());
	Super::OnUnPossess();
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

void AIronveilBotController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	AIronveilCharacter* Bot = GetBotCharacter();
	if (!Bot || !Bot->IsAlive())
	{
		return;
	}
	if (!IsMatchInProgress())
	{
		Disengage(Bot);
		return;
	}

	SetTarget(SelectTarget());
	if (CurrentTarget.IsValid())
	{
		UpdateEngagement(Bot);
	}
	else
	{
		UpdateIdle(Bot, DeltaSeconds);
	}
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
		if (!Candidate || Candidate == Self || !Candidate->IsAlive() || !AIronveilPlayerState::AreHostile(this, Candidate))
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

	CurrentTarget = NewTarget;
	if (!NewTarget)
	{
		Disengage(GetBotCharacter());
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	TargetAcquiredTime = Now;
	NextAimRerollTime = Now;
	NextBurstToggleTime = Now + ReactionTime;
	bBursting = false;
	PendingThreatLocation.Reset();

	// Focusing the actor (not a point) lets the engine pitch the aim; GetFocalPointOnActor adds the error.
	SetFocus(NewTarget);
}

void AIronveilBotController::UpdateEngagement(AIronveilCharacter* Bot)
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

	if (Now >= NextStrafeChangeTime)
	{
		StrafeDirection = static_cast<float>(FMath::RandRange(-1, 1));
		NextStrafeChangeTime = Now + FMath::FRandRange(StrafeIntervalMin, StrafeIntervalMax);
	}
	if (StrafeDirection != 0.f)
	{
		Bot->MoveInput(FVector2D(StrafeDirection, 0.f));
	}
}

void AIronveilBotController::UpdateIdle(AIronveilCharacter* Bot, float DeltaSeconds)
{
	if (PendingThreatLocation.IsSet())
	{
		// Turn to face whoever shot us so sight can pick them up.
		const FVector ToThreat = PendingThreatLocation.GetValue() - Bot->GetActorLocation();
		Bot->SetActorRotation(FRotator(0.f, ToThreat.Rotation().Yaw, 0.f));
		PendingThreatLocation.Reset();
		return;
	}

	// Rotating the pawn (not the control rotation) because with no focus the AI controller follows the pawn's facing.
	Bot->AddActorWorldRotation(FRotator(0.f, IdleTurnRate * DeltaSeconds, 0.f));
}

void AIronveilBotController::Disengage(AIronveilCharacter* Bot)
{
	ClearFocus(EAIFocusPriority::Gameplay);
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
		PendingThreatLocation = AttackerPawn->GetActorLocation();
	}
}
