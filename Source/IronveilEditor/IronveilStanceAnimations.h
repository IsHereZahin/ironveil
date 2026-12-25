#pragma once

#include "CoreMinimal.h"
#include "IronveilRunAnimations.h"

class UAnimSequence;
class USkeleton;

/**
 * The body in every stance but the free run, made in code (part of the IronveilContent commandlet): the legs under a body
 * that faces the view and moves any way under it, crouched, lying down and the changes to and from it, and going over a wall.
 *
 * Moving under the view, the hips turn toward the way the feet go and the chest stays on the target, so that each foot
 * keeps to its own side of the line and the legs never cross; backing away, they face the other way along the same line.
 * The steps share the run's own rhythm (IronveilRunAnimations::Cycles), so a shot fired at a run never breaks its stride.
 */
namespace IronveilStanceAnimations
{
	/** One clip's place in a blend space: to the right of ahead (degrees, -180 to 180) and its ground speed (cm/s). */
	struct FMoveClip
	{
		UAnimSequence* Clip = nullptr;
		float Direction = 0.f;
		float Speed = 0.f;
	};

	/** A_Fight_<speed>_<way>: eight ways at each of the run's speeds up to the run. The arms hang free: a weapon's hold is laid over them. */
	TArray<FMoveClip> BuildFighting(USkeleton* Skeleton);

	/** A_Crouch_Still, on one knee, then A_Crouch_<way> at the crouched speed, with the head at the same height. */
	TArray<FMoveClip> BuildCrouching(USkeleton* Skeleton);

	/** One hold style off its feet. */
	struct FClips
	{
		/** Lying face down: still (breathing), and crawling (one cycle, for every direction). */
		UAnimSequence* ProneIdle = nullptr;
		UAnimSequence* ProneCrawl = nullptr;
		/** From the feet to lying down and back, over the right knee and the left hand (UIronveilAnimInstance::LieDownSeconds, GetUpSeconds). */
		UAnimSequence* LieDown = nullptr;
		UAnimSequence* GetUp = nullptr;
		/** Over a wall on the left hand, both legs passing to the right (UIronveilAnimInstance::VaultTime). */
		UAnimSequence* Vault = nullptr;

		bool IsWhole() const { return ProneIdle && ProneCrawl && LieDown && GetUp && Vault; }
	};

	/**
	 * A_<Style>_Prone_Idle, _Prone_Crawl, _LieDown, _GetUp and _Vault. Hold is the style's standing pose: with a weapon, the
	 * hands hold it as it does (lying down, level at the eye); with free hands the forearms rest on the ground.
	 */
	FClips Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& Hold, IronveilRunAnimations::ECarry Carry);
}
