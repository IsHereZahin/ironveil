#pragma once

#include "CoreMinimal.h"

class UAnimSequence;
class UBlendSpace;
class USkeleton;
struct FReferenceSkeleton;

namespace IronveilPoseCraft
{
	class FPose;
}

/**
 * The run, made in code (part of the IronveilContent commandlet), for running where the body faces with the weapon
 * carried: one cycle at each of four speeds up to the sprint, the stop that ends it, standing with the weapon low, the
 * jump on the spot and at a run, and the landing. A foot on the ground travels back under the body exactly as fast as
 * the body goes on, straight along the way it runs, so it neither slides nor crosses; a faster run takes longer steps
 * rather than only quicker ones; the shoulders swing against the hips, and the weapon, low before the belly, swings
 * after the shoulders.
 *
 * The cycles are written for a body FIronveilBodyFacing leans as a whole: under that lean their ground is level.
 */
namespace IronveilRunAnimations
{
	/** How the arms go while the legs run. */
	enum class ECarry : uint8
	{
		/** A long weapon in both hands across the waist. */
		Long,
		/** A pistol in both hands before the belt. */
		Short,
		/** Nothing: the arms pump. */
		Free,
	};

	struct FClips
	{
		/** By ground speed, and by how deep the knees are bent (0 to 1: a landing, a start, a turn). */
		UBlendSpace* Run = nullptr;
		/** Standing with the weapon low, breathing: a loop. */
		UAnimSequence* Ready = nullptr;
		/** The end of a run, and later in the same clip a landing on the spot, each into Ready (UIronveilAnimInstance::StopSeconds, LandFrom). */
		UAnimSequence* Settle = nullptr;
		/** One second: off the ground, tucked, reaching down (UIronveilAnimInstance::AirTime). */
		UAnimSequence* Air = nullptr;
		/** The same second at a run, off the right foot and down on it, and off the left. */
		UAnimSequence* LeapRight = nullptr;
		UAnimSequence* LeapLeft = nullptr;

		bool IsWhole() const { return Run && Ready && Settle && Air && LeapRight && LeapLeft; }
	};

	/** The share of a cycle each foot is on the ground: the same at every speed and any way, so a blend of two stays true. */
	inline constexpr float RunContact = 0.24f;

	/** Each cycle's ground speed (cm/s) and length (seconds), slowest first. */
	TArray<FVector2f> Cycles();

	/** A_Unarmed_Idle, a loop: standing with nothing in the hands. What free hands hold in every other clip is taken from it. */
	UAnimSequence* BuildFreeIdle(USkeleton* Skeleton);

	/** The run as its right foot comes down: where a move that ends in the run ends. */
	TArray<FTransform> ComingDown(const FReferenceSkeleton& Bones, const IronveilPoseCraft::FPose& Hold, ECarry Carry);

	/**
	 * A_<Style>_Run_<speed>, the same with _Low, A_<Style>_Ready, A_<Style>_Settle, A_<Style>_Air, A_<Style>_Leap_<foot>
	 * and BS_<Style>_Run. Hold is the
	 * style's standing pose: the hands grip the weapon as it does.
	 */
	FClips Build(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& Hold, ECarry Carry);
}
