#pragma once

#include "CoreMinimal.h"

class UAnimSequence;
class USkeleton;

/**
 * Animations the mannequin pack does not have, authored in code from its own poses: key poses are built by turning
 * bones and reaching limbs with two-bone IK in component space, then sampled into clips at 30 frames a second.
 * Part of the IronveilContent commandlet; everything lands in /Game/Characters/Animations.
 *
 * - Throws (AM_Rifle_Throw, AM_Pistol_Throw, AM_Unarmed_Throw): sections Cock, Hold (loops while the player aims the
 *   throw) and Throw. With a weapon in the right hand the left hand throws; with the hands free, the right.
 */
namespace IronveilProceduralAnimations
{
	bool Build(USkeleton* Skeleton);

	/** One hold style lying down: still (breathing), and crawling (one cycle, for every direction). */
	struct FProneClips
	{
		UAnimSequence* Idle = nullptr;
		UAnimSequence* Crawl = nullptr;
	};

	/**
	 * Lying face down for one hold style (A_<Style>_Prone_Idle, A_<Style>_Prone_Crawl). Base is the style's standing
	 * pose: with a weapon, the hands hold it as Base does, level at the eye; with free hands the forearms rest on the
	 * ground. The fingers keep Base's grip. The crawl draws each knee up in turn with the hips rolling toward it.
	 */
	FProneClips BuildProne(USkeleton* Skeleton, const FString& StyleName, const UAnimSequence& Base, bool bArmed);
}
