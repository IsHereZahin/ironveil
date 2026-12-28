#pragma once

#include "CoreMinimal.h"
#include "IronveilFallAnimations.h"
#include "IronveilRunAnimations.h"
#include "IronveilStanceAnimations.h"

class UAnimSequence;
class UBlendSpace;
class USkeleton;

/**
 * Measures where the body's own clips take the drawn head, laid one over the other as the body's graph does it, and writes
 * that down for the shapes shots hit (UIronveilHitPlaces). Part of the IronveilContent commandlet, whenever it makes the clips.
 */
namespace IronveilHitPlacesContent
{
	/** One hold style's clips, as the graph has them. */
	struct FStyle
	{
		FName Name;
		/** By direction and speed: facing the view on straight legs and on bent ones, lying, and crawling with the weapon low (null with free hands, which always do). */
		const UBlendSpace* Stand = nullptr;
		const UBlendSpace* Crouch = nullptr;
		const UBlendSpace* Prone = nullptr;
		const UBlendSpace* LowCrawl = nullptr;
		IronveilRunAnimations::FClips Run;
		IronveilFallAnimations::FClips Fall;
		IronveilStanceAnimations::FClips Low;
		/** The weapon held up, on straight legs and on bent ones, and looking up and down with it. Null with free hands. */
		const UAnimSequence* Aim = nullptr;
		const UAnimSequence* CrouchedAim = nullptr;
		const UBlendSpace* Look = nullptr;
	};

	/** UpperBodyDepth: over how many bones of the back the graph eases the raised weapon in, from spine_01 up. False, with the reason in the log, when anything is missing. */
	bool Build(const USkeleton& Skeleton, TConstArrayView<FStyle> Styles, int32 UpperBodyDepth);
}
