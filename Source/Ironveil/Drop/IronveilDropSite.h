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

/** All that the aircraft's own files ask about the start they are in: when its ramp shuts, where it is at a time, the ground under it. */
struct FIronveilDropSite
{
	/** Whose start it is, in the plane's own keeping. */
	const FIronveilDeparture& Departure;

	/** When the ramp has shut behind the last of them (seconds on the departure's clock): in some matches later than usual. */
	double GetRampShut() const { return Departure.GetRampShut(); }

	FIronveilAirPose AircraftAt(double Seconds) const { return IronveilDeparture::AircraftAt(Departure, Seconds); }

	/** Everything it rolls over lies along its own way: heading is that of its nose, level, one long. */
	FIronveilDropGround GroundUnder(const FVector& Spot, const FVector& Heading) const
	{
		const FTransform World = Departure.Site.GetWorld();
		const double Out = World.InverseTransformPositionNoScale(Spot).X;
		return { World.GetLocation().Z + Departure.Site.GroundAt(Out), Departure.Site.SlopeAt(Out) * World.InverseTransformVectorNoScale(Heading).X };
	}
};
