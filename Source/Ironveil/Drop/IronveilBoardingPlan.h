#pragma once

#include "CoreMinimal.h"

struct FIronveilBoarder;
struct FIronveilDeparture;

/**
 * The server's plan as everybody is called aboard: who goes when, to which seat and by which way (FIronveilWayAboard), so
 * that nobody runs into anybody, wherever they stood and whatever they were doing. The nearer to the ramp goes first; each
 * sets off a little later or bows to one side until the way is clear of all who were given theirs before.
 */
namespace IronveilBoardingPlan
{
	/**
	 * For all who board: From, FromYaw and Speed are given, the rest is filled in. Speed may be changed for who was about to
	 * run into somebody. The ramp waits for the last of them, within what the run leaves: Departure.RampCloses.
	 */
	void Make(FIronveilDeparture& Departure, TArrayView<FIronveilBoarder> Boarders);
}
