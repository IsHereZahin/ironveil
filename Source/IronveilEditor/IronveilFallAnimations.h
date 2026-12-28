#pragma once

#include "CoreMinimal.h"
#include "IronveilRunAnimations.h"

class UAnimSequence;
class USkeleton;

/**
 * A fall that goes on longer than a jump's, off a roof or a wall, made in code (part of the IronveilContent commandlet). Each
 * clip begins with the last picture of one of the jump's (IronveilRunAnimations), so the body goes on into it without a
 * blend: the feet part, the leg that reaches for the ground gives and reaches again while the other works against it, free
 * arms go out for balance and a weapon floats up in both hands. That goes round and round until there is ground
 * (UIronveilAnimInstance::FallTime).
 *
 * The leg that reached stays the one ahead: whenever the fall ends, the run goes on from that foot, as after any jump.
 */
namespace IronveilFallAnimations
{
	struct FClips
	{
		/** Out of the jump on the spot, and out of the leaps that come down on the right foot and on the left. */
		UAnimSequence* OnTheSpot = nullptr;
		UAnimSequence* Right = nullptr;
		UAnimSequence* Left = nullptr;

		bool IsWhole() const { return OnTheSpot && Right && Left; }
	};

	/** A_<Style>_Fall, A_<Style>_Fall_Right and A_<Style>_Fall_Left. Hold is the style's standing pose, Run its clips as they were just made. */
	FClips Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& Hold, const IronveilRunAnimations::FClips& Run, IronveilRunAnimations::ECarry Carry);
}
