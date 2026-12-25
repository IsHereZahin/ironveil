#pragma once

#include "CoreMinimal.h"

class AActor;

/**
 * Under the player's own canopy: where they will come down if nothing changes. Only worked out here; the HUD draws it
 * over the finished picture, because anything see-through that moves in the world leaves a trail on phones.
 */
struct IRONVEIL_API FIronveilLandingSpot
{
	/** Every frame under the canopy: from the feet, at this velocity, over this land (world X and Y; invalid without a border). */
	void Update(const AActor& Faller, float DeltaSeconds, const FVector& Feet, const FVector& Velocity, const FBox2D& Land);
	void Clear() { *this = FIronveilLandingSpot(); }

	bool IsShown() const { return Strength > 0.f; }

	/** On the ground, and which way the ground faces there. */
	FVector Place = FVector::ZeroVector;
	FVector Up = FVector::UpVector;
	/** The ring's width on the ground (cm). */
	float Width = 0.f;
	/** 1, fading to 0 just over the ground, where the ring would only be in the way. */
	float Strength = 0.f;
	/** From the feet over the ground to the place (cm). */
	float Distance = 0.f;
	/** The way they fly would end past the land's edge: the place is where the wind there will hold them. */
	bool bAtBorder = false;

private:
	bool bPlaced = false;
};
