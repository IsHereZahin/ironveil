#pragma once

#include "CoreMinimal.h"

/**
 * When the transport does what: seconds on the departure's clock, 0 as everybody stands on the apron. The names are those of
 * the start from the bunker (Core_Plan.md). The aircraft's own files take every time of the start from here and from nowhere
 * else: when the clock changes, only this changes.
 */
namespace IronveilDropClock
{
	/** The gate's leaves begin to part, and stand open. */
	inline constexpr double GateOpens = 4.0;
	inline constexpr double GateOpen = 13.5;

	/** When each engine starts, from left to right: one after the other, the inner right one first, so that the last has run up as the gate stands open. */
	inline constexpr double EnginesFrom = 8.0;
	inline constexpr double EngineStarts[] = { EnginesFrom + 3.0, EnginesFrom + 2.0, EnginesFrom, EnginesFrom + 1.0 };
	/** Its lamps come on. */
	inline constexpr double LampsOn = GateOpen;

	/** Its brakes are let go in the hall; it stands before the players. */
	inline constexpr double RollsFrom = GateOpen;
	inline constexpr double Stands = 32.6;

	inline constexpr double RampOpens = 33.0;
	inline constexpr double RampDown = 36.5;
	/** Everybody sets off for the ramp. */
	inline constexpr double BoardingFrom = 37.0;
	/** As a rule: a match may have its ramp shut later, and FIronveilDropSite says when. */
	inline constexpr double RampCloses = 48.9;
	inline constexpr double RampShut = 51.2;

	/** Full power, straight ahead; its wheels leave the strip. */
	inline constexpr double RunBegins = 52.5;
	inline constexpr double LiftsOff = 63.3;
}
