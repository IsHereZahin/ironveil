#pragma once

#include "CoreMinimal.h"

/** Where a player is on the way down from the plane; None on their feet (and in every match without a drop). */
enum class EIronveilDropStage : uint8
{
	None,
	/** In the plane, unseen, until they jump or the door shuts. */
	Aboard,
	FreeFall,
	Canopy,
};
