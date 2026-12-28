#pragma once

#include "CoreMinimal.h"

class UAnimSequence;
class UBlendSpace;
class USkeleton;

/**
 * How a player holds a weapon up to aim: his stance, both hands on it and his eye behind its sights, and the same looking up
 * and down. Posed on our own body's bones. Whatever else is done with the weapon in hand (carrying it, lying down with it,
 * throwing) takes its hold from the first frame of the clip, in which it points straight ahead.
 */
namespace IronveilAimAnimations
{
	struct FClips
	{
		/** Standing and breathing with the weapon up. */
		UAnimSequence* Aim = nullptr;
		/** The same over bent knees, the trunk further forward. The look below fits it too: within 2 cm of the sights up to 30 degrees. */
		UAnimSequence* CrouchedAim = nullptr;
		/** Laid over it, by the view's pitch: -1 straight down to 1 straight up. Only what is over the hips turns. */
		UBlendSpace* Look = nullptr;
	};

	/** StyleName: the hold style's; a long weapon has its stock in the shoulder. */
	FClips Build(USkeleton* Skeleton, const FString& StyleName, bool bLong);
}
