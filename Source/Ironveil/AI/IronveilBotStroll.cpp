#include "AI/IronveilBotStroll.h"

#include "AIController.h"
#include "Characters/IronveilCharacter.h"
#include "Drop/IronveilDeparture.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameModes/IronveilGameState.h"

namespace IronveilBotStroll
{
	/** How near its next place it stops, how long it stands there, and how long it stands at least when it is in somebody's sight. */
	constexpr double Acceptance = 60.0;
	const FVector2f StandSeconds(2.5f, 9.f);
	constexpr double ShortestStand = 1.2;
	/** Most walk; some jog. */
	const FVector2f WalkPace(0.28f, 0.42f);
	const FVector2f JogPace(0.75f, 1.f);
	constexpr float JogChance = 0.3f;
	constexpr float HopChance = 0.1f;

	/** Of those who stand, so many look at the aircraft (in the hall or out of it), give or take so much. */
	constexpr float WatchChance = 0.7f;
	constexpr float WatchSpread = 22.f;
	constexpr double LooksAhead = 600.0;

	/** Places: this far inside the box they wait in, this far from others, and rather this far away. */
	constexpr double FromEdge = 120.0;
	constexpr double Apart = 210.0;
	constexpr double FarEnough = 450.0;
	constexpr int32 Tries = 14;

	/** What a player looks at, from the camera behind them: so far, and so wide at the camera and with every centimetre onward. */
	constexpr double CameraBehind = 330.0;
	constexpr double SightLength = 1700.0;
	constexpr double SightHalfWidth = 170.0;
	constexpr double SightSpread = 0.17;
	/** Nobody stops or walks so near a camera. */
	constexpr double FromCamera = 330.0;

	/** Walking round others: from how far, and how hard they push aside and along. */
	constexpr double Berth = 230.0;
	constexpr double PushAway = 1.3;
	constexpr double PushRound = 1.2;
	constexpr double SlowestUsual = 0.55;
}

FIronveilBotStroll::FOthers FIronveilBotStroll::FindOthers(const AIronveilCharacter& Bot)
{
	FOthers Others;
	for (const AIronveilCharacter* Character : TActorRange<AIronveilCharacter>(Bot.GetWorld()))
	{
		if (Character == &Bot || !Character->IsAlive())
		{
			continue;
		}
		FOther& Other = Others.AddDefaulted_GetRef();
		Other.At = FVector2D(Character->GetActorLocation());
		Other.bLooks = Character->IsPlayerControlled();
		if (Other.bLooks)
		{
			Other.Sight = FVector2D(FRotator(0.0, Character->GetControlRotation().Yaw, 0.0).Vector());
			Other.Eye = Other.At - Other.Sight * IronveilBotStroll::CameraBehind;
		}
	}
	return Others;
}

bool FIronveilBotStroll::IsInSight(const FOther& Other, const FVector2D& At)
{
	if (!Other.bLooks)
	{
		return false;
	}
	const FVector2D Off = At - Other.Eye;
	const double Along = Off | Other.Sight;
	return Along > 0.0 && Along < IronveilBotStroll::SightLength
		&& FMath::Abs(Off ^ Other.Sight) < IronveilBotStroll::SightHalfWidth + IronveilBotStroll::SightSpread * Along;
}

FVector FIronveilBotStroll::PickPlace(const FVector& From, const FOthers& Others, const AIronveilGameState& Game)
{
	using namespace IronveilBotStroll;
	const FBox2D Box = IronveilDeparture::WaitingBox.ExpandBy(-FromEdge);
	FVector Best = From;
	double Least = UE_BIG_NUMBER;
	for (int32 Try = 0; Try < Tries; ++Try)
	{
		const FVector Place = Game.GetDeparture().Site.ToWorld(FVector2D(FMath::FRandRange(Box.Min.X, Box.Max.X), FMath::FRandRange(Box.Min.Y, Box.Max.Y)));
		const FVector2D At(Place);
		double Against = FMath::Max(1.0 - FVector2D::Distance(At, FVector2D(From)) / FarEnough, 0.0);
		for (const FOther& Other : Others)
		{
			Against += 2.0 * FMath::Max(1.0 - FVector2D::Distance(At, Other.At) / Apart, 0.0);
			Against += IsInSight(Other, At) || (Other.bLooks && FVector2D::Distance(At, Other.Eye) < FromCamera) ? 4.0 : 0.0;
		}
		if (Against < Least)
		{
			Least = Against;
			Best = Place;
		}
	}
	return Best;
}

FVector2D FIronveilBotStroll::Steer(const FVector2D& From, const FVector2D& To, const FOthers& Others)
{
	using namespace IronveilBotStroll;
	const FVector2D Ahead = (To - From).GetSafeNormal();
	FVector2D Way = Ahead;
	auto GoRound = [&Way, &From, &Ahead](const FVector2D& What, double Room)
	{
		const FVector2D Off = From - What;
		const double Distance = Off.Size();
		if (Distance >= Room || (-Off | Ahead) < 0.0)
		{
			return;
		}
		const FVector2D Away = Distance > UE_KINDA_SMALL_NUMBER ? Off / Distance : FVector2D(-Ahead.Y, Ahead.X);
		const FVector2D Side(-Away.Y, Away.X);
		const double Near = 1.0 - Distance / Room;
		Way += Away * (PushAway * Near) + Side * ((Side | Ahead) < 0.0 ? -PushRound : PushRound) * Near;
	};
	for (const FOther& Other : Others)
	{
		GoRound(Other.At, Berth);
		if (Other.bLooks)
		{
			GoRound(Other.Eye, FromCamera);
		}
	}
	return Way.GetSafeNormal();
}

void FIronveilBotStroll::Stand(AAIController& Controller, AIronveilCharacter& Bot, const AIronveilGameState& Game, double Now)
{
	using namespace IronveilBotStroll;
	Pace = 0.f;
	StoodSince = Now;
	StandsUntil = Now + FMath::FRandRange(StandSeconds.X, StandSeconds.Y);
	const FVector From = Bot.GetActorLocation();
	const FVector Aircraft = IronveilDeparture::AircraftAt(Game.GetDeparture(), Game.GetDepartureSeconds()).Place.GetLocation();
	const double Yaw = FMath::FRand() < WatchChance ? (Aircraft - From).Rotation().Yaw + FMath::FRandRange(-WatchSpread, WatchSpread)
		: FMath::FRandRange(-180.0, 180.0);
	Controller.SetFocalPoint(From + FRotator(0.0, Yaw, 0.0).Vector() * LooksAhead, EAIFocusPriority::Gameplay);
	if (FMath::FRand() < HopChance)
	{
		Bot.Jump();
	}
}

void FIronveilBotStroll::Tick(AAIController& Controller, AIronveilCharacter& Bot, const AIronveilGameState& Game)
{
	using namespace IronveilBotStroll;
	const double Now = Bot.GetWorld()->GetTimeSeconds();
	const FVector From = Bot.GetActorLocation();
	const FVector2D At(From);
	const FOthers Others = FindOthers(Bot);
	if (Pace > 0.f)
	{
		if (Now >= GivesUpAt || FVector2D::DistSquared(At, FVector2D(To)) < FMath::Square(Acceptance))
		{
			Stand(Controller, Bot, Game, Now);
			return;
		}
		// Not by the navigation: the paving they wait on is bare, and the ring round them is not in it.
		const FVector Way(Steer(At, FVector2D(To), Others), 0.0);
		Controller.SetFocalPoint(From + Way * LooksAhead, EAIFocusPriority::Gameplay);
		Bot.AddMovementInput(Way, Pace);
		return;
	}
	const bool bInSight = Now > StoodSince + ShortestStand && Others.ContainsByPredicate([&At](const FOther& Other) { return IsInSight(Other, At); });
	if (Now < StandsUntil && !bInSight)
	{
		return;
	}
	To = PickPlace(From, Others, Game);
	const FVector2f& Paces = FMath::FRand() < JogChance ? JogPace : WalkPace;
	Pace = FMath::FRandRange(Paces.X, Paces.Y);
	GivesUpAt = Now + FVector2D::Distance(At, FVector2D(To)) / (Bot.GetCharacterMovement()->GetMaxSpeed() * Pace * SlowestUsual) + 0.5;
}
