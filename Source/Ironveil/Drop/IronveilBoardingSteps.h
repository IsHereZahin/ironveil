#pragma once

#include "CoreMinimal.h"

class FIronveilWayAboard;
struct FIronveilBodyTouch;

/**
 * The steps of a body on its way aboard: a run to the ramp, over it and along the hold (the body's own, UIronveilAnimInstance),
 * a walk for the last of the way there (for those who sit by the ramp from its hinge on), two steps and down (IronveilSitting).
 * They follow from where the clock has the body, so every machine shows the same, and from one to the next nobody changes feet.
 */
namespace IronveilBoardingSteps
{
	// Along: how far along the transport a body is, from its middle to its nose (FIronveilBoarderPose::Along).

	/** The floor there, over the hold's (cm): on the paving and the ramp below 0. */
	double GetFloor(double Along);

	/** How far the walk has taken over from the run of whoever goes to that seat, there: 0 to 1. */
	float GetWalkShare(int32 Seat, double Along);

	/** The moment in the walk's cycle, there: at every whole number the left foot comes down, half way to the next the right. */
	float GetWalkPhase(int32 Seat, double Along);

	/** How long the run's steps are, there, as a share of those on level ground: up the ramp they are shorter, and quicker for it. */
	float GetStride(double Along);

	/** The run that ends in step with the walk. */
	struct FRun
	{
		/** The moment in its cycle now (UIronveilAnimInstance: at 0 the left foot comes down). */
		float Phase = 0.f;
		/** How much quicker its steps are to come from now on than its speed and the ramp ask for. */
		float Haste = 1.f;
	};

	/**
	 * For a body at this moment of its run and of the departure's clock. The way ahead is known, so steps a little quicker or
	 * slower are all it takes. bSetsOff: it has only now begun to run, and may as well have begun with the other foot.
	 * GetCadence: the run's cycles a second at a speed (cm/s) on level ground.
	 */
	FRun TimeRun(const FIronveilWayAboard& Way, int32 Seat, double Seconds, float Phase, bool bSetsOff, TFunctionRef<float(float)> GetCadence);

	/** What is added to the clips of a body on its feet there: the ramp under them, the edge over the opening, and what it does on its way along the hold. Standing: the transport as it waits for them. */
	FIronveilBodyTouch GetTouch(const FTransform& Standing, int32 Seat, const FTransform& Body);
}
