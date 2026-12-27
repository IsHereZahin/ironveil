#pragma once

#include "CoreMinimal.h"

class USkeleton;

/**
 * The body's moves from the plane to the ground, posed in code with IronveilPoseCraft (part of the IronveilContent
 * commandlet), as montages for the graph's whole-body slot (UIronveilAnimInstance::WholeBodySlot):
 *
 * - AM_Drop_Leave: head first off the plane's ramp and once over, into the fall.
 * - AM_Drop_Fall: flat on the air, belly down, arms and shins out; loops.
 * - AM_Drop_Dive: head down, arms back along the body; loops.
 * - AM_Drop_Hang: Open (the canopy's jerk throws the legs forward), then Hang, hands at the toggles above; loops.
 * - AM_Drop_Brake: the toggles pulled down to the hips, legs forward to meet the ground; loops.
 * - AM_Drop_Roll: a fast landing at a run, over the shoulder and on. Any other landing is put on the pose in the game
 *   (FIronveilTouchdown).
 *
 * With them come the clips of taking a seat in the transport before it (IronveilBoardAnimations).
 */
namespace IronveilDropAnimations
{
	bool Build(USkeleton* Skeleton);
}
