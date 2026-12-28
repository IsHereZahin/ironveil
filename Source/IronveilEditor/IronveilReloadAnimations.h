#pragma once

#include "CoreMinimal.h"

class USkeleton;

/**
 * Reloading each gun of the starter set, posed on our own body's bones: the weapon comes down from the eye and tips its well
 * toward the left hand, which pulls the magazine off, has it down to the belt and pushes a full one home, or feeds the shotgun
 * shell by shell. Where the hand holds the magazine and when it takes it and lets it go are the weapon's own
 * (FWeaponPresentation::ReloadHand, ReloadHandTimes), so that the magazine the game shows in it fits.
 * The montages are named by the weapon's FWeaponPresentation::ReloadMontage and land in /Game/Characters/Animations.
 */
namespace IronveilReloadAnimations
{
	/** After IronveilAimAnimations: the hold is taken from its clips. */
	bool Build(USkeleton* Skeleton);
}
