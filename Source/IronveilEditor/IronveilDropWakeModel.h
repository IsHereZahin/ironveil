#pragma once

#include "CoreMinimal.h"

/**
 * What the drop's transport does to the ground under it. The dust it stirs up (IronveilDropWake): SM_Drop_Wake, two wide cards for each of its
 * puffs, all of them one draw, and M_DropWake, which puts every puff where the aircraft says it is, turns its cards to the
 * eye and lets them grow and thin away: a pale warm veil, the same in the hall's lamps and outside. Its unevenness is that of
 * the explosions' own billows (T_Blast, saved with the weapon effects), so it costs no picture of its own. And its shade
 * (AIronveilDropPlane::LayShade): SM_Drop_Shade, a soft dark spot for each wheel or pair of them and a wide faint one for
 * the belly, one draw with M_DropShade, without a picture.
 */
namespace IronveilDropWakeModel
{
	bool Build();
}
