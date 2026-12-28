#pragma once

#include "CoreMinimal.h"

class USkeleton;

/**
 * How a player falls who is killed on the ground, as montages for the graph's whole-body slot
 * (UIronveilAnimInstance::WholeBodySlot) that hold their last picture: the knees give way, the weight goes down as fast as
 * things fall, the hands and the head come after it, and the body comes to rest flat on level ground.
 *   AM_Death_Front  down on the knees and over them, face down; from halfway in, it begins on bent knees
 *   AM_Death_Run    the same out of a run, whose way it still goes on
 *   AM_Death_Back   down on the seat and over on the back; from halfway in, on bent knees too
 *   AM_Death_Lying  the elbows give way under one who lies
 * AIronveilCharacter::FallOver plays them, and lets the body's own weight finish the fall where there is no level room to
 * lie. They land in /Game/Characters/Animations.
 */
namespace IronveilDeathAnimations
{
	bool Build(USkeleton* Skeleton);
}
