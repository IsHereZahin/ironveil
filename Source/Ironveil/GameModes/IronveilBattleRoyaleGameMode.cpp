#include "GameModes/IronveilBattleRoyaleGameMode.h"

#include "AI/IronveilBotController.h"
#include "Characters/IronveilCharacter.h"
#include "Characters/IronveilCharacterMovementComponent.h"
#include "Core/IronveilLog.h"
#include "Definitions/IronveilStarterDefinitions.h"
#include "Drop/IronveilBoardingPlan.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilFlight.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Weapons/EquipmentComponent.h"
#include "World/IronveilAircraftBunker.h"
#include "World/IronveilMapInfo.h"

namespace
{
	constexpr float EveryoneDownInterval = 0.5f;
	constexpr float DepartureInterval = 0.05f;
	/** On the way aboard or already seated: for whoever comes after the others have set off. */
	constexpr int16 InTheSeatAlready = -1;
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

void AIronveilBattleRoyaleGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	bFromBunker = UGameplayStatics::GetIntOption(Options, TEXT("Bunker"), 1) != 0;
}

bool AIronveilBattleRoyaleGameMode::CanDamage(const FDamageSpec& Spec, const AActor* Target) const
{
	const AIronveilGameState* State = GetGameState<AIronveilGameState>();
	return !(State && State->IsBeforeFlight()) && Super::CanDamage(Spec, Target);
}

bool AIronveilBattleRoyaleGameMode::IsLateJoin() const
{
	const AIronveilGameState* State = GetGameState<AIronveilGameState>();
	return !(State && State->IsBeforeFlight()) && Super::IsLateJoin();
}

void AIronveilBattleRoyaleGameMode::HandleMatchIsWaitingToStart()
{
	Super::HandleMatchIsWaitingToStart();
	const AIronveilAircraftBunker* const Bunker = bFromBunker ? AIronveilAircraftBunker::Choose(*GetWorld()) : nullptr;
	bFromBunker = Bunker != nullptr;
	if (AIronveilGameState* State = GetGameState<AIronveilGameState>(); State && Bunker)
	{
		FIronveilDeparture Departure;
		Departure.bPlanned = true;
		Departure.Site = Bunker->GetSite();
		State->SetDeparture(Departure);
	}
}

void AIronveilBattleRoyaleGameMode::HandleMatchHasStarted()
{
	// Before anyone is spawned: they start before the bunker, or aboard the flight.
	if (bFromBunker)
	{
		SetDepartureClock(0.0);
		GetWorldTimerManager().SetTimer(DepartureTimer, this, &ThisClass::StepDeparture, DepartureInterval, /*bLoop*/ true);
	}
	else if (const AIronveilGameState* State = GetGameState<AIronveilGameState>())
	{
		PlanFlight(State->GetServerWorldTimeSeconds());
	}
	Super::HandleMatchHasStarted();
}

void AIronveilBattleRoyaleGameMode::SetDepartureClock(double Seconds)
{
	if (AIronveilGameState* State = GetGameState<AIronveilGameState>())
	{
		FIronveilDeparture Departure = State->GetDeparture();
		Departure.StartTime = State->GetServerWorldTimeSeconds() - Seconds;
		State->SetDeparture(Departure);
		PlanFlight(Departure.StartTime + IronveilDropClock::Ends);
	}
}

void AIronveilBattleRoyaleGameMode::DepartAt(double Seconds)
{
	const AIronveilGameState* State = GetGameState<AIronveilGameState>();
	if (State && State->IsBeforeFlight() && State->GetDeparture().IsSet() && !bSentAboard)
	{
		SetDepartureClock(Seconds);
	}
}

void AIronveilBattleRoyaleGameMode::StepDeparture()
{
	const AIronveilGameState* State = GetGameState<AIronveilGameState>();
	const double Seconds = State ? State->GetDepartureSeconds() : 0.0;
	if (!State || Seconds < IronveilDropClock::BoardingFrom)
	{
		return;
	}
	TArray<AIronveilCharacter*> Players;
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsAlive() && It->GetController())
		{
			Players.Add(*It);
		}
	}
	if (!bSentAboard)
	{
		bSentAboard = true;
		SendAboard(Players);
	}
	if (Seconds >= IronveilDropClock::Ends)
	{
		GetWorldTimerManager().ClearTimer(DepartureTimer);
		for (AIronveilCharacter* Player : Players)
		{
			Board(*Player->GetController(), *Player);
		}
		UE_LOG(LogIronveil, Log, TEXT("Departure: %d over the land."), Players.Num());
	}
}

void AIronveilBattleRoyaleGameMode::SendAboard(TConstArrayView<AIronveilCharacter*> Players)
{
	TArray<FIronveilBoarder> Ways;
	for (const AIronveilCharacter* Player : Players)
	{
		FIronveilBoarder& Way = Ways.AddDefaulted_GetRef();
		Way.From = Player->GetActorLocation() - FVector(0.f, 0.f, Player->GetSimpleCollisionHalfHeight());
		Way.FromYaw = Player->GetBodyFacing().GetYaw();
		Way.Speed = Player->GetVelocity();
	}
	AIronveilGameState& State = *GetGameState<AIronveilGameState>();
	FIronveilDeparture Departure = State.GetDeparture();
	IronveilBoardingPlan::Make(Departure, Ways);
	// First how long the ramp waits for them: their ways are worked out with it.
	State.SetDeparture(Departure);
	for (int32 Index = 0; Index < Players.Num(); ++Index)
	{
		Players[Index]->GoAboard(Ways[Index]);
	}
	UE_LOG(LogIronveil, Log, TEXT("Departure: %d sent aboard, the ramp rises at %.1f s."), Players.Num(), Departure.RampCloses);
}

void AIronveilBattleRoyaleGameMode::PutBeforeGate(AController& Participant, AIronveilCharacter& Character)
{
	const AIronveilGameState& State = *GetGameState<AIronveilGameState>();
	const int32 Index = WaitingCount++;
	Character.GetEquipment()->HolsterActiveWeapon();
	const FTransform Place = IronveilDeparture::WaitingPlace(State.GetDeparture().Site, Index, FMath::Max(State.CountHumanPlayers() + State.GetPlannedBotCount(), WaitingCount));
	const FRotator Facing = Place.Rotator();
	Character.TeleportTo(Place.GetLocation() + FVector(0.f, 0.f, Character.GetSimpleCollisionHalfHeight() + 2.f), Facing, /*bIsATest*/ false, /*bNoCheck*/ true);
	Participant.SetControlRotation(Facing);
	if (APlayerController* Player = Cast<APlayerController>(&Participant))
	{
		Player->ClientSetRotation(Facing, /*bResetCamera*/ true);
	}
	if (bSentAboard)
	{
		// The others have set off: straight into a seat.
		FIronveilBoarder Way;
		Way.From = Place.GetLocation();
		Way.FromYaw = Facing.Yaw;
		Way.Seat = FindFreeSeat();
		Way.RampAt = InTheSeatAlready;
		Character.GoAboard(Way);
	}
}

int8 AIronveilBattleRoyaleGameMode::FindFreeSeat() const
{
	TBitArray<> Taken(false, IronveilDeparture::SeatCount);
	for (TActorIterator<AIronveilCharacter> It(GetWorld()); It; ++It)
	{
		if (const int32 Seat = It->GetBoarder().Seat; It->IsAlive() && Taken.IsValidIndex(Seat))
		{
			Taken[Seat] = true;
		}
	}
	// From the ramp forward, where nobody walks past.
	const int32 Free = Taken.FindLast(false);
	return static_cast<int8>(Free == INDEX_NONE ? IronveilDeparture::SeatCount : Free);
}

void AIronveilBattleRoyaleGameMode::PlanFlight(double StartTime)
{
	AIronveilGameState* State = GetGameState<AIronveilGameState>();
	if (!State)
	{
		return;
	}
	FBox2D Land(FVector2D(-UnknownLandHalfSize), FVector2D(UnknownLandHalfSize));
	if (const AIronveilMapInfo* Info = AIronveilMapInfo::Find(GetWorld()))
	{
		Land = Info->GetPlayBox();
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
	for (int32 Index = BotLandingSpots.Num() - 1; Index > 0; --Index)
	{
		BotLandingSpots.Swap(Index, Random.RandRange(0, Index));
	}
	NextBotLandingSpot = 0;
	const FIronveilFlight Flight = FIronveilFlight::Plan(Land, BotLandingSpots.IsEmpty() ? 0.f : static_cast<float>(Lowest), StartTime, Random);
	State->SetFlight(Flight);
	UE_LOG(LogIronveil, Log, TEXT("Flight: from %s, heading %.0f, %.0f m/s, door open %.1f to %.1f s."), *Flight.Start.ToCompactString(), Flight.Heading, Flight.Speed / 100.f, Flight.DoorOpens, Flight.DoorCloses);
}

void AIronveilBattleRoyaleGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);

	const AIronveilGameState* State = GetGameState<AIronveilGameState>();
	AIronveilCharacter* Character = NewPlayer ? NewPlayer->GetPawn<AIronveilCharacter>() : nullptr;
	if (State && Character && State->GetDeparture().IsSet() && State->IsBeforeFlight())
	{
		PutBeforeGate(*NewPlayer, *Character);
		return;
	}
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
	AIronveilGameState* State = GetGameState<AIronveilGameState>();
	if (!State)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(DepartureTimer);
	FIronveilDeparture CalledOff;
	CalledOff.Site = State->GetDeparture().Site;
	State->SetDeparture(CalledOff);
	PlanFlight(State->GetServerWorldTimeSeconds());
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
	return BotLandingSpots.IsEmpty() ? FVector::ZeroVector : BotLandingSpots[NextBotLandingSpot++ % BotLandingSpots.Num()];
}

void AIronveilBattleRoyaleGameMode::StartTimeLimit()
{
	GetWorldTimerManager().SetTimer(EveryoneDownTimer, this, &ThisClass::CheckEveryoneDown, EveryoneDownInterval, /*bLoop*/ true, /*FirstDelay*/ 0.f);
}

void AIronveilBattleRoyaleGameMode::CheckEveryoneDown()
{
	AIronveilGameState* State = GetGameState<AIronveilGameState>();
	const double Now = State ? State->GetServerWorldTimeSeconds() : 0.0;
	if (State && State->IsBeforeFlight())
	{
		return;
	}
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
