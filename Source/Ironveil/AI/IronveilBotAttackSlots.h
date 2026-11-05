#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "IronveilBotAttackSlots.generated.h"

class AController;
class APawn;

/**
 * Server: which bots may fight each human player right now (UIronveilSettings::BotPressure). A bot claims one of the
 * human's attack slots before it targets, hunts or chases that player, and gives it back when it stops. One slot is
 * open at first; a second opens once the first attacker has fought for a while, or for a bot the player shot first.
 * After an attacker gives its slot back the player gets a short breather before the next one.
 *
 * Only human-controlled targets have slots: bots fight each other freely.
 */
UCLASS()
class IRONVEIL_API UIronveilBotAttackSlots : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Bot may fight Target: it holds a slot on it, a slot is open to it now, or Target is not a human. */
	bool CanAttack(const AController& Bot, const APawn& Target, bool bProvoked) const;

	/** Takes a slot on Target when CanAttack allows, giving back any slot Bot holds on someone else. */
	bool Claim(const AController& Bot, const APawn& Target, bool bProvoked);

	/** Gives back whatever slot Bot holds; the player it was fighting gets AttackerCooldown before the next bot. */
	void Release(const AController& Bot);

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	struct FAttacker
	{
		TWeakObjectPtr<const AController> Bot;
		double Since = 0.0;
	};

	struct FTargetSlots
	{
		TArray<FAttacker> Attackers;
		/** No new attacker before this (the breather after one gives its slot back). */
		double OpenAfter = 0.0;
	};

	static bool IsHuman(const APawn& Target);
	/** Drops attackers whose controller is gone. */
	static void Prune(FTargetSlots& Slots);
	double Now() const;

	/** Per human pawn. Pruned of attackers that went away whenever a slot is looked at. */
	mutable TMap<TWeakObjectPtr<const APawn>, FTargetSlots> SlotsByTarget;
};
