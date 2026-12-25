#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDropStage.h"
#include "IronveilDropPoses.generated.h"

class UAnimInstance;
class UAnimMontage;

/**
 * Which of the drop's moves (IronveilDropAnimations) a body shows, on every machine that draws it, from nothing but its
 * stage and its velocity: over once off the plane's ramp, flat or head down in the air, hanging or braking under the
 * canopy, a step or a roll on landing.
 */
USTRUCT()
struct FIronveilDropPoses
{
	GENERATED_BODY()

	/** Seed: anything of the body's own, so that no two flutter in step. */
	void Update(UAnimInstance& Body, EIronveilDropStage Stage, const FVector& Velocity, uint32 Seed);

private:
	/** All of them, aboard: nothing is read from the disk on the way down. */
	void Load();
	/** Whether it has just begun. */
	bool Show(UAnimInstance& Body, FName Name);
	void Stop(UAnimInstance& Body, float BlendOut);

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UAnimMontage>> Moves;

	/** The one that plays, or None. */
	FName Showing;
	EIronveilDropStage LastStage = EIronveilDropStage::None;
	/** How fast the body last came down in the air. */
	float DownSpeed = 0.f;
	/** Since the canopy opened: its jerk is played out before the hands pull the brakes. */
	double OpenedAt = 0.0;
	/** Until when the body is still tumbling off the ramp. */
	double LeavingUntil = 0.0;
};
