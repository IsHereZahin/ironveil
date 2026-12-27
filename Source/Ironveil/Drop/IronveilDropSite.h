#pragma once

#include "CoreMinimal.h"
#include "Drop/IronveilDeparture.h"
#include "Drop/IronveilDropClock.h"

/** The ground under one spot. */
struct FIronveilDropGround
{
	/** Its height in the world (cm). */
	double Height = 0.0;
	/** How much it rises along the aircraft's heading: height for length, below 0 where it falls. */
	double Slope = 0.0;
};

/**
 * All that the aircraft's own files ask about the start they are in: when its ramp shuts, where it is at a time, the ground
 * under it. Here are the answers for flat ground; those of the bunker belong in this struct, and nothing else of the
 * aircraft has to change for them.
 */
struct FIronveilDropSite
{
	/** When the ramp has shut behind the last of them (seconds on the departure's clock): in some matches later than usual. */
	double RampShut = IronveilDropClock::RampShut;

	FIronveilAirPose AircraftAt(double Seconds) const { return IronveilDeparture::AircraftAt(Seconds); }
	/** Heading: the way the aircraft's nose points, level, one long. */
	FIronveilDropGround GroundUnder(const FVector& Spot, const FVector& Heading) const { return { IronveilDeparture::Origin.Z + IronveilDeparture::GroundHeight, 0.0 }; }
};
