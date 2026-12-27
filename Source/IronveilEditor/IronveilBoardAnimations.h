#pragma once

#include "CoreMinimal.h"

class USkeleton;

/**
 * How a body takes its seat in the transport, posed in code with IronveilPoseCraft (part of the IronveilContent
 * commandlet), as montages for the graph's whole-body slot (UIronveilAnimInstance::WholeBodySlot): AM_Board_Sit_Left1 to
 * AM_Board_Sit_Right4, four ways to do it for each wall (IronveilSitting). Each has two sections:
 *
 * - Start: the last step along the hold, round with the back to the wall in two steps, a hand behind for the seat's
 *   frame, down on to it with the weight, and back against the wall. It keeps time with IronveilDeparture's clock.
 * - Loop: sitting there, breathing, now and then a glance along the hold or a hand at the harness.
 */
namespace IronveilBoardAnimations
{
	bool Build(USkeleton* Skeleton);
}
