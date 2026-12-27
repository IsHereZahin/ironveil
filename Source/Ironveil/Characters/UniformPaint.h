#pragma once

#include "CoreMinimal.h"

/**
 * The team's colour, dyed into the body's yoke, collar and boot tabs (M_Rigger) and seen from the viewer's side: their
 * own body, their team's, everybody else's. Linear, from the character's design sheet; the enemies' is the darkest of
 * the three, so blue and red stay apart for colour-blind players too.
 */
namespace UniformPaint
{
	inline const FName Tint = TEXT("Paint Tint");
	inline const FLinearColor Own(0.061f, 0.175f, 0.136f);
	inline const FLinearColor Friendly(0.038f, 0.113f, 0.274f);
	inline const FLinearColor Hostile(0.274f, 0.025f, 0.023f);
	inline const FLinearColor Neutral(0.16f, 0.16f, 0.15f);
}
