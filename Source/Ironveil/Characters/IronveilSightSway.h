#pragma once

#include "CoreMinimal.h"

/**
 * How the weapon stirs in the hands while its player looks over its sight: with every step, leaning into a step to the side,
 * and hanging back a moment as they start and stop. It turns round its front post, which stands on the view's axis, so what the
 * sight points at never moves: only the end by the eye does, by a few millimetres. Standing still it is still.
 */
class FIronveilSightSway
{
public:
	/** Ground: the velocity over the ground, zero in the air. ViewYaw: where they look. StepPhase: 0 as the left foot comes down, half as the right one does. */
	void Update(const FVector& Ground, float ViewYaw, float StepPhase, float DeltaSeconds);
	void Reset() { *this = FIronveilSightSway(); }
	/** The sight as it stands from the eye (X along the view, Z up), stirred. PostAhead: so far from the eye what it turns round is. */
	FTransform Stir(const FTransform& Sight, double PostAhead) const;

private:
	/** The way over the ground in shares of the aimed walk (X ahead, Y right), and what the weapon has made of it so far. */
	FVector2D Goes = FVector2D::ZeroVector;
	FVector2D Follows = FVector2D::ZeroVector;
	/** How much the steps shake it (0 to 1). */
	float Steps = 0.f;
	float Phase = 0.f;
	/** Brought up while walking it does not hang back: that belongs to setting off. */
	bool bFresh = true;
};
