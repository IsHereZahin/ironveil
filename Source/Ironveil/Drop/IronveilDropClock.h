#pragma once

#include "CoreMinimal.h"

/**
 * When everything of a match's start happens: seconds on the departure's clock (FIronveilDeparture::StartTime), 0 as everybody
 * stands on the apron. Every part of it takes its times from here and from nowhere else. The horn, the gate and the engines'
 * starts are sounds made from these times (IronveilOpeningSounds.h): whoever changes one makes them anew.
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
	/** The last five seconds, counted on the screen, are the run: the first foot is on the ramp as they end. */
	inline constexpr double CountEnds = BoardingFrom + 5.0;
	/** The ramp begins to rise behind the last of them: as a rule here, in some matches later (FIronveilDeparture::RampCloses). */
	inline constexpr double RampCloses = 48.9;
	/** So long it takes. */
	inline constexpr double RampShuts = 2.3;

	/** Full power, straight ahead; its wheels leave the strip. */
	inline constexpr double RunBegins = 52.5;
	inline constexpr double LiftsOff = 63.3;

	/** The view leaves the hold for a place beside the strip, and later flies along. */
	inline constexpr double SeenFromStrip = RunBegins + 3.1;
	inline constexpr double SeenFromAir = LiftsOff + 1.6;
	/** The cloud closes over the view; the flight over the land begins under it. */
	inline constexpr double CloudFrom = SeenFromAir + 3.4;
	inline constexpr double Ends = CloudFrom + 0.9;
	/** So long after Ends the cloud is still whole, and so long it then takes to be gone. */
	inline constexpr double CloudStays = 0.1;
	inline constexpr double CloudOpens = 1.7;

	/** Under the cloud the gate shuts again, and then the small doors in it open for good. */
	inline constexpr double GateShutsAgain = Ends + 1.5;
	inline constexpr double GateShutAgain = GateShutsAgain + 8.6;
}
