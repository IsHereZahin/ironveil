#pragma once

#include "CoreMinimal.h"

/**
 * The team's colour, dyed into the body's yoke, collar and boot tabs (M_Rigger) and seen from the viewer's side: their
 * own body, their team's, everybody else's. Linear, from the character's design sheet; blue and red are purer than there:
 * at 30 m the air and the sky's light made a dusty brown and a grey blue of the sheet's. The enemies' is the darkest of
 * the three, so blue and red stay apart for colour-blind players too.
 */
namespace UniformPaint
{
	inline const FName Tint = TEXT("Paint Tint");
	inline const FLinearColor Own(0.061f, 0.175f, 0.136f);
	inline const FLinearColor Friendly(0.022f, 0.125f, 0.45f);
	inline const FLinearColor Hostile(0.38f, 0.024f, 0.018f);
	inline const FLinearColor Neutral(0.16f, 0.16f, 0.15f);
}
