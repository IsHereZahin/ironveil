#pragma once

#include "CoreMinimal.h"

/**
 * What tells one player of a crowd from the next on the same body: hair, skin and trousers, each a factor on the paint of
 * the body's sheets (linear; 1 leaves the character as designed). None of it says anything about teams, so the trousers
 * stay quiet and darker than the jacket.
 */
struct FOwnLook
{
	/** The body's material slot whose dyed part (UniformPaint::Tint) is the hair instead of the team's cloth. */
	inline static const FName HeadSlot = TEXT("Head");
	/** The parameter for the skin in the head's material and for the trousers in the body's. */
	inline static const FName Tint = TEXT("Own Tint");
	/** M_Rigger multiplies the dyed parts by this on top, because the team's cloth is painted a light grey. */
	static constexpr float DyeStrength = 1.25f;

	FLinearColor Hair = FLinearColor::White;
	FLinearColor Skin = FLinearColor::White;
	FLinearColor Trousers = FLinearColor::White;

	/** The look that goes with a player's number, the same on every machine. */
	static FOwnLook Of(int32 PlayerNumber);
};
