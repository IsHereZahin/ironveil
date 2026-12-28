#pragma once

#include "CoreMinimal.h"

class AAIController;
class AIronveilCharacter;
class AIronveilGameState;

/**
 * How a bot spends the wait before the bunker: walks or jogs to a free place, stands there for a while, mostly with an eye on the
 * gate, and goes on. It walks round others, keeps its distance from them, and stays out of what a player looks at: the gate
 * opening and the aircraft rolling out are theirs to see.
 */
struct FIronveilBotStroll
{
	void Tick(AAIController& Controller, AIronveilCharacter& Bot, const AIronveilGameState& Game);
	void Stop() { Pace = 0.f; }

private:
	/** Another of those who wait, as this bot sees them. */
	struct FOther
	{
		FVector2D At;
		/** Only of a player: where their camera looks from, and the way it looks. */
		FVector2D Eye;
		FVector2D Sight;
		bool bLooks = false;
	};
	using FOthers = TArray<FOther, TInlineAllocator<24>>;

	static FOthers FindOthers(const AIronveilCharacter& Bot);
	static bool IsInSight(const FOther& Other, const FVector2D& At);
	/** The best of a few places, by how free it is and how far to go. */
	static FVector PickPlace(const FVector& From, const FOthers& Others, const AIronveilGameState& Game);
	/** The way to To, bent round whoever stands in it. */
	static FVector2D Steer(const FVector2D& From, const FVector2D& To, const FOthers& Others);
	void Stand(AAIController& Controller, AIronveilCharacter& Bot, const AIronveilGameState& Game, double Now);

	FVector To = FVector::ZeroVector;
	/** 0 while it stands. */
	float Pace = 0.f;
	double StoodSince = 0.0;
	double StandsUntil = 0.0;
	/** It stops where it is then: somebody may be standing on the place it is after. */
	double GivesUpAt = 0.0;
};
