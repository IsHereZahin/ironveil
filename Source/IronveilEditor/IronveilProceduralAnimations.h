#pragma once

#include "CoreMinimal.h"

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
}
