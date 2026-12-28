#pragma once

#include "CoreMinimal.h"

/**
 * The lap belts of whoever sits in the drop's transport: SM_Drop_Belts, one for every seat and all of them one draw, laid
 * round the lap of the players' own body as it sits there, and M_DropBelts, which keeps them out of sight in the seats'
 * edges and brings each across as its owner's hands do (FIronveilSeated::GetBelt, AIronveilDropPlane::CloseBelts). They need
 * no picture: webbing and buckle are drawn by sums, and the hold's light lies in their corners' colours as in the hold's own.
 */
namespace IronveilDropBelts
{
	bool Build();
}
