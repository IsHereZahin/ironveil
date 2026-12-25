#include "GameModes/IronveilBattleRoyaleGameMode.h"

#include "AI/IronveilBotController.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Core/IronveilLog.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Drop/IronveilFlight.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "TimerManager.h"
#include "World/IronveilMapInfo.h"

namespace
{
	constexpr float EveryoneDownInterval = 0.5f;
	/** One magazine in the pistol, and nothing to refill it with. */
	constexpr int32 StartingPistolRounds = 12;
	/** Bots do not look for ammunition: theirs lasts the match. */
	constexpr int32 BotPistolRounds = 240;
	/** The land without a map of its own (test levels): this far to every side of the world's middle. */
	constexpr double UnknownLandHalfSize = 15000.0;
}

AIronveilBattleRoyaleGameMode::AIronveilBattleRoyaleGameMode()
{
	HumanLoadout = { MakeGrant(UWeaponDef_Pistol::StaticClass(), 1), MakeGrant(UAmmoDef_Pistol::StaticClass(), StartingPistolRounds) };
	BotLoadout = { MakeGrant(UWeaponDef_Pistol::StaticClass(), 1), MakeGrant(UAmmoDef_Pistol::StaticClass(), BotPistolRounds) };
}

void AIronveilBattleRoyaleGameMode::HandleMatchHasStarted()
{
	// Before anyone is spawned: they start aboard it.
	PlanFlight();
	Super::HandleMatchHasStarted();
}

void AIronveilBattleRoyaleGameMode::PlanFlight()
{
	AIronveilGameState* State = GetGameState<AIronveilGameState>();
	if (!State)
	{
		return;
	}
	FBox2D Land(FVector2D(-UnknownLandHalfSize), FVector2D(UnknownLandHalfSize));
	if (const AIronveilMapInfo* Info = AIronveilMapInfo::Find(GetWorld()))
	{
		Land = FBox2D(Info->WorldMin, Info->WorldMin + FVector2D(Info->WorldSize));
	}
	// The spawn points stand on the ground all over the map, so the lowest of them is near enough its lowest ground.
	BotLandingSpots.Reset();
	double Lowest = TNumericLimits<double>::Max();
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		BotLandingSpots.Add(It->GetActorLocation());
		Lowest = FMath::Min(Lowest, It->GetActorLocation().Z);
	}
	FRandomStream Random(FMath::Rand());
	const FIronveilFlight Flight = FIronveilFlight::Plan(Land, BotLandingSpots.IsEmpty() ? 0.f : static_cast<float>(Lowest), State->GetServerWorldTimeSeconds(), Random);
	State->SetFlight(Flight);
	UE_LOG(LogIronveil, Log, TEXT("Flight: from %s, heading %.0f, %.0f m/s, door open %.1f to %.1f s."), *Flight.Start.ToCompactString(), Flight.Heading, Flight.Speed / 100.f, Flight.DoorOpens, Flight.DoorCloses);
}

void AIronveilBattleRoyaleGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);

	const AIronveilGameState* State = GetGameState<AIronveilGameState>();
	AIronveilCharacter* Character = NewPlayer ? NewPlayer->GetPawn<AIronveilCharacter>() : nullptr;
	// Someone who joins after the plane has gone starts on the ground, as in the other modes.
	if (!State || !Character || !State->GetFlight().IsSet() || State->GetFlight().IsOver(State->GetServerWorldTimeSeconds()))
	{
		return;
	}
	Board(*NewPlayer, *Character);
}

void AIronveilBattleRoyaleGameMode::Board(AController& Participant, AIronveilCharacter& Character)
{
	Character.BoardPlane();
	if (AIronveilBotController* Bot = Cast<AIronveilBotController>(&Participant))
	{
		Bot->PlanDrop(ChooseBotLandingSpot());
	}
}

void AIronveilBattleRoyaleGameMode::FlyAgain()
{
	PlanFlight();
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsAlive() && It->GetController())
		{
			Board(*It->GetController(), **It);
		}
	}
	StartTimeLimit();
}

FVector AIronveilBattleRoyaleGameMode::ChooseBotLandingSpot()
{
	if (BotLandingSpots.IsEmpty())
	{
		return FVector::ZeroVector;
	}
	const int32 Index = FMath::RandRange(0, BotLandingSpots.Num() - 1);
	const FVector Spot = BotLandingSpots[Index];
	if (BotLandingSpots.Num() > 1)
	{
		BotLandingSpots.RemoveAtSwap(Index);
	}
	return Spot;
}

void AIronveilBattleRoyaleGameMode::StartTimeLimit()
{
	GetWorldTimerManager().SetTimer(EveryoneDownTimer, this, &ThisClass::CheckEveryoneDown, EveryoneDownInterval, /*bLoop*/ true, /*FirstDelay*/ 0.f);
}

void AIronveilBattleRoyaleGameMode::CheckEveryoneDown()
{
	AIronveilGameState* State = GetGameState<AIronveilGameState>();
	const double Now = State ? State->GetServerWorldTimeSeconds() : 0.0;
	int32 Aboard = 0;
	int32 InTheAir = 0;
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		const EIronveilDropStage Stage = It->IsAlive() ? It->GetDropStage() : EIronveilDropStage::None;
		Aboard += Stage == EIronveilDropStage::Aboard;
		InTheAir += Stage != EIronveilDropStage::None;
	}
	if (State)
	{
		State->SetAboardCount(Aboard);
	}
	const bool bMustBeDown = !State || Now > State->GetFlight().StartTime + State->GetFlight().DoorCloses + LongestDescent;
	if (InTheAir > 0 && !bMustBeDown)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(EveryoneDownTimer);
	if (State)
	{
		UE_LOG(LogIronveil, Log, TEXT("Everyone is down %.0f s after take-off%s."), Now - State->GetFlight().StartTime, bMustBeDown ? TEXT(" (or given up on)") : TEXT(""));
	}
	Super::StartTimeLimit();
}
