#pragma once

#include "CoreMinimal.h"
#include "IronveilDepartureSteps.generated.h"

class AIronveilCharacter;
class AIronveilGameState;
class USoundBase;

/**
 * The boots of everybody near the listener while they wait before the bunker and board the transport: on its paving, and on
 * metal from the foot of the ramp on. Each is heard as that body's own foot comes down. AIronveilDepartureScene runs it on
 * every machine, from what that machine knows of the bodies anyway; the match itself has none of it.
 */
USTRUCT()
struct FIronveilDepartureSteps
{
	GENERATED_BODY()

	/** So many takes of each step there are (S_Step_Tarmac_1 and so on), made by IronveilDropSoundsContent. */
	static constexpr int32 TarmacTakes = 6;
	static constexpr int32 MetalTakes = 5;

	void Update(const AIronveilGameState& Game, float DeltaSeconds);

private:
	/** The boots of one body, from frame to frame. */
	struct FBoots
	{
		TWeakObjectPtr<const AIronveilCharacter> Wearer;
		/** The soles (world cm), and the square of how far they are from the listener; 0 for the listener's own. */
		FVector At = FVector::ZeroVector;
		double AwaySquared = 0.0;
		bool bOnMetal = false;
		/** They go, or have just come down: loud enough to be heard. */
		bool bSteps = false;
		/** Where in its cycle the step is: 0 as the left boot comes down, 0.5 as the right does. */
		float Phase = 0.f;
		/** Seconds they have been off the ground, and since they were last heard. */
		float InAir = 0.f;
		float Since = 0.f;
		/** What comes down in this frame: how loud (0 for nothing), and how high. */
		float Loudness = 0.f;
		float Pitch = 1.f;
		/** The take last heard. */
		int32 Take = 0;
	};

	/** All the takes, before the first is needed. */
	void Load();
	/** Follows one body for a frame, and says in OutBoots what comes down in it. Ground: how high the paving they wait on lies. */
	static void Follow(FBoots& OutBoots, const AIronveilCharacter* Body, const FTransform& Transport, double Ground, float DeltaSeconds);
	/** Whether these boots are among the few nearest that step, or drowned out by the others. */
	bool IsHeard(const FBoots& Boots) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Tarmac;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Metal;

	/** In the order of the game state's players; whoever joins or leaves makes some start afresh, which nobody hears. */
	TArray<FBoots> Everybody;
	bool bLoaded = false;
};
