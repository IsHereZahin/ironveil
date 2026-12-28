#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"

class AIronveilCharacter;
struct FIronveilFlight;

/**
 * Brings a character nobody is steering down on a spot: when to jump, where to push the stick and when to press the one
 * button, through the same calls a player's input makes. AIronveilBotController owns one.
 *
 * Out of the plane they go one after another, by its left and its right side in turn, and in the air they keep out of the
 * way of whoever plays: a body falling through a player's canopy spoils their descent. Only those nobody steers give way.
 */
class FIronveilDropPilot
{
public:
	/** Jumps where the plane passes nearest to the spot, give or take SpreadSeconds, so bots do not leave in a row. */
	void Plan(const FVector& InSpot, float InSpreadSeconds);
	void Tick(AIronveilCharacter& Character, const FIronveilFlight& Flight, double ServerTime);

	const FVector& GetSpot() const { return Spot; }

private:
	/** Presses, holds or lets go of the button. */
	void SetButton(AIronveilCharacter& Character, bool bDown);
	/** Nobody has only just left the ramp or is about to; if so, chooses the side of it to leave by. */
	bool TakeRamp(AIronveilCharacter& Character, const FIronveilFlight& Flight, double ServerTime) const;

	FVector Spot = FVector::ZeroVector;
	float SpreadSeconds = 0.f;
	bool bButtonDown = false;
	EIronveilDropStage LastStage = EIronveilDropStage::None;
};
