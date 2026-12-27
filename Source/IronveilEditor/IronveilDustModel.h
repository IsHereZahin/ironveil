#pragma once

#include "CoreMinimal.h"

/**
 * The puff of dust or smoke that a landing body and a touching wheel throw up (UIronveilDustPool): SM_Drop_Dust, eight cards,
 * and M_DropDust, which turns them to the eye, throws them out over the ground, lets them grow, drift and thin away. It draws
 * the explosions' own billows (T_Blast, saved with the weapon effects), so it costs no picture of its own.
 */
namespace IronveilDustModel
{
	bool Build();
}
