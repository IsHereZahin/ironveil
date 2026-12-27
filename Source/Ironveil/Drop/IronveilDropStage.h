#pragma once

#include "CoreMinimal.h"

/** Where a player is on the way down from the plane; None on their feet (and in every match without a drop). */
enum class EIronveilDropStage : uint8
{
	None,
	/** From the airfield's apron into the plane, and seated in it until it is over the land (IronveilDeparture). */
	Boarding,
	/** In the plane over the land, unseen, until they jump or the door shuts. */
	Aboard,
	FreeFall,
	Canopy,
};

/** Over the land, in the plane or under it: neither on their feet nor on their way aboard. */
inline bool IsOverTheLand(EIronveilDropStage Stage)
{
	return Stage != EIronveilDropStage::None && Stage != EIronveilDropStage::Boarding;
}
