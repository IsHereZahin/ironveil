#include "AI/IronveilBotAttackSlots.h"

#include "Core/IronveilLog.h"
#include "Core/IronveilSettings.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"

bool UIronveilBotAttackSlots::ShouldCreateSubsystem(UObject* Outer) const
{
	// Bots only think on the server (or in standalone).
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->GetNetMode() != NM_Client;
}

bool UIronveilBotAttackSlots::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UIronveilBotAttackSlots::IsHuman(const APawn& Target)
{
	return Target.IsPlayerControlled();
}

void UIronveilBotAttackSlots::Prune(FTargetSlots& Slots)
{
	Slots.Attackers.RemoveAll([](const FAttacker& Attacker) { return !Attacker.Bot.IsValid(); });
}

double UIronveilBotAttackSlots::Now() const
{
	return GetWorld()->GetTimeSeconds();
}

bool UIronveilBotAttackSlots::CanAttack(const AController& Bot, const APawn& Target, bool bProvoked) const
{
	if (!IsHuman(Target))
	{
		return true;
	}
	FTargetSlots* Slots = SlotsByTarget.Find(&Target);
	if (!Slots)
	{
		return true;
	}
	Prune(*Slots);
	double OldestSince = TNumericLimits<double>::Max();
	for (const FAttacker& Attacker : Slots->Attackers)
	{
		if (Attacker.Bot.Get() == &Bot)
		{
			return true;
		}
		OldestSince = FMath::Min(OldestSince, Attacker.Since);
	}

	const FBotPressureSettings& Pressure = GetDefault<UIronveilSettings>()->BotPressure;
	const double Time = Now();
	if (Time < Slots->OpenAfter || Slots->Attackers.Num() >= Pressure.MaxAttackersPerHuman)
	{
		return false;
	}
	// The first slot is open; another opens in a long fight, or for a bot the player chose to shoot.
	return Slots->Attackers.IsEmpty() || bProvoked || Time - OldestSince >= Pressure.SecondAttackerDelay;
}

bool UIronveilBotAttackSlots::Claim(const AController& Bot, const APawn& Target, bool bProvoked)
{
	if (!CanAttack(Bot, Target, bProvoked))
	{
		return false;
	}
	if (!IsHuman(Target))
	{
		Release(Bot);
		return true;
	}

	const FTargetSlots* Held = SlotsByTarget.Find(&Target);
	if (Held && Held->Attackers.ContainsByPredicate([&Bot](const FAttacker& Attacker) { return Attacker.Bot.Get() == &Bot; }))
	{
		return true;
	}
	// Gives up any other player first; that can remove map entries, so the slot is found afterwards.
	Release(Bot);
	FTargetSlots& Slots = SlotsByTarget.FindOrAdd(&Target);
	Slots.Attackers.Add({ &Bot, Now() });
	UE_LOG(LogIronveil, Verbose, TEXT("Attack slots: %s takes on %s (%d attacking)."), *GetNameSafe(&Bot), *GetNameSafe(&Target), Slots.Attackers.Num());
	return true;
}

void UIronveilBotAttackSlots::Release(const AController& Bot)
{
	const double OpenAfter = Now() + GetDefault<UIronveilSettings>()->BotPressure.AttackerCooldown;
	for (auto It = SlotsByTarget.CreateIterator(); It; ++It)
	{
		FTargetSlots& Slots = It.Value();
		const int32 Removed = Slots.Attackers.RemoveAll([&Bot](const FAttacker& Attacker) { return Attacker.Bot.Get() == &Bot; });
		if (Removed > 0)
		{
			Slots.OpenAfter = OpenAfter;
			UE_LOG(LogIronveil, Verbose, TEXT("Attack slots: %s leaves %s (%d attacking)."), *GetNameSafe(&Bot), *GetNameSafe(It.Key().Get()), Slots.Attackers.Num());
		}
		Prune(Slots);
		if (!It.Key().IsValid() || (Slots.Attackers.IsEmpty() && Now() >= Slots.OpenAfter))
		{
			It.RemoveCurrent();
		}
	}
}
