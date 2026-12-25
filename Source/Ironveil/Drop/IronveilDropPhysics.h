#pragma once

#include "CoreMinimal.h"

/**
 * How a body comes down from the plane, apart from its collision and its networking: from this move's speed, stick and
 * button to the next speed. Plain functions of the move's own state, so the owner's prediction, its replays and the
 * server's moves all agree. UIronveilCharacterMovementComponent owns the state and sweeps the body along.
 */
namespace IronveilDropPhysics
{
	/** The land a body may come down on, in world space (cm). An invalid box means no border. */
	struct FBorder
	{
		FBox2D Land = FBox2D(ForceInit);
	};

	struct FInput
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		/** The stick in the world: which way, and how far out (0 to 1). */
		FVector2D Stick = FVector2D::ZeroVector;
		/** The down button. */
		bool bDown = false;
	};

	/** Free fall: the stick moves the body its way at once; the button makes it dive the way it is going. */
	FVector StepFreeFall(const FInput& Input, const FBorder& Border, float DeltaSeconds);

	/** Under the canopy: it always flies on; the stick turns it, or brakes it when pulled against its flight. */
	FVector StepCanopy(const FInput& Input, const FBorder& Border, float DeltaSeconds);

	/** Takes the outward part out of a sideways speed near the border, and turns it back in past it. */
	FVector2D KeepInside(const FVector& Location, const FVector2D& Speed, const FBorder& Border);

	/** The stick points out over a border so near that most of a speed toward it is taken: time to tell the player why. */
	bool IsSteeringOut(const FVector& Location, const FVector2D& Stick, const FBorder& Border);
}
