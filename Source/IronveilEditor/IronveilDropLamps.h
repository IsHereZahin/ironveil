#pragma once

#include "CoreMinimal.h"

/**
 * The drop transport's lamps as the eye sees them lit: SM_Drop_Lamps, a small card at each lamp, all of them one draw, and
 * M_DropLamps, which turns the cards to the eye and gives them their glow. From far off a lamp keeps its size on the screen,
 * so they burn out of the dark hall before the aircraft itself is seen; near by it is no larger than a glow round its glass.
 */
namespace IronveilDropLamps
{
	bool Build();
}
